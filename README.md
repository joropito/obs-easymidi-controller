# EasyMIDI

A third-party MIDI controller plugin for OBS Studio (not affiliated with or endorsed by the OBS Project).

EasyMIDI focuses on simple setup using **device profiles** (so you see *"Button 1"* instead of raw MIDI notes/CCs), **one-click MIDI Learn**, **automatic LED/ring feedback**, **Preview / Program scene targeting**, **manual T-bar transition control**, and **configuration profiles**.

## Supported Devices
- **Behringer X-Touch Mini** (Standard mode, Layers A & B, LEDs and encoder rings)
- Additional devices can be added via JSON files in `data/devices/`.

## Installation (Windows x64)
1. Close OBS Studio.
2. Download and run `EasyMIDI-<version>-windows-x64-setup.exe` from [Releases](../../releases).
3. Reopen OBS Studio and open **Docks → EasyMIDI**.

## Usage
1. Select your MIDI controller in the **MIDI controller** dropdown (it reconnects automatically on future launches or USB hot-plug).
2. Click **＋ Learn control** and press a button, turn an encoder, or move the fader on your controller.
3. Choose the action (**Switch to scene**, **Mute / unmute source**, **Source volume**, **Manual transition (slider)**, **Start / stop streaming**, **Start / stop recording**), target, and **Program / Preview** destination.
4. LEDs and encoder rings update automatically to reflect the live state of OBS.

## Reporting Issues
Please report bugs or feature requests via [GitHub Issues](../../issues), including your OBS version, OS, and the OBS log (`Help → Log Files`).

## License & AI Disclosure
- Licensed under **GPL-2.0-or-later** (see [LICENSE](LICENSE)).
- **AI Disclosure:** AI coding assistants were used to help scaffold and iterate on parts of the C++ source code, CMake build configuration, and documentation. All code was reviewed, architecture-verified, and put through iterative manual QA testing by the author on Windows with OBS Studio and a physical Behringer X-Touch Mini (covering T-bar transitions, Preview/Program synchronization, USB hot-plug/disconnect stability, configuration persistence, and multi-profile switching), with bugs diagnosed and fixed across multiple test cycles before release.
