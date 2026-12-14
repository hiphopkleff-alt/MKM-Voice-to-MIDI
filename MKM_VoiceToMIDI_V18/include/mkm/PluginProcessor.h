#pragma once

#include "mkm/LiveTranscriber.h"
#include "mkm/MidiEvent.h"

#include <cstddef>
#include <vector>
#include <cstdint>

namespace mkm {

// Host-neutral processor contract used by the standalone app and the future
// VST3 adapter. This is an engine API, not a VST3 binary by itself.
struct PluginParameters {
    float inputGain = 1.0f;       // 0.0 .. 4.0
    float gate = 0.008f;          // RMS silence gate, 0.0 .. 0.25
    int transposeSemitones = 0;   // -24 .. +24
    bool bypass = false;
    int midiChannel = 1;         // 1 .. 16
};

class PluginProcessor {
public:
    explicit PluginProcessor(double sampleRate = 44100.0);
    void prepare(double sampleRate);
    void reset();
    void setParameters(const PluginParameters& parameters);
    const PluginParameters& parameters() const { return parameters_; }

    // Feeds mono audio into the shared transcription engine. The returned
    // events describe notes whose timestamps fall inside this timeline block.
    // Hosts must account for latencySamples() when scheduling live MIDI.
    std::vector<MidiEvent> processBlock(const float* mono, std::size_t samples,
                                        std::size_t timelineStartSample);
    std::size_t latencySamples() const { return transcriber_.latencySamples(); }
    const std::vector<MidiNote>& notes() const { return transcriber_.notes(); }

private:
    double sampleRate_;
    PluginParameters parameters_{};
    LiveTranscriber transcriber_;
    std::vector<float> scratch_;
    std::size_t emittedNotes_ = 0;
    struct PendingNoteOff { std::uint64_t absoluteSample; int pitch; int channel; };
    std::vector<PendingNoteOff> pendingNoteOffs_;
};

} // namespace mkm
