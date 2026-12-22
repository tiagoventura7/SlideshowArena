"""Talks to the plugin's panel server like the web page does (see smoke_panel.txt)."""
import json, os, sys, time, urllib.error, urllib.parse, urllib.request

MEDIA = os.environ["SSA_MEDIA"]
url = open(os.environ["SSA_PANEL_FILE"]).read()
base, q = url.split("/?")
q = urllib.parse.parse_qs(q)
key, inst = q["k"][0], q["i"][0]
opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def call(path, body=None, key=key, host=None, raw=False):
    h = {"X-Key": key} if key else {}
    if host:
        h["Host"] = host
    data = body if isinstance(body, bytes) else None if body is None else json.dumps(body).encode()
    r = opener.open(urllib.request.Request(base + path + ("&" if "?" in path else "?") + "i=" + inst, data=data, headers=h), timeout=10)
    b = r.read()
    return b if raw else json.loads(b)


def status(path, **kw):
    try:
        call(path, raw=True, **kw)
        return 200
    except urllib.error.HTTPError as e:
        return e.code


def wait(f, what, secs=8):
    t = time.time()
    while time.time() - t < secs:
        if f():
            print("ok  ", what)
            return
        time.sleep(0.05)
    sys.exit("FAIL " + what + ": " + json.dumps(call("/api/state")["status"]))


def check(ok, what):
    if not ok:
        sys.exit("FAIL " + what)
    print("ok  ", what)


p = lambda n: os.path.join(MEDIA, n)
st = lambda: call("/api/state")["status"]
opt = lambda k: call("/api/state")["options"][k]

check(status("/api/state", key=None) == 403 and status("/api/state", key="x") == 403, "no key, no entry")
check(status("/api/state", host="evil.example") == 403, "other host names refused")
check(b"<html" in call("/?k=" + key, raw=True), "page")
call("/api/show", {"media": [{"p": p("quad.png")}, {"p": p("quad.mp4")}, {"p": p("quad.webp"), "fx": {"rot": 25, "size": 50, "asp": "center", "fh": True, "fv": False}}],
                   "audio": [p("tone.wav")], "name": "Olá"})
wait(lambda: st()["count"] == 3 and st()["running"], "list in use")
s = call("/api/state")["show"]
check(s["name"] == "Olá" and s["media"][2]["fx"]["rot"] == 25 and len(s["audio"]) == 1, "list saved")
wait(lambda: call("/api/state")["show"]["media"][1]["dur"] == 2, "length of the video")
call("/api/option", {"key": "img_dur", "value": 90})
check(abs(opt("img_dur") - 90) < 0.01, "image duration 90 s")
call("/api/option", {"key": "img_dur", "value": 4})
call("/api/option", {"key": "trans_type", "value": "circleopen"})
check(abs(opt("img_dur") - 4) < 0.01 and opt("trans_type") == "circleopen", "options")
call("/api/option", {"key": "fit_total", "value": 60})
wait(lambda: abs(st()["total"] - 60) < 0.05, "total time fit")
call("/api/option", {"key": "fit_total", "value": 0})
call("/api/cmd", {"cmd": "goto", "value": p("quad.webp")})
wait(lambda: st()["path"] == p("quad.webp"), "go to a slide")
call("/api/cmd", {"cmd": "play"})
wait(lambda: not st()["running"], "pause")
call("/api/cmd", {"cmd": "prev"})
wait(lambda: st()["path"] == p("quad.mp4"), "previous")
call("/api/cmd", {"cmd": "restart"})
wait(lambda: st()["path"] == p("quad.png") and st()["running"], "restart")
b = call("/api/browse?path=" + urllib.parse.quote(MEDIA))
check("quad.png" in b["media"] and "tone.mp3" in b["audio"] and b["parent"] and b["places"], "folder list")
for n in ("quad.png", "quad.mp4"):
    check(call("/api/thumb?s=96&path=" + urllib.parse.quote(p(n)), raw=True)[:2] == b"\xff\xd8", "thumbnail of " + n)
u = call("/api/upload?name=" + urllib.parse.quote("../ã b.png"), open(p("quad.png"), "rb").read())["path"]
check(os.path.basename(u).startswith("ã b") and os.path.basename(os.path.dirname(u)) == "Media" and open(u, "rb").read() == open(p("quad.png"), "rb").read(), "dropped file")
check(status("/api/upload?name=x.exe", body=b"1") == 400, "only media files")
call("/api/import", json.dumps({"x": [{"slideshow": {"media": [p("quad.tif")], "audio": []}}]}).encode())
wait(lambda: st()["count"] == 1 and st()["path"] == p("quad.tif"), "import from a player preset")
check(isinstance(call("/api/devices"), list), "sound devices")
if call("/api/state")["show"]["ffmpeg_found"]:
    call("/api/show", {"media": [{"p": p("quad.png")}, {"p": p("quad.mp4")}, {"p": p("exif6.jpg"), "fx": {"rot": 10, "asp": "fill"}}], "audio": [p("tone.mp3")]})
    call("/api/option", {"key": "img_dur", "value": 1.5})
    wait(lambda: st()["count"] == 3 and abs(st()["img"] - 1.5) < 0.01, "list for the export")
    total = st()["total"]
    call("/api/convert", {})
    wait(lambda: call("/api/state")["conv"]["state"] in (2, 3), "export ends", 15)
    c = call("/api/state")["conv"]
    check(c["state"] == 2 and os.path.getsize(c["file"]) > 5000, "MP4: %s (%.1f s)" % (c["file"], total))
print("panel OK")
