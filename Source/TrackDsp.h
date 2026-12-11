// CalmTrack DSP: per-instrument channel strip with a built-in reverb. Plain C++ (no JUCE).
#pragma once
#include "Dsp.h"

namespace cm {

// ---------------------------------------------------------------- small stereo reverb (comb + all-pass, "Freeverb" style)
class Reverb {
public:
    static constexpr float kNorm = 0.0664f;   // calibrated in tests/dsp_test.cpp so wet level = dry level for steady noise

    void prepare(double sampleRate) {
        fs = sampleRate;
        static const int combBase[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
        static const int apBase[4] = {556, 441, 341, 225};
        const double sc = fs / 44100.0;
        for (int ch = 0; ch < 2; ++ch) {
            for (int i = 0; i < 8; ++i) {
                const int len = std::max(8, static_cast<int>(std::lround((combBase[i] + (ch ? 23 : 0)) * sc)));
                comb[ch][i].buf.assign(len, 0.0f); comb[ch][i].pos = 0; comb[ch][i].filt = 0.0f;
            }
            for (int i = 0; i < 4; ++i) {
                const int len = std::max(8, static_cast<int>(std::lround((apBase[i] + (ch ? 23 : 0)) * sc)));
                ap[ch][i].buf.assign(len, 0.0f); ap[ch][i].pos = 0;
            }
        }
        preLen = std::max(1, static_cast<int>(std::lround(fs * 0.02)));
        pre.assign(preLen, 0.0f); prePos = 0;
        hp.c = makeHighPass(fs, 180.0, 0.7071); lp.c = makeLowPass(fs, 7000.0, 0.7071);
        hp.reset(); lp.reset();
        tail = -1.0f;
        setTail(2.0f);
    }

    void clear() {
        for (int ch = 0; ch < 2; ++ch) {
            for (auto& c : comb[ch]) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.filt = 0.0f; }
            for (auto& a : ap[ch]) std::fill(a.buf.begin(), a.buf.end(), 0.0f);
        }
        std::fill(pre.begin(), pre.end(), 0.0f);
        hp.reset(); lp.reset();
    }

    // rt60 in seconds
    void setTail(float rt60) {
        rt60 = std::min(8.0f, std::max(0.2f, rt60));
        const float want = rt60 * 1.2f;   // damping and all-passes make the real tail a bit shorter than the formula
        if (rt60 == tail) return;
        tail = rt60;
        for (int ch = 0; ch < 2; ++ch)
            for (auto& c : comb[ch]) {
                const float g = std::pow(10.0f, -3.0f * static_cast<float>(c.buf.size()) / (want * static_cast<float>(fs)));
                c.g = std::min(0.985f, g);
            }
    }

    // input: stereo, output: wet stereo at "wet = dry level" for steady noise (scale it yourself)
    inline void process(float inL, float inR, float& wl, float& wr) {
        float m = 0.5f * (inL + inR);
        const float delayed = pre[prePos]; pre[prePos] = m; prePos = (prePos + 1) % preLen;
        m = lp.process(hp.process(delayed));
        float out[2];
        for (int ch = 0; ch < 2; ++ch) {
            float sum = 0.0f;
            for (auto& c : comb[ch]) {
                const float o = c.buf[c.pos];
                c.filt = o * (1.0f - damp) + c.filt * damp;
                c.buf[c.pos] = m + c.filt * c.g;
                c.pos = (c.pos + 1) % static_cast<int>(c.buf.size());
                sum += o;
            }
            for (auto& a : ap[ch]) {
                const float b = a.buf[a.pos];
                const float o = -sum + b;
                a.buf[a.pos] = sum + b * 0.5f;
                a.pos = (a.pos + 1) % static_cast<int>(a.buf.size());
                sum = o;
            }
            out[ch] = sum * kNorm;
        }
        wl = out[0]; wr = out[1];
    }

private:
    struct Comb { std::vector<float> buf; int pos = 0; float filt = 0.0f, g = 0.8f; };
    struct Allpass { std::vector<float> buf; int pos = 0; };
    double fs = 48000.0;
    Comb comb[2][8];
    Allpass ap[2][4];
    std::vector<float> pre; int preLen = 960, prePos = 0;
    Biquad hp, lp;
    float tail = -1.0f, damp = 0.35f;
};

// ---------------------------------------------------------------- one instrument track
struct TrackParams {
    float levelDb = 0.0f;
    float pan = 0.0f;          // -1 .. +1
    float lowCutHz = 20.0f;    // 20 = off
    float mudDb = 0.0f, mudHz = 300.0f;
    float topDb = 0.0f;
    float warmth = 0.0f;       // 0..1
    float space = 0.0f;        // 0..1 reverb amount
    float tailSec = 2.0f;
    bool bypass = false;
};

class TrackChain {
public:
    void prepare(double sampleRate) {
        fs = sampleRate;
        warm.prepare(fs); rev.prepare(fs);
        for (int c = 0; c < 2; ++c) { hp[c].reset(); mud[c].reset(); top[c].reset(); }
        last = TrackParams(); last.lowCutHz = -1.0f; last.mudDb = 99.0f; last.topDb = 99.0f;
        gain = dbToLin(0.0f); gl = gr = 1.0f;
        wasSpace = false;
        setParams(TrackParams());
    }

