// Numeric checks for the CalmMaster DSP core. Build: g++ -O2 -std=c++17 tests/dsp_test.cpp -o dsp_test
#include <cstdio>
#include <cstdlib>
#include <random>
#include "../Source/Dsp.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } \
                              else { std::printf("ok:   "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static double filterGainDb(const cm::BiquadCoef& c, double fs, double f) {
    cm::Biquad b; b.c = c;
    const int n = static_cast<int>(fs);
    double peak = 0.0;
    for (int i = 0; i < n; ++i) {
        const float y = b.process(static_cast<float>(std::sin(2 * cm::kPi * f * i / fs)));
        if (i > n / 2) peak = std::max(peak, static_cast<double>(std::fabs(y)));
    }
    return 20.0 * std::log10(peak);
}

int main() {
    const double fs = 48000.0;

    // --- filters
    CHECK(std::fabs(filterGainDb(cm::makeHighPass(fs, 100, 0.7071), fs, 1000)) < 0.1, "high-pass passes 1 kHz");
    CHECK(filterGainDb(cm::makeHighPass(fs, 100, 0.7071), fs, 20) < -20.0, "high-pass 100 Hz cuts 20 Hz by more than 20 dB");
    CHECK(std::fabs(filterGainDb(cm::makePeaking(fs, 300, 1.0, -6), fs, 300) + 6.0) < 0.2, "mud cut is -6 dB at 300 Hz");
    CHECK(std::fabs(filterGainDb(cm::makePeaking(fs, 300, 1.0, -6), fs, 5000)) < 0.3, "mud cut leaves 5 kHz alone");
    CHECK(std::fabs(filterGainDb(cm::makeHighShelf(fs, 8000, 0.7071, -3), fs, 20000) + 3.0) < 0.5, "top shelf is about -3 dB at 20 kHz");
    CHECK(std::fabs(filterGainDb(cm::makeHighShelf(fs, 8000, 0.7071, -3), fs, 500)) < 0.1, "top shelf leaves 500 Hz alone");

    // --- loudness meter against the standard's reference values
    {
        cm::LoudnessMeter m; m.prepare(fs);
        for (int i = 0; i < static_cast<int>(fs * 12); ++i) {
            const float s = 0.1f * static_cast<float>(std::sin(2 * cm::kPi * 1000.0 * i / fs));   // -20 dBFS stereo sine
            m.process(s, s);
        }
        std::printf("      1 kHz stereo sine at -20 dBFS: momentary %.2f short-term %.2f integrated %.2f LUFS\n",
                    m.getMomentary(), m.getShortTerm(), m.getIntegrated());
        CHECK(std::fabs(m.getIntegrated() + 20.0f) < 0.2f, "stereo -20 dBFS sine reads -20 LUFS (integrated)");
        CHECK(std::fabs(m.getShortTerm() + 20.0f) < 0.2f, "short-term reads -20 LUFS");
        // gating: 6 s of music-level sine, then 6 s of near silence must not drag the integrated value down
        for (int i = 0; i < static_cast<int>(fs * 6); ++i) m.process(0.0001f, 0.0001f);
        CHECK(std::fabs(m.getIntegrated() + 20.0f) < 0.3f, "silence is gated out of the integrated value");
        m.requestReset(); m.process(0, 0);
        CHECK(m.getIntegrated() < -100.0f, "reset clears the meter");
    }

    // --- limiter: never above the ceiling, leaves quiet parts alone
    {
        cm::Limiter lim; lim.prepare(fs); lim.setCeilingDb(-1.0f);
        const float ceilLin = cm::dbToLin(-1.0f);
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> u(-1.0f, 1.0f);
        float maxOut = 0.0f;
        std::vector<float> quietIn, quietOut;
        for (int i = 0; i < static_cast<int>(fs * 6); ++i) {
            float a, b;
            if (i < fs * 2) { a = 0.05f * std::sin(2 * cm::kPi * 220.0 * i / fs); b = a; }     // quiet piano-level tone
            else if (i < fs * 4) { a = 2.5f * std::sin(2 * cm::kPi * 110.0 * i / fs) + 0.8f * u(rng); b = a * 0.9f; }  // way over
            else { a = 0.05f * std::sin(2 * cm::kPi * 220.0 * i / fs); b = a; }
            const float ia = a;
            lim.process(a, b);
            maxOut = std::max(maxOut, std::max(std::fabs(a), std::fabs(b)));
            if (i >= fs * 5.0 && i < fs * 5.5) { quietIn.push_back(ia); quietOut.push_back(a); }
        }
        CHECK(maxOut <= ceilLin + 1e-6f, "limiter peak %.4f stays at or under the ceiling %.4f", maxOut, ceilLin);
        // after release, the quiet tone must come back at full level (compare RMS of in vs out, delayed by latency)
        double ri = 0, ro = 0;
        for (size_t i = 0; i < quietIn.size(); ++i) { ri += quietIn[i] * quietIn[i]; ro += quietOut[i] * quietOut[i]; }
        const double diffDb = 10.0 * std::log10(ro / ri);
        CHECK(std::fabs(diffDb) < 0.3, "quiet tone passes unchanged after the loud part (%.3f dB)", diffDb);
    }
    {
        cm::Limiter lim; lim.prepare(fs); lim.setCeilingDb(-1.0f);
        double ri = 0, ro = 0; float lat = 0;
        for (int i = 0; i < static_cast<int>(fs); ++i) {
            float a = 0.2f * static_cast<float>(std::sin(2 * cm::kPi * 330.0 * i / fs)), b = a;
            const float in = a; lim.process(a, b);
            if (i > 4800) { ri += in * in; ro += a * a; }
            lat = static_cast<float>(lim.latency());
        }
        CHECK(std::fabs(10.0 * std::log10(ro / ri)) < 0.05, "limiter below the ceiling is transparent (latency %d samples)", static_cast<int>(lat));
    }

    // --- compressor
    {
        cm::Compressor c; c.prepare(fs);
        auto run = [&](float amount) {
            c.prepare(fs); c.setAmount(amount);
            double s = 0;
            for (int i = 0; i < static_cast<int>(fs * 3); ++i) {
                float a = 0.5f * static_cast<float>(std::sin(2 * cm::kPi * 220.0 * i / fs)), b = a;
                c.process(a, b);
                if (i > fs * 2) s += a * a;
            }
            return 10.0 * std::log10(s / (fs * 1.0) * 1.0 / 0.125 * 1.0);   // 0 dB = unprocessed RMS (0.5^2/2 = 0.125 per sample)
        };
        const double off = run(0.0), mid = run(0.5), full = run(1.0);
        std::printf("      level change: glue 0%% %.2f dB, 50%% %.2f dB, 100%% %.2f dB\n", off, mid, full);
        CHECK(std::fabs(off) < 0.05, "glue 0 does nothing");
        CHECK(mid < -0.5 && mid > -4.0, "glue 50%% is gentle (%.2f dB)", mid);
        CHECK(full < mid && full > -8.0, "glue 100%% is firmer but not extreme (%.2f dB)", full);
    }

    // --- warmth
    {
        cm::Warmth w; w.prepare(fs); w.setAmount(1.0f);
        double si = 0, so = 0;
        for (int i = 0; i < 48000; ++i) {
            const float x = 0.001f * static_cast<float>(std::sin(2 * cm::kPi * 500.0 * i / fs));
            const float y = w.process(0, x);
            if (i > 4800) { si += x * x; so += y * y; }
        }
        CHECK(std::fabs(10.0 * std::log10(so / si)) < 0.1, "warmth keeps small signals at the same level");
        w.setAmount(0.0f);
        CHECK(w.process(0, 0.3f) == 0.3f, "warmth 0 is bypassed");
    }

    // --- whole chain: stability and level targets
    {
        cm::Chain ch; ch.prepare(fs);
        cm::Params p; p.lowCutHz = 50; p.mudDb = -1.5f; p.topDb = -1.5f; p.glue = 0.25f; p.warmth = 0.2f; p.width = 1.1f; p.loudDb = 8.0f; p.ceilDb = -1.0f;
        ch.setParams(p);
        std::mt19937 rng(7); std::uniform_real_distribution<float> u(-1, 1);
        const int block = 512; std::vector<float> l(block), r(block);
        float maxOut = 0; bool bad = false; float worstGr = 0;
        long long t = 0;
        for (int b = 0; b < static_cast<int>(fs * 20 / block); ++b) {
            for (int i = 0; i < block; ++i, ++t) {
                const double env = 0.5 + 0.5 * std::sin(2 * cm::kPi * 0.2 * t / fs);   // slow swell
                const double s = 0.12 * env * (std::sin(2 * cm::kPi * 261.6 * t / fs) + 0.5 * std::sin(2 * cm::kPi * 329.6 * t / fs) + 0.4 * std::sin(2 * cm::kPi * 392.0 * t / fs));
                l[i] = static_cast<float>(s) + 0.002f * u(rng); r[i] = static_cast<float>(s * 0.95) + 0.002f * u(rng);
            }
            worstGr = std::min(worstGr, ch.process(l.data(), r.data(), block));
            for (int i = 0; i < block; ++i) {
                if (!std::isfinite(l[i]) || !std::isfinite(r[i])) bad = true;
                maxOut = std::max(maxOut, std::max(std::fabs(l[i]), std::fabs(r[i])));
            }
        }
        std::printf("      chain: peak %.3f (ceiling %.3f), integrated %.2f LUFS, worst gain reduction %.2f dB\n",
                    maxOut, cm::dbToLin(-1.0f), ch.meter.getIntegrated(), worstGr);
        CHECK(!bad, "no NaN / infinity in the chain");
        CHECK(maxOut <= cm::dbToLin(-1.0f) + 1e-6f, "chain output stays under the -1 dB ceiling");
        CHECK(ch.meter.getIntegrated() > -40.0f, "meter reads something sensible");
        // bypass passes audio through (after the latency)
        cm::Chain bp; bp.prepare(fs); cm::Params q; q.bypass = true; q.loudDb = 10.0f; bp.setParams(q);
        std::vector<float> a(4096), b(4096);
        for (int i = 0; i < 4096; ++i) a[i] = b[i] = 0.3f * static_cast<float>(std::sin(2 * cm::kPi * 440.0 * i / fs));
        std::vector<float> ref = a;
        bp.process(a.data(), b.data(), 4096);
        const int lat = bp.latency();
        double err = 0; for (int i = lat + 10; i < 4096; ++i) err = std::max(err, static_cast<double>(std::fabs(a[i] - ref[i - lat])));
        CHECK(err < 1e-5, "bypass is a clean delay (max difference %.7f, latency %d)", err, lat);
    }

    std::printf("\n%s (%d failures)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
