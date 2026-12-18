#!/usr/bin/env python3
"""make_art.py - draws Box of 80s artwork into ../assets (needs Pillow; the PNGs are committed).

Palette follows a sky-blue-and-black 80s rack pedal: black enclosure, sky-blue top panel (#55C3EC, estimated),
white text, red/amber/teal/white LEDs. No manufacturer logos or names are reproduced.
"""
import os, math
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
FONTS = os.environ.get("MPC_FONTS", "/tmp/sdk/tools/fonts")
SS = 2
SKY = (85, 195, 236)
SKY_DARK = (46, 140, 186)
INK = (6, 28, 40)
BLACK = (11, 11, 12)

def font(size, bold=True):
    f = os.path.join(FONTS, "TitilliumWeb-Bold.ttf" if bold else "TitilliumWeb-Regular.ttf")
    try:
        return ImageFont.truetype(f, size * SS)
    except Exception:
        return ImageFont.load_default()

class C:
    def __init__(self, w, h, bg=(0, 0, 0, 0)):
        self.w, self.h = w, h
        self.im = Image.new("RGBA", (w * SS, h * SS), bg)
        self.d = ImageDraw.Draw(self.im)
    def rr(self, box, r, fill=None, outline=None, width=1):
        x0, y0, x1, y1 = [v * SS for v in box]
        self.d.rounded_rectangle((x0, y0, x1, y1), r * SS, fill=fill, outline=outline, width=width * SS)
    def ell(self, cx, cy, r, fill=None, outline=None, width=1):
        self.d.ellipse(((cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS), fill=fill, outline=outline, width=width * SS)
    def line(self, pts, fill, width=1):
        self.d.line([(x * SS, y * SS) for x, y in pts], fill=fill, width=int(width * SS), joint="curve")
    def text(self, xy, s, size, fill, anchor="mm", bold=True):
        self.d.text((xy[0] * SS, xy[1] * SS), s, font=font(size, bold), fill=fill, anchor=anchor)
    def glow(self, cx, cy, r, col, strength=1.0):
        lay = Image.new("RGBA", self.im.size, (0, 0, 0, 0))
        ImageDraw.Draw(lay).ellipse(((cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS), fill=col + (int(200 * strength),))
        lay = lay.filter(ImageFilter.GaussianBlur(r * SS * 0.5))
        self.im.alpha_composite(lay)
    def vgrad(self, box, top, bot, r=0):
        x0, y0, x1, y1 = box
        w, h = (x1 - x0) * SS, (y1 - y0) * SS
        g = Image.new("RGBA", (w, h))
        gd = ImageDraw.Draw(g)
        for y in range(h):
            t = y / max(1, h - 1)
            gd.line([(0, y), (w, y)], fill=tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)) + (255,))
        m = Image.new("L", (w, h), 0)
        ImageDraw.Draw(m).rounded_rectangle((0, 0, w - 1, h - 1), r * SS, fill=255)
        self.im.paste(g, (x0 * SS, y0 * SS), m)
    def save(self, name):
        im = self.im.resize((self.w, self.h), Image.LANCZOS)
        os.makedirs(OUT, exist_ok=True)
        im.save(os.path.join(OUT, name))

def strip(name, frames, w, h, draw):
    s = Image.new("RGBA", (w, h * frames))
    for i in range(frames):
        c = C(w, h)
        draw(c, i)
        s.paste(c.im.resize((w, h), Image.LANCZOS), (0, i * h))
    os.makedirs(OUT, exist_ok=True)
    s.save(os.path.join(OUT, name))

def led(c, cx, cy, col, lit, r=10):
    if lit:
        c.glow(cx, cy, r * 1.6, col, 0.8)
        c.ell(cx, cy, r, fill=col + (255,), outline=(255, 255, 255, 200), width=1)
        c.ell(cx - r * 0.3, cy - r * 0.3, r * 0.35, fill=(255, 255, 255, 190))
    else:
        dim = tuple(int(v * 0.28) for v in col)
        c.ell(cx, cy, r, fill=dim + (255,), outline=(70, 72, 78, 255), width=1)

# ---------------------------------------------------------------- geometry (page coordinates, 1280 x 628)
CX = 642
MODE_LEDS = [("DIST", (232, 48, 48)), ("EDGE", (255, 190, 40)), ("CLN1", (40, 200, 190)), ("CLN2", (245, 245, 245))]
LED_Y = [92, 142, 192, 242]
LED_X = 652
FS_X = [477, 587, 697, 807]
FS_Y = 492
FS_LABELS = ["CLN1", "CLN2", "EDGE", "DIST"]          # Mode choice order 0..3
VOL_X, GAIN_X = 468, 556
SL_Y0, SL_Y1 = 108, 296
MODE_BTN = (790, 100)
CHO_LED = (790, 168)
CHO_BTN = (790, 214)
EFF_LED = (790, 276)

