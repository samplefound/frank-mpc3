#!/usr/bin/env python3
"""Check the C generator against Generate's own JavaScript, statistically.

    python3 tools/parity.py [path/to/frank.html] [grooves per set]

The two use different random number generators, so single grooves can never match; what has to
match is the distribution. This runs genPadRow and pickSet copied verbatim out of frank.html in
JavaScriptCore (the engine Safari and the iPad run) and the C port compiled natively with clang.
For every set it generates the same number of grooves in each and compares every pad's hit rate
and mean velocity at every step; then it compares how often each set is chosen. Needs only what
ships with macOS.
"""
import json
import math
import os
import re
import subprocess
import sys
import tempfile


def site_page():
    """The web app's page, frank.html, in a Sample Found checkout beside this repo."""
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    pages = [os.path.join(root, d, "public", "apps", "frank.html") for d in ("sample-found", "_SampleFound")]
    return next((p for p in pages if os.path.exists(p)), pages[0])


HERE = os.path.dirname(os.path.abspath(__file__))
VST = os.path.join(HERE, "..", "vst")
JSC = "/System/Library/Frameworks/JavaScriptCore.framework/Versions/A/Helpers/jsc"
PICKS = 200000

C_HARNESS = r'''
#define HOST_TEST 1
#include "generate_vst.c"
int main(int argc, char **argv) {
    int n = atoi(argv[1]), picks = atoi(argv[2]);
    static gen_t g;
    g.rng = 0x12345678u;
    printf("{\"sets\":[");
    for (int i = 0; i < GEN_SETS_N; i++) {
        static long hits[16][32]; static double vel[16][32];
        memset(hits, 0, sizeof hits); memset(vel, 0, sizeof vel);
        g.set = i;
        for (int r = 0; r < n; r++) {
            memset(&g.groove, 0, sizeof g.groove);
            generate_groove(&g);
            for (int p = 0; p < 16; p++) for (int s = 0; s < 32; s++)
                if (g.groove.vel[p][s]) { hits[p][s]++; vel[p][s] += g.groove.vel[p][s] / 100.0; }
        }
        printf(i ? ",{\"hits\":[" : "{\"hits\":[");
        for (int p = 0; p < 16; p++) { printf(p ? ",[" : "["); for (int s = 0; s < 32; s++) printf(s ? ",%ld" : "%ld", hits[p][s]); printf("]"); }
        printf("],\"vel\":[");
        for (int p = 0; p < 16; p++) { printf(p ? ",[" : "["); for (int s = 0; s < 32; s++) printf(s ? ",%.6f" : "%.6f", vel[p][s]); printf("]"); }
        printf("]}");
    }
    long count[GEN_SETS_N] = {0};
    for (int r = 0; r < picks; r++) count[pick_set(&g)]++;
    printf("],\"picks\":[");
    for (int i = 0; i < GEN_SETS_N; i++) printf(i ? ",%ld" : "%ld", count[i]);
    printf("]}\n");
    return 0;
}
'''

JS_HARNESS = r'''
const GEN_SETS = %(stats)s;
const STYLES = [...new Set(GEN_SETS.sets.map(s=>s.style))];
%(genPadRow)s
%(pickSet)s
const N = %(n)d, PICKS = %(picks)d;
const out = {sets: [], picks: []};
for (const S of GEN_SETS.sets) {
  const hits = [], vel = [];
  for (let p = 0; p < 16; p++) { hits.push(new Array(32).fill(0)); vel.push(new Array(32).fill(0)); }
  for (let r = 0; r < N; r++) {
    /* generateGroove's own loop, on an empty grid: the set's pads in its order */
    const grid = new Array(16); for (let i = 0; i < 16; i++) grid[i] = {};
    const ctx = {};
    for (const idx of S.order) { grid[idx] = genPadRow(idx, ctx, S); ctx[idx] = grid[idx]; }
    for (let p = 0; p < 16; p++) for (const s in grid[p]) { hits[p][+s]++; vel[p][+s] += grid[p][s]; }
  }
  out.sets.push({hits, vel});
}
const count = new Array(GEN_SETS.sets.length).fill(0);
for (let r = 0; r < PICKS; r++) count[GEN_SETS.sets.indexOf(pickSet())]++;
out.picks = count;
print(JSON.stringify(out));
'''


