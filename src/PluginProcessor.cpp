// DamnMan Generator
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

static const juce::StringArray kNotes { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

juce::AudioProcessorValueTreeState::ParameterLayout DamnManProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", kNotes, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", StringArray { "Major", "Minor" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "speed", 1 }, "Speed",
                                                  NormalisableRange<float> (0.0f, 200.0f, 1.0f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "enabled", 1 }, "Tune On", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "inGain", 1 }, "Input Gain",
                                                  NormalisableRange<float> (-12.0f, 24.0f, 1.0f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "monVol", 1 }, "Output Volume",
                                                  NormalisableRange<float> (0.0f, 100.0f, 1.0f), 80.0f,
                                                  AudioParameterFloatAttributes().withLabel ("%")));
    return l;
}

DamnManProcessor::DamnManProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    animMode = isStandalone() ? "full" : "lite";
}

bool DamnManProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const bool inOk = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo() || in.isDisabled();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk;
}

void DamnManProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    pc.prepare (sampleRate);
    mono.assign ((size_t) std::max (samplesPerBlock, 4096), 0.0f);
    loudMs = 0; feedbackMuted = false;
    // Plugins report a constant latency so the DAW can line the vocal up with the track.
    setLatencySamples (isStandalone() ? 0 : pc.nominalLatencySamples());
}

void DamnManProcessor::syncParams()
{
    pc.key = (int) apvts.getRawParameterValue ("key")->load();
    pc.minor = apvts.getRawParameterValue ("scale")->load() > 0.5f;
    pc.retuneMs = apvts.getRawParameterValue ("speed")->load();
    pc.enabled = apvts.getRawParameterValue ("enabled")->load() > 0.5f;
}

void DamnManProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nIn = getTotalNumInputChannels(), nOut = getTotalNumOutputChannels();
    blocksProcessed.fetch_add (1, std::memory_order_relaxed);
    if ((int) mono.size() < n) return;   // never allocate on the audio thread
    syncParams();

    // mono sum of the input (works on mono or stereo tracks)
    const float g = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("inGain")->load());
    std::fill (mono.begin(), mono.begin() + n, 0.0f);
    const int useIn = std::min (nIn, buffer.getNumChannels());
    if (useIn > 0)
    {
        const float scale = g / (float) useIn;
        for (int ch = 0; ch < useIn; ++ch)
        {
            const float* src = buffer.getReadPointer (ch);
            for (int i = 0; i < n; ++i) mono[(size_t) i] += src[i] * scale;
        }
    }
    // a driver reset can deliver garbage (NaN / inf); one bad sample would jam the tuner's filters for good
    for (int i = 0; i < n; ++i) if (! std::isfinite (mono[(size_t) i])) mono[(size_t) i] = 0.0f;
    float pk = 0;
    for (int i = 0; i < n; ++i) pk = std::max (pk, std::abs (mono[(size_t) i]));
    peak = std::max (peak.load(), pk);

    pc.process (mono.data(), n);

    // In a DAW the output stays at unity gain; the volume knob is a headphone level in the standalone app.
    float outGain = isStandalone() ? std::pow (apvts.getRawParameterValue ("monVol")->load() / 100.0f, 2.0f) : 1.0f;
    if (isStandalone())
    {
        // howl guard: sustained near-full-scale input means the headphones are feeding back into the mic
        const double ms = n * 1000.0 / currentRate.load();
        if (pk > 0.85f) loudMs += ms; else loudMs = std::max (0.0, loudMs - ms * 2);
        if (loudMs > 1200) feedbackMuted = true;
        if (feedbackMuted) outGain = 0;
        if (auto* f = discordFifo.load()) f->push (mono.data(), n);   // Discord copy is never muted
    }
    for (int ch = 0; ch < nOut; ++ch)
    {
        float* dst = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i) dst[i] = mono[(size_t) i] * outGain;
    }
}

juce::AudioProcessorEditor* DamnManProcessor::createEditor() { return new DamnManEditor (*this); }

void DamnManProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("anim", animMode, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void DamnManProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto vt = juce::ValueTree::fromXml (*xml);
            if (vt.hasProperty ("anim")) animMode = vt.getProperty ("anim").toString();
            apvts.replaceState (vt);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DamnManProcessor(); }
