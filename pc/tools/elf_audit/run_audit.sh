#!/bin/sh
# Regenerates the PS3 EBOOT vs PC host parity inventory (see pc/docs/ps3-parity.md).
# Usage: pc/tools/elf_audit/run_audit.sh [WORKDIR]   (run from the repository root)
# Requires python3, llvm-objdump (PPC64 support), and built pc/build/{gm_run,psarc_extract}.
set -eu
USRDIR=gamedata/NPUA80543/USRDIR
WORK=${1:-/tmp/ss_elfaudit}
TOOLS=pc/tools/elf_audit
mkdir -p "$WORK/out"

[ -d "$WORK/ext" ] || pc/build/psarc_extract "$USRDIR/game_data.psarc" "$WORK/ext"
[ -d "$WORK/extp" ] || pc/build/psarc_extract "$USRDIR/patch_data001.psarc" "$WORK/extp"

[ -f "$WORK/eboot.ann" ] || python3 "$TOOLS/disasm.py" "$USRDIR/EBOOT.elf" "$WORK/eboot.ann"
python3 "$TOOLS/bindings.py" "$USRDIR/EBOOT.elf" "$WORK/eboot.ann" "$WORK/elf_tables.json"
python3 "$TOOLS/constants.py" "$WORK/eboot.ann" "$WORK/elf_consts.json"
python3 "$TOOLS/floats.py" "$USRDIR/EBOOT.elf" "$WORK/eboot.ann" "$WORK/floats.json"
rm -f "$WORK/host_api.json"
if ! pc/build/gm_run --dump-api "$WORK/host_api.json" || [ ! -s "$WORK/host_api.json" ]; then
    echo "run_audit.sh: gm_run --dump-api failed; rebuild with 'make -C pc gm_run'" >&2
    exit 1
fi
python3 "$TOOLS/audit.py" "$WORK/elf_tables.json" "$WORK/elf_consts.json" "$WORK/host_api.json" \
    pc/src/gm_run.cpp "$WORK/out" "$WORK/ext" "$WORK/extp"
echo "Outputs in $WORK/out (diff.md, diff.json, elf_api.json, host_bindings.json, script_usage.json)"
