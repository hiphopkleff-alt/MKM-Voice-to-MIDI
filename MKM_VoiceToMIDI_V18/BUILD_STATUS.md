# MKM Voice-to-MIDI V18 build status

## Completed in source
- Shared C++ monophonic streaming pitch-to-note engine.
- Standard MIDI export and import core.
- Host-neutral processor contract and tested MIDI event scheduling.
- Windows standalone UI source, microphone capture, playback controls, piano-roll editing and MIDI import.
- Windows x64 CI pipeline that builds the standalone application, runs tests, compiles an Inno Setup installer, and publishes both outputs as artifacts.

## Verified in this execution environment
- Linux C++ core build: verified.
- Automated core tests: verified below.
- Windows UI, Windows executable, installer: not built or runtime-tested here.
- VST3 SDK-specific component/controller: not implemented.
- VST3 binary and DAW validation: not available.

## Important functional limitation
The VST3 integration is not complete. `MKM_ENABLE_VST3` remains guarded and
fails configuration until a real Steinberg SDK adapter source is present. The
host-neutral `PluginProcessor` is not a VST3 plug-in. Do not install it in a
DAW's VST3 folder.

## Next release gates
1. Run the Windows workflow and inspect the executable/installer on Windows 10/11.
2. Implement the Steinberg component/controller and MIDI event output against the official SDK.
3. Build the `.vst3`, run Steinberg's validator, and test input/output in FL Studio.
4. Test microphone capture, MIDI device routing, timing/latency, and note-off behavior on target hardware.
