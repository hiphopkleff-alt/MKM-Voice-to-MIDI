# MKM Voice-to-MIDI

MKM has two separate products. The phone/browser application in `browser/` is independent and is not changed by the Windows application work.

## Windows application: microphone-to-MIDI bridge

The Windows application is a standalone microphone-to-MIDI bridge. It is not yet a native VST/AU/AAX plug-in. It listens to a microphone, tracks one sung or hummed pitch at a time, and sends MIDI Note On/Off messages to a Windows MIDI output port.

## DAW compatibility

The MIDI bridge is designed to work with any Windows DAW that can receive input from a Windows MIDI port, including FL Studio, Cubase, Ableton Live, Reason, Studio One, REAPER and other compatible hosts.

The DAW does not load MKM as an instrument plug-in in this version. Instead, it receives MIDI from the MKM virtual MIDI port. In the DAW, enable the input named **MKM Voice-to-MIDI**, then route/arm that MIDI input to the instrument track you want to play.

### Virtual MIDI port setup

Windows 10 does not provide a general-purpose WinMM virtual MIDI port that this standalone app can create by itself. MKM therefore connects to an installed virtual MIDI cable driver. This update detects and prefers virtual MIDI endpoints rather than accidentally choosing a physical MIDI output.

Supported options:
- **loopMIDI**: install it, create a port named **MKM Voice-to-MIDI**, and leave loopMIDI running. Official download: https://www.tobias-erichsen.de/software/loopmidi.html
- **Springbeats Virtual MIDI Cable (SBVMIDI)**: install its driver; it creates eight virtual MIDI cable pairs. It is free for personal use, but developers need a separate license to bundle it inside MKM. Official download: https://springbeats.com/sbvmidi/

1. Install one of the virtual MIDI cable drivers above.
2. Open MKM Voice-to-MIDI. Choose your microphone. Capture starts automatically.
3. In **Virtual MIDI Output to DAW**, choose **MKM Voice-to-MIDI** (loopMIDI) or one of the Springbeats virtual MIDI outputs. MKM will auto-select a recognised virtual endpoint when available.
4. In FL Studio, open **Options → MIDI Settings → Input**, select the matching virtual MIDI input and enable it.
5. Select/arm an instrument track and sing or hum. MKM sends MIDI note-on/note-off messages into the DAW.

The virtual MIDI driver is a one-time Windows dependency. MKM does not silently install a third-party kernel driver or redistribute one without the required permission. Once installed, the port behaves like a MIDI keyboard input to the DAW.

## Plug-in format status

A native VST3 plug-in is a separate development target and is not included in this installer. The repository contains a host-neutral transcription engine, but that engine alone is not a VST3 plug-in. Cubase 5 also predates VST3 support, so it needs a legacy-compatible route. Do not copy the engine library into a DAW plug-in folder or expect MKM to appear in a plug-in browser.

## Current limitations

- Real-time voice-to-MIDI is monophonic: it follows one sung/hummed note at a time, not simultaneous vocal chords.
- This is MIDI input, not audio-input assignment.
- A compatible virtual MIDI cable driver must be installed and running in the current Windows build.
- The installer does not yet bundle or silently install the third-party virtual MIDI driver.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The automated Windows workflow builds and packages the standalone Windows application. A successful CI build confirms compilation and automated core tests; microphone, virtual-port and DAW behavior still require testing on a real Windows computer.
