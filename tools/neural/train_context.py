"""Second pass: independent GRU and context-aware pinyin Transformer.

Inputs contain only pinned, non-private text transcriptions. No networking,
file discovery or account APIs. The two encoders do not see the untyped
characters they are asked to predict. Only the GRU sees previous targets.
"""
import argparse
from collections import defaultdict
import hashlib
import json
import math
from pathlib import Path
import time
import zipfile

import numpy as np
import torch
from torch import nn
import torch.nn.functional as F

from baizhi_train import Reader, load_data, checkpoint, BUCKETS, CHARS, PHONES

WIDTH, HEADS, LAYERS, WINDOW = 96, 4, 4, 48
CUTS = (0, 1, 2, 8, 32, 128, 500)
BANDS, LINKS = len(CUTS)-1, 32768
STRIDE = WIDTH // HEADS


def rotate(x, wave):
    # Adjacent coordinates form a complex pair. Only the relative position
    # changes an attention score. Padded syllables are explicitly masked.
    u, v = x[..., 0::2], x[..., 1::2]
    cos, sin = wave[0], wave[1]
    return torch.stack((u*cos-v*sin, u*sin+v*cos), dim=-1).flatten(-2)


class Layer(nn.Module):
    def __init__(self):
        super().__init__()
        self.ln1 = nn.LayerNorm(WIDTH)
        self.qkv = nn.Linear(WIDTH, 3*WIDTH, bias=False)
        self.projection = nn.Linear(WIDTH, WIDTH, bias=False)
        self.ln2 = nn.LayerNorm(WIDTH)
        self.up = nn.Linear(WIDTH, 2*WIDTH)
        self.down = nn.Linear(2*WIDTH, WIDTH)
        self.dropout = nn.Dropout(.075)

    def forward(self, x, wave, mask):
        batch, size, _ = x.shape
        parts = self.qkv(self.ln1(x)).view(batch, size, 3, HEADS, STRIDE)
        q, k, v = parts.permute(2, 0, 3, 1, 4).unbind(0)
        rotation = wave.to(q.dtype)
        dense = F.scaled_dot_product_attention(rotate(q, rotation), rotate(k, rotation),
                                                v, attn_mask=mask, dropout_p=0.)
        z = dense.transpose(1, 2).reshape(batch, size, WIDTH)
        x = x + self.dropout(self.projection(z))
        return x + self.dropout(self.down(F.silu(self.up(self.ln2(x)))))


class Listener(nn.Module):
    """Bidirectional within typed keys. All six history bands are in the past."""
    def __init__(self):
        super().__init__()
        self.keys = nn.Embedding(PHONES, WIDTH, padding_idx=0)
        self.memory = nn.EmbeddingBag(CHARS+LINKS, WIDTH, mode="sum", padding_idx=0)
        self.roles = nn.Parameter(.25*torch.randn(BANDS, WIDTH))
        self.layers = nn.ModuleList(Layer() for _ in range(LAYERS))
        self.norm = nn.LayerNorm(WIDTH)
        self.out = nn.Linear(WIDTH, CHARS)
        position = torch.arange(WINDOW+BANDS)[:, None].float()
        omega = torch.pow(1000., -torch.arange(0, STRIDE, 2).float()/STRIDE)
        angle = position * omega
        self.register_buffer("wave", torch.stack([angle.cos(), angle.sin()]))

    def forward(self, signals, cuts, scale, keys):
        h = self.memory(signals, cuts).reshape(-1, BANDS, WIDTH)
        h = h*scale.unsqueeze(-1) + self.roles
        x = torch.cat([h, self.keys(keys)], dim=1)
        valid = F.pad(keys != 0, (BANDS, 0), value=True)[:, None, None]
        for layer in self.layers:
            x = layer(x, self.wave[:, :x.size(1)], valid)
        features = self.norm(x[:, BANDS:])
        return self.out(features).flatten(0, 1)


def make_history(data, cfg, device):
    """Index accepted characters rather than counting separators as memory."""
    prefix = np.empty(len(data)+1, dtype=np.int32)
    prefix[0] = 0
    np.cumsum(data>=4, out=prefix[1:], dtype=np.int32)
    signals = np.zeros((prefix[-1]+1, 2), dtype=np.int32)
    cn = np.array(cfg["pairs"], dtype=np.int32)[:, 0]
    # Chunk the conversion to keep peak host RSS low.
    for k in range(0, len(data), 1_000_000):
        part = data[k:k+1_000_000]
        off = np.flatnonzero(part>=4)+k
        now = cn[data[off]]
        old = cn[data[(off-1).clip(0)]]
        pair = CHARS + ((old*251 + now*19 + old*now*7) & (LINKS-1))
        signals[prefix[off]+1, 0] = now
        signals[prefix[off]+1, 1] = np.where((off>0) & (old>=5) & (now>=5), pair, 0)
    return prefix, torch.as_tensor(signals, device=device)


