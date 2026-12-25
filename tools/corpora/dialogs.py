#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build turn-preserving Chinese dialogue training and isolated validation files."""
import argparse
import hashlib
import json
import re
import tempfile
from collections import Counter
from pathlib import Path

import prepare as core


DIGITS = "零一二三四五六七八九"
NUMBER = re.compile(r"[0-9]{1,6}(?:\.[0-9]+)?")
SENSITIVE = re.compile("身份证|身分證|手机号|手机号码|微信号|银行卡号|账号|密碼|密码")


def spoken(match):
    """Keep dates, scores and prices meaningful after filtering non-Han text."""
    integer, _, decimal = match[0].partition(".")
    after = match.string[match.end():]
    if len(integer) > 4 or (len(integer) == 4 and after.startswith("年")) or integer[0] == "0":
        value = "".join(DIGITS[int(ch)] for ch in integer)
    else:
        value = ""
        for index, digit in enumerate(integer):
            power = len(integer) - index - 1
            if digit == "0":
                if not value.endswith("零"):
                    value += "零"
                continue
            if not (digit == "1" and power == 1 and not value):
                value += DIGITS[int(digit)]
            value += ("", "十", "百", "千")[power]
        value = value.rstrip("零")
    if decimal:
        value += "点" + "".join(DIGITS[int(ch)] for ch in decimal)
    return value


def turn_text(row, normalize, guard):
    if core.CONTACT.search(row) or SENSITIVE.search(row):
        return ""
    row = NUMBER.sub(spoken, row)
    text = normalize("".join(core.HAN.findall(row)))
    if (not 1 <= len(text) <= 512 or not core.HAN.fullmatch(text)
            or core.REPEAT.search(text) or guard.contains(text)):
        return ""
    return text


def best_run(turns, minimum):
    # Keep at most one contiguous passage per conversation. Never introduce a
    # spurious response by joining the two sides of a removed turn.
    best = []
    current = []
    for text in turns:
        if text:
            current.append(text)
            if len(current) > len(best):
                best = current
        else:
            current = []
    return best if len(best) >= minimum else []


def conversations(raw, validation):
    key = "crosswoz-val.zip" if validation else "crosswoz.zip"
    yield "kdconv", core.kdconv_dialogs(raw, validation)
    yield "crosswoz", core.crosswoz_dialogs(raw[key], validation)


class Overlap:
    """Find complete validation turns occurring anywhere in any training text."""
    def __init__(self, targets):
        self.index = {}
        for text in targets:
            if len(text) < 6:
                raise ValueError("Validation turns must have at least six characters")
            self.index.setdefault(text[:5], []).append(text)
        self.rejected = set()

    def scan(self, text):
        for i in range(len(text) - 5):
            matches = self.index.get(text[i:i + 5])
            if matches:
                for target in matches:
                    if text.startswith(target, i):
                        self.rejected.add(target)


def dependencies(cache, extra):
    labels = core.targets(core.ROOT / "tests", extra)
    digest = hashlib.sha256("\n".join(sorted(labels)).encode("utf-8")).hexdigest()
    paths = []
    for report in ("metrics.json", "supplement.json"):
        prior = json.loads((cache / report).read_text(encoding="utf-8"))
        if prior["labels_sha256"] != digest:
            raise ValueError("Evaluation labels changed. Rerun prepare.py and supplement.py.")
        for key, expected in prior["outputs"].items():
            path = cache / key
            if core.hash_file(path) != expected:
                raise ValueError(f"Generated file changed: {path}")
            if key.startswith("heldout/"):
                labels.update(row.strip() for row in core.lines(path))
            if key.startswith("train/") or key == "dictionaries/words.tsv":
                paths.append(path)
    return core.Guard(labels), digest, paths


def record(output, kind, turns, counts):
    output.write("\t".join([kind] + turns) + "\n")
    counts["dialogs"] += 1
    counts["turns"] += len(turns)
    counts["han"] += sum(map(len, turns))
    counts["context500"] += sum(map(len, turns[:-1])) >= 500


def build(cache, online=False, extra=()):
    raw = core.sources(cache, False, without_tatoeba=True)
    raw.update(core.sources(cache, online, "dialogs.tsv"))
    normalize = core.Simplify(raw)
    guard, digest, paths = dependencies(cache, extra)
    candidates = []
    targets = set()
    for kind, rows in conversations(raw, True):
        for dialog in rows:
            turns = [turn_text(turn, normalize, guard) for turn in dialog]
            candidates.append((kind, turns))
            targets.update(t for t in turns if len(t) >= 6)
    overlap = Overlap(targets)
    for path in paths:
        for row in core.lines(path):
            overlap.scan(row.split("\t", 1)[0].strip())

    stats = {"labels_sha256": digest, "train": {}, "heldout": {}, "outputs": {}}
    folder = cache / "dialogs"
    folder.mkdir(exist_ok=True)
    seen = set()
    with tempfile.TemporaryDirectory(dir=cache) as temp:
        stage = Path(temp)
        with (stage / "train.tsv").open("w", encoding="utf-8", newline="\n") as out:
            for kind, rows in conversations(raw, False):
                counts = stats["train"][kind] = Counter()
                for dialog in rows:
                    counts["input"] += 1
                    turns = best_run((turn_text(t, normalize, guard) for t in dialog), 3)
                    if not turns:
                        continue
                    joined = "".join(turns)
                    fp = hashlib.sha256(joined.encode("utf-8")).digest()
                    if fp in seen or guard.contains(joined):
                        continue
                    seen.add(fp)
                    overlap.scan(joined)
                    record(out, kind, turns, counts)
                print("train", kind, dict(counts), flush=True)
        taken = set()
        with (stage / "heldout.tsv").open("w", encoding="utf-8", newline="\n") as out:
            for kind, turns in candidates:
                counts = stats["heldout"].setdefault(kind, Counter())
                counts["input"] += 1
                valid = best_run((t if len(t) >= 6 and t not in overlap.rejected and t not in taken
                                  else "" for t in turns), 4)
                if not valid or guard.contains("".join(valid)):
                    continue
                taken.update(valid)
                record(out, kind, valid, counts)
            for kind, counts in stats["heldout"].items():
                print("heldout", kind, dict(counts), flush=True)
        if any(c["dialogs"] < 100 for group in ("train", "heldout") for c in stats[group].values()):
            raise ValueError("Insufficient conversations")
        for path in sorted(stage.glob("*.tsv")):
            stats["outputs"]["dialogs/" + path.name] = core.hash_file(path)
            path.replace(folder / path.name)
        core.write_text(stage / "dialogs.json", json.dumps(stats, indent=2, sort_keys=True) + "\n")
        (stage / "dialogs.json").replace(cache / "dialogs.json")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=core.CACHE)
    parser.add_argument("--fetch", action="store_true")
    parser.add_argument("--exclude", type=Path, action="append", default=[])
    args = parser.parse_args()
    build(args.cache.resolve(), args.fetch, args.exclude)
