#include "PluginProcessor.h"
#include "PluginEditor.h"

using APF = juce::AudioParameterFloat;
using Range = juce::NormalisableRange<float>;

static juce::AudioParameterFloatAttributes hz()
{
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
        if (std::abs(v) < 0.005f) v = 0.f;
        return std::abs(v) >= 1000.f ? juce::String(v / 1000.f, 2) + " kHz" : juce::String(v, std::abs(v) < 10.f ? 2 : 1) + " Hz";
    });
}

static Range logRange(float lo, float hi)
{
    return Range(lo, hi,
                 [](float a, float b, float t) { return a * std::pow(b / a, t); },
                 [](float a, float b, float v) { return std::log(v / a) / std::log(b / a); },
                 [](float, float, float v) { return v; });
}

juce::AudioProcessorValueTreeState::ParameterLayout CrystalShiftProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto detuneRange = Range(-1000.f, 1000.f, 0.01f);
    detuneRange.skew = 0.4f;
    detuneRange.symmetricSkew = true;

    l.add(std::make_unique<APF>(juce::ParameterID { "detune", 1 }, "Detune", detuneRange, 0.f, hz()));
    l.add(std::make_unique<APF>(juce::ParameterID { "spread", 1 }, "Stereo Spread", Range(0.f, 50.f, 0.01f, 0.4f), 0.f, hz()));
    l.add(std::make_unique<APF>(juce::ParameterID { "bandwidth", 1 }, "Bandwidth", logRange(250.f, 20000.f), 2400.f, hz()));
    l.add(std::make_unique<APF>(juce::ParameterID { "ifshift", 1 }, "IF Shift", Range(-1000.f, 1000.f, 1.f), 0.f, hz()));
    l.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "poles", 1 }, "Poles", 4, 8, 6));
    l.add(std::make_unique<APF>(juce::ParameterID { "ripple", 1 }, "Ripple", Range(0.f, 3.f, 0.01f), 0.5f,
                                juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "sideband", 1 }, "Sideband",
                                                       juce::StringArray { "USB", "LSB" }, 0));
    l.add(std::make_unique<APF>(juce::ParameterID { "drive", 1 }, "Drive", Range(0.f, 30.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<APF>(juce::ParameterID { "feedback", 1 }, "Feedback", Range(-95.f, 95.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "mix", 1 }, "Mix", Range(0.f, 100.f, 0.1f), 100.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "output", 1 }, "Output", Range(-24.f, 12.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "nuke", 1 }, "Nuke", false));
    l.add(std::make_unique<APF>(juce::ParameterID { "color", 1 }, "Color", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "colorband", 1 }, "Color Band",
                                                       juce::StringArray { "Lows", "Low-Mids", "Highs" }, 0));
    l.add(std::make_unique<APF>(juce::ParameterID { "comp", 1 }, "Compression", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "ratio", 1 }, "Ratio",
                                                       juce::StringArray { "2:1", "4:1", "8:1", "20:1" }, 1));
    l.add(std::make_unique<APF>(juce::ParameterID { "wah", 1 }, "Wah", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "wahrate", 1 }, "Wah Rate", logRange(0.1f, 8.f), 1.5f, hz()));

    // Output low cut: independent, last in the chain. Off by default; the knob starts at 0 Hz.
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "lowcut", 1 }, "Low Cut", false));
    l.add(std::make_unique<APF>(juce::ParameterID { "lowcutfreq", 1 }, "Low Cut Freq", Range(0.f, 1000.f, 0.1f, 0.45f), 0.f, hz()));

    // Output hi cut: after the low cut. Off by default; the knob starts fully up at 20 kHz.
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "hicut", 1 }, "Hi Cut", false));
    l.add(std::make_unique<APF>(juce::ParameterID { "hicutfreq", 1 }, "Hi Cut Freq", logRange(500.f, 20000.f), 20000.f, hz()));

    // Spin liquid: herbertsmithite's kagome lattice. Liquid 0 = off (the default, on every preset but Herbertsmithite).
    l.add(std::make_unique<APF>(juce::ParameterID { "liquid", 1 }, "Liquid", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "gap", 1 }, "Gap", Range(-60.f, 0.f, 0.1f), -30.f,
                                juce::AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<APF>(juce::ParameterID { "exchange", 1 }, "Exchange J", logRange(0.5f, 40.f), 2.f, hz()));
    l.add(std::make_unique<APF>(juce::ParameterID { "lattice", 1 }, "Lattice", logRange(30.f, 1000.f), 110.f, hz()));
    l.add(std::make_unique<APF>(juce::ParameterID { "coherence", 1 }, "Coherence", logRange(0.1f, 10.f), 1.5f,
                                juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                    return v < 1.f ? juce::String((int) std::lround(v * 1000.f)) + " ms" : juce::String(v, 2) + " s"; })));
    // Spin liquid, second round (Savary & Balents' review): heat, vison motion and geometry.
    l.add(std::make_unique<APF>(juce::ParameterID { "temperature", 1 }, "Temperature", Range(0.f, 40.f, 0.01f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("K")));
    l.add(std::make_unique<APF>(juce::ParameterID { "visonhop", 1 }, "Vison Hop", Range(0.f, 8.f, 0.01f, 0.4f), 0.f, hz()));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "visons", 1 }, "Visons",
                                                       juce::StringArray { "Pair", "None", "Row", "Column", "Crystal", "Wide" }, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "sector", 1 }, "Sector",
                                                       juce::StringArray { "Home", "Twist x", "Twist y", "Twist xy" }, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "defects", 1 }, "Zn Defects",
                                                       juce::StringArray { "None", "Pair", "Triangle", "Line", "Sublattice", "Cluster" }, 0));

    // Quantum row: crystal and quantum effects. All off at 0 (bit-identical to not having them).
    l.add(std::make_unique<APF>(juce::ParameterID { "spurs", 1 }, "Spurs", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "modehop", 1 }, "Mode Hop", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "field", 1 }, "Field", Range(0.f, 400.f, 0.01f, 0.4f), 0.f, hz()));
    l.add(std::make_unique<APF>(juce::ParameterID { "timecrystal", 1 }, "Time Crystal", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));
    l.add(std::make_unique<APF>(juce::ParameterID { "melt", 1 }, "Melt", Range(0.f, 100.f, 0.1f), 0.f,
                                juce::AudioParameterFloatAttributes().withLabel("%")));

    // Two LFOs, modelled on Ableton's LFO device. Each has a Target that picks the
    // control it modulates; both start at OFF.
    const juce::StringArray waves { "Sine", "Up", "Down", "Triangle", "Square", "Random", "Bin", "Stray", "Glider" };
    juce::StringArray divs;
    for (auto* n : ssb::kSyncNames) divs.add(n);
    auto pct = juce::AudioParameterFloatAttributes().withLabel("%");
    for (int n = 1; n <= 2; ++n)
    {
        const juce::String id = "lfo" + juce::String(n), name = "LFO " + juce::String(n) + " ";
        auto pid = [&](const char* s) { return juce::ParameterID { id + s, 1 }; };
        juce::StringArray targets;
        for (int t = 0; t < ssb::kNumModTargets; ++t) targets.add(ssb::modTargetName(t, n - 1));
        l.add(std::make_unique<juce::AudioParameterChoice>(pid("target"), name + "Target", targets, 0));
        l.add(std::make_unique<juce::AudioParameterChoice>(pid("wave"), name + "Waveform", waves, 0));
        l.add(std::make_unique<APF>(pid("shape"), name + "Shape", Range(-100.f, 100.f, 0.1f), 0.f, pct));
        l.add(std::make_unique<juce::AudioParameterInt>(pid("steps"), name + "Steps", 0, 24, 0,
              juce::AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return v < 2 ? juce::String("Off") : juce::String(v); })));
        l.add(std::make_unique<juce::AudioParameterBool>(pid("sync"), name + "Sync", false));
        l.add(std::make_unique<APF>(pid("rate"), name + "Rate", logRange(0.01f, 40.f), 1.f, hz()));
        l.add(std::make_unique<juce::AudioParameterChoice>(pid("div"), name + "Sync Rate", divs, 6));
        l.add(std::make_unique<APF>(pid("depth"), name + "Depth", Range(0.f, 100.f, 0.1f), 0.f, pct));
        l.add(std::make_unique<APF>(pid("offset"), name + "Offset", Range(-100.f, 100.f, 0.1f), 0.f, pct));
        l.add(std::make_unique<APF>(pid("phase"), name + "Phase", Range(0.f, 100.f, 0.1f), 0.f, pct));
        l.add(std::make_unique<APF>(pid("jitter"), name + "Jitter", Range(0.f, 100.f, 0.1f), 0.f, pct));
        l.add(std::make_unique<APF>(pid("smooth"), name + "Smooth", Range(0.f, 100.f, 0.1f), 0.f, pct));
        l.add(std::make_unique<juce::AudioParameterChoice>(pid("polarity"), name + "Polarity", juce::StringArray { "Bipolar", "Unipolar" }, 0));
        l.add(std::make_unique<juce::AudioParameterBool>(pid("hold"), name + "Hold", false));
        // Power switch: off (the default) = no modulation, and the UI folds the lane away.
        l.add(std::make_unique<juce::AudioParameterBool>(pid("on"), name + "On", false));
    }
    return l;
}

