#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Asymmetric tube-style waveshaper (bias adds even harmonics)
    inline float tube (float x, float bias)
    {
        return std::tanh (x + bias) - std::tanh (bias);
    }

    inline float dB (float db) { return juce::Decibels::decibelsToGain (db); }

    // Knob 0..10 -> -12..+12 dB
    inline float knobToDb (float k) { return (k - 5.0f) * 2.4f; }

    // ---- Custom Tube voicing (the original generic amp) ------------------
    struct AmpVoicing
    {
        float g1Base, g1Range;       // stage gains in dB: base + gainKnob * range
        float g2Base, g2Range;
        float g3Base, g3Range;
        float bias1, bias2, bias3;   // asymmetry of each clipping stage
        float out1, out2, out3;      // level after each stage
        bool  stage3;
        float tightHz;               // input high-pass
        float interHpHz, interLpHz;  // coupling between stages
        float bassHz, midHz, midQ, midOffsetDb, trebleHz, presHz;
        float powerDrive;            // power-amp saturation amount
    };

    const AmpVoicing customVoicing =
        { 6.f, 3.0f,  6.f, 1.5f,  0.f, 0.0f,  0.20f, 0.10f, 0.00f,  0.9f, 0.80f, 0.00f, false,
          80.f, 140.f, 7000.f,  100.f, 700.f, 0.8f,  0.f, 3200.f, 5500.f,  1.2f };

    // ---- Cabinets -------------------------------------------------------
    struct CabShape
    {
        float resHz, resDb, resQ;   // low "thump" resonance
        float dipHz, dipDb, dipQ;   // mid dip
        float pkHz,  pkDb,  pkQ;    // upper-mid speaker peak
    };

    const CabShape cabShapes[4] =
    {
        { 110.f, 3.0f, 1.2f,  900.f, -2.0f, 0.8f, 2400.f, 4.0f, 1.0f },  // 1x12 Combo
        { 100.f, 2.0f, 1.0f, 1200.f, -2.5f, 0.7f, 2800.f, 3.0f, 0.9f },  // 2x12 Open
        {  85.f, 4.5f, 1.0f,  450.f, -2.0f, 0.9f, 2000.f, 4.5f, 0.9f },  // 4x12 Classic
        {  95.f, 3.0f, 1.3f,  650.f, -4.0f, 0.8f, 3200.f, 3.5f, 1.1f }   // 4x12 Modern
    };

    // ---- EQ-81 (Neve style) switch positions (index 0 = Off) ---------------
    const float e81LfFreqs[6]   { 0.f, 33.f, 56.f, 100.f, 180.f, 330.f };
    const float e81LmfFreqs[11] { 0.f, 220.f, 270.f, 330.f, 390.f, 470.f, 560.f, 680.f, 820.f, 1000.f, 1200.f };
    const float e81HmfFreqs[11] { 0.f, 1500.f, 1800.f, 2200.f, 2700.f, 3300.f, 3900.f, 4700.f, 5600.f, 6800.f, 8200.f };
    const float e81HfFreqs[6]   { 0.f, 3300.f, 4700.f, 6800.f, 10000.f, 15000.f };
    const float e81HpFreqs[6]   { 0.f, 27.f, 47.f, 82.f, 100.f, 270.f };           // filter switch 1..5
    const float e81LpFreqs[5]   { 18000.f, 12000.f, 8200.f, 5600.f, 3900.f };      // filter switch 6..10

    // ---- 10-band graphic EQ (MXR M108 style) ---------------------------
    const char* eqIds[10]  { "eq0", "eq1", "eq2", "eq3", "eq4", "eq5", "eq6", "eq7", "eq8", "eq9" };
    const char* eqNames[10] { "EQ 31 Hz", "EQ 62 Hz", "EQ 125 Hz", "EQ 250 Hz", "EQ 500 Hz",
                              "EQ 1 kHz", "EQ 2 kHz", "EQ 4 kHz", "EQ 8 kHz", "EQ 16 kHz" };
    const float eqFreqs[10] { 31.25f, 62.5f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
}