def prepare(data, cfg, prefix, rng, smoke):
    # One draw per original document for the internal monitor. Public
    # independent evaluation and all manual fixtures stay outside Colab.
    groups = (defaultdict(list), defaultdict(list))
    rates = {
        "train/tatoeba.txt": 32, "train/voice.txt": 32, "train/kdconv.txt": 24,
        "train/crosswoz.txt": 15, "train/assistant.txt": 24, "train/spoken.txt": 28,
        "train/technical.txt": 9, "train/news.txt": 12,
        "train/meetings.txt": 4, "dialogs/meetings-train.tsv": 10,
        "dialogs/train.tsv": 25, "chat/dialogs.tsv": 16,
        "commerce/dialogs.tsv": 5, "commerce/train.txt": 4, "instruct/train.txt": 7,
    }
    totals = {}
    for g in cfg["groups"]:
        p, begin = g["p"], g["start"]
        d = data[begin:g["end"]]
        stop = np.flatnonzero(d==0).astype(np.int32)
        if len(stop)!=g["records"]:
            raise ValueError("Incomplete dataset")
        if not len(stop):
            continue
        if p.endswith(".tsv"):
            edges = np.flatnonzero((d==0) | (d==3)).astype(np.int32)
            rows = np.searchsorted(stop, edges)
        else:
            edges, rows = stop, np.arange(len(stop))
        origin = begin + np.r_[np.int32(0), stop[:-1]+1][rows]
        first = np.r_[np.int32(0), edges[:-1]+1]
        lengths = edges-first
        assert lengths.min() >= 1
        pieces = (lengths+WINDOW-1)//WINDOW
        index = np.repeat(np.arange(len(lengths)), pieces)
        offset = WINDOW * (np.arange(len(index)) - np.repeat(np.cumsum(pieces)-pieces, pieces))
        pos = begin + first[index]+offset
        n = np.minimum(WINDOW, lengths[index]-offset)
        age = np.minimum(500, prefix[pos]-prefix[origin[index]])
        raw_age = np.minimum(48, pos-origin[index])
        monitor = (rng.random(len(stop)) < .003)[rows[index]]
        rate = rates.get(p, 16)
        totals[p] = [len(pos), int(n.sum()), rate]
        # Offset rotates the lower-rate sources through the training set.
        items = np.column_stack((pos, n, prefix[pos], age, raw_age,
                                 rng.integers(0, 16, len(pos)), np.full(len(pos), rate))).astype(np.int32)
        sizes = np.searchsorted(BUCKETS, n)
        history = np.where(age==0, 0, np.where(age+48<=128, 128, 500))
        for i, width in enumerate(BUCKETS):
            for h in (0,128,500):
                choices = (sizes==i) & (history==h)
                if not choices.any():
                    continue
                for j in (0,1):
                    samples = items[choices & (monitor if j else ~monitor)]
                    if len(samples):
                        groups[j][width,h].append(samples[:2] if smoke else samples)
    train, dev = [{k:np.concatenate(v) for k,v in group.items()} for group in groups]
    return train, dev, totals


