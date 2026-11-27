#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tests="$root/tests"
lua5.4 "$tests/fsa_codec.lua" "$tests/fsa_codec.lua"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${ASEPRITE:-$HOME/.local/bin/aseprite}" --batch \
  --script-param "extension=$root" \
  --script-param "input=$tmp/input.fsa" \
  --script-param "exact=$tmp/exact.fsa" \
  --script-param "edited=$tmp/edited.fsa" \
  --script-param "rejected=$tmp/rejected.fsa" \
  --script-param "ase=$tmp/roundtrip.ase" \
  --script-param "fixture=1" \
  --script "$tests/aseprite_smoke.lua"
if [ -n "${SS_FSA_TEST_FILE:-}" ]; then
  "${ASEPRITE:-$HOME/.local/bin/aseprite}" --batch \
    --script-param "extension=$root" \
    --script-param "input=$SS_FSA_TEST_FILE" \
    --script-param "exact=$tmp/retail-exact.fsa" \
    --script-param "edited=$tmp/retail-edited.fsa" \
    --script-param "rejected=$tmp/retail-rejected.fsa" \
    --script-param "ase=$tmp/retail-roundtrip.ase" \
    --script-param "fixture=0" \
    --script "$tests/aseprite_smoke.lua"
fi
