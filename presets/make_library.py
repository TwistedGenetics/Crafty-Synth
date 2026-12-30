#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Crafty Synth: the 500-preset library, four user files of 125 (slots U1-1 .. U16-5; the last three stay empty).

    python3 presets/make_library.py <presets/render.c, built> <out folder>

Each kind of sound is a recipe (what a person would set, with the ranges it stays that sound in). Many are drawn, each is
played through the engine (render.c), the silent, thin, clipped and near-identical ones are dropped, and VOLUME is set so
that a set plays at one level. The seed is fixed: the same library every time. Copyright (C) 2026 Jamie (TwistedGenetics)."""
import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import gen_presets as g   # noqa: E402

R = random.Random(1992)
u, c = R.uniform, R.choice
i_ = lambda a, b: R.randint(a, b)
lg = lambda a, b: a * (b / a) ** R.random()
maybe = lambda p: R.random() < p
g.EXTRA.clear()

# LFO 1 in time (cycles a bar: 8, 6, 4, 3, 2, 1.5), in the middle of each step
SYNC = {"1/8": 108, "3/16": 100, "1/4": 92, "3/8": 84, "1/2": 76, "3/4": 68}
DLY = [36, 50, 50, 62]


def delay(k, a=18, b=42, fb=(0.25, 0.6)):
    k.update(DMIX=i_(a, b), DFB=u(*fb), DSYNC=127, DTIME=c(DLY))


def verb(k, modes, a=0.12, b=0.35):
    k.update(VMODE=c(modes), VMIX=u(a, b), VSIZE=i_(45, 115), VDECAY=u(0.3, 0.7))


def sub(k, a=40, b=75, two=0.1, waves=(0, 0, 0, 1)):
    k.update(SUBLVL=i_(a, b), SUBOCT=g.band_val(1 if maybe(two) else 0, 2), SUBWAVE=g.band_val(c(waves), 3))


def era(k, p=0.35, lo=0.1, hi=0.45):
    if maybe(p):
        k.update(ERA=c(["SP1200", "MPC60", "S950", "S1000", "AMIGA"]), CRUSH=u(lo, hi))


def wheel(k, dst="CUT", d=0.4):
    k["mod"].setdefault("MODW", (dst, d))


TONAL = ["ANALOGUE", "ANALOGUE", "DIGITAL1", "MATH", "POLYGON", "CURATED1", "FORMANT", "DIGITAL2", "CURATED2"]


def reese():
    k = dict(W1=u(4, 5), W2=u(3.6, 5), MIX=i_(45, 82), SPREAD=i_(18, 62), OCT=-1, CUT=lg(260, 2200), RES=i_(8, 55),
             AR=u(0.08, 0.3), FTYPE=c(["SVF", "LADDER", "SEM", "MS20", "STEINER"]), DIST=i_(0, 60), OTT=u(0, 0.5),
             GLIDE=c([64, 64, 72, 78]), FINE=u(-0.22, 0.22), mod={})
    if maybe(0.3):
        k.update(B2=c(["DIGITAL1", "CURATED2", "POLYGON", "MATH"]))
    if maybe(0.35):
        k.update(MODE=c(["MIN", "PM", "WSYNC", "LOFI"]), OMAMT=i_(15, 90))
    k["mod"]["LFO1"] = c([("CUT", u(0.08, 0.3)), ("W1", u(0.1, 0.5)), ("O2PITCH", u(0.008, 0.02)), ("MIX", u(0.15, 0.5))])
    k["L1"] = lg(0.08, 0.8)
    if maybe(0.5):
        k.update(CHMIX=u(0.15, 0.5), CHRATE=i_(8, 45))
    if maybe(0.35):
        k.update(PHMIX=u(0.2, 0.6), PHRATE=i_(4, 40))
    sub(k); wheel(k)
    return k


def subb():
    k = dict(W1=u(1, 2.2), W2=u(1, 3), MIX=i_(0, 45), OCT=-1, CUT=lg(250, 1800), RES=i_(0, 25), AD=lg(0.4, 2.5),
             AS=u(0.4, 1), AR=u(0.05, 0.25), DIST=i_(0, 55), GLIDE=c([64, 70, 78, 84]), FTYPE=c(["SVF", "LADDER", "SEM"]), mod={})
    if maybe(0.5):
        k["mod"]["MEG"] = ("PITCH", u(0.04, 0.2)); k.update(MD=u(0.04, 0.12), MS=0)
    if maybe(0.4):
        k.update(FEG=u(0.1, 0.35), FD=u(0.05, 0.3), FS=0)
    if maybe(0.3):
        k.update(MODE=c(["TFOLD", "SFOLD", "FM"]), OMAMT=i_(8, 40))
    sub(k, 20, 70, 0); era(k, 0.3, 0.05, 0.25); wheel(k, "DIST", 0.4)
    return k


def dread():
    donk = maybe(0.5)
    k = dict(B1=c(["CURATED2", "CURATED2", "ANALOGUE", "MATH", "POLYGON"]), W1=u(1, 3.5), W2=u(1, 3), MIX=i_(0, 55),
             TUNE=c([-12, 0, 12]), OCT=-1, CUT=lg(300, 2600), RES=i_(25, 80), FEG=u(0.2, 0.55), FD=u(0.06, 0.3),
             FS=u(0, 0.3), DIST=i_(10, 70), GLIDE=c([64, 70, 76]), AR=u(0.06, 0.2),
             FTYPE=c(["LADDER", "TB303", "SEM", "POLIVOKS", "MS20"]), mod={})
    if donk:
        k.update(AD=u(0.15, 0.45), AS=u(0, 0.12))
    else:
        k.update(AD=u(0.4, 1.4), AS=u(0.4, 0.9))
    if maybe(0.5):
        k["mod"]["MEG"] = c([("PITCH", u(0.05, 0.25)), ("OMAMT", u(0.3, 0.7))])
        k.update(MD=u(0.04, 0.2), MS=0, MODE=c(["FM", "TFOLD", "PM"]), OMAMT=i_(5, 35))
    k["mod"]["VELO"] = ("CUT", u(0.1, 0.3))
    sub(k, 30, 70); era(k, 0.4)
    return k


def roller():
    k = dict(W1=u(2.5, 5), W2=u(2.5, 5), MIX=i_(15, 80), TUNE=c([-12, 0, 0, 7]), OCT=-1, CUT=lg(140, 600), RES=i_(15, 65),
             FEG=u(0.25, 0.65), FA=c([0.001, 0.001, u(0.02, 0.08)]), FD=u(0.1, 0.45), FS=u(0, 0.3), AD=u(0.25, 1),
             AS=u(0.3, 0.9), AR=u(0.05, 0.16), DIST=i_(0, 60), OTT=u(0, 0.5), SPREAD=c([0, i_(5, 40)]),
             FTYPE=c(["LADDER", "SVF", "SEM", "STEINER", "TB303"]), GLIDE=c([64, 64, 70]), mod={"VELO": ("FEGAMT", u(0.1, 0.4))})
    if maybe(0.4):
        k["mod"]["LFO1"] = ("CUT", u(0.1, 0.35)); k.update(L1SYNC=127, L1RATE=SYNC[c(["1/4", "3/8", "1/2", "3/16"])])
    if maybe(0.3):
        k.update(B1=c(["DIGITAL1", "CURATED2", "POLYGON"]))
    sub(k); era(k, 0.3, 0.1, 0.3); wheel(k)
    return k


def neuro():
    k = dict(B1=c(["CURATED2", "DIGITAL1", "DIGITAL2", "FORMANT", "MATH", "ANALOGUE"]), W1=u(1.5, 5), W2=u(3, 5),
             MIX=i_(15, 75), MODE=c(["FM", "PM", "HSYNC", "SFOLD", "WSYNC", "RING", "VOCAL"]), OMAMT=i_(20, 95),
             BMODE=c(g.BMODES), BAMT=i_(0, 60), TUNE=c([-12, -5, 0, 7, 12]), OCT=-1, CUT=lg(250, 1800), RES=i_(30, 85),
             MORPH=i_(0, 127), FTYPE=c(["DUALPEAK", "FORMANT", "MS20", "POLIVOKS", "COMB", "PHASER", "SVF"]),
             DIST=i_(30, 95), OTT=u(0.3, 0.85), AR=u(0.06, 0.2), mod={})
    k["mod"]["LFO1"] = ("CUT", c([-1, 1]) * u(0.2, 0.55)); k.update(L1SYNC=127, L1RATE=SYNC[c(["1/8", "3/16", "1/4", "3/8", "1/2"])])
    k["L1SHAPE"] = g.band_val(c([0, 1, 1, 2]), 5)
    k["mod"]["LFO2"] = (c(["OMAMT", "MORPH", "W1", "RES"]), u(0.2, 0.6)); k["L2"] = lg(0.1, 2)
    if maybe(0.4):
        k.update(PHMIX=u(0.2, 0.6), PHRATE=i_(5, 50))
    sub(k, 45, 85, 0.1, (0, 0, 1, 2)); wheel(k, "OMAMT", 0.5)
    return k


def wobble():
    k = dict(W1=u(3.5, 5), W2=u(2.5, 5), MIX=i_(20, 80), SPREAD=i_(0, 45), OCT=-1, CUT=lg(130, 450), RES=i_(35, 90),
             DIST=i_(15, 75), OTT=u(0.1, 0.6), AR=u(0.06, 0.2), FTYPE=c(["LADDER", "SVF", "MS20", "FORMANT", "SEM", "POLIVOKS"]),
             MORPH=c([0, 0, i_(0, 100)]), L1SYNC=127, L1RATE=SYNC[c(list(SYNC))], L1SHAPE=g.band_val(c([0, 1, 1, 2, 3]), 5),
             mod={"LFO1": ("CUT", u(0.45, 0.85))})
    if maybe(0.4):
        k.update(B1=c(["FORMANT", "DIGITAL1", "CURATED2"]))
    if maybe(0.4):
        k.update(MODE=c(["FM", "HSYNC", "TFOLD"]), OMAMT=i_(10, 60))
    sub(k); wheel(k, "L1RATE", 0.4)
    return k


def acid():
    k = dict(W1=c([5, 5, 3.2, 4]), CUT=lg(200, 900), RES=i_(82, 116), FEG=u(0.35, 0.7), FD=u(0.1, 0.4), FS=u(0, 0.15),
             GLIDE=i_(66, 84), DIST=i_(20, 85), OCT=c([-1, -1, 0]), AR=u(0.05, 0.12), AD=u(0.2, 0.8), AS=u(0.3, 0.9),
             FTYPE=c(["TB303", "TB303", "LADDER", "MS20", "STEINER"]), mod={"VELO": ("FEGAMT", u(0.2, 0.5))})
    if maybe(0.4):
        delay(k, 10, 28)
    era(k, 0.25); wheel(k)
    return k


def boom():
    k = dict(W1=u(1, 1.6), OCT=-1, CUT=lg(1200, 6000), AD=u(0.8, 3), AS=c([0, 0, u(0, 0.3)]), AR=u(0.3, 1.2), MD=u(0.03, 0.14),
             MS=0, DIST=i_(5, 85), GLIDE=c([64, 72, 80]), mod={"MEG": ("PITCH", u(0.12, 0.4))}, SUBLVL=i_(0, 45))
    era(k, 0.7, 0.1, 0.4); wheel(k, "DIST", 0.4)
    return k


def metal():
    k = dict(W1=u(1, 2), W2=u(1, 5), MODE=c(["FM", "RING", "PM", "HSYNC"]), OMAMT=i_(25, 90), TUNE=c([-12, 0, 7, 12, 19]), OCT=-1,
             CUT=lg(500, 4000), RES=i_(5, 45), FEG=u(0.1, 0.4), FD=u(0.1, 0.4), FS=u(0, 0.4), DIST=i_(10, 60),
             AD=u(0.3, 1.2), AS=u(0.2, 0.8), AR=u(0.06, 0.2), MD=u(0.08, 0.5), MS=u(0, 0.3), mod={"MEG": ("OMAMT", u(0.2, 0.6))})
    sub(k, 35, 75); era(k); wheel(k, "OMAMT", 0.4)
    return k


def hoover():
    k = dict(B1=c(["CURATED2", "ANALOGUE", "ANALOGUE", "DIGITAL1"]), W1=u(3, 5), W2=u(3.5, 5), MIX=i_(30, 80),
             SHAPE=c(["OCT1M1", "OCT12", "OCTM12", "FIFTHOCT", "UNISON"]), CUT=lg(1800, 8000), RES=i_(5, 45),
             GLIDE=i_(76, 108), AR=u(0.15, 0.7), MD=u(0.12, 0.45), MS=0, L1=u(3, 6.5),
             CHMIX=u(0.3, 0.75), CHRATE=i_(20, 70), mod={"MEG": ("PITCH", c([-1, -1, 1]) * u(0.03, 0.15)),
             "LFO1": c([("W1", u(0.1, 0.4)), ("PITCH", u(0.004, 0.015)), ("O2PITCH", u(0.005, 0.02))])}, DIST=i_(0, 45))
    if k["SHAPE"] == "UNISON":
        k["SPREAD"] = i_(35, 62); del k["SHAPE"]
    verb(k, ["ROOM", "HALL"], 0.1, 0.3); era(k, 0.45); wheel(k)
    return k


CH = ["MINOR", "MINOR", "MINOR", "SUS4", "FIFTHS", "FIFTHOCT", "MAJ6", "MAJOR"]


def rave():
    k = dict(B1=c(["ANALOGUE", "ANALOGUE", "DIGITAL1", "CURATED1", "DIGITAL2"]), W1=u(3, 5), W2=u(3, 5), MIX=i_(0, 75),
             SHAPE=c(CH), CUT=lg(1200, 6000), RES=i_(10, 60), FEG=u(0.1, 0.45), FD=u(0.1, 0.4), FS=0, AD=u(0.2, 0.7), AS=0,
             AR=u(0.12, 0.4), DIST=i_(0, 45), FTYPE=c(["SVF", "LADDER", "SEM", "MS20"]), mod={"VELO": ("CUT", u(0.1, 0.3))})
    if maybe(0.6):
        delay(k)
    if maybe(0.35):
        k["mod"]["MEG"] = ("PITCH", u(-0.1, 0.1)); k.update(MD=u(0.04, 0.15), MS=0)
    verb(k, ["ROOM", "HALL", "ROOM"]); era(k, 0.65, 0.15, 0.5); wheel(k)
    return k


def dubc():
    k = dict(W1=u(3, 5), W2=u(3, 5), MIX=i_(0, 64), SHAPE=c(["MINOR", "MINOR", "SUS4", "MAJ6", "FIFTHS"]), CUT=lg(700, 2800),
             DIST=i_(10, 50), RES=i_(20, 70), FEG=u(0.1, 0.35), FD=u(0.1, 0.35), FS=0, AD=u(0.2, 0.6), AS=0, AR=u(0.1, 0.4), MORPH=i_(0, 70),
             FTYPE=c(["SVF", "SEM", "LADDER", "STEINER"]), mod={"LFO1": ("CUT", u(0.05, 0.25))}, L1=lg(0.05, 0.4))
    delay(k, 38, 62, (0.55, 0.8)); verb(k, ["DUB", "DUB", "HALL"], 0.2, 0.45); era(k, 0.4, 0.1, 0.35); wheel(k)
    if maybe(0.4):
        k.update(CHMIX=u(0.2, 0.5), CHRATE=i_(10, 40))
    return k


def tech():
    k = dict(B1=c(["DIGITAL2", "DIGITAL1", "MATH", "POLYGON", "CURATED1"]), W1=u(1, 5), W2=u(1, 5), MIX=i_(0, 64),
             SHAPE=c(["FIFTHOCT", "FIFTHS", "MINOR", "SUS4", "OCT12"]), CUT=lg(900, 4500), RES=i_(30, 80), FEG=u(0.2, 0.5),
             FD=u(0.06, 0.25), FS=0, AD=u(0.12, 0.4), AS=0, AR=u(0.08, 0.3), DIST=i_(0, 60),
             FTYPE=c(["MS20", "SVF", "TB303", "POLIVOKS", "COMB", "PHASER"]), MORPH=i_(0, 100), mod={"VELO": ("CUT", u(0.1, 0.35))})
    if maybe(0.5):
        k.update(MODE=c(["FM", "RING", "CRUSH", "PM"]), OMAMT=i_(10, 70))
    if maybe(0.6):
        delay(k)
    verb(k, ["ROOM", "ROOM", "HALL"]); era(k, 0.5); wheel(k)
    return k


def keys():
    k = dict(B1=c(["CURATED1", "CURATED1", "ANALOGUE", "DIGITAL1", "MATH"]), W1=u(1, 3.5), W2=u(1, 3), MIX=i_(0, 60),
             TUNE=c([0, 12, 12, 19]), CUT=lg(1500, 8000), RES=i_(0, 25), FEG=u(0.05, 0.3), FD=u(0.2, 0.8), FS=u(0, 0.3), AD=u(0.7, 2.6),
             AS=u(0, 0.2), AR=u(0.2, 0.8), MODE=c(["FM", "FM", "PM", "TFOLD"]), OMAMT=i_(4, 35), MD=u(0.15, 0.9), MS=0,
             mod={"MEG": ("OMAMT", u(0.1, 0.4)), "VELO": ("OMAMT", u(0.1, 0.35))}, CHMIX=u(0, 0.5), CHRATE=i_(15, 50))
    verb(k, ["ROOM", "HALL"]); era(k, 0.4, 0.1, 0.35); wheel(k, "L1DEP", 0.3)
    return k


def organ():
    k = dict(B1=c(["CURATED1", "ANALOGUE", "MATH", "POLYGON"]), W1=u(1, 3), W2=u(1, 3), MIX=i_(20, 80), TUNE=c([7, 12, 19, 24]),
             SHAPE=c(["OCT12", "FIFTHOCT", "FIFTHS", "OCT12"]), CUT=lg(1500, 9000), RES=i_(0, 30), AR=u(0.05, 0.2), AD=u(0.15, 0.8),
             AS=c([1, u(0, 0.9)]), CHMIX=u(0.2, 0.7), CHRATE=i_(30, 90), DIST=i_(0, 40), mod={"LFO1": ("W1", u(0, 0.15))}, L1=u(3, 7),
             SUBLVL=i_(0, 60))
    verb(k, ["ROOM", "HALL"], 0.08, 0.25); era(k, 0.4, 0.1, 0.35); wheel(k)
    return k


def bell():
    k = dict(B1=c(["ANALOGUE", "MATH", "CURATED1", "POLYGON"]), W1=u(1, 2.5), W2=u(1, 2.5), MIX=i_(0, 64), MODE=c(["FM", "RING", "PM"]),
             OMAMT=i_(20, 85), TUNE=c([7, 12, 17, 19, 24, 31]), CUT=lg(3000, 12000), AD=u(0.7, 3), AS=0, AR=u(0.6, 2.2),
             MD=u(0.3, 1.5), MS=0, mod={"MEG": ("OMAMT", u(0.15, 0.5)), "VELO": ("OMAMT", u(0.1, 0.35))}, OCT=c([0, 0, 1]))
    delay(k, 15, 40); verb(k, ["HALL", "HALO", "ABYSS"], 0.2, 0.5); era(k, 0.3, 0.05, 0.3); wheel(k, "OMAMT", 0.3)
    return k


def padbase(lo, hi):
    return dict(W1=u(2, 5), W2=u(2, 5), MIX=i_(30, 90), SPREAD=i_(18, 60), CUT=lg(lo, hi), RES=i_(0, 45), AA=u(0.35, 1.6), AR=u(1, 3),
                FINE=u(-0.15, 0.15), mod={"LFO1": (c(["CUT", "W1", "MIX", "W2"]), u(0.1, 0.45))}, L1=lg(0.05, 0.4),
                FTYPE=c(["SVF", "LADDER", "SEM", "STEINER"]))


def darkpad():
    k = padbase(250, 1300); k.update(OCT=c([-1, 0, 0]), FEG=u(0, 0.35), FA=u(0.6, 2), FD=u(0.8, 2.5), FS=u(0.3, 0.8))
    k.update(B1=c(TONAL), B2=c(TONAL))
    if maybe(0.5):
        k["mod"]["LFO2"] = (c(["W2", "RES", "MORPH", "O2PITCH"]), u(0.01, 0.25)); k["L2"] = lg(0.05, 0.3)
        if k["mod"]["LFO2"][0] == "O2PITCH": k["mod"]["LFO2"] = ("O2PITCH", u(0.006, 0.015))
    if maybe(0.4):
        k.update(PHMIX=u(0.2, 0.6), PHRATE=i_(3, 25))
    verb(k, ["ABYSS", "HALL", "SWELL"], 0.3, 0.55); era(k, 0.35, 0.05, 0.3); wheel(k)
    return k


def warmpad():
    k = padbase(900, 4500); k.update(CHMIX=u(0.2, 0.7), CHRATE=i_(10, 45), TUNE=c([0, 0, 12, 7, -12]))
    if maybe(0.4):
        k.pop("SPREAD"); k["SHAPE"] = c(["OCT12", "FIFTHS", "MAJ6", "MINOR", "SUS4"])
    verb(k, ["HALL", "HALO"], 0.2, 0.45); era(k, 0.3, 0.05, 0.25); wheel(k)
    return k


def choir():
    k = padbase(1500, 7000); k.update(B1="FORMANT", B2=c(["FORMANT", "FORMANT", "ANALOGUE"]), W1=u(1, 5), W2=u(1, 5), CHMIX=u(0.2, 0.6))
    if maybe(0.5):
        k.update(FTYPE="FORMANT", MORPH=i_(0, 127), CUT=lg(1500, 5000))
    if maybe(0.35):
        k.update(MODE="VOCAL", OMAMT=i_(10, 80))
    k["mod"]["LFO1"] = (c(["W1", "W1", "MORPH"]), u(0.15, 0.7))
    verb(k, ["HALL", "SWELL", "HALO"], 0.3, 0.55); wheel(k, "W1", 0.5)
    return k


def drone():
    k = padbase(300, 3000); k.update(B1=c(TONAL), B2=c(TONAL), OCT=c([-1, -1, 0]), AA=u(0.3, 1.5), AR=u(1.5, 4), MODE=c(["RING", "PM", "FM", "WSYNC", "DEREZ", "MIN"]),
        OMAMT=i_(10, 80), TUNE=c([-12, 0, 5, 7, 12]), PHMIX=u(0, 0.6), PHRATE=i_(2, 20), FTYPE=c(["SVF", "PHASER", "COMB", "DUALPEAK", "LADDER"]),
        MORPH=i_(0, 127))
    k["mod"]["LFO2"] = (c(["OMAMT", "W2", "MORPH", "RES"]), u(0.15, 0.5)); k["L2"] = lg(0.04, 0.2)
    delay(k, 15, 45, (0.4, 0.75)); verb(k, ["ABYSS", "ABYSS", "HALO", "SWELL"], 0.35, 0.6); era(k, 0.35, 0.05, 0.35); wheel(k, "OMAMT", 0.4)
    return k


def atmos():
    k = dict(B1=c(TONAL), W1=u(1, 5), B2="NOISE", W2=u(1, 5), MIX=i_(60, 127), CUT=lg(300, 3500), RES=i_(40, 100), MORPH=i_(0, 110),
             AA=u(0.3, 1.5), AR=u(1.2, 3.5), FTYPE=c(["SVF", "COMB", "PHASER", "MS20", "DUALPEAK", "FORMANT"]), L1=lg(0.05, 0.6),
             mod={"LFO1": ("CUT", u(0.15, 0.5)), "LFO2": (c(["RES", "MIX", "MORPH"]), u(0.1, 0.4))}, L2=lg(0.04, 0.4))
    delay(k, 15, 45, (0.4, 0.7)); verb(k, ["ABYSS", "HALL", "SWELL"], 0.35, 0.6); era(k, 0.45, 0.1, 0.5); wheel(k)
    return k


def strings():
    k = padbase(1500, 6000); k.update(W1=u(4.3, 5), W2=u(4, 5), SPREAD=i_(35, 62), AA=u(0.12, 0.8), AR=u(0.5, 1.6), CHMIX=u(0.4, 0.85), CHRATE=i_(15, 50), RES=i_(0, 15))
    k["mod"]["LFO1"] = ("PITCH", u(0.003, 0.01)); k["L1"] = u(3.5, 6)
    verb(k, ["HALL"], 0.15, 0.4); era(k, 0.6, 0.1, 0.45); wheel(k)
    return k


def shimmer():
    k = padbase(2500, 10000); k.update(B1=c(["CURATED1", "ANALOGUE", "MATH", "POLYGON"]), W1=u(1, 3), W2=u(1, 3), TUNE=c([12, 19, 24]), MODE=c(["RING", "FM", "PM"]), OMAMT=i_(5, 45))
    delay(k, 30, 60, (0.5, 0.8)); verb(k, ["HALO", "HALO", "SWELL"], 0.35, 0.6); wheel(k, "OMAMT", 0.3)
    return k


def lead():
    k = dict(B1=c(TONAL), W1=u(1, 5), W2=u(2, 5), MIX=i_(0, 75), SPREAD=c([0, i_(8, 40)]), GLIDE=c([64, i_(68, 92)]), CUT=lg(1500, 9000), RES=i_(5, 50),
             FEG=u(0, 0.3), FD=u(0.15, 0.6), FS=u(0.2, 0.7), AR=u(0.1, 0.4), AD=u(0.3, 1), AS=u(0.5, 1), DIST=i_(0, 60), L1=u(4, 6.5),
             FTYPE=c(["SVF", "LADDER", "MS20", "SEM", "FORMANT"]), mod={"LFO1": ("PITCH", 0.004), "MODW": ("L1DEP", 0.25)})
    if maybe(0.5):
        k.update(MODE=c(["PM", "FM", "ROR", "CRUSH", "VOCAL", "TFOLD"]), OMAMT=i_(10, 80))
    if maybe(0.6):
        delay(k)
    if maybe(0.4):
        k.update(CHMIX=u(0.2, 0.5))
    verb(k, ["ROOM", "HALL"], 0.1, 0.3); era(k, 0.3)
    return k


def synclead():
    k = lead(); k.update(B1="ANALOGUE", W1=u(3.5, 5), MODE=c(["HSYNC", "HSYNC", "WSYNC"]), OMAMT=i_(5, 50), MD=u(0.2, 1), MS=u(0, 0.3))
    k["mod"]["MEG"] = ("OMAMT", u(0.3, 0.85))
    return k


def pluck():
    k = dict(B1=c(TONAL), W1=u(1, 5), W2=u(1, 5), MIX=i_(0, 70), TUNE=c([0, 0, 7, 12]), CUT=lg(400, 3000), RES=i_(15, 70), FEG=u(0.25, 0.6), FD=u(0.07, 0.35), FS=0,
             AD=u(0.2, 0.9), AS=0, AR=u(0.15, 0.6), FTYPE=c(["SVF", "LADDER", "SEM", "COMB", "TB303"]), MORPH=c([0, i_(0, 80)]), mod={"VELO": ("CUT", u(0.1, 0.4))})
    if maybe(0.4):
        k.update(MODE=c(["FM", "RING", "TFOLD"]), OMAMT=i_(10, 60))
    delay(k, 15, 42); verb(k, ["ROOM", "HALL", "HALO"], 0.12, 0.4); era(k, 0.4); wheel(k)
    return k


MINOR = [0, 3, 5, 7, 10, 12, 15, 19]
PHRYG = [0, 1, 3, 5, 7, 8, 10, 12]


def arp():
    k = pluck(); s = c([MINOR, MINOR, PHRYG]); n = c([8, 8, 12, 16])
    k.update(ARP=127, steps=[0] + [c(s) if maybe(0.85) else None for _ in range(n - 1)], CUT=lg(700, 3500))
    return k


def bseq():
    k = c([acid, roller, dread])(); s = c([PHRYG, MINOR]); n = c([8, 16, 16])
    k.update(ARP=127, steps=[0] + [None if maybe(0.25) else (0 if maybe(0.4) else c(s)) for _ in range(n - 1)], AD=u(0.12, 0.35), AS=u(0, 0.5), AR=u(0.05, 0.12))
    k["mod"].pop("LFO1", None)
    return k


def siren():
    k = dict(W1=u(1, 5), W2=u(1, 5), MIX=i_(0, 50), CUT=lg(1500, 7000), RES=i_(10, 60), AR=u(0.1, 0.6), L1=lg(0.4, 9), L1SHAPE=g.band_val(c([0, 1, 2, 3]), 5),
             mod={"LFO1": ("PITCH", c([-1, 1]) * u(0.06, 0.35)), "MODW": ("L1RATE", 0.5)}, GLIDE=c([64, 90]))
    if maybe(0.4):
        k.update(MODE=c(["PM", "FM", "HSYNC"]), OMAMT=i_(10, 60))
    delay(k, 35, 62, (0.55, 0.8)); verb(k, ["DUB", "DUB", "HALL"], 0.2, 0.45); era(k, 0.4)
    return k


def fx():
    up = maybe(0.5); d = u(0.6, 1.6)
    k = dict(B1=c(TONAL), W1=u(1, 5), B2=c(["NOISE", "NOISE", "DIGITAL2"]), W2=u(1, 5), MIX=i_(30, 127), RES=i_(30, 95), MODE=c(["RING", "FM", "GLITCH", "SCRUNCH", "HSYNC"]),
             OMAMT=i_(10, 100), FTYPE=c(["SVF", "MS20", "COMB", "PHASER", "POLIVOKS"]), MORPH=i_(0, 90), AR=u(0.3, 1.5), mod={})
    k["mod"]["MEG"] = ("PITCH", u(0.3, 0.9) * c([-1, 1]))
    if up:
        k.update(CUT=lg(150, 500), FEG=u(0.5, 0.9), FA=d, FD=2, FS=1, MA=d, MD=1, MS=1)
    else:
        k.update(CUT=lg(300, 1200), FEG=u(0.4, 0.8), FD=d, FS=0, MD=d, MS=0, AD=d * 1.5, AS=c([0, 0.2]))
    k["mod"]["LFO1"] = (c(["CUT", "OMAMT", "W1"]), u(0.1, 0.5)); k["L1"] = lg(0.5, 12); k["L1SHAPE"] = g.band_val(c([0, 1, 3, 4]), 5)
    delay(k, 20, 60, (0.4, 0.75)); verb(k, ["ABYSS", "HALL", "DUB"], 0.2, 0.5); era(k, 0.5); wheel(k)
    return k


def lofi():
    k = c([keys, strings, pluck, rave])()
    k.update(ERA=c(["SP1200", "AMIGA", "S950", "MPC60"]), CRUSH=u(0.5, 0.9), CUT=lg(900, 4000))
    k["mod"]["LFO2"] = ("PITCH", u(0.003, 0.009)); k["L2"] = u(0.3, 0.9)
    return k


# set: (folder, level: the loudest 100 ms in dB, [(tag, how many, recipe, the note it is judged at, words it is named with)])
DARK = "MURK GRIM OBEAH VOID TOMB ONYX RUIN HEX DUSK SOOT CRYPT GLOOM VENOM FERAL OMEN ABYSS RAVEN WRATH SHADE EMBER STYX MIRE NOIR BANE LURK".split()
TOWN = "BRICK TOWER METRO DEPOT NIGHT SMOKE ALLEY STEEL BLOCK VAULT TUNL DIESEL ARCH SUMP KERB LORRY BYPASS PYLON SILO WHARF".split()
HEAT = "RUFF HEAVY ROOTS LION CONGO STEPPA SELECTA DUPPY FYAH YARD RIDDIM MASSIVE ORIGIN CLASH TUFF WICKED BADMAN GULLY".split()
RAVE = "LASER STROBE WAREHSE ACE BLISS WHITE NEON ENERGY GEMINI SPIRAL FANTA VIPER TURBO DOVE SMILEY UTOPIA ORBITAL QUEST AMPED RUSH FIELD CONVOY PEAK HARDCO".split()
SPACE = "COMET NEBULA ORION VEGA LUNA SATURN AURORA COSMO SOLAR PULSAR QUASAR TITAN ZENITH ECLIPSE HALO ASTRAL DRIFT NOVA HORIZON DELTA IO RIGEL APOGEE LYRA".split()
SOFT = "GLASS SILK MIST AMBER DEW FROST IVORY OPAL CORAL PEARL WILLOW CEDAR RAIN SALT LINEN HAZE DAWN FERN TIDE CANAL PLAIN SARUM AVON".split()
MACH = "ROBOT CIRCUIT RELAY DIODE COBALT CHROME SERVO ROTOR PISTON VOLT TESLA MODEM CIPHER VECTOR MATRIX KERNEL TOXIN MUTANT GENOME HELIX".split()
SETS = [
    ("Set 1 - Bass", -11.0, [("REESE", 25, reese, 36, DARK + TOWN), ("SUB", 12, subb, 36, HEAT + TOWN), ("DREAD", 14, dread, 36, HEAT + DARK),
        ("ROLLER", 16, roller, 36, TOWN + DARK), ("NEURO", 20, neuro, 36, MACH + DARK), ("WOB", 14, wobble, 36, HEAT + MACH),
        ("ACID", 10, acid, 40, RAVE + MACH), ("808", 8, boom, 36, HEAT + TOWN), ("METAL", 6, metal, 36, MACH + TOWN)]),
    ("Set 2 - Stabs and Keys", -13.0, [("HOOV", 20, hoover, 52, RAVE + DARK), ("STAB", 26, rave, 55, RAVE + HEAT), ("DUBC", 18, dubc, 55, HEAT + TOWN),
        ("TECH", 16, tech, 52, MACH + TOWN), ("KEYS", 15, keys, 60, SOFT + SPACE), ("ORGAN", 12, organ, 55, HEAT + SOFT),
        ("BELL", 18, bell, 64, SOFT + SPACE)]),
    ("Set 3 - Pads and Atmos", -17.0, [("DARK", 28, darkpad, 52, DARK + TOWN), ("PAD", 20, warmpad, 57, SOFT + SPACE), ("CHOIR", 16, choir, 57, SOFT + SPACE),
        ("DRONE", 20, drone, 45, DARK + SPACE), ("ATMOS", 16, atmos, 57, TOWN + SPACE), ("STRNG", 12, strings, 60, SOFT + SPACE),
        ("SHIM", 13, shimmer, 60, SPACE + SOFT)]),
    ("Set 4 - Leads Seqs and FX", -14.0, [("LEAD", 28, lead, 64, MACH + RAVE), ("SYNC", 12, synclead, 60, RAVE + MACH), ("PLUCK", 22, pluck, 62, SOFT + SPACE),
        ("ARP", 14, arp, 60, SPACE + RAVE), ("SEQ", 14, bseq, 40, DARK + HEAT), ("SIREN", 12, siren, 64, HEAT + RAVE),
        ("FX", 15, fx, 55, SPACE + MACH), ("LOFI", 8, lofi, 60, TOWN + SOFT)]),
]
ON, OFF = 414, 172                              # blocks of 128 at 44.1 kHz: 1.2 s held, 0.5 s after
SLOW = {"DARK", "PAD", "CHOIR", "DRONE", "ATMOS", "SHIM", "STRNG", "FX"}


def render(exe, pats, note, slow):
    on, off = (860, 172) if slow else (ON, OFF)
    w = os.cpu_count() or 1
    parts = [pats[len(pats) * i // w:len(pats) * (i + 1) // w] for i in range(w)]
    run = lambda q: subprocess.run([exe, str(note), str(on), str(off)], input=b"".join(q), capture_output=True, check=True).stdout
    with ThreadPoolExecutor(w) as ex:
        return np.frombuffer(b"".join(ex.map(run, parts)), np.float32).reshape(len(pats), -1), on * 128


def level(x):
    n = 4410
    e = (x[:, :x.shape[1] // n * n].reshape(len(x), -1, n) ** 2).mean(2)
    return 10 * np.log10(e.max(1) + 1e-12)


def features(x):
    """24 log-spaced bands (30 Hz .. 14 kHz) in 8 slices of time, in dB, the level taken out"""
    n = x.shape[1] // 8
    f = np.fft.rfftfreq(n, 1 / 44100)
    ed = np.geomspace(30, 14000, 25)
    s = np.abs(np.fft.rfft(x[:, :n * 8].reshape(len(x), 8, n) * np.hanning(n), axis=2)) ** 2
    b = np.stack([s[:, :, (f >= a) & (f < z)].sum(2) for a, z in zip(ed, ed[1:])], 2)
    b = 10 * np.log10(b / b.max((1, 2), keepdims=True) + 1e-5)
    low = s[:, :, f < 220].sum((1, 2)) / (s.sum((1, 2)) + 1e-12)
    return b.reshape(len(x), -1), low


def patch(name, k):
    g.PRESETS.clear()
    g.preset(name, **k)
    return bytearray(g.PRESETS[0][1])


def make(exe, tag, count, recipe, note, target, bass):
    pats = [patch("X", recipe()) for _ in range(count * 7)]
    vol = 12 + g.P["VOL"]
    for p in pats:
        p[vol] = 100
    slow = tag in SLOW
    for _ in range(4):                          # VOLUME to the set's level, by ear of the meter
        x, held = render(exe, [bytes(p) for p in pats], note, slow)
        assert np.isfinite(x).all()
        lv, pk = level(x), np.abs(x).max(1)
        for p, l, k in zip(pats, lv, pk):
            want = min(target - l, 20 * np.log10(0.8 / max(k, 1e-6)))
            p[vol] = int(np.clip(round(p[vol] * 10 ** (want / 40)), 8, 127))
    x, held = render(exe, [bytes(p) for p in pats], note, slow)
    lv, pk = level(x), np.abs(x).max(1)
    dc = np.abs(x.mean(1))
    ft, low = features(x)
    for tol in np.arange(4.5, 7.1, 0.5):        # a quiet kind (short, dark, wet) may sit a little under the set's level
        ok = (lv > target - tol) & (lv < target + 1.5) & (pk < 0.9) & (dc < 0.02)
        if bass:
            ok &= low > 0.35
        good = [i for i in range(len(pats)) if ok[i]]
        if len(good) >= 2 * count:
            break
    thr = 9.0
    while True:                                 # each unlike every one taken before it
        got = []
        for i in good:
            if all(np.sqrt(((ft[i] - ft[j]) ** 2).mean()) > thr for j in got):
                got.append(i)
            if len(got) == count:
                break
        if len(got) == count:
            break
        thr -= 0.25
        assert thr > 1.5, f"{tag}: only {len(got)} of {count} ({len(good)} usable)"
    print(f"  {tag:7s}{count:4d}  usable {len(good)}/{len(pats)}  at least {thr:.2f} dB apart  "
          f"level {lv[got].min():.1f}..{lv[got].max():.1f}  peak {pk[got].max():.2f}")
    # darkest first, so a kind runs from closed to bright
    cen = (10 ** (ft / 10)).reshape(len(ft), 8, 24).sum(1)
    cen = (cen * np.arange(24)).sum(1) / cen.sum(1)
    return [pats[i] for i in sorted(got, key=lambda i: cen[i])]


def main():
    exe, out = sys.argv[1], Path(sys.argv[2])
    used, listing = set(), []
    for folder, target, kinds in SETS:
        print(folder)
        slots = []
        for tag, count, recipe, note, words in kinds:
            names = [w for w in words if len(w) + 1 + len(tag) <= 11 and f"{w} {tag}" not in used]
            R.shuffle(names)
            assert len(set(names)) >= count, f"{tag}: {len(set(names))} names for {count}"
            names = list(dict.fromkeys(names))
            for p, w in zip(make(exe, tag, count, recipe, note, target, folder.endswith("Bass")), names):
                nm = f"{w} {tag}"
                used.add(nm)
                p[:12] = nm.encode().ljust(12, b"\0")
                slots.append(bytes(p))
                n = len(slots) - 1
                listing.append((folder, f"U{n // 8 + 1}-{n % 8 + 1}", nm, tag))
        assert len(slots) == 125
        d = out / folder
        d.mkdir(parents=True, exist_ok=True)
        (d / "Crafty Synth.user").write_bytes(b"".join(slots).ljust(0x4000 + 32 * 0x1000, b"\xff"))
    # the library the MPC plugin carries (tools/gen_library.py)
    (ROOT / "presets" / "library.bin").write_bytes(b"".join(
        (out / f / "Crafty Synth.user").read_bytes()[:125 * 128] for f, _, _ in SETS))
    assert len(listing) == 500 and len({x[2] for x in listing}) == 500
    L = ["Crafty Synth: the 500 presets", ""]
    for folder, _, _ in SETS:
        L += [folder, "-" * len(folder)] + [f"{s:7s}{n}" for f, s, n, _ in listing if f == folder] + [""]
    (out / "Preset list.txt").write_text("\n".join(L))


if __name__ == "__main__":
    main()