AmpProcessor::AmpProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };

    pInput = get ("input");   pGain = get ("gain");     pBass = get ("bass");
    pMid = get ("mid");       pTreble = get ("treble"); pPresence = get ("presence");
    pMaster = get ("master"); pAmpModel = get ("ampModel"); pRectifier = get ("rectifier");

    pGateOn = get ("gateOn"); pGate = get ("gate");     pGateRel = get ("gateRel");
    pOdOn = get ("odOn");     pOdDrive = get ("odDrive"); pOdTone = get ("odTone");
    pOdLevel = get ("odLevel");

    pCabType = get ("cabType"); pCabLow = get ("cabLow"); pCabHigh = get ("cabHigh");
    pCabRes = get ("cabRes");   pCabMic = get ("cabMic"); pCabLevel = get ("cabLevel");

    pEqOn = get ("eqOn"); pEqVol = get ("eqVol"); pEqGain = get ("eqGain");
    for (int i = 0; i < numEqBands; ++i)
    {
        pEqBand[i] = get (eqIds[i]);
        lastEq[i] = -99.0f;
        eqActive[i] = false;
    }

    pE81On = get ("eq81On");         pE81In = get ("eq81In");         pE81Out = get ("eq81Out");
    pE81Mic = get ("eq81Mic");
    pE81LfF = get ("eq81LfFreq");    pE81LfG = get ("eq81LfGain");    pE81LfBell = get ("eq81LfBell");
    pE81LmfF = get ("eq81LmfFreq");  pE81LmfG = get ("eq81LmfGain");  pE81LmfQ = get ("eq81LmfHiQ");
    pE81HmfF = get ("eq81HmfFreq");  pE81HmfG = get ("eq81HmfGain");  pE81HmfQ = get ("eq81HmfHiQ");
    pE81HfF = get ("eq81HfFreq");    pE81HfG = get ("eq81HfGain");    pE81HfBell = get ("eq81HfBell");
    pE81Filter = get ("eq81Filter");
    for (auto& v : lastE81) v = -99.0f;

    pDelayOn = get ("delayOn");     pDelayTime = get ("delayTime"); pDelayFb = get ("delayFb");
    pDelayTone = get ("delayTone"); pDelayMix = get ("delayMix");

    pRevOn = get ("revOn");   pRevSize = get ("revSize"); pRevDamp = get ("revDamp");
    pRevWidth = get ("revWidth"); pRevMix = get ("revMix");
}

