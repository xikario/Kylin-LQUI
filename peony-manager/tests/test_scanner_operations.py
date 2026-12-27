"""Scanner and copy-path helpers with test-owned files and stubbed host services."""
from pathlib import Path
from subprocess import CompletedProcess
import tempfile
import unittest
from unittest.mock import patch

from app import operations, scanner


class ScannerTests(unittest.TestCase):
    def test_collect_ignores_missing_and_non_plugins_and_deduplicates_symlinks(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            plugin = root / 'libpeony-fixture.so'
            plugin.touch()
            (root / 'duplicate.so').symlink_to(plugin)
            (root / 'broken.so').symlink_to(root / 'missing')
            (root / 'directory.so').mkdir()
            (root / 'ignored.txt').touch()
            self.assertEqual(scanner._collect_so_files([str(root/'missing'), temp, temp]),
                             [(str(plugin), plugin.name)])

    def test_scan_merges_package_and_enablement_and_adds_virtual_entries(self):
        with tempfile.TemporaryDirectory() as temp:
            names = ['libpeony-fixture-a.so', 'libpeony_fixture-b.so', 'libpeony-cli-panel.so']
            files = [Path(temp) / name for name in names]
            for path in files:
                path.touch()
            owners = {str(path): 'fixture-package' for path in files[:2]}
            with patch.object(scanner.paths, 'get_plugin_dirs', return_value=[temp]), \
                 patch.object(scanner.gsettings_store, 'get_disabled_extensions', return_value=[names[0]]) as disabled, \
                 patch.object(scanner.package_store, 'owners_of', return_value=owners), \
                 patch.object(scanner.package_store, 'version_of', return_value='1.2'), \
                 patch('app.cli_settings.read', return_value={'enabled': False}) as cli:
                listed = scanner.scan_plugins()
                self.assertEqual(listed[0].id, 'peony-copy-path')
                self.assertFalse(listed[0].installed)
                by_id = {plugin.id: plugin for plugin in listed}
                self.assertFalse(by_id['peony-fixture-a'].enabled)
                self.assertTrue(by_id['peony-fixture-b'].enabled)
                self.assertEqual(by_id['peony-fixture-b'].version, '1.2')
                self.assertTrue(by_id['peony-cli-panel'].installed)
                self.assertFalse(by_id['peony-cli-panel'].pending_enabled)
                cli.return_value = {'enabled': True}
                disabled.return_value = None
                self.assertIsNone(next(p for p in scanner.scan_plugins() if p.id == 'peony-cli-panel').enabled)
                files[-1].unlink()
                virtual = next(p for p in scanner.scan_plugins() if p.id == 'peony-cli-panel')
                self.assertFalse(virtual.installed)
                self.assertFalse(virtual.enabled)


class OperationsTests(unittest.TestCase):
    def test_target_path_uses_detected_dir_or_multiarch_fallback(self):
        with patch.object(operations.paths, 'get_plugin_dirs', return_value=['/fixture/extensions']) as dirs, \
             patch.object(operations.paths, 'get_arch', return_value='aarch64'):
            self.assertEqual(operations.copy_path_target_path(), '/fixture/extensions/libpeony-copy-path.so')
            dirs.return_value = []
            self.assertEqual(operations.copy_path_target_path(), '/usr/lib/aarch64-linux-gnu/peony-extensions/libpeony-copy-path.so')

    def test_source_selection_and_validation(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            missing = root / 'missing'
            source = root / operations.COPY_PATH_FILE_NAME
            wrong = root / 'wrong.so'
            source.touch()
            wrong.touch()
            with patch.object(operations, 'COPY_PATH_BUILD_CANDIDATES', [str(missing), str(source)]):
                self.assertEqual(operations._find_default_copy_path_source(), str(source))
            with patch.object(operations.subprocess, 'run', return_value=CompletedProcess([], 0, 'text', '')) as inspect:
                self.assertEqual(operations._validate_copy_path_source(str(missing))['code'], 'source-not-found')
                self.assertEqual(operations._validate_copy_path_source(str(wrong))['code'], 'bad-file-name')
                inspect.assert_not_called()
                self.assertEqual(operations._validate_copy_path_source(str(source))['code'], 'not-shared-object')
                inspect.return_value = CompletedProcess([], 0, 'ELF 64-bit shared object', '')
                self.assertTrue(operations._validate_copy_path_source(str(source))['success'])
