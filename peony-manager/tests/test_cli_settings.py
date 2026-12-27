import json
import os
import fcntl
import multiprocessing
import shutil
import subprocess
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch
from app import cli_settings, codex_profile


def _concurrent_preference_update(changes, start):
    start.wait()
    cli_settings.update(changes)


class CliSettingsTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.env = patch.dict(os.environ, {"XDG_CONFIG_HOME": self.directory.name})
        self.env.start()
        self.profile = Path(self.directory.name) / "codex-home" / "peony-cli.config.toml"
        self.profile_override = patch.object(codex_profile, "profile_path", return_value=self.profile)
        self.profile_override.start()

    def tearDown(self):
        self.profile_override.stop()
        self.env.stop()
        self.directory.cleanup()

    def test_default_is_lazy_and_window_bound(self):
        value = cli_settings.read()
        self.assertFalse(value["defaultVisible"])
        self.assertTrue(value["closeWithWindow"])
        self.assertTrue(value["followSystemFont"])
        self.assertEqual(value["fontFamily"], "Sarasa Fixed SC")
        self.assertEqual(value["contentPadding"], 10)
        self.assertEqual(value["model"], "")
        self.assertEqual(value["reasoningEffort"], "")
        self.assertEqual(value["modelArgs"], [])
        self.assertFalse(cli_settings.config_path().exists())
        self.assertFalse(self.profile.exists())

    def test_roundtrip_and_forced_lifecycle(self):
        value = cli_settings.defaults()
        value.update(name='工具 <"中文">', command="codex --profile '有 空格'", enabled=False,
                     defaultVisible=True, closeWithWindow=False)
        cli_settings.save(value)
        loaded = cli_settings.read()
        self.assertEqual(loaded["command"], value["command"])
        self.assertEqual(loaded["name"], value["name"])
        self.assertFalse(loaded["enabled"])
        self.assertFalse(loaded["defaultVisible"])
        self.assertTrue(loaded["closeWithWindow"])
        self.assertEqual(cli_settings.config_path().stat().st_mode & 0o777, 0o600)

    def test_save_and_update_preserve_unknown_json_fields(self):
        cli_settings.save(cli_settings.defaults())
        path = cli_settings.config_path()
        newer = {"nested": [1, {"enabled": True}], "optional": None}
        path.write_text(json.dumps(dict(cli_settings.defaults(), futureOption=newer)), encoding="utf-8")
        cli_settings.save({"fontSize": 15})
        self.assertEqual(json.loads(path.read_text(encoding="utf-8"))["futureOption"], newer)
        cli_settings.update({"widthPercent": 45, "model": "future-model"})
        after = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(after["futureOption"], newer)
        self.assertEqual(after["fontSize"], 15)
        self.assertEqual(after["widthPercent"], 45)

    def test_model_preferences_are_peony_only_and_validated(self):
        value = cli_settings.defaults()
        value.update(model="gpt-6-luna", reasoningEffort="xhigh")
        isolated_codex_home = Path(self.directory.name) / "other-codex-home"
        with patch.dict(os.environ, {"CODEX_HOME": str(isolated_codex_home)}):
            saved = cli_settings.save(value)
        self.assertTrue(self.profile.exists())
        self.assertFalse(isolated_codex_home.exists())
        self.assertEqual(saved["modelArgs"], ["--model", "gpt-6-luna", "--config", 'model_reasoning_effort="xhigh"'])
        self.assertTrue(saved["modelArgsApplicable"])
        self.assertEqual(cli_settings.read()["model"], "gpt-6-luna")
        self.assertEqual(cli_settings.read()["reasoningEffort"], "xhigh")

        custom = dict(saved, command="codex --profile user-choice -m custom-model", model="vendor/custom-model")
        custom = cli_settings.save(custom)
        self.assertFalse(custom["modelArgsApplicable"])
        self.assertEqual(custom["command"], "codex --profile user-choice -m custom-model")
        self.assertEqual(custom["model"], "vendor/custom-model")

        before = cli_settings.config_path().read_bytes()
        for bad in ({"model": "gpt-6-luna; touch /tmp/pwned"}, {"model": "-moverride"},
                    {"reasoningEffort": "xhigh; echo unsafe"}, {"reasoningEffort": "future-level"}):
            with self.assertRaises(ValueError):
                cli_settings.save(dict(cli_settings.defaults(), **bad))
            self.assertEqual(cli_settings.config_path().read_bytes(), before)

    def test_legacy_ui_save_preserves_model_until_explicitly_cleared(self):
        saved = cli_settings.defaults()
        saved.update(model="gpt-6-luna", reasoningEffort="xhigh")
        saved = cli_settings.save(saved)
        old_keys = ("version", "enabled", "name", "menuLabel", "command", "widthPercent", "fontSize",
                    "historyLines", "defaultVisible", "closeWithWindow", "followSystemFont", "fontFamily", "contentPadding")
        old_page = {key: saved[key] for key in old_keys}
        old_page["fontSize"] = 14
        after_old_save = cli_settings.save(old_page)
        self.assertEqual(after_old_save["fontSize"], 14)
        self.assertEqual(after_old_save["model"], "gpt-6-luna")
        self.assertEqual(after_old_save["reasoningEffort"], "xhigh")

        # Codex's profile-backed /model picker is the effective source of truth.
        self.profile.write_text('model = "gpt-6.1-terra" # chosen in /model\n', encoding="utf-8")
        self.assertEqual(cli_settings.read()["model"], "gpt-6.1-terra")
        after_old_save = cli_settings.save(old_page)
        self.assertEqual(after_old_save["model"], "gpt-6.1-terra")
        self.assertIn('model = "gpt-6.1-terra" # chosen in /model', self.profile.read_text(encoding="utf-8"))

        old_page.update(model="", reasoningEffort="")
        cleared = cli_settings.save(old_page)
        self.assertEqual(cleared["model"], "")
        self.assertEqual(cleared["reasoningEffort"], "")
        self.assertNotRegex(self.profile.read_text(encoding="utf-8"), r"(?m)^\s*(?:model|model_reasoning_effort)\s*=")

    def test_profile_creation_migrates_unmodified_legacy_preference(self):
        old = cli_settings.defaults()
        old.update(model="gpt-6-luna", reasoningEffort="xhigh")
        cli_settings._write_unlocked(cli_settings.config_path(), cli_settings.validate(old))

        saved = cli_settings.update({"model": "gpt-6.1-sol"})

        self.assertEqual(saved["model"], "gpt-6.1-sol")
        self.assertEqual(saved["reasoningEffort"], "xhigh")
        self.assertEqual(codex_profile.read_preferences(),
                         {"model": "gpt-6.1-sol", "reasoningEffort": "xhigh"})

    def test_profile_update_preserves_toml_and_only_edits_root_keys(self):
        original = ('# owned by Codex\n'
                    'model = "gpt-6.1-sol" # picker choice\n'
                    'approval_policy = "on-request"\n'
                    '\n[tui]\n'
                    'model = "table-value"\n'
                    '\n[tui.model_availability_nux]\n'
                    'seen = true\n'
                    '\n[[extensions]]\n'
                    'name = "untouched"\n')
        self.profile.parent.mkdir(parents=True)
        self.profile.write_text(original, encoding="utf-8")

        cli_settings.update({"reasoningEffort": "xhigh"})
        updated = self.profile.read_text(encoding="utf-8")
        self.assertIn('model = "gpt-6.1-sol" # picker choice\n', updated)
        self.assertIn('approval_policy = "on-request"\n', updated)
        self.assertIn('model_reasoning_effort = "xhigh"\n', updated)
        self.assertIn('[tui]\nmodel = "table-value"\n', updated)
        self.assertIn('[tui.model_availability_nux]\nseen = true\n', updated)
        self.assertIn('[[extensions]]\nname = "untouched"\n', updated)
        self.assertEqual(cli_settings.read()["model"], "gpt-6.1-sol")

        cli_settings.update({"model": "gpt-6.1-terra"})
        self.assertIn('model = "gpt-6.1-terra" # picker choice\n', self.profile.read_text(encoding="utf-8"))

    def test_unsafe_profile_is_never_overwritten(self):
        self.profile.parent.mkdir(parents=True)
        for content in (
                'model = "gpt-6-luna"\nmodel = "gpt-6.1-sol"\n',
                '"model" = "gpt-6-luna"\n',
                '"\\u006dodel" = "gpt-6-luna"\n',
                'model.provider = "custom"\n',
                'other = [\n  "value",\n]\n'):
            with self.subTest(content=content):
                self.profile.write_text(content, encoding="utf-8")
                before = self.profile.read_bytes()
                with self.assertRaises(ValueError):
                    cli_settings.update({"reasoningEffort": "xhigh"})
                self.assertEqual(self.profile.read_bytes(), before)

    def test_concurrent_model_and_effort_updates_serialize(self):
        cli_settings.save(cli_settings.defaults())
        context = multiprocessing.get_context("fork")
        start = context.Event()
        model = context.Process(target=_concurrent_preference_update, args=({"model": "gpt-6-luna"}, start))
        effort = context.Process(target=_concurrent_preference_update, args=({"reasoningEffort": "xhigh"}, start))
        with cli_settings.lock_path().open("a+") as held_lock:
            fcntl.flock(held_lock.fileno(), fcntl.LOCK_EX)
            model.start()
            effort.start()
            start.set()
            try:
                time.sleep(0.2)
                self.assertTrue(model.is_alive(), "model update must wait for the config transaction lock")
                self.assertTrue(effort.is_alive(), "effort update must wait for the config transaction lock")
            finally:
                fcntl.flock(held_lock.fileno(), fcntl.LOCK_UN)
        model.join(timeout=5)
        effort.join(timeout=5)
        self.assertEqual(model.exitcode, 0)
        self.assertEqual(effort.exitcode, 0)
        saved = cli_settings.read()
        self.assertEqual(saved["model"], "gpt-6-luna")
        self.assertEqual(saved["reasoningEffort"], "xhigh")

    def test_session_helper_passes_managed_arguments_without_shell_interpolation(self):
        compiler = shutil.which("g++")
        if not compiler:
            self.skipTest("g++ is required to build the session helper")
        root = Path(self.directory.name)
        runner = root / "fake-systemd-run"
        runner.write_text("#!/usr/bin/python3\nimport json, os, sys\nprint(json.dumps([os.getcwd(), sys.argv[1:]]))\n")
        runner.chmod(0o700)
        helper = root / "peony-cli-session"
        source = Path(__file__).resolve().parents[1] / "plugins/peony-cli-panel/src/session-guard.cpp"
        subprocess.run([compiler, "-std=c++17", f'-DPEONY_CLI_SYSTEMD_RUN="{runner}"', str(source),
                        "-o", str(helper)], check=True, timeout=30)
        unit = "peony-cli-" + "1" * 32 + ".scope"
        work = root / "cwd with $HOME and 'quotes'"
        work.mkdir()
        literal = [str(root / "fake codex"), "--profile", "peony-cli", "$(literal); with spaces"]
        encoded = [arg.encode().hex() for arg in (str(work), *literal)]
        result = subprocess.run([str(helper), "--run-argv", unit, *encoded], check=True,
                                capture_output=True, text=True, timeout=10)
        cwd, argv = json.loads(result.stdout)
        self.assertEqual(cwd, str(work))
        self.assertEqual(argv[argv.index("--unit") + 1], unit)
        self.assertEqual(argv[argv.index("--") + 1:],
                         ["/bin/bash", "-lc", 'exec "$@"', "peony-cli", *literal])

    def test_invalid_save_preserves_existing_settings(self):
        cli_settings.save(cli_settings.defaults())
        before = cli_settings.config_path().read_bytes()
        for bad in ({"widthPercent": 99}, {"enabled": "false"}, {"command": ""},
                    {"fontSize": True}, {"followSystemFont": "yes"}, {"name": "a\0b"},
                    {"contentPadding": 99}, {"fontFamily": "unavailable"}, []):
            with self.assertRaises(ValueError):
                cli_settings.save(bad)
            self.assertEqual(cli_settings.config_path().read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
