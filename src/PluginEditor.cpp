// DamnMan Generator
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"
#include "StandaloneHost.h"
#include "BinaryData.h"

namespace
{
    constexpr double kAspect = 2576.0 / 1438.0;

    juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> props)
    {
        auto* o = new juce::DynamicObject();
        for (auto& p : props) o->setProperty (p.first, p.second);
        return juce::var (o);
    }

    juce::File webViewDataFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("DamnMan Generator").getChildFile ("WebView");
    }

    juce::WebBrowserComponent::Options makeOptions (DamnManEditor& e)
    {
        return juce::WebBrowserComponent::Options{}
            .withBackend (juce::WebBrowserComponent::Options::Backend::webview2)
            .withWinWebView2Options (juce::WebBrowserComponent::Options::WinWebView2{}
                                         .withUserDataFolder (webViewDataFolder()))
            .withNativeIntegrationEnabled()
            .withResourceProvider ([&e] (const juce::String& url) { return e.getResource (url); })
            .withEventListener ("toHost", [&e] (juce::var v) { e.handle (v); });
    }
}

DamnManEditor::DamnManEditor (DamnManProcessor& p)
    : AudioProcessorEditor (p), proc (p), browser (makeOptions (*this))
{
    addAndMakeVisible (browser);
    if (proc.isStandalone())
    {
        setResizable (false, false);           // the app window handles resizing
        setSize (1280, (int) std::lround (1280 / kAspect));
    }
    else
    {
        setResizable (true, true);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio (kAspect);
        setResizeLimits (640, (int) (640 / kAspect), 2576, 1438);
        setSize (1024, (int) std::lround (1024 / kAspect));
    }
    browser.goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
    startTimerHz (30);
}

DamnManEditor::~DamnManEditor() { stopTimer(); }

void DamnManEditor::resized() { browser.setBounds (getLocalBounds()); }

std::optional<juce::WebBrowserComponent::Resource> DamnManEditor::getResource (const juce::String& url)
{
    const auto path = url.upToFirstOccurrenceOf ("?", false, false);
    if (path == "/" || path.endsWith ("index.html"))
    {
        std::vector<std::byte> bytes ((size_t) BinaryData::index_htmlSize);
        std::memcpy (bytes.data(), BinaryData::index_html, bytes.size());
        return juce::WebBrowserComponent::Resource { std::move (bytes), "text/html" };
    }
    return std::nullopt;
}

void DamnManEditor::send (const juce::var& msg) { browser.emitEventIfBrowserIsVisible ("toUi", msg); }

void DamnManEditor::setParam (const char* id, float plainValue)
{
    if (auto* prm = proc.apvts.getParameter (id))
    {
        const float nv = prm->convertTo0to1 (plainValue);
        if (std::abs (prm->getValue() - nv) > 1.0e-6f)
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (nv);
            prm->endChangeGesture();
        }
    }
}

void DamnManEditor::sendParams()
{
    auto& a = proc.apvts;
    lastKey = a.getRawParameterValue ("key")->load();
    lastScale = a.getRawParameterValue ("scale")->load();
    lastSpeed = a.getRawParameterValue ("speed")->load();
    lastEnabled = a.getRawParameterValue ("enabled")->load();
    lastGain = a.getRawParameterValue ("inGain")->load();
    lastVol = a.getRawParameterValue ("monVol")->load();
    send (obj ({ { "type", "params" }, { "key", (int) lastKey }, { "scale", lastScale > 0.5f ? "minor" : "major" },
                 { "retune", (int) lastSpeed }, { "enabled", lastEnabled > 0.5f }, { "inGain", (int) lastGain }, { "monVol", (int) lastVol } }));
}

void DamnManEditor::sendDevices()
{
    if (auto* h = StandaloneHost::instance)
    {
        auto d = h->describeDevices();
        if (auto* o = d.getDynamicObject()) o->setProperty ("type", "devices");
        send (d);
    }
}

