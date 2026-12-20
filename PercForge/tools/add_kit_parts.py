#!/usr/bin/env python3
"""Makes PercForge/model/drumkit.obj from the Blender export model/drumkit_core.obj: moves a few of its parts to
make room, and adds the pieces it lacks: a second floor tom, a third crash,
two splashes, a china, a stack, a cowbell and a tambourine (each with a stand or mount).

New cymbals and toms are copies of the model's own Crash1 / Tom3 meshes, moved, scaled and tilted, so they look
like the rest of the kit; the cowbell and tambourine are built here. Objects are matched to pads by name
(KitView.h kPieces). After a new export from Blender, save it as drumkit_core.obj and run this again, then
tools/check_kit_overlaps.py and tests/run.sh (the drummer test checks every part is in reach).

    python3 PercForge/tools/add_kit_parts.py
"""
import math
import os

HERE = os.path.dirname (os.path.abspath (__file__))
CORE = os.path.join (HERE, "..", "model", "drumkit_core.obj")
OBJ = os.path.join (HERE, "..", "model", "drumkit.obj")
MARK = "# --- parts added by tools/add_kit_parts.py ---"

# the drummer sits near (0, -0.15, -2.06) facing +z (2.24 units a metre); every part is placed so the point the
# drummer hits is within about 2.1 units of the seat, sideways (tests/drummertest.cpp checks the sticks reach); +x is the drummer's left, y is up, the floor is at about -1.07
FLOOR = -1.07

MOVES = { "Tom3": (-0.12, 0.0, -0.05), "Ride": (-0.6, 0.0, -0.2), "RideStand": (-0.6, 0.0, -0.2) }


def load (path):
    text = open (path).read()
    if MARK in text:
        text = text[: text.index (MARK)]
    v, vt, vn, objs = [], [], [], {}
    cur = None
    for line in text.splitlines():
        t = line.split()
        if not t:
            continue
        if t[0] == "v":
            v.append (tuple (map (float, t[1:4])))
        elif t[0] == "vt":
            vt.append (tuple (map (float, t[1:3])))
        elif t[0] == "vn":
            vn.append (tuple (map (float, t[1:4])))
        elif t[0] == "o":
            cur = objs.setdefault (t[1], { "faces": [], "mtl": None })
        elif t[0] == "usemtl" and cur is not None:
            cur["faces"].append (("mtl", t[1]))
        elif t[0] == "f":
            corners = []
            for c in t[1:]:
                p = c.split ("/")
                corners.append ((int (p[0]), int (p[1]) if len (p) > 1 and p[1] else 0, int (p[2]) if len (p) > 2 and p[2] else 0))
            cur["faces"].append (("f", corners))
    return text, v, vt, vn, objs


def rot_x (p, a):
    x, y, z = p
    c, s = math.cos (a), math.sin (a)
    return (x, y * c - z * s, y * s + z * c)


def rot_z (p, a):
    x, y, z = p
    c, s = math.cos (a), math.sin (a)
    return (x * c - y * s, x * s + y * c, z)


def rot_y (p, a):
    x, y, z = p
    c, s = math.cos (a), math.sin (a)
    return (x * c + z * s, y, -x * s + z * c)


class Writer:
    def __init__ (self, v, vt, vn):
        self.nv, self.nvt, self.nvn = len (v), len (vt), len (vn)
        self.out = [MARK]

    def obj (self, name):
        self.out.append ("o " + name)

    def mtl (self, name):
        self.out.append ("usemtl " + name)

    def vert (self, p):
        self.out.append ("v %.6f %.6f %.6f" % p)
        self.nv += 1
        return self.nv

    def norm (self, n):
        l = math.sqrt (sum (c * c for c in n)) or 1.0
        self.out.append ("vn %.4f %.4f %.4f" % tuple (c / l for c in n))
        self.nvn += 1
        return self.nvn

    def face (self, vs, ns):
        self.out.append ("f " + " ".join ("%d//%d" % (a, b) for a, b in zip (vs, ns)))


def copy_object (w, src, v, vn, name, xform, nxform):
    """Copies a mesh object with every vertex through xform and every normal through nxform."""
    w.obj (name)
    vmap, nmap = {}, {}
    for kind, data in src["faces"]:
        if kind == "mtl":
            w.mtl (data)
            continue
        vs, ns = [], []
        for vi, _, ni in data:
            if vi not in vmap:
                vmap[vi] = w.vert (xform (v[vi - 1]))
            if ni and ni not in nmap:
                nmap[ni] = w.norm (nxform (vn[ni - 1]))
            vs.append (vmap[vi])
            ns.append (nmap[ni] if ni else nmap.setdefault (-1, w.norm ((0, 1, 0))))
        w.face (vs, ns)


