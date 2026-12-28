// Sardine Choir — plays finished AI singers in time with the song and mixes them into a crowd
// SPDX-License-Identifier: AGPL-3.0-only
// No JUCE dependency and no allocation in process(). Same delay as ChoirEngine, so switching between the two never shifts the track.
#pragma once
#include "ChoirEngine.h"

/** What the AI made from one recording. Every singer is as long as the recording and starts at the same song position. */
struct AiTake
{
    struct Singer { std::vector<float> audio; int part = -1; };     // part: index into ChoirParams::parts, -1 in unison
    std::vector<Singer> singers;
    int64_t start = 0;      // song position of the first sample, in samples
};

class AiMixer
{
public:
    static constexpr int kMaxVoices = ChoirEngine::kMaxVoices, kFade = 256, kTaps = 5;

    void prepare (double sampleRate, int totalLatency)
    {
        fs = sampleRate;
        limiter.prepare (fs); reverb.prepare (fs);
        delay = totalLatency - limiter.look;
        dryL.assign ((size_t) delay, 0.0f); dryR = dryL;
        ChoirEngine places; places.prepare (8000.0);
        for (int i = 0; i < kMaxVoices; ++i)
        {
            const auto look = places.look (i); auto& v = voice[(size_t) i];
            v.depth = look.depth; v.tilt = look.tilt;
            // the first echoes from the walls are different for everyone: that is what places people in one room
            uint32_t s = 0x9E3779B9u * (uint32_t) (i + 7);
            auto uni = [&s] { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (double) (s >> 8) / 16777216.0; };
            for (auto& t : v.taps)
            {
                t.late = (int) ((0.004 + 0.031 * uni()) * fs);
                const double a = uni() * kPi / 2, g = (0.75 + 0.5 * uni()) * (uni() < 0.5 ? -1 : 1);
                t.l = (float) (std::cos (a) * g); t.r = (float) (std::sin (a) * g);
            }
        }
        reset();
    }

    void reset()
    {
        std::fill (dryL.begin(), dryL.end(), 0.0f); std::fill (dryR.begin(), dryR.end(), 0.0f);
        dryPos = 0; limiter.clear(); reverb.clear(); now = old = {}; last = nullptr; leadGain = -1;
        for (auto& v : voice) { v.gain = v.lp = 0; }
    }

