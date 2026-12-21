#include "PluginEditor.h"
#include "Version.hpp"

namespace
{
    // "  ·  v<version>" (version comes from CMakeLists.txt via Version.hpp)
    // "© <year> " (year of the build, from Version.hpp)
    juce::String footerCopyText()
    {
        return juce::String::fromUTF8 ("© ") + HO_YEAR + " ";
    }

    juce::String footerMidText()
    {
        return juce::String::fromUTF8 ("  ·  v") + HO_VERSION;
    }

    const juce::Rectangle<int> qrArea { 130, 44, 220, 220 };
    const int bufferChoices[] = { 40, 80, 120, 200, 300 };

    const juce::Colour bgCol    { 0xff0d0f12 };
    const juce::Colour cardCol  { 0xff161a20 };
    const juce::Colour lineCol  { 0xff262b34 };
    const juce::Colour fgCol    { 0xfff2f2f0 };
    const juce::Colour dimCol   { 0xff8b919c };
    const juce::Colour green    { 0xff3ddc84 };   // status "OK" only (not brand)
    const juce::Colour accent   { 0xff8b7bff };   // brand violet
    const juce::Colour accentInk { 0xff0e0a26 };
    const juce::Colour amber    { 0xffffb020 };
    const juce::Colour red      { 0xffff6b81 };
    const juce::Colour grey     { 0xff777777 };
}

HearOnEditor::HearOnEditor (HearOnProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    auto& server = proc.getServer();

    rebuildAdapterList();
    ipBox.onChange = [this]
    {
        proc.setSelectedAddress (ipBox.getText());
        rebuildQr();
    };
    addAndMakeVisible (ipBox);
    ipBox.setVisible (lastAdapters.size() > 1);   // only show the chooser when there is a real choice

    qualityBox.addItem ("High - 16-bit PCM", 1);
    qualityBox.addItem ("Medium - 8-bit mu-law (half the data)", 2);
    qualityBox.addItem ("Low - 8-bit, half sample rate", 3);
    qualityBox.setSelectedId (server.getMaxQuality() + 1, juce::dontSendNotification);
    qualityBox.onChange = [this] { proc.getServer().setMaxQuality (qualityBox.getSelectedId() - 1); };
    addAndMakeVisible (qualityBox);

    rateBox.addItem ("Same as host (44.1 / 48 kHz)", 1);
    rateBox.addItem ("Half of host rate", 2);
    rateBox.setSelectedId (server.isHalfRate() ? 2 : 1, juce::dontSendNotification);
    rateBox.onChange = [this] { proc.getServer().setHalfRate (rateBox.getSelectedId() == 2); };
    addAndMakeVisible (rateBox);

    int bufferId = 3;
    for (int i = 0; i < 5; ++i)
    {
        bufferBox.addItem (juce::String (bufferChoices[i]) + " ms", i + 1);
        if (bufferChoices[i] == server.getBufferMs()) bufferId = i + 1;
    }
    bufferBox.setSelectedId (bufferId, juce::dontSendNotification);
    bufferBox.onChange = [this] { proc.getServer().setBufferMs (bufferChoices[juce::jlimit (0, 4, bufferBox.getSelectedId() - 1)]); };
    addAndMakeVisible (bufferBox);

    // Match the exact color palette of web/index.html
    auto& lf = getLookAndFeel();
    lf.setColour (juce::PopupMenu::backgroundColourId,            cardCol);
    lf.setColour (juce::PopupMenu::textColourId,                  fgCol);
    lf.setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    lf.setColour (juce::PopupMenu::highlightedTextColourId,       accentInk);
    lf.setColour (juce::PopupMenu::headerTextColourId,            fgCol);

    for (auto* box : { &ipBox, &qualityBox, &rateBox, &bufferBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId,     cardCol);
        box->setColour (juce::ComboBox::textColourId,           fgCol);
        box->setColour (juce::ComboBox::outlineColourId,        lineCol);
        box->setColour (juce::ComboBox::arrowColourId,          accent);
        box->setColour (juce::ComboBox::focusedOutlineColourId, accent);
    }

    startBtn.setColour (juce::TextButton::buttonColourId,   accent);
    startBtn.setColour (juce::TextButton::buttonOnColourId, accent);
    startBtn.setColour (juce::TextButton::textColourOffId,  accentInk);
    startBtn.setColour (juce::TextButton::textColourOnId,   accentInk);

    for (auto* btn : { &stopBtn, &kickBtn, &copyBtn })
    {
        btn->setColour (juce::TextButton::buttonColourId,   cardCol);
        btn->setColour (juce::TextButton::buttonOnColourId, lineCol);
        btn->setColour (juce::TextButton::textColourOffId,  accent);
        btn->setColour (juce::TextButton::textColourOnId,   accent);
    }

    copyBtn.onClick = [this]
    {
        if (proc.getServer().isRunning() && qrUrl.isNotEmpty())
        {
            juce::SystemClipboard::copyTextToClipboard (qrUrl);
            copyBtn.setButtonText ("Copied!");
            copyResetTicks = 6; // ~1.5s at 4 Hz
        }
    };
    addAndMakeVisible (copyBtn);

    startBtn.onClick = [this] { proc.getServer().setStreaming (true);  };
    stopBtn.onClick  = [this] { proc.getServer().setStreaming (false); };
    kickBtn.onClick  = [this] { proc.getServer().disconnectAll(); };
    addAndMakeVisible (startBtn);
    addAndMakeVisible (stopBtn);
    addAndMakeVisible (kickBtn);

    const juce::Font footerFont (juce::FontOptions (11.5f));
    devLink.setFont (footerFont, false, juce::Justification::centred);
    devLink.setColour (juce::HyperlinkButton::textColourId, accent);
    addAndMakeVisible (devLink);

    rebuildQr();
    startTimerHz (4);
}

