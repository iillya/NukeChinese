"""Build Nuke display dictionaries with exact-source provenance and validation."""

from __future__ import annotations
from collections import Counter
from pathlib import Path
import json
import os
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET

try:
    from .numbered_templates import compile_templates, translate_numbered
except ImportError:  # Direct invocation or isolated import by audit tools.
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from numbered_templates import compile_templates, translate_numbered

ROOT = Path(__file__).resolve().parents[2]
SDK = ROOT.parent / "_ThirdParty/Qt/6.5.3/msvc2019_64"
PLACEHOLDER = re.compile(r"%(?:L?[1-9][0-9]*|n|(?:\d+\$)?[sdf])|\$[1-9][0-9]*")


def placeholders(s):
    return Counter(PLACEHOLDER.findall(s))


def display_label(s):
    s = s.split("\t", 1)[0].strip()
    # Foundry label font directives are parsed before painting. Icons and
    # executable enum values remain identifiers, outside the display catalog.
    s = re.sub(r"^@(?:b|i|u)?;", "", s)
    return s


def write(path, obj):
    path.parent.mkdir(parents=True, exist_ok=True)
    contents = json.dumps(obj, ensure_ascii=False, indent=2) + "\n"
    if path.is_file():
        existing = path.read_text(encoding="utf-8")
        if existing == contents:
            return
        try:
            if json.loads(existing, object_pairs_hook=unique_object) == obj:
                return
        except json.JSONDecodeError:
            pass
    pending = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w", encoding="utf-8", newline="\n", dir=path.parent,
            prefix=path.name + ".", suffix=".tmp", delete=False,
        ) as output:
            pending = Path(output.name)
            output.write(contents)
        os.replace(pending, path)
    finally:
        if pending is not None:
            pending.unlink(missing_ok=True)


def unique_object(pairs):
    value = {}
    for key, item in pairs:
        if key in value:
            raise ValueError(f"Duplicate JSON key: {key}")
        value[key] = item
    return value


def read_reviewed_json(path):
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique_object)


def checked_pair(source, target, origin):
    if not isinstance(source, str) or not isinstance(target, str):
        raise ValueError(f"Non-string reviewed translation in {origin}")
    if not source or not target.strip() or "\ufffd" in source + target:
        raise ValueError(f"Invalid reviewed translation in {origin}: {source!r}")
    if placeholders(source) != placeholders(target):
        raise ValueError(f"Placeholder mismatch in {origin}: {source!r}")
    if re.search(r"<(?:html|b|p|span|br|a)\b", source, re.I):
        if re.findall(r"<[^>]*>", source) != re.findall(r"<[^>]*>", target):
            raise ValueError(f"HTML tag mismatch in {origin}: {source!r}")


def reviewed_translations():
    """Load human-reviewed source pairs before changing generated catalogs."""
    manual = {}
    reviewed_paths = (
        ROOT / "source/translations/resource_pairs_zh.json",
        ROOT / "source/translations/official_documentation_notes_zh.json",
        ROOT / "source/translations/official_toolset_notes_zh.json",
        ROOT / "source/translations/live_tooltip_wrappers_zh.json",
        ROOT / "source/translations/live_gui_review_zh.json",
        ROOT / "source/translations/furnace_tooltips_zh.json",
    )
    for path in reviewed_paths:
        if not path.is_file():
            continue
        entries = read_reviewed_json(path).get("translations")
        if not isinstance(entries, dict):
            raise ValueError(f"Missing reviewed translation map: {path}")
        for source, target in entries.items():
            checked_pair(source, target, path)
            if source in manual and manual[source] != target:
                raise ValueError(f"Conflicting reviewed translation: {source!r}")
            manual[source] = target
    for path in sorted((ROOT / "source/translations").glob("terms_*.txt")):
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if not line.strip() or line.startswith("#"):
                continue
            if " = " not in line:
                raise ValueError(f"Malformed reviewed term in {path}:{number}")
            source, target = line.split(" = ", 1)
            checked_pair(source, target, f"{path}:{number}")
            if source in manual and manual[source] != target:
                raise ValueError(f"Conflicting reviewed translation: {source!r}")
            manual[source] = target
    return manual


