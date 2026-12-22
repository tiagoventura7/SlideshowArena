#!/usr/bin/env python3
"""Draws the sample pictures, the clip and the music used by the README images (nothing here comes from elsewhere)."""
import math, os, random, struct, subprocess, sys, wave
import cairocffi as C

out = sys.argv[1]
os.makedirs(out, exist_ok=True)


def sky(c, w, h, stops, y1=1.0):
    g = C.LinearGradient(0, 0, 0, h * y1)
    for p, r, gg, b in stops:
        g.add_color_stop_rgb(p, r / 255, gg / 255, b / 255)
    c.set_source(g); c.paint()


def ridge(c, w, h, base, amp, rough, col, seed):
    r = random.Random(seed)
    ph = [r.uniform(0, 6.28) for _ in range(7)]
    c.move_to(0, h)
    for x in range(0, w + 8, 4):
        t = x / w
        y = sum(math.sin(t * rough * (1.9 ** k) + ph[k]) / (1.75 ** k) for k in range(7))
        c.line_to(x, h * (base - amp * y * 0.5))
    c.line_to(w, h); c.close_path()
    c.set_source_rgb(*[v / 255 for v in col]); c.fill()


def glow(c, x, y, r, col, a=1.0):
    g = C.RadialGradient(x, y, 0, x, y, r)
    g.add_color_stop_rgba(0, *[v / 255 for v in col], a); g.add_color_stop_rgba(1, *[v / 255 for v in col], 0)
    c.set_source(g); c.arc(x, y, r, 0, 7); c.fill()


def disc(c, x, y, r, col):
    c.set_source_rgb(*[v / 255 for v in col]); c.arc(x, y, r, 0, 7); c.fill()


def mountains(c, w, h):
    sky(c, w, h, [(0, 36, 40, 94), (.45, 214, 96, 110), (.75, 255, 190, 120)], .75)
    glow(c, w * .68, h * .5, h * .5, (255, 226, 170), .9); disc(c, w * .68, h * .5, h * .055, (255, 246, 220))
    for i, col in enumerate([(176, 92, 118), (122, 66, 104), (74, 46, 84), (36, 28, 56)]):
        ridge(c, w, h, .60 + i * .105, .16 - i * .02, 5 + i * 1.7, col, i + 3)


def sea(c, w, h):
    sky(c, w, h, [(0, 38, 120, 190), (.6, 150, 214, 232), (1, 236, 246, 240)], .55)
    disc(c, w * .28, h * .2, h * .06, (255, 250, 226)); glow(c, w * .28, h * .2, h * .3, (255, 250, 220), .5)
    c.save(); c.rectangle(0, h * .55, w, h); c.clip()
    sky(c, w, h, [(.55, 16, 110, 150), (1, 6, 54, 92)]); c.restore()
    r = random.Random(4)
    for _ in range(420):
        y = h * (.555 + .44 * r.random() ** 1.6); k = (y / h - .55) / .45
        L = w * (.01 + .07 * k) * r.uniform(.5, 1.4); x = r.uniform(-L, w)
        c.set_source_rgba(1, 1, 1, .08 + .22 * r.random()); c.set_line_width(1.5 + 5 * k); c.move_to(x, y); c.line_to(x + L, y); c.stroke()
    x, y, s = w * .62, h * .56, h * .17
    c.set_source_rgb(1, .98, .94); c.move_to(x, y); c.line_to(x, y - s * 1.7); c.line_to(x + s, y); c.close_path(); c.fill()
    c.set_source_rgb(.93, .36, .28); c.move_to(x - s * .08, y); c.line_to(x - s * .08, y - s * 1.45); c.line_to(x - s * .75, y); c.close_path(); c.fill()
    c.set_source_rgb(.12, .16, .28); c.move_to(x - s, y + s * .08); c.line_to(x + s * 1.2, y + s * .08); c.line_to(x + s * .85, y + s * .42); c.line_to(x - s * .7, y + s * .42); c.close_path(); c.fill()


