"""Compare quantized C++ context scores to the full training model on CPU."""
import argparse
import json
from pathlib import Path
import subprocess

import numpy as np
import torch

from train_context import Listener, make_history, memory, constant_indices
from export_context import checkpoint, convert
import export as reader


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("probe",type=Path)
    parser.add_argument("checkpoint",type=Path)
    parser.add_argument("data",type=Path)
    parser.add_argument("folder",type=Path)
    parser.add_argument("--lexicon",type=Path,default=Path("data/lexicon.tsv"))
    parser.add_argument("--smoke",action="store_true")
    args=parser.parse_args()
    cfg=json.loads((args.data/"layout.json").read_bytes())
    report,left,w=checkpoint(args.checkpoint,cfg,args.smoke)
    bzn=args.folder/"reader.bzn"
    bzl=args.folder/"listener.bzl"
    chars,_,labels,begin,ids=reader.index(cfg,args.lexicon)
    assert bzn.read_bytes()==reader.convert(cfg,args.lexicon,dict(report,version=1,best=report["best"][0]),left,"best")
    assert bzl.read_bytes()==convert(chars,report,w)
    torch.set_num_threads(2)
    listener=Listener()
    listener.load_state_dict({k:torch.from_numpy(x) for k,x in w.items()},strict=True)
    listener.eval()
    device=torch.device("cpu")
    raw=np.memmap(args.data/"tokens.u16",dtype="<u2",mode="r")
    pairs=np.asarray(cfg["pairs"])
    rng=np.random.default_rng(509)
    depths=[0,1,2,3,7,8,9,31,32,33,127,128,129,480,499,500,501,600]
    inputs,reference,tops=[],[],[]
    missing=next(x for x in range(0x4e00,0x9fff) if x not in set(map(int,chars)))
    _,_,age,slots=constant_indices(48,500,device)
    with torch.inference_mode():
        for num in range(216):
            # Include histories longer than the ring, with discontinuities
            # both inside bands and exactly at the cut points.
            size=depths[num%len(depths)]
            lo=int(rng.integers(0,len(raw)-2048))
            source=raw[lo:lo+2048]
            hist=source[source>=4][:size].tolist()
            if size and num%3==2:
                hist[-1]=4
            for j in reversed(range(3+num%5,size,17)):
                hist.insert(j,3)
            if num%5==1 and size:
                hist.append(3)
            log=[3 if t==3 else missing if t==4 else int(chars[pairs[t,0]]) for t in hist]
            if 0 in log:
                raise ValueError("Unannotated history key")
            p,signals=make_history(np.asarray(hist,dtype=np.int32),cfg,device)
            end=torch.tensor([[int(p[-1])]])
            mem=memory(signals,end,end.clamp_max(500),age,slots)
            length=[1,2,3,4,5,8,12,16,24,32,48][num%11]
            step=source[source>=5][size:size+length]
            target,keys=pairs[step].T.copy()
            for i,key in enumerate(keys):
                if len(labels[key])==1 or (num+i)%4:
                    keys[i]=5+labels[key][0]-ord("a")
            out=listener(*mem,torch.tensor(keys[None])).numpy()
            row=[len(log),len(target)]+log
            for i,(key,t) in enumerate(zip(keys,target)):
                candidate=ids[begin[key]:begin[key+1]]
                best=candidate[out[i,candidate].argmax()] if len(candidate) else 0
                reference.append(out[i,t])
                tops.append(best)
                row.extend([key,t])
            inputs.append(" ".join(map(str,row)))
    proc=subprocess.run([args.probe,bzn,bzl],input="\n".join(inputs)+"\n",text=True,
                        check=True,capture_output=True)
    result=np.fromstring(proc.stdout,sep=" ").reshape(-1,2)
    assert len(result)==len(reference)>1500 and np.isfinite(result).all()
    error=np.abs(result[:,0]-reference)
    agreement=np.mean(result[:,1]==tops)
    print(f"Histories {len(inputs)}. Scores {len(result)}. MAE {error.mean():.6f}. "
          f"p99 {np.quantile(error,.99):.6f}. Top agreement {agreement:.6f}.")
    if error.mean()>.12 or agreement<.96:
        raise RuntimeError("Context model diverged after export")


if __name__=="__main__":
    main()
