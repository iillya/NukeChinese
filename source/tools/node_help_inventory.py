"""Read native node help text in an empty isolated Nuke terminal session."""

import json
from pathlib import Path
import nuke

if nuke.GUI or nuke.root().name() != "Root" or nuke.allNodes():
    raise RuntimeError("Node help inventory requires an empty Nuke -t session")

root = Path(__file__).resolve().parents[2]
classes = json.loads(
    (root / "build/extraction/knobs.json").read_text(encoding="utf-8")
)["classes"]
words, failures = {}, {}
out = root / "build/extraction/node_help_ui.json"


def save():
    out.write_text(
        json.dumps({"words": words, "failures": failures}, ensure_ascii=False, indent=2)
        + "\n",
        encoding="utf-8",
    )


for index, cls in enumerate(classes):
    node = None
    try:
        node = nuke.createNode(cls, inpanel=False)
        text = node.help()
        if isinstance(text, str) and text.strip() and len(text) < 10000:
            words.setdefault(text.strip(), []).append(cls + ":help")
    except Exception as error:
        failures[cls] = str(error)
    finally:
        if node is not None:
            nuke.delete(node)
    if index % 20 == 0:
        save()
save()
print("NODE_HELP_STRINGS", len(words), len(failures), flush=True)
