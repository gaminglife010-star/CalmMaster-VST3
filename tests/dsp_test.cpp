// Numeric checks for the CalmMaster DSP core. Build: g++ -O2 -std=c++17 tests/dsp_test.cpp -o dsp_test
#include <cstdio>
#include <cstdlib>
#include <random>
#include "../Source/Dsp.h"
#include "../Source/TrackDsp.h"
#include "../Source/RefDsp.h"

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


    // --- CalmTrack: reverb
    {
        cm::Reverb rv; rv.prepare(fs); rv.setTail(2.0f);
        // steady-noise level: wet should be about the same as dry
        std::mt19937 rng(3); std::normal_distribution<float> nd(0.0f, 0.1f);
        double sin_ = 0, sout = 0;
        for (int i = 0; i < static_cast<int>(fs * 20); ++i) {
            const float x = nd(rng); float wl, wr; rv.process(x, x, wl, wr);
            if (i > fs * 8) { sin_ += x * x; sout += 0.5 * (wl * wl + wr * wr); }
        }
        const double ratioDb = 10.0 * std::log10(sout / sin_);
        std::printf("      reverb wet level for steady noise: %.2f dB relative to dry\n", ratioDb);
        CHECK(std::fabs(ratioDb) < 1.5, "reverb wet level is calibrated (%.2f dB)", ratioDb);
        // decay time from an impulse (backward integration, T20 x 3)
        for (float rt : {1.0f, 2.0f, 4.0f}) {
            cm::Reverb r2; r2.prepare(fs); r2.setTail(rt);
            std::vector<double> e(static_cast<size_t>(fs * 12));
            for (size_t i = 0; i < e.size(); ++i) { float wl, wr; r2.process(i == 0 ? 1.0f : 0.0f, i == 0 ? 1.0f : 0.0f, wl, wr); e[i] = 0.5 * (wl * wl + wr * wr); }
            std::vector<double> sch(e.size()); double acc = 0;
            for (size_t i = e.size(); i-- > 0;) { acc += e[i]; sch[i] = acc; }
            size_t i5 = 0, i25 = 0;
            for (size_t i = 0; i < e.size(); ++i) { const double db = 10 * std::log10(sch[i] / sch[0] + 1e-30); if (!i5 && db < -5) i5 = i; if (!i25 && db < -25) { i25 = i; break; } }
            const double rt60 = (i25 - i5) / fs * 3.0;
            std::printf("      requested tail %.1f s -> measured %.2f s\n", rt, rt60);
            CHECK(rt60 > rt * 0.5 && rt60 < rt * 1.6, "reverb tail %.1f s is about right (%.2f s)", rt, rt60);
        }
    }

    // --- CalmTrack: channel strip
    {
        const int N = 48000;
        std::vector<float> l(N), r(N);
        auto fill = [&](float amp) { for (int i = 0; i < N; ++i) l[i] = r[i] = amp * static_cast<float>(std::sin(2 * cm::kPi * 440.0 * i / fs)); };
        auto rmsTail = [&](const std::vector<float>& v) { double s = 0; for (int i = N / 2; i < N; ++i) s += v[i] * v[i]; return std::sqrt(s / (N / 2)); };
        cm::TrackChain t; t.prepare(fs);
        cm::TrackParams p; p.levelDb = 6.0f; t.setParams(p);
        fill(0.1f); t.process(l.data(), r.data(), N);
        CHECK(std::fabs(20 * std::log10(rmsTail(l) / (0.1 / std::sqrt(2.0))) - 6.0) < 0.2, "Level +6 dB raises the track by 6 dB");
        p = cm::TrackParams(); p.pan = 1.0f; t.prepare(fs); t.setParams(p);
        fill(0.1f); t.process(l.data(), r.data(), N);
        CHECK(rmsTail(l) < 0.002 && rmsTail(r) > 0.06, "pan hard right silences the left side");
        p = cm::TrackParams(); p.pan = 0.0f; t.prepare(fs); t.setParams(p);
        fill(0.1f); t.process(l.data(), r.data(), N);
        CHECK(std::fabs(20 * std::log10(rmsTail(l) / (0.1 / std::sqrt(2.0)))) < 0.05, "centre pan and default settings leave the sound unchanged");
        p = cm::TrackParams(); p.space = 0.5f; p.tailSec = 2.0f; t.prepare(fs); t.setParams(p);
        std::vector<float> l2(N * 4, 0.0f), r2(N * 4, 0.0f);
        for (int i = 0; i < N / 4; ++i) l2[i] = r2[i] = 0.3f * static_cast<float>(std::sin(2 * cm::kPi * 330.0 * i / fs));   // short note, then silence
        t.process(l2.data(), r2.data(), N * 4);
        double tail = 0; for (int i = N; i < N * 2; ++i) tail += l2[i] * l2[i];
        CHECK(tail > 1e-6, "reverb keeps ringing after the note stops");
        bool bad = false; for (float v : l2) if (!std::isfinite(v)) bad = true;
        CHECK(!bad, "no NaN in the track chain");
        p = cm::TrackParams(); p.bypass = true; p.levelDb = 12.0f; p.space = 1.0f; t.prepare(fs); t.setParams(p);
        fill(0.1f); std::vector<float> ref = l; t.process(l.data(), r.data(), N);
        double err = 0; for (int i = 0; i < N; ++i) err = std::max(err, static_cast<double>(std::fabs(l[i] - ref[i])));
        CHECK(err == 0.0, "bypass leaves the audio untouched");
    }

    // --- v0.2: analysis and advice
    {
        auto analyse = [&](auto&& gen, double seconds) {
            cm::Analyzer a; a.prepare(fs);
            for (int i = 0; i < static_cast<int>(fs * seconds); ++i) { float l, r; gen(i, l, r); a.process(l, r); }
            return a.result();
        };
        // 1 kHz sine lands in the 0.7-1.4k band
        auto r1 = analyse([&](int i, float& l, float& r) { l = r = 0.2f * static_cast<float>(std::sin(2 * cm::kPi * 1000.0 * i / fs)); }, 8);
        int best = 0; for (int b = 1; b < cm::kBands; ++b) if (r1.rel[b] > r1.rel[best]) best = b;
        CHECK(r1.valid && best == 4, "1 kHz sine is found in band '%s'", cm::bandName(best));
        // 200 Hz + 4 kHz at equal level: two bands about equal and far above the rest
        auto r2 = analyse([&](int i, float& l, float& r) { l = r = 0.1f * static_cast<float>(std::sin(2 * cm::kPi * 200.0 * i / fs) + std::sin(2 * cm::kPi * 4000.0 * i / fs)); }, 8);
        CHECK(std::fabs(r2.rel[2] - r2.rel[6]) < 2.0f && r2.rel[2] > r2.rel[4] + 10.0f, "200 Hz and 4 kHz show up equally (%.1f / %.1f dB)", r2.rel[2], r2.rel[6]);
        // width: mono has no side, opposite channels are all side
        auto rm = analyse([&](int i, float& l, float& r) { l = r = 0.2f * static_cast<float>(std::sin(2 * cm::kPi * 500.0 * i / fs)); }, 5);
        auto rw = analyse([&](int i, float& l, float& r) { l = 0.2f * static_cast<float>(std::sin(2 * cm::kPi * 500.0 * i / fs)); r = -l; }, 5);
        CHECK(rm.widthDb <= -40.0f && rw.widthDb > 40.0f, "width: mono %.0f dB, opposite channels %.0f dB", rm.widthDb, rw.widthDb);
        // silence is skipped
        auto rs = analyse([&](int i, float& l, float& r) { l = r = (i < fs * 4) ? 0.2f * static_cast<float>(std::sin(2 * cm::kPi * 500.0 * i / fs)) : 0.0f; }, 10);
        CHECK(rs.seconds > 3.5f && rs.seconds < 4.5f, "silence is not counted (%.1f s of music)", rs.seconds);
        // dynamics: steady vs swelling
        auto rsteady = analyse([&](int i, float& l, float& r) { l = r = 0.2f * static_cast<float>(std::sin(2 * cm::kPi * 500.0 * i / fs)); }, 20);
        auto rswell = analyse([&](int i, float& l, float& r) { const double e = 0.55 + 0.45 * std::sin(2 * cm::kPi * 0.05 * i / fs); l = r = 0.3f * static_cast<float>(e * std::sin(2 * cm::kPi * 500.0 * i / fs)); }, 20);
        std::printf("      loudness movement: steady %.1f LU, swelling %.1f LU\n", rsteady.spread, rswell.spread);
        CHECK(rsteady.spread < 1.0f && rswell.spread > 4.0f, "dynamics: steady vs swelling are told apart");
        // advice: same noise, but the 'song' is brighter / boxier / wider
        std::mt19937 rng(11); std::normal_distribution<float> nd(0.0f, 0.1f);
        std::vector<float> noise(static_cast<size_t>(fs * 12));
        for (auto& v : noise) v = nd(rng);
        auto runWith = [&](const cm::BiquadCoef& c1, const cm::BiquadCoef& c2, float sideAmt) {
            cm::Biquad f1, f2; f1.c = c1; f2.c = c2;
            cm::Analyzer a; a.prepare(fs);
            for (size_t i = 0; i < noise.size(); ++i) { const float y = f2.process(f1.process(noise[i])); a.process(y * (1.0f + sideAmt), y * (1.0f - sideAmt)); }
            return a.result();
        };
        const cm::BiquadCoef flat; // identity
        auto ref = runWith(flat, flat, 0.0f);
        auto bright = runWith(cm::makeHighShelf(fs, 4000, 0.7071, 6.0), flat, 0.0f);
        cm::Current cur; cur.topDb = 0.0f; cur.mudDb = 0.0f; cur.lowCut = 20.0f; cur.width = 100.0f;
        auto sg = cm::suggest(bright, ref, cur);
        CHECK(sg.ready && sg.topDb < -1.5f, "brighter song: advice lowers Soft top to %.1f dB", sg.topDb);
        auto boxy = runWith(cm::makePeaking(fs, 350, 0.8, 7.0), flat, 0.0f);
        sg = cm::suggest(boxy, ref, cur);
        CHECK(sg.ready && sg.mudDb < -1.0f, "boxy song: advice deepens Mud cut to %.1f dB", sg.mudDb);
        auto dark = runWith(cm::makeHighShelf(fs, 4000, 0.7071, -6.0), flat, 0.0f);
        sg = cm::suggest(dark, ref, cur);
        CHECK(sg.ready && sg.topDb > 1.0f, "darker song: advice raises Soft top to %.1f dB", sg.topDb);
        auto wide = runWith(flat, flat, 0.6f);
        sg = cm::suggest(wide, ref, cur);
        CHECK(sg.ready && sg.width < 90.0f && sg.width >= 50.0f, "wider song: advice lowers Width to %.0f %%", sg.width);
        sg = cm::suggest(ref, ref, cur);
        CHECK(sg.ready && !sg.tone && sg.notes.size() >= 1, "identical song: advice says the tone is close");
        sg = cm::suggest(ref, cm::Result(), cur);
        CHECK(!sg.ready, "no reference: no advice");
    }

    std::printf("\n%s (%d failures)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
