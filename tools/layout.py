"""Where everything on Frank's MPC page sits, in MPC's plugin area (1280 x 628).

One file, read by tools/make_art.py (which draws the background and every picture strip),
tools/make_skin.py (which tells MPC where the live controls go) and tools/preview.py, so the printed
artwork and the controls on top of it cannot drift apart. Since 1.6 the page is the Neon one with
Frank himself on it, settled 2026-12-28 so that the MPC and the OP-1 Field look related. The paper
page of 1.2 to 1.5 is in git history.
"""

W, H = 1280, 628
DRUMS = ["Kick", "Snare", "Hats", "Ghosts"]
FEELS = ["Mechanical", "Rigid", "Loose", "Sloppy", "Drunk"]

# The live controls' colors; the rest of the Neon scheme is in tools/neon.py
BG, INK = "#0a0814", "#f4f2ff"
FRANK = "#e39af8"                               # Groove and Feel
DRUM_INK = ["#ff7f6f", "#92adff", "#a6e36b", "#52ddf0"]

NAME, NAME_X, TAG, TAG_X = "Frank", 68, "A drummer built from parts.", 152
FOOT = ("Record the drum track to keep a groove. The punch-ins need Pad Perform on Notes, C major, "
        "so record those before you pick a key.")

# ---- parameters (generate_vst.c) ---------------------------------------------------------------
P_GROOVE, P_FEEL, P_TAKE0, P_DENS0, P_MUTE0 = 0, 1, 2, 6, 10
P_LANE0, LANE_PAIRS, LANE_FRAMES = 14, 16, 16   # 32 steps as 16 pairs; frame = l0 * 4 + l1, levels 0 to 3
P_FX = P_LANE0 + 4 * LANE_PAIRS                 # the screen's corner: what is punched in
P_LIMB0, P_FACE, P_BATT0 = P_FX + 1, P_FX + 5, P_FX + 6
P_TIMING, P_TAP0 = P_FX + 10, P_FX + 11          # Timing, then the taps: Back 10, On 10, Jolt
TAKES, ZONES = 21, 7

# ---- Frank ---------------------------------------------------------------------------------------
FRANK_BOX = (0, 53, 400, 302)
# A drum's limb is one strip: the 21 takes, then the same 21 dimmed for a muted drum. The boxes are
# in the picture's own 400 x 302, and hold every part drawn for that limb.
LIMBS = [(200, 230, 70, 50), (74, 62, 100, 122), (138, 2, 126, 66), (256, 88, 68, 112)]
LIMB_FRAMES = 2 * TAKES
FACE = (72, 54, 256, 78)                        # the face and the sparks, one frame a Feel
DIMMED = 0.7                                    # how far a muted drum's limb sinks into the ground

# ---- the screen ----------------------------------------------------------------------------------
SCREEN = (401, 53, 879, 200)
# Live text. MPC's text height is taken to be the font's whole line, as in JUCE, which MPC is built
# on: 1.521 times the em size for Titillium Web. The em sizes are here, LINE_EM turns them.
LINE_EM = 1.521
GROOVE_LABEL, GROOVE_EM = (424, 60, 450, 52), 34
FEEL_LABEL, FEEL_EM = (880, 66, 134, 40), 26
FX_LABEL, FX_EM = (1016, 66, 240, 40), 26
LANES_X, LANE_STEP, LANE_TOPS = 532, 22, [114 + 33 * d for d in range(4)]
LANE_NAME_X = 424
PAIR_W, LANE_H = 2 * LANE_STEP, 28
LEVEL_H, BAR_W = (0, 9, 17, 26), 18             # a step's bar at levels 0 to 3, standing on the row's foot
VEIL, VEILED = (850, 33), 0.62                  # over a muted drum's row, from 114 left of its steps


def pair_x(q):
    """A pair's left edge: the bars of a beat sit together, two pixels from the next beat's."""
    return LANES_X + q * PAIR_W + (q // 2) * 2


# ---- the drum table ------------------------------------------------------------------------------
COL_X, COL_W = [401 + 220 * d for d in range(4)], 219
HEAD_Y, HEAD_H = 254, 40
VALUE_X, VALUE_W, VALUE_EM = 100, 119, 24       # a dial's name and value, beside it
BATT_Y, BATT = 22, (12, 15)                     # the battery under Density's value: its cell, its step
MUTE_BTN = (195, 66)
MUTES = [dict(param=P_MUTE0 + d, x=COL_X[d] + 12, y=508) for d in range(4)]

# A knob's strip carries the ring, the face and the pointer. MPC holds a strip uncompressed, and the
# tallest that has run on an MPC is 10,160 pixels, so the large knob has 69 frames and stays under
# it. All the page's pictures come to about 22 MB; 1.5's were 12.
LARGE, SMALL = (88, 101), (76, 65)             # size, frames: odd, so a centered knob points straight up
# Groove has the left cell and the taps that move it; Feel and Timing are laid out as the drum table's dials are
GROOVE_W = 168
DIALS = [dict(param=P_GROOVE, size=LARGE, cx=84, cy=428, box=(0, 356, GROOVE_W, 120), color=FRANK)]
DIALS += [dict(param=_p, size=SMALL, cx=GROOVE_W + 53, cy=_cy, box=(GROOVE_W + 1, _y, 231, _h), color=FRANK, value=True, wide=127)
          for _p, _cy, _y, _h in ((P_FEEL, 414, 356, 115), (P_TIMING, 530, 472, 116))]
# A tap's word, its parameter and its button. Jolt goes to any groove but the one playing.
TAPS = [dict(word="\u221210", param=P_TAP0, box=(12, 480, 69, 45)), dict(word="+10", param=P_TAP0 + 1, box=(87, 480, 69, 45)),
        dict(word="Jolt", hint="RANDOM", param=P_TAP0 + 2, box=(12, 537, 144, 45))]
for _p, _cy, _y, _h in ((P_TAKE0, 340, 295, 96), (P_DENS0, 442, 392, 102)):
    DIALS += [dict(param=_p + d, size=SMALL, cx=COL_X[d] + 52, cy=_cy, box=(COL_X[d], _y, COL_W, _h),
                   color=DRUM_INK[d], value=True) for d in range(4)]


TAP_FILES = ["tap_back", "tap_on", "tap_jolt"]


def strip_name(dial):
    if dial["color"] == FRANK:
        return "knob_frank.png" if dial["size"] == LARGE else "knob_frank_small.png"
    return "knob_%s.png" % DRUMS[DRUM_INK.index(dial["color"])].lower()


# The Q-Link banks, in bank order: a set of four Q-Links steps through these, each a column of MPC's
# 4 x 4 grid counted from the bottom row up (13, 9, 5, 1 is the first). The mutes are left off on
# purpose: a Q-Link touch sends a false 0 or 1, which on a button is a real press.
QLINK_BANKS = [((2, 358, 396, 228), [P_GROOVE, P_FEEL, P_TIMING]), ((403, 296, 875, 94), [2, 3, 4, 5]), ((403, 393, 875, 100), [6, 7, 8, 9])]
