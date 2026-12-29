# hdslave Nexus — macOS (and Windows) Desktop CLAP Plug-in

**Desktop 0.1.11** · Mac [CLAP](https://github.com/hdslave/hdslave-Nexus-Synth/releases/download/desktop-v0.1.11/Nexus-0.1.11-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Nexus-Synth/releases/download/desktop-v0.1.11/Nexus-0.1.11-Windows-x64-CLAP.zip)

Separate desktop CLAP build of **hdslave Nexus** for **FL Studio** (2024+) and any other CLAP host on macOS (Apple Silicon / Intel) and Windows (x64).

![Nexus macro oscillator, envelopes and modulation pages during playback](assets/desktop-preview.webp)

- **Multi-Screen MPC Dashboard:** displays all of hdslave Nexus's native MPC screens simultaneously on one resizable Retina/HiDPI panel (with the hardware `K1`–`K3` footer panels removed) and direct mouse, trackpad, and touch control over every parameter, plot, sequencer, and pad.
- **Standalone from the MPC Sample build:** this directory is completely separate from the MPC Sample build in the repository root (`../src`, `../build.sh`). GitHub releases remain MPC Sample-only for now while the desktop builds are being finalized.

**Velocity to Timbre** is on the **Voice & Filter** tile as **VEL>TIM** in version 0.1.4. Drag the control to set the signed amount. It starts at 0%.

After 0.1.11, for the next version: a panel edit or a learned controller, and a value the host sets later in the same
block for that parameter, left the host showing the older value while Nexus played the host's. The host is no longer
told the older one (the MPC build's 0.1.12 fix). After a state the host loads, it is asked to read the values again. The
models' lookups stay inside their tables, as in the MPC build, whose Plaits sources this one compiles, and a pressure
that is not a number is ignored. A new model, filter mode or AMP mode, or a preset with one, no longer clicks under a held
note: the old sound falls away over 132 samples at 48 kHz, as in the MPC build. `host_test` checks all of these.

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](../LICENSE.txt).

## Build & Install (macOS)

Requires Xcode Command Line Tools and CMake 3.20+ (Ninja optional):

```bash
cd mac-clap
./build-macos.sh
./install-macos.sh
```

`install-macos.sh` builds, ad-hoc signs, tests, and installs `Nexus.clap` to `/Library/Audio/Plug-Ins/CLAP/` (pass `--user` to install to `~/Library/Audio/Plug-Ins/CLAP/`). Quit and reopen FL Studio after reinstalling so macOS reloads the updated bundle.

## Build (Windows x64)

```powershell
cd mac-clap
.\build-windows.ps1
```

Copy `build\windows\clap\Release\Nexus.clap` to `C:\Program Files\Common Files\CLAP\`.
