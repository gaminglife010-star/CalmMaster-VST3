#include "PluginEditor.h"

namespace {
const juce::Colour kBg(0xff14181f), kPanel(0xff1d232d), kAccent(0xff6ea8ff), kText(0xffd8dee9), kMuted(0xff8b96a8), kRef(0xffffa94d);
}

void BandView::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();
    g.setColour(kPanel); g.fillRoundedRectangle(b, 6.0f);
    auto plot = b.reduced(8.0f, 6.0f); plot.removeFromBottom(18.0f);
    const float mid = plot.getCentreY(), scale = plot.getHeight() * 0.5f / 12.0f;     // +-12 dB
    g.setColour(kMuted.withAlpha(0.4f)); g.drawHorizontalLine(static_cast<int>(mid), plot.getX(), plot.getRight());
    const float w = plot.getWidth() / cm::kBands;
    g.setFont(juce::FontOptions(10.5f));
    for (int i = 0; i < cm::kBands; ++i) {
        const float x = plot.getX() + w * i;
        auto bar = [&](float v, juce::Colour c, float off) {
            const float h = juce::jlimit(-12.0f, 12.0f, v) * scale;
            g.setColour(c);
            g.fillRect(juce::Rectangle<float>(x + w * off, h >= 0 ? mid - h : mid, w * 0.32f, std::max(1.5f, std::fabs(h))));
        };
        if (song.valid) bar(song.rel[i], kAccent, 0.14f);
        if (ref.valid) bar(ref.rel[i], kRef, 0.52f);
        g.setColour(kMuted);
        g.drawText(cm::bandName(i), juce::Rectangle<float>(x, plot.getBottom() + 2.0f, w, 14.0f), juce::Justification::centred);
    }
    g.setColour(kAccent); g.fillRect(b.getX() + 10.0f, b.getY() + 6.0f, 8.0f, 8.0f);
    g.setColour(kText); g.setFont(juce::FontOptions(11.0f)); g.drawText("your song", static_cast<int>(b.getX() + 22), static_cast<int>(b.getY() + 3), 70, 14, juce::Justification::left);
    g.setColour(kRef); g.fillRect(b.getX() + 94.0f, b.getY() + 6.0f, 8.0f, 8.0f);
    g.setColour(kText); g.drawText("reference", static_cast<int>(b.getX() + 106), static_cast<int>(b.getY() + 3), 70, 14, juce::Justification::left);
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

    addAndMakeVisible(resetButton);

    meterLabel.setFont(juce::FontOptions(15.0f));
    meterLabel.setColour(juce::Label::textColourId, kText);
    meterLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(meterLabel);
    hintLabel.setFont(juce::FontOptions(14.0f));
    hintLabel.setColour(juce::Label::textColourId, kAccent);
    hintLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(hintLabel);

    resetButton.onClick = [this] { proc.chain.meter.requestReset(); proc.resetAnalysis.store(true); };

    // ---- reference check panel
    loadButton.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser>("Choose a reference track (a song you like)", juce::File(), "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg");
        juce::Component::SafePointer<CalmMasterEditor> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe](const juce::FileChooser& fc) {
                                 if (safe == nullptr) return;
                                 const auto f = fc.getResult();
                                 if (f.existsAsFile()) safe->proc.loadReference(f);
                             });
    };
    clearButton.onClick = [this] { proc.clearReference(); };
    applyButton.onClick = [this] { proc.applySuggestion(suggestion, matchLoud.getToggleState()); };
    matchLoud.setColour(juce::ToggleButton::textColourId, kText);
    refStatus.setColour(juce::Label::textColourId, kMuted);
    refStatus.setJustificationType(juce::Justification::centredLeft);
    metricsLabel.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
    metricsLabel.setColour(juce::Label::textColourId, kText);
    metricsLabel.setJustificationType(juce::Justification::topLeft);
    adviceBox.setMultiLine(true, true);
    adviceBox.setReadOnly(true);
    adviceBox.setCaretVisible(false);
    adviceBox.setScrollbarsShown(true);
    adviceBox.setColour(juce::TextEditor::backgroundColourId, kPanel);
    adviceBox.setColour(juce::TextEditor::textColourId, kText);
    adviceBox.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    adviceBox.setFont(juce::FontOptions(13.5f));
    for (auto* c : std::initializer_list<juce::Component*>{&loadButton, &clearButton, &applyButton, &matchLoud, &refStatus, &metricsLabel, &adviceBox, &bandView})
        addAndMakeVisible(c);

    setSize(kLeftW + 450, 62 + 9 * 36 + 50 + 150);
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
    g.fillRoundedRectangle(10.0f, static_cast<float>(getHeight() - 134), static_cast<float>(kLeftW - 20), 124.0f, 8.0f);
    g.setColour(kRef);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Reference check", kLeftW + 10, 12, 260, 26, juce::Justification::left);
    g.setColour(kMuted.withAlpha(0.35f));
    g.drawVerticalLine(kLeftW - 4, 10.0f, static_cast<float>(getHeight() - 10));
}

