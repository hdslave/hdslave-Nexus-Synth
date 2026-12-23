# Changes made to the vendored sources

- `stmlib/utils/random.h`, `random.cc`: the shared random state is `thread_local` (each Nexus voice saves and restores
  it around its render, so voices are independent and the output is the same however a host threads its plug-ins).
- `plaits/dsp/dsp.h`: `kCorrectedSampleRate` is 48000 Hz. The module's audio clock runs at 47872.34 Hz and the
  firmware tunes to it; Nexus runs at a true 48 kHz, so with the module's value every note was 4.6 cents sharp.
- `plaits/dsp/engine2/six_op_engine.cc`: `SixOpEngine::Reset()` (in the module it does nothing) starts the engine
  again as `Init()` left it, without allocating:
  - It clears `acc_buffer_`. The 6-op engines keep the second half of their staggered rendering in that buffer, which
    lies in the RAM all of a voice's engines share, and play it in their next block. After another engine had used
    that RAM, the first block of a 6-op model played what was left there: Particle's diffuser stores 16-bit words, and
    a small negative sample read as the top half of a float is a NaN, which went to the output. After a voice was
    silenced, it played the tail of the note before.
  - It re-initializes both FM voices, the patch quantizer and the active and rendered voice. `LoadUserData()` (called
    with `Reset()` at every model change, and after Nexus silences a voice) unloads the voices' patches, so a voice
    whose note was cut never rendered its gate falling: it kept its gate up and its envelopes at sustain, and the next
    note given to it (the second note after the cut, as the two voices take turns) had no attack and the cut note's
    key and velocity scaling. With some patches that note was silent.
- Lookups that a modulated or smoothed value took past the end of a table. Every sample read inside the tables is as
  before:
  - `plaits/dsp/engine/wavetable_engine.cc`: the wave after the last one of a row, column or bank is that last one. A
    smoothed position can reach 7.0 exactly while it moves; the wave after it was then looked up at entry 256 or later
    of the 256-entry pointer table, and the host crashed. The table now has those neighbours as entries of its own (9
    by 9 by 5, 405 pointers), filled when the model is chosen, so the audio loop holds no index. The allocation asked
    for 64 pointers where 256 are written, so it ran on into the free part of the voice's RAM; it asks for all 405.
  - `plaits/dsp/engine/waveshaping_engine.cc`: the wavefolder's index is kept in an integer's range. At a few Hz, a fast
    move of the pulse width makes the slope oscillator's correction so large that the integer saturated, the fraction
    left over was huge, and the read went far outside the table (a crash). Once a block, the width's move is compared
    with the pitch (`Oscillator::pw()` in `plaits/dsp/oscillator/oscillator.h` is new for this); the samples are looked
    at only after a move fast enough.
  - `plaits/dsp/engine2/wave_terrain_engine.cc`: the wavetable terrain's wave and sample are held to the table (one
    check for a lookup, the holding only off the edge), and the AUX output's sine takes a negative phase
    (`SineAnyPhase`). The path swings past +-1 when its pitch jumps.
  - `plaits/dsp/speech/lpc_speech_synth_controller.cc`: when HARMONICS leaves the word banks for the vowels in
    mid-word, a word frame past the 15 phonemes ends the word, as a change of bank does. The frames after the phoneme
    table were played, up to 14 dB too loud.
  - `plaits/dsp/speech/lpc_speech_synth.h`: the last frame of a table, played without interpolation, is no longer
    paired with the one after the table (its weight was zero).
- `stmlib/dsp/*.py` (table generators) were not copied.

The SP-16 edition (`make sp16`, ARMv7-A) compiles the same sources with one further change. Like the MPC build it
defines `TEST`, so stmlib's ARM inline assembly (`Clip16`, `ClipU16`, `Sqrt`) and its `.ramtext` section are not used.

- `stmlib/utils/random.h`, `random.cc`: on 32-bit ARM only, the `thread_local` random state is defined inline in the
  header (`static inline thread_local`) instead of in `random.cc`. Every voice's render reads and writes it many times;
  defined in another file, accesses went through a thread-local wrapper and `__tls_get_addr` (in the worst block
  measured, eight voices of model 18 under qemu-arm, 3,992 calls fell to 649). Defined inline, the compiler reaches it
  directly. The state, its start value (0x21) and every draw are the same, so the output is the same to the bit. The
  MPC build (64-bit ARM) keeps the original definition.
- `plaits/dsp/physical_modelling/resonator.h`: on 32-bit ARM with NEON (unless `NEXUS_NO_NEON` is defined),
  `ResonatorSvf<4>::Process` runs the four modal filter lanes in NEON when the FPSCR rounds to nearest with flush to
  zero, keeping the exact scalar reduction order `(((0.0f + p0) + p1) + p2) + p3` so every bit matches the VFP path.
  The MPC build (64-bit ARM) keeps the original scalar loop.

Nothing else in `plaits/` or `stmlib/` is changed. Nexus's own adaptation of Plaits' voice is `src/plaits_voice.*`.
