// CalmMaster DSP core: plain C++ (no JUCE), so it can be tested on its own.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace cm {

constexpr double kPi = 3.14159265358979323846;

inline float dbToLin(float db) { return std::pow(10.0f, db / 20.0f); }
inline float linToDb(float x) { return 20.0f * std::log10(std::max(x, 1.0e-9f)); }

// ---------------------------------------------------------------- biquad filters
struct BiquadCoef { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

struct Biquad {
    BiquadCoef c;
    double z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    inline float process(float x) {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return static_cast<float>(y);
    }
};

inline BiquadCoef normalise(double b0, double b1, double b2, double a0, double a1, double a2) {
    BiquadCoef c;
    c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0;
    return c;
}

inline BiquadCoef makeHighPass(double fs, double f, double q) {
    const double w0 = 2.0 * kPi * f / fs, cw = std::cos(w0), al = std::sin(w0) / (2.0 * q);
    return normalise((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + al, -2 * cw, 1 - al);
}

inline BiquadCoef makeLowPass(double fs, double f, double q) {
    const double w0 = 2.0 * kPi * f / fs, cw = std::cos(w0), al = std::sin(w0) / (2.0 * q);
    return normalise((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + al, -2 * cw, 1 - al);
}

inline BiquadCoef makePeaking(double fs, double f, double q, double db) {
    const double A = std::pow(10.0, db / 40.0);
    const double w0 = 2.0 * kPi * f / fs, cw = std::cos(w0), al = std::sin(w0) / (2.0 * q);
    return normalise(1 + al * A, -2 * cw, 1 - al * A, 1 + al / A, -2 * cw, 1 - al / A);
}

inline BiquadCoef makeHighShelf(double fs, double f, double q, double db) {
    const double A = std::pow(10.0, db / 40.0);
    const double w0 = 2.0 * kPi * f / fs, cw = std::cos(w0), al = std::sin(w0) / (2.0 * q);
    const double sa = 2.0 * std::sqrt(A) * al;
    return normalise(A * ((A + 1) + (A - 1) * cw + sa), -2 * A * ((A - 1) + (A + 1) * cw),
                     A * ((A + 1) + (A - 1) * cw - sa), (A + 1) - (A - 1) * cw + sa,
                     2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - sa);
}

// ---------------------------------------------------------------- loudness meter (ITU-R BS.1770 / EBU R128)
class LoudnessMeter {
public:
    void prepare(double sampleRate) {
        fs = sampleRate;
        // K-weighting: high shelf + high pass (coefficients as used by the standard)
        {
            const double G = 3.999843853973347, Q = 0.7071752369554196, fc = 1681.9744509555319;
            const double K = std::tan(kPi * fc / fs);
            const double Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelfCoef.b0 = (Vh + Vb * K / Q + K * K) / a0;
            shelfCoef.b1 = 2.0 * (K * K - Vh) / a0;
            shelfCoef.b2 = (Vh - Vb * K / Q + K * K) / a0;
            shelfCoef.a1 = 2.0 * (K * K - 1.0) / a0;
            shelfCoef.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {
            const double Q = 0.5003270373253953, fc = 38.13547087613982;
            const double K = std::tan(kPi * fc / fs);
            const double a0 = 1.0 + K / Q + K * K;
            hpCoef.b0 = 1.0; hpCoef.b1 = -2.0; hpCoef.b2 = 1.0;
            hpCoef.a1 = 2.0 * (K * K - 1.0) / a0;
            hpCoef.a2 = (1.0 - K / Q + K * K) / a0;
        }
        for (int ch = 0; ch < 2; ++ch) { shelf[ch].c = shelfCoef; hp[ch].c = hpCoef; }
        subLen = std::max(1, static_cast<int>(std::lround(fs * 0.1)));
        reset();
    }

    void reset() {
        for (int ch = 0; ch < 2; ++ch) { shelf[ch].reset(); hp[ch].reset(); }
        subSum = 0.0; subCount = 0;
        for (double& v : sub) v = 0.0;
        subPos = 0; subFilled = 0;
        for (double& v : shortRing) v = 0.0;
        shortPos = 0; shortFilled = 0;
        for (int i = 0; i < kBins; ++i) { binCount[i] = 0; binZ[i] = 0.0; }
        momentary.store(-120.0f); shortTerm.store(-120.0f); integrated.store(-120.0f);
        resetRequested.store(false);
    }

    void requestReset() { resetRequested.store(true); }

    inline void process(float l, float r) {
        if (resetRequested.load(std::memory_order_relaxed)) reset();
        const float wl = hp[0].process(shelf[0].process(l));
        const float wr = hp[1].process(shelf[1].process(r));
        subSum += static_cast<double>(wl) * wl + static_cast<double>(wr) * wr;   // channel weights are 1 for L and R
        if (++subCount >= subLen) endSub();
    }

    // read from any thread
    float getMomentary() const { return momentary.load(); }
    float getShortTerm() const { return shortTerm.load(); }
    float getIntegrated() const { return integrated.load(); }

    // how much the loudness moves: 95th minus 10th percentile of the gated 400 ms blocks (LU). Call from the thread that calls process().
    float spread() const {
        double zs = 0.0; long long n = 0;
        for (int i = 0; i < kBins; ++i) { zs += binZ[i]; n += binCount[i]; }
        if (n < 10) return 0.0f;
        const double gate = zToLufs(zs / n) - 20.0;
        long long total = 0;
        for (int i = 0; i < kBins; ++i) if ((i / 10.0 - 70.0) >= gate) total += binCount[i];
        if (total < 10) return 0.0f;
        const long long t10 = static_cast<long long>(total * 0.10), t95 = static_cast<long long>(total * 0.95);
        long long run = 0; int b10 = 0, b95 = 0; bool got10 = false;
        for (int i = 0; i < kBins; ++i) {
            if ((i / 10.0 - 70.0) < gate) continue;
            run += binCount[i];
            if (!got10 && run >= t10) { b10 = i; got10 = true; }
            if (run >= t95) { b95 = i; break; }
        }
        return static_cast<float>((b95 - b10) * 0.1);
    }

private:
    static constexpr int kBins = 1000;   // 0.1 LU steps from -70 to +30 LUFS
    static double zToLufs(double z) { return z > 1.0e-12 ? -0.691 + 10.0 * std::log10(z) : -120.0; }

    void endSub() {
        const double z = subSum / subLen;     // mean square of this 100 ms (L and R summed)
        subSum = 0.0; subCount = 0;
        sub[subPos] = z; subPos = (subPos + 1) % 4; subFilled = std::min(subFilled + 1, 4);
        shortRing[shortPos] = z; shortPos = (shortPos + 1) % 30; shortFilled = std::min(shortFilled + 1, 30);
        if (subFilled >= 4) {
            const double z400 = (sub[0] + sub[1] + sub[2] + sub[3]) / 4.0;
            const double lu = zToLufs(z400);
            momentary.store(static_cast<float>(lu));
            if (lu > -70.0) {
                const int bin = std::min(kBins - 1, std::max(0, static_cast<int>((lu + 70.0) * 10.0)));
                binCount[bin]++; binZ[bin] += z400;
            }
            updateIntegrated();
        }
        if (shortFilled >= 30) {
            double s = 0.0;
            for (double v : shortRing) s += v;
            shortTerm.store(static_cast<float>(zToLufs(s / 30.0)));
        }
    }

    void updateIntegrated() {
        double zs = 0.0; long long n = 0;
        for (int i = 0; i < kBins; ++i) { zs += binZ[i]; n += binCount[i]; }
        if (n == 0) { integrated.store(-120.0f); return; }
        const double gate = zToLufs(zs / n) - 10.0;
        double z2 = 0.0; long long n2 = 0;
        for (int i = 0; i < kBins; ++i) {
            if (binCount[i] && (i / 10.0 - 70.0) >= gate) { z2 += binZ[i]; n2 += binCount[i]; }
        }
        integrated.store(n2 ? static_cast<float>(zToLufs(z2 / n2)) : -120.0f);
    }

    double fs = 48000.0;
    BiquadCoef shelfCoef, hpCoef;
    Biquad shelf[2], hp[2];
    int subLen = 4800, subCount = 0;
    double subSum = 0.0;
    double sub[4] = {0, 0, 0, 0};
    int subPos = 0, subFilled = 0;
    double shortRing[30] = {};
    int shortPos = 0, shortFilled = 0;
    long long binCount[kBins] = {};
    double binZ[kBins] = {};
    std::atomic<float> momentary{-120.0f}, shortTerm{-120.0f}, integrated{-120.0f};
    std::atomic<bool> resetRequested{false};
};

// ---------------------------------------------------------------- gentle glue compressor (stereo linked)
class Compressor {
public:
    void prepare(double sampleRate) { fs = sampleRate; grSmooth = 0.0f; setTimes(30.0f, 350.0f); }
    void setTimes(float attackMs, float releaseMs) {
        atk = std::exp(-1.0f / (attackMs * 0.001f * static_cast<float>(fs)));
        rel = std::exp(-1.0f / (releaseMs * 0.001f * static_cast<float>(fs)));
    }
    // amount 0..1 : 0 = off, 1 = firm glue (about 1.8:1, threshold -18 dB)
    void setAmount(float a) {
        amount = std::min(1.0f, std::max(0.0f, a));
        threshDb = -10.0f - 8.0f * amount;
        ratio = 1.15f + 0.65f * amount;
    }
    inline void process(float& l, float& r) {
        if (amount <= 0.0001f) { lastGr = 0.0f; grSmooth = 0.0f; return; }
        const float peak = std::max(std::fabs(l), std::fabs(r));
        const float x = linToDb(peak);
        const float over = x - threshDb;
        float out;
        if (2.0f * over < -kneeDb) out = x;
        else if (2.0f * std::fabs(over) <= kneeDb) {
            const float t = over + kneeDb * 0.5f;
            out = x + (1.0f / ratio - 1.0f) * t * t / (2.0f * kneeDb);
        } else out = threshDb + over / ratio;
        const float target = out - x;                    // <= 0 (dB)
        const float c = (target < grSmooth) ? atk : rel; // more reduction: attack, less: release
        grSmooth = c * grSmooth + (1.0f - c) * target;
        lastGr = grSmooth;
        const float g = dbToLin(grSmooth);
        l *= g; r *= g;
    }
    float lastGr = 0.0f;   // dB (<= 0)
private:
    double fs = 48000.0;
    float atk = 0.99f, rel = 0.999f, grSmooth = 0.0f, amount = 0.0f, threshDb = -12.0f, ratio = 1.0f;
    float kneeDb = 10.0f;
};

// ---------------------------------------------------------------- warmth (soft saturation with a touch of even harmonics)
class Warmth {
public:
    void prepare(double) { x1[0] = x1[1] = y1[0] = y1[1] = 0.0f; }
    void setAmount(float w) {
        amount = std::min(1.0f, std::max(0.0f, w));
        drive = 1.0f + 2.5f * amount;
        bias = 0.12f * amount;
        const float tb = std::tanh(bias);
        norm = 1.0f / (drive * (1.0f - tb * tb));        // unity gain for small signals
    }
    inline float process(int ch, float x) {
        if (amount <= 0.0001f) return x;
        const float s = (std::tanh(drive * x + bias) - std::tanh(bias)) * norm;
        const float y = s - x1[ch] + 0.9995f * y1[ch];   // remove the tiny DC the bias creates
        x1[ch] = s; y1[ch] = y;
        return y;
    }
private:
    float amount = 0.0f, drive = 1.0f, bias = 0.0f, norm = 1.0f;
    float x1[2] = {0, 0}, y1[2] = {0, 0};
};

// ---------------------------------------------------------------- look-ahead brick-wall limiter
class Limiter {
public:
    void prepare(double sampleRate, float lookMs = 3.0f, float releaseMs = 150.0f) {
        fs = sampleRate;
        L = std::max(2, static_cast<int>(std::lround(sampleRate * lookMs * 0.001)));
        D = L - 1;
        dl.assign(D, 0.0f); dr.assign(D, 0.0f);
        tRing.assign(L, 1.0f); bRing.assign(L, 1.0f);
        dPos = tPos = bPos = 0; boxSum = L; s2 = 1.0f;
        relStep = 1.0f - std::exp(-1.0f / (releaseMs * 0.001f * static_cast<float>(sampleRate)));
        setCeilingDb(-1.0f);
    }
    int latency() const { return D; }
    void setCeilingDb(float db) { ceil = dbToLin(db); }

    inline void process(float& l, float& r) {
        const float peak = std::max(std::fabs(l), std::fabs(r));
        const float t = peak > ceil ? ceil / peak : 1.0f;
        tRing[tPos] = t; tPos = (tPos + 1) % L;
        float s = 1.0f;
        for (int i = 0; i < L; ++i) s = std::min(s, tRing[i]);       // lowest gain needed in the look-ahead window
        s2 = (s < s2) ? s : s2 + (s - s2) * relStep;                 // instant attack, soft release
        boxSum += static_cast<double>(s2) - bRing[bPos];
        bRing[bPos] = s2; bPos = (bPos + 1) % L;
        const float g = static_cast<float>(boxSum / L);              // smooth the gain ramp over the look-ahead time
        const float ol = dl[dPos], orr = dr[dPos];
        dl[dPos] = l; dr[dPos] = r; dPos = (dPos + 1) % D;
        l = std::min(ceil, std::max(-ceil, ol * g));
        r = std::min(ceil, std::max(-ceil, orr * g));
        lastGain = g;
    }
    float lastGain = 1.0f;
private:
    double fs = 48000.0;
    int L = 144, D = 143, dPos = 0, tPos = 0, bPos = 0;
    std::vector<float> dl, dr, tRing, bRing;
    double boxSum = 0.0;
    float s2 = 1.0f, relStep = 0.001f, ceil = 0.89f;
};

// ---------------------------------------------------------------- the whole chain
struct Params {
    float lowCutHz = 20.0f;   // 20 = off
    float mudDb = 0.0f, mudHz = 300.0f;
    float topDb = 0.0f;       // soft high shelf at 8 kHz
    float glue = 0.0f;        // 0..1
    float warmth = 0.0f;      // 0..1
    float width = 1.0f;       // 0..1.5
    float loudDb = 0.0f;      // drive into the limiter
    float ceilDb = -1.0f;
    bool bypass = false;
};

class Chain {
public:
    void prepare(double sampleRate) {
        fs = sampleRate;
        comp.prepare(fs); warm.prepare(fs); lim.prepare(fs); meter.prepare(fs);
        for (int c = 0; c < 2; ++c) { hp[c].reset(); mud[c].reset(); top[c].reset(); }
        last = Params(); last.lowCutHz = -1.0f;   // force a coefficient update
        setParams(Params());
    }
    int latency() const { return lim.latency(); }

    void setParams(const Params& p) {
        if (p.lowCutHz != last.lowCutHz) { auto c = makeHighPass(fs, std::max(20.0f, p.lowCutHz), 0.7071); hp[0].c = hp[1].c = c; }
        if (p.mudDb != last.mudDb || p.mudHz != last.mudHz) { auto c = makePeaking(fs, p.mudHz, 1.0, p.mudDb); mud[0].c = mud[1].c = c; }
        if (p.topDb != last.topDb) { auto c = makeHighShelf(fs, 8000.0, 0.7071, p.topDb); top[0].c = top[1].c = c; }
        comp.setAmount(p.glue); warm.setAmount(p.warmth);
        lim.setCeilingDb(p.bypass ? 40.0f : p.ceilDb);
        driveLin = dbToLin(p.loudDb);
        cur = p; last = p;
    }

    // processes in place; returns the biggest gain reduction of this block (dB, <= 0) from compressor + limiter
    float process(float* l, float* r, int n) {
        float worst = 0.0f;
        for (int i = 0; i < n; ++i) {
            float a = l[i], b = r[i];
            if (!cur.bypass) {
                if (cur.lowCutHz > 20.5f) { a = hp[0].process(a); b = hp[1].process(b); }
                if (cur.mudDb != 0.0f) { a = mud[0].process(a); b = mud[1].process(b); }
                if (cur.topDb != 0.0f) { a = top[0].process(a); b = top[1].process(b); }
                comp.process(a, b);
                a = warm.process(0, a); b = warm.process(1, b);
                if (cur.width != 1.0f) {
                    const float m = 0.5f * (a + b), s = 0.5f * (a - b) * cur.width;
                    a = m + s; b = m - s;
                }
                a *= driveLin; b *= driveLin;
            }
            lim.process(a, b);
            if (!cur.bypass) worst = std::min(worst, comp.lastGr + linToDb(lim.lastGain));
            meter.process(a, b);
            l[i] = a; r[i] = b;
        }
        return worst;
    }

    LoudnessMeter meter;
private:
    double fs = 48000.0;
    Params cur, last;
    Biquad hp[2], mud[2], top[2];
    Compressor comp; Warmth warm; Limiter lim;
    float driveLin = 1.0f;
};

}  // namespace cm
