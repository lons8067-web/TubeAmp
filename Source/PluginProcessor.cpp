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
}

AmpProcessor::AmpProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pInput    = apvts.getRawParameterValue ("input");
    pGate     = apvts.getRawParameterValue ("gate");
    pGain     = apvts.getRawParameterValue ("gain");
    pBass     = apvts.getRawParameterValue ("bass");
    pMid      = apvts.getRawParameterValue ("mid");
    pTreble   = apvts.getRawParameterValue ("treble");
    pPresence = apvts.getRawParameterValue ("presence");
    pMaster   = apvts.getRawParameterValue ("master");
    pCab      = apvts.getRawParameterValue ("cab");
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

    addFloat ("input",    "Input",    -12.0f, 12.0f,  0.0f);
    addFloat ("gate",     "Gate",     -80.0f, -30.0f, -80.0f); // -80 = off
    addFloat ("gain",     "Gain",       0.0f, 10.0f,  5.0f);
    addFloat ("bass",     "Bass",       0.0f, 10.0f,  5.0f);
    addFloat ("mid",      "Mid",        0.0f, 10.0f,  5.0f);
    addFloat ("treble",   "Treble",     0.0f, 10.0f,  5.0f);
    addFloat ("presence", "Presence",   0.0f, 10.0f,  4.0f);
    addFloat ("master",   "Master",   -40.0f,  6.0f, -12.0f);

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "cab", 1 }, "Cabinet", true));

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
    const auto nCh = (juce::uint32) juce::jmax (1, getTotalNumOutputChannels());
    const double osRate = sr * 4.0;

    oversampler = std::make_unique<Oversampler> (
        nCh, 2, Oversampler::filterHalfBandPolyphaseIIR, true, false);
    oversampler->initProcessing ((size_t) samplesPerBlock);
    setLatencySamples (juce::roundToInt (oversampler->getLatencyInSamples()));

    juce::dsp::ProcessSpec spec   { sr,     (juce::uint32) samplesPerBlock,     nCh };
    juce::dsp::ProcessSpec osSpec { osRate, (juce::uint32) samplesPerBlock * 4, nCh };

    for (auto* s : { &tightHP, &bassF, &midF, &trebleF, &presenceF, &outHP,
                     &cabHP, &cabLP1, &cabLP2, &cabPeak })
        s->prepare (spec);
    interHP.prepare (osSpec);
    interLP.prepare (osSpec);

    setCoeffs (tightHP, Coeffs::makeHighPass (sr, 80.0f, 0.707f));
    setCoeffs (interHP, Coeffs::makeHighPass (osRate, 140.0f, 0.707f));
    setCoeffs (interLP, Coeffs::makeLowPass  (osRate, 7000.0f, 0.707f));
    setCoeffs (outHP,   Coeffs::makeFirstOrderHighPass (sr, 25.0f));
    setCoeffs (cabHP,   Coeffs::makeHighPass (sr, 85.0f, 0.8f));
    setCoeffs (cabLP1,  Coeffs::makeLowPass  (sr, 5200.0f, 0.8f));
    setCoeffs (cabLP2,  Coeffs::makeLowPass  (sr, 7500.0f, 0.707f));
    setCoeffs (cabPeak, Coeffs::makePeakFilter (sr, 2800.0f, 1.0f, dB (3.0f)));

    updateTone (true);

    g1.reset (osRate, 0.03);
    g2.reset (osRate, 0.03);
    g1.setCurrentAndTargetValue (dB (6.0f + *pGain * 3.0f));
    g2.setCurrentAndTargetValue (dB (6.0f + *pGain * 1.5f));
    masterSmooth.reset (sr, 0.03);
    masterSmooth.setCurrentAndTargetValue (dB (*pMaster));

    lastInputGain = dB (*pInput);
    env = 0.0f;
    gateGain = 1.0f;
    gateAttack  = 1.0f - std::exp (-1.0f / (0.002f * (float) sr));
    gateRelease = 1.0f - std::exp (-1.0f / (0.060f * (float) sr));
    envRelease  = std::exp (-1.0f / (0.100f * (float) sr));
}

void AmpProcessor::updateTone (bool force)
{
    const float v[4] { pBass->load(), pMid->load(), pTreble->load(), pPresence->load() };

    if (force || v[0] != lastTone[0])
        setCoeffs (bassF, Coeffs::makeLowShelf (sampleRate, 100.0f, 0.7f, dB (knobToDb (v[0]))));
    if (force || v[1] != lastTone[1])
        setCoeffs (midF, Coeffs::makePeakFilter (sampleRate, 700.0f, 0.8f, dB (knobToDb (v[1]))));
    if (force || v[2] != lastTone[2])
        setCoeffs (trebleF, Coeffs::makeHighShelf (sampleRate, 3200.0f, 0.7f, dB (knobToDb (v[2]))));
    if (force || v[3] != lastTone[3])
        setCoeffs (presenceF, Coeffs::makeHighShelf (sampleRate, 5500.0f, 0.7f, dB (v[3] * 0.9f)));

    for (int i = 0; i < 4; ++i) lastTone[i] = v[i];
}

void AmpProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), getTotalNumInputChannels());
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
    if (numCh == 0 || oversampler == nullptr) return;

    updateTone (false);

    // 1) Input gain (ramped)
    const float inGain = dB (pInput->load());
    buffer.applyGainRamp (0, numSamples, lastInputGain, inGain);
    lastInputGain = inGain;

    // 2) Noise gate (linked across channels)
    const float gateDb = pGate->load();
    if (gateDb > -79.9f)
    {
        const float thr = dB (gateDb);
        for (int i = 0; i < numSamples; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                peak = juce::jmax (peak, std::abs (buffer.getReadPointer (ch)[i]));

            env = peak > env ? peak : env * envRelease;
            const float target = env > thr ? 1.0f : 0.0f;
            gateGain += (target - gateGain) * (target > gateGain ? gateAttack : gateRelease);

            for (int ch = 0; ch < numCh; ++ch)
                buffer.getWritePointer (ch)[i] *= gateGain;
        }
    }

    auto block = juce::dsp::AudioBlock<float> (buffer).getSubsetChannelBlock (0, (size_t) numCh);
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        tightHP.process (ctx);
    }

    // 3) Nonlinear preamp, 4x oversampled
    const float gain = pGain->load();
    g1.setTargetValue (dB (6.0f + gain * 3.0f));
    g2.setTargetValue (dB (6.0f + gain * 1.5f));

    auto osBlock = oversampler->processSamplesUp (block);
    const int osN = (int) osBlock.getNumSamples();
    const int osCh = (int) osBlock.getNumChannels();

    // Stage 1
    for (int i = 0; i < osN; ++i)
    {
        const float g = g1.getNextValue();
        for (int ch = 0; ch < osCh; ++ch)
            osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, 0.20f) * 0.9f);
    }

    // Interstage coupling filters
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
            osBlock.setSample (ch, i, tube (osBlock.getSample (ch, i) * g, 0.10f) * 0.8f);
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
            d[i] = std::tanh (d[i] * 1.2f) * 0.9f;
    }
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        outHP.process (ctx);

        // 6) Cabinet emulation
        if (pCab->load() > 0.5f)
        {
            cabHP.process (ctx);
            cabPeak.process (ctx);
            cabLP1.process (ctx);
            cabLP2.process (ctx);
        }
    }

    // 7) Master volume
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
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AmpProcessor();
}
