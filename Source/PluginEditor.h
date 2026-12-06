#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

// Live plot of the complex crystal filter over negative and positive frequency,
// with the output band (after the frequency shift) marked.
class ResponseView : public juce::Component
{
public:
    explicit ResponseView(CrystalShiftProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    double sampleRate = 48000.0;

private:
    CrystalShiftProcessor& proc;
};

class CrystalShiftEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CrystalShiftEditor(CrystalShiftProcessor&);
    ~CrystalShiftEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    CrystalShiftProcessor& proc;
    juce::LookAndFeel_V4 lnf;
    ResponseView view;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::ComboBox sideband;
    juce::TextButton nukeButton { "NUKE" };
    juce::Label nukeLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> nukeAtt;
    juce::Label sidebandLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sidebandAtt;
    ssb::Params lastParams {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CrystalShiftEditor)
};
