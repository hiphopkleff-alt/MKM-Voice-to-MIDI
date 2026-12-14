#pragma once
#include "NoteAssembler.h"
#include <string>
#include <vector>
namespace mkm {
// Reads Standard MIDI Files (format 0/1) and converts note events to seconds.
bool readMidiFile(const std::string& path, std::vector<MidiNote>& notes, int* detectedBpm = nullptr);
}
