"""Turn the optional Nuke paint trace into a short, actionable gap list."""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def summarize(trace):
    groups = {"catalog_hit_but_draw_missed": [], "unknown_english_drawn": []}
    if trace.get("schema") != "nuke-paint-audit-v1":
        raise ValueError("Unsupported paint audit")
    for entry in trace.get("entries", []):
        source = entry["source"]
        if entry["known_but_missed"]:
            groups["catalog_hit_but_draw_missed"].append(entry)
        elif entry["unknown"] and not entry["translated"]:
            groups["unknown_english_drawn"].append(entry)
    for entries in groups.values():
        entries.sort(key=lambda row: -max(row["known_but_missed"], row["unknown"]))
    return groups


def main():
    traces = sorted((Path.home() / "Desktop").glob("Nuke_render_audit_*.json"))
    if not traces:
        raise FileNotFoundError("No Nuke render audit found on Desktop")
    findings = {"catalog_hit_but_draw_missed": [], "unknown_english_drawn": []}
    for trace in traces:
        batch = summarize(json.loads(trace.read_text(encoding="utf-8")))
        for key, entries in batch.items():
            findings[key].extend({**entry, "trace": trace.name} for entry in entries)
    out = ROOT / "source/review/render_audit_findings.json"
    out.write_text(json.dumps(findings, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print({key: len(value) for key, value in findings.items()})


if __name__ == "__main__":
    main()
