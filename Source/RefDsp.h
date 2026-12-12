// CalmMaster v0.2: analysis of a song (or a reference file) and advice on how to move the controls.
#pragma once
#include <string>
#include <vector>
#include "Dsp.h"

namespace cm {

constexpr int kBands = 8;
inline const char* bandName(int i) {
    static const char* n[kBands] = {"30-90", "90-180", "180-360", "360-720", "0.7-1.4k", "1.4-2.9k", "2.9-5.8k", "5.8-11k"};
    return n[i];
}

struct Result {
    bool valid = false;
    float seconds = 0.0f;        // how much music was analysed (silence is skipped)
    float lufs = -120.0f;        // integrated loudness
    float peakDb = -120.0f;
    float spread = 0.0f;         // loudness movement (LU)
    float widthDb = -60.0f;      // side level relative to mid level
    float rel[kBands] = {};      // tone balance in dB, average of the 8 bands = 0
};

class Analyzer {
public:
    void prepare(double sampleRate) {
        fs = sampleRate;
        static const double edges[kBands + 1] = {30, 90, 180, 360, 720, 1440, 2880, 5760, 11520};
        for (int b = 0; b < kBands; ++b) {
            const double hi = std::min(edges[b + 1], fs * 0.45);
            hp[b].c = makeHighPass(fs, edges[b], 0.7071);
            lp[b].c = makeLowPass(fs, hi, 0.7071);
        }
        meter.prepare(fs);
        blockLen = std::max(1, static_cast<int>(std::lround(fs * 0.1)));
        reset();
    }

    void reset() {
        for (int b = 0; b < kBands; ++b) { hp[b].reset(); lp[b].reset(); bandAcc[b] = 0.0; blkBand[b] = 0.0; }
        meter.reset();
        midAcc = sideAcc = blkMid = blkSide = 0.0;
        cnt = 0; included = 0; peak = 0.0f;
    }

    inline void process(float l, float r) {
        meter.process(l, r);
        peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
        const float mid = 0.5f * (l + r), side = 0.5f * (l - r);
        blkMid += static_cast<double>(mid) * mid; blkSide += static_cast<double>(side) * side;
        for (int b = 0; b < kBands; ++b) {
            const float y = lp[b].process(hp[b].process(mid));
            blkBand[b] += static_cast<double>(y) * y;
        }
        if (++cnt >= blockLen) endBlock();
    }

    Result result() const {
        Result r;
        r.seconds = static_cast<float>(included * 0.1);
        r.valid = included >= 30;                       // at least 3 seconds of music
        if (included == 0) return r;
        double db[kBands]; double mean = 0.0;
        for (int b = 0; b < kBands; ++b) { db[b] = 10.0 * std::log10(bandAcc[b] / included + 1.0e-12); mean += db[b]; }
        mean /= kBands;
        for (int b = 0; b < kBands; ++b) r.rel[b] = static_cast<float>(db[b] - mean);
        r.widthDb = std::max(-40.0f, static_cast<float>(10.0 * std::log10((sideAcc + 1.0e-12) / (midAcc + 1.0e-12))));
        r.lufs = meter.getIntegrated();
        r.spread = meter.spread();
        r.peakDb = linToDb(peak);
        return r;
    }

    LoudnessMeter meter;

private:
    void endBlock() {
        const double ms = (blkMid + blkSide) / blockLen;     // mean square of the 100 ms block
        if (ms > 1.0e-6) {                                   // skip silence (below -60 dB)
            midAcc += blkMid / blockLen; sideAcc += blkSide / blockLen;
            for (int b = 0; b < kBands; ++b) bandAcc[b] += blkBand[b] / blockLen;
            ++included;
        }
        blkMid = blkSide = 0.0;
        for (int b = 0; b < kBands; ++b) blkBand[b] = 0.0;
        cnt = 0;
    }

