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
    return p;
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
        if (xml->hasTagName(apvts.state.getType())) apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* CrystalShiftProcessor::createEditor() { return new CrystalShiftEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CrystalShiftProcessor(); }
