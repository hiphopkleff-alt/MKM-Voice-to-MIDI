#include "mkm/MidiReader.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <tuple>
namespace mkm { namespace {
using Bytes=std::vector<unsigned char>;
uint16_t u16(const Bytes& b,size_t p){return uint16_t((uint16_t(b[p])<<8)|b[p+1]);}
uint32_t u32(const Bytes& b,size_t p){return (uint32_t(b[p])<<24)|(uint32_t(b[p+1])<<16)|(uint32_t(b[p+2])<<8)|b[p+3];}
bool vlq(const Bytes& b,size_t& p,size_t end,uint32_t& v){v=0; for(int i=0;i<4 && p<end;++i){unsigned c=b[p++];v=(v<<7)|(c&127);if(!(c&128))return true;}return false;}
struct Raw { uint64_t tick; int pitch,velocity,channel; bool on; };
}
bool readMidiFile(const std::string& path,std::vector<MidiNote>& notes,int* detectedBpm){
 std::ifstream f(path,std::ios::binary); if(!f)return false; Bytes b((std::istreambuf_iterator<char>(f)),{});
 if(b.size()<14 || std::string(b.begin(),b.begin()+4)!="MThd" || u32(b,4)<6)return false;
 const unsigned format=u16(b,8), tracks=u16(b,10), division=u16(b,12); if(format>1||tracks==0||division==0||(division&0x8000))return false;
 size_t p=8+u32(b,4); if(p>b.size())return false;
 std::vector<Raw> events; uint32_t tempo=500000; std::map<uint64_t,uint32_t> tempos; tempos[0]=tempo;
 for(unsigned tr=0;tr<tracks;++tr){ if(p+8>b.size()||std::string(b.begin()+p,b.begin()+p+4)!="MTrk")return false; uint32_t len=u32(b,p+4);p+=8;size_t end=p+len;if(end>b.size())return false;uint64_t tick=0;unsigned char running=0;
  while(p<end){uint32_t delta;if(!vlq(b,p,end,delta))return false;tick+=delta;if(p>=end)break;unsigned char status=b[p++];if(status<0x80){if(!running)return false;--p;status=running;}else if(status<0xf0)running=status;
   if(status==0xff){if(p>=end)return false;unsigned type=b[p++];uint32_t n;if(!vlq(b,p,end,n)||p+n>end)return false;if(type==0x51&&n==3){tempo=(uint32_t(b[p])<<16)|(uint32_t(b[p+1])<<8)|b[p+2];if(tempo)tempos[tick]=tempo;}p+=n;continue;}
   if(status==0xf0||status==0xf7){uint32_t n;if(!vlq(b,p,end,n)||p+n>end)return false;p+=n;continue;}
   unsigned hi=status&0xf0;int count=(hi==0xc0||hi==0xd0)?1:2;if(p+count>end)return false;unsigned d1=b[p++],d2=count==2?b[p++]:0;
   if(hi==0x80||hi==0x90)events.push_back({tick,int(d1),int(d2),int(status&15),hi==0x90&&d2>0});
  } p=end;
 }
 std::sort(events.begin(),events.end(),[](const Raw&a,const Raw&c){return a.tick<c.tick;});
 auto secondsAt=[&](uint64_t t){long double sec=0;uint64_t prev=0;uint32_t us=500000;for(auto it=tempos.begin();it!=tempos.end()&&it->first<t;++it){if(it->first>prev)sec+=(long double)(it->first-prev)*us/(division*1000000.0L);prev=it->first;us=it->second;}sec+=(long double)(t-prev)*us/(division*1000000.0L);return double(sec);};
 std::map<std::pair<int,int>,std::pair<uint64_t,int>> active;std::vector<MidiNote> parsed;
 for(const auto&e:events){auto key=std::make_pair(e.channel,e.pitch);if(e.on){active[key]={e.tick,e.velocity};}else{auto it=active.find(key);if(it!=active.end()){double s=secondsAt(it->second.first),z=secondsAt(e.tick);if(z>s)parsed.push_back({e.pitch,s,z-s,it->second.second});active.erase(it);}}}
 if (parsed.empty()) return false;
 std::sort(parsed.begin(), parsed.end(), [](const MidiNote& a, const MidiNote& c) { return a.start < c.start; });
 notes = std::move(parsed);
 if (detectedBpm) {
  *detectedBpm = 120;
  if (!tempos.empty()) *detectedBpm = std::clamp(int(60000000 / tempos.begin()->second), 30, 300);
 }
 return true;
}
}
