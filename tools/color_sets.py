#!/usr/bin/env python3
"""Make the other four colors of a released plugin: Green, Phosphor, Candy and Paper, from its Neon zip.

    python3 tools/color_sets.py RELEASED-mpc-sdk.zip OUT

Only the page's folder, "Plugin Skins", is drawn again. Both builds of the plugin, plugin.json, version.xml
and the license are copied from the released zip, so what has passed on an MPC is what every color runs.
The page is drawn from this checkout, as last committed, in Neon first: if that isn't the released page to the
pixel, the checkout isn't the release and the run stops. Writes NAME-VERSION-mpc-COLOR.zip and its .sha256.

One file, the same in both plugin repositories. The colors are the FM-1 firmware's five sets, with the Neon
page's extra tones worked out for each. Needs Pillow 12.3.0, and resvg-py 0.6.0 for Frank (tools/art.Dockerfile).
"""
import hashlib
import io
import os
import pathlib
import re
import subprocess
import sys
import tarfile
import tempfile
import zipfile

from PIL import Image, ImageChops

ROOT = pathlib.Path(__file__).resolve().parent.parent
NEON = dict(ground="#0a0814", lit="#1c182e", ink="#f4f2ff", ink2="#c5c3d0", line="#454058", hair="#272338",
            crt="#130f22", crtdim="#3a3452", on="#120f20", red="#ff7f6f", blue="#92adff", green="#a6e36b",
            teal="#52ddf0", plum="#e39af8", orange="#ffb454", spark="#fff6c8")
SHAPES = {k: NEON[k] for k in ("red", "blue", "green", "teal", "plum", "orange", "spark")}
SETS = {
    "neon": NEON,
    "green": dict(ground="#08251d", lit="#0f3328", ink="#74f0b4", ink2="#62c99a", line="#22685a", hair="#103931",
                  crt="#0a2e24", crtdim="#1f5243", on="#08251d", red="#ef6152", blue="#849aef", green="#9cd27b",
                  teal="#4ac2ce", plum="#c592de", orange="#f7925a", spark="#fff6c8"),
    "phosphor": dict(ground="#000000", lit="#0a2219", ink="#9cffd0", ink2="#8ef5c2", line="#1f6a4e", hair="#103828",
                     crt="#04120d", crtdim="#14432f", on="#04120d", **SHAPES),
    "candy": dict(ground="#fff4db", lit="#f7e6c5", ink="#2c1830", ink2="#503d4d", line="#c8b8a4", hair="#ebdabc",
                  crt="#fdf1d7", crtdim="#c8b8a4", on="#fff4db", red="#bd2200", blue="#245eb9", green="#336d03",
                  teal="#066888", plum="#8c3da5", orange="#905002", spark="#8c3da5"),
    "paper": dict(ground="#ecede9", lit="#f8f8f5", ink="#33302a", ink2="#504e46", line="#b8b9b2", hair="#d4d5cf",
                  crt="#f2f3ef", crtdim="#b8b9b2", on="#f8f8f5", red="#b23a2f", blue="#31469c", green="#4f7d14",
                  teal="#1f7a86", plum="#7c4d8a", orange="#905002", spark="#7c4d8a"),
}
STRINGS = {"candy": "#a8977f", "paper": "#9a9b93"}     # the two light sets: the thin lines of Frank's picture, darker
COLORED = ("neon.py", "layout.py", "frank_parts.py")   # every file of tools/ that names a page color
FONT = re.compile(r"ImageFont\.truetype\((.*)\)")
TUBE = "    x, y, w, h = box\n    dark = rgb(CRT)"
NAMES = "DRUMS[i].upper(), 17, DRUM_INK[i])"           # Frank's small drum names, beside the lanes


def once(text, old, new, where):
    if text.count(old) != 1:
        sys.exit("stopped: %s no longer has the line this changes: %s" % (where, old.strip()))
    return text.replace(old, new)


def tint(color, ink):
    """35% of the way to the ink: hats and ghosts are 4.4 and 4.5 to 1 on Paper, and small words need more."""
    a, b = ([int(c[i:i + 2], 16) for i in (1, 3, 5)] for c in (color, ink))
    return "#%02x%02x%02x" % tuple(round(p + (q - p) * .35) for p, q in zip(a, b))


