#!/usr/bin/env python3
"""Runs the plugin in the test host, photographs its output and its panel, and builds the README images."""
import glob, json, os, subprocess, sys, time
from PIL import Image, ImageDraw, ImageFont

root, work = sys.argv[1:3]
out = os.path.join(root, "docs/images")
os.makedirs(out, exist_ok=True)
media = sorted(glob.glob(work + "/media/0*"))
data = work + "/data"
os.makedirs(data, exist_ok=True)
env = dict(os.environ, SSA_NO_AUDIO="1", SSA_DATA_DIR=data, EGL_PLATFORM="surfaceless", SSA_PANEL_FILE=work + "/panel.txt")
TYPE, NEXT = 13, "set 1 1\nset 1 0\n"


def show(n, files, fx=None, name="", audio=()):
    json.dump({"name": name, "media": files, "audio": list(audio), "fx": fx or {}}, open(f"{data}/slideshow-{n:02d}.json", "w"))


def host(script, w, h, plugin="SlideshowArena-PT", fixed=True, wait=True):
    p = work + "/script%d.txt" % time.time_ns()
    open(p, "w").write(script)
    e = dict(env, SSA_FRAME_DT="0.0333333") if fixed else env
    r = subprocess.Popen([root + "/build/test_host", f"{root}/build/{plugin}.so", str(w), str(h), p], env=e, stdout=subprocess.DEVNULL)
    if wait and r.wait():
        sys.exit("test host failed")
    return r


def ppm(n):
    return Image.open(f"{work}/{n}.ppm").convert("RGB")


def font(s, bold=True):
    return ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf" % ("-Bold" if bold else ""), s)


def grid(cells, cols, w, path, pad=16):
    h = w * 9 // 16
    rows = (len(cells) + cols - 1) // cols
    im = Image.new("RGB", (cols * (w + pad) + pad, rows * (h + 40 + pad) + pad), (20, 22, 27))
    d = ImageDraw.Draw(im)
    for i, (pic, pt, en) in enumerate(cells):
        x, y = pad + i % cols * (w + pad), pad + i // cols * (h + 40 + pad)
        im.paste(pic.resize((w, h), Image.LANCZOS), (x, y))
        d.text((x + 2, y + h + 10), pt, font=font(17), fill=(232, 234, 237))
        if en != pt:
            d.text((x + 2 + d.textlength(pt + "  ", font=font(17)), y + h + 11), en, font=font(16, False), fill=(152, 160, 173))
    im.save(path)


warm = "run 0.2\nsleep 1.5\nrun 1.3\nsleep 1\n"

# ---- transitions
show(2, [media[i] for i in (0, 1)])
names = [("Fundido", "Fade"), ("Dissolver", "Dissolve"), ("Cortina ←", "Wipe left"), ("Cortina →", "Wipe right"), ("Deslizar ←", "Slide left"),
         ("Deslizar →", "Slide right"), ("Círculo", "Circle open"), ("Corte seco", "Cut")]
s = "set 7 2\n" + warm
for t in range(8):
    s += f"set 3 1\nset 3 0\nrun 0.2\nsleep 1\nrun 1.5\nsleep 0.6\nset {TYPE} {t}\n{NEXT}run {0.62 if t == 6 else 0.5}\nshot {work}/t{t}.ppm\nrun 1\nsleep 0.8\n"
host(s, 1280, 720)
grid([(ppm(f"t{t}"), *names[t]) for t in range(8)], 4, 400, out + "/transitions.png")

# ---- effects of one file
L, F, D = media[7], media[6], media[5]
fx = [(L, None, "Ajustar", "Fit"), (L, {"asp": "fill"}, "Preencher", "Fill"), (D, {"asp": "stretch"}, "Esticar", "Stretch"), (F, {"asp": "center"}, "Centrar 1:1", "Centre 1:1"),
      (F, {"rot": 25, "asp": "fit"}, "Rodar 90°", "Rotate 90°"), (F, {"rot": -4, "size": 80}, "Rodar -14,4° · 80 %", "Rotate · resize"), (media[1], {"fh": True}, "Espelho horizontal", "Mirror"),
      (media[1], {"fv": True}, "Espelho vertical", "Mirror")]
s = ""
for i, (p, f, _, _) in enumerate(fx):
    show(10 + i, [p], {p: f} if f else {})
    s += f"set 7 {10 + i}\nrun 0.2\nsleep 0.8\nrun 0.3\nsleep 0.3\nrun 0.2\nshot {work}/e{i}.ppm\n"
host(s, 1280, 720)
grid([(ppm(f"e{i}"), f[2], f[3]) for i, f in enumerate(fx)], 4, 400, out + "/effects.png")

# ---- animation: a slideshow running, one transition after the other
order = [media[i] for i in (0, 1, 4, 2, 5, 3)]
show(3, order, {media[5]: {"asp": "fill"}})
s, n = "set 7 3\n" + warm, 0
for t in (0, 6, 4, 2, 1, 5):
    s += f"set {TYPE} {t}\n{NEXT}"
    for k in range(20):  # 1.33 s of transition + rest at 15 images per second
        s += f"run 0.0333\nshot {work}/a{n:03d}.ppm\n"
        n += 1
    s += "sleep 0.6\nrun 0.1\nsleep 0.5\n"
host(s, 960, 540)
subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", "15", "-i", work + "/a%03d.ppm", "-vf",
                "fps=12,scale=520:-1:flags=lanczos,split[a][b];[a]palettegen=stats_mode=single[p];[b][p]paletteuse=new=1:dither=bayer:bayer_scale=4", out + "/animation.gif"], check=True)

# ---- help on the empty output
host(f"set 7 50\nrun 1\nsleep 0.5\nrun 1\nshot {work}/hint.ppm\n", 1280, 720)
ppm("hint").resize((800, 450), Image.LANCZOS).save(out + "/empty.png")

# ---- panel
from playwright.sync_api import sync_playwright

show(1, media, {media[5]: {"asp": "fill"}, media[6]: {"rot": -3, "size": 80}, media[7]: {"fh": True}}, "Gala de Natal", [work + "/media/Musica de fundo.wav"])
p = host("run 1\nset 6 1\nset 6 0\nrun 45\n", 1280, 720, fixed=False, wait=False)
while not os.path.exists(work + "/panel.txt"):
    time.sleep(0.1)
exe = (glob.glob("/opt/pw-browsers/chromium-*/chrome-linux*/chrome") or [None])[0]
with sync_playwright() as pw:
    b = pw.chromium.launch(executable_path=exe, args=["--no-proxy-server"])
    g = b.new_page(viewport={"width": 1280, "height": 820}, device_scale_factor=1.25)
    g.goto(open(work + "/panel.txt").read())
    g.wait_for_timeout(4000)
    g.add_style_tag(content="#ffInfo{display:none}")
    g.screenshot(path=out + "/panel.png")
    g.select_option("#lang", "en")
    g.locator("#media .row").nth(6).click(button="right")
    g.wait_for_timeout(400)
    g.screenshot(path=out + "/panel-en.png")
    g.keyboard.press("Escape")
    g.select_option("#lang", "pt")
    g.click("#bEditor")
    g.wait_for_timeout(1500)
    g.screenshot(path=out + "/editor.png")
    b.close()
p.wait()
