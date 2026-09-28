"""Inspect native default node names in an isolated Nuke terminal session.

The knobs.json DLL/gizmo candidate set is only the terminal portion. Follow this
with node_menu_name_inventory.py in an empty disposable GUI, then run
build_node_names.py --sync-menu to merge observed menu/registered factories.
"""

import json
from pathlib import Path
import re
import nuke

if nuke.GUI or nuke.root().name() != "Root" or nuke.allNodes():
    raise RuntimeError("Node name inventory requires an empty Nuke -t session")

ROOT = Path(__file__).resolve().parents[2]
classes = json.loads(
    (ROOT / "build/extraction/knobs.json").read_text(encoding="utf-8")
)["classes"]
names, failures = {}, {}
for cls in classes:
    node = None
    try:
        node = nuke.createNode(cls, inpanel=False)
        name = node.name()
        match = re.fullmatch(r"(.+?)([0-9]+)", name)
        if not match:
            raise ValueError(f"Native default name has no numeric suffix: {name!r}")
        names[cls] = match.group(1)
    except Exception as error:
        failures[cls] = str(error)
    finally:
        if node is not None:
            nuke.delete(node)
output = ROOT / "source/review/node_name_inventory.json"
output.write_text(
    json.dumps({"names": names, "failures": failures}, ensure_ascii=False, indent=2)
    + "\n",
    encoding="utf-8",
)
print("NODE_NAMES", len(names), "FAILURES", len(failures), flush=True)
