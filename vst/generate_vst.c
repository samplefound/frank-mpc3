/* Generate for MPC OS standalone: Sample Found's groove engine as a VST2 instrument.
 *
 * Three dials lead the page drawn by tools/make_skin.py: Groove, where every position is a different
 * two-bar beat and the same position always gives the same beat, Feel, how far the hits lean off the
 * grid, and since 1.7 Timing, which moves every drum but the kick early or late. It only writes beats. Anything played on top is played on the MPC.
 *
 * MPC ignores the MIDI a VST2 plugin sends back through the host, so the groove goes out
 * through the plugin's own ALSA sequencer port instead (client "Frank" since the 2026-12-26 rename, port "MIDI Out").
 * MPC notices the port by itself and lists it as "Frank MIDI Out"; a drum track takes it
 * as its MIDI input.
 *
 * The groove is Generate's own: the same statistics (gen_stats.h, extracted from
 * public/apps/generate.html: sets measured from the Groove MIDI Dataset, Google LLC, CC BY 4.0),
 * the same choice of one set per groove, that set's pads generated in its order, each conditioned
 * on the pads already placed, and the same Feel stops. Since 1.3, pads pressed on Generate's own
 * track punch in effects that change the hits while they are held (rolls, fills, half-time and the
 * rest; see "punch-in effects" below), so the only MIDI it reads is its own track's pads. Pads go
 * out on Akai's chromatic pad note map, A01 as note 36 and each pad after it one higher (PAD_NOTE),
 * which is the map a kit from KB carries, so that kit plays each role on its own pad with no setup.
 *
 * Threads: the host calls setParameter and the chunk calls from its message side and
 * processReplacing from an audio thread. Every groove change happens on the message side, which
 * then publishes a flat event list; the audio side takes it with a trylock and never waits.
 */
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef HOST_TEST
#include <alsa/asoundlib.h>   /* types and macros only: the library itself is opened at run time */
#include <dlfcn.h>
#endif
#include "gen_stats.h"

/* ---- VST2 ABI (hand-written; no Steinberg SDK) -------------------------------------------- */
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
typedef struct { int32_t type, byteSize, deltaFrames, flags; char data[16]; } VstEvent;
typedef struct {
    int32_t type, byteSize, deltaFrames, flags, noteLength, noteOffset;
    unsigned char midiData[4];
    char detune, noteOffVelocity, reserved1, reserved2;
} VstMidiEvent;
typedef struct { int32_t numEvents; intptr_t reserved; VstEvent *events[2]; } VstEvents;
enum { kVstMidiType = 1 };

enum {
    effOpen = 0, effClose = 1, effGetParamLabel = 6, effGetParamDisplay = 7, effGetParamName = 8,
    effSetSampleRate = 10, effSetBlockSize = 11, effMainsChanged = 12, effGetChunk = 23,
    effSetChunk = 24, effProcessEvents = 25, effCanBeAutomated = 26, effGetPlugCategory = 35,
    effGetEffectName = 45, effGetVendorString = 47, effGetProductString = 48,
    effGetVendorVersion = 49, effCanDo = 51, effGetVstVersion = 58,
};
enum { audioMasterAutomate = 0, audioMasterGetTime = 7, audioMasterUpdateDisplay = 42 };
enum { kVstTransportPlaying = 1 << 1, kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10, kVstBarsValid = 1 << 11,
       kVstCyclePosValid = 1 << 12, kVstTimeSigValid = 1 << 13 };
enum { effFlagsCanReplacing = 1 << 4, effFlagsProgramChunks = 1 << 5, effFlagsIsSynth = 1 << 8 };

/* ---- identity ----------------------------------------------------------------------------- */
#define PLUG_NAME "Frank"
#define PLUG_VENDOR "Sample Found"
#define PLUG_UID 0x5346476e /* 'SFGn' */
#define PLUG_VERSION 10700  /* 1.7.0: major x 10000 + minor x 100 + patch */

/* ---- parameters: the VST index is the position, so never reorder, only append ---------------
 * Saved projects store values by index, and Q-Links follow the same order. vst/params.json
 * mirrors this list for the page tools. */
enum { P_GROOVE, P_FEEL, P_TAKE0 = 2, P_DENS0 = 6, P_MUTE0 = 10, NPARAMS = 14 };
static const char *const PARAM_NAME[NPARAMS] = {
    "Groove", "Feel",
    "Kick Take", "Snare Take", "Hats Take", "Ghosts Take",
    "Kick Density", "Snare Density", "Hats Density", "Ghosts Density",
    "Kick Mute", "Snare Mute", "Hats Mute", "Ghosts Mute",
};

/* The four drums the per-drum controls act on, as Generate's pads. Hats is whatever keeps time:
 * both hi-hats, and on a ride groove the ride and the pedal hat with them, because a ride set's
 * hi-hats are nearly empty and its takes would be silent without them. Ghosts is the ghost kick and
 * ghost snare. A drum only ever touches the pads the groove's set writes (drum_pads). */
#define NDRUM 4
#define DRUM_MAXPADS 4
static const int DRUM_PADS[NDRUM][DRUM_MAXPADS] = {{4, -1, -1, -1}, {5, -1, -1, -1}, {6, 7, 11, 2}, {0, 8, -1, -1}};

/* ---- the lanes: display values the plugin sets itself, since 1.1.2 ---------------------------
 * The page's groove screen (since 1.2; 1.1.2 tried them on a test tab first) draws each drum's
 * two bars as a lane of 32 steps, and a page can only show what a parameter holds. So each drum's
 * lane is sixteen parameters, one for each pair of steps, appended after the controls, which keeps
 * every saved project's indices and the state chunk unchanged. A step's level is 0 to 3 (rest,
 * soft, medium, loud), so a pair picks one of 4^2 = 16 filmstrip frames, frame = l0*4 + l1, sent
 * as the middle of that frame's share as Render's class bands are. Pairs rather than beats for
 * memory: at 1.1.2's test size a beat would have needed 256 frames, about 54 MB of decoded images
 * for four lanes, where pairs needed about 2 MB. They are not automatable and not in the chunk; a
 * value MPC writes back is ignored and answered with the plugin's own. A lane shows what the
 * groove holds, mute or not: the mute buttons already say what is silent. */
#define LANE_PAIRS 16
#define NLANE (NDRUM * LANE_PAIRS)
#define LANE_FRAMES 16
#define P_LANE0 NPARAMS
#define NHOST (NPARAMS + NLANE)
static const char *const LANE_DRUM[NDRUM] = {"Kick", "Snare", "Hats", "Ghosts"};
/* Generate's velocities run 1 to 100. In these cuts ghost notes sit
 * at the bottom, accents at the top. */
static int lane_level(int vel) { return vel <= 0 ? 0 : vel <= 40 ? 1 : vel <= 75 ? 2 : 3; }

/* Take: 0 is the groove's own part, 1 to TAKES - 1 are new takes of that drum, each written by
 * Generate's engine against the groove's ORIGINAL other drums, so picking a kick take never
 * changes a snare take. Twenty takes in even zones, settled 2026-09-27: 99 positions were
 * too fine to step through on a Q-Link, and nothing justified that many. Measured across all 100
 * grooves, the 99 raw takes were almost all unique for Kick and Hats, 95 for Snare and 79 for
 * Ghosts, whose raw takes were silent 18 percent of the time. So take k is the k-th candidate
 * that has hits and differs from the Original and from every earlier take: the worst groove and drum
 * need 39 candidates to find 20, measured over all 400, well inside TAKE_SEARCH. */
#define TAKES 21
#define TAKE_SEARCH 400

/* Density: seven equal zones, settled 2026-09-27 on the same even-spacing reasoning as
 * Feel. It thins or fills the drum's own pattern rather than rolling it again: rolling with other
 * odds would also move every drum conditioned on it, where thinning keeps the groove recognizable
 * and one drum's density never touches another's. */
#define NDENS 7
#define DENS_PLAYED 3
static const char *const DENS_WORD[NDENS] = {"Sparsest", "Sparser", "Sparse", "As played", "Busy", "Busier", "Busiest"};
static const float DENS_KEEP[NDENS] = {0.25f, 0.5f, 0.75f, 1, 1, 1, 1};   /* share of hits kept */
static const float DENS_ADD[NDENS] = {0, 0, 0, 0, 0.25f, 0.5f, 1};        /* hits added, per hit there */

/* How many grooves the Groove slider holds. Each is fixed by its number, and never shrink this
 * after a project has been saved on a groove above the new count. Measured on the One+: a click
 * of a Q-Link or the main knob moves a plugin parameter by exactly 0.01, and 100 grooves sit
 * 1/99 apart, so one click is one groove. */
#define GROOVES 100

/* Feel is Generate's five stops, each a percent of the library's natural timing spread, laid
 * out as five equal zones around the dial: settled 2026-09-27, after 0.4 made Feel a
 * continuous 0 to 125 percent whose named ranges were uneven on the dial (Mechanical took only
 * the first tenth). The knob itself is never snapped to a zone; see setParameter. */
static const char *const FEEL_WORD[] = {"Mechanical", "Rigid", "Loose", "Sloppy", "Drunk"};
static const int FEEL_AMT[] = {0, 22, 50, 80, 125};
#define NFEEL 5
#define FEEL_MAX 125

/* ---- Generate's pad layout ------------------------------------------------------------------
 * A set writes the pads in its `order`: kick, snare, closed hat, open hat, ghost kick, ghost
 * snare, then the ride and the pedal hat where that style keeps time on them. */
#define KICK_PAD 4
/* Akai's chromatic pad note map, pads A01..A16: pad A01 is note 36 and each pad after it one
 * higher, which is what Assemble writes into every program since its 1.1 and what drum pattern
 * files assume, Generate's .mpcpattern export included. */
static const uint8_t PAD_NOTE[16] = {36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51};

#define MIDI_CHANNEL 1
#define STEPS 32                 /* two bars of 16ths */
#define STEP_TICKS 240.0
#define TICKS_PER_QUARTER 960.0
#define LOOP_PPQ 8.0             /* two bars of 4/4, in quarter notes */
#define GATE_PPQ 0.125           /* a hit lasts half a 16th */
#define MAX_EVENTS (16 * STEPS)
#define MAX_HELD 64

/* ---- punch-in effects, since 1.3 ----------------------------------------------------------------
 * Pads pressed on Generate's own track change the drum hits while they are held, and only the drum
 * hits (settled 2026-11-12, from a mockup whose rules this follows one for one). Roll's three styles,
 * Fill's three and Half-time are the FM-1 version's. A pad's effect starts on the 16th after its press and stops on the 16th after
 * its release, and plays for at least one 16th, so a quick tap is never lost
 * (the mockup let a tap inside one 16th play nothing). Hold on A01 latches, as the FM-1's #1:
 * an effect pressed while Hold is down stays on, pressing it again turns it off, and Hold tapped alone
 * clears every latch. Roll and Flam play on top of anything; of Fill, Strip, Half-time and the
 * Repeats the newest pressed wins; Drop and Cut go last. A muted drum stays silent through all of it.
 *
 * Everything is decided a 32nd at a time. A hit belongs to the 32nd nearest it, so a downbeat Feel
 * plays early is still a downbeat, and what a 32nd plays is worked out up to LEAD_PPQ ahead, then
 * worked out again if a press or release lands on or before it. */
enum { FX_ROLL_SNARE, FX_ROLL_SPEED, FX_ROLL_KICK, FX_FLAM, FX_FILL_ALL, FX_FILL_NOHATS, FX_FILL_HATS,
       FX_STRIP, FX_HALF, FX_REP4, FX_REP8, FX_DROP, FX_CUT, NFX };
#define FX_FREE (-1)
#define FX_HOLD (-2)
/* The MPC's pads, A01 first: A13 to A16 the three Rolls and Flam; A09 to A12 the three Fills and
 * Strip; A05 to A07 Half-time and the two Repeats; A01 Hold, A02 Drop, A03 Cut. A04 and A08 are free
 * (the Repeats moved left a pad when Double-time went). */