void HearOnEditor::rebuildAdapterList()
{
    lastAdapters = proc.getLocalAddresses();
    proc.ensureValidAddress();
    ipBox.clear (juce::dontSendNotification);
    ipBox.addItemList (lastAdapters, 1);
    ipBox.setText (proc.getSelectedAddress(), juce::dontSendNotification);
    ipBox.setVisible (lastAdapters.size() > 1);   // hidden when there is only one usable address
    applyLayout();
    repaint();
}

void HearOnEditor::applyLayout()
{
    // The "Network adapter" row only exists when there is a real choice; otherwise everything
    // below moves up by one row and the window gets shorter (no empty gap).
    yShift = lastAdapters.size() > 1 ? 0 : -34;
    const int h = 684 + yShift;
    if (getWidth() != 480 || getHeight() != h) setSize (480, h);   // calls resized()
    else resized();
}

void HearOnEditor::rebuildQr()
{
    qrUrl = proc.getUrl();
    if (! proc.getServer().isRunning()) { qr.reset(); resized(); repaint(); return; }
    // The QR encodes a plain http:// URL with the detected LAN address (never localhost).
    qr = std::make_unique<qrcodegen::QrCode> (
            qrcodegen::QrCode::encodeText (qrUrl.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM));
    resized();
    repaint();
}

void HearOnEditor::timerCallback()
{
    auto& s = proc.getServer();

    // Wi-Fi may have changed while the plugin is open: re-detect every ~3 seconds.
    if (++tick % 12 == 0 && proc.getLocalAddresses() != lastAdapters)
        rebuildAdapterList();

    if (proc.getUrl() != qrUrl) rebuildQr();

    if (copyResetTicks > 0 && --copyResetTicks == 0)
        copyBtn.setButtonText ("Copy");

    copyBtn.setEnabled (s.isRunning());
    startBtn.setEnabled (! s.isStreaming());
    stopBtn.setEnabled (s.isStreaming());
    kickBtn.setEnabled (s.getNumClients() > 0);
    repaint();
}

