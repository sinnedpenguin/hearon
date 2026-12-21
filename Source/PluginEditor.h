#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "qrcodegen.hpp"

class HearOnEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit HearOnEditor (HearOnProcessor&);
    ~HearOnEditor() override { stopTimer(); }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuildQr();
    void rebuildAdapterList();
    void applyLayout();   // window height / rows adapt to whether the adapter chooser is shown

    HearOnProcessor& proc;
    juce::ComboBox ipBox, qualityBox, rateBox, bufferBox;
    juce::TextButton startBtn { "Start" }, stopBtn { "Stop" },
                     kickBtn { "Disconnect all" }, copyBtn { "Copy" };
    juce::HyperlinkButton devLink { "sinnedpenguin", juce::URL ("https://github.com/sinnedpenguin") };

    std::unique_ptr<qrcodegen::QrCode> qr;
    juce::String qrUrl;
    juce::StringArray lastAdapters;
    int tick = 0;
    int yShift = 0;       // 0 when the adapter row is shown, -34 when it is hidden
    int copyResetTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HearOnEditor)
};
