"""56 by 56 lights, 36 times round: a hex digit each, how bright it is out of 7, and 8 more when it is a red one."""
import pathlib, sys
import cv2, numpy as np

out, app = map(pathlib.Path, sys.argv[1:])
text = "/// Written by `look/panel/panel.sh`: do not edit.\nnamespace bitchord.app\n"
for name in ("phones", "tape", "radio", "pair"):
    rows = ""
    for i in range(1, 37):
        p = cv2.resize(cv2.imread(str(out / name / f"{i}.png"), cv2.IMREAD_UNCHANGED).astype(np.float32), (56, 56), interpolation=cv2.INTER_AREA) / 255
        b, g, r, a = (p[..., k] for k in range(4))
        light = np.clip(np.maximum(np.maximum(r, g), b) * 1.15, 0, 1) * a
        n = np.where(light > 0.05, np.clip(np.round(light * 7), 1, 7), 0).astype(int)
        n += np.where((n > 0) & (r > 1.7 * g + 0.02) & (r > 0.12), 8, 0)
        rows += "".join("0123456789abcdef"[x] for x in n.ravel())
    text += f'priv const TURN_{name.upper()}: str = "{rows}"\n'
(app / "panel_art.blood").write_text(text)
