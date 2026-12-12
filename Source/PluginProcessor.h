#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <mutex>
#include "Dsp.h"
#include "RefDsp.h"

struct Preset {
    const char* name;
    float lowCut, mudDb, mudHz, topDb, glue, warmth, width, loud, ceil;
    int target;   // 0 off, 1 = -14, 2 = -16, 3 = -18 LUFS
};

class CalmMasterProcessor : public juce::AudioProcessor {
public:
    CalmMasterProcessor();
    ~CalmMasterProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CalmMaster"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static const std::vector<Preset>& presets();
    void applyPreset(int index);
    int currentPreset = 0;

    juce::AudioProcessorValueTreeState apvts;
    cm::Chain chain;
    std::atomic<float> grDb{0.0f};

    // ---- v0.2: reference check
    cm::Analyzer songAnalyzer;            // listens to what leaves the plugin
    cm::AtomicResult songResult;          // published for the screen
    std::atomic<bool> resetAnalysis{false};
    void loadReference(const juce::File& file);
    void clearReference();
    cm::Result getReference() const;
    juce::String getReferenceName() const;
    enum RefState { RefNone = 0, RefBusy = 1, RefReady = 2, RefError = 3 };
    std::atomic<int> refState{RefNone};
    std::atomic<float> refProgress{0.0f};
    cm::Current currentValues() const;
    void applySuggestion(const cm::Suggestion& s, bool includeLoudness);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void setParam(const char* id, float plainValue);
    float get(const char* id) const { return apvts.getRawParameterValue(id)->load(); }

    class RefJob;
    std::unique_ptr<RefJob> job;
    mutable std::mutex refMutex;
    cm::Result refResult;
    juce::String refName;
    void stopJob();
    void setRefResult(const cm::Result& r, const juce::String& name);
    int analysisCounter = 0;

    std::vector<float> scratchL, scratchR;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CalmMasterProcessor)
};
