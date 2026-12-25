"""Compare CPU reader scores to the original, unquantized PyTorch checkpoint."""
import argparse
import json
from pathlib import Path
import subprocess

import numpy as np
import torch
from baizhi_train import Reader
from export import checkpoint, convert, index


def main():
    p = argparse.ArgumentParser()
    p.add_argument("probe", type=Path)
    p.add_argument("checkpoint", type=Path)
    p.add_argument("data", type=Path)
    p.add_argument("binary", type=Path)
    p.add_argument("--choice", choices=("best", "last"), default="best")
    p.add_argument("--lexicon", type=Path, default=Path("data/lexicon.tsv"))
    p.add_argument("--joint", action="store_true", help="Verify the R2 Reader")
    p.add_argument("--smoke", action="store_true")
    a = p.parse_args()
    cfg = json.loads((a.data / "layout.json").read_text(encoding="utf-8"))
    if a.joint:
        import export_context
        if a.choice != "best":
            raise ValueError("R2 contains only the best weights")
        joint, w, _ = export_context.checkpoint(a.checkpoint, cfg, a.smoke)
        report = dict(joint, version=1, best=joint["best"][0])
    else:
        report, w = checkpoint(a.checkpoint, a.choice)
    assert a.binary.read_bytes() == convert(cfg, a.lexicon, report, w, a.choice)
    chars, reverse, labels, begin, ids = index(cfg, a.lexicon)
    torch.set_num_threads(2)
    net = Reader()
    net.load_state_dict({k: torch.from_numpy(v) for k, v in w.items()}, strict=True)
    net.eval()
    raw = np.fromfile(a.data/"tokens.u16", dtype="<u2")
    pairs = np.asarray(cfg["pairs"])
    stops = np.flatnonzero((raw==0) | (raw==3))
    rng = np.random.default_rng(456)
    inputs, reference, best = [], [], []
    with torch.no_grad():
        for j in rng.choice(len(stops)-1, size=320, replace=False):
            lo, hi = stops[j]+1, stops[j+1]
            if hi-lo < 5:
                continue
            line = raw[lo:min(hi,lo+32)]
            if np.min(line)<5:
                continue
            h = len(inputs) % min(7, len(line)-3)
            older, step = pairs[line[:h], 0], pairs[line[h:], 0]
            spell = pairs[line[h:], 1].copy()
            for i, v in enumerate(spell):
                if len(labels[v])==1 or (len(inputs)+i)%3:
                    spell[i] = 5 + labels[v][0] - ord("a")
            prev = [1] + older.tolist() + ([3] if h%2 else []) + step[:-1].tolist()
            out = net(torch.tensor([prev]), torch.from_numpy(spell[None])).numpy()
            row = [str(h), str(len(step))] + [str(chars[c]) for c in older]
            for i, (v, target) in enumerate(zip(spell,step)):
                row += [labels[v].decode(), str(target)]
                reference.append(out[i, target])
                possible = ids[begin[v]:begin[v+1]]
                best.append(possible[out[i, possible].argmax()] if len(possible) else 0)
            inputs.append(" ".join(row))
    cmd = subprocess.run([a.probe, a.binary], input="\n".join(inputs)+"\n", text=True,
                         check=True, capture_output=True)
    result = np.fromstring(cmd.stdout, sep=" ").reshape(-1, 2)
    assert len(result)==len(reference)>1000 and np.isfinite(result).all()
    err = np.abs(result[:, 0]-reference)
    agreement = np.mean(result[:, 1]==best)
    print(f"Paths {len(inputs)}. Scores {len(result)}. MAE {err.mean():.6f}. "
          f"p99 {np.quantile(err, .99):.6f}. Top agreement {agreement:.6f}.")
    if err.mean() > .14 or agreement < .95:
        raise RuntimeError("Excessive reader drift after quantization")


if __name__ == "__main__":
    main()
