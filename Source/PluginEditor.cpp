#include "PluginEditor.h"

namespace
{
const juce::Colour bg { 0xff15181c }, panel { 0xff1d2127 }, amber { 0xffffb347 }, teal { 0xff4fd1c5 },
    grid { 0xff2c323a }, textDim { 0xff8a939e };

constexpr int kSidebarWidth = 210;
constexpr int kLowCutWidth = 180;
const juce::Colour lowCutColour { 0xff6ec6ff };
const juce::Colour hiCutColour { 0xffffa36e };
const juce::Colour quantumViolet { 0xffb48cff };
const juce::Colour spinGreen { 0xff3fd39f }, spinFlip { 0xffff5fd2 }, vison { 0xff8a6cff }, copper { 0xffc98a5a };
} // namespace

void LatticeView::paint(juce::Graphics& g)
{
    using K = ssb::KagomeLattice;
    auto r = getLocalBounds().toFloat();
    g.setColour(panel);
    g.fillRoundedRectangle(r, 6.f);
    const auto& sl = proc.spinLiquid();
    const auto pr = proc.readParams();
    const bool on = pr.liquid > 0.0;

    g.setColour(textDim);
    g.setFont(juce::FontOptions(10.f, juce::Font::bold));
    g.drawText("KAGOME LATTICE  Cu2+", r.reduced(8.f, 5.f).toNearestInt(), juce::Justification::topLeft);

    // Lattice coordinates -> pixels. The 12-site torus repeats like the real crystal, so
    // every copy of it that falls in the panel is drawn (periods (2,0) and (1, sqrt3)).
    auto plot = r.reduced(6.f).withTrimmedTop(14.f).withTrimmedBottom(14.f);
    const double viewW = 3.4;
    const float sc = plot.getWidth() / (float) viewW;
    const double viewH = plot.getHeight() / sc;
    const double x0 = 0.15, y0 = 0.65 - 0.5 * viewH; // lattice point at the panel's left/bottom
    auto pt = [&](double x, double y) { return juce::Point<float>(plot.getX() + sc * (float) (x - x0), plot.getBottom() - sc * (float) (y - y0)); };
    auto pos = [&](int i) { double x, y; K::position(i, x, y); return std::pair { x, y }; };
    auto disp = [&](int a, int b) { // shortest displacement a -> b on the torus
        auto [xa, ya] = pos(a); auto [xb, yb] = pos(b);
        double bx = 0, by = 0, best = 1e9;
        for (int m = -1; m <= 1; ++m)
            for (int n = -1; n <= 1; ++n)
            {
                const double dx = xb - xa + 2.0 * m + 1.0 * n, dy = yb - ya + 1.7320508 * n;
                if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; bx = dx; by = dy; }
            }
        return std::pair { bx, by };
    };
    std::vector<std::pair<double, double>> images; // torus copies that reach the panel
    for (int m = -3; m <= 3; ++m)
        for (int n = -2; n <= 2; ++n)
        {
            const double ix = 2.0 * m + n, iy = 1.7320508 * n;
            if (ix + 2.6 > x0 - 0.6 && ix < x0 + viewW + 0.6 && iy + 1.8 > y0 - 0.6 && iy < y0 + viewH + 0.6) images.emplace_back(ix, iy);
        }
    auto drawBond = [&](int a, int b, float width) {
        auto [xa, ya] = pos(a);
        auto [dx, dy] = disp(a, b);
        for (auto [ix, iy] : images) g.drawLine(juce::Line<float>(pt(xa + ix, ya + iy), pt(xa + dx + ix, ya + dy + iy)), width);
    };

    g.saveState();
    g.reduceClipRegion(plot.expanded(4.f).toNearestInt());
    const float alpha = on ? 1.f : 0.35f;

    // visons: hexagons with flux -1 (live: they can hop, annihilate and pair up)
    int visons = 0;
    for (int h = 0; h < K::kHexes; ++h) visons += sl.uiVisonAt(h);
    for (int h = 0; h < K::kHexes; ++h)
        if (sl.uiVisonAt(h))
            for (auto [ix, iy] : images)
            {
                double cx, cy; K::hexCentre(h, cx, cy);
                cx += ix; cy += iy;
                juce::Path hp;
                for (int k = 0; k < 6; ++k)
                {
                    const double a = ssb::kPi / 3.0 * k;
                    const auto p = pt(cx + 0.5 * std::cos(a), cy + 0.5 * std::sin(a));
                    k == 0 ? hp.startNewSubPath(p) : hp.lineTo(p);
                }
                hp.closeSubPath();
                g.setColour(vison.withAlpha(0.22f * alpha));
                g.fillPath(hp);
                g.setColour(vison.withAlpha(0.8f * alpha));
                g.setFont(juce::FontOptions(9.f, juce::Font::bold));
                g.drawText("v", juce::Rectangle<float>(14.f, 12.f).withCentre(pt(cx, cy)), juce::Justification::centred);
            }

    // every bond, faint
    g.setColour(grid.brighter(0.3f).withAlpha(alpha));
    for (const auto& b : topo.bonds()) drawBond(b.a, b.b, 1.f);

    // singlets: brightness follows the pair's mixing angle
    for (int i = 0; i < K::kSites; ++i)
    {
        const int p = sl.uiPartnerOf(i);
        if (p <= i) continue;
        const float t = sl.uiThetaOf(i) / (float) K::kThetaMax;
        g.setColour(spinGreen.withAlpha((0.25f + 0.75f * t) * alpha));
        drawBond(i, p, 1.5f + 2.5f * t);
    }

    // sites; spinons glow (magenta once a braid has flipped their phase)
    const float rad = std::max(2.5f, sc * 0.05f);
    int spinons = 0;
    for (int i = 0; i < K::kSites; ++i)
    {
        const bool hole = sl.uiVacantAt(i);
        const bool isSpinon = sl.uiPartnerOf(i) < 0 && ! hole;
        spinons += isSpinon;
        const auto col = sl.uiPhaseOf(i) < 0 ? spinFlip : teal;
        auto [x, y] = pos(i);
        for (auto [ix, iy] : images)
        {
            const auto c = pt(x + ix, y + iy);
            if (hole) // Zn: non-magnetic, out of the lattice
            {
                g.setColour(bg.withAlpha(alpha));
                g.fillEllipse(juce::Rectangle<float>(rad * 2.8f, rad * 2.8f).withCentre(c));
                g.setColour(textDim.withAlpha(alpha));
                g.drawEllipse(juce::Rectangle<float>(rad * 2.8f, rad * 2.8f).withCentre(c), 1.2f);
            }
            else if (isSpinon)
            {
                g.setColour(col.withAlpha(0.25f * alpha));
                g.fillEllipse(juce::Rectangle<float>(rad * 5.f, rad * 5.f).withCentre(c));
                g.setColour(col.withAlpha(alpha));
                g.fillEllipse(juce::Rectangle<float>(rad * 2.6f, rad * 2.6f).withCentre(c));
            }
            else
            {
                g.setColour(copper.withAlpha(alpha));
                g.fillEllipse(juce::Rectangle<float>(rad * 2.f, rad * 2.f).withCentre(c));
            }
        }
    }
    g.restoreState();

    g.setColour(textDim);
    g.setFont(10.f);
    const float e = sl.uiEnergyDb();
    const int sec = sl.uiSector();
    juce::String info = on ? "spinons " + juce::String(spinons) + "  visons " + juce::String(visons)
                                 + "  braids " + juce::String(sl.uiBraidCount())
                                 + "  " + (e > pr.gapDb ? "above" : "below") + " gap"
                                 + "  W " + (sec & 1 ? "-" : "+") + (sec & 2 ? "-" : "+")
                           : juce::String("LIQUID OFF");
    g.drawText(info, r.reduced(8.f, 4.f).toNearestInt(), juce::Justification::bottomLeft);
}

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
        const double db = 20 * std::log10(std::max(1e-9, std::abs(d.responseWithSpurs(f, fs, p.spurs))));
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

