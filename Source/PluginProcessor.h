#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SSBCore.h"
#include "Presets.h"

class CrystalShiftProcessor : public juce::AudioProcessor
{
public:
    CrystalShiftProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CrystalShift"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    ssb::Params readParams() const;

    // Crystal-type presets (message thread only).
    void applyPreset(int index);
    int currentPreset() const;
    bool presetEdited() const;

    // Spin-liquid arrangements: set only the spin-liquid geometry controls (message thread).
    void applyArrangement(int index);
    int matchingArrangement() const; // the arrangement the controls match now, or -1

    // LFO state for the UI, and the Retrigger buttons.
    float lfoPhase(int i) const { return engine.lfoPhase(i); }
    float lfoValue(int i) const { return engine.lfoValue(i); }
    void retriggerLfo(int i) { engine.retriggerLfo(i); }

    // Spin-liquid lattice state for the UI.
    const ssb::SpinLiquid& spinLiquid() const { return engine.spinLiquid(); }

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    ssb::Engine engine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CrystalShiftProcessor)
};
