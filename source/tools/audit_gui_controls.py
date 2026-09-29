"""Join Nuke's full Qt control inventory with catalog and paint observations.

Run after gui_inventory.py in a disposable GUI session. A catalog hit alone is
not proof that a control was translated: only the paint audit can show that.
"""

import argparse
import csv
import json
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def display_translation(source, catalog):
    exact = catalog.get(source, "")
    if exact:
        return exact
    if source.startswith("<b>"):
        closed = source.endswith("</b>")
        body = source[3:-4] if closed else source[3:]
        if body and "<" not in body and ">" not in body:
            plain = catalog.get(body, "")
            if plain:
                return "<b>" + plain + ("</b>" if closed else "")
    return ""


def is_control_origin(origin):
    return origin.endswith((":text", ":title", ":tab", ":enum"))


def is_display_data(source):
    """Classify generated values without suppressing human-readable gaps."""
    return (not re.search(r"[A-Za-z]", source)
            or bool(re.match(r"^[A-Za-z]:[/\\]", source))
            or bool(re.fullmatch(r"F\d+", source))
            or bool(re.fullmatch(r"Channel Count: \d+", source))
            or bool(re.fullmatch(r"root\.(?:proxy_)?format \d+x\d+", source))
            or bool(re.fullmatch(
                r"Memory: .* CPU: .* Disk: .* Network: .*", source)))


def audit(inventory_path, paint_path=None, root=ROOT):
    words = json.loads(inventory_path.read_text(encoding="utf-8"))["words"]
    catalog = json.loads((root / "source/translations/dictionary_ui_zh.json")
                         .read_text(encoding="utf-8"))["translations"]
    retained_data = json.loads((root / "source/translations/retained_terms.json")
                               .read_text(encoding="utf-8"))
    retained = {term for group in retained_data.values()
                if isinstance(group, list) for term in group}
    knob_words = json.loads((root / "build/extraction/knobs.json")
                            .read_text(encoding="utf-8"))["words"]
    node_names = set(json.loads((root / "source/review/node_name_inventory.json")
                                .read_text(encoding="utf-8"))["names"].values())
    paint_paths = ([paint_path] if isinstance(paint_path, Path) else paint_path) or []
    painted = {}
    for path in paint_paths:
        if not path.exists():
            continue
        for entry in json.loads(path.read_text(encoding="utf-8"))["entries"]:
            observation = painted.setdefault(entry["source"],
                                             {"translated": 0, "known_but_missed": 0})
            for key in ("translated", "known_but_missed"):
                observation[key] += entry.get(key, 0)
    counts = {name: 0 for name in ("painted_zh", "catalogued_unobserved",
                                   "retained", "display_data", "node_alias",
                                   "needs_review",
                                   "already_chinese")}
    rows = []
    for source, origins in sorted(words.items()):
        control_origins = [origin for origin in origins if is_control_origin(origin)]
        if not control_origins:
            continue
        translation = display_translation(source, catalog)
        observation = painted.get(source, {})
        if observation.get("translated", 0):
            status = "painted_zh"
        elif translation:
            status = "catalogued_unobserved"
        elif source in retained or (source.startswith("<b>") and source[3:] in retained):
            status = "retained"
        elif any("\u3400" <= ch <= "\u9fff" for ch in source):
            status = "already_chinese"
        elif is_display_data(source):
            status = "display_data"
        elif (match := re.fullmatch(r"(.+?)(\d+)", source)) and match.group(1) in node_names:
            status = "node_alias"
        else:
            status = "needs_review"
        counts[status] += 1
        rows.append({"source": source, "status": status,
                     "translation": translation,
                     "origins": " | ".join(control_origins),
                     "knobs": " | ".join(knob_words.get(source, [])),
                     "painted_count": observation.get("translated", 0),
                     "known_but_missed": observation.get("known_but_missed", 0)})
    summary = {"inventory": str(inventory_path),
               "paint_audits": [str(path) for path in paint_paths],
               "control_strings": len(rows), "paint_strings": len(painted),
               "known_but_missed_paint_calls": sum(
                   entry.get("known_but_missed", 0) for entry in painted.values()),
               **counts}
    return rows, summary


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--inventory", type=Path, required=True)
    parser.add_argument("--paint", type=Path, nargs="+")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    rows, summary = audit(args.inventory, args.paint)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]) if rows else
                                ["source", "status", "translation", "origins",
                                 "knobs", "painted_count", "known_but_missed"])
        writer.writeheader()
        writer.writerows(rows)
    summary_path = args.output.with_suffix(".json")
    summary_path.write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n",
                            encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False))


if __name__ == "__main__":
    main()