//==============================================================================
static juce::Path gemShape(juce::Rectangle<float> b)
{
    juce::Path p;
    p.startNewSubPath(b.getX() + b.getWidth() * 0.25f, b.getY() + b.getHeight() * 0.12f);
    p.lineTo(b.getX() + b.getWidth() * 0.75f, b.getY() + b.getHeight() * 0.12f);
    p.lineTo(b.getRight(), b.getY() + b.getHeight() * 0.40f);
    p.lineTo(b.getCentreX(), b.getBottom());
    p.lineTo(b.getX(), b.getY() + b.getHeight() * 0.40f);
    p.closeSubPath();
    return p;
}

void GemButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const juce::Colour c(preset.colour);
    auto r = getLocalBounds().toFloat().reduced(2.f);

    g.setColour(selected ? c.withAlpha(0.16f) : (highlighted ? panel.brighter(0.08f) : panel));
    g.fillRoundedRectangle(r, 6.f);
    if (selected)
    {
        g.setColour(c.withAlpha(0.9f));
        g.drawRoundedRectangle(r, 6.f, 1.5f);
    }

    // faceted gem
    auto gb = r.removeFromLeft(48.f).withSizeKeepingCentre(32.f, 30.f).translated(down ? 0.5f : 0.f, down ? 0.5f : 0.f);
    const auto shape = gemShape(gb);
    g.setGradientFill(juce::ColourGradient(c.brighter(0.6f), gb.getX(), gb.getY(), c.darker(0.7f), gb.getRight(),
                                           gb.getBottom(), false));
    g.fillPath(shape);
    g.setColour(juce::Colours::white.withAlpha(0.35f));
    const float girdle = gb.getY() + gb.getHeight() * 0.40f, top = gb.getY() + gb.getHeight() * 0.12f;
    juce::Path facets;
    facets.startNewSubPath(gb.getX(), girdle);
    facets.lineTo(gb.getRight(), girdle);
    facets.startNewSubPath(gb.getX() + gb.getWidth() * 0.25f, top);
    facets.lineTo(gb.getX() + gb.getWidth() * 0.38f, girdle);
    facets.lineTo(gb.getCentreX(), gb.getBottom());
    facets.lineTo(gb.getX() + gb.getWidth() * 0.62f, girdle);
    facets.lineTo(gb.getX() + gb.getWidth() * 0.75f, top);
    g.strokePath(facets, juce::PathStrokeType(0.8f));
    g.setColour(c.darker(0.9f));
    g.strokePath(shape, juce::PathStrokeType(1.0f));

    r.removeFromRight(6.f);
    auto nameArea = r.removeFromTop(r.getHeight() * 0.42f);
    g.setColour(selected ? juce::Colours::white : juce::Colours::white.withAlpha(0.85f));
    g.setFont(juce::FontOptions(14.f, juce::Font::bold));
    g.drawText(preset.name, nameArea.withTrimmedTop(4.f), juce::Justification::bottomLeft);
    if (selected && edited)
    {
        g.setColour(c.brighter(0.4f));
        g.setFont(juce::FontOptions(10.f, juce::Font::italic));
        g.drawText("edited", nameArea.withTrimmedTop(4.f), juce::Justification::bottomRight);
    }
    g.setColour(textDim);
    g.setFont(juce::FontOptions(10.5f));
    g.drawFittedText(preset.tagline, r.toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
}

//==============================================================================
LfoLane::LfoLane(CrystalShiftProcessor& p, int i, juce::Colour c)
    : proc(p), index(i), colour(c)
{
    auto& apvts = proc.apvts;
    wave.addItemList({ "Sine", "Up", "Down", "Triangle", "Square", "Random", "Bin", "Stray", "Glider" }, 1);
    polarity.addItemList({ "Bipolar", "Unipolar" }, 1);
    addAndMakeVisible(wave);
    addAndMakeVisible(polarity);
    waveAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apvts, pid("wave"), wave);
    polAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apvts, pid("polarity"), polarity);

    for (auto* b : { &syncButton, &holdButton, &retrigButton })
    {
        b->setColour(juce::TextButton::buttonColourId, panel.brighter(0.05f));
        b->setColour(juce::TextButton::buttonOnColourId, colour.withAlpha(0.85f));
        b->setColour(juce::TextButton::textColourOffId, textDim);
        b->setColour(juce::TextButton::textColourOnId, juce::Colours::black);
        addAndMakeVisible(*b);
    }
    syncButton.setClickingTogglesState(true);
    holdButton.setClickingTogglesState(true);
    syncButton.setTooltip("Rate in Hz, or synced to the host tempo");
    holdButton.setTooltip("Freeze the LFO at its current value");
    retrigButton.setTooltip("Retrigger: restart the cycle from the Phase position");
    retrigButton.onClick = [this] { proc.retriggerLfo(index); };
    syncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, pid("sync"), syncButton);
    holdAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, pid("hold"), holdButton);

    // TARGET: press MAP, then click the control this LFO should modulate. × clears it (OFF).
    mapButton.setClickingTogglesState(false);
    mapButton.setColour(juce::TextButton::buttonColourId, panel.brighter(0.05f));
    mapButton.setColour(juce::TextButton::buttonOnColourId, colour);
    mapButton.setColour(juce::TextButton::textColourOffId, colour);
    mapButton.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    mapButton.setTooltip("Map: press, then click any control for this LFO to modulate. Esc cancels.");
    mapButton.onClick = [this] { if (onMap) onMap(); };
    addAndMakeVisible(mapButton);
    clearButton.setColour(juce::TextButton::buttonColourId, panel.brighter(0.05f));
    clearButton.setColour(juce::TextButton::textColourOffId, textDim);
    clearButton.setTooltip("Clear the mapping (OFF)");
    clearButton.onClick = [this] {
        if (auto* prm = proc.apvts.getParameter(pid("target")))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost(prm->convertTo0to1(0.f));
            prm->endChangeGesture();
        }
    };
    addAndMakeVisible(clearButton);

    // Power: off folds the lane away and the LFO modulates nothing.
    powerButton.setButtonText("LFO " + juce::String(index + 1));
    powerButton.setClickingTogglesState(true);
    powerButton.setColour(juce::TextButton::buttonColourId, panel.brighter(0.05f));
    powerButton.setColour(juce::TextButton::buttonOnColourId, colour);
    powerButton.setColour(juce::TextButton::textColourOffId, colour);
    powerButton.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    powerButton.setTooltip("LFO on/off. Off folds the controls away and stops the modulation (settings are kept).");
    powerButton.onStateChange = [this] { if (expanded != isOn() && onPower) onPower(); };
    addAndMakeVisible(powerButton);
    powerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, pid("on"), powerButton);

    rateKnob = &knob(pid("rate"), "RATE", "");
    divKnob = &knob(pid("div"), "RATE", "");
    knob(pid("shape"), "SHAPE", " %");
    knob(pid("steps"), "STEPS", "");
    depthKnob = &knob(pid("depth"), "DEPTH", " %");
    knob(pid("offset"), "OFFSET", " %");
    knob(pid("phase"), "PHASE", " %");
    knob(pid("jitter"), "JITTER", " %");
    knob(pid("smooth"), "SMOOTH", " %");
    tick();
}

