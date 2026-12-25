"""Build one immutable Colab input and a matching, output-free notebook.

Only prepared text IDs, an earlier Reader checkpoint and two fixed training
programs are eligible. No editor text, evaluation fixtures or profiles.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import zipfile

from export import checkpoint, verify_layout

SCRIPTS = Path(__file__).resolve().parent
LIMITS = {"tokens.u16": 240_000_000, "layout.json": 1_000_000, "best.npz": 9_000_000,
          "baizhi_train.py": 100_000, "train_context.py": 100_000}


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def prepare(previous, base, data, out):
    report, _ = checkpoint(previous, "best")
    before = json.loads(base.read_text(encoding="utf-8"))
    verify_layout(before, report)
    if report["smoke"] or report["best"] < 1:
        raise ValueError("Expected a completed first pass")
    cfg = json.loads((data/"layout.json").read_bytes())
    if (cfg["lexicon"] != before["lexicon"] or cfg["syllables"] != before["syllables"]
            or any(c and c!=n for c,n in zip(before["alphabet"], cfg["alphabet"], strict=True))
            or cfg["pairs"][:len(before["pairs"])] != before["pairs"]):
        raise ValueError("Changed R1 inventory")
    if cfg["sha256"] != digest(data/"tokens.u16"):
        raise ValueError("Invalid R2 training data")
    names = [g["p"] for g in cfg["groups"]]
    if (names[:len(before["groups"])] != [g["p"] for g in before["groups"]]
            or names[len(before["groups"]):] != [
                "chat/dialogs.tsv", "chat/train.txt", "commerce/dialogs.tsv",
                "commerce/train.txt", "instruct/train.txt"]):
        raise ValueError("Expected only the five approved training files after R1")
    out.mkdir(exist_ok=True, parents=True)
    target = out/"BaiZhi-R2-input.zip"
    with zipfile.ZipFile(previous) as z, zipfile.ZipFile(target,"w") as bundle:
        for name, limit in LIMITS.items():
            entry = zipfile.ZipInfo(name)
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.create_system = 3
            entry.external_attr = 0o600 << 16
            with bundle.open(entry,"w") as stream:
                if name=="best.npz":
                    stream.write(z.read(name))
                else:
                    src = (SCRIPTS if name.endswith(".py") else data)/name
                    if not 0 < src.stat().st_size <= limit:
                        raise ValueError(name)
                    with src.open("rb") as f:
                        shutil.copyfileobj(f,stream,length=2**20)
    return target


def notebook(content_hash, filename):
    intro = """# 白纸输入法 · 成句与续篇

训练只用固定版本的公开语料、字音编号和第一轮权重。当前输入来自拼音，前文来自同一对话内已经说过的内容，最多保留 500 个汉字。训练不挂载云端硬盘，不访问个人词库和用户输入记录。

选择 GPU 后，在「文件」中上传本次生成的 `BaiZhi-R2-input.zip`。运行第二个代码单元核对文件，再运行训练。每轮会保存当前最佳权重。结束后下载结果并断开运行时。

日志中的命中率按单字计算，只用于观察训练过程。实际输入体验由 Windows 和 Android 共用的解码器另行测试。"""
    device = """from pathlib import Path
import hashlib, json, sys, zipfile
import torch
from google.colab import files
assert torch.cuda.is_available(), "请在运行时设置中选择 GPU"
print("BZR2 GPU", torch.cuda.get_device_name(), torch.__version__,
      round(torch.cuda.get_device_properties(0).total_memory / 2**30, 1), "GiB")"""
    unpack = f"""root = Path("/content/bz-data")
root.mkdir(exist_ok=True)
archive = Path("/content/BaiZhi-R2-input.zip")
expected = "{content_hash}"
limits = {LIMITS!r}
with archive.open("rb") as stream:
    assert hashlib.file_digest(stream, "sha256").hexdigest() == expected, "请确认上传完成且为同一批文件"
with zipfile.ZipFile(archive) as z:
    assert sorted(z.namelist()) == sorted(limits)
    for item in z.infolist():
        assert 0 < item.file_size <= limits[item.filename]
        (root/item.filename).write_bytes(z.read(item))
cfg = json.loads((root/"layout.json").read_bytes())
with (root/"tokens.u16").open("rb") as stream:
    assert hashlib.file_digest(stream, "sha256").hexdigest() == cfg["sha256"]
sys.path.insert(0, str(root))
sys.modules.pop("baizhi_train", None)
print("BZR2 DATA", cfg["sha256"], sum(g["records"] for g in cfg["groups"]))"""
    run = ("%run /content/bz-data/train_context.py --data /content/bz-data --out /content/bz-r2 "
           "--start /content/bz-data/best.npz --epochs 12 --gru-epochs 7 --seed 1766 --device cuda")
    download = 'files.download("/content/bz-r2/BaiZhi-r2.zip")'
    cells=[]
    for name, source in zip(("intro","device","validate","train","save"),
                            (intro,device,unpack,run,download)):
        kind="markdown" if name=="intro" else "code"
        cell=dict(cell_type=kind,metadata={"id":"bzr2_"+name}, source=source.splitlines(True))
        if kind=="code":
            cell.update(execution_count=None, outputs=[])
        cells.append(cell)
    cfg = dict(cells=cells,metadata={"accelerator":"GPU","colab":{"gpuType":"A100","provenance":[]},
               "kernelspec":{"display_name":"Python 3","name":"python3"},"language_info":{"name":"python"}},
               nbformat=4,nbformat_minor=0)
    filename.write_bytes((json.dumps(cfg,indent=1,ensure_ascii=False)+"\n").encode())


if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--root",type=Path,default=Path("build/colab-093"))
    args=parser.parse_args()
    root=args.root
    artifact=prepare(root/"r1/BaiZhi-r1.zip",root/"data/layout.json",root/"r2/data",root/"r2")
    sha=digest(artifact)
    notebook(sha,root/"r2/BaiZhi-Context.ipynb")
    print(artifact,artifact.stat().st_size,sha)
