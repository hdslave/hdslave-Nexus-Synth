# Third-party code and type

| Material | Origin and use |
|---|---|
| Plaits DSP | Mutable Instruments' Plaits, by Emilie Gillet, MIT licence: the 24 synthesis models, the internal decay envelope, the low-pass gate and the output stage, from [pichenettes/eurorack](https://github.com/pichenettes/eurorack) (commit in `third_party/eurorack/SOURCE.txt`). `src/plaits_voice.*` adapts the module's voice to a plug-in (float output, no flash user data). [Licence](licenses/LICENSE-MIT-mutable-instruments.txt) · [What changed](third_party/eurorack/NOTES.md) |
| stmlib | Emilie Gillet's DSP and utility library, MIT licence, from [pichenettes/stmlib](https://github.com/pichenettes/stmlib) at the commit eurorack pins. [Licence](licenses/LICENSE-MIT-mutable-instruments.txt) |
| CLAP headers | The CLAP plug-in API, MIT licence. [Licence](third_party/clap/LICENSE) |
| Departure Mono | Copyright 2022-2024 Helena Zhang. SIL Open Font License 1.1. The page's glyphs (`src/ui/font.h`). [Licence](licenses/OFL-departure-mono.txt) |
| `src/melodee_screen.h` | Melodee screen SDK by Kerem Kiliç (Ellic Studio), [MIT licence](licenses/MIT-melodee-screen.txt). |
| SP-16 screen headers | `third_party/sp16plugins/sixteen/screen.h` (`org.sixteen.screen/2`) and `screen-v1.h` (`org.sixteen.screen/1`), unchanged from the sp16plugins standard 0.2 (`7e9603d`), MIT licence. [Licence](licenses/MIT-sp16plugins.txt) |
| Barlow SemiBold | Copyright 2017 The Barlow Project Authors. SIL Open Font License 1.1. The SP-16 page's glyphs (`src/ui/sp16_font.h`, made from `assets/fonts/Barlow-SemiBold.ttf` by `tools/sp16_font.py`). [Licence](licenses/OFL-barlow.txt) |
| GCC runtime libraries | libstdc++ and libgcc, linked into the plug-in binaries. GPL 3.0 with the GCC Runtime Library Exception. [GPL](licenses/GPL-3.0.txt) · [Exception](licenses/GCC-runtime-exception.txt) |

"Plaits" and "Mutable Instruments" are named only to say where the code comes from; Nexus is not made or endorsed
by Mutable Instruments.