LfoLane::Knob& LfoLane::knob(const juce::String& param, const char* name, const char* suffix)
{
    auto k = std::make_unique<Knob>();
    k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 14);
    k->slider.setColour(juce::Slider::rotarySliderFillColourId, colour);
    k->slider.setColour(juce::Slider::thumbColourId, colour);
    k->label.setText(name, juce::dontSendNotification);
    k->label.setJustificationType(juce::Justification::centred);
    k->label.setFont(juce::FontOptions(10.f, juce::Font::bold));
    k->label.setColour(juce::Label::textColourId, textDim);
    addAndMakeVisible(k->slider);
    addAndMakeVisible(k->label);
    k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, param, k->slider);
    k->slider.setTextValueSuffix(suffix);
    k->slider.updateText();
    knobs.push_back(std::move(k));
    return *knobs.back();
}

void LfoLane::tick()
{
    const bool sync = syncButton.getToggleState();
    if (sync != lastSync) { lastSync = sync; applyVisibility(); }
    const int t = (int) proc.apvts.getRawParameterValue(pid("target"))->load();
    if (t != lastTarget)
    {
        lastTarget = t;
        applyVisibility();
        repaint();
    }
    if (expanded) repaint(scopeArea);
}

// Everything but the power button hides while folded.
void LfoLane::applyVisibility()
{
    for (juce::Component* c : std::initializer_list<juce::Component*> { &wave, &polarity, &syncButton, &holdButton, &retrigButton, &mapButton })
        c->setVisible(expanded);
    for (auto& k : knobs) { k->slider.setVisible(expanded); k->label.setVisible(expanded); }
    const bool sync = syncButton.getToggleState();
    rateKnob->slider.setVisible(expanded && ! sync);
    rateKnob->label.setVisible(expanded && ! sync);
    divKnob->slider.setVisible(expanded && sync);
    divKnob->label.setVisible(expanded && sync);
    clearButton.setVisible(expanded && lastTarget != 0);
}

