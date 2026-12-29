// Sardine Choir
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout SardineProcessor::layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    const ChoirParams d;
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "voices", 1 }, "Singers", 2, ChoirEngine::kMaxVoices, d.voices));
    auto percent = [&l] (const char* id, const char* name, float def)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 100.0f, 0.1f),
                                                      def * 100.0f, AudioParameterFloatAttributes().withLabel ("%")));
    };
    percent ("pitch", "Pitch Spread", d.pitch);
    percent ("timing", "Timing Spread", d.timing);
    percent ("character", "Voice Difference", d.character);
    percent ("vibrato", "Vibrato", d.vibrato);
    percent ("consonants", "Consonants", d.consonants);
    percent ("width", "Width", d.width);
    percent ("room", "Room", d.room);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "octaves", 1 }, "Octaves", StringArray { "Unison", "+ Low", "+ High", "+ Both" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "lead", 1 }, "Lead Level", NormalisableRange<float> (-40.0f, 6.0f, 0.1f), -9.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    // since 0.3.0. "Unison" is first, so projects saved with older versions sound the same
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode", StringArray { "Unison", "Shout", "Harmony" }, 0));
    percent ("grit", "Shout Grit", d.grit);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", StringArray { "Major", "Minor" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "source", 1 }, "Harmony Source", StringArray { "Key", "MIDI" }, 0));   // since 0.4.0
    const char* names[] = { "Octave Up", "Fifth Up", "Third Up", "Third Down", "Octave Down" };
    const int singers[] = { 0, 0, 2, 2, 0 };
    const float pans[] = { 0, 35, -45, 45, 0 };
    for (int i = 0; i < ChoirEngine::kParts; ++i)
    {
        const String n (i + 1), name (names[i]);
        l.add (std::make_unique<AudioParameterInt> (ParameterID { "singers" + n, 1 }, name + " Singers", 0, ChoirEngine::kPartSingers, singers[i]));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "level" + n, 1 }, name + " Level", NormalisableRange<float> (-30.0f, 6.0f, 0.1f), -6.0f,
                                                      AudioParameterFloatAttributes().withLabel ("dB")));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pan" + n, 1 }, name + " Pan", NormalisableRange<float> (-100.0f, 100.0f, 1.0f), pans[i]));
    }
    // since 0.5.0
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "engine", 1 }, "Engine", StringArray { "AI", "Live" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "singertype", 1 }, "AI Voices", StringArray { "Men", "Mixed", "Women" }, 0));
    return l;
}

SardineProcessor::SardineProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", layout()) {}

bool SardineProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono || in == stereo) && (out == stereo || (out == mono && in == mono));
}

ChoirParams SardineProcessor::currentParams() const
{
    ChoirParams p;
    p.voices = (int) value ("voices");
    p.pitch = value ("pitch") / 100; p.timing = value ("timing") / 100; p.character = value ("character") / 100;
    p.vibrato = value ("vibrato") / 100; p.consonants = value ("consonants") / 100;
    p.width = value ("width") / 100; p.room = value ("room") / 100;
    p.octaves = (int) value ("octaves");
    p.lead = juce::Decibels::decibelsToGain (value ("lead"), -39.9f);
    p.mode = (ChoirMode) (int) value ("mode");
    p.grit = value ("grit") / 100;
    p.key = (int) value ("key"); p.minorKey = value ("scale") > 0.5f; p.midi = value ("source") > 0.5f;
    for (int i = 0; i < ChoirEngine::kParts; ++i)
    {
        static const juce::String ids[3][ChoirEngine::kParts] = { { "singers1", "singers2", "singers3", "singers4", "singers5" },
            { "level1", "level2", "level3", "level4", "level5" }, { "pan1", "pan2", "pan3", "pan4", "pan5" } };   // built once: no strings on the audio thread
        p.parts[(size_t) i] = { (int) value (ids[0][i]), juce::Decibels::decibelsToGain (value (ids[1][i])), value (ids[2][i]) / 100 };
    }
    if (useAi()) { p.octaves = 0; p.midi = false; }      // only the live singers can do these
    // bypass still runs through the engine's delay, so the track stays in time with the others
    if (value ("bypass") > 0.5f) { p.choir = 0; p.lead = 1; }
    return p;
}

