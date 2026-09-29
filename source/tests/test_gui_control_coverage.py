"""Verify that a dictionary hit is not mistaken for a painted translation."""

import json
from pathlib import Path
from tempfile import TemporaryDirectory
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from audit_gui_controls import audit  # noqa: E402


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")


def main():
    with TemporaryDirectory() as directory:
        root = Path(directory)
        write(root / "source/translations/dictionary_ui_zh.json", {
            "translations": {"Input Setup": "输入设置", "center <i>f</i>-stop": "中心光圈值"}
        })
        write(root / "source/translations/retained_terms.json", {
            "standards": ["Alembic"]
        })
        write(root / "build/extraction/knobs.json", {
            "words": {"center <i>f</i>-stop": ["Viewer.center_fstop:label"]}
        })
        write(root / "source/review/node_name_inventory.json", {
            "names": {"Viewer": "Viewer"}
        })
        inventory = root / "build/extraction/gui.json"
        write(inventory, {"words": {
            "<b>Input Setup": ["QLabel:text"],
            "center <i>f</i>-stop": ["QLabel:text"],
            "Alembic": ["QLabel:text"],
            "clip_warning": ["QLabel:text"],
            "Memory: 1.1 GB (1.7%) CPU: 17.2% Disk: 0.0 MB/s Network: 0.0 MB/s": ["QLabel:text"],
            "C:/example/show.nk": ["QMenu:action:text"],
            "F11": ["QMenu:action:text"],
            "root.format 2048x1556": ["QLabel:text"],
            "?": ["QLabel:text"],
            "Viewer2": ["QTabBar:tab"],
            "Channel Count: 26": ["QLabel:text"],
            "Unreviewed Heading": ["QLabel:text"],
            "Knob tooltip": ["QLabel:toolTip"],
        }})
        paint = root / "build/extraction/paint.json"
        write(paint, {"entries": [
            {"source": "<b>Input Setup", "translated": 2, "known_but_missed": 0},
            {"source": "center <i>f</i>-stop", "translated": 0, "known_but_missed": 1},
            {"source": "clip_warning", "translated": 1, "known_but_missed": 0},
        ]})
        rows, summary = audit(inventory, paint, root)
        by_source = {row["source"]: row for row in rows}
        assert by_source["<b>Input Setup"]["status"] == "painted_zh"
        assert by_source["<b>Input Setup"]["translation"] == "<b>输入设置"
        assert by_source["center <i>f</i>-stop"]["status"] == "catalogued_unobserved"
        assert by_source["center <i>f</i>-stop"]["known_but_missed"] == 1
        assert by_source["center <i>f</i>-stop"]["knobs"] == "Viewer.center_fstop:label"
        assert by_source["Alembic"]["status"] == "retained"
        assert by_source["clip_warning"]["status"] == "painted_zh"
        for source in ("Memory: 1.1 GB (1.7%) CPU: 17.2% Disk: 0.0 MB/s Network: 0.0 MB/s",
                       "C:/example/show.nk", "F11", "root.format 2048x1556", "?",
                       "Channel Count: 26"):
            assert by_source[source]["status"] == "display_data"
        assert by_source["Viewer2"]["status"] == "node_alias"
        assert by_source["Unreviewed Heading"]["status"] == "needs_review"
        assert "Knob tooltip" not in by_source
        assert summary["known_but_missed_paint_calls"] == 1
        print("PASS full control audit distinguishes painted, catalogued, retained and missing text")


if __name__ == "__main__":
    main()
