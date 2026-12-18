# MKM Voice-to-MIDI

MKM has two separate products. The phone/browser application in `browser/` is independent and is not changed by the Windows application work.

## Windows application: microphone-to-MIDI bridge

The Windows application is a standalone microphone-to-MIDI bridge. It is not yet a native VST/AU/AAX plug-in. It listens to a microphone, tracks one sung or hummed pitch at a time, and sends MIDI Note On/Off messages to a Windows MIDI output port.

## DAW compatibility

The MIDI bridge is designed to work with any Windows DAW that can receive input from a Windows MIDI port, including FL Studio, Cubase, Ableton Live, Reason, Studio One, REAPER and other compatible hosts.

The DAW does not load MKM as an instrument plug-in in this version. Instead, it receives MIDI from the MKM virtual MIDI port. In the DAW, enable the input named **MKM Voice-to-MIDI**, then route/arm that MIDI input to the instrument track you want to play.

### Virtual MIDI port setup

The current Windows build uses a third-party virtual MIDI driver. It does not install a kernel MIDI driver of its own.

1. Install and open loopMIDI (official site: https://www.tobias-erichsen.de/software/loopmidi.html).
2. Create a virtual port named exactly **MKM Voice-to-MIDI** and leave loopMIDI running.
3. Open MKM Voice-to-MIDI. Choose the microphone in **Microphone Input Device**. Microphone capture starts automatically.
4. MKM searches for the virtual MIDI output named **MKM Voice-to-MIDI**. Its status should say **CONNECTED**.
5. In your DAW, open MIDI/device settings and enable the corresponding **MKM Voice-to-MIDI** input.
6. Select or arm an instrument/MIDI track to receive that input, then sing or hum into the microphone.

This routing is host-neutral: once the virtual MIDI port is available, the DAW only needs to support Windows MIDI input. Exact input/track setup differs by DAW.

## Plug-in format status

A native VST3 plug-in is a separate development target and is not included in this installer. The repository contains a host-neutral transcription engine, but that engine alone is not a VST3 plug-in. Cubase 5 also predates VST3 support, so it needs a legacy-compatible route. Do not copy the engine library into a DAW plug-in folder or expect MKM to appear in a plug-in browser.

## Current limitations

- Real-time voice-to-MIDI is monophonic: it follows one sung/hummed note at a time, not simultaneous vocal chords.
- This is MIDI input, not audio-input assignment.
- The virtual MIDI driver must be installed and running in the current Windows build.
- The installer does not yet bundle or silently install the third-party virtual MIDI driver.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The automated Windows workflow builds and packages the standalone Windows application. A successful CI build confirms compilation and automated core tests; microphone, virtual-port and DAW behavior still require testing on a real Windows computer.
