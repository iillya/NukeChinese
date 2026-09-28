"""The live inventory report must not count catalog presence as visual coverage."""

import importlib.util
import json
from pathlib import Path
from tempfile import TemporaryDirectory

TOOL = Path(__file__).resolve().parents[1] / "tools/audit_live_inventory.py"


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data), encoding="utf-8")


def main():
    spec = importlib.util.spec_from_file_location("audit_live_inventory", TOOL)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with TemporaryDirectory() as directory:
        root = Path(directory)
        write(root / "build/extraction/gui_full.json", {"words": {
            "Input Process": ["QGroupBox:title"],
            "Unknown label": ["QLabel:text"],
            "OCIO": ["QComboBox:enum"],
        }})
        write(root / "source/translations/dictionary_ui_zh.json", {
            "translations": {"Input Process": "输入处理"}})
        write(root / "source/translations/retained_terms.json", {
            "standards": ["OCIO"]})
        rows, counts = module.audit(root)
        assert counts == {
            "catalog_hit_render_unverified": 1,
            "node_instance_rule_render_unverified": 0,
            "retained_review": 1,
            "missing_dictionary": 1,
        }
        assert {row["source"]: row["state"] for row in rows}["Input Process"] == \
            "catalog_hit_render_unverified"
    print("PASS inventory audit separates dictionary, retained and display verification")


if __name__ == "__main__":
    main()