static const int PAD_FX[16] = {FX_HOLD, FX_DROP, FX_CUT, FX_FREE, FX_HALF, FX_REP4, FX_REP8, FX_FREE,
                               FX_FILL_ALL, FX_FILL_NOHATS, FX_FILL_HATS, FX_STRIP,
                               FX_ROLL_SNARE, FX_ROLL_SPEED, FX_ROLL_KICK, FX_FLAM};
/* What the screen's corner calls each one, and what the README's table calls it. */
static const char *const FX_NAME[NFX] = {
    "Roll, snare 16ths", "Roll, speeding up", "Roll, kick 16ths", "Flam", "Fill, every drum", "Fill, all but hats",
    "Fill, hats alone", "Strip", "Half-time", "Repeat 1/4", "Repeat 1/8", "Drop", "Cut"};
#define FX_IS_BASE(k) ((k) >= FX_FILL_ALL && (k) <= FX_REP8)
/* The lists the effects play from: the groove as it plays, Fill's three, Strip and Half-time. */
enum { V_PLAIN, V_FILL_ALL, V_FILL_NOHATS, V_FILL_HATS, V_STRIP, V_HALF, NVAR };
#define SLOT 0.125               /* a 32nd, in quarter notes */
#define SLOTS 64                 /* a loop's 32nds */
#define HALF_SLOT (SLOT / 2)
#define GRID_PPQ 0.25            /* presses and releases land on 16ths */
#define LEAD_PPQ 0.25            /* a 32nd is worked out this far ahead: covers Feel's early hits and Flam's lead */
#define FLAM_S 0.025             /* Flam's grace hit, this far ahead of its snare at FLAM_VEL of its velocity */
#define FLAM_VEL 0.45
#define SNARE_PAD 5
#define GHOST_KICK_PAD 0
#define P_FX NHOST               /* the screen's corner: what is on, a display value the plugin sets, like a lane */
/* What the page draws from the controls, since 1.6: display values the plugin sets, like a lane, and
 * appended after the corner so no earlier index moves. Frank's four limbs, one a drum: the take that
 * is sewn on, or the same one dimmed when the drum is muted. His face, by Feel. The four batteries, by
 * Density. The controls' own positions could pick these pictures, but where one zone ends and the
 * next begins is ours to say and not MPC's, and a limb has to change on the same click as its Take. */
#define P_SHOW0 (P_FX + 1)
#define NSHOW (NDRUM + 1 + NDRUM)
#define SHOW_FACE NDRUM
#define SHOW_BATT (NDRUM + 1)
/* Since 1.7, more controls, appended after the pictures so no earlier index moves. Timing is a knob: every
 * drum but the kick moves by the same milliseconds, -40 to +40, at any tempo, and 0 is the middle of its travel, so a
 * project saved before it opens with none. The other three are taps: 10 grooves back, 10 on, and Jolt, which
 * picks any groove but the one playing. A tap acts on 0.5 or more and is put back to 0 at once. */
#define P_TIMING (P_SHOW0 + NSHOW)
#define P_BACK10 (P_TIMING + 1)
#define P_ON10 (P_TIMING + 2)
#define P_JOLT (P_TIMING + 3)
#define NMORE 4
#define NALL (P_TIMING + NMORE)
static const char *const MORE_NAME[NMORE] = {"Timing", "Back 10", "On 10", "Jolt"};
#define TIMING_MS 40
#define TIMING_ZONES (2 * TIMING_MS + 1)
#define MAX_IN 64
#define MAX_PEND 512
#define MAX_SLOT_HITS 80
/* The pads' notes on a plugin track, as Render reads them (measured on an MPC One+):
 * C major upward from a C, A01 on the C, each pad bank two octaves above the last: 24, 48, 72 and 96 on
 * MPC OS 3.11.0 (Pad Perform's C0, C2, C4 and C6). */
#define LAYOUT_SPAN 24
static const int8_t WHITE_DEGREE[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
/* Render's echo guard. MPC can route Generate MIDI Out into the selected track, and with the pads
 * on C major from 24 a kick on note 40 reads as A10, so Generate could punch in Fill on itself. A note
 * that comes in within ECHO_MS of Generate sending that same note at the same velocity is taken as
 * its own echo and dropped, with the velocity 0 note-off that follows it; the pads release at 64. */
#define ECHO_MS 60

typedef struct { uint8_t vel[16][STEPS]; char name[32]; } groove_t;   /* vel 0 = rest, else 1..100 */
typedef struct { double ppq; uint8_t pad, note, vel; } event_t;
typedef struct { int n; event_t ev[MAX_EVENTS]; } events_t;
typedef struct { uint8_t note; double off; } held_t;
typedef struct { double d; uint8_t pad, note, vel; } sev_t;              /* a hit by its 32nd, d off it */
typedef struct { int first[SLOTS + 1]; sev_t ev[MAX_EVENTS]; } slotted_t;
typedef struct { slotted_t v[NVAR]; uint8_t silent[16]; int timing; } lists_t;   /* silent: a muted drum's pads; timing: ms */
typedef struct { double t; uint8_t pad, note, vel, grace; } hit_t;       /* grace: Flam's, ahead of its snare */
typedef struct { double t, slot; uint8_t pad, note, vel, grace; } pend_t;
/* An effect's times are on the clock (song position plus clk_off), which keeps running across a
 * sequence's loop, so a pad held through the loop point keeps playing. src is where it started in
 * the groove's loop, for the Repeats. */
typedef struct { double start, end, src; uint32_t seq; char on, latched, consumed; } fx_t;

/* What effGetChunk saves. MPC restores projects through the knobs instead (see setParameter), and
 * every sound this plugin makes follows from the knob positions, so version 4 (0.6.0) is simply
 * those positions. Version 3 (0.4.0 to 0.5.0) stored the groove and a Feel percent, and version 2
 * (0.2.0 to 0.3.1) the groove and a Feel stop; both are still read. Version 1 (0.1.0, a whole
 * grid) is not. Since 1.7 Timing sits after version 4's positions, where an older Frank doesn't look and a
 * shorter chunk means none. */
#define STATE_MAGIC "SFGn"
#define STATE_VERSION 4
typedef struct {
    char magic[4];
    uint8_t version, reserved[3];
    float raw[NPARAMS];
    float timing;                    /* since 1.7 */
} state_t;
#define STATE_V4_SIZE offsetof(state_t, timing)
typedef struct {
    char magic[4];
    uint8_t version, feel;   /* feel: percent in version 3, a stop index in version 2 */
    uint16_t groove;
} state_v3_t;

typedef struct {
    int index, take[NDRUM], dens[NDRUM], mute[NDRUM];
    float drums[NPARAMS];
    int64_t at;                      /* ms, 0 = nothing to go back to */
    char reset;                      /* the end counted as a new groove and put the drums back */
} back_t;

enum { MAX_KEPT = 16 };
#define HAIR_PPQ 0.0005   /* half of MPC's own step, 1/960 of a beat */
#define REST_PPQ 0.0012   /* a little over one of them: Play begins on its bar, or 0.0004 from where it stopped */

typedef struct {
    AEffect fx;
    audioMasterCallback master;
    /* message side: owns the groove */
    groove_t groove;                           /* groove number `index` as Generate writes it */
    groove_t taken;                            /* after the takes, before the densities */
    groove_t play;                             /* after the takes and densities: what plays */
    int index, set, stop, feel, nlog;          /* set: GEN_SETS entry the groove came from; stop: Feel zone 0..4; feel: its percent */
    int take[NDRUM], dens[NDRUM], mute[NDRUM];
    float raw[NPARAMS];                        /* the knob positions exactly as MPC last set them */
    char seen[NPARAMS];                        /* a control has had its first value (the restore) */
    uint32_t rng;
    state_t chunk;
    /* handoff to the audio side */
    pthread_mutex_t lock;
    pthread_mutex_t edit;            /* one control change at a time, whichever thread MPC sends it on */
    back_t back;                     /* what Groove's last sudden end replaced (see setParameter) */
    int64_t opening;                 /* until when an exact end on Groove may be the project's own value (see go_back) */
    lists_t pending;
    int have_pending;
    /* audio side */
    lists_t live;
    held_t held[MAX_HELD];
    int nheld, playing;
    double next_ppq;
    /* a start that may be the MPC counting in (count_in): the bar it named at the press, and the beats since */
    int waiting, nkept;
    double wait_bar, wait_for, waited, wait_next, rest_ppq;
    double began;                    /* where playing started, and the blocks since, to two */
    int nblock;
    struct { uint8_t note, pad; } kept[MAX_KEPT];   /* pads pressed during the count and still held */
    float sr;
    /* raised on the message side, delivered from processReplacing, so the host is never
     * re-entered from inside its own call to us */
    volatile char need_display;
    volatile char report[NPARAMS];   /* tell MPC a knob's real value after ignoring a touch */
    float lane_raw[NLANE];           /* the lanes' values, the plugin's own (lanes_update) */
    volatile char lane_report[NLANE];
    float show_raw[NSHOW];           /* the limbs, the face and the batteries (show_update) */
    volatile char show_report[NSHOW];
    int timing;                      /* ms, every drum but the kick */
    float more_raw[NMORE];           /* Timing's position as MPC last set it; the taps' always 0 */
    char timing_seen;
    volatile char more_report[NMORE];
    uint32_t dice;                   /* Jolt's own, so it never touches what a groove's number writes */
    /* punch-ins, all on the audio side but fx_code, which the message side reads for the screen */
    fx_t pfx[NFX];
    char hold_down, hold_used;
    uint32_t seq;
    double clk_off, next_slot;
    /* Timing: where playing began, the last turn of Timing or press, and the last 32nd each pad was heard
     * for; once: Timing was on, so a 32nd already heard isn't played again */
    double started, turned, heard[16];
    char once;
    pend_t pend[MAX_PEND];
    int npend;
    struct { int32_t delta; uint8_t st, note, vel; } in[MAX_IN];
    int nin;
    uint8_t pressed[128];            /* the pad a held note pressed, 255 for none */
    int pad_base;                    /* the pads' two-octave block, as Render reads it; -1 before any pad */
    uint64_t now;                    /* samples, at this block's start */
    uint8_t echo_on[128], echo_off[128], echo_vel[128];
    uint64_t echo_until[128];
    int fx_shown, npadlog;
    volatile int fx_code;            /* what is on: mask * 16 + newest base effect + 1 */
    float fx_raw;
    volatile char fx_report;
    int port;
    /* transport notes from the audio side, written to the log from the message side, since a
     * file write has no place on an audio thread */
    struct { int kind; double a, b; } tlog[32];
    unsigned tlog_w, tlog_r;
} gen_t;

enum { T_START, T_JUMP, T_STOP, T_PAD, T_WAIT };

/* ---- diagnostics: rare events only, never per block ------------------------------------ */
#define LOG_PATH "/tmp/generate-vst.log"
#define LOG_MAX (1024 * 1024)   /* since 1.6.1: every play, stop, jump and early pad press writes a line */
static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...) {
#ifdef HOST_TEST
    (void)fmt;
#else
    static FILE *g_log;
    if (!g_log) g_log = fopen(LOG_PATH, "a");
    if (g_log && ftell(g_log) > LOG_MAX) { if (ftruncate(fileno(g_log), 0)) { } fseek(g_log, 0, SEEK_END); }   /* full: start over */
    if (!g_log) return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    fprintf(g_log, "%ld.%03ld ", (long)ts.tv_sec, ts.tv_nsec / 1000000);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
#endif
}

