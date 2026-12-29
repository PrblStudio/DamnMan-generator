// Sardine Choir
// SPDX-License-Identifier: AGPL-3.0-only
#include "AiStudio.h"

namespace
{
    constexpr double kLongest = 300;       // seconds in one recording
    juce::String zh (const char* s) { return juce::String::fromUTF8 (s); }
    const char* const kModes[] = { "choir", "shout", "harmony" };
    const char* const kTypes[] = { "men", "mixed", "women" };
    // Not in Documents: Windows' controlled folder access lets the host write there, but not the AI program.
    juce::File library() { return AiStudio::home().getChildFile ("recordings"); }
    juce::File python()
    {
       #if JUCE_WINDOWS
        return AiStudio::home().getChildFile ("env/Scripts/python.exe");
       #else
        return AiStudio::home().getChildFile ("env/bin/python");
       #endif
    }
}

juce::File AiStudio::home()
{
    const auto own = juce::SystemStats::getEnvironmentVariable ("SARDINE_HOME", {});
    if (own.isNotEmpty()) return juce::File (own);
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("SardineChoir");
   #else
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("SardineChoir");
   #endif
}
bool AiStudio::installed() const { return python().exists() && home().getChildFile ("app/sardine_ai.py").existsAsFile() && home().getChildFile ("models/bigvgan/bigvgan_generator.pt").existsAsFile(); }

// ------------------------------------------------------------------ the order
juce::var AiStudio::Order::toVar() const
{
    auto* o = new juce::DynamicObject; juce::Array<juce::var> p; for (int n : parts) p.add (n);
    o->setProperty ("mode", kModes[mode]); o->setProperty ("singers", singers); o->setProperty ("parts", p);
    o->setProperty ("key", key); o->setProperty ("minor", minor); o->setProperty ("pitch", pitch); o->setProperty ("timing", timing);
    o->setProperty ("voices", kTypes[type]);
    return juce::var (o);
}
AiStudio::Order AiStudio::Order::from (const juce::var& v)
{
    Order o;
    for (int i = 0; i < 3; ++i) { if (v["mode"].toString() == kModes[i]) o.mode = i; if (v["voices"].toString() == kTypes[i]) o.type = i; }
    o.singers = v["singers"]; o.key = v["key"]; o.minor = v["minor"]; o.pitch = v["pitch"]; o.timing = v["timing"];
    if (const auto* p = v["parts"].getArray()) for (int i = 0; i < std::min (p->size(), (int) o.parts.size()); ++i) o.parts[(size_t) i] = p->getReference (i);
    return o;
}
bool AiStudio::Order::covers (const Order& w) const
{
    if (mode != w.mode || type != w.type || std::abs (timing - w.timing) > 0.005f || (mode != 1 && std::abs (pitch - w.pitch) > 0.005f)) return false;
    if (mode != 2) return singers >= w.singers;
    for (size_t i = 0; i < parts.size(); ++i) if (parts[i] < w.parts[i]) return false;
    return key == w.key && minor == w.minor;
}

// ------------------------------------------------------------------ life
AiStudio::AiStudio() : juce::Thread ("Sardine takes") {}
AiStudio::~AiStudio()
{
    stopTimer(); cancel(); stopThread (10000);
}

void AiStudio::prepare (double sampleRate)
{
    if (juce::approximatelyEqual (fs.load(), sampleRate)) return;
    if (rec == Rec::armed || rec == Rec::recording) { const juce::SpinLock::ScopedLockType sl (tapeLock); rec = Rec::empty; }
    fs = sampleRate; if (rate > 0) recLength = (int) (samples * fs / rate);
    for (int m = 0; m < 3; ++m) if (hasTake (m)) load (m, slots[(size_t) m].folder, slots[(size_t) m].order);      // again, at the new rate
}

// ------------------------------------------------------------------ recording
void AiStudio::arm()
{
    if (fs <= 0 || working()) return;
    { const juce::SpinLock::ScopedLockType sl (tapeLock); rec = Rec::empty; }
    tape.assign ((size_t) (fs * kLongest), 0.0f);      // the audio thread leaves the tape alone while the state is empty
    recLength = 0; error.clear();
    { const juce::SpinLock::ScopedLockType sl (tapeLock); rec = Rec::armed; }
    startTimerHz (8);
}

