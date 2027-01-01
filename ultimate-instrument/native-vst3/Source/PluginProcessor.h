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
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Init"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

private:
    struct Voice { int note = -1; double phase = 0.0; float level = 0.0f; };
    static constexpr int voiceCount = 32;
    std::array<Voice, voiceCount> voices {};
    double currentSampleRate = 44100.0;
    juce::AudioProcessorValueTreeState parameters;
    juce::AudioProcessorValueTreeState::ParameterLayout createParameters();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MKMUltimateInstrumentAudioProcessor)
};