/* Single producer (audio), single consumer (message side); a full ring drops the note. */
static void tnote(gen_t *g, int kind, double a, double b) {
    unsigned w = g->tlog_w;
    if (w - __atomic_load_n(&g->tlog_r, __ATOMIC_ACQUIRE) >= 32) return;
    g->tlog[w % 32].kind = kind;
    g->tlog[w % 32].a = a;
    g->tlog[w % 32].b = b;
    __atomic_store_n(&g->tlog_w, w + 1, __ATOMIC_RELEASE);
}
static void tflush(gen_t *g) {
    unsigned r = g->tlog_r, w = __atomic_load_n(&g->tlog_w, __ATOMIC_ACQUIRE);
    for (; r != w; r++) {
        int k = g->tlog[r % 32].kind;
        double a = g->tlog[r % 32].a, b = g->tlog[r % 32].b;
        if (k == T_START) logf_("play from ppq %.4f at %.2f bpm", a, b);
        else if (k == T_JUMP) logf_("jump from ppq %.4f to %.4f", a, b);
        else if (k == T_WAIT) logf_("waiting: position %.4f, bar %.4f", a, b);
        else if (k == T_PAD) logf_("pad note %d = A%02d", (int)a, (int)b + 1);
        else logf_("stop at ppq %.4f", a);
    }
    __atomic_store_n(&g->tlog_r, r, __ATOMIC_RELEASE);
}

/* ---- MIDI out --------------------------------------------------------------------------------
 * One ALSA client for every instance, one port per instance: the first is "MIDI Out", later
 * ones "MIDI Out 2" and up, so two instances never share a name on MPC's input list. */
#ifdef HOST_TEST
typedef struct { double ppq; int on, ch, note, vel; } sent_t;
static sent_t g_sent[1 << 16];
static int g_nsent;
static double g_send_ppq;
__attribute__((visibility("default"))) int gen_test_sent(const sent_t **out) { *out = g_sent; return g_nsent; }
__attribute__((visibility("default"))) void gen_test_clear(void) { g_nsent = 0; }
static int port_open(void) { return 0; }
static void port_close(int port) { (void)port; }
static void port_send(int port, int on, int note, int vel) {
    (void)port;
    if (g_nsent < (int)(sizeof g_sent / sizeof g_sent[0]))
        g_sent[g_nsent++] = (sent_t){g_send_ppq, on, MIDI_CHANNEL, note, vel};
}
#else
/* ALSA is opened with dlopen rather than linked, since 1.1.1. MPC OS 3.10.1's official route
 * expects a plugin to need nothing beyond libc, libm, libpthread and libdl, and a unit without the
 * library or the sequencer should still load Generate and log why it sends nothing, rather than
 * refuse to load it. Every snd_seq_ev_* helper used below is a header macro, so these seven are
 * the only symbols needed. __typeof__ takes each type from the header without referencing it. */
static struct {
    __typeof__(&snd_seq_open) open;
    __typeof__(&snd_seq_close) close;
    __typeof__(&snd_seq_set_client_name) set_client_name;
    __typeof__(&snd_seq_create_simple_port) create_simple_port;
    __typeof__(&snd_seq_delete_simple_port) delete_simple_port;
    __typeof__(&snd_seq_client_id) client_id;
    __typeof__(&snd_seq_event_output_direct) event_output_direct;
} g_alsa;
static int g_alsa_state;   /* 0 = not tried, 1 = loaded, -1 = unavailable (tried once) */

static int alsa_load(void) {   /* called with g_seq_lock held */
    if (g_alsa_state) return g_alsa_state > 0;
    void *h = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!h) { logf_("no MIDI out: %s", dlerror()); g_alsa_state = -1; return 0; }
#define SYM(field, name) \
    if (!(*(void **)&g_alsa.field = dlsym(h, name))) { logf_("no MIDI out: %s missing", name); g_alsa_state = -1; return 0; }
    SYM(open, "snd_seq_open")
    SYM(close, "snd_seq_close")
    SYM(set_client_name, "snd_seq_set_client_name")
    SYM(create_simple_port, "snd_seq_create_simple_port")
    SYM(delete_simple_port, "snd_seq_delete_simple_port")
    SYM(client_id, "snd_seq_client_id")
    SYM(event_output_direct, "snd_seq_event_output_direct")
#undef SYM
    g_alsa_state = 1;   /* the handle stays open: the port outlives any one instance */
    return 1;
}

static pthread_mutex_t g_seq_lock = PTHREAD_MUTEX_INITIALIZER;
static snd_seq_t *g_seq;
static int g_seq_users;
static int g_slot_port[16];   /* ALSA port per name slot, -1 = free */

static int port_open(void) {
    int port = -1;
    pthread_mutex_lock(&g_seq_lock);
    if (!g_seq && alsa_load()) {
        for (int i = 0; i < 16; i++) g_slot_port[i] = -1;
        if (g_alsa.open(&g_seq, "default", SND_SEQ_OPEN_OUTPUT, 0) < 0) {
            g_seq = NULL;
            logf_("snd_seq_open failed: no MIDI out");
        } else {
            g_alsa.set_client_name(g_seq, "Frank");
        }
    }
    if (g_seq) {
        for (int s = 0; s < 16 && port < 0; s++) {
            if (g_slot_port[s] >= 0) continue;
            char name[24];
            if (s) snprintf(name, sizeof name, "MIDI Out %d", s + 1);
            else snprintf(name, sizeof name, "MIDI Out");
            port = g_alsa.create_simple_port(g_seq, name, SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
            if (port >= 0) {
                g_slot_port[s] = port;
                g_seq_users++;
                logf_("client %d port %d \"%s\"", g_alsa.client_id(g_seq), port, name);
            }
        }
    }
    pthread_mutex_unlock(&g_seq_lock);
    return port;
}

static void port_close(int port) {
    if (port < 0) return;
    pthread_mutex_lock(&g_seq_lock);
    if (g_seq) {
        g_alsa.delete_simple_port(g_seq, port);
        for (int s = 0; s < 16; s++)
            if (g_slot_port[s] == port) g_slot_port[s] = -1;
        if (--g_seq_users <= 0) {
            g_alsa.close(g_seq);
            g_seq = NULL;
            g_seq_users = 0;
        }
    }
    pthread_mutex_unlock(&g_seq_lock);
}

static void port_send(int port, int on, int note, int vel) {
    if (port < 0 || !g_seq) return;
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, port);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    if (on) snd_seq_ev_set_noteon(&ev, MIDI_CHANNEL - 1, note, vel);
    else snd_seq_ev_set_noteoff(&ev, MIDI_CHANNEL - 1, note, 0);
    g_alsa.event_output_direct(g_seq, &ev);
}
#endif

/* ---- Generate's engine, ported ------------------------------------------------------------ */
static uint32_t rng_next(gen_t *g) {
    uint32_t x = g->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return g->rng = x;
}
static double rand01(gen_t *g) { return (rng_next(g) >> 8) * (1.0 / 16777216.0); }

/* Generate's genNoise: a fixed per-hit jitter, so the same groove keeps the same feel. */
static double gen_noise(int i, int s) {
    double x = sin(i * 374761.0 + s * 668265.0 + 9.13) * 43758.5453;
    return (x - floor(x)) * 2.0 - 1.0;
}

static int pad_has_hits(const groove_t *gr, int pad) {
    for (int s = 0; s < STEPS; s++)
        if (gr->vel[pad][s]) return 1;
    return 0;
}

/* Generate's genPadRow: one pad's row in gr from set S, conditioned on gr's pads flagged in ctx. */
static void gen_pad_row(gen_t *g, groove_t *gr, int idx, const int ctx[16], const genset_t *S) {
    uint8_t row[STEPS] = {0};
    for (int s = 0; s < STEPS; s++) {
        double p = S->base[idx][s];
        for (int b = 0; b < 16; b++)
            if (b != idx && ctx[b] && gr->vel[b][s]) p *= S->lift[idx][b];
        if (p < 0) p = 0;
        if (p > 1) p = 1;
        if (rand01(g) < p) {
            double v = S->vel[idx][s] > 0 ? S->vel[idx][s] : 0.7;
            v += rand01(g) * 0.16 - 0.08;
            if (v < 0.1) v = 0.1;
            if (v > 1) v = 1;
            row[s] = (uint8_t)lround(v * 100);
        }
    }
    memcpy(gr->vel[idx], row, sizeof row);
}

static void random_name(gen_t *g, char *out, size_t len) {
    snprintf(out, len, "%s_%s", NAME_ADJ[rng_next(g) % NAME_ADJ_N], NAME_NOUN[rng_next(g) % NAME_NOUN_N]);
}

/* Generate's pickSet: a style evenly, so funk's many performances do not crowd out soul's few,
 * then that style's hats or ride set by how many performances each was measured from. */
static int pick_set(gen_t *g) {
    int st = (int)(rand01(g) * GEN_STYLES_N), total = 0, last = 0;
    if (st >= GEN_STYLES_N) st = GEN_STYLES_N - 1;
    for (int i = 0; i < GEN_SETS_N; i++)
        if (GEN_SETS[i].style == st) total += GEN_SETS[i].n;
    double r = rand01(g) * total;
    for (int i = 0; i < GEN_SETS_N; i++) {
        if (GEN_SETS[i].style != st) continue;
        last = i;
        r -= GEN_SETS[i].n;
        if (r < 0) return i;
    }
    return last;
}

/* Generate's generateGroove: the whole groove from one set, its pads in its order, each seeing
 * the ones already placed. */
static void generate_groove(gen_t *g) {
    const genset_t *S = &GEN_SETS[g->set];
    int ctx[16] = {0};
    for (int b = 0; b < 16; b++) {
        int writes = 0;
        for (int k = 0; k < S->order_n; k++) writes |= S->order[k] == b;
        ctx[b] = !writes && pad_has_hits(&g->groove, b);
    }
    for (int k = 0; k < S->order_n; k++) {
        gen_pad_row(g, &g->groove, S->order[k], ctx, S);
        ctx[S->order[k]] = 1;
    }
    random_name(g, g->groove.name, sizeof g->groove.name);
}

/* Groove number n, always the same beat: the set and the generator both run from a seed derived
 * from n alone. Changing the statistics, the set choice, the generator or this hash renumbers
 * every groove, which is the one thing that would make a saved project come back on a different
 * beat; 0.8.0 did exactly that, on purpose, moving to the Groove MIDI Dataset. */
static void load_groove(gen_t *g, int index) {
    uint32_t x = (uint32_t)(index + 1) * 0x9e3779b1u ^ 0x5346476eu;
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    g->rng = x ? x : 1;
    g->set = pick_set(g);
    memset(&g->groove, 0, sizeof g->groove);
    generate_groove(g);
    g->index = index;
}

static uint32_t mix32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x ? x : 1;
}

/* The drum's pads that the groove's set writes, in the order it writes them. */
static int drum_pads(const gen_t *g, int drum, int out[DRUM_MAXPADS]) {
    const genset_t *S = &GEN_SETS[g->set];
    int n = 0;
    for (int k = 0; k < S->order_n; k++)
        for (int j = 0; j < DRUM_MAXPADS; j++)
            if (DRUM_PADS[drum][j] == S->order[k]) out[n++] = S->order[k];
    return n;
}

/* A take: the drum's pads written again from a seed of groove, drum and take alone, against the
 * groove's original other drums, each pad seeing the ones already rewritten, as Generate does. */
static void write_candidate(gen_t *g, int drum, int seed, uint8_t out[DRUM_MAXPADS][STEPS]) {
    groove_t t = g->groove;
    int pads[DRUM_MAXPADS], np = drum_pads(g, drum, pads), ctx[16];
    for (int k = 0; k < np; k++) memset(t.vel[pads[k]], 0, STEPS);
    for (int b = 0; b < 16; b++) ctx[b] = pad_has_hits(&t, b);
    g->rng = mix32((uint32_t)(g->index + 1) * 0x9e3779b1u ^ (uint32_t)(drum + 1) * 0x85ebca6bu ^
                   (uint32_t)seed * 0xc2b2ae35u ^ 0x5346476eu);
    memset(out, 0, DRUM_MAXPADS * STEPS);
    for (int k = 0; k < np; k++) {
        gen_pad_row(g, &t, pads[k], ctx, &GEN_SETS[g->set]);
        ctx[pads[k]] = 1;
        memcpy(out[k], t.vel[pads[k]], STEPS);
    }
}