def city(c, w, h):
    sky(c, w, h, [(0, 10, 12, 38), (.6, 58, 38, 98), (1, 210, 92, 112)])
    r = random.Random(11)
    for _ in range(160): disc(c, r.uniform(0, w), r.uniform(0, h * .5), r.uniform(.6, 2.2) * h / 1080, (230, 230, 255))
    disc(c, w * .2, h * .2, h * .07, (250, 240, 214))
    for layer, (col, lo, hi) in enumerate([((46, 34, 84), .3, .62), ((22, 18, 48), .15, .48)]):
        x = -20
        while x < w:
            bw = r.uniform(.035, .08) * w; bh = r.uniform(lo, hi) * h
            c.set_source_rgb(*[v / 255 for v in col]); c.rectangle(x, h - bh, bw, bh); c.fill()
            s = h * .012
            yy = h - bh + s * 2
            while yy < h:
                xx = x + s * 1.2
                while xx < x + bw - s * 1.6:
                    if r.random() < (.28 if layer == 0 else .42):
                        c.set_source_rgba(1, .84, .5, .55 if layer == 0 else .95); c.rectangle(xx, yy, s, s * 1.3); c.fill()
                    xx += s * 2
                yy += s * 2.8
            x += bw + r.uniform(0, .012) * w


def aurora(c, w, h):
    sky(c, w, h, [(0, 4, 8, 30), (1, 14, 44, 74)])
    r = random.Random(5)
    for _ in range(260): disc(c, r.uniform(0, w), r.uniform(0, h * .8), r.uniform(.5, 2) * h / 1080, (235, 240, 255))
    for band, col in enumerate([(60, 240, 160), (90, 220, 230), (170, 110, 250)]):
        for x in range(0, w, 6):
            t = x / w
            y = h * (.42 - band * .05 + .11 * math.sin(t * 5 + band * 1.7) + .04 * math.sin(t * 17 + band))
            L = h * (.30 + .1 * math.sin(t * 9 + band * 2))
            g = C.LinearGradient(0, y - L, 0, y + h * .03)
            a = .20 + .12 * math.sin(t * 31 + band * 3)
            g.add_color_stop_rgba(0, *[v / 255 for v in col], 0); g.add_color_stop_rgba(.85, *[v / 255 for v in col], a); g.add_color_stop_rgba(1, *[v / 255 for v in col], 0)
            c.set_source(g); c.rectangle(x, y - L, 9, L + h * .03); c.fill()
    ridge(c, w, h, .82, .1, 7, (8, 18, 36), 8)
    for i in range(70):
        x = r.uniform(0, w); s = h * r.uniform(.05, .12); y = h * r.uniform(.93, 1.02)
        c.set_source_rgb(.015, .035, .075); c.move_to(x, y - s * 1.6); c.line_to(x + s * .35, y); c.line_to(x - s * .35, y); c.close_path(); c.fill()


def dunes(c, w, h):
    sky(c, w, h, [(0, 92, 160, 200), (1, 250, 226, 190)], .6)
    disc(c, w * .75, h * .24, h * .075, (255, 252, 236)); glow(c, w * .75, h * .24, h * .35, (255, 244, 210), .6)
    for i, (a, b) in enumerate([((236, 176, 112), (196, 122, 74)), ((226, 150, 86), (168, 92, 56)), ((206, 118, 64), (118, 58, 42))]):
        y = h * (.52 + i * .15); p = w * (.3 + .27 * i % 1); s = 1 if i % 2 else -1
        c.move_to(0, h); c.line_to(0, y + h * .08 * s); c.curve_to(w * .25, y + h * .06, p - w * .1, y - h * .1, p, y - h * .1)
        c.curve_to(p + w * .1, y - h * .1, w * .8, y + h * .12, w, y - h * .03 * s); c.line_to(w, h); c.close_path()
        g = C.LinearGradient(0, y, w * .5, h); g.add_color_stop_rgb(0, *[v / 255 for v in a]); g.add_color_stop_rgb(1, *[v / 255 for v in b])
        c.set_source(g); c.fill()


def stage(c, w, h):
    sky(c, w, h, [(0, 8, 6, 22), (1, 26, 12, 46)])
    c.set_operator(C.OPERATOR_ADD)
    for i in range(9):
        x = w * (.06 + i * .11); col = [(255, 60, 140), (80, 120, 255), (255, 170, 60)][i % 3]; tx = w * .5 + (x - w * .5) * -.4
        g = C.LinearGradient(x, 0, tx, h * .95); g.add_color_stop_rgba(0, *[v / 255 for v in col], .62); g.add_color_stop_rgba(1, *[v / 255 for v in col], 0)
        c.set_source(g); c.move_to(x - 6, 0); c.line_to(x + 6, 0); c.line_to(tx + w * .085, h * .95); c.line_to(tx - w * .085, h * .95); c.close_path(); c.fill()
        glow(c, x, 4, h * .06, (255, 255, 255), .9)
    c.set_operator(C.OPERATOR_OVER)
    c.set_source_rgb(.02, .015, .05); r = random.Random(2)
    for row in range(3):
        y = h * (.86 + row * .06)
        for i in range(34):
            x = w * i / 33 + r.uniform(-10, 10); s = h * r.uniform(.026, .034)
            c.arc(x, y - s, s, 0, 7); c.fill(); c.rectangle(x - s * 1.5, y - s * .2, s * 3, h); c.fill()
            if r.random() < .3:
                c.set_line_width(s * .75); c.set_line_cap(C.LINE_CAP_ROUND); c.move_to(x - s, y); c.line_to(x - s * 1.7, y - s * 4); c.stroke()


