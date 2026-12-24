#!/usr/bin/env python3
"""Make PercForge's konnakol voice pack from one recording of your own voice.

Record yourself saying the ten syllables with a short pause (~0.3 s) between them, first plainly, then accented:

    Ta  Ka  Ki  Di  Mi  Gi  Na  Thom  Jo  Nu      Ta! Ka! Ki! Di! Mi! Gi! Na! Thom! Jo! Nu!

(only the plain ten works too). Any format ffmpeg reads. Then:

    PercForge/tools/make_voice_pack.py take.wav            # -> PercForge-konnakol-voice.zip next to it

and in PercForge: Build kit page -> "Install from zip..." -> that zip.
"""
import argparse, io, json, os, subprocess, sys, wave, zipfile
import numpy as np

SYLLABLES = ["Ta", "Ka", "Ki", "Di", "Mi", "Gi", "Na", "Thom", "Jo", "Nu"]
RATE = 48000


def read_audio(path):
    if not os.path.isfile(path):
        sys.exit(f"No file {path}: give the path of your recording (render it from REAPER first).")
    r = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", str(RATE), "-f", "f32le", "-"],
                       capture_output=True)
    if r.returncode != 0:
        sys.exit(f"ffmpeg could not read {path}:\n{r.stderr.decode(errors='replace').strip()}")
    return np.frombuffer(r.stdout, dtype=np.float32).copy()


def find_syllables(x, gap_s, floor_db):
    hop = RATE // 100   # 10 ms
    n = len(x) // hop
    env = np.sqrt(np.mean(x[: n * hop].reshape(n, hop) ** 2, axis=1) + 1e-12)
    db = 20 * np.log10(env)
    on = db > db.max() + floor_db
    segs, start, quiet = [], None, 0
    gap = int(gap_s * 100)
    for i, v in enumerate(on):
        if v:
            if start is None:
                start = i
            quiet = 0
        elif start is not None:
            quiet += 1
            if quiet >= gap:
                segs.append((start, i - quiet + 1))
                start, quiet = None, 0
    if start is not None:
        segs.append((start, n - quiet))
    segs = [(a, b) for a, b in segs if b - a >= 4]   # >= 40 ms: clicks and breaths out
    return [(max(0, a * hop - RATE // 200), min(len(x), b * hop + RATE // 50)) for a, b in segs]


def to_wav(y):
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((np.clip(y, -1, 1) * 32767).astype("<i2").tobytes())
    return buf.getvalue()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("take", help="your recording")
    ap.add_argument("-o", "--out", help="zip to write (default: PercForge-konnakol-voice.zip next to the take)")
    ap.add_argument("--gap", type=float, default=0.12, help="shortest pause between syllables, seconds (0.12)")
    ap.add_argument("--floor", type=float, default=-35.0, help="what counts as silence, dB under the loudest (-35)")
    a = ap.parse_args()

    x = read_audio(a.take)
    segs = find_syllables(x, a.gap, a.floor)
    if len(segs) not in (10, 20):
        sys.exit(f"Found {len(segs)} syllables, expected 10 or 20. Leave longer pauses, or try --gap / --floor "
                 f"(found at: {', '.join(f'{s / RATE:.2f}s' for s, _ in segs)})")

    out = a.out or os.path.join(os.path.dirname(os.path.abspath(a.take)), "PercForge-konnakol-voice.zip")
    fade = RATE // 100
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        files = []
        for k, (s, e) in enumerate(segs):
            loud = k >= 10
            y = x[s:e].copy()
            y[:RATE // 400] *= np.linspace(0, 1, RATE // 400)
            y[-fade:] *= np.linspace(1, 0, fade)
            y *= (0.7 if loud else 0.5) / max(1e-6, np.abs(y).max())   # accented ones a little louder
            name = SYLLABLES[k % 10] + ("_loud" if loud else "") + ".wav"
            z.writestr(name, to_wav(y))
            files.append(name)
        z.writestr("pack.json", json.dumps({"id": "konnakol-voice", "name": "Konnakol voice", "files": files}, indent=1))
    print(f"{len(segs)} syllables -> {out}")


if __name__ == "__main__":
    main()
