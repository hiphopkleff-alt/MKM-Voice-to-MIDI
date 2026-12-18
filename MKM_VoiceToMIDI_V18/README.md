# MKM Voice-to-MIDI

MKM has two separate products. The phone browser application in `browser/` is independent and is not changed by the Windows application work.

## Windows application: microphone-to-MIDI input bridge

The Windows application is intentionally a small input bridge. It is not a music studio, instrument player, piano roll, or MIDI editor. The existing MKM logo is used as a subtle full-window background watermark and as the application/installer icon.

When MKM opens:
- It lists the Windows microphone input devices detected by the laptop.
- It selects the Windows default microphone and starts listening automatically.
- The user can choose another connected microphone from the **Microphone Input Device** list.
- **Refresh devices** rescans the connected microphone inputs.
- MKM detects a sung or hummed monophonic pitch and sends MIDI Note On/Off messages.
- The app displays microphone and MIDI-bridge connection status.

There are no instrument, chord, tempo, recording, playback, pause, piano-roll, or MIDI-editing controls. Select the instrument and record/monitor inside FL Studio.

## FL Studio connection

The current Windows bridge sends MIDI to a Windows MIDI output port. To provide a virtual port that FL Studio can receive:

1. Install and open **loopMIDI**.
2. Create a virtual port named exactly **MKM Voice-to-MIDI** and leave loopMIDI running.
3. Open MKM Voice-to-MIDI. Choose the microphone you want in **Microphone Input Device**. Microphone capture starts automatically.
4. MKM automatically searches for the loopMIDI output port named **MKM Voice-to-MIDI**. Its status should say **CONNECTED**.
5. In FL Studio, open MIDI settings and enable the corresponding **MKM Voice-to-MIDI** input port.
6. Select an instrument channel in FL Studio and play/sing/hum into the selected microphone. MKM sends the detected notes as MIDI to FL Studio.

Important: the present Windows build uses loopMIDI as the virtual MIDI driver. MKM does not yet install its own Windows MIDI driver, so the named loopMIDI port must be running for FL Studio to receive notes. The microphone is selected in MKM; the MIDI input is enabled in FL Studio. This is MIDI input, not an audio-input assignment.

The real-time voice-to-MIDI path is monophonic: it follows one sung or hummed note at a time. It does not currently transcribe simultaneous vocal chords.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

The automated Windows workflow builds and packages the standalone Windows application. A successful CI build confirms compilation and automated core tests; microphone, virtual-port, and FL Studio behavior still require a real Windows laptop test.
