"""Read preference knob display metadata in an isolated Nuke process."""
import json
from pathlib import Path
import nuke

root = Path(__file__).resolve().parents[2]
words = {}
node = nuke.toNode("preferences")
if node is None:
    raise RuntimeError("Nuke preference metadata is unavailable")
for name, knob in node.knobs().items():
    fields = [("label", knob.label), ("tooltip", knob.tooltip)]
    if isinstance(knob, nuke.Enumeration_Knob):
        fields.append(("enum", knob.values))
    for field, reader in fields:
        try:
            result = reader()
        except TypeError:
            result = reader(0)
        for text in result if isinstance(result, (list, tuple)) else [result]:
            if isinstance(text, str) and text.strip():
                words.setdefault(text.strip(), []).append(f"preferences.{name}:{field}")
out = root / "build/extraction/preferences_ui.json"
out.write_text(json.dumps({"words": words}, ensure_ascii=False, indent=2), encoding="utf-8")
print("PREFERENCE_DISPLAY_STRINGS", len(words), flush=True)
