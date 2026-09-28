"""Read Nuke resources and PE display-string candidates; never load plug-ins."""

from __future__ import annotations
import ast
import hashlib
import json
import re
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = Path(r"C:\Program Files\Nuke17.1v2")
OUT = ROOT / "build/extraction"


def sections(data):
    nt = struct.unpack_from("<I", data, 0x3C)[0]
    if data[nt : nt + 4] != b"PE\0\0":
        raise ValueError("Not PE")
    count = struct.unpack_from("<H", data, nt + 6)[0]
    offset = nt + 24 + struct.unpack_from("<H", data, nt + 20)[0]
    for i in range(count):
        entry = offset + 40 * i
        name = data[entry : entry + 8].rstrip(b"\0").decode("ascii")
        _, _, size, raw = struct.unpack_from("<IIII", data, entry + 8)
        yield name, raw, size


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    fixed = [
        "Nuke17.1.exe",
        "DDImage.dll",
        "UI.dll",
        "studio-17.1.2.dll",
        "nuke-17.1.2.dll",
        "Qt6Core.dll",
        "Qt6Gui.dll",
        "Qt6Widgets.dll",
        "Qt6Qml.dll",
        "Qt6Quick.dll",
        "Qt6QuickWidgets.dll",
    ]
    hashes = {
        name: hashlib.sha256((HOST / name).read_bytes()).hexdigest() for name in fixed
    }
    baseline = OUT / "host_hashes.json"
    if baseline.exists():
        previous = json.loads(baseline.read_text())
        if any(hashes.get(name) != digest for name, digest in previous.items()):
            raise RuntimeError("Original host hashes changed; review before rebuilding inventory")
    words, priority = {}, set()

    def add(text, origin, important=False):
        text = text.strip()
        if not 2 <= len(text) <= 2400 or not re.search("[A-Za-z]", text):
            return
        if "\ufffd" in text or re.search(r"^[?@]|https?://|[A-Za-z]:\\|::", text):
            return
        words.setdefault(text, set()).add(origin)
        if important:
            priority.add(text)

    # Python menu commands and panel labels, not code strings or knob IDs.
    script_roots = [HOST / "plugins", HOST / "pythonextensions/site-packages/hiero"]
    script_files = sorted(
        {path for base in script_roots for path in base.rglob("*.py")}
    )
    for path in script_files:
        try:
            tree = ast.parse(path.read_text(encoding="utf-8-sig", errors="replace"))
        except (SyntaxError, ValueError):
            continue
        origin = str(path.relative_to(HOST))
        for node in ast.walk(tree):
            if not isinstance(node, ast.Call):
                continue
            method = (node.func.attr if isinstance(node.func, ast.Attribute)
                      else node.func.id if isinstance(node.func, ast.Name) else "")
            if method in {"addCommand", "addMenu", "addAction"}:
                if (
                    node.args
                    and isinstance(node.args[0], ast.Constant)
                    and isinstance(node.args[0].value, str)
                ):
                    for part in re.split(r"(?<!\\)/", node.args[0].value):
                        if not part.startswith(("@", "-")):
                            add(part.replace("\\/", "/"), origin, True)
            if method in {
                "setTitle",
                "setText",
                "setLabel",
                "setToolTip",
                "setWindowTitle",
                "setPlaceholderText",
                "setStatusTip",
                "setWhatsThis",
                "addItem",
                "QLabel",
                "QPushButton",
                "QRadioButton",
                "QCheckBox",
                "QGroupBox",
                "QAction",
                "message",
                "ask",
                "getInput",
                "getFilename",
                "getClipname",
                "Panel",
            }:
                if (
                    node.args
                    and isinstance(node.args[0], ast.Constant)
                    and isinstance(node.args[0].value, str)
                ):
                    add(node.args[0].value, origin, True)
            if method in {"addTab", "setTabText"} and len(node.args) > 1:
                if isinstance(node.args[1], ast.Constant) and isinstance(
                    node.args[1].value, str
                ):
                    add(node.args[1].value, origin, True)
            if (
                method in {"addItems", "setHeaderLabels"}
                and node.args
                and isinstance(node.args[0], (ast.List, ast.Tuple))
            ):
                for item in node.args[0].elts:
                    if isinstance(item, ast.Constant) and isinstance(item.value, str):
                        add(item.value, origin, True)
            if method in {"question", "warning", "critical", "information"}:
                for item in node.args[1:3]:
                    if isinstance(item, ast.Constant) and isinstance(item.value, str):
                        add(item.value, origin, True)
            if method.endswith("_Knob") and len(node.args) >= 2:
                if isinstance(node.args[1], ast.Constant) and isinstance(
                    node.args[1].value, str
                ):
                    add(node.args[1].value, origin, True)
    for path in (HOST / "plugins").rglob("*.ui"):
        for node in ET.parse(path).iter("string"):
            if node.get("notr") != "true":
                add(node.text or "", str(path.relative_to(HOST)), True)
    binaries = [HOST / name for name in fixed[:5]] + sorted(
        (HOST / "plugins").rglob("*.dll")
    )
    for path in binaries:
        data = path.read_bytes()
        try:
            chunks = list(sections(data))
        except (ValueError, struct.error):
            continue
        origin = str(path.relative_to(HOST))
        for name, raw, size in chunks:
            if name not in {".rdata", ".data"}:
                continue
            chunk = data[raw : raw + size]
            strings = [
                m.group()[:-1].decode("ascii")
                for m in re.finditer(rb"[\x20-\x7e]{2,2400}\x00", chunk)
            ]
            strings += [
                m.group().decode("utf-16-le").rstrip("\0")
                for m in re.finditer(rb"(?:[\x20-\x7e]\x00){2,2400}\x00\x00", chunk)
            ]
            for text in strings:
                if not re.match(r"^[A-Za-z &(]", text):
                    continue
                if re.fullmatch(r"(?:Q[A-Z]|DD|Fn|OFX|Py|std)[A-Za-z0-9_]+", text):
                    continue
                if re.search(
                    r"[/\\{}=]|__[A-Za-z]|[A-Za-z]_+[A-Za-z]", text
                ) and not text.startswith("<"):
                    continue
                add(text, origin)
    live = OUT / "live_ui.json"
    if live.is_file():
        for text in json.loads(live.read_text(encoding="utf-8")).get("words", {}):
            add(text, "live UI", True)
    (OUT / "display_inventory.json").write_text(
        json.dumps(
            {s: sorted(o) for s, o in sorted(words.items())},
            ensure_ascii=False,
            indent=2,
        ),
        encoding="utf-8",
    )
    (OUT / "priority_ui.json").write_text(
        json.dumps(sorted(priority), ensure_ascii=False, indent=2), encoding="utf-8"
    )
    baseline.write_text(json.dumps(hashes, indent=2), encoding="utf-8")
    print(
        f"{len(words)} candidates; {len(priority)} menu/panel labels; {len(binaries)} binaries inspected"
    )


if __name__ == "__main__":
    main()
