// Checks the JUCE wrapper (parameters, presets, state, processing) without a host or a screen.
#include <cstdio>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"
#include "../Source/TrackProcessor.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } \
                              else { std::printf("ok:   "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    CalmMasterProcessor p;
    p.setPlayConfigDetails(2, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    CHECK(p.getLatencySamples() > 0, "latency reported: %d samples", p.getLatencySamples());

    const char* ids[] = {"lowcut", "mud", "mudhz", "top", "glue", "warmth", "width", "loud", "ceil", "target", "bypass"};
    for (auto* id : ids) CHECK(p.apvts.getRawParameterValue(id) != nullptr, "parameter '%s' exists", id);

    for (size_t i = 0; i < CalmMasterProcessor::presets().size(); ++i) {
        p.applyPreset(static_cast<int>(i));
        const auto& s = CalmMasterProcessor::presets()[i];
        CHECK(std::fabs(p.apvts.getRawParameterValue("loud")->load() - s.loud) < 0.11f &&
              std::fabs(p.apvts.getRawParameterValue("glue")->load() - s.glue) < 1.1f &&
              static_cast<int>(p.apvts.getRawParameterValue("target")->load() + 0.5f) == s.target,
              "preset '%s' sets the parameters", s.name);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        float peak = 0.0f; bool bad = false; long long t = 0;
        for (int b = 0; b < 48000 * 20 / 512; ++b) {
            for (int k = 0; k < 512; ++k, ++t) {
                const float v = 0.15f * static_cast<float>(std::sin(2.0 * 3.14159265 * 261.6 * t / 48000.0)
                              + 0.6 * std::sin(2.0 * 3.14159265 * 392.0 * t / 48000.0));
                buf.setSample(0, k, v); buf.setSample(1, k, v * 0.9f);
            }
            p.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch) for (int k = 0; k < 512; ++k) {
                const float v = buf.getSample(ch, k);
                if (!std::isfinite(v)) bad = true;
                peak = std::max(peak, std::fabs(v));
            }
        }
        const float ceilLin = juce::Decibels::decibelsToGain(p.apvts.getRawParameterValue("ceil")->load());
        std::printf("      '%s': peak %.3f, ceiling %.3f, integrated %.1f LUFS\n", s.name, peak, ceilLin, p.chain.meter.getIntegrated());
        CHECK(!bad && peak <= ceilLin + 1e-4f, "preset '%s' output is clean and under the ceiling", s.name);
        p.chain.meter.requestReset();
    }

    p.applyPreset(3);
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    CalmMasterProcessor q;
    q.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    CHECK(q.currentPreset == 3 && std::fabs(q.apvts.getRawParameterValue("warmth")->load() - 45.0f) < 0.6f, "state save and load round trip");


    // ---- v0.2: reference check (write a WAV, load it, measure the song, get advice, apply it)
    {
        const double fs = 44100.0;
        juce::File wav = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("cm_ref_test.wav");
        wav.deleteFile();
        {
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::FileOutputStream> os(wav.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(os.get(), fs, 2, 16, {}, 0));
            os.release();
            juce::AudioBuffer<float> b(2, static_cast<int>(fs * 12));
            juce::Random rnd(5); float lp = 0.0f;
            for (int i = 0; i < b.getNumSamples(); ++i) {
                lp += 0.15f * (rnd.nextFloat() * 2.0f - 1.0f - lp) ;        // dark, soft noise-like "music"
                const float v = 0.5f * lp;
                b.setSample(0, i, v); b.setSample(1, i, v * 0.9f);
            }
            w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
        }
        CalmMasterProcessor p;
        p.setPlayConfigDetails(2, 2, 48000.0, 512);
        p.prepareToPlay(48000.0, 512);
        p.applyPreset(0);
        p.loadReference(wav);
        for (int i = 0; i < 200 && p.refState.load() == CalmMasterProcessor::RefBusy; ++i) juce::Thread::sleep(50);
        CHECK(p.refState.load() == CalmMasterProcessor::RefReady, "reference file was analysed");
        const auto ref = p.getReference();
        CHECK(ref.valid && ref.seconds > 10.0f && ref.lufs < -5.0f, "reference result: %.1f s, %.1f LUFS", ref.seconds, ref.lufs);
        CHECK(ref.rel[4] > ref.rel[7] + 3.0f, "the dark reference is much weaker at the top than around 1 kHz (%.1f vs %.1f dB)", ref.rel[4], ref.rel[7]);

        // play a much brighter "song" through the plugin
        juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer midi; juce::Random rnd(9);
        for (int bk = 0; bk < 48000 * 14 / 512; ++bk) {
            for (int k = 0; k < 512; ++k) { const float v = 0.15f * (rnd.nextFloat() * 2.0f - 1.0f); buf.setSample(0, k, v); buf.setSample(1, k, v); }
            p.processBlock(buf, midi);
        }
        juce::Thread::sleep(20);
        const auto song = p.songResult.load();
        CHECK(song.valid && song.seconds > 10.0f, "song was measured while playing (%.1f s, %.1f LUFS)", song.seconds, song.lufs);
        const auto sg = cm::suggest(song, ref, p.currentValues());
        for (const auto& n : sg.notes) std::printf("      advice: %s\n", n.c_str());
        CHECK(sg.ready && sg.tone && sg.topDb < p.currentValues().topDb, "advice lowers Soft top for a brighter song (%.1f dB)", sg.topDb);
        const float before = p.apvts.getRawParameterValue("top")->load();
        p.applySuggestion(sg, false);
        CHECK(p.apvts.getRawParameterValue("top")->load() < before - 0.5f, "Apply suggestions moves Soft top (%.1f -> %.1f)", before, p.apvts.getRawParameterValue("top")->load());
        juce::MemoryBlock mb; p.getStateInformation(mb);
        CalmMasterProcessor q; q.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        CHECK(q.getReference().valid && std::fabs(q.getReference().lufs - ref.lufs) < 0.01f && q.getReferenceName() == "cm_ref_test.wav", "reference is remembered in the saved state");
        p.clearReference();
        CHECK(!p.getReference().valid && p.refState.load() == CalmMasterProcessor::RefNone, "Clear removes the reference");
        wav.deleteFile();
    }

    // ---- CalmTrack
    {
        CalmTrackProcessor t;
        t.setPlayConfigDetails(2, 2, 48000.0, 512);
        t.prepareToPlay(48000.0, 512);
        const char* tids[] = {"level", "pan", "lowcut", "mud", "mudhz", "top", "warmth", "space", "tail", "bypass"};
        for (auto* id : tids) CHECK(t.apvts.getRawParameterValue(id) != nullptr, "CalmTrack parameter '%s' exists", id);
        for (size_t i = 0; i < CalmTrackProcessor::roles().size(); ++i) {
            t.applyRole(static_cast<int>(i));
            const auto& r = CalmTrackProcessor::roles()[i];
            CHECK(std::fabs(t.apvts.getRawParameterValue("space")->load() - r.space) < 1.1f &&
                  std::fabs(t.apvts.getRawParameterValue("level")->load() - r.level) < 0.11f, "role '%s' sets the parameters", r.name);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            bool bad = false; long long k0 = 0;
            for (int b = 0; b < 48000 * 6 / 512; ++b) {
                for (int k = 0; k < 512; ++k, ++k0) {
                    const float v = (k0 < 48000) ? 0.2f * static_cast<float>(std::sin(2.0 * 3.14159265 * 330.0 * k0 / 48000.0)) : 0.0f;
                    buf.setSample(0, k, v); buf.setSample(1, k, v);
                }
                t.processBlock(buf, midi);
                for (int ch = 0; ch < 2; ++ch) for (int k = 0; k < 512; ++k) if (!std::isfinite(buf.getSample(ch, k))) bad = true;
            }
            std::printf("      '%s': loudest peak %.1f dB\n", r.name, t.peakDb.load());
            CHECK(!bad && t.peakDb.load() < 0.0f, "role '%s' processes cleanly", r.name);
        }
        t.applyRole(3);
        juce::MemoryBlock mb; t.getStateInformation(mb);
        CalmTrackProcessor u; u.setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        CHECK(u.currentRole == 3, "CalmTrack state save and load round trip");
        if (const char* shot = std::getenv("CM_SCREENSHOT")) {
            t.applyRole(2);
            std::unique_ptr<juce::AudioProcessorEditor> ed(t.createEditor());
            ed->setVisible(true);
            juce::Thread::sleep(100);
            auto img = ed->createComponentSnapshot(ed->getLocalBounds());
            juce::File f(juce::String(shot).replace(".png", "_track.png")); f.deleteFile();
            juce::FileOutputStream out(f);
            juce::PNGImageFormat().writeImageToStream(img, out);
        }
    }
    if (const char* shot = std::getenv("CM_SCREENSHOT")) {     // optional: draw the editor to a PNG
        p.applyPreset(1);
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        ed->setVisible(true);
        juce::MessageManager::getInstance(); juce::Thread::sleep(100);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds());
        juce::File f(shot); f.deleteFile();
        juce::FileOutputStream out(f);
        juce::PNGImageFormat().writeImageToStream(img, out);
        std::printf("screenshot written: %d x %d\n", img.getWidth(), img.getHeight());
    }
    std::printf("\n%s (%d failures)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
