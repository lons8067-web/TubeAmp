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

    // ---- Amp voicings ---------------------------------------------------
    struct AmpVoicing
    {
        float g1Base, g1Range;       // stage gains in dB: base + gainKnob * range
        float g2Base, g2Range;
        float g3Base, g3Range;
        float bias1, bias2, bias3;   // asymmetry of each clipping stage
        float out1, out2, out3;      // level after each stage
        bool  stage3;                // third gain stage (high gain)
        float tightHz;               // input high-pass
        float interHpHz, interLpHz;  // coupling between stages
        float bassHz, midHz, midQ, midOffsetDb, trebleHz, presHz;
        float powerDrive;            // power-amp saturation amount
    };

    const AmpVoicing voicings[3] =
    {
        // 0: Custom Tube - the original voicing
        { 6.f, 3.0f,  6.f, 1.5f,  0.f, 0.0f,  0.20f, 0.10f, 0.00f,  0.9f, 0.80f, 0.00f, false,
          80.f, 140.f, 7000.f,  100.f, 700.f, 0.8f,  0.f, 3200.f, 5500.f,  1.2f },

        // 1: Marshall Plexi - medium gain, mid-forward, loose bright crunch, power-amp compression
        { 4.f, 2.6f,  6.f, 1.6f,  0.f, 0.0f,  0.15f, 0.08f, 0.00f,  0.9f, 0.80f, 0.00f, false,
          70.f, 120.f, 8000.f,  100.f, 650.f, 0.9f,  2.f, 3000.f, 4500.f,  1.7f },

        // 2: Mesa Dual Rectifier - high gain, three cascaded stages, tight low end, scooped mids
        { 8.f, 3.0f,  8.f, 2.4f,  6.f, 1.6f,  0.25f, 0.12f, 0.05f,  0.85f, 0.80f, 0.75f, true,
          90.f, 220.f, 6000.f,   90.f, 500.f, 1.1f, -4.f, 3500.f, 6000.f,  1.4f }
    };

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
    pMaster = get ("master"); pAmpModel = get ("ampModel");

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
    interHP.prepare (osSpec);
    interLP.prepare (osSpec);
    inter2HP.prepare (osSpec);
    inter2LP.prepare (osSpec);
    convolution.prepare (spec);

    delayLine.setMaximumDelayInSamples ((int) (sr * 1.2) + 4);
    delayLine.prepare (spec);
    delayLine.reset();
    reverb.prepare (spec);
    reverb.reset();

    setCoeffs (outHP, Coeffs::makeFirstOrderHighPass (sr, 25.0f));

    updateTone (true);
    updateCab (true);
    updateEq (true);
    for (auto& v : lastRev) v = -1.0f;

    g1.reset (osRate, 0.03);
    g2.reset (osRate, 0.03);
    g3.reset (osRate, 0.03);
    g1.setCurrentAndTargetValue (dB (6.0f + *pGain * 3.0f));
    g2.setCurrentAndTargetValue (dB (6.0f + *pGain * 1.5f));
    g3.setCurrentAndTargetValue (dB (6.0f));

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

    const auto& vc = voicings[model];

    // Voicing-dependent filters (input tightness and coupling between stages)
    if (force || model != lastModel)
    {
        setCoeffs (tightHP,  Coeffs::makeHighPass (sampleRate, vc.tightHz, 0.707f));
        setCoeffs (interHP,  Coeffs::makeHighPass (osRate, vc.interHpHz, 0.707f));
        setCoeffs (inter2HP, Coeffs::makeHighPass (osRate, vc.interHpHz, 0.707f));
        setCoeffs (interLP,  Coeffs::makeLowPass  (osRate, vc.interLpHz, 0.707f));
        setCoeffs (inter2LP, Coeffs::makeLowPass  (osRate, vc.interLpHz, 0.707f));
        lastModel = model;
    }

    // Tone stack
    setCoeffs (bassF,     Coeffs::makeLowShelf  (sampleRate, vc.bassHz, 0.7f, dB (knobToDb (v[0]))));
    setCoeffs (midF,      Coeffs::makePeakFilter (sampleRate, vc.midHz, vc.midQ, dB (knobToDb (v[1]) + vc.midOffsetDb)));
    setCoeffs (trebleF,   Coeffs::makeHighShelf (sampleRate, vc.trebleHz, 0.7f, dB (knobToDb (v[2]))));
    setCoeffs (presenceF, Coeffs::makeHighShelf (sampleRate, vc.presHz, 0.7f, dB (v[3] * 0.9f)));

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

    const int model = juce::jlimit (0, 2, juce::roundToInt (pAmpModel->load()));
    const auto& vc = voicings[model];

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
    g3.setTargetValue (dB (vc.g3Base + gain * vc.g3Range));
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

    // Stage 1
    for (int i = 0; i < osN; ++i)
    {
        const float g = g1.getNextValue();
        for (int ch = 0; ch < osCh; ++ch)
            osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, vc.bias1) * vc.out1);
    }

    // Coupling filters
    {
        juce::dsp::ProcessContextReplacing<float> ctx (osBlock);
        interHP.process (ctx);
        interLP.process (ctx);
    }

    // Stage 2
    for (int i = 0; i < osN; ++i)
    {
        const float g = g2.getNextValue();
        for (int ch = 0; ch < osCh; ++ch)
            osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, vc.bias2) * vc.out2);
    }

    // Stage 3 (high-gain voicings only)
    if (vc.stage3)
    {
        {
            juce::dsp::ProcessContextReplacing<float> ctx (osBlock);
            inter2HP.process (ctx);
            inter2LP.process (ctx);
        }
        for (int i = 0; i < osN; ++i)
        {
            const float g = g3.getNextValue();
            for (int ch = 0; ch < osCh; ++ch)
                osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, vc.bias3) * vc.out3);
        }
    }

    oversampler->processSamplesDown (block);

    // 4) Tone stack + presence
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        bassF.process (ctx);
        midF.process (ctx);
        trebleF.process (ctx);
        presenceF.process (ctx);
    }

    // 5) Power amp (soft saturation) + DC blocker
    for (int ch = 0; ch < numCh; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            d[i] = std::tanh (d[i] * vc.powerDrive) * 0.9f;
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
