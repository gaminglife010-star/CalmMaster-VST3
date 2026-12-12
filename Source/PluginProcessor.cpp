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

// reads a music file in the background and measures it
class CalmMasterProcessor::RefJob : public juce::Thread {
public:
    RefJob(CalmMasterProcessor& p, const juce::File& f) : juce::Thread("CalmMaster reference"), proc(p), file(f) {}
    void run() override {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
        if (reader == nullptr || reader->sampleRate < 8000.0 || reader->lengthInSamples < reader->sampleRate * 5) {
            proc.refState.store(RefError);
            return;
        }
        cm::Analyzer a;
        a.prepare(reader->sampleRate);
        const int block = 16384;
        const juce::int64 maxSamples = static_cast<juce::int64>(reader->sampleRate * 600.0);   // first 10 minutes
        const juce::int64 total = std::min(reader->lengthInSamples, maxSamples);
        juce::AudioBuffer<float> buf(2, block);
        for (juce::int64 pos = 0; pos < total; pos += block) {
            if (threadShouldExit()) return;
            const int n = static_cast<int>(std::min<juce::int64>(block, total - pos));
            buf.clear();
            reader->read(&buf, 0, n, pos, true, true);
            const float* l = buf.getReadPointer(0);
            const float* r = reader->numChannels > 1 ? buf.getReadPointer(1) : l;
            for (int i = 0; i < n; ++i) a.process(l[i], r[i]);
            proc.refProgress.store(static_cast<float>(pos) / static_cast<float>(total));
        }
        const cm::Result res = a.result();
        if (!res.valid) { proc.refState.store(RefError); return; }
        proc.setRefResult(res, file.getFileName());
    }
private:
    CalmMasterProcessor& proc;
    juce::File file;
};

CalmMasterProcessor::~CalmMasterProcessor() { stopJob(); }

void CalmMasterProcessor::stopJob() {
    if (job) { job->stopThread(3000); job.reset(); }
}

void CalmMasterProcessor::setRefResult(const cm::Result& r, const juce::String& name) {
    { std::lock_guard<std::mutex> g(refMutex); refResult = r; refName = name; }
    refState.store(RefReady);
}

void CalmMasterProcessor::loadReference(const juce::File& file) {
    stopJob();
    refProgress.store(0.0f);
    refState.store(RefBusy);
    { std::lock_guard<std::mutex> g(refMutex); refName = file.getFileName(); refResult = cm::Result(); }
    job = std::make_unique<RefJob>(*this, file);
    job->startThread();
}

void CalmMasterProcessor::clearReference() {
    stopJob();
    { std::lock_guard<std::mutex> g(refMutex); refResult = cm::Result(); refName = ""; }
    refState.store(RefNone);
}

cm::Result CalmMasterProcessor::getReference() const { std::lock_guard<std::mutex> g(refMutex); return refResult; }
juce::String CalmMasterProcessor::getReferenceName() const { std::lock_guard<std::mutex> g(refMutex); return refName; }

cm::Current CalmMasterProcessor::currentValues() const {
    cm::Current c;
    c.lowCut = get("lowcut"); c.mudDb = get("mud"); c.topDb = get("top");
    c.width = get("width"); c.glue = get("glue"); c.loud = get("loud");
    return c;
}

void CalmMasterProcessor::applySuggestion(const cm::Suggestion& s, bool includeLoudness) {
    if (!s.ready) return;
    if (s.tone) {
        setParam("lowcut", s.lowCut); setParam("mud", s.mudDb); setParam("top", s.topDb);
        setParam("width", s.width);   setParam("glue", s.glue);
    }
    if (includeLoudness && s.loudChange) setParam("loud", s.loud);
}

CalmMasterProcessor::CalmMasterProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout()) {
    chain.prepare(44100.0);
    songAnalyzer.prepare(44100.0);
}

bool CalmMasterProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void CalmMasterProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    chain.prepare(sampleRate);
    songAnalyzer.prepare(sampleRate);
    analysisCounter = 0;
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

    if (resetAnalysis.exchange(false)) songAnalyzer.reset();
    const float* ol = buffer.getReadPointer(0);
    const float* orr = buffer.getReadPointer(1);
    for (int i = 0; i < n; ++i) songAnalyzer.process(ol[i], orr[i]);
    analysisCounter += n;
    if (analysisCounter >= 24000) { analysisCounter = 0; songResult.store(songAnalyzer.result()); }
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
    {
        std::lock_guard<std::mutex> g(refMutex);
        if (refResult.valid) {
            juce::String d(refResult.seconds, 2);
            d << " " << juce::String(refResult.lufs, 3) << " " << juce::String(refResult.peakDb, 3) << " "
              << juce::String(refResult.spread, 3) << " " << juce::String(refResult.widthDb, 3);
            for (int i = 0; i < cm::kBands; ++i) d << " " << juce::String(refResult.rel[i], 3);
            state.setProperty("refData", d, nullptr);
            state.setProperty("refName", refName, nullptr);
        }
    }
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void CalmMasterProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        if (xml->hasTagName(apvts.state.getType())) {
            auto state = juce::ValueTree::fromXml(*xml);
            currentPreset = static_cast<int>(state.getProperty("preset", 0));
            const juce::String d = state.getProperty("refData", "").toString();
            const juce::String nm = state.getProperty("refName", "").toString();
            state.removeProperty("refData", nullptr);
            state.removeProperty("refName", nullptr);
            apvts.replaceState(state);
            auto tok = juce::StringArray::fromTokens(d, " ", "");
            if (tok.size() == 5 + cm::kBands) {
                cm::Result r; r.valid = true;
                r.seconds = tok[0].getFloatValue(); r.lufs = tok[1].getFloatValue(); r.peakDb = tok[2].getFloatValue();
                r.spread = tok[3].getFloatValue(); r.widthDb = tok[4].getFloatValue();
                for (int i = 0; i < cm::kBands; ++i) r.rel[i] = tok[5 + i].getFloatValue();
                stopJob();
                setRefResult(r, nm);
            }
        }
    }
}

juce::AudioProcessorEditor* CalmMasterProcessor::createEditor() { return new CalmMasterEditor(*this); }

#ifndef CM_NO_FACTORY
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CalmMasterProcessor(); }
#endif