def page_rock():
    c = C(1280, 628, BLACK + (255,))
    c.vgrad((0, 0, 1280, 628), (24, 26, 30), (10, 11, 13))
    for x0 in (23, 983):                                   # side column panels
        c.rr((x0 - 8, 36, x0 + 286, 610), 14, fill=(255, 255, 255, 14), outline=(85, 195, 236, 70), width=1)
    # enclosure
    c.rr((CX - 252, 18, CX + 252, 622), 30, fill=BLACK + (255,), outline=(52, 56, 62, 255), width=2)
    c.rr((CX - 240, 30, CX + 240, 342), 20, fill=SKY + (255,))
    c.vgrad((CX - 240, 30, CX + 240, 342), (110, 212, 244), SKY_DARK, r=20)
    c.rr((CX - 240, 30, CX + 240, 342), 20, outline=(20, 90, 130, 255), width=2)
    # slider slots
    for x, name in ((VOL_X, "VOLUME"), (GAIN_X, "INPUT GAIN")):
        c.text((x, 74), name, 15, INK + (255,))
        c.rr((x - 6, SL_Y0 - 4, x + 6, SL_Y1 + 4), 6, fill=(8, 10, 12, 255), outline=(20, 70, 100, 255), width=1)
        for i in range(11):
            y = SL_Y0 + (SL_Y1 - SL_Y0) * i / 10
            c.line([(x - 20, y), (x - 12, y)], INK + (200,), 1.5)
    # labels on the right of the panel
    c.text((MODE_BTN[0], 72), "MODE", 15, INK + (255,))
    c.rr((MODE_BTN[0] - 28, MODE_BTN[1] - 16, MODE_BTN[0] + 28, MODE_BTN[1] + 16), 8, fill=(245, 247, 250, 255), outline=(150, 160, 170, 255), width=2)
    c.text((CHO_LED[0], CHO_LED[1] - 24), "CHORUS", 15, INK + (255,))
    led(c, CHO_LED[0], CHO_LED[1], (232, 48, 48), False, 9)
    c.text((EFF_LED[0], EFF_LED[1] - 24), "EFFECT", 15, INK + (255,))
    led(c, EFF_LED[0], EFF_LED[1], (232, 48, 48), True, 9)
    # lettering
    c.text((CX, 372), "BOX OF 80S", 40, SKY + (255,))
    c.line([(CX - 200, 398), (CX + 200, 398)], SKY + (255,), 2)
    c.text((CX, 418), "PRE-AMP  \u00b7  CHORUS  \u00b7  ECHO  \u00b7  VERB", 14, (160, 170, 178, 255), bold=False)
    # footswitch wells + labels (the caps themselves are the buttons)
    for x, lab in zip(FS_X, FS_LABELS):
        c.ell(x, FS_Y, 48, fill=(20, 21, 24, 255), outline=(48, 52, 58, 255), width=2)
        c.text((x, FS_Y + 66), lab, 15, (235, 238, 242, 255))
    c.save("page_rock.png")

def page_plain(cols, name):
    c = C(1280, 628, BLACK + (255,))
    c.vgrad((0, 0, 1280, 628), (24, 26, 30), (10, 11, 13))
    for x0 in cols:
        c.rr((x0 - 8, 36, x0 + 286, 610), 14, fill=(255, 255, 255, 14), outline=(85, 195, 236, 70), width=1)
    c.save(name)

def mode_leds(c, i):
    for k, (lab, col) in enumerate(MODE_LEDS):
        led(c, 36, 36 + k * 50, col, MODE_LED_ON[i] == k, 11)
        c.text((58, 36 + k * 50), lab, 16, INK + (255,), anchor="lm")

# Mode choice index (CLN1,CLN2,EDGE,DIST) -> which LED row (DIST,EDGE,CLN1,CLN2) is lit
MODE_LED_ON = {0: 2, 1: 3, 2: 1, 3: 0}

def footswitch(c, on):
    cx = cy = 55
    if on:
        c.glow(cx, cy, 38, SKY, 0.8)
    c.ell(cx, cy, 40, fill=(120, 124, 130, 255), outline=(SKY + (255,)) if on else (200, 204, 210, 255), width=3 if on else 2)
    c.ell(cx, cy, 33, fill=(205, 209, 214, 255))
    c.ell(cx - 4, cy - 5, 22, fill=(232, 235, 238, 255))
    c.ell(cx, cy, 12, fill=(150, 155, 162, 255))

def small_btn(c, on):
    c.rr((4, 4, 60, 36), 8, fill=(205, 232, 245, 255) if on else (245, 247, 250, 255), outline=(SKY_DARK + (255,)) if on else (150, 160, 170, 255), width=2)
    if on:
        c.rr((8, 8, 56, 32), 6, outline=(255, 255, 255, 160), width=1)

