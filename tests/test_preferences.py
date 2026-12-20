import json
import tempfile
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from agent.core import Lexicon
from agent.preferences import Preferences, export_logs, request_memory_action, read_memories
from agent.activity_log import ActivityLog, validate_event

class PreferenceTests(unittest.TestCase):
    def test_recomposition_can_be_disabled_without_disabling_normal_memory(self):
        from agent.broker import save_settings
        save_settings(self.root,{'learning':True,'recompose':False})
        value=self.event(action='recompose',input='',selected='音蓝',source='recompose',position=0,candidates=[],fragments=[{'input':'yin','text':'音'},{'input':'lan','text':'蓝'}])
        self.memory.accept(validate_event(value));self.assertNotIn('音蓝',self.memory.snapshot())
        self.accept(n=2);self.assertIn('应',self.memory.snapshot())
    def test_forget_via_initials_removes_canonical_memory_too(self):
        self.accept(input='woxiangbeijing',selected='我想北京',candidates=['我想北京'],position=1)
        self.assertIn('我想北京',self.memory.snapshot())
        self.memory.manage('forget','wxbj','我想北京')
        self.assertNotIn('我想北京',self.memory.snapshot())
    def test_undo_via_initials_resolves_canonical_learning(self):
        self.accept(input='woxiangbeijing',selected='我想北京',candidates=['我想北京'],position=1)
        self.assertTrue(self.memory.manage('undo','wxbj','我想北京'))
        self.assertNotIn('我想北京',self.memory.snapshot())
    def test_recomposition_respects_learning_switch_and_rejects_ambiguous_deletion(self):
        from agent.recomposition import recover
        extra=self.root/'tones.tsv';extra.write_text('xing\t行\t1\nhang\t行\t1\n',encoding='utf-8');self.lexicon.add_file(extra)
        self.assertIsNone(recover(self.lexicon,[{'input':'xing','text':'行'},{'input':'hang','text':'行'},{'input':'yin','text':'音'}],'行音'))
        self.enabled=False
        value=self.event(action='recompose',input='',selected='音蓝',source='recompose',position=0,candidates=[],fragments=[{'input':'yin','text':'音'},{'input':'lan','text':'蓝'}])
        self.memory.accept(validate_event(value));self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n')
    def test_recomposed_deletion_learns_final_reading_and_is_undoable(self):
        from agent.broker import save_settings
        save_settings(self.root, {'learning':True, 'recompose':True})
        extra=self.root/'rain.tsv';extra.write_text('yu\t雨\t1\nyu\t愈\t1\nyufa\t愈发\t1\tyu fa\nda\t大\t1\n',encoding='utf-8');self.lexicon.add_file(extra)
        parts=[{'input':'yu','text':'雨'},{'input':'yufa','text':'愈发'},{'input':'da','text':'大'}]
        value=self.event(action='recompose',input='',selected='雨愈大',source='recompose',position=0,candidates=[],fragments=parts,explicit=True)
        record=validate_event(value);self.assertIsNotNone(record)
        self.memory.accept(record)
        self.assertIn('yuyuda\t雨愈大\t1\tyu yu da\t1\t0\t1',self.memory.snapshot())
        self.assertTrue(self.memory.undo());self.assertNotIn('雨愈大',self.memory.snapshot())
    def test_recomposed_unowned_text_or_bad_reading_is_not_learned(self):
        for n,parts,text in [(1,[{'input':'yin','text':'音'},{'input':'lan','text':'蓝'}],'音狼'),(2,[{'input':'lan','text':'狼'},{'input':'yin','text':'音'}],'狼音')]:
            value=self.event(n=n,action='recompose',input='',selected=text,source='recompose',position=0,candidates=[],fragments=parts)
            self.memory.accept(validate_event(value))
        self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n')
    def test_expired_provisional_choice_does_not_mature_on_later_accident(self):
        from unittest.mock import patch
        with patch('agent.preferences.time.time',return_value=1000):self.accept(n=1,explicit=False)
        with patch('agent.preferences.time.time',return_value=1401):self.accept(n=2,explicit=False)
        row=self.memory.snapshot().splitlines()[1].split('\t')
        self.assertEqual(row[2],'1');self.assertEqual(row[-1],'0')
        self.memory.undo()
        self.assertEqual(self.memory.snapshot().splitlines()[1].split('\t')[-2: ],['1300','0'])
    def test_undo_waits_for_older_spooled_learning(self):
        log=ActivityLog(self.root,lambda:True,self.memory)
        path=self.root/'ipc'/('01'*16+'.event');path.write_text(json.dumps(self.event()),encoding='utf-8')
        time.sleep(.01);request_memory_action(self.root,'undo','','')
        log.tick();self.assertEqual(len(read_memories(self.root)),1)
        log.tick();self.assertEqual(read_memories(self.root),[])
    def test_undo_command_does_not_target_learning_after_its_timestamp(self):
        cutoff=time.time()
        self.memory.accept(validate_event(self.event(1)),created_at=cutoff-1)
        self.memory.accept(validate_event(self.event(2,selected='音',position=1)),created_at=cutoff+1)
        self.assertTrue(self.memory.manage('undo','','',cutoff=cutoff))
        rows=read_memories(self.root);self.assertEqual([r[1] for r in rows],['音'])
    def test_undo_restores_previous_choice_and_keeps_event_deduplication(self):
        self.accept(n=1);before=self.memory.snapshot()
        self.accept(n=2,selected='音',position=1)
        self.assertTrue(self.memory.manage('undo','',''))
        self.assertEqual(self.memory.snapshot(),before)
        self.assertFalse(self.accept(n=2,selected='音',position=1))
    def test_ordinary_space_selection_is_provisional_until_repeated(self):
        self.accept(n=1,selected='应',position=2)
        self.accept(n=2,selected='音',position=1,explicit=False)
        self.assertIn('yin\t应\t',self.memory.snapshot().splitlines()[1])
        self.accept(n=3,selected='音',position=1,explicit=False)
        self.assertIn('yin\t音\t',self.memory.snapshot().splitlines()[1])
    def test_undo_first_learning_removes_only_that_record(self):
        self.accept();self.assertTrue(self.memory.manage('undo','',''))
        self.assertEqual(read_memories(self.root),[])
        self.assertFalse(self.memory.manage('undo','',''))
    def test_pin_can_confirm_a_visible_candidate_before_learning_it(self):
        self.memory.manage('pin','yin','音')
        self.assertIn('yin\t音\t',self.memory.snapshot().splitlines()[1])
        self.assertEqual(read_memories(self.root)[0][-1],2)
    def test_clear_does_not_allow_undo_to_resurrect_cleared_memory(self):
        self.accept();(self.root/'clear-memory.signal').write_text('')
        self.memory.tick();self.assertFalse(self.memory.manage('undo','',''))
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)
        (self.root/'ipc').mkdir()
        lex=self.root/'lexicon.tsv'
        lex.write_text('yin\t音\t10\nying\t应\t10\nlan\t蓝\t10\nlang\t狼\t10\nwo\t我\t10\nxiang\t想\t10\nbeijing\t北京\t10\tbei jing\n',encoding='utf-8')
        self.lexicon=Lexicon(lex);self.enabled=True
        self.memory=Preferences(self.root,self.lexicon,lambda:self.enabled)
    def tearDown(self):self.temp.cleanup()
    def test_latest_correction_beats_repeated_wrong_choice(self):
        for n in range(1,21):self.accept(n=n)
        self.accept(n=21,selected='音',position=1)
        self.assertIn('yin\t音\t1\tyin',self.memory.snapshot().splitlines()[1])
    def test_settings_commands_publish_and_read_priority(self):
        self.accept();request_memory_action(self.root,'pin','yin','应');self.memory.tick()
        self.assertEqual(read_memories(self.root)[0][-1],2)
        request_memory_action(self.root,'forget','yin','应');self.memory.tick()
        self.assertEqual(read_memories(self.root),[])
    def test_pin_unpin_forget_and_queued_old_event(self):
        self.accept();self.memory.manage('pin','yin','应')
        self.accept(n=2,selected='音',position=1)
        self.assertIn('yin\t应\t',self.memory.snapshot().splitlines()[1])
        self.memory.manage('unpin','yin','应')
        self.assertIn('yin\t音\t',self.memory.snapshot().splitlines()[1])
        cutoff=time.time()
        self.memory.manage('forget','yin','音',cutoff=cutoff)
        self.memory.accept(validate_event(self.event(3,selected='音',position=1)),created_at=cutoff-1)
        self.assertNotIn('\t音\t',self.memory.snapshot())
        self.memory.accept(validate_event(self.event(4,selected='音',position=1)),created_at=cutoff+1)
        self.assertIn('yin\t音\t',self.memory.snapshot().splitlines()[1])
    def event(self,n=1,**changes):
        value={'session':'ab'*16,'event_id':f'{n:032x}','sequence':n,'action':'commit','input':'yin','selected':'应','source':'rime','position':2,'candidates':['音','应'],'sensitive':False}
        value.update(changes);return value
    def accept(self,**changes):return self.memory.accept(validate_event(self.event(**changes)))
    def test_commit_persists_and_restart_reconstructs_projection(self):
        self.assertTrue(self.accept())
        self.assertIn('yin\t应\t1\tying',self.memory.snapshot())
        restarted=Preferences(self.root,self.lexicon,lambda:True)
        self.assertEqual(restarted.snapshot(),self.memory.snapshot())
        self.assertIn('yin\t应\t1\tying',(self.root/'preferences.tsv').read_text('utf-8'))
    def test_umlaut_alias_choice_keeps_canonical_memory_after_restart(self):
        extra=self.root/'umlaut.tsv';extra.write_text('zhanlve\t战略\t10\tzhan lve\n',encoding='utf-8')
        self.lexicon.add_file(extra)
        self.assertTrue(self.accept(input='zhanlue',selected='战略',candidates=['战略'],position=1))
        self.assertIn('zhanlue\t战略\t1\tzhan lve',self.memory.snapshot())
        restarted=Preferences(self.root,self.lexicon,lambda:True)
        self.assertEqual(restarted.snapshot(),self.memory.snapshot())
    def test_duplicate_event_and_duplicate_session_sequence_learn_once(self):
        self.assertTrue(self.accept());self.assertFalse(self.accept())
        self.assertFalse(self.accept(event_id='ff'*16))
        self.assertTrue(self.accept(n=2))
        self.assertIn('yin\t应\t2\tying',self.memory.snapshot())
    def test_only_explicit_chinese_candidate_choices_learn(self):
        for n,changes in enumerate(({'action':'cancel'},{'action':'input'},{'source':'raw_enter','selected':'yin'},{'position':0},{'selected':'狼'},{'source':'unknown'},{'selected':'应啊'}),1):
            self.accept(n=n,**changes)
        self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n')
        self.assertIsNone(validate_event(self.event(sensitive=True)))
    def test_disabled_learning_and_clear(self):
        self.enabled=False;self.accept();self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n')
        self.enabled=True;self.accept(n=2)
        (self.root/'clear-memory.signal').write_text('')
        self.memory.tick();self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n')
        self.assertFalse((self.root/'clear-memory.signal').exists())
    def test_old_broad_rule_memory_is_filtered_on_restart(self):
        import sqlite3
        with sqlite3.connect(self.root/'preferences.sqlite3') as db:
            db.execute("INSERT INTO preferences VALUES ('lan','狼',50,'lang',1)")
        db.close()
        restarted=Preferences(self.root,self.lexicon,lambda:True)
        self.assertNotIn('狼',restarted.snapshot())
    def test_mixed_initial_spelling_retains_canonical_pronunciation(self):
        self.accept(input='wxiangqubeijin',selected='我想去北京')
        self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n') # unknown 去 cannot be inferred
        self.accept(n=2,input='wxiangbeijin',selected='我想北京',candidates=['我想北京'],position=1)
        self.assertIn('wo xiang bei jing',self.memory.snapshot())
    def test_concurrent_producers_and_atomic_projection_readers(self):
        def write(n):return self.accept(n=n)
        with ThreadPoolExecutor(max_workers=4) as pool:
            self.assertTrue(all(pool.map(write,range(1,21))))
        self.assertIn('yin\t应\t20\tying',self.memory.snapshot())
    def test_two_connections_serialize_updates_without_lost_counts(self):
        second=Preferences(self.root,self.lexicon,lambda:True)
        def write(n):return (self.memory if n%2 else second).accept(validate_event(self.event(n)))
        with ThreadPoolExecutor(max_workers=4) as pool:self.assertTrue(all(pool.map(write,range(1,21))))
        self.assertIn('yin\t应\t20\tying',self.memory.snapshot())
    def test_failed_log_write_does_not_consume_event_or_learn_twice(self):
        from unittest.mock import patch
        log=ActivityLog(self.root,lambda:True,self.memory)
        path=self.root/'ipc'/('01'*16+'.event');path.write_text(json.dumps(self.event()),encoding='utf-8')
        with patch.object(log,'_append',side_effect=OSError('busy')):self.assertEqual(log.tick(),0)
        self.assertTrue(path.exists());self.assertEqual(self.memory.snapshot(),'# in-ing-v3\n')
        self.assertEqual(log.tick(),1);self.assertIn('yin\t应\t1\tying',self.memory.snapshot())
    def test_repeated_projection_failure_never_duplicates_raw_event(self):
        from unittest.mock import patch
        log=ActivityLog(self.root,lambda:True,self.memory)
        path=self.root/'ipc'/('01'*16+'.event');path.write_text(json.dumps(self.event()),encoding='utf-8')
        with patch.object(self.memory,'_publish',side_effect=PermissionError('reader')):
            for _ in range(3):log.tick()
        # A new consumer reconstructs idempotence from the retained raw log.
        log=ActivityLog(self.root,lambda:True,self.memory)
        self.assertEqual(log.tick(),0);self.assertFalse(path.exists())
        records=(self.root/'logs/activity.jsonl').read_text('utf-8').splitlines()
        self.assertEqual(len(records),1);self.assertIn('yin\t应\t1\tying',self.memory.snapshot())
    def test_logging_and_learning_switches_are_independent_and_exportable(self):
        log=ActivityLog(self.root,lambda:False,self.memory)
        path=self.root/'ipc'/('01'*16+'.event');path.write_text(json.dumps(self.event()),encoding='utf-8')
        self.assertEqual(log.tick(),0);self.assertIn('yin\t应\t1\tying',self.memory.snapshot())
        self.enabled=False;log=ActivityLog(self.root,lambda:True,self.memory)
        path.write_text(json.dumps(self.event(2)),encoding='utf-8');self.assertEqual(log.tick(),1)
        path.write_text(json.dumps(self.event(2)),encoding='utf-8');self.assertEqual(log.tick(),0)
        export_logs(self.root,self.root/'out.csv');export_logs(self.root,self.root/'out.jsonl')
        self.assertIn('event_id',(self.root/'out.csv').read_text('utf-8-sig'))
        record=json.loads((self.root/'out.jsonl').read_text('utf-8'))
        self.assertEqual(record['position'],2);self.assertIn('timestamp',record)

if __name__=='__main__':unittest.main()
