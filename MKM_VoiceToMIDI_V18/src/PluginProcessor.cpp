#include "mkm/PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mkm {

PluginProcessor::PluginProcessor(double sampleRate)
    : sampleRate_(sampleRate), transcriber_(sampleRate) {
    if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
        throw std::invalid_argument("sample rate must be finite and positive");
}

void PluginProcessor::prepare(double sampleRate) {
    if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
        throw std::invalid_argument("sample rate must be finite and positive");
    sampleRate_ = sampleRate;
    reset();
}

void PluginProcessor::reset() {
    transcriber_.reset(sampleRate_);
    scratch_.clear();
    emittedNotes_ = 0;
    pendingNoteOffs_.clear();
}

void PluginProcessor::setParameters(const PluginParameters& p) {
    parameters_.inputGain = std::clamp(p.inputGain, 0.0f, 4.0f);
    parameters_.gate = std::clamp(p.gate, 0.0f, 0.25f);
    parameters_.transposeSemitones = std::clamp(p.transposeSemitones, -24, 24);
    parameters_.bypass = p.bypass;
    parameters_.midiChannel = std::clamp(p.midiChannel, 1, 16);
}

std::vector<MidiEvent> PluginProcessor::processBlock(const float* mono,
                                                      std::size_t samples,
                                                      std::size_t timelineStartSample) {
    if (!mono || samples == 0) return {};
    if (parameters_.bypass) {
        // Bypass stops analysis but still drains scheduled note-offs so that
        // downstream instruments never receive hanging notes.
    } else {
        scratch_.resize(samples);
        double sumSquares = 0.0;
        for (std::size_t i = 0; i < samples; ++i) {
            const float v = std::clamp(mono[i] * parameters_.inputGain, -1.0f, 1.0f);
            scratch_[i] = v;
            sumSquares += static_cast<double>(v) * v;
        }
        const double rms = std::sqrt(sumSquares / static_cast<double>(samples));
        if (rms < parameters_.gate)
            std::fill(scratch_.begin(), scratch_.end(), 0.0f);
        transcriber_.pushSamples(scratch_.data(), scratch_.size());
    }

    const auto blockStart = static_cast<std::uint64_t>(timelineStartSample);
    const auto blockEnd = blockStart + static_cast<std::uint64_t>(samples);
    std::vector<MidiEvent> events;

    // A note is confirmed only after the pitch tracker and note assembler have
    // enough evidence to close it. The original onset cannot be sent
    // retroactively, so delayed-MIDI mode emits Note On at the end of the
    // confirmation block. Measure the duration from that point; scheduling
    // from blockStart could switch short notes off before they are rendered.
    const auto& detected = transcriber_.notes();
    while (emittedNotes_ < detected.size()) {
        const auto& note = detected[emittedNotes_++];
        if (note.pitch < 0 || note.pitch > 127 || note.duration <= 0.0) continue;
        const int pitch = std::clamp(note.pitch + parameters_.transposeSemitones, 0, 127);
        const int velocity = std::clamp(note.velocity, 1, 127);
        events.push_back({MidiEventType::NoteOn, static_cast<int>(samples - 1), pitch, velocity, parameters_.midiChannel});
        const auto durationSamples = static_cast<std::uint64_t>(std::max<long long>(1, std::llround(note.duration * sampleRate_)));
        pendingNoteOffs_.push_back({blockEnd + durationSamples, pitch, parameters_.midiChannel});
    }

    auto it = pendingNoteOffs_.begin();
    while (it != pendingNoteOffs_.end()) {
        if (it->absoluteSample < blockEnd) {
            const auto offset = it->absoluteSample <= blockStart ? 0u :
                static_cast<unsigned>(it->absoluteSample - blockStart);
            events.push_back({MidiEventType::NoteOff,
                              static_cast<int>(std::min<std::uint64_t>(offset, samples - 1)),
                              it->pitch, 0, it->channel});
            it = pendingNoteOffs_.erase(it);
        } else {
            ++it;
        }
    }
    std::stable_sort(events.begin(), events.end(), [](const MidiEvent& a, const MidiEvent& b) {
        if (a.sampleOffset != b.sampleOffset) return a.sampleOffset < b.sampleOffset;
        return a.type == MidiEventType::NoteOff && b.type == MidiEventType::NoteOn;
    });
    return events;
}

} // namespace mkm
