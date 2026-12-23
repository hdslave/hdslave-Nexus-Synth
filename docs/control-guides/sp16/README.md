# Nexus controls on the SP-16

Play 24 macro-oscillator models as a polyphonic synthesizer, with two envelopes, two LFOs, a cycling envelope, a
random source, a filter and two modulation matrices.

Version **0.1.11-sp16.2**, for DriftOS's `org.sixteen.screen/2` page (and `/1` on older hosts). The six
encoders play the six cards along the bottom. Not yet run on an SP-16.

[![The MODEL tab: the model grid, the model's name and its six macros](panel-model.png)](panel-model.png)

## Finding a control

- **Tabs** along the top choose a group: MODEL, VOICE, ENV, LFO, CYCLE, MOD and ASSIGN. Each group keeps the bank you
  last chose in it.
- **Banks** under the tabs choose the six controls on the cards and the encoders. DriftOS's encoder page follows the
  bank on screen.
- **The selector:** turning it steps through the models (past the last one back to the first); pushing it steps
  through the tabs.
- Tap the tab or bank already on screen to bring the encoders back to it from another page.
- **The model** and the four voice lights stay at the top right on every tab. The SP-16 edition has four voices:
  NOTES and UNISON go up to 4, and a project saved with more opens with 4.

## Changing a value

- **Drag** a card up or right to raise its value, down or left to lower it. A drag starts after about 18 pixels, so a
  finger resting on a card changes nothing. A full sweep of a continuous control takes about 240 pixels beyond that;
  a stepped control moves one step every 12 pixels, a choice one every 16.
- **Tap** a choice (a switch, a mode, a shape) to take its next value. A tap on a knob changes nothing. A choice, and a
  cell of a matrix, still counts a tap when the finger drifts up to 25 pixels, so a drag starts there after that.
- An edit is one gesture for the host, from its first change until the finger lifts, and it marks the project changed.
  Loading a preset or a project in the middle of a drag ends the drag.

## The tabs

| Tab | Banks | The picture |
| --- | --- | --- |
| MODEL | MODEL: model, frequency, HARM, TIMBRE, MORPH, AUX · LPG: the three attenuverters, AMP mode, colour and decay | MODEL: all 24 models; tap one to choose it. LPG: the output while a note sounds |
| VOICE | VOICE: mode, notes, unison, detune, spread, glide · PLAY: bend range, velocity and pressure curves, velocity to timbre, pan · FILTER: mode, cutoff, resonance | The voices (a bar each, with the keys held) and the filter's response; tap either for its bank |
| ENV | ENV 1 (amp): attack, decay, sustain, release, retrigger, volume · ENV 2 (mod): the same with the retrigger rate | Both envelopes' shapes; tap either for its bank |
| LFO | LFO 1, LFO 2: shape, rate, sync, division, phase, retrigger · PER VOICE: an LFO for each voice, for each LFO | Both LFOs' waves with their rates and, while a note plays, where each one is |
| CYCLE | CYCLE: rise, fall, shape, bipolar, retrigger · RANDOM: mode, rate, sync, division, slew, retrigger | The cycling envelope and the random source's recent values |
| MOD | A bank for each source (LFO 1, ENV 2, CYCLE, RANDOM) with its four routes and two of its own controls, and a bank of each source's on/off switches | The 4 × 4 route matrix: drag a cell for its amount, tap it to switch the route on or off; tap a source's name for its bank |
| ASSIGN | SRC 1 to SRC 4: a source and its four amounts · DEST: the four destinations · SRC 1 ON to SRC 4 ON: the switches | The 4 × 4 assign matrix: drag a cell for its amount, tap it to switch it; drag or tap a source or destination name to change it |

## Voice modes

**Mono** strikes on every key. **Poly** plays up to NOTES keys. **Legato** glides from a held key to another with no new
strike. The held key played again is a new note and strikes, so repeated pads or steps on one key are always heard, even
when their lengths overlap.

## Pictures

| | |
| --- | --- |
| [![MODEL tab, LPG bank](panel-lpg.png)](panel-lpg.png) | [![VOICE tab](panel-voice.png)](panel-voice.png) |
| [![ENV tab](panel-env.png)](panel-env.png) | [![LFO tab](panel-lfo.png)](panel-lfo.png) |
| [![CYCLE tab](panel-cycle.png)](panel-cycle.png) | [![MOD tab](panel-mod.png)](panel-mod.png) |
| [![ASSIGN tab](panel-assign.png)](panel-assign.png) | |

The pictures are the plug-in's own frames, written by its tests (`make sp16-test`) while the Wavetable Pad preset
plays a four-note chord.

## Encoder pages

DriftOS's encoders reach every parameter through 29 pages of six controls, each named by its tab and bank. The page
on the encoders follows the bank on screen.

| Tab | Pages (the six encoders) |
| --- | --- |
| MODEL | MODEL (model, frequency, HARM, TIMBRE, MORPH, AUX) · LPG (timbre, FM and morph attenuverters, AMP, colour, decay) |
| VOICE | VOICE (mode, notes, unison, detune, spread, glide) · PLAY (bend, velocity curve, pressure curve, velocity to timbre, pan) · FILTER (mode, cutoff, resonance) |
| ENV | ENV 1 (attack, decay, sustain, release, retrigger, volume) · ENV 2 (attack, decay, sustain, release, retrigger, retrigger rate) |
| LFO | LFO 1, LFO 2 (shape, rate, sync, division, phase, retrigger) · LFO PER VOICE (LFO 1, LFO 2) |
| CYCLE | CYCLE (rise, fall, shape, bipolar, retrigger) · RANDOM (mode, rate, sync, division, slew, retrigger) |
| MOD | MOD LFO 1 (four route amounts, LFO 1 rate and shape) · MOD ENV 2 (four amounts, ENV 2 attack and decay) · MOD CYCLE (four amounts, rise, fall) · MOD RANDOM (four amounts, random rate and mode) · MOD LFO 1 ON to MOD RANDOM ON (each source's four route switches) |
| ASSIGN | ASSIGN SRC 1 to SRC 4 (the source and its four amounts) · ASSIGN DESTS (the four destinations) · ASSIGN SRC 1 ON to SRC 4 ON (each source's four switches) |