void HearOnEditor::resized()
{
    copyBtn.setBounds    ((getWidth() - 78) / 2, 292, 78, 22);
    ipBox.setBounds      (150, 342, 310, 26);
    qualityBox.setBounds (150, 376 + yShift, 310, 26);
    rateBox.setBounds    (150, 408 + yShift, 310, 26);
    bufferBox.setBounds  (150, 440 + yShift, 310, 26);
    startBtn.setBounds   (20,  612 + yShift, 140, 32);
    stopBtn.setBounds    (170, 612 + yShift, 140, 32);
    kickBtn.setBounds    (320, 612 + yShift, 140, 32);

    // Footer layout: "© <year> [sinnedpenguin]  ·  v<version>"
    const juce::Font footerFont (juce::FontOptions (11.5f));
    const int copyW = juce::GlyphArrangement::getStringWidthInt (footerFont, footerCopyText());
    const int devW  = juce::GlyphArrangement::getStringWidthInt (footerFont, "sinnedpenguin") + 4;
    const int midW  = juce::GlyphArrangement::getStringWidthInt (footerFont, footerMidText());
    const int startX = (getWidth() - (copyW + devW + midW)) / 2;
    const int fy = 655 + yShift;

    devLink.setBounds  (startX + copyW, fy, devW, 18);
}

