# SPDX-License-Identifier: AGPL-3.0-only
"""Package only the built-in, manifest-listed files, never local models."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED, ZipInfo
import json
import subprocess
import tempfile

root = Path(__file__).resolve().parent
dist = root / "dist"
dist.mkdir(exist_ok=True)
assets = []


def archive(name, files):
    output = dist / name
    with ZipFile(output, "w") as z:
        for entry, source in sorted(files.items()):
            info = ZipInfo(entry, date_time=(2026, 1, 1, 0, 0, 0))
            info.external_attr = (0o100755 if entry.endswith(".exe") else 0o100644) << 16
            z.writestr(info, source.read_bytes(), compress_type=ZIP_DEFLATED)
    assets.append(output)


for minor in (5, 4):
    version = f"5.{minor}"
    model = f"v5_{minor}_001"
    directory = root / "out" / "Engines" / version
    binary = directory / f"Stellar Tide Engine {version}.exe"
    names = [binary.name, "slide4.db", "README.md", "README.en.md", "NOTICE.md", "licenses/AGPL-3.0-only.txt",
             "licenses/Apache-2.0.txt", "licenses/nlohmann-json-MIT.txt"]
    for line in (root / "weights/SHA256SUMS").read_text().splitlines():
        digest, path = line.split("  ")
        if not path.startswith(model + "/"):
            continue
        entry = f"Models/{path}"
        if sha256((directory / entry).read_bytes()).hexdigest() != digest:
            raise ValueError(f"Unexpected weight {path}")
        names.append(entry)
    assert len(names) == (36 if minor == 5 else 26)
    archive(f"Stellar-Tide-Engine-{version}-win-x64.zip",
            {f"Engines/{version}/{name}": directory / name for name in names})
    if minor == 5:
        with tempfile.TemporaryDirectory() as temp:
            dest = Path(temp) / "Stellar-Tide-5.5.stmodel"
            requests = [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "1.0"}},
                {"jsonrpc": "2.0", "id": 2, "method": "model.export", "params": {"modelId": model, "path": str(dest)}},
            ]
            messages = "".join(json.dumps(r) + "\n" for r in requests)
            data = subprocess.check_output([binary], input=messages, encoding="utf-8", timeout=45)
            assert json.loads(data.splitlines()[-1])["result"]["saved"]
            archive("Stellar-Tide-5.5-weights.zip", {dest.name: dest, "LICENSE": root / "weights/LICENSE",
                                                   "README.md": root / "weights/README.md",
                                                   "README.en.md": root / "weights/README.en.md"})
checks = "".join(f"{sha256(f.read_bytes()).hexdigest()}  {f.name}\n" for f in assets)
(dist / "SHA256SUMS").write_bytes(checks.encode("ascii"))
print(checks)