def collect_display_candidates():
    inventory = json.loads(
        (ROOT / "build/extraction/display_inventory.json").read_text(encoding="utf-8")
    )
    priority = set(
        json.loads(
            (ROOT / "build/extraction/priority_ui.json").read_text(encoding="utf-8")
        )
    )
    categories = {
        "labels": set(),
        "options": set(),
        "tooltips": set(),
        "menus_and_panels": set(priority),
        "gizmo_display": set(),
    }

    def merge_origins(text, origins):
        # Preserve every collected control/module origin across inventories.
        # setdefault alone loses a later node/panel's evidence for shared text.
        existing = inventory.setdefault(text, [])
        for origin in origins:
            if origin not in existing:
                existing.append(origin)

    def origin_records(info):
        if isinstance(info, list):
            return info
        # Live captures retain structured widget metadata instead of a list.
        return [json.dumps(info, ensure_ascii=False, sort_keys=True)]

    # Reviewed incremental captures remain part of the audit after build
    # directories are cleaned. Keep exact host strings, including directives.
    observed = ROOT / "source/review/user_capture_sources.json"
    if observed.is_file():
        words = json.loads(observed.read_text(encoding="utf-8")).get("words", {})
        for text, info in words.items():
            merge_origins(text, origin_records(info))
            priority.add(text)
            categories["menus_and_panels"].add(text)
    evidence = [(name, ROOT / "build/extraction" / name) for name in [
        "knobs.json", "live_ui.json", "gui_api.json", "gui_full.json",
        "gizmo_ui.json", "preferences_ui.json", "node_help_ui.json",
    ]]
    evidence.append(("gui_full.json", ROOT / "source/review/gui_inventory_native_20260928.json"))
    evidence.append(("gui_full.json", ROOT / "source/review/gui_inventory_modes_20260928.json"))
    for name, path in evidence:
        if not path.is_file():
            continue
        for text, info in (
            json.loads(path.read_text(encoding="utf-8")).get("words", {}).items()
        ):
            if not re.search("[A-Za-z]", text):
                continue
            merge_origins(text, [name] + origin_records(info))
            if name == "node_help_ui.json":
                priority.add(text)
                categories["tooltips"].add(text)
            if name == "gizmo_ui.json":
                priority.add(text)
                categories["gizmo_display"].add(text)
            if name in ("gui_api.json", "gui_full.json") and not text.startswith(("C:/", "C:\\", "@")):
                # Capture display labels and menu actions, excluding editable
                # line-edit values. The capture uses a disposable empty comp.
                visible = any(
                    ":action:" in o or o.endswith((":enum", ":tab", ":title", ":windowTitle", ":toolTip", ":statusTip", ":whatsThis", ":placeholderText"))
                    or (o.endswith(":text") and "LineEdit" not in o)
                    for o in info
                )
                if visible:
                    priority.add(text)
                    categories["menus_and_panels"].add(text)
            if name in ("knobs.json", "preferences_ui.json"):
                for category, suffix in [
                    ("labels", ":label"),
                    ("options", ":enum"),
                    ("tooltips", ":tooltip"),
                ]:
                    if any(o.endswith(suffix) for o in info):
                        categories[category].add(display_label(text))
            if name in ("knobs.json", "preferences_ui.json") and any(
                o.endswith((":label", ":enum", ":tooltip")) for o in info
            ):
                label = display_label(text)
                if label and not label.startswith(("@", "nuke.")):
                    merge_origins(label, [name + ":display"])
                    priority.add(label)
                # Some enum values use a tab-separated display alias instead
                # of a shortcut. Include each fragment without changing IDs.
                for fragment in text.split("\t")[1:]:
                    fragment = display_label(fragment)
                    if fragment:
                        merge_origins(fragment, [name + ":display-alias"])
                        priority.add(fragment)
                        categories["options"].add(fragment)
    # Every identified display category participates in the release gate.
    # Icon directives with trailing labels must not disappear from totals.
    for texts in categories.values():
        for text in texts:
            merge_origins(text, ["identified display category"])
            priority.add(text)
    return inventory, priority, categories


