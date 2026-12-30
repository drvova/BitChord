"""Two hex digits for each number. The dish: 80 is the face of the key, less is darker, more is lighter. The knob: grey and alpha. The glass and the glow: alpha. A cap: as the knob. The pit, the slot and the grain: as the dish."""
import pathlib, sys
import cv2, numpy as np

out, app = map(pathlib.Path, sys.argv[1:])
def got(name, w, h): return cv2.resize(cv2.imread(str(out / f"{name}.png"), cv2.IMREAD_UNCHANGED).astype(np.float32) / 255, (w, h), interpolation=cv2.INTER_AREA)
def hexed(x): return "".join(f"{n:02x}" for n in np.clip(np.round(x * 255), 0, 255).astype(int).ravel())

# The face without the dish is what its left and right edges show.
dish = got("dish", 80, 80)[..., :3].mean(2)
face = (dish[:, 1:4].mean(1) + dish[:, -4:-1].mean(1)) / 2
off = dish / face[:, None] - 1
y, x = np.mgrid[0:80, 0:80] / 79 * 2 - 1
off *= np.clip((0.97 - np.hypot(x, y)) / 0.07, 0, 1)
dish = np.where(np.abs(off) < 0.012, 128 / 255, np.clip(off * 0.9 + 128 / 255, 0, 1))

knob = got("knob", 96, 96)
a = knob[..., 3]
knob = np.stack([np.where(a > 0, knob[..., :3].mean(2), 0), a], 2)
glass = got("glass", 256, 32)[..., :3].mean(2)
glass = np.clip(glass / max(glass.max(), 1e-3) * 0.34, 0, 1)
# The light is out before the round corners, brightest a third of the way along.
along = np.linspace(0, 1, 256)
ease = lambda k: (lambda k: k * k * (3 - 2 * k))(np.clip(k, 0, 1))
glass *= ease((along - 0.05) / 0.3) * ease((0.95 - along) / 0.6)
glass[glass < 0.012] = 0


def grey(name, w, h):
    x = got(name, w, h)
    return np.stack([np.where(x[..., 3] > 0, x[..., :3].mean(2), 0), x[..., 3]], 2)
upright, lying, switch, bead = grey("upright", 80, 48), grey("lying", 48, 80), grey("switch", 48, 48), grey("bead", 64, 64)

# The plate around the window is 128; darker and lighter than it are less and more. Its left end, and one line of what is between the ends.
pit = got("pit", 264, 72)[..., :3].mean(2)
# The floor is flat: only what falls on it from the edge is kept, and of the edge its light. The plate is not the window's.
y, x = np.mgrid[0:72, 0:264] / 2 + 0.25
q = np.stack([np.abs(x - 66) - 55, np.abs(y - 18) - 7])
deep = 9 - np.hypot(*np.maximum(q, 0)) - np.minimum(q.max(0), 0)
floor, edge = pit / np.median(pit[36:52, 60:200]) - 1, pit / pit[34:38, 0].mean() - 1
inner = ease((deep - 1.2) / 0.8)
off = np.minimum(floor, 0) * inner + edge * (1 - inner)
off = cv2.GaussianBlur((np.sign(off) * np.maximum(np.abs(off) - 0.05, 0)).astype(np.float32), (0, 0), 0.8) * np.clip(deep * 2, 0, 1)
pit = np.clip(np.where(off > 0, off * 1.6, off) * 0.5 + 128 / 255, 0, 1)
pit = np.concatenate([pit[4:68, 4:40], pit[4:68, 120:144].mean(1, keepdims=True)], 1)
# The channel of a slider, 3 to a point: its left end, 12 wide and 16 high, and one line of what is between the ends. Only what is inside it.
slot = got("slot", 192, 48)[..., :3].mean(2)
y, x = np.mgrid[0:48, 0:192] / 3 + 1 / 6
deep = 6 - np.hypot(np.maximum(np.abs(x - 32) - 24, 0), y - 8)
off = (slot / np.median(slot[22:27, 60:130]) - 1) * np.clip(deep * 1.5, 0, 1)
slot = np.clip(np.where(np.abs(off) < 0.012, 0, off) * 0.9 + 128 / 255, 0, 1)
slot = np.concatenate([slot[:, :36], slot[:, 84:108].mean(1, keepdims=True)], 1)
glow = got("glow", 48, 64)[..., :3].mean(2)
glow = np.clip(glow / glow.max(), 0, 1)
y, x = np.mgrid[0:64, 0:48]
glow *= ease(np.minimum(x, 47 - x) / 22) * ease(np.minimum(y - 3, 61 - y) / 12)

# The grain without what is wider than it, its ends laid over each other so that it goes on for ever.
g = got("grain", 160, 120)[..., :3].mean(2)
g = g / cv2.GaussianBlur(g, (0, 0), 6) - 1
over = np.linspace(0, 1, 16)
g[:, :16] = g[:, :16] * np.sqrt(over) + g[:, 128:144] * np.sqrt(1 - over)
g[:16] = g[:16] * np.sqrt(over)[:, None] + g[96:112] * np.sqrt(1 - over)[:, None]
grain = np.clip(g[:96, :128] / g.std() * 0.16 + 128 / 255, 0, 1)

all_ = (("DISH", dish), ("KNOB", knob), ("GLASS", glass), ("UPRIGHT", upright), ("LYING", lying), ("SWITCH", switch), ("BEAD", bead), ("PIT", pit), ("SLOT", slot), ("GLOW", glow), ("GRAIN", grain))
(app / "metal_art.blood").write_text("/// Written by `look/metal/metal.sh`: do not edit.\nnamespace bitchord.app\n" + "".join(f'priv const METAL_{n}: str = "{hexed(x)}"\n' for n, x in all_))
