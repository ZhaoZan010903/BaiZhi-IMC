#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build isolated supplementary Chinese segments for sparse ranking only.

This script never writes to the original corpus, its profile or its reports.
A clean run needs the complete, frozen training cache and the six public
files in data/corpora/extension.tsv. Use --fetch explicitly to obtain them.
"""
import argparse
import gzip
import hashlib
import json
import re
import tempfile
import unicodedata
from collections import Counter
from pathlib import Path

import prepare as core


SOURCES = ("aishell3", "aishell1", "oasst2")
SCENES = core.ROOT / "data" / "writing" / "scenes.tsv"
UNSUITABLE = re.compile(
    "身份证|身份證|身分證|微信号|微信號|银行卡号|銀行卡號|手机号码|手機號碼|密码|密碼|"
    "验证码|驗證碼|社保号|家庭住址|联系方式|聯繫方式|电子邮箱|電子郵箱|"
    "[零〇一二三四五六七八九幺]{7,}|[一二三四五六七八九]万[一二三四五六七八九]千"
    "[一二三四五六七八九]百[一二三四五六七八九]十[一二三四五六七八九]"
)
BLOCK = re.compile(r"\x00|~~~|\x60\x60\x60|</?\w+>|(?:^|\n)\s*(?:>|#)")
SHAPE = re.compile(r"[\u4e00-\u9fff]{3,96}")


def sha_lines(rows):
    return hashlib.sha256("\n".join(sorted(rows)).encode("utf-8")).hexdigest()


def base_snapshot(cache):
    """Read pinned output names only. Never glob unrelated build directories."""
    paths = {}
    for row in core.lines(core.DATA / "reports.tsv"):
        if not row.strip() or row.startswith("#"):
            continue
        rel, expected = row.strip().split("\t")
        report = cache / rel
        if core.hash_file(report) != expected:
            raise ValueError(f"Expected the complete frozen training profile: {report}")
        for key, digest in json.loads(report.read_text(encoding="utf-8"))["outputs"].items():
            if not key.startswith(("train/", "heldout/", "dialogs/")):
                continue
            src = cache / key
            if core.hash_file(src) != digest:
                raise ValueError(f"Changed training input: {src}")
            paths[key] = src
    raw = {}
    table = core.manifest()
    for name in ("opencc-chars.txt", "opencc-phrases.txt"):
        src = cache / "raw" / name
        if core.hash_file(src) != table[name][1]:
            raise ValueError(f"Unexpected conversion dictionary: {src}")
        raw[name] = src
    return paths, core.Simplify(raw)


def dialog_rows(path):
    for line in core.lines(path):
        if line.strip() and not line.startswith("#"):
            yield line.strip().split("\t")[1:]


def guard_for(paths, report):
    # Only the exclusions, never key sequences or outputs of a candidate engine.
    labels = core.targets(core.ROOT / "tests")
    report["excluded_targets"] = len(labels)
    report["targets_sha256"] = sha_lines(labels)
    other = set()
    for key, path in paths.items():
        if key.startswith("heldout/"):
            other.update(x.strip() for x in core.lines(path) if x.strip())
        elif key.endswith("heldout.tsv"):
            for row in dialog_rows(path):
                other.update(row)
    report["excluded_heldout"] = len(other)
    report["heldout_sha256"] = sha_lines(other)
    return core.Guard(labels | other)


def aishell(path, paired, counts):
    for row in core.lines(path):
        counts["rows"] += 1
        fields = row.split()[1:]   # Drop the utterance ID, no speaker metadata.
        if paired:
            if len(fields) % 2 or any(len(ch) != 1 for ch in fields[::2]):
                counts["malformed"] += 1
                continue
            fields = fields[::2]   # AISHELL-3 interleaves characters with pinyin.
        text = "".join(fields)
        if not core.HAN.fullmatch(text):
            counts["non_han"] += 1
            continue
        yield text


def suitable(message):
    if (message.get("lang") != "zh" or message.get("review_result") is not True
            or message.get("deleted") is not False or message.get("synthetic") is not False
            or message.get("tree_state") != "ready_for_export"):
        return False
    tags = message.get("labels") or {}
    def score(key, default=1):
        return (tags.get(key) or {}).get("value", default)
    # PII and prohibited-content annotations are required, even if the
    # message has a positive overall review. Fail closed on missing labels.
    if any(score(key) != 0 for key in (
            "pii", "lang_mismatch", "hate_speech", "sexual_content", "not_appropriate")):
        return False
    if (score("spam") > .20 or score("toxicity") > .25 or score("violence") > .25
            or score("quality", 0) < .45):
        return False
    if message["role"] == "assistant":
        return (message.get("rank") in (0, 1) and score("fails_task") <= .20
                and score("helpfulness", 0) >= .4)
    return message["role"] == "prompter"


def assistant(path, counts):
    with gzip.open(path, "rb") as stream:
        for line in stream:
            if b'"zh"' not in line:
                continue
            message = json.loads(line)
            if message.get("lang") != "zh":
                continue
            counts["rows"] += 1
            if not suitable(message):
                counts["rejected_review"] += 1
                continue
            text = unicodedata.normalize("NFKC", message["text"])
            if BLOCK.search(text) or core.CONTACT.search(text) or UNSUITABLE.search(text):
                counts["rejected_message"] += 1
                continue
            counts["messages"] += 1
            yield from core.HAN.findall(text)


def extract(raw, normalize, guard, stats):
    found = {}
    for name in SOURCES:
        card = raw[name + "-readme.md"].read_text(encoding="utf-8")
        if "license: apache-2.0" not in card.split("---", 2)[1]:
            raise ValueError(f"Unrecognized data license for {name}")
        counts = stats[name] = Counter()
        source = (assistant(raw["oasst2.gz"], counts) if name == "oasst2"
                  else aishell(raw[name + ".txt"], name == "aishell3", counts))
        for row in source:
            text = normalize(row)
            if (not SHAPE.fullmatch(text) or core.REPEAT.search(text)
                    or UNSUITABLE.search(text) or len(set(text)) < 3):
                counts["rejected_segment"] += 1
            elif guard.contains(text):
                counts["excluded"] += 1
            elif text in found:
                counts["duplicate"] += 1
            else:
                found[text] = name
        if not counts["rows"]:
            raise ValueError(f"Empty source: {name}")
    return found


def subtract_original(found, paths, stats):
    """Remove duplicate segments and long verbatim fragments in the old data."""
    prefix = {}
    for text in found:
        if len(text) >= 8:
            prefix.setdefault(text[:6], []).append(text)
    def reject(text):
        name = found.pop(text, None)
        if name:
            stats[name]["in_base"] += 1
    def visit(text):
        reject(text)
        for i in range(len(text) - 7):
            for candidate in prefix.get(text[i:i+6], ()):
                if text.startswith(candidate, i):
                    reject(candidate)
    for key, path in paths.items():
        if key.startswith("train/"):
            for line in core.lines(path):
                visit(line.strip())
        elif key.endswith("train.tsv"):
            for row in dialog_rows(path):
                for turn in row:
                    reject(turn)
                visit("".join(row))
    for row in dialog_rows(SCENES):
        for turn in row:
            reject(turn)
        visit("".join(row))


def output(stage, found, stats):
    # Stable cross-source order even with a trainer that streams one pass.
    order = sorted(found, key=lambda text: hashlib.sha256(text.encode("utf-8")).digest())
    quota = {"aishell1": 225, "aishell3": 175, "oasst2": 100}
    reserve = []
    for text in order:
        name = found[text]
        if quota[name] and 10 <= len(text) <= 26:
            quota[name] -= 1
            reserve.append(text)
            stats[name]["heldout"] += 1
    if any(quota.values()):
        raise ValueError("Cannot satisfy the independent holdout allocation")
    guard = core.Guard(reserve)
    core.write_text(stage / "heldout.txt", "".join(x + "\n" for x in reserve))
    with (stage / "train.txt").open("w", encoding="utf-8", newline="\n") as stream:
        for text in order:
            counts = stats[found[text]]
            if guard.contains(text):
                if text not in guard.exact:
                    counts["contains_heldout"] += 1
                continue
            stream.write(text + "\n")
            counts["train"] += 1
            counts["characters"] += len(text)
            if len(text) >= 16:
                counts["long"] += 1


def build(cache, online, verify):
    dest = cache / "extension"
    dest.mkdir(exist_ok=True)
    raw = core.sources(dest, online, "extension.tsv")
    paths, normalize = base_snapshot(cache)
    report = {
        "sources": {},
        "scenes_sha256": sha_lines("\t".join(row) for row in dialog_rows(SCENES)),
        "inputs": {name: core.hash_file(path) for name, path in raw.items()},
    }
    guard = guard_for(paths, report)
    stats = report["sources"]
    found = extract(raw, normalize, guard, stats)
    subtract_original(found, paths, stats)
    with tempfile.TemporaryDirectory(dir=dest) as directory:
        stage = Path(directory)
        output(stage, found, stats)
        for key in ("train", "characters", "long", "heldout"):
            report[key] = sum(x[key] for x in stats.values())
        report["outputs"] = {name: core.hash_file(stage / name) for name in ("train.txt", "heldout.txt")}
        core.write_text(stage / "report.json", json.dumps(report, indent=2, sort_keys=True) + "\n")
        hashes = dict(report["outputs"], **{"report.json": core.hash_file(stage / "report.json")})
        if verify:
            expected = dict(row.strip().split("\t") for row in core.lines(core.DATA / "extension-reports.tsv")
                            if row.strip() and not row.startswith("#"))
            if hashes != expected or any(core.hash_file(dest / name) != digest for name, digest in hashes.items()):
                raise ValueError("Recomputed, published or installed extension snapshot differs")
        else:
            for name in hashes:
                (stage / name).replace(dest / name)
        print(json.dumps(report, sort_keys=True))
        for name, digest in hashes.items():
            print(f"{name}\t{digest}")


def audit(cache):
    """Check persisted rows independently, also reporting new adjacent pairs."""
    folder = cache / "extension"
    paths, _ = base_snapshot(cache)
    stats = json.loads((folder / "report.json").read_text(encoding="utf-8"))

    def rows(name):
        material = [s.rstrip("\n") for s in core.lines(folder / (name + ".txt"))]
        if (len(material) != stats[name] or len(material) != len(set(material))
                or any(not SHAPE.fullmatch(s) for s in material)):
            raise ValueError(f"Invalid {name} rows")
        sizes = sorted(map(len, material))
        print(name, "rows", len(material), "characters", sum(sizes),
              "min", sizes[0], "median", sizes[len(sizes)//2],
              "p95", sizes[len(sizes)*95//100], "max", sizes[-1])
        return set(material)

    train, reserve = rows("train"), rows("heldout")
    if (sum(map(len, train)) != stats["characters"]
            or sum(len(s) >= 16 for s in train) != stats["long"]):
        raise ValueError("Incorrect character or length totals")
    previous = guard_for(paths, {})
    heldout = core.Guard(reserve)
    if (any(previous.contains(s) or heldout.contains(s) for s in train)
            or any(previous.contains(s) for s in reserve)):
        raise ValueError("Evaluation overlap")

    def originals():
        for key, path in paths.items():
            if key.startswith("train/"):
                for row in core.lines(path):
                    yield row.strip()
            elif key.endswith("train.tsv"):
                for turns in dialog_rows(path):
                    yield from turns
        for turns in dialog_rows(SCENES):
            yield from turns

    pairs = Counter(s[i:i+2] for s in train for i in range(len(s)-1))
    unseen = set(pairs)
    total = 0
    for row in originals():
        total += 1
        if row in train or heldout.contains(row):
            raise ValueError("Base duplicate or new held-out segment in original training")
        for i in range(len(row)-1):
            unseen.discard(row[i:i+2])
    print("Original segments and turns checked", total)
    print("Distinct adjacent pairs", len(pairs), "new", len(unseen),
          "new observed >=2 times", sum(pairs[x] >= 2 for x in unseen),
          "new observed >=5 times", sum(pairs[x] >= 5 for x in unseen))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--cache", type=Path, default=core.CACHE, help="complete original corpus cache")
    cli.add_argument("--fetch", action="store_true", help="fetch missing extension inputs only")
    cli.add_argument("--verify", action="store_true", help="rebuild and compare without replacing the output")
    cli.add_argument("--audit", action="store_true", help="verify, then scan stored text for overlap and coverage")
    args = cli.parse_args()
    build(args.cache.resolve(), args.fetch, args.verify or args.audit)
    if args.audit:
        audit(args.cache.resolve())
