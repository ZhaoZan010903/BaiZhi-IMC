"""Validate a BaiZhi checkpoint and export a CPU-only, memory-mapped reader."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import zipfile

import numpy as np

H, C, P, M = 128, 6400, 512, 32768
SHAPES = {
    "ch.weight": (C, H), "py.weight": (P, H),
    "left.weight_ih_l0": (3*H, H), "right.weight_ih_l0": (3*H, H),
    "left.weight_hh_l0": (3*H, H), "right.weight_hh_l0": (3*H, H),
    "a.weight": (H, H), "a.bias": (H,), "b.weight": (H, H),
    "skip.weight": (H, H), "out.weight": (C, H), "out.bias": (C,),
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def checkpoint(path, choice):
    with zipfile.ZipFile(path) as z:
        if sorted(z.namelist()) != ["best.npz", "last.npz", "metrics.json"]:
            raise ValueError("Unexpected training output files")
        if any(i.file_size > 9_000_000 for i in z.infolist()):
            raise ValueError("Oversized checkpoint")
        report = json.loads(z.read("metrics.json"))
        data = z.read(choice + ".npz")
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        if any(i.file_size > 5_000_000 for i in z.infolist()) or len(z.infolist()) != len(SHAPES):
            raise ValueError("Unexpected tensor container")
    with np.load(io.BytesIO(data), allow_pickle=False) as archive:
        if set(archive.files) != set(SHAPES):
            raise ValueError("Unexpected weights")
        w = {}
        for k, shape in SHAPES.items():
            a = archive[k]
            if a.shape != shape or a.dtype != "<f4" or not (np.abs(a) < 100).all():
                raise ValueError("Invalid weight: " + k)
            w[k] = a
    return report, w


def index(cfg, lexicon):
    chars = np.array(cfg["alphabet"][:C], dtype="<u2")
    # Keep unannotated characters on the same UNK row as during training.
    annotated = {c for (c, p), n in zip(cfg["pairs"], cfg["occurrences"]) if p>=32 and n}
    for i in range(5, C):
        if i not in annotated:
            chars[i] = 0
    reverse = np.full(65536, 4, dtype="<u2")
    for i, c in enumerate(chars):
        if c:
            if not 0x3400 <= c <= 0x9fff or reverse[c] != 4:
                raise ValueError("Invalid character table")
            reverse[c] = i
    labels = np.zeros(P, dtype="S8")
    labels[1:4] = ["zh", "ch", "sh"]
    labels[5:31] = list("abcdefghijklmnopqrstuvwxyz")
    labels[32:32+len(cfg["syllables"])] = cfg["syllables"]
    name = {s.decode(): i for i, s in enumerate(labels) if i >= 32 and s}
    if digest(lexicon.read_bytes()) != cfg["lexicon"]:
        raise ValueError("Dictionary has changed")
    counts = {(c, p): v for (c, p), v in zip(cfg["pairs"], cfg["occurrences"])}
    # Only export verified single-character pronunciations. The phrase
    # decoder retains its own paths for less common readings and rare names.
    full = [dict() for _ in range(P)]
    with lexicon.open(encoding="utf-8") as stream:
        for row in stream:
            if not row.strip() or row.startswith("#"):
                continue
            spell, word, freq, *_ = row.rstrip().split("\t")
            if len(word) != 1 or spell not in name or ord(word) > 0xffff:
                continue
            c = int(reverse[ord(word)])
            if c < 5:
                continue
            p = name[spell]
            count = counts.get((c, p), 0)
            if not count:
                continue
            classes = [p, 5+ord(spell[0])-97]
            retro = {"zh":1,"ch":2,"sh":3}.get(spell[:2])
            if retro:
                classes.append(retro)
            for code in classes:
                full[code][c] = full[code].get(c, 0) + count
    ids = np.zeros(M, dtype="<u2")
    begin = np.zeros(P+2, dtype="<u2")
    for p, candidates in enumerate(full):
        order = sorted(candidates, key=lambda c: (-candidates[c], c))
        start = int(begin[p])
        end = start+len(order)
        if end > M:
            raise ValueError("Too many character readings")
        ids[start:end] = order
        begin[p+1] = end
    return chars, reverse, labels, begin, ids


def quantize(tensor):
    scale = np.maximum(np.abs(tensor).max(axis=1)/127., 1e-10)
    data = np.rint(tensor/scale[:, None]).clip(-127, 127).astype(np.int8)
    packed = np.empty(len(data), dtype=[("scale", "<f4"), ("values", "i1", (3*H,))])
    packed["values"], packed["scale"] = data, scale
    return packed


def verify_layout(cfg, report):
    # The first pre-layout public-corpus run used this immutable snapshot.
    old = ("0d740d4ffde1f854135880d4727ddf4a582ccd48a09d6a19baae7ecac1555db9"
           if report.get("hash")=="135cc7880ec1486ac15553662497928bf588242edf3138e201722ed293bae02a"
           else None)
    content = (json.dumps(cfg, separators=(",",":"))+"\n").encode()
    if report.get("layout", old) != digest(content):
        raise ValueError("Training character and syllable layout mismatch")


def convert(cfg, lexicon, report, w, choice):
    verify_layout(cfg, report)
    epoch = report["best"] if choice == "best" else report["log"][-1]["epoch"]
    if report["version"] != 1 or report["hash"] != cfg["sha256"] or not 0 < epoch <= len(report["log"]):
        raise ValueError("Training snapshot mismatch")
    n = sum(row["targets"] for row in report["log"][:epoch])
    tables = index(cfg, lexicon)
    # Accumulate the two small products in FP64, then round once to FP32.
    # Both Windows and Android use the same row order and gate layout.
    def fold(key, matrix):
        return (w[key].astype(np.float64) @ w[matrix].astype(np.float64).T).astype("<f4")

    left = quantize(fold("ch.weight", "left.weight_ih_l0"))
    right = quantize(fold("py.weight", "right.weight_ih_l0"))
    weights = (left, right, w["left.weight_hh_l0"].T, w["right.weight_hh_l0"].T,
               w["a.weight"].T, w["b.weight"].T, w["a.bias"], fold("py.weight", "skip.weight"),
               w["out.weight"], w["out.bias"])
    head = struct.pack("<8I", 0x31525a42, 1, H, C, P, tables[3][P], epoch, n)
    return head + b"".join(x.tobytes(order="C") for x in (*tables, *weights))


def main():
    arg = argparse.ArgumentParser()
    arg.add_argument("input", type=Path)
    arg.add_argument("layout", type=Path)
    arg.add_argument("output", type=Path)
    arg.add_argument("--choice", choices=("best", "last"), default="best")
    arg.add_argument("--lexicon", type=Path, default=Path("data/lexicon.tsv"))
    arg.add_argument("--smoke", action="store_true")
    args = arg.parse_args()
    cfg = json.loads(args.layout.read_text(encoding="utf-8"))
    report, w = checkpoint(args.input, args.choice)
    if bool(report["smoke"]) != args.smoke:
        raise ValueError("Smoke-test and production weights are separate")
    content = convert(cfg, args.lexicon, report, w, args.choice)
    args.output.write_bytes(content)
    print(args.output, len(content), digest(content), struct.unpack_from("<8I", content))


if __name__ == "__main__":
    main()
