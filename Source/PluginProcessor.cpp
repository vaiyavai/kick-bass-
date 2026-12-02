#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout KickBassAlignProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    p.push_back (std::make_unique<AudioParameterFloat> ("delay", "Bass Delay",
        NormalisableRange<float> (-maxAlignMs, maxAlignMs, 0.01f), 0.0f, AudioParameterFloatAttributes().withLabel ("ms")));
    p.push_back (std::make_unique<AudioParameterBool> ("invert", "Invert Polarity", false));
    p.push_back (std::make_unique<AudioParameterFloat> ("phaseFreq", "Phase Freq",
        NormalisableRange<float> (20.f, 300.f, 0.1f, 0.5f), 80.f, AudioParameterFloatAttributes().withLabel ("Hz")));
    p.push_back (std::make_unique<AudioParameterChoice> ("phaseStages", "Phase Stages", StringArray { "Off", "1", "2" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> ("analysisFreq", "Analysis LPF",
        NormalisableRange<float> (50.f, 250.f, 1.f, 0.6f), 120.f, AudioParameterFloatAttributes().withLabel ("Hz")));
    p.push_back (std::make_unique<AudioParameterFloat> ("gain", "Bass Gain",
        NormalisableRange<float> (-12.f, 12.f, 0.1f), 0.f, AudioParameterFloatAttributes().withLabel ("dB")));
    return { p.begin(), p.end() };
}

KickBassAlignProcessor::KickBassAlignProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    startTimerHz (10);
}

bool KickBassAlignProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out || (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())) return false;
    const auto sc = l.getChannelSet (true, 1);
    return sc.isDisabled() || sc == juce::AudioChannelSet::mono() || sc == juce::AudioChannelSet::stereo();
}

void KickBassAlignProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    latency = (int) std::ceil (maxAlignMs * 0.001 * sr) + extraSamples;
    setLatencySamples (latency);   // host compensates the other tracks, so the bass can move "earlier" too

    delay.prepare ({ sr, (juce::uint32) samplesPerBlock, 2 });
    delay.setMaximumDelayInSamples (2 * latency + 4);
    delay.reset();

    delaySmooth.reset (sr, 0.03); delaySmooth.setCurrentAndTargetValue ((float) latency);
    polSmooth.reset (sr, 0.005);  polSmooth.setCurrentAndTargetValue (1.f);
    for (auto& ch : allpass) for (auto& a : ch) a.reset();
    lastApFreq = -1.f; lastAnalysisFreq = -1.f; lastGain = 1.f;

    decimation = std::max (1, (int) std::round (sr / 12000.0));
    decRate = sr / decimation;
    const size_t n = (size_t) (maxLearnSeconds * decRate);
    kickBuf.assign (n, 0.f); bassBuf.assign (n, 0.f);
    kickRing.assign ((size_t) latency + 1, 0.f); ringPos = 0;
    for (int i = 0; i < 2; ++i) { meterLpK[i].reset(); meterLpB[i].reset(); }
    sKB = sKK = sBB = 0; meterCorr = 0.f;
    meterDecay = std::exp (-1.0 / (0.3 * sr));   // ~300 ms window
    if (learnState.load() == 1) learnState = 0;
}

void KickBassAlignProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer (buffer, true, 0);
    auto sc   = getBusBuffer (buffer, true, 1);
    const int ns = buffer.getNumSamples(), nch = std::min (2, main.getNumChannels());

    const float dMs   = apvts.getRawParameterValue ("delay")->load();
    const bool  inv   = apvts.getRawParameterValue ("invert")->load() > 0.5f;
    const float pf    = apvts.getRawParameterValue ("phaseFreq")->load();
    const int stages  = (int) apvts.getRawParameterValue ("phaseStages")->load();
    const float anaF  = apvts.getRawParameterValue ("analysisFreq")->load();
    const float g     = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("gain")->load());

    if (pf != lastApFreq)
    {
        for (auto& ch : allpass) for (auto& a : ch) a.setAllpass (sr, pf, 0.707);
        lastApFreq = pf;
    }
    if (anaF != lastAnalysisFreq)
    {
        for (int i = 0; i < 2; ++i)   // 4th-order Butterworth
        {
            const double q = i == 0 ? 0.5412 : 1.3066;
            lpKick[i].setLowpass (sr, anaF, q); lpBass[i].setLowpass (sr, anaF, q);
            meterLpK[i].setLowpass (sr, anaF, q); meterLpB[i].setLowpass (sr, anaF, q);
        }
        lastAnalysisFreq = anaF;
    }

    // Learn: tap the *unprocessed* bass and kick so results don't depend on current settings.
    if (learnState.load() == 1 && sc.getNumChannels() > 0)
        captureForLearn (main, sc);

    delaySmooth.setTargetValue ((float) latency + dMs * (float) sr * 0.001f);
    polSmooth.setTargetValue (inv ? -1.f : 1.f);

    for (int i = 0; i < ns; ++i)
    {
        const float d = delaySmooth.getNextValue(), pol = polSmooth.getNextValue();
        for (int ch = 0; ch < nch; ++ch)
        {
            float* x = main.getWritePointer (ch);
            delay.pushSample (ch, x[i]);
            float y = delay.popSample (ch, d, ch == nch - 1) * pol;
            for (int s = 0; s < stages; ++s) y = allpass[ch][s].process (y);
            x[i] = y;
        }
    }
    main.applyGainRamp (0, ns, lastGain, g);
    lastGain = g;

    // Live meter: low-passed kick (delayed by latency) vs. low-passed processed bass.
    if (sc.getNumChannels() > 0)
    {
        for (int i = 0; i < ns; ++i)
        {
            float k = 0, b = 0;
            for (int c = 0; c < sc.getNumChannels(); ++c)   k += sc.getSample (c, i);
            for (int c = 0; c < main.getNumChannels(); ++c) b += main.getSample (c, i);
            k /= (float) sc.getNumChannels(); b /= (float) main.getNumChannels();
            for (int s = 0; s < 2; ++s) { k = meterLpK[s].process (k); b = meterLpB[s].process (b); }
            const float kd = kickRing[(size_t) ringPos];
            kickRing[(size_t) ringPos] = k;
            if (++ringPos >= (int) kickRing.size()) ringPos = 0;
            sKB = sKB * meterDecay + (double) kd * b;
            sKK = sKK * meterDecay + (double) kd * kd;
            sBB = sBB * meterDecay + (double) b * b;
        }
        const double den = std::sqrt (sKK * sBB);
        meterCorr = den > 1e-9 ? (float) juce::jlimit (-1.0, 1.0, sKB / den) : 0.f;
    }
}