juce::AudioProcessorValueTreeState::ParameterLayout AmpProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&] (const char* id, const char* name, float lo, float hi, float def)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float> (lo, hi, 0.01f), def));
    };
    auto addBool = [&] (const char* id, const char* name, bool def)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { id, 1 }, name, def));
    };

    // Noise gate pedal
    addBool  ("gateOn",  "Gate On", false);
    addFloat ("gate",    "Gate Threshold", -70.0f, -20.0f, -50.0f);
    addFloat ("gateRel", "Gate Release",    20.0f, 400.0f,  80.0f);

    // Overdrive pedal
    addBool  ("odOn",    "Overdrive On", false);
    addFloat ("odDrive", "OD Drive",  0.0f, 10.0f,  4.0f);
    addFloat ("odTone",  "OD Tone",   0.0f, 10.0f,  5.0f);
    addFloat ("odLevel", "OD Level", -24.0f,  6.0f, -4.0f);

    // Amp
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "ampModel", 1 }, "Amp Model",
        juce::StringArray { "Custom Tube", "Marshall Plexi", "Mesa Dual Rectifier" }, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "rectifier", 1 }, "Rectifier",
        juce::StringArray { "Bold (silicon)", "Spongy (tube)" }, 0));
    addFloat ("input",    "Input",    -12.0f, 12.0f,  0.0f);
    addFloat ("gain",     "Gain",       0.0f, 10.0f,  5.0f);
    addFloat ("bass",     "Bass",       0.0f, 10.0f,  5.0f);
    addFloat ("mid",      "Mid",        0.0f, 10.0f,  5.0f);
    addFloat ("treble",   "Treble",     0.0f, 10.0f,  5.0f);
    addFloat ("presence", "Presence",   0.0f, 10.0f,  4.0f);
    addFloat ("master",   "Master",   -40.0f,  6.0f, -12.0f);

    // Cabinet
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "cabType", 1 }, "Cabinet",
        juce::StringArray { "Off", "1x12 Combo", "2x12 Open", "4x12 Classic", "4x12 Modern", "Custom IR" },
        3));
    addFloat ("cabLow",   "Cab Low Cut",   50.0f,  250.0f,   80.0f);
    addFloat ("cabHigh",  "Cab High Cut", 2500.0f, 10000.0f, 6000.0f);
    addFloat ("cabRes",   "Cab Resonance", -6.0f,    6.0f,    0.0f);
    addFloat ("cabMic",   "Cab Mic",        0.0f,   10.0f,    5.0f);
    addFloat ("cabLevel", "Cab Level",    -12.0f,   12.0f,    0.0f);

    // 10-band graphic EQ after the cabinet
    addBool  ("eqOn",   "EQ On", false);
    addFloat ("eqVol",  "EQ Volume", -12.0f, 12.0f, 0.0f);
    addFloat ("eqGain", "EQ Gain",   -12.0f, 12.0f, 0.0f);
    for (int i = 0; i < numEqBands; ++i)
        addFloat (eqIds[i], eqNames[i], -12.0f, 12.0f, 0.0f);

    // EQ-81: Neve-style 4-band EQ with high-pass / low-pass filter
    addBool  ("eq81On",  "EQ81 On", false);
    addFloat ("eq81In",  "EQ81 In",  -20.0f, 20.0f, 0.0f);
    addFloat ("eq81Out", "EQ81 Out", -20.0f, 20.0f, 0.0f);
    addBool  ("eq81Mic", "EQ81 Mic Input", false);

    auto addChoice = [&] (const char* id, const char* name, juce::StringArray items)
    {
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, 0));
    };
    addChoice ("eq81LfFreq",  "EQ81 LF Freq",  { "Off", "33 Hz", "56 Hz", "100 Hz", "180 Hz", "330 Hz" });
    addFloat  ("eq81LfGain",  "EQ81 LF Gain",  -15.0f, 15.0f, 0.0f);
    addBool   ("eq81LfBell",  "EQ81 LF Bell",  false);
    addChoice ("eq81LmfFreq", "EQ81 LMF Freq", { "Off", "220 Hz", "270 Hz", "330 Hz", "390 Hz", "470 Hz",
                                                 "560 Hz", "680 Hz", "820 Hz", "1.0 kHz", "1.2 kHz" });
    addFloat  ("eq81LmfGain", "EQ81 LMF Gain", -15.0f, 15.0f, 0.0f);
    addBool   ("eq81LmfHiQ",  "EQ81 LMF Hi Q", false);
    addChoice ("eq81HmfFreq", "EQ81 HMF Freq", { "Off", "1.5 kHz", "1.8 kHz", "2.2 kHz", "2.7 kHz", "3.3 kHz",
                                                 "3.9 kHz", "4.7 kHz", "5.6 kHz", "6.8 kHz", "8.2 kHz" });
    addFloat  ("eq81HmfGain", "EQ81 HMF Gain", -15.0f, 15.0f, 0.0f);
    addBool   ("eq81HmfHiQ",  "EQ81 HMF Hi Q", false);
    addChoice ("eq81HfFreq",  "EQ81 HF Freq",  { "Off", "3.3 kHz", "4.7 kHz", "6.8 kHz", "10 kHz", "15 kHz" });
    addFloat  ("eq81HfGain",  "EQ81 HF Gain",  -15.0f, 15.0f, 0.0f);
    addBool   ("eq81HfBell",  "EQ81 HF Bell",  false);
    addChoice ("eq81Filter",  "EQ81 Filter",   { "Off", "HPF 27 Hz", "HPF 47 Hz", "HPF 82 Hz", "HPF 100 Hz",
                                                 "HPF 270 Hz", "LPF 18 kHz", "LPF 12 kHz", "LPF 8.2 kHz",
                                                 "LPF 5.6 kHz", "LPF 3.9 kHz" });

    // Delay
    addBool  ("delayOn",   "Delay On", false);
    addFloat ("delayTime", "Delay Time",     20.0f, 1000.0f, 350.0f);
    addFloat ("delayFb",   "Delay Feedback",  0.0f,   90.0f,  30.0f);
    addFloat ("delayTone", "Delay Tone",      0.0f,   10.0f,   6.0f);
    addFloat ("delayMix",  "Delay Mix",       0.0f,  100.0f,  25.0f);

    // Reverb
    addBool  ("revOn",    "Reverb On", false);
    addFloat ("revSize",  "Reverb Size",  0.0f,  10.0f,  4.0f);
    addFloat ("revDamp",  "Reverb Damp",  0.0f,  10.0f,  5.0f);
    addFloat ("revWidth", "Reverb Width", 0.0f,  10.0f, 10.0f);
    addFloat ("revMix",   "Reverb Mix",   0.0f, 100.0f, 20.0f);

    return layout;
}

bool AmpProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == layouts.getMainInputChannelSet();
}

void AmpProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate = sr;
    osRate = sr * 4.0;
    const auto nCh = (juce::uint32) juce::jmax (1, getTotalNumOutputChannels());

    oversampler = std::make_unique<Oversampler> (
        nCh, 2, Oversampler::filterHalfBandPolyphaseIIR, true, false);
    oversampler->initProcessing ((size_t) samplesPerBlock);
    setLatencySamples (juce::roundToInt (oversampler->getLatencyInSamples()));

    juce::dsp::ProcessSpec spec   { sr,     (juce::uint32) samplesPerBlock,     nCh };
    juce::dsp::ProcessSpec osSpec { osRate, (juce::uint32) samplesPerBlock * 4, nCh };

    for (auto* s : { &tightHP, &bassF, &midF, &trebleF, &presenceF, &outHP,
                     &cabHP, &cabRes, &cabDip, &cabPeak, &cabLP1, &cabLP2 })
        s->prepare (spec);
    for (auto& s : eqBands)
        s.prepare (spec);
    for (auto* s : { &e81Hp, &e81Hp1, &e81Lp, &e81Lf, &e81Lmf, &e81Hmf, &e81Hf })
        s->prepare (spec);
    interHP.prepare (osSpec);
    interLP.prepare (osSpec);
    convolution.prepare (spec);

    delayLine.setMaximumDelayInSamples ((int) (sr * 1.2) + 4);
    delayLine.prepare (spec);
    delayLine.reset();
    reverb.prepare (spec);
    reverb.reset();

    setCoeffs (outHP, Coeffs::makeFirstOrderHighPass (sr, 25.0f));

    preamp.prepare (osRate);
    powerAmp.prepare (sr);
    tmbStack.reset();
    lastPreampModel = -1;
    lastPreampGain = -1.0f;

    updateTone (true);
    updateCab (true);
    updateEq (true);
    updateEq81 (true);
    for (auto& v : lastRev) v = -1.0f;

    g1.reset (osRate, 0.03);
    g2.reset (osRate, 0.03);
    g1.setCurrentAndTargetValue (dB (6.0f + *pGain * 3.0f));
    g2.setCurrentAndTargetValue (dB (6.0f + *pGain * 1.5f));

    odGain.reset (osRate, 0.03);
    odLevel.reset (osRate, 0.03);
    odGain.setCurrentAndTargetValue (dB (*pOdDrive * 3.6f));
    odLevel.setCurrentAndTargetValue (dB (*pOdLevel));
    odHpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 720.0f / (float) osRate);
    for (int c = 0; c < 2; ++c) { odLow[c] = 0.0f; odToneState[c] = 0.0f; delayLp[c] = 0.0f; }

    delaySamples.reset (sr, 0.08);
    delaySamples.setCurrentAndTargetValue (*pDelayTime * 0.001f * (float) sr);
    delayWasOn = false;
    reverbWasOn = false;

    masterSmooth.reset (sr, 0.03);
    masterSmooth.setCurrentAndTargetValue (dB (*pMaster));

    lastInputGain = dB (*pInput);
    lastCabGain = 1.0f;
    lastEqIn = lastEqOut = 1.0f;
    lastE81In = lastE81Out = 1.0f;
    env = 0.0f;
    gateGain = 1.0f;
    gateAttack  = 1.0f - std::exp (-1.0f / (0.002f * (float) sr));
    envRelease  = std::exp (-1.0f / (0.100f * (float) sr));
}

void AmpProcessor::updateTone (bool force)
{
    const int model = juce::jlimit (0, 2, juce::roundToInt (pAmpModel->load()));
    const float v[5] { pBass->load(), pMid->load(), pTreble->load(), pPresence->load(), (float) model };

    bool changed = force;
    for (int i = 0; i < 5; ++i)
        if (v[i] != lastTone[i]) changed = true;
    if (! changed) return;

    if (model == 0)
    {
        // Custom Tube: generic shelving/peaking tone stack
        const auto& vc = customVoicing;
        if (force || model != lastModel)
        {
            setCoeffs (tightHP, Coeffs::makeHighPass (sampleRate, vc.tightHz, 0.707f));
            setCoeffs (interHP, Coeffs::makeHighPass (osRate, vc.interHpHz, 0.707f));
            setCoeffs (interLP, Coeffs::makeLowPass  (osRate, vc.interLpHz, 0.707f));
        }

        setCoeffs (bassF,     Coeffs::makeLowShelf  (sampleRate, vc.bassHz, 0.7f, dB (knobToDb (v[0]))));
        setCoeffs (midF,      Coeffs::makePeakFilter (sampleRate, vc.midHz, vc.midQ, dB (knobToDb (v[1]) + vc.midOffsetDb)));
        setCoeffs (trebleF,   Coeffs::makeHighShelf (sampleRate, vc.trebleHz, 0.7f, dB (knobToDb (v[2]))));
        setCoeffs (presenceF, Coeffs::makeHighShelf (sampleRate, vc.presHz, 0.7f, dB (v[3] * 0.9f)));
    }
    else
    {
        // Schematic models: real TMB tone stack solved from the circuit
        const auto& vm = ampmodels::getVoicing (model);
        if (force || model != lastModel)
        {
            setCoeffs (tightHP, Coeffs::makeHighPass (sampleRate, (float) vm.tightHz, 0.707f));
            tmbStack.reset();
        }

        const double bassPos = (double) v[0] / 10.0;
        tmbStack.set (sampleRate, (double) v[2] / 10.0, bassPos * bassPos, (double) v[1] / 10.0, vm.stack);
        setCoeffs (presenceF, Coeffs::makeHighShelf (sampleRate, (float) vm.presenceHz, 0.7f, dB (v[3] * 0.9f)));
    }

    lastModel = model;
    for (int i = 0; i < 5; ++i) lastTone[i] = v[i];
}

