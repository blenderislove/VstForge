#!/usr/bin/env python3
"""Finds kit parts in PercForge/model/drumkit.obj that touch or pass through each other.

Every triangle is sampled into points; two parts closer than the gap (default 0.05 units, about 2 cm) are reported,
except pairs that are meant to touch (a cymbal on its stand, the hi-hat cymbals, a mount on the bass drum...).

    python3 PercForge/tools/check_kit_overlaps.py [--gap 0.05]      # exit code 1 when something overlaps
"""
import argparse
import os
import sys

import numpy as np
from scipy.spatial import cKDTree

HERE = os.path.dirname (os.path.abspath (__file__))
OBJ = os.path.join (HERE, "..", "model", "drumkit.obj")

# parts that are built to touch: a cymbal and its stand, mounts and what they hold or stand on
ATTACHED = [
    ("Crash1", "LeftCrashStand"), ("Crash2", "RightCrashStand"), ("Ride", "RideStand"),
    ("HiHat", "HiHatStand"), ("HiHatBottom", "HiHatStand"), ("HiHat", "HiHatBottom"),
    ("Crash3", "Crash3Stand"), ("China", "ChinaStand"), ("Splash2", "Splash2Stand"),
    ("Stack", "StackStand"), ("StackBottom", "StackStand"), ("Stack", "StackBottom"),
    ("Splash", "SplashArm"), ("SplashArm", "Kick"), ("Cowbell", "CowbellArm"), ("CowbellArm", "Kick"),
    ("Tambourine", "TambourineArm"), ("TambourineArm", "HiHatStand"), ("Tambourine", "HiHatStand"),
    ("Tom1", "Kick"), ("Tom2", "Kick"), ("Tom1", "Tom2"),   # the rack toms sit on the bass drum's mount
]


def load (path):
    v, objs, cur = [], {}, None
    for line in open (path):
        t = line.split()
        if not t:
            continue
        if t[0] == "v":
            v.append (tuple (map (float, t[1:4])))
        elif t[0] == "o":
            cur = objs.setdefault (t[1], [])
        elif t[0] == "f" and cur is not None:
            cur.append ([int (c.split ("/")[0]) - 1 for c in t[1:]])
    return np.array (v), objs


def sample (v, faces, step=0.02):
    pts = []
    for f in faces:
        for k in range (1, len (f) - 1):
            a, b, c = v[f[0]], v[f[k]], v[f[k + 1]]
            n = int (max (np.linalg.norm (b - a), np.linalg.norm (c - a), np.linalg.norm (c - b)) / step) + 1
            for i in range (n + 1):
                for j in range (n + 1 - i):
                    u, w = i / n, j / n
                    pts.append (a + (b - a) * u + (c - a) * w)
    return np.array (pts)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument ("--gap", type=float, default=0.05)
    args = ap.parse_args()
    v, objs = load (OBJ)
    names = list (objs)
    pts = { n: sample (v, objs[n]) for n in names }
    trees = { n: cKDTree (p) for n, p in pts.items() }
    ok = set (frozenset (p) for p in ATTACHED)
    bad = 0
    for i, a in enumerate (names):
        for b in names[i + 1:]:
            if frozenset ((a, b)) in ok:
                continue
            lo = np.maximum (pts[a].min (0), pts[b].min (0)) - args.gap
            hi = np.minimum (pts[a].max (0), pts[b].max (0)) + args.gap
            if np.any (lo > hi):
                continue
            d, _ = trees[b].query (pts[a], distance_upper_bound=args.gap)
            close = np.isfinite (d)
            if close.any():
                bad += 1
                where = pts[a][close].mean (0)
                print ("%-14s %-14s %4d points closer than %.2f, around (%.2f %.2f %.2f)"
                       % (a, b, int (close.sum()), args.gap, *where))
    print ("overlaps: %d" % bad)
    sys.exit (1 if bad else 0)


if __name__ == "__main__":
    main()
