#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Produce isolated native Mandarin dialogue turns from audited public sources."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import tempfile
import unicodedata

import extension as ext
import prepare as core

LICENSES = {"hundred": "apache-2.0", "chorus": "cc-by-4.0"}
# Only complete text turns are accepted. Remove sentence punctuation, but do
# not join text separated by a URL, digit, foreign token or editorial marker.
OTHER = re.compile(r"[^一-鿿 ,。!?:;、…—‘’“”「」『』《》〈〉~·\-]")
ROLE = re.compile(r"^user([12]):\s*(.+)$")
PERSONAL = re.compile(
    "我叫|我姓|我名叫|名字是|真名|全名|姓名|网名|化名|笔名|身份证|籍贯|户籍|出生|"
    "生于|家住|住在|住址|地址|门牌|小区|单元楼|几号楼|室号|楼号|邮编|邮政编码|"
    "手机号|电话号|电话号码|电子邮件|邮箱|账号|帐号|账户|银行卡|学号|工号|微信|"
    "二维码|加我|私信|联系方式|联系我|密码|验证码|收件人|快递单|订单号|车牌|"
    "毕业于|就读|就职|工作单位|身份证件|实名|荣获|人物专访|"
    "名叫|生日|老家|居住|大街|门牌|楼栋|街道办|研究院|集团|附属医院|有限公司|"
    r"(?:省.{0,6}市|市.{0,5}区|[县乡镇].{0,5}村|[路街].{0,4}号|楼.{0,5}室)|"
    r"(?:大学|学院|中学|小学)(?:毕业|就读|附属|附中|附小|校区|[东西南北]校|的?研究生院)|"
    r"(?:北京|上海|广州|南京|天津|重庆|浙江|武汉|清华|复旦|中山|交通|人民|师范|理工|科技|工业|医科)大学|"
    r"[〇零一二两三四五六七八九十百千幺]{2,}(?:年|月|岁|号楼|栋|室)|"
    r"(?:我家在|我来自|我的家乡是|我是.{2,7}人(?:$|[，。]))|"
    r"(?:学校是|单位是|公司是|[省市县区镇村街路]的?[^，。！？]{0,5}(?:中学|小学|大学|学院|医院|公司|厂区))|"
    r"(?:\d{2,}|[〇零一二两三四五六七八九幺]{5,})"
)
UNHELPFUL = re.compile(
    r"作为(?:一个|一名)?(?:人工智能|语言模型)|我是(?:人工智能|语言模型)|"
    r"已经?(?:帮你|为您|替你)(?:发送|设置|预约|订好|下单)|"
    r"(?:哈哈|呵呵|嘿嘿|哇哦){2,}|色情|裸聊|赌博|毒品|自杀|自残|开盒|人肉搜索"
)


def frozen(cache):
    paths, normalize = ext.base_snapshot(cache)
    report = {}
    old = ext.guard_for(paths, report)
    # Include all 500 independently reserved extension sentences and subtract
    # its training sentences too. A partially downloaded cache is not usable.
    extension = cache / "extension"
    for row in core.lines(core.DATA / "extension-reports.tsv"):
        if row.strip() and not row.startswith("#"):
            name, digest = row.strip().split("\t")
            if core.hash_file(extension / name) != digest:
                raise ValueError(f"Altered extension snapshot: {name}")
    old_report = json.loads((extension / "report.json").read_text(encoding="utf-8"))
    for key in ("excluded_targets", "excluded_heldout", "targets_sha256", "heldout_sha256"):
        if report[key] != old_report[key]:
            raise ValueError(f"Baseline exclusions changed: {key}")
    extra = {s.strip() for s in core.lines(extension / "heldout.txt") if s.strip()}
    report["excluded_extension"] = len(extra)
    report["extension_sha256"] = ext.sha_lines(extra)
    paths["train/extension.txt"] = extension / "train.txt"
    report["scenes_sha256"] = ext.sha_lines("\t".join(x) for x in ext.dialog_rows(ext.SCENES))
    if report["scenes_sha256"] != old_report["scenes_sha256"]:
        raise ValueError("The local scenes changed")
    return paths, normalize, core.Guard(old.exact | extra), report


