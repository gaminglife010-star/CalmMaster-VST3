#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

class CalmMasterEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit CalmMasterEditor(CalmMasterProcessor&);
    ~CalmMasterEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void addRow(const juce::String& text, const juce::String& id, const juce::String& suffix, const juce::String& tip);

    struct Row {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    CalmMasterProcessor& proc;
    juce::LookAndFeel_V4 laf;
    juce::ComboBox presetBox, targetBox;
    juce::Label presetLabel, targetLabel, meterLabel, hintLabel;
    juce::ToggleButton bypassButton{"Bypass"};
    juce::TextButton resetButton{"Reset meter"};
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> targetAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttach;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CalmMasterEditor)
};