void LfoLane::setExpanded(bool e)
{
    if (e == expanded) return;
    expanded = e;
    setMouseCursor(expanded ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    applyVisibility();
    resized();
    repaint();
}

void LfoLane::mouseDown(const juce::MouseEvent&)
{
    if (! expanded) powerButton.setToggleState(true, juce::sendNotificationSync);
}

void LfoLane::paint(juce::Graphics& g)
{
    g.setColour(panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.f);

    const int t = (int) proc.apvts.getRawParameterValue(pid("target"))->load();
    if (! expanded)
    {   // folded: the power button, where it points, and a hint
        g.setColour(colour.withAlpha(0.55f));
        g.setFont(juce::FontOptions(11.f, juce::Font::bold));
        g.drawText(">  " + juce::String(ssb::modTargetName(t, index)).toUpperCase(), titleArea, juce::Justification::left);
        g.setColour(textDim.withAlpha(0.7f));
        g.setFont(10.f);
        g.drawText("off  |  click to open", titleArea, juce::Justification::right);
        return;
    }

    g.setColour(colour);
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    g.drawText(">  " + juce::String(ssb::modTargetName(t, index)).toUpperCase(), titleArea, juce::Justification::left);

    // TARGET cell: label, MAP button, and the mapped control's name
    g.setFont(juce::FontOptions(10.f, juce::Font::bold));
    g.drawText("TARGET", targetLabelArea, juce::Justification::centred);
    g.setColour(t == 0 ? textDim : juce::Colours::white.withAlpha(0.9f));
    g.setFont(juce::FontOptions(10.5f));
    g.drawFittedText(t == 0 ? juce::String("OFF") : juce::String(ssb::modTargetName(t, index)), targetNameArea,
                     juce::Justification::centred, 1, 0.8f);

    // waveform as applied (depth / offset / polarity), plus the live output dot
    auto sc = scopeArea.toFloat();
    g.setColour(juce::Colour(0xff121519));
    g.fillRoundedRectangle(sc, 4.f);
    g.setColour(grid);
    g.drawHorizontalLine((int) sc.getCentreY(), sc.getX(), sc.getRight());

    auto v = [this](const char* s) { return proc.apvts.getRawParameterValue(pid(s))->load(); };
    const auto w = (ssb::LfoWave) (int) v("wave");
    const double shape = v("shape") / 100.0, depth = v("depth") / 100.0, offset = v("offset") / 100.0;
    const int steps = (int) v("steps");
    const bool uni = v("polarity") > 0.5;
    const bool stepped = steps >= 2 && w != ssb::LfoWave::Square && w != ssb::LfoWave::Random && w != ssb::LfoWave::Bin;
    auto yOf = [&](double val) { return sc.getCentreY() - (float) val * (sc.getHeight() * 0.5f - 4.f); };

    juce::Path path;
    const int n = (int) sc.getWidth() - 8;
    for (int i = 0; i <= n; ++i)
    {
        double ph = (double) i / n;
        if (stepped) ph = std::floor(ph * steps) / steps;
        double val = ssb::Lfo::shapeValue(w, std::min(ph, 0.99999), shape, 0.5);
        if (uni) val = 0.5 * val + 0.5;
        val = std::clamp(offset + depth * val, -1.0, 1.0);
        const float x = sc.getX() + 4.f + (float) i, y = yOf(val);
        i == 0 ? path.startNewSubPath(x, y) : path.lineTo(x, y);
    }
    g.setColour(colour.withAlpha(depth > 0.0 && t != 0 ? 0.9f : 0.35f));
    g.strokePath(path, juce::PathStrokeType(1.5f));

    const float dx = sc.getX() + 4.f + proc.lfoPhase(index) * (float) n, dy = yOf(proc.lfoValue(index));
    g.setColour(juce::Colours::white);
    g.fillEllipse(dx - 3.5f, dy - 3.5f, 7.f, 7.f);
    const char* hint = t == 0 ? "press MAP" : (depth <= 0.0 && std::abs(offset) < 1e-6 ? "turn up DEPTH" : nullptr);
    if (hint != nullptr)
    {
        g.setColour(textDim);
        g.setFont(10.f);
        g.drawText(hint, sc.reduced(4.f).toNearestInt(), juce::Justification::topRight);
    }
}

void LfoLane::resized()
{
    if (! expanded)
    {
        auto r = getLocalBounds().reduced(8, 4);
        powerButton.setBounds(r.removeFromLeft(56));
        r.removeFromLeft(10);
        titleArea = r;
        return;
    }
    auto r = getLocalBounds().reduced(8, 6);
    auto left = r.removeFromLeft(150);
    titleArea = left.removeFromTop(18);
    powerButton.setBounds(titleArea.removeFromLeft(48));
    titleArea.removeFromLeft(8);
    left.removeFromTop(1);
    wave.setBounds(left.removeFromTop(22));
    left.removeFromTop(3);
    polarity.setBounds(left.removeFromTop(22));
    left.removeFromTop(3);
    auto btns = left.removeFromTop(22);
    syncButton.setBounds(btns.removeFromLeft(56));
    btns.removeFromLeft(4);
    holdButton.setBounds(btns.removeFromLeft(56));
    btns.removeFromLeft(4);
    retrigButton.setBounds(btns);

    r.removeFromLeft(10);
    scopeArea = r.removeFromLeft(140).reduced(0, 2);
    r.removeFromLeft(6);

    auto place = [&](Knob& k, juce::Rectangle<int> cell) {
        k.label.setBounds(cell.removeFromTop(13));
        k.slider.setBounds(cell);
    };
    {
        auto cell = r.removeFromLeft(86).reduced(4, 0);
        targetLabelArea = cell.removeFromTop(13);
        cell.removeFromTop(6);
        mapButton.setBounds(cell.removeFromTop(28));
        cell.removeFromTop(6);
        auto nameRow = cell.removeFromTop(18);
        clearButton.setBounds(nameRow.removeFromRight(18));
        nameRow.removeFromRight(2);
        targetNameArea = nameRow;
    }
    const int cw = r.getWidth() / 8;
    auto rateCell = r.removeFromLeft(cw);
    place(*rateKnob, rateCell);
    place(*divKnob, rateCell);
    for (size_t k = 2; k < knobs.size(); ++k) place(*knobs[k], r.removeFromLeft(cw));
}

void LfoLane::setArmed(bool armed)
{
    mapButton.setToggleState(armed, juce::dontSendNotification);
    mapButton.setButtonText(armed ? "MAPPING" : "MAP");
}

//==============================================================================
int MapOverlay::targetAt(juce::Point<int> p) const
{
    for (int i = 0; i < (int) targets.size(); ++i)
        if (targets[(size_t) i].area.contains(p)) return i;
    return -1;
}

void MapOverlay::paint(juce::Graphics& g)
{
    // Dim everything except the mappable controls and the MAP button (even-odd holes).
    juce::Path dim;
    dim.addRectangle(getLocalBounds().toFloat());
    for (const auto& t : targets) dim.addRoundedRectangle(t.area.toFloat(), 5.f);
    dim.addRoundedRectangle(keepVisible.toFloat().expanded(2.f), 4.f);
    dim.setUsingNonZeroWinding(false);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillPath(dim);

    for (int i = 0; i < (int) targets.size(); ++i)
    {
        const auto a = targets[(size_t) i].area.toFloat();
        const bool h = i == hover;
        if (h)
        {
            g.setColour(colour.withAlpha(0.18f));
            g.fillRoundedRectangle(a, 5.f);
        }
        g.setColour(colour.withAlpha(h ? 1.f : 0.55f));
        g.drawRoundedRectangle(a.reduced(0.5f), 5.f, h ? 2.f : 1.f);
    }

    // banner
    auto banner = juce::Rectangle<int>(0, 0, 520, 30).withCentre({ getWidth() / 2, 26 });
    g.setColour(juce::Colour(0xff111317).withAlpha(0.95f));
    g.fillRoundedRectangle(banner.toFloat(), 6.f);
    g.setColour(colour);
    g.drawRoundedRectangle(banner.toFloat().reduced(0.5f), 6.f, 1.2f);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.drawText(title, banner, juce::Justification::centred);
}

void MapOverlay::mouseMove(const juce::MouseEvent& e)
{
    const int h = targetAt(e.getPosition());
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor(h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void MapOverlay::mouseDown(const juce::MouseEvent& e)
{
    const int i = targetAt(e.getPosition());
    if (i >= 0) { if (onPick) onPick(targets[(size_t) i].modTarget); }
    else if (onCancel) onCancel(); // a click on the MAP button, or anywhere else, cancels
}

bool MapOverlay::keyPressed(const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
    return false;
}

//==============================================================================
CrystalShiftEditor::CrystalShiftEditor(CrystalShiftProcessor& p) : AudioProcessorEditor(p), proc(p), view(p), latticeView(p),
      lfo1(p, 0, teal), lfo2(p, 1, juce::Colour(0xffff6fb5))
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
    addAndMakeVisible(latticeView);
    addAndMakeVisible(lfo1);
    addAndMakeVisible(lfo2);
    lfo1.onPower = lfo2.onPower = [this] { layoutLfos(); };
    lfo1.onMap = [this] { mapLfo == 0 ? endMap() : armMap(0); };
    lfo2.onMap = [this] { mapLfo == 1 ? endMap() : armMap(1); };
    addChildComponent(mapOverlay); // shown only while mapping, above everything
    mapOverlay.onPick = [this](int t) { assignLfoTarget(mapLfo, t); endMap(); };
    mapOverlay.onCancel = [this] { endMap(); };

    const auto& presets = crystalPresets();
    for (int i = 0; i < (int) presets.size(); ++i)
    {
        auto gem = std::make_unique<GemButton>(presets[(size_t) i]);
        gem->onClick = [this, i] { proc.applyPreset(i); refreshSidebar(); };
        addAndMakeVisible(*gem);
        gems.push_back(std::move(gem));
    }

    addKnob("detune", "DETUNE", "").slider.setDoubleClickReturnValue(true, 0.0);
    addKnob("spread", "SPREAD", "");
    addKnob("bandwidth", "BANDWIDTH", "");
    addKnob("ifshift", "IF SHIFT", "");
    addKnob("poles", "POLES", "");
    addKnob("ripple", "RIPPLE", " dB");
    addChoice("sideband", "SIDEBAND");
    addKnob("drive", "DRIVE", " dB");
    addKnob("feedback", "FEEDBACK", " %");
    addKnob("color", "COLOR", " %");
    addChoice("colorband", "COLOR BAND");
    addKnob("comp", "COMP", " %");
    addChoice("ratio", "RATIO");
    addKnob("wah", "WAH", " %");
    addKnob("wahrate", "WAH RATE", "");
    addKnob("mix", "MIX", " %");
    addKnob("output", "OUTPUT", " dB");
    // Spin liquid (Herbertsmithite)
    for (auto [id, name, suffix] : { std::tuple { "liquid", "LIQUID", " %" }, { "gap", "GAP", " dB" },
                                     { "exchange", "EXCHANGE J", "" }, { "lattice", "LATTICE", "" }, { "coherence", "COHERENCE", "" },
                                     { "temperature", "TEMP", " K" }, { "visonhop", "VISON HOP", "" } })
    {
        auto& k = addKnob(id, name, suffix);
        k.slider.setColour(juce::Slider::rotarySliderFillColourId, spinGreen);
        k.slider.setColour(juce::Slider::thumbColourId, spinGreen);
    }
    knobs["liquid"]->slider.setDoubleClickReturnValue(true, 0.0);
    knobs["liquid"]->slider.setTooltip("Spin liquid amount: the crystal's output runs through herbertsmithite's kagome lattice. 0 = off.");
    knobs["gap"]->slider.setTooltip("Input level needed to break a singlet into two spinons.");
    knobs["exchange"]->slider.setTooltip("How often the pairing moves (singlets resonate, spinons hop). Herbertsmithite: 14.4 Hz.");
    knobs["lattice"]->slider.setTooltip("Root pitch of the 12 Cu sites. A spinon rings at its site's pitch.");
    knobs["coherence"]->slider.setTooltip("How long the lattice rings (T60).");
    knobs["temperature"]->slider.setTooltip("Heat. Singlets break on their own with weight exp(-10 K / T) and vison pairs "
                                            "appear with exp(-4 K / T). No phase transition: a smooth crossover.");
    knobs["temperature"]->slider.setDoubleClickReturnValue(true, 0.0);
    knobs["visonhop"]->slider.setTooltip("How often visons move. They hop between hexagons, two that meet annihilate, "
                                         "and one that laps the torus changes the topological sector. 0 = pinned.");
    knobs["visonhop"]->slider.setDoubleClickReturnValue(true, 0.0);
    // Quantum row: crystal and quantum effects, all off at 0
    for (auto [id, name, suffix] : { std::tuple { "spurs", "SPURS", " %" }, { "modehop", "MODE HOP", " %" }, { "field", "FIELD", "" },
                                     { "timecrystal", "TIME XTAL", " %" }, { "melt", "MELT", " %" } })
    {
        auto& k = addKnob(id, name, suffix);
        k.slider.setColour(juce::Slider::rotarySliderFillColourId, quantumViolet);
        k.slider.setColour(juce::Slider::thumbColourId, quantumViolet);
        k.slider.setDoubleClickReturnValue(true, 0.0);
    }
    knobs["spurs"]->slider.setTooltip("Spurious modes: the weaker resonances real crystals have just above their main one. "
                                      "Adds narrow ghost passbands, so faint extra shifted copies ring behind the main one.");
    knobs["modehop"]->slider.setTooltip("Mode hop: a crystal driven hard jumps to its 3rd overtone. Loud input triples the shift, "
                                        "then it falls back as the note decays. Higher = hops at lower levels. Needs Detune or Spread.");
    knobs["field"]->slider.setTooltip("Zeeman field: splits the shift into sodium's anomalous Zeeman pattern (lines at +-1/3, +-1, +-5/3 "
                                      "of the field). Low = swirling, high = a chord of shifts. Left hears sigma+, right sigma-.");
    knobs["timecrystal"]->slider.setTooltip("Time crystal: period doubling. The signal's phase is halved, so it answers an octave down "
                                            "and stays locked. Blends from the normal shift (0) to the sub-octave (100).");
    knobs["melt"]->slider.setTooltip("Melts the time crystal: random slips between its two phase states (a 3 ms crossfade). Needs Time Xtal.");
    for (auto [id, name] : { std::pair { "visons", "VISONS" }, { "sector", "SECTOR" }, { "defects", "ZN DEFECTS" } })
    {
        auto& c = addChoice(id, name);
        c.label.setJustificationType(juce::Justification::centredLeft);
    }
    choices["visons"]->box.setTooltip("Where the visons sit (shaded hexagons). A spinon carried round one flips its phase.");
    choices["sector"]->box.setTooltip("Topological sector: gauge flux through the torus's two holes. Four ground states "
                                      "no local measurement can tell apart; a spinon only hears it by lapping the torus.");
    choices["defects"]->box.setTooltip("Zn on copper sites: those sites go silent and leave the pairing. "
                                       "An odd number of holes always leaves one spinon unpaired.");

    // Arrangements: presets for the spin liquid alone.
    arrangementBox.setTextWhenNothingSelected("Arrangement...");
    arrangementBox.setTooltip("Spin-liquid arrangements: geometric vison, sector and Zn patterns. Changes the spin liquid only.");
    {
        const auto& list = spinArrangements();
        for (int i = 0; i < (int) list.size(); ++i) arrangementBox.addItem(list[(size_t) i].name, i + 1);
    }
    arrangementBox.onChange = [this] {
        const int id = arrangementBox.getSelectedId();
        if (id > 0 && id - 1 != proc.matchingArrangement()) proc.applyArrangement(id - 1);
    };
    addAndMakeVisible(arrangementBox);

    nukeButton.setClickingTogglesState(true);
    nukeButton.setColour(juce::TextButton::buttonColourId, panel);
    nukeButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe5383b));
    nukeButton.setColour(juce::TextButton::textColourOffId, textDim);
    nukeButton.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    nukeButton.setTooltip("1176 'all buttons in' mode on the wet signal: over-compression, pumping, FET grit");
    addAndMakeVisible(nukeButton);
    nukeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "nuke", nukeButton);
    styleLabel(nukeLabel, "ALL BUTTONS");

    // Output low cut: its own panel on the right, with an oversized knob.
    lowCutButton.setClickingTogglesState(true);
    lowCutButton.setColour(juce::TextButton::buttonColourId, panel.brighter(0.05f));
    lowCutButton.setColour(juce::TextButton::buttonOnColourId, lowCutColour);
    lowCutButton.setColour(juce::TextButton::textColourOffId, textDim);
    lowCutButton.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    lowCutButton.setTooltip("Output low cut on/off. Off bypasses it; the knob keeps its setting.");
    lowCutButton.onStateChange = [this] { updateLowCutLook(); };
    addAndMakeVisible(lowCutButton);
    lowCutBtnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "lowcut", lowCutButton);
    lowCutKnob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 100, 20);
    lowCutKnob.setColour(juce::Slider::rotarySliderFillColourId, lowCutColour);
    lowCutKnob.setColour(juce::Slider::thumbColourId, lowCutColour);
    lowCutKnob.setDoubleClickReturnValue(true, 0.0);
    addAndMakeVisible(lowCutKnob);
    lowCutKnobAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, "lowcutfreq", lowCutKnob);

    // Hi cut: same layout as the low cut, directly below it.
    hiCutButton.setClickingTogglesState(true);
    hiCutButton.setColour(juce::TextButton::buttonColourId, panel.brighter(0.05f));
    hiCutButton.setColour(juce::TextButton::buttonOnColourId, hiCutColour);
    hiCutButton.setColour(juce::TextButton::textColourOffId, textDim);
    hiCutButton.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    hiCutButton.setTooltip("Output hi cut on/off. Off bypasses it; the knob keeps its setting.");
    hiCutButton.onStateChange = [this] { updateLowCutLook(); };
    addAndMakeVisible(hiCutButton);
    hiCutBtnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "hicut", hiCutButton);
    hiCutKnob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 100, 20);
    hiCutKnob.setColour(juce::Slider::rotarySliderFillColourId, hiCutColour);
    hiCutKnob.setColour(juce::Slider::thumbColourId, hiCutColour);
    hiCutKnob.setDoubleClickReturnValue(true, 20000.0);
    addAndMakeVisible(hiCutKnob);
    hiCutKnobAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, "hicutfreq", hiCutKnob);
    updateLowCutLook();

    refreshSidebar();
    lfo1.setExpanded(lfo1.isOn());
    lfo2.setExpanded(lfo2.isOn());
    setSize(kSidebarWidth + 900 + kLowCutWidth, editorHeight());
    startTimerHz(30);
}

