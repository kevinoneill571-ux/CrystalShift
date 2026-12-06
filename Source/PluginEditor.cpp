#include "PluginEditor.h"

namespace
{
const juce::Colour bg { 0xff15181c }, panel { 0xff1d2127 }, amber { 0xffffb347 }, teal { 0xff4fd1c5 },
    grid { 0xff2c323a }, textDim { 0xff8a939e };

const char* const kKnobIds[] = { "detune", "spread", "bandwidth", "ifshift", "poles", "ripple",
                                 "drive", "feedback", "mix", "output" };
const char* const kKnobNames[] = { "DETUNE", "SPREAD", "BANDWIDTH", "IF SHIFT", "POLES", "RIPPLE",
                                   "DRIVE", "FEEDBACK", "MIX", "OUTPUT" };
} // namespace

void ResponseView::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour(panel);
    g.fillRoundedRectangle(r, 6.f);
    r = r.reduced(10.f, 8.f);
    auto plot = r.withTrimmedBottom(14.f);

    const ssb::Params p = proc.readParams();
    ssb::FilterSpec spec { p.bandwidthHz, p.ifShiftHz, p.poles, p.rippleDb };
    const double fs = sampleRate;
    const ssb::FilterDesign d = ssb::designCrystalFilter(spec, fs);

    // Linear axis, symmetric about 0 Hz so the rejected (negative) sideband is visible.
    const double span = std::min(0.5 * fs, std::max(2000.0, d.hiHz * 1.35));
    const double dbMin = -90.0;
    auto xOf = [&](double f) { return plot.getX() + (float) ((f + span) / (2 * span)) * plot.getWidth(); };
    auto yOf = [&](double db) { return plot.getY() + (float) (std::clamp(db, dbMin, 0.0) / dbMin) * plot.getHeight(); };

    g.setFont(10.f);
    for (double db = 0; db >= dbMin; db -= 20)
    {
        g.setColour(grid);
        g.drawHorizontalLine((int) yOf(db), plot.getX(), plot.getRight());
        g.setColour(textDim);
        g.drawText(juce::String((int) db), (int) plot.getX() + 2, (int) yOf(db) - 11, 40, 10, juce::Justification::left);
    }
    const double step = span > 8000 ? 5000 : (span > 3000 ? 1000 : 500);
    for (double f = -std::floor(span / step) * step; f <= span; f += step)
    {
        g.setColour(f == 0 ? textDim : grid);
        g.drawVerticalLine((int) xOf(f), plot.getY(), plot.getBottom());
        g.setColour(textDim);
        g.drawText(std::abs(f) >= 1000 ? juce::String(f / 1000, 0) + "k" : juce::String((int) f), (int) xOf(f) - 20,
                   (int) plot.getBottom() + 2, 40, 12, juce::Justification::centred);
    }

    // Output band after the shift (where the passband lands at the output).
    const double outLo = d.loHz + p.detuneHz, outHi = d.hiHz + p.detuneHz;
    g.setColour(teal.withAlpha(0.12f));
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(xOf(std::max(-span, outLo)), plot.getY(),
                                                          xOf(std::min(span, outHi)), plot.getBottom()));

    juce::Path path;
    const int w = (int) plot.getWidth();
    for (int i = 0; i <= w; ++i)
    {
        const double f = -span + 2 * span * i / w;
        const double db = 20 * std::log10(std::max(1e-9, std::abs(d.response(f, fs))));
        const float x = plot.getX() + (float) i, y = yOf(db);
        i == 0 ? path.startNewSubPath(x, y) : path.lineTo(x, y);
    }
    juce::Path fill(path);
    fill.lineTo(plot.getRight(), plot.getBottom());
    fill.lineTo(plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setColour(amber.withAlpha(0.15f));
    g.fillPath(fill);
    g.setColour(amber);
    g.strokePath(path, juce::PathStrokeType(1.6f));

    g.setColour(textDim);
    g.setFont(11.f);
    const juce::String sb = p.sideband ? "LSB (inverted)" : "USB";
    g.drawText("crystal filter  " + juce::String(d.loHz, 0) + " - " + juce::String(d.hiHz, 0) + " Hz   |   " + sb
                   + "   |   shaded = output band",
               plot.reduced(6.f).toNearestInt(), juce::Justification::topRight);
    g.drawText("<- rejected sideband", juce::Rectangle<float>(plot.getX() + 30.f, plot.getY() + 2.f, 200.f, 14.f).toNearestInt(), juce::Justification::left);
}

