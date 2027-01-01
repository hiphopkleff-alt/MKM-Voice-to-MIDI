#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class MKMUltimateInstrumentAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit MKMUltimateInstrumentAudioProcessorEditor(MKMUltimateInstrumentAudioProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    MKMUltimateInstrumentAudioProcessor& processor;
    juce::Slider masterVolume, tone;
    juce::Label title, patchName, status;
    juce::TextButton playTest { "AUDITION" }, browseSamples { "LOAD SAMPLE LIBRARY" };
    std::unique_ptr<juce::FileChooser> sampleChooser;
    juce::ComboBox category, patch;
    std::unique_ptr<juce::Drawable> cubeLogo;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MKMUltimateInstrumentAudioProcessorEditor)
};