CrystalShiftEditor::~CrystalShiftEditor() { setLookAndFeel(nullptr); }

void CrystalShiftEditor::styleLabel(juce::Label& l, const char* text)
{
    l.setText(text, juce::dontSendNotification);
    l.setJustificationType(juce::Justification::centred);
    l.setFont(juce::FontOptions(11.f, juce::Font::bold));
    l.setColour(juce::Label::textColourId, textDim);
    addAndMakeVisible(l);
}

CrystalShiftEditor::Knob& CrystalShiftEditor::addKnob(const char* id, const char* name, const char* suffix)
{
    auto k = std::make_unique<Knob>();
    k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 16);
    addAndMakeVisible(k->slider);
    styleLabel(k->label, name);
    k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, k->slider);
    k->slider.setTextValueSuffix(suffix);
    k->slider.updateText();
    auto& ref = *k;
    knobs[id] = std::move(k);
    return ref;
}

CrystalShiftEditor::Choice& CrystalShiftEditor::addChoice(const char* id, const char* name)
{
    auto c = std::make_unique<Choice>();
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter(id)))
        c->box.addItemList(param->choices, 1);
    addAndMakeVisible(c->box);
    styleLabel(c->label, name);
    c->att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, id, c->box);
    auto& ref = *c;
    choices[id] = std::move(c);
    return ref;
}

