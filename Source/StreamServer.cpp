#include "StreamServer.h"
#include "BinaryData.h"
#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace
{
    // ---- minimal SHA-1 (WebSocket handshake only) ---------------------------------------
    std::array<uint8_t, 20> sha1 (const std::string& s)
    {
        uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476, h4 = 0xC3D2E1F0;
        std::vector<uint8_t> m (s.begin(), s.end());
        const uint64_t bitLen = (uint64_t) s.size() * 8;
        m.push_back (0x80);
        while (m.size() % 64 != 56) m.push_back (0);
        for (int i = 7; i >= 0; --i) m.push_back ((uint8_t) (bitLen >> (i * 8)));

        auto rol = [] (uint32_t v, int b) { return (v << b) | (v >> (32 - b)); };

        for (size_t off = 0; off < m.size(); off += 64)
        {
            uint32_t w[80];
            for (int i = 0; i < 16; ++i)
                w[i] = ((uint32_t) m[off + 4 * i] << 24) | ((uint32_t) m[off + 4 * i + 1] << 16)
                     | ((uint32_t) m[off + 4 * i + 2] << 8) | (uint32_t) m[off + 4 * i + 3];
            for (int i = 16; i < 80; ++i)
                w[i] = rol (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

            uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
            for (int i = 0; i < 80; ++i)
            {
                uint32_t f, k;
                if      (i < 20) { f = (b & c) | (~b & d);          k = 0x5A827999; }
                else if (i < 40) { f = b ^ c ^ d;                   k = 0x6ED9EBA1; }
                else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
                else             { f = b ^ c ^ d;                   k = 0xCA62C1D6; }
                const uint32_t t = rol (a, 5) + f + e + k + w[i];
                e = d; d = c; c = rol (b, 30); b = a; a = t;
            }
            h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
        }

        std::array<uint8_t, 20> out {};
        const uint32_t hs[5] = { h0, h1, h2, h3, h4 };
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 4; ++j)
                out[(size_t) (i * 4 + j)] = (uint8_t) (hs[i] >> (24 - 8 * j));
        return out;
    }

    juce::String wsAcceptKey (const juce::String& clientKey)
    {
        const auto digest = sha1 (clientKey.toStdString() + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
        return juce::Base64::toBase64 (digest.data(), digest.size());
    }

    // Server -> client frames are never masked.
    void makeFrame (std::vector<uint8_t>& out, uint8_t opcode, const void* payload, size_t n)
    {
        out.clear();
        out.reserve (n + 10);
        out.push_back ((uint8_t) (0x80 | opcode));
        if (n < 126)          { out.push_back ((uint8_t) n); }
        else if (n <= 0xFFFF) { out.push_back (126); out.push_back ((uint8_t) (n >> 8)); out.push_back ((uint8_t) (n & 0xFF)); }
        else                  { out.push_back (127); for (int i = 7; i >= 0; --i) out.push_back ((uint8_t) ((uint64_t) n >> (i * 8))); }
        if (n > 0)
        {
            const auto* p = static_cast<const uint8_t*> (payload);
            out.insert (out.end(), p, p + n);
        }
    }

    bool writeAll (juce::StreamingSocket& s, const void* data, int size, int timeoutMs)
    {
        auto* p = static_cast<const char*> (data);
        while (size > 0)
        {
            if (s.waitUntilReady (false, timeoutMs) != 1) return false;
            const int n = s.write (p, size);
            if (n <= 0) return false;
            p += n; size -= n;
        }
        return true;
    }

    // ---- audio helpers ---------------------------------------------------------------------
    int16_t toInt16 (float x) noexcept
    {
        return (int16_t) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, x) * 32767.0f);
    }

    // Standard G.711 mu-law (8 bits per sample).
    uint8_t linearToMulaw (int16_t pcm) noexcept
    {
        constexpr int bias = 0x84, clip = 32635;
        int s = pcm;
        const int sign = (s >> 8) & 0x80;
        if (sign != 0) s = -s;
        if (s > clip) s = clip;
        s += bias;
        int exponent = 7;
        for (int mask = 0x4000; (s & mask) == 0 && exponent > 0; --exponent, mask >>= 1) {}
        const int mantissa = (s >> (exponent + 3)) & 0x0F;
        return (uint8_t) ~(sign | (exponent << 4) | mantissa);
    }

    // 31-tap windowed-sinc low-pass for 2:1 decimation (anti-aliasing before halving the rate).
    const std::array<float, 31>& lowpassCoefs()
    {
        static const std::array<float, 31> coefs = []
        {
            std::array<float, 31> h {};
            const double fc = 0.20, M = 30.0, pi = juce::MathConstants<double>::pi;
            double sum = 0.0;
            for (int n = 0; n < 31; ++n)
            {
                const double x = n - M / 2.0;
                const double sinc = std::abs (x) < 1e-9 ? 2.0 * fc : std::sin (2.0 * pi * fc * x) / (pi * x);
                const double win = 0.54 - 0.46 * std::cos (2.0 * pi * n / M);
                h[(size_t) n] = (float) (sinc * win);
                sum += h[(size_t) n];
            }
            for (auto& v : h) v = (float) (v / sum);
            return h;
        }();
        return coefs;
    }

    struct Decimator
    {
        static constexpr int N = 31;
        float hist[N] {};
        int pos = 0;
        bool odd = false;

        void reset() { std::fill (hist, hist + N, 0.0f); pos = 0; odd = false; }

        /** Feed one input sample; returns true when an output sample (every 2nd input) is produced. */
        bool push (float x, float& out)
        {
            hist[pos] = x;
            pos = (pos + 1) % N;
            odd = ! odd;
            if (! odd) return false;
            const auto& c = lowpassCoefs();
            float acc = 0.0f;
            int i = pos;
            for (int k = 0; k < N; ++k) { acc += c[(size_t) k] * hist[i]; if (++i == N) i = 0; }
            out = acc;
            return true;
        }
    };
}