def draw(name, source, tmp):
    """The page's folder in one color, as {file name: bytes}."""
    c, top = SETS[name], pathlib.Path(tmp) / name
    with tarfile.open(fileobj=io.BytesIO(source)) as tar:
        tar.extractall(top, filter="data")
    for f in COLORED:
        p = top / "tools" / f
        if not p.exists():
            continue
        text = p.read_text()
        for k, v in NEON.items():
            text = text.replace(v, "@%s@" % k)
        for k in NEON:
            text = text.replace("@%s@" % k, STRINGS[name] if k == "line" and f == "frank_parts.py" and name in STRINGS else c[k])
        if f == "neon.py" and name in STRINGS:         # a light page has no glowing tube, so its screen is flat
            text = once(text, TUBE, TUBE.replace("    dark", "    return rect(ImageDraw.Draw(img), box, CRT)\n    dark"), f)
        p.write_text(text)
    # The release was drawn where Pillow has no FriBidi, so its words are spaced by the basic layout.
    for p in (top / "tools").glob("*.py"):
        p.write_text(FONT.sub(r"ImageFont.truetype(\1, layout_engine=ImageFont.Layout.BASIC)", p.read_text()))
    art = top / "tools/make_art.py"
    if name == "paper" and (top / "tools/frank_parts.py").exists():
        inks = repr([tint(c[k], c["ink"]) for k in ("red", "blue", "green", "teal")])
        art.write_text(once(art.read_text(), NAMES, NAMES.replace("DRUM_INK[i]", inks + "[i]"), "make_art.py"))
    run = lambda *a: subprocess.run([sys.executable, *a], cwd=top, check=True, stdout=subprocess.DEVNULL)
    run("tools/make_skin.py")
    page = next((top / "vst/build/skin").glob("*/Plugin Skins"))
    run("tools/make_art.py", str(page))
    return {str(p.relative_to(page)).replace(os.sep, "/"): p.read_bytes() for p in page.rglob("*") if p.is_file()}


def same(a, b, name):
    if not name.endswith(".png"):
        return a == b
    a, b = (Image.open(io.BytesIO(v)).convert("RGBA") for v in (a, b))
    return a.size == b.size and not any(hi for _, hi in ImageChops.difference(a, b).getextrema())


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    released, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    m = re.fullmatch(r"(Frank|Wren)-(\d+\.\d+\.\d+)-mpc-sdk\.zip", released.name)
    if not m:
        sys.exit("stopped: %s isn't a release's zip" % released.name)
    with zipfile.ZipFile(released) as z:
        files = [(i, z.read(i)) for i in z.infolist()]
    page = "Sample Found - VST - %s/Plugin Skins/" % m[1]
    old = {i.filename[len(page):]: data for i, data in files if i.filename.startswith(page) and not i.is_dir()}
    source = subprocess.run(["git", "-C", str(ROOT), "archive", "HEAD", "tools", "fonts", "vst"], check=True, capture_output=True).stdout
    with tempfile.TemporaryDirectory() as tmp:
        drawn = {}
        for name in SETS:
            new = drawn[name] = draw(name, source, tmp)
            if set(new) != set(old):
                sys.exit("stopped: %s draws other files than the release: %s" % (name, sorted(set(new) ^ set(old))))
            if name == "neon":
                off = [f for f in old if not same(old[f], new[f], f)]
                if off:
                    sys.exit("stopped: this checkout's Neon page isn't the released one: " + ", ".join(off))
                print("neon: this checkout draws the released page to the pixel, %d files" % len(old))
    out.mkdir(parents=True, exist_ok=True)             # nothing is written until every color is drawn
    for name, new in drawn.items():
        if name != "neon":
            path = out / ("%s-%s-mpc-%s.zip" % (m[1], m[2], name))
            with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
                for i, data in files:
                    info = zipfile.ZipInfo(i.filename, i.date_time)
                    info.external_attr, info.create_system = i.external_attr, i.create_system
                    info.compress_type = zipfile.ZIP_STORED if i.is_dir() else zipfile.ZIP_DEFLATED
                    z.writestr(info, new.get(i.filename[len(page):], data) if i.filename.startswith(page) else data)
            sha = hashlib.sha256(path.read_bytes()).hexdigest()
            path.with_name(path.name + ".sha256").write_text("%s  %s\n" % (sha, path.name))
            changed = [f for f in old if old[f] != new[f]]
            print("%s: %d bytes, %s..., %d of %d page files differ" % (path.name, path.stat().st_size, sha[:8], len(changed), len(old)))


if __name__ == "__main__":
    main()