void AmpProcessor::updateCab (bool force)
{
    const float v[5] { pCabType->load(), pCabLow->load(), pCabHigh->load(),
                       pCabRes->load(), pCabMic->load() };

    bool changed = force;
    for (int i = 0; i < 5; ++i)
        if (v[i] != lastCab[i]) changed = true;
    if (! changed) return;

    const int t = juce::jlimit (1, 4, juce::roundToInt (v[0])) - 1;
    const auto& s = cabShapes[t];
    const float high = juce::jmin (v[2], (float) (sampleRate * 0.45));
    const float high2 = juce::jmin (high * 1.25f, (float) (sampleRate * 0.45));
    const float micDb = (v[4] - 5.0f) * 0.8f;   // mic position: edge (dark) .. centre (bright)

    setCoeffs (cabHP,   Coeffs::makeHighPass   (sampleRate, v[1], 0.8f));
    setCoeffs (cabRes,  Coeffs::makePeakFilter (sampleRate, s.resHz, s.resQ, dB (s.resDb + v[3])));
    setCoeffs (cabDip,  Coeffs::makePeakFilter (sampleRate, s.dipHz, s.dipQ, dB (s.dipDb)));
    setCoeffs (cabPeak, Coeffs::makePeakFilter (sampleRate, s.pkHz,  s.pkQ,  dB (s.pkDb + micDb)));
    setCoeffs (cabLP1,  Coeffs::makeLowPass    (sampleRate, high,  0.8f));
    setCoeffs (cabLP2,  Coeffs::makeLowPass    (sampleRate, high2, 0.707f));

    for (int i = 0; i < 5; ++i) lastCab[i] = v[i];
}

void AmpProcessor::updateEq (bool force)
{
    for (int i = 0; i < numEqBands; ++i)
    {
        const float v = pEqBand[i]->load();
        if (force || v != lastEq[i])
        {
            const float f = juce::jmin (eqFreqs[i], (float) (sampleRate * 0.45));
            setCoeffs (eqBands[(size_t) i], Coeffs::makePeakFilter (sampleRate, f, 1.2f, dB (v)));
            lastEq[i] = v;
        }
        eqActive[i] = std::abs (v) > 0.05f;
    }
}

