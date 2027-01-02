# Changelog

What changed in each version of Frank × MPC, newest first. It was Generate until 1.5.

## 1.7 (2027-01-01)

Frank gains what his other versions have. A project saved on 1.6 opens with the same sound, though he may be wearing other limbs.

- **Every groove gives Frank four new limbs,** as on the OP-1 Field. A take still swaps its own drum's limb. The second and third time round, a limb has one stitch or two.
- **Timing** plays every drum but the kick early or late, by up to 40 ms, the same at any tempo. It's on Groove and Feel's Q-Link bank, and starts at 0.
- **-10 and +10** move ten grooves, and **Jolt** jumps to a random one. Like the dial, they put the takes, densities and mutes back.
- **Frank waits for the MPC's count-in.** He is silent through it and comes in on beat 1, where he used to start with the count. A punch-in you press during the count and keep holding starts with him. If you move to the middle of a bar and press Play, he comes in on the next bar.
- **Beat 1 sounds once each time a sequence of two bars, or a multiple of two, loops.** Depending on the tempo, it could play twice or not at all.

## 1.6.1 (2026-12-29)

Fixes, and a new stance for Frank. Every groove, take, density and Feel plays as it did in 1.6, and a project saved on 1.6 opens on the same settings.

- **Pads 15 and 16 work when they are the first pads you press** in a project that opens on pad bank A or C, as new ones do on an MPC Live III on MPC OS 3.11.0. They used to play Hold and Drop until you pressed another pad. The other side of it: on banks B and D, and after playing pads on Chromatic and then choosing Notes, tap pad 4 before pads 1, 2, 15 or 16.
- **Resting a finger on the Groove Q-Link no longer resets the drums** on grooves 2 and 99.
- **A saved project no longer loses its takes, densities and mutes in one rare case:** when Frank, on loading, happened to pick the groove the project was saved on.
- **No hit is dropped between two blocks of audio.** At some tempos rounding could lose one.
- **Removing Frank while he plays stops the notes he started.**
- **The log on the MPC starts over at 1 MB.**
- **Frank's snare arm is on the left of his picture and the ghost is up on the right,** as on the OP-1 Field. The kick stays on the right.

## 1.6 (2026-12-28)

- **The first public release.** Grooves, controls and what the punch-ins do are the same as in 1.5, and a project saved on 1.5 opens on the same settings.
- **A new page with Frank on it,** in the colors he has on the OP-1 Field. A new take swaps a limb, a muted drum's limb goes dark, his face follows Feel, and each drum's density shows as a battery.
- **New pictures outside the page:** Frank's coils and name on his tile in the Sounds browser, and one coil on the Track Edit button.
- **The screen names each punch-in in full,** such as Fill, hats alone, where all three Fills read Fill.
- **The page says the punch-ins need Pad Perform on Notes, C major,** and the README explains why.
- **MPC OS 3.10.1 or later only.** The install for modified MPCs on 3.8.0 is gone.

## 1.5 (2026-12-26)

- **Generate is now Frank,** in the instrument list, on the page and on its tile. Grooves, controls and punch-ins are unchanged.
- **Its MIDI port is now Frank MIDI Out.** A drum track, project or kit set to Generate MIDI Out has to be pointed at the new name.
- **A project saved with Generate won't find it.** Put Frank on the track instead and dial in the same groove number.
- There is no 1.4: it was built and dropped on 2026-12-15.

## 1.3.1 (2026-12-15)

- **A tile of its own in the Sounds browser,** plum pads under GENERATE, and **a plum icon on the Track Edit button,** where MPC drew a plain gray tile with the name. Grooves, controls and saved projects are unchanged.
- Not yet seen on an MPC. Akai's SDK documents the tile and icon for MPC OS 3.10.x and later, not yet confirmed on every model.

## 1.3 (2026-11-12)

