"""Paint audits separate hook failures from genuinely unknown drawn strings."""

import importlib.util
from pathlib import Path

TOOL = Path(__file__).resolve().parents[1] / "tools/summarize_render_audit.py"


def main():
    spec = importlib.util.spec_from_file_location("summarize_render_audit", TOOL)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    report = module.summarize({"schema": "nuke-paint-audit-v1", "entries": [
        {"source": "Input Process", "translated": 0, "known_but_missed": 4, "unknown": 0},
        {"source": "New Label", "translated": 0, "known_but_missed": 0, "unknown": 3},
        {"source": "3D View", "translated": 8, "known_but_missed": 0, "unknown": 0},
    ]})
    assert [x["source"] for x in report["catalog_hit_but_draw_missed"]] == ["Input Process"]
    assert [x["source"] for x in report["unknown_english_drawn"]] == ["New Label"]
    print("PASS paint audit categorizes known missed and unknown drawn text")


if __name__ == "__main__":
    main()
