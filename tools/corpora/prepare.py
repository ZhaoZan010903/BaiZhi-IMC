#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Recreate clean, source-separated UTF-8 text for the optional offline trainer."""
import argparse
import bz2
import hashlib
import json
import re
import tempfile
import unicodedata
import urllib.request
import zipfile
from collections import Counter
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "data" / "corpora"
CACHE = ROOT / "build" / "agent-corpus"
TATOEBA = "cmn_sentences_detailed.tsv.bz2"
HAN = re.compile("[\u4e00-\u9fff]+")
CONTACT = re.compile(r"@|(?:https?://)|www\.|(?:\d[\s.+-]*){7}", re.I)
REPEAT = re.compile(r"(.)\1{4}|(..)\2{3}|(...)\3{3}")


def hash_file(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def manifest(name="sources.tsv"):
    entries = {}
    for line in (DATA / name).read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        name, size, digest, url = line.split("\t")
        if (name in entries or not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]*", name)
                or not re.fullmatch(r"[a-f0-9]{64}", digest) or int(size) < 1
                or not url.startswith("https://")):
            raise ValueError(f"Invalid source registration: {name}")
        entries[name] = (int(size), digest, url)
    return entries


def fetch(path, size, digest, url):
    # Size and content must match before a download becomes part of the cache.
    with tempfile.TemporaryDirectory(dir=path.parent) as temp:
        pending = Path(temp) / "source.part"
        request = urllib.request.Request(url, headers={"User-Agent": "BaiZhi-IMC corpus builder"})
        with urllib.request.urlopen(request, timeout=120) as source, pending.open("wb") as out:
            if not source.geturl().startswith("https://"):
                raise ValueError("Unexpected non-HTTPS redirect")
            for chunk in iter(lambda: source.read(1 << 20), b""):
                if out.tell() + len(chunk) > size:
                    raise ValueError(f"{path.name}: upstream snapshot changed")
                out.write(chunk)
        if pending.stat().st_size != size or hash_file(pending) != digest:
            raise ValueError(f"{path.name}: upstream snapshot changed")
        pending.replace(path)


def sources(cache, online, table="sources.tsv", *, without_tatoeba=False):
    raw = cache / "raw"
    raw.mkdir(parents=True, exist_ok=True)
    verified = {}
    for name, (size, digest, url) in manifest(table).items():
        if name == TATOEBA and without_tatoeba:
            continue
        path = raw / name
        legacy = ROOT / "build" / TATOEBA
        if name == TATOEBA and not path.exists() and legacy.exists():
            path = legacy
        if name == TATOEBA and (not path.exists() or path.stat().st_size != size or hash_file(path) != digest):
            raise ValueError(f"Tatoeba is a rotating weekly export. Place the 2026-12-12 snapshot in "
                             f"{raw / TATOEBA} or rebuild with --without-tatoeba.")
        if online and not path.exists():
            print("Downloading", name, flush=True)
            fetch(path, size, digest, url)
        if not path.exists():
            raise FileNotFoundError(f"Missing {path}. Supply the checked snapshot or pass --fetch.")
        if path.stat().st_size != size or hash_file(path) != digest:
            raise ValueError(f"Source size or SHA-256 mismatch: {name}")
        verified[name] = path
    return verified


def lines(path):
    with path.open("r", encoding="utf-8-sig") as stream:
        yield from stream


def write_text(path, text):
    with path.open("w", encoding="utf-8", newline="\n") as out:
        out.write(text)


