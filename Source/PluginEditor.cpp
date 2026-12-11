#include "PluginEditor.h"

namespace {
const juce::Colour kBg(0xff14181f), kPanel(0xff1d232d), kAccent(0xff6ea8ff), kText(0xffd8dee9), kMuted(0xff8b96a8);
}

void CalmMasterEditor::addRow(const juce::String& text, const juce::String& id, const juce::String& suffix, const juce::String& tip) {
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

CalmMasterEditor::CalmMasterEditor(CalmMasterProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    laf.setColourScheme(juce::LookAndFeel_V4::getMidnightColourScheme());
    setLookAndFeel(&laf);

    presetLabel.setText("Preset", juce::dontSendNotification);
    presetLabel.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(presetLabel);
    const auto& list = CalmMasterProcessor::presets();
    for (size_t i = 0; i < list.size(); ++i) presetBox.addItem(list[i].name, static_cast<int>(i) + 1);
    presetBox.setSelectedId(proc.currentPreset + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { proc.applyPreset(presetBox.getSelectedId() - 1); };
    addAndMakeVisible(presetBox);

    addRow("Low cut", "lowcut", " Hz", "Removes rumble. 20 Hz = off. Try 40-70 Hz for piano.");
    addRow("Mud cut", "mud", " dB", "Takes a little out of the boxy low-mid area.");
    addRow("Mud freq", "mudhz", " Hz", "Where the mud cut works (about 250-350 Hz is typical).");
    addRow("Soft top", "top", " dB", "Negative = softer, less harsh highs above 8 kHz.");
    addRow("Glue", "glue", " %", "Very gentle compression that holds the music together.");
    addRow("Warmth", "warmth", " %", "Soft saturation: a warmer, rounder tone.");
    addRow("Width", "width", " %", "100 = unchanged. Lower = narrower, higher = wider.");
    addRow("Loudness", "loud", " dB", "Pushes the level into the limiter. Raise it until the meter reaches your target.");
    addRow("Ceiling", "ceil", " dB", "The highest level the output can reach. -1 dB is safe for Spotify and YouTube.");

    targetLabel.setText("Target", juce::dontSendNotification);
    targetLabel.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(targetLabel);
    targetBox.addItemList(juce::StringArray{"Off", "-14 LUFS", "-16 LUFS", "-18 LUFS"}, 1);
    addAndMakeVisible(targetBox);
    targetAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "target", targetBox);

    bypassButton.setColour(juce::ToggleButton::textColourId, kText);
    addAndMakeVisible(bypassButton);
    bypassAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "bypass", bypassButton);

    resetButton.onClick = [this] { proc.chain.meter.requestReset(); };
    addAndMakeVisible(resetButton);

    meterLabel.setFont(juce::FontOptions(15.0f));
    meterLabel.setColour(juce::Label::textColourId, kText);
    meterLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(meterLabel);
    hintLabel.setFont(juce::FontOptions(14.0f));
    hintLabel.setColour(juce::Label::textColourId, kAccent);
    hintLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(hintLabel);

    setSize(560, 62 + 9 * 36 + 50 + 150);
    startTimerHz(5);
}

CalmMasterEditor::~CalmMasterEditor() { setLookAndFeel(nullptr); }

void CalmMasterEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    g.setColour(kAccent);
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("CalmMaster", 16, 10, 200, 28, juce::Justification::left);
    g.setColour(kMuted);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText("mix + master for relaxing music", 150, 14, 300, 22, juce::Justification::left);
    g.setColour(kPanel);
    g.fillRoundedRectangle(10.0f, static_cast<float>(getHeight() - 134), static_cast<float>(getWidth() - 20), 124.0f, 8.0f);
}

void CalmMasterEditor::resized() {
    auto area = getLocalBounds().reduced(16);
    area.removeFromTop(34);
    auto top = area.removeFromTop(30);
    presetLabel.setBounds(top.removeFromLeft(70));
    presetBox.setBounds(top.removeFromLeft(220));
    bypassButton.setBounds(top.removeFromRight(90));
    area.removeFromTop(8);
    for (auto& r : rows) {
        auto line = area.removeFromTop(36);
        r->label.setBounds(line.removeFromLeft(90));
        r->slider.setBounds(line);
    }
    area.removeFromTop(6);
    auto t = area.removeFromTop(30);
    targetLabel.setBounds(t.removeFromLeft(90));
    targetBox.setBounds(t.removeFromLeft(140));
    resetButton.setBounds(t.removeFromRight(110));
    area.removeFromTop(14);
    meterLabel.setBounds(area.removeFromTop(60).reduced(8, 0));
    hintLabel.setBounds(area.reduced(8, 0));
}

void CalmMasterEditor::timerCallback() {
    auto fmt = [](float v) { return v < -100.0f ? juce::String("--") : juce::String(v, 1); };
    const float integ = proc.chain.meter.getIntegrated();
    const float shortT = proc.chain.meter.getShortTerm();
    const float mom = proc.chain.meter.getMomentary();
    meterLabel.setText("Loudness (after the limiter, LUFS)\n"
                       "Integrated: " + fmt(integ) + "     Short-term: " + fmt(shortT) + "     Momentary: " + fmt(mom) +
                       "\nGain reduction: " + juce::String(-proc.grDb.load(), 1) + " dB",
                       juce::dontSendNotification);

    static const float targets[4] = {0.0f, -14.0f, -16.0f, -18.0f};
    const int ti = targetBox.getSelectedId() - 1;
    juce::String hint;
    if (ti <= 0) hint = "Pick a Target to get a hint. Play the whole song once so the integrated value settles.";
    else if (integ < -100.0f) hint = "Play the song to measure it.";
    else {
        const float diff = targets[ti] - integ;
        if (std::fabs(diff) < 0.5f) hint = "On target. ";
        else if (diff > 0) hint = "Raise Loudness by about " + juce::String(diff, 1) + " dB to reach " + juce::String(targets[ti], 0) + " LUFS. ";
        else hint = "Lower Loudness by about " + juce::String(-diff, 1) + " dB to reach " + juce::String(targets[ti], 0) + " LUFS. ";
        if (proc.grDb.load() < -3.0f) hint += "The limiter is working hard: lower your loudest notes in the mix instead.";
    }
    hintLabel.setText(hint, juce::dontSendNotification);
}
