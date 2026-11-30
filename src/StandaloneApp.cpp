// DamnMan Generator — custom standalone application
// SPDX-License-Identifier: AGPL-3.0-only
//
// Instead of JUCE's stock standalone window we run our own: the UI controls the
// audio routing directly, and a second output device carries the processed voice
// to Discord / games through VB-Cable (Windows) or BlackHole (macOS).
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "StandaloneHost.h"

StandaloneHost* StandaloneHost::instance = nullptr;

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

#if JUCE_WINDOWS
extern "C" __declspec(dllimport) short __stdcall GetAsyncKeyState (int vKey);
#endif

namespace
{
    juce::var makeObj() { return juce::var (new juce::DynamicObject()); }
    void put (juce::var& o, const char* k, const juce::var& v) { o.getDynamicObject()->setProperty (k, v); }

    bool isVirtualCable (const juce::String& name)
    {
        return name.containsIgnoreCase ("CABLE") || name.containsIgnoreCase ("VB-Audio") || name.containsIgnoreCase ("BlackHole");
    }

    /** Secondary output: pulls processed mono audio from a FIFO, resamples if needed, writes it to the virtual cable. */
    class DiscordSink : public juce::AudioIODeviceCallback
    {
    public:
        MonoFifo fifo { 96000 };
        std::atomic<double> srcRate { 48000.0 };
        std::atomic<uint32_t> calls { 0 };      // watchdog heartbeat

