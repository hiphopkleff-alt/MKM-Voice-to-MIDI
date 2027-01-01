# MKM Ultimate Instrument

Native Windows VST3 virtual instrument, separate from MK MIX. Intended for FL Studio, Cubase, Ableton Live, REAPER, Studio One and other VST3-compatible hosts.

## Build
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel 2
```

## Current foundation
- JUCE-based VST3 instrument target with MIDI input and polyphonic sound generation.
- Original MKM Cube logo embedded in the plugin and used as a low-opacity workspace watermark.
- Initial instrument-family and drum-kit browser.
- Master volume and tone controls.
- Windows GitHub Actions build and Inno Setup installer.

## Development status
This is the first compilable foundation, not the finished sample library. The current voice engine is a basic synthesized placeholder used to verify MIDI-to-audio operation. The next development milestone is the real multisample WAV engine, patch assets, velocity layers, sample mapping, preset saving and full patch-specific Cube watermark. Do not market this foundation as a complete Nexus-style library yet.
