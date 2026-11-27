#!/bin/sh
set -eu

cd "$(dirname "$0")/../../.."
test -x build/ss_assets || {
  echo "build/ss_assets is missing; run make -C pc ss_assets first" >&2
  exit 1
}

archive=../gamedata/NPUA80543/USRDIR/game_data.psarc
test -f "$archive" || {
  echo "retail archive not found: $archive" >&2
  exit 1
}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

./build/ss_assets fsa roundtrip --all --quiet

fsa=Platformer/EntityPacks/Asteroid1/Asteroid01.fsa
./build/ss_assets psarc extract "$archive" "$tmp/source" --prefix "$fsa" >/dev/null
source="$tmp/source/$fsa"
./build/ss_assets fsa export "$source" "$tmp/frames" >/dev/null
./build/ss_assets fsa import "$tmp/frames" "$tmp/rebuilt.fsa" >/dev/null
cmp "$source" "$tmp/rebuilt.fsa"

vag=$(./build/ss_assets psarc list "$archive" | sed -n '/[.]vag$/ {p;q;}')
test -n "$vag" || {
  echo "no retail VAG file found" >&2
  exit 1
}
./build/ss_assets audio decode "$vag" "$tmp/audio-a.wav" >/dev/null
./build/ss_assets audio decode "$vag" "$tmp/audio-b.wav" >/dev/null
cmp "$tmp/audio-a.wav" "$tmp/audio-b.wav"

./build/ss_assets level unpack Platformer/levels/campaignTutorial.json.z "$tmp/level-a.json" >/dev/null
./build/ss_assets level pack "$tmp/level-a.json" "$tmp/level.json.z" >/dev/null
./build/ss_assets level unpack "$tmp/level.json.z" "$tmp/level-b.json" >/dev/null
cmp "$tmp/level-a.json" "$tmp/level-b.json"

./build/ss_assets psarc extract "$archive" "$tmp/subset" --prefix Platformer/extFont >/dev/null
./build/ss_assets psarc pack "$tmp/subset" "$tmp/subset.psarc" >/dev/null
test -s "$tmp/subset.psarc"
echo "ss_assets round-trip checks: PASS"
