#include "PluginEditor.h"

AmpEditor::AmpEditor (AmpProcessor& p) : AudioProcessorEditor (&p)
{
    static const char* ids[numKnobs]   { "gate", "input", "gain", "master",
                                         "bass", "mid", "treble", "presence" };
    static const char* names[numKnobs] { "GATE", "INPUT", "GAIN", "MASTER",
                                         "BASS", "MID", "TREBLE", "PRESENCE" };

    for (int i = 0; i < numKnobs; ++i)
    {
        auto& k = knobs[(size_t) i];

        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffff8c1a));
        k.slider.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);

        k.label.setText (names[i], juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, juce::Colour (0xffd9d9d9));
        k.label.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<SliderAtt> (p.apvts, ids[i], k.slider);
    }

    cabButton.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    cabButton.setColour (juce::ToggleButton::tickColourId, juce::Colour (0xffff8c1a));
    addAndMakeVisible (cabButton);
    cabAttachment = std::make_unique<ButtonAtt> (p.apvts, "cab", cabButton);

    setSize (560, 380);
}

void AmpEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1a1a1d));

    g.setColour (juce::Colour (0xff2a2a2f));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (8.0f), 10.0f);

    g.setColour (juce::Colour (0xffff8c1a));
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawText ("TUBE AMP", 24, 14, 300, 36, juce::Justification::centredLeft);
}

void AmpEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    area.removeFromTop (44);                         // title
    auto bottom = area.removeFromBottom (32);        // cab button row
    cabButton.setBounds (bottom.removeFromLeft (140));

    const int rows = 2, cols = 4;
    const int cw = area.getWidth() / cols;
    const int rh = area.getHeight() / rows;

    for (int i = 0; i < numKnobs; ++i)
    {
        auto cell = juce::Rectangle<int> (area.getX() + (i % cols) * cw,
                                          area.getY() + (i / cols) * rh, cw, rh).reduced (6);
        knobs[(size_t) i].label.setBounds (cell.removeFromTop (20));
        knobs[(size_t) i].slider.setBounds (cell);
    }
}