//==============================================================================
struct StreamServer::Client
{
    std::shared_ptr<juce::StreamingSocket> sock;
    juce::String id;
    std::vector<uint8_t> rx;
    bool dead = false;

    // what the device asked for
    int  reqQuality = qualityHigh;
    bool reqMono = false;

    // what is actually applied (request clamped by the plugin's settings)
    int    aQuality = -1, aRate = 0, aChannels = 0;
    bool   aMulaw = false, aHalf = false;
    double aHost = 0.0;
    Decimator dec[2];
    uint16_t seq = 0;

    // statistics
    uint64_t windowBytes = 0;
    uint32_t windowStart = 0;
    double   kbps = 0.0;

    // reported by the device
    juce::String playState { "-" };
    double latencyMs = 0, rttMs = 0, bufferMs = 0, deviceMs = 0, serverMs = 0;
    int underruns = 0;
};

const char* StreamServer::qualityName (int q) noexcept
{
    static const char* names[] = { "high", "medium", "low" };
    return names[juce::jlimit (0, 2, q)];
}

double StreamServer::estimateKbps (int quality, bool half, int channels, double hostRate) noexcept
{
    const bool h = half || quality == qualityLow;
    const double rate = h ? hostRate * 0.5 : hostRate;
    const int bits = quality == qualityHigh ? 16 : 8;
    return rate * channels * bits / 1000.0;
}

//==============================================================================
StreamServer::StreamServer()
{
    fifoL.assign (fifoSize, 0.0f);
    fifoR.assign (fifoSize, 0.0f);
    outA.assign (maxFrames, 0.0f);
    outB.assign (maxFrames, 0.0f);
}

StreamServer::~StreamServer() { stop(); }

bool StreamServer::start (int preferredPort)
{
    if (running.load()) return true;

    for (int p = preferredPort; p < preferredPort + 20; ++p)
    {
        if (listener.createListener (p))             // all interfaces, so other devices on the LAN can connect
        {
            port = p;
            running.store (true);
            acceptThread.fn = [this] { acceptLoop(); };
            senderThread.fn = [this] { senderLoop(); };
            acceptThread.startThread();
            senderThread.startThread();
            return true;
        }
    }
    return false;
}

void StreamServer::stop()
{
    if (! running.exchange (false)) return;

    senderThread.signalThreadShouldExit();
    acceptThread.signalThreadShouldExit();
    listener.close();                                // unblocks waitForNextConnection()
    acceptThread.stopThread (2000);
    senderThread.stopThread (2000);
    pool.removeAllJobs (true, 2000);

    const juce::ScopedLock sl (clientLock);
    clients.clear();
    clientCount.store (0);
}

