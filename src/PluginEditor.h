// DamnMan Generator
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

/** The whole UI is the HTML/JS "generator" scene, hosted in a native web view
    (WebView2 on Windows, WKWebView on macOS). Messages flow both ways as JSON events. */
class DamnManEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DamnManEditor (DamnManProcessor&);
    ~DamnManEditor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& url);
    void handle (const juce::var& msg);

private:
    void timerCallback() override;
    void send (const juce::var& msg);
    void sendParams();
    void sendDevices();
    void setParam (const char* id, float plainValue);

    DamnManProcessor& proc;
    juce::WebBrowserComponent browser;
    bool ready = false;
    int lastRev = 0;
    float lastKey = -1, lastScale = -1, lastSpeed = -1, lastEnabled = -1, lastGain = -999, lastVol = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DamnManEditor)
};
