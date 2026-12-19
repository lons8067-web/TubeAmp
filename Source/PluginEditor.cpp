#include "PluginEditor.h"

namespace
{
    struct PanelDef
    {
        const char* title;
        int row, col, cols;
        juce::uint32 top, bottom, accent;
    };

    // Layout grid: 12 columns x 4 rows
    const PanelDef panels[] =
    {
        { "NOISE GATE",   0, 0, 3, 0xff8a2a2a, 0xff4a1515, 0xffff5a4a },
        { "OVERDRIVE",    0, 3, 4, 0xff3f8f3f, 0xff1f4f1f, 0xffb6ff6a },
        { "DELAY",        0, 7, 5, 0xff2d5aa0, 0xff162f55, 0xff6ab0ff },
        { "AMP",          1, 0, 7, 0xff1c1c1e, 0xff0c0c0d, 0xffe0b040 },
        { "REVERB",       1, 7, 5, 0xff5b3a8c, 0xff2c1c47, 0xffc79bff },
        { "CABINET",      2, 0, 7, 0xff4a3426, 0xff261a12, 0xffff8c1a },
        { "10 BAND EQ",   2, 7, 5, 0xff7d838c, 0xff4d525a, 0xffd8dde6 },
        { "EQ-81  NEVE STYLE", 3, 0, 12, 0xff2f5675, 0xff152b3d, 0xffe8dcc0 }
    };

    struct KnobDef
    {
        const char* id;
        const char* name;
        int panel;      // index into panels
        int col;        // column inside the panel
        juce::uint32 accent = 0;   // 0 = use the panel colour
    };

    const KnobDef knobDefs[] =
    {
        { "gate",      "THRESH",    0, 1 }, { "gateRel",   "RELEASE",   0, 2 },
        { "odDrive",   "DRIVE",     1, 1 }, { "odTone",    "TONE",      1, 2 }, { "odLevel",   "LEVEL",     1, 3 },
        { "delayTime", "TIME",      2, 1 }, { "delayFb",   "FEEDBACK",  2, 2 },
        { "delayTone", "TONE",      2, 3 }, { "delayMix",  "MIX",       2, 4 },
        { "input",     "INPUT",     3, 0 }, { "gain",      "GAIN",      3, 1 }, { "bass",      "BASS",      3, 2 },
        { "mid",       "MID",       3, 3 }, { "treble",    "TREBLE",    3, 4 }, { "presence",  "PRESENCE",  3, 5 },
        { "master",    "MASTER",    3, 6 },
        { "revSize",   "SIZE",      4, 1 }, { "revDamp",   "DAMP",      4, 2 },
        { "revWidth",  "WIDTH",     4, 3 }, { "revMix",    "MIX",       4, 4 },
        { "cabLow",    "LOW CUT",   5, 2 }, { "cabHigh",   "HIGH CUT",  5, 3 }, { "cabRes",    "RESONANCE", 5, 4 },
        { "cabMic",    "MIC",       5, 5 }, { "cabLevel",  "LEVEL",     5, 6 },
        // EQ-81
        { "eq81In",      "IN dB",   7, 0, 0xffe05050 }, { "eq81Out",     "OUT dB",  7, 1, 0xff4a90f0 },
        { "eq81LfFreq",  "LF Hz",   7, 2 },             { "eq81LfGain",  "LF",      7, 3 },
        { "eq81LmfFreq", "LMF Hz",  7, 4 },             { "eq81LmfGain", "LMF",     7, 5 },
        { "eq81HmfFreq", "HMF kHz", 7, 6 },             { "eq81HmfGain", "HMF",     7, 7 },
        { "eq81HfFreq",  "HF kHz",  7, 8 },             { "eq81HfGain",  "HF",      7, 9 },
        { "eq81Filter",  "FILTER",  7, 10, 0xff4a90f0 }
    };

    struct ToggleDef
    {
        const char* id;
        int panel;          // colour comes from this panel
        int row, col;       // position on the grid
        bool header;        // true: small switch in the panel header, false: footswitch in a cell
        const char* text;   // "OFF|ON" style label, empty = default
    };

