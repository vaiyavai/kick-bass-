#pragma once
#include "PluginProcessor.h"

class KickBassAlignEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KickBassAlignEditor (KickBassAlignProcessor& p)
        : AudioProcessorEditor (p), proc (p),
          aDelay (p.apvts, "delay", delay), aFreq (p.apvts, "phaseFreq", phaseFreq),
          aAna (p.apvts, "analysisFreq", anaFreq), aGain (p.apvts, "gain", gain),
          aStages (p.apvts, "phaseStages", stages), aInv (p.apvts, "invert", invert)
    {
        auto add = [this] (juce::Slider& s, juce::Label& l, const juce::String& name)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
            l.setText (name, juce::dontSendNotification);
            addAndMakeVisible (s); addAndMakeVisible (l);
        };
        add (delay, lDelay, "Bass delay");
        add (phaseFreq, lFreq, "Phase freq");
        add (anaFreq, lAna, "Analysis LPF");
        add (gain, lGain, "Bass gain");
        lStages.setText ("Phase stages", juce::dontSendNotification);
        stages.addItemList ({ "Off", "1 stage", "2 stages" }, 1);
        invert.setButtonText ("Invert polarity");
        learn.setButtonText ("Learn");
        learn.onClick = [this] { if (proc.learnState.load() == 1) proc.stopLearn(); else proc.startLearn(); };
        status.setJustificationType (juce::Justification::centred);
        for (auto* c : { (juce::Component*) &lStages, &stages, &invert, &learn, &status }) addAndMakeVisible (c);
        setSize (460, 350);
        startTimerHz (20);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto row = [&r] { return r.removeFromTop (30); };
        for (auto [l, s] : { std::pair<juce::Label*, juce::Slider*> { &lDelay, &delay }, { &lFreq, &phaseFreq }, { &lAna, &anaFreq }, { &lGain, &gain } })
        { auto b = row(); l->setBounds (b.removeFromLeft (100)); s->setBounds (b); }
        auto b = row(); lStages.setBounds (b.removeFromLeft (100)); stages.setBounds (b.removeFromLeft (120)); invert.setBounds (b.reduced (10, 0));
        r.removeFromTop (10);
        learn.setBounds (row().withSizeKeepingCentre (160, 28));
        status.setBounds (row());
        r.removeFromTop (6);
        meterArea = r.removeFromTop (44);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
        const float v = proc.meterCorr.load();
        auto area = meterArea.toFloat();
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.setFont (13.f);
        g.drawText ("Low-end match (kick vs. bass)   " + juce::String (v, 2), area.removeFromTop (16).toNearestInt(), juce::Justification::centredLeft);
        auto bar = area.reduced (0.f, 4.f);
        g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRoundedRectangle (bar, 3.f);
        const float cx = bar.getCentreX(), half = bar.getWidth() * 0.5f;
        g.setColour (v > 0.7f ? juce::Colours::limegreen : v > 0.3f ? juce::Colours::orange : juce::Colours::indianred);
        g.fillRect (juce::Rectangle<float> (std::min (cx, cx + v * half), bar.getY(), std::abs (v) * half, bar.getHeight()));
        g.setColour (juce::Colours::white.withAlpha (0.6f)); g.drawLine (cx, bar.getY(), cx, bar.getBottom());
    }

private:
    void timerCallback() override
    {
        const int s = proc.learnState.load();
        learn.setButtonText (s == 1 ? "Stop & apply" : "Learn");
        juce::String t = s == 1 ? "Listening " + juce::String (proc.learnElapsed.load(), 1) + " s - play kick + bass, then Stop"
                       : s == 5 ? "Too short - capture at least 0.5 s"
                       : s == 2 ? "Analysing..."
                       : s == 4 ? "No signal - check kick sidechain is routed"
                       : s == 3 ? "Applied: " + juce::String (proc.lastLagMs.load(), 2) + " ms offset, match "
                                  + juce::String (std::abs (proc.lastCorr.load()) * 100.f, 0) + "%"
                       : "Route kick to this plugin's sidechain, then press Learn";
        status.setText (t, juce::dontSendNotification);
        repaint (meterArea);
    }

    KickBassAlignProcessor& proc;
    juce::Rectangle<int> meterArea;
    juce::Slider delay, phaseFreq, anaFreq, gain;
    juce::Label lDelay, lFreq, lAna, lGain, lStages, status;
    juce::ComboBox stages;
    juce::ToggleButton invert;
    juce::TextButton learn;
    juce::AudioProcessorValueTreeState::SliderAttachment aDelay, aFreq, aAna, aGain;
    juce::AudioProcessorValueTreeState::ComboBoxAttachment aStages;
    juce::AudioProcessorValueTreeState::ButtonAttachment aInv;
};
