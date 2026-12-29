# hdslave Nexus

**Downloads** · [MPC Sample 0.1.12](https://github.com/hdslave/hdslave-Nexus-Synth/releases/download/v0.1.12/hdslave-Nexus-MPC-Sample-v0.1.12.zip) · [SP-16 0.1.12-sp16.2](https://github.com/hdslave/hdslave-Nexus-Synth/releases/download/sp16-v0.1.12-sp16.2/Nexus-0.1.12-sp16.2-SP-16.zip)

**Desktop 0.1.11** · Mac [CLAP](https://github.com/hdslave/hdslave-Nexus-Synth/releases/download/desktop-v0.1.11/Nexus-0.1.11-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Nexus-Synth/releases/download/desktop-v0.1.11/Nexus-0.1.11-Windows-x64-CLAP.zip)

**MPC 0.1.12 · SP-16 0.1.12-sp16.2**. Deep Kick, Dry Snare, Sizzle Closed and Sizzle Open add four analog drum sounds.

> **Work in progress.**

**An 8-voice polyphonic macro-oscillator synthesizer powered by all 24 Mutable Instruments Plaits models, as a CLAP plug-in for the Akai MPC Sample.**

<table>
  <tr>
    <th width="34%">MPC Sample</th>
    <th width="66%">macOS and Windows · CLAP</th>
  </tr>
  <tr>
    <td align="center"><a href="docs/nexus-pages.webp"><img src="docs/nexus-pages.webp" alt="Nexus playing the Virtual Analog model and showing the voice and envelope pages"></a></td>
    <td align="center"><a href="mac-clap/assets/desktop-preview.webp"><img src="mac-clap/assets/desktop-preview.webp" alt="Nexus macro oscillator, envelopes and modulation pages during playback"></a></td>
  </tr>
</table>

## Annotated control guides

[MPC Sample](docs/control-guides/mpc/README.md) · [SP-16](docs/control-guides/sp16/README.md)

[![Nexus on MPC Sample with callouts for its controls](docs/control-guides/mpc/overview.webp)](docs/control-guides/mpc/README.md)

> **Desktop CLAP version (macOS & Windows):** A separate desktop CLAP build with all MPC screens on one interactive panel lives in [**`mac-clap/`**](mac-clap/) (`cd mac-clap && ./install-macos.sh`). Releases in this repo ship the MPC Sample and SP-16 builds while the desktop builds are being finalized.

Built for the Akai MPC Sample running [Melodee](https://github.com/keremimo/melodee-sample) / [hdslaveOS](https://github.com/hdslave/hdslaveOS) (64-bit ARM Linux, Cortex-A55). It brings every control of the MPC Plaits plug-in (poloq's VST2) into a native CLAP instrument with seven bespoke, animated screen pages:

- All 24 Plaits macro-oscillator models and their three macros
- Attenuverters and the modelled low-pass gate
- Mono, poly, and legato voice modes with unison, detune, and spread
- Two ADSRs and a retrigger rate
- Two LFOs, a cycling envelope, and a random source
- Multi-mode filter
- Fixed modulation routes and a 4 × 4 assign matrix
- Melodee's Slide and Tie

The synthesis is Plaits' own open-source code (Émilie Gillet, MIT licence): all 24 engines, the internal decay envelope, the low-pass gate, and the output stage run natively at 48 kHz (as on the hardware module) and resample cleanly to the host rate so sound and tuning stay identical at 44.1, 48, or 96 kHz. A transparent soft limiter keeps eight resonant voices cleanly bounded.

Hosts list it as **hdslave Nexus** (id `com.hdslave.nexus`, version 0.1.12). Not yet run on the MPC itself. An SP-16
edition for DriftOS, version 0.1.12-sp16.2, is built from the same sources: see [Build for SP-16](#build-for-sp-16).
Version 0.1.10 keeps two notes of one key apart by their CLAP note ids: an older note's off, choke or expression
leaves a newer note of the same key alone (the SP-16 edition did this first). hdslaveOS and MIDI send id -1, which
never takes this path, so on the MPC nothing changes; no fingerprint moved.
Version 0.1.12 (not yet run on the MPC) fixes two crashes and four faults; one fingerprint moved, the filter modes changed
under a held note:
- The Wavetable and Waveshaping models could crash the host under fast modulation. Wave Terrain and Speech read past
  their tables too, which was heard as jumps and bursts (`third_party/eurorack/NOTES.md`).
- A key let go and pressed again in the frame of its strike went silent while it was held.
- The page kept drawing after the host had put the plug-in to sleep in the middle of a release.
- A parameter changed on the page and by the host in one block left the host showing the page's older value.
- A new model, filter mode or AMP mode, or a preset with one, clicked under a held note: the output cut from the old
  sound to the new within a sample. What is missing at that step now falls away smoothly over 132 samples at 48 kHz
  (2.75 ms), and a new model opens over the same time. Nothing plays twice, and the change comes no later.

## Donate

If you'd like to support the work on these plug-ins, you can donate at [ko-fi.com/hdslave](https://ko-fi.com/hdslave).

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](LICENSE.txt).

## Install

Copy the folder `hdslave Nexus` (the `.clap`, this README and `licenses/`) to `Melodee/Plugins/` on the card. Pick
it on a PLUGIN track (SYNTH on Stage). The custom screen uses `melodee.screen/1` on Melodee 0.7 and hdslaveOS based on it. Open Edit on the plug-in track or select PANEL on Stage.

Keep `hdslave Nexus.png` (`assets/picker.png` in this repository) beside the `.clap`: hdslaveOS 1.1 shows it in the
Plug-ins picker. Other hosts ignore it.

## Playing it

[![The output scope responds to notes on the Virtual Analog MODEL page](docs/nexus-model.webp)](docs/nexus-model.webp)

Use Minus and Plus to move through the seven pages. [Watch the screen tour in Melodee](docs/nexus-pages.webp).

| Page | What it holds |
|---|---|
| MODEL | Model number and bank grid beside the live output scope. FREQ, HARM, TIMBRE and MORPH each show their value, and the three macros show their role in the current model. The bottom row holds T ATT, FM ATT, M ATT, AMP, COLOR, DECAY and AUX. |
| VOICE | MODE, NOTES, UNISON, DETUNE, SPREAD, PAN, GLIDE, BEND, VEL (curve), AT (curve), FILTER, CUTOFF, RESO, VEL>TIM; the eight voices at work and the keys held; the filter's response and where a modulated cutoff is |
| ENV | Env 1 and Env 2 (attack, decay, sustain, release, retrigger), each drawn with where it is now; VOLUME; TRIG (the retrigger rate) |
| LFO | LFO 1 and 2: shape, rate, phase, sync, division, retrigger, per voice; each drawn, moving while it plays |
| CYCLE | the cycling envelope (rise, fall, shape, bipolar, retrigger) and the random source (mode, rate, slew, sync, division, retrigger), drawn and moving |
| MOD | the fixed routes: LFO 1, Env 2, Cycle and Random down; pitch, harmonics, timbre and morph across |
| ASSIGN | the assign matrix: four sources down, four targets across, the sixteen amounts between, each source with its level now |

The wheel moves between controls. Push edits one; turn the wheel to change it (Shift + wheel for fine steps, Minus
and Plus for coarse) and Push again when done. On a switch, Push flips it at once. K1-K3 hold the control picked and
the next two. On MOD and ASSIGN, Shift + Push turns a route on or off; a route that is off shows OFF. Hold Shift to
see the controls. The page draws nothing while nothing changes; while voices sound it moves at 25 frames a second.

## Sound and parameters

**Models** (MODEL, in the module's order): VA VCF, Phase Distortion, 6-Op FM I-III (the module's three factory
banks), Wave Terrain, String Machine, Chiptune; Virtual Analog, Waveshaping, FM 2-Op, Grain Formant, Harmonic,
Wavetable, Chords, Speech; Swarm, Noise, Particle, Inharmonic String, Modal Resonator, Bass Drum, Snare Drum, Hi-Hat.
FREQ transposes by -48 to +48 semitones. OUT/AUX crossfades from the main output to the module's AUX output.

**Attenuverters.** As on the module: while a trigger plays the voice, T ATT, FM ATT and M ATT set how deep its
internal decay envelope moves timbre, pitch and morph (LPG DECAY sets its length). In Drone, FM ATT is a fine tune of
up to a semitone. On Speech they are the module's prosody and speed; on Chiptune, T ATT picks its envelope shape.

**AMP** sets how a note sounds:

| Mode | The note |
|---|---|
| Gate | Opens the low-pass gate while the key is held, closing at LPG DECAY (and COLOR) when it is let go. Velocity opens it less and softens the drum models (the module's accent). |
| Ping | Strikes the gate: it rings out at LPG DECAY whether the key is held or not. Velocity scales the level. |
| Env | Env 1 drives the gate: a full ADSR through the low-pass gate. Velocity scales it. |
| Drone | No gate: Env 1 is a plain VCA. Velocity scales the level. The percussive models play as the module does with nothing in TRIG. |

Models that make their own envelope (6-op FM, the string and modal resonators, the drums) bypass the gate, as on
the module. So does Chiptune in Gate, Ping and Env: T ATT shapes its own envelope, and at 0 a note sounds at full
level, stepping its arpeggio on each strike. The module has nothing that ends such a note. In Nexus each strike opens
it and the gate's fall closes it, at LPG DECAY and COLOR: in Ping from the strike, whether the key is held or not; in
Gate and Env once the key is let go (in Env, following Env 1's release).

**Voices.** Mono plays one note and strikes again on each key. Legato glides from a held key with no new strike.
Poly plays up to NOTES notes. UNISON stacks 1-8 voices on each note, DETUNE spreads them 60 cents apart at full and
SPREAD places them across the stereo field. There are eight voices in all (four in the SP-16 edition, where NOTES and
UNISON go up to 4), so NOTES x UNISON beyond eight plays fewer notes; past NOTES the oldest note lets go. A key played again while it still rings starts its own voice over.
GLIDE (0-2 s, a time constant) slides between overlapping keys in every mode. In Poly, a key let go before it has
played a block (Melodee sends a block's notes together) counts as let go already: it takes no place under NOTES, and
a key struck on that frame does not glide from it. BEND is the pitch-bend range (0-24
semitones). VEL is the velocity curve (an exponent, 0.1-4). AT bends the pressure response (-1 soft to +1 quick).
VEL>TIM (Velocity to Timbre) uses that velocity curve to modulate each note’s timbre. It ranges from −100% to
+100% and defaults to 0%. Positive values raise timbre more for harder hits, and negative values lower it more.
The sustain pedal (CC 64) holds released keys.

**Slide and Tie.** Melodee plays a step's Slide or Tie as CC 84 (the key it comes from) before the next key. The
held voice carries on to the new key with no new strike: Slide glides there over GLIDE (60 ms when GLIDE is 0); Tie
(the legato pedal, CC 68, held over it) jumps at once.

**Envelopes.** Attack, decay and release run 0-5 s; sustain 0-100 %. The attack is an analog-style charge that
reaches full level at the attack time. Decay and release are exponential with their time as the time constant.
RETRIG on restarts the envelope from zero on a new strike; off, it rises from where it is.

**TRIG** (Off, 1/4 to 1/32 with triplets) strikes a held note again at that rate of the song's tempo, counted from
the key. Each strike restarts the envelopes. In Gate, the gate opens for the first half of each step.

**Filter.** A state-variable filter on each voice after the model: LP, BP or HP; CUTOFF 20 Hz-20 kHz; RESO from none
(Q 0.5) to near self-oscillation (Q 20). Fully open, LP with no resonance, it is out of the way.

**VOLUME** is a gain of 0-2 (+6 dB); **PAN** places every voice (unison's spread around it).

**LFOs.** Sine, Triangle, Saw, Square, Random (a new value each cycle) or Smooth (gliding from value to value).
RATE runs 0-40 Hz. SYNC takes the rate from the song's tempo (DIV: 4 bars to 1/32, with triplets) and, while the
song plays and RETRIG is off, locks the phase to the song's position. RETRIG restarts it on each new note (at PHASE; PHASE moves Sine, Triangle, Saw and Square, while Random
and Smooth have no phase to move). VOICE gives each voice its own LFO instead of one for all; a voice's LFO runs from
its own note and does not lock to the song.
Locked to the song, an LFO takes the song's place a little behind the last one it took (by up to a 64th note from where
the last call's frames led, as hdslaveOS judges a jump) as no locate: hdslaveOS works the place out from its ticks, so a swung tick, a tick on a block's edge or MTC's trim puts
it up to 0.0021 of a quarter off from block to block, and a plug-in two tracks play is run twice a block. It holds
where it got to until the song is past it again, so no cycle starts twice. Up to 0.1.8 any step back started a new
cycle: Random drew a new value off its boundary, and the draws went out of step with the song (at 127 BPM with the
place up to 0.002 of a quarter off, 248 of 256 sixteenths held another value than with a straight place). A place
moved back further starts the cycle it lands in, as before.

**Cycle.** A looping rise and fall (each 1 ms to 5 s), Linear, Exp or Log, unipolar (0 to 1) or bipolar (-1 to 1).
RETRIG restarts the rise on each new note.

**Random.** S&H holds a new value at each tick (RATE 0-40 Hz, or SYNC to the tempo at DIV). Smooth glides to each
new value over SLEW's share of the tick (no slew: a step). Drift wanders slowly, about as fast as RATE. RETRIG takes
a new value on each new note.

**Modulation.** The MOD page routes LFO 1, Env 2, Cycle and Random to pitch, harmonics, timbre and morph. The ASSIGN
page routes any four of LFO 1, LFO 2, Env 1, Env 2, Cycle, Random, velocity, aftertouch (polyphonic or channel) and
the mod wheel to any four of pitch, harmonics, timbre, morph, FM (the FM attenuverter), LPG decay, LPG color, cutoff,
resonance, volume, pan and aux mix. Every amount runs -100 % to +100 % on the module's attenuverter curve: fine near
zero, a quarter of the way at 50 %, all of it at the ends. Full depth moves pitch two octaves either way. The other
targets move across their whole range; on volume, full depth goes from silence to +6 dB.

## Presets

Init, Filter Bass, Saw Lead, Square Bass, PD Keys, FM Piano, FM Bells, Terrain Lead, String Ensemble, Chip Arp, Fold
Bass, FM Pluck, Formant Voice, Drawbar Organ, Wavetable Pad, Chord Stab, Speech, Swarm Pad, Noise Sweep, Particle
Drops, Plucked String, Modal Bell, Kick, Snare, Hi-Hat: the factory patches of the MPC Plaits plug-in, value for value,
but for four changed in 0.1.8. FM Bells plays the second 6-op bank's tubular bells (HARMONICS 0.69, MORPH 0.5; its
old values picked a patch that plays an octave below the key). Drawbar Organ plays the Harmonic model's organ output
(AUX), in Drone, an octave down so that the key is the 8' drawbar, with velocity all but flat. String Ensemble plays
octaves on each key (HARMONICS 0.04; at 0.5 each key played a minor ninth chord, which clashed when chords were
played). String Ensemble and Wavetable Pad let go sooner: Env 1's release is 400 and 500 ms (it was 1.4 and 1.8 s,
which rang for 11 and 14 s).

Four additional percussion patches use the same drum models. **Deep Kick** has a lower fundamental and longer
body than Kick. **Dry Snare** brings out the lower drum head and shortens the noise tail. **Sizzle Closed** and
**Sizzle Open** move the metallic noise higher, with a short tick and a longer wash respectively. Try MIDI note
36 for the kick, 53 for the snare and 60 for both hats. All four play chromatically.

The controls were fitted to the median energy decay and spectral balance of 40 drum hits (16 kicks, 16 snares, five
closed hats and three open hats). Only synthesis settings are stored. The first 25 presets retain their keys,
order and sounds.

`./build.sh` writes a demo of each to `build/preset-*.wav`.

## How it compares with the plug-in it follows

Nexus was checked against the MPC Plaits plug-in. Both were rendered from the same note scripts at 44.1 kHz and
measured: pitch traces, level envelopes and filter spectra (`tests/render.cpp` renders Nexus from those scripts).

**Measured equal:**
- the tuning
- the modulation depths and the attenuverter curve
- the pressure and velocity curves
- bend and Slide/Tie
- glide
- unison detune and spread
- the four amp modes
- the retrigger rate
- the LFO shapes
- the cycle's shapes
- the filter's cutoff, modes and resonance
- the original presets' level (within about a decibel, excluding the four changed in 0.1.8)

**Where they differ:**
- That plug-in runs Plaits at the host's rate as if it were 44.1 kHz, so at 48 kHz every note plays 147 cents
  sharp and at 96 kHz more than an octave sharp. Nexus is in tune at any rate.
- Its attack is a slow exponential that does not reach the decay stage when the attack is long (a 300 ms attack is
  still rising after a second). Nexus's reaches full level at the attack time, then decays to sustain.
- Its Smooth random smooths over only about 10 ms, even at full slew; Nexus's glides over Slew's share of each tick.
  Its Drift is very small at low rates; Nexus's wanders about as fast as RATE.
- The shared synced LFOs follow the song's position while it plays (unless RETRIG is on).

## Building and testing

Built and tested in Melodee's build image (Debian bookworm, g++ 12) in the Colima profile `melodee`:

    ./build.sh               # build/Nexus.clap, then the tests and the fingerprint
    ./build.sh sanitize      # the host tests against an AddressSanitizer + UBSan build
    tools/bench.sh           # instructions a block (callgrind): worst, pad, typical, silent, a page frame
                             # (build/bench model:N measures eight voices of model N)
    ./build.sh fingerprint-update   # only after a change meant to change the sound
    ./build.sh render        # build/render: plays a note script (see tests/render.cpp)

- `tests/host.cpp` (734,202 checks):
  - the description and ports
  - every parameter's text both ways, state, presets
  - A4 at 440 Hz at 22.05 to 96 kHz
  - the same output in blocks of 1, 37, 64, 128 and 4096 frames at 44.1 and 48 kHz
  - unison and its detune and spread; the NOTES limit, the eight-voice limit and a key played again
  - Mono, Legato, glide, Slide and Tie
  - MIDI bend, wheel and pressure; the channel modes; chokes and the sustain pedal
  - the modulation depths, the four amp modes and the retrigger rate
  - Chiptune played with a trigger: a key let go goes quiet and frees its voice in Gate, Ping and Env, with TRIG and
    without, Chip Arp and the pedal too; a Ping tap rings as a held key does; a voice used again stays closed until
    its strike; a key pressed again, or MODEL or AMP moved away and back, while a note closes does not open it; the
    same at any block size
  - every model at default and extreme settings, the output within +-1
  - a 6-op FM model taking over from another model: the output stays finite after a sounding Particle voice, and
    the next note is the same, sample for sample, whatever model the voice played before, a 6-op one too; a 6-op
    note choked, silenced or with its model changed under it and back: the next two notes are the same, sample for
    sample, as in an instance that never played
  - every model, and presets, filter modes and AMP modes, changed under held keys: no step beyond the sound's own, the
    same at any block size, nothing left behind after All Sound Off
  - edges: values queued over a reset, a key replayed while it rings under NOTES, pedal notes let go before held
    keys, notes shorter than a block, a slide off a pedal-held voice, a glide set with its note, unison raised under
    Mono, the filter coming back in
  - a second review: values queued before a deactivation, the note let go when a chord outruns the voices in
    one block, Reset All Controllers and the pedal, sleeping in small host blocks, a key replayed after unison was
    lowered, note-offs by CLAP note id, NOTES 2 holding two of four keys struck on one frame
  - a third review: the output within +-1 and untouched below about -2 dBFS, a held note's id still known after 32 more
    notes, chokes and All Sound Off fading within a block instead of stepping
  - a key let go and pressed again in one frame; the vendored models' table lookups under hard modulation; the page
    at rest once the host stops calling; a host value over the page's edit in the same block or flush
  - sleeping when silent
  - a Random LFO locked to the song's sixteenths: the same value on each as with a straight place, with the place up
    to 0.002 of a quarter off (also in parts), swing 60's ticks and run twice a block, at 127 and 40 BPM; a place
    moved back under a 64th note held, over it a new cycle
  - the page (its pictures in `build/`)
  - no hardware names in what a player reads; the reported delay against rendered onsets; a flood past the event
    queue sounding the same at any block size; states claiming another version refused
- `tests/fingerprint.cpp`: a hash of every output sample over 71 scenarios: each preset and each model, the voice
  modes, Slide and Tie, the modulators, the filters, held Chiptune notes (recorded from 0.1.7), three other rates
  and four block sizes.
- In Melodee's own host: `clap_check` (loads and plays it as Melodee does) and `melodee --melodee-plugin-screen`
  (its page in Melodee's screen, the K1-K3 bindings).

**Cost.** Measured with callgrind, in 128-frame blocks at 48 kHz. A block is about 4.8 million cycles on the MPC's
1.8 GHz A55.

| Case | Instructions a block |
|---|---|
| Worst: eight 6-op FM voices, every route on, a resonant filter | 590,300 (about 12 % of one core) |
| Pad: the Wavetable Pad, four notes | 241,400 |
| Typical: the Saw Lead playing a line | 117,100 |
| Silent | 10,900 |

Eight voices of one model (eight keys held, `bench model:N`) cost from about 225,000 instructions a block (Chiptune,
Speech: 4.7 % of a core) to 620,000 (Particle: 12.9 %); most models sit between 7 and 12 %.

At other host rates the resampler adds a little: the pad costs 97 million instructions a second at 44.1 kHz (Melodee's
default) against 91 million at 48 kHz, where samples pass as they are. Silent, the resampler skips its work.

The MODEL page averaged about 100,000 instructions per painted frame in the four-second pad benchmark. Silent voices cost nothing. When everything is silent,
the plug-in tells the host it may sleep.

**Delay and tail.** A note sounds after a fixed delay the plug-in reports to the host: 83 samples at 44.1 kHz, 71 at
48 kHz, 176 at 96 kHz (the resampler's reach, the module's four-block trigger delay and up to one 12-sample tick,
measured against rendered onsets). The reported tail is unbounded: at their longest, a modal resonator rings past
200 seconds, an envelope release past 57 seconds, and an inharmonic string still sounds minutes after its key.

## Build for SP-16

The SP-16 edition, **0.1.12-sp16.2**, is the same engine, parameters, ids, presets and state as the MPC edition (one
CLAP id, `com.hdslave.nexus`), compiled with `NEXUS_SP16` for DriftOS on the SP-16: ARMv7-A, Cortex-A9, NEON, softfp,
glibc 2.13, with libstdc++ and libgcc linked in. In place of the MPC page it has an SP-16 page (`org.sixteen.screen/2`,
and `/1` for older hosts): a 780 × 285 panel in the MPC page's colours, with the same seven tabs, the six encoder
cards, touch editing and DriftOS's encoder pages ([control guide](docs/control-guides/sp16/README.md)). Several things
differ from the MPC edition (all keeping the same sound to the bit against the four-voice fingerprints):

- **Four voices, not eight** (since 0.1.10-sp16.1). NOTES and UNISON go up to 4; a state or preset saved with 5 to 8
  (from the MPC, or String Ensemble's NOTES 6) loads as 4, and once all four are busy a new note takes a voice still
  ringing out. Eight voices of the heaviest models cost too much for the unit's one audio core (see the cost below).
  23 of the 67 SP-16 fingerprints changed with it, exactly the scenarios that sounded more than four voices.
- **NEON resampler, 44.1 kHz table, and modal resonator** (since 0.1.10-sp16.1 / 0.1.10-sp16.3), where the FPSCR rounds
  as NEON does (to nearest, flushing subnormals, as each block sets it): at 44.1 kHz a pre-interpolated 147-phase
  resampler table avoids per-sample phase interpolation, and `ResonatorSvf<4>::Process` runs its four modal filter
  lanes in NEON preserving the exact scalar reduction order (`third_party/eurorack/NOTES.md`). Plaits' random state is
  also defined inline on 32-bit ARM, and the SP-16 engine shares filter/pan/LFO-sine caches and skips redundant work on
  silent or unrouted paths.
- **Legato strikes a repeated key** (since 0.1.12-sp16.2). The held key played again, a new note with its own id,
  strikes and does not only take the voice over. A glide between two keys has no new strike, as on the MPC. No
  fingerprint moved.
- **Notes of one key end one by one** (since 0.1.12-sp16.2). A pad played and lifted on the key of a held step ends
  its own note only: the key sounds until the last note on it ends.
- **Nothing of the MPC's page** (since 0.1.12-sp16.2): `melodee.screen/1` is not compiled in, and the ZIP holds the
  SP-16 guide and notices alone.

Not yet run on an SP-16.

Built in the SP-16 toolchain image (`sp16-toolchain:gcc11-egl`) in the Colima `default` profile (`colima`):

    NEXUS_IMAGE=sp16-toolchain:gcc11-egl ./build.sh -j2 sp16-test sp16-preview
    tools/package-sp16.sh ~/src/sp16plugins

- `make sp16` builds `build/Nexus-sp16.clap` for the unit; `make sp16-preview` an arm64 Linux copy for DriftOS's desktop
  preview, `build/preview/data/driftos/Plugins/Nexus.clap`. `tools/package-sp16.sh` writes the release ZIP,
  `build/Nexus-<version>-SP-16.zip`. Its contents, `Nexus.clap` and the `Nexus` folder with the guide and licences, are
  dragged into the stick's `Plugins` folder.
- `make sp16-test` checks the unit binary's glibc versions (`sp16-check-glibc`) and runs, under `qemu-arm -cpu
  cortex-a9` with the SP-16 sysroot:
  - `tests/sp16.cpp`: the 29 encoder pages (every parameter on one, no id twice in a page); a drag in all four
    directions and a tap on every control of every bank, every matrix cell and name, and every model tile, each
    changing that parameter alone, in one gesture that begins and ends; a tap that drifts up to 25 pixels on a choice
    or a route; a tap on any tab or bank suggesting its encoder page; closing the page, or loading a preset, in
    the middle of a drag; the selector; a state saved after page edits and loaded again; two notes of one key told
    apart by id; edit-queue/flush/reset/deactivate/expression/touch-bounds regressions; the redraw requests (at once after a touch, from the timer only when pixels would change, none
    while nothing changes); and every frame painted only inside the canvas, its dirty rectangles covering every
    changed pixel, the page built from them matching a full paint. It writes the panel's pictures to `build/sp16/`.
  - `tests/host.cpp`, the MPC edition's tests, on the unit binary (all but the MPC page's own test), plus the four
    voices: the 1-4 ranges, a preset saved with NOTES 6 loading as 4, and a fifth key over four ringing tails
    stopping one of them; and the held key struck again in Legato. Tests that need six or eight voices take unison 2 or 1 there.
  - the sound's fingerprint against `tests/fingerprint-sp16.txt` (71 hashes; the ARMv7 build's output differs from
    the MPC build's in the last bits, so it has hashes of its own). `make sp16-fingerprint-update` writes them again,
    only after a change meant to change the sound.
- `make sp16-neon-parity` builds the unit binary without NEON (`-DNEXUS_NO_NEON` on `nexus.cpp` and `resonator.cc`) and checks it against the
  fingerprints, then renders all 71 scenarios with the FPSCR rounding toward +infinity, where the NEON build must
  fall back to the scalar loop, and requires both builds' hashes to match. A build taking NEON whatever the rounding
  mode fails it.
- `make sp16-sanitize` runs `tests/sp16.cpp` and `tests/host.cpp` built with `-DNEXUS_SP16` under AddressSanitizer and UBSan.
- Each test in `tests/sp16.cpp` was seen to fail on at least one build broken on purpose (among them a gesture that
  never ends, a page with a parameter twice, a frame that reports only its first dirty rectangle, a region drawn past
  the canvas, touches not scaled to a smaller canvas, and each of the 0.1.10-sp16.3 bug-fix regressions); the fingerprint fails on a build whose volume is 0.02 % louder.
- The sp16plugins checker (`sp16plugins-check --unit` and `--zip`) passes (43 passed, 0 failed on `--unit`; 1 passed, 0 failed on `--zip`), with one warning SPEC 11.6 allows: after
  the plug-in sleeps and wakes, a free-running modulation's phase differs from processing every block.

**Cost on the SP-16.** Guest instructions a 64-frame callback at 44.1 kHz (DriftOS's block), counted under qemu-arm
(Cortex-A9) around each process call of the unit binary (`tools/bench-sp16.sh`: `tests/sp16-bench.cpp` and the QEMU
plug-in `tools/qemu-callback-count.c`; QEMU's `qemu-plugin.h` is not part of this repository). The average and the
largest of 344 callbacks, after 48 to settle; a callback has 1,451 µs, about 1.45 million cycles at 996 MHz.
0.1.10-sp16.3 (vs 0.1.10-sp16.1):

| Scene | Average | Largest |
| --- | ---: | ---: |
| Silent (the plug-in sleeps) | 8,581 | 8,741 |
| One voice, the cheapest model (Chiptune) to the dearest (Particle) | 34,235 to 67,372 | 35,070 to 69,281 |
| Saw Lead playing a line (`typical`) | 94,162 | 98,560 |
| Wavetable Pad, four keys (`pad`) | 159,822 | 164,883 |
| Four keys held: Chiptune, Speech | 87,846, 91,277 | 90,559, 94,873 |
| Four keys held: the three 6-op FM models | 125,928 to 126,736 | 129,843 to 130,695 |
| Four keys held: Chords, String Mach | 189,530, 198,508 | 195,638, 205,003 |
| Four keys held: Inharm String, Modal Reso | 193,979, 161,520 | 200,201, 166,686 |
| Four keys held: Particle | 218,955 | 226,058 |
| Eight keys struck in one callback: Particle | 206,714 | 228,104 |
| 6-op FM, unison 8 asked (4 here) on one key, every route and assign at 0.2, resonant filter (`worst`) | 242,353 | 253,643 |

In 0.1.10-sp16.1 (four voices, before the 0.1.10-sp16.3 optimizations), `worst` averaged 397,175 (max 423,931),
`model:20:4` (Modal Reso) 241,022 (max 249,072), `pad` 169,875 (max 175,241), `typical` 103,911 (max 108,762), and
`silent` 11,532 (max 12,216). 0.1.9-sp16.1, with eight voices and before the speed-ups, peaked at 167,831 on the line,
234,794 on the pad, 640,381 with eight Particle voices, 643,750 striking them, and 867,480 in the worst case; the
0.1.9-sp16.1 speed-ups alone (eight voices) brought those to 110,069, 176,568, 448,534, 450,399 and 808,187, with the same output.

The owner's other SP-16 plug-ins peak at about 200,000 to 330,000; four voices of every model and even the worst case
now sit inside or below that range. How many cycles an instruction takes on the unit is not known from this, so
whether it fits beside DriftOS's own work has to be measured on an SP-16. About 11,300 of each sounding callback at
44.1 kHz is the resampler from the engine's 48 kHz (`BENCH_RATE=48000`: one 6-op voice costs 32,984 instead of
44,318). The counts include the libm calls made on the audio path, run in the toolchain sysroot's libm, which may not
be the unit's.

## Licence

The Plaits and stmlib code is MIT (Emilie Gillet,
`licenses/LICENSE-MIT-mutable-instruments.txt`; changes listed in `third_party/eurorack/NOTES.md`). The page's
font is Departure Mono (SIL Open Font License, `licenses/OFL-departure-mono.txt`); the SP-16 page's is Barlow
SemiBold (SIL Open Font License, `licenses/OFL-barlow.txt`). The CLAP headers are MIT (`third_party/clap/LICENSE`),
`src/melodee_screen.h` is MIT, and so are the SP-16 screen headers (`licenses/MIT-sp16plugins.txt`). The SP-16 binary
contains the GCC runtime libraries (GPL-3.0 with the GCC Runtime Library Exception). See `THIRD_PARTY.md`.

"Plaits" and "Mutable Instruments" name where the code comes from. Nexus is not made or endorsed by Mutable
Instruments or by the author of the MPC Plaits plug-in.
