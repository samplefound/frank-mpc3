#!/usr/bin/env python3
"""Draw Frank's MPC page artwork into vst/build/skin/.../Plugin Skins/.

    tools/make_art.sh          (runs this in Docker, where Pillow and resvg are)

The background carries everything that never changes, Frank's body included. Each part of the page
that does change is a picture strip, its frames stacked top to bottom, bound to a value
(tools/make_skin.py): the knobs, a drum's head and mute button, its lane, its battery, its limb, and
Frank's face with the sparks. Shapes are drawn at SS times size and scaled down for antialiasing.

Positions come from tools/layout.py, shared with the page definition. The look both plugins share is
tools/neon.py's, the pictures outside the page tools/crew_art.py's, and Frank's drawings
tools/frank_parts.py's. Fonts: Oswald and IBM Plex Mono, from fonts/.
"""
import io
import os
import sys

import resvg_py
from PIL import Image, ImageChops, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import frank_parts  # noqa: E402
import layout as at  # noqa: E402
import neon  # noqa: E402
from crew_art import soundsmode, trackedit  # noqa: E402
from layout import DRUM_INK, DRUMS  # noqa: E402
from neon import CRT, CRT_DIM, GROUND, HAIR, INK, INK_2, LINE, ON, SS, clear_strip, label, oswald, rect, rgb, text  # noqa: E402

OUT = sys.argv[1] if len(sys.argv) > 1 else "/w/vst/build/skin/Sample Found - VST - Frank/Plugin Skins"
SPIN = 4                                    # Frank's parts are rendered this many times their size


def svg(shapes, box, scale):
    """Frank's SVG text, the part of his 400 x 302 picture inside box, as an image scale times its size."""
    x, y, w, h = box
    data = resvg_py.svg_to_bytes(svg_string=(
        '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="%d %d %d %d" '
        'stroke-linecap="round" stroke-linejoin="round">%s</svg>' % (w * scale, h * scale, x, y, w, h, shapes)))
    return Image.open(io.BytesIO(bytes(data))).convert("RGBA")


def dim(color):
    """A muted drum's color: most of the way down into the screen's ground."""
    return "#%02x%02x%02x" % tuple(round(a + (b - a) * at.DIMMED) for a, b in zip(rgb(color), rgb(CRT)))


def hatch(d, box):
    """Rising hairlines, a pixel in every seven across: a drum that is off."""
    x, y, w, h = box
    step = 7 * 2 ** .5
    for k in range(int((w + h) / step) + 1):
        a = x + (k + .93) * step
        d.line([(a * SS, y * SS), ((a - h) * SS, (y + h) * SS)], fill=LINE, width=SS)


def strip(frames):
    out = clear_strip(frames[0].size, len(frames))
    for i, f in enumerate(frames):
        out.paste(f, (0, i * f.height))
    return out


def background():
    img = Image.new("RGB", (at.W * SS, at.H * SS), GROUND)
    d = ImageDraw.Draw(img)
    neon.crt(img, at.FRANK_BOX)
    neon.crt(img, at.SCREEN)
    neon.header(d, at.NAME, at.TAG, at.TAG_X)
    neon.footer(d, at.FOOT)
    x, y, w, h = at.FRANK_BOX
    body = svg(frank_parts.body(), (0, 0, w, h), SS)
    img.paste(body, (x * SS, y * SS), body)

    for box in [(400, 52, 1, 536), (0, 355, 400, 1), (at.GROOVE_W, 355, 1, 233), (at.GROOVE_W + 1, 471, 231, 1), (400, 253, 880, 1)]:
        rect(d, box, LINE)
    label(d, (0, 358, at.GROOVE_W, 24), "GROOVE", 16, INK_2, "m")
    for name, cy in (("FEEL", 414), ("TIMING", 530)):
        label(d, (at.GROOVE_W + 1 + at.VALUE_X, cy - 38, 114, 24), name, 16, INK_2)

    # the lanes: each drum's name and its 32 steps, silent until a lane's own picture covers them
    for i, top in enumerate(at.LANE_TOPS):
        label(d, (at.LANE_NAME_X, top, 100, 28), DRUMS[i].upper(), 17, DRUM_INK[i])
        for q in range(at.LANE_PAIRS):
            for k in range(2):
                rect(d, (at.pair_x(q) + k * at.LANE_STEP, top + at.LANE_H - 2, at.BAR_W, 2), CRT_DIM)

    # the drum table
    for i, x in enumerate(at.COL_X):
        if i:
            rect(d, (x - 1, 253, 1, 335), LINE)
        rect(d, (x, 391, at.COL_W, 1), HAIR)
        rect(d, (x, 494, at.COL_W, 1), LINE)
        for name, cy in (("TAKE", 340), ("DENSITY", 442)):
            label(d, (x + at.VALUE_X, cy - 38, 114, 24), name, 16, INK_2)
    return img.resize((at.W, at.H), Image.LANCZOS)


def head(i, muted):
    w, h = at.COL_W, at.HEAD_H
    img = Image.new("RGB", (w * SS, h * SS), GROUND if muted else DRUM_INK[i])
    d = ImageDraw.Draw(img)
    if muted:
        hatch(d, (0, 0, w, h))
        rect(d, (4, 0, oswald(25).getlength(DRUMS[i]) / SS + 20, h), GROUND)
    text(d, (14, 0, 150, h), DRUMS[i], oswald(25), INK if muted else ON)
    return img.resize((w, h), Image.LANCZOS)