void AiStudio::record (const float* const* in, int channels, int n, bool playing, bool known, juce::int64 pos)
{
    const auto state = rec.load();
    if (state != Rec::armed && state != Rec::recording) return;
    const juce::SpinLock::ScopedTryLockType sl (tapeLock);
    if (! sl.isLocked() || (rec != Rec::armed && rec != Rec::recording)) return;
    if (! playing || ! known)
    {
        if (rec == Rec::recording) rec = Rec::ready;
        return;
    }
    if (rec == Rec::armed) { recStart = pos; rec = Rec::recording; }
    const auto at = pos - recStart.load();
    if (at + n > (juce::int64) tape.size()) { rec = Rec::ready; return; }
    if (at + n <= 0) return;                           // jumped to before the beginning
    for (int i = (int) std::max<juce::int64> (0, -at); i < n; ++i)
    {
        float s = 0; for (int c = 0; c < channels; ++c) s += in[c][i];
        tape[(size_t) (at + i)] = std::isfinite (s) ? s / (float) channels : 0.0f;
    }
    recLength = std::max (recLength.load(), (int) (at + n));
}

void AiStudio::stopRecording()
{
    { const juce::SpinLock::ScopedLockType sl (tapeLock); rec = rec == Rec::recording ? Rec::ready : Rec::empty; }
    if (rec == Rec::empty) keepOldRecording(); else finishRecording();
}

void AiStudio::keepOldRecording()
{
    tape = {}; recLength = rate > 0 ? (int) (samples * fs / rate) : 0;
    rec = recording.existsAsFile() ? Rec::ready : Rec::empty;
}

void AiStudio::finishRecording()
{
    if (rec != Rec::ready || tape.empty()) return;
    const int n = recLength; float peak = 0; for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (tape[(size_t) i]));
    if (n < fs * 0.3 || peak < 0.003f)
    {
        keepOldRecording();
        error = zh ("沒有收到聲音。請確認這一軌有人聲，再收一次");
        return;
    }
    const auto folder = library().getChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S")).getNonexistentSibling();
    const auto file = folder.getChildFile ("input.wav");
    bool ok = folder.createDirectory().wasOk();
    if (ok)
    {
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream(); ok = false;
        if (out != nullptr)
            if (auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (fs).withNumChannels (1).withBitsPerSample (24)))
            {
                float* one[] = { tape.data() }; juce::AudioBuffer<float> b (one, 1, n);
                for (int i = 0; i < n; ++i) tape[(size_t) i] = juce::jlimit (-1.0f, 1.0f, tape[(size_t) i]);
                ok = writer->writeFromAudioSampleBuffer (b, 0, n);
            }
    }
    tape = {};
    if (! ok) { rec = Rec::empty; error = zh ("沒辦法寫入檔案：") + library().getFullPathName(); return; }
    recording = file; start = recStart; rate = fs; samples = n;
    for (int m = 0; m < 3; ++m) { slots[(size_t) m].folder = juce::File(); setTake (m, nullptr); }     // they belong to the old recording
}

