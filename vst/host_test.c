/* Offline test of generate_vst.c, run under ASan and UBSan by build.sh. It loads a HOST_TEST
 * build of the plugin, which records the notes it would send instead of opening an ALSA port,
 * plays it against a simulated MPC transport (44100 Hz, 128-frame blocks, like the device), and
 * checks every note against what should sound, re-derived here from Generate's rules.
 * Prints PASSED or each failure, and exits non-zero on failure. */
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gen_stats.h"

typedef struct AEffect AEffect;
typedef intptr_t (*audioMasterCallback)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
struct AEffect {
    int32_t magic;
    intptr_t (*dispatcher)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
    void (*process)(AEffect *, float **, float **, int32_t);
    void (*setParameter)(AEffect *, int32_t, float);
    float (*getParameter)(AEffect *, int32_t);
    int32_t numPrograms, numParams, numInputs, numOutputs, flags;
    intptr_t resvd1, resvd2;
    int32_t initialDelay, realQualities, offQualities;
    float ioRatio;
    void *object, *user;
    int32_t uniqueID, version;
    void (*processReplacing)(AEffect *, float **, float **, int32_t);
    void (*processDoubleReplacing)(AEffect *, double **, double **, int32_t);
    char future[56];
};
typedef struct {
    double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
    int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags;
} VstTimeInfo;
typedef struct { double ppq; int on, ch, note, vel; } sent_t;
enum { P_GROOVE, P_FEEL, P_TAKE0 = 2, P_DENS0 = 6, P_MUTE0 = 10, NPARAMS = 14 };
enum { P_LANE0 = NPARAMS, NLANE = 64, NHOST = NPARAMS + NLANE };   /* since 1.1.2: 16 pairs of steps a drum */
typedef struct { char magic[4]; uint8_t version, reserved[3]; float raw[NPARAMS], timing; } state_t;   /* timing since 1.7 */
typedef struct { char magic[4]; uint8_t version, feel; uint16_t groove; } state_v3_t;
typedef uint8_t grid_t[16][32];
typedef struct { int32_t type, byteSize, deltaFrames, flags; char data[16]; } VstEvent;
typedef struct {
    int32_t type, byteSize, deltaFrames, flags, noteLength, noteOffset;
    unsigned char midiData[4];
    char detune, noteOffVelocity, reserved1, reserved2;
} VstMidiEvent;
typedef struct { int32_t numEvents; intptr_t reserved; VstEvent *events[2]; } VstEvents;
enum { P_FX = NHOST, P_SHOW0 = NHOST + 1, NSHOW = 9 };
enum { P_TIMING = P_SHOW0 + NSHOW, P_BACK10, P_ON10, P_JOLT, NALL };   /* since 1.7 */
/* P_FX since 1.3: the screen's corner, what is punched in. P_SHOW0 since 1.6: the pictures, four
 * limbs, the face, four batteries */

#define GROOVES 100
#define TAKES 21
static const uint8_t PAD_NOTE[16] = {36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51};
/* Hats is whatever keeps time: the hi-hats, and on a ride groove the ride and pedal hat too. */
static const int DRUM_PADS[4][4] = {{4, -1, -1, -1}, {5, -1, -1, -1}, {6, 7, 11, 2}, {0, 8, -1, -1}};
static const char *const FEEL_WORD[] = {"Mechanical", "Rigid", "Loose", "Sloppy", "Drunk"};
static const int FEEL_AMT[] = {0, 22, 50, 80, 125};
static const char *const DENS_WORD[] = {"Sparsest", "Sparser", "Sparse", "As played", "Busy", "Busier", "Busiest"};

#define N 128
#define SR 44100.0
static double TEMPO = 120.0;
#define BLOCK_PPQ (N * TEMPO / 60.0 / SR)

static VstTimeInfo ti;
static int n_display, n_automate, n_drums, last_automate_index = -1;   /* n_drums: takes, densities and mutes only */
static float told[256];   /* the last value of each control the plugin told MPC, which MPC keeps as its own */
static float last_automate_value;
static int (*take_sent)(const sent_t **);
static void (*clear_sent)(void);
static void (*grid_of)(AEffect *, grid_t);
static void (*base_of)(AEffect *, grid_t);
static int (*set_of)(AEffect *);
static float bufL[N], bufR[N], *outs[2] = {bufL, bufR};
static int failures, asked;

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t v, void *p, float o) {
    (void)e; (void)v; (void)p;
    if (op == 7) { asked = (int)v; return (intptr_t)&ti; }
    if (op == 42) n_display++;
    if (op == 0) { n_automate++; told[idx & 255] = o; n_drums += idx >= P_TAKE0 && idx < NPARAMS; last_automate_index = idx; last_automate_value = o; }
    if (op == 1) return 2400;
    return 0;
}

#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); failures++; } } while (0)

static void block(AEffect *fx, double ppq, int playing) {
    ti.ppqPos = ppq;
    ti.tempo = TEMPO;
    ti.flags = (playing ? 2 : 0) | (1 << 9) | (1 << 10);
    fx->processReplacing(fx, NULL, outs, N);
}
static double play(AEffect *fx, double from, double to) {
    double ppq = from;
    while (ppq < to - 1e-12) { block(fx, ppq, 1); ppq += BLOCK_PPQ; }
    return ppq;
}
static void stop(AEffect *fx) { block(fx, 0, 0); }
static void set(AEffect *fx, int i, float v) { fx->setParameter(fx, i, v); block(fx, 0, 0); }
static float pos_of(int k, int count) { return (float)k / (count - 1); }
/* a take at the middle of its zone, which is where a turn of the knob lands */
static float tpos(int k) { return (k + 0.5f) / TAKES; }
static void display(AEffect *fx, int i, char *out) { out[0] = 0; fx->dispatcher(fx, 7, i, 0, out, 0); }
static int groove_of(AEffect *fx) { return (int)lroundf(fx->getParameter(fx, P_GROOVE) * (GROOVES - 1)); }
static int feel_pct(AEffect *fx) {
    char b[64];
    display(fx, P_FEEL, b);
    for (int k = 0; k < 5; k++) if (!strcmp(b, FEEL_WORD[k])) return FEEL_AMT[k];
    return -1;
}
static state_t state_of(AEffect *fx) {
    void *p = NULL;
    intptr_t len = fx->dispatcher(fx, 23, 0, 0, &p, 0);
    state_t s;
    memset(&s, 0, sizeof s);
    if (len == (intptr_t)sizeof s && p) memcpy(&s, p, sizeof s);
    return s;
}
/* How many lane values disagree with what plays: each pair of steps at levels rest, soft (to 40),
 * medium (to 75) and loud, the loudest of the drum's pads, as frame l0*4+l1 of 16, sent as the
 * middle of the frame's share. Written from the spec, not from the plugin. */
static int lanes_off(AEffect *fx) {
    grid_t g;
    grid_of(fx, g);
    int off = 0;
    for (int d = 0; d < 4; d++)
        for (int q = 0; q < 16; q++) {
            int f = 0;
            for (int k = 0; k < 2; k++) {
                int v = 0;
                for (int j = 0; j < 4; j++) if (DRUM_PADS[d][j] >= 0 && g[DRUM_PADS[d][j]][q * 2 + k] > v) v = g[DRUM_PADS[d][j]][q * 2 + k];
                f = f * 4 + (v <= 0 ? 0 : v <= 40 ? 1 : v <= 75 ? 2 : 3);
            }
            off += fx->getParameter(fx, P_LANE0 + d * 16 + q) != (f + 0.5f) / 16;
        }
    return off;
}
/* How many pictures disagree with the knobs' own words, which are what a person reads beside them.
 * A limb is one of seven kinds and up to two stitches, from the take and the groove's number as on the OP-1 Field
 * (its pack/creature.h), and 21 more when the drum is muted, of 42; the face is Feel's stop of
 * 5; a battery is Density's zone of 7. Each is the middle of its frame's share. */
static int pictures_off(AEffect *fx) {
    char buf[64];
    int off = 0, stop = -1;
    for (int d = 0; d < 4; d++) {
        display(fx, P_TAKE0 + d, buf);
        int f = !strcmp(buf, "Original") ? 0 : atoi(strpbrk(buf, "0123456789"));
        static const int mult[4] = {1, 3, 5, 2};
        int kind = (f + groove_of(fx) * mult[d]) % 7, stitches = f >= 14 ? 2 : f >= 7;
        f = stitches * 7 + kind;
        display(fx, P_MUTE0 + d, buf);
        if (!strcmp(buf, "Muted")) f += TAKES;
        off += fx->getParameter(fx, P_SHOW0 + d) != (f + 0.5f) / 42;
        display(fx, P_DENS0 + d, buf);
        int z = -1;
        for (int k = 0; k < 7; k++) if (!strcmp(buf, DENS_WORD[k])) z = k;
        off += fx->getParameter(fx, P_SHOW0 + 5 + d) != (z + 0.5f) / 7;
    }
    display(fx, P_FEEL, buf);
    for (int k = 0; k < 5; k++) if (!strcmp(buf, FEEL_WORD[k])) stop = k;
    return off + (fx->getParameter(fx, P_SHOW0 + 4) != (stop + 0.5f) / 5);
}
static int drum_hits(grid_t g, int d) {
    int n = 0;
    for (int k = 0; k < 4; k++) if (DRUM_PADS[d][k] >= 0) for (int s = 0; s < 32; s++) n += g[DRUM_PADS[d][k]][s] > 0;
    return n;
}
static int same_except(grid_t a, grid_t b, int d) {   /* every pad outside drum d identical */
    for (int p = 0; p < 16; p++) {
        int mine = 0;
        for (int k = 0; k < 4; k++) mine |= DRUM_PADS[d][k] == p;
        if (mine) continue;
        if (memcmp(a[p], b[p], 32)) return 0;
    }
    return 1;
}
static int drum_same(grid_t a, grid_t b, int d) {
    for (int k = 0; k < 4; k++) if (DRUM_PADS[d][k] >= 0 && memcmp(a[DRUM_PADS[d][k]], b[DRUM_PADS[d][k]], 32)) return 0;
    return 1;
}

/* The notes this grid should produce over [from, to) at a Feel amount, from Generate's rules:
 * each pad's spread in the groove's set, and where it sits against that set's kick. */
typedef struct { double t; int note, vel; } exp_t;
static double noise(int i, int s) { double x = sin(i * 374761.0 + s * 668265.0 + 9.13) * 43758.5453; return (x - floor(x)) * 2 - 1; }
static int cmp_exp(const void *a, const void *b) {
    const exp_t *x = a, *y = b;
    if (x->t != y->t) return x->t < y->t ? -1 : 1;
    return x->note - y->note;
}
static int expected(grid_t grid, const genset_t *S, int feel, double from, double to, exp_t *out) {
    double amt = feel / 100.0;
    int n = 0;
    for (int pad = 0; pad < 16; pad++)
        for (int st = 0; st < 32; st++) {
            int v = grid[pad][st];
            if (!v) continue;
            double tick = st * 240.0;
            if (amt > 0) { tick += noise(pad, st) * S->offstd[pad] * amt + (S->offmean[pad] - S->offmean[4]) * amt; if (tick < 0) tick = 0; }
            double q = tick / 960.0;
            long m = lround(v * 127.0 / 100.0);
            for (int j = -1; j <= 3; j++) {
                double t = j * 8.0 + q;
                if (t >= from && t < to && t >= 0) out[n++] = (exp_t){t, PAD_NOTE[pad], (int)(m < 1 ? 1 : m > 127 ? 127 : m)};
            }
        }
    qsort(out, n, sizeof *out, cmp_exp);
    return n;
}
static void compare(AEffect *fx, double from, double to, const char *what) {
    static exp_t want[4096], got[4096];
    grid_t grid;
    grid_of(fx, grid);
    int nw = expected(grid, &GEN_SETS[set_of(fx)], feel_pct(fx), from, to, want), ng = 0, wrong_ch = 0;
    const sent_t *s;
    int n = take_sent(&s);
    for (int i = 0; i < n; i++)
        if (s[i].on) { got[ng++] = (exp_t){s[i].ppq, s[i].note, s[i].vel}; wrong_ch += s[i].ch != 1; }
    qsort(got, ng, sizeof *got, cmp_exp);
    CHECK(nw == ng, "%s: expected %d notes, sent %d", what, nw, ng);
    CHECK(!wrong_ch, "%s: %d notes off channel 1", what, wrong_ch);
    for (int i = 0; i < nw && i < ng; i++)
        if (fabs(want[i].t - got[i].t) > 1e-9 || want[i].note != got[i].note || want[i].vel != got[i].vel) {
            CHECK(0, "%s: note %d expected (%.6f, %d, %d), sent (%.6f, %d, %d)", what, i,
                  want[i].t, want[i].note, want[i].vel, got[i].t, got[i].note, got[i].vel);
            break;
        }
}
static void balance(const char *what) {
    const sent_t *s;
    int n = take_sent(&s), on = 0, off = 0;
    for (int i = 0; i < n; i++) {
        if (s[i].on) on++;
        else off++;
    }
    CHECK(on == off, "%s: %d note-ons but %d note-offs", what, on, off);
}
static void play_and_check(AEffect *fx, const char *what) {
    clear_sent();
    double at = play(fx, 0, 16);
    compare(fx, 0, at, what);
    stop(fx);
    balance(what);
}

/* ---- punch-ins, since 1.3 ---------------------------------------------------------------------
 * Re-derived from the mockup's rules at Feel Mechanical,
 * where every hit sits on its 16th, so a hit's 32nd is plain. Written from the rules, not from the
 * plugin: the lists come from the plugin's own knobs (Fill is the drums at Busiest, Strip at
 * Sparsest), everything else from the grid. */
enum { FX_ROLL_SNARE, FX_ROLL_SPEED, FX_ROLL_KICK, FX_FLAM, FX_FILL_ALL, FX_FILL_NOHATS, FX_FILL_HATS,
       FX_STRIP, FX_HALF, FX_REP4, FX_REP8, FX_DROP, FX_CUT, NFX };
static const int FX_PAD[NFX] = {12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 1, 2};   /* A13 = 12 */
static const char *const FX_NAME[NFX] = {"Roll, snare 16ths", "Roll, speeding up", "Roll, kick 16ths", "Flam",
    "Fill, every drum", "Fill, all but hats", "Fill, hats alone", "Strip", "Half-time", "Repeat 1/4", "Repeat 1/8", "Drop", "Cut"};
