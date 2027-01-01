#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <vector>

// Medidor LUFS (ITU-R BS.1770): ponderacao K, short-term 3 s e integrado com gate
struct Loudness
{
    void prepare (double sr);
    void reset();
    void push (float l, float r);
    float shortTerm = -100.0f, integrated = -100.0f;
private:
    juce::dsp::IIR::Filter<float> shelf[2], hp[2];
    int hop = 4800, count = 0, filled = 0, pos = 0;
    double acc = 0.0;
    std::array<double, 30> blocks {};
    std::array<int, 800> histN {};
    std::array<double, 800> histE {};
};

// Limiter com lookahead: o ganho chega antes do pico, sem estourar o teto
struct Limiter
{
    void prepare (int lookaheadSamples, int detectorDelay = 0);
    void reset();
    // peak = nivel detectado agora (pode vir de um detector true peak atrasado)
    float process (float& l, float& r, float peak, float ceiling, float releaseCoef);
    int delay = 0;
private:
    int win = 1, w = 0, head = 0, tail = 0, avgPos = 0;
    juce::int64 n = 0;
    double sum = 0.0;
    float held = 1.0f;
    std::vector<float> dl, dr, qv, avg;
    std::vector<juce::int64> qi;
};

// Estima o pico entre amostras (4x, sinc janelado, BS.1770)
struct TruePeak
{
    static constexpr int taps = 16, delay = 8;
    TruePeak();
    void reset() { hist[0].fill (0); hist[1].fill (0); w = 0; }
    float push (float l, float r);
private:
    float c[4][taps] {};
    std::array<float, taps> hist[2] {};
    int w = 0;
};

class AbissalProcessor : public juce::AudioProcessor
{
public:
    AbissalProcessor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Abissal Master"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void applyPreset (int index);
    static juce::StringArray presetNames();
    // ajusta a Entrada para a cadeia receber o nivel para o qual foi calibrada
    static constexpr float targetLufs = -10.0f;
    bool calibrateInput();

    juce::AudioProcessorValueTreeState apvts;

    // medidores lidos pela interface
    std::atomic<float> mIn { -100 }, mOut { -100 }, mInt { -100 }, mPeak { -100 },
                       mComp { 0 }, mClip { 0 }, mLim { 0 }, mLow { 0 }, mHarsh { 0 };
    std::atomic<bool> resetMeters { false };

private:
    float get (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void processChunk (juce::AudioBuffer<float>&);
    void updateFilters();

    double sr = 48000.0;
    int maxBlock = 512, latency = 0;

    using IIR = juce::dsp::IIR::Filter<float>;
    IIR hpf[2], mud[2], lowSh[2], mid[2], pres[2], air[2], scHp[2], sideHp;
    juce::dsp::StateVariableTPTFilter<float> lowBand, harshBand;
    float lowEnv = 0, harshEnv = 0, compEnv = 0;

    juce::dsp::Oversampling<float> os { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true };
    Limiter limiter, safety;
    TruePeak detector, meterPeak;
    juce::AudioBuffer<float> dry;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> dryDelay { 8192 };
    Loudness inLoud, outLoud;
    double msIn = 0, msOut = 0;
    float peakHold = 0;
    juce::SmoothedValue<float> gIn, gPush, gMatch, bypassMix;
};
