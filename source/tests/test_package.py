"""Verify that published payload hashes describe the bytes passed to Inno."""

from __future__ import annotations

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("nuke_package", ROOT / "source/inno/package.py")
PACKAGE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PACKAGE)


class PackageSnapshotTests(unittest.TestCase):
    def test_windows_payload_destinations_cannot_alias_another_file(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            fixture = Path(directory)
            for name in ("translations/./dictionary.json", "CON.txt", "NUL",
                         "translations/COM1.json", "nuke.ico."):
                (fixture / "product.json").write_text(
                    json.dumps({"payload": {name: "source/version.h"}}), encoding="utf-8"
                )
                with self.subTest(name=name), patch.object(PACKAGE, "HERE", fixture):
                    with self.assertRaisesRegex(ValueError, "Unsafe payload destination"):
                        PACKAGE.payload_entries()

    def test_each_mode_has_an_installed_executable(self):
        entries = {name: source for name, source, _ in PACKAGE.payload_entries()}
        launchers = (
            "NukeChineseLauncher.exe",
            "NukeXChineseLauncher.exe",
            "NukeStudioChineseLauncher.exe",
        )
        self.assertTrue(all(name in entries for name in launchers))
        self.assertEqual(len({hashlib.sha256(entries[name].read_bytes()).digest()
                              for name in launchers}), len(launchers))

    def test_qt_families_have_separate_hooks_and_catalogs(self):
        entries = {name: source for name, source, _ in PACKAGE.payload_entries()}
        self.assertIn("NukeChineseHook.dll", entries)
        self.assertIn(r"qt5\NukeChineseHook.dll", entries)
        self.assertIn(r"translations\dictionary_qm_zh.json", entries)
        self.assertIn(r"qt5\translations\dictionary_qm_zh.json", entries)
        self.assertIn(r"translations\qt_official_zh_CN.qm", entries)
        self.assertIn(r"qt5\translations\qt_official_zh_CN.qm", entries)
        self.assertNotEqual(
            hashlib.sha256(entries[r"translations\qt_official_zh_CN.qm"].read_bytes()).digest(),
            hashlib.sha256(entries[r"qt5\translations\qt_official_zh_CN.qm"].read_bytes()).digest(),
        )
        self.assertEqual(entries[r"translations\dictionary_ui_zh.json"],
                         entries[r"qt5\translations\dictionary_ui_zh.json"])
        qt6 = json.loads(entries[r"translations\dictionary_qm_zh.json"].read_text(
            encoding="utf-8"))["translations"]
        qt5 = json.loads(entries[r"qt5\translations\dictionary_qm_zh.json"].read_text(
            encoding="utf-8"))["translations"]
        self.assertTrue(qt5)
        self.assertTrue(qt6)
        self.assertNotEqual(qt5, qt6)

    def test_compiler_reads_the_manifest_snapshot(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            workspace = Path(directory)
            source = workspace / "dictionary.json"
            content = '{"label": "中文"}'.encode("utf-8")
            source.write_bytes(content)
            digest = hashlib.sha256(content).hexdigest()
            entries = [(r"translations\dictionary_zh.json", source, digest)]
            snapshot = PACKAGE.snapshot_payload(entries, workspace / "stage")
            source.write_bytes(b"changed by a concurrent dictionary edit")
            name, staged, staged_digest = snapshot[0]
            self.assertEqual(name, entries[0][0])
            self.assertEqual(staged_digest, digest)
            self.assertEqual(staged.read_bytes(), content)
            files, _ = PACKAGE.includes(snapshot)
            self.assertIn(str(staged), files)
            self.assertNotIn(str(source), files)

    def test_changed_source_aborts_before_compiler_input_is_written(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            workspace = Path(directory)
            source = workspace / "dictionary.json"
            digest = hashlib.sha256(b"original").hexdigest()
            source.write_bytes(b"modified")
            stage = workspace / "stage"
            with self.assertRaisesRegex(RuntimeError, "Payload changed"):
                PACKAGE.snapshot_payload([(r"translations\dictionary_zh.json", source, digest)], stage)
            self.assertFalse(stage.exists())

    def test_manifest_replacement_leaves_a_complete_json_file(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            workspace = Path(directory)
            manifest = workspace / "manifest.json"
            manifest.write_text('{"old": true}\n', encoding="utf-8")
            PACKAGE.publish_manifest(workspace, manifest.name, {"version": "1.0.0"})
            self.assertEqual(json.loads(manifest.read_text(encoding="utf-8")),
                             {"version": "1.0.0"})
            self.assertFalse(list(workspace.glob("manifest.json.new-*")))

    def test_release_pair_rolls_back_when_manifest_or_hash_read_fails(self):
        original_publish = PACKAGE.publish_manifest
        original_read = Path.read_bytes

        def fail_after_publish(*args):
            original_publish(*args)
            raise OSError("injected post-publish failure")

        def fail_hash_read(path):
            if ".new-" in path.name:
                raise OSError("injected hash read failure")
            return original_read(path)

        failures = (
            ("manifest write", patch.object(PACKAGE, "publish_manifest",
                                     side_effect=OSError("injected manifest failure"))),
            ("manifest post-publish", patch.object(PACKAGE, "publish_manifest",
                                            side_effect=fail_after_publish)),
            ("hash read", patch.object(Path, "read_bytes", fail_hash_read)),
        )
        for name, failure in failures:
            with self.subTest(name=name), tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
                workspace = Path(directory)
                staged = workspace / "staged-installer.exe"
                installer = workspace / "NukeChineseInstaller.exe"
                manifest = workspace / "manifest.json"
                staged.write_bytes(b"new installer")
                installer.write_bytes(b"old installer")
                manifest.write_text('{"sha256": "old"}\n', encoding="utf-8")
                with failure, self.assertRaisesRegex(OSError, "injected"):
                    PACKAGE.publish_release(staged, installer, manifest, {"version": "1.0.0"})
                self.assertEqual(installer.read_bytes(), b"old installer")
                self.assertEqual(manifest.read_text(encoding="utf-8"), '{"sha256": "old"}\n')
                self.assertFalse(list(workspace.glob("*.new-*")))
                self.assertFalse(list(workspace.glob("*.old-*")))

    def test_release_pair_publishes_matching_installer_and_manifest(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            workspace = Path(directory)
            staged = workspace / "staged-installer.exe"
            installer = workspace / "NukeChineseInstaller.exe"
            manifest = workspace / "manifest.json"
            staged.write_bytes(b"new installer")
            installer.write_bytes(b"old installer")
            manifest.write_text('{"sha256": "old"}\n', encoding="utf-8")
            PACKAGE.publish_release(staged, installer, manifest, {"version": "1.0.0"})
            self.assertEqual(installer.read_bytes(), b"new installer")
            published = json.loads(manifest.read_text(encoding="utf-8"))
            self.assertEqual(published["sha256"], hashlib.sha256(installer.read_bytes()).hexdigest())
            self.assertEqual(published["installer"], str(installer))
            self.assertFalse(list(workspace.glob("*.new-*")))
            self.assertFalse(list(workspace.glob("*.old-*")))

    def test_failed_rollback_retains_recovery_copy(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            workspace = Path(directory)
            staged = workspace / "staged-installer.exe"
            installer = workspace / "NukeChineseInstaller.exe"
            manifest = workspace / "manifest.json"
            staged.write_bytes(b"new installer")
            installer.write_bytes(b"old installer")
            manifest.write_text('{"sha256": "old"}\n', encoding="utf-8")
            original_replace = os.replace

            def fail_installer_restore(source, target):
                if target == installer and ".old-" in source.name:
                    raise OSError("injected restore failure")
                return original_replace(source, target)

            with patch.object(PACKAGE, "publish_manifest",
                              side_effect=OSError("injected manifest failure")), \
                 patch.object(PACKAGE.os, "replace", side_effect=fail_installer_restore), \
                 self.assertRaisesRegex(RuntimeError, "remaining recovery copies"):
                PACKAGE.publish_release(staged, installer, manifest, {"version": "1.0.0"})
            backups = list(workspace.glob("NukeChineseInstaller.exe.old-*"))
            self.assertEqual(len(backups), 1)
            self.assertEqual(backups[0].read_bytes(), b"old installer")
            self.assertEqual(manifest.read_text(encoding="utf-8"), '{"sha256": "old"}\n')


if __name__ == "__main__":
    unittest.main()
