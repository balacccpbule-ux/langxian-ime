import json,sqlite3,tempfile,time,unittest
from pathlib import Path
from agent.diagnostics import collect

class DiagnosticsTests(unittest.TestCase):
    def test_report_is_read_only_and_contains_no_memory_or_key_text(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);(root/'secrets').mkdir();(root/'secrets/deepseek-key.dpapi').write_bytes(b'private-key')
            (root/'status.json').write_text(json.dumps({'updated_at':time.time(),'requests':2,'last_error':'private-input','input':'private-input'}))
            db=sqlite3.connect(root/'preferences.sqlite3')
            for table in ('preferences','pins','forgotten','learning_state','learning_history'):
                db.execute('CREATE TABLE '+table+'(text)');db.execute('INSERT INTO '+table+' VALUES (?)',('private-input',))
            db.commit();db.close()
            before=(root/'preferences.sqlite3').read_bytes();report=collect(root);text=json.dumps(report)
            self.assertTrue(report['broker_live']);self.assertTrue(report['memory']['integrity'])
            self.assertEqual(report['memory']['preferences'],1)
            self.assertNotIn('private-input',text);self.assertNotIn('private-key',text)
            self.assertEqual(before,(root/'preferences.sqlite3').read_bytes())
    def test_missing_and_malformed_status_reports_offline(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            self.assertFalse(collect(root)['broker_live'])
            (root/'status.json').write_text('[]')
            self.assertFalse(collect(root)['broker_live'])