AiStudio::Order SardineProcessor::currentOrder() const
{
    AiStudio::Order o; const auto p = currentParams();
    o.mode = (int) p.mode; o.singers = p.voices; o.key = p.key; o.minor = p.minorKey; o.pitch = p.pitch; o.timing = p.timing;
    for (size_t i = 0; i < o.parts.size(); ++i) o.parts[i] = p.parts[i].singers;
    o.type = (int) value ("singertype");
    return o;
}

void SardineProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    engine.clearNotes(); noteBits[0] = noteBits[1] = 0;
    engine.setParams (currentParams());
    crowd.prepare (sampleRate, engine.latencySamples()); wasAi = useAi();
    studio.prepare (sampleRate);
    work.setSize (2, std::max (samplesPerBlock, 512));
    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (value ("output")));
    setLatencySamples (engine.latencySamples());
}

void SardineProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn() || m.isNoteOff())
    {
        const int n = m.getNoteNumber(); const uint64_t bit = uint64_t { 1 } << (n & 63); auto& bits = noteBits[n >> 6];
        engine.setNote (n, m.isNoteOn());
        if (m.isNoteOn()) bits.fetch_or (bit); else bits.fetch_and (~bit);
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff()) { engine.clearNotes(); noteBits[0] = noteBits[1] = 0; }
}

void SardineProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), nIn = getMainBusNumInputChannels(), nOut = getMainBusNumOutputChannels();
    if (work.getNumSamples() == 0 || nIn < 1 || nOut < 1) return;
    const ChoirParams params = currentParams(); const bool ai = useAi();
    engine.setParams (params);
    if (ai != wasAi) { if (ai) crowd.reset(); else engine.reset(); wasAi = ai; }

    bool playing = false, known = false; juce::int64 songPos = 0;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            playing = pos->getIsPlaying();
            if (const auto t = pos->getTimeInSamples()) { known = true; songPos = *t; }
        }
    if (playing) hostTellsPosition = known;
    studio.record (buffer.getArrayOfReadPointers(), std::min (nIn, 2), total, playing, known, songPos);
    const AiStudio::Playing now (studio, (int) params.mode, isNonRealtime());
    std::array<ChoirEngine::Look, AiMixer::kMaxVoices> look {};
    if (ai) for (int i = 0; i < AiMixer::kMaxVoices; ++i) look[(size_t) i] = engine.look (i);

    outGain.setTargetValue (value ("bypass") > 0.5f ? 1.0f : juce::Decibels::decibelsToGain (value ("output")));

    float peak = 0;
    auto event = midi.begin();
    for (int start = 0, n = 0; start < total; start += n)
    {
        for (; event != midi.end() && (*event).samplePosition <= start; ++event) handleMidi ((*event).getMessage());
        // hosts may send more than they announced; a block is also cut where the next MIDI event sits
        n = std::min (work.getNumSamples(), total - start);
        if (event != midi.end()) n = std::min (n, (*event).samplePosition - start);
        for (int c = 0; c < 2; ++c) work.copyFrom (c, 0, buffer, std::min (c, nIn - 1), start, n);
        if (ai) crowd.process (work.getWritePointer (0), work.getWritePointer (1), n, now.take, playing && known, songPos + start, params, look);
        else engine.process (work.getWritePointer (0), work.getWritePointer (1), n);
        outGain.applyGain (work, n);
        if (nOut == 1) { buffer.copyFrom (0, start, work, 0, 0, n); buffer.addFrom (0, start, work, 1, 0, n); buffer.applyGain (0, start, n, 0.5f); }
        else for (int c = 0; c < 2; ++c) buffer.copyFrom (c, start, work, c, 0, n);
        peak = std::max (peak, work.getMagnitude (0, n));
    }
    for (; event != midi.end(); ++event) handleMidi ((*event).getMessage());
    midi.clear();
    if (peak > level.load()) level = peak;
}

void SardineProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.appendChild (studio.save(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}
void SardineProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto state = juce::ValueTree::fromXml (*xml);
    const auto ai = state.getChildWithName ("AI"); state.removeChild (ai, nullptr);
    // projects from before the AI singers keep the sound they were saved with
    if (! state.getChildWithProperty ("id", "engine").isValid())
    {
        juce::ValueTree live ("PARAM"); live.setProperty ("id", "engine", nullptr); live.setProperty ("value", 1.0f, nullptr);
        state.appendChild (live, nullptr);
    }
    apvts.replaceState (state);
    studio.restore (ai);
}

juce::AudioProcessorEditor* SardineProcessor::createEditor() { return new SardineEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SardineProcessor(); }