// ------------------------------------------------------------------ generating
void AiStudio::generate (const Order& order)
{
    if (working() || rec != Rec::ready || ! recording.existsAsFile()) return;
    error.clear();
    if (! installed()) { error = zh ("AI 還沒安裝。請執行 Install-AI.bat"); return; }
    // by the recording's name, not next to it: 0.5.0 kept recordings in Documents
    jobFolder = library().getChildFile (recording.getParentDirectory().getFileName()).getChildFile (juce::String (kModes[order.mode]) + juce::Time::getCurrentTime().formatted (" %H-%M-%S")).getNonexistentSibling();
    if (! jobFolder.createDirectory()) { error = zh ("沒辦法寫入檔案：") + library().getFullPathName(); return; }
    auto v = order.toVar(); auto* o = v.getDynamicObject();
    o->setProperty ("input", recording.getFullPathName()); o->setProperty ("out", jobFolder.getFullPathName()); o->setProperty ("rate", juce::roundToInt (rate));
    o->setProperty ("seed", juce::Random::getSystemRandom().nextInt (9999) + 1);
    const auto file = jobFolder.getChildFile ("job.json");
    file.replaceWithText (juce::JSON::toString (v));
    jobOrder = order; progress = 0; stage = zh ("啟動"); secondsLeft = -1; quietSince = 0;
    job = std::make_unique<juce::ChildProcess>();
    if (! job->start (juce::StringArray { python().getFullPathName(), home().getChildFile ("app/sardine_ai.py").getFullPathName(), file.getFullPathName() }, 0))
    {
        job.reset(); error = zh ("AI 程式打不開。請重新執行 Install-AI.bat"); return;
    }
    startTimerHz (8);
}

void AiStudio::cancel()
{
    if (! working()) return;
    jobFolder.getChildFile ("cancel").create();       // the program looks for it between two phrases and leaves by itself
    job.reset(); error = zh ("已取消"); progress = 0;
}

void AiStudio::timerCallback()
{
    if (rec == Rec::ready && ! tape.empty()) finishRecording();
    if (! working()) { if (rec != Rec::armed && rec != Rec::recording) stopTimer(); return; }

    const auto p = juce::JSON::parse (jobFolder.getChildFile ("progress.json"));
    if (p.isObject())
    {
        const auto word = p["stage"].toString(); const double done = p["done"], total = p["total"], sec = p["seconds"];
        if (p.hasProperty ("error")) { error = p["error"].toString(); job.reset(); progress = 0; return; }
        if (p.hasProperty ("finished"))
        {
            job.reset(); progress = 1; load (jobOrder.mode, jobFolder, jobOrder); return;
        }
        stage = word;
        // singing takes nearly all of the time; the rest is loading before and rendering after
        const double part = total > 0 ? done / total : 0;
        if (word == zh ("唱歌"))
        {
            if (done < 0.5) singingSince = sec;
            secondsLeft = done > 0.5 && singingSince >= 0 ? (sec - singingSince) / done * (total - done) * 1.1 : -1;
            progress = (float) (0.10 + 0.80 * part);
        }
        else if (word == zh ("錄音")) { progress = (float) (0.90 + 0.10 * part); secondsLeft = -1; }
        else progress = std::max (progress, 0.03f);
    }
    if (! job->isRunning())      // gone without a word: give the last file a moment to appear
    {
        if (quietSince == 0) quietSince = juce::Time::getMillisecondCounter();
        else if (juce::Time::getMillisecondCounter() - quietSince > 2000) 
        {
            const auto code = job->getExitCode(); job.reset(); progress = 0;
            error = code == 3 ? zh ("AI 沒辦法寫入檔案，可能被 Windows 安全性擋下") : zh ("AI 程式意外停止（代碼 ") + juce::String (code) + zh ("）。請再試一次");
        }
    }
}

// ------------------------------------------------------------------ takes
AiStudio::Playing::Playing (AiStudio& s, int mode, bool wait) : studio (s)
{
    if (wait) { s.takeLock.enter(); locked = true; } else locked = s.takeLock.tryEnter();
    if (locked) take = s.slots[(size_t) mode].take.get();
}
AiStudio::Playing::~Playing() { if (locked) studio.takeLock.exit(); }

void AiStudio::setTake (int mode, std::unique_ptr<const AiTake> t)
{
    { const juce::SpinLock::ScopedLockType sl (takeLock); std::swap (slots[(size_t) mode].take, t); }
}      // the old one is freed here, outside the lock

void AiStudio::load (int mode, const juce::File& folder, const Order& order)
{
    slots[(size_t) mode].folder = folder; slots[(size_t) mode].order = order;
    if (fs <= 0) return;       // prepare() asks again
    { const juce::ScopedLock sl (requestLock); requests.push_back ({ mode, folder, start, rate, fs }); }
    if (! isThreadRunning()) startThread(); else notify();
}