def aliases(path, normalize):
    # No biographies or original interviews. The synthetic participants use
    # aliases. Treat all of those aliases, including the given names, as a
    # rejection list only. Do not persist the list or any participant IDs.
    names = set()
    for line in core.lines(path):
        data = json.loads(line)
        for key in ("user1", "user2"):
            name = normalize(data[key])
            if not core.HAN.fullmatch(name) or not 2 <= len(name) <= 4:
                raise ValueError("Unexpected participant format")
            names.add(name)
            if len(name) >= 3:
                names.add(name[-2:])
    return re.compile("|".join(sorted(names, key=lambda s: (-len(s), s))))


def dialogs(name, path, counts):
    for line in core.lines(path):
        r = json.loads(line)
        counts["input_dialogs"] += 1
        if name == "hundred":
            turns = []
            last = None
            for value in r["dialog"]:
                match = ROLE.fullmatch(unicodedata.normalize("NFKC", value).strip())
                if not match:
                    raise ValueError("Unexpected dialogue turn")
                speaker, text = match.groups()
                if speaker == last:
                    turns.append(None)
                # Omit only a leading direct address and its greeting.
                # Any remaining occurrence anywhere in the text rejects it.
                for who in (r["user1"], r["user2"]):
                    head = re.match(r"^(?:(?:嗨|嘿|你好|哈喽)[! ,。]*)?" + re.escape(who) + r"[!:,。 ]+", text)
                    if head:
                        text = text[head.end():]
                        counts["dropped_addresses"] += 1
                        break
                turns.append(text)
                last = speaker
        else:
            # The original file has no language column. Its English scripts
            # contain no Han text. Select positive Mandarin scripts only.
            group = r["turns"]
            joined = "".join(t["text"] for t in group)
            if sum(map(len, core.HAN.findall(joined))) <= len(joined) * .55:
                counts["excluded_language"] += 1
                continue
            turns = []
            last = None
            for t in group:
                if t["speaker"] == last:
                    turns.append(None)
                # A timeline interruption, partial word or acknowledgement
                # cannot be treated as the next complete conversational turn.
                turns.append(t["text"] if t["kind"] == "speech" else None)
                last = t["speaker"]
        counts["language_dialogs"] += 1
        yield counts["language_dialogs"] - 1, turns


def clean(raw, normalize, guard, names, counts):
    if not raw:
        counts["breaks"] += 1
        return None
    counts["turns"] += 1
    text = unicodedata.normalize("NFKC", raw).strip()
    if core.CONTACT.search(text) or ext.BLOCK.search(text) or ext.UNSUITABLE.search(text):
        counts["sensitive"] += 1
        return None
    if OTHER.search(text):
        counts["non_text"] += 1
        return None
    text = normalize("".join(core.HAN.findall(text)))
    if (not ext.SHAPE.fullmatch(text) or core.REPEAT.search(text) or len(set(text)) < 3
            or UNHELPFUL.search(text)):
        counts["low_quality"] += 1
    elif PERSONAL.search(text) or ext.UNSUITABLE.search(text) or names.search(text):
        counts["identity"] += 1
    elif guard.contains(text):
        counts["excluded"] += 1
    else:
        return text
    return None


def extract(stage, raw, normalize, guard, stats, names, licenses=LICENSES, loader=dialogs):
    found = {}
    with (stage / "groups.tsv").open("w", encoding="utf-8", newline="\n") as groups:
        for name, license_id in licenses.items():
            card = raw[name + "-readme.md"].read_text(encoding="utf-8")
            if "license: " + license_id not in card.split("---", 2)[1].splitlines():
                raise ValueError(f"License not verified for {name}")
            counts = stats[name] = Counter()
            for index, turns in loader(name, raw[name + ".jsonl"], counts):
                group = f"{name}\t{index}\t"
                chain = []
                for raw_turn in turns:
                    turn = clean(raw_turn, normalize, guard, names, counts)
                    if turn in found:
                        counts["duplicate"] += 1
                        turn = None
                    if turn:
                        found[turn] = (name, index)
                        chain.append(turn)
                    elif chain:
                        if len(chain) > 1:
                            groups.write(group + "\t".join(chain) + "\n")
                        chain = []
                if len(chain) > 1:
                    groups.write(group + "\t".join(chain) + "\n")
            if not counts["language_dialogs"]:
                raise ValueError(f"No Mandarin scripts for {name}")
            print(name, dict(counts), flush=True)
    return found