CrystalShiftProcessor::CrystalShiftProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout())
{
}

ssb::Params CrystalShiftProcessor::readParams() const
{
    auto v = [this](const char* id) { return (double) apvts.getRawParameterValue(id)->load(); };
    ssb::Params p;
    p.detuneHz = v("detune");
    p.spreadHz = v("spread");
    p.bandwidthHz = v("bandwidth");
    p.ifShiftHz = v("ifshift");
    p.poles = (int) std::lround(v("poles"));
    p.rippleDb = v("ripple");
    p.sideband = (int) std::lround(v("sideband"));
    p.driveDb = v("drive");
    p.feedback = v("feedback") / 100.0;
    p.mix = v("mix") / 100.0;
    p.outputDb = v("output");
    p.nuke = v("nuke") > 0.5;
    p.colorAmount = v("color") / 100.0;
    p.colorBand = (int) std::lround(v("colorband"));
    p.compAmount = v("comp") / 100.0;
    p.compRatio = (int) std::lround(v("ratio"));
    p.wahDepth = v("wah") / 100.0;
    p.wahRateHz = v("wahrate");
    p.lowCutOn = v("lowcut") > 0.5;
    p.lowCutHz = v("lowcutfreq");
    p.hiCutOn = v("hicut") > 0.5;
    p.hiCutHz = v("hicutfreq");
    p.liquid = v("liquid") / 100.0;
    p.gapDb = v("gap");
    p.exchangeHz = v("exchange");
    p.latticeHz = v("lattice");
    p.coherenceS = v("coherence");
    p.temperatureK = v("temperature");
    p.visonHopHz = v("visonhop");
    p.visons = (int) std::lround(v("visons"));
    p.sector = (int) std::lround(v("sector"));
    p.defects = (int) std::lround(v("defects"));
    p.spurs = v("spurs") / 100.0;
    p.modeHop = v("modehop") / 100.0;
    p.fieldHz = v("field");
    p.timeCrystal = v("timecrystal") / 100.0;
    p.melt = v("melt") / 100.0;
    for (int n = 0; n < 2; ++n)
    {
        const juce::String id = "lfo" + juce::String(n + 1);
        auto lv = [&](const char* s) { return (double) apvts.getRawParameterValue(id + s)->load(); };
        auto& l = p.lfo[(size_t) n];
        l.wave = (int) std::lround(lv("wave"));
        l.shape = lv("shape") / 100.0;
        l.steps = (int) std::lround(lv("steps"));
        l.sync = lv("sync") > 0.5;
        l.rateHz = lv("rate");
        l.syncIndex = (int) std::lround(lv("div"));
        l.depth = lv("depth") / 100.0;
        l.offset = lv("offset") / 100.0;
        l.phase = lv("phase") / 100.0;
        l.jitter = lv("jitter") / 100.0;
        l.smooth = lv("smooth") / 100.0;
        l.unipolar = lv("polarity") > 0.5;
        l.hold = lv("hold") > 0.5;
        l.on = lv("on") > 0.5;
        l.target = (int) std::lround(lv("target"));
    }
    return p;
}