//==============================================================================
void StreamServer::pushAudio (const float* left, const float* right, int n) noexcept
{
    int s1, b1, s2, b2;
    fifo.prepareToWrite (n, s1, b1, s2, b2);

    if (b1 + b2 < n)                                 // no room: drop the block, never wait
    {
        droppedFrames.fetch_add ((uint64_t) n, std::memory_order_relaxed);
        return;
    }

    std::memcpy (&fifoL[(size_t) s1], left,  sizeof (float) * (size_t) b1);
    std::memcpy (&fifoR[(size_t) s1], right, sizeof (float) * (size_t) b1);
    if (b2 > 0)
    {
        std::memcpy (&fifoL[(size_t) s2], left  + b1, sizeof (float) * (size_t) b2);
        std::memcpy (&fifoR[(size_t) s2], right + b1, sizeof (float) * (size_t) b2);
    }
    fifo.finishedWrite (b1 + b2);
}

//==============================================================================
juce::String StreamServer::configJson() const
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("type", "config");
    o->setProperty ("name", "HearOn");
    o->setProperty ("hostRate", juce::roundToInt (sampleRate.load()));
    o->setProperty ("bufferMs", bufferMs.load());
    o->setProperty ("maxQuality", qualityName (maxQuality.load()));
    o->setProperty ("streaming", streaming.load());
    return juce::JSON::toString (juce::var (o.get()), true);
}

juce::String StreamServer::stateJson() const
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("type", "state");
    o->setProperty ("streaming", streaming.load());
    return juce::JSON::toString (juce::var (o.get()), true);
}

juce::String StreamServer::appliedJson (const Client& c) const
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("type", "applied");
    o->setProperty ("quality", qualityName (c.aQuality));
    o->setProperty ("mode", c.aChannels == 1 ? "mono" : "stereo");
    o->setProperty ("rate", c.aRate);
    o->setProperty ("channels", c.aChannels);
    o->setProperty ("format", c.aMulaw ? "mulaw8" : "pcm16");
    o->setProperty ("kbps", c.aRate * c.aChannels * (c.aMulaw ? 8 : 16) / 1000.0);
    o->setProperty ("maxQuality", qualityName (maxQuality.load()));
    return juce::JSON::toString (juce::var (o.get()), true);
}

bool StreamServer::sendText (Client& c, const juce::String& s)
{
    std::vector<uint8_t> f;
    makeFrame (f, 0x1, s.toRawUTF8(), s.getNumBytesAsUTF8());
    if (! writeAll (*c.sock, f.data(), (int) f.size(), 100)) { c.dead = true; return false; }
    return true;
}

/** Recomputes what this device gets from (its request) clamped by (plugin settings, host rate). */
void StreamServer::applyConfig (Client& c)
{
    const double host = sampleRate.load();
    const int q = juce::jmax (c.reqQuality, maxQuality.load());
    const bool half = halfRate.load() || q == qualityLow;
    const bool mulaw = q >= qualityMedium;
    const int ch = c.reqMono ? 1 : 2;
    const int rate = juce::roundToInt (half ? host * 0.5 : host);

    if (q == c.aQuality && half == c.aHalf && mulaw == c.aMulaw && ch == c.aChannels && rate == c.aRate)
        return;

    c.aQuality = q; c.aHalf = half; c.aMulaw = mulaw; c.aChannels = ch; c.aRate = rate; c.aHost = host;
    c.dec[0].reset();
    c.dec[1].reset();
    sendText (c, appliedJson (c));
}

//==============================================================================
void StreamServer::handleMessage (Client& c, const juce::String& text)
{
    const auto v = juce::JSON::parse (text);
    if (! v.isObject()) return;
    const auto t = v["t"].toString();

    if (t == "ping")
    {
        sendText (c, "{\"type\":\"pong\",\"id\":" + juce::String ((int) v["id"])
                     + ",\"c\":" + juce::String ((double) v["c"], 3) + "}");
    }
    else if (t == "cfg")
    {
        const auto q = v["quality"].toString();
        if      (q == "high")   c.reqQuality = qualityHigh;
        else if (q == "medium") c.reqQuality = qualityMedium;
        else if (q == "low")    c.reqQuality = qualityLow;

        const auto m = v["mode"].toString();
        if      (m == "mono")   c.reqMono = true;
        else if (m == "stereo") c.reqMono = false;

        applyConfig (c);
    }
    else if (t == "stats")
    {
        c.latencyMs = (double) v["latency"];
        c.rttMs     = (double) v["rtt"];
        c.bufferMs  = (double) v["buffer"];
        c.deviceMs  = (double) v["device"];
        c.serverMs  = (double) v["server"];
        c.underruns = (int) v["under"];
        c.playState = v["play"].toString().substring (0, 40);
    }
}

