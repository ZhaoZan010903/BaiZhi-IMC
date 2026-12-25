"""Build an isolated Chinese text extension from a single pinned Parquet file.

Input rows are general-purpose, synthetic Chinese instructions and answers.
Only short Han segments are used. Do not attach this data to accounts, the
user dictionary, conversational memory, or the public evaluation labels.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import tempfile
import unicodedata

import chat
import extension as ext
import prepare as core

# Keep existing dialogues and previous evaluation rounds frozen.
PREVIOUS = ("chat", "commerce")
SNAPSHOT = "instruct-reports.tsv"
SHARDS = 12
MAX_ROWS = 2_200_000
LIMIT = 34_000_000
RESERVE = 2000
HELDOUT = 1800
HAN = re.compile(r"[\u4e00-\u9fff]{5,60}")
BLOCK = re.compile(
    r"[\x00#@<>$={}\[\]|\\\x60]|https?:|www\.|[a-zA-Z0-9]{4,}|"
    "身份证|办公地点|家庭住址|电话号码|出生于|银行账户|支付密码|简历|地址|教程链接|"
    "博彩|赌场|彩票|借贷|网贷|套现|自杀|自残|违法|色情|毒品|吸毒|制毒|枪支|"
    "炸药|爆炸物|人身攻击|暴力|仇恨|虐待|种族歧视|政治宣传|开的药|诊断|处方|患者|手术|"
    "恶意代码|木马|黑客|入侵|漏洞利用|网络攻击|破解密码|洗钱|诈骗|诈骗犯|人肉搜索"
)
STOCK = re.compile(
    r"作为(?:一个|一名)?(?:人工智能|助手|大语言模型)|.{0,7}语言模型|"
    "作为助手|我无法|我不能|我不能提供|首先我们要|以下(?:是|几|为|这些)|"
    "我将为您|为你列举|供您参考|希望以上|如果您还有|如有任何|帮到你|"
    "请(?:根据|扮演|假设|生成|将下|改写|续写|列出|举例|总结|分析|翻译|模仿|解释|用中文|写一|设计一|提供一|给出|评价|描述)|"
    "假设你是|你是一名|你是一个|思维链|提示词|字左右|总之|综上所述|这段文字|"
    "我为你|这个问题可以|这是一种|在这个例子中|下面是|以上是|答案是|解题思路|"
    "正确选项|正确答案|步骤如下|要求如下|题目中|选项中|原文中|翻译成|"
    "参考答案|请确保|请注意|请严格|请遵守|不得包含|根据题意|根据所给|根据上述|确保你"
)
USEFUL = re.compile(
    "开会|同事|交接|会议|讨论|上线|明天|下午|晚上|几点|今天|昨天|进度|方案|"
    "预算|人手|跟进|同步|统计|汇报|资料|审核|审批|合同|落地|测试|工作|流程|"
    "文档|用户|希望|项目|节点|安排|沟通|麻烦|稍后|客户|团队|反馈|出差|支出|"
    "对接|负责|任务|计划|质量|发给|进展|部门|协调|版本|表格|设计|产品|需求|"
    "谢谢|不好意思|可以吗|一下|有没有|怎么办|怎么样|家里|朋友|帮我|好像|感觉|"
    "时候|一起|咱们|最近|大家|周末|同学|吃饭|吃点|吃什么|晚上|家人|孩子|学校|"
    "地铁|交通|天气|打算|已经|要不|之前|后来|下班|回家|路上|休息|生活|喜欢|"
    "买的|吃的|发了|到了|就是|可以去|咖啡|餐厅|去过|快乐|旅游|运动|参加|电影"
)


def stamp(text):
    # A collision can drop one extra row. It cannot admit a duplicate.
    return int.from_bytes(hashlib.blake2b(text.encode("utf-8"),digest_size=8).digest(),"little")


def frozen(cache):
    paths, normalize, guard, report = chat.frozen(cache)
    exclude = guard.exact.copy()
    for key in PREVIOUS:
        root = cache/key
        chat.snapshot(root,key)
        paths["train/"+key+".txt"] = root/"train.txt"
        paths["dialogs/"+key+"-train.tsv"] = root/"dialogs.tsv"
        for turns in ext.dialog_rows(root/"heldout.tsv"):
            exclude.update(turns)
    report["exclude_count"] = len(exclude)
    report["exclude_hash"] = ext.sha_lines(exclude)
    return paths, normalize, core.Guard(exclude), report


def old_keys(paths):
    for name, path in paths.items():
        if name.startswith("train/"):
            for line in core.lines(path):
                text=line.strip()
                if text:
                    yield stamp(text)
        elif name.endswith("train.tsv"):
            for turns in ext.dialog_rows(path):
                for turn in turns:
                    yield stamp(turn)
    for row in ext.dialog_rows(ext.SCENES):
        for text in row:
            yield stamp(text)


def segments(text, norm, guard, stats):
    # Do not split an embedded link or a phone number into partial words.
    if not text or len(text)>7500:
        return []
    text=unicodedata.normalize("NFKC", text)
    if core.CONTACT.search(text) or chat.PERSONAL.search(text) or BLOCK.search(text):
        stats["discard_whole_message"]+=1
        return []
    result=[]
    for part in core.HAN.findall(text):
        if not 5<=len(part)<=60 or len(set(part))<4 or core.REPEAT.search(part):
            continue
        part=norm(part)
        if (STOCK.search(part) or chat.UNHELPFUL.search(part) or ext.UNSUITABLE.search(part)
                or chat.PERSONAL.search(part) or BLOCK.search(part) or not HAN.fullmatch(part)):
            continue
        if guard.contains(part):
            stats["reserved_or_test"]+=1
            continue
        result.append(part)
    return result


def choose(text,limit):
    # Prefer something one would actually type, still retain general prose.
    if len(text)<=limit:
        return text
    ranked=sorted(text,key=lambda s:(not USEFUL.search(s),len(s)>40,stamp(s)))
    return ranked[:limit]


def messages(row):
    yield True, row["input"]
    yield False, row["target"]


def corpus(path):
    import pyarrow.parquet as pq
    data=pq.ParquetFile(path)
    if data.schema_arrow.names!=["input","target"] or data.metadata.num_rows!=1_000_000:
        raise ValueError("Unrecognized fixed data schema")
    print("Parquet records",data.metadata.num_rows,data.schema_arrow.names,flush=True)
    for block in data.iter_batches(batch_size=1024,use_threads=False):
        yield from block.to_pylist()


def extract(stage,path,paths,norm,guard,report):
    from contextlib import ExitStack
    seen=set(old_keys(paths))
    stats=Counter()
    # Stable local prefix quota limits boilerplate from repeated templates.
    count=Counter()
    totals=[0,0]
    with ExitStack() as stack:
        chunks=[stack.enter_context((stage/f"rows-{k}").open("w",encoding="utf-8",newline="\n"))
                for k in range(SHARDS)]
        for i,row in enumerate(corpus(path)):
            stats["source_rows"]+=1
            if not i%100_000:
                print("Scanned",i,"retained",*totals,flush=True)
            reserve=i%71==0
            choices=[]
            for question,text in messages(row):
                if not isinstance(text,str):
                    continue
                choices.extend(choose(segments(text,norm,guard,stats),3 if question else 4))
            if not choices:
                continue
            for value in choose(choices,1 if reserve else 5):
                h=stamp(value)
                if h in seen:
                    stats["exact_duplicate"]+=1
                    continue
                if reserve and not 10<=len(value)<=26:
                    continue
                tag=stamp(value[:5]) % 262144
                if not reserve and count[tag]>=70:
                    stats["prefix_quota"]+=1
                    continue
                if not reserve:
                    count[tag]+=1
                seen.add(h)
                totals[0]+=1
                totals[1]+=len(value)
                chunks[h%SHARDS].write(("H" if reserve else "T")+value+"\n")
            if totals[0]>=MAX_ROWS or totals[1]>=LIMIT:
                break
    report["extraction"]=dict(stats)


def freeze(stage,paths,report):
    # Keep RSS bounded. A sixth-character index for all old segments fits
    # easily per shard and has exactly the same rules as extension.py.
    reserve=[]
    excluded={"pool":Counter()}
    for k in range(SHARDS):
        choices={}
        tests=set()
        for row in core.lines(stage/f"rows-{k}"):
            t=row[1:].strip()
            choices[t]="pool"
            if row[0]=="H":
                tests.add(t)
        ext.subtract_original(choices,paths,excluded)
        print("Clean shard",k,len(choices),flush=True)
        with (stage/f"clean-{k}").open("w",encoding="utf-8",newline="\n") as stream:
            for t in choices:
                if t in tests:
                    reserve.append(t)
                else:
                    stream.write(t+"\n")
    report["subtract_total"]=dict(excluded["pool"])
    selected=sorted(reserve,key=stamp)[:RESERVE]
    if len(selected)!=RESERVE:
        raise ValueError("Insufficient document-disjoint test candidates")
    core.write_text(stage/"heldout.txt","".join(t+"\n" for t in selected))
    guard=core.Guard(selected)
    stats=Counter()
    with (stage/"train.txt").open("w",encoding="utf-8",newline="\n") as stream:
        for k in range(SHARDS):
            for row in core.lines(stage/f"clean-{k}"):
                text=row.strip()
                if guard.contains(text):
                    stats["excluded_reserve"]+=1
                    continue
                stats["train"]+=1
                stats["characters"]+=len(text)
                stats["colloquial_or_work"]+=int(bool(USEFUL.search(text)))
                stats["long"]+=int(len(text)>=16)
                stream.write(text+"\n")
    report.update(stats)
    report["heldout"]=len(selected)
    return refine(stage,stage,report)


def refine(source,stage,report):
    # Reserve the first 2,000 eligible examples before quality filtering.
    # Keep the entire pool excluded from training, including the unused
    # tail. Never backfill the holdout with text from another partition.
    from instruct_quality import reject
    chosen=[s.strip() for s in core.lines(source/"heldout.txt") if not reject(s.strip())][:HELDOUT]
    if len(chosen)!=HELDOUT:
        raise ValueError("Too few clean examples in the fixed holdout pool")
    rejected,kept=Counter(),Counter()
    with (stage/"selected.txt").open("w",encoding="utf-8",newline="\n") as output:
        for line in core.lines(source/"train.txt"):
            text=line.strip()
            reason=reject(text)
            if reason:
                rejected[reason]+=1
                continue
            kept["train"]+=1
            kept["characters"]+=len(text)
            kept["colloquial_or_work"]+=int(bool(USEFUL.search(text)))
            kept["long"]+=int(len(text)>=16)
            output.write(text+"\n")
    if sum(rejected.values())+kept["train"]!=report["train"] or report["heldout"]!=RESERVE:
        raise ValueError("Unexpected pre-filter counts")
    (stage/"selected.txt").replace(stage/"train.txt")
    core.write_text(stage/"heldout.txt","".join(t+"\n" for t in chosen))
    report.update(kept)
    report["heldout"]=len(chosen)
    report["reserved_pool"]=RESERVE
    report["quality_rejected"]=dict(rejected)
    report["outputs"]={p:core.hash_file(stage/p) for p in ("train.txt","heldout.txt")}
    core.write_text(stage/"report.json",json.dumps(report,indent=2,sort_keys=True)+"\n")
    return {**report["outputs"],"report.json":core.hash_file(stage/"report.json")}


def snapshot(folder,reference=None):
    expected=dict(s.strip().split("\t") for s in core.lines(core.DATA/SNAPSHOT)
                  if s.strip() and not s.startswith("#"))
    if set(expected)!={"report.json","heldout.txt","train.txt"}:
        raise ValueError("Incorrect instruction manifest")
    if reference is not None and expected!=reference:
        raise ValueError("Unexpected rebuilt snapshot")
    for p,digest in expected.items():
        if core.hash_file(folder/p)!=digest:
            raise ValueError("Unexpected cached file "+p)


def audit(folder,paths,guard):
    from instruct_quality import reject
    snapshot(folder)
    selected=set(s.strip() for s in core.lines(folder/"heldout.txt"))
    if len(selected)!=HELDOUT or any(guard.contains(s) or not HAN.fullmatch(s) or reject(s) for s in selected):
        raise ValueError("Invalid holdout")
    report=json.loads((folder/"report.json").read_text(encoding="utf-8"))
    blocked=core.Guard(guard.exact | selected)
    seen=set(old_keys(paths))
    if any(stamp(x) in seen for x in selected):
        raise ValueError("Holdout in training")
    chars=n=0
    for row in core.lines(folder/"train.txt"):
        t=row.strip()
        h=stamp(t)
        if (not HAN.fullmatch(t) or h in seen or blocked.contains(t) or reject(t) or core.REPEAT.search(t)
                or BLOCK.search(t) or STOCK.search(t) or chat.PERSONAL.search(t)
                or chat.UNHELPFUL.search(t) or ext.UNSUITABLE.search(t)):
            raise ValueError(f"Rejected training row {n+1}")
        seen.add(h)
        n+=1
        chars+=len(t)
    if (n,chars)!=(report["train"],report["characters"]):
        raise ValueError("Snapshot counts")
    print("Audited",n,"segments",chars,"characters",len(selected),"held out",flush=True)


def build(args):
    folder=args.cache/"instruct"
    folder.mkdir(parents=True,exist_ok=True)
    paths,norm,guard,report=frozen(args.cache)
    if args.audit:
        audit(folder,paths,guard)
        return
    raw=core.sources(folder,args.fetch,"instruct.tsv")
    card=raw["README.md"].read_text(encoding="utf-8")
    if "license: apache-2.0" not in card or "deepseek-v3-0324" not in card:
        raise ValueError("Unrecognized pinned data card")
    report["raw"]={k:core.manifest("instruct.tsv")[k][1] for k in raw}
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        stage=Path(temp)
        extract(stage,raw["data.parquet"],paths,norm,guard,report)
        hashes=freeze(stage,paths,report)
        if args.verify:
            snapshot(folder,hashes)
        else:
            for p in hashes:
                (stage/p).replace(folder/p)
            core.write_text(folder/"hashes.tsv","# file\tsha256\n"+
                            "".join(f"{p}\t{v}\n" for p,v in hashes.items()))
    print(report["train"],"segments",report["characters"],"characters",report["heldout"],"held out")


if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("--cache",type=Path,default=Path("build/agent-corpus"))
    cli.add_argument("--fetch",action="store_true")
    mode=cli.add_mutually_exclusive_group()
    mode.add_argument("--verify",action="store_true")
    mode.add_argument("--audit",action="store_true")
    build(cli.parse_args())
