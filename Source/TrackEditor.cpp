#include "TrackEditor.h"

namespace {
const juce::Colour kBg(0xff14181f), kPanel(0xff1d232d), kAccent(0xff7fd6a5), kText(0xffd8dee9), kMuted(0xff8b96a8);
}

void CalmTrackEditor::addRow(const juce::String& text, const juce::String& id, const juce::String& suffix, const juce::String& tip) {
    auto row = std::make_unique<Row>();
    row->label.setText(text, juce::dontSendNotification);
    row->label.setColour(juce::Label::textColourId, kText);
    row->label.setTooltip(tip);
    row->slider.setSliderStyle(juce::Slider::LinearHorizontal);
    row->slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 84, 22);
    row->slider.setTextValueSuffix(suffix);
    row->slider.setColour(juce::Slider::trackColourId, kAccent);
    row->slider.setColour(juce::Slider::thumbColourId, kAccent);
    row->slider.setTooltip(tip);
    row->attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, row->slider);
    addAndMakeVisible(row->label);
    addAndMakeVisible(row->slider);
    rows.push_back(std::move(row));
}

CalmTrackEditor::CalmTrackEditor(CalmTrackProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    laf.setColourScheme(juce::LookAndFeel_V4::getMidnightColourScheme());
    setLookAndFeel(&laf);

    roleLabel.setText("Instrument", juce::dontSendNotification);
    roleLabel.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(roleLabel);
    const auto& list = CalmTrackProcessor::roles();
    for (size_t i = 0; i < list.size(); ++i) roleBox.addItem(list[i].name, static_cast<int>(i) + 1);
    roleBox.setSelectedId(proc.currentRole + 1, juce::dontSendNotification);
    roleBox.onChange = [this] { proc.applyRole(roleBox.getSelectedId() - 1); };
    addAndMakeVisible(roleBox);

    addRow("Level", "level", " dB", "Track volume. Use it to balance this track against the others.");
    addRow("Pan", "pan", " %", "Left (-) or right (+). 0 = centre.");
    addRow("Low cut", "lowcut", " Hz", "Removes low rumble this instrument does not need. 20 Hz = off.");
    addRow("Mud cut", "mud", " dB", "Takes a little out of the boxy low-mids.");
    addRow("Mud freq", "mudhz", " Hz", "Where the mud cut works (about 250-350 Hz is typical).");
    addRow("Soft top", "top", " dB", "Negative = softer, less harsh highs above 8 kHz.");
    addRow("Warmth", "warmth", " %", "Soft saturation: a warmer, rounder tone.");
    addRow("Space", "space", " %", "Built-in reverb amount. 0 = dry.");
    addRow("Tail", "tail", " s", "How long the reverb rings.");

    bypassButton.setColour(juce::ToggleButton::textColourId, kText);
    addAndMakeVisible(bypassButton);
    bypassAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "bypass", bypassButton);

    resetButton.onClick = [this] { proc.resetPeak.store(true); };
    addAndMakeVisible(resetButton);

    peakLabel.setFont(juce::FontOptions(15.0f));
    peakLabel.setColour(juce::Label::textColourId, kText);
    peakLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(peakLabel);
    hintLabel.setFont(juce::FontOptions(14.0f));
    hintLabel.setColour(juce::Label::textColourId, kAccent);
    hintLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(hintLabel);

    setSize(560, 62 + 9 * 36 + 40 + 150);
    startTimerHz(5);
}

CalmTrackEditor::~CalmTrackEditor() { setLookAndFeel(nullptr); }

void CalmTrackEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    g.setColour(kAccent);
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("CalmTrack", 16, 10, 200, 28, juce::Justification::left);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText("one instrument at a time, for relaxing music", 150, 14, 380, 22, juce::Justification::left);
    g.setColour(kPanel);
    g.fillRoundedRectangle(10.0f, static_cast<float>(getHeight() - 134), static_cast<float>(getWidth() - 20), 124.0f, 8.0f);
}

void CalmTrackEditor::resized() {
    auto area = getLocalBounds().reduced(16);
    area.removeFromTop(34);
    auto top = area.removeFromTop(30);
    roleLabel.setBounds(top.removeFromLeft(90));
    roleBox.setBounds(top.removeFromLeft(200));
    bypassButton.setBounds(top.removeFromRight(90));
    area.removeFromTop(8);
    for (auto& r : rows) {
        auto line = area.removeFromTop(36);
        r->label.setBounds(line.removeFromLeft(90));
        r->slider.setBounds(line);
    }
    area.removeFromTop(6);
    resetButton.setBounds(area.removeFromTop(30).removeFromRight(110));
    area.removeFromTop(14);
    peakLabel.setBounds(area.removeFromTop(44).reduced(8, 0));
    hintLabel.setBounds(area.reduced(8, 0));
}

void CalmTrackEditor::timerCallback() {
    const float peak = proc.peakDb.load();
    const auto& role = CalmTrackProcessor::roles()[static_cast<size_t>(juce::jlimit(0, static_cast<int>(CalmTrackProcessor::roles().size()) - 1, proc.currentRole))];
    peakLabel.setText("Loudest peak of this track so far\n" + (peak < -100.0f ? juce::String("--") : juce::String(peak, 1) + " dB"),
                      juce::dontSendNotification);
    juce::String hint;
    if (peak < -100.0f) hint = "Play the loudest part of the song to measure this track.";
    else if (proc.currentRole == 0) hint = "Pick an instrument to get a level goal.";
    else {
        const float diff = role.goalPeakDb - peak;
        const juce::String goal = juce::String(role.goalPeakDb, 0);
        if (peak > -1.0f) hint = "Too loud: lower Level, this track may clip.";
        else if (std::fabs(diff) < 2.0f) hint = "Level is about right for " + juce::String(role.name) + " (goal about " + goal + " dB).";
        else if (diff > 0) hint = "Raise Level by about " + juce::String(diff, 1) + " dB (goal for " + juce::String(role.name) + " is about " + goal + " dB).";
        else hint = "Lower Level by about " + juce::String(-diff, 1) + " dB (goal for " + juce::String(role.name) + " is about " + goal + " dB).";
    }
    hintLabel.setText(hint, juce::dontSendNotification);
}
