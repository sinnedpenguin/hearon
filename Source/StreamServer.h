#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

/** 0 = best. A device may request any level, but never better than the VST's "max quality". */
enum StreamQuality { qualityHigh = 0, qualityMedium = 1, qualityLow = 2 };

/** Snapshot of one connected device, for the plugin window. */
struct ClientInfo
{
    juce::String id, quality, mode, format, playState;
    int rate = 0, channels = 0, underruns = 0;
    double kbps = 0.0;                                   // measured bytes/s actually sent
    double latencyMs = 0, rttMs = 0, bufferMs = 0, deviceMs = 0, serverMs = 0;   // reported by device
};

/**
 *  HTTP + WebSocket server and audio sender.
 *
 *  GET /            -> client page (web/index.html, embedded)
 *  GET /ws?cid=ID   -> WebSocket. Server -> device:
 *      text   {"type":"config"|"applied"|"state"|"pong"|"kicked", ...}
 *      binary 8-byte header + samples:
 *         [0] format 0=int16 PCM, 1=8-bit mu-law   [1] channels (1|2)
 *         [2..3] sample rate / 5 (uint16 LE)       [4..5] server queue delay in 0.1 ms (uint16 LE)
 *         [6..7] sequence number (uint16 LE)
 *      Device -> server (text JSON): {"t":"cfg","quality":"high|medium|low","mode":"stereo|mono"},
 *         {"t":"ping","id":n,"c":clientTime}, {"t":"stats",...}
 *
 *  Threads:
 *   audio thread  -> pushAudio()   lock-free FIFO write only
 *   sender thread -> reads FIFO, encodes per device, writes sockets, reads device messages
 *   accept thread -> accepts TCP, hands to a small pool (HTTP + handshake)
 */
class StreamServer
{
public:
    StreamServer();
    ~StreamServer();

    bool start (int preferredPort);
    void stop();

    bool isRunning() const noexcept      { return running.load(); }
    int  getPort() const noexcept        { return port; }
    int  getNumClients() const noexcept  { return clientCount.load(); }

    void setStreaming (bool s) noexcept  { streaming.store (s); }
    bool isStreaming() const noexcept    { return streaming.load(); }

    void   setSampleRate (double sr) noexcept { sampleRate.store (sr); }
    double getSampleRate() const noexcept     { return sampleRate.load(); }
    void   setBlockSize (int n) noexcept      { blockSize.store (n, std::memory_order_relaxed); }

    // Settings chosen in the plugin window (also pushed to devices).
    void setMaxQuality (int q) noexcept  { maxQuality.store (juce::jlimit (0, 2, q)); ++settingsEpoch; }
    int  getMaxQuality() const noexcept  { return maxQuality.load(); }
    void setHalfRate (bool h) noexcept   { halfRate.store (h); ++settingsEpoch; }
    bool isHalfRate() const noexcept     { return halfRate.load(); }
    void setBufferMs (int ms) noexcept   { bufferMs.store (juce::jlimit (20, 1000, ms)); ++settingsEpoch; }
    int  getBufferMs() const noexcept    { return bufferMs.load(); }

    /** Plugin-side disconnect: tells every device it was disconnected, then closes the sockets. */
    void disconnectAll() noexcept        { kickRequested.store (true); }

    bool wantsAudio() const noexcept { return streaming.load() && clientCount.load() > 0; }

    /** AUDIO THREAD. Lock-free, wait-free, no allocation. A full FIFO drops the block. */
    void pushAudio (const float* left, const float* right, int numSamples) noexcept;

    uint64_t getDroppedFrames() const noexcept { return droppedFrames.load(); }
    std::vector<ClientInfo> getClientInfos() const;

    static double       estimateKbps (int quality, bool halfRate, int channels, double hostRate) noexcept;
    static const char*  qualityName (int quality) noexcept;

private:
    struct Client;
    struct FnThread : juce::Thread
    {
        explicit FnThread (const juce::String& n) : juce::Thread (n) {}
        void run() override { if (fn) fn(); }
        std::function<void()> fn;
    };

    void acceptLoop();
    void senderLoop();
    void housekeeping();
    void handleConnection (std::shared_ptr<juce::StreamingSocket> sock);

    bool pollClient (Client&);
    void handleMessage (Client&, const juce::String&);
    void applyConfig (Client&);
    bool sendText (Client&, const juce::String&);
    void sendAudio (Client&, const float* L, const float* R, int n, double queueMs);

    juce::String configJson() const;
    juce::String appliedJson (const Client&) const;
    juce::String stateJson() const;

    static constexpr int fifoSize  = 1 << 16;     // frames (~1.3 s at 48 kHz)
    static constexpr int maxFrames = 16384;

    juce::StreamingSocket listener;
    int port = 0;
    std::atomic<bool>     running { false }, streaming { true }, kickRequested { false };
    std::atomic<int>      clientCount { 0 }, maxQuality { 0 }, bufferMs { 120 }, blockSize { 512 }, settingsEpoch { 0 };
    std::atomic<bool>     halfRate { false };
    std::atomic<double>   sampleRate { 48000.0 };
    std::atomic<uint64_t> droppedFrames { 0 };

    juce::AbstractFifo fifo { fifoSize };
    std::vector<float> fifoL, fifoR;

    mutable juce::CriticalSection clientLock;
    std::vector<std::shared_ptr<Client>> clients;

    // sender-thread-only scratch / state
    std::vector<float>   outA, outB;
    std::vector<uint8_t> payload, frameBuf;
    int  lastEpochSent = 0;
    bool lastStreamingSent = true;

    juce::ThreadPool pool { 4 };
    FnThread acceptThread { "HO accept" };
    FnThread senderThread { "HO sender" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StreamServer)
};
