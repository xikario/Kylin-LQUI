#!/usr/bin/env python3
"""Explicit Rime preference edits must preserve unrelated config and user data."""
import base64
import importlib.util
import json
import os
import subprocess
import sys
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import yaml

spec=importlib.util.spec_from_file_location('manager',Path(__file__).resolve().parents[1]/'manage.py')
manager=importlib.util.module_from_spec(spec);spec.loader.exec_module(manager)

class PreferencesTest(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix='rime-preferences-')
        self.root=Path(self.temp.name);self.file=self.root/'fcitx/rime/default.custom.yaml'
        self.file.parent.mkdir(parents=True)
    def tearDown(self):self.temp.cleanup()
    def test_transaction_validates_both_rime_files_before_writing(self):
        from unittest.mock import patch
        self.file.write_text('patch:\n  menu/page_size: 6\n')
        pinyin=self.file.with_name('rime_ice.custom.yaml');pinyin.write_text('patch: [broken')
        before=self.file.read_bytes()
        with self.assertRaises(Exception):manager.apply_settings_transaction({'pageSize':9,'pinyin':True,'appearance':'[General]\nfontSize=19\n'},self.root)
        self.assertEqual(self.file.read_bytes(),before);self.assertFalse((self.root/'fcitx/liquid-panel.conf').exists())
    def test_transaction_rolls_back_earlier_files_on_commit_error(self):
        from unittest.mock import patch
        self.file.write_text('patch:\n  menu/page_size: 6\n')
        pinyin=self.file.with_name('rime_ice.custom.yaml');pinyin.write_text('patch: {}\n')
        original={p:p.read_bytes() for p in (self.file,pinyin)};atomic=manager._atomic_bytes;failed=[]
        def inject(path,value):
            if Path(path)==self.root/'fcitx/liquid-panel.conf' and not failed:
                failed.append(True);raise OSError('injected disk failure')
            return atomic(path,value)
        with patch.object(manager,'_atomic_bytes',side_effect=inject):
            with self.assertRaises(OSError):manager.apply_settings_transaction({'pageSize':9,'pinyin':True,'appearance':'[General]\nfontSize=19\n'},self.root)
        for path,value in original.items():self.assertEqual(path.read_bytes(),value)
        self.assertFalse((self.root/'fcitx/.liquid-settings-transaction.json').exists())
    def test_preserves_other_keys_and_comments(self):
        original='# 我的方案\npatch:\n  menu/page_size: 6 # count\n  schema_list:\n    - schema: rime_ice\n  ascii_composer/good_old_caps_lock: true\n'
        self.file.write_text(original)
        manager.set_rime_page_size(9,self.root)
        self.assertEqual(self.file.read_text(),original.replace('6 # count','9 # count'))
        backups=list((self.file.parent/'liquid-settings-backups').glob('*.yaml'))
        self.assertEqual(len(backups),1);self.assertEqual(backups[0].read_text(),original)
    def test_nested_menu(self):
        self.file.write_text('patch:\n  menu:\n    page_size: 6\n    alternative_select_keys: ABC\n  schema_list: [{schema: rime_ice}]\n')
        manager.set_rime_page_size(4,self.root)
        patch=yaml.safe_load(self.file.read_text())['patch']
        self.assertEqual(patch['menu']['page_size'],4);self.assertEqual(patch['menu/page_size'],4)
        self.assertEqual(patch['menu']['alternative_select_keys'],'ABC')
    def test_no_change_does_not_rewrite(self):
        text='patch:\n  menu/page_size: 6\n';self.file.write_text(text)
        before=self.file.stat().st_mtime_ns;manager.set_rime_page_size(6,self.root)
        self.assertEqual(self.file.stat().st_mtime_ns,before)
    def test_new_config(self):
        manager.set_rime_page_size(6,self.root)
        self.assertEqual(yaml.safe_load(self.file.read_text())['patch']['menu/page_size'],6)
    def test_invalid_input_keeps_original(self):
        for text in ['- not-a-mapping\n','patch: [existing, ordered, patches]\n','patch:\n  menu: invalid\n','patch: [broken']:
            self.file.write_text(text)
            with self.assertRaises((ValueError,yaml.YAMLError)):manager.set_rime_page_size(8,self.root)
            self.assertEqual(self.file.read_text(),text)
    def test_invalid_count(self):
        for count in [0,11,-1,'invalid']:
            with self.assertRaises(ValueError):manager.set_rime_page_size(count,self.root)
            self.assertFalse(self.file.exists())
    def test_user_database_untouched(self):
        db=self.file.parent/'rime_ice.userdb';db.mkdir();p=db/'example';p.write_bytes(b'private-user-data')
        manager.set_rime_page_size(9,self.root);self.assertEqual(p.read_bytes(),b'private-user-data')
    def test_pinyin_preserves_compatibility(self):
        target=self.file.parent/'rime_ice.custom.yaml'
        original={'patch':{'translator/always_show_comments':False,'translator/comment_format':['xform/.+//'],'engine/processors':['ascii_composer','speller'],'engine/filters':['simplifier@emoji','simplifier@traditionalize']}}
        target.write_text(yaml.safe_dump(original))
        self.assertTrue(manager.set_rime_pinyin(True,self.root))
        patch=yaml.safe_load(target.read_text())['patch']
        self.assertTrue(patch['translator/always_show_comments'])
        self.assertEqual(patch['translator/comment_format'],['xform/^/［/','xform/$/］/'])
        self.assertEqual(patch['engine/processors'],original['patch']['engine/processors'])
        self.assertEqual(patch['engine/filters'],original['patch']['engine/filters'])
        before=target.read_bytes();self.assertFalse(manager.set_rime_pinyin(True,self.root));self.assertEqual(target.read_bytes(),before)
        self.assertTrue(manager.set_rime_pinyin(False,self.root))
        self.assertFalse(yaml.safe_load(target.read_text())['patch']['translator/always_show_comments'])
    def test_invalid_pinyin_config_unchanged(self):
        target=self.file.parent/'rime_ice.custom.yaml';text='patch: [ordered, patches]\n';target.write_text(text)
        with self.assertRaises(ValueError):manager.set_rime_pinyin(True,self.root)
        self.assertEqual(target.read_text(),text)

    def test_nested_other_page_size_does_not_replace_the_wrong_key(self):
        self.file.write_text('patch:\n  other:\n    menu/page_size: 6\n')
        manager.set_rime_page_size(9,self.root);data=yaml.safe_load(self.file.read_text())
        self.assertEqual(data['patch']['other']['menu/page_size'],6);self.assertEqual(data['patch']['menu/page_size'],9)
    def test_transaction_keeps_durable_original_backups(self):
        self.file.write_text('patch:\n  menu/page_size: 6\n');before=self.file.read_bytes()
        manager.apply_settings_transaction({'pageSize':9,'pinyin':True,'appearance':'[General]\nfontSize=19\n'},self.root)
        backups=list((self.root/'fcitx/liquid-settings-backups').glob('*/rime/default.custom.yaml'))
        self.assertEqual(len(backups),1);self.assertEqual(backups[0].read_bytes(),before)
    def test_recovery_cannot_acquire_another_process_save_lock(self):
        import fcntl
        lock_path=self.root/'fcitx/.liquid-settings.lock'
        with lock_path.open('a') as lock:
            fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
            with self.assertRaises(BlockingIOError):manager.recover_settings_transaction(self.root)

    def test_startup_config_creation_uses_the_same_save_lock(self):
        import fcntl
        from unittest.mock import patch
        with (self.root/'fcitx/.liquid-settings.lock').open('a') as lock:
            fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
            with patch.object(manager,'CONFIG_HOME',self.root),self.assertRaises(BlockingIOError):manager.ensure_config()

    def save(self, **overrides):
        payload={'pageSize': 9, 'pinyin': True, 'appearance': '[General]\nfontSize=19\n'}
        return manager.apply_settings_transaction(dict(payload, **overrides), self.root)

    def test_sort_modes_preserve_unrelated_patch(self):
        target = self.file.with_name('rime_ice.custom.yaml')
        target.write_text('patch:\n  translator: {dictionary: rime_ice, enable_user_dict: false}\n'
                          '  engine/filters: [uniquifier]\n  translator/encode_commit_history: false\n')
        for mode, expected in [('smart', (True, True, True)), ('frequency', (True, False, False)),
                               ('fixed', (False, False, False))]:
            with self.subTest(mode=mode):
                self.assertTrue(self.save(sortMode=mode)['changed'])
                patch_data = yaml.safe_load(target.read_text())['patch']
                self.assertEqual(tuple(patch_data['translator/'+key] for key in (
                    'enable_user_dict', 'contextual_suggestions', 'encode_commit_history')), expected)
                self.assertEqual(patch_data['translator']['enable_user_dict'], expected[0])
                self.assertEqual(patch_data['translator']['dictionary'], 'rime_ice')
                self.assertEqual(patch_data['engine/filters'], ['uniquifier'])
                self.assertEqual(manager.read_rime_ordering(self.root), {'sortMode': mode, 'pinnedRules': ''})

    def test_pin_rules_round_trip_and_clear(self):
        root = self.root/'fcitx'
        schema = self.file.with_name('rime_ice.custom.yaml')
        translators = ['punct_translator', 'table_translator@custom_phrase', 'script_translator']
        schema.write_text(yaml.safe_dump({'patch': {'engine/translators': translators, 'engine/filters': ['uniquifier']}}))
        custom_phrase = schema.with_name('custom_phrase.txt')
        custom_phrase.write_bytes(b'user table, do not touch')
        self.assertTrue(self.save(pinnedRules='# comment\r\nyouxi=游戏 ， 有戏 # ordered\n\ngongyuan:公园, 公元\nni\t你 妮\nyouxi=游戏 游嬉')['changed'])
        table = root/manager.PINNED_FILE
        self.assertIn('#@/db_name\tliquid_pinned.txt\n#@/db_type\ttabledb', table.read_text())
        self.assertIn('游戏\tyouxi\t10000\n有戏\tyouxi\t9999\n游嬉\tyouxi\t9998\n', table.read_text())
        patch_data = yaml.safe_load(schema.read_text())['patch']
        self.assertEqual(patch_data['engine/translators'], translators[:1] + [manager.PINNED_TRANSLATOR] + translators[1:])
        self.assertEqual(patch_data['liquid_pinned'], {'dictionary': '', 'user_dict': 'liquid_pinned', 'db_class': 'stabledb',
                                                     'initial_quality': 200, 'enable_sentence': False, 'enable_completion': False})
        state = manager.read_rime_ordering(self.root)
        self.assertEqual(state, {'sortMode': 'smart', 'pinnedRules': 'youxi=游戏 有戏 游嬉\ngongyuan=公园 公元\nni=你 妮'})
        cli = subprocess.check_output([sys.executable, '-B', manager.__file__, 'rime-ordering'],
                                      env=dict(os.environ, XDG_CONFIG_HOME=str(self.root)))
        self.assertEqual(json.loads(cli), state)
        self.assertFalse(self.save(pinnedRules=state['pinnedRules'])['changed'])
        self.assertFalse(self.save()['changed']) # Legacy payload must not change ordering or pins.
        self.assertTrue(self.save(pinnedRules='\n# clear\n')['changed'])
        self.assertFalse(table.exists())
        patch_data = yaml.safe_load(schema.read_text())['patch']
        self.assertEqual(patch_data['engine/translators'], translators)
        self.assertEqual(patch_data['engine/filters'], ['uniquifier'])
        self.assertNotIn('liquid_pinned', patch_data)
        self.assertEqual(custom_phrase.read_bytes(), b'user table, do not touch')

    def test_pin_rules_inherit_schema_translators(self):
        self.file.with_name('rime_ice.schema.yaml').write_text(
            'engine: {translators: [script_translator, table_translator@custom_phrase, punct_translator]}\n'
            'pin_cand:\n  - d\t的\n')
        custom = self.file.with_name('rime_ice.custom.yaml')
        self.save(pinnedRules='youxi=游戏 有戏')
        patch_data = yaml.safe_load(custom.read_text())['patch']
        self.assertNotIn('engine/translators', patch_data)
        self.assertEqual(patch_data['engine/translators/@before 1'], manager.PINNED_TRANSLATOR)
        self.save(pinnedRules='')
        self.assertNotIn('engine/translators/@before 1', yaml.safe_load(custom.read_text())['patch'])

    def test_invalid_sort_and_rules_leave_files_untouched(self):
        self.file.with_name('rime_ice.custom.yaml').write_text('patch:\n  engine/translators: [script_translator]\n')
        self.save(pinnedRules='youxi=游戏 有戏')
        root = self.root/'fcitx'
        paths = [root/name for name in (*manager.SETTINGS_FILES, manager.PINNED_FILE)]
        original = [(path.read_bytes(), path.stat().st_mtime_ns) for path in paths]
        for value in ['youxi', '=游戏', 'youxi=', 'youxi=游戏,,有戏', 'youxi=游戏\t有戏',
                      'youxi=游戏\x00', '# comment\x1f', 'a'*65537, None]:
            with self.subTest(value=repr(value)[:80]), self.assertRaisesRegex(ValueError, '置顶规则'):
                self.save(pinnedRules=value)
        with self.assertRaisesRegex(ValueError, '候选排序模式'):
            self.save(sortMode='invalid')
        self.assertEqual([(path.read_bytes(), path.stat().st_mtime_ns) for path in paths], original)
        self.assertFalse((root/'.liquid-settings-transaction.json').exists())

    def test_four_file_transaction_rolls_back_even_after_deleting_table(self):
        self.file.with_name('rime_ice.custom.yaml').write_text('patch:\n  engine/translators: [script_translator]\n')
        self.save(sortMode='smart', pinnedRules='youxi=游戏 有戏')
        root = self.root/'fcitx'
        names = (*manager.SETTINGS_FILES, manager.PINNED_FILE)
        original = [(root/name).read_bytes() for name in names]
        atomic = manager._atomic_bytes
        journal = root/'.liquid-settings-transaction.json'

        def inject(path, value):
            atomic(path, value)
            if path == root/manager.PINNED_FILE and value is None:
                record = json.loads(journal.read_text())
                self.assertEqual(set(record), set(names))
                self.assertIsNone(record[manager.PINNED_FILE]['after'])
                raise OSError('injected failure after deleting the table')

        with patch.object(manager, '_atomic_bytes', side_effect=inject), self.assertRaises(OSError):
            self.save(sortMode='frequency', pinnedRules='', pageSize=7, appearance='[General]\nfontSize=18\n')
        self.assertEqual([(root/name).read_bytes() for name in names], original)
        self.assertFalse(journal.exists())
        self.assertIn(original[-1], [p.read_bytes() for p in (root/'liquid-settings-backups').glob('*/'+manager.PINNED_FILE)])

    def test_legacy_three_file_journal_recovery(self):
        root = self.root/'fcitx'
        names = manager.SETTINGS_FILES
        def encoded(value):
            return base64.b64encode(value).decode()
        record = {name: {'before': encoded(b'old') if name != 'liquid-panel.conf' else None,
                         'after': encoded(b'partial save')} for name in names}
        for name in (*names, manager.PINNED_FILE):
            (root/name).write_bytes(b'partial save')
        journal = root/'.liquid-settings-transaction.json'
        journal.write_text(json.dumps(record))
        manager.recover_settings_transaction(self.root)
        self.assertEqual((root/names[0]).read_bytes(), b'old')
        self.assertEqual((root/names[1]).read_bytes(), b'old')
        self.assertFalse((root/names[2]).exists())
        self.assertFalse(journal.exists())
        self.assertEqual((root/manager.PINNED_FILE).read_bytes(), b'partial save')

if __name__=='__main__':unittest.main()
