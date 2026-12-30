#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The MPC Sample package, offline: sh tests/mpc-sample/run.sh <zip>. Unzips it as the card, stages it as each host does,
# and runs the ARM library (QEMU on an x86 machine):
#   Melodee: the plugin's files copied, its folders with no library a link to the card
#   SXL:     every folder made anew in RAM, plugin.json and the library written there (the card is noexec),
#            every other file a link to the card
set -eu
ZIP=$(realpath "$1"); cd "$(dirname "$0")/../.."
CC=${CC_ARM64:-aarch64-linux-gnu-gcc}; RUN=${RUN_ARM64-qemu-aarch64-static -L /usr/aarch64-linux-gnu}
F="Twisted Genetics - VST - Crafty Synth"; SO=craftysynth-arm64.so
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
$CC -O1 -Wall tests/mpc-sample/host.c -ldl -lm -o "$W/host"
python3 - "$ZIP" "$F" <<'PY'
import json, sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); f = sys.argv[2]; names = set(z.namelist())
assert {n.split("/")[0] for n in names} == {f}, "the zip must hold the one folder"
m = json.loads(z.read(f + "/plugin.json"))
# what SXL alpha.0.1.0 asks of plugin.json
assert m["format"] == "vst2" and m["kind"] == "instrument" and len(m["uid"]) == 4 and m["numOutputs"] == 2 and m["numInputs"] <= 2
assert 0 < len(m["name"]) < 128 and len(m["manufacturer"]) < 128 and len(m["version"]) < 64
assert f"{f}/{m['file64']}" in names and "file32" not in m
assert z.getinfo(f + "/SXL Skin/TUI.json").file_size <= 2 << 20 and z.getinfo(f + "/Plugin Skins/TUI.json").file_size <= 1 << 20
for n in ("SXL Skin/TUI.json", "Plugin Skins/TUI.json", "sample-pages.json", "data/README.txt", "data/Wavetables/README.txt"):
    assert f"{f}/{n}" in names, n
print("ok   plugin.json and the folder are complete")
PY
unpack() { mkdir -p "$W/$1/card"; python3 -m zipfile -e "$ZIP" "$W/$1/card"; P="$W/$1/card/$F"; H=$1; N=0; }
stage() {   # a fresh copy in RAM, as after switching on
    N=$((N + 1)); R="$W/$H/ram$N"; mkdir -p "$R"
    if [ "$H" = sxl ]; then
        (cd "$P" && find . -type d) | while read -r d; do mkdir -p "$R/$d"; done
        (cd "$P" && find . -type f ! -name plugin.json ! -name $SO) | while read -r p; do ln -s "$P/$p" "$R/$p"; done
        cp "$P/plugin.json" "$P/$SO" "$R/"
    else
        for p in "$P"/*; do if [ -d "$p" ]; then ln -s "$p" "$R/"; else cp "$p" "$R/"; fi; done
    fi
}
for H in melodee sxl; do
    unpack $H
    stage; $RUN "$W/host" "$R/$SO" names > "$W/names"
    if [ $H = melodee ]; then
        python3 - "$R/sample-pages.json" "$W/names" <<'PY'
import json, sys
have = set(open(sys.argv[2]).read().split("\n"))
f = json.load(open(sys.argv[1])); used = 0
for p in f["pages"]:
    pic = p.get("picture", {})
    parts = [y for k, v in pic.items() if k != "kind" for y in (v if isinstance(v, list) else [v])]
    for n in [x["name"] for x in p["params"]] + parts:
        used += 1
        assert n in have, f"page {p['name']}: the plugin has no {n!r}"
print(f"ok   {len(f['pages'])} Melodee pages, {used} names, all the plugin's own")
PY
        stage; $RUN "$W/host" "$R/$SO" run
    fi
    stage; A=$($RUN "$W/host" "$R/$SO" save)
    stage; B=$($RUN "$W/host" "$R/$SO" load)
    [ "$A" = "$B" ] || { echo "FAIL $H: a saved preset is lost with the RAM copy: saved '$A', loaded '$B'"; exit 1; }
    echo "ok   $H: a saved user preset survives switching off ($A)"
    python3 -c "
import struct, sys, wave
w = wave.open(sys.argv[1], 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
w.writeframes(b''.join(struct.pack('<h', int((i % 2048) / 1024 * 20000 - 20000)) for i in range(2048 * 8))); w.close()" "$P/data/Wavetables/Test Saw.wav"
    stage; $RUN "$W/host" "$R/$SO" wave
done
echo "MPC Sample package: all ok"
