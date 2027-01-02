# Copyright (C) 2026 Sample Found
"""Frank's parts as SVG text, in the 400 x 302 space of the picture on his page. Drawn new for the MPC.
limb(drum, take): drum is kick, snare, hats or ghosts; take is 0 (Original) to 20, on groove 1 unless told. face(feel): the face and the sparks.
body() and near_arm() are what never changes. tools/make_art.py turns them into the page's pictures."""
BG, PLUM, SPARK, INK, LINE = "#130f22", "#e39af8", "#fff6c8", "#f4f2ff", "#454058"
COLOR = {"kick": "#ff7f6f", "snare": "#92adff", "hats": "#a6e36b", "ghosts": "#52ddf0"}
FEELS = ("Mechanical", "Rigid", "Loose", "Sloppy", "Drunk")
TAKES = 21


def take_number(text):
    return 0 if text == "Original" else int(text.split()[-1])


STEP = {"kick": 1, "snare": 3, "hats": 5, "ghosts": 2}   # how many kinds a limb moves on with each groove


def part(drum, take, groove=1):
    """A limb's kind, of seven, and its stitches, none to two: the OP-1 Field's rule. The plugin picks the same (show_update)."""
    return (take + (groove - 1) * STEP[drum]) % 7, take // 7


def limb(drum, take, color=None, bg=BG, groove=1):
    c, (kind, st) = color or COLOR[drum], part(drum, take, groove)
    marks = lambda n, x, y, dx, dy, lx, ly: "".join(f'<path d="M{x+i*dx} {y+i*dy}l{lx} {ly}" stroke="{bg}" stroke-width="3"/>' for i in range(n))
    if drum == "kick":
        cuff = f'<path d="M205 232H232V247H205Z" fill="{c}"/>'
        return cuff + [
            f'<path d="M205 240H232V252Q262 252 264 273H205Z" fill="{c}"/><path d="M212 262H262" stroke="{bg}" stroke-width="3"/>',                                    # boot
            f'<path d="M211 246 226 251 211 256 226 261 211 266" stroke="{c}" stroke-width="5" fill="none"/><path d="M203 267H236V274H203Z" fill="{c}"/>',               # spring
            f'<path d="M211 246H226L222 266H215Z" fill="{c}"/><path d="M209 266H228V274H209Z" fill="{c}"/>',                                                          # peg
            f'<path d="M205 244H232Q248 260 266 264V273H205Z" fill="{c}"/><path d="M226 262 236 271M240 263 250 271" stroke="{bg}" stroke-width="3"/>',                 # flipper
            f'<circle cx="219" cy="259" r="15" fill="{c}"/><circle cx="219" cy="259" r="5" fill="{bg}"/>',                                                             # wheel
            f'<path d="M205 244H232V248Q256 248 258 261H205Z" fill="{c}"/><circle cx="214" cy="267" r="7" fill="{c}"/><circle cx="248" cy="267" r="7" fill="{c}"/>',      # roller skate
            f'<path d="M207 244H230L234 258 262 264 252 267 262 274 236 271 224 274 206 273Z" fill="{c}"/>',                                                           # claw
        ][kind] + marks(st, 212, 235, 0, 4.5, 13, 0)
    if drum == "snare":
        # drawn for his other side and turned round, so he hits with the arm on the left of the screen, as on the OP-1 Field
        return f'<g transform="matrix(-1 0 0 1 402 0)"><path d="M238 152 270 172 276 140" stroke="{c}" stroke-width="14" fill="none"/>' + marks(st, 254, 153, 6.5, 4, -6, 10) + [
            f'<path d="M276 140 304 90" stroke="{c}" stroke-width="7"/><circle cx="306" cy="87" r="8" fill="{c}"/>',                                                   # drumstick
            f'<path d="M276 140 290 96" stroke="{c}" stroke-width="8"/><path d="M268 78 314 92 309 110 263 96Z" fill="{c}"/>',                                          # hammer
            f'<path d="M276 140 288 106" stroke="{c}" stroke-width="7"/><path d="M274 80 270 100 303 111 311 92M294 84 287 104" stroke="{c}" stroke-width="6" fill="none"/>',   # fork
            f'<path d="M276 140 288 108" stroke="{c}" stroke-width="10"/><path d="M279 82A17 17 0 1 0 308 92" stroke="{c}" stroke-width="10" fill="none"/>',              # wrench
            f'<path d="M276 140 286 112" stroke="{c}" stroke-width="7"/><circle cx="292" cy="98" r="17" fill="{c}"/><circle cx="292" cy="98" r="11" fill="none" stroke="{bg}" stroke-width="3"/>',   # frying pan
            f'<path d="M276 140 284 118" stroke="{c}" stroke-width="7"/><path d="M272 82 268 100A17 17 0 0 0 301 111L307 93" stroke="{c}" stroke-width="11" fill="none" stroke-linecap="butt"/><path d="M263 90 279 95M297 100 313 105" stroke="{bg}" stroke-width="3" stroke-linecap="butt"/>',   # magnet
            f'<path d="M276 140 288 104" stroke="{c}" stroke-width="7"/><path d="M269 102Q276 78 296 84 316 90 306 114Z" fill="{c}"/>',                                  # plunger
        ][kind] + "</g>"
    if drum == "hats":
        return f'<g fill="{c}">' + [
            f'<path d="M150 60Q201 40 252 60Z"/><path d="M150 40Q201 58 252 40Q201 22 150 40Z"/><path d="M201 30V18" stroke="{c}" stroke-width="5"/>',                  # cymbals
            '<path d="M150 54H252V62H150Z"/><path d="M168 54V44A33 32 0 0 1 234 44V54Z"/>',                                                                          # bowler
            '<path d="M172 62 201 14 230 62Z"/><circle cx="201" cy="14" r="7"/>',                                                                                    # party hat
            f'<path d="M146 54H256V62H146Z"/><path d="M168 54 162 12H240L234 54Z"/><path d="M166 45H236" stroke="{bg}" stroke-width="4"/>',                              # top hat
            f'<path d="M162 62A39 36 0 0 1 240 62Z"/><path d="M232 54H258V62H232Z"/><path d="M201 26V16M172 14H230" stroke="{c}" stroke-width="6"/>',                    # propeller cap
            '<path d="M188 62V50Q178 42 178 31A23 23 0 0 1 224 31Q224 42 214 50V62Z"/>' + f'<path d="M190 53H212" stroke="{bg}" stroke-width="3"/>',                       # light bulb
            '<path d="M162 62 156 24 180 42 201 16 222 42 246 24 240 62Z"/>',                                                                                       # crown
        ][kind] + "</g>" + marks(st, 196, 34, 5, 0, 0, 9)
    if drum == "ghosts":
        eye = lambda x, y, r=3: f'<circle cx="{x}" cy="{y}" r="{r}" fill="{bg}"/>'
        body = lambda d: f'<path d="{d}" fill="{c}"/>'
        # up beside his head on the right, on a string from the hand near_arm() holds out
        return f'<path d="M282 193Q303 188 291 150" stroke="{c}" stroke-width="2.5" fill="none"/><g transform="translate(185 -72)">' + [
            body("M90 236V196A16 17 0 0 1 122 196V236L114 229 106 236 98 229Z") + eye(100, 197) + eye(112, 197),                                                      # plain
            body("M96 240V190A10 12 0 0 1 116 190V240L111 233 106 240 101 233Z") + eye(102, 193, 2.5) + eye(110, 193, 2.5),                                            # thin
            body("M88 238V176L98 187H114L124 176V238L115 230 106 238 97 230Z") + eye(106, 199, 5),                                                                  # one eye, ears
            body("M84 232V206A22 21 0 0 1 128 206V232L121 226 113 232 106 226 99 232 91 226Z") + eye(97, 202) + eye(115, 202),                                          # round
            body("M90 236V196A16 17 0 0 1 122 196V236L114 229 106 236 98 229Z") + f'<path d="M91 192 98 172 84 168 112 170 121 192Z" fill="{c}"/><circle cx="85" cy="171" r="5" fill="{c}"/><path d="M92 191H120" stroke="{bg}" stroke-width="2.5"/><path d="M96 201h7M109 201h7" stroke="{bg}" stroke-width="3"/>',   # nightcap
            body("M90 236V196A16 17 0 0 1 122 196V236L114 229 106 236 98 229Z") + body("M92 204 80 196 84 214 92 214ZM120 204 132 196 128 214 120 214Z") + eye(100, 197) + eye(112, 197),   # wings
            body("M86 238V194A10 12 0 0 1 106 192 10 12 0 0 1 126 194V238L116 230 106 238 96 230Z") + eye(96, 196) + eye(116, 196),                                    # two heads
        ][kind] + f'<ellipse cx="106" cy="211" rx="3.5" ry="{4 if kind == 3 else 5}" fill="{bg}"/>' + marks(st, 102, 220, 0, 4, 8, 0) + "</g>"
    raise ValueError(drum)


