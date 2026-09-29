"""Check inventory guards and node ownership without starting or operating Nuke."""

from pathlib import Path
import importlib.util
import json
from tempfile import TemporaryDirectory
import types
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1] / "tools"


def load_tool(name):
    path = TOOLS / name
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Node:
    def __init__(self, class_name):
        self.class_name = class_name

    def Class(self):
        return self.class_name


def load_gui(enabled=True, script_name="Root", existing=None, pyside="PySide6"):
    nodes = list(existing or [])
    deleted = []
    nuke = types.ModuleType("nuke")
    nuke.root = lambda: types.SimpleNamespace(name=lambda: script_name)
    nuke.allNodes = lambda: list(nodes)

    def create(class_name, **_):
        node = Node(class_name)
        nodes.append(node)
        return node

    def delete(node):
        nodes.remove(node)
        deleted.append(node)

    nuke.createNode, nuke.delete = create, delete
    qt = types.ModuleType(pyside)
    qt.QtCore = types.SimpleNamespace(
        QTimer=types.SimpleNamespace(singleShot=lambda *_: None)
    )
    qt.QtWidgets = types.SimpleNamespace(
        QApplication=types.SimpleNamespace(
            instance=lambda: types.SimpleNamespace(allWidgets=lambda: [])
        )
    )
    path = TOOLS / "gui_inventory.py"
    namespace = {"__file__": str(path)}
    modules = {"nuke": nuke, "PySide6": None, pyside: qt}
    with patch.dict("sys.modules", modules), patch.dict(
        "os.environ", {"NUKE_CHINESE_INVENTORY": "1" if enabled else "0"}
    ):
        exec(compile(path.read_text(encoding="utf-8"), str(path), "exec"), namespace)
    return namespace, nodes, deleted


def expect_refusal(callback):
    try:
        callback()
    except RuntimeError:
        return
    raise AssertionError("Inventory accepted an unsafe session")


