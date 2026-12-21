#!/usr/bin/env python3
"""Builds PercForge's downloadable drum packs from free sample libraries (sfzinstruments on GitHub; VCSL by sgossner).

  python3 make_packs.py SRC_DIR OUT_DIR [pack ...]      (needs git, ffmpeg, numpy)

SRC_DIR holds the libraries' git clones (blobless clones are fine: only the files used are fetched).
Each pack becomes OUT_DIR/<pack>/ (stereo 16-bit FLAC + pack.json) and OUT_DIR/PercForge-<pack>.zip, which goes on
the GitHub release "kits-2"; PercForge downloads them on request. Nothing here is kept in git.

Every hit: the library's mics blended into one stereo sample (overheads keep their stereo image, separate left /
right overhead files go to their own side), silence trimmed, natural tail kept (crashes up to 14 s), velocity set
from the hit's measured attack loudness (the same way PercForge's multi-hit import does it).
"""
import json, os, re, subprocess, sys, zipfile
import numpy as np

FULL = "--full" in sys.argv   # Full edition: the mics kept apart (close / overheads / room), more velocity layers
args = [a for a in sys.argv[1:] if a != "--full"]
SRC, OUT = args[0], args[1]
ONLY = set(args[2:])
# which mic group each library mic belongs to (Full edition)
MIC_GROUP = {"kick": "close", "top": "close", "btm": "close", "cl": "close", "kickmic": "close", "snaremic": "close",
             "mid": "close", "in": "close", "out": "close", "close": "close", "oh": "oh", "ohl": "oh", "ohr": "oh", "room": "room",
             # Swirly: dry close mics, "wet" ambience, "wetter" far ambience; Gogodze: kick/snare close, a stereo pair, rooms
             "scl": "close", "swet": "oh", "swetter": "room",
             "gkick": "close", "gsnare": "close", "goh": "oh", "gside": "oh", "gfront": "room", "gwndw": "room", "gretro": "room"}
GROUPS = ["close", "oh", "room"]
SR = 44100
MAX_LAYERS, MAX_RR = (16 if "--full" in sys.argv else 10), 4
TAIL = {"kick": 2.5, "snare": 3.0, "tom": 4.0, "closed": 1.5, "pedal": 1.5, "half": 3.0, "open": 6.0, "splash": 6.0,
        "crash": 14.0, "china": 10.0, "stack": 4.0, "ride": 10.0, "bell": 10.0, "edge": 12.0, "choke": 1.5, "perc": 2.5}

def tail_for(kind, zone):
    if kind == "hihat": return TAIL.get(zone, 3.0)
    if kind == "ride": return TAIL["edge"] if zone == "edge" else TAIL["ride"]
    if zone == "choke": return TAIL["choke"]
    return TAIL.get(kind, 3.0)