void KickBassAlignProcessor::startLearn()
{
    for (int i = 0; i < 2; ++i) { lpKick[i].reset(); lpBass[i].reset(); }
    writeIdx = 0; decCount = 0; learnElapsed = 0.f;
    learnState = 1;
}

void KickBassAlignProcessor::stopLearn()
{
    int expected = 1;
    if ((double) writeIdx.load() >= minLearnSeconds * decRate)
        learnState.compare_exchange_strong (expected, 2);   // analysed on the next timer tick
    else
        learnState.compare_exchange_strong (expected, 5);
}

void KickBassAlignProcessor::captureForLearn (const juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>& sc)
{
    int w = writeIdx.load();
    for (int i = 0; i < main.getNumSamples(); ++i)
    {
        float k = 0, b = 0;
        for (int c = 0; c < sc.getNumChannels(); ++c)   k += sc.getSample (c, i);
        for (int c = 0; c < main.getNumChannels(); ++c) b += main.getSample (c, i);
        k /= (float) sc.getNumChannels(); b /= (float) main.getNumChannels();
        for (int s = 0; s < 2; ++s) { k = lpKick[s].process (k); b = lpBass[s].process (b); }

        if (++decCount >= decimation)
        {
            decCount = 0;
            kickBuf[(size_t) w] = k; bassBuf[(size_t) w] = b;
            if (++w >= (int) kickBuf.size())   // buffer full: stop automatically
            {
                writeIdx = w; learnElapsed = (float) (w / decRate);
                int expected = 1; learnState.compare_exchange_strong (expected, 2);
                return;
            }
        }
    }
    writeIdx = w;
    learnElapsed = (float) (w / decRate);
}

void KickBassAlignProcessor::timerCallback()
{
    if (learnState.load() == 2) analyse();   // message thread, ~a few million MACs
}

void KickBassAlignProcessor::setParam (const char* id, float v)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void KickBassAlignProcessor::analyse()
{
    const int n = writeIdx.load(), maxLag = (int) std::round (maxAlignMs * 0.001 * decRate);
    double ek = 0, eb = 0;
    for (int i = 0; i < n; ++i) { ek += kickBuf[(size_t) i] * kickBuf[(size_t) i]; eb += bassBuf[(size_t) i] * bassBuf[(size_t) i]; }
    if (ek < 1e-7 || eb < 1e-7) { learnState = 4; return; }

    // c(lag) = sum k[i] * b[i + lag]; a positive peak lag means the bass arrives later than the kick.
    std::vector<double> c ((size_t) (2 * maxLag + 1), 0.0);
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        double sum = 0;
        for (int i = std::max (0, -lag); i < std::min (n, n - lag); ++i)
            sum += (double) kickBuf[(size_t) i] * bassBuf[(size_t) (i + lag)];
        c[(size_t) (lag + maxLag)] = sum;
    }
    const double norm = std::sqrt (ek * eb);

    int best = 0;
    for (int i = 1; i < (int) c.size(); ++i) if (std::abs (c[(size_t) i]) > std::abs (c[(size_t) best])) best = i;

    double frac = 0;   // parabolic interpolation for sub-sample precision
    if (best > 0 && best < (int) c.size() - 1)
    {
        const double a = std::abs (c[(size_t) best - 1]), b = std::abs (c[(size_t) best]), d = std::abs (c[(size_t) best + 1]);
        const double den = a - 2 * b + d;
        if (std::abs (den) > 1e-12) frac = juce::jlimit (-0.5, 0.5, 0.5 * (a - d) / den);
    }
    const double lagMs = ((best - maxLag) + frac) / decRate * 1000.0;
    const bool negative = c[(size_t) best] < 0;

    setParam ("delay", (float) juce::jlimit ((double) -maxAlignMs, (double) maxAlignMs, -lagMs));   // pull bass back onto the kick
    setParam ("invert", negative ? 1.f : 0.f);
    lastLagMs = (float) lagMs;
    lastCorr = (float) (c[(size_t) best] / norm);
    learnState = 3;
}

juce::AudioProcessorEditor* KickBassAlignProcessor::createEditor() { return new KickBassAlignEditor (*this); }

void KickBassAlignProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}
void KickBassAlignProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KickBassAlignProcessor(); }
