#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

// Tiny RBJ biquad (transposed direct form II), no allocations.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void setLowpass (double fs, double f, double q)
    {
        const double w = juce::MathConstants<double>::twoPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b0 = (float) ((1 - c) / 2 / a0); b1 = (float) ((1 - c) / a0); b2 = b0;
        a1 = (float) (-2 * c / a0);      a2 = (float) ((1 - al) / a0);
    }
    void setAllpass (double fs, double f, double q)
    {
        const double w = juce::MathConstants<double>::twoPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b0 = (float) ((1 - al) / a0); b1 = (float) (-2 * c / a0); b2 = (float) ((1 + al) / a0);
        a1 = b1;                      a2 = b0;
    }
    float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0; }
};

class KickBassAlignProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    KickBassAlignProcessor();
    ~KickBassAlignProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Kick Bass Align"; }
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

    void startLearn();
    void stopLearn();   // ends a Learn early and applies the result (needs >= 0.5 s of audio)

    juce::AudioProcessorValueTreeState apvts;

    // 0 idle, 1 capturing, 2 captured (analysis pending), 3 done, 4 no signal, 5 too short
    std::atomic<int>   learnState { 0 };
    std::atomic<float> lastCorr { 0.f }, lastLagMs { 0.f };
    std::atomic<float> meterCorr { 0.f };      // live low-end correlation of kick vs. aligned bass, -1..+1
    std::atomic<float> learnElapsed { 0.f };   // seconds captured so far

private:
    static constexpr float maxAlignMs = 10.0f;   // +/- range of the delay control
    static constexpr int   extraSamples = 2;     // keeps the Lagrange interpolator happy
    static constexpr float maxLearnSeconds = 20.0f, minLearnSeconds = 0.5f;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void analyse();
    void captureForLearn (const juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>& sc);
    void setParam (const char* id, float value);

    double sr = 44100.0;
    int latency = 0;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> delay { 96000 };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> delaySmooth, polSmooth;
    Biquad allpass[2][2];
    float lastApFreq = -1.f, lastGain = 1.f;

    // learn capture
    Biquad lpKick[2], lpBass[2];
    float lastAnalysisFreq = -1.f;
    std::vector<float> kickBuf, bassBuf;
    std::atomic<int> writeIdx { 0 };
    int decimation = 4, decCount = 0;

    // live meter: kick is delayed by the reported latency so it lines up with the delayed bass output
    Biquad meterLpK[2], meterLpB[2];
    std::vector<float> kickRing;
    int ringPos = 0;
    double sKB = 0, sKK = 0, sBB = 0, meterDecay = 0.999;
    double decRate = 12000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KickBassAlignProcessor)
};