def mute_button(i, muted):
    """Filled with the drum's color while the drum plays, hatched and empty while it is muted."""
    w, h = at.MUTE_BTN
    img = Image.new("RGB", (w * SS, h * SS), GROUND if muted else DRUM_INK[i])
    d = ImageDraw.Draw(img)
    word, font = "Muted" if muted else "Playing", oswald(25)
    if muted:
        hatch(d, (0, 0, w, h))
        wide = font.getlength(word) / SS + 24
        rect(d, ((w - wide) / 2, 10, wide, h - 20), GROUND)
        rect(d, (0, 0, w, h), outline=INK_2, width=2)
    text(d, (0, 0, w, h), word, font, INK if muted else ON, "m")
    return img.resize((w, h), Image.LANCZOS)


def tap_button(tap, pressed):
    """A press, not a state: an outline in Frank's color, filled for as long as MPC shows it pressed."""
    _, _, w, h = tap["box"]
    img = Image.new("RGB", (w * SS, h * SS), at.FRANK if pressed else GROUND)
    d = ImageDraw.Draw(img)
    rect(d, (0, 0, w, h), outline=at.FRANK, width=2)
    if "hint" in tap:
        text(d, (14, 0, 60, h), tap["word"], oswald(23), ON if pressed else INK)
        label(d, (60, 1, w - 74, h), tap["hint"], 15, ON if pressed else INK_2, "r")
    else:
        text(d, (0, 0, w, h), tap["word"], oswald(23), ON if pressed else INK, "m")
    return img.resize((w, h), Image.LANCZOS)


def veil():
    """What lies over a drum's lane: nothing while it plays, most of the screen's ground while muted."""
    off = Image.new("RGBA", at.VEIL, rgb(CRT) + (round(255 * at.VEILED),))
    return strip([Image.new("RGBA", at.VEIL, (0, 0, 0, 0)), off])


def lane_strip(i):
    """A pair of a drum's steps, drawn at 1x with hard edges."""
    out = clear_strip((at.PAIR_W, at.LANE_H), at.LANE_FRAMES)
    d = ImageDraw.Draw(out)
    for f in range(at.LANE_FRAMES):
        for k, level in enumerate((f >> 2, f & 3)):
            if level:
                foot = (f + 1) * at.LANE_H - 1
                x = k * at.LANE_STEP
                d.rectangle([x, foot - at.LEVEL_H[level] + 1, x + at.BAR_W - 1, foot], fill=DRUM_INK[i])
    return out


def battery_strip(i):
    size, step = at.BATT
    out = clear_strip((step * at.ZONES - (step - size), size), at.ZONES)
    d = ImageDraw.Draw(out)
    for f in range(at.ZONES):
        for q in range(at.ZONES):
            box = [q * step, f * size, q * step + size - 1, (f + 1) * size - 1]
            d.rectangle(box, **(dict(fill=DRUM_INK[i]) if q <= f else dict(outline=LINE)))
    return out


def limb_strip(i):
    """Seven kinds, then the same with one stitch and with two, then all 21 again dimmed; groove 1's takes, in
    order. The ghost's string goes behind the near hand, which is printed, so the arm's shape is cut out of it."""
    box = at.LIMBS[i]
    small = lambda im: im.resize((box[2], box[3]), Image.LANCZOS)
    arm = svg(frank_parts.near_arm(), box, SPIN).getchannel("A") if DRUMS[i] == "Ghosts" else None
    frames = []
    for color in (DRUM_INK[i], dim(DRUM_INK[i])):
        for take in range(at.TAKES):
            im = svg(frank_parts.limb(DRUMS[i].lower(), take, color), box, SPIN)
            if arm:
                im.putalpha(ImageChops.multiply(im.getchannel("A"), ImageChops.invert(arm)))
            frames.append(small(im))
    return strip(frames)


def face_strip():
    return strip([svg(frank_parts.face(f), at.FACE, SPIN).resize(at.FACE[2:], Image.LANCZOS) for f in at.FEELS])


def main():
    os.makedirs(os.path.join(OUT, "browser_images"), exist_ok=True)   # lower case, exact: MPC's file system is case-sensitive
    art = {"bg.png": background(), "face.png": face_strip(), "veil.png": veil(),
           "browser_images/soundsmode.png": soundsmode("Frank"), "browser_images/trackedit.png": trackedit("Frank")}
    for dial in {at.strip_name(dl): dl for dl in at.DIALS}.values():
        art[at.strip_name(dial)] = neon.knob_strip(*dial["size"], dial["color"])
    for i, name in enumerate(n.lower() for n in DRUMS):
        art.update({"head_%s.png" % name: strip([head(i, 0), head(i, 1)]), "lane_%s.png" % name: lane_strip(i),
                    "battery_%s.png" % name: battery_strip(i), "limb_%s.png" % name: limb_strip(i),
                    "mute_%s_playing.png" % name: mute_button(i, 0), "mute_%s_muted.png" % name: mute_button(i, 1)})
    for tap, name in zip(at.TAPS, at.TAP_FILES):
        art.update({"%s_up.png" % name: tap_button(tap, 0), "%s_down.png" % name: tap_button(tap, 1)})
    held = 0
    for name, im in sorted(art.items()):
        path = os.path.join(OUT, name)
        im.save(path, optimize=True)
        held += im.width * im.height * 4 * (not name.startswith("browser"))
        print("  %-30s %4d x %-5d %7d bytes" % (name, im.width, im.height, os.path.getsize(path)))
    print("  the page holds %.1f MB of pictures once decoded" % (held / 1e6))


if __name__ == "__main__":
    main()
