#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "TrackDsp.h"

struct Role {
    const char* name;
    float level, pan, lowCut, mudDb, mudHz, topDb, warmth, space, tail;
    float goalPeakDb;      // where this kind of track usually peaks, as a starting point
};

class CalmTrackProcessor : public juce::AudioProcessor {
public:
    CalmTrackProcessor();
    ~CalmTrackProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CalmTrack"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static const std::vector<Role>& roles();
    void applyRole(int index);
    int currentRole = 0;

    juce::AudioProcessorValueTreeState apvts;
    cm::TrackChain chain;
    std::atomic<float> peakDb{-120.0f};
    std::atomic<bool> resetPeak{false};

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void setParam(const char* id, float plainValue);
    float get(const char* id) const { return apvts.getRawParameterValue(id)->load(); }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CalmTrackProcessor)
};
