import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from agent import main
from agent.secrets import save_key


class StartupDiagnosticsTests(unittest.TestCase):
    def test_default_diagnostic_uses_the_shared_key_not_the_ipc_root(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);ipc=root/'runtime';ipc.mkdir();keys=root/'shared'
            with patch('agent.secrets.default_key_root',return_value=keys):
                save_key('sk-synthetic-shared-diagnostic-key')
                main.write_startup_diagnostic(ipc)
            report=json.loads((ipc/'agent-startup.json').read_text())
            self.assertEqual(report['key_state'],'readable')
            self.assertIn('shared',report['key_file'])
            self.assertIn('runtime',report['physical_root'])
            self.assertNotIn('sk-synthetic',json.dumps(report))

    def test_records_current_process_and_distinguishes_missing_unreadable_key(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            self.assertTrue(hasattr(main,'write_startup_diagnostic'),'agent needs startup state tied to the running PID')
            main.write_startup_diagnostic(root,key_root=root)
            report=json.loads((root/'agent-startup.json').read_text())
            self.assertEqual(report['pid'],os.getpid())
            self.assertEqual(report['root'],str(root.resolve()))
            self.assertEqual(report['key_state'],'missing')
            secret='sk-synthetic-startup-test-not-a-real-key'
            save_key(secret,root)
            main.write_startup_diagnostic(root,key_root=root)
            content=(root/'agent-startup.json').read_text()
            self.assertEqual(json.loads(content)['key_state'],'readable')
            self.assertNotIn(secret,content)
            (root/'secrets'/'deepseek-key.dpapi').write_text('not-hex')
            main.write_startup_diagnostic(root,key_root=root)
            self.assertEqual(json.loads((root/'agent-startup.json').read_text())['key_state'],'unreadable')
