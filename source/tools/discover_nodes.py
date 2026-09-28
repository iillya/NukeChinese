"""Inventory installed node class candidates in an isolated Nuke terminal."""

import ast
import json
from pathlib import Path
import re
import nuke

ROOT = Path(__file__).resolve().parents[2]
HOST = Path(nuke.EXE_PATH).parent
words = {}
preferences = nuke.toNode("preferences")
if preferences is not None:
    for name, knob in preferences.knobs().items():
        for getter in ("label", "tooltip"):
            try:
                text = getattr(knob, getter)()
                if text:
                    words.setdefault(text, []).append(
                        "Preferences." + name + ":" + getter
                    )
            except (TypeError, ValueError):
                pass
        if isinstance(knob, nuke.Enumeration_Knob):
            for text in knob.values():
                words.setdefault(text, []).append("Preferences." + name + ":enum")
helper = ast.parse(
    (HOST / "plugins/nukescripts/all_plugins.py").read_text(encoding="utf-8")
)
excluded = []
for statement in helper.body:
    if isinstance(statement, ast.Assign) and any(
        isinstance(t, ast.Name) and t.id == "PLUGINS_FILTER" for t in statement.targets
    ):
        excluded = ast.literal_eval(statement.value)
classes = set()
for path in (HOST / "plugins").rglob("*"):
    if path.suffix not in (".dll", ".gizmo"):
        continue
    name = path.stem
    if re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", name) and not any(
        x in name for x in excluded
    ):
        classes.add(name)
out = ROOT / "build/extraction/node_candidates.json"
out.write_text(
    json.dumps(
        {
            "classes": sorted(classes),
            "words": words,
            "preferences_available": preferences is not None,
        },
        ensure_ascii=False,
        indent=2,
    ),
    encoding="utf-8",
)
print(
    "NODE_CANDIDATES",
    len(classes),
    "PREFERENCES",
    preferences is not None,
    len(words),
    flush=True,
)