def fragments(stage, found):
    for line in core.lines(stage / "groups.tsv"):
        name, index, *turns = line.rstrip("\n").split("\t")
        chain = []
        for turn in turns + [None]:
            if turn in found:
                chain.append(turn)
                continue
            if len(chain) >= 2:
                yield (name, int(index)), chain
            chain = []


def reserve(stage, found, guard, stats, quotas):
    # A whole original dialogue stays on one side of the split, even if a
    # rejected turn broke it into several fragments. Keep one evaluation
    # fragment per dialogue and discard any other turn from the same source.
    eligible = {}
    for key, turns in fragments(stage, found):
        if (len(turns) >= 3 and min(map(len, turns)) >= 7 and not guard.contains("".join(turns))
                and len(turns) > len(eligible.get(key, []))):
            eligible[key] = turns
    selected = set()
    heldout = set()
    with (stage / "heldout.tsv").open("w", encoding="utf-8", newline="\n") as stream:
        for name, quota in quotas:
            ranked = sorted((hashlib.sha256("\t".join(turns).encode()).digest(), key)
                            for key, turns in eligible.items() if key[0] == name)
            if len(ranked) < quota:
                raise ValueError(f"Insufficient evaluation dialogues for {name}")
            for _, key in ranked[:quota]:
                selected.add(key)
                turns = eligible[key]
                heldout.update(turns)
                stats[name]["heldout_dialogs"] += 1
                stats[name]["heldout_turns"] += len(turns)
                stream.write(name + "\t" + "\t".join(turns) + "\n")
    extra = core.Guard(heldout)
    for turn, key in list(found.items()):
        if key in selected or extra.contains(turn):
            stats[key[0]]["reserved"] += 1
            del found[turn]
    return core.Guard(guard.exact | heldout)


def output(stage, found, guard, stats):
    with (stage / "train.txt").open("w", encoding="utf-8", newline="\n") as stream:
        for text in sorted(found, key=lambda t: hashlib.sha256(t.encode()).digest()):
            counters = stats[found[text][0]]
            counters["train"] += 1
            counters["characters"] += len(text)
            stream.write(text + "\n")
    with (stage / "dialogs.tsv").open("w", encoding="utf-8", newline="\n") as stream:
        for (name, _), turns in fragments(stage, found):
            if guard.contains("".join(turns)):
                stats[name]["rejected_dialogs"] += 1
                continue
            stats[name]["dialogs"] += 1
            stats[name]["dialog_turns"] += len(turns)
            stream.write(name + "\t" + "\t".join(turns) + "\n")


def snapshot(dest, profile):
    # The source-controlled manifest anchors both an offline recheck and a
    # clean rebuild. The adjacent, generated checksums alone are insufficient.
    expected = {}
    for row in core.lines(core.DATA / (profile + "-reports.tsv")):
        if row.strip() and not row.startswith("#"):
            name, digest = row.strip().split("\t")
            expected[name] = digest
    if set(expected) != {"train.txt", "dialogs.tsv", "heldout.tsv", "report.json"}:
        raise ValueError("Incomplete dialogue snapshot")
    for name, digest in expected.items():
        if core.hash_file(dest / name) != digest:
            raise ValueError(f"Unexpected dialogue snapshot: {name}")
    table = "".join(digest + "  " + name + "\n" for name, digest in expected.items())
    if (dest / "SHA256SUMS.txt").read_bytes() != table.encode("ascii"):
        raise ValueError("Dialogue checksum table mismatch")


