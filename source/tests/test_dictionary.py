"""Validate Nuke display catalogs and scoped UI coverage."""

import json
import re
import sys
from collections import Counter
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "source"))
from tools.build_dictionary import (
    collect_display_candidates,
    is_retained,
    native_node_instance_pattern,
    retained_groups,
)
import tools.build_dictionary as dictionary_builder
from tools.numbered_templates import compile_templates, translate_numbered

TOKENS = re.compile(r"%(?:L?[1-9][0-9]*|n|(?:\d+\$)?[sdf])|\$[1-9][0-9]*")


def unique(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError(f"Duplicate key: {key}")
        obj[key] = value
    return obj


def read(path):
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique)


def main():
    ui_document = read(ROOT / "source/translations/dictionary_ui_zh.json")
    ui = ui_document["translations"]
    numbered = read(ROOT / "source/translations/numbered_patterns.json")["translations"]
    assert len(numbered) == 60
    assert ui_document["numbered_templates"] == numbered
    numbered_rules = compile_templates(numbered)
    def display_for(source):
        return ui.get(source) or translate_numbered(source, numbered_rules)
    for source, target in {
        "Locator 78": "定位器 78",
        "locatorVisible79": "定位器 79 可见",
        "NodeColourSlot16": "节点颜色槽 16",
        "Playhead 10": "播放头 10",
    }.items():
        assert source not in ui and display_for(source) == target, source
    assert display_for("Locator 78 extra") is None
    assert display_for("locatorVisibleabc") is None
    assert ui["<b>user1</b>"] == "<b>用户 1</b>"
    assert ui["<b>user3</b>"] == "<b>用户3</b>"
    assert ui["Channel Count: 25"] == "通道数量：25"
    assert translate_numbered("Nikon/DSLR/D777 DX Still", numbered_rules) is None
    qt = read(ROOT / "source/translations/dictionary_qm_zh.json")["translations"]
    # Reviewed dynamic menu aliases must remain translated across rebuilds.
    for label, translated in read(ROOT / "source/review/node_menu_labels_20260928.json").items():
        assert display_for(label) == translated, label

    furnace = read(ROOT / "source/review/furnace_panel_capture.json")
    for source in furnace["reviewed_sources"]:
        assert source in ui, source
    assert set(furnace["sources"]) <= (
        set(furnace["reviewed_sources"]) | furnace["retained"].keys() |
        set(furnace["qt_catalog_sources"])
    )
    for source in furnace["qt_catalog_sources"]:
        assert source in qt, source
    reviewed_viewer_messages = read(ROOT / "source/review/furnace_analysis_resources.json")["sources"]
    assert set(ui_document["viewer_overlay_sources"]) == set(reviewed_viewer_messages)
    for source in reviewed_viewer_messages:
        assert source in ui, source
    for source, target in {
        "Render During Analysis": "分析时渲染",
        "Clear Analysis": "清除分析",
        "No valid key framed analysis found, please press Analyse.":
            "未找到有效的关键帧分析，请点击“分析”。",
        "Ref": "参考",
    }.items():
        assert ui[source] == target, source

    studio_capture = read(ROOT / "source/review/studio_live_capture_20260928.json")
    added = studio_capture["added_fixed_sources"] + studio_capture["added_multiline_sources"]
    retained = studio_capture["retained_sources_by_reason"]
    assert len(added) == studio_capture["added_fixed_count"] + studio_capture["added_multiline_count"]
    assert len(set(added)) == len(added)
    assert len(added) + sum(map(len, retained.values())) == studio_capture["capture_count"]
    assert all(source in ui for source in added)
    assert all("\n" in ui[source] for source in studio_capture["added_multiline_sources"])
    studio_labels = {
        "Output Resolution:": "输出分辨率：",
        "Frame Rate:": "帧率：",
        "Start Timecode:": "起始时间码：",
        "Time Display:": "时间显示：",
        "Disk Caching Mode:": "磁盘缓存模式：",
    }
    for source, target in studio_labels.items():
        assert ui[source] == target, source
    assert ui["Volume:"] == "音量："
    assert ui["Import EDL/XML/AAF..."] == "导入 EDL/XML/AAF..."
    assert ui["Save Project (%1)"] == "保存工程（%1）"
    assert ui["Save Project As (%1)..."] == "工程另存为（%1）..."
    assert "Save Project (Untitled 1)" not in ui
    native_sweep = read(ROOT / "source/review/gui_inventory_native_20260928.json")["words"]
    mode_sweep = read(ROOT / "source/review/gui_inventory_modes_20260928.json")["words"]
    assert len(native_sweep) >= 12000
    keylight_capture = read(ROOT / "source/review/keylight_tooltip_sources_20260928.json")
    keylight_tooltips = keylight_capture["tooltips"]
    assert len(keylight_tooltips) == 35
    keylight_other = keylight_capture["other_tooltips"]
    assert set(keylight_other) == {"Crops", "Inside Mask", "Screen Matte", "Tuning", "NodeHelpButton"}
    keylight_sources = set(keylight_tooltips.values()) | set(keylight_other.values())
    assert len(keylight_sources) == 40
    reviewed_tooltips = read(ROOT / "source/translations/live_tooltip_wrappers_zh.json")["translations"]
    for source, target in reviewed_tooltips.items():
        assert (source in native_sweep or source in keylight_sources) and ui[source] == target
    for knob, source in keylight_tooltips.items():
        assert source.startswith(f"<b>{knob}</b><br>")
        assert source in reviewed_tooltips, knob
    for name, source in keylight_other.items():
        assert source in reviewed_tooltips, name
    help_source = keylight_other["NodeHelpButton"]
    for stable_text in ("Keylight 2.3v6.539211", "Copyright 2026 The Foundry &amp; Framestore all rights reserved."):
        assert stable_text in help_source and stable_text in ui[help_source]
    for source, target in read(ROOT / "source/translations/live_gui_review_zh.json")["translations"].items():
        assert (source in native_sweep or source in mode_sweep) and ui[source] == target
        if "All editorial toolbar items are accessed by multiple taps" in source:
            for shortcut in (" E", " Q", " R", " T", " W"):
                if source.endswith("etc." + shortcut):
                    assert target.endswith(shortcut), source
    assert ui["This functionality is only available in NukeX. Current license name is nuke."] == \
        "此功能仅在 NukeX 中可用。当前许可证名称为 nuke。"
    assert ui["StabTrack1.Transform1.clip: Animated knob has been deprecated"] == \
        "StabTrack1.Transform1.clip：动画参数已弃用"

    notes = read(ROOT / "source/review/official_example_notes_inventory.json")
    reviewed_notes = {}
    excluded_notes = set()
    for name in ("official_documentation_notes_zh.json", "official_toolset_notes_zh.json"):
        review = read(ROOT / "source/translations" / name)
        for source, target in review["translations"].items():
            assert source not in reviewed_notes or reviewed_notes[source] == target, source
            assert source.count("\n") == target.count("\n"), source
            reviewed_notes[source] = target
        excluded_notes.update(item["source"] for item in review["excluded"])
    official_sources = {item["display_text"] for item in notes["labels"]}
    technical_sources = {
        item["display_text"] for item in notes["labels"]
        if item["category"] == "technical_identifier_or_path"
    }
    assert excluded_notes == technical_sources
    assert official_sources - excluded_notes - reviewed_notes.keys() == {
        "This example displaces a Card node \nbased on a noise image."
    }
    for source in official_sources - excluded_notes:
        assert source in ui, source
        if source in reviewed_notes:
            assert ui[source] == reviewed_notes[source], source
    cached_notes = read(ROOT / "source/translations/dictionary_ui_zh.json")["cached_note_size_sources"]
    assert len(cached_notes) == len(set(cached_notes))
    assert set(cached_notes) == (official_sources | reviewed_notes.keys()) & ui.keys()
    assert all(source in ui for source in cached_notes)

    for a, b in {**qt, **ui}.items():
        assert isinstance(b, str) and b.strip() and "\ufffd" not in a + b, a
        assert Counter(TOKENS.findall(a)) == Counter(TOKENS.findall(b)), a
        if re.search(r"<(?:html|b|p|span|br|a)\b", a, re.I):
            assert re.findall(r"<[^>]*>", a) == re.findall(r"<[^>]*>", b), a
    for a, b in {
        "File": "文件",
        "Frame": "帧",
        "Node Graph": "节点图",
        "Preferences": "首选项",
        "colorspace": "色彩空间",
        "Render All Write Nodes": "渲染全部输出节点",
    }.items():
        assert ui[a] == b, (a, ui.get(a))
    missing = read(ROOT / "source/review/uncovered_priority.json")
    inventory, priority, categories = collect_display_candidates()
    # Captured UI labels and tooltips retain the source's terminal colon.
    # This also covers HTML-prefixed labels such as "<b>Input:" without
    # changing the tag or trying to infer punctuation for non-UI strings.
    visible_labels = set().union(
        categories["labels"], categories["menus_and_panels"], categories["tooltips"]
    )
    assert all(
        ui[source].rstrip().endswith((":", "："))
        for source in visible_labels
        if source in ui and source.endswith(":")
    ), "A captured UI label lost its terminal colon"
    retained = {text for group in retained_groups().values() for text in group}
    native_instance = native_node_instance_pattern()
    for name in ("Camera1", "Add1", "Noise1", "Switch1", "Twist1"):
        assert native_instance.fullmatch(name) and name not in ui, name
    expected_missing = sorted(
        text
        for text in priority
        if display_for(text) is None and text not in qt
        and not native_instance.fullmatch(text)
        and not is_retained(text, retained)
    )
    assert (
        missing == expected_missing
    ), "Missing-term report does not match the scanned UI"
    coverage = read(ROOT / "source/review/coverage.json")
    expected_coverage = {
        "ui_entries": len(ui),
        "qt_entries": len(qt),
        "candidate_strings": len(inventory),
        "priority_strings": len(priority),
        "uncovered_priority": len(expected_missing),
        "raw_uncovered_candidates": sum(display_for(s) is None and s not in qt for s in inventory),
        "retained_priority": sum(is_retained(s, retained) for s in priority),
        "rule_translated_priority": sum(
            bool(native_instance.fullmatch(s)) or
            translate_numbered(s, numbered_rules) is not None
            for s in priority
        ),
    }
    assert coverage == expected_coverage, "Stale or misleading coverage totals"
    category_report = read(ROOT / "source/review/category_coverage.json")
    for category, texts in categories.items():
        report = category_report[category]
        assert report == {
            "total": len(texts),
            "translated": sum(
                display_for(s) is not None or s in qt or bool(native_instance.fullmatch(s))
                for s in texts
            ),
            "retained": sum(
                display_for(s) is None and s not in qt
                and not native_instance.fullmatch(s)
                and is_retained(s, retained)
                for s in texts
            ),
            "missing": sorted(
                s
                for s in texts
                if display_for(s) is None and s not in qt
                and not native_instance.fullmatch(s)
                and not is_retained(s, retained)
            ),
        }, category
    assert not expected_missing, "Identified UI terms remain untranslated"
    for category, report in category_report.items():
        assert not report["missing"], (category, report["missing"])
    assert len(ui) > 8000 and len(qt) > 1500
    baseline = read(ROOT / "build/extraction/host_hashes.json")
    import hashlib

    host = Path(r"C:\Program Files\Nuke17.1v2")
    for name, digest in baseline.items():
        assert hashlib.sha256((host / name).read_bytes()).hexdigest() == digest, name
    frozen = read(ROOT / "source/review/frozen_reuse_zh.json")
    assert frozen["schema"] == "nuke-frozen-display-reuse-v1"
    assert len(frozen["translations"]) == 7862
    assert set(frozen["translations"]) == set(frozen["provenance"])
    assert all(display_for(source) == target for source, target in frozen["translations"].items())
    generated = {}
    original_write = dictionary_builder.write

    def verify_write(path, contents):
        generated[path] = contents
        original_write(path, contents)

    with patch.object(Path, "rglob", side_effect=AssertionError("Sibling project scan")), \
         patch.object(dictionary_builder.subprocess, "run", return_value=None), \
         patch.object(dictionary_builder.os, "replace",
                      side_effect=AssertionError("Rebuild changed a catalog")), \
         patch.object(dictionary_builder, "write", side_effect=verify_write):
        dictionary_builder.main()
    assert len(generated) == 8
    for path, contents in generated.items():
        assert read(path) == contents, f"Rebuild would change {path}"
    print(
        f"PASS {len(ui)} Nuke + {len(qt)} Qt pairs; {len(expected_missing)} scanned entries remain explicitly reported; original host hashes unchanged"
    )


if __name__ == "__main__":
    main()
