#include "mkm/PitchTracker.h"
#include <cmath>
#include <algorithm>
#include <vector>
namespace mkm {
PitchTracker::PitchTracker(double sr):sampleRate_(sr){}
PitchFrame PitchTracker::analyze(const float* x,int n,double t) const {
 PitchFrame out; out.timeSeconds=t; if(!x||n<128) return out;
 double energy=0; for(int i=0;i<n;++i) energy+=double(x[i])*x[i];
 out.rms=float(std::sqrt(energy/n)); if(out.rms<0.012f) return out;
 // Difference-function pitch estimate; bounded for a human vocal range.
 const int minLag=std::max(2,int(sampleRate_/1000.0));
 const int maxLag=std::min(n/2,int(sampleRate_/65.0));
 if(maxLag<=minLag) return out;
 // YIN cumulative-mean normalized difference.
 std::vector<double> diff(maxLag+1,0.0), cmnd(maxLag+1,1.0);
 for(int lag=1;lag<=maxLag;++lag){double d=0;for(int i=0;i<n-lag;++i){double v=x[i]-x[i+lag];d+=v*v;}diff[lag]=d;}
 double running=0;for(int lag=1;lag<=maxLag;++lag){running+=diff[lag];cmnd[lag]=running>0?diff[lag]*lag/running:1.0;}
 int bestLag=-1;for(int lag=minLag;lag<=maxLag;++lag){if(cmnd[lag]<0.18){while(lag+1<=maxLag && cmnd[lag+1]<cmnd[lag])++lag;bestLag=lag;break;}}
 if(bestLag<0){double best=1.0;for(int lag=minLag;lag<=maxLag;++lag)if(cmnd[lag]<best){best=cmnd[lag];bestLag=lag;}if(best>0.30)return out;}
 double hz=sampleRate_/bestLag;if(hz<65||hz>1000)return out;
 double periodicity=1.0-cmnd[bestLag];if(periodicity<0.70)return out;
 int note=int(std::lround(69.0+12.0*std::log2(hz/440.0)));
 if(note<28||note>96) return out;
 out.midiNote=note; out.confidence=float(std::clamp(periodicity,0.0,1.0)); return out;
}
}
