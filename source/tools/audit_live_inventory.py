"""Classify captured GUI labels without equating dictionary hits with rendered Chinese.

The input is a disposable-session GUI inventory. No Nuke process or project is
opened by this report generator. Review the output before adding translations:
fonts, file paths, color spaces and parameter IDs are valid English values.
"""

import csv
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]


def audit(root=ROOT):
    inventory = json.loads((root / "build/extraction/gui_full.json").read_text(encoding="utf-8"))["words"]
    catalog = json.loads((root / "source/translations/dictionary_ui_zh.json").read_text(encoding="utf-8"))["translations"]
    retained_data = json.loads((root / "source/translations/retained_terms.json").read_text(encoding="utf-8"))
    retained = {term for terms in retained_data.values() if isinstance(terms, list) for term in terms}
    native_path = root / "source/review/node_name_inventory.json"
    native_bases = (
        set(json.loads(native_path.read_text(encoding="utf-8"))["names"].values())
        if native_path.exists() else set()
    )
    native_instance = (
        re.compile(r"^(?:" + "|".join(
            re.escape(base) for base in sorted(native_bases, key=len, reverse=True)
        ) + r")\d+(?:_\d+)?\*?$") if native_bases else None
    )
    rows = []
    counts = {"catalog_hit_render_unverified": 0, "node_instance_rule_render_unverified": 0,
              "retained_review": 0, "missing_dictionary": 0}
    for source, origins in sorted(inventory.items()):
        if source in catalog:
            state = "catalog_hit_render_unverified"
        elif native_instance and native_instance.fullmatch(source):
            state = "node_instance_rule_render_unverified"
        elif source in retained:
            state = "retained_review"
        else:
            state = "missing_dictionary"
        counts[state] += 1
        rows.append({"source": source, "state": state,
                     "translation": catalog.get(source, ""),
                     "origins": " | ".join(map(str, origins))})
    return rows, counts


def main():
    rows, counts = audit()
    out = ROOT / "source/review/live_inventory_audit.csv"
    with out.open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=["source", "state", "translation", "origins"])
        writer.writeheader()
        writer.writerows(rows)
    summary = {
        "captured": len(rows), **counts,
        "interpretation": "Catalog hits require display-path verification; missing terms include technical values requiring review.",
        "source": "build/extraction/gui_full.json",
    }
    (ROOT / "source/review/live_inventory_audit_summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(json.dumps(summary, ensure_ascii=False))


if __name__ == "__main__":
    main()
