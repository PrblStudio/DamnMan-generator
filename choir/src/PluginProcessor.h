// Sardine Choir
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "AiStudio.h"

class SardineProcessor : public juce::AudioProcessor
{
public:
    SardineProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.clearNotes(); engine.reset(); crowd.reset(); noteBits[0] = noteBits[1] = 0; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    float value (juce::StringRef id) const { return apvts.getRawParameterValue (id)->load(); }
    ChoirParams currentParams() const;      // also used to draw the singers
    bool useAi() const { return value ("engine") < 0.5f; }
    AiStudio::Order currentOrder() const;   // what the AI would be asked to sing with the settings of now

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<uint64_t> noteBits[2] {};       // MIDI notes held right now, for the display
    std::atomic<float> level { 0.0f };          // output peak for the picture
    AiStudio studio;
    std::atomic<bool> hostTellsPosition { true };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void handleMidi (const juce::MidiMessage&);
    ChoirEngine engine; AiMixer crowd; bool wasAi = false;
    juce::AudioBuffer<float> work;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outGain;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SardineProcessor)
};