def thumb(c):
    c.rr((2, 3, 54, 29), 6, fill=(238, 241, 244, 255), outline=(90, 98, 106, 255), width=2)
    c.line([(8, 16), (48, 16)], (20, 24, 28, 255), 3)

def hit(c):
    pass

def reverb_frame(c, i):
    W, H = 598, 400
    c.vgrad((0, 0, W, H), (14, 22, 34), (8, 10, 14), r=16)
    c.rr((0, 0, W - 1, H - 1), 16, outline=(85, 195, 236, 90), width=1)
    if i == 0:                                              # Nocturne: slow nebula rings
        for k in range(1, 9):
            c.ell(300, 190, k * 24, outline=(85, 195, 236, int(230 - k * 24)), width=2)
        c.glow(300, 190, 70, (120, 90, 220), 0.8)
        for k in range(40):
            a = k * 2.4; r = 20 + k * 5.2
            c.ell(300 + math.cos(a) * r, 190 + math.sin(a) * r * 0.62, 2, fill=(210, 235, 255, 220))
        c.text((299, 360), "NOCTURNE", 26, (210, 235, 255, 255))
    elif i == 1:                                            # Spring: coil
        pts = []
        for k in range(0, 241):
            t = k / 240
            pts.append((70 + t * 458, 190 + math.sin(t * 2 * math.pi * 9) * 60))
        c.line(pts, (200, 205, 212, 255), 5)
        c.line([(70, 190), (40, 190)], (200, 205, 212, 255), 5); c.line([(528, 190), (558, 190)], (200, 205, 212, 255), 5)
        c.ell(40, 190, 9, fill=(85, 195, 236, 255)); c.ell(558, 190, 9, fill=(85, 195, 236, 255))
        c.text((299, 360), "SPRING", 26, (210, 235, 255, 255))
    else:                                                   # Plate: suspended metal sheet
        c.rr((110, 50, 488, 300), 6, fill=(150, 156, 164, 255), outline=(215, 220, 226, 255), width=3)
        for k in range(8):
            c.line([(120, 66 + k * 30), (478, 60 + k * 30)], (190, 196, 204, 120), 2)
        for (x, y) in ((100, 40), (498, 40), (100, 310), (498, 310)):
            c.ell(x, y, 8, fill=(85, 195, 236, 255)); c.line([(x, y), (110 if x < 300 else 488, 50 if y < 100 else 300)], (85, 195, 236, 255), 2)
        c.text((299, 360), "PLATE", 26, (210, 235, 255, 255))

def delay_pic(c):
    W, H = 278, 558
    c.vgrad((0, 0, W, H), (14, 22, 34), (8, 10, 14), r=16)
    c.rr((0, 0, W - 1, H - 1), 16, outline=(85, 195, 236, 90), width=1)
    c.text((139, 40), "DUAL ECHO", 24, (210, 235, 255, 255))
    for side, y0 in (("A", 90), ("B", 310)):
        c.text((30, y0 + 20), side, 22, SKY + (255,))
        for k in range(7):
            h = 140 * (0.72 ** k)
            c.rr((60 + k * 30, y0 + 90 - h, 80 + k * 30, y0 + 90), 4, fill=SKY + (int(255 - k * 30),))
    c.save("delay_pic.png")

def strobe_frame(c, i):
    W, H = 598, 200
    c.rr((0, 0, W - 1, H - 1), 16, fill=(10, 12, 16, 255), outline=(85, 195, 236, 90), width=1)
    period = 598 / 12.0
    for row in range(3):
        y0 = 18 + row * 58
        off = (i / 16.0) * period * (1 + row * 0.0)
        for k in range(-1, 14):
            x = k * period + off
            xa, xb = max(8, x), min(W - 8, x + period / 2)
            if xb > xa:
                c.d.rectangle((xa * SS, y0 * SS, xb * SS, (y0 + 48) * SS), fill=SKY + (255,))

if __name__ == "__main__":
    page_rock(); page_plain((23, 343), "page_reverb.png"); page_plain((23, 343, 663), "page_delay.png"); page_plain((23, 343), "page_tuner.png")
    strip("mode_leds.png", 4, 150, 210, mode_leds)
    strip("chorus_led.png", 2, 48, 48, lambda c, i: led(c, 24, 24, (232, 48, 48), i == 1, 9))
    for on in (0, 1):
        c = C(110, 110); footswitch(c, on); c.save("fs_%s.png" % ("on" if on else "off"))
        c = C(64, 40); small_btn(c, on); c.save("cho_%s.png" % ("on" if on else "off"))
    c = C(56, 32); thumb(c); c.save("thumb.png")
    Image.new("RGBA", (64, 64), (0, 0, 0, 0)).save(os.path.join(OUT, "hit_area.png"))
    strip("reverb_strip.png", 3, 598, 400, reverb_frame)
    c = C(278, 558); delay_pic(c)
    strip("strobe_strip.png", 17, 598, 200, strobe_frame)
    print("art written to", os.path.abspath(OUT))