CrystalShiftEditor::CrystalShiftEditor(CrystalShiftProcessor& p) : AudioProcessorEditor(p), proc(p), view(p)
{
    lnf.setColourScheme(juce::LookAndFeel_V4::getMidnightColourScheme());
    lnf.setColour(juce::Slider::rotarySliderFillColourId, amber);
    lnf.setColour(juce::Slider::thumbColourId, amber);
    lnf.setColour(juce::Slider::rotarySliderOutlineColourId, grid);
    lnf.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    lnf.setColour(juce::ComboBox::backgroundColourId, panel);
    lnf.setColour(juce::ComboBox::outlineColourId, grid);
    setLookAndFeel(&lnf);

    addAndMakeVisible(view);
    for (int i = 0; i < 10; ++i)
    {
        auto k = std::make_unique<Knob>();
        k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 16);
        k->label.setText(kKnobNames[i], juce::dontSendNotification);
        k->label.setJustificationType(juce::Justification::centred);
        k->label.setFont(juce::FontOptions(11.f, juce::Font::bold));
        k->label.setColour(juce::Label::textColourId, textDim);
        addAndMakeVisible(k->slider);
        addAndMakeVisible(k->label);
        k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, kKnobIds[i], k->slider);
        knobs.push_back(std::move(k));
    }
    knobs[0]->slider.setDoubleClickReturnValue(true, 0.0);
    const char* const suffix[] = { "", "", "", "", "", " dB", " dB", " %", " %", " dB" };
    for (int i = 0; i < 10; ++i)
    {
        knobs[(size_t) i]->slider.setTextValueSuffix(suffix[i]);
        knobs[(size_t) i]->slider.updateText();
    }

    sideband.addItemList({ "USB", "LSB" }, 1);
    addAndMakeVisible(sideband);
    sidebandAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "sideband", sideband);
    sidebandLabel.setText("SIDEBAND", juce::dontSendNotification);
    sidebandLabel.setJustificationType(juce::Justification::centred);
    sidebandLabel.setFont(juce::FontOptions(11.f, juce::Font::bold));
    sidebandLabel.setColour(juce::Label::textColourId, textDim);
    addAndMakeVisible(sidebandLabel);

    nukeButton.setClickingTogglesState(true);
    nukeButton.setColour(juce::TextButton::buttonColourId, panel);
    nukeButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe5383b));
    nukeButton.setColour(juce::TextButton::textColourOffId, textDim);
    nukeButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    nukeButton.setTooltip("1176 'all buttons in' mode on the wet signal: over-compression, pumping, FET grit");
    addAndMakeVisible(nukeButton);
    nukeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "nuke", nukeButton);
    nukeLabel.setText("ALL BUTTONS", juce::dontSendNotification);
    nukeLabel.setJustificationType(juce::Justification::centred);
    nukeLabel.setFont(juce::FontOptions(11.f, juce::Font::bold));
    nukeLabel.setColour(juce::Label::textColourId, textDim);
    addAndMakeVisible(nukeLabel);

    setSize(820, 500);
    startTimerHz(30);
}

CrystalShiftEditor::~CrystalShiftEditor() { setLookAndFeel(nullptr); }

void CrystalShiftEditor::timerCallback()
{
    const auto p = proc.readParams();
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    if (std::memcmp(&p, &lastParams, sizeof p) != 0 || sr != view.sampleRate)
    {
        lastParams = p;
        view.sampleRate = sr;
        view.repaint();
    }
}

void CrystalShiftEditor::paint(juce::Graphics& g)
{
    g.fillAll(bg);
    g.setColour(amber);
    g.setFont(juce::FontOptions(20.f, juce::Font::bold));
    g.drawText("CRYSTALSHIFT", 16, 8, 300, 26, juce::Justification::left);
    g.setColour(textDim);
    g.setFont(12.f);
    g.drawText("SSB crystal-filter frequency shifter", 180, 10, 400, 24, juce::Justification::left);
}

void CrystalShiftEditor::resized()
{
    auto r = getLocalBounds().reduced(14);
    r.removeFromTop(30);
    view.setBounds(r.removeFromTop(200));
    r.removeFromTop(10);

    auto row1 = r.removeFromTop(r.getHeight() / 2);
    auto row2 = r.withTrimmedTop(8);
    const int w = row1.getWidth() / 6;
    auto place = [&](Knob& k, juce::Rectangle<int> cell) {
        k.label.setBounds(cell.removeFromTop(16));
        k.slider.setBounds(cell.reduced(4, 0));
    };
    // row 1: shift + filter      row 2: sideband, mixer, loop, output
    for (int i = 0; i < 6; ++i) place(*knobs[(size_t) i], row1.removeFromLeft(w));
    auto sbCell = row2.removeFromLeft(w);
    sidebandLabel.setBounds(sbCell.removeFromTop(16));
    sideband.setBounds(sbCell.withSizeKeepingCentre(w - 30, 28));
    for (int i = 6; i < 10; ++i) place(*knobs[(size_t) i], row2.removeFromLeft(w));
    auto nukeCell = row2.removeFromLeft(w);
    nukeLabel.setBounds(nukeCell.removeFromTop(16));
    nukeButton.setBounds(nukeCell.withSizeKeepingCentre(w - 40, 44));
}
