#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fast isolated corpus tests. Add --audit to inspect every locally generated row."""
import argparse
import hashlib
import io
import json
import re
import sys
import tempfile
import unittest
from collections import Counter
from pathlib import Path
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "corpora"))
import dialogs
import extra as additions
import meetings
import prepare as core
import supplement


class CorpusTests(unittest.TestCase):
    def test_pins(self):
        ids = set()
        for name in ("sources.tsv", "supplement.tsv", "dialogs.tsv", "meetings.tsv", "extra.tsv"):
            sources = core.manifest(name)
            self.assertTrue(sources)
            self.assertTrue(ids.isdisjoint(sources))
            ids.update(sources)

    def test_download_rejects_changes(self):
        class Body(io.BytesIO):
            def geturl(self):
                return "https://example.invalid/source"

        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / "archive"
            target.write_bytes(b"prior")
            for invalid in (b"abc", b"abcd", b"a"):
                with patch("urllib.request.urlopen", return_value=Body(invalid)):
                    with self.assertRaises(ValueError):
                        core.fetch(target, 3, "a" * 64, "https://example.invalid/source")
                self.assertEqual(target.read_bytes(), b"prior")

    def test_longest_phrase_wins(self):
        with tempfile.TemporaryDirectory() as folder:
            files = {"opencc-chars.txt": "乾\t干\n淨\t净\n",
                     "opencc-phrases.txt": "乾坤\t乾坤\n乾坤圖\t乾坤图\n",
                     "region": "專案\t項目\n"}
            paths = {}
            for name, content in files.items():
                paths[name] = Path(folder) / name
                core.write_text(paths[name], content)
            self.assertEqual(core.Simplify(paths)("乾坤圖要乾淨"), "乾坤图要干净")
            self.assertEqual(core.Simplify(paths, "region", None)("專案"), "項目")

    def test_boundaries_and_contact_info(self):
        spans = lambda row: list(core.segments(row, lambda x: x))
        self.assertEqual(spans("今天好，ABC明天見！四四四四四"), ["今天好", "明天見"])
        self.assertEqual(spans("访问https://example.invalid"), [])
        self.assertEqual(spans("号码是 123 456 789"), [])
        self.assertEqual(spans("邮件给 someone@example.invalid"), [])
        self.assertFalse(meetings.safe_paragraphs(["聯絡方式不公開"], lambda t: t))

    def test_labels_and_context(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            core.write_text(root / "test.tsv", "# ignored\n1\t计划\tjd\t进度\n1\tx\t资料要完成\n")
            labels = core.targets(root)
            self.assertEqual(labels, {"进度", "计划进度", "资料要完成"})
            guard = core.Guard(labels)
            self.assertTrue(guard.contains("进度"))
            self.assertTrue(guard.contains("资料要完成"))
            self.assertTrue(guard.contains("今天资料要完成了"))
            self.assertFalse(guard.contains("调整进度安排"))

    def test_markup(self):
        sample = "普通[[机构|项目]]的进度<ref>引文</ref>\n==来源==\n链接\n{{publish}}"
        self.assertEqual([t.strip() for t in supplement.clean_wiki(sample)], ["普通项目的进度"])
        self.assertEqual(list(supplement.clean_wiki("草稿正文")), [])
        self.assertEqual(list(supplement.clean_wiki("{{转载}}\n原文\n{{publish}}")), [])
        md = "---\ntitle: 忽略\n---\n围绕[材料](index)进行讨论\n~~~\n代码段\n~~~\n"
        self.assertEqual(list(supplement.markdown(md)), ["围绕材料进行讨论"])

    def test_rounds_and_dates(self):
        self.assertEqual(dialogs.NUMBER.sub(dialogs.spoken, "2020年10月5日，4.5分"), "二零二零年十月五日，四点五分")
        self.assertEqual(dialogs.best_run(["甲", "", "乙", "丙", "丁"], 2), ["乙", "丙", "丁"])
        self.assertEqual(dialogs.best_run(["甲", "", "乙"], 2), [])
        self.assertEqual(meetings.reserved("2020-01-01-甲.an.xml"), meetings.reserved("2020-01-01-乙.an.xml"))
        match = dialogs.Overlap({"讨论后续安排"})
        match.scan("我们正在讨论后续安排呢")
        self.assertEqual(match.rejected, {"讨论后续安排"})

    def test_small_pauses(self):
        self.assertEqual(list(additions.spoken("行啊，明天见！谢谢。")), ["行啊明天见"])
        self.assertEqual(list(additions.spoken("谢谢！")), ["谢谢"])
        self.assertEqual(list(additions.spoken("先等一等。明天再聊")), [])
        self.assertEqual(list(additions.spoken("马上发，https://example.invalid")), [])

    def test_new_training_and_reply_files(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "scenes.tsv"
            core.write_text(path, "# note\noriginal\t今天有空吗\t好啊\noriginal\t明天我\t看看资料\n")
            held, labels = core.Guard({"明天我看看资料"}), core.Guard({"今天有空吗"})
            errors = additional(path, False, held, labels)
            self.assertEqual(len(errors), 2)
            self.assertIn("scenes.tsv:2", errors[0])
            self.assertIn("scenes.tsv:3", errors[1])
            core.write_text(path, "pin yin\t明天我看看资料\n")
            self.assertEqual(len(additional(path, True, held, labels)), 1)


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def additional(path, replies, held, labels, verbose=False):
    # These local files are checked read-only. Never import or store their rows.
    errors = []
    count = turns = 0
    for index, line in enumerate(core.lines(path), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        row = line.rstrip("\r\n").split("\t")
        valid = len(row) == 2 if replies else len(row) >= 3
        require(valid and row[0], f"Expected a category plus turns, or a reading plus reply: {path}:{index}")
        texts = ["".join(core.HAN.findall(t)) for t in row[1:]]
        require(all(texts), f"Empty Chinese turn: {path}:{index}")
        count += 1
        turns += len(texts)
        for name, guard in (("heldout", held), ("evaluation", labels)):
            hits = [str(i) for i, text in enumerate(texts, 1) if guard.contains(text)]
            if hits or guard.contains("".join(texts)):
                where = "turn " + ",".join(hits) if hits else "across turns"
                errors.append(f"{path}:{index} [{name}, {where}] {line.rstrip()}")
    if verbose:
        print(f"{path} — {count} rows, {turns} turns, {len(errors)} conflicts")
    return errors


def audit(cache, pinned, extra, custom, responses, full):
    public = json.loads((cache / "metrics.json").read_text(encoding="utf-8")).get("without_tatoeba", False)
    records = "reports-public.tsv" if public else "reports.tsv"
    pins = dict(row.split("\t") for row in (core.DATA / records).read_text(
        encoding="utf-8").splitlines() if row and not row.startswith("#"))
    labels = core.targets(ROOT / "tests", extra)
    digest = hashlib.sha256("\n".join(sorted(labels)).encode("utf-8")).hexdigest()
    outputs, metrics = {}, {}
    for name, expected in pins.items():
        report = cache / name
        if pinned:
            require(core.hash_file(report) == expected, f"Report differs from pinned version: {name}")
        stats = json.loads(report.read_text(encoding="utf-8"))
        require(stats["labels_sha256"] == digest, f"Evaluation labels changed: {name}")
        for key, fingerprint in stats["outputs"].items():
            require(key not in outputs and re.fullmatch(r"(train|heldout|dialogs|dictionaries)/[a-z-]+\.(txt|tsv)", key),
                    f"Unexpected output name: {key}")
            output = cache / key
            require(core.hash_file(output) == fingerprint, f"Output changed: {key}")
            outputs[key] = output
        metrics.update(stats.get("sources", {}))

    held = set()
    for name, path in outputs.items():
        if name.startswith("heldout/"):
            for line in core.lines(path):
                text = line.rstrip("\n")
                require(8 <= len(text) <= 24 and core.HAN.fullmatch(text), f"Invalid held-out row: {name}")
                require(text not in held, f"Repeated held-out row: {name}")
                held.add(text)
    print(f"Verified {len(outputs)} outputs, {len(labels):,} exclusions, {len(held):,} reserved segments", flush=True)
    dialog_targets = set()
    for name, path in outputs.items():
        if name.startswith("dialogs/") and name.endswith("heldout.tsv"):
            for row in core.lines(path):
                kind, *turns = row.rstrip("\n").split("\t")
                require(kind in ("kdconv", "crosswoz", "meetings") and len(turns) >= 4, f"Invalid passage: {name}")
                for t in turns:
                    require(core.HAN.fullmatch(t) and 6 <= len(t) <= 512, f"Invalid turn: {name}")
                    dialog_targets.add(t)

    if custom or responses:
        errors = []
        blind = core.Guard(held | dialog_targets)
        evaluation = core.Guard(labels)
        for files, replies in ((custom, False), (responses, True)):
            for path in files:
                errors.extend(additional(path, replies, blind, evaluation, verbose=True))
        require(not errors, "\n".join(errors))
    if not full:
        return

    # Check again independently of the builder. Include concatenated dialogues
    # so even a target crossing training-turn boundaries is detected.
    guard = core.Guard(held | labels | dialog_targets)
    seen = set()
    totals = Counter()
    for name, path in outputs.items():
        if name.startswith("train/"):
            counts = Counter()
            for index, line in enumerate(core.lines(path), 1):
                text = line.rstrip("\n")
                minimum = 2 if path.stem == "spoken" else 3
                require(minimum <= len(text) <= 96 and core.HAN.fullmatch(text), f"Invalid text: {name}:{index}")
                require(not guard.contains(text), f"Leaked evaluation or held-out sentence: {name}:{index}")
                fp = hashlib.sha256(text.encode("utf-8")).digest()[:16]
                require(fp not in seen, f"Repeated segment: {name}:{index}")
                seen.add(fp)
                counts["han"] += len(text)
                counts["lines"] += 1
                counts["long"] += len(text) >= 16
            for field in ("lines", "long", "han"):
                require(counts[field] == metrics[path.stem].get(field, 0), f"Count mismatch: {name}:{field}")
            totals.update(counts)
            print("Checked", name, flush=True)
        elif name == "dictionaries/words.tsv":
            for index, line in enumerate(core.lines(path), 1):
                word, count, source = line.rstrip("\n").split("\t")
                require(2 <= len(word) <= 12 and core.HAN.fullmatch(word) and int(count) > 0 and source,
                        f"Invalid word: {index}")
                require(not guard.contains(word), f"Held-out word: {index}")
        elif name == "dictionaries/han.tsv":
            for index, line in enumerate(core.lines(path), 1):
                require(re.fullmatch("[一-鿿]\t[a-z]+\t[0-9]+\n", line), f"Invalid character: {index}")
        elif name.startswith("dialogs/") and name.endswith("train.tsv"):
            for index, row in enumerate(core.lines(path), 1):
                kind, *turns = row.rstrip("\n").split("\t")
                require(kind in ("kdconv", "crosswoz", "meetings") and len(turns) >= 3, f"Invalid training row: {name}")
                require(not guard.contains("".join(turns)), f"Held-out dialogue: {name}:{index}")
                for text in turns:
                    require(core.HAN.fullmatch(text) and 1 <= len(text) <= 512 and text not in guard.exact,
                            f"Invalid training turn: {name}:{index}")
                totals["dialogs"] += 1
                totals["turns"] += len(turns)
                totals["context500"] += sum(map(len, turns[:-1])) >= 500
    print(f"Checked {len(dialog_targets):,} held-out turns. No overlap. {dict(totals)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", action="store_true", help="Audit all generated text and report digests")
    parser.add_argument("--cache", type=Path, default=core.CACHE)
    parser.add_argument("--exclude", type=Path, action="append", default=[])
    parser.add_argument("--check-dialogs", type=Path, action="append", default=[],
                        help="Check a local TSV with a category followed by separate turns")
    parser.add_argument("--check-replies", type=Path, action="append", default=[],
                        help="Check a local TSV containing a reading and a reply")
    parser.add_argument("--unpin", action="store_true", help="Allow different report hashes for a new evaluation set")
    args = parser.parse_args()
    result = unittest.main(argv=[sys.argv[0]], exit=False)
    if not result.result.wasSuccessful():
        sys.exit(1)
    if args.audit or args.check_dialogs or args.check_replies:
        try:
            audit(args.cache.resolve(), not args.unpin, args.exclude, args.check_dialogs, args.check_replies, args.audit)
        except (OSError, ValueError) as problem:
            parser.error(str(problem))