def face(feel, p=PLUM, bg=BG):
    f = FEELS.index(feel)
    eyes, mouth = [("M174 90h12v10h-12zM202 90h12v10h-12z", "M176 115H212"), ("M173 95H187M201 95H215", "M174 118h8v-8h8v8h8v-8h8v8h8"), ("M173 95H187M201 95H215", "M174 114l7-5 7 10 7-14 7 14 7-8 6 3"),
                   ("M173 98 187 92M201 93 215 99", "M173 112q7 9 14 2t14 0 14 2"), ("M172 88l12 12m0-12l-12 12M202 88l12 12m0-12l-12 12", "M172 115q6-9 12 0t12 0 12 0 8 1")][f]
    spark = ["M76 70 98 70 M324 70 302 70", "M76 70 96 64 110 70 M324 70 304 64 290 70", "M76 70 98 58 98 76 126 62 M324 70 302 58 302 76 274 62",
             "M76 72 94 60 96 80 118 62 120 78 134 70 M324 72 306 60 304 80 282 62 280 78 266 70", "M76 72 96 84 92 62 116 88 112 58 138 80 M324 72 304 84 308 62 284 88 288 58 264 80"][f]
    return f'<path d="{spark}" stroke="{SPARK}" stroke-width="4.5" fill="none"/><path d="{eyes}" stroke="{p}" stroke-width="{5 if f == 4 else 3 if f == 0 else 8 if f in (1, 2) else 6}" fill="{p if f == 0 else "none"}"/><path d="{mouth}" stroke="{p}" stroke-width="3.5" fill="none"/>'