#define HOLD 0
#define BASE 48   /* two octaves above where Frank expects a new project: heard after a middle pad, below */
static int pad_note(int pad, int base) { static const int maj[7] = {0, 2, 4, 5, 7, 9, 11}; return base + 12 * (pad / 7) + maj[pad % 7]; }
static void midi(AEffect *fx, int st, int note, int vel) {
    VstMidiEvent m = {1, (int32_t)sizeof m, 0, 0, 0, 0, {(unsigned char)st, (unsigned char)note, (unsigned char)vel, 0}, 0, 0, 0, 0};
    VstEvents ev = {1, 0, {(VstEvent *)&m, NULL}};
    fx->dispatcher(fx, 25, 0, 0, &ev, 0);
}
static void pad_down(AEffect *fx, int pad) { midi(fx, 0x90, pad_note(pad, BASE), 100); }
static void pad_up(AEffect *fx, int pad) { midi(fx, 0x80, pad_note(pad, BASE), 64); }

typedef struct { int n; struct { double pos; int pad, vel; } h[1024]; } blist_t;
enum { L_PLAIN, L_FILL_ALL, L_FILL_NOHATS, L_FILL_HATS, L_STRIP, L_HALF, NL };
static int vmidi(int v) { long m = lround(v * 127.0 / 100.0); return (int)(m < 1 ? 1 : m > 127 ? 127 : m); }
static void list_of(grid_t g, blist_t *L) {
    L->n = 0;
    for (int pad = 0; pad < 16; pad++)
        for (int st = 0; st < 32; st++)
            if (g[pad][st]) { L->h[L->n].pos = st * 0.25; L->h[L->n].pad = pad; L->h[L->n].vel = vmidi(g[pad][st]); L->n++; }
}
static double wrapm(double x, double m) { double r = fmod(x, m); return r < 0 ? r + m : r; }
/* Every list an effect plays from, taken through the knobs and put back. */
static void lists_of(AEffect *fx, blist_t L[NL]) {
    grid_t g;
    grid_of(fx, g);
    list_of(g, &L[L_PLAIN]);
    static const int zone[4][4] = {{6, 6, 6, 6}, {6, 6, 3, 6}, {3, 3, 6, 3}, {0, 0, 0, 0}};
    for (int k = 0; k < 4; k++) {
        for (int d = 0; d < 4; d++) set(fx, P_DENS0 + d, (zone[k][d] + 0.5f) / 7);
        grid_of(fx, g);
        list_of(g, &L[L_FILL_ALL + k]);
    }
    for (int d = 0; d < 4; d++) set(fx, P_DENS0 + d, 3.5f / 7);
    /* Half-time: the hats keep time; kick, snare and ghosts play each bar's first half across it */
    L[L_HALF].n = 0;
    for (int i = 0; i < L[L_PLAIN].n; i++) {
        double p = L[L_PLAIN].h[i].pos;
        int pad = L[L_PLAIN].h[i].pad, hat = pad == 6 || pad == 7 || pad == 11 || pad == 2;
        if (!hat) {
            double b = floor((p + 0.0625) / 4) * 4, x = p - b;
            if (x >= 2 - 0.0625) continue;
            p = wrapm(b + 2 * x, 8);
        }
        L[L_HALF].h[L[L_HALF].n] = L[L_PLAIN].h[i];
        L[L_HALF].h[L[L_HALF].n++].pos = p;
    }
}
typedef struct { int k; double s, e; } win_t;   /* an effect on from s to e, in press order */
static int roll_v(int k, double T, double e) {
    if (e < -1e-9) return 0;
    if (k == FX_ROLL_SPEED) {
        double grid = e < 2 - 1e-9 ? 0.5 : e < 3 - 1e-9 ? 0.25 : 0.125;
        if (fabs(T / grid - floor(T / grid + 0.5)) > 1e-6) return 0;
        long t = lround(e * 960);
        return 50 + (int)((77 * (t < 3840 ? t : 3840) + 1920) / 3840);
    }
    if (fabs(T / 0.25 - floor(T / 0.25 + 0.5)) > 1e-6) return 0;
    long c = lround(e / 0.25);
    return 50 + (int)((77 * (c < 16 ? c : 16) + 8) / 16);
}
static int oracle(const blist_t L[NL], const win_t *w, int nw, double from, double to, const int silent[16], exp_t *out) {
    int n = 0;
    for (double T = floor(from / 0.125) * 0.125 - 0.25; T < to + 0.25; T += 0.125) {
        int act[NFX] = {0}, base = -1;
        double st[NFX] = {0};
        for (int i = 0; i < nw; i++)
            if (T >= w[i].s - 1e-9 && T < w[i].e - 1e-9) {
                act[w[i].k] = 1;
                st[w[i].k] = w[i].s;
                if (w[i].k >= FX_FILL_ALL && w[i].k <= FX_REP8) base = w[i].k;   /* the last pressed wins */
            }
        if (act[FX_CUT]) continue;
        const blist_t *B = &L[L_PLAIN];
        double q = wrapm(T, 8);
        if (base == FX_REP4 || base == FX_REP8) q = wrapm(wrapm(st[base], 8) + wrapm(T - st[base], base == FX_REP4 ? 1 : 0.5), 8);
        else if (base == FX_HALF) B = &L[L_HALF];
        else if (base >= 0) B = &L[L_FILL_ALL + base - FX_FILL_ALL];
        exp_t h[64];
        int m = 0;
        for (int i = 0; i < B->n; i++)
            if (fabs(B->h[i].pos - q) < 1e-9) h[m++] = (exp_t){T, B->h[i].pad, B->h[i].vel};   /* .note holds the pad until the end */
        for (int k = FX_ROLL_SNARE; k <= FX_ROLL_KICK; k++) {
            if (!act[k]) continue;
            int pad = k == FX_ROLL_KICK ? 4 : 5, v = roll_v(k, T, T - st[k]), has = 0;
            if (silent[pad] || !v) continue;
            for (int i = 0; i < m;)
                if (h[i].note == pad && h[i].vel <= v) h[i] = h[--m];
                else has |= h[i++].note == pad;
            if (!has) h[m++] = (exp_t){T, pad, v};
        }
        if (act[FX_FLAM])
            for (int i = 0, mm = m; i < mm; i++)
                if (h[i].note == 5) { long v = lround(h[i].vel * 0.45); h[m++] = (exp_t){T - 0.025 * TEMPO / 60, 5, (int)(v < 1 ? 1 : v)}; }
        for (int i = 0; i < m; i++) {
            if (act[FX_DROP] && (h[i].note == 4 || h[i].note == 0)) continue;
            if (h[i].t >= from && h[i].t < to && h[i].t >= 0) out[n++] = (exp_t){h[i].t, PAD_NOTE[h[i].note], h[i].vel};
        }
    }
    qsort(out, n, sizeof *out, cmp_exp);
    return n;
}
/* The notes sent since the last clear, against what should sound. */
static void compare_to(const exp_t *want, int nw, const char *what) {
    static exp_t got[8192];
    const sent_t *s;
    int n = take_sent(&s), ng = 0;
    for (int i = 0; i < n; i++)
        if (s[i].on) got[ng++] = (exp_t){s[i].ppq, s[i].note, s[i].vel};
    qsort(got, ng, sizeof *got, cmp_exp);
    CHECK(nw == ng, "%s: expected %d notes, sent %d", what, nw, ng);
    for (int i = 0; i < nw && i < ng; i++)
        if (fabs(want[i].t - got[i].t) > 1e-9 || want[i].note != got[i].note || want[i].vel != got[i].vel) {
            CHECK(0, "%s: note %d expected (%.6f, %d, %d), sent (%.6f, %d, %d)", what, i,
                  want[i].t, want[i].note, want[i].vel, got[i].t, got[i].note, got[i].vel);
            break;
        }
}
/* Play from 0 to 16, pressing each pad of `act` a hundredth of a beat before its 16th, so it starts
 * there, and letting go likewise. Returns where playing stopped. */
typedef struct { double at; int pad, down; } act_t;
static double play_acts(AEffect *fx, const act_t *a, int na, double to) {
    double ppq = 0;
    for (int i = 0; i < na; i++) {
        ppq = play(fx, ppq, a[i].at);
        if (a[i].down) pad_down(fx, a[i].pad);
        else pad_up(fx, a[i].pad);
    }
    return play(fx, ppq, to);
}

static float tm_pos(int ms) { return (ms + 40.5f) / 81; }

/* ---- since 1.7: the MPC's count-in ------------------------------------------------------------
 * As a Live III on MPC OS 3.11.0 reports it: playing from the press, the bar playing will begin in named and still, the
 * position running from anywhere in the sequence and wrapping with it for a bar less a block or two, then a jump to the
 * bar. Positions are whole 960ths of a beat. */
