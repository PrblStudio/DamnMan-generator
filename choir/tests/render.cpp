// Offline renderer: render in.wav out.wav [voices=12 pitch=0.45 ... solo=<n>]   (16-bit or float WAV in, float WAV out)
// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/ChoirEngine.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

int main (int argc, char** argv)
{
    if (argc < 3) return 1;
    FILE* f = std::fopen (argv[1], "rb"); if (! f) return 1;
    std::vector<uint8_t> b; { uint8_t t[65536]; size_t n; while ((n = std::fread (t, 1, sizeof t, f)) > 0) b.insert (b.end(), t, t + n); std::fclose (f); }
    int ch = 1, bits = 16, sr = 48000; std::vector<float> L, R;
    for (size_t p = 12; p + 8 <= b.size();)
    {
        uint32_t len; std::memcpy (&len, &b[p + 4], 4); const uint8_t* d = &b[p + 8]; len = std::min (len, (uint32_t) (b.size() - p - 8));
        if (! std::memcmp (&b[p], "fmt ", 4)) { uint16_t c, bt; std::memcpy (&c, d + 2, 2); std::memcpy (&sr, d + 4, 4); std::memcpy (&bt, d + 14, 2); ch = c; bits = bt; }
        if (! std::memcmp (&b[p], "data", 4))
            for (size_t i = 0; i + (size_t) (ch * bits / 8) <= len; i += (size_t) (ch * bits / 8))
                for (int c = 0; c < 2; ++c)
                {
                    const uint8_t* q = d + i + (size_t) (std::min (c, ch - 1) * bits / 8); float x = 0;
                    if (bits == 32) std::memcpy (&x, q, 4); else { int16_t s; std::memcpy (&s, q, 2); x = s / 32768.0f; }
                    (c ? R : L).push_back (x);
                }
        p += 8 + len + (len & 1);
    }
    std::map<std::string, float> o; for (int i = 3; i < argc; ++i) { std::string s = argv[i]; const auto e = s.find ('='); o[s.substr (0, e)] = std::stof (s.substr (e + 1)); }
    ChoirParams p; auto get = [&] (const char* k, float d) { return o.count (k) ? o[k] : d; };
    p.voices = (int) get ("voices", 12); p.pitch = get ("pitch", p.pitch); p.timing = get ("timing", p.timing); p.character = get ("character", p.character);
    p.vibrato = get ("vibrato", p.vibrato); p.width = get ("width", p.width); p.room = get ("room", p.room); p.consonants = get ("consonants", p.consonants);
    p.lead = get ("lead", p.lead); p.choir = get ("choir", 1); p.octaves = (int) get ("octaves", 0);
    p.mode = (ChoirMode) (int) get ("mode", 0); p.grit = get ("grit", p.grit); p.key = (int) get ("key", 0); p.minorKey = get ("minor", 0) > 0;
    for (int i = 0; i < 5; ++i) { const auto k = std::to_string (i); p.parts[(size_t) i] = { (int) get (("n" + k).c_str(), 0), get (("l" + k).c_str(), 0.5f), get (("p" + k).c_str(), 0) }; }
    static ChoirEngine e; e.prepare (sr); e.setParams (p);
    const auto lat = (size_t) e.latencySamples(), n0 = L.size(), n = n0 + lat + (size_t) sr; L.resize (n); R.resize (n);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < n; i += 480) e.process (&L[i], &R[i], (int) std::min<size_t> (480, n - i));
    const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("%.1fx real time (%.1f%% of one core)\n", (double) n / sr / sec, 100 * sec * sr / (double) n);
    std::vector<float> x; for (size_t i = lat; i < n; ++i) { x.push_back (L[i]); x.push_back (R[i]); }
    f = std::fopen (argv[2], "wb"); const uint32_t dl = (uint32_t) x.size() * 4, rl = dl + 36, fl = 16, rate = (uint32_t) sr, bps = rate * 8; const uint16_t fm = 3, cc = 2, ba = 8, bt = 32;
    auto wr = [&] (const void* q, size_t s) { std::fwrite (q, 1, s, f); };
    wr ("RIFF", 4); wr (&rl, 4); wr ("WAVEfmt ", 8); wr (&fl, 4); wr (&fm, 2); wr (&cc, 2); wr (&rate, 4); wr (&bps, 4); wr (&ba, 2); wr (&bt, 2); wr ("data", 4); wr (&dl, 4); wr (x.data(), dl); std::fclose (f);
}