/** Reads and parses (masked) WebSocket frames sent by the device. Returns false if it closed. */
bool StreamServer::pollClient (Client& c)
{
    for (int iter = 0; iter < 4; ++iter)
    {
        const int ready = c.sock->waitUntilReady (true, 0);
        if (ready < 0) return false;
        if (ready == 0) break;

        uint8_t buf[2048];
        const int n = c.sock->read (buf, (int) sizeof (buf), false);
        if (n <= 0) return false;
        c.rx.insert (c.rx.end(), buf, buf + n);
        if (c.rx.size() > 65536) return false;
    }

    size_t pos = 0;
    for (;;)
    {
        const size_t avail = c.rx.size() - pos;
        if (avail < 2) break;

        const uint8_t b0 = c.rx[pos], b1 = c.rx[pos + 1];
        const uint8_t opcode = b0 & 0x0F;
        const bool masked = (b1 & 0x80) != 0;
        size_t len = b1 & 0x7F, hdr = 2;

        if (len == 126)
        {
            if (avail < 4) break;
            len = ((size_t) c.rx[pos + 2] << 8) | c.rx[pos + 3];
            hdr = 4;
        }
        else if (len == 127) return false;           // never expected from our page

        if (len > 4096) return false;
        const size_t maskOff = pos + hdr;
        if (masked) hdr += 4;
        if (avail < hdr + len) break;

        std::vector<uint8_t> pl (len);
        for (size_t i = 0; i < len; ++i)
            pl[i] = masked ? (uint8_t) (c.rx[pos + hdr + i] ^ c.rx[maskOff + (i & 3)]) : c.rx[pos + hdr + i];

        pos += hdr + len;

        if (opcode == 0x8) return false;                                         // close
        if (opcode == 0x9)                                                       // ping -> pong
        {
            std::vector<uint8_t> f;
            makeFrame (f, 0xA, pl.data(), pl.size());
            if (! writeAll (*c.sock, f.data(), (int) f.size(), 100)) return false;
        }
        else if (opcode == 0x1)
        {
            handleMessage (c, juce::String::fromUTF8 ((const char*) pl.data(), (int) pl.size()));
        }
    }

    if (pos > 0) c.rx.erase (c.rx.begin(), c.rx.begin() + (std::ptrdiff_t) pos);
    return ! c.dead;
}

//==============================================================================
void StreamServer::acceptLoop()
{
    while (! acceptThread.threadShouldExit())
    {
        std::unique_ptr<juce::StreamingSocket> s (listener.waitForNextConnection());

        if (s == nullptr)
        {
            if (acceptThread.threadShouldExit()) break;
            acceptThread.wait (20);
            continue;
        }

        std::shared_ptr<juce::StreamingSocket> sp (s.release());
        pool.addJob ([this, sp] { handleConnection (sp); });
    }
}

