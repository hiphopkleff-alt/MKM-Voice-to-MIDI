#pragma once
#include <JuceHeader.h>

class MKMUltimateInstrumentAudioProcessor final : public juce::AudioProcessor
{
public:
    MKMUltimateInstrumentAudioProcessor();
    ~MKMUltimateInstrumentAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "MKM Ultimate Instrument"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Init"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool loadInstrumentFolder(const juce::File& folder);
    int getLoadedSampleCount() const noexcept { return loadedSampleCount; }
    juce::File getDefaultSampleLibraryFolder() const;

private:
    juce::Synthesiser sampler;
    juce::AudioFormatManager formatManager;
    juce::AudioProcessorValueTreeState parameters;
    juce::AudioProcessorValueTreeState::ParameterLayout createParameters();
    int loadedSampleCount = 0;
    double currentSampleRate = 44100.0;
    juce::CriticalSection sampleLoadLock;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MKMUltimateInstrumentAudioProcessor)
};
