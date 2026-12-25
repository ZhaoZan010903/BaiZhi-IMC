#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare public CC0 meeting speech, dialogue passages and donated sentences."""
import argparse
import hashlib
import json
import re
import tarfile
import tempfile
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

import dialogs
import prepare as core


BROKEN = "2019-11-09-「108年青年好政系列－Let’s-Talk」成果分享暨交流會.an.xml"
SKIP = re.compile(r"通訊地址|聯絡電話|電子郵件|身分證|電話號碼|私人電話|私訊|我的住址|手機號碼|聯絡方式"
                  r"|不公開|不要公開|不要記錄|此處略|此段刪除|逐字稿刪除|密碼|不列入逐字稿|未授權")
DATE = re.compile(r"^20(?:1[5-9]|2[01])-[0-9]{2}-[0-9]{2}-.+\.an\.xml$")


def reserved(path):
    # All recordings on the same day share the split, including parallel copies.
    return hashlib.sha256(("meeting-v1:" + path[:10]).encode("ascii")).digest()[0] < 16


def transcripts(path, holdout):
    with tarfile.open(path, "r|gz") as archive:
        for item in archive:
            name = item.name.partition("/")[2].replace("\u2011", "-")
            if (not item.isfile() or not DATE.fullmatch(name) or name == BROKEN
                    or reserved(name) != holdout):
                continue
            if item.size > 4 << 20:
                raise ValueError("Unexpected transcript size")
            with archive.extractfile(item) as stream:
                tree = ET.parse(stream)
            # Neither participant lists nor the by/from speaker fields are read.
            yield [[p.text.strip() for p in speech.findall("p") if p.text and not len(p)]
                   for speech in tree.iterfind(".//speech")]


def sentences(path):
    # Only explicitly contributed Mandarin prompts. Do not load any chat logs,
    # scraped web text, address lists, books, non-Mandarin or synthetic sets.
    wanted = {"zh-TW/cvsprint_201902.txt", "zh-TW/setences.txt"}
    with tarfile.open(path, "r|gz") as archive:
        for item in archive:
            name = item.name.partition("/")[2]
            if name in wanted and item.isfile():
                wanted.remove(name)
                with archive.extractfile(item) as stream:
                    for row in stream:
                        yield row.decode("utf-8-sig").strip()
    if wanted:
        raise ValueError("Missing donated Mandarin sentences")


def safe_paragraphs(paragraphs, normalize):
    raw = "\n".join(paragraphs)
    if not raw or SKIP.search(raw) or core.CONTACT.search(raw) or dialogs.SENSITIVE.search(raw):
        return ""
    # Retain paragraph boundaries for sentence training.
    return normalize(raw)


def identity(text):
    return text


def passage(text, guard):
    # An English talk with occasional Chinese names is not Mandarin dialogue.
    if not text or len(text) > 1500:
        return ""
    if len(re.findall("[A-Za-z]", text)) * 2 > len(text):
        return ""
    return dialogs.turn_text(text, identity, guard)


def baseline(cache, paths, digest, guard):
    info = json.loads((cache / "dialogs.json").read_text(encoding="utf-8"))
    if info["labels_sha256"] != digest:
        raise ValueError("Evaluation labels changed. Run dialogs.py again.")
    reserved_turns = set()
    for key, expected in info["outputs"].items():
        path = cache / key
        if core.hash_file(path) != expected:
            raise ValueError(f"Dialogue output changed: {key}")
        if key == "dialogs/heldout.tsv":
            for row in core.lines(path):
                reserved_turns.update(row.rstrip("\n").split("\t")[1:])
        else:
            paths.append(path)
    return core.Guard(guard.exact | reserved_turns)


def fingerprint(text):
    return hashlib.sha256(text.encode("utf-8")).digest()[:16]


def sentence_rows(kind, texts, guard, overlap, seen, out, counts):
    for raw in texts:
        counts["input"] += 1
        for text in core.segments(raw, identity):
            if kind == "meetings" and len(text) < 5:
                continue
            counts["spans"] += 1
            if guard.contains(text):
                counts["evaluation"] += 1
                continue
            fp = fingerprint(text)
            if fp in seen:
                counts["duplicate"] += 1
                continue
            seen.add(fp)
            overlap.scan(text)
            counts["lines"] += 1
            counts["han"] += len(text)
            counts["long"] += len(text) >= 16
            out.write(text + "\n")


