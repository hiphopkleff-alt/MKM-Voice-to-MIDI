#include "PluginEditor.h"
#include "BinaryData.h"

MKMUltimateInstrumentAudioProcessorEditor::MKMUltimateInstrumentAudioProcessorEditor(MKMUltimateInstrumentAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(980, 620);
    title.setText("MKM  ULTIMATE INSTRUMENT", juce::dontSendNotification);
    title.setFont(juce::Font(25.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, juce::Colour(0xfff0bd62));
    addAndMakeVisible(title);

    category.addItem("DRUMS", 1); category.addItem("PIANO & KEYS", 2);
    category.addItem("808 & BASS", 3); category.addItem("STRINGS", 4);
    category.addItem("GUITARS", 5); category.addItem("CHOIR & VOICES", 6);
    category.addItem("SYNTHS & PADS", 7); category.addItem("TRADITIONAL", 8);
    category.addItem("SOUND EFFECTS", 9);
    category.setSelectedId(1); addAndMakeVisible(category);

    for (auto name : {"Hip-Hop Kit", "Amapiano Kit", "Afrobeat Kit", "Trap Kit", "Gospel Kit", "R&B Kit"})
        patch.addItem(name, patch.getNumItems() + 1);
    patch.setSelectedId(1); addAndMakeVisible(patch);

    patchName.setText("SELECTED PATCH  /  HIP-HOP KIT", juce::dontSendNotification);
    patchName.setColour(juce::Label::textColourId, juce::Colours::white);
    patchName.setFont(juce::Font(17.0f, juce::Font::bold)); addAndMakeVisible(patchName);

    masterVolume.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    masterVolume.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 22);
    masterVolume.setRange(0.0, 1.0, 0.001); masterVolume.setValue(0.75);
    masterVolume.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xffd99b42));
    addAndMakeVisible(masterVolume);

    tone.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    tone.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 22);
    tone.setRange(0.0, 1.0, 0.001); tone.setValue(0.5); addAndMakeVisible(tone);

    status.setText("MIDI READY  •  POLYPHONIC ENGINE ONLINE", juce::dontSendNotification);
    status.setColour(juce::Label::textColourId, juce::Colour(0xff8fc7a0)); addAndMakeVisible(status);
    addAndMakeVisible(playTest);
    playTest.onClick = [this] {
        status.setText(processor.getLoadedSampleCount() > 0
            ? "SAMPLE ENGINE READY  •  PLAY NOTES FROM YOUR MIDI KEYBOARD"
            : "NO SAMPLES LOADED  •  LOAD A WAV SAMPLE LIBRARY", juce::dontSendNotification);
    };
    addAndMakeVisible(browseSamples);
    browseSamples.onClick = [this] {
        sampleChooser = std::make_unique<juce::FileChooser>(
            "Select an instrument or drum-kit folder",
            processor.getDefaultSampleLibraryFolder(),
            "*");
        sampleChooser->launchAsync(juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectDirectories,
            [this](const juce::FileChooser& chooser) {
                const auto folder = chooser.getResult();
                if (folder.isDirectory())
                {
                    const bool loaded = processor.loadInstrumentFolder(folder);
                    status.setText(loaded
                        ? "LOADED  •  " + juce::String(processor.getLoadedSampleCount()) + " SAMPLES"
                        : "NO SUPPORTED AUDIO FILES FOUND IN THAT FOLDER",
                        juce::dontSendNotification);
                }
            });
    };
    status.setText(processor.getLoadedSampleCount() > 0
        ? "SAMPLE ENGINE READY  •  " + juce::String(processor.getLoadedSampleCount()) + " SAMPLES"
        : "SAMPLE LIBRARY EMPTY  •  LOAD WAV / AIFF / FLAC FILES",
        juce::dontSendNotification);

    auto logoXml = juce::XmlDocument::parse(
        juce::String::fromUTF8(BinaryData::MKN_Cube_svg, BinaryData::MKN_Cube_svgSize));
    if (logoXml != nullptr) cubeLogo = juce::Drawable::createFromSVG(*logoXml);
}

void MKMUltimateInstrumentAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff11151d));
    auto area = getLocalBounds().toFloat();
    if (cubeLogo)
    {
        g.setOpacity(0.10f);
        cubeLogo->drawWithin(g, area.reduced(150.0f, 75.0f), juce::RectanglePlacement::centred, 1.0f);
        g.setOpacity(1.0f);
    }
    g.setColour(juce::Colour(0xff282e39)); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(12.0f), 12.0f, 1.0f);
    g.setColour(juce::Colour(0xffd99b42)); g.drawLine(24.0f, 72.0f, getWidth()-24.0f, 72.0f, 1.2f);
    g.setColour(juce::Colour(0xffd9a64e)); g.setFont(13.0f);
    g.drawText("PATCH LIBRARY", 32, 102, 220, 24, juce::Justification::left);
    g.drawText("MASTER", 650, 350, 120, 24, juce::Justification::centred);
    g.drawText("TONE", 790, 350, 120, 24, juce::Justification::centred);
}
void MKMUltimateInstrumentAudioProcessorEditor::resized()
{
    title.setBounds(28, 20, 600, 42);
    category.setBounds(30, 140, 245, 42);
    patch.setBounds(30, 195, 245, 42);
    patchName.setBounds(320, 110, 570, 36);
    masterVolume.setBounds(640, 375, 130, 150);
    tone.setBounds(790, 375, 130, 150);
    playTest.setBounds(30, 265, 245, 42);
    browseSamples.setBounds(30, 318, 245, 42);
    status.setBounds(30, 555, 600, 30);
}
