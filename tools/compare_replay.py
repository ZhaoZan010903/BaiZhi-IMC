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
    diffs = {mode: [] for mode in modes}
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
        diffs[mode].append(int(diff))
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
    return ranks, results, diffs


def sentences(source, before, after):
    items = [line.split("\t") for line in lines(source)]
    modes = ("Full", "Quarter", "Alt", "Initials")
    expected = [row[-1] for row in items if row[0] == "Full"]
    require(expected and len(items) == 4 * len(expected), "invalid sentence groups")
    for mode in modes:
        require([r[-1] for r in items if r[0] == mode] == expected, f"targets differ for {mode}")
    left, a, err_a = sentence_run(items, before)
    right, b, err_b = sentence_run(items, after)
    # Same length bands used when the sample was selected, before either run.
    bands = {}
    require(all(5 <= len(s) <= 40 for s in expected), "unexpected turn length")
    for lo, hi in ((5, 8), (9, 14), (15, 24), (25, 40)):
        idx = [i for i, s in enumerate(expected) if lo <= len(s) <= hi]
        groups = {}
        for key in modes:
            x, y = [left[key][i] for i in idx], [right[key][i] for i in idx]
            groups[key] = dict(before=dict(**summarize(x), errors=sum(err_a[key][i] for i in idx)),
                               after=dict(**summarize(y), errors=sum(err_b[key][i] for i in idx)),
                               **changes(x, y))
        bands[f"{lo}-{hi}"] = dict(n=len(idx), characters=sum(len(expected[i]) for i in idx), groups=groups)
    return dict(sha256=digest(source), sentences=len(expected), characters=sum(map(len, expected)),
                lengths=bands,
                groups={k: dict(keys=sum(len(s) for m, _, s, _ in items if m == k),
                                before=a[k], after=b[k], **changes(left[k], right[k])) for k in modes})


def history_effect(cues, ranks):
    """Change only the previous turns, keeping a nonempty current draft fixed."""
    both, multi, distant = [], [], []
    for i, (empty, draft, prior, cue) in enumerate(zip(*(cues[k] for k in ("empty", "draft", "prior", "cue")),
                                                      strict=True)):
        require(not empty and cue == "|".join(part for part in (prior, draft) if part),
                "history does not reconstruct the original cue")
        require(len(cue.replace("|", "").replace(".", "")) <= 500, "history exceeds the window")
        if not prior or not draft:
            continue
        both.append(i)
        if prior.count(".") >= 2:
            multi.append(i)
        if len(prior.replace("|", "").replace(".", "")) > 128:
            distant.append(i)
    result = {}
    for label, idx in (("both", both), ("multipleTurns", multi), ("over128", distant)):
        section = dict(n=len(idx))
        for j, side in enumerate(("before", "after")):
            draft = [ranks["draft"][j][i] for i in idx]
            cue = [ranks["cue"][j][i] for i in idx]
            section[side] = dict(draft=summarize(draft), cue=summarize(cue), **changes(draft, cue))
        result[label] = section
    return result


def words(before, after, split, paired):
    stem = split if paired else split + "-ordinary"
    results = {}
    groups = ("full", "letters", "phrase" if paired else "one")
    for group in groups:
        ref = None
        cues, mode_ranks = {}, {}
        for mode in ("empty", "draft", "prior", "cue"):
            key = group + "-" + mode
            f = stem + "-" + key
            paths = [root / (f + ".tsv") for root in (before, after)]
            require(paths[0].read_bytes() == paths[1].read_bytes(), f"{key}: input mismatch")
            inputs = [line.split("\t") for line in lines(paths[0])]
            require(inputs and all(row[0] == group for row in inputs), f"{key}: missing cases")
            cues[mode] = [row[1] for row in inputs]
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
                for row, position in zip(rows, seq, strict=True):
                    shown = row[4:]
                    actual = shown.index(row[2]) + 1 if row[2] in shown else 0
                    require(actual == position, f"{key}: rank differs from displayed candidates")
                stats = summarize(seq)
                if paired:
                    stats["both"] = sum(a == b == 1 for a, b in zip(seq[::2], seq[1::2], strict=True))
                summary[side] = stats
                ranks.append(seq)
            mode_ranks[mode] = ranks
            results[key] = {**summary, **changes(*ranks)}
        results[group + "-cue"]["historyEffect"] = history_effect(cues, mode_ranks)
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