def body(p=PLUM, ink=INK, bg=BG):
    """The coils, the floor, and all of Frank that no control changes. The near arm is apart, since the ghost's string goes behind its hand."""
    coil = lambda x: "".join(f'<rect x="{x-20}" y="{y}" width="40" height="9" rx="4.5" fill="{p}"/>' for y in range(112, 250, 17)) + f'<rect x="{x-5}" y="92" width="10" height="170" fill="{p}"/><circle cx="{x}" cy="76" r="23" fill="{p}"/><rect x="{x-32}" y="258" width="64" height="14" rx="3" fill="{p}"/>'
    stitches = "".join(f'<path d="M196 {153+i*14}h10" stroke="{bg}" stroke-width="3"/>' for i in range(5))
    return (coil(50) + coil(350) + f'<path d="M0 276H400" stroke="{LINE}" stroke-width="3"/>'
            f'<path d="M184 214V262M218 214V236" stroke="{ink}" stroke-width="15"/><path d="M172 258H194V273H164Q164 260 172 258Z" fill="{ink}"/>'
            f'<path d="M160 142H242L236 222H166Z" fill="{ink}"/><path d="M201 142V222" stroke="{bg}" stroke-width="3"/>{stitches}{near_arm(ink)}'
            f'<rect x="152" y="64" width="98" height="74" rx="8" fill="{ink}"/><rect x="161" y="74" width="66" height="55" rx="6" fill="{bg}"/>'
            f'<circle cx="239" cy="86" r="4" fill="{bg}"/><circle cx="239" cy="100" r="4" fill="{bg}"/>')


def near_arm(ink=INK):
    return f'<path d="M238 152 258 184 282 193" stroke="{ink}" stroke-width="13" fill="none"/>'
