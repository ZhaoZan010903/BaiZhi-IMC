#!/usr/bin/env python3
"""Rebuild the short-key repetition table from pinned public training files.

Run at the repository root with Python 3.10 or later:
    python tools/corpora/repetition.py engine/repeat.inc
    python tools/corpora/repetition.py engine/repeat.inc --check
The only output is a compact C++ table. No download, user profile or evaluation
partition is needed. The dialogue TSV files duplicate turns in the flat inputs.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re

DICTIONARY = "9d6ee2f1e0b8baa248eaf11e1e2cf80a311797a50f77853f2b2a4ca7a57aa964"
SOURCES = ("assistant", "crosswoz", "essays", "kdconv", "literature", "meetings",
           "news", "reference", "spoken", "tatoeba", "technical", "voice")
EXTRA = ("chat", "commerce", "extension", "instruct")
BRIDGES = re.compile("[不没一]")


def verified(path, expected):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(256 * 1024), b""):
            digest.update(chunk)
    if digest.hexdigest() != expected:
        raise ValueError(f"SHA-256 mismatch for {path}")
    return path


def manifest(name):
    rows = (Path("data/corpora") / name).read_text(encoding="utf-8").splitlines()
    return dict(row.split("\t", 1) for row in rows if row and not row.startswith("#"))


def training_files(base):
    reports = manifest("reports.tsv")
    hashes = {}
    for name in ("metrics.json", "supplement.json", "meetings.json", "extra.json"):
        report = verified(base / name, reports[name])
        hashes.update(json.loads(report.read_text(encoding="utf-8"))["outputs"])
    # Fixed allowlist excludes hand-written prompts, dialogue copies and splits
    # other than train. Manifest paths are never expanded into input paths.
    for name in SOURCES:
        path = "train/" + name + ".txt"
        yield verified(base / path, hashes[path])
    for name in EXTRA:
        expected = manifest(name + "-reports.tsv")["train.txt"]
        yield verified(base / name / "train.txt", expected)


def dictionary():
    single, repeated = {}, {}
    with verified(Path("data/lexicon.tsv"), DICTIONARY).open(encoding="utf-8") as source:
        for row in source:
            code, word, weight = row.rstrip().split("\t")
            if len(word) == 1:
                table, key = single, word
            elif (len(word) == 3 and word[0] == word[2] and word[1] in "不没一"
                  and code[0] == code.split()[-1][0]):
                table, key = repeated, word[:2]
            else:
                continue
            if key not in table or int(weight) > table[key][0]:
                table[key] = int(weight), code[0]
    return {w: code for w, (_, code) in single.items()}, repeated


def counts(base):
    initial, repeated = dictionary()
    stats = defaultdict(lambda: [0, 0, 0, set()])
    cues, context = Counter(), Counter()
    for path in training_files(base):
        with path.open(encoding="utf-8") as source:
            for line in source:
                text = line.strip()
                if not BRIDGES.search(text):
                    continue
                # A stable 20% internal development slice, grouped by complete
                # line so identical text never contributes to both partitions.
                tag = hashlib.blake2s(text.encode(), digest_size=8, person=b"repeat1").digest()
                if tag[0] < 51:
                    continue
                for marker in BRIDGES.finditer(text):
                    i = marker.start()
                    if not i or i + 1 == len(text):
                        continue
                    x, middle, end = text[i - 1:i + 2]
                    if x not in initial or end not in initial or ord(x) > 0xffff:
                        continue
                    pair = x + middle
                    # Prefer the contextual reading (e.g. 行不行 uses x).
                    code = repeated[pair][1] if pair in repeated else initial[x]
                    row = stats[pair]
                    row[0] += 1
                    hit = x == end
                    if not hit and initial[end] != code:
                        continue
                    row[1] += 1
                    if hit:
                        row[2] += 1
                        if len(row[3]) < 8:
                            row[3].add(tag)
                    if i < 2:
                        continue
                    context[text[i - 2:i + 1], hit] += 1
                    if middle != "一" and pair in repeated:
                        for length in range(1, min(i, 3)):
                            cues[pair, text[i - 1 - length:i - 1], hit] += 1
    return stats, repeated, cues, context, initial


def estimate(stats, repeated, cues, context, initial):
    rules = {}
    for pair, (total, same, hits, rows) in stats.items():
        x, middle = pair
        weight, code = repeated.get(pair, (0, initial[x]))
        if not hits or code in "aeoiuv":
            continue
        # The denominator includes every continuation matching this key,
        # including competing words such as 说一声 and 来不了.
        common = hits >= 18 and hits * 20 >= same * 19 and middle != "一"
        if (weight or common) and len(rows) >= 8 and hits * 20 >= same * 17:
            level = 3
        elif weight and len(rows) >= 5 and middle != "一" and hits * 4 >= same:
            level = 2
        elif weight and len(rows) >= 4 and (hits * 3 >= same or weight >= 8000):
            level = 1
        elif (middle == "没" and same == hits and total <= 30
              and x + "不" in repeated and x + "一" in repeated
              and stats.get(x + "不", (0, 0, 0))[2] >= 2
              and stats.get(x + "一", (0, 0, 0))[2] >= 2):
            # For rarer auxiliaries require both alternate constructions,
            # their dictionary entries and evidence from this corpus.
            level = 3
        else:
            continue
        rules[pair] = code, level
    # Estimate transferable cues across many different stems. A few ubiquitous
    # questions must not dominate this vote. Cap each remaining stem at three.
    support = defaultdict(lambda: [0, 0, 0])
    for (pair, left, hit), n in cues.items():
        if stats[pair][2] >= 2000 or any(ord(c) > 0xffff for c in left):
            continue
        support[left][int(hit)] += min(3, n)
        support[left][2] += int(hit)
    cues = {k for k, (no, yes, stems) in support.items()
            if yes >= 3 * no and yes >= 12 and stems >= 6}
    cues = {k for k in cues if len(k) == 1 or k[-1] not in cues}
    # A frequent compound can end in the same character as a verb. Its local
    # negative evidence takes precedence over any generic left-hand cue.
    blocked = {key for (key, hit), n in context.items()
               if not hit and key[1:] in rules and ord(key[0]) <= 0xffff
               and n >= 2 and n >= 2 * context[key, True]}
    return rules, cues, blocked


def packed(text):
    return int.from_bytes(text.encode("utf-16-be"), "big")


def render(rules, cues, blocked):
    if not rules or not cues or not blocked:
        raise ValueError("Incomplete repetition table")
    out = ["// Generated by tools/corpora/repetition.py from pinned training partitions.",
           "inline constexpr Rule rules[]{"]
    out.extend(f"    {{0x{packed(key):08x}u,'{code}',{level}}},"
               for key, (code, level) in sorted(rules.items()))
    out.extend(["};", "inline constexpr uint32_t cues[]{"])
    out.extend(f"    0x{k:x}u," for k in sorted(map(packed, cues)))
    out.extend(["};", "inline constexpr uint64_t blocked[]{"])
    out.extend(f"    0x{k:x}ull," for k in sorted(map(packed, blocked)))
    return ("\n".join(out) + "\n};\n").encode("ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--corpus", type=Path, default=Path("build/agent-corpus"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    tables = estimate(*counts(args.corpus))
    data = render(*tables)
    if args.check:
        if args.output.read_bytes() != data:
            raise ValueError(f"Generated table differs from {args.output}")
    else:
        args.output.write_bytes(data)
    print("Repetition rules, cues, exclusions:", *(len(table) for table in tables),
          "SHA-256:", hashlib.sha256(data).hexdigest())


if __name__ == "__main__":
    main()
