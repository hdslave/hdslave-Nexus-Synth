# Nexus controls on MPC Sample

Play 24 macro-oscillator models with polyphonic voices, envelopes and assignable modulation.

Interface version **0.1.10**. Use Minus and Plus for pages. Turn the wheel to select a control, then change it with K1 or push and turn the wheel.

[![Nexus on MPC Sample with labeled controls](overview.webp)](overview.webp)

<details>
<summary>Read the image labels as text</summary>

**Choose a synthesis model and play it**

| Control | What it does |
| --- | --- |
| Model selector | K1 selects a Plaits model. The number and bank grid follow the selection. |
| Frequency | Transpose the oscillator in semitones relative to incoming notes. |
| Attenuverters | Set signed envelope modulation of timbre, pitch and morph. Their roles vary by model. |
| Model name | The header gives the synthesis model in use. |
| Output scope | The trace shows the sounding waveform while a note plays. |
| Model macros | Harm, Timbre and Morph display their model-specific functions below the values. |

**Enable a modulation route**

| Control | What it does |
| --- | --- |
| Sources | The rows carry LFO 1, envelope 2, Cycle and Random. A small meter shows each source’s level. |
| Selected route | The frame marks the LFO 1 to pitch route. Turn K1 to set its depth. |
| Route polarity | A positive amount follows the source. A negative amount inverts its effect. |
| Destinations | Columns feed pitch, harmonics, timbre and morph. |
| Route switch | Select a cell and press Shift with Push to toggle it. OFF mutes the route and preserves its depth. |
| Knob assignments | K1–K3 change the highlighted route and the next two in the list. |

**Build an assignment in the four-by-four matrix**

| Control | What it does |
| --- | --- |
| Source selector | Select S1–S4 at the left and choose a modulator for that row. |
| Live source level | The green bar shows the current value of the source on that row. |
| K1 assignment | The first destination is selected here. K1 changes its target. |
| Destination selector | Select D1–D4 and choose which parameter each column changes. |
| Route depth | Select an intersection to change how strongly its source moves its destination. |
| Route enable | Shift and Push on a selected intersection toggles that route while retaining its amount. |

</details>

## Parameter sheets

