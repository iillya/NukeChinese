"""Apply reviewed dictionary batches; never modify host code or installation."""

import json
import os
import re
import sys
import tempfile
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOKENS = re.compile(r"%(?:L?[1-9][0-9]*|n|(?:\d+\$)?[sdf])|\$[1-9][0-9]*")
CJK = re.compile(r"[\u3400-\u9fff]")


def merge_origins(*sources):
    """Retain earlier widget provenance when a later batch sees the same label."""
    result = []
    for origins in sources:
        if isinstance(origins, list):
            for origin in origins:
                if origin not in result:
                    result.append(origin)
    return result


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write_json_if_changed(path, value):
    text = json.dumps(value, ensure_ascii=False, indent=2) + "\n"
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        pending = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="w", encoding="utf-8", newline="\n", dir=path.parent,
                prefix=path.name + ".", suffix=".tmp", delete=False,
            ) as output:
                pending = Path(output.name)
                output.write(text)
            os.replace(pending, path)
        finally:
            if pending is not None:
                pending.unlink(missing_ok=True)


def main(args=None, root=ROOT):
    args = list(sys.argv[1:] if args is None else args)
    # Import and argument-free invocation must leave the review checkpoint intact.
    if not args:
        return

    review = root / "source/review"
    inventory = read_json(root / "build/extraction/display_inventory.json")
    if isinstance(inventory, dict) and isinstance(inventory.get("words"), dict):
        inventory = inventory["words"]
    ui = read_json(root / "source/translations/dictionary_ui_zh.json")["translations"]

    batch = {}
    rejected = []
    for arg in args:
        for number, line in enumerate(Path(arg).read_text(encoding="utf-8-sig").splitlines(), 1):
            if not line:
                continue
            if "\t" not in line:
                raise ValueError(f"Malformed batch row in {arg}:{number}")
            source, target = line.split("\t", 1)
            if source in batch and batch[source] != target:
                raise ValueError(f"Conflicting duplicate term in {arg}:{number}: {source}")
            if "\ufffd" in source + target or not CJK.search(target):
                raise ValueError(f"Invalid translation in {arg}:{number}: {source}")
            if Counter(TOKENS.findall(source)) != Counter(TOKENS.findall(target)):
                raise ValueError(f"Placeholder mismatch in {arg}:{number}: {source}")
            if source not in inventory and source not in ui:
                rejected.append(source)
                continue
            batch[source] = target

    # Read every output before writing any, so a malformed checkpoint cannot
    # leave only some catalog and review files updated.
    pairs_path = root / "source/translations/resource_pairs_zh.json"
    capture_path = review / "user_capture_sources.json"
    retained_path = root / "source/translations/retained_terms.json"
    log_path = review / "hour_dictionary_review.json"
    pairs = read_json(pairs_path)
    capture = read_json(capture_path)
    retained = read_json(retained_path)
    log = read_json(log_path) if log_path.exists() else {
        "scope": "dictionary and review records only",
        "translations": {},
        "rejected_unobserved": [],
        "status": "in_progress",
    }

    new = {source: target for source, target in batch.items() if source not in ui}
    previous_terms = log["translations"]
    prior_rejections = set(log["rejected_unobserved"])
    new_review = any(
        source not in previous_terms or previous_terms[source]["translation"] != target
        for source, target in batch.items()
    ) or bool(set(rejected) - prior_rejections)
    pairs["translations"].update(batch)
    for source, target in batch.items():
        origins = merge_origins(
            capture["words"].get(source),
            previous_terms.get(source, {}).get("origins"),
            inventory.get(source),
        )
        if not origins:
            origins = ["reviewed source alias"]
        capture["words"][source] = origins
        previous = previous_terms.get(source, {})
        previous_terms[source] = {
            **previous,
            "translation": target,
            "origins": origins,
            "review": previous.get(
                "review", "reviewed resource UI wording; runtime visibility not confirmed"
            ),
            "batches": merge_origins(previous.get("batches"), args),
        }
    retained = {
        group: [source for source in terms if source not in batch]
        for group, terms in retained.items()
    }
    log["rejected_unobserved"] = sorted((prior_rejections | set(rejected)) - set(batch))
    log["reviewed_count"] = len(previous_terms)
    if new_review or log.get("status") not in {"complete", "in_progress"}:
        log["status"] = "in_progress"

    write_json_if_changed(pairs_path, pairs)
    write_json_if_changed(capture_path, capture)
    write_json_if_changed(retained_path, retained)
    write_json_if_changed(log_path, log)
    print(
        "reviewed", len(batch), "new exact entries", len(new),
        "unobserved rejected", rejected, "cumulative", log["reviewed_count"],
    )


if __name__ == "__main__":
    main()
