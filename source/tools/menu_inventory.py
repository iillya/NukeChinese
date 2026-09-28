"""Audit installed Python menu labels without executing vendor scripts."""

import ast
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = Path("C:/Program Files/Nuke17.1v2/plugins")
RETAINED = {"3D", "OCIO", "RenderMan", "Nukepedia"}


def main():
    words, errors = {}, []
    files = 0
    for path in HOST.rglob("*.py"):
        files += 1
        try:
            tree = ast.parse(path.read_text(encoding="utf-8-sig"))
        except (SyntaxError, UnicodeError, OSError) as error:
            errors.append([str(path), str(error)])
            continue
        for call in ast.walk(tree):
            if not isinstance(call, ast.Call) or not isinstance(call.func, ast.Attribute):
                continue
            if call.func.attr not in ("addMenu", "addCommand") or not call.args:
                continue
            arg = call.args[0]
            if not isinstance(arg, ast.Constant) or not isinstance(arg.value, str):
                continue
            # Escaped slashes belong to the label (On/Off), not a submenu path.
            for label in re.split(r"(?<!\\)/", arg.value):
                label = label.replace("\\/", "/")
                if label and label != "-" and not label.startswith("@recent_file"):
                    words.setdefault(label, []).append(str(path.relative_to(HOST)))
    ui = json.loads(
        (ROOT / "source/translations/dictionary_ui_zh.json").read_text(encoding="utf-8")
    )["translations"]
    missing = {s: p for s, p in words.items() if s not in ui and s not in RETAINED}
    report = {
        "files": files,
        "labels": len(words),
        "parse_errors": errors,
        "untranslated": missing,
    }
    (ROOT / "source/review/all_plugin_menu_audit.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(json.dumps(report, ensure_ascii=False))


if __name__ == "__main__":
    main()