/* Take `take` of a drum: the take-th candidate that has hits and differs from the Original and
 * from every take before it, so every take is audible and new. */
static void apply_take(gen_t *g, int drum, int take) {
    uint8_t orig[DRUM_MAXPADS][STEPS] = {{0}}, cand[DRUM_MAXPADS][STEPS], kept[TAKES][DRUM_MAXPADS][STEPS];
    int pads[DRUM_MAXPADS], np = drum_pads(g, drum, pads);
    for (int k = 0; k < np; k++) memcpy(orig[k], g->groove.vel[pads[k]], STEPS);
    int found = 0;
    for (int seed = 1; seed <= TAKE_SEARCH && found < take; seed++) {
        write_candidate(g, drum, seed, cand);
        int any = 0;
        for (int k = 0; k < np; k++) for (int s = 0; s < STEPS; s++) any |= cand[k][s];
        if (!any || !memcmp(cand, orig, sizeof cand)) continue;
        int dup = 0;
        for (int f = 0; f < found && !dup; f++) dup = !memcmp(cand, kept[f], sizeof cand);
        if (dup) continue;
        memcpy(kept[found++], cand, sizeof cand);
    }
    if (!found) return;   /* never measured to happen; the Original stays */
    for (int k = 0; k < np; k++) memcpy(g->play.vel[pads[k]], kept[found - 1][k], STEPS);
}

/* Density: thin by dropping the drum's least typical hits first, or fill by adding hits where the
 * library says the drum most often plays, never two of its pads on one step. No randomness, so a
 * zone always gives the same pattern. */
static void apply_density(gen_t *g, int drum, int zone) {
    const genset_t *S = &GEN_SETS[g->set];
    struct { int pad, step; float score; } c[DRUM_MAXPADS * STEPS];
    int pads[DRUM_MAXPADS], np = drum_pads(g, drum, pads), n = 0, hits = 0;
    for (int k = 0; k < np; k++)
        for (int s = 0; s < STEPS; s++) hits += g->play.vel[pads[k]][s] > 0;
    if (zone < DENS_PLAYED) {
        int keep = (int)ceilf(hits * DENS_KEEP[zone]);
        for (int k = 0; k < np; k++) {
            int p = pads[k];
            for (int s = 0; s < STEPS; s++)
                if (g->play.vel[p][s]) { c[n].pad = p; c[n].step = s; c[n].score = S->base[p][s]; n++; }
        }
        while (n > keep) {   /* drop the weakest, the later step on a tie */
            int w = 0;
            for (int i = 1; i < n; i++)
                if (c[i].score < c[w].score || (c[i].score == c[w].score && c[i].step > c[w].step)) w = i;
            g->play.vel[c[w].pad][c[w].step] = 0;
            c[w] = c[--n];
        }
    } else if (zone > DENS_PLAYED) {
        int add = (int)ceilf((hits > 2 ? hits : 2) * DENS_ADD[zone]);
        for (int s = 0; s < STEPS; s++) {
            int taken = 0;
            for (int k = 0; k < np; k++) taken |= g->play.vel[pads[k]][s] > 0;
            if (taken) continue;
            for (int k = 0; k < np; k++) {
                int p = pads[k];
                if (S->base[p][s] > 0) { c[n].pad = p; c[n].step = s; c[n].score = S->base[p][s]; n++; }
            }
        }
        for (int a = 0; a < add && n > 0; a++) {   /* the strongest, the earlier step on a tie */
            int w = 0;
            for (int i = 1; i < n; i++)
                if (c[i].score > c[w].score || (c[i].score == c[w].score && c[i].step < c[w].step)) w = i;
            int p = c[w].pad, s = c[w].step;
            double v = S->vel[p][s] > 0 ? S->vel[p][s] : 0.7;
            g->play.vel[p][s] = (uint8_t)lround(v * 100);
            for (int i = 0; i < n;)   /* one pad of a drum per step */
                if (c[i].step == s) c[i] = c[--n];
                else i++;
        }
    }
}

/* What plays: the groove, each drum's take, then each drum's density. */
static void build_play(gen_t *g) {
    g->play = g->groove;
    for (int d = 0; d < NDRUM; d++)
        if (g->take[d]) apply_take(g, d, g->take[d]);
    g->taken = g->play;
    for (int d = 0; d < NDRUM; d++)
        if (g->dens[d] != DENS_PLAYED) apply_density(g, d, g->dens[d]);
}

/* The playing groove with some drums' densities replaced (zone -1 keeps the drum's own), for Fill
 * and Strip: each drum from its take, as the knobs would give it. */
static void build_variant(gen_t *g, const int8_t zone[NDRUM], groove_t *out) {
    groove_t saved = g->play;
    g->play = g->taken;
    for (int d = 0; d < NDRUM; d++) {
        int z = zone[d] < 0 ? g->dens[d] : zone[d];
        if (z != DENS_PLAYED) apply_density(g, d, z);
    }
    *out = g->play;
    g->play = saved;
}

/* ---- groove -> events, and the handoff to the audio side ----------------------------------- */
static uint8_t vel_to_midi(int v) {
    long m = lround(v * 127.0 / 100.0);
    return (uint8_t)(m < 1 ? 1 : m > 127 ? 127 : m);
}

static int pad_muted(const int mute[NDRUM], int pad) {
    for (int d = 0; d < NDRUM; d++)
        if (mute[d]) for (int j = 0; j < DRUM_MAXPADS; j++) if (DRUM_PADS[d][j] == pad) return 1;
    return 0;
}

/* Generate's activeEvents: Feel moves each hit by its pad's measured timing spread, and by where
 * that pad sits against the kick in its set. The set's whole-band lean against the click is left
 * out, as the page leaves it out: the dataset's drummers ran about 10 ms ahead as a group, which a
 * loop cannot hear and which would only push every groove early. */
static void build_events(const groove_t *gr, const genset_t *S, int feel, const int mute[NDRUM], events_t *out) {
    double amt = feel / 100.0;
    out->n = 0;
    for (int pad = 0; pad < 16; pad++)
        for (int s = 0; s < STEPS; s++) {
            if (pad_muted(mute, pad)) break;
            int v = gr->vel[pad][s];
            if (!v) continue;
            double tick = s * STEP_TICKS;
            if (amt > 0) {
                tick += gen_noise(pad, s) * S->offstd[pad] * amt + (S->offmean[pad] - S->offmean[KICK_PAD]) * amt;
                if (tick < 0) tick = 0;
            }
            out->ev[out->n++] = (event_t){tick / TICKS_PER_QUARTER, (uint8_t)pad, PAD_NOTE[pad], vel_to_midi(v)};
        }
}

/* Message side: the lanes follow whatever plays, and only a changed beat is sent to MPC. */
static void lanes_update(gen_t *g) {
    for (int d = 0; d < NDRUM; d++)
        for (int q = 0; q < LANE_PAIRS; q++) {
            int f = 0;
            for (int k = 0; k < 2; k++) {
                int s = q * 2 + k, v = 0;
                for (int j = 0; j < DRUM_MAXPADS && DRUM_PADS[d][j] >= 0; j++)
                    if (g->play.vel[DRUM_PADS[d][j]][s] > v) v = g->play.vel[DRUM_PADS[d][j]][s];
                f = f * 4 + lane_level(v);
            }
            float val = (f + 0.5f) / LANE_FRAMES;
            int i = d * LANE_PAIRS + q;
            if (val != g->lane_raw[i]) { g->lane_raw[i] = val; g->lane_report[i] = 1; }
        }
}

/* Message side: the pictures that follow the controls. A value is the middle of its frame's share.
 * A limb comes from the take and the groove's number together, the OP-1 Field's rule (since 1.7): one of seven
 * kinds, and one or two stitches on a drum's second and third seven takes. One groove on, or ten, changes all four
 * limbs, and a groove's 21 takes still all look different. */
static const int LIMB_STEP[NDRUM] = {1, 3, 5, 2};
#define LIMB_KINDS 7
static void show_set(gen_t *g, int i, int frame, int frames) {
    float val = (frame + 0.5f) / frames;
    if (val != g->show_raw[i]) { g->show_raw[i] = val; g->show_report[i] = 1; }
}
static void show_update(gen_t *g) {
    for (int d = 0; d < NDRUM; d++) {
        int limb = g->take[d] / LIMB_KINDS * LIMB_KINDS + (g->take[d] + g->index * LIMB_STEP[d]) % LIMB_KINDS;
        show_set(g, d, limb + (g->mute[d] ? TAKES : 0), 2 * TAKES);
        show_set(g, SHOW_BATT + d, g->dens[d], NDENS);
    }
    show_set(g, SHOW_FACE, g->stop, NFEEL);
}

static int is_hat(int pad) {
    for (int j = 0; j < DRUM_MAXPADS; j++) if (DRUM_PADS[2][j] == pad) return 1;
    return 0;
}
static double wrap(double x, double m) { double r = fmod(x, m); return r < 0 ? r + m : r; }

/* A list by its 32nds: each hit goes to the 32nd nearest it, d being how far it sits off that 32nd. */
static void slot_list(const events_t *in, slotted_t *out) {
    int count[SLOTS] = {0}, at[SLOTS], slot[MAX_EVENTS];
    for (int k = 0; k < in->n; k++) {
        int j = (int)lround(in->ev[k].ppq / SLOT);
        slot[k] = j;
        count[((j % SLOTS) + SLOTS) % SLOTS]++;
    }
    out->first[0] = 0;
    for (int j = 0; j < SLOTS; j++) { out->first[j + 1] = out->first[j] + count[j]; at[j] = out->first[j]; }
    for (int k = 0; k < in->n; k++) {
        int j = ((slot[k] % SLOTS) + SLOTS) % SLOTS;
        out->ev[at[j]++] = (sev_t){in->ev[k].ppq - slot[k] * SLOT, in->ev[k].pad, in->ev[k].note, in->ev[k].vel};
    }
}

/* Half-time, the FM-1's: the hats keep time, and kick, snare and ghosts stretch each bar's first half
 * across the bar, so the snare on 2 lands on 3. A hit belongs to the bar of its nearest 32nd. */
static void half_time(const events_t *in, events_t *out) {
    out->n = 0;
    for (int k = 0; k < in->n; k++) {
        event_t e = in->ev[k];
        if (!is_hat(e.pad)) {
            double b = floor((e.ppq + HALF_SLOT) / 4) * 4, x = e.ppq - b;
            if (x >= 2 - HALF_SLOT) continue;
            e.ppq = wrap(b + 2 * x, LOOP_PPQ);
        }
        out->ev[out->n++] = e;
    }
}

static void publish(gen_t *g) {
    lanes_update(g);
    show_update(g);
    struct { events_t e, h; lists_t l; groove_t v; } *tmp = malloc(sizeof *tmp);
    if (!tmp) return;
    const genset_t *S = &GEN_SETS[g->set];
    build_events(&g->play, S, g->feel, g->mute, &tmp->e);
    slot_list(&tmp->e, &tmp->l.v[V_PLAIN]);
    half_time(&tmp->e, &tmp->h);
    slot_list(&tmp->h, &tmp->l.v[V_HALF]);
    /* Fill pushes its drums to Busiest, as the FM-1's Fill does; Strip takes every drum to Sparsest. */
    static const int8_t ZONE[4][NDRUM] = {{6, 6, 6, 6}, {6, 6, -1, 6}, {-1, -1, 6, -1}, {0, 0, 0, 0}};
    for (int k = 0; k < 4; k++) {
        build_variant(g, ZONE[k], &tmp->v);
        build_events(&tmp->v, S, g->feel, g->mute, &tmp->h);
        slot_list(&tmp->h, &tmp->l.v[V_FILL_ALL + k]);
    }
    for (int pad = 0; pad < 16; pad++) tmp->l.silent[pad] = (uint8_t)pad_muted(g->mute, pad);
    tmp->l.timing = g->timing;
    pthread_mutex_lock(&g->lock);
    memcpy(&g->pending, &tmp->l, sizeof tmp->l);
    __atomic_store_n(&g->have_pending, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g->lock);
    free(tmp);
    g->need_display = 1;
}

