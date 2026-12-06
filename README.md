# MidMaker (`midmidimaker`)

A local, offline **Standalone + VST3** audio-to-MIDI studio in the spirit of `tomidi.org` — built with **C++20 / JUCE 8** and **Spotify's Basic Pitch AI (`nmp.onnx`)** via **ONNX Runtime**.

## Features

- **Polyphonic AI Audio-to-MIDI (Spotify Basic Pitch)**: Runs the embedded `nmp.onnx` neural network 100% locally with zero cloud uploads. Caches model posteriors so adjusting **Attack Sensitivity**, **Sustain/Split**, **Min Note Length**, **Pitch Range**, **Sustain Recovery**, and **Pitch Bends** re-decodes the piano roll in < 2 ms without re-running inference.
- **Drum / Percussion Mode (GM Drum Map)**: Switch to **Drums** in the toolbar to run a multi-band Parseval-power transient classifier (`Kick`, `Snare`, `Clap`, `Closed HH`, `Open HH`, `Low Tom`, `High Tom`, `Crash`, `Ride`) with real-time sensitivity/band-bias sliders, a color-coded Drum Grid editor, a synthesized preview drum kit, and standard GM Channel-10 MIDI export.
- **Automatic Chord Detection & Interactive Circle of 5ths**:
  - Recognizes chords (Major, Minor, 7, maj7, m7, sus2, sus4, dim, aug, power, and slash bass) with Roman numeral analysis (`I`, `vi`, `IV`, `V7`), shown in a clickable **Chord Track** above the piano roll and embedded as MIDI marker events on export.
  - Interactive **Circle of 5ths** woven into the sidebar: highlights diatonic chords of the active key, animates live playback chord wedges & harmonic progression flow arcs, lets you click any wedge to set key + audition, or double-click a wedge to insert that chord directly at the playhead.
- **Audio File Drop + Live DAW/Mic Capture**: Drag-and-drop `WAV`, `MP3`, `FLAC`, `AIFF`, `OGG`, or `M4A` files directly onto the window, or hit **Record** to capture live audio from your DAW track or microphone and transcribe immediately.
- **Interactive Waveform Scrubbing & Piano Roll Editor**:
  - Click/drag the waveform header or ruler for live visual + Hann-windowed audible scrubbing, Shift+drag on the waveform to set a loop range, horizontal scrollbar + `Ctrl+Wheel` zoom + auto-follow playhead.
  - Click/drag notes to move time & pitch, drag left/right edges to resize, double-click to draw notes, right-click or `Delete`/`Backspace` to remove, marquee multi-select, `Ctrl+Z` / `Ctrl+Y` undo/redo, clickable 88-key piano gutter, and an interactive velocity stem lane.
- **Key Detection, Scale Snapping & Quantization**:
  - Automatic Krumhansl-Schmuckler key detection (**Auto-Detect Key**), 11 musical scales with piano-roll row highlighting, strength-blended grid quantization (`1/4` through `1/32` + triplets), host BPM sync, and transpose.
- **Built-In Preview Synth + Audio/MIDI Mix**:
  - Synchronized playback of the original audio and a 24-voice electric-piano preview synth with an **Audio ↔ MIDI Mix** slider.
- **Drag-and-Drop MIDI to DAW + `.mid` Export**:
  - Drag the **"Drag MIDI to DAW"** chip directly onto any DAW track (Ableton Live, FL Studio, Reaper, Cubase, Bitwig, Studio One) or click **Export .mid**.
- **Live Real-Time Audio-to-MIDI Out**:
  - Zero-allocation YIN real-time pitch tracker inside `processBlock` emitting live MIDI Note On/Off and Pitch Bend straight from the plugin's MIDI output, with noise gate, stability filter, scale snapping, optional synth monitoring, and a live cents tuner.

## Building from Source (Windows x64)

Requires Visual Studio 2022 (or Build Tools with MSVC C++), CMake 3.22+, and Git.

```powershell
# 1. Fetch JUCE 8.0.9 + ONNX Runtime 1.20.1 (Windows x64)
.\scripts\setup-deps.ps1

# 2. Configure & build from a VS 2022 x64 Developer Command Prompt
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target MidMaker_Standalone MidMaker_VST3 MidMakerTests

# 3. Run the automated verification suite
.\build\MidMakerTests_artefacts\Release\MidMakerTests.exe
```

### Installing the VST3 Plugin

Copy the built bundle folder:
```
build\MidMaker_artefacts\Release\VST3\MidMaker.vst3
```
into `C:\Program Files\Common Files\VST3\` and rescan plugins in your DAW.

## Credits & Licensing Notes

- Audio-to-MIDI neural model (`assets/nmp.onnx`): **Spotify Basic Pitch** (Apache 2.0 License).
- Audio/UI framework: **JUCE 8** (AGPLv3 / Commercial).
- Inference runtime: **ONNX Runtime** (MIT License).
