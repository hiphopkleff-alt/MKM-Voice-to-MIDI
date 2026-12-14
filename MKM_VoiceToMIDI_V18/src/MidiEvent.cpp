#include "mkm/MidiEvent.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mkm {
std::vector<MidiEvent> makeMidiEvents(const std::vector<MidiNote>& notes,
                                      std::size_t startSample,
                                      std::size_t blockSamples,
                                      double sampleRate) {
    if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
        throw std::invalid_argument("sample rate must be finite and positive");
    std::vector<MidiEvent> events;
    if (blockSamples == 0) return events;
    const double begin = static_cast<double>(startSample) / sampleRate;
    const double end = static_cast<double>(startSample + blockSamples) / sampleRate;
    for (const auto& note : notes) {
        if (note.pitch < 0 || note.pitch > 127 || note.duration <= 0.0) continue;
        const double noteOn = note.start;
        const double noteOff = note.start + note.duration;
        if (noteOn >= begin && noteOn < end) {
            const int offset = static_cast<int>(std::llround((noteOn - begin) * sampleRate));
            events.push_back({MidiEventType::NoteOn, std::clamp(offset, 0, static_cast<int>(blockSamples - 1)), note.pitch, std::clamp(note.velocity, 1, 127), 1});
        }
        if (noteOff >= begin && noteOff < end) {
            const int offset = static_cast<int>(std::llround((noteOff - begin) * sampleRate));
            events.push_back({MidiEventType::NoteOff, std::clamp(offset, 0, static_cast<int>(blockSamples - 1)), note.pitch, 0, 1});
        }
    }
    std::stable_sort(events.begin(), events.end(), [](const MidiEvent& a, const MidiEvent& b) {
        if (a.sampleOffset != b.sampleOffset) return a.sampleOffset < b.sampleOffset;
        return a.type == MidiEventType::NoteOff && b.type == MidiEventType::NoteOn;
    });
    return events;
}
} // namespace mkm