#ifdef HOST_TEST
/* What should sound: the playing groove with muted drums taken out. */
__attribute__((visibility("default"))) void gen_test_grid(AEffect *e, uint8_t out[16][STEPS]) {
    gen_t *g = e->object;
    memcpy(out, g->play.vel, sizeof g->play.vel);
    for (int pad = 0; pad < 16; pad++)
        if (pad_muted(g->mute, pad)) memset(out[pad], 0, STEPS);
}
__attribute__((visibility("default"))) void gen_test_base(AEffect *e, uint8_t out[16][STEPS]) {
    memcpy(out, ((gen_t *)e->object)->groove.vel, sizeof ((gen_t *)e->object)->groove.vel);
}
__attribute__((visibility("default"))) int gen_test_set(AEffect *e) { return ((gen_t *)e->object)->set; }
#endif

/* ---- parameters ---------------------------------------------------------------------------- */
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* The knobs report back exactly what MPC last set, not a snapped value. MPC steps its OWN running
 * value a click at a time (0.01 or 1/128 depending on the control, both measured on the One+)
 * rather than stepping the value this plugin reports, and 0.2 to 0.3.1 reported a snapped
 * position: the knob was drawn at the plugin's value while turning continued from MPC's, so the
 * bar jumped and never reached the end. What a position MEANS (a groove number, a Feel zone) is
 * worked out on this side and never pushed back into the knob.
 *
 * Touching a Q-Link on the One+ sends exactly 0 or exactly 1 for an instant and then the current
 * value again, measured 2026-09-27. A jump straight to either end from further away than a click
 * or two is that touch, not a turn, and is ignored; a turn or a scroll arrives a click at a time
 * and still reaches both ends. MPC keeps the false value as the knob's own unless told
 * otherwise, and then saves it with the project, so an ignored touch is answered with the real
 * value (audioMasterAutomate, from the audio callback). The cost, taken knowingly, is that
 * tapping the far end of a knob's range does nothing.
 *
 * MPC restores a project by sending each knob its saved value right after creating the plugin,
 * not through the saved chunk, so a knob's first value is always taken: 0.4 ignored a saved
 * Groove as a touch, since it was far from the random groove a new instance starts on.
 *
 * TWO SUDDEN ENDS STILL GET THROUGH ON GROOVE, and until 1.6.0 each could cost the takes, densities
 * and mutes, since a new groove puts them back. On groove 2 or 99 a touch's 0 or 1 is a click away,
 * so it reads as a turn to groove 1 or 100. And MPC writes only the values that differ from a new
 * instance's, then sets parameter 0 to its far end and back (read from Wren's log, MPC OS 3.11.0), so
 * a project saved on the very groove a new instance arrives on gives Groove that false end as its
 * first value. Neither can be told from a real move until the next value comes. So since 1.6.1 an
 * exact end remembers what it replaced, and a return to that groove within END_MS puts it all back.
 * MPC is told at once of the reset and of its undoing, so its own copies are never behind. */
#define END_MS 1000
static int64_t ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int touch_spike(float n, float current) {
    return (n == 0.0f || n == 1.0f) && fabsf(n - current) > 0.015f;
}

static int feel_zone(float raw) {
    int z = (int)(raw * NFEEL);
    return z < 0 ? 0 : z > NFEEL - 1 ? NFEEL - 1 : z;
}

/* The stop a saved percent is nearest to, for projects saved by 0.4.0's continuous Feel. */
static int nearest_stop(int pct) {
    int k = 0;
    for (int s = 1; s < NFEEL; s++)
        if (pct * 2 >= FEEL_AMT[s - 1] + FEEL_AMT[s]) k = s;
    return k;
}

static void set_stop(gen_t *g, int stop) {
    g->stop = stop;
    g->feel = FEEL_AMT[stop];
}

static int zone_of(float raw, int zones) {
    int z = (int)(raw * zones);
    return z < 0 ? 0 : z > zones - 1 ? zones - 1 : z;
}

/* Take a control's position and work out what it means. Returns 1 when the sound changes. */
static int apply_param(gen_t *g, int i, float n) {
    g->raw[i] = n;
    if (i == P_GROOVE) {
        int idx = (int)lroundf(n * (GROOVES - 1));
        if (idx == g->index) return 0;
        load_groove(g, idx);
        build_play(g);
        return 1;
    }
    if (i == P_FEEL) {
        int z = feel_zone(n);
        if (z == g->stop) return 0;
        set_stop(g, z);
        return 1;
    }
    if (i < P_DENS0) {
        int d = i - P_TAKE0, take = zone_of(n, TAKES);
        if (take == g->take[d]) return 0;
        g->take[d] = take;
        build_play(g);
        return 1;
    }
    if (i < P_MUTE0) {
        int d = i - P_DENS0, z = zone_of(n, NDENS);
        if (z == g->dens[d]) return 0;
        g->dens[d] = z;
        build_play(g);
        return 1;
    }
    int d = i - P_MUTE0, m = n >= 0.5f;
    if (m == g->mute[d]) return 0;
    g->mute[d] = m;
    return 1;
}

static void reset_drums(gen_t *g) {
    for (int d = 0; d < NDRUM; d++) {
        g->take[d] = 0;
        g->raw[P_TAKE0 + d] = 0.5f / TAKES;             /* the middle of Original */
        g->dens[d] = DENS_PLAYED;
        g->raw[P_DENS0 + d] = (DENS_PLAYED + 0.5f) / NDENS;
        g->mute[d] = 0;
        g->raw[P_MUTE0 + d] = 0;
        g->report[P_TAKE0 + d] = g->report[P_DENS0 + d] = g->report[P_MUTE0 + d] = 1;
    }
    build_play(g);
}

/* Groove is back where a sudden end took it from, in time: the drums as they were. */
static void go_back(gen_t *g, float n) {
    int untouched = g->back.reset;   /* a drum set by hand meanwhile stays as set */
    for (int d = 0; d < NDRUM; d++) untouched &= !g->take[d] && g->dens[d] == DENS_PLAYED && !g->mute[d];
    if (untouched) {
        memcpy(g->take, g->back.take, sizeof g->take);
        memcpy(g->dens, g->back.dens, sizeof g->dens);
        memcpy(g->mute, g->back.mute, sizeof g->mute);
        memcpy(g->raw + P_TAKE0, g->back.drums + P_TAKE0, sizeof g->raw - P_TAKE0 * sizeof *g->raw);
        for (int i = P_TAKE0; i < NPARAMS; i++) g->report[i] = 1;
    }
    /* Or it was no way back: a project saved on groove 1, opened by an instance that arrived on 100, sends
     * 0, then the false end 1, then 0 again. So if Groove had only just had its first value, one more end is
     * taken as another first value rather than as a touch, and the last value sent always wins. */
    if (!g->back.reset) g->opening = ms_now() + END_MS;
    g->back.at = 0;
    apply_param(g, P_GROOVE, n);     /* builds the groove with those drums */
    publish(g);
}

/* Ten grooves back or on, going round at either end, or Jolt: a new groove as the dial would bring it, so the
 * drums start clean and Feel and Timing stay. MPC is told where Groove went. */
static void jump_to(gen_t *g, int index) {
    g->back.at = g->opening = 0;     /* a choice of its own: no end to go back from */
    g->seen[P_GROOVE] = 1;
    apply_param(g, P_GROOVE, (float)index / (GROOVES - 1));
    g->report[P_GROOVE] = 1;
    reset_drums(g);
    publish(g);
}
static void set_more(gen_t *g, int k, float n) {
    if (k) {                         /* a tap */
        g->more_report[k] = n != 0;
        if (n < 0.5f) return;
        if (g->nlog < 60) { g->nlog++; logf_("%s on groove %d", MORE_NAME[k], g->index + 1); }
        g->dice = mix32(g->dice + (uint32_t)ms_now());
        int by = k == P_BACK10 - P_TIMING ? GROOVES - 10 : k == P_ON10 - P_TIMING ? 10 : 1 + (int)(g->dice % (GROOVES - 1));
        jump_to(g, (g->index + by) % GROOVES);
        return;
    }
    int first = !g->timing_seen;
    g->timing_seen = 1;
    if (!first && touch_spike(n, g->more_raw[0])) {
        if (g->nlog < 60) { g->nlog++; logf_("Timing %.6f ignored as a touch", n); }
        g->more_report[0] = 1;
        return;
    }
    if (g->nlog < 60) { g->nlog++; logf_("Timing %.6f%s", n, first ? " (restore)" : ""); }
    g->more_raw[0] = n;
    int ms = zone_of(n, TIMING_ZONES) - TIMING_MS;
    if (ms == g->timing) { g->need_display = 1; return; }
    g->timing = ms;
    publish(g);
}

static void set_param(gen_t *g, int32_t i, float n);
static void setParameter(AEffect *e, int32_t i, float n) {
    gen_t *g = e->object;
    pthread_mutex_lock(&g->edit);
    set_param(g, i, n);
    pthread_mutex_unlock(&g->edit);
}
static void set_param(gen_t *g, int32_t i, float n) {
    tflush(g);
    if (i >= P_LANE0 && i < NHOST) {   /* a lane is the plugin's to set: keep it, and say so */
        if (clamp01(n) != g->lane_raw[i - P_LANE0]) g->lane_report[i - P_LANE0] = 1;
        return;
    }
    if (i == P_FX) {                    /* so is the screen's corner */
        if (clamp01(n) != g->fx_raw) g->fx_report = 1;
        return;
    }
    if (i >= P_SHOW0 && i < P_TIMING) {     /* and the pictures */
        if (clamp01(n) != g->show_raw[i - P_SHOW0]) g->show_report[i - P_SHOW0] = 1;
        return;
    }
    if (i >= P_TIMING && i < NALL) { set_more(g, i - P_TIMING, clamp01(n)); return; }
    if (i < 0 || i >= NPARAMS) return;
    n = clamp01(n);
    int first = !g->seen[i];
    g->seen[i] = 1;
    if (i == P_GROOVE && (n == 0.0f || n == 1.0f) && n != g->raw[i] && g->opening > ms_now()) first = 1;
    if (i == P_GROOVE && !first && g->back.at) {
        int in_time = ms_now() - g->back.at < END_MS;
        if (in_time && (int)lroundf(n * (GROOVES - 1)) == g->back.index) {
            if (g->nlog < 60) { g->nlog++; logf_("%s %.6f back from an end", PARAM_NAME[i], n); }
            go_back(g, n);
            return;
        }
    }
    /* A mute is a button and legitimately sends exactly 0 or 1, so only the knobs are filtered. */
    if (i < P_MUTE0 && !first && touch_spike(n, g->raw[i])) {
        if (g->nlog < 60) { g->nlog++; logf_("%s %.6f ignored as a touch", PARAM_NAME[i], n); }
        g->report[i] = 1;
        return;
    }
    if (g->nlog < 60) { g->nlog++; logf_("%s %.6f%s", PARAM_NAME[i], n, first ? " (restore)" : ""); }
    if (i == P_GROOVE && n != g->raw[i]) g->back.at = 0;   /* a move of its own; the same end twice is still one end */
    int old = g->index;
    back_t b = {.index = old};
    if (i == P_GROOVE && (n == 0.0f || n == 1.0f)) {
        memcpy(b.take, g->take, sizeof b.take);
        memcpy(b.dens, g->dens, sizeof b.dens);
        memcpy(b.mute, g->mute, sizeof b.mute);
        memcpy(b.drums, g->raw, sizeof b.drums);
        b.at = ms_now();
        b.reset = !first;
    }
    if (apply_param(g, i, n)) {
        if (b.at) g->back = b;
        /* A new groove starts clean: takes to Original, densities to As played, mutes off, and
         * MPC told each new value so its knobs and buttons move with it. Settled
         * 2026-09-27. Not on a restore: MPC restores the knobs one by one after creating the
         * plugin, in an order that is not guaranteed, and a reset there could wipe a take it had
         * just restored. */
        if (i == P_GROOVE && !first && g->index != old) reset_drums(g);
        publish(g);
    } else {
        g->need_display = 1;
    }
}

