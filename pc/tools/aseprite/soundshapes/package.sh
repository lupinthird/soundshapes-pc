#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output=${1:-"$root/soundshapes-assets.aseprite-extension"}
python3 - "$root" "$output" <<'PY'
from pathlib import Path
import sys
import zipfile

root, output = Path(sys.argv[1]), Path(sys.argv[2])
output.parent.mkdir(parents=True, exist_ok=True)
temporary = output.with_name(output.name + ".tmp")
try:
    with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as package:
        for name in ("package.json", "plugin.lua", "fsa.lua"):
            package.write(root / name, name)
    temporary.replace(output)
except Exception:
    temporary.unlink(missing_ok=True)
    raise
print(f"wrote {output}")
PY
