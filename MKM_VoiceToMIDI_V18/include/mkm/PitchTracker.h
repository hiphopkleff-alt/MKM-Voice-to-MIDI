#pragma once
#include <vector>
namespace mkm {
struct PitchFrame { double timeSeconds{}; int midiNote{-1}; float confidence{}; float rms{}; };
class PitchTracker {
public:
 explicit PitchTracker(double sampleRate=44100.0);
 PitchFrame analyze(const float* samples, int count, double timeSeconds) const;
private: double sampleRate_;
};
}