        void audioDeviceAboutToStart (juce::AudioIODevice* d) override
        {
            dstRate = d->getCurrentSampleRate();
            acc.assign (16384, 0.0f); accLen = 0; pos = 0; fifo.reset();
            tmp.assign (8192, 0.0f);
        }
        void audioDeviceStopped() override {}
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                               const juce::AudioIODeviceCallbackContext&) override
        {
            calls.fetch_add (1, std::memory_order_relaxed);
            // gather what the main device produced since last time
            int got = fifo.pop (tmp.data(), std::min ((int) tmp.size(), (int) acc.size() - accLen));
            std::copy (tmp.begin(), tmp.begin() + got, acc.begin() + accLen); accLen += got;
            const double step = srcRate.load() / dstRate;
            // keep the Discord path from drifting behind (clock drift between the two devices)
            const int target = (int) (n * step) + 512;
            if (accLen - (int) pos > target * 3) { const int drop = accLen - (int) pos - target; pos += drop; }
            for (int i = 0; i < n; ++i)
            {
                float v = 0.0f;
                const int ip = (int) pos;
                if (ip + 1 < accLen) { const float fr = (float) (pos - ip); v = acc[(size_t) ip] + (acc[(size_t) ip + 1] - acc[(size_t) ip]) * fr; pos += step; }
                for (int ch = 0; ch < numOut; ++ch) if (out[ch] != nullptr) out[ch][i] = v;
            }
            // compact the accumulator
            const int used = std::min ((int) pos, accLen);
            if (used > 0) { std::copy (acc.begin() + used, acc.begin() + accLen, acc.begin()); accLen -= used; pos -= used; }
        }
    private:
        double dstRate = 48000.0, pos = 0; int accLen = 0;
        std::vector<float> acc, tmp;
    };

    class Host final : public StandaloneHost, private juce::Timer
    {
    public:
        explicit Host (DamnManProcessor& p) : proc (p)
        {
            juce::PropertiesFile::Options o;
            o.applicationName = "DamnMan Generator"; o.filenameSuffix = ".settings";
            o.folderName = "DamnMan Generator"; o.osxLibrarySubFolder = "Application Support";
            props = std::make_unique<juce::PropertiesFile> (o);

            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (props->getValue ("state")) && mb.getSize() > 0) proc.setStateInformation (mb.getData(), (int) mb.getSize());
            inId = props->getValue ("in"); monId = props->getValue ("mon", "none"); dcId = props->getValue ("dc");
            bufferSize = props->getIntValue ("buffer", 128);

            dm.addAudioCallback (&player);
            player.setProcessor (&proc);
            chooseDefaults();
            applyMain();
            instance = this;
            startTimerHz (30);
        }
        ~Host() override
        {
            stopTimer(); instance = nullptr;
            saveState();
            closeDiscord();
            dm.removeAudioCallback (&player);
            player.setProcessor (nullptr);
            dm.closeAudioDevice();
        }

        // ---------------- StandaloneHost ----------------
        juce::var describeDevices() override
        {
            auto o = makeObj();
            put (o, "ins", list (inputs()));
            put (o, "mons", list (monitors()));
            put (o, "outs", list (cables()));
            auto sel = makeObj(); put (sel, "inDev", inId); put (sel, "monDev", monId); put (sel, "dcDev", dcId);
            put (o, "sel", sel);
            juce::Array<juce::var> bs;
            if (auto* d = dm.getCurrentAudioDevice())
                for (int b : d->getAvailableBufferSizes()) if (b >= 16 && b <= 2048) bs.add (b);
            put (o, "buffers", bs);
            put (o, "buffer", currentBuffer());
            put (o, "rate", currentRate());
            put (o, "err", lastError);
            return o;
        }
        void chooseDevice (const juce::String& kind, const juce::String& id) override
        {
            resetWatchdog();
            if (kind == "inDev") { inId = id; if (! idIn (monId, monitors())) monId = "none"; applyMain(); }
            else if (kind == "monDev") { monId = id; proc.feedbackMuted = false; applyMain(); }
            else if (kind == "dcDev") { dcId = id; openDiscord(); }
            saveState();
        }
        void setBufferSize (int samples) override { resetWatchdog(); bufferSize = samples; applyMain(); saveState(); }
        void refresh() override
        {
            for (auto* t : dm.getAvailableDeviceTypes()) t->scanForDevices();
            if (dcId.isEmpty() || dcId == "none" || ! idIn (dcId, cables()))
            {
                auto c = cables();
                for (auto& item : c) if (isVirtualCable (item.label)) { dcId = item.id; openDiscord(); saveState(); break; }
            }
        }
        juce::var status() override
        {
            auto o = makeObj();
            put (o, "mode", modeName());
            put (o, "buffer", currentBuffer());
            double lat = 0;
            if (auto* d = dm.getCurrentAudioDevice())
            {
                const double sr = d->getCurrentSampleRate();
                const int inL = d->getInputLatencyInSamples(), outL = d->getOutputLatencyInSamples();
                lat = (inL > 0 || outL > 0) ? (inL + outL) * 1000.0 / sr : d->getCurrentBufferSizeSamples() * 2000.0 / sr;
            }
            put (o, "latencyMs", lat);
            put (o, "err", reconnecting ? juce::String (juce::CharPointer_UTF8 ("音訊裝置中斷了，正在自動重新連線…（USB 省電、拔插或驅動重置都可能造成）"))
                                              + (lastError.isNotEmpty() ? "  " + lastError : juce::String())
                                        : lastError);
            return o;
        }
        int revision() override { return rev; }
        void saveState() override
        {
            juce::MemoryBlock mb; proc.getStateInformation (mb);
            props->setValue ("state", mb.toBase64Encoding());
            props->setValue ("in", inId); props->setValue ("mon", monId); props->setValue ("dc", dcId);
            props->setValue ("buffer", bufferSize);
            props->saveIfNeeded();
        }

    private:
        struct Item { juce::String id, label; };
        DamnManProcessor& proc;
        juce::AudioDeviceManager dm;
        juce::AudioProcessorPlayer player;
        std::unique_ptr<juce::PropertiesFile> props;
        juce::String inId, monId, dcId, lastError;
        int bufferSize = 128;
        DiscordSink sink;
        std::unique_ptr<juce::AudioIODevice> dcDevice;
        bool f9Down = false;

        // ---- watchdog: reopen the devices when audio stops (USB power saving, driver reset, unplug/replug) ----
        static constexpr double kStallMs = 2000.0, kFirstRetryMs = 2000.0, kMaxRetryMs = 15000.0;
        uint32_t lastBlocks = 0, lastSinkCalls = 0;
        double lastTick = 0, mainAliveAt = 0, sinkAliveAt = 0, nextMainTry = 0, nextSinkTry = 0;
        double mainRetryMs = kFirstRetryMs, sinkRetryMs = kFirstRetryMs;
        bool reconnecting = false;
        int rev = 0;

        void resetWatchdog()
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            mainAliveAt = sinkAliveAt = lastTick = now;
            nextMainTry = nextSinkTry = 0;
            mainRetryMs = sinkRetryMs = kFirstRetryMs;
        }

        void watchdog()
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            // After sleep / a frozen UI the timer itself was paused: give the devices a fresh grace period.
            if (lastTick == 0 || now - lastTick > 1000.0) { lastTick = now; mainAliveAt = sinkAliveAt = now; return; }
            lastTick = now;

            // --- main device (mic + headphones) ---
            const auto blocks = proc.blocksProcessed.load (std::memory_order_relaxed);
            if (blocks != lastBlocks)
            {
                lastBlocks = blocks; mainAliveAt = now; mainRetryMs = kFirstRetryMs;
                if (reconnecting) { reconnecting = false; ++rev; }
            }
            else if (inId.isNotEmpty() && now - mainAliveAt > kStallMs && now >= nextMainTry)
            {
                if (! reconnecting) { reconnecting = true; ++rev; }
                // close first: reopening with an identical setup would otherwise be skipped by JUCE
                closeDiscord();
                dm.closeAudioDevice();
                for (auto* t : dm.getAvailableDeviceTypes()) t->scanForDevices();
                applyMain();                                    // also reopens the Discord output
                nextMainTry = now + mainRetryMs;
                mainRetryMs = std::min (mainRetryMs * 2.0, kMaxRetryMs);
                sinkAliveAt = now;
                return;
            }

            // --- Discord output (virtual cable) ---
            const bool wantSink = dcId.isNotEmpty() && dcId != "none";
            const auto calls = sink.calls.load (std::memory_order_relaxed);
            if (! wantSink || calls != lastSinkCalls) { lastSinkCalls = calls; sinkAliveAt = now; sinkRetryMs = kFirstRetryMs; }
            else if (! reconnecting && now - sinkAliveAt > kStallMs && now >= nextSinkTry)
            {
                openDiscord();
                nextSinkTry = now + sinkRetryMs;
                sinkRetryMs = std::min (sinkRetryMs * 2.0, kMaxRetryMs);
                ++rev;
            }
        }

        static juce::var list (const std::vector<Item>& items)
        {
            juce::Array<juce::var> a;
            for (auto& it : items) { auto o = makeObj(); put (o, "id", it.id); put (o, "label", it.label); a.add (o); }
            return a;
        }
        static bool idIn (const juce::String& id, const std::vector<Item>& items)
        {
            for (auto& it : items) if (it.id == id) return true;
            return false;
        }
        juce::AudioIODeviceType* findType (const juce::String& name)
        {
            for (auto* t : dm.getAvailableDeviceTypes()) if (t->getTypeName() == name) return t;
            return nullptr;
        }
        /** Shared-mode Windows audio (or CoreAudio on macOS): used for normal mics, headphones and the virtual cable. */
        juce::String sharedTypeName()
        {
           #if JUCE_WINDOWS
            if (findType ("Windows Audio (Low Latency Mode)") != nullptr) return "Windows Audio (Low Latency Mode)";
            return "Windows Audio";
           #else
            return "CoreAudio";
           #endif
        }
        juce::String sharedOutTypeName()
        {
           #if JUCE_WINDOWS
            return "Windows Audio";
           #else
            return "CoreAudio";
           #endif
        }
        static juce::String shortType (const juce::String& t)
        {
            if (t == "ASIO") return "ASIO";
            if (t.contains ("Low Latency")) return "WASAPI-LL";
            if (t.contains ("Windows Audio")) return "WASAPI";
            return t;
        }
        juce::String modeName()
        {
            if (auto* d = dm.getCurrentAudioDevice()) return shortType (d->getTypeName());
            return "--";
        }
        int currentBuffer() { if (auto* d = dm.getCurrentAudioDevice()) return d->getCurrentBufferSizeSamples(); return 0; }
        double currentRate() { if (auto* d = dm.getCurrentAudioDevice()) return d->getCurrentSampleRate(); return 0; }

        std::vector<Item> inputs()
        {
            std::vector<Item> v;
            if (auto* asio = findType ("ASIO"))
            {
                asio->scanForDevices();
                auto* cur = dm.getCurrentAudioDevice();
                for (auto& name : asio->getDeviceNames (true))
                {
                    juce::StringArray chans;
                    if (cur != nullptr && cur->getTypeName() == "ASIO" && cur->getName() == name) chans = cur->getInputChannelNames();
                    const int n = chans.isEmpty() ? 2 : std::min (chans.size(), 16);
                    for (int i = 0; i < n; ++i)
                        v.push_back ({ "ASIO|" + name + "|" + juce::String (i), "ASIO · " + name + juce::String (juce::CharPointer_UTF8 (" · 輸入 ")) + juce::String (i + 1) });
                }
            }
            const auto shared = sharedTypeName();
            if (auto* t = findType (shared))
            {
                t->scanForDevices();
                for (auto& name : t->getDeviceNames (true))
                    if (! isVirtualCable (name)) v.push_back ({ shared + "|" + name + "|-1", name });
            }
            return v;
        }
        std::vector<Item> monitors()
        {
            std::vector<Item> v;
            const auto p = juce::StringArray::fromTokens (inId, "|", "");
            if (p.size() >= 3 && p[0] == "ASIO")
            {
                juce::StringArray chans;
                if (auto* cur = dm.getCurrentAudioDevice()) if (cur->getTypeName() == "ASIO" && cur->getName() == p[1]) chans = cur->getOutputChannelNames();
                const int n = chans.isEmpty() ? 4 : std::min (chans.size(), 16);
                for (int i = 0; i + 1 < n; i += 2)
                    v.push_back ({ "ASIO|" + p[1] + "|" + juce::String (i / 2), "ASIO · " + p[1] + juce::String (juce::CharPointer_UTF8 (" · 輸出 ")) + juce::String (i + 1) + "-" + juce::String (i + 2) });
                return v;
            }
            const auto shared = sharedTypeName();
            if (auto* t = findType (shared))
                for (auto& name : t->getDeviceNames (false))
                    if (! isVirtualCable (name)) v.push_back ({ shared + "|" + name + "|0", name });
            return v;
        }
        std::vector<Item> cables()
        {
            std::vector<Item> v;
            const auto tn = sharedOutTypeName();
            if (auto* t = findType (tn))
            {
                t->scanForDevices();
                auto names = t->getDeviceNames (false);
                for (auto& name : names) if (isVirtualCable (name)) v.push_back ({ tn + "|" + name, name });       // cables first
                for (auto& name : names) if (! isVirtualCable (name)) v.push_back ({ tn + "|" + name, name });
            }
            return v;
        }

        void chooseDefaults()
        {
            auto ins = inputs();
            if (! idIn (inId, ins))
            {
                inId = {};
                const auto shared = sharedTypeName();
                if (auto* t = findType (shared))
                {
                    const auto names = t->getDeviceNames (true);
                    const int def = t->getDefaultDeviceIndex (true);
                    if (juce::isPositiveAndBelow (def, names.size()) && ! isVirtualCable (names[def])) inId = shared + "|" + names[def] + "|-1";
                }
                if (inId.isEmpty()) for (auto& it : ins) if (! it.id.startsWith ("ASIO|")) { inId = it.id; break; }
                if (inId.isEmpty() && ! ins.empty()) inId = ins.front().id;
            }
            if (monId != "none" && ! idIn (monId, monitors())) monId = "none";      // never guess headphones (feedback risk)
            if (dcId != "none" && ! idIn (dcId, cables()))
            {
                dcId = "none";
                for (auto& it : cables()) if (isVirtualCable (it.label)) { dcId = it.id; break; }
            }
        }

        void applyMain()
        {
            lastError = {};
            const auto ip = juce::StringArray::fromTokens (inId, "|", "");
            if (ip.size() < 3) { lastError = juce::String (juce::CharPointer_UTF8 ("請在「麥克風」選一個輸入裝置")); return; }
            const auto& typeName = ip[0]; const auto& inName = ip[1]; const int inCh = ip[2].getIntValue();
            const auto mp = juce::StringArray::fromTokens (monId, "|", "");
            const bool hasMon = monId != "none" && mp.size() >= 3;

            if (dm.getCurrentAudioDeviceType() != typeName) dm.setCurrentAudioDeviceType (typeName, true);
            juce::AudioDeviceManager::AudioDeviceSetup s;
            dm.getAudioDeviceSetup (s);
            s.inputDeviceName = inName;
            s.useDefaultInputChannels = false; s.inputChannels.clear();
            if (inCh >= 0) s.inputChannels.setBit (inCh); else s.inputChannels.setRange (0, 2, true);
            s.useDefaultOutputChannels = false; s.outputChannels.clear();
            if (typeName == "ASIO") s.outputDeviceName = inName;            // ASIO: one driver for in + out
            else s.outputDeviceName = hasMon ? mp[1] : juce::String();
            if (hasMon) s.outputChannels.setRange (typeName == "ASIO" ? mp[2].getIntValue() * 2 : 0, 2, true);
            s.bufferSize = bufferSize;
            s.sampleRate = 0;
            auto err = dm.setAudioDeviceSetup (s, true);
            if (err.isNotEmpty())
            {
                // retry with the driver's own buffer size
                s.bufferSize = 0; err = dm.setAudioDeviceSetup (s, true);
            }
            lastError = err;
            openDiscord();
        }

        void closeDiscord()
        {
            proc.discordFifo = nullptr;
            if (dcDevice) { dcDevice->stop(); dcDevice->close(); dcDevice.reset(); }
        }
        void openDiscord()
        {
            closeDiscord();
            if (dcId.isEmpty() || dcId == "none") return;
            const auto p = juce::StringArray::fromTokens (dcId, "|", "");
            if (p.size() < 2) return;
            auto* t = findType (p[0]); if (t == nullptr) return;
            t->scanForDevices();
            std::unique_ptr<juce::AudioIODevice> d (t->createDevice (p[1], {}));
            if (! d) { lastError = "Discord output: " + p[1]; return; }
            const double main = currentRate() > 0 ? currentRate() : 48000.0;
            double rate = d->getAvailableSampleRates().contains (main) ? main : (d->getAvailableSampleRates().contains (48000.0) ? 48000.0 : 0.0);
            juce::BigInteger outs; outs.setRange (0, 2, true);
            auto e = d->open ({}, outs, rate, d->getDefaultBufferSize());
            if (e.isNotEmpty()) { lastError = "Discord output: " + e; return; }
            sink.srcRate = main;
            d->start (&sink);
            dcDevice = std::move (d);
            proc.discordFifo = &sink.fifo;
        }

        void timerCallback() override
        {
           #if JUCE_WINDOWS
            // global F9 = tuning on/off (works while a game is in the foreground)
            const bool down = (GetAsyncKeyState (0x78) & 0x8000) != 0;
            if (down && ! f9Down)
                if (auto* prm = proc.apvts.getParameter ("enabled"))
                {
                    prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f); prm->endChangeGesture();
                }
            f9Down = down;
           #endif
            watchdog();
            // the main device may have restarted at a new rate
            if (proc.discordFifo.load() != nullptr && std::abs (sink.srcRate.load() - currentRate()) > 0.5 && currentRate() > 0) openDiscord();
        }
    };

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        MainWindow (const juce::String& title, juce::Component* content)
            : DocumentWindow (title, juce::Colours::black, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (content, true);
            setResizable (true, false);
            constrainer.setMinimumSize (640, 380);
            constrainer.setFixedAspectRatio (2576.0 / 1438.0);
            setConstrainer (&constrainer);
            centreWithSize (1280, 715);
            setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
        void resized() override { DocumentWindow::resized(); if (auto* c = getContentComponent()) c->setBounds (getLocalBounds()); }
    private:
        juce::ComponentBoundsConstrainer constrainer;
    };

    class DamnManApp final : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override { return JucePlugin_Name; }
        const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
        bool moreThanOneInstanceAllowed() override { return false; }

        void initialise (const juce::String&) override
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
            processor.reset (static_cast<DamnManProcessor*> (createPluginFilter()));
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
            host = std::make_unique<Host> (*processor);
            const auto title = juce::String (juce::CharPointer_UTF8 ("電鰻發電機  ")) + JucePlugin_Name + " v" + JucePlugin_VersionString;
            window = std::make_unique<MainWindow> (title, processor->createEditorAndMakeActive());
        }
        void shutdown() override
        {
            if (host) host->saveState();
            window.reset(); host.reset(); processor.reset();
        }
        void systemRequestedQuit() override { quit(); }
        void anotherInstanceStarted (const juce::String&) override { if (window) window->toFront (true); }

    private:
        std::unique_ptr<DamnManProcessor> processor;
        std::unique_ptr<Host> host;
        std::unique_ptr<MainWindow> window;
    };
}

juce::JUCEApplicationBase* juce_CreateApplication() { return new DamnManApp(); }

#endif