static float getParameter(AEffect *e, int32_t i) {
    gen_t *g = e->object;
    return i >= 0 && i < NPARAMS ? g->raw[i] : i >= P_LANE0 && i < NHOST ? g->lane_raw[i - P_LANE0] : i == P_FX ? g->fx_raw
         : i >= P_SHOW0 && i < P_TIMING ? g->show_raw[i - P_SHOW0] : i >= P_TIMING && i < NALL ? g->more_raw[i - P_TIMING] : 0;
}

/* ---- the audio side ------------------------------------------------------------------------ */
static void note_off_all(gen_t *g) {
    for (int k = 0; k < g->nheld; k++) port_send(g->port, 0, g->held[k].note, 0);
    g->nheld = 0;
}

static void note_on(gen_t *g, uint8_t note, uint8_t vel, double at) {
    for (int k = 0; k < g->nheld; k++)
        if (g->held[k].note == note) {   /* a retrigger ends the previous hit first */
            port_send(g->port, 0, note, 0);
            g->held[k] = g->held[--g->nheld];
            break;
        }
    if (g->nheld < MAX_HELD) g->held[g->nheld++] = (held_t){note, at + GATE_PPQ};
    port_send(g->port, 1, note, vel);
    if (g->echo_on[note] < 255) g->echo_on[note]++;   /* the echo guard: what we just sent */
    g->echo_until[note] = g->now + (uint64_t)(g->sr * ECHO_MS / 1000);
    g->echo_vel[note] = vel;
}

static void copy_str(void *dst, const char *src, size_t max) {
    strncpy(dst, src, max - 1);
    ((char *)dst)[max - 1] = 0;
}

/* ---- punch-ins: what a 32nd plays ----------------------------------------------------------- */
static int fx_active(const fx_t *f, double c) { return f->on && c >= f->start - 1e-9 && c < f->end - 1e-9; }

/* Roll's velocity at song position T, e quarter notes after its start, as the FM-1's gen_play.c:
 * the snare (or the kick) on every 16th, 50 climbing to 127 over sixteen of them; or the snare
 * speeding up, 8ths for two beats, 16ths for one, then 32nds, 50 to 127 over a bar. 0 = no hit. */
static int on_grid(double t, double grid) { return fabs(t / grid - floor(t / grid + 0.5)) < 1e-6; }
static int roll_vel(int k, double T, double e) {
    if (e < -1e-9) return 0;
    if (k == FX_ROLL_SPEED) {
        if (!on_grid(T, e < 2 - 1e-9 ? 0.5 : e < 3 - 1e-9 ? 0.25 : 0.125)) return 0;
        long t = lround(e * TICKS_PER_QUARTER), bar = 4 * (long)TICKS_PER_QUARTER;
        return 50 + (int)((77 * (t < bar ? t : bar) + bar / 2) / bar);
    }
    if (!on_grid(T, GRID_PPQ)) return 0;
    long c = lround(e / GRID_PPQ);
    return 50 + (int)((77 * (c < 16 ? c : 16) + 8) / 16);
}

/* Timing: how far a hit at t moves. Every drum but the kick, by the same ms at any tempo, and inside its own bar: a
 * sequence can be one bar long, and a hit pulled over the bar line would play twice there or not at all. Early
 * stops at the bar's start and late just short of its end; a hit Feel has already put past either stays put. */
static double timing_shift(double t, int pad, int timing, double tempo) {
    if (!timing || pad == KICK_PAD) return 0;
    double bar = LOOP_PPQ / 2, at = wrap(t, LOOP_PPQ), to = at + timing * tempo / 60000.0;
    double first = at < bar - SLOT + 1e-9 ? 0 : bar, last = first + bar - 1.0 / 96.0;
    return (timing < 0 ? fmin(at, fmax(to, first)) : fmax(at, fmin(to, last))) - at;
}

/* The hits the 32nd at song position T plays, given the effects on then. */
static int slot_hits(const gen_t *g, double T, double tempo, hit_t *out) {
    double c = T + g->clk_off;
    int act[NFX], base = -1, n = 0;
    for (int k = 0; k < NFX; k++) {
        act[k] = fx_active(&g->pfx[k], c);
        if (act[k] && FX_IS_BASE(k) && (base < 0 || g->pfx[k].seq > g->pfx[base].seq)) base = k;
    }
    if (act[FX_CUT]) return 0;
    const slotted_t *L = &g->live.v[V_PLAIN];
    double q = wrap(T, LOOP_PPQ);
    if (base == FX_REP4 || base == FX_REP8) {   /* the beat (or 8th) it was pressed on, again */
        const fx_t *f = &g->pfx[base];
        q = wrap(f->src + wrap(c - f->start, base == FX_REP4 ? 1.0 : 0.5), LOOP_PPQ);
    } else if (base >= 0) {
        L = &g->live.v[base == FX_HALF ? V_HALF : V_FILL_ALL + (base - FX_FILL_ALL)];
    }
    int j = (int)lround(q / SLOT) % SLOTS;
    for (int i = L->first[j]; i < L->first[j + 1] && n < MAX_SLOT_HITS; i++)
        out[n++] = (hit_t){T + L->ev[i].d, L->ev[i].pad, L->ev[i].note, L->ev[i].vel, 0};
    for (int k = FX_ROLL_SNARE; k <= FX_ROLL_KICK; k++) {
        if (!act[k]) continue;
        int pad = k == FX_ROLL_KICK ? KICK_PAD : SNARE_PAD, v = roll_vel(k, T, c - g->pfx[k].start), has = 0;
        if (g->live.silent[pad] || !v) continue;
        for (int i = 0; i < n;)   /* two hits of one drum on one 32nd: the louder plays */
            if (out[i].pad == pad && out[i].vel <= v) out[i] = out[--n];
            else has |= out[i++].pad == pad;
        if (!has && n < MAX_SLOT_HITS) out[n++] = (hit_t){T, (uint8_t)pad, PAD_NOTE[pad], (uint8_t)v, 0};
    }
    if (g->live.timing)   /* after each hit has its 32nd, so Timing never changes what a punch-in does */
        for (int i = 0; i < n; i++) out[i].t += timing_shift(out[i].t, out[i].pad, g->live.timing, tempo);
    if (act[FX_FLAM]) {
        double lead = FLAM_S * tempo / 60.0;
        for (int i = 0, m = n; i < m && n < MAX_SLOT_HITS; i++)
            if (out[i].pad == SNARE_PAD) {
                long v = lround(out[i].vel * FLAM_VEL);
                out[n++] = (hit_t){out[i].t - lead, SNARE_PAD, out[i].note, (uint8_t)(v < 1 ? 1 : v), 1};
            }
    }
    if (act[FX_DROP]) {
        for (int i = 0; i < n;)
            if (out[i].pad == KICK_PAD || out[i].pad == GHOST_KICK_PAD) out[i] = out[--n];
            else i++;
    }
    return n;
}

static void open_slot(gen_t *g, double T, double tempo) {
    hit_t h[MAX_SLOT_HITS];
    int n = slot_hits(g, T, tempo, h);
    for (int i = 0; i < n && g->npend < MAX_PEND; i++) {
        hit_t *x = &h[i];
        if ((g->once || g->live.timing) && T <= g->heard[x->pad] + 1e-9) continue;   /* heard already, earlier */
        /* Play pressed on this very 32nd, and Timing would have it gone: it plays now */
        if (g->live.timing && !x->grace && T <= g->started + 1e-9 && x->t < g->started) x->t = g->started;
        if (!x->grace && x->t < g->turned) x->t = g->turned;   /* made due in the past by a turn or a press: now */
        g->pend[g->npend++] = (pend_t){x->t, T, x->pad, x->note, x->vel, x->grace};
    }
}

/* A press or release changes what the 32nds from B on play: forget what was worked out for them. */
static void reopen(gen_t *g, double b) {
    for (int k = 0; k < g->npend;)
        if (g->pend[k].slot >= b - 1e-9) g->pend[k] = g->pend[--g->npend];
        else k++;
    if (g->next_slot > b) g->next_slot = b;
}

/* After a start or a jump: the first 32nd whose hits can fall at or after `start`. */
static void restart_slots(gen_t *g, double start) {
    g->npend = 0;
    g->next_slot = (floor((start - HALF_SLOT) / SLOT) + 1) * SLOT;
    g->started = start;
    g->once = 0;
    g->turned = -INFINITY;
    for (int k = 0; k < 16; k++) g->heard[k] = -INFINITY;
}

/* A new list, as of the block about to play: a 32nd worked out from the old groove plays from the new one, and
 * one already heard stays heard. With Timing on, a late hit of a 32nd already behind still has to play. */
static void new_list(gen_t *g, int was) {
    double b = (floor((g->next_ppq - HALF_SLOT) / SLOT) + 1) * SLOT;
    if (!was && !g->live.timing) {
        g->npend = 0;
    } else {
        for (int k = 0; k < g->npend;)
            if (g->playing && g->pend[k].slot < b - 1e-9) k++;
            else g->pend[k] = g->pend[--g->npend];
        g->once = 1;
        if (g->playing && was != g->live.timing) g->turned = g->next_ppq;
    }
    if (g->playing) g->next_slot = b;
}

static void fx_clear(gen_t *g) {
    memset(g->pfx, 0, sizeof g->pfx);
    g->hold_down = g->hold_used = 0;
    memset(g->pressed, 255, sizeof g->pressed);
}

static double next_grid(double t) { return ceil((t - 1e-9) / GRID_PPQ) * GRID_PPQ; }

static void fx_end(gen_t *g, fx_t *f, double t) {
    double b = next_grid(t), min = f->start - g->clk_off + GRID_PPQ;   /* at least one 16th */
    if (b < min - 1e-9) b = min;
    f->end = b + g->clk_off;
    reopen(g, b);
}

/* The FM-1's hold rules, from the mockup's down() and release(). */
static void fx_down(gen_t *g, int k, double t) {
    if (k == FX_FREE) return;
    if (k == FX_HOLD) { g->hold_down = 1; g->hold_used = 0; return; }
    fx_t *f = &g->pfx[k];
    double b = next_grid(t);
    if (f->on && f->latched && f->end > 1e300) {   /* a latched effect's pad again: off */
        fx_end(g, f, t);
        f->consumed = 1;
        return;
    }
    *f = (fx_t){b + g->clk_off, INFINITY, wrap(b, LOOP_PPQ), ++g->seq, 1, g->hold_down, 0};
    if (g->hold_down) g->hold_used = 1;
    reopen(g, b);
}
static void fx_up(gen_t *g, int k, double t) {
    if (k == FX_FREE) return;
    if (k == FX_HOLD) {
        g->hold_down = 0;
        if (!g->hold_used)
            for (int j = 0; j < NFX; j++)
                if (g->pfx[j].on && g->pfx[j].latched && g->pfx[j].end > 1e300) fx_end(g, &g->pfx[j], t);
        return;
    }
    fx_t *f = &g->pfx[k];
    if (!f->on) return;
    if (f->consumed) { f->consumed = 0; return; }
    if (g->hold_down) { f->latched = 1; g->hold_used = 1; }
    if (!f->latched) fx_end(g, f, t);
}

/* The pad a pressed note belongs to, 0 = A01, or -1 for a note the layout never sends: Render's
 * pad_of. A03 to A14 name their pad outright and move the block the ambiguous four are read in.
 * Before any pad is heard, 48 is read as bank A's pad 15 and 96 as bank C's, the two banks where a
 * Live III on MPC OS 3.11.0 has been seen to put a new project once Pad Perform is on Notes. It opens
 * on Chromatic, from 48, so a pad tried before that must not settle the bank: a black key, which Notes
 * in C major never sends, forgets it, and 96 is bank C's pad 15 after anything lower. */
