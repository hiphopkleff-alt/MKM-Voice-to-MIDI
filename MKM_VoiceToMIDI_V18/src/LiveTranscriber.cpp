#include "mkm/LiveTranscriber.h"

#include <algorithm>
#include <stdexcept>

namespace mkm {

LiveTranscriber::LiveTranscriber(double sampleRate, int windowSize, int hopSize)
    : sampleRate_(sampleRate),
      windowSize_(std::max(128, windowSize)),
      hopSize_(std::clamp(hopSize, 1, std::max(128, windowSize))),
      tracker_(sampleRate) {
    if (!(sampleRate_ > 0.0))
        throw std::invalid_argument("sample rate must be positive");
}

void LiveTranscriber::reset(double sampleRate) {
    if (!(sampleRate > 0.0))
        throw std::invalid_argument("sample rate must be positive");
    sampleRate_ = sampleRate;
    totalSamples_ = 0;
    nextWindowStart_ = 0;
    buffer_.clear();
    tracker_ = PitchTracker(sampleRate);
    assembler_.clear();
}

void LiveTranscriber::pushSamples(const float* samples, std::size_t count) {
    if (!samples || count == 0)
        return;
    buffer_.insert(buffer_.end(), samples, samples + count);
    totalSamples_ += count;
    analyzeAvailable();
}

void LiveTranscriber::analyzeAvailable() {
    while (nextWindowStart_ + static_cast<std::size_t>(windowSize_) <= totalSamples_) {
        const auto offset = nextWindowStart_;
        const auto* frame = buffer_.data() + (offset - (totalSamples_ - buffer_.size()));
        const double timestamp = static_cast<double>(offset) / sampleRate_;
        const auto pitch = tracker_.analyze(frame, windowSize_, timestamp);
        assembler_.push(pitch);
        nextWindowStart_ += static_cast<std::size_t>(hopSize_);
    }

    // Keep only samples needed by the next overlapping window.
    const std::size_t bufferStart = totalSamples_ - buffer_.size();
    if (nextWindowStart_ > bufferStart) {
        const std::size_t discard = std::min(nextWindowStart_ - bufferStart, buffer_.size());
        if (discard) buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(discard));
    }
}

std::size_t LiveTranscriber::latencySamples() const {
    // NoteAssembler currently uses an 85 ms gap tolerance before closing a note.
    return static_cast<std::size_t>(windowSize_) +
           static_cast<std::size_t>(sampleRate_ * 0.085);
}

void LiveTranscriber::finish() {
    assembler_.finish();
}

} // namespace mkm
