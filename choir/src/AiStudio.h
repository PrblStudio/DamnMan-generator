// Sardine Choir — records the vocal, has the AI program sing it as a group, and keeps the result
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "AiMixer.h"

/** One recording and up to one finished group per mode (unison, shout, harmony).
    Files live in Documents/Sardine Choir, so a saved project finds them again. */
class AiStudio : private juce::Timer, private juce::Thread
{
public:
    enum class Rec { empty, armed, recording, ready };

    /** What is asked from the AI program. Changing any of it needs a new take. */
    struct Order
    {
        int mode = 0, singers = 10; std::array<int, ChoirEngine::kParts> parts {}; int key = 0; bool minor = false;
        float pitch = 0.45f, timing = 0.45f; int type = 0;      // type: 0 men, 1 mixed, 2 women
        juce::var toVar() const;
        static Order from (const juce::var&);
        bool covers (const Order& wanted) const;                // fewer singers can be played from the same take
    };

    AiStudio();
    ~AiStudio() override;

    void prepare (double sampleRate);

    // audio thread
    void record (const float* const* in, int channels, int n, bool playing, bool positionKnown, juce::int64 songPos);
    struct Playing      // holds the take still while a block is mixed
    {
        Playing (AiStudio& s, int mode, bool wait);
        ~Playing();
        const AiTake* take = nullptr;
    private:
        AiStudio& studio; bool locked = false;
    };

    // message thread
    void arm();
    void stopRecording();
    void generate (const Order&);
    void cancel();
    Rec recState() const { return rec.load(); }
    double recSeconds() const { return recLength.load() / std::max (1.0, fs.load()); }
    bool working() const { return job != nullptr; }
    bool installed() const;
    bool hasTake (int mode) const { return slots[(size_t) mode].folder != juce::File(); }
    const Order& takeOrder (int mode) const { return slots[(size_t) mode].order; }
    float progress = 0; juce::String stage, error;       // while working, or why it stopped
    double secondsLeft = -1, singingSince = -1;

    juce::ValueTree save() const;
    void restore (const juce::ValueTree&);

    static juce::File home();       // where Install-AI puts the program

private:
    struct Slot { juce::File folder; Order order; std::unique_ptr<const AiTake> take; };
    void timerCallback() override;
    void run() override;                 // reads finished singers from disk
    void finishRecording();
    void keepOldRecording();
    void load (int mode, const juce::File& folder, const Order&);
    void setTake (int mode, std::unique_ptr<const AiTake>);

    std::atomic<double> fs { 0 };
    std::vector<float> tape; std::atomic<Rec> rec { Rec::empty }; std::atomic<juce::int64> recStart { 0 }; std::atomic<int> recLength { 0 };
    juce::SpinLock tapeLock, takeLock;

    juce::File recording; juce::int64 start = 0; double rate = 0; int samples = 0;       // the finished recording, at the rate it was made
    std::array<Slot, 3> slots;
    std::unique_ptr<juce::ChildProcess> job; juce::File jobFolder; Order jobOrder; juce::uint32 quietSince = 0;
    struct Request { int mode; juce::File folder; juce::int64 start; double rate, wanted; };
    std::vector<Request> requests; juce::CriticalSection requestLock;
    JUCE_DECLARE_WEAK_REFERENCEABLE (AiStudio)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AiStudio)
};