void StreamServer::handleConnection (std::shared_ptr<juce::StreamingSocket> sock)
{
    // Read the HTTP request head (2 s budget, so speculative browser sockets can't hurt us).
    std::string req;
    char buf[1024];
    const auto deadline = juce::Time::getMillisecondCounter() + 2000;

    while (req.find ("\r\n\r\n") == std::string::npos && req.size() < 8192)
    {
        const int remaining = (int) (deadline - juce::Time::getMillisecondCounter());
        if (remaining <= 0 || sock->waitUntilReady (true, remaining) != 1) return;
        const int n = sock->read (buf, sizeof (buf), false);
        if (n <= 0) return;
        req.append (buf, (size_t) n);
    }

    const auto lines = juce::StringArray::fromLines (juce::String (req));
    if (lines.isEmpty()) return;

    const auto first = juce::StringArray::fromTokens (lines[0], " ", "");
    if (first.size() < 2 || first[0] != "GET") return;

    const juce::String target = first[1];
    const juce::String path   = target.upToFirstOccurrenceOf ("?", false, false);
    const juce::String query  = target.fromFirstOccurrenceOf ("?", false, false);

    juce::String wsKey, cid;
    for (auto& l : lines)
        if (l.startsWithIgnoreCase ("Sec-WebSocket-Key:"))
            wsKey = l.fromFirstOccurrenceOf (":", false, false).trim();

    for (auto& pair : juce::StringArray::fromTokens (query, "&", ""))
        if (pair.startsWith ("cid="))
            cid = pair.substring (4).retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")
                                    .substring (0, 40);

    if (path == "/ws" && wsKey.isNotEmpty())
    {
        const auto resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                          "Connection: Upgrade\r\nSec-WebSocket-Accept: " + wsAcceptKey (wsKey) + "\r\n\r\n";
        if (! writeAll (*sock, resp.toRawUTF8(), (int) resp.getNumBytesAsUTF8(), 1000)) return;

        auto c = std::make_shared<Client>();
        c->sock = sock;
        c->id = cid;
        c->windowStart = juce::Time::getMillisecondCounter();

        if (! sendText (*c, configJson())) return;
        applyConfig (*c);                            // sends the first "applied" message
        if (c->dead) return;

        const juce::ScopedLock sl (clientLock);
        if (cid.isNotEmpty())                        // same device reconnecting: drop its stale socket
            for (auto it = clients.begin(); it != clients.end();)
                it = ((*it)->id == cid) ? clients.erase (it) : it + 1;

        clients.push_back (c);
        clientCount.store ((int) clients.size());
        return;
    }

    if (path == "/" || path == "/index.html")
    {
        const juce::String head = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                                  "Content-Length: " + juce::String (BinaryData::index_htmlSize)
                                  + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        if (writeAll (*sock, head.toRawUTF8(), (int) head.getNumBytesAsUTF8(), 1000))
            writeAll (*sock, BinaryData::index_html, BinaryData::index_htmlSize, 2000);
        return;
    }

    static const char notFound[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    writeAll (*sock, notFound, (int) sizeof (notFound) - 1, 500);
}

//==============================================================================
std::vector<ClientInfo> StreamServer::getClientInfos() const
{
    std::vector<ClientInfo> out;
    const juce::ScopedLock sl (clientLock);
    for (auto& cp : clients)
    {
        const auto& c = *cp;
        ClientInfo i;
        i.id = c.id;
        i.quality = c.aQuality >= 0 ? juce::String (qualityName (c.aQuality)) : juce::String ("-");
        i.mode = c.aChannels == 1 ? "mono" : "stereo";
        i.format = c.aMulaw ? "8-bit mu-law" : "16-bit PCM";
        i.playState = c.playState;
        i.rate = c.aRate; i.channels = c.aChannels; i.underruns = c.underruns;
        i.kbps = c.kbps;
        i.latencyMs = c.latencyMs; i.rttMs = c.rttMs; i.bufferMs = c.bufferMs;
        i.deviceMs = c.deviceMs; i.serverMs = c.serverMs;
        out.push_back (i);
    }
    return out;
}

/** Runs every few ms on the sender thread: device messages, kicks, setting/state broadcasts. */
void StreamServer::housekeeping()
{
    const juce::ScopedLock sl (clientLock);

    const bool st = streaming.load();
    const bool stateChanged = (st != lastStreamingSent);
    lastStreamingSent = st;

    const int epoch = settingsEpoch.load();
    const bool settingsChanged = (epoch != lastEpochSent);
    lastEpochSent = epoch;

    const bool kick = kickRequested.exchange (false);
    const auto now = juce::Time::getMillisecondCounter();

    for (auto it = clients.begin(); it != clients.end();)
    {
        auto& c = **it;

        if (kick)
        {
            sendText (c, "{\"type\":\"kicked\"}");
            std::vector<uint8_t> f;
            makeFrame (f, 0x8, nullptr, 0);
            writeAll (*c.sock, f.data(), (int) f.size(), 50);
            c.dead = true;
        }
        else
        {
            if (! pollClient (c)) c.dead = true;
            if (! c.dead && settingsChanged) sendText (c, configJson());
            if (! c.dead) applyConfig (c);
            if (! c.dead && stateChanged) sendText (c, stateJson());

            if (now - c.windowStart >= 1000)
            {
                c.kbps = (double) c.windowBytes * 8.0 / (double) (now - c.windowStart);
                c.windowBytes = 0;
                c.windowStart = now;
            }
        }

        it = c.dead ? clients.erase (it) : it + 1;
    }
    clientCount.store ((int) clients.size());
}

void StreamServer::sendAudio (Client& c, const float* L, const float* R, int n, double queueMs)
{
    const int ch = c.aChannels;
    int outN = 0;

    if (ch == 1)
    {
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (L[i] + R[i]);
            if (c.aHalf) { float y; if (c.dec[0].push (m, y)) outA[(size_t) outN++] = y; }
            else         { outA[(size_t) outN++] = m; }
        }
    }
    else
    {
        for (int i = 0; i < n; ++i)
        {
            if (c.aHalf)
            {
                float yl = 0, yr = 0;
                const bool produced = c.dec[0].push (L[i], yl);
                c.dec[1].push (R[i], yr);
                if (produced) { outA[(size_t) outN] = yl; outB[(size_t) outN] = yr; ++outN; }
            }
            else { outA[(size_t) outN] = L[i]; outB[(size_t) outN] = R[i]; ++outN; }
        }
    }
    if (outN == 0) return;

    const int rate5 = juce::jlimit (0, 65535, juce::roundToInt ((double) c.aRate / 5.0));
    const int q10   = juce::jlimit (0, 65535, juce::roundToInt (queueMs * 10.0));

    payload.clear();
    payload.reserve ((size_t) (8 + outN * ch * 2));
    payload.push_back (c.aMulaw ? 1 : 0);
    payload.push_back ((uint8_t) ch);
    payload.push_back ((uint8_t) (rate5 & 0xFF)); payload.push_back ((uint8_t) (rate5 >> 8));
    payload.push_back ((uint8_t) (q10 & 0xFF));   payload.push_back ((uint8_t) (q10 >> 8));
    payload.push_back ((uint8_t) (c.seq & 0xFF)); payload.push_back ((uint8_t) (c.seq >> 8));
    ++c.seq;

    for (int i = 0; i < outN; ++i)
        for (int k = 0; k < ch; ++k)
        {
            const int16_t s = toInt16 (k == 0 ? outA[(size_t) i] : outB[(size_t) i]);
            if (c.aMulaw) payload.push_back (linearToMulaw (s));
            else { payload.push_back ((uint8_t) (s & 0xFF)); payload.push_back ((uint8_t) ((s >> 8) & 0xFF)); }
        }

    makeFrame (frameBuf, 0x2, payload.data(), payload.size());
    if (writeAll (*c.sock, frameBuf.data(), (int) frameBuf.size(), 100))
        c.windowBytes += frameBuf.size();
    else
        c.dead = true;                               // slow/dead device: dropped, it will reconnect
}

