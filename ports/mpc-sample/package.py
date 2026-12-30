#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Crafty Synth for the Akai MPC Sample: one plugin folder for the MPC SXL mod (mpcsxl.com) and the Melodee firmware
(github.com/keremimo/melodee-sample).

    python3 ports/mpc-sample/package.py <the -mpc.zip official.py made> -o <zip to write> [--so <aarch64 library>]
    python3 ports/mpc-sample/package.py --pages <file>        only the page file

The MPC package (plugin.json, the skin, the 64-bit library), less the 32-bit library, plus:
 * sample-pages.json: the parameters in rows of three for K1-K3, for Melodee.
 * SXL Skin/: the MPC skin, its TUI.json without white space (SXL refuses one over 2 MB; the MPC's is 4), which SXL draws.
 * Plugin Skins/TUI.json: only SXL's knob pages (sxl_pages()).
 * data/ with its README.txt, and data/Wavetables. Both hosts run a plugin from a folder in RAM. Melodee links the
   folders it finds on the card; SXL makes the folders and links each file, so the engine follows README.txt's link to
   the card (card_dir() in ports/mpc/cr_mpc.c). Without them, user presets are lost at power-off.
SXL reads plugin.json strictly: name, manufacturer, version, format "vst2", kind, uid, file64, at most 2 inputs and
exactly 2 outputs.
Copyright (C) 2026 Jamie (TwistedGenetics)."""
import argparse
import json
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FOLDER = "Twisted Genetics - VST - Crafty Synth"

# page: (name, [(key in ports/mpc/params.json, its card's label)...], picture). Rows of three: K1, K2, K3.
ENV = lambda p: {"kind": "envelope", "attack": p + "a", "decay": p + "d", "sustain": p + "s", "release": p + "r"}
FILTER = {"kind": "filter", "cutoff": "cut", "resonance": "res"}
VALUE = lambda *k: {"kind": "value", "params": list(k)}
PAGES = [
    ("MAIN", [("cut", "CUTOFF"), ("res", "RESO"), ("fegamt", "FILT EG"),
              ("w1pos", "WAVE 1"), ("w2pos", "WAVE 2"), ("mix", "OSC MIX"),
              ("omamt", "OSC MOD"), ("spread", "SPREAD"), ("vol", "VOLUME")], FILTER),
    ("OSC A", [("w1bank", "BANK"), ("w1pos", "WAVE"), ("mix", "OSC MIX"),
               ("ommode", "MOD TYPE"), ("omamt", "OSC MOD"), ("spread", "SPREAD"),
               ("oct", "OCTAVE"), ("glide", "GLIDE"), ("voices", "VOICES")], VALUE("w1bank", "w1pos")),
    ("OSC B", [("w2bank", "BANK"), ("w2pos", "WAVE"), ("mix", "OSC MIX"),
               ("bmode", "B TYPE"), ("bamt", "B MOD"), ("tune", "TUNE"),
               ("fine", "FINE")], VALUE("w2bank", "w2pos")),
    ("SUB", [("sublvl", "LEVEL"), ("suboct", "OCTAVE"), ("subwave", "WAVE")], {"kind": "scope"}),
    ("FILTER", [("cut", "CUTOFF"), ("res", "RESO"), ("ftype", "TYPE"),
                ("morph", "MORPH"), ("fegamt", "FILT EG"), ("dist", "DISTORT")], FILTER),
    ("FILTER EG", [("fa", "ATTACK"), ("fd", "DECAY"), ("fs", "SUSTAIN"),
                   ("fr", "RELEASE"), ("fegamt", "AMOUNT")], ENV("f")),
    ("AMP EG", [("aa", "ATTACK"), ("ad", "DECAY"), ("as", "SUSTAIN"),
                ("ar", "RELEASE"), ("aegamt", "AMOUNT"), ("vol", "VOLUME")], ENV("a")),
    ("MOD EG", [("ma", "ATTACK"), ("md", "DECAY"), ("ms", "SUSTAIN"),
                ("mr", "RELEASE"), ("dst2", "DEST"), ("dep2", "DEPTH")], ENV("m")),
    ("LFO 1", [("l1rate", "RATE"), ("l1shape", "SHAPE"), ("l1sync", "SYNC"),
               ("l1mode", "MODE"), ("dst0", "DEST"), ("dep0", "DEPTH")], VALUE("l1rate", "l1shape", "dst0")),
    ("LFO 2", [("l2rate", "RATE"), ("l2shape", "SHAPE"), ("l2sync", "SYNC"),
               ("l2mode", "MODE"), ("dst1", "DEST"), ("dep1", "DEPTH")], VALUE("l2rate", "l2shape", "dst1")),
    ("MATRIX", [("dst3", "NOTE TO"), ("dep3", "DEPTH"), ("dst4", "VELO TO"),
                ("dep4", "DEPTH"), ("dst5", "WHEEL TO"), ("dep5", "DEPTH"),
                ("dst6", "EXPR TO"), ("dep6", "DEPTH"), ("dst7", "TOUCH TO"),
                ("dep7", "DEPTH")], None),
    ("REVERB", [("vmix", "MIX"), ("vsize", "SIZE"), ("vdecay", "DECAY"),
                ("vmode", "MODE"), ("vwarp", "WARP"), ("vdens", "DENSITY"),
                ("vmod", "MOD")], VALUE("vmode", "vmix", "vdecay")),
    ("DELAY", [("dmix", "MIX"), ("dtime", "TIME"), ("dfb", "FEEDBACK"),
               ("dsync", "SYNC")], VALUE("dmix", "dtime", "dfb")),
    ("CHORUS PHASE", [("chmix", "CHORUS"), ("chrate", "CH RATE"), ("phmix", "PHASER"),
                      ("phrate", "PH RATE")], None),
    ("CRUSH", [("era", "ERA"), ("crush", "CRUSH"), ("ott", "OTT"), ("dist", "DISTORT")], VALUE("era", "crush", "ott")),
    ("ARP", [("arp", "ARP"), ("arprate", "RATE"), ("tempo", "TEMPO")], VALUE("arp", "arprate")),
    # a file is picked a step at a time: a pot over a list of up to 4,000 places can't land on one
    ("MY WAVES A", [("w1wt", "TABLE"), ("w1wt_prev", "BACK"), ("w1wt_next", "NEXT")], VALUE("w1wt")),
    ("MY WAVES B", [("w2wt", "TABLE"), ("w2wt_prev", "BACK"), ("w2wt_next", "NEXT")], VALUE("w2wt")),
    ("PRESET", [("pbank", "BANK"), ("pslot", "SLOT"), ("random", "RANDOM"),
                ("rkeep", "RND TABLE"), ("rdepth", "RND DEPTH"), ("sslot", "SAVE TO"),
                ("ssave", "SAVE")], VALUE("preset")),
]
# parameters that belong to the MPC skin alone (its pictures, pop-up lists) or are here another way
SXL_SKIN_MAX = 2 * 1024 * 1024                  # its renderer reads no larger TUI.json
SKIN_ONLY = ("w1shown", "w2shown", "w1list", "w2list", "table1", "table2")
SKIN_ONLY_PREFIX = ("w1row_", "w2row_", "w1c_", "w2c_")


def pages():
    params = json.loads((REPO / "ports/mpc/params.json").read_text())["params"]
    name = {p["key"]: p["name"] for p in params}
    if len(set(name.values())) != len(name):
        sys.exit("package: two parameters share a name, and the page file goes by names")
    seen, out = {"preset"}, []
    for title, rows, picture in PAGES:
        for key, label in rows:
            if key not in name:
                sys.exit(f"package: page {title}: no parameter {key}")
            if len(label) > 9:
                sys.exit(f"package: page {title}: {label} is too long for a card")
            seen.add(key)
        page = {"name": title, "params": [{"name": name[k], "label": lab} for k, lab in rows]}
        if picture:
            page["picture"] = {k: v if k == "kind" else [name[x] for x in v] if isinstance(v, list) else name[v]
                               for k, v in picture.items()}
        out.append(page)
    left = [k for k in name if k not in seen and k not in SKIN_ONLY and not k.startswith(SKIN_ONLY_PREFIX)]
    if left:
        sys.exit("package: on no MPC Sample page: " + ", ".join(left))
    return {"sample-pages": 1, "plugin": {"vst2": "CrSy", "name": "Crafty Synth", "vendor": "Twisted Genetics"},
            "pages": out}


def sxl_pages():
    """SXL's knob pages (alpha.0.1.0 reads them from Plugin Skins/TUI.json): it walks the JSON, and each "value":
    "Parameter N" inside an object with a "tabName" goes on that tab, once, in N's order, three to a page. What is on no
    tab goes on "Controls" pages at the end. The names are put on the tab of their own page, not MAIN's copy."""
    params = json.loads((REPO / "ports/mpc/params.json").read_text())["params"]
    index = {p["key"]: i for i, p in enumerate(params)}
    placed, tabs = set(), []
    pages = []                                  # the matrix a source a page: SXL would sort its depths before its dests
    for title, rows, _ in PAGES:
        if title == "MATRIX":
            pages += [(f"MTX {src}", [(f"dst{i}", ""), (f"dep{i}", "")])
                      for i, src in ((3, "NOTE"), (4, "VELOCITY"), (5, "WHEEL"), (6, "EXPRESSION"), (7, "TOUCH"))]
        elif title != "MAIN":
            pages.append((title, rows))
    for title, rows in pages:
        keys = [k for k, _ in rows if k not in placed]
        placed.update(keys)
        if keys:
            tabs.append({"tabName": title, "controls": [{"value": f"Parameter {index[k]}"} for k in sorted(keys, key=index.get)]})
    return {"pageData": {"tabs": tabs}}


INSTALL = """Crafty Synth {v} for the Akai MPC Sample
For MPC SXL (mpcsxl.com) or the Melodee firmware. Akai's own firmware takes effect plugins only.

MPC SXL
1. Put the microSD card in your computer (or use SD Card Access on the MPC).
2. Copy the folder "{folder}"
   into SXL/VST2 Plugins on the card. Make the "VST2 Plugins" folder if it isn't there.
   plugin.json must end up at SXL/VST2 Plugins/{folder}/plugin.json
3. Eject the card safely, start SXL, and choose Crafty Synth in the instrument selector of a track.
Hold CHOP and press B1 to switch between the drawn screen and the plain list of controls.

MELODEE
Copy the same folder into Melodee/Plugins, then choose it with a track's PLUGIN engine.

PRESETS (on the PRESET page: BANK, then SLOT)
1-8 factory, U1-U16 yours, then the library: B1-B16 bass, S1-S16 stabs and keys, P1-P16 pads and atmospheres,
L1-L16 leads, sequences and FX. Bank 16 of each has 5 presets.

YOUR OWN SOUNDS (they live in the plugin's "data" folder, so keep it)
* User presets: "data/Crafty Synth.user", the same file as the Mac plugin's.
  To save one: on the PRESET page pick a slot with SAVE TO, then use SAVE.
* Wavetables: put WAVs in "data/Wavetables".
Don't delete "data/README.txt": the plugin uses it to find this folder on the card.

UPDATE
Copy your "data" folder somewhere safe, replace the plugin's folder, then put "data" back.
"""
DATA = """Crafty Synth keeps your user presets here ("Crafty Synth.user", the same file as the Mac plugin's).
Keep this folder when you update. Don't delete this file: the plugin uses it to find this folder on the card.
"""
WAVES = "Put your WAVs here (Serum and Vital tables, single cycles; sub-folders are fine).\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mpc", nargs="?")
    ap.add_argument("-o", "--out")
    ap.add_argument("--so", help="the 64-bit library to use in place of the package's")
    ap.add_argument("--pages")
    a = ap.parse_args()
    text = json.dumps(pages(), indent=1) + "\n"
    if len(text) > 64 * 1024:
        sys.exit("package: the page file is over the format's 64 KB")
    if a.pages:
        Path(a.pages).write_text(text)
        return
    if not a.mpc or not a.out:
        ap.error("the MPC package and -o, or --pages")
    v = (REPO / "VERSION").read_text().strip()
    src = zipfile.ZipFile(a.mpc)
    man = json.loads(src.read(f"{FOLDER}/plugin.json"))
    lib = Path(a.so).read_bytes() if a.so else src.read(f"{FOLDER}/{man['file64']}")
    if lib[:5] != b"\x7fELF\x02" or int.from_bytes(lib[18:20], "little") != 183:
        sys.exit("package: not a 64-bit ARM library")
    skip = {f"{FOLDER}/{man.pop('file32')}", f"{FOLDER}/{man['file64']}", f"{FOLDER}/plugin.json"}
    man["version"] = f"{v}.0"
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        # in the folder, so that the zip has one item: macOS unzips two or more into a folder of the zip's name, and SXL
        # looks for plugin.json one level down only
        z.writestr(f"{FOLDER}/INSTALL.txt", INSTALL.format(v=v, folder=FOLDER))
        for n in src.namelist():
            if not n.startswith(FOLDER + "/") or n.endswith("/") or n.startswith(FOLDER + "/data/") or n in skip:
                continue
            data = src.read(n)
            if n == f"{FOLDER}/Plugin Skins/Q-Links.json":
                continue
            if n == f"{FOLDER}/Plugin Skins/TUI.json":
                data = json.dumps(json.loads(data), separators=(",", ":"), ensure_ascii=False).encode()
                if len(data) > SXL_SKIN_MAX:
                    sys.exit(f"package: the skin is {len(data)} bytes; SXL draws none over {SXL_SKIN_MAX}")
            z.writestr(n.replace("/Plugin Skins/", "/SXL Skin/"), data)
        z.writestr(f"{FOLDER}/Plugin Skins/TUI.json", json.dumps(sxl_pages(), indent=1) + "\n")
        z.writestr(f"{FOLDER}/plugin.json", json.dumps(man, indent=2) + "\n")
        z.writestr(f"{FOLDER}/{man['file64']}", lib)
        z.writestr(f"{FOLDER}/sample-pages.json", text)
        z.writestr(f"{FOLDER}/LICENSE", (REPO / "LICENSE").read_bytes())
        z.writestr(f"{FOLDER}/data/README.txt", DATA)
        z.writestr(f"{FOLDER}/data/Wavetables/README.txt", WAVES)
    print(f"package: {out} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