def retained_groups():
    return json.loads(
        (ROOT / "source/translations/retained_terms.json").read_text(encoding="utf-8")
    )


def is_retained(text, retained):
    return (
        text in retained or re.fullmatch(r"[0-9. :+-]+|F[1-9][0-9]?", text) is not None
    )


def native_node_instance_pattern():
    """Match default Nuke node instances handled by the runtime name catalog."""
    native_bases = set(
        json.loads(
            (ROOT / "source/review/node_name_inventory.json").read_text(
                encoding="utf-8"
            )
        )["names"].values()
    )
    return re.compile(
        r"^(?:" + "|".join(
            re.escape(base) for base in sorted(native_bases, key=len, reverse=True)
        )
        + r")\d+\*?$"
    )


def cached_note_size_sources(translations):
    """Reviewed annotations whose native background caches its first size.

    Reserve both language sizes for these complete labels only. Individual
    line advances still use the active language so centered text stays centered.
    """
    inventory = read_reviewed_json(
        ROOT / "source/review/official_example_notes_inventory.json"
    )
    sources = {item["display_text"] for item in inventory["labels"]}
    sources.update(read_reviewed_json(
        ROOT / "source/translations/official_toolset_notes_zh.json"
    )["translations"])
    return sorted(sources & translations.keys())


def viewer_overlay_sources(translations):
    """Exact Furnace UI messages allowed in the visible Viewer text cache."""
    sources = read_reviewed_json(
        ROOT / "source/review/furnace_analysis_resources.json"
    )["sources"]
    missing = set(sources) - translations.keys()
    if missing:
        raise ValueError(f"Untranslated Viewer overlay sources: {sorted(missing)}")
    return sorted(set(sources))