void DamnManEditor::handle (const juce::var& msg)
{
    const auto type = msg.getProperty ("type", {}).toString();
    auto* host = proc.isStandalone() ? StandaloneHost::instance : nullptr;

    if (type == "hello")
    {
        ready = true;
        send (obj ({ { "type", "mode" }, { "plugin", ! proc.isStandalone() }, { "anim", proc.animMode } }));
        sendParams();
        sendDevices();
    }
    else if (type == "params")
    {
        const float key = (float) (int) msg.getProperty ("key", 0);
        const float scale = msg.getProperty ("scale", "major").toString() == "minor" ? 1.0f : 0.0f;
        const float speed = (float) (double) msg.getProperty ("retune", 0);
        const float en = (bool) msg.getProperty ("enabled", true) ? 1.0f : 0.0f;
        const float gain = (float) (double) msg.getProperty ("inGain", 0);
        const float vol = (float) (double) msg.getProperty ("monVol", 80);
        if (vol != lastVol) proc.feedbackMuted = false;        // touching the headphone knob re-arms monitoring
        setParam ("key", key); setParam ("scale", scale); setParam ("speed", speed);
        setParam ("enabled", en); setParam ("inGain", gain); setParam ("monVol", vol);
        lastKey = key; lastScale = scale; lastSpeed = speed; lastEnabled = en; lastGain = gain; lastVol = vol;
        if (host) host->saveState();
    }
    else if (type == "anim")
    {
        proc.animMode = msg.getProperty ("value", "full").toString();
        if (host) host->saveState();
    }
    else if (host && type == "device")
    {
        host->chooseDevice (msg.getProperty ("kind", {}).toString(), msg.getProperty ("id", {}).toString());
        sendDevices();
    }
    else if (host && type == "buffer")
    {
        host->setBufferSize ((int) msg.getProperty ("value", 128));
        sendDevices();
    }
    else if (host && type == "refresh")
    {
        host->refresh();
        sendDevices();
    }
}

void DamnManEditor::timerCallback()
{
    if (! ready) return;
    auto& a = proc.apvts;
    // host automation / F9 hotkey -> UI
    if (a.getRawParameterValue ("key")->load() != lastKey || a.getRawParameterValue ("scale")->load() != lastScale
        || a.getRawParameterValue ("speed")->load() != lastSpeed || a.getRawParameterValue ("enabled")->load() != lastEnabled
        || a.getRawParameterValue ("inGain")->load() != lastGain || a.getRawParameterValue ("monVol")->load() != lastVol)
        sendParams();

    const double rate = proc.getSampleRateSafe();
    double latencyMs = proc.pc.averageDelaySamples() * 1000.0 / rate;
    juce::String mode = "DAW", err; int buffer = 0;
    if (auto* h = proc.isStandalone() ? StandaloneHost::instance : nullptr)
    {
        auto st = h->status();
        latencyMs += (double) st.getProperty ("latencyMs", 0.0);
        mode = st.getProperty ("mode", "").toString();
        buffer = (int) st.getProperty ("buffer", 0);
        err = st.getProperty ("err", "").toString();
        if (h->revision() != lastRev) { lastRev = h->revision(); sendDevices(); }   // devices were reopened: refresh the jack labels
    }
    else latencyMs = proc.getLatencySamples() * 1000.0 / rate;

    const float pk = proc.peak.exchange (0.0f);
    auto info = obj ({ { "midi", proc.pc.infoMidi.load() }, { "target", proc.pc.infoTarget.load() },
                       { "voiced", proc.pc.infoVoiced.load() }, { "shift", proc.pc.infoShift.load() } });
    send (obj ({ { "type", "info" }, { "info", info }, { "peak", pk }, { "latency", latencyMs }, { "err", err },
                 { "feedback", proc.feedbackMuted.load() }, { "buffer", buffer }, { "mode", mode } }));
}
