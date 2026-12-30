#!/usr/bin/env python3
"""Looks at every page of the app the way `look/README.md` says.

    look.py walk  LOOK OUT [--quick]      pictures of every page, in each language, theme and size
    look.py check OUT                     what is wrong on them: OUT/report.txt, and OUT/marked/ with it drawn in
    look.py keep  OUT KEPT                keeps the pictures of the English walks as the ones to compare with
    look.py diff  OUT KEPT                what moved since: OUT/diff.txt, and OUT/moved/

It needs opencv-python-headless and numpy.
"""
import json, os, pathlib, shutil, subprocess, sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
import cv2
import numpy as np

LANGUAGES = "en de es fa fr he hi id it ja ko pl pt ru sv th tr vi zh-CN zh-TW".split()
FULL = [("en", w, h, t, f) for w, h, f in [(320, 640, "phone"), (390, 844, "phone"), (844, 390, "phone"), (820, 1180, "phone"), (960, 640, "desk"), (1440, 900, "desk"), (1920, 1080, "desk"), (1280, 720, "tv")] for t in ("dark", "light")]
WALKS = FULL + [(l, 360, 780, "dark", "phone") for l in LANGUAGES if l != "en"] + [(l, 960, 640, "dark", "desk") for l in ("de", "ru")]
QUICK = [("en", 390, 844, "dark", "phone"), ("de", 320, 640, "light", "phone")]
# Pixels to a point.
SCALE = 2
# How large a thing to press has to be, for a finger and for the pointer of a computer.
FINGER, POINTER = 36.0, 28.0
# What is meant to be so: a shelf goes on past the edge, and the lines that aren't sung are blurred.
MEANT = {("home-queue", "off the screen"), ("home-queue", "cut off at the side"), ("library-lyrics", "hard to read"), ("library-lyrics", "words on words"), ("home", "off the screen"), ("explore", "off the screen"), ("radio", "off the screen"), ("home", "cut off at the side"), ("explore", "cut off at the side"), ("radio", "cut off at the side"), ("player-lyrics", "hard to read"), ("player-lyrics", "words on words"),
         # Each language by its own name, for which Linux needs a font it may not have. Blood draws bars for them then.
         ("menu-speech", "hard to read"), ("menu-tongue", "hard to read")}

# The lyrics of `main.blood`. They are blurred until they are sung, and those that are sung are drawn more than once.
SUNG = " | ".join(["The harbour lights are coming on", "And every window is a star", "I left the engine running low", "To hear how far away you are", "Hold on", "Paper satellites above the bay", "Folding in the evening air", "They never fall, they only sway"])


def walk(look, out, quick):
    look, out = pathlib.Path(look).resolve(), pathlib.Path(out).resolve()
    fonts = pathlib.Path(__file__).resolve().parents[1] / "assets/fonts"
    # In other letters nothing is where it was.
    if not fonts.is_dir(): sys.exit(f"the letters of the app aren't in {fonts}")

    def one(job):
        lang, w, h, theme, form = job
        to = out / f"{lang}-{w}x{h}-{theme}-{form}"
        shutil.rmtree(to, ignore_errors=True)
        to.mkdir(parents=True)
        env = dict(os.environ, BITCHORD_FONTS=str(fonts), HOME=str(to), LP_NUM_THREADS="1")
        try:
            # The flag is for Blood's window: it draws without a screen, two pixels to a point.
            r = subprocess.run([str(look), str(to), lang, str(w), str(h), theme, form, "--headless-daemon"], env=env, capture_output=True, text=True, timeout=300)
            return to.name, r.returncode or ("no picture" in r.stderr), r.stderr[-400:]
        except subprocess.TimeoutExpired:
            return to.name, -1, "took too long"

    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        for name, code, says in pool.map(one, QUICK if quick else WALKS):
            print(name, "ok" if code == 0 else f"FAILED {code}: {says}", flush=True)


def lightness(p):
    c = p[..., 2::-1].astype(np.float32) / 255
    c = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    return c @ np.array([0.2126, 0.7152, 0.0722], np.float32)


def meet(a, b):
    x, y = max(a[0], b[0]), max(a[1], b[1])
    return [x, y, max(0.0, min(a[0] + a[2], b[0] + b[2]) - x), max(0.0, min(a[1] + a[3], b[1] + b[3]) - y)]