def main():
    manual = reviewed_translations()
    numbered_pairs = read_reviewed_json(
        ROOT / "source/translations/numbered_patterns.json"
    )["translations"]
    for source, target in numbered_pairs.items():
        checked_pair(source, target, "numbered display templates")
    numbered_rules = compile_templates(numbered_pairs)
    inventory, priority, categories = collect_display_candidates()
    native_instance = native_node_instance_pattern()
    # The accepted cross-project reuse is frozen within this repository. A
    # rebuild must not change Nuke wording when a sibling project is edited.
    snapshot = read_reviewed_json(ROOT / "source/review/frozen_reuse_zh.json")
    reuse, provenance = snapshot["translations"], snapshot["provenance"]
    if snapshot.get("schema") != "nuke-frozen-display-reuse-v1" or \
            not isinstance(reuse, dict) or not isinstance(provenance, dict) or \
            set(reuse) != set(provenance):
        raise ValueError("Invalid frozen Nuke display-reuse snapshot")
    for source, target in reuse.items():
        checked_pair(source, target, "frozen Nuke display reuse")
        if not isinstance(provenance[source], str) or not provenance[source].strip():
            raise ValueError(f"Missing frozen reuse provenance: {source!r}")
    accepted, origins = {}, {}
    for text in inventory:
        norm = text.replace("&", "").strip().rstrip(".…").strip()
        key = text if text in reuse else norm
        # Nuke's generated default node names are owned by its native-name
        # catalog, except exact entries already present in the frozen Nuke
        # review. Do not erase previously approved translations when a new
        # native factory introduces the same spelling.
        if (
            (not native_instance.fullmatch(text) or text in reuse)
            and key in reuse
            and placeholders(text) == placeholders(reuse[key])
        ):
            accepted[text] = reuse[key]
            origins[text] = provenance[key]
        key = text if text in manual else norm
        if key in manual:
            accepted[text] = manual[key]
            origins[text] = "Nuke terminology review"
    for a, b in manual.items():
        accepted[a] = b
        origins[a] = "Nuke terminology review"
    # Previously accepted spelling variants are present in the frozen snapshot.
    # New variants need review rather than changing coverage on a rebuild.
    # Never translate node identifiers/code keywords just because another app did.
    for name in [
        "Python",
        "Tcl",
        "Nuke",
        "NukeX",
        "Nuke Studio",
        "Hiero",
        "OCIO",
        "ACES",
        "OpenEXR",
    ]:
        accepted.pop(name, None)
        origins.pop(name, None)
    # Exact overrides remain authoritative. Only omit a repeated entry when
    # its reviewed numeric rule reproduces the same translation byte for byte.
    for source, target in list(accepted.items()):
        if translate_numbered(source, numbered_rules) == target:
            del accepted[source]
            origins.pop(source, None)
    qt = {}
    for name in ["qtbase", "qtdeclarative", "qtwebengine"]:
        qm = SDK / f"translations/{name}_zh_CN.qm"
        if not qm.exists():
            continue
        ts = ROOT / f"build/extraction/{name}_zh_CN.ts"
        subprocess.run(
            [str(SDK / "bin/lconvert.exe"), "-i", str(qm), "-o", str(ts)], check=True
        )
        for message in ET.parse(ts).iter("message"):
            a, b = message.find("source"), message.find("translation")
            if (
                a is None
                or b is None
                or list(b)
                or b.get("type") in {"unfinished", "obsolete", "vanished"}
            ):
                continue
            a, b = a.text or "", b.text or ""
            if a and b and placeholders(a) == placeholders(b):
                qt.setdefault(a, set()).add(b)
    qt = {a: next(iter(b)) for a, b in qt.items() if len(b) == 1 and a not in accepted}
    schema = {"schema": "sp-translation-v1", "language": "zh-CN"}
    write(
        ROOT / "source/translations/dictionary_ui_zh.json",
        {**schema, "id": "nuke-ui",
         "cached_note_size_sources": cached_note_size_sources(accepted),
         "viewer_overlay_sources": viewer_overlay_sources(accepted),
         "numbered_templates": dict(sorted(numbered_pairs.items())),
         "translations": dict(sorted(accepted.items()))},
    )
    write(
        ROOT / "source/translations/dictionary_qm_zh.json",
        {**schema, "id": "qt-6.5.3-official", "translations": dict(sorted(qt.items()))},
    )
    # The Qt source catalog is reviewed input, not generated output.
    write(ROOT / "source/review/provenance.json", origins)
    def covered(source):
        return source in accepted or source in qt or translate_numbered(source, numbered_rules) is not None

    remaining = {s: o for s, o in inventory.items() if not covered(s)}
    # The complete raw PE inventory also contains code/compiler/SDK strings.
    # Keep a bounded review sample; do not ship those internals as translations.
    write(
        ROOT / "source/review/uncovered_candidates.json",
        dict(list(remaining.items())[:2000]),
    )
    retained_data = retained_groups()
    retained = {s for group in retained_data.values() for s in group}
    missing = sorted(
        s
        for s in priority
        if not covered(s)
        and not native_instance.fullmatch(s)
        and not is_retained(s, retained)
    )
    write(ROOT / "source/review/retained_identifiers.json", retained_data)
    write(ROOT / "source/review/uncovered_priority.json", missing)
    write(
        ROOT / "source/review/coverage.json",
        {
            "ui_entries": len(accepted),
            "qt_entries": len(qt),
            "candidate_strings": len(inventory),
            "priority_strings": len(priority),
            "uncovered_priority": len(missing),
            "raw_uncovered_candidates": len(remaining),
            "retained_priority": sum(is_retained(s, retained) for s in priority),
            "rule_translated_priority": sum(
                bool(native_instance.fullmatch(s)) or
                translate_numbered(s, numbered_rules) is not None
                for s in priority
            ),
        },
    )
    write(
        ROOT / "source/review/category_coverage.json",
        {
            category: {
                "total": len(texts),
                "translated": sum(
                    covered(s) or bool(native_instance.fullmatch(s))
                    for s in texts
                ),
                "retained": sum(
                    not covered(s)
                    and not native_instance.fullmatch(s)
                    and is_retained(s, retained)
                    for s in texts
                ),
                "missing": sorted(
                    s
                    for s in texts
                    if not covered(s)
                    and not native_instance.fullmatch(s)
                    and not is_retained(s, retained)
                ),
            }
            for category, texts in categories.items()
        },
    )
    print(
        f"UI {len(accepted)}; official Qt {len(qt)}; uncovered menu/panel candidates {len(missing)}"
    )


if __name__ == "__main__":
    main()
