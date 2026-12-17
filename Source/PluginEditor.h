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

// Live view of the spin-liquid lattice: the 12 Cu sites of the kagome torus, singlet
// pairs (green bonds), spinons (glowing sites; magenta = phase flipped by a braid),
// visons (shaded hexagons) and Zn holes (hollow grey sites).
class LatticeView : public juce::Component
{
public:
    explicit LatticeView(CrystalShiftProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;

private:
    CrystalShiftProcessor& proc;
    const ssb::KagomeLattice topo; // same topology as the engine's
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
    void mouseDown(const juce::MouseEvent&) override; // a folded lane opens (and switches on) when clicked

    // Power switch. Off folds the lane into a slim bar; the editor resizes around it.
    bool isOn() const { return powerButton.getToggleState(); }
    void setExpanded(bool);
    bool isExpanded() const { return expanded; }
    std::function<void()> onPower;
    static constexpr int kOpenHeight = 98, kFoldedHeight = 30;

    std::function<void()> onMap;            // MAP pressed: the editor arms map mode
    void setArmed(bool);                    // lights the MAP button while mapping
    juce::Component& mapButtonComponent() { return mapButton; }
    // This lane's Rate and Depth, which the *other* LFO can map to.
    juce::Component& rateControl() { return syncButton.getToggleState() ? divKnob->slider : rateKnob->slider; }
    juce::Component& depthControl() { return depthKnob->slider; }
    juce::Colour getColour() const { return colour; }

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
    Knob* depthKnob = nullptr;
    int lastTarget = -1;
    bool lastSync = false;
    void applyVisibility();
    bool expanded = true;
    juce::TextButton powerButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    juce::TextButton mapButton { "MAP" }, clearButton { juce::String::fromUTF8("\xc3\x97") };
    juce::Rectangle<int> targetLabelArea, targetNameArea;
    juce::ComboBox wave, polarity;
    juce::TextButton syncButton { "SYNC" }, holdButton { "HOLD" }, retrigButton { "R" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> waveAtt, polAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAtt, holdAtt;
    juce::Rectangle<int> scopeArea, titleArea;
};

// Map mode: covers the editor, dims everything except the controls an LFO can modulate,
// and assigns the one you click. Esc or a click anywhere else cancels.
class MapOverlay : public juce::Component
{
public:
    struct Target { juce::Rectangle<int> area; int modTarget; };
    MapOverlay() { setWantsKeyboardFocus(true); }
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

    std::vector<Target> targets;
    juce::Rectangle<int> keepVisible; // the MAP button that armed it
    juce::Colour colour;
    juce::String title;
    std::function<void(int)> onPick;
    std::function<void()> onCancel;

private:
    int hover = -1;
    int targetAt(juce::Point<int>) const;
};

class CrystalShiftEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CrystalShiftEditor(CrystalShiftProcessor&);
    ~CrystalShiftEditor() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    // LFO map mode
    void armMap(int lfo);
    void endMap();
    void assignLfoTarget(int lfo, int modTarget);
    // Every control an LFO can modulate, with its ModTarget (the other LFO's Rate/Depth included).
    std::vector<MapOverlay::Target> mappableAreas(int lfo);
    juce::Rectangle<int> areaOf(juce::Component&, juce::Component* label = nullptr) const;
    MapOverlay mapOverlay;
    int mapLfo = -1;
    std::array<int, 2> lastTargets { -1, -1 };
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
    LatticeView latticeView;
    LfoLane lfo1, lfo2;
    std::vector<std::unique_ptr<GemButton>> gems;
    std::map<juce::String, std::unique_ptr<Knob>> knobs;
    std::map<juce::String, std::unique_ptr<Choice>> choices;
    juce::TextButton nukeButton { "NUKE" };
    juce::Label nukeLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> nukeAtt;
    juce::Rectangle<int> sidebarArea, lowCutArea, lowCutGraph, lfoBox, spinTitle, quantumTitle;
    juce::ComboBox arrangementBox; // spin-liquid arrangements (presets for the spin liquid only)
    int lastArrangement = -2;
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
    void layoutLfos();          // fold/unfold the LFO lanes to match their power switches, and resize
    int editorHeight() const;
    ssb::Params lastParams {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CrystalShiftEditor)
};
