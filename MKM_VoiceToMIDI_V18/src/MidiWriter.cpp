#include "mkm/MidiWriter.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <vector>

namespace mkm {
namespace {
void be16(std::vector<unsigned char>& b, unsigned v) {
    b.push_back(static_cast<unsigned char>((v >> 8) & 255));
    b.push_back(static_cast<unsigned char>(v & 255));
}
void be32(std::vector<unsigned char>& b, unsigned v) {
    b.push_back(static_cast<unsigned char>((v >> 24) & 255));
    b.push_back(static_cast<unsigned char>((v >> 16) & 255));
    b.push_back(static_cast<unsigned char>((v >> 8) & 255));
    b.push_back(static_cast<unsigned char>(v & 255));
}
void vlq(std::vector<unsigned char>& b, unsigned value) {
    unsigned char bytes[4];
    int count = 0;
    bytes[count++] = static_cast<unsigned char>(value & 0x7f);
    while ((value >>= 7) != 0)
        bytes[count++] = static_cast<unsigned char>(0x80 | (value & 0x7f));
    while (count)
        b.push_back(bytes[--count]);
}
}

bool writeMidiFile(const std::string& path,
                   const std::vector<MidiNote>& notes,
                   int bpm) {
    if (bpm < 30 || bpm > 300)
        return false;

    struct Event {
        unsigned tick;
        int order;
        unsigned char status;
        unsigned char data1;
        unsigned char data2;
    };

    std::vector<Event> events;
    const double ticksPerSecond = 480.0 * bpm / 60.0;
    for (const auto& note : notes) {
        if (note.pitch < 0 || note.pitch > 127 || note.duration <= 0.0 || note.start < 0.0)
            continue;
        const auto startTick = static_cast<unsigned>(note.start * ticksPerSecond);
        const auto endTick = std::max(startTick + 1,
            static_cast<unsigned>((note.start + note.duration) * ticksPerSecond));
        const auto velocity = static_cast<unsigned char>(std::clamp(note.velocity, 1, 127));
        events.push_back({startTick, 1, 0x90, static_cast<unsigned char>(note.pitch), velocity});
        events.push_back({endTick, 0, 0x80, static_cast<unsigned char>(note.pitch), 0});
    }

    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return a.tick == b.tick ? a.order < b.order : a.tick < b.tick;
    });

    std::vector<unsigned char> track;
    // Explicit tempo meta-event: MIDI players must receive the selected BPM.
    const unsigned microsPerQuarter = static_cast<unsigned>(60000000 / bpm);
    vlq(track, 0);
    track.insert(track.end(), {0xff, 0x51, 0x03,
        static_cast<unsigned char>((microsPerQuarter >> 16) & 0xff),
        static_cast<unsigned char>((microsPerQuarter >> 8) & 0xff),
        static_cast<unsigned char>(microsPerQuarter & 0xff)});

    unsigned previousTick = 0;
    for (const auto& event : events) {
        vlq(track, event.tick - previousTick);
        previousTick = event.tick;
        track.push_back(event.status);
        track.push_back(event.data1);
        track.push_back(event.data2);
    }
    vlq(track, 0);
    track.insert(track.end(), {0xff, 0x2f, 0x00});

    std::vector<unsigned char> output{'M', 'T', 'h', 'd'};
    be32(output, 6);
    be16(output, 0); // single-track Standard MIDI File
    be16(output, 1);
    be16(output, 480);
    output.insert(output.end(), {'M', 'T', 'r', 'k'});
    be32(output, static_cast<unsigned>(track.size()));
    output.insert(output.end(), track.begin(), track.end());

    std::ofstream file(path, std::ios::binary);
    if (!file)
        return false;
    file.write(reinterpret_cast<const char*>(output.data()),
                static_cast<std::streamsize>(output.size()));
    return static_cast<bool>(file);
}
}
