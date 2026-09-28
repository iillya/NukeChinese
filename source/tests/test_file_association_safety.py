"""Check isolated installer fixture guards without running the installer."""

from __future__ import annotations

import hashlib
import importlib.util
from pathlib import Path
from unittest import TestCase, main
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "association_fixture", ROOT / "source/tests/test_file_association.py"
)
ASSOCIATION = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ASSOCIATION)


class FixtureSafetyTests(TestCase):
    def test_reparse_and_unknown_files_stop_cleanup(self) -> None:
        parent = ROOT / "build/inno/association-safety"
        ASSOCIATION.require_fixture_location()
        ASSOCIATION.require(ASSOCIATION.file_attributes(parent) is None,
                            "Safety fixture already exists; inspect it before rerunning")
        parent.mkdir()
        fixture = parent / "association-host"
        fixture.mkdir()
        original = fixture / "Nuke17.1.exe"
        original.write_bytes(b"isolated fixture")
        digest = hashlib.sha256(original.read_bytes()).hexdigest()
        launcher = fixture / "ChineseLauncher"
        launcher.mkdir()

        with patch.object(ASSOCIATION, "FIXTURE_PARENT", parent), \
             patch.object(ASSOCIATION, "FIXTURE", fixture):
            ASSOCIATION.require_fixture_files({original.name: digest},
                                              allow_empty_launcher=True)
            real_attributes = ASSOCIATION.file_attributes

            def reparse_launcher(path: Path) -> int | None:
                if path == launcher:
                    return (ASSOCIATION.FILE_ATTRIBUTE_DIRECTORY |
                            ASSOCIATION.FILE_ATTRIBUTE_REPARSE_POINT)
                return real_attributes(path)

            with patch.object(ASSOCIATION, "file_attributes",
                              side_effect=reparse_launcher):
                with self.assertRaisesRegex(RuntimeError, "junction or link"):
                    ASSOCIATION.require_fixture_files({original.name: digest},
                                                      allow_empty_launcher=True)

            launcher.rmdir()
            unknown = fixture / "keep-user-data.txt"
            unknown.write_bytes(b"never delete this")
            with self.assertRaisesRegex(RuntimeError, "unexpected or missing"):
                ASSOCIATION.remove_fixture_files({original.name: digest})
            self.assertEqual(unknown.read_bytes(), b"never delete this")
            self.assertEqual(original.read_bytes(), b"isolated fixture")
            ASSOCIATION.require_plain_file(unknown)
            unknown.unlink()
            ASSOCIATION.remove_fixture_files({original.name: digest})

        ASSOCIATION.require_plain_directory(parent)
        parent.rmdir()


if __name__ == "__main__":
    main()
