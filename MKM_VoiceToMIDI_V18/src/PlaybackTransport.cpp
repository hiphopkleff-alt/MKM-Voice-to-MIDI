#include "mkm/PlaybackTransport.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mkm {
PlaybackTransport::PlaybackTransport(double sampleRate) : sampleRate_(sampleRate) { prepare(sampleRate); }
void PlaybackTransport::prepare(double sampleRate) {
    if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
        throw std::invalid_argument("sample rate must be finite and positive");
    sampleRate_ = sampleRate;
}
void PlaybackTransport::load(const std::vector<MidiNote>& notes) {
    notes_ = notes;
    std::stable_sort(notes_.begin(), notes_.end(), [](const MidiNote& a, const MidiNote& b) { return a.start < b.start; });
    stop();
}
void PlaybackTransport::play() {
    if (notes_.empty()) return;
    if (state_ == TransportState::Stopped && positionSeconds_ >= durationSeconds()) positionSeconds_ = 0.0;
    seekToPosition();
    state_ = TransportState::Playing;
}
void PlaybackTransport::pause() { if (state_ == TransportState::Playing) state_ = TransportState::Paused; }
void PlaybackTransport::stop() {
    state_ = TransportState::Stopped; positionSeconds_ = 0.0; nextNoteOn_ = 0;
    activeNotes_.clear(); resumeNotes_.clear();
}
void PlaybackTransport::rewind() { stop(); }
void PlaybackTransport::seek(double seconds) {
    if (!std::isfinite(seconds)) seconds = 0.0;
    positionSeconds_ = std::clamp(seconds, 0.0, durationSeconds());
    seekToPosition();
    if (positionSeconds_ >= durationSeconds()) state_ = TransportState::Stopped;
}
double PlaybackTransport::durationSeconds() const {
    double end = 0.0;
    for (const auto& n : notes_) if (std::isfinite(n.start) && std::isfinite(n.duration))
        end = std::max(end, n.start + std::max(0.0, n.duration));
    return end;
}
void PlaybackTransport::setTempoScale(double scale) {
    if (!std::isfinite(scale)) scale = 1.0;
    tempoScale_ = std::clamp(scale, 0.25, 4.0);
}
void PlaybackTransport::seekToPosition() {
    nextNoteOn_ = 0; activeNotes_.clear(); resumeNotes_.clear();
    while (nextNoteOn_ < notes_.size() && notes_[nextNoteOn_].start < positionSeconds_) {
        const auto& n = notes_[nextNoteOn_];
        if (n.duration > 0.0 && n.start + n.duration > positionSeconds_) resumeNotes_.push_back(nextNoteOn_);
        ++nextNoteOn_;
    }
}
std::vector<MidiEvent> PlaybackTransport::processBlock(std::size_t samples, int channel) {
    std::vector<MidiEvent> out;
    if (samples == 0 || state_ != TransportState::Playing) return out;
    channel = std::clamp(channel, 1, 16);
    const double blockStart = positionSeconds_;
    const double blockDuration = static_cast<double>(samples) / sampleRate_ * tempoScale_;
    const double blockEnd = blockStart + blockDuration;
    auto offsetFor = [&](double t) {
        const auto raw = std::llround((t - blockStart) / tempoScale_ * sampleRate_);
        return static_cast<int>(std::clamp(raw, 0LL, static_cast<long long>(samples - 1)));
    };
    // A seek into a sustained note resumes it exactly once at the new playhead.
    for (const auto idx : resumeNotes_) {
        const auto& n = notes_[idx];
        if (n.pitch >= 0 && n.pitch <= 127 && n.duration > 0.0) {
            out.push_back({MidiEventType::NoteOn, 0, n.pitch, std::clamp(n.velocity, 1, 127), channel});
            activeNotes_.push_back(idx);
        }
    }
    resumeNotes_.clear();
    while (nextNoteOn_ < notes_.size() && notes_[nextNoteOn_].start < blockEnd) {
        const auto idx = nextNoteOn_++;
        const auto& n = notes_[idx];
        if (n.duration <= 0.0 || n.pitch < 0 || n.pitch > 127 || !std::isfinite(n.start)) continue;
        if (n.start >= blockStart) {
            out.push_back({MidiEventType::NoteOn, offsetFor(n.start), n.pitch, std::clamp(n.velocity, 1, 127), channel});
            activeNotes_.push_back(idx);
        }
    }
    auto active = activeNotes_.begin();
    while (active != activeNotes_.end()) {
        const auto idx = *active; const auto& n = notes_[idx];
        const double off = n.start + n.duration;
        if (off <= blockEnd) {
            out.push_back({MidiEventType::NoteOff, offsetFor(std::max(off, blockStart)), n.pitch, 0, channel});
            active = activeNotes_.erase(active);
        } else ++active;
    }
    std::stable_sort(out.begin(), out.end(), [](const MidiEvent& a, const MidiEvent& b) {
        if (a.sampleOffset != b.sampleOffset) return a.sampleOffset < b.sampleOffset;
        return a.type == MidiEventType::NoteOff && b.type == MidiEventType::NoteOn;
    });
    positionSeconds_ = blockEnd;
    if (positionSeconds_ >= durationSeconds()) state_ = TransportState::Stopped;
    return out;
}
}
