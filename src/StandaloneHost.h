// DamnMan Generator
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>

/** Services the standalone app offers to the UI (device routing, buffer size, status).
    In a DAW this is null and the UI hides the routing controls. */
struct StandaloneHost
{
    virtual ~StandaloneHost() = default;
    virtual juce::var describeDevices() = 0;                                   // lists, selection, buffer sizes
    virtual void chooseDevice (const juce::String& kind, const juce::String& id) = 0;
    virtual void setBufferSize (int samples) = 0;
    virtual void refresh() = 0;                                                // rescan (e.g. VB-Cable just enabled)
    virtual juce::var status() = 0;                                            // mode, buffer, latencyMs, err
    virtual void saveState() = 0;
    virtual int revision() = 0;                                                // bumps when devices were reopened by the watchdog

    static StandaloneHost* instance;
};
