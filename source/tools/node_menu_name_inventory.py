"""Capture native Nodes-menu factories in an explicitly disposable GUI session.

The terminal inventory discovers DLL/gizmo filenames, which omits built-in and
OFX factories. Inspect menu source commands without executing them; only literal
single-call constructors are eligible for a separate nuke.createNode probe.
"""

import ast
import json
import os
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
CONSTRUCTORS = {"nuke.createNode", "nukescripts.createNodeLocal"}
# These wrappers were inspected in the installed nukescripts/toolbars.py and
# create.py. Probe only their constructors, never their dialogs or callbacks.
HELPER_FACTORIES = {
    "nukescripts.create_read": ("Read",),
    "nukescripts.udim_import": ("Read",),
    "nukescripts.createCurveTool": ("CurveTool",),
    "nukescripts.createKronos": ("Kronos",),
    "nukescripts.createOFlow": ("OFlow2",),
    "nukescripts.create_time_warp": ("TimeWarp",),
    "nukescripts.create_matrix": ("Matrix",),
    "nukescripts.createPlanartracker": ("Roto",),
    "nukescripts.createUVTile": ("UVTile2",),
    "nukescripts.createPrmanRender": ("PrmanRender",),
    "nukescripts.create_viewsplitjoin": ("OneView", "JoinViews"),
    "nukescripts.toolbar_sticky_note": ("StickyNote",),
    "nukescripts.autoBackdrop": ("BackdropNode",),
    "nukescripts.precomp_selected": ("Precomp",),
    "nuke.collapseToGroup": ("Group",),
    "nuke.collapseToVariableGroup": ("VariableGroup",),
    "nuke.collapseToLiveGroup": ("LiveGroup",),
    "nuke.createLiveInput": ("LiveInput",),
}
REGISTRY_ONLY_EXCLUSIONS = {
    "DrawCursorShaderOp": "Internal cursor-rendering operator; no user node constructor or default-name evidence",
    "ErrorIop": "Internal error operator; no user node constructor or default-name evidence",
    "InternalTimelineDefaultInput": "Internal timeline input operator; no user node constructor or default-name evidence",
    "PrimatteAdjustLighting": "Internal Primatte helper operator; no user node constructor or default-name evidence",
    "ParticleRender": "Internal particle geometry bridge (DDImage/ParticleRender.h); not a menu node constructor",
    "TextureMap": "Internal UI data operator (DDImage/Op.h, Op::get documentation)",
    "TextureSampler": "Internal render sampling operator; no user node constructor or default-name evidence",
}


def constructor_call(command):
    """Parse a native single-call menu command without executing its script."""
    if not isinstance(command, str) or not command.strip():
        return None
    try:
        tree = ast.parse(command.strip())
    except SyntaxError:
        return None
    if len(tree.body) != 1:
        return None
    statement = tree.body[0]
    # Native OFX entries wrap one constructor in the last-hit-group context.
    # Recognize this syntax only; the wrapper itself is never executed.
    if isinstance(statement, ast.With):
        if len(statement.items) != 1 or len(statement.body) != 1:
            return None
        context = statement.items[0]
        if (context.optional_vars is not None
                or ast.dump(context.context_expr) != ast.dump(ast.parse("nuke.lastHitGroup()", mode="eval").body)):
            return None
        statement = statement.body[0]
    if not isinstance(statement, ast.Expr):
        return None
    call = statement.value
    if not isinstance(call, ast.Call) or not isinstance(call.func, ast.Attribute):
        return None
    owner = call.func.value
    if not isinstance(owner, ast.Name):
        return None
    if any(keyword.arg != "inpanel" or not isinstance(keyword.value, ast.Constant)
           or keyword.value.value is not False for keyword in call.keywords):
        return None
    return owner.id + "." + call.func.attr, call.args


def literal_constructor(command):
    parsed = constructor_call(command)
    if not parsed or parsed[0] not in CONSTRUCTORS:
        return None
    args = parsed[1]
    if not 1 <= len(args) <= 3:
        return None
    value = args[0]
    if not isinstance(value, ast.Constant) or not isinstance(value.value, str):
        return None
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.]*", value.value):
        return None
    knobs = ""
    if len(args) >= 2:
        if not isinstance(args[1], ast.Constant) or not isinstance(args[1].value, str):
            return None
        knobs = args[1].value
        # Native presets use these exact literal assignments; arbitrary knob
        # scripts or expressions must never be replayed during an inventory.
        if not re.fullmatch(r"operation [a-z]+ name [A-Za-z_][A-Za-z0-9_]*|mode Edit name GeoEditCamera|classic3D True", knobs):
            return None
    if len(args) == 3 and (not isinstance(args[2], ast.Constant) or args[2].value is not False):
        return None
    return value.value, knobs


def literal_factory(command):
    constructor = literal_constructor(command)
    return constructor[0] if constructor else None


def helper_factories(command):
    parsed = constructor_call(command)
    if not parsed:
        return ()
    function, args = parsed
    if function == "nukescripts.create_read" and len(args) == 1:
        return ("DeepRead",) if isinstance(args[0], ast.Constant) and args[0].value == "DeepRead" else ()
    if function == "nuke.tcl" and len(args) == 1:
        value = args[0]
        return (value.value,) if isinstance(value, ast.Constant) and value.value in {"IBKColourV3", "IBKGizmoV3"} else ()
    return HELPER_FACTORIES.get(function, ()) if not args else ()


