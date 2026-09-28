"""Compare generated node aliases with independently captured native factories."""

import copy
import importlib.util
import json
from pathlib import Path
import re
import types
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]


def load_tool(name):
    path = ROOT / "source/tools" / name
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def rejected(callback):
    try:
        callback()
    except ValueError:
        return
    raise AssertionError("Incomplete native evidence was accepted")


def main():
    builder = load_tool("build_node_names.py")
    capture = load_tool("node_menu_name_inventory.py")
    inventory = json.loads((ROOT / "source/review/node_name_inventory.json").read_text(encoding="utf-8"))
    menu = json.loads((ROOT / "source/review/node_menu_factory_inventory.json").read_text(encoding="utf-8"))
    reviewed = builder.reviewed_names(inventory, menu)
    generated = {
        row[0]: tuple(row[1:])
        for line in (ROOT / "source/node_names.h").read_text(encoding="utf-8").splitlines()
        if line.strip().startswith('{"')
        for row in [json.loads("[" + line.strip()[1:-2] + "]")]
    }
    dictionary = json.loads((ROOT / "source/translations/dictionary_ui_zh.json").read_text(encoding="utf-8"))["translations"]
    assert set(generated) == set(reviewed.values())
    # Walk the actual API capture, not just the already-generated allowlist.
    for data in list(menu["factories"].values()) + list(menu["presets"].values()):
        if data["status"] in {"failed", "excluded"}:
            assert data["excluded_reason"]
            continue
        base = data["base"]
        assert base in generated
        if data["status"] == "observed":
            assert re.sub(r"[0-9]+$", "", data["default_name"]) == base
            if data["default_name"] == base:
                assert base in dictionary, "Unnumbered native presets need exact display translations"
        label, _ = generated[base]
        assert label in dictionary
    # Re-derive every literal factory from raw menu source. A new constructor
    # cannot be silently classified as an arbitrary menu-command exclusion.
    for entry in menu["entries"]:
        command = entry.get("command")
        direct = capture.literal_factory(command)
        expected = {direct} if direct else set(capture.helper_factories(command))
        if expected:
            assert set(entry.get("factories", ())) == expected, entry["path"]
    registry = menu["registry"]
    assert capture.registered_ops(registry["raw"]) == registry["registered_ops"]
    assert set(registry["registered_ops"]).issubset(menu["factories"])
    furnace = "OFXuk.co.thefoundry.furnace.f_align_v403"
    damaged = copy.deepcopy(inventory)
    del damaged["names"][furnace]
    rejected(lambda: builder.reviewed_names(damaged, menu))
    damaged_menu = copy.deepcopy(menu)
    del damaged_menu["factories"]["ViewMetaData"]
    rejected(lambda: builder.reviewed_names(inventory, damaged_menu))
    damaged_menu = copy.deepcopy(menu)
    damaged_menu["factories"][furnace]["default_name"] = "my_custom_align1"
    rejected(lambda: builder.reviewed_names(inventory, damaged_menu))
    assert capture.literal_factory('with nuke.lastHitGroup():\n  nuke.createNode("ViewMetaData")') == "ViewMetaData"
    assert capture.literal_constructor('nukescripts.createNodeLocal("Merge2", "operation screen name Scrn", False)') == ("Merge2", "operation screen name Scrn")
    for command in (
        'nuke.createNode(variable)',
        'nuke.createNode("ViewMetaData"); nuke.scriptSave()',
        'with dangerous_context():\n  nuke.createNode("ViewMetaData")',
        'nuke.createNode("Merge2", "name [python arbitrary_code()]")',
        'nuke.createNode("ViewMetaData", onCreate="arbitrary_code()")',
    ):
        assert capture.literal_factory(command) is None
    assert capture.registered_ops(["C:/plugins/fonts", "C:/plugins/Blur.dll", "ViewMetaData", furnace]) == sorted(["ViewMetaData", furnace])
    for gui, enabled, project, nodes in (
        (False, "1", "Root", []),
        (True, "0", "Root", []),
        (True, "1", "user_comp.nk", []),
        (True, "1", "Root", [types.SimpleNamespace(Class=lambda: "Read")]),
    ):
        nuke = types.SimpleNamespace(GUI=gui, root=lambda: types.SimpleNamespace(name=lambda: project), allNodes=lambda: nodes)
        with patch.dict("sys.modules", {"nuke": nuke}), patch.dict("os.environ", {"NUKE_CHINESE_INVENTORY": enabled}):
            try:
                capture.main()
            except RuntimeError:
                pass
            else:
                raise AssertionError("Menu capture accepted a non-disposable session")
    print("PASS native menu/registry coverage, independent omission checks, and safe factory parsing", len(generated))


if __name__ == "__main__":
    main()
