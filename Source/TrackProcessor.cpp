#include "TrackProcessor.h"
#include "TrackEditor.h"

// One starting point per instrument. They are guesses to be tuned by ear.
//                           level  pan  lowcut mud   mudHz top   warm space tail  goalPeak
const std::vector<Role>& CalmTrackProcessor::roles() {
    static const std::vector<Role> list = {
        {"Init (flat)",       0.f,    0.f,  20.f,  0.0f, 300.f,  0.0f,  0.f,  0.f, 2.0f, -12.f},
        {"Piano / Melody",    0.f,    0.f,  80.f, -1.5f, 300.f, -1.0f, 10.f, 18.f, 2.0f, -10.f},
        {"Arp",              -3.f,   25.f, 140.f, -1.0f, 350.f, -2.0f,  5.f, 25.f, 2.5f, -16.f},
        {"Pad",              -4.f,    0.f, 120.f, -2.0f, 250.f, -2.5f, 15.f, 35.f, 4.0f, -18.f},
        {"Bass",             -2.f,    0.f,  25.f, -1.0f, 200.f, -4.0f, 25.f,  0.f, 1.0f, -12.f},
        {"Strings",          -4.f,  -20.f, 120.f, -1.5f, 300.f, -2.0f, 10.f, 30.f, 3.5f, -18.f},
        {"Drums / Perc",     -5.f,    0.f,  60.f, -1.5f, 300.f, -3.0f, 10.f,  8.f, 1.0f, -16.f},
    };
    return list;
}

juce::AudioProcessorValueTreeState::ParameterLayout CalmTrackProcessor::createLayout() {
    using juce::NormalisableRange;
    using juce::ParameterID;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"level", 1}, "Level", NormalisableRange<float>(-24.f, 12.f, 0.1f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"pan", 1}, "Pan", NormalisableRange<float>(-100.f, 100.f, 1.f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"lowcut", 1}, "Low cut", NormalisableRange<float>(20.f, 300.f, 1.f, 0.5f), 20.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"mud", 1}, "Mud cut", NormalisableRange<float>(-6.f, 0.f, 0.1f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"mudhz", 1}, "Mud frequency", NormalisableRange<float>(150.f, 600.f, 1.f, 0.6f), 300.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"top", 1}, "Soft top", NormalisableRange<float>(-6.f, 3.f, 0.1f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"warmth", 1}, "Warmth", NormalisableRange<float>(0.f, 100.f, 1.f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"space", 1}, "Space", NormalisableRange<float>(0.f, 100.f, 1.f), 0.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParameterID{"tail", 1}, "Tail", NormalisableRange<float>(0.5f, 6.f, 0.1f), 2.f));
    layout.add(std::make_unique<juce::AudioParameterBool>(ParameterID{"bypass", 1}, "Bypass", false));
    return layout;
}

CalmTrackProcessor::CalmTrackProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout()) {
    chain.prepare(44100.0);
}

bool CalmTrackProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void CalmTrackProcessor::prepareToPlay(double sampleRate, int) {
    chain.prepare(sampleRate);
    setLatencySamples(0);
}

void CalmTrackProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0) return;

    cm::TrackParams p;
    p.levelDb = get("level");
    p.pan = get("pan") * 0.01f;
    p.lowCutHz = get("lowcut");
    p.mudDb = get("mud");
    p.mudHz = get("mudhz");
    p.topDb = get("top");
    p.warmth = get("warmth") * 0.01f;
    p.space = get("space") * 0.01f;
    p.tailSec = get("tail");
    p.bypass = get("bypass") > 0.5f;
    chain.setParams(p);

    const float peak = chain.process(buffer.getWritePointer(0), buffer.getWritePointer(1), n);
    if (resetPeak.exchange(false)) peakDb.store(-120.0f);
    const float db = cm::linToDb(peak);
    if (db > peakDb.load()) peakDb.store(db);
}

void CalmTrackProcessor::setParam(const char* id, float plainValue) {
    if (auto* p = apvts.getParameter(id)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(plainValue));
        p->endChangeGesture();
    }
}

void CalmTrackProcessor::applyRole(int index) {
    const auto& list = roles();
    if (index < 0 || index >= static_cast<int>(list.size())) return;
    const Role& r = list[static_cast<size_t>(index)];
    currentRole = index;
    setParam("level", r.level);   setParam("pan", r.pan);     setParam("lowcut", r.lowCut);
    setParam("mud", r.mudDb);     setParam("mudhz", r.mudHz); setParam("top", r.topDb);
    setParam("warmth", r.warmth); setParam("space", r.space); setParam("tail", r.tail);
    resetPeak.store(true);
}

void CalmTrackProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty("role", currentRole, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void CalmTrackProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        if (xml->hasTagName(apvts.state.getType())) {
            auto state = juce::ValueTree::fromXml(*xml);
            currentRole = static_cast<int>(state.getProperty("role", 0));
            apvts.replaceState(state);
        }
    }
}

juce::AudioProcessorEditor* CalmTrackProcessor::createEditor() { return new CalmTrackEditor(*this); }

#ifndef CM_NO_FACTORY
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CalmTrackProcessor(); }
#endif
