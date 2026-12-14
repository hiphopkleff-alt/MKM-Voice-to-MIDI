# Native VST3 build status

The shared transcription engine is not a VST3 component. A real VST3 requires
Steinberg's SDK component/controller implementation and host event-list output.
This repository deliberately fails configuration when `MKM_ENABLE_VST3=ON`
until that adapter source exists; it will not mislabel a static library as a
plug-in.

## SDK source

Use Steinberg's official SDK repository: https://github.com/steinbergmedia/vst3sdk
Clone with submodules (`git clone --recursive ...`) and keep it outside this
project, for example `C:/dev/vst3sdk`. Configure with
`-DMKM_ENABLE_VST3=ON -DVST3_SDK_ROOT=C:/dev/vst3sdk` only after the adapter
source has been added.

## Required adapter behavior before release

- Audio input bus and MIDI event output bus.
- Component/controller classes and stable processor/controller FUIDs.
- Parameters and state serialization for input gain, gate, transpose, bypass,
  and MIDI channel.
- Host tempo/transport handling where applicable.
- Explicit delayed-MIDI behavior: the current engine confirms notes after its
  analysis window and note-close gap; it cannot recreate an onset in the past.
- Validator and DAW testing, including no hanging notes on reset, bypass,
  transport stop, or plug-in removal.

No `.vst3` binary is included in this build. Do not copy the engine library into
a DAW plug-in folder.
