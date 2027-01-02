#!/usr/bin/env python3
"""Write Frank's MPC page definition (TUI.json, Q-Links.json, version.xml) into vst/build/skin/.

    python3 tools/make_skin.py

The artwork is drawn by tools/make_art.py into the same folder; both read tools/layout.py, so the
controls MPC places here sit exactly over what the artwork prints. The format was read off Akai's
own pages on the device: the Decimator for the knob, a page and its background, the AIR components
for a button, and Electric for one Q-Link area per bank.

Most of the page is pictures that follow a value and ignore touches: a knob filmstrip bound to one
of the plugin's own display values (the lanes, the limbs, the face, the batteries) or to a drum's
mute (its head and the veil over its lane). MPC draws parts in the order given, so Frank's face goes
under his snare arm, and a veil over its lane.

MPC finds a page by folder name, "<vendor> - VST - <plugin name>", inside the plugin's own folder
in "VST2 Plugins". Paths inside are relative to Plugin
Skins/, except the stock files the page imports, which are Akai's own on the device. The format's
keys are Akai's and British (colour, focussed, horizontallyCentred), and must stay that way: they are
field names, not prose.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import layout as at  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "vst", "build", "skin", "Sample Found - VST - Frank")
STOCK = "/usr/share/Akai/Content/Synths"
VERSION = "1.7.0.0"


def argb(hex_rgb):
    return "ff" + hex_rgb.lstrip("#").lower()


def bounds(x, y, w, h, focus="No", invalid="Show"):
    return {"version": 2, "acceptsHWFocus": focus, "showWhenDataModelInvalid": invalid,
            "whenVisible": "Always", "boundsType": "Absolute", "bounds": "%d %d %d %d" % (x, y, w, h),
            "additionalInvalidatingHandles": []}


def part(name, kind, data, box, focus="No"):
    return {"version": 2, "componentData": {"version": 1, "name": name, "type": kind, "data": data},
            "handle remapping": {"version": 1, "map": []}, "bounds": bounds(*box, focus=focus)}


# A dial's focus frame draws no outline: every dial showed a red box, 2026-11-12, and they were
# not wanted. The red is the Focus part's outline (e81f40, the only red on the page), which Akai's
# own knobs carry too, with the same Q-Link action; why every dial showed it at once is not known.
# The faint focus tint stays. Mutes and pads keep their outline.
def focus_frame(w, h, outline=True):
    return part("Focus", "Focus", {"version": 1, "backgroundColour": "19ffffff",
                                   "outlineColour": "ffe81f40" if outline else "00000000",
                                   "backgroundInset": 4.0, "outlineThickness": 1.0 if outline else 0.0}, (0, 0, w, h))


# Touching a control banks the Q-Links to the bank holding its parameter. Without this action a touch
# focuses and turns the control but leaves the Q-Links where they were, which 0.6 to 1.2 shipped
# (found on an MPC, 2026-11-12). Akai's SDK, ui-reference.md 4.2 and 8.3.
QLINK_ON_TOUCH = {"version": 1, "onAction": "Mouse Down", "handler": "Q-Link", "handleName": "Data", "additionalData": ""}


def component(key, parts, ignore_presses=False, actions=()):
    none = {"version": 1, "colour": "0", "image": ""}
    return {"key": key, "value": {"version": 4, "actions": list(actions),
                                  "backgroundData": {"version": 1, "focussed": none, "unfocussed": none},
                                  "ignoreMousePresses": ignore_presses, "disableCoarseDataWheel": False, "repeats": 1,
                                  "hideQLinkBounds": False, "componentsData": parts}}


def value_label(box, em, justification="left verticallyCentred", weight="SemiBold"):
    """A value's own words, in the one family MPC draws that suits the page."""
    return part("Value", "Label", {"version": 1,
                                   "textStyle": {"version": 1,
                                                 "font": {"version": 1, "name": "Titillium Web", "style": weight,
                                                          "height": round(em * at.LINE_EM, 1)},
                                                 "colour": argb(at.INK), "justification": justification, "case": "Original"},
                                   "type": "Value", "handleName": "Data"}, box)


def filmstrip(image, frames, box):
    return part("Knob", "Knob", {"version": 5, "knobType": "FilmStrip", "filmStrip": image, "numFrames": frames,
                                 "invert": False, "dragOrientation": "Vertical", "handleName": "Data"}, box)