    void setParams(const TrackParams& p) {
        if (p.lowCutHz != last.lowCutHz) { auto c = makeHighPass(fs, std::max(20.0f, p.lowCutHz), 0.7071); hp[0].c = hp[1].c = c; }
        if (p.mudDb != last.mudDb || p.mudHz != last.mudHz) { auto c = makePeaking(fs, p.mudHz, 1.0, p.mudDb); mud[0].c = mud[1].c = c; }
        if (p.topDb != last.topDb) { auto c = makeHighShelf(fs, 8000.0, 0.7071, p.topDb); top[0].c = top[1].c = c; }
        warm.setAmount(p.warmth);
        rev.setTail(p.tailSec);
        gainTarget = dbToLin(p.levelDb);
        const float a = (std::min(1.0f, std::max(-1.0f, p.pan)));
        glTarget = a > 0.0f ? std::cos(a * static_cast<float>(kPi) * 0.5f) : 1.0f;      // balance law: centre = unity
        grTarget = a < 0.0f ? std::cos(-a * static_cast<float>(kPi) * 0.5f) : 1.0f;
        wetTarget = p.space > 0.001f ? dbToLin(-24.0f + 24.0f * p.space) : 0.0f;
        const bool on = p.space > 0.001f;
        if (on && !wasSpace) rev.clear();
        wasSpace = on;
        cur = p; last = p;
    }

    // processes in place, returns the highest absolute sample value of this block
    float process(float* l, float* r, int n) {
        float peak = 0.0f;
        for (int i = 0; i < n; ++i) {
            float a = l[i], b = r[i];
            if (!cur.bypass) {
                if (cur.lowCutHz > 20.5f) { a = hp[0].process(a); b = hp[1].process(b); }
                if (cur.mudDb != 0.0f) { a = mud[0].process(a); b = mud[1].process(b); }
                if (cur.topDb != 0.0f) { a = top[0].process(a); b = top[1].process(b); }
                a = warm.process(0, a); b = warm.process(1, b);
                gain += (gainTarget - gain) * 0.002f; gl += (glTarget - gl) * 0.002f; gr += (grTarget - gr) * 0.002f;
                wet += (wetTarget - wet) * 0.002f;
                a *= gain; b *= gain;
                float wl = 0.0f, wr = 0.0f;
                if (cur.space > 0.001f || wet > 1.0e-5f) rev.process(a, b, wl, wr);
                a = a * gl + wl * wet;
                b = b * gr + wr * wet;
            }
            l[i] = a; r[i] = b;
            peak = std::max(peak, std::max(std::fabs(a), std::fabs(b)));
        }
        return peak;
    }

private:
    double fs = 48000.0;
    TrackParams cur, last;
    Biquad hp[2], mud[2], top[2];
    Warmth warm; Reverb rev;
    float gain = 1.0f, gainTarget = 1.0f, gl = 1.0f, gr = 1.0f, glTarget = 1.0f, grTarget = 1.0f, wet = 0.0f, wetTarget = 0.0f;
    bool wasSpace = false;
};

}  // namespace cm
