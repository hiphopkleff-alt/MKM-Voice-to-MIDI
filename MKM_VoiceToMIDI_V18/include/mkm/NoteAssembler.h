#pragma once
#include "PitchTracker.h"
#include <vector>
namespace mkm {
struct MidiNote { int pitch{}; double start{}; double duration{}; int velocity{96}; };
class NoteAssembler {
public:
 explicit NoteAssembler(double minDuration=.075,double gapTolerance=.085);
 void push(const PitchFrame& frame); void finish();
 const std::vector<MidiNote>& notes() const{return notes_;}
 void clear();
private:
 double minDuration_,gapTolerance_; int activePitch_{-1}; int activeVelocity_{96}; double activeStart_{},lastSeen_{}; std::vector<MidiNote> notes_;
 void close(double at);
};
}