// 960 px with both lanes open; each folded lane gives back 68 px.
int CrystalShiftEditor::editorHeight() const
{
    auto h = [](const LfoLane& l) { return l.isExpanded() ? LfoLane::kOpenHeight : LfoLane::kFoldedHeight; };
    return 960 - 2 * LfoLane::kOpenHeight + h(lfo1) + h(lfo2);
}

void CrystalShiftEditor::layoutLfos()
{
    if (mapLfo >= 0) endMap();
    lfo1.setExpanded(lfo1.isOn());
    lfo2.setExpanded(lfo2.isOn());
    if (getHeight() != editorHeight()) setSize(getWidth(), editorHeight());
    else resized();
    repaint();
}

void CrystalShiftEditor::updateLowCutLook()
{
    const bool on = lowCutButton.getToggleState();
    lowCutButton.setButtonText(on ? "ON" : "OFF");
    lowCutKnob.setAlpha(on ? 1.0f : 0.45f);
    const bool hon = hiCutButton.getToggleState();
    hiCutButton.setButtonText(hon ? "ON" : "OFF");
    hiCutKnob.setAlpha(hon ? 1.0f : 0.45f);
    repaint(lowCutGraph);
}

void CrystalShiftEditor::refreshSidebar()
{
    const int current = proc.currentPreset();
    const bool edited = proc.presetEdited();
    for (int i = 0; i < (int) gems.size(); ++i)
    {
        auto& gem = *gems[(size_t) i];
        const bool sel = i == current;
        if (gem.selected != sel || gem.edited != (sel && edited))
        {
            gem.selected = sel;
            gem.edited = sel && edited;
            gem.repaint();
        }
    }
}

void CrystalShiftEditor::timerCallback()
{
    lfo1.tick();
    lfo2.tick();
    const auto p = proc.readParams();
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    if (std::memcmp(&p, &lastParams, sizeof p) != 0 || sr != view.sampleRate)
    {
        lastParams = p;
        view.sampleRate = sr;
        // dim the quantum knobs that can't be heard yet
        knobs["melt"]->slider.setAlpha(p.timeCrystal > 0.0 ? 1.0f : 0.45f);
        knobs["modehop"]->slider.setAlpha(p.detuneHz != 0.0 || p.spreadHz != 0.0 ? 1.0f : 0.45f);
        view.repaint();
        refreshSidebar();
        repaint(lowCutGraph);
    }
    latticeView.repaint();
    if (const int a = proc.matchingArrangement(); a != lastArrangement)
    {
        lastArrangement = a;
        arrangementBox.setSelectedId(a + 1, juce::dontSendNotification);
        if (a >= 0) arrangementBox.setTooltip(spinArrangements()[(size_t) a].description);
    }
    const std::array<int, 2> t { p.lfo[0].target, p.lfo[1].target };
    if (t != lastTargets) { lastTargets = t; repaint(); } // move the mapping badges
}

//==============================================================================
// LFO map mode
juce::Rectangle<int> CrystalShiftEditor::areaOf(juce::Component& c, juce::Component* label) const
{
    auto a = getLocalArea(c.getParentComponent(), c.getBounds());
    if (label != nullptr) a = a.getUnion(getLocalArea(label->getParentComponent(), label->getBounds()));
    return a.expanded(2);
}

std::vector<MapOverlay::Target> CrystalShiftEditor::mappableAreas(int lfo)
{
    using T = ssb::ModTarget;
    std::vector<MapOverlay::Target> out;
    static const std::pair<const char*, T> knobTargets[] = {
        { "detune", T::Detune }, { "spread", T::Spread }, { "bandwidth", T::Bandwidth }, { "ifshift", T::IfShift },
        { "poles", T::Poles }, { "ripple", T::Ripple }, { "drive", T::Drive }, { "feedback", T::Feedback },
        { "color", T::Color }, { "comp", T::Comp }, { "wah", T::Wah }, { "wahrate", T::WahRate }, { "mix", T::Mix },
        { "output", T::Output }, { "liquid", T::Liquid }, { "gap", T::Gap }, { "exchange", T::Exchange },
        { "lattice", T::Lattice }, { "coherence", T::Coherence }, { "temperature", T::Temperature },
        { "visonhop", T::VisonHop }, { "spurs", T::Spurs }, { "modehop", T::ModeHop }, { "field", T::Field },
        { "timecrystal", T::TimeCrystal }, { "melt", T::Melt } };
    for (auto [id, t] : knobTargets)
        if (auto it = knobs.find(id); it != knobs.end()) out.push_back({ areaOf(it->second->slider, &it->second->label), (int) t });
    static const std::pair<const char*, T> choiceTargets[] = { { "sideband", T::Sideband }, { "colorband", T::ColorBand }, { "ratio", T::Ratio } };
    for (auto [id, t] : choiceTargets)
        if (auto it = choices.find(id); it != choices.end()) out.push_back({ areaOf(it->second->box, &it->second->label), (int) t });
    out.push_back({ areaOf(nukeButton, &nukeLabel), (int) T::Nuke });
    out.push_back({ areaOf(lowCutButton), (int) T::LowCut });
    out.push_back({ areaOf(lowCutKnob), (int) T::LowCutFreq });
    out.push_back({ areaOf(hiCutButton), (int) T::HiCut });
    out.push_back({ areaOf(hiCutKnob), (int) T::HiCutFreq });
    // the other LFO's Rate and Depth (modulated modulation)
    auto& other = lfo == 0 ? lfo2 : lfo1;
    if (other.isExpanded())
    {
        out.push_back({ areaOf(other.rateControl()), (int) T::OtherLfoRate });
        out.push_back({ areaOf(other.depthControl()), (int) T::OtherLfoDepth });
    }
    return out;
}

void CrystalShiftEditor::armMap(int lfo)
{
    if (mapLfo >= 0) endMap();
    mapLfo = lfo;
    auto& lane = lfo == 0 ? lfo1 : lfo2;
    lane.setArmed(true);
    mapOverlay.targets = mappableAreas(lfo);
    mapOverlay.keepVisible = areaOf(lane.mapButtonComponent());
    mapOverlay.colour = lane.getColour();
    mapOverlay.title = "LFO " + juce::String(lfo + 1) + ": click a control to modulate   (Esc cancels)";
    mapOverlay.setBounds(getLocalBounds());
    mapOverlay.setVisible(true);
    mapOverlay.toFront(true);
    mapOverlay.grabKeyboardFocus();
}

void CrystalShiftEditor::endMap()
{
    if (mapLfo < 0) return;
    (mapLfo == 0 ? lfo1 : lfo2).setArmed(false);
    mapLfo = -1;
    mapOverlay.setVisible(false);
}

void CrystalShiftEditor::assignLfoTarget(int lfo, int modTarget)
{
    if (lfo < 0) return;
    if (auto* prm = proc.apvts.getParameter("lfo" + juce::String(lfo + 1) + "target"))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost(prm->convertTo0to1((float) modTarget));
        prm->endChangeGesture();
    }
}

