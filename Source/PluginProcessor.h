#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "StreamServer.h"

class HearOnProcessor : public juce::AudioProcessor
{
public:
    HearOnProcessor();
    ~HearOnProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "HearOn"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;     // saves quality / rate / buffer settings
    void setStateInformation (const void*, int) override;

    // --- UI-facing helpers
    StreamServer& getServer() noexcept { return server; }
    juce::StringArray getLocalAddresses() const;                // best candidate first
    juce::String getSelectedAddress() const           { return selectedIp; }
    void setSelectedAddress (const juce::String& ip)  { selectedIp = ip; }
    void ensureValidAddress();                                   // re-detect if the network changed
    juce::String getUrl() const;                                 // http://LAN-IP:port/  (what the QR encodes)

private:
    StreamServer server;
    juce::String selectedIp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HearOnProcessor)
};
