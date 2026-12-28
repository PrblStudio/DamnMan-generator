// Self-test for the engine: exits non-zero on the first problem.
// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/ChoirEngine.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>

static void check (bool ok, const char* what, double value, double fs)
{
    std::printf ("%s  %-34s %10.4f  @ %.0f Hz\n", ok ? "ok  " : "FAIL", what, value, fs);
    if (! ok) std::exit (1);
}

/** Harmonics under one resonance at 700 Hz, a rough "ah". */
static std::vector<float> tone (double fs, double hz, double sec, double silence)
{
    std::vector<float> x ((size_t) (fs * (sec + silence)), 0.0f);
    for (int h = 1; h * hz < 5000; ++h)
    {
        const double q = (h * hz - 700) / 250, a = 0.12 / std::sqrt (1 + q * q);
        for (size_t i = 0; i < (size_t) (fs * sec); ++i) x[i] += (float) (a * std::cos (2 * 3.14159265358979 * h * hz * (double) i / fs));
    }
    return x;
}

struct Out { std::vector<float> L, R; int latency; };
static Out run (const std::vector<float>& x, double fs, const ChoirParams& p, int block)
{
    auto e = std::make_unique<ChoirEngine>(); e->prepare (fs); e->setParams (p);
    Out o { x, x, e->latencySamples() };
    for (size_t i = 0; i < x.size(); i += (size_t) block) e->process (&o.L[i], &o.R[i], (int) std::min (x.size() - i, (size_t) block));
    return o;
}

static double pitchOf (const std::vector<float>& x, size_t at, double fs, double guess)
{
    const int n = (int) (fs * 0.1); double best = -1; int bl = 1; std::vector<double> r;
    const int lo = (int) (fs / guess * 0.9), hi = (int) (fs / guess * 1.1) + 2;
    for (int l = lo; l <= hi; ++l) { double s = 0; for (int i = 0; i < n; ++i) s += (double) x[at + (size_t) i] * x[at + (size_t) (i + l)]; r.push_back (s); if (s > best) { best = s; bl = l; } }
    const auto k = (size_t) (bl - lo); double d = 0; if (k > 0 && k + 1 < r.size()) d = 0.5 * (r[k - 1] - r[k + 1]) / (r[k - 1] - 2 * r[k] + r[k + 1]);
    return fs / (bl + d);
}
static double rms (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return std::sqrt (s / (double) (b - a)); }

