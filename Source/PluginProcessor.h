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
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    using Filter      = juce::dsp::IIR::Filter<float>;
    using Coeffs      = juce::dsp::IIR::Coefficients<float>;
    using Stage       = juce::dsp::ProcessorDuplicator<Filter, Coeffs>;
    using Oversampler = juce::dsp::Oversampling<float>;
    using Smoothed    = juce::SmoothedValue<float>;
    using SmoothedMul = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static void setCoeffs (Stage& s, Coeffs::Ptr c) { *s.state = *c; }
    void updateTone (bool force);

    // Oversampling (4x) around the nonlinear preamp stages
    std::unique_ptr<Oversampler> oversampler;

    // Linear filters
    Stage tightHP;                       // input high-pass (tightens low end)
    Stage interHP, interLP;              // between preamp stages (oversampled rate)
    Stage bassF, midF, trebleF, presenceF;
    Stage outHP;                         // DC blocker after power stage
    Stage cabHP, cabLP1, cabLP2, cabPeak; // simple cabinet emulation

    SmoothedMul g1, g2;
    Smoothed masterSmooth;

    float lastInputGain = 1.0f;
    float env = 0.0f, gateGain = 1.0f;
    float gateAttack = 0.01f, gateRelease = 0.001f, envRelease = 0.999f;
    double sampleRate = 44100.0;
    float lastTone[4] { -1.f, -1.f, -1.f, -1.f };

    std::atomic<float>* pInput    = nullptr;
    std::atomic<float>* pGate     = nullptr;
    std::atomic<float>* pGain     = nullptr;
    std::atomic<float>* pBass     = nullptr;
    std::atomic<float>* pMid      = nullptr;
    std::atomic<float>* pTreble   = nullptr;
    std::atomic<float>* pPresence = nullptr;
    std::atomic<float>* pMaster   = nullptr;
    std::atomic<float>* pCab      = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpProcessor)
};
