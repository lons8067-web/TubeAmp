#pragma once
#include "PluginProcessor.h"

class AmpEditor : public juce::AudioProcessorEditor
{
public:
    explicit AmpEditor (AmpProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAtt> attachment;
    };

    static constexpr int numKnobs = 8;
    std::array<Knob, numKnobs> knobs;

    juce::ToggleButton cabButton { "Cabinet" };
    std::unique_ptr<ButtonAtt> cabAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpEditor)
};