[Model through Voice](#controls-01) · [Envelopes through LFOs](#controls-02) · [Cycle and Random through Modulation](#controls-03) · [Assign matrix](#controls-04)

<a id="controls-01"></a>

## Model through Voice

[![Nexus control assignments for Model, Voice](controls-01.webp)](controls-01.webp)

<details>
<summary>Read the image labels as text</summary>

**Model**

| Control | What it does |
| --- | --- |
| How to use it | Use Minus and Plus for pages. Turn the wheel to select a control, then change it with K1 or push and turn the wheel. |
| K1 · Model | Choose one of 24 Plaits synthesis models. |
| K2 · Frequency | Transpose the oscillator by semitones. |
| K3 · Harmonics | Adjust the model’s harmonic structure. Its role is printed below HARM. |
| K1 · Timbre | Change the model’s tone using the function shown below TIMBRE. |
| K2 · Morph | Change the model’s shape using the function shown below MORPH. |
| K3 · Timbre Att | Set the signed depth of the internal envelope on timbre. |
| K1 · FM Att | Set envelope depth on pitch. In Drone mode it fine-tunes pitch. |
| K2 · Morph Att | Set the signed depth of the internal envelope on morph. |
| K3 · Amp | Choose Gate, Ping, Env or Drone to determine how notes open the voice. |
| K1 · LPG Color | Set the brightness and character of the low-pass gate. |
| K2 · LPG Decay | Set how long the gate and internal modulation decay. |
| K3 · Out/Aux | Crossfade between the model’s main and auxiliary outputs. |

**Voice**

| Control | What it does |
| --- | --- |
| How to use it | Use Minus and Plus for pages. Turn the wheel to select a control, then change it with K1 or push and turn the wheel. |
| K1 · Voice Mode | Choose polyphonic, mono or legato voice behavior. |
| K2 · Notes | Set the maximum number of simultaneous notes. |
| K3 · Unison | Layer several voices on each note. |
| K1 · Detune | Spread the tuning of stacked voices. |
| K2 · Spread | Spread unison voices across the stereo field. |
| K3 · Pan | Position the sound in the stereo field. |
| K1 · Glide | Set the time taken to slide between notes. |
| K2 · Bend Range | Set the maximum pitch-wheel bend in semitones. |
| K3 · Vel Curve | Shape how playing velocity maps to expression. |
| K1 · AT Curve | Shape the response to incoming aftertouch. |
| K2 · Filter | Choose the output filter mode. |
| K3 · Cutoff | Move the filter’s cutoff frequency. |
| K2 · Resonance | Emphasize frequencies around the cutoff. |
| K3 · Velocity to Timbre | Set how strongly velocity changes each note’s timbre and in which direction. |

</details>

<a id="controls-02"></a>

## Envelopes through LFOs

[![Nexus control assignments for Envelopes, LFOs](controls-02.webp)](controls-02.webp)

<details>
<summary>Read the image labels as text</summary>

**Envelopes**

| Control | What it does |
| --- | --- |
| How to use it | Use Minus and Plus for pages. Turn the wheel to select a control, then change it with K1 or push and turn the wheel. |
| K1 · Env1 Attack | Set the time from note-on to peak. |
| K2 · Env1 Decay | Set the time from the peak to sustain. |
| K3 · Env1 Sustain | Set the envelope level held while the note sounds. |
| K1 · Env1 Release | Set how long the envelope falls after note-off. |
| K2 · Env1 Retrig | Choose whether new notes restart this envelope. |
| K3 · Volume | Set the final output level. |
| K1 · Env2 Attack | Set the time from note-on to peak. |
| K2 · Env2 Decay | Set the time from the peak to sustain. |
| K3 · Env2 Sustain | Set the envelope level held while the note sounds. |
| K1 · Env2 Release | Set how long the envelope falls after note-off. |
| K2 · Env2 Retrig | Choose whether new notes restart this envelope. |
| K3 · Trig Rate | Set the rate at which held notes retrigger. |

**LFOs**

| Control | What it does |
| --- | --- |
| How to use it | Use Minus and Plus for pages. Turn the wheel to select a control, then change it with K1 or push and turn the wheel. |
| K1 · LFO1 Shape | Choose the waveform for this LFO. |
| K2 · LFO1 Rate | Set the free-running cycle speed. |
| K3 · LFO1 Phase | Set the starting position of the periodic waveform. |
| K1 · LFO1 Sync | Lock the cycle speed to song tempo. |
| K2 · LFO1 Div | Choose one beat division per synced cycle. |
| K3 · LFO1 Retrig | Restart this LFO when a new note is played. |
| K1 · LFO2 Shape | Choose the waveform for this LFO. |
| K2 · LFO2 Rate | Set the free-running cycle speed. |
| K3 · LFO2 Phase | Set the starting position of the periodic waveform. |
| K1 · LFO2 Sync | Lock the cycle speed to song tempo. |
| K2 · LFO2 Div | Choose one beat division per synced cycle. |
| K3 · LFO2 Retrig | Restart this LFO when a new note is played. |
| K2 · LFO1 Per Voice | Give each voice its own modulation cycle. |
| K3 · LFO2 Per Voice | Give each voice its own modulation cycle. |

</details>

<a id="controls-03"></a>

## Cycle and Random through Modulation

[![Nexus control assignments for Cycle and Random, Modulation](controls-03.webp)](controls-03.webp)

<details>
<summary>Read the image labels as text</summary>

**Cycle and Random**

| Control | What it does |
| --- | --- |
| How to use it | Use Minus and Plus for pages. Turn the wheel to select a control, then change it with K1 or push and turn the wheel. |
| K1 · Cycle Rise | Set the time for the looping envelope to rise. |
| K2 · Cycle Fall | Set the time for the looping envelope to fall. |
| K3 · Cycle Shape | Choose the curve of the rising and falling segments. |
| K1 · Cycle Bipolar | Switch between positive-only and positive/negative modulation. |
| K2 · Cycle Retrig | Restart the rise when a new note is played. |
| K3 · Random Mode | Choose stepped, smooth or drifting random modulation. |
| K1 · Random Rate | Set the free-running speed of the random generator. |
| K2 · Random Slew | Set how much of a tick is spent gliding to the next value. |
| K3 · Random Sync | Use song tempo for random-generator timing. |
| K2 · Random Div | Choose the length of a synced random tick. |
| K3 · Random Retrig | Start with a new random value when a note is played. |

**Modulation**

| Control | What it does |
| --- | --- |
| How to use it | Read the fixed matrix by source row and destination column. Signed amounts set the direction and depth. Shift and Push on a cell toggles its route. |
| K1 · LFO1 > PITCH | Set the strength and direction of LFO1 modulation on pitch. |
| K2 · LFO1 > HARM | Set the strength and direction of LFO1 modulation on harm. |
| K3 · LFO1 > TIMBRE | Set the strength and direction of LFO1 modulation on timbre. |
| K1 · LFO1 > MORPH | Set the strength and direction of LFO1 modulation on morph. |
| K2 · ENV2 > PITCH | Set the strength and direction of ENV2 modulation on pitch. |
| K3 · ENV2 > HARM | Set the strength and direction of ENV2 modulation on harm. |
| K1 · ENV2 > TIMBRE | Set the strength and direction of ENV2 modulation on timbre. |
| K2 · ENV2 > MORPH | Set the strength and direction of ENV2 modulation on morph. |
| K3 · CYC > PITCH | Set the strength and direction of CYC modulation on pitch. |
| K1 · CYC > HARM | Set the strength and direction of CYC modulation on harm. |
| K2 · CYC > TIMBRE | Set the strength and direction of CYC modulation on timbre. |
| K3 · CYC > MORPH | Set the strength and direction of CYC modulation on morph. |
| K1 · RND > PITCH | Set the strength and direction of RND modulation on pitch. |
| K2 · RND > HARM | Set the strength and direction of RND modulation on harm. |
| K3 · RND > TIMBRE | Set the strength and direction of RND modulation on timbre. |
| K3 · RND > MORPH | Set the strength and direction of RND modulation on morph. |

</details>

<a id="controls-04"></a>

## Assign matrix

[![Nexus control assignments for Assign matrix](controls-04.webp)](controls-04.webp)

<details>
<summary>Read the image labels as text</summary>

**Assign matrix**

| Control | What it does |
| --- | --- |
| How to use it | Choose four destinations across the top and four sources down the side. The sixteen intersections set signed route depths. Shift and Push on a cell switches that route on or off. |
| K1 · Dest 1 | Choose the parameter for destination column 1. |
| K2 · Dest 2 | Choose the parameter for destination column 2. |
| K3 · Dest 3 | Choose the parameter for destination column 3. |
| K1 · Dest 4 | Choose the parameter for destination column 4. |
| K2 · Source 1 | Choose the modulator for source row 1. |
| K3 · S1 > D1 | Set the strength and direction of S1 modulation on d1. |
| K1 · S1 > D2 | Set the strength and direction of S1 modulation on d2. |
| K2 · S1 > D3 | Set the strength and direction of S1 modulation on d3. |
| K3 · S1 > D4 | Set the strength and direction of S1 modulation on d4. |
| K1 · Source 2 | Choose the modulator for source row 2. |
| K2 · S2 > D1 | Set the strength and direction of S2 modulation on d1. |
| K3 · S2 > D2 | Set the strength and direction of S2 modulation on d2. |
| K1 · S2 > D3 | Set the strength and direction of S2 modulation on d3. |
| K2 · S2 > D4 | Set the strength and direction of S2 modulation on d4. |
| K3 · Source 3 | Choose the modulator for source row 3. |
| K1 · S3 > D1 | Set the strength and direction of S3 modulation on d1. |
| K2 · S3 > D2 | Set the strength and direction of S3 modulation on d2. |
| K3 · S3 > D3 | Set the strength and direction of S3 modulation on d3. |
| K1 · S3 > D4 | Set the strength and direction of S3 modulation on d4. |
| K2 · Source 4 | Choose the modulator for source row 4. |
| K3 · S4 > D1 | Set the strength and direction of S4 modulation on d1. |
| K1 · S4 > D2 | Set the strength and direction of S4 modulation on d2. |
| K2 · S4 > D3 | Set the strength and direction of S4 modulation on d3. |
| K3 · S4 > D4 | Set the strength and direction of S4 modulation on d4. |

</details>

[Back to the project README](../../../README.md)