    /** L and R hold the untouched track. songPos is the song position of the first sample; ignored when not playing.
        look[i] says where singer i stands and how loud, exactly as in the live mode. */
    void process (float* L, float* R, int n, const AiTake* take, bool playing, int64_t songPos, const ChoirParams& p, const std::array<ChoirEngine::Look, kMaxVoices>& look)
    {
        for (int i = 0; i < n; i += 64) block (L + i, R + i, std::min (64, n - i), take, playing, songPos + i, p, look);
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    struct Tap { int late = 0; float l = 0, r = 0; };
    struct Voice { float depth = 0, tilt = 0, gain = 0, pan = 0, lp = 0; std::array<Tap, kTaps> taps {}; };
    struct Reader { bool on = false; int64_t at = 0; int fade = 0; };     // fade counts up to kFade for the current one, down to 0 for the old one

    static float read (const std::vector<float>& a, int64_t i) { return i >= 0 && i < (int64_t) a.size() ? a[(size_t) i] : 0.0f; }

    void block (float* L, float* R, int n, const AiTake* take, bool playing, int64_t songPos, const ChoirParams& p, const std::array<ChoirEngine::Look, kMaxVoices>& look)
    {
        if (take != last) { last = take; now = old = {}; }      // the old audio is gone: only fade the new one in
        const bool want = playing && take != nullptr; const int64_t at = want ? songPos - delay - take->start : 0;
        if (want != now.on || (want && at != now.at))           // play, stop, loop or jump: a short crossfade instead of a click
        {
            if (now.on && now.fade > 0) old = now;
            now = { want, at, 0 };
        }

        std::array<float, 64> mixL {}, mixR {}, send {};
        // singer number in the picture: 0, 1, 2 ... in unison, part by part in harmony
        std::array<int, ChoirEngine::kParts> seen {}; double power = 0; int unison = 0;
        std::array<int, kMaxVoices> spot {}; const int count = take != nullptr ? std::min (kMaxVoices, (int) take->singers.size()) : 0;
        const bool harmony = p.mode == ChoirMode::harmony;
        for (int i = 0; i < count; ++i)
        {
            const int part = take->singers[(size_t) i].part;
            int v = -1;
            if (part < 0) v = harmony ? -1 : unison++;
            else if (harmony && part < ChoirEngine::kParts) { const int k = seen[(size_t) part]++; if (k < ChoirEngine::kPartSingers) v = part * ChoirEngine::kPartSingers + k; }
            if (v >= kMaxVoices) v = -1;
            spot[(size_t) i] = v;
            if (v >= 0) power += (double) look[(size_t) v].level * look[(size_t) v].level;
        }
        const float norm = harmony ? 1.0f : power > 0 ? (float) (1.0 / std::sqrt (power)) : 0.0f;
        double total = (double) p.lead * p.lead + (harmony ? power * p.choir * p.choir : power > 0 ? (double) p.choir * p.choir : 0.0);
        const float share = p.choir > 0 && total > 1 && count > 0 ? (float) (1.0 / std::sqrt (total)) : 1.0f;
        const float kg = 1.0f - (float) std::exp (-n / (0.04 * fs)), kLp = 1.0f - (float) std::exp (-2 * kPi * 2600.0 / fs);
        const float echo = 0.34f * std::sqrt (p.room);

        for (int i = 0; i < count; ++i)
        {
            auto& v = voice[(size_t) i]; const int s = spot[(size_t) i];
            const auto& a = take->singers[(size_t) i].audio;
            const float goal = s >= 0 ? look[(size_t) s].level * norm * p.choir * share : 0.0f;
            if (goal <= 0 && v.gain < 1e-4f) { v.gain = 0; continue; }
            const float g0 = v.gain, pan = s >= 0 ? look[(size_t) s].pan : v.pan;
            v.gain += (goal - v.gain) * kg; const float dg = (v.gain - g0) / (float) n;
            v.pan += (pan - v.pan) * (g0 <= 0 ? 1.0f : kg);
            if (! now.on && ! old.on) continue;
            const float angle = (float) ((v.pan + 1) * kPi / 4), gl = std::cos (angle) * 1.41421356f, gr = std::sin (angle) * 1.41421356f;
            const float shelf = std::pow (10.0f, -v.depth * (1.0f + 5.0f * p.room) / 20.0f), far = echo * (0.5f + 0.5f * v.depth);
            for (int k = 0; k < n; ++k)
            {
                const float fNow = now.on ? (float) std::min (kFade, now.fade + k) / kFade : 0.0f, fOld = old.on ? (float) std::max (0, old.fade - k) / kFade : 0.0f;
                auto sample = [&] (int64_t late) { return (fNow > 0 ? fNow * read (a, now.at + k - late) : 0.0f) + (fOld > 0 ? fOld * read (a, old.at + k - late) : 0.0f); };
                const float g = g0 + dg * (float) k, x = sample (0);
                v.lp += kLp * (x - v.lp) + 1e-20f;
                const float y = (v.lp + (x - v.lp) * shelf) * g;
                mixL[(size_t) k] += y * gl; mixR[(size_t) k] += y * gr; send[(size_t) k] += y * (0.55f + 0.45f * v.depth);
                if (far > 0.001f)
                    for (const auto& t : v.taps) { const float e = sample (t.late) * g * far; mixL[(size_t) k] += e * t.l; mixR[(size_t) k] += e * t.r; }
            }
        }
        now.at += n; now.fade = std::min (kFade, now.fade + n);
        if (old.on) { old.at += n; old.fade -= n; old.on = old.fade > 0; }

        reverb.setTime (p.mode == ChoirMode::shout ? 0.3f + 1.3f * p.room : 0.6f + 2.4f * p.room);
        const float wet = kWet * std::sqrt (p.room), lead = p.lead * share;
        if (leadGain < 0) leadGain = lead;
        for (int k = 0; k < n; ++k)
        {
            float rl, rr; reverb.run (send[(size_t) k], rl, rr);
            std::swap (L[k], dryL[(size_t) dryPos]); std::swap (R[k], dryR[(size_t) dryPos]); if (++dryPos == delay) dryPos = 0;
            leadGain += (lead - leadGain) * 0.002f;
            const float dl = L[k] * leadGain, dr = R[k] * leadGain;
            float l = dl + mixL[(size_t) k] + rl * wet, r = dr + mixR[(size_t) k] + rr * wet;
            limiter.run (l, r, std::max (std::abs (dl), std::abs (dr)));
            L[k] = l; R[k] = r;
        }
    }

    static constexpr float kWet = 0.30f;
    double fs = 48000; int delay = 1, dryPos = 0; float leadGain = -1;
    std::vector<float> dryL, dryR;
    std::array<Voice, kMaxVoices> voice; Reader now, old; const AiTake* last = nullptr;
    ChoirReverb reverb; ChoirLimiter limiter;
};