static int pad_of(gen_t *g, int note) {
    int o = note % LAYOUT_SPAN, block = note - o, deg = WHITE_DEGREE[o % 12];
    if (deg < 0) { g->pad_base = -1; return -1; }
    int pad = (o / 12) * 7 + deg;
    if (pad > 1) { g->pad_base = block; return pad; }
    if ((g->pad_base < 0 && block == 48) || (g->pad_base < 72 && block == 96)) g->pad_base = block - LAYOUT_SPAN;
    if (g->pad_base >= 0 && g->pad_base == block - LAYOUT_SPAN) return pad + 14;   /* A15 or A16 of the block below */
    g->pad_base = block;
    return pad;
}

static void midi_in(gen_t *g, int st, int note, int vel, double t, uint64_t at, int playing) {
    if (st == 0x90 && vel) {
        if (g->echo_on[note] && at <= g->echo_until[note] && vel == g->echo_vel[note]) {
            g->echo_on[note]--;
            if (g->echo_off[note] < 255) g->echo_off[note]++;
            return;
        }
        if (at > g->echo_until[note]) g->echo_on[note] = 0;   /* anything older has expired */
        int pad = pad_of(g, note);
        if (pad < 0) return;
        if (g->waiting) {   /* held until the take starts, it starts with it */
            if (g->nkept < MAX_KEPT) { g->kept[g->nkept].note = (uint8_t)note; g->kept[g->nkept++].pad = (uint8_t)pad; }
            return;
        }
        if (!playing) return;
        g->pressed[note] = (uint8_t)pad;
        if (g->npadlog < 200) { g->npadlog++; tnote(g, T_PAD, note, pad); }
        fx_down(g, PAD_FX[pad], t);
    } else {
        if (g->echo_off[note] && vel == 0) { g->echo_off[note]--; return; }
        int pad = g->pressed[note], m = 0;
        g->pressed[note] = 255;
        for (int k = 0; k < g->nkept; k++)
            if (g->kept[k].note != note) g->kept[m++] = g->kept[k];
        g->nkept = m;
        if (pad != 255 && playing) fx_up(g, PAD_FX[pad], t);
    }
}

/* The screen's corner: the punch-in pressed last of those on or about to start, and how many more are on. */
static void fx_show(gen_t *g, AEffect *e, double c) {
    int mask = 0, newest = -1;
    for (int k = 0; k < NFX; k++) {
        fx_t *f = &g->pfx[k];
        if (f->on && c >= f->end - 1e-9) f->on = 0;   /* over */
        if (!f->on) continue;
        mask |= 1 << k;
        if (newest < 0 || f->seq > g->pfx[newest].seq) newest = k;
    }
    int code = mask * 16 + newest + 1;
    if (code == g->fx_shown && !g->fx_report) return;
    g->fx_shown = code;
    g->fx_report = 0;
    __atomic_store_n(&g->fx_code, code, __ATOMIC_RELEASE);
    g->fx_raw = code / 131072.0f;
    g->master(e, audioMasterAutomate, P_FX, 0, 0, g->fx_raw);
    g->need_display = 1;
}

/* Message side: the corner's words, e.g. "Half-time" or "Roll, kick 16ths +1", or "2 BARS" when
 * nothing is on. The longest is 21 characters, inside the 24 bytes MPC gives a display. */
static void fx_text(int code, char *out, size_t len) {
    int mask = code / 16, newest = code % 16 - 1, more = -1;
    char t[32];
    if (!mask) { copy_str(out, "2 BARS", len); return; }
    for (int k = 0; k < NFX; k++) more += mask >> k & 1;
    if (more) snprintf(t, sizeof t, "%s +%d", FX_NAME[newest], more);
    else snprintf(t, sizeof t, "%s", FX_NAME[newest]);
    copy_str(out, t, len);
}

/* MPC reports a count-in as playing, flags and all, so Frank works it out. At the press MPC names the bar
 * playing will begin in, but while it counts the position runs from somewhere else, any place in the sequence,
 * and wraps with it; the bar stays put, and when the count is over the position jumps to where playing begins
 * (MPC OS 3.11.0 on a Live III, eight counts of eight). So a start that isn't on its bar waits, until:
 *   - the position jumps to the named bar, and not because the sequence came round: the count is over. When MPC names
 *     no loop to tell that by, a bar has to have nearly gone by;
 *   - the named bar moves: this was no count but Play from the middle of a bar, and Frank comes in on the bar;
 *   - a whole bar has gone by: no count seen is longer, so nothing MPC reports can keep Frank silent for more than that.
 * Play again from where it stopped needs no wait. Returns 1 to wait, 0 to play, and then `from` is where the
 * hits begin. */
static int came_round(const VstTimeInfo *ti, double was, double start, double step) {   /* the sequence looped */
    return (ti->flags & kVstCyclePosValid) && ti->cycleEndPos > ti->cycleStartPos &&
           fabs(was - ti->cycleEndPos) < 2 * step && fabs(start - ti->cycleStartPos) < 2 * step;
}
static int count_in(gen_t *g, const VstTimeInfo *ti, double start, double step, double *from) {
    int f = ti->flags;
    double bar = ti->barStartPos, len = 4;
    *from = start;
    if (!(f & kVstBarsValid)) { g->waiting = 0; return 0; }
    if ((f & kVstTimeSigValid) && ti->timeSigNumerator > 0 && ti->timeSigDenominator > 0)
        len = 4.0 * ti->timeSigNumerator / ti->timeSigDenominator;
    int near_bar = fabs(start - bar) < 2 * step;
    if (!g->waiting) {
        if (fabs(start - bar) < REST_PPQ) { *from = fmin(start, bar); return 0; }
        double again = start - g->rest_ppq, loop = f & kVstCyclePosValid ? ti->cycleEndPos - ti->cycleStartPos : 0;
        if (fabs(again) < REST_PPQ || fabs(again + loop) < REST_PPQ) return 0;   /* or stopped as it came round */
        g->waiting = 1;
        g->nkept = 0;
        g->wait_bar = bar;
        g->wait_for = len;
        g->waited = 0;
        tnote(g, T_WAIT, start, bar);
    } else {
        int jump = fabs(start - g->wait_next) > 0.01;
        int full = g->waited > g->wait_for - fmax(3 * step, 0.0125), exact = fabs(start - bar) < HAIR_PPQ;
        int loop = (f & kVstCyclePosValid) && ti->cycleEndPos > ti->cycleStartPos;
        int other = jump && !came_round(ti, g->wait_next, start, step);   /* not the sequence coming round */
        int over = near_bar && (full ? exact || other : loop && other);
        int moved = fabs(bar - g->wait_bar) > HAIR_PPQ;
        if (over || moved || g->waited > g->wait_for + 4 * step) {
            g->waiting = 0;
            /* a block or two past the bar line: what was due on it plays now */
            if (near_bar) *from = fmin(start, bar);
            return 0;
        }
    }
    g->waited += step;
    g->wait_next = start + step;
    return 1;
}

static void run(AEffect *e, float **out, int32_t n, int accumulate) {
    gen_t *g = e->object;
    if (!accumulate) {
        memset(out[0], 0, n * sizeof(float));
        memset(out[1], 0, n * sizeof(float));
    }
    if (__atomic_load_n(&g->have_pending, __ATOMIC_ACQUIRE) && pthread_mutex_trylock(&g->lock) == 0) {
        int was = g->live.timing;
        memcpy(&g->live, &g->pending, sizeof g->live);
        __atomic_store_n(&g->have_pending, 0, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&g->lock);
        new_list(g, was);
    }
    for (int i = 0; i < NPARAMS; i++)
        if (g->report[i]) {
            g->report[i] = 0;
            g->master(e, audioMasterAutomate, i, 0, 0, g->raw[i]);
        }
    for (int i = 0; i < NLANE; i++)
        if (g->lane_report[i]) {
            g->lane_report[i] = 0;
            g->master(e, audioMasterAutomate, P_LANE0 + i, 0, 0, g->lane_raw[i]);
        }
    for (int i = 0; i < NSHOW; i++)
        if (g->show_report[i]) {
            g->show_report[i] = 0;
            g->master(e, audioMasterAutomate, P_SHOW0 + i, 0, 0, g->show_raw[i]);
        }
    for (int i = 0; i < NMORE; i++)
        if (g->more_report[i]) {
            g->more_report[i] = 0;
            g->master(e, audioMasterAutomate, P_TIMING + i, 0, 0, g->more_raw[i]);
        }
    if (g->need_display) {
        g->need_display = 0;
        g->master(e, audioMasterUpdateDisplay, 0, 0, 0, 0.0f);
    }

    VstTimeInfo *ti = (VstTimeInfo *)g->master(e, audioMasterGetTime, 0, kVstPpqPosValid | kVstTempoValid | kVstBarsValid |
                                               kVstCyclePosValid | kVstTimeSigValid, 0, 0);
    int play = ti && (ti->flags & kVstTransportPlaying) && (ti->flags & kVstPpqPosValid) &&
               (ti->flags & kVstTempoValid) && ti->tempo > 0;
    double first = 0;
    int was_waiting = g->waiting;
    if (play && !g->playing && count_in(g, ti, ti->ppqPos, n * ti->tempo / 60.0 / g->sr, &first)) play = 0;
    if (!play) {
        if (g->playing) { note_off_all(g); tnote(g, T_STOP, g->next_ppq, 0); g->rest_ppq = g->next_ppq; }
        g->playing = 0;
        if (!(ti && (ti->flags & kVstTransportPlaying))) {
            if (g->waiting) g->rest_ppq = g->wait_next;
            g->waiting = g->nkept = 0;
        }
        /* effects end with the transport, and a pad held through a stop is forgotten */
        for (int k = 0; k < g->nin; k++) midi_in(g, g->in[k].st, g->in[k].note, g->in[k].vel, 0, g->now + g->in[k].delta, 0);
        g->nin = 0;
        fx_clear(g);
        fx_show(g, e, 0);
        g->now += (uint64_t)n;
        return;
    }
    double start = ti->ppqPos, rate = ti->tempo / 60.0 / g->sr, end = start + n * rate;
    double from = g->next_ppq;   /* where the last block ended: MPC's own count can land a hair past it, and a hit
                                  * between the two was dropped until 1.6.0 */
    if (!g->playing) {
        from = first;
        tnote(g, T_START, start, ti->tempo);
        g->began = start;
        g->nblock = 0;
        fx_clear(g);
        g->clk_off = 0;
        restart_slots(g, first);
        for (int k = 0; was_waiting && k < g->nkept; k++) {   /* the punch-ins held through the count */
            g->pressed[g->kept[k].note] = g->kept[k].pad;
            fx_down(g, PAD_FX[g->kept[k].pad], first);
        }
        g->nkept = 0;
    } else if (fabs(start - g->next_ppq) > 0.01 &&   /* relocated or looped, where the count-in's end gives its first place twice */
               !(g->nblock < 2 && fabs(start - g->began) < HAIR_PPQ)) {
        /* MPC counts in 960ths, so a loop can land a hair before or past where the last block left off: what that
         * block played past the end isn't played again, and what neither would have played is */
        from = came_round(ti, g->next_ppq, start, end - start) ? ti->cycleStartPos + fmax(0, g->next_ppq - ti->cycleEndPos) : start;
        note_off_all(g);
        tnote(g, T_JUMP, g->next_ppq, start);
        g->clk_off += g->next_ppq - start;            /* the effects' clock runs on through the jump */
        restart_slots(g, start);
        g->started = -INFINITY;   /* only Play pulls a hit up to where it began: the block that reached the loop has played it */
    }
    g->playing = 1;
    g->nblock += g->nblock < 2;
    g->next_ppq = end;

    for (int k = 0; k < g->nin; k++) {   /* the pads, at their own moments in this block */
        double t = start + g->in[k].delta * rate;
        midi_in(g, g->in[k].st, g->in[k].note, g->in[k].vel, t, g->now + g->in[k].delta, 1);
        /* with an early Timing, what the press brings in on the next 16th may be due already: it plays now */
        if (g->live.timing < 0) { g->once = 1; g->turned = fmax(g->turned, t); }
    }
    g->nin = 0;

    for (int k = 0; k < g->nheld;)
        if (g->held[k].off < end) {
#ifdef HOST_TEST
            g_send_ppq = g->held[k].off;
#endif
            port_send(g->port, 0, g->held[k].note, 0);
            g->held[k] = g->held[--g->nheld];
        } else {
            k++;
        }

    /* The groove repeats every LOOP_PPQ, a 32nd at a time: each 32nd is worked out LEAD_PPQ ahead,
     * since Feel can play its hits early and Flam's grace hit is earlier still, and its hits go out
     * in the block they fall in. Nothing sounds before position 0. The count-in is count_in's. */
    double lead = LEAD_PPQ + (g->live.timing < 0 ? -g->live.timing * ti->tempo / 60000.0 : 0);
    while (g->next_slot - lead < end) {
        open_slot(g, g->next_slot, ti->tempo);
        g->next_slot += SLOT;
    }
    pend_t due[MAX_PEND];
    int nd = 0;
    for (int k = 0; k < g->npend;)
        if (g->pend[k].t < end) {
            if (g->pend[k].t >= from && g->pend[k].t >= 0) due[nd++] = g->pend[k];
            g->pend[k] = g->pend[--g->npend];
        } else {
            k++;
        }
    for (int a = 1; a < nd; a++)   /* in time order, so a flam's grace hit never cuts off its snare */
        for (int b = a; b > 0 && due[b].t < due[b - 1].t; b--) { pend_t x = due[b]; due[b] = due[b - 1]; due[b - 1] = x; }
    for (int k = 0; k < nd; k++) {
#ifdef HOST_TEST
        g_send_ppq = due[k].t;
#endif
        if (!due[k].grace && due[k].slot > g->heard[due[k].pad]) g->heard[due[k].pad] = due[k].slot;
        note_on(g, due[k].note, due[k].vel, due[k].t);
    }
    fx_show(g, e, start + g->clk_off);
    g->now += (uint64_t)n;
}

