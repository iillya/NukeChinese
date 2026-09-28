"""Exercise review batch updates against temporary files, never source data."""

import importlib.util
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch


SCRIPT = Path(__file__).resolve().parents[1] / "review/apply_hour_batches.py"


def save(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def expect_error(callback):
    try:
        callback()
    except ValueError:
        return
    raise AssertionError("Malformed or conflicting batch was accepted")


def main():
    spec = importlib.util.spec_from_file_location("apply_hour_batches", SCRIPT)
    script = importlib.util.module_from_spec(spec)
    with patch.object(Path, "write_text", side_effect=AssertionError("Import wrote source data")):
        spec.loader.exec_module(script)
    with patch.object(Path, "read_text", side_effect=AssertionError("No-argument call read files")):
        assert script.main(args=[]) is None

    with TemporaryDirectory(prefix="nuke-reviewed-batch-") as directory:
        root = Path(directory)
        extraction = root / "build/extraction/display_inventory.json"
        ui = root / "source/translations/dictionary_ui_zh.json"
        pairs = root / "source/translations/resource_pairs_zh.json"
        capture = root / "source/review/user_capture_sources.json"
        retained = root / "source/translations/retained_terms.json"
        log = root / "source/review/hour_dictionary_review.json"
        save(extraction, {"Existing %1": ["UI.dll"], "New term": ["DDImage.dll"]})
        save(ui, {"translations": {"Existing %1": "现有 %1"}})
        save(pairs, {"translations": {"Existing %1": "现有 %1"}})
        save(capture, {"words": {"Existing %1": ["old widget"]}})
        save(retained, {"terms": ["Existing %1", "New term"]})
        save(log, {
            "translations": {"Existing %1": {
                "translation": "现有 %1", "origins": ["earlier report"],
                "batches": ["earlier.tsv"], "review": "human checked",
            }},
            "rejected_unobserved": ["Unknown"],
            "reviewed_count": 1,
            "status": "complete",
        })
        existing = root / "existing.tsv"
        existing.write_text("Existing %1\t现有 %1\n", encoding="utf-8")
        script.main(args=[str(existing)], root=root)
        assert read(log)["status"] == "complete"
        assert read(log)["translations"]["Existing %1"]["batches"] == [
            "earlier.tsv", str(existing),
        ]
        assert read(log)["translations"]["Existing %1"]["review"] == "human checked"
        assert read(capture)["words"]["Existing %1"] == [
            "old widget", "earlier report", "UI.dll",
        ]
        assert read(retained)["terms"] == ["New term"]
        before = {path: path.read_bytes() for path in (pairs, capture, retained, log)}
        script.main(args=[str(existing)], root=root)
        assert all(path.read_bytes() == before[path] for path in before)

        malformed = root / "malformed.tsv"
        malformed.write_text("Existing %1\t现有 %2\n", encoding="utf-8")
        expect_error(lambda: script.main(args=[str(malformed)], root=root))
        duplicate = root / "duplicate.tsv"
        duplicate.write_text("Existing %1\t不相同 %1\n", encoding="utf-8")
        expect_error(lambda: script.main(args=[str(existing), str(duplicate)], root=root))
        assert all(path.read_bytes() == before[path] for path in before)

        fresh = root / "new.tsv"
        fresh.write_text("New term\t新词\n", encoding="utf-8")
        with patch.object(script.os, "replace", side_effect=OSError("busy")):
            try:
                script.main(args=[str(fresh)], root=root)
            except OSError:
                pass
            else:
                raise AssertionError("Failed atomic replacement was accepted")
        assert all(path.read_bytes() == before[path] for path in before)
        assert not list(root.rglob("*.tmp"))
        script.main(args=[str(fresh)], root=root)
        assert read(log)["status"] == "in_progress"
        assert read(log)["reviewed_count"] == 2
        assert read(capture)["words"]["New term"] == ["DDImage.dll"]
        assert read(retained)["terms"] == []
        assert read(pairs)["translations"]["New term"] == "新词"
    promote = Path(__file__).resolve().parents[1] / "tools/promote_gui_inventory.py"
    spec = importlib.util.spec_from_file_location("promote_gui_inventory", promote)
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    with TemporaryDirectory(prefix="nuke-tooltip-promotion-") as directory:
        root = Path(directory)
        report = root / "build/extraction/full_panel_exploration.json"
        captured = root / "build/extraction/gui_full_native.json"
        inventory = root / "source/review/gui_inventory_native_20260928.json"
        wrappers = root / "source/translations/live_tooltip_wrappers_zh.json"
        old = "<b>oldControl</b><br>Shared tooltip."
        fresh = "<b>newControl</b><br>Shared tooltip."
        save(report, {"nodes": list(range(534)), "errors": [], "words_added": 10000})
        save(captured, {"words": {fresh: ["QWidget:toolTip"]}})
        save(inventory, {"words": {old: ["previous sweep"]}})
        save(wrappers, {"translations": {old: "<b>oldControl</b><br>共用提示。"}})
        with patch.object(tool, "ROOT", root), patch.dict(
            tool.reviewed_translations.__globals__, {"ROOT": root}
        ):
            tool.main()
            assert set(read(inventory)["words"]) == {old, fresh}
            assert read(wrappers)["translations"] == {
                old: "<b>oldControl</b><br>共用提示。",
                fresh: "<b>newControl</b><br>共用提示。",
            }
            before = (inventory.read_bytes(), wrappers.read_bytes())
            tool.main()
            assert (inventory.read_bytes(), wrappers.read_bytes()) == before
    review_gui = Path(__file__).resolve().parents[1] / "tools/review_remaining_gui.py"
    spec = importlib.util.spec_from_file_location("review_remaining_gui", review_gui)
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    with TemporaryDirectory(prefix="nuke-gui-review-") as directory:
        root = Path(directory)
        inventory = root / "source/review/gui_inventory_native_20260928.json"
        reviewed = root / "source/translations/live_gui_review_zh.json"
        save(inventory, {"words": {"<b>toolbox</b>": ["QWidget:toolTip"]}})
        preserved = "Save Project (Tag Presets)"
        save(reviewed, {"schema": "sp-translation-v1", "translations": {
            preserved: "保存工程（标签预设）",
        }})
        with patch.object(tool, "ROOT", root):
            tool.main()
            assert read(reviewed)["translations"] == {
                preserved: "保存工程（标签预设）",
                "<b>toolbox</b>": "<b>工具箱</b>",
            }
            before = reviewed.read_bytes()
            tool.main()
            assert reviewed.read_bytes() == before
            save(reviewed, {"schema": "sp-translation-v1", "translations": {
                preserved: "保存工程（标签预设）",
                "<b>toolbox</b>": "<b>其他译法</b>",
            }})
            before = reviewed.read_bytes()
            expect_error(tool.main)
            assert reviewed.read_bytes() == before
    tools = Path(__file__).resolve().parents[1] / "tools"
    sys.path.insert(0, str(tools))
    spec = importlib.util.spec_from_file_location(
        "promote_mode_inventory", tools / "promote_mode_inventory.py"
    )
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    with TemporaryDirectory(prefix="nuke-mode-promotion-") as directory:
        root = Path(directory)
        out = root / "source/review/gui_inventory_modes_20260928.json"
        save(out, {"words": {"Earlier mode label": ["studio:old widget"]}})
        words = {f"Control {index}": ["QLabel:text"] for index in range(12000)}
        for mode in ("nukex", "studio"):
            save(root / f"build/extraction/gui_full_{mode}.json", {"words": words})
        with patch.object(tool, "ROOT", root):
            tool.main()
            assert len(read(out)["words"]) == 12001
            assert read(out)["words"]["Earlier mode label"] == ["studio:old widget"]
            before = out.read_bytes()
            tool.main()
            assert out.read_bytes() == before
    print("PASS reviewed batches and cumulative GUI promotion preserve translations")


if __name__ == "__main__":
    main()