# ------------------------------------------------------------------ audio
def decode(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "f32le", "-ac", "2", "-ar", str(SR), "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype=np.float32).reshape(-1, 2).copy()

def mix(parts):
    """parts: [(path, gain, place)], place 'c' (as recorded / centred), 'L' or 'R' (a mono file on one side)"""
    out = None
    for path, gain, place, *_ in parts:
        if not os.path.exists(path): continue
        x = decode(path) * gain
        if place == "L": x[:, 1] = 0.0
        if place == "R": x[:, 0] = 0.0
        if place in "LR": x *= 1.41
        if out is None: out = x
        else:
            n = max(len(out), len(x))
            out = np.pad(out, ((0, n - len(out)), (0, 0))) + np.pad(x, ((0, n - len(x)), (0, 0)))
    return out

def finish(x, max_s):
    a = np.max(np.abs(x), axis=1)
    peak = a.max() + 1e-9
    start = max(0, int(np.argmax(a > peak * 0.02)) - SR // 1000)
    x = x[start:start + int(max_s * SR)].copy()
    a = np.max(np.abs(x), axis=1)
    env = np.maximum.accumulate(a[::-1])[::-1]
    quiet = np.nonzero(env < peak * 10 ** (-62 / 20))[0]
    if len(quiet): x = x[:max(quiet[0], SR // 20)]
    fade = min(len(x) // 3, int((0.25 if max_s > 5 else 0.03) * SR))   # long cymbals: a gentle fade at the cap
    if fade > 0: x[-fade:] *= np.linspace(1, 0, fade)[:, None]
    return x

def attack_db(x):
    n = min(len(x), int(0.05 * SR))
    return 10 * np.log10(np.mean(x[:n] ** 2) + 1e-12)

def write_flac(path, x):
    pcm = (np.clip(x, -1, 1) * 32767).astype("<i2").tobytes()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(SR), "-ac", "2", "-i", "-",
                    "-compression_level", "8", path], input=pcm, check=True)

def pick(values, n):
    values = sorted(values)
    if len(values) <= n: return values
    return sorted({values[round(i * (len(values) - 1) / (n - 1))] for i in range(n)})

# ------------------------------------------------------------------ git: fetch only what is used
def checkout(repo, patterns):
    subprocess.run(["git", "-C", repo, "sparse-checkout", "init", "--no-cone"], capture_output=True)
    subprocess.run(["git", "-C", repo, "sparse-checkout", "set", "--no-cone"] + patterns, capture_output=True, check=True)
    subprocess.run(["git", "-C", repo, "checkout", "-f", "HEAD"], capture_output=True, check=True)

def files_under(repo, rel):
    base = os.path.join(repo, rel)
    out = []
    for root, _, fs in os.walk(base):
        out += [os.path.join(root, f) for f in fs]
    return out

# ------------------------------------------------------------------ libraries
# a piece: dict(id, name, kind, zones={zone: [hit parts list]}); a hit is [(path, gain, place), ...]

def rr_for(kind, zone):
    # what is played over and over (hi-hat, ride bow) gets every take the library has (up to 8), so no two strokes repeat
    return 8 if (kind == "hihat" and zone in ("closed", "pedal")) or (kind == "ride" and zone == "main") else MAX_RR

def layered(hits_by_key, max_rr=MAX_RR):
    """{(vl, rr): parts} -> up to MAX_LAYERS layers x max_rr round robins"""
    vls = pick({k[0] for k in hits_by_key}, MAX_LAYERS)
    out = []
    for vl in vls:
        rrs = sorted(k[1] for k in hits_by_key if k[0] == vl)[:max_rr if len(vls) > 1 else 2 * max_rr]
        out += [hits_by_key[(vl, rr)] for rr in rrs]
    return out

def big_rusty():
    repo = os.path.join(SRC, "karoryfer.big-rusty-drums")
    DRUM = {"cl": 1.0, "oh": 0.5}
    CYM = {"cl": 0.5, "oh": 1.0}
    spec = [
        ("kick24", "24\" kick", "kick", {"main": ("kick_24/kick", {"kick": 1.0, "oh": 0.35})}),
        ("kick24open", "24\" kick, no damping", "kick", {"main": ("kick_24_nodamp/kick", {"kick": 1.0, "oh": 0.35})}),
        ("snare14", "14\" snare", "snare", {"main": ("snare_14/center", None), "rimshot": ("snare_14/rimshot", None), "sidestick": ("snare_14/sidestick", None)}),
        ("snare14prep", "14\" snare, prepared", "snare", {"main": ("snare_14/pcenter", None), "rimshot": ("snare_14/primshot", None)}),
        ("snare14tall", "14\" snare, tall", "snare", {"main": ("snare_14/tcenter", None), "rimshot": ("snare_14/trimshot", None), "sidestick": ("snare_14/tsidestick", None)}),
        ("hat14", "14\" hi-hat", "hihat", {"closed": ("hihat_14/tc", CYM), "pedal": ("hihat_14/chik", CYM), "open": ("hihat_14/open", CYM),
                                         "half": ("hihat_14/ho", CYM), "splash": ("hihat_14/footspl", CYM)}),
        ("tom14", "14\" tom", "tom", {"main": ("tom_14/center", DRUM), "rim": ("tom_14/rc", DRUM)}),
        ("tom15", "15\" tom", "tom", {"main": ("tom_15/center", DRUM), "rim": ("tom_15/rc", DRUM)}),
        ("tom18", "18\" floor tom", "tom", {"main": ("tom_18/center", DRUM), "rim": ("tom_18/rc", DRUM)}),
        ("tom22", "22\" floor tom", "tom", {"main": ("tom_22/center", DRUM), "rim": ("tom_22/rc", DRUM)}),
        ("crash17", "17\" crash", "crash", {"main": ("crash_17/cr", CYM), "choke": ("crash_17/choke", CYM)}),
        ("crashsizzle17", "17\" sizzle crash", "crash", {"main": ("crash_sizzle_17/cr", CYM), "choke": ("crash_sizzle_17/choke", CYM)}),
        ("ride22", "22\" ride", "ride", {"main": ("ride_22/rd", CYM), "bell": ("ride_22/bl", CYM), "edge": ("ride_22/ed", CYM)}),
        ("ridesizzle19", "19\" sizzle ride", "ride", {"main": ("ride_sizzle_19/rd", CYM), "bell": ("ride_sizzle_19/bl", CYM), "edge": ("ride_sizzle_19/ed", CYM)}),
        ("china18", "18\" china", "china", {"main": ("china_18/cn", CYM)}),
        ("stack", "3-layer stack", "stack", {"main": ("stack_3_layer/ed", CYM)}),
    ]
    SN = {"top": 1.0, "btm": 0.45, "oh": 0.5}
    checkout(repo, [f"/Samples/{z[0]}/" for _, _, _, zs in spec for z in zs.values()])
    pieces = []
    for pid, name, kind, zones in spec:
        zd = {}
        for zone, (path, mics) in zones.items():
            mics = mics or SN
            hits = {}
            for f in files_under(repo, "Samples/" + path):
                m = re.search(r"(?:_vl(\d+))?_rr(\d+)\.flac$", f)
                if not m: continue
                key = (int(m.group(1) or 1), int(m.group(2)))
                fname = os.path.basename(f)
                hits[key] = [(os.path.join(repo, "Samples", path, mic, fname), g, "c", mic) for mic, g in mics.items()]
            zd[zone] = layered(hits, rr_for(kind, zone))
        pieces.append({"id": pid, "name": name, "kind": kind, "zones": zd})
    return {"id": "bigrusty", "name": "Big Rusty (Karoryfer)", "licence": "CC0 1.0",
            "credits": "Big Rusty Drums by Karoryfer Samples (karoryfer.com), CC0. An oversized 1980s Polish kit.", "pieces": pieces}

def virtuosity():
    repo = os.path.join(SRC, "virtuosity_drums")
    KICK = {"kickmic": 1.0, "oh": 0.45, "room": 0.3}
    SN = {"snaremic": 1.0, "oh": 0.5, "room": 0.3}
    TOM = {"oh": 1.0, "mid": 0.7, "room": 0.4}
    HAT = {"oh": 1.0, "mid": 0.4, "room": 0.25}
    CYM = {"oh": 1.0, "mid": 0.3, "room": 0.35}
    spec = [
        ("kick", "18\" jazz kick", "kick", {"main": ("kick", "snon", KICK)}),
        ("snare", "14\" snare", "snare", {"main": ("snare", "center", SN), "rimshot": ("snare", "rimshot", SN), "sidestick": ("snare", "crossstick", SN)}),
        ("snareoffcenter", "14\" snare, off-centre and stickshot", "snare", {"main": ("snare", "offcenter", SN), "rimshot": ("snare", "stickshot1", SN), "sidestick": ("snare", "crossstick", SN)}),
        ("snaremuted", "14\" snare, hand-muted", "snare", {"main": ("snare", "muted", SN), "rimshot": ("snare", "halfopen", SN)}),
        ("snarebuzz", "14\" snare, buzz and flam", "snare", {"main": ("snare", "buzz", SN), "rimshot": ("snare", "flam", SN)}),
        ("snareoff", "14\" snare, snares off", "snare", {"main": ("snareoff", "center", SN), "sidestick": ("snareoff", "crossstick", SN)}),
        ("htom", "12\" rack tom", "tom", {"main": ("htom", "center", TOM)}),
        ("ltom", "14\" floor tom", "tom", {"main": ("ltom", "center", TOM), "rim": ("ltom", "rimshot", TOM)}),
        ("hh", "14\" hi-hat", "hihat", {"closed": ("hh", "closed", HAT), "pedal": ("hh", "pedal", HAT), "open": ("hh", "open", HAT), "half": ("hh", "half", HAT)}),
        ("ride", "20\" ride", "ride", {"main": ("ride", "ride", CYM), "bell": ("ride", "bell", CYM)}),
        ("flatride", "flat ride", "ride", {"main": ("flatride", "ride", CYM), "edge": ("flatride", "crash", CYM)}),
        ("crash", "crash", "crash", {"main": ("crash", "crash", CYM)}),
        ("crashsizzle", "crash with sizzle", "crash", {"main": ("crash", "sizzle", CYM)}),
    ]
    mics = {m for *_, zs in spec for z in zs.values() for m in z[2]}
    checkout(repo, [f"/Samples/{mic}/{z[0]}/{mic}_{z[0]}_{z[1]}_vl*" for *_, zs in spec for z in zs.values() for mic in z[2]]
                   + ["/Samples/perc/close/cowbell/", "/Samples/perc/oh/cowbell/", "/Samples/perc/close/tambourine/", "/Samples/perc/oh/tambourine/"])
    pieces = []
    for pid, name, kind, zones in spec:
        zd = {}
        for zone, (piece, art, mm) in zones.items():
            hits = {}
            first = next(iter(mm))
            for f in files_under(repo, f"Samples/{first}/{piece}"):
                m = re.match(rf"{first}_{piece}_{art}_vl(\d+)(?:_rr(\d+))?\.flac$", os.path.basename(f))
                if not m: continue
                key = (int(m.group(1)), int(m.group(2) or 1))
                tail = os.path.basename(f)[len(first):]
                hits[key] = [(os.path.join(repo, "Samples", mic, piece, mic + tail), g, "c", mic) for mic, g in mm.items()]
            zd[zone] = layered(hits, rr_for(kind, zone))
        pieces.append({"id": pid, "name": name, "kind": kind, "zones": zd})
    for inst, kind, name in (("cowbell", "cowbell", "cowbell"), ("tambourine", "tambourine", "tambourine")):
        hits = {}
        for f in files_under(repo, f"Samples/perc/close/{inst}"):
            m = re.search(r"(?:_v(\d+))?_rr(\d+)_Close\.wav$", f)   # the tambourine has no velocity layers
            if not m: continue
            oh = f.replace("/close/", "/oh/").replace("_Close.wav", "_OH.wav")
            hits[(int(m.group(1) or 1), int(m.group(2)))] = [(f, 1.0, "c", "close"), (oh, 0.5, "c", "oh")]
        pieces.append({"id": inst, "name": name, "kind": kind, "zones": {"main": layered(hits)}})
    return {"id": "virtuosity", "name": "Virtuosity (jazz club kit)", "licence": "CC0 1.0",
            "credits": "Virtuosity Drums: the house kit of Virtuosity Musical Instruments, Boston, played by Austin McMahon. CC0.",
            "pieces": pieces}

def unruly():
    repo = os.path.join(SRC, "karoryfer.unruly-drums")
    def sn(size): return {"top": (1.0, "c"), "btm": (0.4, "c"), "ohl": (0.6, "L"), "ohr": (0.6, "R")}
    HAT = {"cl": (0.5, "c"), "ohl": (1.0, "L"), "ohr": (1.0, "R")}
    CYM = {"cl": (0.4, "c"), "oh": (1.0, "c")}
    KICK = {"in": (1.0, "c"), "out": (0.5, "c"), "oh": (0.3, "c")}
    spec = [
        ("kick20", "20\" kick", "kick", "k20", {"main": ("kick_clean", KICK)}),
        ("kick20dirty", "20\" kick, dirty", "kick", "k20", {"main": ("kick_dirty", KICK)}),
        ("snare13", "13\" snare", "snare", "s13", {"main": ("s13_center", sn(13)), "rimshot": ("s13_rimshot", sn(13)), "sidestick": ("s13_sstick", sn(13))}),
        ("snare14", "14\" snare", "snare", "s14", {"main": ("s14_center", sn(14)), "rimshot": ("s14_rimshot", sn(14)), "sidestick": ("s14_sstick", sn(14))}),
        ("snare14brush", "14\" snare, brushes", "snare", "s14", {"main": ("s14_b_center", sn(14)), "rimshot": ("s14_b_dig", sn(14))}),
        ("snare22", "22\" snare", "snare", "s22", {"main": ("s22_center", sn(22)), "rimshot": ("s22_edge", sn(22)), "sidestick": ("s22_sstick", sn(22))}),
        ("tom13", "13\" snare as a tom (snares off)", "tom", "s13", {"main": ("s13_tom_clean", sn(13))}),
        ("tom22", "22\" snare as a floor tom (snares off)", "tom", "s22", {"main": ("s22_tom_clean", sn(22)), "rim": ("s22_tom_clean_edge", sn(22))}),
        ("hat14", "14\" hi-hat, tip", "hihat", "h14", {"closed": ("hh_tight_tip", HAT), "pedal": ("hh_footchik", HAT), "open": ("hh_open_tip", HAT),
                                                      "half": ("hh_half_tip", HAT), "splash": ("hh_footspl", HAT)}),
        ("hat14shank", "14\" hi-hat, shank", "hihat", "h14", {"closed": ("hh_closed_shank", HAT), "pedal": ("hh_footchik", HAT), "open": ("hh_open_shank", HAT),
                                                            "half": ("hh_half_shank", HAT), "splash": ("hh_footspl", HAT)}),
        ("hat14brush", "14\" hi-hat, brushes", "hihat", "h14", {"closed": ("hh_tight_brush", HAT), "pedal": ("hh_footchik", HAT), "open": ("hh_open_brush", HAT),
                                                              "half": ("hh_half_brush", HAT), "splash": ("hh_footspl", HAT)}),
        ("crash16", "16\" crash", "crash", "c16", {"main": ("cr_edge", CYM)}),
        ("crash16bow", "16\" crash, bow", "crash", "c16", {"main": ("cr_bow", CYM)}),
        ("crash16brush", "16\" crash, brushes", "crash", "c16", {"main": ("cr_brush", CYM)}),
        ("ride20", "20\" ride", "ride", "r20", {"main": ("ride_bow", CYM), "bell": ("ride_bell", CYM), "edge": ("ride_edge", CYM)}),
        ("ride20brush", "20\" ride, brushes", "ride", "r20", {"main": ("ride_brush", CYM), "bell": ("ride_bell", CYM)}),
    ]
    checkout(repo, [f"/Samples/{folder}/{mic}/*/{art}_vl*" for *_, folder, zs in spec for art, mm in zs.values() for mic in mm])
    pieces = []
    for pid, name, kind, folder, zones in spec:
        zd = {}
        for zone, (art, mm) in zones.items():
            hits = {}
            first = next(iter(mm))
            for f in files_under(repo, f"Samples/{folder}/{first}"):
                m = re.match(rf"{art}_vl(\d+)_rr(\d+)\.flac$", os.path.basename(f))
                if not m: continue
                rr = int(m.group(2))
                hits[(int(m.group(1)), rr)] = [(os.path.join(repo, "Samples", folder, mic, f"rr{rr}", os.path.basename(f)), g, place, mic)
                                              for mic, (g, place) in mm.items()]
            zd[zone] = layered(hits, rr_for(kind, zone))
        pieces.append({"id": pid, "name": name, "kind": kind, "zones": zd})
    return {"id": "unruly", "name": "Unruly (Karoryfer)", "licence": "CC0 1.0",
            "credits": "Unruly Drums by Karoryfer Samples (karoryfer.com), CC0. Left/right overheads.", "pieces": pieces}

def smdrums():
    repo = os.path.join(SRC, "SMDrums")
    D, C = "Samples/SMDrum Stereo (Samples)", "Samples/SMD Cymbals Stereo (Samples)"
    def folder_hits(rel, name_re=None, max_rr=MAX_RR):
        hits = {}
        for f in files_under(repo, rel):
            b = os.path.basename(f)
            if not b.lower().endswith(".wav") or (name_re and not re.search(name_re, b)): continue
            m = re.match(r"(\d+)_.*?RR(\d+)\.wav$", b)
            if not m: continue
            hits[(int(m.group(1)), int(m.group(2)))] = [(f, 1.0, "c", "stereo")]
        return layered(hits, max_rr)
    spec = [
        ("kick", "kick", "kick", {"main": (f"{D}/Kik_Stereo", None)}),
        ("snare65", "6.5\" snare", "snare", {"main": (f"{D}/Snare65_Reg_Stereo", None), "rimshot": (f"{D}/RimShot_Stereo", None), "sidestick": (f"{D}/SideStick_Stereo", None)}),
        ("snare65nr", "6.5\" snare, no ring", "snare", {"main": (f"{D}/Snare65_NR_Stereo", None), "rimshot": (f"{D}/RimShot_Stereo", None), "sidestick": (f"{D}/SideStick_Stereo", None)}),
        ("snare67nr", "7\" snare, no ring", "snare", {"main": (f"{D}/Snare67_NR_Stereo", None), "rimshot": (f"{D}/RimShot_Stereo", None)}),
        ("tom1", "rack tom 1", "tom", {"main": (f"{D}/Toms_Stereo", r"_Tom1_")}),
        ("tom2", "rack tom 2", "tom", {"main": (f"{D}/Toms_Stereo", r"_Tom2_")}),
        ("tom3", "floor tom 1", "tom", {"main": (f"{D}/Toms_Stereo", r"_Tom3_")}),
        ("tom4", "floor tom 2", "tom", {"main": (f"{D}/Toms_Stereo", r"_Tom4_")}),
        ("hat", "hi-hat", "hihat", {"closed": (f"{C}/Hi-Hat (Samples)/01 Hat Tight 1", None), "pedal": (f"{C}/Hi-Hat (Samples)/05 Hat, Foot", None),
                                   "open": (f"{C}/Hi-Hat (Samples)/03 Hat, Open", None), "half": (f"{C}/Hi-Hat (Samples)/02 Hat, Loose", None),
                                   "splash": (f"{C}/Hi-Hat (Samples)/04 Hat, Foot, Open", None)}),
        ("crash13", "13\" crash", "crash", {"main": (f"{C}/Crash (Samples)/Crash 13 (Samples)", None)}),
        ("crash15", "15\" crash", "crash", {"main": (f"{C}/Crash (Samples)/Crash 15 (Samples)", None)}),
        ("crash16", "16\" crash", "crash", {"main": (f"{C}/Crash (Samples)/Crash 16 (Samples)", None)}),
        ("crash17", "17\" crash", "crash", {"main": (f"{C}/Crash (Samples)/Crash 17 (Samples)", None)}),
        ("china", "china", "china", {"main": (f"{C}/Crash (Samples)/China Cymbal (Samples)", None)}),
        ("ride20", "20\" ride", "ride", {"main": (f"{C}/Ride (Samples)/Ride 20 (Samples)", None), "bell": (f"{C}/Ride (Samples)/Ride 20 Bell (Samples)", None)}),
        ("ride17", "17\" ride", "ride", {"main": (f"{C}/Ride (Samples)/Ride 17 (Samples)", None), "bell": (f"{C}/Ride (Samples)/Ride 17 Bell (Samples)", None)}),
    ]
    checkout(repo, ["/" + z[0] + "/" for *_, zs in spec for z in zs.values()])
    pieces = [{"id": pid, "name": name, "kind": kind, "zones": {zone: folder_hits(rel, rx, rr_for(kind, zone)) for zone, (rel, rx) in zs.items()}}
              for pid, name, kind, zs in spec]
    return {"id": "smdrums", "name": "SM Drums (deeply sampled)", "licence": "Public domain",
            "credits": "SM Drums by Scott McLean, Tod Stillwell and Suleiman Ali: deeply sampled free drums, public domain.",
            "pieces": pieces}

def frankensnare():
    repo = os.path.join(SRC, "karoryfer.frankensnare")
    SN = {"top": 1.0, "btm": 0.45, "oh": 0.5}
    spec = [
        ("ash10", "10x6 ash", {"main": "10_basic"}), ("steel12", "12x5 steel", {"main": "12_basic"}),
        ("birch13", "13x9 birch", {"main": "13b_basic", "rimshot": "13b_rimshot"}),
        ("birch13tamb", "13x9 birch, tambourine on top", {"main": "13b_tamb"}),
        ("maple14x5", "14x5 maple", {"main": "14d_basic"}), ("maple14x5brush", "14x5 maple, brushes", {"main": "14d_brush"}),
        ("maple14", "14x6.5 maple", {"main": "14p_basic"}), ("maple14muted", "14x6.5 maple, muted", {"main": "14p_muted"}),
        ("alu14", "14x8 aluminium", {"main": "14a_basic", "rimshot": "14a_rimshot"}), ("birch14", "14x8 birch", {"main": "14t_basic"}),
        ("sapele16", "16x7 sapele", {"main": "16_basic"}), ("birch18prep", "18x16 birch, prepared", {"main": "18_prep"}),
        ("poplar20", "20x6 poplar", {"main": "20_basic"}), ("alder20", "20x12 alder, tight", {"main": "20m_tight"}),
        ("mahogany22", "22x5 mahogany", {"main": "22_basic"}), ("mahogany22brush", "22x5 mahogany, brushes", {"main": "22_brush"}),
    ]
    checkout(repo, ["/Samples/" + f + "/" for *_, zs in spec for f in zs.values()])
    pieces = []
    for pid, name, zones in spec:
        zd = {}
        for zone, folder in zones.items():
            hits = {}
            for f in files_under(repo, f"Samples/{folder}/top"):
                b = os.path.basename(f)
                m = re.match(r"(sn|rim|ss)?_?.*?vl(\d+)_rr(\d+)\.flac$", b)
                if not m or (folder.endswith("_basic") and not b.startswith("sn_")): continue
                hits[(int(m.group(2)), int(m.group(3)))] = [(os.path.join(repo, "Samples", folder, mic, b), g, "c", mic) for mic, g in SN.items()]
            zd[zone] = layered(hits)
        pieces.append({"id": pid, "name": name, "kind": "snare", "zones": zd})
    return {"id": "frankensnare", "name": "Frankensnare (snare collection)", "licence": "CC0 1.0",
            "credits": "Frankensnare by Karoryfer Samples (karoryfer.com), CC0. Snares from the small to the huge.", "pieces": pieces}

def swirly():
    repo = os.path.join(SRC, "karoryfer.swirly-drums")
    # every hit: its close file(s) in Samples/<piece>/ (snare top + bottom...), the "wet" and "wetter" ambience of the same take
    spec = [
        ("kickmarch", "marching bass drum as kick", "kick", {"main": ("marching_kick", None)}),
        ("kickcajon", "cajon as kick", "kick", {"main": ("cajon_kick", None)}),
        ("snare", "snare, brushes", "snare", {"main": ("snare_main", None), "rimshot": ("snare_edge", None), "sidestick": ("snare_dig", None)}),
        ("hat", "hi-hat, brushes", "hihat", {"closed": ("hat_tight", None), "pedal": ("hat_foot", None), "open": ("hat_open", None),
                                            "half": ("hat_half", None), "splash": ("hat_footsplash", None)}),
        ("hatquarter", "hi-hat, a quarter open", "hihat", {"closed": ("hat_closed", None), "pedal": ("hat_foot", None), "open": ("hat_quarter", None),
                                                          "half": ("hat_sizzling", None), "splash": ("hat_footsplash", None)}),
        ("tomvhi", "8\" tom", "tom", {"main": ("tom_vhi", None)}),
        ("tommhi", "10\" tom", "tom", {"main": ("tom_mhi", None)}),
        ("tomxmed", "12\" tom", "tom", {"main": ("tom_xmed", None)}),
        ("tommlow", "13\" tom", "tom", {"main": ("tom_mlow", None)}),
        ("tomfloor", "floor tom", "tom", {"main": ("tom_floor", None)}),
        ("crash", "crash", "crash", {"main": ("crash", None)}),
        ("crashbroken", "broken crash", "crash", {"main": ("crash_broken", None)}),
        ("ride", "ride", "ride", {"main": ("ride", None)}),
        ("china", "china", "china", {"main": ("china", None)}),
        ("splash", "splash", "splash", {"main": ("splash", None)}),
        ("splashcracked", "cracked splash", "splash", {"main": ("splash_broken", None)}),
        ("cowbell", "cowbell", "cowbell", {"main": ("cowbell", None)}),
        # hand drums: play them from the tom slots
        ("djembe", "djembe (as a tom)", "tom", {"main": ("djembe", None)}),
        ("darbouka", "darbouka (as a tom)", "tom", {"main": ("darbouka", None)}),
        ("bongohi", "high bongo (as a tom)", "tom", {"main": ("hbongo", None)}),
        ("bongolo", "low bongo (as a tom)", "tom", {"main": ("lbongo", None)}),
    ]
    AMB = {"swet": 0.55, "swetter": 0.3}
    checkout(repo, [f"/Samples/{w}{z[0]}/" for *_, zs in spec for z in zs.values() for w in ("", "wet/", "wetter/")])
    pieces = []
    for pid, name, kind, zones in spec:
        zd = {}
        for zone, (folder, _) in zones.items():
            hits = {}
            for f in files_under(repo, f"Samples/{folder}"):
                m = re.search(r"_vl(\d+)_rr(\d+)(?:_[a-z]+)?\.wav$", os.path.basename(f))
                if not m: continue
                key = (int(m.group(1)), int(m.group(2)))
                hits.setdefault(key, []).append((f, 1.0, "c", "scl"))
            for key, parts in hits.items():
                # the ambience folders mirror the close files (one per close mic of the take)
                for f, *_ in list(parts):
                    for mic, g in AMB.items():
                        w = os.path.join(repo, "Samples", "wet" if mic == "swet" else "wetter", folder, os.path.basename(f))
                        if os.path.exists(w): parts.append((w, g, "c", mic))
            zd[zone] = layered(hits, rr_for(kind, zone))
        pieces.append({"id": pid, "name": name, "kind": kind, "zones": zd})
    return {"id": "swirly", "name": "Swirly (Karoryfer)", "licence": "CC0 1.0",
            "credits": "Swirly Drums by Karoryfer Samples (karoryfer.com), CC0. Punk / indie kit played with brushes, plus hand percussion.",
            "pieces": pieces}

def gogodze():
    repo = os.path.join(SRC, "karoryfer.gogodze-phu-vol-ii")
    # seven mics on every hit: kick and snare close, a stereo pair (oh right, side left), front, window and "retro" rooms
    MICS = {"gkick": ("kick_mic", 1.0, "c"), "gsnare": ("snare_mic", 1.0, "c"), "goh": ("oh_mic", 0.8, "R"), "gside": ("side_mic", 0.8, "L"),
            "gfront": ("front_mic", 0.5, "c"), "gwndw": ("wndw_mic", 0.4, "c"), "gretro": ("retro_mic", 0.3, "c")}
    def drop(**g): return {k: v for k, v in MICS.items() if g.get(k, True)}
    KICK, SNARE = drop(gsnare=False), drop(gkick=False)
    spec = [
        ("kick", "kick", "kick", {"main": ("ks", KICK)}),
        ("snare", "snare", "snare", {"main": ("sc", SNARE), "rimshot": ("se", SNARE), "sidestick": ("ss", SNARE)}),
        ("hat", "hi-hat", "hihat", {"closed": ("hc", SNARE), "pedal": ("hf", SNARE), "open": ("ho", SNARE), "half": ("hh", SNARE)}),
        ("hattight", "hi-hat, tight", "hihat", {"closed": ("ht", SNARE), "pedal": ("hf", SNARE), "open": ("hl", SNARE), "half": ("hh", SNARE)}),
        ("tomhi", "high tom", "tom", {"main": ("th", SNARE)}),
        ("tommid", "mid tom", "tom", {"main": ("tm", SNARE)}),
        ("tomlo", "floor tom", "tom", {"main": ("tl", SNARE)}),
    ]
    checkout(repo, [f"/Samples/{folder}/" for folder, *_ in MICS.values()])
    pieces = []
    for pid, name, kind, zones in spec:
        zd = {}
        for zone, (art, mm) in zones.items():
            hits = {}
            for f in files_under(repo, "Samples/kick_mic"):
                m = re.match(rf"{art}_vl(\d+)_rr(\d+)\.wav$", os.path.basename(f))
                if not m: continue
                b = os.path.basename(f)
                hits[(int(m.group(1)), int(m.group(2)))] = [(os.path.join(repo, "Samples", folder, b), g, place, mic)
                                                            for mic, (folder, g, place) in mm.items()]
            zd[zone] = layered(hits, rr_for(kind, zone))
        pieces.append({"id": pid, "name": name, "kind": kind, "zones": zd})
    return {"id": "gogodze", "name": "Gogodze Phu II (Karoryfer)", "licence": "CC0 1.0",
            "credits": "Gogodze Phu Vol II by Karoryfer Samples (karoryfer.com), CC0. A small kit with seven mics, from lo-fi rooms to close.",
            "pieces": pieces}

def vcsl():
    """Percussion from the Versilian Community Sample Library (VCSL, CC0): cowbells and tambourines with proper levels
    and several takes each (the drum libraries have few of them, and Virtuosity's tambourine is very quiet)."""
    repo = os.path.join(SRC, "VCSL")
    base = "Idiophones/Struck Idiophones"
    checkout(repo, [f"/{base}/Cowbells/", f"/{base}/Tambourine 1/", f"/{base}/Tambourine 2/", f"/{base}/Tambourine 3 - Legacy/",
                    f"/{base}/Tambourine 4 - Legacy/", f"/{base}/Tambourine 5 - Legacy/"])
    def take(folder, pattern):
        """{(velocity layer, take): parts} from the files in folder whose names match pattern (groups: layer?, take?)"""
        hits = {}
        for f in sorted(files_under(repo, f"{base}/{folder}")):
            m = re.match(pattern, os.path.basename(f))
            if not m: continue
            vl = int(m.group("v")) if "v" in m.groupdict() and m.group("v") else 1
            rr = int(m.group("r")) if "r" in m.groupdict() and m.group("r") else 1
            while (vl, rr) in hits: rr += 10   # two strokes with the same numbers: both kept
            hits[(vl, rr)] = [(f, 1.0, "c", "close")]
        return hits
    pieces = []
    def add(pid, name, kind, hits):
        if hits: pieces.append({"id": pid, "name": name, "kind": kind, "zones": {"main": layered(hits)}})
    cb1 = take("Cowbells", r"Cowbell1_Hit_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$")
    for (v, r), parts in take("Cowbells", r"Cowbell1_Normal_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$").items(): cb1[(v, r + 1)] = parts
    add("cowbell1", "cowbell, open", "cowbell", cb1)
    add("cowbell2", "cowbell 2, higher", "cowbell", take("Cowbells", r"Cowbell2_Normal_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$"))
    muted = take("Cowbells", r"Cowbell1_Muted_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$")
    for (v, r), parts in take("Cowbells", r"Cowbell2_Muted_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$").items(): muted[(v, r + 1)] = parts
    add("cowbellmuted", "cowbell, muted", "cowbell", muted)
    add("tamb1", "tambourine, hit", "tambourine", take("Tambourine 1", r"Tamb1_Hit_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$"))
    add("tamb2", "tambourine 2, hit", "tambourine", take("Tambourine 2", r"Tamb2_Hit_v(?P<v>\d+)_rr(?P<r>\d+)_Mid\.wav$"))
    add("tamb3", "tambourine, bright (8 takes)", "tambourine", take("Tambourine 5 - Legacy", r"tamb3_rr(?P<r>\d+)\.wav$"))
    add("tamb4", "tambourine, dark", "tambourine", take("Tambourine 4 - Legacy", r"tamb2_rr(?P<r>\d+)\.wav$"))
    updown = take("Tambourine 3 - Legacy", r"tambourine_down_rr(?P<r>\d+)\.wav$")
    for (v, r), parts in take("Tambourine 3 - Legacy", r"tambourine_up_rr(?P<r>\d+)\.wav$").items(): updown[(v, r + 2)] = parts
    add("tambupdown", "tambourine, down and up strokes", "tambourine", updown)
    return {"id": "vcsl", "name": "VCSL percussion (cowbells, tambourines)", "licence": "CC0 1.0",
            "credits": "Versilian Community Sample Library (VCSL) by Versilian Studios and contributors. CC0.",
            "pieces": pieces}

LIBS = {"bigrusty": big_rusty, "virtuosity": virtuosity, "unruly": unruly, "smdrums": smdrums, "frankensnare": frankensnare, "swirly": swirly, "gogodze": gogodze, "vcsl": vcsl}

# ------------------------------------------------------------------ build
def finish_window(x, max_s):
    """like finish(), but returns (start, length, fade) so every mic of a hit is cut the same way"""
    a = np.max(np.abs(x), axis=1)
    peak = a.max() + 1e-9
    start = max(0, int(np.argmax(a > peak * 0.02)) - SR // 1000)
    y = x[start:start + int(max_s * SR)]
    env = np.maximum.accumulate(np.max(np.abs(y), axis=1)[::-1])[::-1]
    quiet = np.nonzero(env < peak * 10 ** (-62 / 20))[0]
    n = max(quiet[0], SR // 20) if len(quiet) else len(y)
    fade = min(n // 3, int((0.25 if max_s > 5 else 0.03) * SR))
    return start, n, fade

def cut(x, start, n, fade):
    y = x[start:start + n].copy()
    if len(y) < n: y = np.pad(y, ((0, n - len(y)), (0, 0)))
    if fade > 0: y[-fade:] *= np.linspace(1, 0, fade)[:, None]
    return y

for pack_id, fn in LIBS.items():
    if ONLY and pack_id not in ONLY: continue
    if FULL and pack_id in ("smdrums", "vcsl"): continue   # only premixed stereo exists for SM Drums; VCSL has one mic
    pack = fn()
    if FULL:
        pack["id"] = pack_id + "-full"
    d = os.path.join(OUT, pack["id"])
    os.makedirs(d, exist_ok=True)
    out_pieces = []
    for pc in pack["pieces"]:
        zones = {}
        for zone, hits in pc["zones"].items():
            rendered = []
            for i, parts in enumerate(hits):
                x = mix(parts)
                if x is None: continue
                if not FULL:
                    x = finish(x, tail_for(pc["kind"], zone))
                    fname = f"{pc['id']}_{zone}_{i:02d}.flac"
                    write_flac(os.path.join(d, fname), x)
                    rendered.append(({"file": fname}, attack_db(x.mean(axis=1))))
                    continue
                # Full: the same cut for every mic group, measured on the blend
                start, n, fade = finish_window(x, tail_for(pc["kind"], zone))
                files = {}
                for grp in GROUPS:
                    sub = [p for p in parts if MIC_GROUP.get(p[3]) == grp]
                    y = mix(sub) if sub else None
                    if y is None: continue
                    fname = f"{pc['id']}_{zone}_{i:02d}_{grp}.flac"
                    write_flac(os.path.join(d, fname), cut(y, start, n, fade))
                    files[grp] = fname
                if files:
                    rendered.append(({"files": files}, attack_db(cut(x, start, n, fade).mean(axis=1))))
            if not rendered: continue
            lo, hi = min(r[1] for r in rendered), max(r[1] for r in rendered)
            zones[zone] = sorted((dict(h, vel=int(round(10 + (117 * (db - lo) / (hi - lo) if hi > lo + 0.5 else 100))))
                                  for h, db in rendered), key=lambda h: h["vel"])
        if zones:
            out_pieces.append({"id": pc["id"], "name": pc["name"], "kind": pc["kind"], "zones": zones})
            print(f"{pack['id']}/{pc['id']:16s} {pc['kind']:10s} " + ", ".join(f"{z} {len(h)}" for z, h in zones.items()), flush=True)
    meta = {k: pack[k] for k in ("id", "name", "licence", "credits")}
    meta["version"] = 3 if FULL else 2
    if FULL: meta["mics"] = GROUPS
    meta["pieces"] = out_pieces
    json.dump(meta, open(os.path.join(d, "pack.json"), "w"), indent=1)
    open(os.path.join(d, "LICENSE.txt"), "w").write(pack["credits"] + "\nLicence: " + pack["licence"] + "\n")
    zpath = os.path.join(OUT, f"PercForge-{pack['id']}.zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_STORED) as z:
        for f in sorted(os.listdir(d)):
            z.write(os.path.join(d, f), f)
    print(f"== {pack['id']}: {len(out_pieces)} pieces, {os.path.getsize(zpath) / 1e6:.0f} MB", flush=True)
