"""Read declarative gizmo labels/help without evaluating Tcl or plug-in code."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = Path(r"C:\Program Files\Nuke17.1v2")


def words(text, limit=None):
    result = []
    i = 0
    while i < len(text):
        if text[i].isspace():
            i += 1
            continue
        mode = text[i] if text[i] in '{"' else ''
        depth = 1
        value = []
        if mode:
            i += 1
        while i < len(text):
            char = text[i]
            if char == '\\' and i + 1 < len(text):
                following = text[i + 1]
                value.append('\\' + following if mode == '{' else {'n': '\n', 't': '\t', 'r': '\r'}.get(following, following))
                i += 2
                continue
            if mode == '{':
                if char == '{':
                    depth += 1
                elif char == '}':
                    depth -= 1
                    if not depth:
                        i += 1
                        break
            elif mode == '"' and char == '"':
                i += 1
                break
            elif not mode and char.isspace():
                break
            value.append(char)
            i += 1
        result.append(''.join(value))
        if limit is not None and len(result) >= limit:
            break
    return result


def main():
    texts = {}
    files = list(HOST.rglob('*.gizmo'))
    def add(value, origin):
        if value.strip() and re.search('[A-Za-z]', value):
            texts.setdefault(value.strip(), []).append(origin)
    for path in files:
        data = path.read_text(encoding='utf-8', errors='replace')
        for match in re.finditer(r'^\s*(help|addUserKnob)\s+', data, re.M):
            # Parse one field, including multiline quoted/braced values.
            parsed = words(data[match.end():], limit=1)
            if not parsed:
                continue
            if match.group(1) == 'help':
                add(parsed[0], str(path.relative_to(HOST)) + ':help')
                continue
            fields = words(parsed[0])
            if len(fields) > 2 and fields[2] not in ('l','t','R','T','M','STARTLINE') and not fields[2].startswith(('-', '+')):
                add(fields[2], str(path.relative_to(HOST)) + ':implicit-label')
            for i, field in enumerate(fields[:-1]):
                if field in ('l', 't'):
                    add(fields[i+1], str(path.relative_to(HOST)) + ':' + field)
    target = ROOT / 'build/extraction/gizmo_ui.json'
    target.write_text(json.dumps({'files': len(files), 'words': texts}, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    catalogs = [ROOT/'source/translations/dictionary_ui_zh.json', ROOT/'source/translations/dictionary_qm_zh.json']
    known = set().union(*(json.loads(p.read_text(encoding='utf-8'))['translations'] for p in catalogs))
    missing = {s: origins for s, origins in texts.items() if s not in known}
    (ROOT/'source/review/gizmo_uncovered.json').write_text(json.dumps(missing, ensure_ascii=False, indent=2) + '\n',encoding='utf-8')
    print('Gizmo files:',len(files),'display strings:',len(texts),'review candidates:',len(missing))


if __name__ == '__main__':
    main()
