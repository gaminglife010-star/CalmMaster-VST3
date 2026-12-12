#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

// bars for the tone balance of your song (blue) and the reference (orange)
class BandView : public juce::Component {
public:
    void set(const cm::Result& s, const cm::Result& r) { song = s; ref = r; repaint(); }
    void paint(juce::Graphics& g) override;
private:
    cm::Result song, ref;
};

class CalmMasterEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit CalmMasterEditor(CalmMasterProcessor&);
    ~CalmMasterEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateReferencePanel();
    void addRow(const juce::String& text, const juce::String& id, const juce::String& suffix, const juce::String& tip);

    struct Row {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    static constexpr int kLeftW = 560;

    CalmMasterProcessor& proc;
    juce::LookAndFeel_V4 laf;
    juce::ComboBox presetBox, targetBox;
    juce::Label presetLabel, targetLabel, meterLabel, hintLabel;
    juce::ToggleButton bypassButton{"Bypass"};
    juce::TextButton resetButton{"Reset meter"};
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> targetAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttach;

    // reference check
    juce::TextButton loadButton{"Load reference..."}, clearButton{"Clear"}, applyButton{"Apply suggestions"};
    juce::ToggleButton matchLoud{"Also match loudness"};
    juce::Label refStatus, metricsLabel;
    juce::TextEditor adviceBox;
    BandView bandView;
    std::unique_ptr<juce::FileChooser> chooser;
    cm::Suggestion suggestion;
    juce::String lastAdvice;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CalmMasterEditor)
};
