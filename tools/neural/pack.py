"""Bundle only the prepared public-corpus data, never profiles or raw rows."""
import hashlib
import json
from pathlib import Path
import sys
import zipfile

root = Path(sys.argv[1] if len(sys.argv) > 1 else "build/colab-093/data")
output = root.parent / "BaiZhi-speech.zip"
with zipfile.ZipFile(output, 'w') as pack:
    for name in ("layout.json", "tokens.u16"):
        data = (root / name).read_bytes()
        if name == "layout.json":
            layout = json.loads(data)
        elif hashlib.sha256(data).hexdigest() != layout["sha256"]:
            raise ValueError("Rebuild the training inputs first.")
        entry = zipfile.ZipInfo(name)
        pack.writestr(entry, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=5)
print(output, output.stat().st_size, hashlib.sha256(output.read_bytes()).hexdigest())
