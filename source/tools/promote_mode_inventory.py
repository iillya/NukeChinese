"""Keep stable, mode-specific GUI evidence from disposable NukeX/Studio sweeps."""

import json
from pathlib import Path

from build_dictionary import read_reviewed_json, write
from promote_gui_inventory import static_source

ROOT = Path(__file__).resolve().parents[2]


def main():
    out = ROOT / "source/review/gui_inventory_modes_20260928.json"
    combined = dict(read_reviewed_json(out)["words"]) if out.exists() else {}
    counts = {}
    for mode in ("nukex", "studio"):
        path = ROOT / f"build/extraction/gui_full_{mode}.json"
        words = json.loads(path.read_text(encoding="utf-8"))["words"]
        if len(words) < 12000:
            raise ValueError(f"Incomplete {mode} GUI sweep: {len(words)} words")
        stable = {source: origins for source, origins in words.items() if static_source(source)}
        counts[mode] = len(stable)
        for source, origins in stable.items():
            kept = combined.setdefault(source, [])
            for origin in origins:
                tagged = f"{mode}:{origin}"
                if tagged not in kept:
                    kept.append(tagged)
    write(out, {"words": combined})
    print({**counts, "union": len(combined)})


if __name__ == "__main__":
    main()
