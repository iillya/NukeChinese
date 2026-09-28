"""Build exact display aliases from terminal, menu and registered-factory evidence.

After a disposable GUI capture, --sync-menu merges its verified default names.
Ordinary rebuilds fail if any observed native name is absent from the inventory.
No dictionary-wide numbered-word heuristic or runtime node rename is used.
"""

import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
ALIASES = {
    "CameraShake2_": ("CameraShake", "2_"),
    "CameraShake3_": ("CameraShake", "3_"),
    "EdgeDetectCore": ("EdgeDetect", ""),
    "F_DeFlicker2_": ("F_DeFlicker2", "_"),
    "Grain2_": ("Grain", "2_"),
    "GridWarp2_": ("GridWarp", "2_"),
    "GridWarp3_": ("GridWarp", "3_"),
    "IBKColourV3_": ("IBKColour", "V3_"),
    "IBKGizmoV3_": ("IBKGizmo", "V3_"),
    "Mirror2_": ("Mirror", "2_"),
    "ScanlineRender2_": ("ScanlineRender", "2_"),
    "Scrn": ("Screen", ""),
    "SplineWarp2_": ("SplineWarp", "2_"),
    "SplineWarp3_": ("SplineWarp", "3_"),
}


def menu_observations(menu):
    """Validate the independent menu capture and return its native-name evidence."""
    if not menu.get("entries") or not menu.get("factories"):
        raise ValueError("Native Nodes menu inventory is empty")
    factories = menu["factories"]
    presets = menu.get("presets", {})
    registry = menu.get("registry", {})
    referenced = set(registry.get("registered_ops", []))
    if not referenced.issubset(factories):
        raise ValueError("Missing registered native factory evidence")
    for entry in menu["entries"]:
        keys = entry.get("factories", [entry["factory"]] if "factory" in entry else [])
        if not keys and not entry.get("excluded_reason"):
            raise ValueError(f"Unclassified native menu item: {entry['path']}")
        for factory in keys:
            if factory not in factories or entry["path"] not in factories[factory]["menu_paths"]:
                raise ValueError(f"Missing native menu factory evidence: {entry['path']}")
            referenced.add(factory)
        if "preset" in entry and entry["preset"] not in presets:
            raise ValueError(f"Missing native preset evidence: {entry['path']}")
    if referenced != set(factories):
        raise ValueError("Native menu factory list has unreferenced entries")
    observations = {}
    for key, data in list(factories.items()) + [("menu:" + path, data) for path, data in presets.items()]:
        status = data.get("status")
        if status == "excluded":
            if not data.get("excluded_reason"):
                raise ValueError(f"Unexplained native factory exclusion: {key}")
            continue
        if status == "failed":
            failure_key = key.removeprefix("menu:")
            if not data.get("excluded_reason") or failure_key not in menu.get("failures", {}):
                raise ValueError(f"Unresolved native factory failure: {key}")
            continue
        if status == "observed":
            suffix = "*" if key.startswith("menu:") else "+"
            match = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*?)([0-9]" + suffix + r")", data.get("default_name", ""))
            if not match or match.group(1) != data.get("base") or not data.get("class"):
                raise ValueError(f"Invalid native default-name observation: {key}")
        elif status != "existing_inventory":
            raise ValueError(f"Unclassified native factory: {key}")
        observations[key] = data["base"]
    return observations


def reviewed_names(inventory, menu, sync_menu=False):
    if inventory["failures"] or not inventory["names"]:
        raise ValueError("Native name inventory is incomplete; refusing a partial allowlist")
    result = dict(inventory["names"])
    for factory, base in menu_observations(menu).items():
        if factory not in result:
            if not sync_menu:
                raise ValueError(f"Native menu default name missing from inventory: {factory} -> {base}")
            result[factory] = base
        elif result[factory] != base:
            raise ValueError(f"Conflicting native default name for {factory}: {result[factory]} vs {base}")
    for base in result.values():
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*[A-Za-z_]|[A-Za-z_]", base):
            raise ValueError(f"Unmatchable native node base: {base!r}")
    return result


def main(sync_menu=False):
    inventory = json.loads(
        (ROOT / "source/review/node_name_inventory.json").read_text(encoding="utf-8")
    )
    if inventory["failures"] or not inventory["names"]:
        raise ValueError("Native name inventory is incomplete; refusing a partial allowlist")
    menu = json.loads(
        (ROOT / "source/review/node_menu_factory_inventory.json").read_text(encoding="utf-8")
    )
    reviewed = reviewed_names(inventory, menu, sync_menu)
    names = sorted(set(reviewed.values()))
    dictionary = json.loads(
        (ROOT / "source/translations/dictionary_ui_zh.json").read_text(encoding="utf-8")
    )["translations"]
    for preset in menu.get("presets", {}).values():
        if (preset.get("status") == "observed" and preset["default_name"] == preset["base"]
                and preset["base"] not in dictionary):
            raise ValueError(f"Unreviewed unnumbered native preset: {preset['default_name']}")
    lines = [
        "#pragma once",
        "",
        "// Generated by tools/build_node_names.py from native Nuke default names.",
        "// Never use these display aliases to rename nodes or rewrite scripts.",
        "namespace NukeNodeNames {",
        "struct Entry { const char* base; const char* label; const char* version; };",
        "inline constexpr Entry entries[] = {",
    ]
    for name in names:
        label, version = ALIASES.get(name, (name, ""))
        if label not in dictionary:
            raise ValueError(f"Unreviewed node display name: {name}")
        values = ", ".join(json.dumps(s) for s in (name, label, version))
        lines.append("    {" + values + "},")
    lines.extend(["};", "} // namespace NukeNodeNames", ""])
    if sync_menu:
        inventory["names"] = dict(sorted(reviewed.items()))
        (ROOT / "source/review/node_name_inventory.json").write_text(
            json.dumps(inventory, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
    (ROOT / "source/node_names.h").write_text("\n".join(lines), encoding="utf-8")
    print("NODE_DISPLAY_BASES", len(names))


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sync-menu", action="store_true", help="Merge validated native menu observations into the name inventory")
    main(parser.parse_args().sync_menu)
