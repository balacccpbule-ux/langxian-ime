import importlib
from contextlib import closing
import importlib.util
import json
import os
import sqlite3
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

SCHEMA='''CREATE TABLE preferences(input TEXT,text TEXT,count INTEGER,reading TEXT,last REAL,PRIMARY KEY(input,text));
CREATE TABLE pins(input TEXT PRIMARY KEY,text TEXT);
CREATE TABLE forgotten(input TEXT,text TEXT,before REAL,PRIMARY KEY(input,text));
CREATE TABLE seen(id TEXT PRIMARY KEY,session TEXT,sequence INTEGER,time REAL,UNIQUE(session,sequence));'''

class DataMigrationTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.base=Path(self.temp.name)
        self.a=self.base/'native';self.b=self.base/'cache';self.dest=self.base/'shared'
        for p in (self.a,self.b,self.dest):p.mkdir()
    def tearDown(self):self.temp.cleanup()
    def module(self):
        self.assertIsNotNone(importlib.util.find_spec('agent.data_migration'),'data migration must exist')
        return importlib.import_module('agent.data_migration')
    def db(self,root,rows):
        with closing(sqlite3.connect(root/'preferences.sqlite3')) as db, db:
            db.executescript(SCHEMA);db.executemany('INSERT INTO preferences VALUES (?,?,?,?,?)',rows)
    def rows(self):
        with closing(sqlite3.connect(self.dest/'preferences.sqlite3')) as db, db:return list(db.execute('select * from preferences order by input,text'))
    def test_root_is_independent_of_appdata_redirection(self):
        from agent.secrets import default_root
        with patch.dict(os.environ,USERPROFILE=str(self.base),LOCALAPPDATA=str(self.a)):
            first=default_root()
            with patch.dict(os.environ,LOCALAPPDATA=str(self.b)):self.assertEqual(default_root(),first)
            self.assertEqual(first,self.base/'.langxian-ime')
    def test_merges_union_latest_and_max_count_without_touching_sources(self):
        self.db(self.a,[('yin','音',4,'yin',200),('a','啊',1,'a',150)])
        self.db(self.b,[('yin','音',10,'yin',100),('xing','行',3,'xing',80)])
        original=(self.a/'preferences.sqlite3').read_bytes()
        report=self.module().migrate(self.dest,[self.a,self.b])
        self.assertEqual(len(self.rows()),3)
        self.assertIn(('yin','音',10,'yin',200.0),self.rows())
        self.assertEqual((self.a/'preferences.sqlite3').read_bytes(),original)
        self.assertTrue(Path(report['backup']).is_dir())
        self.module().migrate(self.dest,[self.a,self.b]);self.assertEqual(len(self.rows()),3)
    def test_forgotten_choice_is_not_resurrected_and_pins_survive(self):
        self.db(self.a,[('yin','音',3,'yin',200)])
        self.db(self.b,[('yin','应',8,'ying',100)])
        with closing(sqlite3.connect(self.a/'preferences.sqlite3')) as db, db:
            db.execute("insert into forgotten values ('yin','应',150)");db.execute("insert into pins values ('yin','音')")
        self.module().migrate(self.dest,[self.a,self.b])
        self.assertEqual(len(self.rows()),1)
        with closing(sqlite3.connect(self.dest/'preferences.sqlite3')) as db, db:self.assertEqual(db.execute('select * from pins').fetchall(),[('yin','音')])
    def test_vocabulary_union_settings_and_conflicting_files_are_preserved(self):
        (self.a/'user.tsv').write_text('langxian\t狼筅\n',encoding='utf-8')
        (self.b/'user.tsv').write_text('zhanlue\t战略\nlangxian\t狼筅\n',encoding='utf-8')
        (self.dest/'settings.json').write_text('{"delay_ms":600}')
        (self.a/'settings.json').write_text('{"delay_ms":450}')
        for root,value in ((self.a,'new'),(self.b,'old')):
            (root/'weasel').mkdir();(root/'weasel/user.yaml').write_text(value)
        report=self.module().migrate(self.dest,[self.a,self.b])
        self.assertEqual(set((self.dest/'user.tsv').read_text('utf-8').splitlines()),{'langxian\t狼筅','zhanlue\t战略'})
        self.assertEqual(json.loads((self.dest/'settings.json').read_text())['delay_ms'],600)
        self.assertEqual((self.dest/'weasel/user.yaml').read_text(),'new')
        self.assertEqual((Path(report['backup'])/'source-1/weasel/user.yaml').read_text(),'old')
    def test_corrupt_database_aborts_before_publishing_any_data(self):
        (self.a/'preferences.sqlite3').write_bytes(b'corrupt')
        (self.dest/'user.tsv').write_text('original')
        with self.assertRaises(sqlite3.DatabaseError):self.module().migrate(self.dest,[self.a,self.b])
        self.assertEqual((self.dest/'user.tsv').read_text(),'original')
        self.assertFalse((self.dest/'migration.json').exists())
    def test_pending_learning_and_original_logs_are_preserved(self):
        from agent.preferences import export_logs
        for root in (self.a,self.b):
            (root/'logs').mkdir();(root/'ipc').mkdir()
            (root/'logs/activity.jsonl').write_text(json.dumps({'event_id':'same','selected':'音'}),encoding='utf-8')
        (self.a/'ipc'/('a'*32+'.event')).write_text('pending',encoding='utf-8')
        (self.a/'ipc'/('b'*32+'.req')).write_text('obsolete',encoding='utf-8')
        self.module().migrate(self.dest,[self.a,self.b])
        self.assertEqual((self.dest/'ipc'/('a'*32+'.event')).read_text(),'pending')
        self.assertFalse((self.dest/'ipc'/('b'*32+'.req')).exists())
        self.assertEqual(export_logs(self.dest,self.base/'export.jsonl'),1)
    def test_interrupted_marker_publication_can_retry_without_inflating_counts(self):
        self.db(self.a,[('yin','音',4,'yin',200)])
        module=self.module();replace=os.replace
        def fail_marker(source,target):
            if Path(target).name=='migration.json':raise OSError('interrupted')
            return replace(source,target)
        with patch.object(module.os,'replace',side_effect=fail_marker):
            with self.assertRaises(OSError):module.migrate(self.dest,[self.a])
        self.assertFalse((self.dest/'migration.json').exists())
        module.migrate(self.dest,[self.a])
        self.assertEqual(self.rows(),[('yin','音',4,'yin',200.0)])