class Simplify:
    """OpenCC traditional-to-simplified tables. Longest phrase first."""
    def __init__(self, raw, phrases="opencc-phrases.txt", chars="opencc-chars.txt"):
        def mapping(name):
            result = {}
            for line in lines(raw[name]):
                if not line.strip() or line.startswith("#"):
                    continue
                key, values = line.rstrip().split("\t")
                result[key] = values.split()[0]
            return result
        self.chars = str.maketrans(mapping(chars)) if chars else {}
        self.phrases = mapping(phrases)
        self.keys = {}
        for key in sorted(self.phrases, key=lambda x: (-len(x), x)):
            self.keys.setdefault(key[0], []).append(key)
        self.initial = re.compile("[" + re.escape("".join(sorted(self.keys))) + "]")

    def __call__(self, text):
        # Exceptions like 乾坤 must not be converted a second time.
        result = []
        pos = 0
        for m in self.initial.finditer(text):
            if m.start() < pos:
                continue
            for key in self.keys[m[0]]:
                if not text.startswith(key, m.start()):
                    continue
                result.append(text[pos:m.start()].translate(self.chars))
                result.append(self.phrases[key])
                pos = m.start() + len(key)
                break
        result.append(text[pos:].translate(self.chars))
        return "".join(result)


def targets(tests, extra=()):
    """Use evaluation labels only as an exclusion list. No spelling is ingested."""
    banned = set()
    for path in sorted(set(tests.glob("*.tsv")).union(extra)):
        for line in lines(path):
            if not line.strip() or line.startswith("#"):
                continue
            fields = line.strip().split("\t")
            label = fields[-1]
            if HAN.fullmatch(label):
                banned.add(label)
                if len(fields) == 4:
                    context = re.split(r"[.|]", fields[1].rstrip("."))[-1]
                    if HAN.fullmatch(context):
                        banned.add(context + label)
    fixture = tests / "composition.cpp"
    if fixture.exists():
        banned.update(re.findall(r'L"([\u4e00-\u9fff]{4,})"', fixture.read_text(encoding="utf-8")))
    return banned


class Guard:
    """Reject all exact labels and any longer text containing an entire test sentence."""
    def __init__(self, labels):
        self.exact = set(labels)
        self.buckets = {}
        for label in sorted(self.exact):
            if len(label) >= 5:
                self.buckets.setdefault(label[:4], []).append(label)
        self.buckets = {key: tuple(values) for key, values in self.buckets.items()}

    def contains(self, text):
        if text in self.exact:
            return True
        for idx in range(len(text) - 4):
            candidates = self.buckets.get(text[idx:idx + 4])
            if candidates and text.startswith(candidates, idx):
                return True
        return False


def paragraphs(path):
    # Gutenberg plain text wraps by visual width. Rejoin display lines before
    # splitting sentences. Keep only the literary body between the two markers.
    active = False
    para = []
    blank = 0
    for line in lines(path):
        if line.startswith("*** START OF THIS PROJECT GUTENBERG EBOOK"):
            active = True
        elif line.startswith("*** END OF THIS PROJECT GUTENBERG EBOOK") and active:
            if para:
                yield "".join(para)
            return
        elif active:
            if not line.strip():
                blank += 1
                continue
            if blank > 1 or (para and line[:1].isspace() and para[-1][-1:] in "。！？：」”"):
                if para:
                    yield "".join(para)
                    para.clear()
            blank = 0
            para.append(line.strip())
    raise ValueError(f"Missing literary boundaries in {path}")


def crosswoz_dialogs(path, validation=False):
    # The checked JSON has exactly one 'content' on each message line.
    # Extract that single string, never a user state, ID or annotated address.
    count = 0
    conversation = []
    filename, size, expected = (("val.json", 38909408, 8458) if validation
                                else ("train.json", 389814229, 84692))
    with zipfile.ZipFile(path) as archive:
        if archive.getinfo(filename).file_size != size:
            raise ValueError("Unexpected dialogue snapshot")
        with archive.open(filename) as stream:
            for line in stream:
                if b'"messages": [' in line:
                    if conversation:
                        yield conversation
                    conversation = []
                    continue
                if b'"content":' not in line:
                    continue
                encoded = line.strip().removesuffix(b",")
                if not encoded.startswith(b'"content":'):
                    raise ValueError("Unexpected JSON layout")
                content = json.loads(encoded.split(b":", 1)[1])
                if not isinstance(content, str):
                    raise ValueError("Invalid turn")
                conversation.append(content)
                count += 1
    if count != expected:
        raise ValueError("Incomplete CrossWOZ split")
    if conversation:
        yield conversation


