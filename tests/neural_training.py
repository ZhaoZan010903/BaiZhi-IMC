"""Small, deterministic guards for the training and packaging pipeline.

Run from the repository root with Python, NumPy and CPU PyTorch. No external
corpus, previous archive or personal data is required.
"""
import copy
import hashlib
import json
from pathlib import Path
import sys
import unittest

import numpy as np
import torch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools/neural"))
from train_context import constant_indices, feed, make_history, memory, prepare
from export import verify_layout


CPU=torch.device("cpu")
PAIRS=[[i,i] for i in range(5)]+[[i,32+(i%3)] for i in range(5,20)]
CFG={"pairs":PAIRS}
TABLE=torch.tensor([[a,b,5+(b%3)] for a,b in PAIRS])


def features(past, start, length=2, size=8):
    tokens=np.asarray(past,dtype=np.int32)
    prefix,signals=make_history(tokens,CFG,CPU)
    ids=torch.tensor(np.pad(tokens,(0,64)))
    raw=ids,TABLE,signals
    origin=1+max([-1]+[k for k,v in enumerate(past[:start]) if not v])
    earlier=int(prefix[start]-prefix[origin])
    batch=torch.tensor([[start,length,int(prefix[start]),min(500,earlier),min(48,start-origin),0,1]])
    prev,(marks,cuts,scale),keys,labels=feed(
        raw,batch,constant_indices(size,500,CPU),"abbr")
    # Padded positions of the GRU after the last valid step are never used.
    return prev[:,:48+length],marks,cuts,scale,keys,labels


class DataBoundary(unittest.TestCase):
    def equal(self,a,b):
        for x,y in zip(a,b,strict=True):
            self.assertTrue(torch.equal(x,y))

    def test_order(self):
        raw=[5,6,7,0,8,9,3,10,11,3,12,13,0]
        reference=features(raw,7)
        self.equal(reference,features([13,14,15]+raw[3:],7))
        self.equal(reference,features(raw[:10]+[14,15,0],7))
        self.assertEqual(reference[0][0,-5:].tolist(),[1,8,9,3,10])
        self.assertEqual(reference[-1].tolist(),[10,11,-100,-100,-100,-100,-100,-100])
        # Same keys with different correct characters. The listener may
        # observe the spelling, never either target. GRU step 0 may not see
        # the first target. Changing a later label leaves both steps intact.
        changed=features(raw[:7]+[13,14]+raw[9:],7)
        self.equal(reference[1:-1],changed[1:-1])
        self.equal([reference[0][:,:-1]],[changed[0][:,:-1]])
        changed=features(raw[:8]+[14]+raw[9:],7)
        self.equal(reference[:-1],changed[:-1])

    def test_window(self):
        a,b=[5,6]+[7]*499,[8,6]+[7]*499
        self.equal(features(a+[9,10],501),features(b+[9,10],501))
        self.assertFalse(torch.equal(features(a,500,1)[1],features(b,500,1)[1]))
        # No artificial link across a turn boundary.
        self.assertEqual(features([5,3,6,7,8],3)[1][:4].tolist(),[6,0,5,0])
        self.assertNotEqual(features([5,6,7,8],2)[1][1].item(),0)
        self.assertEqual(features([5,0,6,7],2)[1].count_nonzero().item(),0)

    def test_short_buckets(self):
        for width in (4,8,12,16,24,32,48):
            for depth in (0,128,500):
                _,_,age,slots=constant_indices(width,depth,CPU)
                signals=torch.ones(501,2,dtype=torch.int32)
                signals[0]=0
                end=torch.tensor([[0],[min(age.size(1),500)]])
                marks,cuts,scale=memory(signals,end,end,age,slots)
                self.assertTrue(torch.isfinite(scale).all())
                self.assertEqual(cuts.numel(),12)
                self.assertEqual(int(marks.count_nonzero()),2*age.size(1)-1)
                self.assertEqual(int(cuts.max()),2*age.size(1)+2*min(age.size(1),128))

    def test_empty_group(self):
        data=np.asarray([5,6,0])
        cfg={"groups":[{"p":"chat/train.txt","start":0,"end":0,"records":0},
                       {"p":"instruct/train.txt","start":0,"end":3,"records":1}]}
        a,b,sources=prepare(data,cfg,np.asarray([0,1,2,2]),np.random.default_rng(5),True)
        self.assertEqual(sum(map(len,a.values()))+sum(map(len,b.values())),1)
        self.assertNotIn("chat/train.txt",sources)

    def test_layout(self):
        cfg={"pairs":copy.deepcopy(PAIRS),"alphabet":[0]*5+[19968,19969],"syllables":["a","ba","pa"]}
        digest=hashlib.sha256((json.dumps(cfg,separators=(",",":"))+"\n").encode()).hexdigest()
        report={"layout":digest}
        verify_layout(cfg,report)
        for field in ("pairs","alphabet","syllables"):
            bad=copy.deepcopy(cfg)
            bad[field][-1],bad[field][-2]=bad[field][-2],bad[field][-1]
            with self.assertRaises(ValueError):
                verify_layout(bad,report)


if __name__=="__main__":
    torch.set_num_threads(2)
    unittest.main()
