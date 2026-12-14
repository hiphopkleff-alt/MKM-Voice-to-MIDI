#pragma once

#include "mkm/NoteAssembler.h"
#include "mkm/PitchTracker.h"

#include <cstddef>
#include <vector>

namespace mkm {

// Block-based streaming transcription engine shared by the desktop app and plug-ins.
// Input blocks may be any size; analysis uses overlapping windows internally.
class LiveTranscriber {
public:
    explicit LiveTranscriber(double sampleRate = 44100.0,
                             int windowSize = 2048,
                             int hopSize = 512);

    void reset(double sampleRate);
    void pushSamples(const float* samples, std::size_t count);
    void finish();

    const std::vector<MidiNote>& notes() const { return assembler_.notes(); }
    double sampleRate() const { return sampleRate_; }
    int windowSize() const { return windowSize_; }
    int hopSize() const { return hopSize_; }
    // Conservative host-compensation estimate: analysis window plus note gap tolerance.
    std::size_t latencySamples() const;

private:
    double sampleRate_;
    int windowSize_;
    int hopSize_;
    std::size_t totalSamples_{};
    std::size_t nextWindowStart_{};
    std::vector<float> buffer_;
    PitchTracker tracker_;
    NoteAssembler assembler_;
    void analyzeAvailable();
};

} // namespace mkm
