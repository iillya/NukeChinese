"""Promote a completed disposable native GUI sweep into reviewed candidates.

Only exact tooltip wrappers whose bodies already have reviewed translations are
composed automatically. Host identifiers in <b>...</b> remain unchanged.
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "source"))
from tools.build_dictionary import checked_pair, read_reviewed_json, reviewed_translations, write

RICH = re.compile(r"^(<b>[^<]+</b><br\s*/?>)(.*)$", re.S)


def static_source(source):
    if not isinstance(source, str) or "\ufffd" in source or not re.search("[A-Za-z]", source):
        return False
    if re.search("[\u3400-\u9fff]", source):
        return False
    if source.startswith(("Memory:", "C:/", "C:\\", "root.")):
        return False
    if re.fullmatch(r"(?:Untitled - Nuke|Channel Count: \d+|\(?[A-Za-z_]+\d+\)?)", source):
        return False
    return True


def main():
    report = json.loads((ROOT / "build/extraction/full_panel_exploration.json").read_text(encoding="utf-8"))
    if len(report["nodes"]) != 534 or report["errors"] or report["words_added"] < 10000:
        raise ValueError("Native GUI sweep is incomplete; refusing promotion")
    captured = json.loads((ROOT / "build/extraction/gui_full_native.json").read_text(encoding="utf-8"))["words"]
    inventory_path = ROOT / "source/review/gui_inventory_native_20260928.json"
    previous_stable = (
        read_reviewed_json(inventory_path)["words"] if inventory_path.exists() else {}
    )
    stable = dict(previous_stable)
    for source, origins in captured.items():
        if static_source(source):
            kept = stable.setdefault(source, [])
            for origin in origins:
                if origin not in kept:
                    kept.append(origin)

    generated_path = ROOT / "source/translations/live_tooltip_wrappers_zh.json"
    previous = read_reviewed_json(generated_path)["translations"] if generated_path.exists() else {}
    reviewed = reviewed_translations()
    if not previous.keys() <= stable.keys():
        raise ValueError("Reviewed tooltip wrapper lacks native GUI evidence")
    reviewed_bodies = {}
    for known_source, known_target in reviewed.items():
        source_match = RICH.fullmatch(known_source)
        target_match = RICH.fullmatch(known_target)
        if source_match and target_match:
            reviewed_bodies.setdefault(source_match.group(2), set()).add(target_match.group(2))
    wrappers = dict(previous)
    for source in stable:
        match = RICH.fullmatch(source)
        if not match or source in reviewed:
            continue
        body = match.group(2)
        translated_body = reviewed.get(body)
        if not translated_body and len(reviewed_bodies.get(body, ())) == 1:
            translated_body = next(iter(reviewed_bodies[body]))
        if not translated_body or not re.search("[\u3400-\u9fff]", translated_body):
            continue
        target = match.group(1) + translated_body
        checked_pair(source, target, "native GUI reviewed tooltip wrapper")
        wrappers[source] = target
    write(inventory_path, {"words": stable})
    write(ROOT / "source/translations/live_tooltip_wrappers_zh.json", {
        "schema": "sp-translation-v1",
        "translations": wrappers,
    })
    print(f"stable GUI labels {len(stable)}; exact reviewed tooltip wrappers {len(wrappers)}")


if __name__ == "__main__":
    main()
