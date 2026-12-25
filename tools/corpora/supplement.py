#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Expand the initial corpus without changing the original train or blind splits."""
import argparse
import hashlib
import json
import re
import tarfile
import tempfile
import xml.etree.ElementTree as ET
import bz2
from collections import Counter
from pathlib import Path

import prepare as core


def massive(path):
    # The tar also contains labels, scores and worker metadata. Use only queries.
    expected = {"1.1/data/zh-CN.jsonl", "1.1/data/zh-TW.jsonl"}
    with tarfile.open(path, "r|gz") as archive:
        for info in archive:
            if info.name not in expected or not info.isfile():
                continue
            expected.remove(info.name)
            with archive.extractfile(info) as stream:
                for row in stream:
                    turn = json.loads(row)
                    if turn["partition"] == "train":
                        yield re.sub(r"(?<=[一-鿿]) +(?=[一-鿿])", "", turn["utt"])
    if expected:
        raise ValueError("Missing Chinese split")


# Avoid alternate-licence notices, republished articles and aggregated headlines.
WIKI_SKIP = re.compile(
    r"\{\{\s*(?:headline|hi\||voa|cc\b|copy|転載|转载|轉載|著作權|著作权|合理使用|有必要合理使用"
    r"|ngocn|竹新社|柏立社|政府網站資料開放宣告|ktnews|glonews|delete|develop|draft|copyright"
    r"|translation|translated|wikipedia\s*\||wikinews\s*\||source-pr|维基百科翻译|編譯自)", re.I)
WIKI_RELEASED = re.compile(r"\{\{\s*(?:publish(?:ed)?|已发表|已發表|发布|發佈)\s*[|}]", re.I)
WIKI_NOTES = re.compile(
    r"^\s*(?:==+\s*(?:資料|资料|消息|來源|来源|相关|相關|参考|參考|外部|外部連結|延伸|链接|連結|注释|註釋|備註|消息來源)"
    r"|\{\{\s*(?:source\s*[|}]|sources\s*[|}]|publish(?:ed)?\s*[|}]))", re.I | re.M)
WIKI_SPECIAL = re.compile(
    r"\[\[\s*(?:image|file|media|category|檔案|文件|圖像|图像|分类|分類|图片|圖片|[a-z]{2}(?:-[a-z]+)?)\s*:", re.I)
WIKI_LINK = re.compile(r"\[\[([^\[\]\r\n]+)\]\]")
WIKI_TEMPLATE = re.compile(r"\{\{[^{}]*\}\}", re.S)
WIKI_TAG = re.compile(r"<!--.*?-->|<ref\b[^>]*?/>|<(ref|gallery|table|math|pre|code|blockquote)\b[^>]*>.*?</\1>", re.I | re.S)


def clean_wiki(text):
    if not WIKI_RELEASED.search(text) or WIKI_SKIP.search(text):
        return
    # Discard navigation, external links, bibliography and all ancillary material.
    body = WIKI_NOTES.split(text, maxsplit=1)[0]
    body = WIKI_TAG.sub(" ", body)
    for _ in range(6):
        reduced = WIKI_TEMPLATE.sub(" ", body)
        if reduced == body:
            break
        body = reduced
    for line in body.splitlines():
        line = line.strip()
        if (not line or line.startswith(("#", "|", "[http", "=", "!", "{", "*", ":"))
                or WIKI_SPECIAL.search(line) or "}}" in line or "http" in line):
            continue
        # Keep display text only. Adjacent words in main prose should stay adjacent.
        line = WIKI_LINK.sub(lambda m: m[1].split("|")[-1].split(":")[-1], line)
        line = re.sub(r"<[^>]+>|-\{.*?\}-", " ", line).replace("'''", "").replace("''", "")
        yield line


def news(path):
    count = 0
    with bz2.open(path, "rb") as stream:
        for _, elem in ET.iterparse(stream):
            if not elem.tag.endswith("}page"):
                continue
            if elem.findtext("{*}ns") == "0" and elem.find("{*}redirect") is None:
                text = elem.findtext("{*}revision/{*}text") or ""
                yield from clean_wiki(text)
                count += 1
            elem.clear()
    if count != 18708:
        raise ValueError("Unexpected news archive")