def bloom(c, w, h):
    sky(c, w, h, [(0, 250, 232, 214), (1, 246, 196, 190)])
    r = random.Random(21)
    for _ in range(26):
        x, y, s = r.uniform(0, w), r.uniform(0, h), h * r.uniform(.07, .17); col = r.choice([(226, 84, 96), (244, 142, 108), (112, 92, 170), (240, 184, 72), (255, 250, 244)])
        a0 = r.uniform(0, 6); n = r.choice([6, 8])
        for k in range(n):
            c.save(); c.translate(x, y); c.rotate(a0 + k * 2 * math.pi / n); c.scale(1, .42); c.arc(s * .55, 0, s * .5, 0, 7); c.restore()
            c.set_source_rgba(*[v / 255 for v in col], .88); c.fill()
        disc(c, x, y, s * .2, (70, 44, 74))


def lake(c, w, h):
    sky(c, w, h, [(0, 70, 130, 160), (.5, 190, 222, 214), (1, 240, 236, 210)], .5)
    for flip in (0, 1):
        c.save()
        if flip:
            c.rectangle(0, h * .52, w, h); c.clip(); sky(c, w, h, [(.5, 206, 220, 206), (1, 24, 74, 92)]); c.translate(0, h * 1.04); c.scale(1, -1)
        for i, col in enumerate([(126, 160, 166), (70, 112, 116), (28, 66, 68)]):
            c.save(); c.rectangle(0, 0, w, h * .52); c.clip(); ridge(c, w, h, .33 + i * .07, .13 - i * .02, 5 + i * 2, col, 30 + i); c.restore()
        c.restore()
        if flip:
            c.rectangle(0, h * .52, w, h); c.set_source_rgba(.1, .3, .36, .38); c.fill()


S = [("Serra ao amanhecer", mountains, 1920, 1080, "jpg"), ("Mar alto", sea, 1920, 1080, "jpg"), ("Cidade à noite", city, 1920, 1080, "png"),
     ("Aurora", aurora, 1920, 1080, "jpg"), ("Palco", stage, 1920, 1080, "jpg"), ("Dunas", dunes, 1500, 1500, "png"), ("Flores", bloom, 1080, 1620, "jpg"),
     ("Lago", lake, 2400, 1000, "jpg")]
from PIL import Image
for i, (name, fn, w, h, ext) in enumerate(S):
    s = C.ImageSurface(C.FORMAT_RGB24, w, h); fn(C.Context(s), w, h)
    im = Image.frombuffer("RGBX", (w, h), bytes(s.get_data()), "raw", "BGRX", s.get_stride()).convert("RGB")
    im.save(os.path.join(out, f"{i + 1:02d} {name}.{ext}"), quality=93)

rate = 48000
with wave.open(os.path.join(out, "Musica de fundo.wav"), "wb") as f:
    f.setnchannels(2); f.setsampwidth(2); f.setframerate(rate)
    ch = [(220, 277.18, 329.63), (196, 246.94, 293.66), (174.61, 220, 261.63), (164.81, 207.65, 246.94)]
    b = bytearray()
    for n in range(rate * 16):
        t = n / rate; c = ch[int(t / 4) % 4]; e = min(1, (t % 4) * 3, (4 - t % 4) * 3)
        v = sum(math.sin(2 * math.pi * q * t) for q in c) / 3 * .35 * e
        b += struct.pack("<hh", int(v * 32000), int(v * 32000))
    f.writeframes(bytes(b))
# the clip: the first picture, slowly zoomed
subprocess.run(["ffmpeg", "-v", "error", "-y", "-loop", "1", "-i", os.path.join(out, "04 Aurora.jpg"), "-t", "8", "-vf",
                "zoompan=z='1+on/900':d=1:x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)':s=1280x720:fps=25", "-c:v", "libx264", "-crf", "20", "-pix_fmt", "yuv420p",
                os.path.join(out, "09 Filme aurora.mp4")], check=True)