// A small numbered badge in the LFO's colour on every mapped control.
void CrystalShiftEditor::paintOverChildren(juce::Graphics& g)
{
    for (int l = 0; l < 2; ++l)
    {
        const int t = (int) proc.apvts.getRawParameterValue("lfo" + juce::String(l + 1) + "target")->load();
        auto& lane = l == 0 ? lfo1 : lfo2;
        if (t == 0 || ! lane.isOn()) continue; // a switched-off LFO modulates nothing: no badge
        for (const auto& m : mappableAreas(l))
            if (m.modTarget == t)
            {
                const auto a = m.area.toFloat();
                g.setColour(lane.getColour().withAlpha(0.5f));
                g.drawRoundedRectangle(a.reduced(0.5f), 5.f, 1.f);
                auto badge = juce::Rectangle<float>(16.f, 14.f).withPosition(a.getRight() - 17.f - 18.f * (float) l, a.getY() + 1.f);
                g.setColour(lane.getColour());
                g.fillRoundedRectangle(badge, 4.f);
                g.setColour(juce::Colours::black);
                g.setFont(juce::FontOptions(10.f, juce::Font::bold));
                g.drawText(juce::String(l + 1), badge, juce::Justification::centred);
            }
    }
}

void CrystalShiftEditor::paint(juce::Graphics& g)
{
    g.fillAll(bg);

    // sidebar
    g.setColour(juce::Colour(0xff111317));
    g.fillRect(sidebarArea);
    g.setColour(grid);
    g.drawVerticalLine(sidebarArea.getRight(), 0.f, (float) getHeight());
    g.setColour(textDim);
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    g.drawText("CRYSTAL TYPE", sidebarArea.getX() + 16, 14, sidebarArea.getWidth() - 32, 20, juce::Justification::left);

    // low-cut panel
    g.setColour(juce::Colour(0xff111317));
    g.fillRect(lowCutArea);
    g.setColour(grid);
    g.drawVerticalLine(lowCutArea.getX(), 0.f, (float) getHeight());
    g.setColour(textDim);
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    g.drawText("LOW CUT", lowCutArea.getX() + 16, 14, lowCutArea.getWidth() - 32, 20, juce::Justification::left);
    g.setFont(juce::FontOptions(10.f));
    g.drawText("output, before the hi cut", lowCutArea.getX() + 16, 30, lowCutArea.getWidth() - 32, 14, juce::Justification::left);
    g.drawText("24 dB/oct  |  0 Hz - 1 kHz", lowCutKnob.getBounds().translated(0, lowCutKnob.getHeight() + 2).withHeight(14),
               juce::Justification::centred);

    g.setColour(grid.brighter(0.25f));
    g.drawLine(cutDivider, 1.0f);
    g.setColour(textDim);
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    g.drawText("HI CUT", lowCutArea.getX() + 16, hiCutTitleY, lowCutArea.getWidth() - 32, 20, juce::Justification::left);
    g.setFont(juce::FontOptions(10.f));
    g.drawText("output, last in chain", lowCutArea.getX() + 16, hiCutTitleY + 16, lowCutArea.getWidth() - 32, 14, juce::Justification::left);
    g.drawText("24 dB/oct  |  20 kHz - 500 Hz", hiCutKnob.getBounds().translated(0, hiCutKnob.getHeight() + 2).withHeight(14),
               juce::Justification::centred);

    {   // combined response of the low cut and hi cut, 20 Hz .. 20 kHz
        const auto gr = lowCutGraph.toFloat();
        g.setColour(panel);
        g.fillRoundedRectangle(gr, 4.f);
        const bool on = lowCutButton.getToggleState(), hon = hiCutButton.getToggleState();
        const double fc = lowCutKnob.getValue(), fh = hiCutKnob.getValue();
        const double hiAmt = std::clamp(std::log(20000.0 / std::max(fh, 1.0)) / std::log(1.25), 0.0, 1.0);
        juce::Path path;
        const int n = (int) gr.getWidth() - 8;
        for (int i = 0; i <= n; ++i)
        {
            const double f = 20.0 * std::pow(1000.0, (double) i / n);
            double mag = (on && fc > 0.0) ? 1.0 / std::sqrt(1.0 + std::pow(fc / f, 8.0)) : 1.0;
            if (hon) mag *= 1.0 + hiAmt * (1.0 / std::sqrt(1.0 + std::pow(f / fh, 8.0)) - 1.0);
            const double dbv = std::max(-48.0, 20.0 * std::log10(std::max(mag, 1e-9)));
            const float x = gr.getX() + 4.f + (float) i, y = gr.getY() + 6.f + (float) (-dbv / 48.0) * (gr.getHeight() - 12.f);
            i == 0 ? path.startNewSubPath(x, y) : path.lineTo(x, y);
        }
        g.setColour(on && hon ? juce::Colours::white.withAlpha(0.85f) : on ? lowCutColour : hon ? hiCutColour : textDim.withAlpha(0.5f));
        g.strokePath(path, juce::PathStrokeType(1.6f));
        g.setColour(textDim);
        g.setFont(9.f);
        g.drawText("OUTPUT FILTERS", gr.reduced(4.f).toNearestInt(), juce::Justification::centredTop);
        g.setColour(textDim);
        g.setFont(9.f);
        g.drawText("20", gr.reduced(4.f).toNearestInt(), juce::Justification::bottomLeft);
        g.drawText("20k", gr.reduced(4.f).toNearestInt(), juce::Justification::bottomRight);
    }

    // section dividers and the LFO box
    g.setColour(grid.brighter(0.25f));
    for (const auto& l : dividers) g.drawLine(l, 1.0f);
    g.setColour(panel);
    g.fillRoundedRectangle(lfoBox.toFloat(), 8.f);
    g.setColour(grid.brighter(0.35f));
    g.drawRoundedRectangle(lfoBox.toFloat().reduced(0.5f), 8.f, 1.2f);
    g.drawLine(lfoDivider, 1.0f);

    const int x0 = sidebarArea.getRight() + 16;
    g.setColour(amber);
    g.setFont(juce::FontOptions(20.f, juce::Font::bold));
    g.drawText("CRYSTALSHIFT", x0, 8, 300, 26, juce::Justification::left);
    g.setColour(textDim);
    g.setFont(12.f);
    g.drawText("SSB crystal-filter frequency shifter", x0 + 164, 10, 400, 24, juce::Justification::left);

    // quantum row title
    g.setColour(quantumViolet);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.drawText("QUANTUM", quantumTitle.withTrimmedTop(18).removeFromTop(18), juce::Justification::left);
    g.setColour(textDim);
    g.setFont(10.f);
    g.drawText("crystal & quantum effects", quantumTitle.withTrimmedTop(34).removeFromTop(14), juce::Justification::left);

    // spin-liquid row title
    g.setColour(spinGreen);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.drawText("SPIN LIQUID", spinTitle.withTrimmedTop(18).removeFromTop(18), juce::Justification::left);
    g.setColour(textDim);
    g.setFont(10.f);
    g.drawText("herbertsmithite's kagome lattice", spinTitle.withTrimmedTop(34).removeFromTop(14), juce::Justification::left);
}

