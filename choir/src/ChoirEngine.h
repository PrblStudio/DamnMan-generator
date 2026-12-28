// Sardine Choir — one vocal track in, a group of singers out
// SPDX-License-Identifier: AGPL-3.0-only
//
// How it works
//   1. Analysis: YIN pitch tracking on a decimated signal, then one "mark" per glottal period
//      (a fixed 5 ms grid where the voice has no pitch: breaths, s, t, k ...).
//   2. Every singer re-sings the same marks with TD-PSOLA. The spacing of the grains sets the pitch and
//      the playback speed inside a grain sets the formants, so the two are independent.
//   3. Every singer has its own tuning, drift, vibrato, timing, formants, tone, breath, distance and position,
//      and sings each syllable slightly differently.
// The ideas of mirrored voice pairs, fresh variation on each onset and separate breath noise per singer come from
// studying PitchLab (github.com/NicolasGoeddel/PitchLab). No code was taken from it.
//
// Mono analysis, stereo output. No allocation in process(). No JUCE dependency, so it can be tested alone.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

enum class ChoirMode { choir, shout, harmony };

struct HarmonyPart { int singers = 0; float level = 0.5f, pan = 0; };   // pan -1 .. 1

struct ChoirParams
{
    ChoirMode mode   = ChoirMode::choir;
    int   voices     = 12;      // 2 .. 32
    float pitch      = 0.45f;   // 0 .. 1  tuning differences and drift
    float timing     = 0.45f;   // 0 .. 1  early / late entries
    float character  = 0.5f;    // 0 .. 1  formant and tone differences
    float vibrato    = 0.35f;   // 0 .. 1
    float width      = 0.8f;    // 0 .. 1
    float room       = 0.25f;   // 0 .. 1  distance and reverb
    float consonants = 0.45f;   // 0 .. 1  how many of the singers pronounce s / t / k fully
    float lead       = 0.35f;   // linear gain of the untouched input
    float choir      = 1.0f;    // linear gain of the singers
    int   octaves    = 0;       // choir only: 0 unison, 1 + octave below, 2 + octave above, 3 both
    float grit       = 0.25f;   // shout only: 0 .. 1  drive and rasp
    int   key        = 0;       // harmony only: 0 = C .. 11 = B
    bool  minorKey   = false;
    bool  midi       = false;   // harmony only: the parts sing the held MIDI notes instead
    std::array<HarmonyPart, 5> parts {};   // octave above, fifth above, third above, third below, octave below
};

class ChoirEngine
{
public:
    static constexpr int kMaxVoices = 32, kParts = 5, kPartSingers = 6;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        int bits = 14; while ((1 << bits) < (int) (fs * 0.6)) ++bits;
        inMask = (1 << bits) - 1;
        for (auto* b : { &inL, &inR, &in, &low }) b->assign ((size_t) inMask + 1, 0.0f);
        int vb = 11; while ((1 << vb) < (int) (fs * 0.08)) ++vb;
        outMask = (1 << vb) - 1;
        for (auto& v : voice) v.ring.assign ((size_t) outMask + 1, 0.0f);

        D = std::max (1, (int) std::lround (fs / 12000.0));
        fsd = fs / D;
        W = (int) std::lround (fsd * 0.025);
        tauMin = std::max (2, (int) std::floor (fsd / kFMax));
        tauMax = (int) std::ceil (fsd / kFMin);
        anaLen = W + tauMax + 4;
        hopD = std::max (1, (int) std::lround (fsd * 0.005));
        hop = hopD * D;
        dec.assign ((size_t) anaLen, 0.0f);
        cmnd.assign ((size_t) tauMax + 2, 1.0f);
        frame.assign ((size_t) anaLen, 0.0f);
        lp1.design (4500.0, 0.5412, fs); lp2.design (4500.0, 1.3066, fs);

        tu = fs * 0.005;
        hMax = fs * 0.021;
        latency = (int) std::lround (fs * kLatencySec) + kChunk;
        for (int i = 0; i <= kWin; ++i) window[(size_t) i] = (float) (0.5 + 0.5 * std::cos (kPi * i / kWin));
        reverb.prepare (fs); limiter.prepare (fs);
        slowUp = 1 - (float) std::exp (-1 / (0.004 * fs)); slowDown = 1 - (float) std::exp (-1 / (0.09 * fs));
        raspStep = (float) (75.0 / fs); raspK = 1 - (float) std::exp (-2 * kPi * 160 / fs); presK = 1 - (float) std::exp (-2 * kPi * 1800 / fs);
        seedVoices();
        reset();
    }

    void reset()
    {
        for (auto* b : { &inL, &inR, &in, &low, &dec }) std::fill (b->begin(), b->end(), 0.0f);
        outL.fill (0); outR.fill (0); lp1.clear(); lp2.clear(); reverb.clear(); limiter.clear();
        w = 0; chunkPos = 0; decCount = 0; decPos = 0; hopCount = 0;
        chords.fill ({}); nChords = 0; storeChord();
        frames.fill ({}); nFrames = 0; raw[0] = raw[1] = {};
        marks.fill ({}); nMarks = 1;               // mark 0 sits at time 0, unvoiced
        marks[0].pos = 0; marks[0].T = tu;
        silentFor = 0; phrase = 0; first = true;
        for (auto& v : voice)
        {
            std::fill (v.ring.begin(), v.ring.end(), 0.0f);
            v.next = 0; v.prevS = tu; v.gain = 0; v.delay = 0; v.lastMark = 0; v.phrase = -1; v.voicedTime = 0; v.lp = 0; v.active = false;
            v.noteDetune = v.noteFormant = 0; v.noteLevel = 1; v.unvoicedTime = 1; v.env = v.pulse = v.n1 = v.n2 = v.n3 = 0; v.airGate = 0; v.sounding = false; v.period = 0;
            v.degree = -1000; v.interval = 0; v.gate = -1; v.fresh = true; v.slowEnv = v.rasp = v.raspTo = v.raspPos = v.pres = v.drv = 0;
        }
        infoMidi = 0; infoVoiced = false;
    }

    int latencySamples() const { return latency + limiter.look; }
    /** Held MIDI notes, from now on. Call between process() calls to place a change inside a block. */
    void setNote (int note, bool on)
    {
        if (note < 0 || note > 127) return;
        held[(size_t) note] = on; storeChord();
    }
    void clearNotes() { held.fill (false); storeChord(); }

    void setParams (const ChoirParams& p) { prm = p; prm.voices = std::clamp (p.voices, 1, kMaxVoices); }

    // for the UI
    struct Look { bool on; float pan, depth; int part; };    // part: -1 unison, else index into ChoirParams::parts
    Look look (int v) const
    {
        const auto& s = voice[(size_t) v]; const Role ro = roleOf (v);
        const int o = octaveOf (v);
        return { ro.level > 0, ro.pan, s.depth, prm.mode == ChoirMode::harmony ? ro.part : o > 0 ? 0 : o < 0 ? 4 : -1 };
    }
    float infoMidi = 0; bool infoVoiced = false;

    /** In-place stereo processing. L and R may hold the same mono signal. Independent of the host's block size. */
    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float l = std::isfinite (L[i]) ? L[i] : 0.0f, r = std::isfinite (R[i]) ? R[i] : 0.0f;
            push (l, r);
            L[i] = outL[(size_t) chunkPos]; R[i] = outR[(size_t) chunkPos];
            if (++chunkPos == kChunk) { chunkPos = 0; render(); }
        }
    }

