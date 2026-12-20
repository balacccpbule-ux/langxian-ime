import tempfile
import unittest
from pathlib import Path
from agent.secrets import save_key,read_key,secure_directory
from unittest.mock import patch
import subprocess
import os

from agent import secrets

class SecretTests(unittest.TestCase):
    def environment(self, base):
        return patch.dict(os.environ, {'USERPROFILE':str(base/'profile'), 'LOCALAPPDATA':str(base/'local')})

    def test_default_save_is_shared_across_packaged_and_login_contexts(self):
        with tempfile.TemporaryDirectory() as temp:
            base=Path(temp)
            with self.environment(base):
                save_key('sk-synthetic-shared-key')
                with patch.dict(os.environ, {'LOCALAPPDATA':str(base/'other-appdata')}):
                    self.assertEqual(read_key(),'sk-synthetic-shared-key')
                self.assertTrue((base/'profile/.langxian-ime/secrets/deepseek-key.dpapi').exists())

    def test_migrates_protected_bytes_from_legacy_local_storage(self):
        with tempfile.TemporaryDirectory() as temp:
            base=Path(temp)
            with self.environment(base):
                old=base/'local/LangXianIME'
                save_key('sk-synthetic-legacy-key',old)
                blob=(old/'secrets/deepseek-key.dpapi').read_bytes()
                self.assertEqual(read_key(),'sk-synthetic-legacy-key')
                target=base/'profile/.langxian-ime/secrets/deepseek-key.dpapi'
                self.assertTrue(target.exists(),'migrate out of virtualized AppData')
                self.assertEqual(target.read_bytes(),blob)
                self.assertEqual((old/'secrets/deepseek-key.dpapi').read_bytes(),blob)

    def test_stays_within_own_legacy_data_directory(self):
        with tempfile.TemporaryDirectory() as temp:
            base=Path(temp)
            with self.environment(base):
                other=base/'local/Packages/OtherApp/LocalCache/Local/LangXianIME'
                save_key('synthetic-only-for-isolation',other)
                self.assertIsNone(read_key())

    def test_explicit_new_key_wins_over_legacy_key(self):
        with tempfile.TemporaryDirectory() as temp:
            base=Path(temp)
            with self.environment(base):
                save_key('sk-synthetic-old-key',base/'local/LangXianIME')
                save_key('sk-synthetic-new-key')
                self.assertEqual(read_key(),'sk-synthetic-new-key')
                self.assertEqual(read_key(base/'local/LangXianIME'),'sk-synthetic-old-key')

    def test_invalid_canonical_key_is_not_replaced_by_an_old_key(self):
        with tempfile.TemporaryDirectory() as temp:
            base=Path(temp)
            with self.environment(base):
                save_key('sk-synthetic-old-key',base/'local/LangXianIME')
                target=base/'profile/.langxian-ime/secrets/deepseek-key.dpapi'
                target.parent.mkdir(parents=True);target.write_text('not-hex')
                with self.assertRaises((RuntimeError,ValueError)):read_key()
                self.assertEqual(target.read_text(),'not-hex')

    def test_invalid_legacy_key_is_unreadable_not_missing_and_is_not_migrated(self):
        with tempfile.TemporaryDirectory() as temp:
            base=Path(temp)
            with self.environment(base):
                source=base/'local/LangXianIME/secrets/deepseek-key.dpapi'
                source.parent.mkdir(parents=True);source.write_text('not-hex')
                with self.assertRaises((RuntimeError,ValueError)):read_key()
                self.assertFalse((base/'profile/.langxian-ime/secrets/deepseek-key.dpapi').exists())

    def test_migration_does_not_overwrite_a_key_saved_during_publication(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);old=root/'old';new=root/'new'
            save_key('sk-synthetic-old-key',old)
            blob=secrets.key_path(old).read_bytes()
            rename=os.rename
            def competing_save(source,target):
                save_key('sk-synthetic-concurrent-new-key',new)
                return rename(source,target)
            with patch('agent.secrets.os.rename',side_effect=competing_save):
                secrets._write_protected(secrets.key_path(new),blob,replace=False)
            self.assertEqual(read_key(new),'sk-synthetic-concurrent-new-key')
            self.assertEqual(list((new/'secrets').glob('*.tmp')),[])

    def test_only_explicit_ipc_directory_gets_low_integrity(self):
        with tempfile.TemporaryDirectory() as temp, patch('agent.secrets.subprocess.run') as run:
            run.return_value=subprocess.CompletedProcess([],0,'"test","S-1-5-21-123-456-789-1001"')
            secure_directory(Path(temp)/'secrets')
            self.assertFalse(any('/setintegritylevel' in c.args[0] for c in run.call_args_list))
            run.reset_mock()
            secure_directory(Path(temp)/'ipc',low_integrity=True)
            self.assertIn('/setintegritylevel',run.call_args_list[-1].args[0])
            self.assertEqual(run.call_args_list[-1].args[0][-1],'(OI)(CI)L')

    def test_dpapi_round_trip_without_plaintext_on_disk(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);synthetic="sk-synthetic-validation-only-123456789"
            self.assertIsNone(read_key(root));save_key(synthetic,root)
            self.assertEqual(read_key(root),synthetic)
            protected=(root/"secrets"/"deepseek-key.dpapi").read_text()
            self.assertNotIn(synthetic,protected)
            self.assertNotIn(synthetic.encode("utf-16le").hex(),protected)
