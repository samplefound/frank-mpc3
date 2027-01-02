# Frank × MPC

A drummer built from parts. Dig through 100 grooves, swap out his limbs, get him drunk and punch in fills and rolls.

![Frank's page: his picture over the Groove, Feel and Timing knobs, the groove on a screen, and a take, density and mute for each drum](https://raw.githubusercontent.com/samplefound/frank-mpc3/main/docs/page.png)

This is Sample Found's [Frank](https://samplefound.com/frank) groove engine, running inside an MPC as a plugin. It writes two-bar drum grooves from the same statistics as the web app, and plays them into a drum track, in time with MPC's own tempo and transport. Three of its four styles are measured from real drummers in funk, hip hop and soul, from loops that open with a kick on the one; the fourth is measured from a notebook of written drum patterns. Each groove comes whole from one style, so its parts belong together.

It needs a stock MPC on MPC OS 3.10.1 or later: switch on two preferences and copy one folder.

## Before you start

- **Not affiliated with, endorsed by or supported by Akai Professional, inMusic or Steinberg.** MPC is a trademark of inMusic Brands. VST is a trademark of Steinberg Media Technologies GmbH.
- **Plugins run inside the MPC's own software, so a plugin that crashes takes the MPC with it.** Save your project before you try one. MPC OS 3.11 switches its enhancements off after a crash, so turn both preferences below back on before you open a project.
- **A firmware update may stop it working.** Akai's plugin support discards the MIDI a plugin sends, so Frank plays through a MIDI port he opens himself. That has played drum tracks on MPC OS 3.10.1 and 3.11, and Akai doesn't promise to keep it possible.
- It comes as is, with no warranty, as the license says.

## What it needs

- **An MPC on MPC OS 3.10.1 or later.** Frank was tested on 3.11 on an MPC Live III, which takes the 64-bit build. The 32-bit build was last tested at version 1.6.0, on an MPC One+. Both are in the same folder. The 32-bit build is also the one for the MPC One, Live, Live II, X, Key and Force. No model besides those two has been tried. The MPC Sample loads effects only, so Frank does not run on it.
- Kits built with [KB](https://samplefound.com/kb) (called Assemble until December 2026) 1.1 or later, or any kit on Akai's chromatic pad note map, where pad A01 is note 36 and each pad after it one higher. Each role goes out as the note that map gives its pad, so a KB kit plays the kick on the kick pad with no setup. A kit made by an earlier Assemble carries Akai's stock map instead, which scatters the drums, so export it again from the current KB.

## Install

1. From the [Releases](https://github.com/samplefound/frank-mpc3/releases) page, download `Frank-<version>-mpc-sdk.zip` and unpack it. It holds one folder, `Sample Found - VST - Frank`. To check the download first, put the `.sha256` file beside it and run `shasum -a 256 -c Frank-<version>-mpc-sdk.zip.sha256`.
2. On the MPC, open **Preferences > Enhancements (Beta)** and turn on **Enable Enhancements** and **External Plugin Support**.
3. Copy the whole folder into a folder named `VST2 Plugins` at the top of one of the MPC's drives. Two ways to do that:
   - **A USB stick or SD card:** on a computer, make a folder named `VST2 Plugins` at the top of it and copy Frank's folder in. Put it in the MPC and leave it in, since the MPC loads Frank from there. On the One+, Frank was tested from a USB stick formatted as FAT32, with the files copied to it over the network, and it loaded again after the One+ was switched off and on. Copying them on from a computer and using an SD card haven't been confirmed here. If Frank isn't listed or won't load, try the internal drive. Akai's guide says the MPC's own file browser can copy the folder across, which is untried here too.
   - **Over the network, the way Frank was tested on the Live III:** this needs some experience with SSH, so use a stick or card if you have none. Turn on Akai's developer mode ([Akai's guide](https://github.com/inmusic-software/mpc-plugin-builder-sdk/blob/main/docs/install-and-test.md) says how) and copy the folder to `/nvme/VST2 Plugins`, the internal drive of a Live III. Developer mode lets anyone on the same network into the MPC with no password, so use a network you trust and turn it off afterward.
4. Save your project and restart the MPC. Frank should then be in the plugin browser under **External Plugins**.

## Updating and removing

**To update:**

1. **Save your project.** The next steps close it, and anything unsaved is lost.
2. **If Frank is on a USB stick or SD card,** turn the MPC off and take the stick or card out. On a computer, delete the old `Sample Found - VST - Frank` folder from `VST2 Plugins` and copy the new one in. Put it back and turn the MPC on. If Frank isn't listed then, see step 3 of Install.
3. **If Frank is on the internal drive,** open a new, empty project so the MPC isn't using Frank. Delete the old folder, copy the new one in, and restart the MPC. Don't copy over the old folder while a project with Frank in it is open, since that could crash the MPC's software.

To keep the old version, move its folder somewhere outside `VST2 Plugins` instead of deleting it.

**To remove Frank,** first record any grooves you want to keep, in every project that uses Frank, since they can't play once the folder is gone. Then follow the steps above without copying a new folder in. What the MPC shows when it opens a project that used Frank hasn't been tested. Save that project under a second name first, and don't save over the original while Frank is missing.

[CHANGELOG.md](https://github.com/samplefound/frank-mpc3/blob/main/CHANGELOG.md) says what changed in each version.

## Setting it up in a project

1. Put **Frank** on a track of its own. Press **Menu**, open **Track Mixer**, then **I/O**, and set his track's **MIDI Input** to anything except **All Ports** or **Frank MIDI Out**, so he never hears himself. In Main mode, tapping the track's number in the left column gets you to **I/O** too.
2. **Menu > Preferences > MIDI / Sync:** turn **Track** on for **Frank MIDI Out**. It only appears once Frank is on a track.
3. In the same **I/O**, set the drum track's **MIDI Input** to **Frank MIDI Out** and **Monitor** to **In**.
4. Press **Play**. The groove plays the drum track and loops every two bars.

**Changing kits:** a kit saved in MPC 3's track format (`.xtd`, which most of Akai's own kits are) carries its own MIDI routing, so loading one from Browse onto the drum track resets **MIDI Input** to All Ports, and step 3 has to be done again. A kit in the older `.xpm` format is the sounds alone and leaves the routing as it was.

## The controls

A page of its own, with the groove on a screen, a column for each drum, and Frank himself. Each drum is one of his limbs: the boot is the kick, the drumstick arm the snare, the hat the hats and the little ghost the ghost notes. A new groove gives him four new limbs, a new take swaps that drum's, a muted drum's is dimmed, and his face follows Feel. It only writes beats. Anything on top, you play on the MPC, and Frank's own pads punch effects into the groove (below).

| Control | Q-Link bank | What it does |
|---|---|---|
| Groove | 1 | Every position is a different two-bar beat, and a position always gives the same beat. Shows the groove's number and name. One click moves one groove |
| -10 and +10 | none | Move ten grooves, going round past 1 and 100 |
| Jolt | none | Jumps to a random groove, never the one playing |
| Feel | 1 | How far each hit leans off the grid: Frank's five settings, Mechanical to Drunk, in five equal zones around the dial |
| Timing | 1 | Plays every drum but the kick early or late, by up to 40 ms in steps of 1, the same at any tempo. The kick stays where it is, and early Timing leaves a hit on beat 1 of a bar there too |
| Take (Kick, Snare, Hats, Ghosts) | 2 | Original plays the groove's own part, then 20 takes of that drum, each audible and different, written against the rest of the groove. Turning back finds a take you liked |
| Density (per drum) | 3 | Sparsest to Busiest in seven zones: thins that drum's pattern, keeping its most typical hits, or fills it where that drum most often plays |
| Mute (per drum) | none | Reads **Playing** in the drum's color, or **Muted** over hatching. Silences the drum without changing the groove. Page buttons only, so an accidental Q-Link touch cannot toggle one |

Choosing a new groove, by the dial or a button, puts every take, density and mute back to its default. Feel and Timing stay. The exception is a click from groove 2 to 1, or 99 to 100, and back within a second. That keeps them, because a touch on the Q-Link looks the same. Hats covers whatever keeps time: both hi-hats, and the pedal hat where a groove uses it. Ghosts covers the ghost kick and ghost snare. It sends on MIDI channel 1, and every setting is saved with the project. Touching a Q-Link without turning it changes nothing.

## Punch-ins

Select Frank's track and hold a pad: the groove changes while you hold it, and goes back when you let go. Every effect only moves the drum hits, so it reaches the drum track as notes and records with it. An effect starts on the 16th after you press and stops on the 16th after you let go; a quick tap plays one 16th of it. The screen's corner, which reads **2 BARS** when nothing is on, names the one you pressed last as the table below does. With others on too it adds how many, such as **Flam +1**.

**Set Pad Perform to Notes, in C major.** The punch-ins need both. Chromatic and Pad Perform's other modes don't work, even in C major.

**Tap pad 4 once after you change pad banks,** after playing pads on Chromatic and then choosing Notes, and after opening a project on pad bank B or D. Pads 15 and 16 send the same notes as pads 1 and 2 of the next bank, so a plugin can't tell them apart until it hears one of the pads between. Frank expects a project to open on bank A or C, where Pad Perform shows C0 or C4 on the first pad once it is on Notes. A new project on an MPC Live III opens on Chromatic, on bank C.

**Punch in first, then choose your key.** The idea is to record Frank and your punch-ins onto the drum track, then set the project to the key and scale you want. By then the take is ordinary drum notes, so the change doesn't touch it.

**On any other setting, the pads and this table stop matching.** The MPC has one Pad Perform setting for the whole project, and a plugin can't read it. In another mode, key, scale or octave a pad can set off a different effect from the one listed, or none at all. The groove itself keeps playing as before, and setting **Pad Perform** back to Notes, C major and the octave it started on, then tapping pad 4, puts the pads right again.

The table names bank A's pads. The same places work on every pad bank.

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

- **Timing Correct off** for any Feel but Mechanical, or any Timing but 0, or TC snaps the hits back onto the grid.
- **Count-In** can be on or off. Frank waits for the count to finish and comes in on beat 1. A punch-in you press during the count and keep holding starts with him.
- **A sequence of two bars or a multiple of two,** so takes line up with Frank's loop.

To record punch-ins, the drum track has to stay armed while Frank's track is selected. On a stock MPC that needs **Preferences > Sequencer > REC ARM BEHAVIOR** set to **Multi**.

From there MPC's own editor takes over.

## Limits

- **The groove is two bars of 4/4.** In another time signature it won't line up with the MPC's bars, and a sequence shorter than two bars restarts it early.
- **Play from the middle of a bar brings Frank in on the next bar,** unless that's where you last pressed Stop. In a one-bar sequence he waits a bar's length instead. The MPC reports that start just as it reports a count-in, and the bar line is where the two differ.
- **Two Franks have a MIDI port each.** They are named in the order they load: `Frank MIDI Out`, then `Frank MIDI Out 2`. If you remove the first, the second takes the name `Frank MIDI Out` the next time the project is opened, so set its drum track's **MIDI Input** to that.
- **Notes land on MPC's 128-sample audio blocks,** about 3 ms at 44.1 kHz, and reach the drum track about one block later.
- **Flam's grace hit goes out 25 ms ahead of its snare,** so pressing Flam within 25 ms of a snare misses that one snare's grace, and letting go that close leaves it. With Timing early, those 25 ms grow by as much.
- **A pad hit at full velocity can be missed** if Frank played the same note number, also at full velocity, within the last 60 ms. He takes it for his own note coming back. With Full Level off it's rarer still.

## Build it yourself

Not needed to install a release. The files named here are in [the source](https://github.com/samplefound/frank-mpc3), not in the download. It needs Docker and `python3`.

```bash
vst/build.sh
```

That runs the offline test first (every note checked against the groove at all five Feel stops, and every groove number checked to give its own beat every time, under ASan and UBSan), then builds for both kinds of MPC into `vst/build/VST2 Plugins/Sample Found - VST - Frank/`. `tools/package.sh` does the same and writes the release zip into `dist/`. The page's fonts are in `fonts/`, each under the SIL Open Font License beside it.

`python3 tools/parity.py <frank.html>` checks the engine against the web app's own JavaScript, on a Mac, and `python3 tools/extract_stats.py <frank.html>` rewrites the statistics from it. `frank.html` is the page behind [the web app](https://samplefound.com/apps/frank).

## Issues and pull requests

**Pull requests are not being accepted yet.** The bug report form is for bugs you can make happen again and for security problems. It asks for your MPC, its firmware and, if you can reach it, Frank's log, which is `/tmp/generate-vst.log` on the MPC and takes Akai's developer mode to read. Developer mode lets anyone on the same network into the MPC with no password, so turn it off again afterward. Reports are read, and a reply isn't promised.

## Credits

Art direction by Worn PK, drawn with Claude.

The first route for loading a plugin on MPC OS was described by NoQuestion and dustyslices on MPC-Forums, in "Proof of Concept: Custom Standalone Plugins". The MIDI port Frank plays through follows a proof of concept in sd88me's [Open MPC](https://github.com/open-mpc/mpc-vst-plugins) project. Frank was first built and tested on an MPC One+ running bonsaipanda's SSH firmware image.

The groove statistics are adapted from the [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) by Google LLC, licensed [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/): its 4/4 performances in funk, hip hop and soul, cut into two-bar windows and reduced to per-pad step statistics. No MIDI from the dataset is included. The fourth style is measured from a notebook of written drum patterns and reduced the same way, and no pattern from it is included.

## License

[PolyForm Shield 1.0.0](LICENSE.md). In plain words: use it for anything, including music you sell; change it for your own use; pass copies on with the license attached. What it does not allow is providing a product that competes with it, paid or free: no reselling it, no repackaged fork, no port of the engine into another tool. The license text is what governs.

Grooves you make with it are yours.

The Sample Found name, its mark and Frank's glyph are not covered by the license. The fonts in the source's `fonts/` are under the SIL Open Font License, not this one.
