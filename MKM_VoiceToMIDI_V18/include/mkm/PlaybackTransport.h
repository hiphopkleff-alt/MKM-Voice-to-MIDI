#pragma once
#include "mkm/NoteAssembler.h"
#include "mkm/MidiEvent.h"
#include <cstddef>
#include <vector>

namespace mkm {
enum class TransportState { Stopped, Playing, Paused };

// Standalone MIDI-note playback clock. Timeline values are seconds; processing
// emits sample offsets for the current audio block.
class PlaybackTransport {
public:
    explicit PlaybackTransport(double sampleRate = 44100.0);
    void prepare(double sampleRate);
    void load(const std::vector<MidiNote>& notes);
    void play();
    void pause();
    void stop();
    void rewind();
    void seek(double seconds);
    double durationSeconds() const;
    void setTempoScale(double scale);
    TransportState state() const { return state_; }
    double positionSeconds() const { return positionSeconds_; }
    std::vector<MidiEvent> processBlock(std::size_t samples, int channel = 1);
private:
    double sampleRate_;
    double tempoScale_ = 1.0;
    double positionSeconds_ = 0.0;
    TransportState state_ = TransportState::Stopped;
    std::vector<MidiNote> notes_;
    std::size_t nextNoteOn_ = 0;
    std::vector<std::size_t> activeNotes_;
    std::vector<std::size_t> resumeNotes_;
    void seekToPosition();
};
}