    const ToggleDef toggleDefs[] =
    {
        { "gateOn",     0, 0, 0,  false, "" },
        { "odOn",       1, 0, 3,  false, "" },
        { "delayOn",    2, 0, 7,  false, "" },
        { "revOn",      4, 1, 7,  false, "" },
        { "eqOn",       6, 2, 7,  true,  "" },
        { "eq81On",     7, 3, 11, false, "" },
        { "eq81Mic",    7, 3, 0,  true,  "LINE|MIC" },
        { "eq81LfBell", 7, 3, 3,  true,  "SHELF|BELL" },
        { "eq81LmfHiQ", 7, 3, 5,  true,  "LO Q|HI Q" },
        { "eq81HmfHiQ", 7, 3, 7,  true,  "LO Q|HI Q" },
        { "eq81HfBell", 7, 3, 9,  true,  "SHELF|BELL" }
    };

    // MXR M108 order: VOL, 31, 62, 125, 250, 500, 1K, 2K, 4K, 8K, 16K, GAIN
    const char* eqSliderIds[12]    { "eqVol", "eq0", "eq1", "eq2", "eq3", "eq4",
                                     "eq5", "eq6", "eq7", "eq8", "eq9", "eqGain" };
    const char* eqSliderLabels[12] { "VOL", "31", "62", "125", "250", "500",
                                     "1K", "2K", "4K", "8K", "16K", "GAIN" };
}

constexpr int AmpEditor::rowY[4];

AmpEditor::AmpEditor (AmpProcessor& p) : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&laf);

    for (int i = 0; i < numKnobs; ++i)
    {
        auto& k = knobs[(size_t) i];
        const auto& d = knobDefs[i];
        const juce::Colour accent (d.accent != 0 ? d.accent : panels[d.panel].accent);

        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                                      juce::MathConstants<float>::pi * 2.8f, true);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 16);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        k.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);

        k.label.setText (d.name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, juce::Colour (0xffe6e6e6));
        k.label.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<SliderAtt> (p.apvts, d.id, k.slider);
    }

    for (int i = 0; i < numToggles; ++i)
    {
        auto& t = toggles[(size_t) i];
        t.setColour (juce::ToggleButton::tickColourId, juce::Colour (panels[toggleDefs[i].panel].accent));
        if (toggleDefs[i].text[0] != 0)
            t.setButtonText (toggleDefs[i].text);
        addAndMakeVisible (t);
        toggleAtts[(size_t) i] = std::make_unique<ButtonAtt> (p.apvts, toggleDefs[i].id, t);
    }

    // 10-band EQ faders
    for (int i = 0; i < numEqSliders; ++i)
    {
        auto& s = eqSliders[(size_t) i];
        s.setSliderStyle (juce::Slider::LinearVertical);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setPopupDisplayEnabled (true, true, this);
        s.setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (s);

        auto& l = eqLabels[(size_t) i];
        l.setText (eqSliderLabels[i], juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setColour (juce::Label::textColourId, juce::Colours::white);
        l.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        addAndMakeVisible (l);

        eqAtts[(size_t) i] = std::make_unique<SliderAtt> (p.apvts, eqSliderIds[i], s);
    }

    // Amp model selector
    ampBox.addItemList (p.apvts.getParameter ("ampModel")->getAllValueStrings(), 1);
    ampBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1a1a1d));
    ampBox.setColour (juce::ComboBox::textColourId, juce::Colours::white);
    ampBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xffe0b040));
    ampBox.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xffe0b040));
    addAndMakeVisible (ampBox);
    ampAtt = std::make_unique<ComboAtt> (p.apvts, "ampModel", ampBox);

    // Rectifier: Bold (silicon diodes) or Spongy (tube) - changes the power supply sag
    rectBox.addItemList (p.apvts.getParameter ("rectifier")->getAllValueStrings(), 1);
    rectBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1a1a1d));
    rectBox.setColour (juce::ComboBox::textColourId, juce::Colours::white);
    rectBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xffe0b040));
    rectBox.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xffe0b040));
    addAndMakeVisible (rectBox);
    rectAtt = std::make_unique<ComboAtt> (p.apvts, "rectifier", rectBox);

    // Cabinet selector + IR loader
    cabBox.addItemList (p.apvts.getParameter ("cabType")->getAllValueStrings(), 1);
    cabBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1a1a1d));
    cabBox.setColour (juce::ComboBox::textColourId, juce::Colours::white);
    cabBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xffff8c1a));
    cabBox.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xffff8c1a));
    addAndMakeVisible (cabBox);
    cabAtt = std::make_unique<ComboAtt> (p.apvts, "cabType", cabBox);

    loadIrButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2a2f));
    loadIrButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    addAndMakeVisible (loadIrButton);

    irLabel.setColour (juce::Label::textColourId, juce::Colour (0xffd9c7b8));
    irLabel.setFont (juce::FontOptions (12.0f));
    const auto irPath = p.apvts.state.getProperty ("irPath").toString();
    irLabel.setText (irPath.isNotEmpty() ? juce::File (irPath).getFileName() : "no IR loaded",
                     juce::dontSendNotification);
    addAndMakeVisible (irLabel);

    loadIrButton.onClick = [this]
    {
        juce::Component::SafePointer<AmpEditor> safe (this);
        chooser = std::make_unique<juce::FileChooser> ("Select cabinet impulse response",
                                                       juce::File(), "*.wav;*.aiff;*.aif;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;

            safe->processor.loadIR (f);
            safe->irLabel.setText (f.getFileName(), juce::dontSendNotification);

            if (auto* prm = safe->processor.apvts.getParameter ("cabType"))
                prm->setValueNotifyingHost (prm->convertTo0to1 (5.0f));   // switch to "Custom IR"
        });
    };

    setSize (1100, 710);
}