int main (int argc, char** argv)      // optional argument: test one sample rate only
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        if (argc > 1 && std::atof (argv[1]) != fs) continue;
        ChoirParams none; none.voices = 1; none.pitch = none.timing = none.character = none.vibrato = none.width = none.room = 0; none.lead = 0;
        for (double hz : { 82.0, 220.0, 740.0 })
        {
            const auto x = tone (fs, hz, 1.2, 0.0); const auto o = run (x, fs, none, 512);
            check (std::abs (1200 * std::log2 (pitchOf (o.L, (size_t) (fs * 0.8), fs, hz) / hz)) < 4, "one singer keeps the pitch (cents)", 1200 * std::log2 (pitchOf (o.L, (size_t) (fs * 0.8), fs, hz) / hz), fs);
        }
        ChoirParams full; full.voices = 32; full.octaves = 3; full.pitch = full.timing = full.character = full.vibrato = full.width = full.room = 1;
        const auto x = tone (fs, 220, 1.5, 6.0);
        const auto a = run (x, fs, full, 64), b = run (x, fs, full, 1000);
        double diff = 0, peak = 0; for (size_t i = 0; i < x.size(); ++i) { diff = std::max (diff, (double) std::abs (a.L[i] - b.L[i])); peak = std::max ({ peak, (double) std::abs (a.L[i]), (double) std::abs (a.R[i]) }); }
        check (diff == 0, "same result for any block size", diff, fs);
        const double in = rms (x, 0, (size_t) fs), out = rms (a.L, (size_t) (fs * 0.4), (size_t) (fs * 1.4));
        check (std::isfinite (peak) && out / in > 0.4 && out / in < 2.5, "level stays close to the input", out / in, fs);
        check (rms (a.L, (size_t) (fs * 6.9), (size_t) (fs * 7.4)) < 1e-4, "goes quiet after the tail", rms (a.L, (size_t) (fs * 6.9), (size_t) (fs * 7.4)), fs);

        ChoirParams dry; dry.choir = 0; dry.room = 0; dry.lead = 1;
        const auto d = run (x, fs, dry, 256); double e = 0;
        for (size_t i = (size_t) fs; i < (size_t) (fs * 1.4); ++i) e = std::max (e, (double) std::abs (d.L[i] - x[i - (size_t) d.latency]));
        check (e < 1e-3, "lead is exactly latency samples late", e, fs);

        // a loud, finished vocal: the group stays under -1 dBFS, and the lead alone is still left untouched
        auto hot = x; float top = 0; for (float v : hot) top = std::max (top, std::abs (v));
        for (float& v : hot) v *= 0.98f / top;
        const auto quietEnough = [&] (ChoirMode mode)
        {
            ChoirParams p = full; p.mode = mode; p.lead = 1; for (auto& h : p.parts) h = { 6, 1.0f, 0.0f };
            const auto o = run (hot, fs, p, 256); double m = 0;
            for (size_t i = 0; i < hot.size(); ++i) m = std::max ({ m, (double) std::abs (o.L[i]), (double) std::abs (o.R[i]) });
            // peaks of the lead itself may pass, so the limit here is the input's own peak
            check (m <= 0.985, "a loud vocal does not clip", m, fs);
        };
        for (auto mode : { ChoirMode::choir, ChoirMode::shout, ChoirMode::harmony }) quietEnough (mode);
        const auto hd = run (hot, fs, dry, 256); e = 0;
        for (size_t i = (size_t) fs; i < (size_t) (fs * 1.4); ++i) e = std::max (e, (double) std::abs (hd.L[i] - hot[i - (size_t) hd.latency]));
        check (e < 1e-3, "a loud lead alone is not limited", e, fs);

        ChoirParams group; group.voices = 32; group.pitch = 0.6f; group.vibrato = 0; group.lead = 0; group.room = 0;
        const auto c = run (x, fs, group, 512); double mid = 0; int m = 0;
        for (double t = 0.6; t < 1.4; t += 0.1) { mid += 1200 * std::log2 (pitchOf (c.L, (size_t) (fs * t), fs, 220) / 220); ++m; }
        check (std::abs (mid / m) < 7, "the group is in tune (cents)", mid / m, fs);

        // sung A3 in C major: fifth above = E4, third above = C4, third below = F3
        const int semis[5] = { 12, 7, 3, -4, -12 };
        for (size_t i = 0; i < 5; ++i)
        {
            ChoirParams h = none; h.mode = ChoirMode::harmony; h.parts[i] = { 1, 1.0f, 0.0f };
            const double want = 220 * std::pow (2.0, semis[i] / 12.0), cents = 1200 * std::log2 (pitchOf (run (x, fs, h, 512).L, (size_t) (fs * 0.9), fs, want) / want);
            check (std::abs (cents) < 4, "harmony lands on the note (cents)", cents, fs);
        }
        // MIDI: silent without notes, then sings exactly the held note
        auto me = std::make_unique<ChoirEngine>(); ChoirParams mp = none; mp.mode = ChoirMode::harmony; mp.midi = true; mp.parts[2] = { 1, 1.0f, 0.0f };
        me->prepare (fs); me->setParams (mp); auto ml = x, mr = x; const auto at = (size_t) (fs * 0.5);
        me->process (ml.data(), mr.data(), (int) at); me->setNote (64, true); me->process (&ml[at], &mr[at], (int) (x.size() - at));
        const double e4 = 440 * std::pow (2.0, -5 / 12.0), mc = 1200 * std::log2 (pitchOf (ml, (size_t) (fs * 1.1), fs, e4) / e4);
        check (rms (ml, 0, at) < 1e-6 && std::abs (mc) < 4, "MIDI note is sung in tune (cents)", mc, fs);

        ChoirParams gang = full; gang.mode = ChoirMode::shout; gang.lead = 0; gang.grit = 1;
        const auto s1 = run (x, fs, gang, 64), s2 = run (x, fs, gang, 1000); double sd = 0;
        for (size_t i = 0; i < x.size(); ++i) sd = std::max (sd, (double) std::abs (s1.L[i] - s2.L[i]));
        const double sl = rms (s1.L, (size_t) (fs * 0.5), (size_t) (fs * 1.4)) / in;
        check (sd == 0 && sl > 0.4 && sl < 2.5, "shout: level, any block size", sl, fs);

        auto bad = x; bad[5000] = std::numeric_limits<float>::quiet_NaN(); bad[6000] = std::numeric_limits<float>::infinity();
        const auto n = run (bad, fs, full, 512); bool fin = true; for (float v : n.L) fin = fin && std::isfinite (v);
        check (fin && rms (n.L, (size_t) fs, (size_t) (fs * 1.4)) > 0.01, "survives NaN and inf", rms (n.L, (size_t) fs, (size_t) (fs * 1.4)), fs);
    }
    std::puts ("all good");
}
