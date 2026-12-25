#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Recover small conversational clauses and add low-weight modern Chinese essays."""
import argparse
import hashlib
import json
import re
import tempfile
from collections import Counter
from pathlib import Path

import prepare as core
import supplement


def spoken(text):
    # Preserve complete two-character replies and short pauses within one
    # utterance. A period, question mark or new speaker is a hard boundary.
    if core.CONTACT.search(text):
        return
    reply = text.strip(" \t\r\n。！？!?…～.")
    if len(reply) == 2 and core.HAN.fullmatch(reply):
        yield reply
        return
    for sentence in re.split(r"[。！？!?；;\r\n]+", text):
        clauses = [s.strip() for s in re.split("[，,]", sentence)]
        for first, second in zip(clauses, clauses[1:]):
            if (not core.HAN.fullmatch(first) or not core.HAN.fullmatch(second)
                    or min(len(first), len(second)) > 5 or max(len(first), len(second)) > 18):
                continue
            yield first + second


def utterances(raw):
    if core.TATOEBA in raw:
        yield from core.tatoeba(raw[core.TATOEBA])
    for name in ("cv-col-cn.txt", "cv-col-tw.txt", "cv-cn.txt"):
        yield from core.lines(raw[name])
    for dialog in core.kdconv_dialogs(raw):
        yield from dialog
    yield from supplement.massive(raw["massive-1.1.tar.gz"])


def essays(raw):
    for title in ("zhu-24110.txt", "luxun-25346.txt"):
        yield from core.paragraphs(raw[title])


def prepare_cache(cache, extra):
    labels = core.targets(core.ROOT / "tests", extra)
    digest = hashlib.sha256("\n".join(sorted(labels)).encode("utf-8")).hexdigest()
    seen = set()
    public = False
    for name in ("metrics", "supplement", "dialogs", "meetings"):
        info = json.loads((cache / f"{name}.json").read_text(encoding="utf-8"))
        if info["labels_sha256"] != digest:
            raise ValueError("Evaluation labels changed. Rerun rebuild.py.")
        public |= info.get("without_tatoeba", False)
        for key, expected in info["outputs"].items():
            path = cache / key
            if core.hash_file(path) != expected:
                raise ValueError(f"Earlier output changed: {key}")
            if key.startswith("heldout/"):
                labels.update(row.strip() for row in core.lines(path))
            elif key.startswith("dialogs/") and key.endswith("heldout.tsv"):
                for row in core.lines(path):
                    labels.update(row.rstrip("\n").split("\t")[1:])
            elif key.startswith("train/"):
                seen.update(hashlib.sha256(row.strip().encode("utf-8")).digest()[:16] for row in core.lines(path))
    return core.Guard(labels), seen, digest, public


def generate(cache, online=False, extra=()):
    guard, seen, digest, public = prepare_cache(cache, extra)
    raw = core.sources(cache, False, without_tatoeba=public)
    raw.update(core.sources(cache, False, "supplement.tsv"))
    raw.update(core.sources(cache, online, "extra.tsv"))
    normalize = core.Simplify(raw)
    report = {"labels_sha256": digest, "sources": {}, "outputs": {}}
    with tempfile.TemporaryDirectory(dir=cache) as temp:
        stage = Path(temp)
        for kind, inputs in (("spoken", utterances(raw)), ("essays", essays(raw))):
            counts = report["sources"][kind] = Counter()
            path = stage / f"{kind}.txt"
            with path.open("w", encoding="utf-8", newline="\n") as out:
                for row in inputs:
                    counts["input"] += 1
                    spans = (normalize(t) for t in spoken(row)) if kind == "spoken" else core.segments(row, normalize)
                    for text in spans:
                        if not core.HAN.fullmatch(text) or core.REPEAT.search(text):
                            continue
                        counts["spans"] += 1
                        if guard.contains(text):
                            counts["evaluation"] += 1
                            continue
                        fingerprint = hashlib.sha256(text.encode("utf-8")).digest()[:16]
                        if fingerprint in seen:
                            counts["duplicate"] += 1
                            continue
                        seen.add(fingerprint)
                        counts["han"] += len(text)
                        counts["lines"] += 1
                        counts["long"] += len(text) >= 16
                        counts["short"] += len(text) == 2
                        out.write(text + "\n")
            print(kind, dict(counts), flush=True)
            report["outputs"]["train/" + path.name] = core.hash_file(path)
        for path in sorted(stage.glob("*.txt")):
            path.replace(cache / "train" / path.name)
        core.write_text(stage / "extra.json", json.dumps(report, indent=2, sort_keys=True) + "\n")
        (stage / "extra.json").replace(cache / "extra.json")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=core.CACHE)
    parser.add_argument("--fetch", action="store_true")
    parser.add_argument("--exclude", type=Path, action="append", default=[])
    args = parser.parse_args()
    generate(args.cache.resolve(), args.fetch, args.exclude)