void HearOnEditor::paint (juce::Graphics& g)
{
    g.fillAll (bgCol);
    auto& s = proc.getServer();

    // Wordmark: "HearOn" in accent violet.
    const juce::Font titleFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.setFont (titleFont);
    g.setColour (accent);
    g.drawText ("HearOn", 0, 10, getWidth(), 26, juce::Justification::centred);

    // QR code: black on white with a quiet zone, whatever the UI theme.
    g.setColour (juce::Colours::white);
    g.fillRect (qrArea);
    if (qr != nullptr)
    {
        const int n = qr->getSize(), quiet = 4;
        const int cell = juce::jmax (1, qrArea.getWidth() / (n + 2 * quiet));
        const int total = cell * (n + 2 * quiet);
        const int ox = qrArea.getX() + (qrArea.getWidth()  - total) / 2 + quiet * cell;
        const int oy = qrArea.getY() + (qrArea.getHeight() - total) / 2 + quiet * cell;
        g.setColour (juce::Colours::black);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (qr->getModule (x, y))
                    g.fillRect (ox + x * cell, oy + y * cell, cell, cell);
    }

    // Full URL centered above the Copy button (never collides regardless of IP length)
    g.setColour (fgCol);
    g.setFont (juce::Font (juce::FontOptions (15.5f, juce::Font::bold)));
    g.drawFittedText (s.isRunning() ? qrUrl : juce::String ("Server not running"),
                      20, 268, 440, 20, juce::Justification::centred, 1);
    g.setColour (dimCol);
    g.setFont (12.0f);
    g.drawFittedText ("Scan with your camera (same Wi-Fi), or open in any browser",
                      20, 319, 440, 16, juce::Justification::centred, 1, 0.85f);

    g.setColour (dimCol);
    g.setFont (13.0f);
    if (lastAdapters.size() > 1)
        g.drawText ("Network adapter", 20, 342, 130, 26, juce::Justification::centredLeft);

    g.addTransform (juce::AffineTransform::translation (0.0f, (float) yShift));   // rows below follow the layout shift
    g.drawText ("Max quality",     20, 376, 130, 26, juce::Justification::centredLeft);
    g.drawText ("Stream rate",     20, 408, 130, 26, juce::Justification::centredLeft);
    g.drawText ("Buffer size",     20, 440, 130, 26, juce::Justification::centredLeft);

    const auto infos = s.getClientInfos();
    const int clients = s.getNumClients();

    auto line = [&] (int y, juce::Colour c, const juce::String& t)
    {
        g.setColour (c);
        g.fillEllipse (22.0f, (float) y + 6.0f, 9.0f, 9.0f);
        g.setColour (fgCol);
        g.setFont (14.0f);
        g.drawFittedText (t, 40, y, 425, 20, juce::Justification::centredLeft, 1);
    };

    if (s.isRunning()) line (480, green, "Server: running on " + proc.getSelectedAddress() + ":" + juce::String (s.getPort()));
    else               line (480, red,   "Server: NOT running (close other instances or restart DAW)");

    juce::String streamText;
    juce::Colour streamCol;
    if (! s.isStreaming())    { streamText = "Stream: STOPPED"; streamCol = grey; }
    else if (clients > 0)     { streamText = "Stream: LIVE";    streamCol = green; }
    else                      { streamText = "Stream: READY";   streamCol = amber; }
    if (s.getDroppedFrames() > 0)
    {
        const auto dropped = (juce::int64) s.getDroppedFrames();
        streamText += "  |  dropped " + juce::String (dropped) + (dropped == 1 ? " frame" : " frames");
    }
    line (504, streamCol, streamText);

    if (clients > 0)
    {
        juce::String devText = "Devices: " + juce::String (clients) + " connected";
        if (clients == 1 && ! infos.empty())
        {
            const auto& ps = infos.front().playState;
            if      (ps == "TAP TO ENABLE SOUND") devText += " (waiting for tap)";
            else if (ps == "STOPPED")             devText += " (stopped)";
            else if (ps == "NO DATA")             devText += " (no data)";
            else if (ps == "NO AUDIO")            devText += " (no audio)";
            else if (ps == "PLAYING")             devText += " (playing)";
            if (infos.front().underruns > 0)
            {
                const int u = infos.front().underruns;
                devText += "  |  " + juce::String (u) + (u == 1 ? " dropout" : " dropouts");
            }
        }
        line (528, green, devText);
    }
    else
    {
        line (528, amber, "Devices: waiting for a connection");
    }

    if (! infos.empty())
    {
        const auto& i = infos.front();
        const int more = (int) infos.size() - 1;
        line (552, green, "Format: " + juce::String (i.channels == 1 ? "mono" : "stereo") + ", "
                          + juce::String (i.rate) + " Hz, " + i.format + ", "
                          + juce::String (i.kbps, 0) + " kbps live"
                          + (more > 0 ? "  (+" + juce::String (more) + (more == 1 ? " more device)" : " more devices)") : juce::String()));

        if (i.latencyMs > 0.0)
            line (576, green, "Latency ~" + juce::String (juce::roundToInt (i.latencyMs)) + " ms  (net "
                              + juce::String (juce::roundToInt (i.rttMs / 2.0)) + " | buf "
                              + juce::String (juce::roundToInt (i.bufferMs)) + " | device "
                              + juce::String (juce::roundToInt (i.deviceMs)) + " | plugin "
                              + juce::String (juce::roundToInt (i.serverMs)) + ")  round-trip "
                              + juce::String (juce::roundToInt (i.rttMs)) + " ms");
        else
            line (576, amber, "Latency: waiting for the device's first measurement");
    }
    else
    {
        const auto kbps = StreamServer::estimateKbps (s.getMaxQuality(), s.isHalfRate(), 2, s.getSampleRate());
        const juce::String qLabel = juce::String (StreamServer::qualityName (s.getMaxQuality()));
        const juce::String qCap = qLabel.substring (0, 1).toUpperCase() + qLabel.substring (1);
        line (552, grey, "Format: up to " + juce::String (kbps, 0) + " kbps (stereo, " + qCap + " quality)");
        line (576, grey, "Latency: no device connected");
    }

    // Footer static text around the HyperlinkButtons
    const juce::Font footerFont (juce::FontOptions (11.5f));
    g.setFont (footerFont);
    g.setColour (dimCol);
    const juce::String copyStr = footerCopyText();
    const juce::String midStr  = footerMidText();
    const int copyW = juce::GlyphArrangement::getStringWidthInt (footerFont, copyStr);
    const int devW  = juce::GlyphArrangement::getStringWidthInt (footerFont, "sinnedpenguin") + 4;
    const int midW  = juce::GlyphArrangement::getStringWidthInt (footerFont, midStr);
    const int startX = (getWidth() - (copyW + devW + midW)) / 2;
    const int fy = 655;

    g.drawText (copyStr, startX, fy, copyW + 2, 18, juce::Justification::centredLeft);
    g.drawText (midStr,  startX + copyW + devW, fy, midW + 2, 18, juce::Justification::centredLeft);
}
