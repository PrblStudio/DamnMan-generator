// DamnMan Generator — real-time pitch corrector
// SPDX-License-Identifier: AGPL-3.0-only
//
// YIN pitch detection on a decimated (~16 kHz) signal + a pitch-synchronous
// two-head delay-line shifter (PSOLA-like). Mono, allocation-free in process().
#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <climits>
#include <vector>
#include <algorithm>

class PitchCorrector
{
public:
    // ---- parameters (may be written from any thread) ----
    std::atomic<int>   key { 0 };
    std::atomic<bool>  minor { false };
    std::atomic<float> retuneMs { 0.0f };
    std::atomic<float> thresh { 0.2f };
    std::atomic<float> gateDb { -55.0f };
    std::atomic<bool>  enabled { true };

    // ---- info for the UI ----
    std::atomic<float> infoMidi { 0.0f };
    std::atomic<int>   infoTarget { 0 };
    std::atomic<bool>  infoVoiced { false };
    std::atomic<float> infoShift { 0.0f };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        D = std::max (1, (int) std::lround (fs / 16000.0));
        fsd = fs / D;
        W = (int) std::lround (fsd * 0.020);
        tauMax = (int) std::ceil (fsd / fMin);
        tauMin = std::max (2, (int) std::floor (fsd / fMax));
        anaLen = W + tauMax + 2;
        frame.assign ((size_t) anaLen, 0.0f);
        diff.assign ((size_t) tauMax + 2, 0.0f);
        cmnd.assign ((size_t) tauMax + 2, 0.0f);
        ringD.fill (0.0f); wD = 0;
        hopD = std::max (16, (int) std::lround (fsd * 0.004));
        hopCount = decCount = 0;
        const double fc = std::min (0.45 * fsd / 2.0, 0.45 * fs / 2.0);
        lp1.design (fc, 0.5412, fs); lp2.design (fc, 1.3066, fs);
        buf.fill (0.0f); w = 0;
        T = fs * 0.008;
        Dmin = std::ceil (0.07 * fs * 0.012) + 8.0;
        r1 = -(Dmin + T * 0.5); r2 = 0; xf = xfLen = 0;
        ratio = ratioTarget = 1.0; ratioStep = 0; rampLeft = 0;
        delayAvg = Dmin + T * 0.5;
        s = 0; curTarget = INT_MIN; t = 0; lastVoicedAt = -1e9;
    }

    /** Average processing delay in samples (reported to hosts as plugin latency). */
    int nominalLatencySamples() const { return (int) std::lround (Dmin + fs * 0.004); }
    double averageDelaySamples() const { return delayAvg; }

    void process (float* io, int n)
    {
        for (int k = 0; k < n; ++k)
        {
            const float x = io[k];
            const double y = lp2.run (lp1.run (x));
            if (++decCount >= D)
            {
                decCount = 0;
                ringD[(size_t) (wD & ringMask)] = (float) y; ++wD;
                if (++hopCount >= hopD) { hopCount = 0; if (wD > anaLen) detect(); }
            }
            buf[(size_t) (w & mask)] = x; ++w;
            if (rampLeft > 0) { ratio += ratioStep; --rampLeft; } else ratio = ratioTarget;
            const double rate = ratio;
            float o;
            if (xf > 0)
            {
                const double gg = 1.0 - (double) xf / xfLen;
                o = (float) (read (r1) * (1.0 - gg) + read (r2) * gg);
                r1 += rate; r2 += rate;
                if (--xf == 0) r1 = r2;
            }
            else
            {
                o = read (r1); r1 += rate;
                const double delay = (double) w - r1, Tp = T;
                if (delay < Dmin)                 startXf (r1 - std::max (1.0, std::ceil ((Dmin - delay) / Tp)) * Tp, Tp);
                else if (delay > Dmin + Tp + 8)   startXf (r1 + std::max (1.0, std::floor ((delay - Dmin - 4) / Tp)) * Tp, Tp);
                else if (delay > N - 64)          r1 = (double) w - Dmin - Tp * 0.5;
            }
            delayAvg += (((double) w - r1) - delayAvg) * 0.001;
            io[k] = o;
            t += 1.0 / fs;
        }
    }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void design (double fc, double q, double sr)
        {
            const double w0 = 2.0 * 3.14159265358979323846 * fc / sr, c = std::cos (w0), al = std::sin (w0) / (2.0 * q), a0 = 1.0 + al;
            b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = (1 - c) / 2 / a0; a1 = -2 * c / a0; a2 = (1 - al) / a0; z1 = z2 = 0;
        }
        double run (double x) { const double o = b0 * x + z1; z1 = b1 * x - a1 * o + z2; z2 = b2 * x - a2 * o; return o; }
    };

    static constexpr double fMin = 70.0, fMax = 1000.0;
    static constexpr int N = 16384; static constexpr long long mask = N - 1;
    static constexpr long long ringMask = 4095;
    double fs = 48000, fsd = 16000;
    int D = 3, W = 320, tauMax = 229, tauMin = 16, anaLen = 551, hopD = 64, hopCount = 0, decCount = 0;
    std::array<float, 4096> ringD {}; long long wD = 0;
    std::vector<float> frame, diff, cmnd;
    Biquad lp1, lp2;
    std::array<float, N> buf {}; long long w = 0;
    double T = 384, Dmin = 48, r1 = 0, r2 = 0, ratio = 1, ratioTarget = 1, ratioStep = 0, delayAvg = 0;
    int xf = 0, xfLen = 0, rampLeft = 0;
    double s = 0, t = 0, lastVoicedAt = -1e9; int curTarget = INT_MIN;

    static const int* degrees (bool isMinor, int& count)
    {
        static const int maj[] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[] = { 0, 2, 3, 5, 7, 8, 10 };
        count = 7; return isMinor ? mnr : maj;
    }
    int nearestScaleNote (double midi) const
    {
        int cnt; const int* deg = degrees (minor.load(), cnt); const int k = key.load();
        const int b = (int) std::floor (midi - k), rel = ((b % 12) + 12) % 12;
        int best = 0; double bd = 1e9;
        for (int o = -12; o <= 12; o += 12)
            for (int i = 0; i < cnt; ++i) { const int nn = b - rel + deg[i] + o + k; const double dd = std::abs (nn - midi); if (dd < bd) { bd = dd; best = nn; } }
        return best;
    }
    bool inScale (int note) const
    {
        int cnt; const int* deg = degrees (minor.load(), cnt); const int rel = (((note - key.load()) % 12) + 12) % 12;
        for (int i = 0; i < cnt; ++i) if (deg[i] == rel) return true;
        return false;
    }
    void detect()
    {
        const long long idx = wD - anaLen; double e = 0;
        for (int i = 0; i < anaLen; ++i) frame[(size_t) i] = ringD[(size_t) ((idx + i) & ringMask)];
        for (int i = anaLen - W; i < anaLen; ++i) e += (double) frame[(size_t) i] * frame[(size_t) i];
        const double rmsDb = 10.0 * std::log10 (e / W + 1e-12);
        double run = 0; int tau = -1; cmnd[0] = 1;
        for (int tt = 1; tt <= tauMax; ++tt)
        {
            double sum = 0; const float* a = frame.data(); const float* b = frame.data() + tt;
            for (int j = 0; j < W; ++j) { const double v = (double) a[j] - b[j]; sum += v * v; }
            diff[(size_t) tt] = (float) sum; run += sum; cmnd[(size_t) tt] = run > 0 ? (float) (sum * tt / run) : 1.0f;
        }
        const float th = thresh.load();
        for (int tt = tauMin; tt <= tauMax; ++tt)
            if (cmnd[(size_t) tt] < th) { while (tt + 1 <= tauMax && cmnd[(size_t) tt + 1] < cmnd[(size_t) tt]) ++tt; tau = tt; break; }
        if (tau < 0) { finish (0, false); return; }
        double tr = tau;
        if (tau > 1 && tau < tauMax)
        {
            const double a = cmnd[(size_t) tau - 1], b = cmnd[(size_t) tau], c = cmnd[(size_t) tau + 1], den = a - 2 * b + c;
            if (den != 0) tr = tau + 0.5 * (a - c) / den;
        }
        finish (fsd / tr, rmsDb > gateDb.load());
    }
    void finish (double f0, bool voiced)
    {
        voiced = voiced && f0 >= fMin && f0 <= fMax;
        const double hopSec = hopD / fsd; double c = 0;
        if (voiced)
        {
            const double midi = 69.0 + 12.0 * std::log2 (f0 / 440.0);
            int n = nearestScaleNote (midi); const int cur = curTarget;
            if (cur != INT_MIN && n != cur && std::abs (midi - cur) < 1.5 && inScale (cur) && std::abs (midi - cur) < std::abs (midi - n) + 0.15) n = cur;
            curTarget = n; c = n - midi;
            const double Tn = fs / f0; T = std::abs (Tn - T) / T > 0.2 ? Tn : T * 0.5 + Tn * 0.5;
            lastVoicedAt = t; infoMidi = (float) midi; infoTarget = n;
        }
        else if (t - lastVoicedAt > 0.05) curTarget = INT_MIN;
        infoVoiced = voiced;
        const bool en = enabled.load(); if (! en) c = 0;
        const double tau = voiced ? retuneMs.load() / 1000.0 : 0.012;
        const double a = tau <= 0 ? 1.0 : 1.0 - std::exp (-hopSec / tau);
        s += ((voiced ? c : 0.0) - s) * a; if (! en) s = 0;
        infoShift = (float) s;
        ratioTarget = std::pow (2.0, s / 12.0);
        const int hopFull = hopD * D; rampLeft = hopFull; ratioStep = (ratioTarget - ratio) / hopFull;
    }
    float read (double pos) const
    {
        const long long i = (long long) std::floor (pos); const float fr = (float) (pos - (double) i);
        const float y0 = buf[(size_t) ((i - 1) & mask)], y1 = buf[(size_t) (i & mask)], y2 = buf[(size_t) ((i + 1) & mask)], y3 = buf[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * fr + c2) * fr + c1) * fr + y1;
    }
    void startXf (double newPos, double Tp)
    {
        r2 = newPos; xfLen = (int) std::lround (std::min (std::max (Tp, fs * 0.003), fs * 0.012)); xf = xfLen;
    }
};
