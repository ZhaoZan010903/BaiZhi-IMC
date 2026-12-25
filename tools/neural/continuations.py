"""Train a sparse table from the pinned R2 transcription, without a GPU.

Usage after compiling tools/neural/continuations.cpp:
  python -B tools/neural/continuations.py build/colab-093/r2/data build/continuations.exe build/suffix
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import numpy as np


BUCKETS = 1 << 17
CAPACITY = 9 * BUCKETS
ROWS = 6400
MASK = (1 << 26) - 1
MAGIC = 0x31435A42
# A conversational record often has a second single-utterance view. Exclude
# these duplicate views, along with project prompts. Retain unpaired chat and
# shopping messages that prepare.js wrote to the two additional train files.
SKIP = {"train/prompts.txt", "dialogs/meetings-train.tsv", "dialogs/train.tsv"}
WEIGHTS = {
    "train/meetings.txt": 2,
    "commerce/train.txt": 4, "commerce/dialogs.tsv": 4, "instruct/train.txt": 4,
    "train/news.txt": 8, "train/technical.txt": 8,
}


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def write_layout(cfg, path):
    vocabulary = 2166136261
    for c in cfg["alphabet"][:ROWS]:
        vocabulary = ((vocabulary ^ c) * 16777619) & 0xFFFFFFFF
    with path.open("wb") as f:
        f.write(struct.pack("<III", len(cfg["pairs"]), len(cfg["groups"]), vocabulary))
        for symbol, reading in cfg["pairs"]:
            letter = 0
            if symbol >= 5 and reading >= 32:
                letter = ord(cfg["syllables"][reading-32][0]) - 96
                if not 1 <= letter <= 26:
                    raise ValueError("Invalid initial")
            f.write(struct.pack("<HH", symbol, letter))
        for g in cfg["groups"]:
            weight = 0 if g["p"] in SKIP else WEIGHTS.get(g["p"], 16)
            f.write(struct.pack("<III", g["start"], g["end"], weight))
    return vocabulary


def dictionary(cfg, lexicon):
    symbols = {chr(c): i for i, c in enumerate(cfg["alphabet"][:ROWS]) if i >= 5 and c}
    allowed = np.zeros(ROWS * 8192, dtype=np.bool_)
    with lexicon.open(encoding="utf-8") as f:
        for line in f:
            fields = line.rstrip("\r\n").split("\t")
            if len(fields) != 3:
                continue
            keys, word, _ = fields
            if (1 <= len(word) <= 2 and keys.count(" ") + 1 == len(word)
                    and all(c in symbols for c in word)):
                value = symbols[word[0]] * 8192
                if len(word) == 2:
                    value += symbols[word[1]]
                allowed[value] = True
    return allowed


def select(rows, allowed):
    value = rows[:, 2]
    support = value >> 30
    share = (value >> 26) & 15
    two_keys = (value & 8191) != 0
    one_prior = (rows[:, 1] & MASK) == 0
    # The stored share is floor(32 * majority_fraction) - 16, clipped to 15.
    # With just one prior character require 6 votes and >= 26/32. Given
    # 2-3 prior characters require 3 and >= 20/32 or 22/32 for one/two keys.
    enough = np.where(one_prior, (support >= 2) & (share >= 10),
                      (support >= 1) & (share >= np.where(two_keys, 6, 4)))
    return rows[enough & allowed[value & MASK]]


def compact(rows):
    # A child that gives the same answer as its nearest live ancestor can
    # be omitted. Never drop a reversal A -> B -> A at the deepest level.
    keys = (rows[:, 0].astype(np.uint64) << 32) | rows[:, 1]
    if not len(keys) or np.any(keys[1:] <= keys[:-1]):
        raise ValueError("Expected sorted, distinct continuation keys")
    values = rows[:, 2] & MASK
    parent = keys & np.uint64(0xFFFFFFFFFFFFE000)
    pos = np.searchsorted(keys, parent)
    two = (keys != parent) & (keys[pos] == parent)
    parent[~two] = keys[~two] & np.uint64(0xFFFFFFFFFC000000)
    pos = np.searchsorted(keys, parent)
    redundant = (keys != parent) & (keys[pos] == parent) & (values[pos] == values)
    return rows[~redundant]


def write_table(path, rows, vocabulary):
    if not len(rows) or len(rows) > CAPACITY or rows[-1, 0] >= BUCKETS:
        raise ValueError("Revisit the continuation table capacity")
    offsets = np.zeros(BUCKETS+1, dtype="<u4")
    offsets[1:] = np.bincount(rows[:, 0], minlength=BUCKETS).cumsum()
    with path.open("wb") as f:
        f.write(struct.pack("<4I", MAGIC, 1, vocabulary, len(rows)))
        f.write(offsets.tobytes())
        f.write(rows[:, 1:].astype("<u4").tobytes())
        f.write(bytes((CAPACITY-len(rows))*8))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("data", type=Path)
    parser.add_argument("trainer", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    layout, tokens = args.data / "layout.json", args.data / "tokens.u16"
    lexicon = Path(__file__).resolve().parents[2] / "data/lexicon.tsv"
    cfg = json.loads(layout.read_bytes())
    if (cfg["version"] != 1 or cfg["sha256"] != digest(tokens) or cfg["lexicon"] != digest(lexicon)
            or len(cfg["alphabet"]) < ROWS or len(cfg["groups"]) != 21):
        raise ValueError("Expected a verified R2 transcription")
    links, raw = args.out / "layout.bin", args.out / "suffix.raw"
    vocabulary = write_layout(cfg, links)
    subprocess.run([str(args.trainer.resolve()), str(links), str(tokens), str(raw)], check=True)
    with raw.open("rb") as f:
        magic, version, used, n = struct.unpack("<4I", f.read(16))
    if (magic, version, used) != (MAGIC, 1, vocabulary) or raw.stat().st_size != 16+12*n:
        raise ValueError("Unexpected training output")
    items = np.memmap(raw, dtype="<u4", mode="r", offset=16, shape=(n, 3))
    rows = select(items, dictionary(cfg, lexicon))
    result = compact(rows)
    output = args.out / "continuations.bzc"
    write_table(output, result, vocabulary)
    print("Before backoff:", len(rows), "retained:", len(result), "SHA256:", digest(output))


if __name__ == "__main__":
    main()
