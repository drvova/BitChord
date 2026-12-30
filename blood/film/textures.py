"""The surfaces of the film: what touch and time leave on a thing.
python textures.py SCANS GROWN FOLDER

SCANS holds 049.png, 067.png and 074.png from https://textureholic.com (free to use, not to pass on, so neither they nor
what is made of them is in this repository; see README.md for which they are). GROWN holds what MapSynth
(https://github.com/xirtus/Mapsynth) made of `dark_rock` and `coast_sand_01`."""
import glob, sys
import cv2, numpy as np

scans, grown, out = sys.argv[1:4]
rng = np.random.default_rng(3)

def scan(name, n, at=(0, 0), size=3400):
    a = cv2.imread(f"{scans}/{name}.png", 0).astype(np.float32) / 255
    return cv2.resize(a[at[1]:at[1] + size, at[0]:at[0] + size], (n, n), interpolation=cv2.INTER_AREA)
def level(a, lo, hi): return np.clip((a - np.percentile(a, lo)) / (np.percentile(a, hi) - np.percentile(a, lo) + 1e-6), 0, 1)
def soft(n, s): a = cv2.GaussianBlur(rng.normal(size=(n // 8, n // 8)).astype(np.float32), (0, 0), s / 8); return level(cv2.resize(a, (n, n), interpolation=cv2.INTER_CUBIC), 2, 98)
def keep(name, a): cv2.imwrite(f"{out}/{name}.png", np.clip(a * 255, 0, 255).astype(np.uint8))

def finger(size, turn):
    """One print: ridges round a loop, worn where the finger pressed less."""
    y, x = np.mgrid[-1:1:size * 1j, -1:1:size * 1j].astype(np.float32)
    c, s = np.cos(turn), np.sin(turn); x, y = c * x - s * y, s * x + c * y
    bend = cv2.GaussianBlur(rng.normal(size=(size, size)).astype(np.float32), (0, 0), size / 9); bend /= abs(bend).max()
    way = np.hypot(x * 1.5, (y + .25) * .9) + .22 * np.maximum(y, 0) * abs(x) + bend * .10
    ridges = np.clip(.5 + .9 * np.sin(way * 62), 0, 1)
    worn = cv2.GaussianBlur(rng.normal(size=(size, size)).astype(np.float32), (0, 0), size / 40); worn = level(worn, 25, 75)
    return ridges * worn * np.clip((1 - np.hypot(x * 1.35, y)) * 5, 0, 1)

N = 2048
dust = level(scan("067", N), 90, 99.9); wear = level(scan("074", N), 70, 99.7); smear = 1 - level(scan("049", N, size=3900), 2, 90)

# A key: smooth where fingers land, dry at its rim, with fine scratches. It multiplies the roughness, .5 being as told.
y, x = np.mgrid[-.5:.5:N * 1j, -.5:.5:N * 1j]; far = np.hypot(x, y)
rubbed = np.exp(-(far / .2) ** 2)
keep("key-rough", .50 - .13 * rubbed + .10 * smear + .22 * wear + .06 * (soft(N, 30) - .5))

# Glass: a hand held it. Two prints and a wipe.
glass = .10 + .30 * smear ** 1.6 * soft(N, 160) + .55 * dust * .6
for px, py, size, turn, much in [(.62, .47, 420, .5, .30), (.30, .80, 380, -.7, .24)]:
    p = finger(size, turn); a, b = int(px * N) - size // 2, int(py * N) - size // 2
    glass[b:b + size, a:a + size] += p * much
keep("glass-rough", glass)
keep("screen-rough", .10 + .22 * smear ** 1.6 * soft(N, 200) + .35 * dust * .5)

# The grain of moulded plastic and of satin paint, and the stone behind the phone.
def one(kind, end):
    f = glob.glob(f"{grown}/*{kind}*{end}*.png"); assert f, (kind, end, glob.glob(f"{grown}/*")); return cv2.imread(f[0], cv2.IMREAD_COLOR)
sand = one("sand", "nor")
cv2.imwrite(f"{out}/grain-normal.png", cv2.resize(sand, (1024, 1024), interpolation=cv2.INTER_AREA))
cv2.imwrite(f"{out}/key-normal.png", np.tile(cv2.resize(sand, (512, 512), interpolation=cv2.INTER_AREA), (8, 8, 1)))
cv2.imwrite(f"{out}/stone.png", one("rock", "diff")); cv2.imwrite(f"{out}/stone-normal.png", one("rock", "nor")); cv2.imwrite(f"{out}/stone-rough.png", one("rock", "rough"))