def judge(page, picture, least=FINGER):
    """What is wrong with one page: (what, how much, where, text)."""
    high, wide = (x / SCALE for x in picture.shape[:2])
    whole = [0, 0, wide, high]
    out = []
    light = lightness(picture)
    seen = []
    grounds = [(g["over"], g["n"], g["end"], meet(g["at"], g["clip"]) if g["clip"] else g["at"]) for g in page["grounds"]]

    def hidden(x, r):
        """Something drawn later lies on it, as a sheet does, or the bars."""
        for over, n, end, at in grounds:
            if (over, n) <= (x["over"], x["n"]) or (n <= x["n"] < end): continue
            m = meet(r, at)
            if m[2] > 1 and m[3] > 1: return True
        return False

    for t in page["texts"]:
        text = t["text"].strip()
        if not text: continue
        r = t["at"]
        cut = meet(r, t["clip"]) if t["clip"] else r
        on = meet(cut, whole)
        if on[2] < 1 or on[3] < 1 or hidden(t, on): continue
        if t["natural"] > r[2] + 1.5 and "\n" not in text and r[3] < t["pt"] * 1.9: out.append(("wider than its place", t["natural"] - r[2], r, text))
        if r[0] < -0.5 or r[0] + r[2] > wide + 0.5: out.append(("off the screen", max(-r[0], r[0] + r[2] - wide), r, text))
        elif cut[2] < r[2] - 1.0: out.append(("cut off at the side", r[2] - cut[2], r, text))
        if on[3] > r[3] - 1: seen.append((on, text, t["over"], t["pt"], t["natural"], r[2] > t["natural"] + 40))
    # Contrast, where nothing that floats is in the way.
    for on, text, over, pt, natural, left in seen:
        on = [on[0], on[1], min(on[2], natural + 4), on[3]] if left else on
        x0, y0, x1, y1 = (int(round(v * SCALE)) for v in (on[0], on[1], on[0] + on[2], on[1] + on[3]))
        part = light[y0:y1, x0:x1]
        if part.size < 40: continue
        ground = float(np.median(part))
        away = np.abs(part - ground)
        # The heart of the strokes: a short word is only a few of the pixels of a wide field.
        ink = float(np.median(part[away >= 0.8 * np.quantile(away, 0.999)]))
        if pt >= 20 and text in SUNG: continue
        c = (max(ink, ground) + 0.05) / (min(ink, ground) + 0.05)
        if c < (3.0 if pt >= 18 else 3.5): out.append(("hard to read", c, on, text))
    # Words that lie on other words.
    for i in range(len(seen)):
        for j in range(i + 1, len(seen)):
            # A line that is sung is drawn more than once.
            if seen[i][2] != seen[j][2] or seen[i][1] == seen[j][1]: continue
            if min(seen[i][3], seen[j][3]) >= 20 and seen[i][1] in SUNG and seen[j][1] in SUNG: continue
            m = meet(seen[i][0], seen[j][0])
            if m[2] > 2 and m[3] > min(seen[i][3], seen[j][3]) * 0.45: out.append(("words on words", m[3], m, f"{seen[i][1]} / {seen[j][1]}"))
    places = [t["at"] for t in page["taps"]]
    for t in page["taps"]:
        r = t["at"]
        # What it says under a button, and does the same.
        if any(b[3] >= least and 0 <= r[1] - b[1] - b[3] < 8 and b[0] < r[0] + r[2] / 2 < b[0] + b[2] for b in places): continue
        on = meet(meet(r, t["clip"]) if t["clip"] else r, whole)
        if on[2] > 1 and on[3] > r[3] - 1 and on[2] > r[2] - 1 and min(r[2], r[3]) < least and not hidden(t, on): out.append(("small for a finger", min(r[2], r[3]), r, ""))
    for f in page["found"]:
        if f["rule"] in ("content_overflow", "zero_size_interactive", "text_below_6pt", "canvas_overflow") and meet(f["at"], whole)[2] > 0: out.append((f["rule"], f["measured"], f["at"], f["detail"]))
    return [x for x in out if (page["name"], x[0]) not in MEANT]


