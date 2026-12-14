#include "mkm/NoteAssembler.h"
#include <cmath>
#include <algorithm>
namespace mkm {
NoteAssembler::NoteAssembler(double d,double g):minDuration_(d),gapTolerance_(g){}
void NoteAssembler::close(double at){ if(activePitch_>=0){double len=at-activeStart_; if(len>=minDuration_) notes_.push_back({activePitch_,activeStart_,len,activeVelocity_});} activePitch_=-1; }
void NoteAssembler::push(const PitchFrame& f){
 if(activePitch_>=0 && f.timeSeconds-lastSeen_>gapTolerance_) close(lastSeen_);
 if(f.midiNote<0 || f.confidence<.60f){ if(activePitch_>=0 && f.timeSeconds-lastSeen_>gapTolerance_) close(lastSeen_); return; }
 if(activePitch_==f.midiNote){lastSeen_=f.timeSeconds; activeVelocity_=std::max(activeVelocity_, int(std::lround(40.0 + 80.0 * std::clamp((f.rms - 0.02f) / 0.48f, 0.0f, 1.0f)))); return;}
 if(activePitch_>=0) close(f.timeSeconds);
 activePitch_=f.midiNote; activeStart_=lastSeen_=f.timeSeconds; activeVelocity_=int(std::lround(40.0 + 80.0 * std::clamp((f.rms - 0.02f) / 0.48f, 0.0f, 1.0f)));
}
void NoteAssembler::finish(){if(activePitch_>=0) close(lastSeen_);}
void NoteAssembler::clear(){activePitch_=-1;activeVelocity_=96;activeStart_=lastSeen_=0;notes_.clear();}
}