def make_batches(groups, epoch, tokens, rng):
    result = []
    for (width, h), a in groups.items():
        if epoch is not None:
            rate = a[:, 6]
            fraction = (a[:, 5] + epoch * 5) % 16
            take = (rate//16) + (fraction < rate%16)
            selected = np.repeat(np.arange(len(a)), take)
            a = a[rng.permutation(selected)]
        batch = max(1, tokens//(width+6+h//25))
        for j in range(0,len(a),batch):
            result.append(((width,h), a[j:j+batch]))
    rng.shuffle(result)
    return result


def constant_indices(width, history, device):
    depth = history or width
    age = torch.arange(1, depth+1, device=device)[None]
    slots = torch.tensor(CUTS, device=device, dtype=torch.long)
    sizes = torch.arange(width, device=device)[None]
    left = torch.arange(-49, width-1, device=device)[None]
    return sizes, left, age, slots


def memory(signals, stop, history, age, slots):
    depth = age.size(1)
    inside = age <= history
    # stop is the number of earlier Han characters, signals[0] is padding.
    selected = signals[torch.where(inside, stop-age+1, 0)]
    # Drop the first pair if its first character is outside the 500 window.
    selected[...,1].masked_fill_(age>=history, 0)
    offsets = slots[:-1].clamp_max(depth)*2
    offsets = (offsets[None]+torch.arange(len(stop),device=stop.device)[:,None]*2*depth).reshape(-1)
    counts = torch.minimum(history,slots[None]).diff(dim=1)
    scale = torch.rsqrt(counts.clamp_min(1).float())
    return selected.flatten(), offsets, scale


def feed(raw, batch, indices, mode):
    ids, lookup, signals = raw
    device = ids.device
    n = len(batch)
    start, length, stop, history, raw_history, _, _ = batch.split(1, dim=1)
    pos, left, age, slots = indices
    rand = torch.rand((n,8),device=device)
    if mode=="train":
        # Many people commit a word and immediately start the next one.
        # Split inside a training utterance to model this use case too.
        split = torch.where((rand[:,0:1]<.38) & (length>1),
                            1+(rand[:,1:2]*(length-1)).long(), 0)
        start = start+split
        length = length-split
        stop = stop+split
        history = (history+split).clamp_max(500)
        raw_history = (raw_history+split).clamp_max(48)
        length = torch.where(rand[:,2:3]<.25, 1+(rand[:,3:4]*length).long(),length)
        hide = rand[:,4:5]<.12
        history = torch.where(hide, 0, history)
        raw_history = torch.where(hide, 0, raw_history)
    prev = lookup[ids[(start+left).clamp_min(0)],0]
    prev = torch.where(left < -raw_history, (left==-raw_history-1).long(), prev)
    ch, full, initial = lookup[ids[start+pos]].unbind(-1)
    keep = pos < length
    if mode=="train":
        style, ratio, phase = rand[:,5:6], rand[:,6:7], rand[:,7:8]
        mix = torch.rand_like(full, dtype=torch.float32) < ratio
        alternate = pos%2==(phase<.5)
        quarter = (pos + (phase*4).long())%4==0
        mask = torch.where(style<.47, True, torch.where(style<.63, False,
                 torch.where(style<.75, alternate, torch.where(style<.81,quarter,mix))))
        keys = torch.where(mask, initial, full)
        prev = torch.where((prev >= 5) & (torch.rand(prev.shape, device=device)<.03), 4, prev)
    else:
        keys = initial if mode=="abbr" else full
    return (prev, memory(signals,stop,history,age,slots),
            torch.where(keep,keys,0), torch.where(keep & (ch>=5),ch,-100).flatten())


@torch.inference_mode()
def diagnostics(models, raw, indices, dev, device, amp):
    for net in models:
        net.eval()
    results = []
    for mode in ("abbr","full"):
        row = torch.zeros((len(models),3), dtype=torch.float64, device=device)
        for k, items in dev:
            prev, mem, keys, labels = feed(raw,torch.as_tensor(items,device=device),indices[k],mode)
            for i, net in enumerate(models):
                if i==0:
                    logits = net(prev,keys).float()
                else:
                    with torch.autocast(device_type=device.type,dtype=torch.bfloat16,enabled=amp):
                        logits = net(*mem,keys).float()
                row[i,0] += F.cross_entropy(logits,labels,reduction="sum")
                row[i,1] += (logits.argmax(1)==labels).sum()
                row[i,2] += (labels>=5).sum()
        results.append([[round(l/n,6),round(c/n,6)] for l,c,n in row.tolist()])
    return results


def write_artifact(directory, report):
    (directory/"r2.json").write_text(json.dumps(report,indent=2)+"\n")
    partial = directory/"checkpoint.tmp"
    with zipfile.ZipFile(partial, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as pack:
        for name in ("reader.npz","listener.npz","r2.json"):
            pack.write(directory/name,name)
    partial.replace(directory/"BaiZhi-r2.zip")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--seed", type=int, default=1766)
    parser.add_argument("--epochs", type=int, default=12)
    parser.add_argument("--gru-epochs", type=int, default=7)
    parser.add_argument("--start", type=Path)
    parser.add_argument("--device", choices=("cuda","cpu"), default="cuda")
    parser.add_argument("--tokens", type=int, default=8192)
    parser.add_argument("--smoke", action="store_true")
    args=parser.parse_args()
    args.out.mkdir(exist_ok=True,parents=True)
    rng=np.random.default_rng(args.seed)
    torch.manual_seed(args.seed)
    device=torch.device(args.device)
    gpu=device.type=="cuda"
    if gpu:
        assert torch.cuda.is_available()
        torch.set_float32_matmul_precision("high")
    if args.smoke:
        args.epochs=args.gru_epochs=1
        torch.set_num_threads(2)
    assert 1<=args.gru_epochs<=args.epochs<=40
    amp=gpu and torch.cuda.is_bf16_supported()
    cfg,data,ids,lookup=load_data(args.data, device)
    prefix, signals=make_history(data,cfg,device)
    train, dev, sources=prepare(data,cfg,prefix,rng,args.smoke)
    del prefix, data
    raw=ids,lookup,signals
    initial=None
    reader=Reader()
    if args.start:
        # Fingerprint of the frozen 6272 nonempty R1 character rows, five
        # control rows and ordered pinyin table. New rows may be appended.
        inventory = json.dumps([cfg["alphabet"][:6277], cfg["syllables"]], separators=(",",":"))
        if hashlib.sha256(inventory.encode()).hexdigest() != (
                "cc42fffc873a7d73cd15bb839e50dbf75ffc9e325a0ce33d5a1f60bddfdfe075"):
            raise ValueError("Warm start requires the original R1 alphabet and syllables")
        initial=hashlib.sha256(args.start.read_bytes()).hexdigest()
        with np.load(args.start,allow_pickle=False) as inp:
            reader.load_state_dict({k:torch.from_numpy(inp[k]) for k in inp.files},strict=True)
    models=[reader.to(device),Listener().to(device)]
    opts=[torch.optim.AdamW(m.parameters(),lr=.002,betas=(.9,.98),weight_decay=.02,fused=gpu) for m in models]
    indices={k:constant_indices(*k,device) for k in train.keys()|dev.keys()}
    checks=make_batches(dev,None,args.tokens,rng)
    if not checks or not train:
        raise ValueError('Not enough complete input records for a separate training monitor')
    totals=[0,0]
    report=dict(version=2, hash=cfg["sha256"], seed=args.seed, smoke=args.smoke,
                layout=hashlib.sha256((args.data/"layout.json").read_bytes()).hexdigest(),
                code=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(), initial=initial,
                base=hashlib.sha256(Path(__file__).with_name("baizhi_train.py").read_bytes()).hexdigest(),
                device=torch.cuda.get_device_name() if gpu else "CPU",torch=torch.__version__,
                epochs=[args.gru_epochs,args.epochs],tokens=args.tokens,sources=sources,
                examples=sum(map(len,train.values())),diagnostics=sum(map(len,dev.values())),
                parameters=[sum(x.numel() for x in m.parameters()) for m in models],
                best=[0,0],log=[])
    print("BZR2 START",report["device"],report["examples"],report["parameters"],flush=True)
    best=[float("inf"),float("inf")]
    begin=time.monotonic()
    for epoch in range(args.epochs):
        plan=make_batches(train,epoch,args.tokens,rng)
        for model in models:
            model.train()
        stats=torch.zeros(3,dtype=torch.float64,device=device)
        for j,(k,rows) in enumerate(plan):
            prev,mem,keys,y=feed(raw,torch.as_tensor(rows,device=device),indices[k],"train")
            num=(y>=5).sum()
            stats[2]+=num
            for i,(net,opt) in enumerate(zip(models,opts)):
                epochs=report["epochs"][i]
                if epoch>=epochs:
                    continue
                progress=(epoch+j/len(plan))/epochs
                peak=(.00155 if initial else .0038) if i==0 else .0023
                warm=min(1.,(epoch*len(plan)+j+10)/(400 if i==0 else 1400))
                opt.param_groups[0]["lr"]=peak*warm*(.065+.935*(.5+.5*math.cos(math.pi*progress)))
                opt.zero_grad(set_to_none=True)
                if i==0:
                    logits=net(prev,keys)
                else:
                    with torch.autocast(device_type=device.type,dtype=torch.bfloat16,enabled=amp):
                        logits=net(*mem,keys)
                loss=F.cross_entropy(logits.float(),y,reduction="sum")
                del logits
                (loss/num.clamp_min(1)).backward()
                nn.utils.clip_grad_norm_(net.parameters(),1.5)
                opt.step()
                stats[i]+=loss.detach()
            if (epoch==0 and j in (2,99,999)) or (j+1)%5000==0:
                print("BZR2 STEP",epoch+1,j+1,len(plan),round((stats[1]/stats[2]).item(),5),
                      int(time.monotonic()-begin),"s",flush=True)
        a,b,n=stats.tolist()
        if not (n>0 and math.isfinite(a+b)):
            raise RuntimeError("Unstable model")
        scores=diagnostics(models,raw,indices,checks,device,amp)
        for i,name in enumerate(("reader.npz","listener.npz")):
            if epoch>=report["epochs"][i]:
                continue
            totals[i]+=int(n)
            key=scores[0][i][0]+.4*scores[1][i][0]
            if key<best[i]:
                checkpoint(args.out,name,models[i])
                best[i],report["best"][i]=key,epoch+1
        log=dict(epoch=epoch+1,steps=len(plan),targets=int(n),loss=[round(a/n,6),round(b/n,6)],
                 probe=scores,seconds=round(time.monotonic()-begin))
        report["log"].append(log)
        write_artifact(args.out,report)
        print("BZR2 EPOCH",epoch+1,log["seconds"],"s",int(n),log["loss"],
              scores[0][0][1],scores[0][1][1],scores[1][1][1],"best",report["best"],flush=True)
    path=args.out/"BaiZhi-r2.zip"
    print("BZR2 FINISH",path.stat().st_size,hashlib.sha256(path.read_bytes()).hexdigest(),totals,flush=True)


if __name__=="__main__":
    main()