def bbox (src, v):
    pts = [v[c[0] - 1] for kind, d in src["faces"] if kind == "f" for c in d]
    lo = tuple (min (p[k] for p in pts) for k in range (3))
    hi = tuple (max (p[k] for p in pts) for k in range (3))
    return lo, hi


def cylinder (w, name, a, b, r, sides=12, mtl="Material", caps=True):
    """A closed cylinder from point a to point b (a stand's tube, a drum shell, a tambourine ring)."""
    if name:
        w.obj (name)
    w.mtl (mtl)
    ax = tuple (bb - aa for aa, bb in zip (a, b))
    l = math.sqrt (sum (c * c for c in ax))
    ax = tuple (c / l for c in ax)
    ref = (0, 1, 0) if abs (ax[1]) < 0.9 else (1, 0, 0)
    u = (ax[1] * ref[2] - ax[2] * ref[1], ax[2] * ref[0] - ax[0] * ref[2], ax[0] * ref[1] - ax[1] * ref[0])
    ul = math.sqrt (sum (c * c for c in u))
    u = tuple (c / ul for c in u)
    t = (ax[1] * u[2] - ax[2] * u[1], ax[2] * u[0] - ax[0] * u[2], ax[0] * u[1] - ax[1] * u[0])
    ring_a, ring_b, nrm = [], [], []
    for k in range (sides):
        ang = 2 * math.pi * k / sides
        d = tuple (math.cos (ang) * uu + math.sin (ang) * tt for uu, tt in zip (u, t))
        ring_a.append (w.vert (tuple (aa + r * dd for aa, dd in zip (a, d))))
        ring_b.append (w.vert (tuple (bb + r * dd for bb, dd in zip (b, d))))
        nrm.append (w.norm (d))
    for k in range (sides):
        k2 = (k + 1) % sides
        w.face ([ring_a[k], ring_a[k2], ring_b[k2], ring_b[k]], [nrm[k], nrm[k2], nrm[k2], nrm[k]])
    if caps:
        na, nb = w.norm (tuple (-c for c in ax)), w.norm (ax)
        w.face (list (reversed (ring_a)), [na] * sides)
        w.face (ring_b, [nb] * sides)


def cymbal_stand (w, name, top, base=None):
    """A cymbal stand: a tripod on the floor at base (x, z), an upright tube, and a boom up to just under the cymbal
    (straight up when base is under the cymbal), so a stand can stand clear of the drums below its cymbal."""
    bx, bz = base or (top[0], top[2])
    w.obj (name)
    knee = (bx, min (top[1] - 0.35, FLOOR + 1.6), bz)
    cylinder (w, None, (bx, FLOOR + 0.35, bz), knee, 0.024, 10, "Material")
    cylinder (w, None, knee, (top[0], top[1] - 0.05, top[2]), 0.02, 10, "Material")
    cylinder (w, None, (bx, FLOOR + 0.35, bz), (bx, FLOOR + 0.8, bz), 0.032, 10, "Material")
    for k in range (3):
        ang = 2 * math.pi * k / 3 + 0.4
        foot = (bx + 0.34 * math.cos (ang), FLOOR, bz + 0.34 * math.sin (ang))
        cylinder (w, None, (bx, FLOOR + 0.4, bz), foot, 0.016, 8, "Material")


