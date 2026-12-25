#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Isolate non-financial product conversations from a synthetic Mandarin benchmark."""
from collections import Counter
import hashlib
import json
import re
import unicodedata

import chat
import extension as ext
import prepare as core

LICENSES = {"sale": "apache-2.0"}
# Consumer products only. Screen complete turns before handling long messages,
# so splitting an excluded response cannot salvage a sensitive or risky clause.
UNSUITABLE = re.compile(
    r"投资|理财|保险|证券|股票|基金|开户|信用|贷款|利率|收益|融资|期货|金融|转账|"
    r"汇款|打款|支付宝|网银|返现|网贷|现金贷|抵押|返利|代付|诈骗|银行卡|网盘|"
    r"药|医疗|医生|医院|治病|感染|处方|麻醉|诊所|减脂|瘦身|排毒|医用|康复|"
    r"烟油|烟弹|香烟|吸烟|抽烟|电子烟|毒品|军火|枪|电击|杀虫|农药|爆炸|炸弹|"
    r"性功能|性玩具|情趣|成人用品|内衣|内裤|裸聊|色情|约炮|淫秽|卖淫|自慰|情色|"
    r"电话|短信|先生|女士|小姐|请您提供|请提供您的|您留下|证件|服务号|经理您好|"
    r"治疗|疾病|病人|临床|疗效|抗癌|诊断|保健品|"
    r"壮阳|处女|性用品|避孕|减肥|止疼|止痛|血糖|血压|糖尿病|"
    r"赌博|赌注|博彩|烟草|子弹|炸药|窃听|偷拍|追踪器|"
    r"私聊|客服号|联系号码|联系方式|座机|联系地址|收货人|加好友|留个电话|"
    r"领券|好评返|刷单|中奖|无条件退款|全网最低|最后一件|绝对安全|零风险|"
    r"系统提示|用户角色|购买意愿|模拟用户|扮演|作为销售|作为客服|"
    r"^[一-鿿]{1,3}(?:经理|总)[,。! ]"
)
CUT = re.compile(r"[。!?;\n\r]+")
GROUP_QUOTA = 150


def frozen(cache):
    # Chat already verifies the old training snapshot, both old held-out
    # sets and the target list. The new source must be disjoint from it too.
    paths, normalize, prior, report = chat.frozen(cache)
    dest = cache / "chat"
    chat.snapshot(dest, "chat")
    previous = json.loads((dest / "report.json").read_text(encoding="utf-8"))
    for key in report:
        if report[key] != previous[key]:
            raise ValueError(f"Dialogue exclusions changed: {key}")
    heldout = {turn for row in ext.dialog_rows(dest / "heldout.tsv") for turn in row}
    if len(heldout) != previous["heldout_turns"]:
        raise ValueError("Unexpected number of reserved dialogue turns")
    report["excluded_chat"] = len(heldout)
    report["chat_sha256"] = core.hash_file(dest / "report.json")
    report["chat_heldout_sha256"] = ext.sha_lines(heldout)
    paths["train/chat.txt"] = dest / "train.txt"
    paths["chat/train.tsv"] = dest / "dialogs.tsv"
    raw = core.sources(dest, False, "chat.tsv")
    alias = chat.aliases(raw["hundred.jsonl"], normalize)
    names = re.compile(alias.pattern + "|" + UNSUITABLE.pattern)
    return paths, normalize, core.Guard(prior.exact | heldout), report, names


def eligible(path):
    for line in core.lines(path):
        row = json.loads(line)
        if (row["language"] == "chinese" and row["category"] == "products"
                and row.get("aligned_scenario_used") is not False):
            yield row


def families(path):
    # Separate dialogues with the same product or initial scenario as a
    # unit, including transitive matches across variants. Keep hashes in RAM.
    parent = {}

    def find(i):
        while i != parent[i]:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    seen = {}
    for i, row in enumerate(eligible(path)):
        parent[i] = i
        for field in ("product", "scenario_original"):
            if not row.get(field):
                continue
            key = field, hashlib.sha256(json.dumps(row[field], sort_keys=True).encode()).digest()
            other = find(seen.setdefault(key, i))
            here = find(i)
            parent[max(here, other)] = min(here, other)
    return [find(i) for i in range(len(parent))]


def split(raw, counts):
    text = unicodedata.normalize("NFKC", raw).strip()
    if (not text or core.CONTACT.search(text) or ext.BLOCK.search(text)
            or ext.UNSUITABLE.search(text) or chat.PERSONAL.search(text)
            or chat.UNHELPFUL.search(text) or UNSUITABLE.search(text)):
        counts["excluded_messages"] += 1
        return [None]
    if not chat.OTHER.search(text) and sum(map(len, core.HAN.findall(text))) <= 96:
        return [text]
    # Preserve only whole sentences at natural boundaries. A message split
    # into N pieces can never produce a pair between its own sentences.
    cuts = CUT.split(text.strip("。!?;\n\r"))
    pieces = []
    for part in cuts:
        if pieces:
            pieces.append(None)
        pieces.append(part.strip() or None)
    counts["split_messages"] += len(cuts) > 1
    return pieces


def dialogs(name, path, counts):
    groups = families(path)
    counts["families"] = len(set(groups))
    counts["input_dialogs"] = sum(1 for _ in core.lines(path))
    patterns = Counter()
    for i, row in enumerate(eligible(path)):
        turns = []
        previous = None
        for message in row["messages"]:
            role = message["role"]
            if role not in {"user", "assistant"}:
                raise ValueError("Unexpected sales conversation role")
            if role == previous:
                turns.append(None)
            previous = role
            counts["messages"] += 1
            for piece in split(message["content"], counts):
                # Cap repeated openings and endings within this specialized domain.
                if piece and not chat.OTHER.search(piece):
                    han = "".join(core.HAN.findall(piece))
                    if 12 <= len(han) <= 96:
                        keys = (han[:12], "+" + han[:8], "-" + han[-8:])
                        if any(patterns[key] >= limit for key, limit in zip(keys, (6, 24, 24))):
                            counts["template"] += 1
                            piece = None
                        else:
                            patterns.update(keys)
                turns.append(piece)
        counts["language_dialogs"] += 1
        yield groups[i], turns


def main():
    args = chat.arguments(__doc__)
    dest = args.cache / "commerce"
    dest.mkdir(exist_ok=True)
    raw = core.sources(dest, args.fetch, "commerce.tsv")
    paths, normalize, guard, report, names = frozen(args.cache)
    if args.audit:
        chat.snapshot(dest, "commerce")
        chat.inspect_outputs(dest, guard, names, LICENSES)
    else:
        chat.generate(dest, "commerce", raw, paths, normalize, guard, report, names, LICENSES,
                      dialogs, (("sale", GROUP_QUOTA),), args.verify)


if __name__ == "__main__":
    main()
