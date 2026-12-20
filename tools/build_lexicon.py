#!/usr/bin/env python3
"""Build a compact lexicon TSV from Rime ``*.dict.yaml`` and extra TSV files.

Input dictionaries are Rime YAML files whose body starts after a ``...``
line and holds ``text<TAB>pinyin<TAB>frequency`` rows.  Extra files are plain
``pinyin<TAB>text<TAB>frequency`` TSV overlays.  Output rows are
``key<TAB>text<TAB>frequency<TAB>syllables`` sorted by key, frequency (desc), text.

Only the Python standard library is used.
"""

from __future__ import annotations

import argparse
from pathlib import Path

HEADER_TERMINATOR = "..."
DEFAULT_FREQUENCY = 100


def normalize_pinyin(raw: str) -> str:
    """Lowercase, map u:/ü to v, and drop the space/apostrophe separators."""
    key = raw.strip().lower()
    key = key.replace("u:", "v").replace("\u00fc", "v")
    key = key.replace("'", "").replace(" ", "")
    return key


def _is_plain_pinyin(key: str) -> bool:
    return bool(key) and all("a" <= ch <= "z" for ch in key)


def _parse_frequency(raw: str) -> int:
    try:
        value = int(raw.strip())
    except (TypeError, ValueError):
        return DEFAULT_FREQUENCY
    return value if value > 1 else 1


def _absorb(entries: dict, raw_pinyin: str, raw_text: str, raw_freq: str) -> None:
    text = raw_text.strip()
    key = normalize_pinyin(raw_pinyin)
    if not text or not _is_plain_pinyin(key):
        return
    freq = _parse_frequency(raw_freq)
    current = entries.get((key, text))
    spelling=" ".join(normalize_pinyin(part) for part in raw_pinyin.replace("'"," ").split())
    if current is None or freq > current[0]:
        entries[(key, text)] = (freq,spelling)


def _absorb_row(entries: dict, line: str) -> None:
    if not line.strip() or line.lstrip().startswith("#"):
        return
    parts = line.split("\t")
    if len(parts) < 2:
        return
    freq = parts[2] if len(parts) > 2 else ""
    _absorb(entries, parts[1], parts[0], freq)


def _read_dict(path, entries: dict) -> None:
    inside = False
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for line in handle:
            line = line.rstrip("\r\n")
            if not inside:
                if line.strip() == HEADER_TERMINATOR:
                    inside = True
                continue
            _absorb_row(entries, line)


def _read_extra(path, entries: dict) -> None:
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for line in handle:
            if not line.strip() or line.lstrip().startswith("#"):
                continue
            parts = line.rstrip("\r\n").split("\t")
            if len(parts) >= 2:
                _absorb(entries, parts[0], parts[1], parts[2] if len(parts) > 2 else "")


def build(inputs, output, extras=()) -> int:
    """Merge ``inputs``/``extras`` into ``output``; return the entry count."""
    entries: dict = {}
    for path in inputs:
        _read_dict(path, entries)
    for path in extras:
        _read_extra(path, entries)

    rows = sorted(
        ((key, text, freq,spelling) for (key, text), (freq,spelling) in entries.items()),
        key=lambda row: (row[0], -row[2], row[1]),
    )

    destination = Path(output)
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(
        "".join("%s\t%s\t%d\t%s\n" % row for row in rows), encoding="utf-8"
    )
    return len(rows)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("inputs", nargs="+", help="Rime .dict.yaml files")
    parser.add_argument("--output", required=True, help="lexicon TSV to write")
    parser.add_argument(
        "--extra", action="append", default=[], help="extra pinyin/text/freq TSV"
    )
    args = parser.parse_args(argv)
    count = build(args.inputs, args.output, args.extra)
    print("%d entries -> %s" % (count, args.output))
    return 0 if count else 1


if __name__ == "__main__":
    raise SystemExit(main())