void CalmMasterEditor::resized() {
    auto full = getLocalBounds();
    auto right = full.removeFromRight(getWidth() - kLeftW).reduced(10, 10);
    right.removeFromTop(30);
    auto rb = right.removeFromTop(30);
    loadButton.setBounds(rb.removeFromLeft(140));
    rb.removeFromLeft(6);
    clearButton.setBounds(rb.removeFromLeft(60));
    refStatus.setBounds(rb.reduced(6, 0));
    right.removeFromTop(6);
    bandView.setBounds(right.removeFromTop(150));
    right.removeFromTop(6);
    metricsLabel.setBounds(right.removeFromTop(86));
    auto bottom = right.removeFromBottom(32);
    applyButton.setBounds(bottom.removeFromRight(150));
    matchLoud.setBounds(bottom.removeFromLeft(180));
    right.removeFromBottom(6);
    adviceBox.setBounds(right);

    auto area = full.reduced(16);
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
    updateReferencePanel();
}

void CalmMasterEditor::updateReferencePanel() {
    const cm::Result song = proc.songResult.load();
    const cm::Result ref = proc.getReference();
    bandView.set(song, ref);

    const int st = proc.refState.load();
    juce::String status;
    if (st == CalmMasterProcessor::RefBusy) status = "Analysing... " + juce::String(static_cast<int>(proc.refProgress.load() * 100)) + " %";
    else if (st == CalmMasterProcessor::RefReady) status = proc.getReferenceName();
    else if (st == CalmMasterProcessor::RefError) status = "Could not read that file (try WAV or MP3, at least 5 seconds)";
    else status = "No reference loaded";
    refStatus.setText(status, juce::dontSendNotification);

    auto num = [](float v, int d) { return v < -100.0f ? juce::String("--") : juce::String(v, d); };
    juce::String m;
    m << "               your song   reference\n";
    m << "Loudness LUFS  " << num(song.lufs, 1).paddedRight(' ', 10) << "  " << (ref.valid ? num(ref.lufs, 1) : juce::String("--")) << "\n";
    m << "Peak dB        " << num(song.peakDb, 1).paddedRight(' ', 10) << "  " << (ref.valid ? num(ref.peakDb, 1) : juce::String("--")) << "\n";
    m << "Movement LU    " << (song.valid ? juce::String(song.spread, 1) : juce::String("--")).paddedRight(' ', 10) << "  " << (ref.valid ? juce::String(ref.spread, 1) : juce::String("--")) << "\n";
    m << "Width dB       " << (song.valid ? juce::String(song.widthDb, 1) : juce::String("--")).paddedRight(' ', 10) << "  " << (ref.valid ? juce::String(ref.widthDb, 1) : juce::String("--"));
    metricsLabel.setText(m, juce::dontSendNotification);

    suggestion = cm::suggest(song, ref, proc.currentValues());
    juce::String advice;
    for (const auto& n : suggestion.notes) advice << juce::String(n) << "\n\n";
    if (suggestion.ready) advice << "Tip: play the whole song once before you trust these numbers. Press Reset meter to measure again.";
    if (advice != lastAdvice) { lastAdvice = advice; adviceBox.setText(advice, false); }
    applyButton.setEnabled(suggestion.ready && (suggestion.tone || (matchLoud.getToggleState() && suggestion.loudChange)));
}
