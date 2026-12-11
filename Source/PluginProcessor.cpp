#include "PluginProcessor.h"
#include "PluginEditor.h"

// Starting points for relaxing music. They are guesses to be tuned by ear.
//                          lowcut mud   mudHz top   glue warm width loud ceil target
const std::vector<Preset>& CalmMasterProcessor::presets() {
    static const std::vector<Preset> list = {
        {"Init (flat)",        20.f,  0.0f, 300.f,  0.0f,   0.f,  0.f, 100.f,  0.f, -1.0f, 0},
        {"Calm Piano",         45.f, -1.5f, 300.f, -1.0f,  25.f, 15.f, 100.f,  6.f, -1.0f, 2},
        {"Piano + Nature",     55.f, -2.0f, 280.f, -1.5f,  30.f, 20.f, 110.f,  5.f, -1.0f, 2},
        {"Lofi",               70.f, -1.0f, 350.f, -3.0f,  35.f, 45.f,  95.f,  7.f, -1.0f, 1},
        {"Sleep / Study",      60.f, -2.0f, 300.f, -2.5f,  20.f, 15.f, 100.f,  3.f, -1.0f, 3},
    };
    return list;
}

juce::AudioProcessorValueTreeState::ParameterLayout CalmMasterProcessor::createLayout() {
    using juce::NormalisableRange;
    using juce::ParameterID;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"lowcut", 1}, "Low cut",
        NormalisableRange<float>(20.f, 200.f, 1.f, 0.5f), 20.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"mud", 1}, "Mud cut",
        NormalisableRange<float>(-6.f, 0.f, 0.1f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"mudhz", 1}, "Mud frequency",
        NormalisableRange<float>(150.f, 600.f, 1.f, 0.6f), 300.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"top", 1}, "Soft top",
        NormalisableRange<float>(-6.f, 3.f, 0.1f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"glue", 1}, "Glue",
        NormalisableRange<float>(0.f, 100.f, 1.f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"warmth", 1}, "Warmth",
        NormalisableRange<float>(0.f, 100.f, 1.f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"width", 1}, "Width",
        NormalisableRange<float>(0.f, 150.f, 1.f), 100.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"loud", 1}, "Loudness",
        NormalisableRange<float>(0.f, 15.f, 0.1f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"ceil", 1}, "Ceiling",
        NormalisableRange<float>(-3.f, -0.1f, 0.1f), -1.f));
    layout.add(std::make_unique<juce::AudioParameterChoice>(ParameterID{"target", 1}, "Target",
        juce::StringArray{"Off", "-14 LUFS", "-16 LUFS", "-18 LUFS"}, 0));
    layout.add(std::make_unique<juce::AudioParameterBool>(ParameterID{"bypass", 1}, "Bypass", false));
    return layout;
}

CalmMasterProcessor::CalmMasterProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout()) {
    chain.prepare(44100.0);
}

bool CalmMasterProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void CalmMasterProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    chain.prepare(sampleRate);
    setLatencySamples(chain.latency());
    scratchL.assign(static_cast<size_t>(std::max(1, samplesPerBlock)), 0.0f);
    scratchR = scratchL;
}

void CalmMasterProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0) return;

    cm::Params p;
    p.lowCutHz = get("lowcut");
    p.mudDb = get("mud");
    p.mudHz = get("mudhz");
    p.topDb = get("top");
    p.glue = get("glue") * 0.01f;
    p.warmth = get("warmth") * 0.01f;
    p.width = get("width") * 0.01f;
    p.loudDb = get("loud");
    p.ceilDb = get("ceil");
    p.bypass = get("bypass") > 0.5f;
    chain.setParams(p);

    const float gr = chain.process(buffer.getWritePointer(0), buffer.getWritePointer(1), n);
    grDb.store(gr);
}

void CalmMasterProcessor::setParam(const char* id, float plainValue) {
    if (auto* p = apvts.getParameter(id)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(plainValue));
        p->endChangeGesture();
    }
}

void CalmMasterProcessor::applyPreset(int index) {
    const auto& list = presets();
    if (index < 0 || index >= static_cast<int>(list.size())) return;
    const Preset& s = list[static_cast<size_t>(index)];
    currentPreset = index;
    setParam("lowcut", s.lowCut);  setParam("mud", s.mudDb);   setParam("mudhz", s.mudHz);
    setParam("top", s.topDb);      setParam("glue", s.glue);   setParam("warmth", s.warmth);
    setParam("width", s.width);    setParam("loud", s.loud);   setParam("ceil", s.ceil);
    setParam("target", static_cast<float>(s.target));
}

void CalmMasterProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty("preset", currentPreset, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void CalmMasterProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        if (xml->hasTagName(apvts.state.getType())) {
            auto state = juce::ValueTree::fromXml(*xml);
            currentPreset = static_cast<int>(state.getProperty("preset", 0));
            apvts.replaceState(state);
        }
    }
}

juce::AudioProcessorEditor* CalmMasterProcessor::createEditor() { return new CalmMasterEditor(*this); }

#ifndef CM_NO_FACTORY
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CalmMasterProcessor(); }
#endif