    double fs = 48000.0;
    Biquad hp[kBands], lp[kBands];
    double bandAcc[kBands] = {}, blkBand[kBands] = {};
    double midAcc = 0.0, sideAcc = 0.0, blkMid = 0.0, blkSide = 0.0;
    int blockLen = 4800, cnt = 0;
    long long included = 0;
    float peak = 0.0f;
};

// lets the audio thread publish a result that the screen can read safely
struct AtomicResult {
    std::atomic<bool> valid{false};
    std::atomic<float> seconds{0}, lufs{-120}, peakDb{-120}, spread{0}, widthDb{-60};
    std::atomic<float> rel[kBands];
    AtomicResult() { for (auto& v : rel) v.store(0.0f); }
    void store(const Result& r) {
        seconds.store(r.seconds); lufs.store(r.lufs); peakDb.store(r.peakDb); spread.store(r.spread); widthDb.store(r.widthDb);
        for (int i = 0; i < kBands; ++i) rel[i].store(r.rel[i]);
        valid.store(r.valid);
    }
    Result load() const {
        Result r; r.valid = valid.load(); r.seconds = seconds.load(); r.lufs = lufs.load(); r.peakDb = peakDb.load();
        r.spread = spread.load(); r.widthDb = widthDb.load();
        for (int i = 0; i < kBands; ++i) r.rel[i] = rel[i].load();
        return r;
    }
};

// ---------------------------------------------------------------- advice
struct Current { float lowCut = 20, mudDb = 0, topDb = 0, width = 100, glue = 0, loud = 0; };

struct Suggestion {
    bool ready = false;
    float lowCut = 20, mudDb = 0, topDb = 0, width = 100, glue = 0, loud = 0;   // proposed values
    bool tone = false;                  // lowCut / mudDb / topDb / width / glue change
    bool loudChange = false;            // loud changes
    std::vector<std::string> notes;
};

inline float roundTo(float v, float step) { return std::round(v / step) * step; }
inline float clampf(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }
inline std::string fmt1(float v) { char b[32]; std::snprintf(b, sizeof(b), "%.1f", static_cast<double>(v)); return b; }

inline Suggestion suggest(const Result& song, const Result& ref, const Current& c) {
    Suggestion s;
    s.lowCut = c.lowCut; s.mudDb = c.mudDb; s.topDb = c.topDb; s.width = c.width; s.glue = c.glue; s.loud = c.loud;
    if (!ref.valid) { s.notes.push_back("Load a reference track first."); return s; }
    if (!song.valid || song.seconds < 10.0f) { s.notes.push_back("Play your song (at least 10 seconds of music, ideally the whole song) so I can measure it."); return s; }
    s.ready = true;

    float d[kBands];
    for (int i = 0; i < kBands; ++i) d[i] = song.rel[i] - ref.rel[i];     // + = your song has more
    const float lowD = 0.5f * (d[0] + d[1]), mudD = 0.5f * (d[2] + d[3]), midD = 0.5f * (d[4] + d[5]), hiD = 0.5f * (d[6] + d[7]);

    if (lowD > 2.0f) {
        s.lowCut = clampf(roundTo(c.lowCut + (lowD > 4.0f ? 20.0f : 10.0f), 1.0f), 20.0f, 200.0f); s.tone = true;
        s.notes.push_back("Bass: your song has " + fmt1(lowD) + " dB more low end (under 180 Hz) than the reference. Low cut goes up to " + fmt1(s.lowCut) + " Hz.");
    } else if (lowD < -3.0f) {
        if (c.lowCut > 30.0f) { s.lowCut = clampf(c.lowCut - 10.0f, 20.0f, 200.0f); s.tone = true; }
        s.notes.push_back("Bass: your song has " + fmt1(-lowD) + " dB less low end than the reference." +
                          (c.lowCut > 30.0f ? " Low cut goes down a little." : " Raise the bass level (CalmTrack Bass or Pianoteq)."));
    }
    if (mudD > 1.5f) {
        s.mudDb = clampf(roundTo(c.mudDb - std::min(3.0f, mudD * 0.6f), 0.1f), -6.0f, 0.0f); s.tone = true;
        s.notes.push_back("Boxy low-mids: your song has " + fmt1(mudD) + " dB more at 180-720 Hz than the reference. Mud cut goes to " + fmt1(s.mudDb) + " dB.");
    } else if (mudD < -1.5f && c.mudDb < 0.0f) {
        s.mudDb = clampf(roundTo(c.mudDb + std::min(2.0f, -mudD * 0.5f), 0.1f), -6.0f, 0.0f); s.tone = true;
        s.notes.push_back("Low-mids: your song is thinner than the reference at 180-720 Hz. Mud cut eases to " + fmt1(s.mudDb) + " dB.");
    }
    if (hiD > 1.5f) {
        s.topDb = clampf(roundTo(c.topDb - std::min(4.0f, hiD * 0.7f), 0.1f), -6.0f, 3.0f); s.tone = true;
        s.notes.push_back("Highs: your song is " + fmt1(hiD) + " dB brighter than the reference above 2.9 kHz (this is what can sound hard). Soft top goes to " + fmt1(s.topDb) + " dB.");
    } else if (hiD < -1.5f) {
        s.topDb = clampf(roundTo(c.topDb + std::min(3.0f, -hiD * 0.7f), 0.1f), -6.0f, 3.0f); s.tone = true;
        s.notes.push_back("Highs: your song is " + fmt1(-hiD) + " dB darker than the reference above 2.9 kHz. Soft top goes to " + fmt1(s.topDb) + " dB.");
    }
    if (std::fabs(midD) > 3.0f)
        s.notes.push_back(std::string("Mids (0.7-2.9 kHz): your song is ") + fmt1(std::fabs(midD)) + " dB " + (midD > 0 ? "stronger" : "weaker") +
                          " than the reference. CalmMaster has no mid control: change it with Level or Mud cut on the instrument tracks (CalmTrack) or in Pianoteq.");
    const float wd = song.widthDb - ref.widthDb;
    if (std::fabs(wd) > 2.0f) {
        s.width = clampf(std::round(c.width * std::pow(10.0f, -wd / 20.0f)), 50.0f, 150.0f); s.tone = true;
        s.notes.push_back(std::string("Width: your song is ") + (wd > 0 ? "wider" : "narrower") + " than the reference. Width goes to " + fmt1(s.width) + " %.");
    }
    const float sd = song.spread - ref.spread;
    if (sd < -1.5f && c.glue > 0.0f) {
        s.glue = clampf(c.glue - 10.0f, 0.0f, 100.0f); s.tone = true;
        s.notes.push_back("Dynamics: your song moves " + fmt1(-sd) + " LU less than the reference (more squeezed). Glue goes down to " + fmt1(s.glue) + " %.");
    } else if (sd > 2.0f) {
        s.glue = clampf(c.glue + 10.0f, 0.0f, 100.0f); s.tone = true;
        s.notes.push_back("Dynamics: your song moves " + fmt1(sd) + " LU more than the reference. Glue goes up to " + fmt1(s.glue) + " %.");
    }
    const float dl = ref.lufs - song.lufs;
    if (std::fabs(dl) >= 1.0f) {
        s.loud = clampf(roundTo(c.loud + dl, 0.1f), 0.0f, 15.0f); s.loudChange = std::fabs(s.loud - c.loud) > 0.05f;
        s.notes.push_back(std::string("Loudness: the reference is ") + fmt1(std::fabs(dl)) + " LU " + (dl > 0 ? "louder" : "quieter") +
                          " than your song. Tick 'Also match loudness' to move Loudness to " + fmt1(s.loud) + " dB.");
    } else {
        s.notes.push_back("Loudness: matches the reference (within 1 LU).");
    }
    if (!s.tone) s.notes.insert(s.notes.begin(), "Tone: your song is close to the reference.");
    return s;
}

}  // namespace cm
