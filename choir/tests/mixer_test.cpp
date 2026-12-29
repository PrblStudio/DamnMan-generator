// Checks for AiMixer.h: timing against the song, loops, level, bypass. Plain C++, no framework.
// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/AiMixer.h"
#include <cstdio>
#include <cstdlib>
#include <memory>

static void check (bool ok, const char* what, double value)
{
    std::printf ("%s  %-52s %.4f\n", ok ? "ok  " : "FAIL", what, value);
    if (! ok) std::exit (1);
}

int main()
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        const int n = (int) (fs * 4); const int64_t where = 1234567;
        std::vector<float> voice ((size_t) n);
        for (int i = 0; i < n; ++i)      // slow vibrato, so only one alignment fits
            voice[(size_t) i] = 0.3f * (float) std::sin (2 * 3.141592653589793 * 220 * i / fs + 6 * std::sin (2 * 3.141592653589793 * 0.7 * i / fs));

        auto engine = std::make_unique<ChoirEngine>(); engine->prepare (fs);
        const int latency = engine->latencySamples();
        ChoirParams p; p.voices = 1; p.room = 0; p.lead = 0;
        // plays the song from `from`, the way a host does. jump: at half time go back this many samples
        auto play = [&] (const AiTake& take, const ChoirParams& q, const std::vector<float>& input, bool running, int64_t from, int64_t jump)
        {
            engine->setParams (q);
            std::array<ChoirEngine::Look, AiMixer::kMaxVoices> look; for (int i = 0; i < AiMixer::kMaxVoices; ++i) look[(size_t) i] = engine->look (i);
            auto mix = std::make_unique<AiMixer>(); mix->prepare (fs, latency);
            std::vector<float> l = input, r = input; int64_t pos = from;
            for (int i = 0, b = 0; i < n; i += b)
            {
                b = std::min (i % 3 == 0 ? 441 : 512, n - i);
                if (jump > 0 && i <= n / 2 && i + b > n / 2) pos -= jump;
                mix->process (&l[(size_t) i], &r[(size_t) i], b, &take, running, pos, q, look); pos += b;
            }
            return std::make_pair (l, r);
        };
        auto take = std::make_unique<AiTake>(); take->start = where; take->singers.push_back ({ voice, -1 });

        const auto a = play (*take, p, std::vector<float> ((size_t) n, 0.0f), true, where, 0);
        double best = -1; int lag = -1;
        for (int d = latency - 40; d <= latency + 40; ++d)
        {
            double s = 0; for (int i = latency + 5000; i < n; ++i) s += (double) a.first[(size_t) i] * voice[(size_t) (i - d)];
            if (s > best) { best = s; lag = d; }
        }
        check (std::abs (lag - latency) <= 1, "an AI singer is as late as the lead", lag - latency);

        const auto stop = play (*take, p, std::vector<float> ((size_t) n, 0.0f), false, where, 0);
        double peak = 0; for (float v : stop.first) peak = std::max (peak, (double) std::abs (v));
        check (peak < 1e-9, "silent while the song is stopped", peak);

        const auto loop = play (*take, p, std::vector<float> ((size_t) n, 0.0f), true, where, (int64_t) (fs * 0.7123));
        double step = 0, usual = 0;
        for (int i = latency + 3000; i < n; ++i) { step = std::max (step, (double) std::abs (loop.first[(size_t) i] - loop.first[(size_t) i - 1])); usual = std::max (usual, (double) std::abs (a.first[(size_t) i] - a.first[(size_t) i - 1])); }
        check (step < usual * 1.6, "a loop does not click", step / usual);

        auto crowd = std::make_unique<AiTake>(); crowd->start = where; for (int i = 0; i < 32; ++i) crowd->singers.push_back ({ voice, -1 });
        auto hot = voice; for (float& v : hot) v *= 3.2f;
        for (auto& s : crowd->singers) s.audio = hot;
        ChoirParams full; full.voices = 32; full.room = 1; full.lead = 1;
        const auto f = play (*crowd, full, hot, true, where, 0); peak = 0; double e = 0;
        for (int i = 0; i < n; ++i) { peak = std::max ({ peak, (double) std::abs (f.first[(size_t) i]), (double) std::abs (f.second[(size_t) i]) }); e += (double) f.first[(size_t) i] * f.first[(size_t) i]; }
        check (peak < 0.98 && e / n > 0.01, "32 loud singers do not clip", peak);

        ChoirParams dry; dry.choir = 0; dry.lead = 1; dry.room = 0;
        const auto d = play (*crowd, dry, hot, true, where, 0); double err = 0;
        for (int i = latency; i < n; ++i) err = std::max (err, (double) std::abs (d.first[(size_t) i] - hot[(size_t) (i - latency)]));
        check (err < 1e-6, "bypass is only a delay", err);

        ChoirParams h; h.mode = ChoirMode::harmony; h.lead = 0; h.room = 0; h.parts[3] = { 2, 1.0f, 0.0f };
        AiTake parts; parts.start = where; parts.singers.push_back ({ hot, 2 }); parts.singers.push_back ({ voice, 3 });
        const auto g = play (parts, h, std::vector<float> ((size_t) n, 0.0f), true, where, 0); peak = 0;
        for (float v : g.first) peak = std::max (peak, (double) std::abs (v));
        check (peak > 0.1 && peak < 0.45, "a part that is switched off stays silent", peak);
    }
    std::puts ("all good");
}
