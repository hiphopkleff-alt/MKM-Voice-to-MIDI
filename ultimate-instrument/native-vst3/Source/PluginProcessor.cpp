#include "PluginProcessor.h"
#include "PluginEditor.h"

MKMUltimateInstrumentAudioProcessor::MKMUltimateInstrumentAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "MKM_STATE", createParameters())
{
    formatManager.registerBasicFormats();
    sampler.clearVoices();
    for (int i = 0; i < 64; ++i)
        sampler.addVoice(new juce::SamplerVoice());
    loadInstrumentFolder(getDefaultSampleLibraryFolder());
}

juce::AudioProcessorValueTreeState::ParameterLayout MKMUltimateInstrumentAudioProcessor::createParameters()
{
    juce::AudioProcessorValueTreeState::ParameterLayout p;
    p.add(std::make_unique<juce::AudioParameterFloat>("volume", "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.80f));
    p.add(std::make_unique<juce::AudioParameterFloat>("tone", "Tone",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.65f));
    return p;
}

juce::File MKMUltimateInstrumentAudioProcessor::getDefaultSampleLibraryFolder() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("MKM Ultimate Instrument").getChildFile("Samples");
}

bool MKMUltimateInstrumentAudioProcessor::loadInstrumentFolder(const juce::File& folder)
{
    const juce::ScopedLock lock(sampleLoadLock);
    if (!folder.isDirectory())
        return false;

    juce::Array<juce::File> files;
    folder.findChildFiles(files, juce::File::findFiles, true,
                          "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    files.sort();

    juce::OwnedArray<juce::SamplerSound> newSounds;
    const int count = files.size();
    for (int i = 0; i < count; ++i)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(files[i]));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            continue;

        juce::BigInteger notes;
        if (count == 1)
            notes.setRange(0, 128, true);
        else
            notes.setBit(juce::jlimit(0, 127, 36 + i));

        const auto soundName = files[i].getFileNameWithoutExtension();
        auto* sound = new juce::SamplerSound(soundName, *reader, notes,
            count == 1 ? 60 : juce::jlimit(0, 127, 36 + i),
            0.004, 0.18, 30.0);
        newSounds.add(sound);
    }

    if (newSounds.isEmpty())
        return false;

    sampler.allNotesOff(0, false);
    sampler.clearSounds();
    while (!newSounds.isEmpty())
        sampler.addSound(newSounds.removeAndReturn(0));
    loadedSampleCount = sampler.getNumSounds();
    return true;
}

void MKMUltimateInstrumentAudioProcessor::prepareToPlay(double sr, int)
{
    currentSampleRate = sr > 0.0 ? sr : 44100.0;
    sampler.setCurrentPlaybackSampleRate(currentSampleRate);
    sampler.allNotesOff(0, false);
}

void MKMUltimateInstrumentAudioProcessor::releaseResources()
{
    sampler.allNotesOff(0, false);
}

void MKMUltimateInstrumentAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    juce::MidiBuffer incoming;
    incoming.swapWith(midi);
    sampler.renderNextBlock(buffer, incoming, 0, buffer.getNumSamples());

    const float volume = parameters.getRawParameterValue("volume")->load();
    const float tone = parameters.getRawParameterValue("tone")->load();
    const float gain = juce::jlimit(0.0f, 1.0f, volume);
    const float brightness = 0.75f + 0.25f * tone;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* data = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            // Conservative output trim; no brick-wall limiting or loudness pumping.
            data[i] = juce::jlimit(-1.0f, 1.0f, data[i] * gain * brightness);
        }
    }
}

juce::AudioProcessorEditor* MKMUltimateInstrumentAudioProcessor::createEditor()
{
    return new MKMUltimateInstrumentAudioProcessorEditor(*this);
}

void MKMUltimateInstrumentAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void MKMUltimateInstrumentAudioProcessor::setStateInformation(const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml && xml->hasTagName(parameters.state.getType()))
        parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MKMUltimateInstrumentAudioProcessor();
}