typedef struct { double len, beats; int num, den; } seq_t;   /* the sequence, and its bar, in beats */
static double tick(double x) { return floor(x * 960 + 1e-6) / 960; }
static void mblock(AEffect *fx, const seq_t *q, double ppq, double bar, int playing) {
    ti.ppqPos = playing ? tick(ppq) : 0;
    ti.tempo = TEMPO;
    ti.barStartPos = bar;
    ti.cycleStartPos = 0;
    ti.cycleEndPos = q->len;
    ti.timeSigNumerator = q->num;
    ti.timeSigDenominator = q->den;
    ti.flags = (playing ? 2 : 0) | 0x7fc4;
    fx->processReplacing(fx, NULL, outs, N);
}
static double bar_of(const seq_t *q, double ppq) { return floor((ppq + 0.0011) / q->beats) * q->beats; }
/* `n` blocks of the sequence playing from `from`; returns where it got to */
static double mplay(AEffect *fx, const seq_t *q, double from, int n) {
    double p = from;
    for (int b = 0; b < n; b++) {
        double bar = bar_of(q, p);
        mblock(fx, q, p, bar >= q->len ? 0 : bar, 1);
        p += BLOCK_PPQ;
        if (p >= q->len) p -= q->len;
    }
    return p;
}
static double mcount(AEffect *fx, const seq_t *q, double from, double bar, int n) {   /* n blocks of a count */
    double p = from;
    for (int b = 0; b < n; b++) { mblock(fx, q, p, bar, 1); p += BLOCK_PPQ; if (p >= q->len) p -= q->len; }
    return p;
}
static int count_blocks(const seq_t *q) { return (int)ceil(q->beats / BLOCK_PPQ) - 1; }
static void mstop(AEffect *fx, const seq_t *q, double at) { mblock(fx, q, 0, bar_of(q, at), 0); }
static int sounded(void) { const sent_t *s; int n = take_sent(&s), on = 0; for (int i = 0; i < n; i++) on += s[i].on; return on; }
/* What was sent since clear_sent, kept, so two ways to the same take can be compared note for note. */
static int keep(sent_t *to) { const sent_t *s; int n = take_sent(&s), m = 0; for (int i = 0; i < n && m < 4096; i++) if (s[i].on) to[m++] = s[i]; return m; }
static void same_take(const sent_t *a, int na, const sent_t *b, int nb, const char *what) {
    CHECK(na > 0 && na == nb, "%s: %d notes, where Play alone sends %d", what, nb, na);
    for (int i = 0; i < na && i < nb; i++)
        if (fabs(remainder(a[i].ppq - b[i].ppq, 16)) > 1e-9 || a[i].note != b[i].note || a[i].vel != b[i].vel) {
            CHECK(0, "%s: note %d is (%.4f, %d), where Play alone sends (%.4f, %d)", what, i, b[i].ppq, b[i].note, a[i].ppq, a[i].note);
            break;
        }
}
static void check_count_in(AEffect *(*entry)(audioMasterCallback)) {
    static sent_t want[4096], got[4096];
    static const seq_t FOUR = {16, 4, 4, 4};
    AEffect *p = entry(host);
    double was = TEMPO;
    char what[160];
    set(p, P_GROOVE, 0.5f);
    set(p, P_GROOVE, pos_of(54, GROOVES));
    set(p, P_FEEL, 0.5f);

    /* the eight counts read off the Live III */
    static const struct { double at, bar, bpm; } SEEN[] = {{0.0123, 0, 90}, {12.9729, 0, 90}, {0.8229, 8, 90}, {14.3219, 8, 90},
                                                           {1.4064, 0, 120}, {2.0239, 0, 120}, {8.9771, 0, 120}, {15.5813, 12, 120}};
    for (int k = 0; k < 8; k++) {
        TEMPO = SEEN[k].bpm;
        snprintf(what, sizeof what, "the count from %.4f for bar %g", SEEN[k].at, SEEN[k].bar);
        clear_sent();
        double at = mplay(p, &FOUR, SEEN[k].bar, 3000);
        int nw = keep(want);
        mstop(p, &FOUR, at);
        clear_sent();
        mcount(p, &FOUR, SEEN[k].at, SEEN[k].bar, count_blocks(&FOUR));
        CHECK(!sounded(), "%s: %d notes during it", what, sounded());
        at = mplay(p, &FOUR, SEEN[k].bar, 3000);
        same_take(want, nw, got, keep(got), what);
        mstop(p, &FOUR, at);
        balance(what);
    }

    CHECK((asked & 0x3e00) == 0x3e00, "asked the MPC only for %#x", asked);   /* position, tempo, bar, loop, meter */

    /* any place, tempo, bar, meter, length of sequence and Timing; a take after a count is the take Play alone makes */
    static const seq_t SEQS[] = {{4, 4, 4, 4}, {8, 4, 4, 4}, {12, 4, 4, 4}, {32, 4, 4, 4}, {3, 3, 3, 4}, {6, 3, 3, 4}, {12, 3, 6, 8}, {14, 3.5, 7, 8}};
    uint32_t dice = 5;
    for (int k = 0; k < 400; k++) {
        const seq_t *q = &SEQS[k % 8];
        dice = dice * 1664525u + 1013904223u;
        double at = tick((dice >> 8) % 100003 / 100003.0 * q->len);
        dice = dice * 1664525u + 1013904223u;
        double bar = (dice >> 8) % (int)(q->len / q->beats) * q->beats;
        if (fabs(at - bar) < 0.002) continue;
        TEMPO = 60 + (dice >> 8) % 241;
        set(p, P_TIMING, tm_pos((int)(k % 3 - 1) * 40));
        snprintf(what, sizeof what, "count %d: from %.4f for bar %g of %g beats at %g BPM", k, at, bar, q->len, TEMPO);
        clear_sent();
        double e = mplay(p, q, bar, 1500);
        int nw = keep(want);
        mstop(p, q, e);
        if (fabs(at - e) < 0.002) continue;   /* a count from the very spot the last take stopped on passes for Play again */
        clear_sent();
        mcount(p, q, at, bar, count_blocks(q) - k % 2);
        CHECK(!sounded(), "%s: %d notes during it", what, sounded());
        if (k % 3) mblock(p, q, bar, bar, 1);   /* the MPC mostly gives the place the count ends on twice */
        e = mplay(p, q, bar, 1500);
        same_take(want, nw, got, keep(got), what);
        mstop(p, q, e);
        balance(what);
    }
    TEMPO = 120;
    set(p, P_TIMING, 0.5f);

    /* Play again from where it stopped, in the middle of a bar: no wait, and the hits that Play alone would send */
    for (int k = 0; k < 20; k++) {
        clear_sent();
        double e = mplay(p, &FOUR, 0, 300 + 97 * k);
        mstop(p, &FOUR, e);
        clear_sent();
        mplay(p, &FOUR, e, 1400);
        int ng = keep(got);
        stop(p);
        clear_sent();
        double x = e;   /* the same, from an MPC that names no bar */
        for (int b = 0; b < 1400; b++) { block(p, tick(x), 1); x += BLOCK_PPQ; if (x >= 16) x -= 16; }
        int nw = keep(want);
        stop(p);
        same_take(want, nw, got, ng, "Play again from mid-bar");
    }

    /* Play from the middle of a bar it did not stop in looks like a count until the bar line: in on that bar, beat 1 included */
    for (int k = 0; k < 40; k++) {
        set(p, P_TIMING, tm_pos(k % 3 * 40 - 40));
        double from = 0.25 + k * 0.3937, line = (floor(from / 4) + 1) * 4;
        if (line >= 16) line = 0;
        clear_sent();
        double e = mplay(p, &FOUR, line, 1400);
        int nw = keep(want);
        mstop(p, &FOUR, e);
        clear_sent();
        double gap = (line ? line : 16) - from;
        int blocks = (int)ceil(gap / BLOCK_PPQ);
        e = mplay(p, &FOUR, from, blocks - 1);
        CHECK(!sounded(), "Play from %.3f: %d notes before the bar", from, sounded());
        e = mplay(p, &FOUR, e, 1401);
        int ng = keep(got), end = 0;
        while (end < nw && end < ng) end++;
        snprintf(what, sizeof what, "Play from %.3f, in on the bar at %g", from, line);
        CHECK(abs(nw - ng) <= 2, "%s: %d notes for %d", what, ng, nw);
        same_take(want, end, got, end, what);
        mstop(p, &FOUR, e);
        balance(what);
    }
    set(p, P_TIMING, 0.5f);

    /* a loop counted in whole 960ths, for long enough to meet every phase of a block: no hit lost or doubled at it */
    for (int k = 0; k < 6; k++) {
        static const double BPM[] = {90, 90, 120, 87, 133, 174};
        TEMPO = BPM[k];
        set(p, P_FEEL, 0.1f);
        set(p, P_TIMING, tm_pos(k % 3 * 40 - 40));
        grid_t grid;
        grid_of(p, grid);
        int due = 0, got8 = 0, loops = 300;
        for (int pad = 0; pad < 16; pad++) for (int st = 0; st < 32; st++) due += grid[pad][st] > 0;
        double pos = 0;
        const seq_t two = {8, 4, 4, 4};
        clear_sent();
        for (int l = 0; l < loops;) {
            double before = pos;
            pos = mplay(p, &two, pos, 1);
            if (pos < before) { l++; got8 += sounded(); clear_sent(); }
        }
        /* beat 1 of the pass after the last has sounded in its closing block, or is still to come */
        int one = 0;
        for (int pad = 0; pad < 16; pad++) one += grid[pad][0] > 0;
        CHECK(got8 >= loops * due && got8 <= loops * due + one + 2, "looping at %g BPM, Timing %d: %d hits in %d loops of %d", TEMPO, k % 3 * 40 - 40, got8, loops, due);
        mstop(p, &two, pos);
    }
    TEMPO = 120;
    set(p, P_FEEL, 0.5f);
    set(p, P_TIMING, 0.5f);

    /* a hair off the bar at Play or at the end of a count: no wait, and beat 1 isn't lost */
    set(p, P_FEEL, 0.1f);
    for (int off = -2; off <= 3; off++)
        for (int k = 0; k < 2; k++) {
            if (!k && abs(off) > 1) continue;
            clear_sent();
            double e = mplay(p, &FOUR, 4, 1000);
            int nw = keep(want);
            mstop(p, &FOUR, e);
            clear_sent();
            if (k) mcount(p, &FOUR, 9.7, 4, count_blocks(&FOUR));
            double x = 4 + off / 960.0 + 1e-7;
            for (int b = 0; b < 1000; b++) { mblock(p, &FOUR, x, 4 * (b > 0 && x >= 8 - 1e-3 ? 2 : 1), 1); x += BLOCK_PPQ; }
            snprintf(what, sizeof what, "%d ticks off the bar at %s", off, k ? "the end of a count" : "Play");
            same_take(want, nw, got, keep(got), what);
            mstop(p, &FOUR, 4);
        }

    set(p, P_FEEL, 0.5f);

    /* a count shorter than any seen still ends where it jumps */
    for (int off = 2; off <= 42; off += 8) {
        clear_sent();
        double e = mplay(p, &FOUR, 4, 1000);
        int nw = keep(want);
        mstop(p, &FOUR, e);
        clear_sent();
        mcount(p, &FOUR, 9.7, 4, count_blocks(&FOUR) - off);
        e = mplay(p, &FOUR, 4, 1000);
        snprintf(what, sizeof what, "a count %d blocks short", off);
        same_take(want, nw, got, keep(got), what);
        mstop(p, &FOUR, e);
    }
    /* a count that comes round to its own bar just before it ends isn't over there */
    for (int off = 2; off < 30; off++) {
        clear_sent();
        double e = mplay(p, &FOUR, 0, 1000);
        int nw = keep(want);
        mstop(p, &FOUR, e);
        clear_sent();
        mcount(p, &FOUR, 12 + off / 960.0, 0, count_blocks(&FOUR));
        int early = sounded();
        e = mplay(p, &FOUR, 0, 1000);
        snprintf(what, sizeof what, "a count from %d ticks past the last bar", off);
        /* landing exactly on the bar, it can't be told from the end, and is a block or two early */
        if (!early) same_take(want, nw, got, keep(got), what);
        else CHECK(fabs(remainder(tick(12 + off / 960.0 + ceil((4 - off / 960.0) / BLOCK_PPQ) * BLOCK_PPQ), 16)) < 1e-6, "%s: %d notes during it", what, early);
        mstop(p, &FOUR, e);
    }
    /* an MPC that names no loop: a count that comes round to its own bar isn't over there */
    static const seq_t BLANK = {0, 4, 4, 4};
    clear_sent();
    { double x = 7.66; for (int b = 0; b < count_blocks(&FOUR); b++) { mblock(p, &BLANK, x, 0, 1); x += BLOCK_PPQ; if (x >= 8) x -= 8; } }
    CHECK(!sounded(), "a count with no loop named played %d notes", sounded());
    mstop(p, &FOUR, 0);

    /* stopped in the block that comes round, then Play again: no wait */
    {
        double x = 15.0;
        while (x < 16) { mblock(p, &FOUR, x, 12, 1); x += BLOCK_PPQ; }
        mstop(p, &FOUR, 0);
        clear_sent();
        mplay(p, &FOUR, x - 16, 600);
        CHECK(sounded() > 8, "Play again after a stop at the loop: %d notes", sounded());
        mstop(p, &FOUR, 0);
    }

    /* stopped during the count: silent, and the next Play is at once */
    clear_sent();
    double e = mplay(p, &FOUR, 4, 2000);
    int nw = keep(want);
    mstop(p, &FOUR, e);
    clear_sent();
    mcount(p, &FOUR, 6.5, 4, 300);
    mstop(p, &FOUR, 4);
    CHECK(!sounded(), "a count stopped halfway played %d notes", sounded());
    e = mplay(p, &FOUR, 4, 2000);
    same_take(want, nw, got, keep(got), "Play after a count stopped halfway");
    mstop(p, &FOUR, e);

    clear_sent();
    mcount(p, &FOUR, 6.5, 4, 500);
    mstop(p, &FOUR, 4);
    mcount(p, &FOUR, 9.1, 4, count_blocks(&FOUR));
    CHECK(!sounded(), "a count after one stopped halfway: %d notes during it", sounded());
    mstop(p, &FOUR, 4);
    AEffect *n = entry(host);   /* a Frank who has never played has no place to play again from */
    clear_sent();
    mcount(n, &FOUR, 0, 4, count_blocks(&FOUR));
    CHECK(!sounded(), "a new Frank's first count: %d notes during it", sounded());
    mstop(n, &FOUR, 0);
    n->dispatcher(n, 1, 0, 0, NULL, 0);

    /* a punch-in held through the count is on from the take's first beat; one let go during it never plays */
    for (int pad = 4; pad < 16; pad++) {
        if (pad == 7) continue;
        clear_sent();
        pad_down(p, pad);
        e = mplay(p, &FOUR, 0, 1);   /* pressed in the first block, at its start */
        e = mplay(p, &FOUR, e, 1300);
        pad_up(p, pad);
        e = mplay(p, &FOUR, e, 700);
        nw = keep(want);
        mstop(p, &FOUR, e);
        clear_sent();
        mcount(p, &FOUR, 9.3, 0, 100);
        pad_down(p, pad);
        mcount(p, &FOUR, 9.3 + 100 * BLOCK_PPQ, 0, count_blocks(&FOUR) - 100);
        e = mplay(p, &FOUR, 0, 1301);
        pad_up(p, pad);
        e = mplay(p, &FOUR, e, 700);
        snprintf(what, sizeof what, "pad %d held through a count", pad + 1);
        same_take(want, nw, got, keep(got), what);
        mstop(p, &FOUR, e);
    }
    clear_sent();
    e = mplay(p, &FOUR, 0, 2000);
    nw = keep(want);
    mstop(p, &FOUR, e);
    clear_sent();
    mcount(p, &FOUR, 9.3, 0, 100);
    pad_down(p, 12);
    mcount(p, &FOUR, 9.3 + 100 * BLOCK_PPQ, 0, 100);
    pad_up(p, 12);
    mcount(p, &FOUR, 9.3 + 200 * BLOCK_PPQ, 0, count_blocks(&FOUR) - 200);
    e = mplay(p, &FOUR, 0, 2000);
    same_take(want, nw, got, keep(got), "a pad let go during the count");
    mstop(p, &FOUR, e);

    /* whatever the MPC names, silence ends within a bar */
    clear_sent();
    mcount(p, &FOUR, 2.5, 12, (int)(4 / BLOCK_PPQ) + 8);
    clear_sent();
    mcount(p, &FOUR, 2.5 + 4, 12, 700);
    CHECK(sounded() > 0, "a bar that never moves kept Frank silent");
    mstop(p, &FOUR, 0);
    static const seq_t THREE = {12, 3, 3, 4};
    clear_sent();
    mcount(p, &THREE, 2.5, 9, (int)(3 / BLOCK_PPQ) + 8);
    clear_sent();
    mcount(p, &THREE, 2.5 + 3, 9, (int)(0.9 / BLOCK_PPQ));
    CHECK(sounded() > 0, "in 3/4 Frank waited longer than a bar");
    mstop(p, &THREE, 0);
    TEMPO = was;
    p->dispatcher(p, 1, 0, 0, NULL, 0);
}

/* ---- since 1.7: Timing, 10 grooves back and on, Jolt ------------------------------------------ */
static float groove_pos(int g) { return pos_of(g, GROOVES); }
static void go(AEffect *p, int g) { set(p, P_GROOVE, 0.5f); if (g == 0 || g == 99) set(p, P_GROOVE, g ? 0.99f : 0.01f); set(p, P_GROOVE, groove_pos(g)); }
static int notes_on(int count[16], double from, double to) {   /* how many hits each pad sent in [from, to) */
    const sent_t *s;
    int n = take_sent(&s), all = 0;
    memset(count, 0, 16 * sizeof *count);
    for (int i = 0; i < n; i++) if (s[i].on && s[i].ppq >= from && s[i].ppq < to) { count[s[i].note - 36]++; all++; }
    return all;
}
/* The whole groove with Timing, from the plain one: every drum but the kick moves by the same ms and stays in the bar its
 * 16th belongs to, a hit Feel already put past that bar's end staying where it is. */
