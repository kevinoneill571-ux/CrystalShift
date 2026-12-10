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

// One "crystal type" entry in the sidebar: a faceted gem, name and tagline.
class GemButton : public juce::Button
{
public:
    GemButton(const CrystalPreset& p) : juce::Button(p.name), preset(p) {}
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    bool selected = false, edited = false;

private:
    const CrystalPreset& preset;
};

// One LFO strip (Ableton LFO-style controls) with a live waveform display.
class LfoLane : public juce::Component
{
public:
    LfoLane(CrystalShiftProcessor&, int index, juce::Colour);
    void paint(juce::Graphics&) override;
    void resized() override;
    void tick(); // from the editor timer: live dot + Hz/Sync knob swap

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    Knob& knob(const juce::String& param, const char* name, const char* suffix);
    juce::String pid(const char* s) const { return "lfo" + juce::String(index + 1) + s; }

    CrystalShiftProcessor& proc;
    const int index;
    const juce::Colour colour;
    std::vector<std::unique_ptr<Knob>> knobs;
    Knob* rateKnob = nullptr;
    Knob* divKnob = nullptr;
    Knob* targetKnob = nullptr;
    int lastTarget = -1;
    juce::ComboBox wave, polarity;
    juce::TextButton syncButton { "SYNC" }, holdButton { "HOLD" }, retrigButton { "R" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> waveAtt, polAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAtt, holdAtt;
    juce::Rectangle<int> scopeArea, titleArea;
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
    void refreshSidebar();

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    struct Choice
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
    };

    Knob& addKnob(const char* id, const char* name, const char* suffix);
    Choice& addChoice(const char* id, const char* name);
    void styleLabel(juce::Label&, const char* text);

    CrystalShiftProcessor& proc;
    juce::LookAndFeel_V4 lnf;
    ResponseView view;
    LfoLane lfo1, lfo2;
    std::vector<std::unique_ptr<GemButton>> gems;
    std::map<juce::String, std::unique_ptr<Knob>> knobs;
    std::map<juce::String, std::unique_ptr<Choice>> choices;
    juce::TextButton nukeButton { "NUKE" };
    juce::Label nukeLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> nukeAtt;
    juce::Rectangle<int> sidebarArea, lowCutArea, lowCutGraph, lfoBox;
    std::vector<juce::Line<float>> dividers;
    juce::Line<float> lfoDivider;
    juce::TextButton lowCutButton { "OFF" };
    juce::Slider lowCutKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lowCutBtnAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lowCutKnobAtt;
    juce::TextButton hiCutButton { "OFF" };
    juce::Slider hiCutKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> hiCutBtnAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> hiCutKnobAtt;
    int hiCutTitleY = 0;
    juce::Line<float> cutDivider;
    void updateLowCutLook();
    ssb::Params lastParams {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CrystalShiftEditor)
};
