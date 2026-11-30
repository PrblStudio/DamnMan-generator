// DamnMan Generator
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PitchCorrector.h"

/** Lock-free mono FIFO used to hand processed audio to the secondary "Discord" output device (standalone only). */
class MonoFifo
{
public:
    explicit MonoFifo (int capacity) : fifo (capacity), data ((size_t) capacity, 0.0f) {}
    void push (const float* src, int n)
    {
        int s1, n1, s2, n2; fifo.prepareToWrite (n, s1, n1, s2, n2);
        if (n1 > 0) std::copy (src, src + n1, data.begin() + s1);
        if (n2 > 0) std::copy (src + n1, src + n1 + n2, data.begin() + s2);
        fifo.finishedWrite (n1 + n2);
    }
    int pop (float* dst, int n)
    {
        int s1, n1, s2, n2; fifo.prepareToRead (n, s1, n1, s2, n2);
        if (n1 > 0) std::copy (data.begin() + s1, data.begin() + s1 + n1, dst);
        if (n2 > 0) std::copy (data.begin() + s2, data.begin() + s2 + n2, dst + n1);
        fifo.finishedRead (n1 + n2);
        return n1 + n2;
    }
    void skip (int n) { int s1, n1, s2, n2; fifo.prepareToRead (n, s1, n1, s2, n2); fifo.finishedRead (n1 + n2); }
    int available() const { return fifo.getNumReady(); }
    void reset() { fifo.reset(); }
private:
    juce::AbstractFifo fifo;
    std::vector<float> data;
};

class DamnManProcessor : public juce::AudioProcessor
{
public:
    DamnManProcessor();
    ~DamnManProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    bool isStandalone() const { return wrapperType == wrapperType_Standalone; }

    juce::AudioProcessorValueTreeState apvts;
    PitchCorrector pc;

    // UI-facing info
    std::atomic<float> peak { 0.0f };
    std::atomic<bool> feedbackMuted { false };
    double getSampleRateSafe() const { return currentRate.load(); }

    // non-parameter state shared with the UI
    juce::String animMode;   // "full" | "lite" | "off"

    // standalone only: secondary output for Discord / VB-Cable / BlackHole
    std::atomic<MonoFifo*> discordFifo { nullptr };

    // standalone watchdog: counts audio blocks so the app can tell when the sound card stopped calling us
    std::atomic<uint32_t> blocksProcessed { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    std::atomic<double> currentRate { 48000.0 };
    std::vector<float> mono;
    double loudMs = 0;
    void syncParams();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DamnManProcessor)
};