static int timed(AEffect *p, int ms, double to, exp_t *out) {
    grid_t g;
    grid_of(p, g);
    int n = expected(g, &GEN_SETS[set_of(p)], feel_pct(p), 0, 8, out), m = 0;
    static exp_t one[1024];
    memcpy(one, out, n * sizeof *one);
    for (double loop = 0; loop < to; loop += 8)
        for (int k = 0; k < n; k++) {
            double t = one[k].t, bar = floor(floor(t * 4 + 0.5) / 16) * 4, was = t;
            if (one[k].note != 40) {
                t += ms * TEMPO / 60000;
                if (ms < 0 && t < bar) t = fmin(bar, was);
                if (ms > 0 && t > bar + 4 - 1.0 / 96) t = fmax(bar + 4 - 1.0 / 96, was);
            }
            if (loop + t < to) out[m++] = (exp_t){loop + t, one[k].note, one[k].vel};
        }
    qsort(out, m, sizeof *out, cmp_exp);
    return m;
}
static void since_17(AEffect *(*entry)(audioMasterCallback)) {
    static exp_t want[8192];
    char buf[64], what[120];
    AEffect *p = entry(host);
    block(p, 0, 0);
    static const char *const more[4] = {"Timing", "Back 10", "On 10", "Jolt"};
    CHECK(P_TIMING == 88 && p->numParams == 92, "the new controls moved: %d, of %d", P_TIMING, p->numParams);
    for (int k = 0; k < 4; k++) {
        p->dispatcher(p, 8, P_TIMING + k, 0, buf, 0);
        CHECK(!strcmp(buf, more[k]), "param %d is %s", P_TIMING + k, buf);
        CHECK(p->dispatcher(p, 26, P_TIMING + k, 0, NULL, 0) == 1, "%s can't be automated", more[k]);
        CHECK(p->getParameter(p, P_TIMING + k) == (k ? 0.0f : 0.5f), "%s starts at %g", more[k], p->getParameter(p, P_TIMING + k));
    }
    display(p, P_TIMING, buf);
    CHECK(!strcmp(buf, "0 ms"), "Timing starts on %s", buf);

    /* the knob: 81 even steps, never snapped, one ms a click at most, a touch ignored and answered */
    set(p, P_TIMING, 1);   /* a first value, as a project saved there sends */
    display(p, P_TIMING, buf);
    CHECK(!strcmp(buf, "40 ms late"), "a saved Timing of 1 reads %s", buf);
    for (int ms = -40; ms <= 40; ms++) {
        set(p, P_TIMING, tm_pos(ms));
        display(p, P_TIMING, buf);
        if (ms) snprintf(what, sizeof what, "%d ms %s", abs(ms), ms < 0 ? "early" : "late");
        else strcpy(what, "0 ms");
        CHECK(!strcmp(buf, what), "Timing at %d reads %s", ms, buf);
        CHECK(p->getParameter(p, P_TIMING) == tm_pos(ms), "Timing was snapped at %d", ms);
    }
    for (int k = 0; k < 2; k++) {
        float click = k ? 1 / 128.0f : 0.01f, v = 0.5f;
        int last = 0;
        set(p, P_TIMING, v);
        while (v < 1) {
            v = fminf(1, v + click);
            set(p, P_TIMING, v);
            CHECK(p->getParameter(p, P_TIMING) == v, "Timing was snapped from %g to %g", v, p->getParameter(p, P_TIMING));
            display(p, P_TIMING, buf);
            CHECK(atoi(buf) - last <= 1 && atoi(buf) >= last, "a click took Timing from %d to %s", last, buf);
            last = atoi(buf);
        }
        CHECK(last == 40, "Timing's end is %d", last);
    }
    set(p, P_TIMING, tm_pos(-12));
    for (int end = 0; end < 2; end++) {
        n_automate = 0;
        set(p, P_TIMING, end);
        CHECK(p->getParameter(p, P_TIMING) == tm_pos(-12) && n_automate == 1 && last_automate_index == P_TIMING && last_automate_value == tm_pos(-12),
              "a touch on Timing wasn't ignored and answered");
    }

    /* what it does: whole grooves, every Feel, four tempos */
    for (int g = 0; g < GROOVES; g += 9)
        for (int k = 0; k < 7; k++) {
            static const int MS[7] = {-40, -17, -1, 0, 1, 23, 40};
            static const double BPM[4] = {60, 93, 174, 300};
            go(p, g);
            set(p, P_FEEL, (g % 5 + 0.5f) / 5);
            set(p, P_TIMING, tm_pos(MS[k]));
            TEMPO = BPM[(g + k) % 4];
            clear_sent();
            double at = play(p, 0, 16);
            stop(p);
            snprintf(what, sizeof what, "groove %d, Timing %d at %.0f BPM", g + 1, MS[k], TEMPO);
            compare_to(want, timed(p, MS[k], at, want), what);
            balance(what);
        }
    TEMPO = 120;

    /* turned while it plays, over and over: nothing lost or doubled. Played from 0 to 16 whole. */
    for (int g = 0; g < GROOVES; g += 7) {
        int got[16], due[16];
        go(p, g);
        set(p, P_FEEL, (g % 5 + 0.5f) / 5);
        set(p, P_TIMING, 0.5f);
        grid_t grid;
        grid_of(p, grid);
        clear_sent();
        double ppq = 0;
        for (int b = 0; ppq < 16 - 1e-9; b++) {
            if (b % (3 + g % 5) == 0) { int k = b / (3 + g % 5) % 160; p->setParameter(p, P_TIMING, tm_pos(k < 80 ? k - 40 : 120 - k)); }
            block(p, ppq, 1);
            ppq += BLOCK_PPQ;
        }
        stop(p);
        notes_on(got, 0, 16);
        for (int pad = 0; pad < 16; pad++) { due[pad] = 0; for (int s = 0; s < 32; s++) due[pad] += 2 * (grid[pad][s] > 0); }
        CHECK(!memcmp(got, due, sizeof got), "groove %d: turning Timing lost or doubled a hit", g + 1);
        balance("Timing turned");
    }

    /* other controls changed while Timing is on: each drum left alone keeps every hit once */
    for (int g = 0; g < GROOVES; g += 11)
        for (int ms = -40; ms <= 40; ms += 80) {
            int got[16];
            go(p, g);
            set(p, P_FEEL, 0.1f);
            set(p, P_TIMING, tm_pos(ms));
            grid_t grid;
            grid_of(p, grid);
            clear_sent();
            double ppq = 0;
            for (int b = 0; ppq < 16 - 1e-9; b++) {
                if (b % 5 == 0) p->setParameter(p, P_TAKE0, tpos(b / 5 % TAKES));
                block(p, ppq, 1);
                ppq += BLOCK_PPQ;
            }
            stop(p);
            notes_on(got, 0, 16);
            for (int pad = 5; pad < 8; pad++) {
                int due = 0;
                for (int s = 0; s < 32; s++) due += 2 * (grid[pad][s] > 0);
                CHECK(got[pad] == due, "groove %d, Timing %d: pad %d sent %d hits of %d while the kick's Take turned", g + 1, ms, pad, got[pad], due);
            }
        }

    /* a sequence of one bar, and of three: each bar's own hits, every pass, none doubled at the line */
    for (int g = 0; g < GROOVES; g += 3)
        for (int k = 0; k < 6; k++) {
            int bars = 1 + k / 2 * 2, ms = k % 2 ? 40 : -40, got[16], due[16] = {0};
            go(p, g);
            set(p, P_FEEL, 0.1f);
            set(p, P_TIMING, tm_pos(ms));
            grid_t grid;
            grid_of(p, grid);
            clear_sent();
            double was = TEMPO;
            TEMPO = 60 * SR / (128 * 200);   /* 200 whole blocks a beat */
            for (int pass = 0; pass < 3; pass++) for (int b = 0; b < bars * 800; b++) block(p, b / 200.0, 1);
            stop(p);
            TEMPO = was;
            notes_on(got, -1, 99);
            for (int pad = 0; pad < 16; pad++) for (int s = 0; s < bars * 16; s++) due[pad] += 3 * (grid[pad][s % 32] > 0);
            CHECK(!memcmp(got, due, sizeof got), "groove %d, Timing %d, looping %d bars: a hit lost or doubled", g + 1, ms, bars);
        }

    /* the same round a loop that ends inside a block, as 2 bars at 120 BPM do: the block that reaches the loop runs past
     * it, so what early Timing puts just before the loop has sounded, and must not sound again after it */
    for (int g = 0; g < GROOVES; g += 7)
        for (int k = 0; k < 8; k++) {
            static const int MS[] = {-40, -20, -10, -5, 5, 10, 20, 40};
            go(p, g);
            set(p, P_FEEL, k & 1 ? 0.5f : 0.1f);
            set(p, P_TIMING, tm_pos(MS[k]));
            clear_sent();
            double was = TEMPO, last[16], at = 0;
            TEMPO = g % 2 ? 120 : 93;
            double step = 128 / SR * TEMPO / 60, pos = 0;
            for (int i = 0; i < 16; i++) last[i] = -1;
            grid_t grid;
            grid_of(p, grid);
            int twice = 0, got = 0, due = 0, loops = 0;
            for (int pad = 0; pad < 16; pad++) for (int q = 0; q < 32; q++) due += grid[pad][q] > 0;
            for (int b = 0; b < 12000; b++) {
                block(p, pos, 1);
                const sent_t *s;
                int c = take_sent(&s);
                for (int i = 0; i < c; i++) if (s[i].on) {
                    int pad = s[i].note - 36;
                    got++;
                    if (last[pad] >= 0 && at - last[pad] < 0.02) twice++;
                    last[pad] = at;
                }
                clear_sent();
                at += 128 / SR;
                pos += step;
                if (pos >= 8) { pos -= 8; loops++; }
            }
            stop(p);
            TEMPO = was;
            CHECK(!twice, "groove %d, Timing %d, a loop ending inside a block: %d hits played twice", g + 1, MS[k], twice);
            CHECK(got >= loops * due && got <= (loops + 1) * due, "groove %d, Timing %d: %d hits in %d loops of %d", g + 1, MS[k], got, loops, due);
        }

    /* Play pressed part of the way through: a hit on that very 32nd sounds, however early Timing has it */
    for (int g = 0; g < GROOVES; g += 13)
        for (int from = 1; from < 16; from++) {
            go(p, g);
            set(p, P_TIMING, tm_pos(-40));
            grid_t grid;
            grid_of(p, grid);
            clear_sent();
            play(p, from * 0.5, 8);
            stop(p);
            int got[16], due = 0, all = notes_on(got, 0, 8);
            for (int pad = 0; pad < 16; pad++) for (int s = from * 2; s < 32; s++) due += grid[pad][s] > 0;
            CHECK(all == due, "groove %d from beat %g: %d hits of %d", g + 1, from * 0.5 + 1, all, due);
        }

    /* punch-ins: what each one plays is what it plays with no Timing, every drum but the kick moved. Pressed well
     * ahead, and 5 to 35 ms ahead of its 16th with Timing early, where the 16th is due already: nothing lost, no drum twice. */
    for (int g = 0; g < GROOVES; g += 5)
        for (int k = 0; k < NFX; k++) {
            static exp_t hit[2][4096];
            int n[2];
            for (int ms = -40; ms <= 40; ms += 80) {
                for (int t = 0; t < 2; t++) {
                    go(p, g);
                    set(p, P_FEEL, 0.1f);
                    set(p, P_TIMING, tm_pos(t ? ms : 0));
                    clear_sent();
                    act_t a[] = {{3.6, FX_PAD[k], 1}, {7.6, FX_PAD[k], 0}};
                    play_acts(p, a, 2, 12.5);
                    stop(p);
                    const sent_t *s;
                    int c = take_sent(&s);
                    n[t] = 0;
                    for (int i = 0; i < c; i++) if (s[i].on && s[i].ppq < 12 - 1e-6) hit[t][n[t]++] = (exp_t){s[i].ppq, s[i].note, s[i].vel};
                }
                double lean = ms * 0.002;
                int grace_vel = k == FX_FLAM;
                for (int i = 0; i < n[0]; i++) {
                    double t = hit[0][i].t, bar = floor((t + 1e-9) / 4) * 4;
                    if (hit[0][i].note == 40) continue;
                    int grace = grace_vel && hit[0][i].note == 41 && fabs(t * 4 - lround(t * 4)) > 0.01;
                    if (grace) { bar = floor((t + 0.05 + 1e-9) / 4) * 4; t += 0.05; }   /* it follows its snare */
                    t = fmin(fmax(t + lean, bar), bar + 4 - 1.0 / 96) - (grace ? 0.05 : 0);
                    hit[0][i].t = t;
                }
                qsort(hit[0], n[0], sizeof(exp_t), cmp_exp);
                qsort(hit[1], n[1], sizeof(exp_t), cmp_exp);
                int i = 0;
                if (n[0] == n[1]) while (i < n[0] && fabs(hit[0][i].t - hit[1][i].t) < 1e-6 && hit[0][i].vel == hit[1][i].vel) i++;
                CHECK(n[0] == n[1] && i == n[0], "groove %d, %s, Timing %d: %d hits against %d, first wrong %d (%.4f %d, %.4f %d)", g + 1, FX_NAME[k], ms, n[1], n[0], i,
                      hit[0][i].t, hit[0][i].note, hit[1][i].t, hit[1][i].note);
            }
            for (int early = 5; early <= (k == FX_FLAM ? 55 : 35); early += 10) {
                int count[2][16], twice = 0;
                for (int t = 0; t < 2; t++) {
                    go(p, g);
                    set(p, P_TIMING, tm_pos(t ? -40 : 0));
                    clear_sent();
                    act_t a[] = {{2.25 + g % 4 * 0.25 - early * 0.002, FX_PAD[k], 1}};
                    play_acts(p, a, 1, 3.9);
                    stop(p);
                    notes_on(count[t], 0, 9);
                    const sent_t *s;
                    int c = take_sent(&s);
                    double last[16];
                    for (int i = 0; i < 16; i++) last[i] = -1;
                    for (int i = 0; t && i < c; i++) if (s[i].on) { twice |= s[i].ppq - last[s[i].note - 36] < (k == FX_FLAM ? 0.0499 : 0.07); last[s[i].note - 36] = s[i].ppq; }
                }
                int lost = 0;
                for (int i = 0; i < 16; i++) lost |= k != FX_FLAM /* its grace can be due before the press */ && k != FX_CUT && k != FX_DROP && k != FX_STRIP && k != FX_HALF && k != FX_REP4 && k != FX_REP8 && count[1][i] < count[0][i];
                CHECK(!lost && !twice, "groove %d, %s pressed %d ms ahead with Timing early: %s", g + 1, FX_NAME[k], early, twice ? "a drum twice" : "a hit lost");
            }
        }
    balance("punch-ins with Timing");

    /* saved and opened: a shorter chunk, 1.6.1's, means none */
    set(p, P_TIMING, tm_pos(-23));
    state_t st = state_of(p);
    CHECK(st.version == 4 && st.timing == tm_pos(-23), "the chunk holds Timing %g", st.timing);
    AEffect *q = entry(host);
    CHECK(q->dispatcher(q, 24, 0, sizeof st, &st, 0) == 1 && q->getParameter(q, P_TIMING) == tm_pos(-23), "Timing wasn't restored");
    display(q, P_TIMING, buf);
    CHECK(!strcmp(buf, "23 ms early"), "restored as %s", buf);
    CHECK(q->dispatcher(q, 24, 0, sizeof st - sizeof st.timing, &st, 0) == 1 && q->getParameter(q, P_TIMING) == 0.5f, "a 1.6.1 chunk left Timing on");
    play_and_check(q, "a 1.6.1 chunk");
    q->dispatcher(q, 1, 0, 0, NULL, 0);

    /* ten back, ten on and Jolt, from every groove: where they land, the drums clean, Feel and Timing kept, MPC told */
    int seen[GROOVES] = {0}, jolts = 0;
    for (int g = 0; g < GROOVES; g++)
        for (int k = 0; k < 3; k++) {
            go(p, g);
            set(p, P_FEEL, 0.7f);
            set(p, P_TIMING, tm_pos(9));
            for (int i = P_TAKE0; i < NPARAMS; i++) set(p, i, 0.9f);
            told[P_BACK10 + k] = 1;   /* what the MPC keeps when a button goes down */
            set(p, P_BACK10 + k, 1);
            int to = groove_of(p);
            CHECK(k == 2 ? to != g : to == (g + (k ? 10 : 90)) % 100, "%s from groove %d went to %d", more[k + 1], g + 1, to + 1);
            CHECK(told[P_GROOVE] == groove_pos(to) && p->getParameter(p, P_GROOVE) == groove_pos(to), "%s: MPC was told Groove is %g", more[k + 1], told[P_GROOVE]);
            CHECK(told[P_BACK10 + k] == 0 && p->getParameter(p, P_BACK10 + k) == 0, "%s stayed down", more[k + 1]);
            for (int d = 0; d < 4; d++) {
                CHECK(told[P_TAKE0 + d] == 0.5f / TAKES && told[P_DENS0 + d] == 3.5f / 7 && told[P_MUTE0 + d] == 0, "%s didn't clean drum %d", more[k + 1], d);
                display(p, P_TAKE0 + d, buf);
                CHECK(!strcmp(buf, "Original"), "%s left take %s", more[k + 1], buf);
            }
            display(p, P_FEEL, buf);
            CHECK(!strcmp(buf, "Sloppy"), "%s moved Feel to %s", more[k + 1], buf);
            display(p, P_TIMING, buf);
            CHECK(!strcmp(buf, "9 ms late"), "%s moved Timing to %s", more[k + 1], buf);
            CHECK(!pictures_off(p) && !lanes_off(p), "%s: the screen is behind", more[k + 1]);
            set(p, P_BACK10 + k, 0);   /* the button let go: nothing */
            CHECK(groove_of(p) == to, "%s let go moved again", more[k + 1]);
            if (k == 2) { jolts += !seen[to]; seen[to] = 1; }
        }
    CHECK(jolts > 45, "a hundred Jolts reached %d grooves", jolts);
    /* ten ons come home; ten backs too */
    for (int k = 0; k < 2; k++) { go(p, 37); for (int i = 0; i < 10; i++) set(p, P_BACK10 + k, 1); CHECK(groove_of(p) == 37, "ten of %s end on %d", more[k + 1], groove_of(p) + 1); }
    /* the very first thing pressed on a new Frank counts; what MPC does on opening doesn't undo it */
    for (int k = 0; k < 3; k++) {
        q = entry(host);
        block(q, 0, 0);
        int g = groove_of(q);
        set(q, P_BACK10 + k, 1);
        int to = groove_of(q);
        CHECK(to != g, "the first %s was lost", more[k + 1]);
        set(q, P_TAKE0, tpos(5));
        float v = q->getParameter(q, P_GROOVE);
        v += v < 0.5f ? 0.0101f : -0.0101f;
        set(q, P_GROOVE, v);
        to = groove_of(q);
        display(q, P_TAKE0, buf);
        CHECK(!strcmp(buf, "Original"), "after %s, the next groove on the dial kept %s", more[k + 1], buf);
        set(q, P_TAKE0, tpos(5));
        for (int end = 0; end < 2; end++) { set(q, P_GROOVE, end); set(q, P_GROOVE, v); }
        display(q, P_TAKE0, buf);
        CHECK(groove_of(q) == to && !strcmp(buf, "Take 5"), "after %s, a touch on Groove left groove %d and %s", more[k + 1], groove_of(q) + 1, buf);
        q->dispatcher(q, 1, 0, 0, NULL, 0);
    }
    /* a sudden end, then a tap within the second: the tap's groove stays, whatever Groove is sent next */
    go(p, 1);
    set(p, P_TAKE0, tpos(6));
    set(p, P_GROOVE, 0);           /* groove 2 to 1, which might be a touch */
    set(p, P_ON10, 1);
    CHECK(groove_of(p) == 10, "On 10 from a sudden end went to %d", groove_of(p) + 1);
    set(p, P_GROOVE, groove_pos(1));
    display(p, P_TAKE0, buf);
    CHECK(!strcmp(buf, "Original"), "an old end brought back %s after a tap", buf);
    /* the same while it plays, and a tap mid-hit leaves nothing sounding */
    clear_sent();
    double ppq = 0;
    for (int b = 0; b < 4000; b++) { if (b % 97 == 0) p->setParameter(p, P_BACK10 + b / 97 % 3, 1); block(p, ppq, 1); ppq += BLOCK_PPQ; }
    stop(p);
    balance("taps while playing");
    p->dispatcher(p, 1, 0, 0, NULL, 0);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "./generate-test.so";
    void *h = dlopen(path, RTLD_NOW);
    if (!h) { printf("FAIL dlopen %s: %s\n", path, dlerror()); return 1; }
    AEffect *(*entry)(audioMasterCallback) = (AEffect *(*)(audioMasterCallback))dlsym(h, "VSTPluginMain");
    take_sent = (int (*)(const sent_t **))dlsym(h, "gen_test_sent");
    clear_sent = (void (*)(void))dlsym(h, "gen_test_clear");
    grid_of = (void (*)(AEffect *, grid_t))dlsym(h, "gen_test_grid");
    base_of = (void (*)(AEffect *, grid_t))dlsym(h, "gen_test_base");
    set_of = (int (*)(AEffect *))dlsym(h, "gen_test_set");
    if (!entry || !take_sent || !clear_sent || !grid_of || !base_of || !set_of) { printf("FAIL missing symbols\n"); return 1; }

    AEffect *fx = entry(host);
    char buf[64], name[64];
    CHECK(fx && fx->magic == 0x56737450, "no plugin");
    CHECK(fx->numParams == NALL && fx->uniqueID == 0x5346476e, "identity: %d params, uid %x", fx->numParams, fx->uniqueID);
    const char *names[] = {"Groove", "Feel", "Kick Take", "Ghosts Take", "Kick Density", "Hats Density", "Kick Mute", "Ghosts Mute"};
    const int at_idx[] = {0, 1, 2, 5, 6, 8, 10, 13};
    for (int k = 0; k < 8; k++) {
        fx->dispatcher(fx, 8, at_idx[k], 0, buf, 0);
        CHECK(!strcmp(buf, names[k]), "param %d is %s, wanted %s", at_idx[k], buf, names[k]);
    }
    display(fx, P_FEEL, buf);
    CHECK(!strcmp(buf, "Mechanical"), "Feel starts on %s", buf);
    for (int d = 0; d < 4; d++) {
        display(fx, P_TAKE0 + d, buf);
        CHECK(!strcmp(buf, "Original"), "take %d starts on %s", d, buf);
        display(fx, P_DENS0 + d, buf);
        CHECK(!strcmp(buf, "As played"), "density %d starts on %s", d, buf);
        display(fx, P_MUTE0 + d, buf);
        CHECK(!strcmp(buf, "Playing"), "mute %d starts on %s", d, buf);
    }

    /* The lanes: after the controls, named by drum and beat, never automatable, showing what plays,
     * and the plugin's own: a value written to one is ignored and answered with the real one. */
    block(fx, 0, 0);
    CHECK(lanes_off(fx) == 0, "a new instance's lanes: %d beats wrong", lanes_off(fx));
    fx->dispatcher(fx, 8, P_LANE0, 0, buf, 0);
    CHECK(!strcmp(buf, "Kick 1"), "param %d is %s, wanted Kick 1", P_LANE0, buf);
    fx->dispatcher(fx, 8, NHOST - 1, 0, buf, 0);
    CHECK(!strcmp(buf, "Ghosts 16"), "param %d is %s, wanted Ghosts 16", NHOST - 1, buf);
    for (int i = 0; i < NHOST; i++)
        CHECK(fx->dispatcher(fx, 26, i, 0, NULL, 0) == (i < NPARAMS), "param %d automatable: %ld", i, (long)fx->dispatcher(fx, 26, i, 0, NULL, 0));
    for (int i = P_LANE0; i < NHOST; i++) {
        display(fx, i, buf);
        CHECK(strlen(buf) == 2 && strspn(buf, ".-oX") == 2, "lane %d displays \"%s\"", i, buf);
    }
    {
        float was = fx->getParameter(fx, P_LANE0 + 3);
        n_automate = 0;
        set(fx, P_LANE0 + 3, was < 0.5f ? 0.9f : 0.1f);
        CHECK(fx->getParameter(fx, P_LANE0 + 3) == was, "a lane took a value written to it");
        CHECK(n_automate == 1 && last_automate_index == P_LANE0 + 3 && last_automate_value == was,
              "a written lane was not answered with its own value (%d reports, last %d = %g)", n_automate, last_automate_index, last_automate_value);
        n_automate = 0;
        set(fx, P_LANE0 + 3, was);
        CHECK(n_automate == 0, "a lane written its own value was answered anyway");
    }

    /* The pictures: named, never automatable, following every zone of every control they show, each
     * change sent to the host, and the plugin's own as a lane is. */
    {
        static const char *const show[NSHOW] = {"Kick Limb", "Snare Limb", "Hats Limb", "Ghosts Limb", "Face",
                                                "Kick Battery", "Snare Battery", "Hats Battery", "Ghosts Battery"};
        for (int i = 0; i < NSHOW; i++) {
            fx->dispatcher(fx, 8, P_SHOW0 + i, 0, buf, 0);
            CHECK(!strcmp(buf, show[i]), "param %d is %s, wanted %s", P_SHOW0 + i, buf, show[i]);
            CHECK(fx->dispatcher(fx, 26, P_SHOW0 + i, 0, NULL, 0) == 0, "%s is automatable", show[i]);
            float was = fx->getParameter(fx, P_SHOW0 + i);
            n_automate = 0;
            set(fx, P_SHOW0 + i, was < 0.5f ? 0.9f : 0.1f);
            CHECK(fx->getParameter(fx, P_SHOW0 + i) == was, "%s took a value written to it", show[i]);
            CHECK(n_automate == 1 && last_automate_index == P_SHOW0 + i && last_automate_value == was, "%s, written, was not answered", show[i]);
        }
        CHECK(pictures_off(fx) == 0, "a new instance: %d pictures wrong", pictures_off(fx));
        for (int k = 0; k < 5; k++) {
            set(fx, P_FEEL, (k + 0.5f) / 5);
            CHECK(pictures_off(fx) == 0, "Feel stop %d: %d pictures wrong", k, pictures_off(fx));
        }
        set(fx, P_FEEL, 0.1f);
        for (int d = 0; d < 4; d++) {
            for (int k = 0; k < TAKES; k++)
                for (int m = 0; m < 2; m++) {
                    set(fx, P_TAKE0 + d, (k + 0.5f) / TAKES);
                    n_automate = 0;
                    set(fx, P_MUTE0 + d, m ? 0.f : 1.f);
                    CHECK(last_automate_index == P_SHOW0 + d, "drum %d take %d: the limb's change was not sent (last %d)", d, k, last_automate_index);
                    CHECK(pictures_off(fx) == 0, "drum %d take %d mute %d: %d pictures wrong", d, k, !m, pictures_off(fx));
                }
            set(fx, P_MUTE0 + d, 0.f);
            for (int k = 0; k < 7; k++) {
                set(fx, P_DENS0 + d, (k + 0.5f) / 7);
                CHECK(pictures_off(fx) == 0, "drum %d density %d: %d pictures wrong", d, k, pictures_off(fx));
            }
            set(fx, P_TAKE0 + d, 0.5f / TAKES);
            set(fx, P_DENS0 + d, 3.5f / 7);
        }
        CHECK(pictures_off(fx) == 0, "back to a new instance: %d pictures wrong", pictures_off(fx));
    }

    /* It arrives on a groove and plays it untouched. */
    grid_t a, base;
    grid_of(fx, a);
    base_of(fx, base);
    CHECK(!memcmp(a, base, sizeof a), "a new instance does not play its own groove");

    /* Every Groove position is its own groove, named with a space, and comes back the same; each
     * comes whole from one set and touches only the pads that set writes; every set gets used. */
    static grid_t all[GROOVES];
    int kick1 = 0, backbeat = 0, used[GEN_SETS_N] = {0}, ride_groove = -1;
    set(fx, P_GROOVE, pos_of(1, GROOVES));   /* a jump straight to an end is read as a touch */
    for (int k = 0; k < GROOVES; k++) {
        set(fx, P_GROOVE, pos_of(k, GROOVES));
        grid_of(fx, all[k]);
        display(fx, P_GROOVE, buf);
        snprintf(name, sizeof name, "%d ", k + 1);
        CHECK(!strncmp(buf, name, strlen(name)) && !strchr(buf, '_') && strchr(buf + strlen(name), ' '), "groove %d reads \"%s\"", k + 1, buf);
        CHECK(groove_of(fx) == k, "groove %d reads back as %d", k + 1, groove_of(fx) + 1);
        CHECK(lanes_off(fx) == 0, "groove %d: %d lane beats do not show what plays", k + 1, lanes_off(fx));
        CHECK(pictures_off(fx) == 0, "groove %d: %d pictures wrong", k + 1, pictures_off(fx));
        kick1 += all[k][4][0] > 0;
        backbeat += all[k][5][4] || all[k][5][12] || all[k][5][20] || all[k][5][28];
        const genset_t *S = &GEN_SETS[set_of(fx)];
        used[set_of(fx)] = 1;
        for (int pad = 0; pad < 16; pad++) {
            int writes = 0;
            for (int j = 0; j < S->order_n; j++) writes |= S->order[j] == pad;
            if (!writes) for (int st = 0; st < 32; st++) CHECK(!all[k][pad][st], "groove %d (%s) has a hit on pad %d, which its set does not write", k + 1, S->id, pad);
        }
        for (int st = 0; st < 32 && ride_groove < 0; st++) if (all[k][11][st]) ride_groove = k;
    }
    for (int i = 0; i < GEN_SETS_N; i++) CHECK(used[i], "set %s never chosen in %d grooves", GEN_SETS[i].id, GROOVES);
    int same = 0;
    for (int x = 0; x < GROOVES; x++)
        for (int y = x + 1; y < GROOVES; y++) same += !memcmp(all[x], all[y], sizeof all[x]);
    CHECK(!same, "%d pairs of positions share a groove", same);
    /* The dataset's drummers do not always open on the one: 83% of grooves is expected across the
     * sets, weighted as they are picked. A backbeat on 2 or 4 is the stronger promise, 99% on the page. */
    CHECK(kick1 > GROOVES * 0.7, "kick on the one in only %d of %d grooves", kick1, GROOVES);
    {   /* since 0.9 every set is measured from loops that open with a kick on the one, so every groove does */
        int all_on_one = 1;
        for (int i = 0; i < GEN_SETS_N; i++) all_on_one &= GEN_SETS[i].base[4][0] >= 1.0f;
        CHECK(!all_on_one || kick1 == GROOVES, "every set opens on the one but %d of %d grooves do", kick1, GROOVES);
    }
    CHECK(backbeat > GROOVES * 0.9, "a backbeat on 2 or 4 in only %d of %d grooves", backbeat, GROOVES);
    /* The ride only exists where a set writes it; since 0.9 only hats-led sets ship, and then no
     * groove may play it at all. */
    int any_ride = 0;
    for (int i = 0; i < GEN_SETS_N; i++) for (int j = 0; j < GEN_SETS[i].order_n; j++) any_ride |= GEN_SETS[i].order[j] == 11;
    CHECK(any_ride ? ride_groove >= 0 : ride_groove < 0, "ride sets %s but groove %d plays the ride", any_ride ? "ship" : "do not ship", ride_groove + 1);
    if (ride_groove >= 0) {   /* on a ride groove, a Hats take rewrites the ride, not just empty hi-hats */
        grid_t r0, r1;
        set(fx, P_GROOVE, pos_of(ride_groove, GROOVES));
        base_of(fx, r0);
        set(fx, P_TAKE0 + 2, tpos(3));
        grid_of(fx, r1);
        CHECK(memcmp(r0[11], r1[11], 32), "a Hats take on ride groove %d left the ride alone", ride_groove + 1);
        set(fx, P_TAKE0 + 2, tpos(1));
        set(fx, P_TAKE0 + 2, tpos(0));
    }
    AEffect *fx2 = entry(host);
    set(fx2, P_GROOVE, pos_of(36, GROOVES));
    grid_t other;
    grid_of(fx2, other);
    CHECK(!memcmp(other, all[36], sizeof other), "groove 37 differs between instances");

    /* Knobs read back exactly what was set, and a touch is ignored and answered. */
    set(fx, P_GROOVE, 0.505f);
    CHECK(groove_of(fx) == 50 && fx->getParameter(fx, P_GROOVE) == 0.505f, "0.505 gave groove %d, knob %g", groove_of(fx) + 1, fx->getParameter(fx, P_GROOVE));
    grid_t before, after;
    grid_of(fx, before);
    n_automate = 0;
    set(fx, P_GROOVE, 0.0f);
    set(fx, P_GROOVE, 1.0f);
    grid_of(fx, after);
    CHECK(!memcmp(before, after, sizeof before) && fx->getParameter(fx, P_GROOVE) == 0.505f, "a touch moved the groove");
    CHECK(n_automate == 2 && last_automate_index == P_GROOVE && last_automate_value == 0.505f, "touches reported as %d calls", n_automate);
    set(fx, P_GROOVE, pos_of(98, GROOVES));
    set(fx, P_GROOVE, 1.0f);
    CHECK(groove_of(fx) == 99, "one step from 99 to the end was refused");
    set(fx, P_GROOVE, pos_of(50, GROOVES));
    base_of(fx, base);

    /* Takes: Original is the groove's own drum; a take changes only that drum, against the
     * groove's original other drums, and comes back identical. */
    for (int d = 0; d < 4; d++) {
        grid_t t1, t2, t3;
        set(fx, P_TAKE0 + d, tpos(12));
        display(fx, P_TAKE0 + d, buf);
        CHECK(!strcmp(buf, "Take 12"), "drum %d take reads %s", d, buf);
        grid_of(fx, t1);
        CHECK(same_except(t1, base, d), "drum %d take 12 changed another drum", d);
        CHECK(lanes_off(fx) == 0, "drum %d take 12: the lanes do not show it", d);
        set(fx, P_TAKE0 + d, tpos(13));
        grid_of(fx, t2);
        CHECK(lanes_off(fx) == 0, "drum %d take 13: the lanes do not show it", d);
        set(fx, P_TAKE0 + d, tpos(12));
        grid_of(fx, t3);
        CHECK(!drum_same(t1, t2, d), "drum %d takes 12 and 13 are identical", d);
        CHECK(!memcmp(t1, t3, sizeof t1), "drum %d take 12 changed on return", d);
        CHECK(fx->getParameter(fx, P_TAKE0 + d) == tpos(12), "drum %d take knob snapped", d);
        set(fx, P_TAKE0 + d, tpos(1));
        set(fx, P_TAKE0 + d, tpos(0));
        grid_of(fx, t1);
        display(fx, P_TAKE0 + d, buf);
        CHECK(!memcmp(t1, base, sizeof t1) && !strcmp(buf, "Original"), "drum %d back to Original reads %s", d, buf);
    }
    {   /* independence: a snare take survives any change of kick take */
        grid_t s1, s2;
        set(fx, P_TAKE0 + 1, tpos(5));
        grid_of(fx, s1);
        set(fx, P_TAKE0 + 0, tpos(17));
        grid_of(fx, s2);
        CHECK(drum_same(s1, s2, 1), "changing the kick take changed the snare take");
        /* and a take is written against the groove's original drums, so the same take in a
         * fresh instance on the same groove is the same pattern */
        set(fx2, P_GROOVE, pos_of(50, GROOVES));
        set(fx2, P_TAKE0 + 1, tpos(5));
        grid_of(fx2, s1);
        CHECK(drum_same(s1, s2, 1), "snare take 5 differs between instances");
        set(fx2, P_TAKE0 + 1, tpos(1));
        set(fx2, P_TAKE0 + 1, tpos(0));
        /* across many grooves and takes: every drum's take is the same whatever the other drums'
         * takes are, which one groove and one take can pass by luck */
        int dependent = 0;
        for (int gr = 0; gr < 12; gr++) {
            set(fx, P_GROOVE, pos_of(10 + gr, GROOVES));
            set(fx2, P_GROOVE, pos_of(10 + gr, GROOVES));
            for (int d = 0; d < 4; d++) {
                int tk = 3 + gr % 5;
                grid_t alone, crowd;
                set(fx2, P_TAKE0 + d, tpos(tk));
                grid_of(fx2, alone);
                set(fx2, P_TAKE0 + d, tpos(1));
                set(fx2, P_TAKE0 + d, tpos(0));
                for (int o = 0; o < 4; o++) set(fx, P_TAKE0 + o, tpos(o == d ? tk : 1 + (o * 5 + gr) % 19));
                grid_of(fx, crowd);
                dependent += !drum_same(alone, crowd, d);
            }
        }
        CHECK(!dependent, "%d drum takes changed with the other drums' takes", dependent);
        for (int o = 0; o < 4; o++) { set(fx, P_TAKE0 + o, tpos(1)); set(fx, P_TAKE0 + o, tpos(0)); }
        set(fx, P_GROOVE, pos_of(50, GROOVES));
    }
    {   /* twenty takes per drum, every one with hits and different from the Original and from
         * every other take, across a quarter of the grooves */
        int bad = 0;
        /* every fourth groove, plus 12, 20 and 36, where a raw candidate repeats the Original
         * inside the first twenty (found by measuring all 100), so the rule is exercised */
        int list[28];
        for (int k = 0; k < 25; k++) list[k] = 4 * k;
        list[25] = 11; list[26] = 19; list[27] = 35;
        for (int li = 0; li < 28; li++) {
            int gr = list[li];
            set(fx2, P_GROOVE, pos_of(gr, GROOVES));
            grid_t orig;
            base_of(fx2, orig);
            for (int d = 0; d < 4; d++) {
                static grid_t tk[TAKES];
                for (int k = 1; k < TAKES; k++) {
                    set(fx2, P_TAKE0 + d, tpos(k));
                    grid_of(fx2, tk[k]);
                    if (!drum_hits(tk[k], d) || drum_same(tk[k], orig, d)) bad++;
                    for (int p = 1; p < k; p++) if (drum_same(tk[k], tk[p], d)) bad++;
                }
                set(fx2, P_TAKE0 + d, tpos(1));
                set(fx2, P_TAKE0 + d, tpos(0));
            }
        }
        CHECK(!bad, "%d takes were silent, the Original, or a repeat", bad);
        (void)list;
    }
    play_and_check(fx, "with takes");
    set(fx, P_TAKE0 + 0, tpos(1));
    set(fx, P_TAKE0 + 0, tpos(0));
    set(fx, P_TAKE0 + 1, tpos(1));
    set(fx, P_TAKE0 + 1, tpos(0));

    /* Density: seven even zones, named; sparser keeps the most typical hits and never adds,
     * busier adds and never removes, and nothing outside the drum moves. */
    base_of(fx, base);
    for (int d = 0; d < 4; d++) {
        int n0 = drum_hits(base, d), prev = -1;
        for (int z = 0; z < 7; z++) {
            grid_t g;
            set(fx, P_DENS0 + d, (z + 0.5f) / 7);
            display(fx, P_DENS0 + d, buf);
            CHECK(!strcmp(buf, DENS_WORD[z]), "drum %d density zone %d reads %s", d, z, buf);
            grid_of(fx, g);
            int n = drum_hits(g, d);
            CHECK(same_except(g, base, d), "drum %d density %s changed another drum", d, DENS_WORD[z]);
            if (z < 3) {
                for (int k = 0; k < 4; k++) if (DRUM_PADS[d][k] >= 0) for (int s = 0; s < 32; s++)
                    CHECK(!g[DRUM_PADS[d][k]][s] || base[DRUM_PADS[d][k]][s], "drum %d %s added a hit", d, DENS_WORD[z]);
                CHECK(n <= n0, "drum %d %s has %d hits against %d", d, DENS_WORD[z], n, n0);
            } else if (z == 3) {
                CHECK(!memcmp(g, base, sizeof g), "drum %d As played is not the groove", d);
            } else {
                for (int k = 0; k < 4; k++) if (DRUM_PADS[d][k] >= 0) for (int s = 0; s < 32; s++)
                    CHECK(g[DRUM_PADS[d][k]][s] || !base[DRUM_PADS[d][k]][s], "drum %d %s removed a hit", d, DENS_WORD[z]);
                CHECK(n > n0, "drum %d %s added nothing (%d hits)", d, DENS_WORD[z], n);
            }
            CHECK(n >= prev, "drum %d: %s has fewer hits than the zone below", d, DENS_WORD[z]);
            {   /* busier never reaches a pad the groove's set does not write */
                const genset_t *S = &GEN_SETS[set_of(fx)];
                for (int pad = 0; pad < 16; pad++) {
                    int writes = 0;
                    for (int j = 0; j < S->order_n; j++) writes |= S->order[j] == pad;
                    if (!writes) for (int st = 0; st < 32; st++) CHECK(!g[pad][st], "drum %d %s put a hit on pad %d, outside set %s", d, DENS_WORD[z], pad, S->id);
                }
            }
            prev = n;
        }
        set(fx, P_DENS0 + d, 0.5f);
    }
    {   /* the kick's downbeat survives Sparsest */
        grid_t g;
        set(fx, P_DENS0 + 0, 0.5f / 7);
        grid_of(fx, g);
        CHECK(!base[4][0] || g[4][0], "Sparsest dropped the kick on the one");
        set(fx, P_DENS0 + 0, 0.5f);
    }
    set(fx, P_DENS0 + 2, 5.5f / 7);   /* busier hats */
    play_and_check(fx, "with busier hats");
    set(fx, P_DENS0 + 2, 0.5f);

    /* Mutes: a button, so exact 0 and 1 are real presses; a muted drum stays in the groove and
     * goes silent. */
    for (int d = 0; d < 4; d++) {
        grid_t g;
        set(fx, P_MUTE0 + d, 1.0f);
        display(fx, P_MUTE0 + d, buf);
        CHECK(!strcmp(buf, "Muted"), "drum %d mute reads %s", d, buf);
        grid_of(fx, g);
        CHECK(drum_hits(g, d) == 0 && same_except(g, base, d), "drum %d muted still sounds", d);
        set(fx, P_MUTE0 + d, 0.0f);
        grid_of(fx, g);
        CHECK(!memcmp(g, base, sizeof g), "drum %d unmuted does not come back", d);
    }
    set(fx, P_MUTE0 + 0, 1.0f);
    play_and_check(fx, "with the kick muted");
    set(fx, P_MUTE0 + 0, 0.0f);

    /* A new groove starts clean: takes, densities and mutes back to their defaults, with MPC told
     * each one so its knobs and buttons follow. */
    set(fx, P_TAKE0 + 0, tpos(6));
    set(fx, P_DENS0 + 2, 6.5f / 7);
    set(fx, P_MUTE0 + 1, 1.0f);
    n_automate = 0;
    set(fx, P_GROOVE, pos_of(51, GROOVES));
    {
        grid_t g, b2;
        grid_of(fx, g);
        base_of(fx, b2);
        CHECK(!memcmp(g, b2, sizeof g), "a new groove kept a take, density or mute");
        for (int d = 0; d < 4; d++) {
            display(fx, P_TAKE0 + d, buf);
            CHECK(!strcmp(buf, "Original"), "after a new groove, take %d reads %s", d, buf);
            display(fx, P_DENS0 + d, buf);
            CHECK(!strcmp(buf, "As played"), "after a new groove, density %d reads %s", d, buf);
            display(fx, P_MUTE0 + d, buf);
            CHECK(!strcmp(buf, "Playing"), "after a new groove, mute %d reads %s", d, buf);
            CHECK(fx->getParameter(fx, P_MUTE0 + d) == 0.0f && fabsf(fx->getParameter(fx, P_DENS0 + d) - 0.5f) < 1e-6,
                  "after a new groove, drum %d knobs read %g and %g", d, fx->getParameter(fx, P_DENS0 + d), fx->getParameter(fx, P_MUTE0 + d));
        }
        CHECK(n_automate >= 12, "a new groove told MPC about %d controls, not 12", n_automate);
    }
    {   /* a project restore sets the groove with its first value: that must not wipe a take */
        AEffect *fx5 = entry(host);
        fx5->setParameter(fx5, P_TAKE0 + 1, tpos(9));
        fx5->setParameter(fx5, P_GROOVE, pos_of(22, GROOVES));
        block(fx5, 0, 0);
        display(fx5, P_TAKE0 + 1, buf);
        CHECK(!strcmp(buf, "Take 9") && groove_of(fx5) == 22, "a restore in any order lost the take: %s on groove %d", buf, groove_of(fx5) + 1);
        fx5->dispatcher(fx5, 1, 0, 0, NULL, 0);
    }
    set(fx, P_GROOVE, pos_of(50, GROOVES));

    /* Feel: Generate's five stops in five even zones, named, and the knob reads back exactly. */
    {
        const struct { float raw; int stop; } marks[] = {{0.02f, 0}, {0.19f, 0}, {0.2f, 1}, {0.39f, 1}, {0.4f, 2},
                                                        {0.6f, 3}, {0.79f, 3}, {0.8f, 4}, {0.99f, 4}, {0.41f, 2}};
        for (unsigned m = 0; m < sizeof marks / sizeof marks[0]; m++) {
            set(fx, P_FEEL, marks[m].raw);
            display(fx, P_FEEL, buf);
            CHECK(!strcmp(buf, FEEL_WORD[marks[m].stop]) && fx->getParameter(fx, P_FEEL) == marks[m].raw,
                  "Feel at %g reads %s", marks[m].raw, buf);
        }
    }
    for (int z = 0; z < 5; z++) {
        set(fx, P_FEEL, (z + 0.5f) / 5);
        snprintf(buf, sizeof buf, "feel %s", FEEL_WORD[z]);
        clear_sent();
        double at = play(fx, 0, 24);
        compare(fx, 0, at, buf);
        stop(fx);
        balance(buf);
    }

    /* Transport: stopping mid-pass and jumping back both end held notes; a count-in before bar 1
     * is silent. */
    clear_sent();
    play(fx, 0, 0.1);
    stop(fx);
    balance("stop");
    clear_sent();
    play(fx, 0, 3.02);
    play(fx, 0, 0.5);
    stop(fx);
    balance("relocate");
    clear_sent();
    double at = play(fx, -4, 8);
    compare(fx, 0, at, "after a count-in");
    stop(fx);
    balance("count-in");

    check_count_in(entry);

    /* Saving: version 4 is every knob, and restores into a fresh instance playing the same notes. */
    set(fx, P_TAKE0 + 2, tpos(7));
    set(fx, P_DENS0 + 3, 1.5f / 7);
    set(fx, P_MUTE0 + 1, 1.0f);
    state_t saved = state_of(fx);
    CHECK(!memcmp(saved.magic, "SFGn", 4) && saved.version == 4, "chunk is version %d", saved.version);
    AEffect *fx3 = entry(host);
    CHECK(fx3->dispatcher(fx3, 24, 0, sizeof saved, &saved, 0) == 1, "setChunk refused");
    block(fx3, 0, 0);
    grid_t g1, g3;
    grid_of(fx, g1);
    grid_of(fx3, g3);
    CHECK(!memcmp(g1, g3, sizeof g1), "restored groove differs");
    for (int i = 0; i < NPARAMS; i++) CHECK(fx3->getParameter(fx3, i) == fx->getParameter(fx, i), "knob %d restored as %g", i, fx3->getParameter(fx3, i));
    play_and_check(fx3, "restored");
    state_t junk = saved;
    junk.magic[0] = 'X';
    CHECK(fx3->dispatcher(fx3, 24, 0, sizeof junk, &junk, 0) == 0, "a foreign chunk was accepted");
    static unsigned char v1[552];
    memcpy(v1, "SFGn", 4);
    v1[4] = 1;
    CHECK(fx3->dispatcher(fx3, 24, 0, sizeof v1, v1, 0) == 0, "a 0.1.0 chunk was accepted");
    state_v3_t v2 = {{'S', 'F', 'G', 'n'}, 2, 3, 10};
    CHECK(fx3->dispatcher(fx3, 24, 0, sizeof v2, &v2, 0) == 1, "a 0.3 chunk was refused");
    display(fx3, P_FEEL, buf);
    CHECK(!strcmp(buf, "Sloppy") && groove_of(fx3) == 10, "a 0.3 chunk opened as %s on groove %d", buf, groove_of(fx3) + 1);
    state_v3_t v3 = {{'S', 'F', 'G', 'n'}, 3, 76, 3};
    CHECK(fx3->dispatcher(fx3, 24, 0, sizeof v3, &v3, 0) == 1, "a 0.4 chunk was refused");
    display(fx3, P_FEEL, buf);
    CHECK(!strcmp(buf, "Sloppy") && groove_of(fx3) == 3, "a 0.4 chunk opened as %s on groove %d", buf, groove_of(fx3) + 1);

    /* A project reload: MPC sends each control its saved value right after creating the plugin,
     * and a saved end value is a restore, not a touch; after that a touch is filtered again. */
    AEffect *fx4 = entry(host);
    fx4->setParameter(fx4, P_GROOVE, 0.0f);
    fx4->setParameter(fx4, P_FEEL, 1.0f);
    fx4->setParameter(fx4, P_TAKE0, 1.0f);
    block(fx4, 0, 0);
    display(fx4, P_FEEL, buf);
    char tb[64];
    display(fx4, P_TAKE0, tb);
    CHECK(groove_of(fx4) == 0 && !strcmp(buf, "Drunk") && !strcmp(tb, "Take 20"), "a restore of end values opened on groove %d, %s, %s", groove_of(fx4) + 1, buf, tb);
    fx4->setParameter(fx4, P_TAKE0, tpos(15));
    fx4->setParameter(fx4, P_TAKE0, 1.0f);
    display(fx4, P_TAKE0, tb);
    CHECK(!strcmp(tb, "Take 15"), "after the restore, a touch moved the take to %s", tb);
    CHECK(n_display > 0, "never asked MPC to redraw");

    /* Since 1.6.1: a sudden end of Groove that comes straight back is no new groove. It is a Q-Link touched on
     * groove 2 or 99, where 0 or 1 is a click away, or MPC's false end after it has opened a project, which is
     * Groove's first value when the project was saved on the groove this instance happened to arrive on. */
    for (int k = 0; k < 6; k++) {
        static const struct { const char *what; int groove, first; float end; } T[6] = {
            {"groove 2 touched", 1, 0, 0}, {"groove 99 touched", 98, 0, 1}, {"groove 2, its false end first", 1, 1, 1},
            {"groove 40, its false end first", 39, 1, 1}, {"groove 100, its false end first", 99, 1, 0}, {"groove 1, its false end first", 0, 1, 1}};
        AEffect *q = entry(host);
        if (T[k].first) {   /* arrive on the groove: another instance each time, as a reopened project gets */
            for (int j = 0; j < 20000 && groove_of(q) != T[k].groove; j++) { q->dispatcher(q, 1, 0, 0, NULL, 0); q = entry(host); }
        } else {
            q->setParameter(q, P_GROOVE, pos_of(50, GROOVES));
            q->setParameter(q, P_GROOVE, pos_of(T[k].groove, GROOVES));
        }
        CHECK(groove_of(q) == T[k].groove, "%s: arrived on groove %d", T[k].what, groove_of(q) + 1);
        float was = q->getParameter(q, P_GROOVE);
        q->setParameter(q, P_TAKE0, tpos(5));
        q->setParameter(q, P_DENS0 + 2, 5.5f / 7);
        q->setParameter(q, P_MUTE0 + 3, 1);
        block(q, 0, 0);
        grid_t before, after;
        grid_of(q, before);
        n_drums = 0;
        q->setParameter(q, P_GROOVE, T[k].end);
        block(q, 0, 0);
        q->setParameter(q, P_GROOVE, was);
        block(q, 0, 0);
        grid_of(q, after);
        char t0[64], d2[64], m3[64];
        display(q, P_TAKE0, t0); display(q, P_DENS0 + 2, d2); display(q, P_MUTE0 + 3, m3);
        CHECK(groove_of(q) == T[k].groove && !strcmp(t0, "Take 5") && !strcmp(m3, "Muted") && q->getParameter(q, P_DENS0 + 2) == 5.5f / 7,
              "%s: came back as groove %d, %s, %s, %s", T[k].what, groove_of(q) + 1, t0, d2, m3);
        CHECK(!memcmp(before, after, sizeof before), "%s: the notes changed", T[k].what);
        struct timespec w = {1, 100000000};
        nanosleep(&w, NULL);
        block(q, 0, 0);
        for (int j = P_TAKE0; j < NPARAMS && !T[k].first; j++)
            CHECK(told[j] == q->getParameter(q, j), "%s: MPC was left with %g for control %d, which is at %g", T[k].what, told[j], j, q->getParameter(q, j));
        /* and a real turn to the end still is one: the drums go back, and MPC is told at once */
        if (!T[k].first) {
            q->setParameter(q, P_GROOVE, T[k].end);
            n_drums = 0;
            block(q, 0, 0);   /* the very next block, or a touch or a save in between brings the old drums back */
            display(q, P_TAKE0, t0);
            CHECK(!strcmp(t0, "Original") && n_drums == 12, "a turn from %s to the end left %s and told MPC of %d drum controls", T[k].what, t0, n_drums);
            q->setParameter(q, P_TAKE0, tpos(7));
            nanosleep(&w, NULL);
            q->setParameter(q, P_GROOVE, was);
            display(q, P_TAKE0, t0);
            CHECK(!strcmp(t0, "Original"), "turned back from the end after a second, the take still reads %s", t0);
        }
        q->dispatcher(q, 1, 0, 0, NULL, 0);
    }

    /* A drum set by hand between the end and the way back is a choice: it stays, and so does the reset */
    {
        AEffect *q = entry(host);
        q->setParameter(q, P_GROOVE, pos_of(50, GROOVES));
        q->setParameter(q, P_GROOVE, pos_of(1, GROOVES));
        q->setParameter(q, P_TAKE0, tpos(5));
        q->setParameter(q, P_GROOVE, 0);
        q->setParameter(q, P_TAKE0 + 1, tpos(9));
        q->setParameter(q, P_GROOVE, pos_of(1, GROOVES));
        char t1[64];
        display(q, P_TAKE0, buf); display(q, P_TAKE0 + 1, t1);
        CHECK(!strcmp(buf, "Original") && !strcmp(t1, "Take 9"), "a take set by hand after an end: %s, %s", buf, t1);
        q->dispatcher(q, 1, 0, 0, NULL, 0);
    }

    /* A project saved on one end, opened by an instance that arrived on the other: value, false end, value */
    for (int k = 0; k < 2; k++) {
        AEffect *q = entry(host);
        for (int j = 0; j < 20000 && groove_of(q) != (k ? 0 : 99); j++) { q->dispatcher(q, 1, 0, 0, NULL, 0); q = entry(host); }
        q->setParameter(q, P_GROOVE, k);
        q->setParameter(q, P_TAKE0, tpos(5));
        for (int j = 0; j < 3; j++) {   /* and again, as at a change of block size */
            q->setParameter(q, P_GROOVE, 1 - k);
            q->setParameter(q, P_GROOVE, k);
            block(q, 0, 0);
            display(q, P_TAKE0, buf);
            CHECK(groove_of(q) == (k ? 99 : 0) && !strcmp(buf, "Take 5"), "saved on groove %d, arrived on the other end: opened on %d, %s", k ? 100 : 1, groove_of(q) + 1, buf);
        }
        q->dispatcher(q, 1, 0, 0, NULL, 0);
    }

    /* Since 1.6.1: the first press of a new project, with the pads at 24 as MPC OS 3.11.0 starts them */
    for (int k = 0; k < 2; k++) {
        AEffect *q = entry(host);
        block(q, 0, 1);
        midi(q, 0x90, pad_note(14 + k, 24), 100);
        play(q, 0, 0.5);
        display(q, P_FX, buf);
        CHECK(!strcmp(buf, k ? "Flam" : "Roll, kick 16ths"), "A%d pressed first at 24 reads %s", 15 + k, buf);
        clear_sent();
        q->dispatcher(q, 1, 0, 0, NULL, 0);
    }

    /* Since 1.6.1: removed mid-hit, every note is told to stop */
    {
        AEffect *q = entry(host);
        q->setParameter(q, P_GROOVE, pos_of(39, GROOVES));
        clear_sent();
        play(q, 0, 0.01);
        q->dispatcher(q, 1, 0, 0, NULL, 0);
        balance("removed mid-hit");
    }

    /* ---- punch-ins (1.3) ---- */
    {
        AEffect *p = entry(host);
        static exp_t want[8192];
        static blist_t L[NL];
        int silent[16] = {0};
        char what[160];
        block(p, 0, 0);
        {
            p->dispatcher(p, 8, P_FX, 0, buf, 0);
            CHECK(!strcmp(buf, "Punch-in"), "param %d is %s, wanted Punch-in", P_FX, buf);
            CHECK(p->dispatcher(p, 26, P_FX, 0, NULL, 0) == 0, "the corner is automatable");
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "2 BARS"), "the corner reads \"%s\" with nothing on", buf);
        }
        /* Each effect alone, held through the second pass's first bar (8 to 12), on grooves of every style */
        const int grooves[] = {0, 1, 2, 3, 4, 6, 8, 9, 37, 71};
        for (unsigned gi = 0; gi < sizeof grooves / sizeof grooves[0]; gi++) {
            set(p, P_GROOVE, pos_of(grooves[gi], GROOVES));
            set(p, P_FEEL, 0.1f);   /* Mechanical */
            lists_of(p, L);
            for (int k = 0; k < NFX; k++) {
                act_t a[] = {{7.93, FX_PAD[k], 1}, {11.93, FX_PAD[k], 0}};   /* ahead of Flam's 25 ms lead */
                win_t w[] = {{k, 8, 12}};
                clear_sent();
                double at = play_acts(p, a, 2, 16);
                snprintf(what, sizeof what, "groove %d, %s held 8 to 12", grooves[gi] + 1, FX_NAME[k]);
                compare_to(want, oracle(L, w, 1, 0, at, silent, want), what);
                stop(p);
                balance(what);
            }
        }
        set(p, P_GROOVE, pos_of(9, GROOVES));
        lists_of(p, L);
        /* the screen's corner while an effect is on, and after */
        {
            double ppq = play(p, 0, 7.99);
            pad_down(p, FX_PAD[FX_FILL_ALL]);
            ppq = play(p, ppq, 9);
            pad_down(p, FX_PAD[FX_ROLL_SPEED]);
            ppq = play(p, ppq, 9.5);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "Roll, speeding up +1"), "Fill, then Roll on, the corner reads \"%s\"", buf);
            pad_down(p, FX_PAD[FX_HALF]);
            ppq = play(p, ppq, 10.5);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "Half-time +2"), "Half-time pressed over both, the corner reads \"%s\"", buf);
            CHECK(last_automate_index == P_FX, "the corner's change was not sent to MPC (last %d)", last_automate_index);
            pad_up(p, FX_PAD[FX_HALF]);
            ppq = play(p, ppq, 11);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "Roll, speeding up +1"), "Half-time let go, the corner reads \"%s\"", buf);
            pad_up(p, FX_PAD[FX_ROLL_SPEED]);
            ppq = play(p, ppq, 11.5);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "Fill, every drum"), "Roll let go too, the corner reads \"%s\"", buf);
            pad_up(p, FX_PAD[FX_FILL_ALL]);
            ppq = play(p, ppq, 12);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "2 BARS"), "after letting go, the corner reads \"%s\"", buf);
            /* every pad by the name the README gives it */
            for (int k = 0; k < NFX; k++) {
                pad_down(p, FX_PAD[k]);
                ppq = play(p, ppq, ppq + 0.5);
                display(p, P_FX, buf);
                CHECK(!strcmp(buf, FX_NAME[k]), "%s held, the corner reads \"%s\"", FX_NAME[k], buf);
                pad_up(p, FX_PAD[k]);
                ppq = play(p, ppq, ppq + 0.75);
            }
            stop(p);
            p->setParameter(p, P_FX, 0.9f);
            CHECK(p->getParameter(p, P_FX) == 0, "MPC set the corner to %g", p->getParameter(p, P_FX));
        }
        /* The newest of Fill, Strip, Half-time and the Repeats wins, and the older comes back when it lets go */
        {
            act_t a[] = {{5.99, FX_PAD[FX_STRIP], 1}, {7.99, FX_PAD[FX_REP4], 1}, {9.49, FX_PAD[FX_HALF], 1},
                         {10.49, FX_PAD[FX_HALF], 0}, {11.99, FX_PAD[FX_REP4], 0}, {13.99, FX_PAD[FX_STRIP], 0}};
            win_t w[] = {{FX_STRIP, 6, 14}, {FX_REP4, 8, 12}, {FX_HALF, 9.5, 10.5}};
            clear_sent();
            double at = play_acts(p, a, 6, 16);
            compare_to(want, oracle(L, w, 3, 0, at, silent, want), "Strip, Repeat 1/4 over it, Half-time over that");
            stop(p);
        }
        /* Roll and Flam on top, Drop last; two Rolls on one snare. Flam goes down and up ahead of its
         * 25 ms lead: a grace hit already sent cannot be taken back, nor one already due be sent late. */
        {
            act_t a[] = {{3.99, FX_PAD[FX_FILL_HATS], 1}, {4.99, FX_PAD[FX_ROLL_SNARE], 1}, {5.93, FX_PAD[FX_FLAM], 1},
                         {6.49, FX_PAD[FX_ROLL_SPEED], 1}, {6.99, FX_PAD[FX_DROP], 1}, {9.99, FX_PAD[FX_DROP], 0},
                         {10.99, FX_PAD[FX_ROLL_SNARE], 0}, {11.93, FX_PAD[FX_FLAM], 0}, {11.99, FX_PAD[FX_ROLL_SPEED], 0},
                         {12.99, FX_PAD[FX_FILL_HATS], 0}};
            win_t w[] = {{FX_FILL_HATS, 4, 13}, {FX_ROLL_SNARE, 5, 11}, {FX_FLAM, 6, 12}, {FX_ROLL_SPEED, 6.5, 12}, {FX_DROP, 7, 10}};
            clear_sent();
            double at = play_acts(p, a, 10, 16);
            compare_to(want, oracle(L, w, 5, 0, at, silent, want), "Fill Hats, two Rolls, Flam and Drop together");
            stop(p);
            balance("stacked");
        }
        /* Presses land on the next 16th; a tap inside one 16th still plays that 16th */
        {
            act_t a[] = {{8.1, FX_PAD[FX_CUT], 1}, {9.3, FX_PAD[FX_CUT], 0}, {12.01, FX_PAD[FX_ROLL_KICK], 1}, {12.02, FX_PAD[FX_ROLL_KICK], 0}};
            win_t w[] = {{FX_CUT, 8.25, 9.5}, {FX_ROLL_KICK, 12.25, 12.5}};
            clear_sent();
            double at = play_acts(p, a, 4, 16);
            compare_to(want, oracle(L, w, 2, 0, at, silent, want), "a press mid-16th, and a tap");
            stop(p);
        }
        /* Hold: latch two, let go of everything, turn one off by its pad, then clear the other with Hold alone */
        {
            act_t a[] = {{1.99, HOLD, 1}, {2.99, FX_PAD[FX_ROLL_SNARE], 1}, {3.49, FX_PAD[FX_FILL_NOHATS], 1},
                         {3.99, FX_PAD[FX_ROLL_SNARE], 0}, {3.99, FX_PAD[FX_FILL_NOHATS], 0}, {4.49, HOLD, 0},
                         {8.99, FX_PAD[FX_ROLL_SNARE], 1}, {9.49, FX_PAD[FX_ROLL_SNARE], 0},
                         {11.99, FX_PAD[FX_DROP], 1}, {12.99, FX_PAD[FX_DROP], 0},
                         {13.99, HOLD, 1}, {14.02, HOLD, 0}};
            win_t w[] = {{FX_ROLL_SNARE, 3, 9}, {FX_FILL_NOHATS, 3.5, 14.25}, {FX_DROP, 12, 13}};
            clear_sent();
            double at = play_acts(p, a, 12, 16);
            compare_to(want, oracle(L, w, 3, 0, at, silent, want), "Hold latching, a latch's own pad, Hold alone");
            stop(p);
            balance("hold");
        }
        /* Hold's other two ways in: Hold pressed while an effect is held, then the effect let go (it
         * latches on the release); and an effect pressed while Hold is down, Hold let go first (it
         * latched on the press). Then Hold tapped alone clears both. */
        {
            act_t a[] = {{0.99, FX_PAD[FX_STRIP], 1}, {1.49, HOLD, 1}, {1.99, FX_PAD[FX_STRIP], 0}, {2.49, HOLD, 0},
                         {3.99, HOLD, 1}, {4.49, FX_PAD[FX_HALF], 1}, {4.99, HOLD, 0}, {5.49, FX_PAD[FX_HALF], 0},
                         {9.99, HOLD, 1}, {10.02, HOLD, 0}};
            win_t w[] = {{FX_STRIP, 1, 10.25}, {FX_HALF, 4.5, 10.25}};
            clear_sent();
            double at = play_acts(p, a, 10, 16);
            compare_to(want, oracle(L, w, 2, 0, at, silent, want), "Hold, latching on the release and on the press");
            stop(p);
        }
        /* The Repeats repeat the beat (or 8th) they were pressed on, wherever that is */
        {
            act_t a[] = {{8.99, FX_PAD[FX_REP4], 1}, {10.99, FX_PAD[FX_REP4], 0}, {13.49, FX_PAD[FX_REP8], 1}, {14.99, FX_PAD[FX_REP8], 0}};
            win_t w[] = {{FX_REP4, 9, 11}, {FX_REP8, 13.5, 15}};
            clear_sent();
            double at = play_acts(p, a, 4, 16);
            compare_to(want, oracle(L, w, 2, 0, at, silent, want), "Repeat 1/4 pressed on beat 2, Repeat 1/8 on an off-8th");
            stop(p);
        }
        /* A sequence's loop point: an effect held through it keeps its clock (Roll keeps climbing) */
        {
            clear_sent();
            double ppq = play(p, 0, 5.99);
            pad_down(p, FX_PAD[FX_ROLL_SNARE]);
            play(p, ppq, 8);
            clear_sent();
            double back = play(p, 0, 4);   /* MPC jumps back to the top */
            win_t w[] = {{FX_ROLL_SNARE, -2, 1e9}};
            compare_to(want, oracle(L, w, 1, 0, back, silent, want), "Roll held through the sequence's loop");
            pad_up(p, FX_PAD[FX_ROLL_SNARE]);
            stop(p);
            /* and a stop ends everything: nothing plays on from before it */
            pad_down(p, FX_PAD[FX_CUT]);
            block(p, 0, 0);
            clear_sent();
            double at = play(p, 0, 8);
            compare_to(want, oracle(L, w, 0, 0, at, silent, want), "after a stop with Cut pressed during it");
            pad_up(p, FX_PAD[FX_CUT]);
            stop(p);
        }
        /* A muted drum stays muted: Roll on a muted snare, Flam on it, Roll Kick on a muted kick */
        {
            set(p, P_MUTE0 + 1, 1);
            set(p, P_MUTE0 + 0, 1);
            lists_of(p, L);
            silent[4] = silent[5] = 1;
            act_t a[] = {{7.99, FX_PAD[FX_ROLL_SNARE], 1}, {7.99, FX_PAD[FX_FLAM], 1}, {7.99, FX_PAD[FX_ROLL_KICK], 1},
                         {11.99, FX_PAD[FX_ROLL_SNARE], 0}, {11.99, FX_PAD[FX_FLAM], 0}, {11.99, FX_PAD[FX_ROLL_KICK], 0}};
            win_t w[] = {{FX_ROLL_SNARE, 8, 12}, {FX_FLAM, 8, 12}, {FX_ROLL_KICK, 8, 12}};
            clear_sent();
            double at = play_acts(p, a, 6, 16);
            compare_to(want, oracle(L, w, 3, 0, at, silent, want), "Rolls and Flam with kick and snare muted");
            stop(p);
            set(p, P_MUTE0 + 1, 0);
            set(p, P_MUTE0 + 0, 0);
            silent[4] = silent[5] = 0;
            lists_of(p, L);
        }
        /* The echo guard: Generate's own kick coming back in, with the pads' layout on C major from 24,
         * where note 40 is A10 (Fill All but hats), is dropped; a real press of 40 is not */
        {
            midi(p, 0x90, pad_note(3, 24), 100);   /* A04 in the block at 24: free, and moves the layout there */
            midi(p, 0x80, pad_note(3, 24), 64);
            block(p, 0, 0);
            clear_sent();
            double ppq = play(p, 0, 0.004);
            const sent_t *s;
            int n = take_sent(&s), kv = -1;
            for (int i = 0; i < n; i++) if (s[i].on && s[i].note == 40) kv = s[i].vel;
            CHECK(kv > 0, "no kick on the one to echo");
            midi(p, 0x90, 40, kv);   /* its echo */
            ppq = play(p, ppq, 0.05);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "2 BARS"), "Generate's own kick, echoed back, punched in \"%s\"", buf);
            midi(p, 0x80, 40, 0);
            int press_vel = 64;
            for (int i = 0; i < L[L_PLAIN].n; i++) if (L[L_PLAIN].h[i].pad == 4 && L[L_PLAIN].h[i].vel == press_vel) press_vel = 65;
            act_t a[] = {{7.99, -1, 1}, {11.99, -1, 0}};
            ppq = play(p, ppq, a[0].at);
            midi(p, 0x90, 40, press_vel);   /* a real press of A10 */
            ppq = play(p, ppq, a[1].at);
            display(p, P_FX, buf);
            CHECK(!strcmp(buf, "Fill, all but hats"), "a real press of A10 shows \"%s\"", buf);
            midi(p, 0x80, 40, 64);
            double at = play(p, ppq, 16);
            win_t w[] = {{FX_FILL_NOHATS, 8, 12}};
            compare_to(want, oracle(L, w, 1, 0, at, silent, want), "an echo of the kick, then a real press of A10");
            stop(p);
            midi(p, 0x90, pad_note(3, BASE), 100);   /* back to the block at 48 */
            midi(p, 0x80, pad_note(3, BASE), 64);
            block(p, 0, 0);
        }
        /* At Loose: Feel's early hits go to the 32nd they are nearest, and nothing is lost or doubled
         * outside an effect's window */
        {
            set(p, P_FEEL, 0.5f);
            for (int k = 0; k < NFX; k++) {
                act_t a[] = {{7.99, FX_PAD[k], 1}, {11.99, FX_PAD[k], 0}};
                clear_sent();
                double at = play_acts(p, a, 2, 16);
                static exp_t all[4096], part[4096];
                grid_t g;
                grid_of(p, g);
                int na = expected(g, &GEN_SETS[set_of(p)], feel_pct(p), 0, at, all), np = 0;
                for (int i = 0; i < na; i++) if (all[i].t < 8 - 0.0625 || all[i].t >= 12 + 0.0625) part[np++] = all[i];
                /* what was sent outside the window, give or take a 64th, against the plain groove */
                const sent_t *s;
                int n = take_sent(&s), ng = 0;
                static exp_t got[4096];
                for (int i = 0; i < n; i++)
                    if (s[i].on && (s[i].ppq < 8 - 0.0625 || s[i].ppq >= 12 + 0.0625)) got[ng++] = (exp_t){s[i].ppq, s[i].note, s[i].vel};
                qsort(got, ng, sizeof *got, cmp_exp);
                int ok = ng == np;
                for (int i = 0; ok && i < np; i++) ok = fabs(got[i].t - part[i].t) < 1e-9 && got[i].note == part[i].note && got[i].vel == part[i].vel;
                CHECK(ok, "at Loose, %s held 8 to 12 changed the groove outside it (%d notes, expected %d)", FX_NAME[k], ng, np);
                stop(p);
                snprintf(what, sizeof what, "at Loose, %s", FX_NAME[k]);
                balance(what);
            }
        }
        p->dispatcher(p, 1, 0, 0, NULL, 0);
    }

    since_17(entry);

    fx->dispatcher(fx, 1, 0, 0, NULL, 0);
    fx2->dispatcher(fx2, 1, 0, 0, NULL, 0);
    fx3->dispatcher(fx3, 1, 0, 0, NULL, 0);
    fx4->dispatcher(fx4, 1, 0, 0, NULL, 0);
    dlclose(h);
    printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
    return failures != 0;
}
