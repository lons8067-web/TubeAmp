#pragma once
#include <JuceHeader.h>
#include "AmpModels.h"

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

    static constexpr int numEqBands = 10;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static void setCoeffs (Stage& s, Coeffs::Ptr c) { *s.state = *c; }
    void updateTone (bool force);
    void updateCab (bool force);
    void updateEq (bool force);
    void updateEq81 (bool force);

    std::unique_ptr<Oversampler> oversampler;

    Stage tightHP;
    Stage interHP, interLP;
    Stage bassF, midF, trebleF, presenceF;
    Stage outHP;
    Stage cabHP, cabRes, cabDip, cabPeak, cabLP1, cabLP2;
    std::array<Stage, numEqBands> eqBands;
    Stage e81Hp, e81Hp1, e81Lp, e81Lf, e81Lmf, e81Hmf, e81Hf;   // EQ-81 (Neve style)

    juce::dsp::Convolution convolution;

    // Schematic-based models (Marshall Plexi, Mesa Dual Rectifier)
    ampmodels::TriodePreamp preamp;
    ampmodels::TmbStack tmbStack;
    ampmodels::PowerAmp powerAmp;
    int lastPreampModel = -1;
    float lastPreampGain = -1.0f;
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
    float lastEqIn = 1.0f, lastEqOut = 1.0f;
    float lastE81In = 1.0f, lastE81Out = 1.0f;
    float lastE81[13];
    bool e81Active[6] {};
    float env = 0.0f, gateGain = 1.0f;
    float gateAttack = 0.01f, envRelease = 0.999f;
    double sampleRate = 44100.0;
    double osRate = 176400.0;
    int lastModel = -1;
    float lastTone[5] { -1.f, -1.f, -1.f, -1.f, -1.f };
    float lastCab[5] { -1.f, -1.f, -1.f, -1.f, -1.f };
    float lastEq[numEqBands];
    bool eqActive[numEqBands];
    float lastRev[4] { -1.f, -1.f, -1.f, -1.f };

    std::atomic<float>* pInput    = nullptr;
    std::atomic<float>* pGain     = nullptr;
    std::atomic<float>* pBass     = nullptr;
    std::atomic<float>* pMid      = nullptr;
    std::atomic<float>* pTreble   = nullptr;
    std::atomic<float>* pPresence = nullptr;
    std::atomic<float>* pMaster   = nullptr;
    std::atomic<float>* pAmpModel = nullptr;
    std::atomic<float>* pRectifier = nullptr;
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
    std::atomic<float>* pEqVol    = nullptr;
    std::atomic<float>* pEqGain   = nullptr;
    std::atomic<float>* pEqBand[numEqBands] {};
    std::atomic<float>* pE81On = nullptr;
    std::atomic<float>* pE81In = nullptr;
    std::atomic<float>* pE81Out = nullptr;
    std::atomic<float>* pE81Mic = nullptr;
    std::atomic<float>* pE81LfF = nullptr;
    std::atomic<float>* pE81LfG = nullptr;
    std::atomic<float>* pE81LfBell = nullptr;
    std::atomic<float>* pE81LmfF = nullptr;
    std::atomic<float>* pE81LmfG = nullptr;
    std::atomic<float>* pE81LmfQ = nullptr;
    std::atomic<float>* pE81HmfF = nullptr;
    std::atomic<float>* pE81HmfG = nullptr;
    std::atomic<float>* pE81HmfQ = nullptr;
    std::atomic<float>* pE81HfF = nullptr;
    std::atomic<float>* pE81HfG = nullptr;
    std::atomic<float>* pE81HfBell = nullptr;
    std::atomic<float>* pE81Filter = nullptr;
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