def grab(html, name, pattern, src):
    m = re.search(pattern, html, re.S | re.M)
    if not m:
        sys.exit("%s not found in %s" % (name, src))
    return m.group(0) if name != "genStats" else m.group(1)


def main():
    src = sys.argv[1] if len(sys.argv) > 1 else site_page()
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    html = open(src, encoding="utf-8").read()
    stats = grab(html, "genStats", r'<script[^>]*id="genStats"[^>]*>(.*?)</script>', src)
    fn = grab(html, "genPadRow", r"^function genPadRow\(idx, ctx, S\)\{.*?^\}$", src)
    pick = grab(html, "pickSet", r"^function pickSet\(\)\{.*?^\}$", src)
    sets = json.loads(stats)["sets"]

    with tempfile.TemporaryDirectory() as tmp:
        js = os.path.join(tmp, "parity.js")
        open(js, "w").write(JS_HARNESS % {"stats": stats, "genPadRow": fn, "pickSet": pick, "n": n, "picks": PICKS})
        cj = json.loads(subprocess.check_output([JSC, js]))
        c = os.path.join(tmp, "parity.c")
        open(c, "w").write(C_HARNESS)
        exe = os.path.join(tmp, "parity")
        subprocess.check_call(["clang", "-O2", "-std=gnu11", "-w", "-I", VST, "-o", exe, c, "-lm"])
        cc = json.loads(subprocess.check_output([exe, str(n), str(PICKS)]))

    worst_z = worst_v = 0.0
    cells = stray = 0
    lines = []
    for i, s in enumerate(sets):
        a, b = cj["sets"][i], cc["sets"][i]
        rz = rv = 0.0
        for p in s["order"]:
            for st in range(32):
                cells += 1
                pa, pb = a["hits"][p][st] / n, b["hits"][p][st] / n
                pooled = (a["hits"][p][st] + b["hits"][p][st]) / (2 * n)
                sd = math.sqrt(max(pooled * (1 - pooled), 1e-12) * 2 / n)
                rz = max(rz, abs(pa - pb) / sd if pooled > 0 else 0.0)
                hj, hc = a["hits"][p][st], b["hits"][p][st]
                if hj >= 50 and hc >= 50:
                    # Velocity is the set's value plus uniform jitter of +/-0.08 (sd 0.0462) in
                    # both, so a gap in the means is measured against that jitter's sampling error.
                    gap = abs(a["vel"][p][st] / hj - b["vel"][p][st] / hc)
                    rv = max(rv, gap / (0.0462 * math.sqrt(1 / hj + 1 / hc)))
        stray += sum(sum(b["hits"][p]) for p in range(16) if p not in s["order"])
        worst_z, worst_v = max(worst_z, rz), max(worst_v, rv)
        lines.append("  %-12s worst hit-rate gap %.2f sd, worst mean-velocity gap %.2f sd" % (s["id"], rz, rv))

    # The set choice: counts from the two pickers against each other, a two-sample test per set.
    pz = 0.0
    for i, s in enumerate(sets):
        a, b = cj["picks"][i] / PICKS, cc["picks"][i] / PICKS
        pooled = (cj["picks"][i] + cc["picks"][i]) / (2 * PICKS)
        pz = max(pz, abs(a - b) / math.sqrt(max(pooled * (1 - pooled), 1e-12) * 2 / PICKS))
    shares = ", ".join("%s %.1f%%" % (s["id"], 100 * cc["picks"][i] / PICKS) for i, s in enumerate(sets))

    print("%d grooves per set, JavaScriptCore vs C, %d cells" % (n, cells))
    print("\n".join(lines))
    print("  set choice   worst gap %.2f sd over %d picks each (C: %s)" % (pz, PICKS, shares))
    # Over a thousand cells, a max near 3.5 sd is what chance alone produces; 4.5 is a real difference.
    ok = worst_z < 4.5 and worst_v < 4.5 and pz < 4.5 and stray == 0
    print("PARITY OK" if ok else "PARITY FAILED",
          "(worst %.2f sd on hit rate, %.2f sd on velocity, %.2f sd on set choice, %d stray hits)"
          % (worst_z, worst_v, pz, stray))
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