void StreamServer::senderLoop()
{
    std::vector<float> L ((size_t) maxFrames), R ((size_t) maxFrames);
    uint32_t lastHousekeeping = 0;

    while (! senderThread.threadShouldExit())
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastHousekeeping >= 4) { housekeeping(); lastHousekeeping = now; }

        int avail = fifo.getNumReady();

        if (! wantsAudio())
        {
            if (avail > 0) fifo.finishedRead (avail);   // nobody listening / paused: discard
            senderThread.wait (4);
            continue;
        }

        const double hostRate = sampleRate.load();
        const int packetFrames = juce::jlimit (64, 4096, juce::roundToInt (hostRate * 0.010));   // ~10 ms

        // Keep latency bounded: if the sender ever fell behind, skip ahead instead of lagging.
        if (avail > (int) (hostRate * 0.30))
        {
            const int drop = avail - packetFrames * 2;
            fifo.finishedRead (drop);
            droppedFrames.fetch_add ((uint64_t) drop, std::memory_order_relaxed);
            avail -= drop;
        }

        if (avail < packetFrames) { senderThread.wait (2); continue; }

        const int n = juce::jmin (avail, packetFrames * 4, maxFrames);
        int s1, b1, s2, b2;
        fifo.prepareToRead (n, s1, b1, s2, b2);
        std::memcpy (L.data(), &fifoL[(size_t) s1], sizeof (float) * (size_t) b1);
        std::memcpy (R.data(), &fifoR[(size_t) s1], sizeof (float) * (size_t) b1);
        if (b2 > 0)
        {
            std::memcpy (L.data() + b1, &fifoL[(size_t) s2], sizeof (float) * (size_t) b2);
            std::memcpy (R.data() + b1, &fifoR[(size_t) s2], sizeof (float) * (size_t) b2);
        }
        fifo.finishedRead (b1 + b2);

        // Time the audio spent waiting on our side: samples still queued + this chunk + one host block.
        const double queueMs = ((double) (fifo.getNumReady() + n) + (double) blockSize.load())
                               * 1000.0 / hostRate;

        const juce::ScopedLock sl (clientLock);
        for (auto it = clients.begin(); it != clients.end();)
        {
            auto& c = **it;
            applyConfig (c);
            if (! c.dead) sendAudio (c, L.data(), R.data(), n, queueMs);
            it = c.dead ? clients.erase (it) : it + 1;
        }
        clientCount.store ((int) clients.size());
    }
}
