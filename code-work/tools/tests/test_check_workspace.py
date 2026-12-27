"""Verify reports missing inputs without throwing on a partial checkout."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('check_workspace', Path(__file__).resolve().parents[1] / 'check_workspace.py')
workspace = importlib.util.module_from_spec(spec)
spec.loader.exec_module(workspace)


class WorkspaceTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.tree = 'code-work/ukui-liquid-desktop'
        self.main = self.root / self.tree
        patcher = patch.multiple(workspace, WORKSPACE=self.root, MAIN=self.main)
        patcher.start()
        self.addCleanup(patcher.stop)
        (self.root / 'framework.py').write_text('pass\n')
        for relative in workspace.ACTIVE:
            if relative != self.tree:
                (self.root / relative).mkdir(parents=True)

    def test_missing_tree(self):
        report = workspace.check()
        self.assertFalse(report['ok'])
        self.assertIn(f'Missing tree: {self.tree}', report['errors'])
        self.assertEqual(report['pythonFiles'], 1)

    def test_missing_components_manifest(self):
        (self.main / 'integration').mkdir(parents=True)
        report = workspace.check()
        self.assertFalse(report['ok'])
        self.assertEqual(report['errors'], [f'Missing manifest: {self.tree}/integration/components.json'])
        (self.main / 'integration/components.json').write_text('{"components": []}')
        self.assertTrue(workspace.check()['ok'])