private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kFMin = 65.0, kFMax = 1100.0, kLatencySec = 0.140;
    static constexpr int kChunk = 64, kWin = 2048, kFrames = 256, kMarks = 2048, kMatch = 160;

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void clear() { z1 = z2 = 0; }
        void design (double fc, double q, double sr)
        {
            const double o = 2 * kPi * fc / sr, c = std::cos (o), al = std::sin (o) / (2 * q), a0 = 1 + al;
            b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0; clear();
        }
        double run (double x) { const double o = b0 * x + z1; z1 = b1 * x - a1 * o + z2 + 1e-20; z2 = b2 * x - a2 * o; return o; }
    };

    struct Rng   // small deterministic generator: a bounce always sounds the same
    {
        uint32_t s = 1;
        float uni() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) / 16777216.0f; }
        float bi() { return uni() * 2 - 1; }
        float tri() { return uni() - uni(); }        // -1..1, mostly near 0
    };

    struct Frame { double midi = 0; bool voiced = false; float db = -120; };
    struct Mark  { double pos = 0, T = 0, midi = 0; bool voiced = false; };

    struct Voice
    {
        Rng rng;
        // fixed personality
        float detune = 0, formant = 0, tilt = 0, pan = 0, depth = 0, late = 0, flat = 0, vibRate = 5, vibDepth = 0, consonant = 0;
        float breath = 0;
        double r1 = 0, r2 = 0, r3 = 0, p1 = 0, p2 = 0, p3 = 0, vibPhase = 0;
        // running state
        std::vector<float> ring;
        double next = 0, prevS = 0, delay = 0, delayTarget = 0, voicedTime = 0;
        float scoop = 0, gain = 0, lp = 0;
        float noteDetune = 0, noteFormant = 0, noteLevel = 1;   // redrawn on every sung syllable
        double unvoicedTime = 1; float env = 0, pulse = 0, n1 = 0, n2 = 0, n3 = 0; float airGate = 0; bool sounding = false; double period = 0; Rng airRng;
        int degree = -1000; double interval = 0, src = 0; bool fresh = true;     // harmony note; shout read position
        float gate = -1, panNow = 0, slowEnv = 0, rasp = 0, raspTo = 0, raspPos = 0, pres = 0, drv = 0;
        int64_t lastMark = 0; int phrase = -1; bool active = false;
    };

    /** Small 8-line feedback delay network with input diffusion: a plain, dense hall. */
    struct Reverb
    {
        std::array<std::vector<float>, 8> line; std::array<int, 8> pos {}; std::array<float, 8> damp {}, fb {};
        std::array<std::vector<float>, 4> ap; std::array<int, 4> apPos {};
        std::vector<float> pre; int prePos = 0; double fs = 48000; float dampK = 0.4f, t60 = -1;
        void prepare (double sr)
        {
            fs = sr;
            static const double ms[8] = { 31.3, 37.1, 41.9, 47.3, 53.9, 59.3, 67.1, 73.7 }, am[4] = { 4.7, 6.1, 9.7, 13.1 };
            for (size_t i = 0; i < 8; ++i) line[i].assign ((size_t) (sr * ms[i] / 1000) + 1, 0.0f);
            for (size_t i = 0; i < 4; ++i) ap[i].assign ((size_t) (sr * am[i] / 1000) + 1, 0.0f);
            pre.assign ((size_t) (sr * 0.018) + 1, 0.0f);
            dampK = (float) (1.0 - std::exp (-2 * kPi * 5200.0 / sr));
            t60 = -1; clear();
        }
        void clear()
        {
            for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
            for (auto& a : ap) std::fill (a.begin(), a.end(), 0.0f);
            std::fill (pre.begin(), pre.end(), 0.0f);
            pos.fill (0); apPos.fill (0); prePos = 0; damp.fill (0);
        }
        void setTime (float t)
        {
            if (std::abs (t - t60) < 1e-3f) return;
            t60 = t; for (size_t i = 0; i < 8; ++i) fb[i] = (float) std::pow (10.0, -3.0 * (double) line[i].size() / fs / t);
        }
        void run (float x, float& l, float& r)
        {
            std::swap (x, pre[(size_t) prePos]); if (++prePos == (int) pre.size()) prePos = 0;
            for (size_t i = 0; i < 4; ++i)
            {
                float& z = ap[i][(size_t) apPos[i]]; const float o = z - 0.62f * x; z = x + 0.62f * o; x = o;
                if (++apPos[i] == (int) ap[i].size()) apPos[i] = 0;
            }
            float y[8], sum = 0;
            for (size_t i = 0; i < 8; ++i) { damp[i] += dampK * (line[i][(size_t) pos[i]] - damp[i]) + 1e-20f; y[i] = damp[i]; sum += y[i]; }
            sum *= 0.25f;
            for (size_t i = 0; i < 8; ++i)
            {
                line[i][(size_t) pos[i]] = (y[i] - sum) * fb[i] + ((i & 2) ? -x : x) * 0.35f;
                if (++pos[i] == (int) line[i].size()) pos[i] = 0;
            }
            l = y[0] - y[2] + y[4] - y[6]; r = y[1] - y[3] + y[5] - y[7];
        }
    };

    /** Many voices can peak well above one voice, so the sum is held under -1 dBFS. The gain moves ahead of the peak, over
        1.5 ms, so nothing is clipped. Peaks that are already in the untouched lead pass, which keeps bypass exact. */
    struct Limiter
    {
        static constexpr float kCeil = 0.891f; static constexpr int kMax = 512;
        int look = 72, pos = 0; float rel = 0, held = 1; double sum = 0;
        std::array<float, kMax> dl {}, dr {}, need {}, soft {};
        void prepare (double sr) { look = std::clamp ((int) std::lround (sr * 0.0015), 8, kMax); rel = 1 - (float) std::exp (-1 / (0.08 * sr)); clear(); }
        void clear() { dl.fill (0); dr.fill (0); need.fill (1); soft.fill (1); held = 1; sum = look; pos = 0; }
        void run (float& l, float& r, float lead)
        {
            const float pk = std::max (std::abs (l), std::abs (r)), top = std::max (kCeil, lead);
            const auto p = (size_t) pos;
            need[p] = pk > top ? top / pk : 1.0f;
            const float low = *std::min_element (need.begin(), need.begin() + look);
            held = std::min (low, held + (1 - held) * rel);
            if (held > 0.99999f) held = std::min (low, 1.0f);
            sum += (double) held - soft[p]; soft[p] = held;
            std::swap (l, dl[p]); std::swap (r, dr[p]);
            if (++pos == look) { pos = 0; sum = 0; for (int i = 0; i < look; ++i) sum += soft[(size_t) i]; }
            const float g = (float) (sum / look); l *= g; r *= g;
        }
    };

    // ---------------------------------------------------------------- set-up
    void seedVoices()
    {
        for (int i = 0; i < kMaxVoices; ++i)
        {
            auto& v = voice[(size_t) i];
            v.rng.s = 0x9E3779B9u * (uint32_t) (i + 1) ^ 0x5bd1e995u;
            v.airRng.s = v.rng.s ^ 0xA5A55A5Au;
            for (int k = 0; k < 8; ++k) v.rng.uni();
            // golden-ratio sequences spread any number of singers evenly without moving the ones already there
            // left and right come in pairs at a similar distance, so neither side ends up nearer
            const int pair = i / 2;
            const double g1 = std::fmod (0.8 + pair * 0.7548776662, 1.0), g2 = std::fmod (0.15 + pair * 0.5698402910 + (i & 1) * 0.08, 1.0);
            v.pan = (float) std::pow (g1, 0.6) * ((i & 1) ? 1.0f : -1.0f);   // more singers towards the sides
            v.depth = (float) g2;
            v.detune = v.rng.tri();
            v.tilt = v.rng.bi();
            // the second singer of a pair mirrors the first, so the group as a whole is neither sharp nor flat, bright nor dark
            const double gp = std::fmod (0.35 + pair * 0.6180339887, 1.0);
            v.formant = (float) (2 * gp - 1);
            if (i & 1) { const auto& m = voice[(size_t) (i - 1)]; v.formant = -m.formant; v.detune = -m.detune; v.tilt = -m.tilt; }
            v.breath = 0.35f + 0.65f * std::clamp (0.5f - 0.35f * v.tilt + 0.3f * v.rng.bi(), 0.0f, 1.0f);   // darker voices are airier
            v.late = v.rng.tri();
            v.flat = 0.35f + 0.5f * v.rng.uni();
            v.vibRate = 4.7f + 1.5f * v.rng.uni();
            v.vibDepth = 0.35f + 0.65f * v.rng.uni();
            v.consonant = (float) std::fmod (0.1 + i * 0.4142135624, 1.0);
            v.r1 = 0.11 + 0.12 * v.rng.uni(); v.r2 = 0.31 + 0.3 * v.rng.uni(); v.r3 = 0.07 + 0.1 * v.rng.uni();
            v.p1 = v.rng.uni(); v.p2 = v.rng.uni(); v.p3 = v.rng.uni(); v.vibPhase = v.rng.uni();
        }
    }
    int octaveOf (int v) const
    {
        if (prm.mode != ChoirMode::choir) return 0;
        if (v % 3 == 1 && (prm.octaves & 1)) return -12;
        if (v % 3 == 2 && (prm.octaves & 2)) return 12;
        return 0;
    }

    static constexpr int kChords = 256;
    struct Chord { int64_t from = 0; std::array<int, 16> notes {}; int count = 0; };      // high to low
    void storeChord()
    {
        if (chords[(size_t) (nChords & (kChords - 1))].from != w) ++nChords;      // several notes at one moment are one chord
        auto& c = chords[(size_t) (nChords & (kChords - 1))]; c.from = w; c.count = 0;
        for (int n = 127; n >= 0 && c.count < 16; --n) if (held[(size_t) n]) c.notes[(size_t) c.count++] = n;
    }
    /** The note for a part at an input time, or -1. Parts without singers are skipped, so no note is lost to them. */
    int chordNote (int part, double t) const
    {
        int slot = 0; for (int i = 0; i < part; ++i) if (prm.parts[(size_t) i].singers > 0) ++slot;
        for (int64_t i = nChords; i >= 0 && i > nChords - kChords; --i)
        {
            const auto& c = chords[(size_t) (i & (kChords - 1))];
            if ((double) c.from <= t) return slot < c.count ? c.notes[(size_t) slot] : -1;
        }
        return -1;
    }

    struct Role { int part; float level, pan; };
    /** What singer v does in the current mode. Level 0 means the singer is silent. */
    Role roleOf (int v) const
    {
        const auto& s = voice[(size_t) v];
        const float back = std::pow (10.0f, -(1.0f + 5.0f * prm.room) * s.depth / 20.0f);
        if (prm.mode == ChoirMode::harmony)
        {
            const int part = v / kPartSingers;
            if (part >= kParts) return { 0, 0, 0 };
            const auto& h = prm.parts[(size_t) part];
            if (v % kPartSingers >= h.singers) return { part, 0, 0 };
            // a lone singer stands exactly where the part is placed, several spread around it
            const float pan = std::clamp (h.pan + (h.singers > 1 ? s.pan * prm.width * 0.45f : 0.0f), -1.0f, 1.0f);
            return { part, back * h.level / std::sqrt ((float) h.singers), pan };
        }
        const int o = octaveOf (v);
        return { -1, v < prm.voices ? back * (o > 0 ? 0.56f : o < 0 ? 0.89f : 1.0f) : 0.0f, s.pan * prm.width };
    }

    /** Semitones from the sung note to the same singer's harmony note, staying inside the key. */
    int harmonyInterval (Voice& v, int part, double midi) const
    {
        if (part == 0) return 12;
        if (part == 4) return -12;
        static constexpr int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[7] = { 0, 2, 3, 5, 7, 8, 10 };
        const int* deg = prm.minorKey ? mnr : maj;
        auto note = [&] (int d) { const int o = (int) std::floor (d / 7.0); return prm.key + 12 * o + deg[d - 7 * o]; };   // d counts scale steps
        int best = 0; double bd = 1e9; const int from = 7 * (int) std::floor ((midi - prm.key) / 12.0) - 1;
        for (int d = from; d <= from + 9; ++d)
        {
            // the note being held gets a head start, so vibrato does not make the harmony flip
            const double e = std::abs (note (d) - midi) - (d == v.degree ? 0.35 : 0.0);
            if (e < bd) { bd = e; best = d; }
        }
        v.degree = best;
        return note (best + (part == 1 ? 4 : part == 2 ? 2 : -2)) - note (best);
    }

    // ---------------------------------------------------------------- analysis
    void push (float l, float r)
    {
        const auto i = (size_t) (w & inMask); const float m = 0.5f * (l + r);
        inL[i] = l; inR[i] = r; in[i] = m;
        const double y = lp2.run (lp1.run (m)); low[i] = (float) y;
        ++w;
        if (++decCount >= D)
        {
            decCount = 0; dec[(size_t) decPos] = (float) y; if (++decPos == anaLen) decPos = 0;
            if (++hopCount >= hopD) { hopCount = 0; analyse(); }
        }
    }

    // frame k describes the signal around this sample position
    double frameTime (int64_t k) const { return (double) ((k + 1) * hop) - 0.5 * anaLen * D; }
    const Frame& frameAt (double t) const
    {
        const double c = (t + 0.5 * anaLen * D) / hop - 1.0;
        const int64_t k = std::clamp<int64_t> ((int64_t) std::llround (c), std::max<int64_t> (0, nFrames - kFrames + 1), std::max<int64_t> (0, nFrames - 1));
        return frames[(size_t) (k & (kFrames - 1))];
    }

    void analyse()
    {
        for (int i = 0, p = decPos; i < anaLen; ++i) { frame[(size_t) i] = dec[(size_t) p]; if (++p == anaLen) p = 0; }
        Frame f; double e = 0;
        const int c0 = (anaLen - W) / 2;
        for (int i = 0; i < W; ++i) e += (double) frame[(size_t) (c0 + i)] * frame[(size_t) (c0 + i)];
        f.db = (float) (10 * std::log10 (e / W + 1e-12));
        if (f.db > -62.0f)
        {
            double run = 0; cmnd[0] = 1;
            for (int t = 1; t <= tauMax; ++t)
            {
                const float* a = frame.data() + (anaLen - W - t) / 2; const float* b = a + t; float s = 0;
                for (int j = 0; j < W; ++j) { const float d = a[j] - b[j]; s += d * d; }
                run += s; cmnd[(size_t) t] = run > 0 ? (float) (s * (float) t / run) : 1.0f;
            }
            const bool was = raw[1].voiced; int tau = -1;
            for (int t = tauMin; t < tauMax; ++t)
                if (cmnd[(size_t) t] < 0.15f) { while (t + 1 < tauMax && cmnd[(size_t) t + 1] < cmnd[(size_t) t]) ++t; tau = t; break; }
            if (was)      // keep following the same period through breathy or creaky moments
            {
                const double pt = fsd / hz (raw[1].midi); int best = -1;
                for (int t = std::max (tauMin, (int) (pt * 0.84)); t <= std::min (tauMax - 1, (int) (pt * 1.19) + 1); ++t)
                    if (best < 0 || cmnd[(size_t) t] < cmnd[(size_t) best]) best = t;
                if (best > 0 && cmnd[(size_t) best] < 0.38f && (tau < 0 || cmnd[(size_t) best] < cmnd[(size_t) tau])) tau = best;
            }
            if (tau > 0)
            {
                const double a = cmnd[(size_t) tau - 1], b = cmnd[(size_t) tau], c = cmnd[(size_t) tau + 1], den = a - 2 * b + c;
                const double tr = tau + (den > 1e-9 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0);
                f.voiced = true; f.midi = 69 + 12 * std::log2 (fs / refine (tr * D) / 440.0);
            }
        }
        // median of three: removes single-frame octave slips and voicing flicker, costs one hop of look-ahead
        Frame mid = raw[1];
        if (raw[0].voiced && f.voiced)
        {
            const double a = raw[0].midi, b = f.midi;
            if (! mid.voiced && std::abs (a - b) < 2) { mid.voiced = true; mid.midi = 0.5 * (a + b); }
            else if (mid.voiced) mid.midi = std::max (std::min (a, b), std::min (std::max (a, b), mid.midi));
        }
        else if (! raw[0].voiced && ! f.voiced) mid.voiced = false;
        raw[0] = raw[1]; raw[1] = f;
        if (first) { first = false; return; }       // frame k is published when k + 1 has been seen
        frames[(size_t) (nFrames & (kFrames - 1))] = mid; ++nFrames;
        if (mid.voiced) infoMidi = (float) mid.midi;
        infoVoiced = mid.voiced;
        placeMarks();
    }

    /** Period at the full sample rate; the decimated one is several cents off for high notes. */
    double refine (double guess) const
    {
        const int g = (int) std::lround (guess), r = std::max (1, D), half = W * D / 2, step = std::max (1, D / 2);
        const int64_t c = w - anaLen * D / 2 - g / 2; double e[3] = { 0, 0, 0 }, best = 1e30, prev = 0, before = 0; int at = g;
        for (int t = g - r - 1; t <= g + r + 1; ++t)
        {
            double s = 0; for (int k = -half; k < half; k += step) { const double d = lowAt (c + k) - lowAt (c + k + t); s += d * d; }
            if (t > g - r && prev < best && prev <= s && prev <= before) { best = prev; at = t - 1; e[0] = before; e[1] = prev; e[2] = s; }
            before = prev; prev = s;
        }
        if (best > 1e29) return guess;
        const double den = e[0] - 2 * e[1] + e[2];
        return at + (den > 1e-12 ? std::clamp (0.5 * (e[0] - e[2]) / den, -0.5, 0.5) : 0.0);
    }

    static double hz (double midi) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }

    void placeMarks()
    {
        const double lastKnown = frameTime (nFrames - 1);
        for (;;)
        {
            const Mark& m = marks[(size_t) ((nMarks - 1) & (kMarks - 1))];
            if (m.pos + 1.25 * fs / kFMin > lastKnown) return;
            Mark n; const Frame& f = frameAt (m.pos + m.T);
            n.voiced = f.voiced; n.midi = f.midi; n.T = f.voiced ? fs / hz (f.midi) : tu;
            if (! f.voiced) n.pos = m.pos + (m.voiced ? 0.5 * (m.T + tu) : tu);
            else if (! m.voiced) n.pos = strongest (m.pos + 0.4 * n.T, m.pos + 1.4 * n.T, n.T);
            else n.pos = align (m.pos, m.pos + n.T, n.T);
            marks[(size_t) (nMarks & (kMarks - 1))] = n; ++nMarks;
        }
    }
    float lowAt (int64_t i) const { return low[(size_t) (i & inMask)]; }
    /** First mark of a voiced stretch: the loudest spot in one period, so the window edges fall where it is quiet. */
    double strongest (double from, double to, double T) const
    {
        const int half = std::max (1, (int) (T * 0.12)), step = std::max (1, half / 6); double best = -1, at = from;
        for (int64_t c = (int64_t) from; c <= (int64_t) to; c += step)
        {
            double e = 0; for (int k = -half; k <= half; k += step) { const float x = lowAt (c + k); e += (double) x * x; }
            if (e > best) { best = e; at = (double) c; }
        }
        return at;
    }
    /** Next mark: where the waveform looks most like the previous period. */
    double align (double prev, double guess, double T) const
    {
        const int64_t p = (int64_t) std::llround (prev), g = (int64_t) std::llround (guess);
        const int r = std::max (2, (int) (T * 0.13)), half = (int) (T * 0.5), step = std::max (1, half / 40);
        auto score = [&] (int d)
        {
            double xy = 0, yy = 1e-9, xx = 1e-9;
            for (int k = -half; k <= half; k += step) { const double x = lowAt (p + k), y = lowAt (g + d + k); xy += x * y; yy += y * y; xx += x * x; }
            const double u = (double) d / r; return xy / std::sqrt (xx * yy) - 0.05 * u * u;
        };
        double best = -1e9; int bd = 0;
        for (int d = -r; d <= r; ++d) { const double s = score (d); if (s > best) { best = s; bd = d; } }
        // keep the fraction of a sample: rounding every period would slowly slide the marks and bend the pitch
        const double a = score (bd - 1), c = score (bd + 1), den = a - 2 * best + c;
        const double frac = den < -1e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        return prev + (double) (g + bd - p) + frac;
    }

    // ---------------------------------------------------------------- synthesis
    float readIn (double pos) const
    {
        const double fl = std::floor (pos); const auto i = (int64_t) fl; const float f = (float) (pos - fl);
        const float a = in[(size_t) ((i - 1) & inMask)], b = in[(size_t) (i & inMask)], c = in[(size_t) ((i + 1) & inMask)], d = in[(size_t) ((i + 2) & inMask)];
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2 * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    void addGrain (Voice& v, double centre, double src, double rate, double hl, double hr, float g) const
    {
        const auto a = (int64_t) std::ceil (centre - hl), b = (int64_t) std::floor (centre + hr);
        const double kl = kWin / hl, kr = kWin / hr;
        for (int64_t n = std::max (a, outTime); n <= b; ++n)
        {
            const double d = (double) n - centre;
            const float win = window[(size_t) std::min ((double) kWin, d < 0 ? -d * kl : d * kr)];
            v.ring[(size_t) (n & outMask)] += g * win * readIn (src + d * rate);
        }
    }

    /** The melody without the lead singer's own wobble: average of the same note around time t. */
    double steadyMidi (double t, double midi) const
    {
        double sum = 0; int n = 0; const int span = 15;      // +-75 ms
        for (int dir = -1; dir <= 1; dir += 2)
            for (int k = dir < 0 ? 0 : 1; k <= span; ++k)
            {
                const double tt = t + dir * k * (double) hop;
                if (tt > frameTime (nFrames - 1)) break;
                const Frame& f = frameAt (tt);
                if (! f.voiced || std::abs (f.midi - midi) > 1.2) break;
                sum += f.midi; ++n;
            }
        return n > 0 ? sum / n : midi;
    }

    void newPhrase (Voice& v, double early, double late)
    {
        if (v.phrase == phrase) return;      // after a pause: a slightly different reaction time and attack
        v.phrase = phrase;
        const float x = 0.55f * v.late + 0.75f * v.rng.tri();
        v.delayTarget = (x < 0 ? x * early : x * late) * fs;
        v.scoop = v.rng.bi() - 0.35f;
        v.noteFormant = v.rng.bi(); v.noteLevel = std::pow (10.0f, 2.0f * v.rng.bi() * prm.character / 20.0f);
    }

    /** Shouts: pitch tracking cannot be trusted, so every singer is a resampled take (bigger or smaller body, which moves
        pitch and formants together) kept in time by WSOLA: each grain is taken where it best continues the last one. */
    void shoutVoice (int index, double until)
    {
        auto& v = voice[(size_t) index];
        const double S = 0.015 * fs, reach = 0.0075 * fs;
        while (v.next < until)
        {
            newPhrase (v, 0.030, 0.170);
            const double tSec = v.next / fs;
            const double aim = std::clamp (v.delayTarget * prm.timing + prm.timing * 0.022 * fs * std::sin (2 * kPi * (v.r2 * tSec + v.p3)), -0.030 * fs, 0.180 * fs);
            v.delay += std::clamp (aim - v.delay, -S * (silentFor > 0 ? 0.6 : 0.06), S * (silentFor > 0 ? 0.6 : 0.06));
            const double bend = 0.35 * std::sin (2 * kPi * (v.r1 * 3 * tSec + v.p1));
            const double rate = std::pow (2.0, prm.character * (v.formant * 3.6 + 0.8 * v.noteFormant + bend) / 12.0);
            const double ts = v.next - latency - v.delay;
            double at = ts;
            if (! v.fresh)
            {
                const double len = S * rate; const int step = std::max (1, (int) (fs / 8000.0)), pts = std::min (kMatch, (int) (len / step));
                std::array<float, kMatch> want; const auto p0 = (int64_t) v.src, q0 = (int64_t) (ts - len);
                float power = 0;
                for (int k = 0; k < pts; ++k) { const float y = lowAt (p0 + k * step); want[(size_t) k] = y; power += y * y; }
                auto score = [&] (int d)
                {
                    float xy = 0, yy = 1e-9f;
                    for (int k = 0; k < pts; ++k) { const float y = lowAt (q0 + d + k * step); xy += want[(size_t) k] * y; yy += y * y; }
                    return xy / std::sqrt (yy);
                };
                // the search signal stops at 4.5 kHz, so a coarse pass cannot step over the best match
                const int r = (int) reach, coarse = std::max (1, (int) (fs / 12000.0)); int bd = 0; float best = -1e9f;
                if (power > 1e-8f)      // nothing to line up in silence
                for (int d = -r; d <= r; d += coarse) { const float q = score (d); if (q > best) { best = q; bd = d; } }
                if (power > 1e-8f) for (int d = bd - coarse + 1, e = bd + coarse; d < e; ++d) { const float q = score (d); if (q > best) { best = q; bd = d; } }
                if (power > 1e-8f) at = ts + bd + (v.src - std::floor (v.src)) - ((ts - len) - std::floor (ts - len));
            }
            addGrain (v, v.next, at, rate, S, S, v.noteLevel);
            v.fresh = false; v.src = at; v.prevS = S; v.next += S; v.sounding = infoVoiced; v.period = 0;
        }
    }

    void singVoice (int index, double until)
    {
        auto& v = voice[(size_t) index];
        const int part = prm.mode == ChoirMode::harmony ? index / kPartSingers : -1;
        const bool midiPart = part >= 0 && prm.midi;
        const int oct = part < 0 ? octaveOf (index) : midiPart ? 0 : part == 0 ? 12 : part == 4 ? -12 : 0;
        const double formantBase = std::pow (2.0, (v.formant * 4.2 * prm.character + (oct < 0 ? -1.6 : oct > 0 ? 1.4 : 0.0)) / 12.0);
        // consonants: the first few singers keep them, the rest hold back, so 16 "s" do not turn into a wash
        const float cut = std::clamp ((prm.consonants * 1.15f - v.consonant) * 6.0f + 0.5f, 0.0f, 1.0f);
        const float consGain = 0.12f + 0.88f * cut;

        while (v.next < until)
        {
            const double tSec = v.next / fs;
            newPhrase (v, 0.030, 0.075);
            const double aim = std::clamp (v.delayTarget * prm.timing + prm.timing * 0.005 * fs * std::sin (2 * kPi * (v.r3 * tSec + v.p3)), -0.030 * fs, 0.080 * fs);
            const double slew = v.prevS * (v.voicedTime > 0 ? 0.04 : 0.5);
            v.delay += std::clamp (aim - v.delay, -slew, slew);

            const double ts = v.next - latency - v.delay;
            const Mark& m = pick (v, ts);
            // a chord often starts a few milliseconds after the word: allow for loose playing
            const int note = midiPart ? chordNote (part, ts + 0.010 * fs) : -1;
            const float open = ! midiPart || note >= 0 ? 1.0f : 0.0f;
            if (v.gate < 0) v.gate = open;      // just started: no fade
            v.gate += (open - v.gate) * (1.0f - (float) std::exp (-v.prevS / ((open > 0 ? 0.008 : 0.040) * fs)));
            double S, rate, hl, hr; float g = 1;
            if (m.voiced && v.unvoicedTime > 0.045)      // a new syllable: nobody repeats the last one exactly
            {
                v.noteDetune = v.rng.tri(); v.noteFormant = v.rng.bi(); v.noteLevel = std::pow (10.0f, 1.5f * v.rng.bi() * prm.character / 20.0f);
                if (std::abs (v.scoop) < 1e-9f) v.scoop = 0.6f * (v.rng.bi() - 0.35f);
            }
            const double formant = formantBase * (1 + 0.012 * v.noteFormant * prm.character);
            if (m.voiced)
            {
                v.unvoicedTime = 0;
                v.voicedTime += v.prevS / fs;
                const double steady = steadyMidi (m.pos, m.midi);
                double midi = m.midi + (steady - m.midi) * v.flat * std::min (1.0f, 0.4f + prm.character);
                const double drift = 0.6 * std::sin (2 * kPi * (v.r1 * tSec + v.p1)) + 0.4 * std::sin (2 * kPi * (v.r2 * tSec + v.p2));
                double cents = prm.pitch * (v.detune * 34.0 + v.noteDetune * 12.0 + drift * 16.0 + v.scoop * 45.0 * std::exp (-v.voicedTime / 0.09));
                v.vibPhase += v.vibRate * (1 + 0.06 * drift) * v.prevS / fs; v.vibPhase -= std::floor (v.vibPhase);
                const double ramp = std::clamp ((v.voicedTime - 0.18) / 0.45, 0.0, 1.0);
                cents += prm.vibrato * v.vibDepth * 60.0 * ramp * std::sin (2 * kPi * v.vibPhase);
                if (part >= 0)
                {
                    const double to = ! midiPart ? harmonyInterval (v, part, steady) : note >= 0 ? note - steady : v.interval;
                    if (v.voicedTime < 0.02) v.interval = to;
                    v.interval += (to - v.interval) * (1 - std::exp (-v.prevS / (0.022 * fs)));
                    midi += v.interval;
                }
                else midi += oct;
                S = fs / hz (midi + cents / 100.0);
                v.period = S;
                rate = formant; g = v.noteLevel;
                // one source period on each side; never longer than the grain spacing, so windows always sum to one
                const double H = m.T / rate;
                if (S < 0.75 * H) { hl = hr = H; g *= (float) std::sqrt (S / H); }
                else              { hl = std::min (v.prevS, H); hr = std::min (S, H); }
            }
            else
            {
                v.unvoicedTime += v.prevS / fs;
                if (v.unvoicedTime > 0.045 && v.voicedTime > 0) { v.voicedTime = 0; v.scoop = 0; }
                S = tu * (1.0 + 0.25 * v.rng.bi());
                rate = 1 + (formant - 1) * 0.5;
                hl = v.prevS; hr = S; g = consGain;
            }
            hl = std::clamp (hl, 4.0, hMax); hr = std::clamp (hr, 4.0, hMax);
            const double src = m.voiced ? m.pos : ts + 0.0015 * fs * v.rng.bi() * prm.timing * 2;
            addGrain (v, v.next, src, rate, hl, hr, g * v.gate);
            v.prevS = S; v.next += S; v.sounding = m.voiced;
        }
    }

    const Mark& pick (Voice& v, double ts) const
    {
        auto get = [this] (int64_t i) -> const Mark& { return marks[(size_t) (i & (kMarks - 1))]; };
        int64_t i = std::clamp (v.lastMark, std::max<int64_t> (0, nMarks - kMarks + 1), nMarks - 1);
        while (i + 1 < nMarks && std::abs (get (i + 1).pos - ts) <= std::abs (get (i).pos - ts)) ++i;
        while (i > 0 && i > nMarks - kMarks + 1 && std::abs (get (i - 1).pos - ts) < std::abs (get (i).pos - ts)) --i;
        v.lastMark = i; return get (i);
    }

    /** Shout tone: drive that follows the voice's own level, a throat rasp (uneven 50-110 Hz flutter) and upper-mid bite. */
    float roughen (Voice& v, float x) const
    {
        const float a = std::abs (x), g = prm.grit * (0.6f + 0.4f * v.breath);
        v.slowEnv += (a > v.slowEnv ? slowUp : slowDown) * (a - v.slowEnv) + 1e-20f;
        v.raspPos -= raspStep;
        if (v.raspPos <= 0) { v.raspPos = 0.5f + 0.7f * v.airRng.uni(); v.raspTo = v.airRng.uni(); }
        v.rasp += raspK * (v.raspTo - v.rasp);
        const float ref = v.slowEnv * 1.6f + 1e-6f, drive = 1 + 3.5f * g;
        const float u = x / ref * drive, du = u - v.drv;
        // the average of tanh between two samples instead of its value at one: far less of the harsh aliasing
        auto lnCosh = [] (float q) { const float m = std::abs (q); return m + std::log1p (std::exp (-2 * m)) - 0.69314718f; };
        const float shaped = std::abs (du) > 0.02f ? (lnCosh (u) - lnCosh (v.drv)) / du : std::tanh (0.5f * (u + v.drv));
        v.drv = u;
        float y = ref * shaped / std::pow (drive, 0.62f);
        y = (x + (y - x) * std::min (1.0f, g * 1.6f)) * (1 - 0.45f * g * v.rasp) * (1 + 0.2f * g);
        v.pres += presK * (y - v.pres);
        return y + (y - v.pres) * 0.45f * g;
    }

    void render()      // produces the next kChunk output samples
    {
        outTime = w;
        // a pause of 120 ms starts a new phrase
        if (nFrames > 0)
        {
            const Frame& f = frameAt ((double) w - latency + 0.035 * fs);
            if (f.voiced && f.db > -50) { if (silentFor > 0.12 * fs) ++phrase; silentFor = 0; } else silentFor += kChunk;
        }
        outL.fill (0); outR.fill (0);
        std::array<float, kChunk> send {};
        const double until = (double) (outTime + kChunk) + hMax;
        double power = 0; std::array<float, kMaxVoices> target {}; std::array<Role, kMaxVoices> roles {};
        for (int i = 0; i < kMaxVoices; ++i)
        {
            roles[(size_t) i] = roleOf (i);
            const float t = roles[(size_t) i].level; target[(size_t) i] = t; power += (double) t * t;
        }
        // harmony parts are set against the lead one by one, so adding a part must not turn the others down
        const float norm = prm.mode == ChoirMode::harmony ? 1.0f : power > 0 ? (float) (1.0 / std::sqrt (power)) : 0.0f, kg = 1.0f - (float) std::exp (-(double) kChunk / (0.04 * fs));
        // lead and singers share the level of one voice, so turning either up does not push the track into the red
        double total = (double) prm.lead * prm.lead;
        total += prm.mode == ChoirMode::harmony ? power * prm.choir * prm.choir : power > 0 ? (double) prm.choir * prm.choir : 0.0;
        const float share = prm.choir > 0 && total > 1 ? (float) (1.0 / std::sqrt (total)) : 1.0f;
        const bool shout = prm.mode == ChoirMode::shout;
        const float sendAmt = 0.10f + 0.35f * prm.room;
        for (int i = 0; i < kMaxVoices; ++i)
        {
            auto& v = voice[(size_t) i];
            const float want = target[(size_t) i] * norm * prm.choir * share;
            if (want <= 0 && v.gain < 1e-4f)
            {
                if (v.active) { v.active = false; v.gain = 0; std::fill (v.ring.begin(), v.ring.end(), 0.0f); }
                continue;
            }
            if (! v.active) { v.active = true; v.next = (double) outTime + 1; v.prevS = tu; v.lastMark = nMarks - 1; v.voicedTime = 0; v.phrase = -1; v.fresh = true; v.gate = -1; v.panNow = roles[(size_t) i].pan; }
            if (shout) shoutVoice (i, until); else { v.fresh = true; singVoice (i, until); }
            const float g0 = v.gain; v.gain += (want - v.gain) * kg; const float dg = (v.gain - g0) / kChunk;
            if (want > 0) v.panNow += (roles[(size_t) i].pan - v.panNow) * kg;
            const float a = (float) ((v.panNow + 1) * kPi / 4), gl = std::cos (a) * 1.41421356f, gr = std::sin (a) * 1.41421356f;
            // tone: brighter or darker singers, and air absorption for the ones at the back
            const float shelf = std::pow (10.0f, (v.tilt * 4.0f * prm.character - v.depth * (1.5f + 6.0f * prm.room)) / 20.0f);
            const float k = 1.0f - (float) std::exp (-2 * kPi * 2600.0 / fs), sd = sendAmt * (0.4f + 0.6f * v.depth);
            // air: every singer breathes their own noise. Copies that share one breath give themselves away
            const float airScale = (float) std::sqrt (fs / 48000.0);
            const float air = prm.character * v.breath * 0.055f * (float) std::pow (prm.voices, -0.1), ke = 1.0f - (float) std::exp (-1.0 / (0.012 * fs));
            const float kh = 1.0f - (float) std::exp (-2 * kPi * 2200.0 / fs), kt = 1.0f - (float) std::exp (-2 * kPi * 6500.0 / fs), kv = v.sounding ? 1.0f : 0.0f;
            const float step = v.period > 1 ? (float) (1.0 / v.period) : 0.0f, kp = 1.0f - (float) std::exp (-1.0 / (0.010 * fs));
            for (int n = 0; n < kChunk; ++n)
            {
                float& cell = v.ring[(size_t) ((outTime + n) & outMask)]; float x = cell; cell = 0;
                v.env += ke * (x * x - v.env) + 1e-20f;
                v.airGate += kp * (kv - v.airGate);
                v.pulse += step; if (v.pulse >= 1) v.pulse -= 1;
                const float w0 = v.airRng.bi(); v.n1 += kh * (w0 - v.n1); v.n2 += kh * (w0 - v.n1 - v.n2); v.n3 += kt * (w0 - v.n1 - v.n2 - v.n3);
                const float puff = 0.55f + 0.9f * v.pulse * (1 - v.pulse) * 4 * 0.5f;       // louder while the vocal folds are open
                x += v.n3 * 1.9f * puff * air * v.airGate * std::sqrt (v.env) * airScale;
                if (shout) x = roughen (v, x);
                v.lp += k * (x - v.lp) + 1e-20f;
                const float y = (v.lp + (x - v.lp) * shelf) * (g0 + dg * (float) n);
                outL[(size_t) n] += y * gl; outR[(size_t) n] += y * gr; send[(size_t) n] += y * sd;
            }
        }
        reverb.setTime (shout ? 0.3f + 1.1f * prm.room : 0.7f + 2.3f * prm.room);      // shouts: a room, not a hall
        const float wet = 0.58f * std::sqrt (prm.room);      // a held note builds up to about the direct level at most
        for (int n = 0; n < kChunk; ++n)
        {
            float rl, rr; reverb.run (send[(size_t) n], rl, rr);
            const auto d = (size_t) ((outTime + n - latency) & inMask);
            leadGain += (prm.lead * share - leadGain) * 0.002f;
            const float dl = inL[d] * leadGain, dr = inR[d] * leadGain;
            float& l = outL[(size_t) n]; float& r = outR[(size_t) n];
            l += rl * wet + dl; r += rr * wet + dr;
            limiter.run (l, r, std::max (std::abs (dl), std::abs (dr)));
        }
    }

    ChoirParams prm;
    double fs = 48000, fsd = 12000, tu = 240, hMax = 1000;
    int D = 4, W = 300, tauMin = 10, tauMax = 185, anaLen = 489, hopD = 60, hop = 240, latency = 0;
    int64_t w = 0, outTime = 0, nFrames = 0, nMarks = 1; int inMask = 0, outMask = 0;
    int chunkPos = 0, decCount = 0, decPos = 0, hopCount = 0, phrase = 0; double silentFor = 0; bool first = true; float leadGain = 0.35f;
    std::vector<float> inL, inR, in, low, dec, frame, cmnd;
    std::array<Frame, kFrames> frames {}; Frame raw[2]; std::array<Mark, kMarks> marks {};
    std::array<float, kWin + 1> window {}; std::array<float, kChunk> outL {}, outR {};
    std::array<Voice, kMaxVoices> voice; std::array<bool, 128> held {}; std::array<Chord, kChords> chords {}; int64_t nChords = 0; Biquad lp1, lp2; Reverb reverb; Limiter limiter;
    float slowUp = 0, slowDown = 0, raspStep = 0, raspK = 0, presK = 0;
};
