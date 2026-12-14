# MKM Voice-to-MIDI VST3 integration contract

The shared C++ engine now exposes `mkm::PluginProcessor` as a host-neutral
processing contract. It provides prepare/reset, bounded parameters (input gain,
silence gate, transpose, bypass), block-based mono audio input, detected notes,
MIDI event conversion, and an analysis-latency estimate.

## Required VST3 adapter work

A real VST3 target still needs Steinberg's VST3 SDK and must implement the SDK
component/controller classes, audio bus registration, MIDI event-list output,
parameter registration/state serialization, process-context tempo/transport,
and host validation. The current processor class is not itself a VST3 plug-in
and must not be installed into a DAW's VST3 folder.

## Scheduling note

Pitch detection needs a full analysis window and note assembly uses a silence
gap tolerance. Therefore the detected note's musical onset can be earlier than
the block in which the engine confirms it. A production adapter must implement
latency-compensated scheduling (or an explicit delayed MIDI mode) before claiming
live, sample-accurate performance. `makeMidiEvents` converts known note times to
sample offsets; it does not remove the analysis delay.

## MIDI channel routing (engine contract, V9)

The host-neutral processor exposes a bounded MIDI output channel parameter
(1-16). The VST3 adapter must map this 1-based user value to the SDK's MIDI
bus/channel representation and serialize it with the other plug-in state.
The shared event structure carries the selected channel for Note On and Note
Off events; the generic offline event converter defaults to channel 1.


## V10 delayed-event behavior
The shared processor emits confirmed Note On events at the final sample of the
confirmation block, then schedules Note Off after the detected duration. The
VST3 adapter must translate this event offset unchanged into the host event list
and must not claim original-onset timing or latency compensation. Pending Note
Off events carry the channel captured at Note On time.
