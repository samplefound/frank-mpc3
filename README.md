# Frank for MPC

A drummer built from parts. Dig through 100 grooves, swap out his limbs, get him drunk and punch in fills and rolls.

![Frank's page: his picture over the Groove and Feel knobs, the groove on a screen, and a take, density and mute for each drum](https://raw.githubusercontent.com/samplefound/frank-mpc3/main/docs/page.png)

This is Sample Found's [Frank](https://samplefound.com/frank) groove engine, running inside an MPC as a plugin. It writes two-bar drum grooves from the same statistics as the web app, and plays them into a drum track, in time with MPC's own tempo and transport. Three of its four styles are measured from real drummers in funk, hip hop and soul, from loops that open with a kick on the one; the fourth is measured from a notebook of written drum patterns. Each groove comes whole from one style, so its parts belong together.

It needs a stock MPC on MPC OS 3.10.1 or later: switch on two preferences and copy one folder.

## Before you start

- **Not affiliated with, endorsed by or supported by Akai Professional, inMusic or Steinberg.** MPC is a trademark of inMusic Brands. VST is a trademark of Steinberg Media Technologies GmbH.
- **Plugins run inside the MPC's own software, so a plugin that crashes takes the MPC with it.** Save your project before you try one. MPC OS 3.11 switches its enhancements off after a crash, so turn both preferences below back on before you open a project.
- **A firmware update may stop it working.** Akai's plugin support discards the MIDI a plugin sends, so Frank plays through a MIDI port he opens himself. That has played drum tracks on MPC OS 3.10.1 and 3.11, and Akai doesn't promise to keep it possible.
- It comes as is, with no warranty, as the license says.

## What it needs

- **An MPC on MPC OS 3.10.1 or later.** Tested on an MPC Live III on 3.11, which takes the 64-bit build. The 32-bit build, for the MPC One, One+, Live, Live II, X, Key and Force, is in the same folder and has not been tried on 3.10.1 or later. The MPC Sample loads effects only, so Frank does not run on it.
- Kits built with [KB](https://samplefound.com/kb) (called Assemble until December 2026) 1.1 or later, or any kit on Akai's chromatic pad note map, where pad A01 is note 36 and each pad after it one higher. Each role goes out as the note that map gives its pad, so a KB kit plays the kick on the kick pad with no setup. A kit made by an earlier Assemble carries Akai's stock map instead, which scatters the drums, so export it again from the current KB.

## Install

1. From the [Releases](https://github.com/samplefound/frank-mpc3/releases) page, download `Frank-<version>-mpc-sdk.zip` and unpack it. It holds one folder, `Sample Found - VST - Frank`. To check the download first, put the `.sha256` file beside it and run `shasum -a 256 -c Frank-<version>-mpc-sdk.zip.sha256`.
2. On the MPC, open **Preferences > Enhancements (Beta)** and turn on **Enable Enhancements** and **External Plugin Support**.
3. Copy the whole folder into a folder named `VST2 Plugins` at the top of one of the MPC's drives. It was tested on the Live III's internal drive. Akai says a USB stick or SD card works too, which is untried here.
4. Save your project and restart the MPC. Frank is then in the plugin browser under **External Plugins**.

**To update,** replace the folder with the new one and restart the MPC. **To remove Frank,** delete the folder and restart. `CHANGELOG.md` says what changed in each version.

## Setting it up in a project

1. **Menu > Preferences > MIDI / Sync:** turn **Track** on for **Frank MIDI Out**. It only appears once Frank is on a track.
2. Put **Frank** on a track of its own. Open the channel strip (eye icon), then **Track** (three bars), and set **MIDI Input** to anything except **All** or **Frank MIDI Out**, so it never hears itself.
3. On the drum track, set **MIDI Input** to **Frank MIDI Out** and **Monitor** to **In**.
4. Press **Play**. The groove plays the drum track and loops every two bars.

**Changing kits:** a kit saved in MPC 3's track format (`.xtd`, which most of Akai's own kits are) carries its own MIDI routing, so loading one from Browse onto the drum track resets **MIDI Input** to All Ports, and step 3 has to be done again. A kit in the older `.xpm` format is the sounds alone and leaves the routing as it was.

## The controls

A page of its own, with the groove on a screen, a column for each drum, and Frank himself. Each drum is one of his limbs: the boot is the kick, the drumstick arm the snare, the hat the hats and the little ghost the ghost notes. A new take swaps the limb, a muted drum's goes dark, and his face follows Feel. It only writes beats. Anything on top, you play on the MPC, and Frank's own pads punch effects into the groove (below).

| Control | Q-Link bank | What it does |
|---|---|---|
| Groove | 1 | Every position is a different two-bar beat, and a position always gives the same beat. Shows the groove's number and name. One click moves one groove |
| Feel | 1 | How far each hit leans off the grid: Frank's five settings, Mechanical to Drunk, in five equal zones around the dial |
| Take (Kick, Snare, Hats, Ghosts) | 2 | Original plays the groove's own part, then 20 takes of that drum, each audible and different, written against the rest of the groove. Turning back finds a take you liked |
| Density (per drum) | 3 | Sparsest to Busiest in seven zones: thins that drum's pattern, keeping its most typical hits, or fills it where that drum most often plays |
| Mute (per drum) | none | Reads **Playing** in the drum's color, or **Muted** over hatching. Silences the drum without changing the groove. Page buttons only, so an accidental Q-Link touch cannot toggle one |

Choosing a new groove puts every take, density and mute back to its default. Hats covers whatever keeps time: both hi-hats, and the pedal hat where a groove uses it. Ghosts covers the ghost kick and ghost snare. It sends on MIDI channel 1, and every setting is saved with the project. Touching a Q-Link without turning it changes nothing.

## Punch-ins

Select Frank's track and hold a pad: the groove changes while you hold it, and goes back when you let go. Every effect only moves the drum hits, so it reaches the drum track as notes and records with it. An effect starts on the 16th after you press and stops on the 16th after you let go; a quick tap plays one 16th of it. The screen's corner, which reads **2 BARS** when nothing is on, names the one you pressed last as the table below does. With others on too it adds how many, such as **Flam +1**.

**Set Pad Perform to Notes, in C major.** The punch-ins need both. Chromatic and Pad Perform's other modes don't work, even in C major.

**Punch in first, then choose your key.** The idea is to record Frank and your punch-ins onto the drum track, then set the project to the key and scale you want. By then the take is ordinary drum notes, so the change doesn't touch it.

**On any other setting, the pads and this table stop matching.** The MPC has one Pad Perform setting for the whole project, and a plugin can't read it. In another mode, key or scale a pad can set off a different effect from the one listed, or none at all. The groove itself keeps playing as before, and setting **Pad Perform** back to Notes and C major puts the pads right again.

| Pad | Effect | What it does |
|---|---|---|
| A13 | Roll, snare 16ths | The snare on every 16th, climbing from soft to full over a bar |
| A14 | Roll, speeding up | Snare 8ths for two beats, 16ths for one, then 32nds, climbing over a bar |
| A15 | Roll, kick 16ths | The kick on every 16th, climbing over a bar |
| A16 | Flam | A softer grace hit just ahead of every snare |
| A09 | Fill, every drum | Every drum at Busiest |
| A10 | Fill, all but hats | Kick, snare and ghosts at Busiest; the hats keep time |
| A11 | Fill, hats alone | Only the hats at Busiest |
| A12 | Strip | Every drum at Sparsest |
| A05 | Half-time | The hats keep time; kick, snare and ghosts stretch each bar's first half across the bar, so the snare on 2 lands on 3 |
| A06 | Repeat 1/4 | The beat you pressed on, again and again |
| A07 | Repeat 1/8 | The 8th you pressed on, again and again |
| A02 | Drop | The kick and ghost kick drop out |
| A03 | Cut | Every drum rests, and comes back in place |
| A01 | Hold | Press an effect while Hold is down and it stays on after you let go. Press it again to turn it off; tap Hold alone to clear every latch |
| A04, A08 | | Free |

Roll and Flam play on top of anything. Of Fill, Strip, Half-time and the Repeats, the one pressed last wins while it is held. Drop and Cut go last. A muted drum stays silent through all of it.

## Recording a groove

1. Arm the drum track, record, and press **Stop** when you have the take.
2. **Set the drum track's Monitor to Off, so the recorded hits play.** On **In**, the setting from the steps above, the MPC plays only what comes in live and the recording stays silent.
3. Set it back to **In** to play Frank through that track again.

**Auto** saves the switching: armed, the track plays Frank live, and disarmed, it plays what you recorded.

Before you record:

- **Timing Correct off** for any Feel but Mechanical, or TC snaps the Feel back onto the grid.
- **Count-In off** (Main mode, tap **Metro** at the top left), or MPC stacks every note played during the count on beat 1.
- **A sequence of two bars or a multiple of two,** so takes line up with Frank's loop.

To record punch-ins, the drum track has to stay armed while Frank's track is selected. On a stock MPC that needs **Preferences > Sequencer > REC ARM BEHAVIOR** set to **Multi**.

From there MPC's own editor takes over.

## Limits

- **The groove is two bars.** A sequence shorter than that restarts it early.
- **Notes land on MPC's 128-sample audio blocks,** about 3 ms at 44.1 kHz, and reach the drum track about one block later.
- **Flam's grace hit goes out 25 ms ahead of its snare,** so pressing Flam within 25 ms of a snare misses that one snare's grace, and letting go that close leaves it.

## Build it yourself

Not needed to install a release. It needs Docker and `python3`.

```bash
vst/build.sh
```

That runs the offline test first (every note checked against the groove at all five Feel stops, and every groove number checked to give its own beat every time, under ASan and UBSan), then builds for both kinds of MPC into `vst/build/VST2 Plugins/Sample Found - VST - Frank/`. `tools/package.sh` does the same and writes the release zip into `dist/`. The page's fonts are in `fonts/`, each under the SIL Open Font License beside it.

`python3 tools/parity.py <frank.html>` checks the engine against the web app's own JavaScript, on a Mac, and `python3 tools/extract_stats.py <frank.html>` rewrites the statistics from it. `frank.html` is the page behind [the web app](https://samplefound.com/apps/frank).

## Issues and pull requests

**Pull requests are not being accepted yet.** The bug report form is for bugs you can make happen again and for security problems. It asks for your MPC, its firmware and, if you can reach it, Frank's log, which is `/tmp/generate-vst.log` on the MPC and takes Akai's developer mode to read. Developer mode lets anyone on the same network into the MPC with no password, so turn it off again afterwards. Reports are read, and a reply isn't promised.

## Credits

The first route for loading a plugin on MPC OS was described by NoQuestion and dustyslices on MPC-Forums, in "Proof of Concept: Custom Standalone Plugins". The MIDI port Frank plays through follows a proof of concept in sd88me's [Open MPC](https://github.com/open-mpc/mpc-vst-plugins) project. Frank was first built and tested on an MPC One+ running bonsaipanda's SSH firmware image.

The groove statistics are adapted from the [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) by Google LLC, licensed [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/): its 4/4 performances in funk, hip hop and soul, cut into two-bar windows and reduced to per-pad step statistics. No MIDI from the dataset is included. The fourth style is measured from a notebook of written drum patterns and reduced the same way, and no pattern from it is included.

## License

[PolyForm Shield 1.0.0](LICENSE.md). In plain words: use it for anything, including music you sell; change it for your own use; pass copies on with the license attached. What it does not allow is providing a product that competes with it, paid or free: no reselling it, no repackaged fork, no port of the engine into another tool. The license text is what governs.

Grooves you make with it are yours.

The Sample Found name, its mark and Frank's glyph are not covered by the license. The fonts in `fonts/` are under the SIL Open Font License, not this one.
