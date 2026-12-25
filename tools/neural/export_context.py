"""Validate both training products, then export the portable CPU tables."""
import argparse
import io
import json
from pathlib import Path
import struct
import zipfile

import numpy as np
import export as reader

C, P, D, L, T, SLOTS = reader.C, reader.P, 96, 4, 32768, 16384
SHAPES = {"memory.weight":(C+T,D), "roles":(6,D), "wave":(2,54,12),
          "keys.weight":(P,D), "norm.weight":(D,), "norm.bias":(D,),
          "out.weight":(C,D), "out.bias":(C,)}
for layer in range(L):
    for key, shape in [("ln1.weight",(D,)), ("ln1.bias",(D,)), ("qkv.weight",(3*D,D)),
                       ("projection.weight",(D,D)), ("ln2.weight",(D,)), ("ln2.bias",(D,)),
                       ("up.weight",(2*D,D)), ("up.bias",(2*D,)), ("down.weight",(D,2*D)),
                       ("down.bias",(D,))]:
        SHAPES[f"layers.{layer}."+key]=shape


def tensors(raw, shapes):
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        if sorted(z.namelist())!=sorted(s+".npy" for s in shapes):
            raise ValueError("Unexpected members in state dictionary")
        for k, shape in shapes.items():
            if z.getinfo(k+".npy").file_size > 4*int(np.prod(shape))+1024:
                raise ValueError("Oversized tensor "+k)
    result={}
    with np.load(io.BytesIO(raw), allow_pickle=False) as archive:
        for k, shape in shapes.items():
            x=archive[k]
            if x.shape!=shape or x.dtype!="<f4" or not (np.abs(x)<100.).all():
                raise ValueError("Invalid tensor "+k)
            result[k]=x
    return result


def checkpoint(path, cfg, smoke=False):
    limits={"r2.json":100_000,"reader.npz":9_000_000,"listener.npz":20_000_000}
    with zipfile.ZipFile(path) as archive:
        if sorted(archive.namelist())!=sorted(limits):
            raise ValueError("Unexpected training outputs")
        if any(i.file_size>limits[i.filename] for i in archive.infolist()):
            raise ValueError("Unexpected training file size")
        report=json.loads(archive.read("r2.json"))
        if (report["version"]!=2 or report["hash"]!=cfg["sha256"] or report["smoke"]!=smoke
                or len(report["log"])!=report["epochs"][1]
                or not 0<report["epochs"][0]<=report["epochs"][1]<=40
                or any(not 1<=v<=e for v,e in zip(report["best"], report["epochs"],strict=True))):
            raise ValueError("Expected matching, complete R2 checkpoints")
        reader.verify_layout(cfg,report)
        return (report,tensors(archive.read("reader.npz"),reader.SHAPES),
                tensors(archive.read("listener.npz"),SHAPES))


def feature(c):
    x = (c*0x9e3779b9)&0xffffffff
    return ((x^(x>>16))*0x85ebca6b)&0xffffffff


def history_index(chars):
    slots=np.zeros(SLOTS,dtype="<u2")
    token=2166136261
    for i, code in enumerate(chars):
        c=int(code)
        token=((token^c)*16777619)&0xffffffff
        if c==0:
            continue
        for k in range(32):
            pos=(feature(c)+k)%SLOTS
            if not slots[pos]:
                slots[pos]=i
                break
        else:
            raise ValueError("Insufficient symbol index capacity")
    return token,slots


def encode(x):
    scale=np.maximum(np.abs(x).max(axis=1)/127,1.e-10)
    m=np.empty(len(x),dtype=[("scale","<f4"),("values","i1",(D,))])
    m["scale"]=scale
    m["values"]=np.rint(x/scale[:,None]).clip(-127,127).astype(np.int8)
    return m


def convert(chars, report, w):
    token,slots=history_index(chars)
    epoch=report["best"][1]
    targets=sum(r["targets"] for r in report["log"][:epoch])
    head=struct.pack("<8I",0x314c5a42,1,D,L,C,epoch,targets,token)
    parts=[slots,w["roles"],w["wave"],w["keys.weight"],encode(w["memory.weight"])]
    for i in range(L):
        block={k.removeprefix(f"layers.{i}."):v for k,v in w.items() if k.startswith(f"layers.{i}.")}
        for k in ("ln1.weight","ln1.bias","qkv.weight","projection.weight","ln2.weight","ln2.bias",
                  "up.weight","up.bias","down.weight","down.bias"):
            parts.append(block[k].T)
    parts.extend(w[k] for k in ("norm.weight","norm.bias","out.weight","out.bias"))
    return head+b"".join(p.tobytes(order="C") for p in parts)


def main():
    cli=argparse.ArgumentParser()
    cli.add_argument("archive",type=Path)
    cli.add_argument("layout",type=Path)
    cli.add_argument("out",type=Path)
    cli.add_argument("--lexicon",type=Path,default=Path("data/lexicon.tsv"))
    cli.add_argument("--smoke",action="store_true")
    a=cli.parse_args()
    cfg=json.loads(a.layout.read_bytes())
    report,left,right=checkpoint(a.archive,cfg,a.smoke)
    # Counts in each header refer to its own best epoch in the second pass.
    bzn=reader.convert(cfg,a.lexicon,dict(report,version=1,best=report["best"][0]),left,"best")
    bzl=convert(np.frombuffer(bzn,dtype="<u2",count=C,offset=32),report,right)
    a.out.mkdir(exist_ok=True,parents=True)
    for name,content in (("reader.bzn",bzn),("listener.bzl",bzl)):
        (a.out/name).write_bytes(content)
        print(name,len(content),reader.digest(content),struct.unpack_from("<8I",content))


if __name__=="__main__":
    main()