def main():
    text, v, vt, vn, objs = load (CORE)
    # parts of the Blender kit moved to make room: the floor tom off the bass drum, the ride (with its stand) out
    # to the right, so the second floor tom fits under it
    moved = {}
    for name, off in MOVES.items():
        for kind, data in objs[name]["faces"]:
            if kind == "f":
                for c in data:
                    moved[c[0]] = off
    v = [tuple (a + b for a, b in zip (p, moved[i + 1])) if i + 1 in moved else p for i, p in enumerate (v)]
    lines, vi = [], 0
    for line in text.splitlines():
        if line.startswith ("v "):
            line = "v %.6f %.6f %.6f" % v[vi]
            vi += 1
        lines.append (line)
    text = "\n".join (lines) + "\n"
    w = Writer (v, vt, vn)

    crash = objs["Crash1"]
    (lo, hi) = bbox (crash, v)
    cc = tuple ((a + b) / 2 for a, b in zip (lo, hi))
    crash_r = max (hi[0] - lo[0], hi[2] - lo[2]) / 2

    def add_cymbal (name, centre, radius, tilt_x=0.0, tilt_z=0.0, flip=False, stand=True, base=None):
        s = radius / crash_r

        def xf (p):
            q = tuple ((pp - c) * s for pp, c in zip (p, cc))
            if flip:
                q = (q[0], -q[1], q[2])
            q = rot_z (rot_x (q, tilt_x), tilt_z)
            return tuple (a + b for a, b in zip (q, centre))

        def nf (n):
            q = (n[0], -n[1], n[2]) if flip else n
            return rot_z (rot_x (q, tilt_x), tilt_z)

        copy_object (w, crash, v, vn, name, xf, nf)
        if stand:
            cymbal_stand (w, name + "Stand", centre, base)

    # the drummer's right: a third crash high over the ride
    add_cymbal ("Crash3", (-2.15, 1.95, -0.85), 0.58, tilt_x=-0.15, tilt_z=0.2, base=(-2.5, -0.2))
    # a splash over the kick between the rack toms, on a short arm from the bass drum
    add_cymbal ("Splash", (-0.05, 1.8, 0.0), 0.3, tilt_x=-0.25, stand=False)
    w.obj ("SplashArm")
    cylinder (w, None, (-0.05, 0.6, 0.15), (-0.05, 1.75, 0.0), 0.018, 10, "Material")
    # the drummer's left: a splash next to the hi-hat and a stack (two small cymbals face to face) above it
    add_cymbal ("Splash2", (1.85, 1.2, -1.95), 0.3, tilt_x=-0.1, tilt_z=-0.3, base=(2.15, -1.95))
    add_cymbal ("Stack", (1.85, 1.4, -0.6), 0.4, tilt_x=-0.15, tilt_z=-0.2, base=(2.11, -0.39))
    add_cymbal ("StackBottom", (1.85, 1.34, -0.6), 0.42, tilt_x=-0.15, tilt_z=-0.2, flip=True, stand=False)
    # a china high on the left, above the stack and the hi-hat
    add_cymbal ("China", (2.1, 1.85, -1.35), 0.5, tilt_x=-0.05, tilt_z=-0.2, flip=True, base=(2.43, -1.24))

    # a second floor tom: a smaller copy of the first, beside it nearer the drummer
    tom = objs["Tom3"]
    (tlo, thi) = bbox (tom, v)
    tcx, tcz = (tlo[0] + thi[0]) / 2, (tlo[2] + thi[2]) / 2

    def tom_xf (p):
        q = ((p[0] - tcx) * 0.88, p[1], (p[2] - tcz) * 0.88)
        q = rot_y (q, 0.35)
        return (q[0] - 1.65, q[1] - 0.08, q[2] - 1.72)

    copy_object (w, tom, v, vn, "FloorTom2", tom_xf, lambda n: rot_y (n, 0.35))

    # a cowbell on a short arm from the bass drum, in front of the toms: a tapered box, its mouth to the drummer
    w.obj ("Cowbell")
    w.mtl ("Material")
    cx, cy, cz = 0.95, 1.2, -0.45
    back = [(cx + sx * 0.11, cy + sy * 0.07, cz + 0.19) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    mouth = [(cx + sx * 0.18, cy + sy * 0.11, cz - 0.19) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    bi = [w.vert (p) for p in back]
    mi = [w.vert (p) for p in mouth]
    for k in range (4):
        k2 = (k + 1) % 4
        n = w.norm (((back[k][0] + back[k2][0]) / 2 - cx, (back[k][1] + back[k2][1]) / 2 - cy, -0.2))
        w.face ([bi[k], bi[k2], mi[k2], mi[k]], [n] * 4)
    nb = w.norm ((0, 0, 1))
    w.face (list (reversed (bi)), [nb] * 4)
    w.obj ("CowbellArm")
    cylinder (w, None, (0.7, 0.5, 0.0), (cx, cy - 0.06, cz + 0.17), 0.018, 8, "Material")

    # a tambourine on the hi-hat stand, below the hats, on the drummer's side
    w.obj ("Tambourine")
    tc = (1.3, 0.35, -1.45)
    cylinder (w, None, (tc[0], tc[1] - 0.045, tc[2]), (tc[0], tc[1] + 0.045, tc[2]), 0.25, 20, "Base")
    for k in range (8):
        ang = 2 * math.pi * k / 8
        p = (tc[0] + 0.25 * math.cos (ang), tc[1], tc[2] + 0.25 * math.sin (ang))
        cylinder (w, None, (p[0], p[1] - 0.012, p[2]), (p[0], p[1] + 0.012, p[2]), 0.05, 10, "Material")
    w.obj ("TambourineArm")
    cylinder (w, None, (1.29, 0.35, -1.05), (tc[0], tc[1], tc[2] + 0.25), 0.014, 8, "Material")

    with open (OBJ, "w") as f:
        f.write (text.rstrip ("\n") + "\n" + "\n".join (w.out) + "\n")


if __name__ == "__main__":
    main()
