#!/usr/bin/env python3
"""Draw the page as MPC would, for a look before a device test: read the built TUI.json, and for each
control on the page show its picture strip at a value, its button's image, and its live words.

    docker run ... generate-art python3 tools/preview.py <Plugin Skins dir> <out.png> [values.txt]

values.txt has a line for each parameter, "index|name|words|value", as the plugin reports them.
Without it, every drum plays its original pattern and the lanes are empty. Which frame MPC shows for a value is taken to
be the value times the last frame's number, rounded, and its text height the font's whole line: both
are readings, not measurements, and a photograph of the page on an MPC settles them.
"""
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import layout as at  # noqa: E402

SKIN, OUT = sys.argv[1], sys.argv[2]
FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "fonts")


def values():
    if len(sys.argv) > 3:
        with open(sys.argv[3]) as f:
            rows = [line.rstrip("\n").split("|") for line in f if line.strip()]
        return {int(i): (words, float(v)) for i, _, words, v in rows}
    out = {at.P_GROOVE: ("1 Groove", 0.0), at.P_FEEL: ("Mechanical", 0.1), at.P_FX: ("2 BARS", 0.0), at.P_FACE: ("", 0.1)}
    for d in range(4):
        out.update({at.P_TAKE0 + d: ("Original", 0.5 / at.TAKES), at.P_DENS0 + d: ("As played", 0.5), at.P_MUTE0 + d: ("Playing", 0.0), at.P_TIMING: ("0 ms", 0.5),
                    at.P_LIMB0 + d: ("", 0.5 / at.LIMB_FRAMES), at.P_BATT0 + d: ("", 0.5)})
    out.update({at.P_LANE0 + q: ("", 0.5 / at.LANE_FRAMES) for q in range(4 * at.LANE_PAIRS)})
    out.update({at.P_TAP0 + k: ("", 0.0) for k in range(len(at.TAPS))})
    return out


def box_of(p):
    return [int(v) for v in p["bounds"]["bounds"].split()]


VALUES = values()
with open(os.path.join(SKIN, "TUI.json")) as f:
    page = json.load(f)["pageData"]
defs = {c["key"]: c["value"] for c in page["componentDefinitions"]["localComponentDefinitions"]}
top = defs[page["tabs"][0]["componentName"]]
img = Image.open(os.path.join(SKIN, top["backgroundData"]["unfocussed"]["image"])).convert("RGBA")
draw = ImageDraw.Draw(img)
open_image = lambda name: Image.open(os.path.join(SKIN, name)).convert("RGBA")
tight = 0
for placed in top["componentsData"]:
    x0, y0, w0, h0 = box_of(placed)
    if x0 < 0 or y0 < 0 or x0 + w0 > at.W or y0 + h0 > at.H:
        sys.exit("off the page: %s" % placed["componentData"]["name"])
    words, value = VALUES[int(placed["handle remapping"]["map"][0]["value"].split()[1])]
    for p in defs[placed["componentData"]["type"]]["componentsData"]:
        kind, data = p["componentData"]["type"], p["componentData"]["data"]
        x, y, w, h = box_of(p)
        if x < 0 or y < 0 or x + w > w0 or y + h > h0:
            sys.exit("outside its component: %s in %s" % (p["componentData"]["name"], placed["componentData"]["name"]))
        x, y = x + x0, y + y0
        if kind == "Knob":
            strip, n = open_image(data["filmStrip"]), data["numFrames"]
            if strip.size != (w, h * n):
                sys.exit("%s is %s, wanted %d frames of %d x %d" % (data["filmStrip"], strip.size, n, w, h))
            f = round(value * (n - 1))
            img.alpha_composite(strip.crop((0, f * h, w, (f + 1) * h)), (x, y))
        elif kind == "Button":
            img.alpha_composite(open_image(data["onImage" if value >= 0.5 else "offImage"]), (x, y))
        elif kind == "Label":
            style = data["textStyle"]
            weight = {"SemiBold": 600, "Bold": 700}[style["font"]["style"]]
            font = ImageFont.truetype("%s/titillium-web-latin-%d-normal.woff2" % (FONTS, weight), style["font"]["height"] / at.LINE_EM)
            wide, (up, down) = font.getlength(words), font.getmetrics()
            if wide > w:
                tight += 1
                print("  wider than its box: \"%s\", %d of %d" % (words, wide, w))
            left = x + (w - wide if style["justification"].startswith("right") else 0)
            draw.text((left, y + h / 2 + (up - down) / 2), words, font=font, fill="#" + style["colour"][2:], anchor="ls")
img.convert("RGB").save(OUT)
print("wrote %s%s" % (OUT, ", %d texts too wide" % tight if tight else ""))