void AiStudio::run()
{
    while (! threadShouldExit())
    {
        Request q;
        {
            const juce::ScopedLock sl (requestLock);
            if (requests.empty()) q.mode = -1; else { q = requests.front(); requests.erase (requests.begin()); }
        }
        if (q.mode < 0) { if (! wait (-1)) {} continue; }
        auto take = std::make_unique<AiTake>(); take->start = (int64_t) std::llround ((double) q.start * q.wanted / q.rate);
        const auto result = juce::JSON::parse (q.folder.getChildFile ("result.json")); juce::FlacAudioFormat flac; bool ok = false;
        if (const auto* list = result["singers"].getArray())
            for (const auto& s : *list)
            {
                if (threadShouldExit()) return;
                const std::unique_ptr<juce::AudioFormatReader> r (flac.createReaderFor (q.folder.getChildFile (s["file"].toString()).createInputStream().release(), true));
                if (r == nullptr || (int) take->singers.size() == AiMixer::kMaxVoices) { ok = false; break; }
                const int n = (int) r->lengthInSamples; juce::AudioBuffer<float> b (1, n + 8); b.clear();
                r->read (&b, 0, n, 0, true, false); b.applyGain (2.0f);      // stored at half level
                AiTake::Singer singer; singer.part = s["part"];
                if (juce::approximatelyEqual (r->sampleRate, q.wanted)) singer.audio.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
                else
                {
                    const double ratio = r->sampleRate / q.wanted; singer.audio.resize ((size_t) std::max (0, (int) ((n - 4) / ratio)));
                    juce::LagrangeInterpolator().process (ratio, b.getReadPointer (0), singer.audio.data(), (int) singer.audio.size());
                }
                take->singers.push_back (std::move (singer)); ok = true;
            }
        juce::MessageManager::callAsync ([self = juce::WeakReference<AiStudio> (this), q, ok, t = std::make_shared<std::unique_ptr<AiTake>> (std::move (take))]
        {
            if (self == nullptr || self->slots[(size_t) q.mode].folder != q.folder || ! juce::approximatelyEqual (self->fs.load(), q.wanted)) return;
            if (ok) self->setTake (q.mode, std::move (*t));
            else { self->slots[(size_t) q.mode].folder = juce::File(); self->error = zh ("找不到之前生成的檔案，請再按一次「生成」"); }
        });
    }
}

// ------------------------------------------------------------------ project file
juce::ValueTree AiStudio::save() const
{
    juce::ValueTree t ("AI");
    if (! recording.existsAsFile()) return t;
    t.setProperty ("recording", recording.getFullPathName(), nullptr); t.setProperty ("start", start, nullptr);
    t.setProperty ("rate", rate, nullptr); t.setProperty ("samples", samples, nullptr);
    for (int m = 0; m < 3; ++m)
        if (hasTake (m))
        {
            t.setProperty ("take" + juce::String (m), slots[(size_t) m].folder.getFullPathName(), nullptr);
            t.setProperty ("order" + juce::String (m), juce::JSON::toString (slots[(size_t) m].order.toVar(), true), nullptr);
        }
    return t;
}

void AiStudio::restore (const juce::ValueTree& t)
{
    const auto path = t["recording"].toString();
    for (int m = 0; m < 3; ++m) { slots[(size_t) m].folder = juce::File(); setTake (m, nullptr); }
    recording = juce::File(); rec = Rec::empty; if (error.isNotEmpty()) error.clear();
    if (! juce::File::isAbsolutePath (path)) return;
    recording = juce::File (path); start = (juce::int64) t["start"]; rate = std::max (1.0, (double) t["rate"]); samples = t["samples"];
    recLength = fs > 0 ? (int) (samples * fs / rate) : samples; rec = recording.existsAsFile() ? Rec::ready : Rec::empty;
    for (int m = 0; m < 3; ++m)
    {
        const auto folder = t["take" + juce::String (m)].toString();
        if (juce::File::isAbsolutePath (folder)) load (m, juce::File (folder), Order::from (juce::JSON::parse (t["order" + juce::String (m)].toString())));
    }
}
