"""Inspect native operation values in an empty Nuke -t session; never open comps."""

import json
from pathlib import Path
import nuke

if nuke.GUI or nuke.root().name() != "Root" or nuke.allNodes():
    raise RuntimeError("Node caption inventory requires an empty Nuke -t session")

ROOT = Path(__file__).resolve().parents[2]
classes = json.loads(
    (ROOT / "build/extraction/knobs.json").read_text(encoding="utf-8")
)["classes"]
report = {"classes_checked": 0, "operations": {}, "failures": {}}
for class_name in classes:
    node = None
    try:
        node = nuke.createNode(class_name, inpanel=False)
        report["classes_checked"] += 1
        knob = node.knob("operation")
        if not isinstance(knob, nuke.Enumeration_Knob):
            continue
        entries = []
        for index, display in enumerate(knob.values()):
            knob.setValue(index)
            entries.append({"display": display, "value": knob.value()})
        report["operations"][class_name] = {
            "class": node.Class(), "default_name": node.name(), "values": entries
        }
    except Exception as error:
        report["failures"][class_name] = str(error)
    finally:
        if node is not None:
            nuke.delete(node)

(ROOT / "source/review/node_caption_inventory.json").write_text(
    json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
)
print(
    "CAPTION_INVENTORY", report["classes_checked"],
    "OPERATION_CLASSES", len(report["operations"]),
    "FAILURES", len(report["failures"]), flush=True
)
