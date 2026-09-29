"""Reviewed, anchored numeric display templates for Nuke UI text."""

from __future__ import annotations

import re

SLOT = "%1"
DIGITS = r"([0-9]{1,6})"


def compile_templates(pairs):
    """Reject malformed rules before they can replace reviewed exact entries."""
    rules = []
    for source, target in pairs.items():
        if source.count(SLOT) != 1 or target.count(SLOT) != 1:
            raise ValueError(f"Numeric template needs one %1 on each side: {source!r}")
        prefix, suffix = source.split(SLOT)
        if len(prefix) < 3 or len(source) > 1024 or "\n" in source:
            raise ValueError(f"Unsafe numeric template: {source!r}")
        expression = re.compile(r"\A" + re.escape(prefix) + DIGITS + re.escape(suffix) + r"\Z")
        rules.append((expression, target))
    return rules


def translate_numbered(source, rules):
    if len(source) > 2048:
        return None
    result = None
    for expression, target in rules:
        match = expression.fullmatch(source)
        if match is None:
            continue
        candidate = target.replace(SLOT, match.group(1))
        if result is not None and result != candidate:
            raise ValueError(f"Ambiguous numeric display template: {source!r}")
        result = candidate
    return result