void AmpProcessor::updateEq81 (bool force)
{
    const float v[13] { pE81LfF->load(),  pE81LfG->load(),  pE81LfBell->load(),
                        pE81LmfF->load(), pE81LmfG->load(), pE81LmfQ->load(),
                        pE81HmfF->load(), pE81HmfG->load(), pE81HmfQ->load(),
                        pE81HfF->load(),  pE81HfG->load(),  pE81HfBell->load(),
                        pE81Filter->load() };

    bool changed = force;
    for (int i = 0; i < 13; ++i)
        if (v[i] != lastE81[i]) changed = true;
    if (! changed) return;

    const float maxF = (float) (sampleRate * 0.45);
    const int lf  = juce::jlimit (0, 5,  juce::roundToInt (v[0]));
    const int lmf = juce::jlimit (0, 10, juce::roundToInt (v[3]));
    const int hmf = juce::jlimit (0, 10, juce::roundToInt (v[6]));
    const int hf  = juce::jlimit (0, 5,  juce::roundToInt (v[9]));
    const int flt = juce::jlimit (0, 10, juce::roundToInt (v[12]));

    e81Active[0] = lf > 0;
    e81Active[1] = lmf > 0;
    e81Active[2] = hmf > 0;
    e81Active[3] = hf > 0;
    e81Active[4] = flt >= 1 && flt <= 5;
    e81Active[5] = flt >= 6;

    // Low band: shelf, or bell when the button is pressed
    if (lf > 0)
    {
        const float f = e81LfFreqs[lf];
        setCoeffs (e81Lf, v[2] > 0.5f ? Coeffs::makePeakFilter (sampleRate, f, 0.9f, dB (v[1]))
                                      : Coeffs::makeLowShelf  (sampleRate, f, 0.6f, dB (v[1])));
    }

    // Low-mid and high-mid bells; HI Q makes them narrow
    if (lmf > 0)
        setCoeffs (e81Lmf, Coeffs::makePeakFilter (sampleRate, e81LmfFreqs[lmf], v[5] > 0.5f ? 3.0f : 0.8f, dB (v[4])));
    if (hmf > 0)
        setCoeffs (e81Hmf, Coeffs::makePeakFilter (sampleRate, e81HmfFreqs[hmf], v[8] > 0.5f ? 3.0f : 0.8f, dB (v[7])));

    // High band: shelf, or bell when the button is pressed
    if (hf > 0)
    {
        const float f = juce::jmin (e81HfFreqs[hf], maxF);
        setCoeffs (e81Hf, v[11] > 0.5f ? Coeffs::makePeakFilter (sampleRate, f, 0.8f, dB (v[10]))
                                       : Coeffs::makeHighShelf  (sampleRate, f, 0.6f, dB (v[10])));
    }

    // Filter switch: high-pass 18 dB/oct (left half) or low-pass 12 dB/oct (right half)
    if (flt >= 1 && flt <= 5)
    {
        setCoeffs (e81Hp,  Coeffs::makeHighPass (sampleRate, e81HpFreqs[flt], 0.707f));
        setCoeffs (e81Hp1, Coeffs::makeFirstOrderHighPass (sampleRate, e81HpFreqs[flt]));
    }
    else if (flt >= 6)
    {
        setCoeffs (e81Lp, Coeffs::makeLowPass (sampleRate, juce::jmin (e81LpFreqs[flt - 6], maxF), 0.707f));
    }

    for (int i = 0; i < 13; ++i) lastE81[i] = v[i];
}

void AmpProcessor::loadIR (const juce::File& file)
{
    if (! file.existsAsFile()) return;

    apvts.state.setProperty ("irPath", file.getFullPathName(), nullptr);
    convolution.loadImpulseResponse (file,
                                     juce::dsp::Convolution::Stereo::yes,
                                     juce::dsp::Convolution::Trim::yes,
                                     0,
                                     juce::dsp::Convolution::Normalise::yes);
}

void AmpProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), getTotalNumInputChannels(), 2);
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
    if (numCh == 0 || oversampler == nullptr) return;

    updateTone (false);
    updateCab (false);
    updateEq (false);
    updateEq81 (false);

    const int model = juce::jlimit (0, 2, juce::roundToInt (pAmpModel->load()));
    const auto& vc = customVoicing;

    // 1) Input gain (ramped)
    const float inGain = dB (pInput->load());
    buffer.applyGainRamp (0, numSamples, lastInputGain, inGain);
    lastInputGain = inGain;

    // 2) Noise gate pedal (linked across channels)
    if (pGateOn->load() > 0.5f)
    {
        const float thr = dB (pGate->load());
        const float relCoef = 1.0f - std::exp (-1.0f / (0.001f * pGateRel->load() * (float) sampleRate));
        for (int i = 0; i < numSamples; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                peak = juce::jmax (peak, std::abs (buffer.getReadPointer (ch)[i]));

            env = peak > env ? peak : env * envRelease;
            const float target = env > thr ? 1.0f : 0.0f;
            gateGain += (target - gateGain) * (target > gateGain ? gateAttack : relCoef);

            for (int ch = 0; ch < numCh; ++ch)
                buffer.getWritePointer (ch)[i] *= gateGain;
        }
    }

    auto block = juce::dsp::AudioBlock<float> (buffer).getSubsetChannelBlock (0, (size_t) numCh);
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        tightHP.process (ctx);
    }

    // 3) Nonlinear section, 4x oversampled: overdrive pedal -> preamp stages (1-3)
    const float gain = pGain->load();
    g1.setTargetValue (dB (vc.g1Base + gain * vc.g1Range));
    g2.setTargetValue (dB (vc.g2Base + gain * vc.g2Range));
    odGain.setTargetValue (dB (pOdDrive->load() * 3.6f));
    odLevel.setTargetValue (dB (pOdLevel->load()));

    auto osBlock = oversampler->processSamplesUp (block);
    const int osN = (int) osBlock.getNumSamples();
    const int osCh = juce::jmin ((int) osBlock.getNumChannels(), 2);

    // Overdrive pedal (Tube Screamer style: mid-hump drive, soft clip, tone low-pass)
    if (pOdOn->load() > 0.5f)
    {
        const float fc = 700.0f * std::pow (8000.0f / 700.0f, pOdTone->load() / 10.0f);
        const float toneCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * fc / (float) osRate);

        for (int i = 0; i < osN; ++i)
        {
            const float g  = odGain.getNextValue();
            const float lv = odLevel.getNextValue();
            for (int ch = 0; ch < osCh; ++ch)
            {
                const float x = osBlock.getSample (ch, i);
                odLow[ch] += odHpCoef * (x - odLow[ch]);
                const float hp = x - odLow[ch];
                const float clipped = std::tanh (x + hp * (g - 1.0f));
                odToneState[ch] += toneCoef * (clipped - odToneState[ch]);
                osBlock.setSample (ch, i, odToneState[ch] * lv * 0.4f);
            }
        }
    }
    else
    {
        for (int c = 0; c < 2; ++c) { odLow[c] = 0.0f; odToneState[c] = 0.0f; }
    }

    if (model == 0)
    {
        // Custom Tube: two generic gain stages
        for (int i = 0; i < osN; ++i)
        {
            const float g = g1.getNextValue();
            for (int ch = 0; ch < osCh; ++ch)
                osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, vc.bias1) * vc.out1);
        }

        {
            juce::dsp::ProcessContextReplacing<float> ctx (osBlock);
            interHP.process (ctx);
            interLP.process (ctx);
        }

        for (int i = 0; i < osN; ++i)
        {
            const float g = g2.getNextValue();
            for (int ch = 0; ch < osCh; ++ch)
                osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, vc.bias2) * vc.out2);
        }
    }
    else
    {
        // Marshall Plexi / Mesa Dual Rectifier: 12AX7 stages built from the schematic values
        if (model != lastPreampModel || gain != lastPreampGain)
        {
            preamp.setup (model, (double) gain);
            lastPreampModel = model;
            lastPreampGain = gain;
        }

        for (int ch = 0; ch < osCh; ++ch)
            preamp.process (ch, osBlock.getChannelPointer ((size_t) ch), osN);
    }

    oversampler->processSamplesDown (block);

    // 4) Tone stack + presence
    if (model == 0)
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        bassF.process (ctx);
        midF.process (ctx);
        trebleF.process (ctx);
        presenceF.process (ctx);
    }
    else
    {
        const float makeup = (float) dB ((float) ampmodels::getVoicing (model).stackMakeupDb);
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
                d[i] = tmbStack.tick (ch, d[i]) * makeup;
        }

        juce::dsp::ProcessContextReplacing<float> ctx (block);
        presenceF.process (ctx);
    }

    // 5) Power amp (saturation + rectifier sag) + DC blocker
    const float sag = pRectifier->load() > 0.5f ? 0.6f : 0.0f;
    const float powerDrive = model == 0 ? customVoicing.powerDrive
                                        : (float) ampmodels::getVoicing (model).powerDrive;
    for (int ch = 0; ch < numCh; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            d[i] = powerAmp.tick (ch, d[i], powerDrive, sag);
    }

    const int cabType = juce::roundToInt (pCabType->load());
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        outHP.process (ctx);

        // 6) Cabinet: modelled speakers (1..4) or loaded impulse response (5)
        if (cabType == 5)
        {
            convolution.process (ctx);
        }
        else if (cabType >= 1)
        {
            cabHP.process (ctx);
            cabRes.process (ctx);
            cabDip.process (ctx);
            cabPeak.process (ctx);
            cabLP1.process (ctx);
            cabLP2.process (ctx);
        }
    }

    const float cabGain = cabType >= 1 ? dB (pCabLevel->load()) : 1.0f;
    buffer.applyGainRamp (0, numSamples, lastCabGain, cabGain);
    lastCabGain = cabGain;

    // 7) 10-band graphic EQ (gain in -> 10 bands -> volume out)
    const bool eqOn = pEqOn->load() > 0.5f;
    const float eqIn  = eqOn ? dB (pEqGain->load()) : 1.0f;
    const float eqOut = eqOn ? dB (pEqVol->load())  : 1.0f;
    buffer.applyGainRamp (0, numSamples, lastEqIn, eqIn);
    lastEqIn = eqIn;
    if (eqOn)
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        for (int i = 0; i < numEqBands; ++i)
            if (eqActive[i])
                eqBands[(size_t) i].process (ctx);
    }
    buffer.applyGainRamp (0, numSamples, lastEqOut, eqOut);
    lastEqOut = eqOut;

    // 7b) EQ-81 (Neve style): input trim -> filter -> 4 bands -> output trim
    const bool e81On = pE81On->load() > 0.5f;
    const float e81InG  = e81On ? dB (pE81In->load())  : 1.0f;
    const float e81OutG = e81On ? dB (pE81Out->load()) : 1.0f;
    buffer.applyGainRamp (0, numSamples, lastE81In, e81InG);
    lastE81In = e81InG;
    if (e81On)
    {
        if (pE81Mic->load() > 0.5f)   // MIC input: gentle transformer-style saturation
        {
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto* d = buffer.getWritePointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    d[i] = std::tanh (d[i] * 1.4f) / 1.4f;
            }
        }

        juce::dsp::ProcessContextReplacing<float> ctx (block);
        if (e81Active[4]) { e81Hp.process (ctx); e81Hp1.process (ctx); }
        if (e81Active[5]) e81Lp.process (ctx);
        if (e81Active[0]) e81Lf.process (ctx);
        if (e81Active[1]) e81Lmf.process (ctx);
        if (e81Active[2]) e81Hmf.process (ctx);
        if (e81Active[3]) e81Hf.process (ctx);
    }
    buffer.applyGainRamp (0, numSamples, lastE81Out, e81OutG);
    lastE81Out = e81OutG;

    // 8) Delay (feedback with tone-darkened repeats)
    if (pDelayOn->load() > 0.5f)
    {
        const float fb  = pDelayFb->load() * 0.01f;
        const float mix = pDelayMix->load() * 0.01f;
        const float fc  = 800.0f * std::pow (9000.0f / 800.0f, pDelayTone->load() / 10.0f);
        const float coef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * fc / (float) sampleRate);
        delaySamples.setTargetValue (pDelayTime->load() * 0.001f * (float) sampleRate);

        for (int i = 0; i < numSamples; ++i)
        {
            const float ds = delaySamples.getNextValue();
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto* d = buffer.getWritePointer (ch);
                const float x = d[i];
                const float delayed = delayLine.popSample (ch, ds, true);
                delayLp[ch] += coef * (delayed - delayLp[ch]);
                delayLine.pushSample (ch, x + delayLp[ch] * fb);
                d[i] = x + delayed * mix;
            }
        }
        delayWasOn = true;
    }
    else if (delayWasOn)
    {
        delayLine.reset();
        delayLp[0] = delayLp[1] = 0.0f;
        delayWasOn = false;
    }

    // 9) Reverb
    if (pRevOn->load() > 0.5f)
    {
        const float v[4] { pRevSize->load(), pRevDamp->load(), pRevWidth->load(), pRevMix->load() };
        bool changed = false;
        for (int i = 0; i < 4; ++i)
            if (v[i] != lastRev[i]) changed = true;

        if (changed)
        {
            juce::Reverb::Parameters rp;
            rp.roomSize   = v[0] * 0.1f;
            rp.damping    = v[1] * 0.1f;
            rp.width      = v[2] * 0.1f;
            rp.wetLevel   = v[3] * 0.01f * 0.33f;
            rp.dryLevel   = 0.5f;
            rp.freezeMode = 0.0f;
            reverb.setParameters (rp);
            for (int i = 0; i < 4; ++i) lastRev[i] = v[i];
        }

        juce::dsp::ProcessContextReplacing<float> ctx (block);
        reverb.process (ctx);
        reverbWasOn = true;
    }
    else if (reverbWasOn)
    {
        reverb.reset();
        reverbWasOn = false;
    }

    // 10) Master volume
    masterSmooth.setTargetValue (dB (pMaster->load()));
    for (int i = 0; i < numSamples; ++i)
    {
        const float m = masterSmooth.getNextValue();
        for (int ch = 0; ch < numCh; ++ch)
            buffer.getWritePointer (ch)[i] *= m;
    }
}

juce::AudioProcessorEditor* AmpProcessor::createEditor()
{
    return new AmpEditor (*this);
}

void AmpProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void AmpProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            const auto path = apvts.state.getProperty ("irPath").toString();
            if (path.isNotEmpty())
                loadIR (juce::File (path));
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AmpProcessor();
}