- **Punch-ins: hold a pad on Generate's track and the groove changes until you let go.** Thirteen of them, all moving only the drum hits so they record with the drum track: three Rolls, Flam, three Fills, Strip, Half-time, Repeat 1/4 and 1/8, Drop and Cut, with Hold on A01 to latch them, as on Generate for FM-1. The README has the pad map.
- **The screen's corner names what is punched in,** and reads 2 BARS when nothing is.
- **Each knob wears its drum's color, and Groove and Feel are plum,** where 1.2's were pale with a fine rim. No red box around the knobs.
- **With no pad held, every groove plays exactly as it did in 1.2.** Controls, Q-Link banks and saved projects are unchanged.

## 1.2 (2026-11-12)

- **A new page, in the look of Generate × FM-1:** square cells on paper, and the FM-1's groove screen beside the controls, showing the groove's name, its four drums over two bars and the feel. The lanes follow the groove, the takes and the densities as you turn them.
- **Touching a knob brings its Q-Links under your hand.** The Q-Links switch to the bank that holds the knob you touched, as on Akai's own plugins; before, they stayed on the last bank until you stepped through with the Q-Link button.
- **Controls, Q-Link banks and saved projects are unchanged.** A project saved on 1.1 opens on the same groove.

## 1.1.1 (2026-11-12)

- **Built for MPC OS 3.10.1's plugin support:** a folder for `VST2 Plugins`, with a 64-bit build for the MPC Live III and XL beside the 32-bit one. Grooves, controls and the page are unchanged.
- **Generate no longer needs the MIDI library just to load.** It opens the library when it starts; where the library is missing, Generate still loads and sends nothing.

## 1.1 (2026-10-11)

- **Each drum goes out on Akai's chromatic pad note map**, pad A01 as note 36 and each pad after it one higher, where 1.0 used Akai's stock map. Assemble writes the chromatic map into every kit from its 1.1, so kits, pattern files and this plugin now agree on which note plays which pad.
- **A kit on the stock map plays the wrong pads with 1.1**, every drum but the kick. That includes any kit made by Assemble before its 1.1: export it again from the current Assemble. Grooves are unchanged, so every groove number plays the same beat it did in 1.0.

## 1.0 (2026-10-02)

- **A new style, measured from a notebook of written drum patterns, replaces rock.** The four styles are now funk, hip hop, soul and the notebook, each chosen for one groove in four.
- **Feel loosens a notebook groove the way it loosens hip hop**, since a written pattern carries no timing of its own.
- **Every groove number plays a different beat than it did in 0.9.** A project saved on 0.9 or earlier opens on a different groove, unless the groove was recorded into the sequence.

## 0.9 (2026-09-28)

- **Hats-led grooves only, and every groove opens with a kick on the one**, following the web app's move toward boom bap. No groove plays the ride.
- **Every groove number plays a different beat than it did in 0.8.** A project saved on 0.8 or earlier opens on a different groove, unless the groove was recorded into the sequence.

## 0.8 (2026-09-28)

- **New statistics, from the Groove MIDI Dataset**: real drummers in funk, hip hop, rock and soul, the same numbers the web app now uses. Each groove comes whole from one style's drummers, so its parts were played together.
- **Hats covers the ride and the pedal hat** on a ride groove, so its takes are never silent.
- **Feel leans each drum against the kick**, as the web app does.
- **Every groove number plays a different beat than it did in 0.7.** A project saved on 0.7 opens on a different groove, unless the groove was recorded into the sequence.
- **Licensed under PolyForm Shield 1.0.0**, with a README for anyone installing it.

## 0.7 (2026-09-27)

- **The first version in this repository.** Groove, 100 fixed two-bar beats; Feel, Generate's five settings; and for each drum a Take (the Original and 20 more, each audible and different), a Density (seven zones, Sparsest to Busiest) and a Mute. Its own page in Sample Found's colors, on three Q-Link banks, and an install script that backs up `MPC.settings` and checks it before editing it.