AmpEditor::~AmpEditor()
{
    setLookAndFeel (nullptr);
}

void AmpEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2a2f), 0.0f, 0.0f,
                                             juce::Colour (0xff0f0f11), 0.0f, (float) getHeight(), false));
    g.fillAll();

    g.setColour (juce::Colour (0xffff8c1a));
    g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
    g.drawText ("TUBE AMP", 20, 8, 220, 40, juce::Justification::centredLeft);
    g.setColour (juce::Colours::grey);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("gate  /  overdrive  /  preamp  /  cabinet  /  eq  /  delay  /  reverb",
                230, 8, 700, 40, juce::Justification::centredLeft);

    for (const auto& pd : panels)
    {
        const juce::Rectangle<float> r ((float) (10 + pd.col * cellW + 3), (float) rowY[pd.row],
                                        (float) (pd.cols * cellW - 6), 150.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (pd.top), r.getX(), r.getY(),
                                                 juce::Colour (pd.bottom), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colour (pd.accent).withAlpha (0.8f));
        g.drawRoundedRectangle (r, 10.0f, 2.0f);

        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (pd.title, r.toNearestInt().reduced (14, 4).removeFromTop (20),
                    juce::Justification::centredRight);
    }
}

void AmpEditor::resized()
{
    auto cellRect = [] (int row, int col, int span = 1)
    {
        return juce::Rectangle<int> (10 + col * cellW, rowY[row] + 26, span * cellW, 118);
    };

    for (int i = 0; i < numKnobs; ++i)
    {
        const auto& d = knobDefs[i];
        auto r = cellRect (panels[d.panel].row, panels[d.panel].col + d.col);
        knobs[(size_t) i].label.setBounds (r.removeFromTop (18));
        knobs[(size_t) i].slider.setBounds (r);
    }

    // Toggles: footswitches inside a cell, or small switches in the panel header strip
    for (int i = 0; i < numToggles; ++i)
    {
        const auto& d = toggleDefs[i];
        if (d.header)
            toggles[(size_t) i].setBounds (10 + d.col * cellW + 10, rowY[d.row] + 3, 70, 20);
        else
            toggles[(size_t) i].setBounds (cellRect (d.row, d.col).reduced (8, 34));
    }

    // 10-band EQ faders
    const int eqPanelX = 10 + 7 * cellW + 3;
    const int eqX = eqPanelX + 8;
    const int colW = (5 * cellW - 6 - 16) / numEqSliders;
    const int eqY = rowY[2] + 28;
    for (int i = 0; i < numEqSliders; ++i)
    {
        const int x = eqX + i * colW;
        eqSliders[(size_t) i].setBounds (x + 2, eqY, colW - 4, 100);
        eqLabels[(size_t) i].setBounds (x, eqY + 102, colW, 14);
    }

    // Amp model selector in the AMP panel header
    ampBox.setBounds (10 + 3 + 12, rowY[1] + 3, 180, 22);
    rectBox.setBounds (10 + 3 + 12 + 188, rowY[1] + 3, 130, 22);

    // Cabinet panel: selector in the first two cells
    const auto cab = cellRect (2, 0, 2);
    cabBox.setBounds (cab.getX() + 8, cab.getY() + 8, cab.getWidth() - 16, 26);
    loadIrButton.setBounds (cab.getX() + 8, cab.getY() + 42, cab.getWidth() - 16, 26);
    irLabel.setBounds (cab.getX() + 8, cab.getY() + 74, cab.getWidth() - 16, 20);
}