def dial_component(key, dial):
    """A knob in its cell of the page, with its value beside it in the drum table, so a tap anywhere
    in the cell takes the knob."""
    (size, frames), (x, y, w, h) = dial["size"], dial["box"]
    parts = [focus_frame(w, h, outline=False),
             filmstrip(at.strip_name(dial), frames, (dial["cx"] - size // 2 - x, dial["cy"] - size // 2 - y, size, size))]
    if dial.get("value"):
        parts.append(value_label((at.VALUE_X, dial["cy"] - 19 - y, dial.get("wide", at.VALUE_W), 40), at.VALUE_EM))
    return component(key, parts, actions=[QLINK_ON_TOUCH])


def mute_component(name):
    w, h = at.MUTE_BTN
    return component("sfMute" + name, [
        focus_frame(w, h),
        # the button is on when the mute is: on shows the muted (hatched) image, off the playing one
        part("", "Button", {"version": 2, "onImage": "mute_%s_muted.png" % name.lower(), "offImage": "mute_%s_playing.png" % name.lower(),
                            "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data", "gestureBehaviour": "Instant"},
             (0, 0, w, h)),
    ])


def tap_component(name, file, size):
    """A tap sends 1 and the plugin puts it back to 0, so every tap is a press. On no Q-Link bank, and it takes no
    focus, so the main wheel stays on the dial it was on, as Wren's taps were seen to leave it (MPC OS 3.11.0)."""
    return component("sfTap" + name, [
        part("", "Button", {"version": 2, "onImage": file + "_down.png", "offImage": file + "_up.png",
                            "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data", "gestureBehaviour": "Instant"},
             (0, 0) + tuple(size)),
    ])


def picture(key, image, frames, size):
    """A strip that shows a value and cannot be touched."""
    return component(key, [filmstrip(image, frames, (0, 0) + tuple(size))], ignore_presses=True)


def placed(name, kind, param, box, focus):
    return {"version": 2, "componentData": {"version": 1, "name": name, "type": kind, "data": {"version": 1, "handleName": "Data"}},
            "handle remapping": {"version": 1, "map": [{"key": "Data", "value": "Parameter %d" % param}]},
            "bounds": bounds(*box, focus=focus, invalid="Hide")}


def page():
    defs, parts = {}, []

    def put(name, key, comp, param, box, focus="No"):
        defs.setdefault(key, comp)
        parts.append(placed(name, key, param, box, focus))

    for dl in at.DIALS:
        kind = {at.P_FEEL: "Feel", at.P_TIMING: "Timing"}.get(dl["param"], "") or (
            "Take" if at.P_TAKE0 <= dl["param"] < at.P_DENS0 else "Density" if dl.get("value") else "")
        key = "sf%s%s" % (kind, at.strip_name(dl)[:-4].title().replace("_", ""))
        put("P%d" % dl["param"], key, dial_component(key, dl), dl["param"], dl["box"], "Yes")
    for tap, file, name in zip(at.TAPS, at.TAP_FILES, ("Back", "On", "Jolt")):
        put("P%d" % tap["param"], "sfTap" + name, tap_component(name, file, tap["box"][2:]), tap["param"], tap["box"])
    for d, name in enumerate(at.DRUMS):
        low, x = name.lower(), at.COL_X[d]
        m = at.MUTES[d]
        put("P%d" % m["param"], "sfMute" + name, mute_component(name), m["param"], (m["x"], m["y"]) + at.MUTE_BTN, "Yes")
        size = (at.COL_W, at.HEAD_H)
        put("Head%d" % d, "sfHead" + name, picture("sfHead" + name, "head_%s.png" % low, 2, size), m["param"], (x, at.HEAD_Y) + size)
        size = (at.BATT[1] * at.ZONES - (at.BATT[1] - at.BATT[0]), at.BATT[0])
        put("Battery%d" % d, "sfBattery" + name, picture("sfBattery" + name, "battery_%s.png" % low, at.ZONES, size),
            at.P_BATT0 + d, (x + at.VALUE_X, 442 + at.BATT_Y) + size)
        size = (at.PAIR_W, at.LANE_H)
        for q in range(at.LANE_PAIRS):
            put("L%d_%d" % (d, q), "sfLane" + name, picture("sfLane" + name, "lane_%s.png" % low, at.LANE_FRAMES, size),
                at.P_LANE0 + d * at.LANE_PAIRS + q, (at.pair_x(q), at.LANE_TOPS[d]) + size)
        put("Veil%d" % d, "sfVeil", picture("sfVeil", "veil.png", 2, at.VEIL), m["param"],
            (at.LANES_X - 114, at.LANE_TOPS[d] - 2) + at.VEIL)
    # Frank: his face and the sparks, then his limbs over them
    fx, fy = at.FRANK_BOX[:2]
    x, y, w, h = at.FACE
    put("Face", "sfFace", picture("sfFace", "face.png", len(at.FEELS), (w, h)), at.P_FACE, (fx + x, fy + y, w, h))
    for d, name in enumerate(at.DRUMS):
        x, y, w, h = at.LIMBS[d]
        put("Limb%d" % d, "sfLimb" + name, picture("sfLimb" + name, "limb_%s.png" % name.lower(), at.LIMB_FRAMES, (w, h)),
            at.P_LIMB0 + d, (fx + x, fy + y, w, h))
    # the screen's words, for reading only: a knob below, or the plugin, sets them
    for name, param, box, em, just, weight in (("Groove", at.P_GROOVE, at.GROOVE_LABEL, at.GROOVE_EM, "left", "Bold"),
                                               ("Feel", at.P_FEEL, at.FEEL_LABEL, at.FEEL_EM, "left", "SemiBold"),
                                               ("Fx", at.P_FX, at.FX_LABEL, at.FX_EM, "right", "SemiBold")):
        label = value_label((0, 0) + box[2:], em, just + " verticallyCentred", weight)
        put(name, "sfCrt" + name, component("sfCrt" + name, [label], ignore_presses=True), param, box)
    defs = list(defs.values())
    bg = {"version": 1, "colour": argb(at.BG), "image": "bg.png"}
    defs.append({"key": "Frank", "value": {"version": 4, "actions": [],
                                              "backgroundData": {"version": 1, "focussed": bg, "unfocussed": bg},
                                              "ignoreMousePresses": False, "disableCoarseDataWheel": False, "repeats": 1,
                                              "hideQLinkBounds": False, "componentsData": parts}})
    return {"pageData": {
        "version": 1,
        "componentDefinitions": {
            "version": 2,
            "importFiles": [STOCK + "/Generic/Generic Knob Overlay.json", STOCK + "/Generic/Generic Menu Overlay.json"],
            "localComponentDefinitions": defs},
        "info": {"version": 1, "type": "CompleteDescription"},
        "tabs": [{"version": 3, "tabName": "Frank", "fnKeyIndex": 0, "fnKeySubIndex": 0,
                  "qlinkBoundsData": ["%d %d %d %d" % box for box, _ in at.QLINK_BANKS],
                  "componentName": "Frank", "initialSize": "0 0 %d %d" % (at.W, at.H), "scale": 1.0}]}}


def qlinks():
    """Bank b is column b + 1 of MPC's 4 x 4 grid, which counts from the bottom row up, so its
    Q-Links top to bottom are 13, 9, 5, 1 for the first column, 14, 10, 6, 2 for the second."""
    grid = {"Q-Link %d" % n: -1 for n in range(1, 17)}
    for b, (_, params) in enumerate(at.QLINK_BANKS):
        for row, p in enumerate(params):
            grid["Q-Link %d" % (13 + b - 4 * row)] = p
    return {"version": 4, "info": {"version": 1, "type": "CompleteDescription"},
            "Screen Mode Q-Links": {"version": 4, "map": [
                {"Tab": 1, "SubTab": 1, "Bank Direction": "Column", "Q-Links": grid}]},
            "Program Mode Q-Links": {"Q-Link %d" % n: -1 for n in range(1, 17)}}


def main():
    os.makedirs(os.path.join(OUT, "Plugin Skins"), exist_ok=True)
    with open(os.path.join(OUT, "version.xml"), "w") as f:
        f.write("<?xml version='1.0' encoding='utf-8'?>\n<plugincontent version=\"1.0\">\n"
                "\t<identifier>samplefound.vst.generate</identifier>\n\t<version>%s</version>\n"
                "</plugincontent>\n" % VERSION)
    for name, data in (("TUI.json", page()), ("Q-Links.json", qlinks())):
        with open(os.path.join(OUT, "Plugin Skins", name), "w") as f:
            json.dump(data, f, indent=4)
            f.write("\n")
    print("wrote", os.path.relpath(OUT))


if __name__ == "__main__":
    main()
