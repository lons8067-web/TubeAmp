#pragma once
#include <JuceHeader.h>

class AmpProcessor : public juce::AudioProcessor
{
public:
    AmpProcessor();
    ~AmpProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Tube Amp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Loads a cabinet impulse response (WAV/AIFF/FLAC) for the "Custom IR" cabinet
    void loadIR (const juce::File& file);

    juce::AudioProcessorValueTreeState apvts;

private:
    using Filter      = juce::dsp::IIR::Filter<float>;
    using Coeffs      = juce::dsp::IIR::Coefficients<float>;
    using Stage       = juce::dsp::ProcessorDuplicator<Filter, Coeffs>;
    using Oversampler = juce::dsp::Oversampling<float>;
    using Smoothed    = juce::SmoothedValue<float>;
    using SmoothedMul = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;
    using Delay       = juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear>;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static void setCoeffs (Stage& s, Coeffs::Ptr c) { *s.state = *c; }
    void updateTone (bool force);
    void updateCab (bool force);
    void updateEq (bool force);

    std::unique_ptr<Oversampler> oversampler;

    Stage tightHP;
    Stage interHP, interLP;
    Stage bassF, midF, trebleF, presenceF;
    Stage outHP;
    Stage cabHP, cabRes, cabDip, cabPeak, cabLP1, cabLP2;
    Stage eqLowF, eqMidF, eqHighF;

    juce::dsp::Convolution convolution;
    Delay delayLine;
    juce::dsp::Reverb reverb;

    SmoothedMul g1, g2, odGain, odLevel;
    Smoothed masterSmooth, delaySamples;

    // Overdrive pedal state (one-pole filters, per channel, oversampled rate)
    float odLow[2] { 0.f, 0.f };
    float odToneState[2] { 0.f, 0.f };
    float odHpCoef = 0.0f;

    float delayLp[2] { 0.f, 0.f };
    bool delayWasOn = false, reverbWasOn = false;

    float lastInputGain = 1.0f;
    float lastCabGain = 1.0f;
    float env = 0.0f, gateGain = 1.0f;
    float gateAttack = 0.01f, envRelease = 0.999f;
    double sampleRate = 44100.0;
    double osRate = 176400.0;
    float lastTone[4] { -1.f, -1.f, -1.f, -1.f };
    float lastCab[5] { -1.f, -1.f, -1.f, -1.f, -1.f };
    float lastEq[4] { -99.f, -99.f, -99.f, -99.f };
    float lastRev[4] { -1.f, -1.f, -1.f, -1.f };

    std::atomic<float>* pInput    = nullptr;
    std::atomic<float>* pGain     = nullptr;
    std::atomic<float>* pBass     = nullptr;
    std::atomic<float>* pMid      = nullptr;
    std::atomic<float>* pTreble   = nullptr;
    std::atomic<float>* pPresence = nullptr;
    std::atomic<float>* pMaster   = nullptr;
    std::atomic<float>* pGateOn   = nullptr;
    std::atomic<float>* pGate     = nullptr;
    std::atomic<float>* pGateRel  = nullptr;
    std::atomic<float>* pOdOn     = nullptr;
    std::atomic<float>* pOdDrive  = nullptr;
    std::atomic<float>* pOdTone   = nullptr;
    std::atomic<float>* pOdLevel  = nullptr;
    std::atomic<float>* pCabType  = nullptr;
    std::atomic<float>* pCabLow   = nullptr;
    std::atomic<float>* pCabHigh  = nullptr;
    std::atomic<float>* pCabRes   = nullptr;
    std::atomic<float>* pCabMic   = nullptr;
    std::atomic<float>* pCabLevel = nullptr;
    std::atomic<float>* pEqOn     = nullptr;
    std::atomic<float>* pEqLow    = nullptr;
    std::atomic<float>* pEqMidG   = nullptr;
    std::atomic<float>* pEqMidF   = nullptr;
    std::atomic<float>* pEqHigh   = nullptr;
    std::atomic<float>* pDelayOn  = nullptr;
    std::atomic<float>* pDelayTime = nullptr;
    std::atomic<float>* pDelayFb  = nullptr;
    std::atomic<float>* pDelayTone = nullptr;
    std::atomic<float>* pDelayMix = nullptr;
    std::atomic<float>* pRevOn    = nullptr;
    std::atomic<float>* pRevSize  = nullptr;
    std::atomic<float>* pRevDamp  = nullptr;
    std::atomic<float>* pRevWidth = nullptr;
    std::atomic<float>* pRevMix   = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpProcessor)
};
