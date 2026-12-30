#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Crafty Synth: a folder of MPC SXL presets (.sxlpreset, made with the MPC Sample version) -> presets/library2.bin
(their 128-byte patches) and presets/library2.txt (each one's kind and its file name, one a line), in name order: a kind's
presets together ("808 ANVIL": kind 808).

    python3 presets/import_sxl.py "<folder of .sxlpreset files>"

The file keeps the plugin's state: "CRS1", the preset (4 hex), dirty (2), then the patch (256 hex), as the MPC versions
write it (ports/mpc/cr_mpc.c). Copyright (C) 2026 Jamie (TwistedGenetics)."""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
files = sorted(Path(sys.argv[1]).glob("*.sxlpreset"), key=lambda f: f.stem)
pats, lines = [], []
for f in files:
    m = re.search(rb"CRS1([0-9a-fA-F]{262})", f.read_bytes())
    assert m, f"{f.name}: no Crafty Synth state"
    p = bytes.fromhex(m.group(1).decode())[3:]
    assert len(p) == 128 and p[109] == 0xC5 and p[110] == 2 and p[0], f"{f.name}: not a patch"
    words = f.stem.split()
    assert len(words) >= 2, f.name
    pats.append(p)
    lines.append(f"{' '.join(words[:-1])}\t{f.stem}")
assert len(set(pats)) == len(pats), "two presets alike"
(HERE / "library2.bin").write_bytes(b"".join(pats))
(HERE / "library2.txt").write_text("\n".join(lines) + "\n")
print(f"{len(pats)} presets, {len(set(l.split(chr(9))[0] for l in lines))} kinds")