def kdconv_dialogs(raw, validation=False):
    suffix = "-dev" if validation else ""
    for domain in ("film", "music", "travel"):
        with raw[f"kd-{domain}{suffix}.json"].open(encoding="utf-8-sig") as stream:
            for dialog in json.load(stream):
                yield [turn["message"] for turn in dialog["messages"]]


def tatoeba(path):
    with bz2.open(path, "rt", encoding="utf-8") as stream:
        for row in stream:
            fields = row.rstrip("\r\n").split("\t")
            if len(fields) != 6 or fields[1] != "cmn":
                raise ValueError("Unexpected Tatoeba data")
            yield fields[2]


def corpora(raw):
    # Only the existing, already-attributed Tatoeba snapshot is reused.
    yield "tatoeba", tatoeba(raw[TATOEBA]) if TATOEBA in raw else ()
    names = ("cv-col-cn.txt", "cv-col-tw.txt", "cv-cn.txt")
    yield "voice", (line for name in names for line in lines(raw[name]))
    yield "kdconv", (turn for dialog in kdconv_dialogs(raw) for turn in dialog)
    yield "crosswoz", (turn for dialog in crosswoz_dialogs(raw["crosswoz.zip"]) for turn in dialog)
    yield "reference", lines(raw["cv-wiki-cn.txt"])
    books = ("27166", "24042", "25271", "25242")
    yield "literature", (para for book in books for para in paragraphs(raw[f"luxun-{book}.txt"]))


def segments(text, normalize):
    if CONTACT.search(text):
        return
    # Never join unrelated Han text across ASCII, punctuation or URL boundaries.
    for match in HAN.finditer(text):
        if 3 <= len(match[0]) <= 96 and not REPEAT.search(match[0]):
            chinese = normalize(match[0])
            if HAN.fullmatch(chinese):
                yield chinese


def split_sources(raw, out, normalize, labels):
    seen = set()
    held = set()
    stats = {}
    guard = Guard(labels)
    for kind, rows in corpora(raw):
        counts = stats[kind] = Counter()
        with (out / "train" / f"{kind}.tmp").open("w", encoding="utf-8", newline="\n") as stage, \
                (out / "heldout" / f"{kind}.txt").open("w", encoding="utf-8", newline="\n") as hold:
            for row in rows:
                counts["input"] += 1
                for text in segments(row, normalize):
                    counts["spans"] += 1
                    if guard.contains(text):
                        counts["evaluation"] += 1
                        continue
                    fp = hashlib.sha256(text.encode("utf-8")).digest()[:16]
                    if fp in seen:
                        counts["duplicate"] += 1
                        continue
                    seen.add(fp)
                    # Existing Tatoeba rows were used by 0.9.1 and cannot form a blind set.
                    if (kind != "tatoeba" and 8 <= len(text) <= 24 and fp[0] < 2
                            and counts["heldout"] < 500):
                        hold.write(text + "\n")
                        held.add(text)
                        counts["heldout"] += 1
                    else:
                        stage.write(text + "\n")
        print(f"Prepared {kind}: {counts['input']:,} source rows", flush=True)
    # Second pass ensures no earlier training source contains a later holdout.
    del seen
    exclusive = Guard(held)
    for kind, counts in stats.items():
        path = out / "train" / f"{kind}.tmp"
        with path.with_suffix(".txt").open("w", encoding="utf-8", newline="\n") as dest:
            for line in lines(path):
                text = line.rstrip("\n")
                if exclusive.contains(text):
                    counts["overlap"] += 1
                    continue
                counts["lines"] += 1
                counts["han"] += len(text)
                counts["long"] += len(text) >= 16
                dest.write(line)
        path.unlink()
        print(f"{kind:<12} {counts['lines']:>9,} segments {counts['han']:>11,} Han", flush=True)
    return stats, Guard(held | labels)


def syllable(text):
    text = unicodedata.normalize("NFD", text).replace("u\u0308", "v")
    return "".join(c for c in text if not unicodedata.combining(c))


