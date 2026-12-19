#include "mkm/PitchTracker.h"
#include "mkm/NoteAssembler.h"
#include "mkm/MidiWriter.h"
#include "mkm/MidiReader.h"
#include "mkm/LiveTranscriber.h"
#include "mkm/MidiEvent.h"
#include "mkm/PluginProcessor.h"
#include "mkm/PlaybackTransport.h"
#include <cmath>
#include <cassert>
#include <cstdio>
#include <vector>
#include <fstream>
#include <iterator>
int main(){constexpr int sr=44100,n=4096;std::vector<float>x(n);for(int i=0;i<n;++i)x[i]=.4f*std::sin(2*3.141592653589793*440*i/sr);mkm::PitchTracker p(sr);auto f=p.analyze(x.data(),n,0);assert(f.midiNote==69);std::fill(x.begin(),x.end(),0);assert(p.analyze(x.data(),n,0).midiNote==-1);
// Unpitched deterministic noise must not be converted into a random MIDI note.
    unsigned int noiseState = 0x13579BDFu;
    for (int i = 0; i < n; ++i) {
        noiseState = noiseState * 1664525u + 1013904223u;
        x[i] = 0.22f * (static_cast<float>((noiseState >> 8) & 0xFFFFu) / 32767.5f - 1.0f);
    }
    assert(p.analyze(x.data(), n, 0).midiNote == -1);
    // A lower vocal fundamental should still map to the correct MIDI pitch.
    for (int i = 0; i < n; ++i) x[i] = 0.35f * std::sin(2 * 3.141592653589793 * 220.0 * i / sr);
    assert(p.analyze(x.data(), n, 0).midiNote == 57);
    mkm::NoteAssembler a;a.push({0,60,.9f,.2f});a.push({.05,60,.9f,.2f});a.push({.10,60,.9f,.2f});a.push({.20,-1,0,0});a.finish();assert(a.notes().size()==1);assert(a.notes()[0].pitch==60);assert(mkm::writeMidiFile("test.mid",a.notes(),90));
    { std::ifstream midi("test.mid", std::ios::binary); std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(midi)), {});
      assert(bytes.size() > 30); bool foundTempo = false;
      for (std::size_t i = 0; i + 5 < bytes.size(); ++i)
          if (bytes[i] == 0xff && bytes[i+1] == 0x51 && bytes[i+2] == 0x03) foundTempo = true;
      assert(foundTempo); }
    std::vector<mkm::MidiNote> importedNotes; int importedTempo = 0;
    assert(mkm::readMidiFile("test.mid", importedNotes, &importedTempo));
    assert(importedNotes.size() == 1 && importedNotes[0].pitch == 60);
    assert(importedTempo == 90);
    assert(std::abs(importedNotes[0].start - a.notes()[0].start) < 0.002);
    std::remove("test.mid");
    // Streaming API must work with irregular host block sizes.
    mkm::LiveTranscriber live(sr);
    std::vector<float> voice(sr / 2);
    for (int i = 0; i < static_cast<int>(voice.size()); ++i)
        voice[i] = .35f * std::sin(2 * 3.141592653589793 * 440.0 * i / sr);
    std::size_t offset = 0;
    const std::size_t blocks[] = {127, 256, 511, 64, 1024, 333};
    std::size_t blockIndex = 0;
    while (offset < voice.size()) {
        const auto count = std::min(blocks[blockIndex++ % 6], voice.size() - offset);
        live.pushSamples(voice.data() + offset, count);
        offset += count;
    }
    live.finish();
    assert(!live.notes().empty());
    assert(live.notes().front().pitch == 69);
    assert(live.latencySamples() > static_cast<std::size_t>(live.windowSize()));

    // Different host block sizes must produce equivalent note timing and pitch.
    mkm::LiveTranscriber liveSmall(sr);
    offset = 0;
    while (offset < voice.size()) {
        const auto count = std::min<std::size_t>(73, voice.size() - offset);
        liveSmall.pushSamples(voice.data() + offset, count);
        offset += count;
    }
    liveSmall.finish();
    assert(liveSmall.notes().size() == live.notes().size());
    assert(liveSmall.notes().front().pitch == live.notes().front().pitch);
    assert(std::abs(liveSmall.notes().front().start - live.notes().front().start) < 1e-9);

    // Note velocity follows input loudness instead of using a fixed value.
    mkm::LiveTranscriber quiet(sr), loud(sr);
    std::vector<float> quietVoice(sr / 2), loudVoice(sr / 2);
    for (int i = 0; i < static_cast<int>(quietVoice.size()); ++i) {
        const float wave = std::sin(2 * 3.141592653589793 * 440.0 * i / sr);
        quietVoice[i] = 0.08f * wave;
        loudVoice[i] = 0.65f * wave;
    }
    quiet.pushSamples(quietVoice.data(), quietVoice.size()); quiet.finish();
    loud.pushSamples(loudVoice.data(), loudVoice.size()); loud.finish();
    assert(!quiet.notes().empty() && !loud.notes().empty());
    assert(loud.notes().front().velocity > quiet.notes().front().velocity);
    assert(loud.notes().front().velocity <= 127);

    // Host-block MIDI event conversion is sample accurate and orders note-off
    // before a same-sample note-on (important for repeated notes of one pitch).
    std::vector<mkm::MidiNote> eventNotes{{60, 0.010, 0.020, 110}, {64, 0.040, 0.010, 80}};
    auto midiEvents = mkm::makeMidiEvents(eventNotes, 0, 4410, 44100.0);
    assert(midiEvents.size() == 4);
    assert(midiEvents[0].type == mkm::MidiEventType::NoteOn && midiEvents[0].sampleOffset == 441);
    assert(midiEvents[0].channel == 1);
    assert(midiEvents[1].type == mkm::MidiEventType::NoteOff && midiEvents[1].sampleOffset == 1323);
    assert(midiEvents[2].type == mkm::MidiEventType::NoteOn && midiEvents[2].sampleOffset == 1764);
    assert(midiEvents[3].type == mkm::MidiEventType::NoteOff && midiEvents[3].sampleOffset == 2205);
    auto nextBlockEvents = mkm::makeMidiEvents(eventNotes, 4410, 256, 44100.0);
    assert(nextBlockEvents.empty());

    // Host-neutral plug-in processor: parameter bounds, bypass and prepare/reset.
    mkm::PluginProcessor processor(sr);
    mkm::PluginParameters params; params.inputGain = 9.0f; params.gate = -1.0f;
    params.transposeSemitones = 99; processor.setParameters(params);
    assert(processor.parameters().inputGain == 4.0f);
    assert(processor.parameters().gate == 0.0f);
    assert(processor.parameters().transposeSemitones == 24);
    params.midiChannel = 99; processor.setParameters(params);
    assert(processor.parameters().midiChannel == 16);
    params.bypass = true; processor.setParameters(params);
    assert(processor.processBlock(voice.data(), 256, 0).empty());
    processor.prepare(48000.0);
    assert(processor.notes().empty());
    assert(processor.latencySamples() > 0);

    // Processor emits confirmed notes once, then schedules Note Off in a later
    // host block instead of dropping events whose original onset has passed.
    mkm::PluginProcessor scheduled(sr);
    std::vector<float> toneBlock(512), silenceBlock(512, 0.0f);
    std::size_t absolute = 0;
    bool sawScheduledOn = false;
    bool sawScheduledOff = false;
    for (int block = 0; block < 140; ++block) {
        for (std::size_t i = 0; i < toneBlock.size(); ++i) {
            const double t = static_cast<double>(absolute + i) / sr;
            toneBlock[i] = (t < 0.30) ? 0.35f * std::sin(2.0 * 3.141592653589793 * 440.0 * t) : 0.0f;
        }
        auto out = scheduled.processBlock(toneBlock.data(), toneBlock.size(), absolute);
        for (const auto& ev : out) {
            if (ev.type == mkm::MidiEventType::NoteOn) sawScheduledOn = true;
            if (ev.type == mkm::MidiEventType::NoteOff) sawScheduledOff = true;
        }
        absolute += toneBlock.size();
    }
    assert(sawScheduledOn && sawScheduledOff);

    // A confirmed short note must remain on for its full duration after the
    // confirmation block, and its Note Off must retain the channel used at Note On.
    mkm::PluginProcessor timing(sr);
    mkm::PluginParameters timingParams; timingParams.midiChannel = 7;
    timing.setParameters(timingParams);
    absolute = 0;
    bool sawChannelSevenOn = false;
    bool sawChannelSevenOff = false;
    for (int block = 0; block < 140; ++block) {
        for (std::size_t i = 0; i < toneBlock.size(); ++i) {
            const double t = static_cast<double>(absolute + i) / sr;
            toneBlock[i] = (t < 0.30) ? 0.35f * std::sin(2.0 * 3.141592653589793 * 440.0 * t) : 0.0f;
        }
        auto out = timing.processBlock(toneBlock.data(), toneBlock.size(), absolute);
        for (const auto& ev : out) {
            if (ev.type == mkm::MidiEventType::NoteOn && ev.channel == 7) sawChannelSevenOn = true;
            if (ev.type == mkm::MidiEventType::NoteOff && ev.channel == 7) sawChannelSevenOff = true;
        }
        if (sawChannelSevenOn) {
            timingParams.midiChannel = 2; timing.setParameters(timingParams);
        }
        absolute += toneBlock.size();
    }
    assert(sawChannelSevenOn && sawChannelSevenOff);

    // Standalone playback transport: play, pause, resume, stop/rewind and tempo scaling.
    mkm::PlaybackTransport transport(sr);
    transport.load({{60, 0.0, 0.10, 100}, {64, 0.20, 0.10, 90}});
    transport.play();
    auto firstPlayback = transport.processBlock(512, 3);
    assert(!firstPlayback.empty());
    assert(firstPlayback.front().type == mkm::MidiEventType::NoteOn);
    assert(firstPlayback.front().pitch == 60 && firstPlayback.front().channel == 3);
    transport.pause();
    const double pausedAt = transport.positionSeconds();
    assert(transport.processBlock(512).empty());
    assert(transport.positionSeconds() == pausedAt);
    transport.play();
    transport.setTempoScale(2.0);
    transport.processBlock(512);
    assert(transport.positionSeconds() > pausedAt);
    transport.rewind();
    assert(transport.state() == mkm::TransportState::Stopped);
    assert(transport.positionSeconds() == 0.0);
    assert(std::abs(transport.durationSeconds() - 0.30) < 1e-9);
    transport.seek(0.22);
    assert(std::abs(transport.positionSeconds() - 0.22) < 1e-9);
    transport.play();
    auto seekPlayback = transport.processBlock(256, 4);
    assert(!seekPlayback.empty());
    assert(seekPlayback.front().type == mkm::MidiEventType::NoteOn);
    assert(seekPlayback.front().pitch == 64 && seekPlayback.front().sampleOffset == 0);

    // A sustained note must not retrigger on every audio block; its Note Off
    // must be emitted once, including when the end lands on a block boundary.
    mkm::PlaybackTransport blockTransport(1000.0);
    blockTransport.load({{67, 0.0, 0.25, 88}});
    blockTransport.play();
    auto blockA = blockTransport.processBlock(100, 2);
    auto blockB = blockTransport.processBlock(100, 2);
    auto blockC = blockTransport.processBlock(100, 2);
    int noteOns = 0, noteOffs = 0;
    for (const auto* events : {&blockA, &blockB, &blockC}) for (const auto& ev : *events) {
        if (ev.type == mkm::MidiEventType::NoteOn) ++noteOns;
        if (ev.type == mkm::MidiEventType::NoteOff) ++noteOffs;
    }
    assert(noteOns == 1 && noteOffs == 1);

    // Seeking into a sustained note resumes it once, not on every following block.
    blockTransport.seek(0.10);
    blockTransport.play();
    auto resumedA = blockTransport.processBlock(50, 2);
    auto resumedB = blockTransport.processBlock(50, 2);
    int resumedOns = 0;
    for (const auto* events : {&resumedA, &resumedB}) for (const auto& ev : *events)
        if (ev.type == mkm::MidiEventType::NoteOn) ++resumedOns;
    assert(resumedOns == 1);

    // Reset must clear prior notes and allow a new stream to start at time zero.
    liveSmall.reset(sr);
    assert(liveSmall.notes().empty());
    liveSmall.pushSamples(voice.data(), voice.size());
    liveSmall.finish();
    assert(!liveSmall.notes().empty());
}
