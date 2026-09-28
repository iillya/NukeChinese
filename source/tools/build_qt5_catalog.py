"""Extract Qt 5.15.2 labels for the separately packaged Nuke 15 hook.

The Qt 6 catalog remains untouched; each hook reads its own directory.
"""

from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

from build_dictionary import ROOT, placeholders, write

QT5 = ROOT.parent / "_ThirdParty/Qt/5.15.2/msvc2019_64"
OUTPUT = ROOT / "build/compat/qt5.15.2/dictionary_qm_zh.json"


def extract(qm, converter):
    with tempfile.TemporaryDirectory(prefix="nuke-qt5-catalog-") as folder:
        ts = Path(folder) / "catalog.ts"
        subprocess.run([str(converter), "-i", str(qm), "-o", str(ts)], check=True)
        translations = {}
        for message in ET.parse(ts).iter("message"):
            source = message.find("source")
            target = message.find("translation")
            if source is None or target is None or list(target) or target.get("type") in {
                "unfinished", "obsolete", "vanished",
            }:
                continue
            english, chinese = source.text or "", target.text or ""
            if english and chinese and placeholders(english) == placeholders(chinese):
                translations.setdefault(english, set()).add(chinese)
        return translations


def main():
    qm = QT5 / "translations/qt_zh_CN.qm"
    converter = QT5 / "bin/lconvert.exe"
    if not qm.is_file() or not converter.is_file():
        raise FileNotFoundError("Qt 5.15.2 MSVC Chinese catalog or lconvert is missing")
    candidates = extract(qm, converter)
    # A source with divergent context translations needs human review rather
    # than an arbitrary choice in the context-free runtime dictionary.
    accepted = {source: next(iter(targets)) for source, targets in candidates.items()
                if len(targets) == 1}
    write(OUTPUT, {
        "schema": "sp-translation-v1", "language": "zh-CN",
        "id": "qt-5.15.2-official", "translations": dict(sorted(accepted.items())),
    })
    print(f"Qt 5.15.2 catalog: {len(accepted)} exact entries; "
          f"{sum(len(targets) > 1 for targets in candidates.values())} ambiguous excluded")


if __name__ == "__main__":
    main()
