"""Regenerate the C++ data table from the local Unicode/CLDR snapshots."""
from collections import Counter
from pathlib import Path
import json
import re

here=Path(__file__).resolve().parent
zh=json.loads((here/"annotations-zh.json").read_text("utf8"))["annotations"]["annotations"]
pinyin={}
for line in (here.parent/"lexicon.tsv").open(encoding="utf8"):
    syllables, word, weight=line.strip().split("\t")
    if len(word)>4: continue
    if word not in pinyin or int(weight)>pinyin[word][0]:
        pinyin[word]=(int(weight),syllables.replace(" ",""))

def convert(s):
    result=""
    while s:
        for n in range(min(4,len(s)),0,-1):
            if s[:n] in pinyin:
                result+=pinyin[s[:n]][1]
                s=s[n:]
                break
        else:
            if s[0].isascii() and s[0].isalpha(): result+=s[0].lower()
            s=s[1:]
    return result

entries=[]
groups=[]
for line in (here/"emoji-test.txt").read_text("utf8").splitlines():
    if line.startswith("# group: "):
        group=line[9:]
        if group!="Component": groups.append(group)
    if not re.search(r"; fully-qualified\s+# ",line): continue
    sym,ver,name=line.split("# ",1)[1].split(" ",2)
    if any(0x1F3FB<=ord(c)<=0x1F3FF for c in sym): continue
    obj=zh.get(sym,zh.get(sym.replace("\ufe0f",""),{}))
    terms=[re.sub("[^a-z]","",name.lower())] + re.findall("[a-z]{3,}",name.lower())
    terms.extend(convert(item) for item in obj.get("tts",[])+obj.get("default",[]))
    words=" ".join(dict.fromkeys(x for x in terms if len(x)>1))
    entries.append((sym,groups.index(group)+1,words))
target=here.parent.parent/"engine"/"emoji.inc"
with target.open("w",encoding="utf8",newline="\n") as f:
    print("// Unicode Emoji 15.1 / CLDR 45. See data/emoji/LICENSE.txt and build.py.",file=f)
    for sym,group,terms in entries:
        print(f'{{L"{sym}",{group},"{terms}"}},',file=f)
print(len(entries),groups,Counter(x[1] for x in entries))

