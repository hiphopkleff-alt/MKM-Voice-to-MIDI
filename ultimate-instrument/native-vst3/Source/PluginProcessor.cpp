#include "PluginProcessor.h"
#include "PluginEditor.h"

MKMUltimateInstrumentAudioProcessor::MKMUltimateInstrumentAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "MKM_STATE", createParameters()) {}

juce::AudioProcessorValueTreeState::ParameterLayout MKMUltimateInstrumentAudioProcessor::createParameters()
{
    juce::AudioProcessorValueTreeState::ParameterLayout p;
    p.add(std::make_unique<juce::AudioParameterFloat>("volume", "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.75f));
    p.add(std::make_unique<juce::AudioParameterFloat>("tone", "Tone",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.5f));
    return p;
}

void MKMUltimateInstrumentAudioProcessor::prepareToPlay(double sr, int)
{
    currentSampleRate = sr > 0.0 ? sr : 44100.0;
    for (auto& v : voices) v = {};
}
void MKMUltimateInstrumentAudioProcessor::releaseResources() {}

void MKMUltimateInstrumentAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const float volume = parameters.getRawParameterValue("volume")->load();
    const float tone = parameters.getRawParameterValue("tone")->load();
    const float gain = volume * 0.16f;
    int cursor = 0;

    auto render = [&](int start, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            float mix = 0.0f;
            for (auto& voice : voices)
            {
                if (voice.note < 0 || voice.level <= 0.00001f) continue;
                const double hz = 440.0 * std::pow(2.0, (voice.note - 69) / 12.0);
                const double increment = juce::MathConstants<double>::twoPi * hz / currentSampleRate;
                const float fundamental = static_cast<float>(std::sin(voice.phase));
                const float harmonic = static_cast<float>(std::sin(voice.phase * 2.0));
                mix += (fundamental * (0.75f - tone * 0.2f) + harmonic * tone * 0.2f) * voice.level;
                voice.phase += increment;
                if (voice.phase >= juce::MathConstants<double>::twoPi) voice.phase -= juce::MathConstants<double>::twoPi;
                voice.level *= 0.99997f;
            }
            const float sample = mix * gain;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.addSample(ch, start + i, sample);
        }
    };

    for (const auto metadata : midi)
    {
        const auto pos = juce::jlimit(cursor, buffer.getNumSamples(), metadata.samplePosition);
        render(cursor, pos - cursor);
        cursor = pos;
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            auto* voice = &voices[0];
            for (auto& candidate : voices)
                if (candidate.note < 0) { voice = &candidate; break; }
            voice->note = msg.getNoteNumber();
            voice->phase = 0.0;
            voice->level = msg.getFloatVelocity();
        }
        else if (msg.isNoteOff())
        {
            for (auto& voice : voices)
                if (voice.note == msg.getNoteNumber()) { voice.note = -1; voice.level = 0.0f; }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            for (auto& voice : voices) { voice.note = -1; voice.level = 0.0f; }
    }
    render(cursor, buffer.getNumSamples() - cursor);
}

juce::AudioProcessorEditor* MKMUltimateInstrumentAudioProcessor::createEditor()
{ return new MKMUltimateInstrumentAudioProcessorEditor(*this); }

void MKMUltimateInstrumentAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{ auto state = parameters.copyState(); std::unique_ptr<juce::XmlElement> xml(state.createXml()); copyXmlToBinary(*xml, dest); }

void MKMUltimateInstrumentAudioProcessor::setStateInformation(const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml && xml->hasTagName(parameters.state.getType())) parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new MKMUltimateInstrumentAudioProcessor(); }
