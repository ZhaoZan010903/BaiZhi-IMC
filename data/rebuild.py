#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Prepare BaiZhi-IMC's offline dictionary from pinned Rime Ice sources (Python 3.9+)."""
import argparse
import hashlib
import re
import tempfile
import urllib.request
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
REV = "31ab2d1b4d0b12e94ec7346d9994998c4b02ff25"
ROOT = f"https://raw.githubusercontent.com/iDvel/rime-ice/{REV}/"
FILES = {
    "LICENSE": "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986",
    "cn_dicts/8105.dict.yaml": "1f9a42b91dea6982baee2551981780271aeffd78876662b9c9f324e56b37b120",
    "cn_dicts/41448.dict.yaml": "39102601365554433396fa64947010f5a15e7a2c27d22f6cce4d80775919e7bc",
    "cn_dicts/base.dict.yaml": "6b5dc3b0663526166bb11a558876b857bc5e29a3e461dd6c31907715e9428edc",
}
PINYIN = re.compile("[a-z]{1,6}(?: [a-z]{1,6})*")
HAN = re.compile("[〇\u3400-\u4dbf\u4e00-\u9fff\U00020000-\U0002ee5f\U00030000-\U0003347f]+")


def source(name, local):
    if local is None:
        with urllib.request.urlopen(ROOT + name, timeout=60) as stream:
            data = stream.read()
    else:
        data = (local / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != FILES[name]:
        raise ValueError(f"Source hash mismatch: {name}. Check the revision and LF line endings.")
    return data


def rows(data):
    # The pinned Rime dictionaries contain a YAML header and a TSV body.
    for row in data.decode("utf-8").split("\n...\n", 1)[1].splitlines():
        if row and not row.startswith("#"):
            yield row.split("\t")


def validate(code, word, score):
    if not (PINYIN.fullmatch(code) and HAN.fullmatch(word)
            and code.count(" ") + 1 == len(word) and 1 <= score < 2**31):
        raise ValueError(f"Invalid entry: {(code, word, score)!r}")


def build(local):
    terms = {}
    stats = Counter()
    for table in ("8105", "41448", "base"):
        for word, code, *weights in rows(source(f"cn_dicts/{table}.dict.yaml", local)):
            if table == "base":
                if not HAN.fullmatch(word):
                    # Skip foreign names and technical terms with inline punctuation.
                    stats["punctuated"] += 1
                    continue
                score = min(int(weights[0]), 1_500_000)
            elif table == "8105":
                score = max(int(weights[0]), 2)
            else:
                score = 1
            validate(code, word, score)
            if (code, word) not in terms:
                terms[code, word] = score
                stats[table] += 1
    seen = set()
    for line in (HERE / "conversation.tsv").read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        code, word, raw = line.split("\t")
        score = int(raw)
        validate(code, word, score)
        pair = (code, word)
        if pair in seen:
            raise ValueError(f"Duplicate conversation entry: {pair}")
        seen.add(pair)
        for syllable, char in zip(code.split(), word):
            if (syllable, char) not in terms:
                raise ValueError(f"Unknown pronunciation: {word!r} / {char!r} {syllable}")
        old = terms.get(pair, 0)
        if score > old:
            terms[pair] = score
            stats["raised" if old else "added"] += 1
        else:
            stats["unchanged"] += 1
    print(dict(stats))
    return terms


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, help="Local upstream tree with LICENSE and cn_dicts/")
    parser.add_argument("--check", action="store_true", help="Rebuild and verify without replacing outputs")
    args = parser.parse_args()
    license_bytes = source("LICENSE", args.source_dir)
    terms = build(args.source_dir)
    target = HERE / "lexicon.tsv"
    license_file = HERE / "LICENSE.rime-ice.txt"
    with tempfile.TemporaryDirectory(dir=HERE) as work:
        pending = Path(work) / target.name
        with pending.open("w", encoding="utf-8", newline="\n") as out:
            for code, word in sorted(terms):
                out.write(f"{code}\t{word}\t{terms[code, word]}\n")
        digest = hashlib.sha256(pending.read_bytes()).hexdigest()
        print(f"{len(terms):,} rows. SHA-256: {digest}")
        if args.check:
            if (hashlib.sha256(target.read_bytes()).hexdigest() != digest or
                    license_file.read_bytes() != license_bytes):
                raise SystemExit("Dictionary or license differs from the generated version.")
        else:
            license_file.write_bytes(license_bytes)
            pending.replace(target)


if __name__ == "__main__":
    main()
