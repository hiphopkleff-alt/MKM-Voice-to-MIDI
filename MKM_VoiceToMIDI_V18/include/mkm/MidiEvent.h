#pragma once
#include "mkm/NoteAssembler.h"
#include <cstddef>
#include <vector>

namespace mkm {
enum class MidiEventType { NoteOff, NoteOn };
struct MidiEvent {
    MidiEventType type{};
    int sampleOffset{}; // Offset inside the current host audio block.
    int pitch{};
    int velocity{};
    int channel{1}; // MIDI channel, 1..16.
};

// Converts transcribed notes into sample-accurate MIDI events for one host block.
// startSample is the absolute sample position of the block in the project timeline.
std::vector<MidiEvent> makeMidiEvents(const std::vector<MidiNote>& notes,
                                      std::size_t startSample,
                                      std::size_t blockSamples,
                                      double sampleRate);
} // namespace mkm