void CrystalShiftEditor::resized()
{
    if (mapLfo >= 0) endMap();
    auto all = getLocalBounds();
    sidebarArea = all.removeFromLeft(kSidebarWidth);
    lowCutArea = all.removeFromRight(kLowCutWidth);
    {
        auto lc = lowCutArea.reduced(16, 0).withTrimmedTop(54);
        lowCutButton.setBounds(lc.removeFromTop(36));
        lc.removeFromTop(12);
        lowCutKnob.setBounds(lc.removeFromTop(150));
        lc.removeFromTop(24);
        // shared output-filter graph, between the low cut and hi cut knobs
        lowCutGraph = lc.removeFromTop(90);
        lc.removeFromTop(14);
        cutDivider = juce::Line<float>((float) lowCutArea.getX() + 12.f, (float) lc.getY(), (float) lowCutArea.getRight() - 12.f, (float) lc.getY());
        lc.removeFromTop(12);
        hiCutTitleY = lc.getY();
        lc.removeFromTop(40);
        hiCutButton.setBounds(lc.removeFromTop(36));
        lc.removeFromTop(12);
        hiCutKnob.setBounds(lc.removeFromTop(150));
    }

    auto side = sidebarArea.reduced(10, 0).withTrimmedTop(40).withTrimmedBottom(10);
    const int gemH = std::min(140, side.getHeight() / std::max(1, (int) gems.size()));
    for (auto& gem : gems) gem->setBounds(side.removeFromTop(gemH).reduced(0, 3));

    auto r = all.reduced(14);
    r.removeFromTop(30);
    {
        auto top = r.removeFromTop(160);
        latticeView.setBounds(top.removeFromRight(260));
        top.removeFromRight(8);
        view.setBounds(top);
    }
    r.removeFromTop(8);

    // LFO lanes along the bottom
    auto laneH = [](const LfoLane& l) { return l.isExpanded() ? LfoLane::kOpenHeight : LfoLane::kFoldedHeight; };
    lfo2.setBounds(r.removeFromBottom(laneH(lfo2)));
    r.removeFromBottom(6);
    lfo1.setBounds(r.removeFromBottom(laneH(lfo1)));
    r.removeFromBottom(10);
    auto spinRow = r.removeFromBottom(98);
    spinTitle = spinRow.removeFromLeft(150);
    r.removeFromBottom(12);
    auto quantumRow = r.removeFromBottom(90);
    quantumTitle = quantumRow.removeFromLeft(150);
    r.removeFromBottom(12);

    dividers.clear();
    lfoBox = lfo1.getBounds().getUnion(lfo2.getBounds()).expanded(6);
    lfoDivider = juce::Line<float>((float) lfo1.getX(), (float) lfo1.getBottom() + 3.f,
                                   (float) lfo1.getRight(), (float) lfo1.getBottom() + 3.f);

    auto placeKnobIn = [&](const char* id, juce::Rectangle<int> cell, int maxSize) {
        auto& k = *knobs[id];
        k.label.setBounds(cell.removeFromTop(16));
        k.slider.setBounds(cell.withSizeKeepingCentre(std::min(cell.getWidth() - 8, maxSize), cell.getHeight()));
    };
    auto placeChoiceIn = [&](const char* id, juce::Rectangle<int> cell) {
        auto& c = *choices[id];
        c.label.setBounds(cell.removeFromTop(16));
        c.box.setBounds(cell.withSizeKeepingCentre(cell.getWidth() - 24, 28));
    };
    auto hLine = [&](int y, int x0, int x1) { dividers.emplace_back((float) x0, (float) y + 0.5f, (float) x1, (float) y + 0.5f); };
    auto vLine = [&](int x, int y0, int y1) { dividers.emplace_back((float) x + 0.5f, (float) y0, (float) x + 0.5f, (float) y1); };

    // Spin-liquid row, above the LFOs
    {
        hLine(spinTitle.getY() - 6, spinTitle.getX(), spinRow.getRight());
        arrangementBox.setBounds(spinTitle.getX(), spinTitle.getY() + 54, spinTitle.getWidth() - 12, 26);
        // geometry choices, stacked on the right: label left, menu right
        auto geo = spinRow.removeFromRight(196);
        vLine(geo.getX() - 4, geo.getY() + 4, geo.getBottom() - 4);
        geo = geo.reduced(4, 6).withTrimmedLeft(6);
        const int gh = geo.getHeight() / 3;
        for (auto* id : { "visons", "sector", "defects" })
        {
            auto rowA = geo.removeFromTop(gh);
            auto& c = *choices[id];
            c.label.setBounds(rowA.removeFromLeft(72));
            c.box.setBounds(rowA.withSizeKeepingCentre(rowA.getWidth(), std::min(24, gh - 4)));
        }
        const int sw = spinRow.getWidth() / 7;
        for (auto* id : { "liquid", "gap", "exchange", "lattice", "coherence", "temperature", "visonhop" })
            placeKnobIn(id, spinRow.removeFromLeft(sw), 200);
    }

    // Quantum row: crystal (Spurs, Mode Hop) | Zeeman (Field) | time crystal (Time Xtal, Melt)
    {
        hLine(quantumTitle.getY() - 6, quantumTitle.getX(), quantumRow.getRight());
        const int qw = (quantumRow.getWidth() - 24) / 5;
        placeKnobIn("spurs", quantumRow.removeFromLeft(qw), 200);
        placeKnobIn("modehop", quantumRow.removeFromLeft(qw), 200);
        vLine(quantumRow.getX() + 6, quantumRow.getY() + 4, quantumRow.getBottom() - 4);
        quantumRow.removeFromLeft(12);
        placeKnobIn("field", quantumRow.removeFromLeft(qw), 200);
        vLine(quantumRow.getX() + 6, quantumRow.getY() + 4, quantumRow.getBottom() - 4);
        quantumRow.removeFromLeft(12);
        placeKnobIn("timecrystal", quantumRow.removeFromLeft(qw), 200);
        placeKnobIn("melt", quantumRow.removeFromLeft(qw), 200);
    }

    // Row 1: the shifter and the crystal filter
    auto row1 = r.removeFromTop(108);
    const int w1 = row1.getWidth() / 6;
    for (auto* id : { "detune", "spread", "bandwidth", "ifshift", "poles", "ripple" })
        placeKnobIn(id, row1.removeFromLeft(w1), 200);
    hLine(r.getY() + 6, r.getX(), r.getRight());
    r.removeFromTop(12);

    // Mix and Output stand alone on the right, a touch bigger.
    auto outCol = r.removeFromRight(184);
    vLine(r.getRight() + 0, r.getY() + 4, r.getBottom() - 4);
    r.removeFromRight(12);
    {
        auto c = outCol.withSizeKeepingCentre(outCol.getWidth(), std::min(outCol.getHeight(), 150));
        placeKnobIn("mix", c.removeFromLeft(c.getWidth() / 2), 92);
        placeKnobIn("output", c, 92);
    }

    // Row 2: sideband, mixer drive, feedback loop, colour
    const int rowH = (r.getHeight() - 12) / 2;
    auto row2 = r.removeFromTop(rowH);
    hLine(r.getY() + 6, r.getX(), r.getRight());
    r.removeFromTop(12);
    auto row3 = r;
    const int cw = (row2.getWidth() - 12) / 5;
    placeChoiceIn("sideband", row2.removeFromLeft(cw));
    placeKnobIn("drive", row2.removeFromLeft(cw), 200);
    placeKnobIn("feedback", row2.removeFromLeft(cw), 200);
    placeKnobIn("color", row2.removeFromLeft(cw), 200);
    placeChoiceIn("colorband", row2.removeFromLeft(cw));

    // Row 3: compression (Comp, Ratio, Nuke) | wah (Wah, Wah Rate)
    placeKnobIn("comp", row3.removeFromLeft(cw), 200);
    placeChoiceIn("ratio", row3.removeFromLeft(cw));
    {
        auto nukeCell = row3.removeFromLeft(cw);
        nukeLabel.setBounds(nukeCell.removeFromTop(16));
        nukeButton.setBounds(nukeCell.withSizeKeepingCentre(cw - 36, 44));
    }
    vLine(row3.getX() + 6, row3.getY() + 4, row3.getBottom() - 4);
    row3.removeFromLeft(12);
    placeKnobIn("wah", row3.removeFromLeft(cw), 200);
    placeKnobIn("wahrate", row3.removeFromLeft(cw), 200);
}