//==============================================================================
static float presetValueFor(const CrystalPreset& preset, const juce::RangedAudioParameter& param)
{
    for (const auto& [id, value] : preset.values)
        if (param.getParameterID() == id) return value;
    return param.convertFrom0to1(param.getDefaultValue());
}

void CrystalShiftProcessor::applyPreset(int index)
{
    const auto& presets = crystalPresets();
    if (index < 0 || index >= (int) presets.size()) return;
    const auto& preset = presets[(size_t) index];
    // Every parameter (except the preset-independent ones, like Poles) goes back to its default first, so presets never inherit
    // leftovers from the previous one. Quartz is exactly the defaults.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
        {
            if (presetIndependent(rp->getParameterID().toRawUTF8())) continue; // e.g. Poles stays put
            rp->beginChangeGesture();
            rp->setValueNotifyingHost(rp->convertTo0to1(presetValueFor(preset, *rp)));
            rp->endChangeGesture();
        }
    apvts.state.setProperty("crystal", index, nullptr);
}

int CrystalShiftProcessor::currentPreset() const { return (int) apvts.state.getProperty("crystal", 0); }

bool CrystalShiftProcessor::presetEdited() const
{
    const auto& presets = crystalPresets();
    const int index = currentPreset();
    if (index < 0 || index >= (int) presets.size()) return false;
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (! presetIndependent(rp->getParameterID().toRawUTF8())
                && std::abs(rp->getValue() - rp->convertTo0to1(presetValueFor(presets[(size_t) index], *rp))) > 0.002f)
                return true;
    return false;
}