def check_folder(folder):
    lines, marked = [], folder.parent / "marked"
    for line in (folder / "pages.jsonl").read_text().splitlines():
        page = json.loads(line)
        picture = cv2.imread(str(folder / f"{page['name']}.png"))
        if picture is None:
            lines.append((folder.name, page["name"], "no picture"))
            continue
        wrong = judge(page, picture, POINTER if folder.name.endswith("desk") else FINGER)
        for what, much, r, text in wrong:
            lines.append((folder.name, page["name"], what, f"{much:.1f}", str([round(x) for x in r]), text[:90]))
            x, y, w, h = (int(round(v * SCALE)) for v in r)
            cv2.rectangle(picture, (x - 2, y - 2), (x + w + 2, y + h + 2), (60, 60, 255), 2)
        if wrong: cv2.imwrite(str(marked / f"{folder.name}.{page['name']}.png"), picture)
    return lines


def check(out):
    out = pathlib.Path(out)
    marked = out / "marked"
    shutil.rmtree(marked, ignore_errors=True)
    marked.mkdir()
    with ProcessPoolExecutor(initializer=cv2.setNumThreads, initargs=(1,)) as pool:
        lines = [x for some in pool.map(check_folder, sorted(p.parent for p in out.glob("*/pages.jsonl"))) for x in some]
    (out / "report.txt").write_text("".join("\t".join(x) + "\n" for x in lines))
    for what, n in Counter(x[2] for x in lines).most_common(): print(f"{n:6} {what}")
    print("report:", out / "report.txt")
    return 1 if lines else 0


def keep_one(job):
    p, to = job
    to.parent.mkdir(parents=True, exist_ok=True)
    cv2.imwrite(str(to), cv2.imread(str(p)), [cv2.IMWRITE_WEBP_QUALITY, 90])


def keep(out, kept):
    with ProcessPoolExecutor() as pool:
        list(pool.map(keep_one, [(p, pathlib.Path(kept) / p.parent.name / f"{p.stem}.webp") for p in pathlib.Path(out).glob("en-*/*.png")]))


def diff_one(job):
    was, out = job
    name = (was.parent.name, was.stem)
    now = out / name[0] / f"{name[1]}.png"
    if not now.exists(): return (*name, "gone") if now.parent.exists() else None
    a, b = cv2.imread(str(was)), cv2.imread(str(now))
    if a.shape != b.shape: return (*name, "another size")
    d = cv2.absdiff(cv2.GaussianBlur(a, (3, 3), 0), cv2.GaussianBlur(b, (3, 3), 0)).max(axis=2)
    spots = cv2.dilate((d > 26).astype(np.uint8), np.ones((9, 9), np.uint8))
    n, _, stats, _ = cv2.connectedComponentsWithStats(spots)
    boxes = [s[:4] for s in stats[1:n] if (d[s[1]:s[1] + s[3], s[0]:s[0] + s[2]] > 26).sum() > 12]
    if not boxes: return None
    for x, y, w, h in boxes: cv2.rectangle(b, (x, y), (x + w, y + h), (60, 60, 255), 2)
    cv2.imwrite(str(out / "moved" / f"{name[0]}.{name[1]}.png"), np.hstack([a, np.full((a.shape[0], 12, 3), 127, np.uint8), b]))
    return (*name, f"{len(boxes)} places", f"{100 * (d > 26).mean():.2f}% of it")


def diff(out, kept):
    """Marks what isn't where it was. A shade more or less, as another driver draws it, is no difference."""
    out, kept = pathlib.Path(out), pathlib.Path(kept)
    moved = out / "moved"
    shutil.rmtree(moved, ignore_errors=True)
    moved.mkdir()
    with ProcessPoolExecutor(initializer=cv2.setNumThreads, initargs=(1,)) as pool:
        lines = ["\t".join(x) for x in pool.map(diff_one, [(p, out) for p in sorted(kept.glob("*/*.webp"))]) if x]
    (out / "diff.txt").write_text("".join(x + "\n" for x in lines))
    print("\n".join(lines) or "nothing moved")
    return 1 if lines else 0


if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    if a[:1] == ["walk"] and len(a) == 3: sys.exit(walk(a[1], a[2], "--quick" in sys.argv))
    if a[:1] == ["check"] and len(a) == 2: sys.exit(check(a[1]))
    if a[:1] == ["keep"] and len(a) == 3: sys.exit(keep(a[1], a[2]))
    if a[:1] == ["diff"] and len(a) == 3: sys.exit(diff(a[1], a[2]))
    sys.exit(__doc__)
