#!/usr/bin/env python3
"""make_skin.py - builds skins/ (TUI.json, Q-Links.json and PNGs) from ../ui.json plus the touchable pedal controls.

    python art/make_skin.py [--sdk PATH_TO_SDK] [--params params.json]

Uses the SDK's gen_ui.py for the four pages (so the JSON shapes stay exactly what the MPC expects) and adds, on the
ROCKMAN page, the controls drawn on the pedal graphic: two vertical sliders (Volume, Input Gain), the chorus toggle
button and the four mode footswitches (a radio group on the Mode parameter).
Run make_art.py first. The generated skins/ folder is committed; build.py copies it verbatim.
"""
import argparse, os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.abspath(os.path.join(HERE, ".."))
ap = argparse.ArgumentParser()
ap.add_argument("--sdk", default=os.environ.get("MPC_SDK", "/tmp/sdk"))
ap.add_argument("--params", default=os.path.join(PROJ, "build", "params.json"))
a = ap.parse_args()
sys.path.insert(0, os.path.join(a.sdk, "tools"))
import gen_ui as G  # noqa: E402

CX = 642
FS_X = [477, 587, 697, 807]
FS_Y = 492
SL = {"Parameter 0": 468, "Parameter 1": 556}        # Volume, Input Gain
SL_Y0, SL_Y1 = 108, 296
CHO_BTN = (790, 214)
PARAM_MODE, PARAM_CHORUS = "Parameter 2", "Parameter 3"

def slider_entry(name, handle, x):
    data = G.obj(("version", 4), ("sliderType", "TrackAndThumb"), ("direction", "Vertical"), ("thumbImage", "thumb.png"),
                 ("thumbTrackVisible", False), ("revealedImage", ""), ("revealType", "Normal"), ("handleName", "Data"))
    return G.entry(name, "Slider", data, "%d %d %d %d" % (x - 30, SL_Y0 - 14, 60, SL_Y1 - SL_Y0 + 28), "No", "Show", "Always",
                   remap=[("Data", handle)])

def button_entry(name, on, off, bid, n, handle, cx, cy, w, h):
    data = G.button_data(on, off, bid, n)
    return G.entry(name, "Button", data, "%d %d %d %d" % (cx - w // 2, cy - h // 2, w, h), "No", "Show", "Always",
                   remap=[("Data", handle)])

def extras():
    out = [slider_entry("Pedal Volume", "Parameter 0", SL["Parameter 0"]),
           slider_entry("Pedal Input Gain", "Parameter 1", SL["Parameter 1"]),
           button_entry("Pedal Chorus", "cho_on.png", "cho_off.png", 1, 1, PARAM_CHORUS, CHO_BTN[0], CHO_BTN[1], 64, 48)]
    for i, x in enumerate(FS_X):
        out.append(button_entry("Footswitch %d" % i, "fs_on.png", "fs_off.png", i, 4, PARAM_MODE, x, FS_Y, 110, 110))
    return out

_orig = G.tab_component
def patched(page, style, extra=()):
    if page.name == "ROCKMAN":
        extra = list(extra) + extras()
    return _orig(page, style, extra)
G.tab_component = patched

out = os.path.join(PROJ, "skins")
shutil.rmtree(out, ignore_errors=True)
os.makedirs(out)
rc = G.main(["--params", a.params, "--ui", os.path.join(PROJ, "ui.json"), "--out", out, "--assets-dir", os.path.join(PROJ, "assets")])
for f in sorted(os.listdir(os.path.join(PROJ, "assets"))):
    shutil.copy2(os.path.join(PROJ, "assets", f), os.path.join(out, f))
sys.exit(rc or 0)
