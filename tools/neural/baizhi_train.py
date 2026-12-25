"""Train the two causal encoders used in BaiZhi IME. No network or user data."""
import argparse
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

HIDDEN, CHARS, PHONES = 128, 6400, 512
BUCKETS = (4, 8, 12, 16, 24, 32, 48)


class Reader(nn.Module):
    """Encode confirmed characters left to right, typed keys right to left."""
    def __init__(self):
        super().__init__()
        h = HIDDEN
        self.ch = nn.Embedding(CHARS, h, padding_idx=0)
        self.py = nn.Embedding(PHONES, h, padding_idx=0)
        # Bias-free recurrent gates leave leading padding at exactly zero.
        self.left = nn.GRU(h, h, batch_first=True, bias=False)
        self.right = nn.GRU(h, h, batch_first=True, bias=False)
        self.a = nn.Linear(h, h)
        self.b = nn.Linear(h, h, bias=False)
        self.skip = nn.Linear(h, h, bias=False)
        self.out = nn.Linear(h, CHARS)

    def forward(self, prev, keys):
        r = self.py(keys)
        u = self.left(self.ch(prev))[0][:, -keys.size(1):]
        v = self.right(r.flip(1))[0].flip(1)
        feature = torch.tanh(self.a(u) + self.b(v) + self.skip(r))
        feature = F.dropout(feature, p=0.085, training=self.training)
        with torch.autocast(device_type=keys.device.type, dtype=torch.bfloat16,
                            enabled=keys.is_cuda and torch.cuda.is_bf16_supported()):
            return self.out(feature).flatten(0, 1)


def load_data(root, device):
    cfg = json.loads((root / "layout.json").read_text())
    buf = (root / "tokens.u16").read_bytes()
    assert cfg["version"] == 1 and hashlib.sha256(buf).hexdigest() == cfg["sha256"]
    data = np.frombuffer(buf, dtype="<u2")
    pairs = np.array(cfg["pairs"], dtype=np.int64)
    assert data.max() < len(pairs) and pairs[:, 0].max() < CHARS
    assert pairs[:, 1].max() < PHONES and data[-1] == 0
    first = np.array([b if b < 5 else 5 + ord(cfg["syllables"][b-32][0]) - ord("a")
                      for _, b in pairs])
    assert first.min() == 0 and first.max() <= 30
    # A final pad guarantees an in-range gather at the very last turn.
    ids = torch.as_tensor(np.pad(data.astype(np.int32), (0, 64)), device=device)
    lookup = torch.as_tensor(np.column_stack((pairs, first)), device=device)
    return cfg, data, ids, lookup