MD_SKIP = re.compile(r"<!--.*?-->|~~~.*?~~~|\x60{3}.*?\x60{3}", re.S)
MD_LINK = re.compile(r"\[([^\]\n]+)\](?:\([^\n)]*\)|\[[^\]\n]*\])")
MD_INLINE = re.compile(r"\{\{.*?\}\}|<[^<>\n]*>|\x60[^\x60\n]*\x60|!\[[^\]\n]*\]\([^\n)]*\)")


def markdown(text):
    if text.startswith("---"):
        parts = text.split("\n---", 1)
        if len(parts) == 1:
            return
        text = parts[1]
    body = MD_SKIP.sub("\n", text)
    for row in body.splitlines():
        row = row.strip()
        if not row or row[0] in "|#><{![\x60" or "http://" in row:
            continue
        row = MD_LINK.sub(r"\1", MD_INLINE.sub(" ", row)).replace("**", "")
        yield row


def technical(path):
    count = 0
    wanted = re.compile(r"^[^/]+/content/zh-cn/(?:docs|blog|community|case-studies|releases|training)/.*\.md$")
    with tarfile.open(path, "r|gz") as archive:
        for info in archive:
            if not info.isfile() or not wanted.fullmatch(info.name):
                continue
            if info.size > 4 << 20:
                raise ValueError(f"Unexpected large markdown file: {info.name}")
            with archive.extractfile(info) as stream:
                yield from markdown(stream.read().decode("utf-8-sig"))
            count += 1
    if count < 100:
        raise ValueError("Missing Chinese documentation")


def supplement(raw):
    yield "assistant", massive(raw["massive-1.1.tar.gz"])
    yield "news", news(raw["zhwikinews.xml.bz2"])
    yield "technical", technical(raw["k8s.tar.gz"])


def expand(cache, online=False, extra=()):
    base = json.loads((cache / "metrics.json").read_text(encoding="utf-8"))
    labels = core.targets(core.ROOT / "tests", extra)
    fingerprint = hashlib.sha256("\n".join(sorted(labels)).encode("utf-8")).hexdigest()
    if base["labels_sha256"] != fingerprint:
        raise ValueError("Evaluation set changed. Rerun prepare.py first.")
    seen = set()
    held = set()
    for key, digest in base["outputs"].items():
        path = cache / key
        if core.hash_file(path) != digest:
            raise ValueError(f"Base output changed: {key}")
        if not key.startswith(("train/", "heldout/")):
            continue
        for row in core.lines(path):
            sentence = row.strip()
            seen.add(hashlib.sha256(sentence.encode("utf-8")).digest()[:16])
            if key.startswith("heldout/"):
                held.add(sentence)
    guard = core.Guard(labels | held)
    normalize = core.Simplify(core.sources(cache, False, without_tatoeba=True))
    raw = core.sources(cache, online, "supplement.tsv")
    # Holdouts remain frozen. Additional domains are training only.
    report = {"labels_sha256": fingerprint, "sources": {}, "outputs": {}}
    with tempfile.TemporaryDirectory(dir=cache) as temp:
        stage = Path(temp)
        for kind, rows in supplement(raw):
            print("Processing", kind, flush=True)
            counts = report["sources"][kind] = Counter()
            path = stage / f"{kind}.txt"
            with path.open("w", encoding="utf-8", newline="\n") as output:
                for row in rows:
                    counts["input"] += 1
                    for line in core.segments(row, normalize):
                        if kind in ("technical", "news") and len(line) < 5:
                            continue
                        counts["spans"] += 1
                        if guard.contains(line):
                            counts["evaluation"] += 1
                            continue
                        fp = hashlib.sha256(line.encode("utf-8")).digest()[:16]
                        if fp in seen:
                            counts["duplicate"] += 1
                            continue
                        seen.add(fp)
                        counts["lines"] += 1
                        counts["han"] += len(line)
                        counts["long"] += len(line) >= 16
                        output.write(line + "\n")
            print(f"{kind:<12} {counts['lines']:>9,} segments {counts['han']:>11,} Han", flush=True)
            report["outputs"][f"train/{kind}.txt"] = core.hash_file(path)
        for path in sorted(stage.glob("*.txt")):
            path.replace(cache / "train" / path.name)
        core.write_text(stage / "supplement.json", json.dumps(report, indent=2, sort_keys=True) + "\n")
        (stage / "supplement.json").replace(cache / "supplement.json")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=core.CACHE)
    parser.add_argument("--fetch", action="store_true")
    parser.add_argument("--exclude", type=Path, action="append", default=[])
    args = parser.parse_args()
    expand(args.cache.resolve(), args.fetch, args.exclude)
