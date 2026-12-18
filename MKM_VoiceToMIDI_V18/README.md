# MKM Voice-to-MIDI

Standalone voice-to-MIDI application and shared C++ transcription engine.

## Current engine capabilities
- Streaming monophonic pitch tracking and note assembly.
- Standard MIDI file export with tempo support.
- Host-neutral audio processing contract with input gain, silence gate, transpose, bypass, latency estimate, and selectable MIDI output channel (1–16).
- MIDI Note On/Off event generation with sample offsets and velocity.
- Windows desktop shell with microphone capture and transport controls (Play, Pause, Stop, Start Live, Stop Capture), subject to Windows build/runtime verification.


## Live microphone-to-DAW MIDI routing (new Windows milestone)

The Windows standalone shell now enumerates Windows MIDI output devices and
allows one output to be selected. During microphone capture, detected pitch
changes are sent as MIDI Note On/Off messages to that selected output. A note
is released after the pitch detector reports sustained silence; changing pitch
releases the previous note before starting the next one. This is a first
monophonic live-routing implementation and still needs Windows hardware and
DAW validation.

### Connecting to FL Studio or Cubase through a virtual MIDI port

1. Install and open **loopMIDI** on the Windows computer.
2. Create a loopMIDI port named **MKM Voice-to-MIDI** and leave loopMIDI running.
3. Launch the MKM standalone application and select **MKM Voice-to-MIDI** in
   the MIDI Output Device list. The application must show MIDI output connected.
4. In FL Studio or Cubase, enable that same loopMIDI port as a MIDI input.
5. Arm a MIDI/instrument track, select the virtual port as its input, then start
   microphone capture in MKM. Sing or hum one note at a time to send note events
   into the DAW.

The loopMIDI port is created by the separate loopMIDI utility; MKM does not yet
install its own virtual MIDI driver. The DAW receives MIDI, not the microphone
audio. The current live transcription path is monophonic; simultaneous vocal
chords are not yet supported by this real-time output path.

## VST3 status
This package contains the shared processing engine and integration specification, not a finished `.vst3` plug-in. A real VST3 component/controller, SDK integration, host MIDI event output, state serialization, and DAW validation are still required.

## Build core
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

## V10 scheduling correction
The host-neutral processor now emits confirmed Note On events at the end of the
confirmation block and schedules Note Off relative to that point plus the
measured note duration. This is explicitly delayed MIDI, not latency-compensated
original-onset MIDI. Pending Note Off events also preserve the channel selected
when Note On was emitted.

## V11 standalone playback transport core
- Added a reusable playback transport clock for the standalone application.
- Supports Play, Pause, Resume, Stop, Rewind, playback-position tracking, tempo scaling (0.25x–4x), and sample-offset Note On/Off generation.
- MIDI playback events preserve note pitch, velocity, and selected output channel; same-sample Note Off is ordered before Note On.
- This transport core is tested independently; wiring it into the Windows UI/audio MIDI output and validating on the target Windows laptop remain outstanding.

### Playback navigation (V12 core)
The playback transport exposes `seek(seconds)` and `durationSeconds()` in addition to Play, Pause/Resume, Stop, Rewind and tempo scaling. Seeking into a sustained note restarts that note at the new playhead location. These are core-engine APIs; the Windows UI still needs to wire its timeline/playhead controls to them.

### V13 playback event continuity
The transport now retains active notes between audio blocks, preventing repeated
Note On messages for sustained notes. It emits a single matching Note Off and
resumes a note crossing a seek position once. Regression assertions cover both
cases. This core is not yet wired as a verified Windows audio/MIDI playback
backend, and it is not a substitute for the VST3 SDK adapter.

### V15 Windows playback controls
The Windows standalone interface now includes Rewind, playback speed selection (0.5x–2.0x), and a seek slider with live position feedback. The slider silences active notes before moving the playback position. These Windows-only controls require a native Windows build for final validation. The core test suite builds and passes on Linux, but this is not a VST3 binary yet.

### MIDI import and piano-roll editing (V15 source update)
Import Standard MIDI files (format 0/1, PPQ timing), then select notes in the piano roll. Drag a note body to change its start time and pitch; drag its right edge to resize; press Delete to remove the selected note. Imported notes can be played back and exported again.

## V16 editing additions
Double-click an empty piano-roll cell to add a note. Select a note and use the arrow keys to nudge its timing or pitch; Ctrl+D duplicates it. Playback cursor follows playback speed. These Windows UI additions require Windows-side build and device testing.

## Windows standalone packaging (V17)
The repository now includes an x64 Windows build script at
`scripts/build-windows.ps1`, an Inno Setup installer definition at
`packaging/windows/MKMVoiceToMIDI.iss`, and a Windows CI workflow that compiles
the standalone app and runs CTest. The installer definition expects a successful
Visual Studio Release build and Inno Setup 6; this Linux environment cannot
produce or verify the Windows installer executable.

## VST3 milestone status
The SDK integration is not complete. The official Steinberg SDK could not be
retrieved in this offline execution environment, and the SDK-specific processor
and controller have not been implemented or host-validated. The CMake project
now has an explicit guarded VST3 option that refuses to create a fake plug-in.
See `plugin/vst3/BUILD_GUIDE.md` for the required SDK and release checks.

## V18 Windows installer automation
The Windows CI workflow now installs Inno Setup 6, compiles the x64 standalone
application, runs CTest, compiles the `.exe` installer, and uploads both files
as a workflow artifact. This is automated release packaging configuration; an
artifact is produced only after the workflow is run successfully in the
project's GitHub repository. No Windows executable or installer is bundled in
this source archive.

## VST3 release blocker (unchanged)
There is still no SDK-specific VST3 processor/controller source in this tree.
The VST3 build option intentionally fails rather than outputting a non-plugin
file. The official Steinberg SDK requires a C++ toolchain and CMake; the SDK's
published Windows build guidance targets Visual Studio 2019/2022 on Windows 10
and later. A working VST3 binary must still be compiled and validated in a
VST3 host such as FL Studio. See `plugin/vst3/BUILD_GUIDE.md`.
