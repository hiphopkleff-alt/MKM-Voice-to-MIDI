#pragma once
#include "NoteAssembler.h"
#include <string>
namespace mkm { bool writeMidiFile(const std::string& path,const std::vector<MidiNote>& notes,int bpm=120); }
