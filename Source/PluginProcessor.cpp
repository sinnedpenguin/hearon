#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Rank candidate LAN addresses; never loopback/link-local/multicast/reserved, de-prioritise VM adapters.
    int scoreAddress (const juce::String& s)
    {
        const int o1 = s.upToFirstOccurrenceOf (".", false, false).getIntValue();
        if (o1 < 1 || o1 >= 224) return -1;            // 0.x, multicast (224-239, e.g. 224.0.0.251) and reserved (240+)
        if (s.startsWith ("127.") || s.startsWith ("169.254.") || s == "0.0.0.0") return -1;
        if (s.startsWith ("192.168.56.") || s.startsWith ("192.168.99.")) return 1;   // VirtualBox etc.
        if (s.startsWith ("192.168.")) return 4;
        if (s.startsWith ("10."))      return 3;
        if (s.startsWith ("172."))
        {
            const int o2 = s.fromFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (".", false, false).getIntValue();
            if (o2 >= 16 && o2 <= 31) return 2;
        }
        return 0;
    }
}

HearOnProcessor::HearOnProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    server.start (8765);
    ensureValidAddress();
}

HearOnProcessor::~HearOnProcessor() { server.stop(); }

juce::StringArray HearOnProcessor::getLocalAddresses() const
{
    juce::Array<juce::IPAddress> all;
    juce::IPAddress::findAllAddresses (all);          // IPv4 only

    std::vector<std::pair<int, juce::String>> scored;
    for (auto& a : all)
    {
        const auto s = a.toString();
        const int sc = scoreAddress (s);
        if (sc >= 0) scored.emplace_back (sc, s);
    }
    std::stable_sort (scored.begin(), scored.end(),
                      [] (auto& x, auto& y) { return x.first > y.first; });

    juce::StringArray out;
    for (auto& p : scored) out.addIfNotAlreadyThere (p.second);
    return out;
}

void HearOnProcessor::ensureValidAddress()
{
    const auto ips = getLocalAddresses();
    if (ips.isEmpty()) { if (selectedIp.isEmpty()) selectedIp = "127.0.0.1"; return; }
    if (! ips.contains (selectedIp)) selectedIp = ips[0];
}

juce::String HearOnProcessor::getUrl() const
{
    return "http://" + selectedIp + ":" + juce::String (server.getPort()) + "/";
}

void HearOnProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    server.setSampleRate (sampleRate);        // sender thread notices and informs devices
    server.setBlockSize (samplesPerBlock);
}

bool HearOnProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet()  == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void HearOnProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // The buffer is NEVER modified: audio passes through untouched whether streaming or not.
    // We only take a copy into a lock-free FIFO when a device is actually listening.
    server.setBlockSize (buffer.getNumSamples());

    if (server.wantsAudio() && buffer.getNumChannels() > 0)
    {
        const float* l = buffer.getReadPointer (0);
        const float* r = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : l;
        server.pushAudio (l, r, buffer.getNumSamples());
    }
}

void HearOnProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("HearOnState");
    xml.setAttribute ("maxQuality", server.getMaxQuality());
    xml.setAttribute ("halfRate", server.isHalfRate());
    xml.setAttribute ("bufferMs", server.getBufferMs());
    copyXmlToBinary (xml, dest);
}

void HearOnProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName ("HearOnState"))
        {
            server.setMaxQuality (xml->getIntAttribute ("maxQuality", 0));
            server.setHalfRate (xml->getBoolAttribute ("halfRate", false));
            server.setBufferMs (xml->getIntAttribute ("bufferMs", 120));
        }
}

juce::AudioProcessorEditor* HearOnProcessor::createEditor() { return new HearOnEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HearOnProcessor(); }