void CrystalShiftProcessor::applyArrangement(int index)
{
    const auto& list = spinArrangements();
    if (index < 0 || index >= (int) list.size()) return;
    auto set = [this](const char* id, float value) {
        if (auto* rp = apvts.getParameter(id))
        {
            rp->beginChangeGesture();
            rp->setValueNotifyingHost(rp->convertTo0to1(value));
            rp->endChangeGesture();
        }
    };
    for (const auto& [id, value] : list[(size_t) index].values) set(id, value);
    // An arrangement you can't hear isn't much use: wake the liquid if it's off.
    if (apvts.getRawParameterValue("liquid")->load() <= 0.f) set("liquid", 70.f);
}

int CrystalShiftProcessor::matchingArrangement() const
{
    const auto& list = spinArrangements();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        bool same = true;
        for (const auto& [id, value] : list[(size_t) i].values)
            if (auto* rp = apvts.getParameter(id))
                same = same && std::abs(rp->getValue() - rp->convertTo0to1(value)) < 0.002f;
        if (same) return i;
    }
    return -1;
}

void CrystalShiftProcessor::prepareToPlay(double sampleRate, int)
{
    engine.setParams(readParams());
    engine.prepare(sampleRate, getTotalNumOutputChannels());
}

bool CrystalShiftProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void CrystalShiftProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear(c, 0, buffer.getNumSamples());

    double bpm = 120.0, ppq = -1.0;
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto q = pos->getPpqPosition()) { ppq = *q; playing = pos->getIsPlaying(); }
        }
    engine.setTransport(bpm, ppq, playing);
    engine.setParams(readParams());
    engine.process(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
}

void CrystalShiftProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void CrystalShiftProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
        {
            // Sessions saved before the LFO power switches: an LFO that had a target was in use,
            // so it loads switched on and the session sounds the same as before.
            for (int n = 1; n <= 2; ++n)
            {
                const juce::String id = "lfo" + juce::String(n);
                juce::XmlElement* target = nullptr;
                bool hasOn = false;
                for (auto* e : xml->getChildWithTagNameIterator("PARAM"))
                {
                    if (e->getStringAttribute("id") == id + "on") hasOn = true;
                    if (e->getStringAttribute("id") == id + "target") target = e;
                }
                if (! hasOn && target != nullptr)
                {
                    auto* on = xml->createNewChildElement("PARAM");
                    on->setAttribute("id", id + "on");
                    on->setAttribute("value", target->getDoubleAttribute("value") > 0.5 ? 1.0 : 0.0);
                }
            }
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
        }
}

juce::AudioProcessorEditor* CrystalShiftProcessor::createEditor() { return new CrystalShiftEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CrystalShiftProcessor(); }