def han_dictionary(raw, out):
    # Keep the regular Mandarin reading and measured polyphone counts separate.
    def span(code):
        bounds = [int(x, 16) for x in code.split("..")]
        for point in range(bounds[0], bounds[-1] + 1):
            if 0x4e00 <= point <= 0x9fff:
                yield chr(point)

    readings = {}
    for line in lines(raw["han-mandarin.txt"]):
        code, sounds = line.strip().split("\t")
        for char in span(code):
            readings[char] = {syllable(sounds.split()[0]): 0}
    for line in lines(raw["han-pinlu.txt"]):
        code, pairs = line.strip().split("\t")
        for char in span(code):
            if char not in readings:
                continue
            for pair in pairs.split():
                sound, count = pair.removesuffix(")").split("(")
                py = syllable(sound)
                readings[char][py] = readings[char].get(py, 0) + int(count)
    with (out / "han.tsv").open("w", encoding="utf-8", newline="\n") as dst:
        for char, sounds in sorted(readings.items()):
            for sound, count in sounds.items():
                if re.fullmatch("[a-z]+", sound):
                    dst.write(f"{char}\t{sound}\t{count}\n")
    return readings


def dictionaries(raw, out, normalize, guard):
    chars = set(han_dictionary(raw, out))
    counts = Counter()
    files = ["jieba-dict.txt"] + sorted(k for k in raw if k.startswith("thu-") and k != "thu-license.txt")
    with (out / "words.tsv").open("w", encoding="utf-8", newline="\n") as dest:
        for name in files:
            domain = name.split(".")[0]
            frequencies = {}
            for row in lines(raw[name]):
                parts = row.strip().split()
                if not parts or len(parts) < 2 or not parts[1].isdecimal():
                    continue
                word = normalize(parts[0])
                if 2 <= len(word) <= 12 and chars.issuperset(word) and not guard.contains(word):
                    frequencies[word] = max(frequencies.get(word, 0), int(parts[1]))
            for word, weight in sorted(frequencies.items()):
                if weight:
                    dest.write(f"{word}\t{weight}\t{domain}\n")
                    counts[domain] += 1
    return counts, len(chars)


def prepare(cache, online=False, extra=(), without_tatoeba=False):
    raw = sources(cache, online, without_tatoeba=without_tatoeba)
    normalize = Simplify(raw)
    labels = targets(ROOT / "tests", extra)
    with tempfile.TemporaryDirectory(dir=cache) as temp:
        stage = Path(temp)
        groups = ("train", "heldout", "dictionaries")
        for group in groups:
            (stage / group).mkdir()
        splits, guard = split_sources(raw, stage, normalize, labels)
        words, chars = dictionaries(raw, stage / "dictionaries", normalize, guard)
        stats = {"sources": splits, "words": words, "characters": chars, "excluded_labels": len(labels)}
        if without_tatoeba:
            stats["without_tatoeba"] = True
        stats["labels_sha256"] = hashlib.sha256("\n".join(sorted(labels)).encode("utf-8")).hexdigest()
        stats["outputs"] = {p.relative_to(stage).as_posix(): hash_file(p) for p in sorted(stage.glob("*/*"))}
        for group in groups:
            (cache / group).mkdir(exist_ok=True)
            for path in sorted((stage / group).iterdir()):
                path.replace(cache / group / path.name)
        write_text(stage / "metrics.json", json.dumps(stats, sort_keys=True, indent=2) + "\n")
        (stage / "metrics.json").replace(cache / "metrics.json")
    print(f"Dictionary: {len(words)} sources, {sum(words.values()):,} records, {chars:,} characters")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=CACHE)
    parser.add_argument("--fetch", action="store_true", help="Download missing, pinned public sources")
    parser.add_argument("--without-tatoeba", action="store_true", help="Exclude the weekly Tatoeba export")
    parser.add_argument("--exclude", type=Path, action="append", default=[],
                        help="Additional TSV labels to exclude, read from the last field")
    args = parser.parse_args()
    prepare(args.cache.resolve(), args.fetch, args.exclude, args.without_tatoeba)
