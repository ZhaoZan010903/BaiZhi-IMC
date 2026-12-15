"""Build the shared, indexed Emoji table offline from the project's snapshots."""
from collections import Counter
from pathlib import Path
import argparse
import json
import re

here = Path(__file__).resolve().parent
engine = here.parents[1] / "engine"
zh = json.loads((here / "annotations-zh.json").read_text("utf8"))["annotations"]["annotations"]
pinyin = {}
for line in (here.parent / "lexicon.tsv").open(encoding="utf8"):
    syllables, word, weight = line.strip().split("\t")
    if len(word) <= 4 and (word not in pinyin or int(weight) > pinyin[word][0]):
        pinyin[word] = (int(weight), syllables.replace(" ", ""))


def convert(s):
    result = ""
    while s:
        for n in range(min(4, len(s)), 0, -1):
            if s[:n] in pinyin:
                result += pinyin[s[:n]][1]
                s = s[n:]
                break
        else:
            if s[0].isascii() and s[0].isalpha():
                result += s[0].lower()
            s = s[1:]
    return result


def extras(path):
    rows = {}
    for line in (here / path).read_text("utf8").splitlines():
        if not line or line.startswith("# "):
            continue
        key, title, *other = line.split("\t")
        if key in rows or not key or not title or len(other) > 1:
            raise ValueError(line)
        rows[key] = (title, other[0].split() if other else [])
    return rows


def compound(sym, name):
    # CLDR stores many composed names as patterns instead of individual rows.
    # Supply short Chinese labels for the forms in the bundled snapshot.
    if name.startswith("keycap: "):
        return "按键" + name[8:]
    if name.startswith("flag: "):
        return {"England": "英格兰", "Scotland": "苏格兰", "Wales": "威尔士"}[name[6:]]
    if name.endswith(" facing right"):
        base = sym.removesuffix("\u200d➡️")
        obj = zh.get(base) or zh.get(base.replace("\ufe0f", ""))
        return "向右" + obj["tts"][0]
    who = {"man": "男", "woman": "女", "person": "人", "boy": "男孩", "girl": "女孩"}
    head, parts = name.split(": ")
    if head in ("family", "kiss", "couple with heart"):
        title = {"family": "家庭", "kiss": "亲吻", "couple with heart": "情侣"}[head]
        return title + "·" + "、".join(who[p] for p in parts.split(", "))
    hair = {"red hair": "红发", "curly hair": "卷发", "white hair": "白发", "bald": "光头"}
    return hair[parts] + {"man": "男子", "woman": "女子", "person": "的人"}[head]


def catalogue():
    regions = extras("regions.tsv")
    phrases = extras("phrases.tsv")
    entries, groups = [], []
    for line in (here / "emoji-test.txt").read_text("utf8").splitlines():
        if line.startswith("# group: "):
            group = line[9:]
            if group != "Component":
                groups.append(group)
        if not re.search(r"; fully-qualified\s+# ", line):
            continue
        sym, _, name = line.split("# ", 1)[1].split(" ", 2)
        if any(0x1F3FB <= ord(c) <= 0x1F3FF for c in sym):
            continue
        obj = zh.get(sym) or zh.get(sym.replace("\ufe0f", ""), {})
        terms = [re.sub("[^a-z]", "", name.lower())] + re.findall("[a-z]{3,}", name.lower())
        terms.extend(convert(item) for item in obj.get("tts", []) + obj.get("default", []))
        if sym in phrases:
            title, aliases = phrases.pop(sym)
        elif len(sym) == 2 and all(0x1F1E6 <= ord(c) <= 0x1F1FF for c in sym):
            code = "".join(chr(ord(c) - 0x1F1E6 + 65) for c in sym)
            title, aliases = regions.pop(code)
            aliases.append(code.lower())
        else:
            title = obj["tts"][0] if obj.get("tts") else compound(sym, name)
            aliases = []
        terms.extend(convert(item) for item in [title] + aliases)
        words = " ".join(dict.fromkeys(x for x in terms if len(x) > 1))
        if not re.fullmatch(r"[a-z]+(?: [a-z]+)*", words) or not title or '"' in title or "\\" in title:
            raise ValueError((sym, title, words))
        entries.append((sym, groups.index(group) + 1, words, title))
    if phrases or regions or len(entries) != len({row[0] for row in entries}):
        raise ValueError(("unmatched or duplicate entries", phrases, regions))
    return entries


def indexes(entries):
    # One-letter buckets followed by two-letter buckets. Never reorder hits
    # within a bucket. Old recent-Emoji IDs depend on the original icon order.
    buckets = [[] for _ in range(26 + 26 * 26)]
    for i, (_, _, words, _) in enumerate(entries):
        for key in sorted({w[:n] for w in words.split() for n in (1, 2)}):
            slot = ord(key[0]) - 97
            if len(key) == 2:
                slot = 26 + slot * 26 + ord(key[1]) - 97
            buckets[slot].append(i)
    starts = [0]
    for bucket in buckets:
        starts.append(starts[-1] + len(bucket))
    order = sorted(range(len(entries)), key=lambda i: entries[i][0].encode("utf-16-be"))

    def array(label, values):
        if max(values) >= 65536:
            raise ValueError("Emoji index exceeds 16-bit storage")
        rows = ["inline constexpr uint16_t " + label + "[]{"]
        rows.extend("    " + ",".join(map(str, values[i:i+24])) + "," for i in range(0, len(values), 24))
        return "\n".join(rows) + "\n};\n"

    return (array("glyphOrder", order) + array("tokenOffsets", starts) +
            array("tokenIcons", [item for row in buckets for item in row]))


def write(name, source, check):
    path = engine / name
    data = ("// Unicode Emoji 15.1 / CLDR 45. See data/emoji/LICENSE.txt and build.py.\n" + source).encode("utf8")
    if check:
        if path.read_bytes() != data:
            raise SystemExit("Stale generated file: " + name)
    else:
        path.write_bytes(data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="verify the committed tables without editing them")
    args = parser.parse_args()
    rows = catalogue()
    write("emoji.inc", "".join(f'{{L"{s}",{g},"{words}",L"{title}"}},\n' for s, g, words, title in rows), args.check)
    write("emoji_index.inc", indexes(rows), args.check)
    print(len(rows), Counter(row[1] for row in rows))