def generate(cache, online=False, extra=()):
    raw = core.sources(cache, False, without_tatoeba=True)
    raw.update(core.sources(cache, online, "meetings.tsv"))
    simplify = core.Simplify(raw)
    standardize = core.Simplify(raw, "opencc-taiwan.txt", None)

    def normalize(text):
        return simplify(standardize(text))

    guard, digest, paths = dialogs.dependencies(cache, extra)
    guard = baseline(cache, paths, digest, guard)
    val = []
    for meeting in transcripts(raw["meetings.tar.gz"], True):
        val.append([passage(safe_paragraphs(turn, normalize), guard) for turn in meeting])
    overlap = dialogs.Overlap({t for row in val for t in row if len(t) >= 6})
    seen = set()
    for path in paths:
        for line in core.lines(path):
            if path.name == "words.tsv":
                text = line.split("\t", 1)[0]
            elif path.name == "train.tsv":
                text = "".join(line.rstrip("\n").split("\t")[1:])
            else:
                text = line.rstrip("\n")
                seen.add(fingerprint(text))
            overlap.scan(text)

    counts = {"meetings": Counter(), "prompts": Counter()}
    train = Counter()
    heldout = Counter()
    report = {"labels_sha256": digest, "sources": counts, "outputs": {},
              "train": {"meetings": train}, "heldout": {"meetings": heldout}}
    with tempfile.TemporaryDirectory(dir=cache) as temp:
        stage = Path(temp)
        (stage / "dialogs").mkdir()
        (stage / "train").mkdir()
        with (stage / "train/prompts.txt").open("w", encoding="utf-8", newline="\n") as out:
            texts = (safe_paragraphs([s], normalize) for s in sentences(raw["voice-tw.tar.gz"]))
            sentence_rows("prompts", texts, guard, overlap, seen, out, counts["prompts"])
        print("prompts", dict(counts["prompts"]), flush=True)
        with (stage / "train/meetings.txt").open("w", encoding="utf-8", newline="\n") as text_out, \
                (stage / "dialogs/meetings-train.tsv").open("w", encoding="utf-8", newline="\n") as out:
            for meeting in transcripts(raw["meetings.tar.gz"], False):
                train["input"] += 1
                if train["input"] % 300 == 0:
                    print(train["input"], "meetings processed", flush=True)
                clean = [safe_paragraphs(t, normalize) for t in meeting]
                sentence_rows("meetings", clean, guard, overlap, seen, text_out, counts["meetings"])
                turns = dialogs.best_run((passage(t, guard) for t in clean), 3)
                joined = "".join(turns)
                if not turns or guard.contains(joined) or fingerprint(joined) in seen:
                    continue
                seen.add(fingerprint(joined))
                overlap.scan(joined)
                dialogs.record(out, "meetings", turns, train)
        print("meetings", dict(counts["meetings"]), flush=True)
        print("train", dict(train), flush=True)
        taken = set()
        with (stage / "dialogs/meetings-heldout.tsv").open("w", encoding="utf-8", newline="\n") as out:
            for meeting in val:
                heldout["input"] += 1
                turns = dialogs.best_run((t if len(t) >= 6 and t not in overlap.rejected and t not in taken
                                          else "" for t in meeting), 4)
                if not turns or guard.contains("".join(turns)):
                    continue
                taken.update(turns)
                dialogs.record(out, "meetings", turns, heldout)
        print("heldout", dict(heldout), flush=True)
        if train["input"] + heldout["input"] != 1441:
            raise ValueError("Unexpected transcript count")
        for path in sorted(stage.glob("*/*")):
            key = path.relative_to(stage).as_posix()
            report["outputs"][key] = core.hash_file(path)
            path.replace(cache / key)
        core.write_text(stage / "meetings.json", json.dumps(report, indent=2, sort_keys=True) + "\n")
        (stage / "meetings.json").replace(cache / "meetings.json")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=core.CACHE)
    parser.add_argument("--fetch", action="store_true")
    parser.add_argument("--exclude", type=Path, action="append", default=[])
    args = parser.parse_args()
    generate(args.cache.resolve(), args.fetch, args.exclude)