def inspect_outputs(dest, old, names, licenses):
    """Independently recheck every exported turn without rewriting any files."""
    report = json.loads((dest / "report.json").read_text(encoding="utf-8"))

    def check(text, guard):
        if (not ext.SHAPE.fullmatch(text) or len(set(text)) < 3 or core.REPEAT.search(text)
                or names.search(text) or UNHELPFUL.search(text) or PERSONAL.search(text)
                or ext.UNSUITABLE.search(text) or guard.contains(text)):
            raise ValueError("Invalid, excluded or sensitive dialogue turn")

    def groups(file, guard, minimum):
        for row in core.lines(dest / file):
            source, *turns = row.rstrip("\n").split("\t")
            if (source not in licenses or len(turns) < minimum
                    or guard.contains("".join(turns))):
                raise ValueError(f"Invalid or excluded dialogue in {file}")
            yield turns

    heldout = set()
    counts = Counter()
    for turns in groups("heldout.tsv", old, 3):
        counts["heldout_dialogs"] += 1
        for turn in turns:
            check(turn, old)
            if turn in heldout:
                raise ValueError("Duplicate held-out dialogue turn")
            heldout.add(turn)
    counts["heldout_turns"] = len(heldout)
    guard = core.Guard(old.exact | heldout)
    train = set()
    for line in core.lines(dest / "train.txt"):
        turn = line.rstrip("\n")
        check(turn, guard)
        if turn in train:
            raise ValueError("Duplicate training turn")
        train.add(turn)
        counts["characters"] += len(turn)
    counts["train"] = len(train)
    for turns in groups("dialogs.tsv", guard, 2):
        counts["dialogs"] += 1
        for turn in turns:
            if turn not in train:
                raise ValueError("Dialogue contains a duplicate or non-training turn")
            train.remove(turn)
            counts["dialog_turns"] += 1
    if any(report[key] != count for key, count in counts.items()):
        raise ValueError("Incorrect dialogue counts")
    print("Audited", dict(counts))


def produce(stage, raw, paths, normalize, guard, report, names, licenses, loader, quotas):
    report["inputs"] = {name: core.hash_file(path) for name, path in raw.items()}
    stats = report["sources"] = {}
    found = extract(stage, raw, normalize, guard, stats, names, licenses, loader)
    labels = {turn: key[0] for turn, key in found.items()}
    ext.subtract_original(labels, paths, stats)
    found = {turn: found[turn] for turn in labels}
    del labels
    guard = reserve(stage, found, guard, stats, quotas)
    print("Unique new turns", len(found), flush=True)
    output(stage, found, guard, stats)
    for key in ("train", "characters", "dialogs", "dialog_turns", "heldout_dialogs", "heldout_turns"):
        report[key] = sum(c[key] for c in stats.values())
    outputs = ["train.txt", "dialogs.tsv", "heldout.tsv"]
    report["outputs"] = {name: core.hash_file(stage / name) for name in outputs}
    core.write_text(stage / "report.json", json.dumps(report, sort_keys=True, indent=2) + "\n")
    outputs.append("report.json")
    core.write_text(stage / "SHA256SUMS.txt", "".join(core.hash_file(stage / file) + "  " + file + "\n"
                                                     for file in outputs))
    return outputs


def generate(dest, profile, raw, paths, normalize, guard, report, names, licenses,
             loader, quotas, verify):
    with tempfile.TemporaryDirectory(dir=dest) as directory:
        stage = Path(directory)
        outputs = produce(stage, raw, paths, normalize, guard, report, names, licenses, loader, quotas)
        snapshot(stage, profile)
        for file in outputs + ["SHA256SUMS.txt"]:
            if verify:
                if core.hash_file(dest / file) != core.hash_file(stage / file):
                    raise ValueError(f"Non-reproducible file: {file}")
            else:
                (stage / file).replace(dest / file)
    print("Verified" if verify else "Built", report["train"], "turns,", report["characters"],
          "Han characters,", report["dialogs"], "dialogue fragments")


def arguments(description):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--cache", type=Path, default=core.CACHE)
    parser.add_argument("--fetch", action="store_true")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--verify", action="store_true", help="Rebuild and compare, without replacing outputs.")
    mode.add_argument("--audit", action="store_true", help="Check the frozen outputs without rebuilding.")
    args = parser.parse_args()
    if args.audit and args.fetch:
        parser.error("--audit is offline only")
    args.cache = args.cache.resolve()
    return args


def main():
    args = arguments(__doc__)
    dest = args.cache / "chat"
    dest.mkdir(exist_ok=True)
    raw = core.sources(dest, args.fetch, "chat.tsv")
    paths, normalize, guard, report = frozen(args.cache)
    names = aliases(raw["hundred.jsonl"], normalize)
    if args.audit:
        snapshot(dest, "chat")
        inspect_outputs(dest, guard, names, LICENSES)
    else:
        generate(dest, "chat", raw, paths, normalize, guard, report, names, LICENSES,
                 dialogs, (("hundred", 475), ("chorus", 25)), args.verify)


if __name__ == "__main__":
    main()
