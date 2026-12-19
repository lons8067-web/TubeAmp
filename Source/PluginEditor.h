#pragma once
#include "PluginProcessor.h"

// Custom look: metal knobs with glowing arcs, footswitch toggles, MXR-style EQ sliders
class AmpLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle,
                           juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (4.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + sliderPos * (endAngle - startAngle);
        const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);

        juce::Path track;
        track.addCentredArc (c.x, c.y, radius, radius, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff0b0b0c));
        g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path value;
        value.addCentredArc (c.x, c.y, radius, radius, 0.0f, startAngle, angle, true);
        g.setColour (accent);
        g.strokePath (value, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float kr = radius * 0.72f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a6a70), c.x, c.y - kr,
                                                 juce::Colour (0xff1a1a1d), c.x, c.y + kr, false));
        g.fillEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f, 1.5f);

        juce::Path pointer;
        pointer.addRoundedRectangle (-1.8f, -kr + 2.0f, 3.6f, kr * 0.5f, 1.5f);
        pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
        g.setColour (juce::Colours::white);
        g.fillPath (pointer);
    }

    // Vertical fader like the MXR ten band EQ: dark slot, centre mark, metal cap
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos,
                                                    minSliderPos, maxSliderPos, style, slider);
            return;
        }

        const float cx = (float) x + (float) width * 0.5f;
        const float top = (float) y;
        const float h = (float) height;

        g.setColour (juce::Colour (0xff0b0b0c));
        g.fillRoundedRectangle (cx - 2.5f, top, 5.0f, h, 2.5f);

        // scale marks: +12, +6, 0, -6, -12
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        for (int i = 0; i < 5; ++i)
        {
            const float yy = top + h * (float) i / 4.0f;
            const float half = (i == 2) ? 11.0f : 7.0f;
            g.drawHorizontalLine (juce::roundToInt (yy), cx - half, cx + half);
        }

        const juce::Rectangle<float> cap (cx - 9.0f, sliderPos - 5.0f, 18.0f, 10.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe4e8ee), cap.getX(), cap.getY(),
                                                 juce::Colour (0xff8b909a), cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawRoundedRectangle (cap, 2.0f, 1.0f);
        g.drawHorizontalLine (juce::roundToInt (sliderPos), cap.getX() + 3.0f, cap.getRight() - 3.0f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (2.0f);
        const bool on = b.getToggleState();
        const auto accent = b.findColour (juce::ToggleButton::tickColourId);
        const bool small = r.getHeight() < 30.0f;

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3a3f), r.getX(), r.getY(),
                                                 juce::Colour (0xff17171a), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, small ? 5.0f : 8.0f);
        g.setColour (on ? accent : juce::Colour (0xff55555a));
        g.drawRoundedRectangle (r, small ? 5.0f : 8.0f, 2.0f);

        const float ledSize = small ? 8.0f : 12.0f;
        const auto led = juce::Rectangle<float> (r.getX() + (small ? 7.0f : 10.0f),
                                                 r.getCentreY() - ledSize * 0.5f, ledSize, ledSize);
        if (on)
        {
            g.setColour (accent.withAlpha (0.35f));
            g.fillEllipse (led.expanded (3.0f));
        }
        g.setColour (on ? accent : juce::Colour (0xff2a2a2d));
        g.fillEllipse (led);

        // button text "OFFTEXT|ONTEXT" (defaults: OFF / ON)
        juce::String offText ("OFF"), onText ("ON");
        const auto parts = juce::StringArray::fromTokens (b.getButtonText(), "|", "");
        if (parts.size() == 2) { offText = parts[0]; onText = parts[1]; }

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (small ? 11.0f : 14.0f, juce::Font::bold));
        g.drawText (on ? onText : offText, r.withTrimmedLeft (small ? 20.0f : 28.0f), juce::Justification::centred);
    }
};

class AmpEditor : public juce::AudioProcessorEditor
{
public:
    explicit AmpEditor (AmpProcessor&);
    ~AmpEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAtt> attachment;
    };

    static constexpr int numKnobs = 36;
    static constexpr int numToggles = 11;
    static constexpr int numEqSliders = 12;   // VOL, 10 bands, GAIN
    static constexpr int cellW = 90;
    static constexpr int rowY[4] { 60, 220, 380, 540 };

    AmpProcessor& processor;
    AmpLookAndFeel laf;

    std::array<Knob, numKnobs> knobs;
    std::array<juce::ToggleButton, numToggles> toggles;
    std::array<std::unique_ptr<ButtonAtt>, numToggles> toggleAtts;

    std::array<juce::Slider, numEqSliders> eqSliders;
    std::array<juce::Label, numEqSliders> eqLabels;
    std::array<std::unique_ptr<SliderAtt>, numEqSliders> eqAtts;

    juce::ComboBox ampBox;
    std::unique_ptr<ComboAtt> ampAtt;
    juce::ComboBox rectBox;
    std::unique_ptr<ComboAtt> rectAtt;

    juce::ComboBox cabBox;
    std::unique_ptr<ComboAtt> cabAtt;
    juce::TextButton loadIrButton { "LOAD IR..." };
    juce::Label irLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpEditor)
};