def main():
    expect_refusal(lambda: load_gui(enabled=False))
    expect_refusal(lambda: load_gui(script_name="user_project.nk"))
    expect_refusal(lambda: load_gui(existing=[Node("Grade")]))
    viewer = Node("Viewer")
    namespace, nodes, deleted = load_gui(existing=[viewer])
    legacy_namespace, _, _ = load_gui(pyside="PySide2")
    assert legacy_namespace["QtWidgets"] is not None
    namespace["classes"] = iter(["Blur", "Grade"])
    namespace["save"] = lambda: None
    namespace["step"]()
    first = namespace["owned_node"]
    namespace["step"]()
    assert deleted == [first] and viewer in nodes
    unrelated = Node("Transform")
    nodes.append(unrelated)
    expect_refusal(namespace["step"])
    assert unrelated in nodes and viewer in nodes and len(deleted) == 1
    nodes.remove(unrelated)
    namespace["step"]()
    assert nodes == [viewer] and len(deleted) == 2
    # An empty named composition can be opened while either timer is pending.
    namespace["nuke"].root = lambda: types.SimpleNamespace(name=lambda: "user_project.nk")
    expect_refusal(namespace["start"])
    expect_refusal(namespace["step"])
    assert nodes == [viewer] and len(deleted) == 2
    namespace["nuke"].root = lambda: types.SimpleNamespace(name=lambda: "Root")
    nodes.append(unrelated)
    expect_refusal(namespace["start"])
    assert unrelated in nodes and viewer in nodes
    print("PASS GUI inventory refuses unsafe sessions and deletes only owned fixtures")

    for name in (
        "node_name_inventory.py", "node_help_inventory.py", "knob_inventory.py",
        "node_caption_inventory.py",
    ):
        path = TOOLS / name
        for gui, script, nodes in (
            (True, "Root", []),
            (False, "user_project.nk", []),
            (False, "Root", [Node("Grade")]),
        ):
            nuke = types.ModuleType("nuke")
            nuke.GUI = gui
            nuke.root = lambda: types.SimpleNamespace(name=lambda: script)
            nuke.allNodes = lambda: list(nodes)
            with patch.dict("sys.modules", {"nuke": nuke}):
                expect_refusal(
                    lambda: exec(
                        compile(path.read_text(encoding="utf-8"), str(path), "exec"),
                        {"__file__": str(path)},
                    )
                )
    print("PASS terminal inventories reject GUI, named and nonempty sessions")

    dictionary_builder = load_tool("build_dictionary.py")
    names_builder = load_tool("build_node_names.py")
    with patch.object(Path, "mkdir", side_effect=AssertionError("Import attempted directory creation")), \
         patch.object(Path, "write_text", side_effect=AssertionError("Import attempted report writing")):
        load_tool("consolidate_coverage.py")
    with TemporaryDirectory(prefix="nuke-inventory-test-") as temporary:
        root = Path(temporary)
        (root / "source/translations").mkdir(parents=True)

        extraction = root / "build/extraction"
        extraction.mkdir(parents=True)
        for name, data in {
            "display_inventory.json": {"Shared label": ["UI.dll"]},
            "priority_ui.json": [],
            "knobs.json": {"words": {"Shared label": ["Blur.size:label"]}},
            "gui_full.json": {"words": {"Shared label": ["QLabel:text"]}},
            "live_ui.json": {"words": {"Shared label": {"class": "HieroDock", "translation": ""}}},
        }.items():
            (extraction / name).write_text(json.dumps(data), encoding="utf-8")
        with patch.object(dictionary_builder, "ROOT", root):
            candidates, priority, categories = dictionary_builder.collect_display_candidates()
        assert {"UI.dll", "Blur.size:label", "QLabel:text"} <= set(candidates["Shared label"])
        assert any('"HieroDock"' in origin for origin in candidates["Shared label"])
        assert "Shared label" in priority and "Shared label" in categories["labels"]

        atomic_target = root / "source/translations/atomic_fixture.json"
        atomic_target.write_text("old complete content", encoding="utf-8")
        with patch.object(dictionary_builder.os, "replace", side_effect=OSError("busy")):
            try:
                dictionary_builder.write(atomic_target, {"key": "新值"})
            except OSError:
                pass
            else:
                raise AssertionError("Failed atomic replacement was accepted")
        assert atomic_target.read_text(encoding="utf-8") == "old complete content"
        assert not list(atomic_target.parent.glob(atomic_target.name + ".*.tmp"))
        dictionary_builder.write(atomic_target, {"key": "新值"})
        assert json.loads(atomic_target.read_text(encoding="utf-8")) == {"key": "新值"}
        with patch.object(dictionary_builder.os, "replace", side_effect=AssertionError("Unchanged catalog was rewritten")):
            dictionary_builder.write(atomic_target, {"key": "新值"})

        reviewed = root / "source/translations/resource_pairs_zh.json"
        reviewed.write_text('{"translations": {"Open": "打开", "Open": "开启"}}', encoding="utf-8")
        with patch.object(dictionary_builder, "ROOT", root):
            try:
                dictionary_builder.reviewed_translations()
            except ValueError as error:
                assert "Duplicate JSON key" in str(error)
            else:
                raise AssertionError("Duplicate reviewed source key was accepted")
            reviewed.write_text(
                json.dumps({"translations": {"<b>Open</b>": "<i>打开</i>"}}),
                encoding="utf-8",
            )
            try:
                dictionary_builder.reviewed_translations()
            except ValueError as error:
                assert "HTML tag mismatch" in str(error)
            else:
                raise AssertionError("Changed reviewed HTML tags were accepted")
            reviewed.write_text(json.dumps({"translations": {}}), encoding="utf-8")
            terms = root / "source/translations/reviewed_terms_zh.json"
            terms.write_text('{"translations": {"Open": "打开", "Open": "开启"}}', encoding="utf-8")
            try:
                dictionary_builder.reviewed_translations()
            except ValueError as error:
                assert "Duplicate JSON key" in str(error)
            else:
                raise AssertionError("Duplicate reviewed term was accepted")
            terms.write_text('{"translations": {"Open": ""}}', encoding="utf-8")
            try:
                dictionary_builder.reviewed_translations()
            except ValueError as error:
                assert "Invalid reviewed translation" in str(error)
            else:
                raise AssertionError("Empty reviewed term was accepted")
            terms.write_text('{"translations": {"Open": "打开"}}', encoding="utf-8")
            assert dictionary_builder.reviewed_translations() == {"Open": "打开"}

        (extraction / "knobs.json").write_text(
            json.dumps({"classes": ["Blur", "MissingSuffix"]}), encoding="utf-8"
        )
        (root / "source/review").mkdir(parents=True)
        nuke = types.ModuleType("nuke")
        nuke.GUI = False
        nuke.root = lambda: types.SimpleNamespace(name=lambda: "Root")
        nuke.allNodes = lambda: []
        nuke.createNode = lambda class_name, **_: types.SimpleNamespace(
            name=lambda: "Blur1" if class_name == "Blur" else "MissingSuffix"
        )
        deleted = []
        nuke.delete = deleted.append
        path = TOOLS / "node_name_inventory.py"
        with patch.dict("sys.modules", {"nuke": nuke}):
            exec(compile(path.read_text(encoding="utf-8"), str(path), "exec"),
                 {"__file__": str(root / "source/tools/node_name_inventory.py")})
        observed = json.loads((root / "source/review/node_name_inventory.json").read_text(encoding="utf-8"))
        assert observed["names"] == {"Blur": "Blur"}
        assert "MissingSuffix" in observed["failures"] and len(deleted) == 2

        inventory = root / "source/review/node_name_inventory.json"
        header = root / "source/node_names.h"
        header.write_text("existing complete allowlist", encoding="utf-8")
        for data in ({"names": {"Blur": "Blur"}, "failures": {"Grade": "failed"}},
                     {"names": {}, "failures": {}}):
            inventory.write_text(json.dumps(data), encoding="utf-8")
            with patch.object(names_builder, "ROOT", root):
                try:
                    names_builder.main()
                except ValueError:
                    pass
                else:
                    raise AssertionError("Node name builder accepted an incomplete inventory")
            assert header.read_text(encoding="utf-8") == "existing complete allowlist"
    print("PASS dictionary rebuild preserves control origins and refuses partial node names")


if __name__ == "__main__":
    main()