def examples(cfg, data, seed, smoke):
    """Never let the key encoder see the next turn or a future piece of text."""
    rng = np.random.default_rng(seed)
    train, monitor = {}, {}
    for g in cfg["groups"]:
        p, begin, end = g["p"], g["start"], g["end"]
        part = data[begin:end]
        # Split train-only diagnostics by whole record. This is *not* the
        # held-out end-to-end test: dialog and sentence sources can overlap.
        stop = np.flatnonzero(part == 0).astype(np.int32)
        assert len(stop) == g["records"]
        if not len(stop):
            continue
        is_dialog = p.endswith(".tsv")
        if is_dialog:
            edges = np.flatnonzero((part == 0) | (part == 3)).astype(np.int32)
            rows = np.searchsorted(stop, edges)
        else:
            edges, rows = stop, np.arange(len(stop))
        start = np.r_[np.int32(0), edges[:-1]+1]
        origin = np.r_[np.int32(0), stop[:-1]+1][rows]
        length = edges-start
        assert (length > 0).all()
        idx = np.repeat(np.arange(len(length)), (length+47)//48)
        offset = 48 * (np.arange(len(idx)) - np.repeat(np.cumsum((length+47)//48)
                       - (length+47)//48, (length+47)//48))
        pos = start[idx]+offset
        count = np.minimum(48, length[idx]-offset)
        history = np.minimum(48, pos-origin[idx])
        items = np.column_stack((begin + pos, count, history)).astype(np.int32)
        monitor_rows = (rng.random(len(stop)) < 0.004)[rows[idx]]
        sizes = np.searchsorted(BUCKETS, count)
        # Emphasise conversational Chinese without overweighting meeting
        # transcripts, which also supply long contextual histories.
        reps = 2 if p in ("train/tatoeba.txt", "train/kdconv.txt", "train/voice.txt",
                          "train/spoken.txt", "train/assistant.txt", "dialogs/train.tsv") else 1
        for i, n in enumerate(BUCKETS):
            for hist in (0, 48):
                subset = (sizes == i) & ((history > 0) == bool(hist))
                if not subset.any():
                    continue
                for target, select, repeat in [(monitor, monitor_rows, 1), (train, ~monitor_rows, reps)]:
                    a = items[subset & select]
                    if smoke:
                        a = a[:3]
                    if len(a):
                        target.setdefault((n, hist), []).extend([a] * repeat)
    return tuple({k: np.concatenate(parts, axis=0) for k, parts in d.items()}
                 for d in (train, monitor))


def feed(ids, lookup, batch, positions, mode):
    """Give each target only its own keys and earlier *confirmed* characters."""
    start, size, hist = batch.split(1, dim=1)
    left, right = positions
    kind = ids.device
    full = lookup[ids[start + right]]
    prev = lookup[ids[(start + left).clamp_min(0)], 0]
    prev = torch.where(left < -hist, (left == -hist-1).long(), prev)
    keep = right < size
    ch, py, initial = full.unbind(-1)
    if mode == "learn":
        # 42% pure initials, 16% full, 8% alternating, 8% no keys (next
        # character LM), 26% inputs at a random density of abbreviated keys.
        rand = torch.rand((len(batch), 4), device=kind)
        style, density, phase, cut = rand.split(1, dim=1)
        mask = torch.where(style < .42, True, torch.where(style < .58, False,
                           torch.where(style < .66, right % 2 == (phase < .5),
                                       torch.rand_like(py, dtype=torch.float32) < density)))
        keys = torch.where(mask, initial, py)
        # Additional truncation teaches real-time typing before a sentence
        # is complete. Mask the loss on untyped suffixes for these samples.
        keep = keep & ((cut > .18) | (right <= (phase*size).long()))
        keys = torch.where((style >= .66) & (style < .74), 0, keys)
        prev = torch.where((prev >= 5) & (torch.rand(prev.shape, device=kind) < .025), 4, prev)
    else:
        keys = initial if mode == "abbr" else py
    return prev, torch.where(keep, keys, 0), torch.where(keep & (ch >= 5), ch, -100)


def batches(groups, tokens, rng):
    result = []
    for (n, h), a in groups.items():
        shuffled = a[rng.permutation(len(a))]
        batch = max(1, tokens // (n + h//6))
        for j in range(0, len(shuffled), batch):
            result.append(((n, h), shuffled[j:j+batch]))
    rng.shuffle(result)
    return result


@torch.no_grad()
def monitor_train(model, sets, raw, positions, device):
    model.eval()
    scores = []
    for mode in ("abbr", "full"):
        metric = torch.zeros(3, dtype=torch.float64, device=device)
        for k, rows in sets:
            a, b, y = feed(*raw, torch.as_tensor(rows, device=device), positions[k], mode)
            y = y.flatten()
            z = model(a, b).float()
            metric[0] += F.cross_entropy(z, y, reduction="sum")
            metric[1] += (z.argmax(1) == y).sum()
            metric[2] += (y >= 5).sum()
        loss, correct, num = metric.tolist()
        scores += [round(loss/num, 5), round(correct/num, 5)]
    return scores


def checkpoint(dest, name, model):
    params = {k: v.detach().cpu().numpy().astype("<f4") for k, v in model.state_dict().items()}
    assert all(np.isfinite(t).all() for t in params.values())
    np.savez(dest / name, **params)


def package(dest, report):
    (dest / "metrics.json").write_text(json.dumps(report, indent=2) + "\n")
    temp = dest / "partial.zip"
    with zipfile.ZipFile(temp, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        for name in ("best.npz", "last.npz", "metrics.json"):
            z.write(dest / name, name)
    temp.replace(dest / "BaiZhi-r1.zip")

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--seed", type=int, default=1391)
    parser.add_argument("--epochs", type=int, default=12)
    parser.add_argument("--device", choices=("cuda", "cpu"), default="cuda")
    parser.add_argument("--tokens", type=int, default=6144)
    parser.add_argument("--smoke", action="store_true")
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    torch.manual_seed(args.seed)
    rng = np.random.default_rng(args.seed)
    device = torch.device(args.device)
    gpu = args.device == "cuda"
    if gpu:
        assert torch.cuda.is_available()
        torch.set_float32_matmul_precision("high")
    if args.smoke:
        torch.set_num_threads(2)
        args.epochs = 1
    cfg, data, ids, lookup = load_data(args.data, device)
    train, dev = examples(cfg, data, args.seed, args.smoke)
    model = Reader().to(device)
    opt = torch.optim.AdamW(model.parameters(), lr=.004, weight_decay=.012, fused=gpu)
    pos = {(n, h): (torch.arange(-h-1, n-1, device=device).unsqueeze(0),
                    torch.arange(n, device=device).unsqueeze(0))
           for n, h in train.keys() | dev.keys()}
    checks = batches(dev, args.tokens, rng)
    report = dict(version=1, hash=cfg["sha256"], seed=args.seed, smoke=args.smoke,
                  layout=hashlib.sha256((args.data/"layout.json").read_bytes()).hexdigest(),
                  code=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  device=torch.cuda.get_device_name() if gpu else "CPU", torch=torch.__version__,
                  tokens=args.tokens, epochs=args.epochs, parameters=sum(p.numel() for p in model.parameters()),
                  examples=sum(map(len, train.values())), diagnostics=sum(map(len, dev.values())), log=[])
    print("BAIZHI START", report["device"], report["parameters"], "parameters",
          report["examples"], "examples per epoch", flush=True)
    best = float("inf")
    start = time.monotonic()
    for epoch in range(args.epochs):
        model.train()
        plan = batches(train, args.tokens, rng)
        agg = torch.zeros(2, dtype=torch.float64, device=device)
        for j, (k, rows) in enumerate(plan):
            progress = (epoch + j/len(plan))/args.epochs
            ramp = min(1., (epoch*len(plan)+j+10)/500)
            rate = ramp * (.00040 + .00360 * (.5+.5*math.cos(math.pi*progress)))
            opt.param_groups[0]["lr"] = rate
            prev, keys, labels = feed(ids, lookup, torch.as_tensor(rows, device=device), pos[k], "learn")
            opt.zero_grad(set_to_none=True)
            scores = model(prev, keys)
            y = labels.flatten()
            num = (y >= 5).sum()
            loss = F.cross_entropy(scores.float(), y, reduction="sum")
            (loss/num.clamp_min(1)).backward()
            nn.utils.clip_grad_norm_(model.parameters(), 1.8)
            opt.step()
            agg[0] += loss.detach()
            agg[1] += num
            if j == 99 and epoch == 0 or (j+1) % 3000 == 0:
                print("BAIZHI STEP", epoch+1, j+1, len(plan), round((agg[0]/agg[1]).item(), 4),
                      int(time.monotonic()-start), "s", flush=True)
        total, count = agg.tolist()
        abbr, hit, full, complete = monitor_train(model, checks, (ids, lookup), pos, device)
        row = dict(epoch=epoch+1, steps=len(plan), targets=int(count), loss=round(total/count, 5),
                   abbr=abbr, abbr_hit=hit, full=full, full_hit=complete, seconds=round(time.monotonic()-start))
        report["log"].append(row)
        value = abbr + .35 * full
        if value < best:
            best, report["best"] = value, epoch+1
            checkpoint(args.out, "best.npz", model)
        checkpoint(args.out, "last.npz", model)
        package(args.out, report)
        print("BAIZHI EPOCH", epoch+1, row["seconds"], "s", int(count), row["loss"], abbr, hit,
              full, complete, "best", report["best"], flush=True)
    artifact = args.out / "BaiZhi-r1.zip"
    print("BAIZHI FINISH", artifact.stat().st_size, hashlib.sha256(artifact.read_bytes()).hexdigest(), flush=True)


if __name__ == "__main__":
    main()