def registered_ops(plugins):
    # nuke.plugins(REGISTERED) documents registered Ops as names without paths
    # or file extensions. Keep full plugin paths so directories cannot be
    # mistaken for Ops, as happens with the NODIR flag.
    return sorted({name for name in plugins if re.fullmatch(
        r"[A-Za-z_][A-Za-z0-9_]*|OFX[A-Za-z0-9_.]+", name)})


def main():
    import nuke

    def require_empty_session():
        if (not nuke.GUI or os.environ.get("NUKE_CHINESE_INVENTORY") != "1"
                or nuke.root().name() != "Root"
                or any(node.Class() != "Viewer" for node in nuke.allNodes())):
            raise RuntimeError("Menu name inventory requires an explicitly enabled empty disposable GUI session")

    require_empty_session()
    existing = json.loads(
        (ROOT / "source/review/node_name_inventory.json").read_text(encoding="utf-8")
    )["names"]
    terminal_classes = set(json.loads(
        (ROOT / "build/extraction/knobs.json").read_text(encoding="utf-8")
    )["classes"])
    report = {
        "source": "Native Nodes menu scripts and nuke.createNode in an empty disposable GUI",
        "nuke_version": nuke.NUKE_VERSION_STRING,
        "entries": [], "factories": {}, "presets": {}, "failures": {},
    }

    def visit(menu, parent):
        for item in menu.items():
            path = parent + "/" + item.name()
            if isinstance(item, nuke.Menu):
                visit(item, path)
                continue
            try:
                command = item.script()
            except RuntimeError as error:
                report["entries"].append({
                    "path": path, "label": item.name(),
                    "excluded_reason": "Menu item exposes no script command: " + str(error),
                })
                continue
            entry = {"path": path, "label": item.name(), "command": command if isinstance(command, str) else repr(command)}
            constructor = literal_constructor(command)
            factories = (constructor[0],) if constructor else helper_factories(command)
            if factories:
                entry["factories"] = list(factories)
                for factory in factories:
                    report["factories"].setdefault(factory, {"menu_paths": []})["menu_paths"].append(path)
                if constructor and constructor[1]:
                    report["presets"][path] = {"factory": constructor[0], "knobs": constructor[1]}
                    entry["preset"] = path
            else:
                parsed = constructor_call(command)
                entry["excluded_reason"] = (
                    "Toolset loads a saved graph with authored names, not a native default-name factory"
                    if parsed and parsed[0] == "nuke.loadToolset" else
                    "Not a single literal native node constructor; menu command is never executed by this inventory"
                )
            report["entries"].append(entry)

    visit(nuke.menu("Nodes"), "Nodes")
    plugins = nuke.plugins(nuke.ALL | nuke.REGISTERED | nuke.NOREADERWRITER)
    report["registry"] = {
        "api": "nuke.plugins(nuke.ALL | nuke.REGISTERED | nuke.NOREADERWRITER)",
        "raw": plugins, "registered_ops": registered_ops(plugins),
    }
    for factory in report["registry"]["registered_ops"]:
        report["factories"].setdefault(factory, {"menu_paths": []})
    for factory, data in sorted(report["factories"].items()):
        require_empty_session()
        if not data["menu_paths"] and factory in REGISTRY_ONLY_EXCLUSIONS:
            data.update(status="excluded", excluded_reason=REGISTRY_ONLY_EXCLUSIONS[factory])
            continue
        if factory in existing and factory in terminal_classes:
            data.update(status="existing_inventory", base=existing[factory])
            continue
        node = None
        try:
            node = nuke.createNode(factory, inpanel=False)
            name = node.name()
            match = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*?)([0-9]+)", name)
            if not match:
                raise ValueError(f"Native default name has no supported numeric suffix: {name!r}")
            data.update(status="observed", **{"class": node.Class()}, default_name=name, base=match.group(1))
        except Exception as error:
            data["status"] = "failed"
            report["failures"][factory] = str(error)
            data["excluded_reason"] = "Native constructor failed in this host; no default name was observed: " + str(error)
            if str(error).endswith(": Unknown command"):
                data["excluded_reason"] = "Installed menu references an unavailable native factory: " + str(error)
        finally:
            if node is not None:
                nuke.delete(node)
    for path, data in sorted(report["presets"].items()):
        require_empty_session()
        node = None
        try:
            node = nuke.createNode(data["factory"], data["knobs"], inpanel=False)
            name = node.name()
            match = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*?)([0-9]*)", name)
            if not match:
                raise ValueError(f"Unsupported native preset name: {name!r}")
            data.update(status="observed", **{"class": node.Class()}, default_name=name, base=match.group(1))
        except Exception as error:
            data["status"] = "failed"
            report["failures"][path] = str(error)
        finally:
            if node is not None:
                nuke.delete(node)
    require_empty_session()
    output = ROOT / "source/review/node_menu_factory_inventory.json"
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("NODE_MENU_FACTORIES", len(report["factories"]), "FAILURES", len(report["failures"]), flush=True)


if __name__ == "__main__":
    main()