static void processReplacing(AEffect *e, float **in, float **out, int32_t n) { (void)in; run(e, out, n, 0); }
static void process(AEffect *e, float **in, float **out, int32_t n) { (void)in; run(e, out, n, 1); }

/* ---- host calls ---------------------------------------------------------------------------- */

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t idx, intptr_t v, void *p, float o) {
    gen_t *g = e->object;
    switch (op) {
    case effOpen: return 1;
    case effClose:
        tflush(g);
        note_off_all(g);   /* removed mid-hit: nothing is left sounding */
        port_close(g->port);
        pthread_mutex_destroy(&g->lock);
        pthread_mutex_destroy(&g->edit);
        logf_("closed");
        free(g);
        return 1;
    case effGetPlugCategory: return 2;   /* kPlugCategSynth: MPC lists it with the instruments */
    case effGetEffectName:
    case effGetProductString: copy_str(p, PLUG_NAME, 32); return 1;
    case effGetVendorString: copy_str(p, PLUG_VENDOR, 32); return 1;
    case effGetVendorVersion: return PLUG_VERSION;
    case effGetVstVersion: return 2400;
    case effCanBeAutomated: return (idx >= 0 && idx < NPARAMS) || (idx >= P_TIMING && idx < NALL);
    case effGetParamName:
        if (idx >= 0 && idx < NPARAMS) copy_str(p, PARAM_NAME[idx], 32);
        else if (idx >= P_LANE0 && idx < NHOST)
            snprintf(p, 32, "%s %d", LANE_DRUM[(idx - P_LANE0) / LANE_PAIRS], (idx - P_LANE0) % LANE_PAIRS + 1);
        else if (idx == P_FX) copy_str(p, "Punch-in", 32);
        else if (idx >= P_TIMING && idx < NALL) copy_str(p, MORE_NAME[idx - P_TIMING], 32);
        else if (idx >= P_SHOW0 && idx < P_TIMING) {
            int k = idx - P_SHOW0;
            if (k == SHOW_FACE) copy_str(p, "Face", 32);
            else snprintf(p, 32, "%s %s", LANE_DRUM[k < NDRUM ? k : k - SHOW_BATT], k < NDRUM ? "Limb" : "Battery");
        }
        return 1;
    case effGetParamLabel: copy_str(p, "", 8); return 1;
    case effGetParamDisplay:
        tflush(g);   /* MPC polls this on its own, which makes it the message side's clock */
        if (idx == P_GROOVE) {
            char t[48];   /* the longest label, "100 Midnight Shuffle", is 20 characters */
            snprintf(t, sizeof t, "%d %s", g->index + 1, g->groove.name);
            for (char *c = t; *c; c++)
                if (*c == '_') *c = ' ';   /* Generate's names carry _ for filenames; not on screen */
            copy_str(p, t, 24);
        } else if (idx == P_FEEL) {
            copy_str(p, FEEL_WORD[g->stop], 24);
        } else if (idx >= P_TAKE0 && idx < P_DENS0) {
            int take = g->take[idx - P_TAKE0];
            if (take) snprintf(p, 24, "Take %d", take);
            else copy_str(p, "Original", 24);
        } else if (idx >= P_DENS0 && idx < P_MUTE0) {
            copy_str(p, DENS_WORD[g->dens[idx - P_DENS0]], 24);
        } else if (idx >= P_MUTE0 && idx < NPARAMS) {
            copy_str(p, g->mute[idx - P_MUTE0] ? "Muted" : "Playing", 24);
        } else if (idx >= P_LANE0 && idx < NHOST) {   /* the pair's two steps, rest to loud */
            int f = (int)(g->lane_raw[idx - P_LANE0] * LANE_FRAMES);
            char *t = p;
            t[0] = ".-oX"[(f >> 2) & 3];
            t[1] = ".-oX"[f & 3];
            t[2] = 0;
        } else if (idx == P_FX) {
            fx_text(__atomic_load_n(&g->fx_code, __ATOMIC_ACQUIRE), p, 24);
        } else if (idx == P_TIMING) {
            if (g->timing) snprintf(p, 24, "%d ms %s", abs(g->timing), g->timing < 0 ? "early" : "late");
            else copy_str(p, "0 ms", 24);
        } else if (idx > P_TIMING && idx < NALL) {
            copy_str(p, "Tap", 24);
        } else if (idx >= P_SHOW0 && idx < P_TIMING) {      /* the frame it shows */
            int k = idx - P_SHOW0, frames = k < NDRUM ? 2 * TAKES : k == SHOW_FACE ? NFEEL : NDENS;
            snprintf(p, 24, "%d", (int)(g->show_raw[k] * frames) + 1);
        } else return 0;
        return 1;
    case effSetSampleRate: if (o > 0) g->sr = o; return 1;
    case effSetBlockSize: case effMainsChanged: return 1;
    case effProcessEvents: {   /* the pads on Generate's own track: queued for the block they belong to */
        const VstEvents *ev = p;
        if (!ev) return 1;
        VstEvent *const *list = ev->events;   /* declared [2], really numEvents long */
        for (int k = 0; k < ev->numEvents; k++) {
            const VstEvent *m = list[k];
            if (!m || m->type != kVstMidiType) continue;
            const unsigned char *d = ((const VstMidiEvent *)m)->midiData;
            int st = d[0] & 0xf0;
            if ((st == 0x80 || st == 0x90) && g->nin < MAX_IN)
                g->in[g->nin++] = (__typeof__(g->in[0])){m->deltaFrames > 0 ? m->deltaFrames : 0, (uint8_t)st, d[1] & 0x7f, d[2] & 0x7f};
        }
        return 1;
    }
    case effCanDo:
        return (!strcmp(p, "receiveVstEvents") || !strcmp(p, "receiveVstMidiEvent") ||
                !strcmp(p, "receiveVstTimeInfo")) ? 1 : -1;
    case effGetChunk: {
        state_t *s = &g->chunk;
        memset(s, 0, sizeof *s);
        memcpy(s->magic, STATE_MAGIC, 4);
        s->version = STATE_VERSION;
        memcpy(s->raw, g->raw, sizeof s->raw);
        s->timing = g->more_raw[0];
        *(void **)p = s;
        return sizeof *s;
    }
    case effSetChunk: {
        const state_v3_t *old = p;
        if (v < (intptr_t)sizeof *old || memcmp(old->magic, STATE_MAGIC, 4)) {
            logf_("chunk rejected (%ld bytes)", (long)v);
            return 0;
        }
        pthread_mutex_lock(&g->edit);
        g->back.at = 0;
        float timing = 0.5f;
        if (old->version == 4 && v >= (intptr_t)STATE_V4_SIZE) {
            const state_t *s = p;
            for (int i = 0; i < NPARAMS; i++) apply_param(g, i, clamp01(s->raw[i]));
            if (v >= (intptr_t)sizeof *s) timing = clamp01(s->timing);
        } else if (old->version == 2 || old->version == 3) {
            int stop = old->version == 2 ? (old->feel < NFEEL ? old->feel : 0)
                                         : nearest_stop(old->feel <= FEEL_MAX ? old->feel : 0);
            apply_param(g, P_GROOVE, (float)(old->groove < GROOVES ? old->groove : 0) / (GROOVES - 1));
            apply_param(g, P_FEEL, (stop + 0.5f) / NFEEL);
        } else {
            logf_("chunk rejected (version %d)", old->version);
            pthread_mutex_unlock(&g->edit);
            return 0;
        }
        for (int i = 0; i < NPARAMS; i++) g->seen[i] = 1;
        g->timing_seen = 1;
        g->more_raw[0] = timing;
        g->timing = zone_of(timing, TIMING_ZONES) - TIMING_MS;
        publish(g);
        logf_("restored groove %d \"%s\"", g->index + 1, g->groove.name);
        pthread_mutex_unlock(&g->edit);
        return 1;
    }
    default: return 0;
    }
}

__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master) {
    gen_t *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    g->master = master;
    g->sr = 44100;
    g->rest_ppq = -INFINITY;
    pthread_mutex_init(&g->lock, NULL);
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_setprotocol(&a, PTHREAD_PRIO_INHERIT);   /* MPC can send a change on its audio thread */
    pthread_mutex_init(&g->edit, &a);
    pthread_mutexattr_destroy(&a);
    /* Like Generate, arrive on a groove rather than an empty grid, and a different one each time. */
    uint32_t t = (uint32_t)time(NULL) ^ (uint32_t)(uintptr_t)g ^ (uint32_t)clock();
    load_groove(g, (int)(t % GROOVES));
    g->raw[P_GROOVE] = (float)g->index / (GROOVES - 1);
    g->raw[P_FEEL] = 0.5f / NFEEL;   /* the middle of Mechanical's zone */
    g->more_raw[0] = 0.5f;           /* Timing in the middle: none */
    g->dice = t;
    for (int d = 0; d < NDRUM; d++) {
        g->raw[P_TAKE0 + d] = 0.5f / TAKES;                   /* the middle of Original */
        g->dens[d] = DENS_PLAYED;
        g->raw[P_DENS0 + d] = (DENS_PLAYED + 0.5f) / NDENS;   /* the middle of As played */
    }
    build_play(g);
    publish(g);
    memset(g->pressed, 255, sizeof g->pressed);
    g->pad_base = -1;
    g->fx_code = g->fx_shown = 0;
    g->port = port_open();
    logf_("created on groove %d \"%s\"", g->index + 1, g->groove.name);

    AEffect *e = &g->fx;
    e->magic = 0x56737450; /* 'VstP' */
    e->dispatcher = dispatcher;
    e->process = process;
    e->setParameter = setParameter;
    e->getParameter = getParameter;
    e->processReplacing = processReplacing;
    e->numParams = NALL;   /* the controls, then what the page shows */
    e->numInputs = 0;
    e->numOutputs = 2;
    e->flags = effFlagsCanReplacing | effFlagsIsSynth | effFlagsProgramChunks;
    e->uniqueID = PLUG_UID;
    e->version = PLUG_VERSION;
    e->object = g;
    return e;
}
