"""Compare two key-by-key runs. Publish counts and input digests, never prompts or completions."""
from __future__ import annotations

import argparse
import hashlib
import json
from collections import Counter
from pathlib import Path


def require(condition, why):
    if not condition:
        raise ValueError(why)


def lines(path):
    return path.read_text(encoding="utf-8-sig").splitlines()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def summarize(ranks):
    return dict(first=ranks.count(1), top3=sum(1 <= k <= 3 for k in ranks),
                top5=sum(1 <= k <= 5 for k in ranks))


def changes(left, right):
    return dict(gained=sum(a != 1 and b == 1 for a, b in zip(left, right, strict=True)),
                lost=sum(a == 1 and b != 1 for a, b in zip(left, right, strict=True)))


def edit(a, b):
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        nxt = [i]
        for j, y in enumerate(b):
            nxt.append(min(nxt[j] + 1, row[j + 1] + 1, row[j] + (x != y)))
        row = nxt
    return row[-1]


def sentence_run(items, path):
    output = lines(path)
    modes = {row[0] for row in items}
    require(len(output) == len(items) + len(modes), f"{path}: incomplete output")
    ranks = {mode: [] for mode in modes}
    errors, sizes, keys = Counter(), Counter(), Counter()
    for i, (mode, history, code, goal) in enumerate(items):
        group, typed, label, pos, diff, reading, *shown = output[i].split("\t")
        require((mode, code, goal) == (group, typed, label) and not history,
                f"{path}: misaligned input {i + 1}")
        rank = int(pos)
        require(rank >= 0 and (rank > len(shown) or not rank or shown[rank - 1] == goal),
                f"{path}: rank mismatch on row {i + 1}")
        require(int(diff) == edit(shown[0] if shown else "", goal),
                f"{path}: edit mismatch on row {i + 1}")
        ranks[mode].append(rank)
        errors[mode] += int(diff)
        sizes[mode] += len(goal)
        keys[mode] += len(typed)
    results = {}
    for tail in output[len(items):]:
        mode, *cols = tail.split()
        require(mode in modes and mode not in results, f"{path}: unexpected summary")
        values = dict(x.split("=", 1) for x in cols if "=" in x)
        seq = ranks[mode]
        result = dict(**summarize(seq), recall=len(seq) - seq.count(0), errors=errors[mode])
        for key, value in dict(**result, chars=sizes[mode], keys=keys[mode], n=len(seq), overflow=0).items():
            if key != "top3":
                require(int(values[key]) == value, f"{path}: inconsistent {mode}/{key}")
        results[mode] = result
    return ranks, results


def sentences(source, before, after):
    items = [line.split("\t") for line in lines(source)]
    modes = ("Full", "Quarter", "Alt", "Initials")
    expected = [row[-1] for row in items if row[0] == "Full"]
    require(expected and len(items) == 4 * len(expected), "invalid sentence groups")
    for mode in modes:
        require([r[-1] for r in items if r[0] == mode] == expected, f"targets differ for {mode}")
    left, a = sentence_run(items, before)
    right, b = sentence_run(items, after)
    return dict(sha256=digest(source), sentences=len(expected), characters=sum(map(len, expected)),
                groups={k: dict(keys=sum(len(s) for m, _, s, _ in items if m == k),
                                before=a[k], after=b[k], **changes(left[k], right[k])) for k in modes})


def words(before, after, split, paired):
    stem = split if paired else split + "-ordinary"
    results = {}
    groups = ("full", "letters", "phrase" if paired else "one")
    for group in groups:
        ref = None
        for mode in ("empty", "draft", "prior", "cue"):
            key = group + "-" + mode
            f = stem + "-" + key
            paths = [root / (f + ".tsv") for root in (before, after)]
            require(paths[0].read_bytes() == paths[1].read_bytes(), f"{key}: input mismatch")
            inputs = [line.split("\t") for line in lines(paths[0])]
            require(inputs and all(row[0] == group for row in inputs), f"{key}: missing cases")
            labels = [(row[2], row[3]) for row in inputs]
            if ref is None:
                ref = labels
            require(labels == ref, f"{key}: labels changed with history")
            if paired:
                for (ka, a), (kb, b) in zip(labels[::2], labels[1::2], strict=True):
                    require(ka == kb and a != b, f"{key}: invalid pair")
            summary = dict(n=len(labels), sha256=digest(paths[0]))
            ranks = []
            for side, folder in (("before", before), ("after", after)):
                log = lines(folder / (f + ".log"))
                require(log[-1].endswith(" partial=0"), f"{key}: incomplete commits")
                rows = [line.split("\t") for line in log if line.startswith(group + "\t")]
                require([(r[1], r[2]) for r in rows] == labels, f"{key}: misaligned results")
                seq = [int(row[3]) for row in rows]
                require(all(k >= 0 for k in seq), f"{key}: invalid ranks")
                stats = summarize(seq)
                if paired:
                    stats["both"] = sum(a == b == 1 for a, b in zip(seq[::2], seq[1::2], strict=True))
                summary[side] = stats
                ranks.append(seq)
            results[key] = {**summary, **changes(*ranks)}
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="A test.tsv or dev.tsv from tests/generalization.js")
    parser.add_argument("before", type=Path, help="Baseline *-real.tsv from Measure-Generalization")
    parser.add_argument("after", type=Path, help="Current *-real.tsv from Measure-Generalization")
    parser.add_argument("old_words", type=Path, help="Baseline Measure-Contrast output directory")
    parser.add_argument("new_words", type=Path, help="Current Measure-Contrast output directory")
    parser.add_argument("output", type=Path, help="Output JSON file")
    args = parser.parse_args()
    split = args.source.stem
    require(split in ("test", "dev"), "expected test.tsv or dev.tsv")
    data = dict(split=split,
                complete=sentences(args.source, args.before, args.after),
                paired=words(args.old_words, args.new_words, split, True),
                ordinary=words(args.old_words, args.new_words, split, False))
    args.output.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
