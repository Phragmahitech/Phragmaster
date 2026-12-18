#include "PluginEditor.h"
#include "BinaryData.h"

using P = PhragmasterAudioProcessor;
using L = PhragmasterLookAndFeel;

//==============================================================================
// Look
PhragmasterLookAndFeel::PhragmasterLookAndFeel()
{
    semiBoldFace = juce::Typeface::createSystemTypefaceFor (BinaryData::ChakraPetchSemiBold_ttf, (size_t) BinaryData::ChakraPetchSemiBold_ttfSize);
    boldFace = juce::Typeface::createSystemTypefaceFor (BinaryData::ChakraPetchBold_ttf, (size_t) BinaryData::ChakraPetchBold_ttfSize);

    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff24363e));
    setColour (juce::PopupMenu::textColourId, text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent());
}

juce::Font PhragmasterLookAndFeel::font (float height, bool bold, float tracking) const
{
    const juce::Font base (juce::FontOptions (bold ? boldFace : semiBoldFace).withPointHeight (height));
    return tracking > 0.0f ? base.withExtraKerningFactor (tracking) : base;
}

juce::Colour PhragmasterLookAndFeel::bandColour (int band)
{
    switch (band)
    {
        case 0:  return accent();
        case 1:  return steel();
        case 2:  return mauve();
        case 3:  return lilac();
        default: return juce::Colour (0xffb9c8d2);
    }
}

juce::Path PhragmasterLookAndFeel::chamfered (juce::Rectangle<float> r, float cut)
{
    cut = juce::jmin (cut, r.getWidth() * 0.5f, r.getHeight() * 0.5f);
    juce::Path p;
    p.startNewSubPath (r.getX() + cut, r.getY());
    p.lineTo (r.getRight() - cut, r.getY());
    p.lineTo (r.getRight(), r.getY() + cut);
    p.lineTo (r.getRight(), r.getBottom() - cut);
    p.lineTo (r.getRight() - cut, r.getBottom());
    p.lineTo (r.getX() + cut, r.getBottom());
    p.lineTo (r.getX(), r.getBottom() - cut);
    p.lineTo (r.getX(), r.getY() + cut);
    p.closeSubPath();
    return p;
}

void PhragmasterLookAndFeel::drawPanel (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, const juce::Font& f)
{
    const auto shape = chamfered (r, 8.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.28f), 14, { 0, 4 }).drawForPath (g, shape);
    g.setGradientFill (juce::ColourGradient (panelTop(), 0.0f, r.getY(), panelBottom(), 0.0f, r.getBottom(), false));
    g.fillPath (shape);
    g.setColour (edge().withAlpha (0.8f));
    g.strokePath (shape, juce::PathStrokeType (0.6f));
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 8.0f, r.getRight() - 8.0f);

    if (title.isNotEmpty())
    {
        g.setFont (f);
        g.setColour (lilac());
        g.drawText (title, r.withHeight (22.0f).translated (12.0f, 4.0f).withWidth (r.getWidth() - 24.0f), juce::Justification::centredLeft, false);
    }
}

void PhragmasterLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float start, float end, juce::Slider& s)
{
    const bool big = (bool) s.getProperties().getWithDefault ("big", false);
    const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
    const auto colour = s.getProperties().contains ("colour") ? juce::Colour ((juce::uint32) (juce::int64) s.getProperties()["colour"]) : accent();
    const bool enabled = s.isEnabled();

    auto area = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);

    // Nom en haut, valeur en bas
    const float nameH = big ? 18.0f : 13.0f, valueH = big ? 20.0f : 14.0f;
    auto nameArea = area.removeFromTop (nameH);
    auto valueArea = area.removeFromBottom (valueH);

    g.setColour (enabled ? dim() : dim().withAlpha (0.4f));
    g.setFont (font (big ? 12.0f : 9.5f, true, 0.18f));
    g.drawText (s.getName(), nameArea, juce::Justification::centred, false);

    g.setColour (enabled ? text() : text().withAlpha (0.35f));
    g.setFont (font (big ? 15.0f : 10.5f, true, 0.04f));
    g.drawText (s.getTextFromValue (s.getValue()), valueArea, juce::Justification::centred, false);

    const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - (big ? 6.0f : 3.0f);
    const auto c = area.getCentre();
    const float arcR = radius, bodyR = radius - (big ? 10.0f : 5.5f);
    const float thick = big ? 2.6f : 1.6f;   // traits fins

    // Piste
    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, start, end, true);
    g.setColour (juce::Colour (0xff1a2930));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Valeur (dégradé orange -> mauve ; depuis le centre pour les réglages bipolaires)
    const float angle = start + pos * (end - start);
    const float from = bipolar ? start + 0.5f * (end - start) : start;
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path value;
        value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        juce::ColourGradient grad (colour, c.x - arcR, c.y + arcR, mauve(), c.x + arcR, c.y - arcR, false);
        if (colour != accent())
            grad = juce::ColourGradient (colour, c.x - arcR, c.y, colour.brighter (0.25f), c.x + arcR, c.y, false);
        g.setGradientFill (grad);
        g.setOpacity (enabled ? 1.0f : 0.35f);
        g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setOpacity (1.0f);
    }

    // Corps : anneau cuivre, centre turquoise sombre
    juce::DropShadow (juce::Colours::black.withAlpha (0.35f), big ? 14 : 7, { 0, big ? 4 : 2 })
        .drawForPath (g, [&] { juce::Path p; p.addEllipse (juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (c)); return p; }());
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4f6873), c.x, c.y - bodyR, juce::Colour (0xff2a3c44), c.x, c.y + bodyR, false));
    g.fillEllipse (juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (c));
    g.setColour (lilac().withAlpha (enabled ? 0.85f : 0.35f));
    g.drawEllipse (juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (c), big ? 0.9f : 0.6f);

    // Index
    const auto tip = c.getPointOnCircumference (bodyR - (big ? 6.0f : 3.0f), angle);
    const auto base = c.getPointOnCircumference (bodyR * (big ? 0.35f : 0.25f), angle);
    g.setColour (enabled ? text() : text().withAlpha (0.35f));
    g.drawLine ({ base, tip }, big ? 1.6f : 1.1f);
}

void PhragmasterLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto area = b.getLocalBounds().toFloat().reduced (0.5f);
    const auto shape = chamfered (area, juce::jmin (5.0f, area.getHeight() * 0.25f));
    const bool on = b.getToggleState();
    const auto tint = b.getProperties().contains ("colour") ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["colour"]) : accent();

    if (on)
    {
        juce::ColourGradient grad (tint, area.getX(), area.getY(), tint == accent() ? mauve() : tint.darker (0.3f), area.getRight(), area.getBottom(), false);
        g.setGradientFill (grad);
        g.fillPath (shape);
        g.setColour (juce::Colours::white.withAlpha (over ? 0.35f : 0.18f));
        g.strokePath (shape, juce::PathStrokeType (0.6f));
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a5059), 0.0f, area.getY(), juce::Colour (0xff2e424a), 0.0f, area.getBottom(), false));
        g.fillPath (shape);
        g.setColour (over ? tint.withAlpha (0.9f) : edge());
        g.strokePath (shape, juce::PathStrokeType (0.6f));
    }

    if (down)
    {
        g.setColour (juce::Colours::black.withAlpha (0.2f));
        g.fillPath (shape);
    }
}

void PhragmasterLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool on = b.getToggleState();
    auto colour = on ? juce::Colour (0xff0b1216) : text();
    if (! b.isEnabled())
        colour = colour.withAlpha (0.3f);
    g.setColour (colour);
    g.setFont (font (juce::jlimit (8.5f, 11.0f, (float) b.getHeight() * 0.42f), true, 0.14f));
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (2, 0), juce::Justification::centred, true);
}

void PhragmasterLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (juce::Colour (0xff24363e));
    g.setColour (edge());
    g.drawRect (juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h), 0.6f);
}

void PhragmasterLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                           bool isHighlighted, bool isTicked, bool, const juce::String& itemText,
                                           const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour (edge());
        g.fillRect (area.reduced (10, 0).withHeight (1).withY (area.getCentreY()));
        return;
    }

    auto r = area.reduced (3, 1);
    if (isHighlighted && isActive)
    {
        g.setGradientFill (juce::ColourGradient (accent(), (float) r.getX(), 0.0f, mauve(), (float) r.getRight(), 0.0f, false));
        g.fillRect (r);
    }
    if (isTicked)
    {
        g.setColour (isHighlighted ? juce::Colours::white : accent());
        g.fillRect (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ (float) r.getX() + 12.0f, (float) r.getCentreY() }));
    }
    g.setColour (! isActive ? dim().withAlpha (0.6f) : isHighlighted ? juce::Colours::white : text());
    g.setFont (getPopupMenuFont());
    g.drawText (itemText, r.withTrimmedLeft (24).withTrimmedRight (10), juce::Justification::centredLeft, true);
}

void PhragmasterLookAndFeel::getIdealPopupMenuItemSize (const juce::String& itemText, bool isSeparator, int, int& w, int& h)
{
    if (isSeparator) { w = 60; h = 9; return; }
    h = 24;
    w = juce::jmax (150, (int) std::ceil (juce::GlyphArrangement::getStringWidth (getPopupMenuFont(), itemText)) + 44);
}

//==============================================================================
// Façade (900 x 540)
namespace
{
    // LOW FOCUS à gauche, CHARACTER à droite
    const juce::Rectangle<int> focusArea     { 24, 80, 418, 400 };
    const juce::Rectangle<int> characterArea { 458, 80, 418, 400 };

    const char* modeCaption (int mode)
    {
        static const char* captions[] = { "TRIODE  /  EVEN HARMONICS  /  BLOOM",
                                          "TAPE  /  ODD  /  HIGH-END COMPRESSION",
                                          "TRANSFORMER  /  LOW-MID WEIGHT",
                                          "CLASS A  /  SOFT GLUE",
                                          "SOFT CLIP  /  PEAKS ONLY" };
        return captions[juce::jlimit (0, phragmaster::numSatModes - 1, mode)];
    }
    const juce::Rectangle<int> outputArea    { 24, 496, 852, 88 };

    juce::Rectangle<float> readoutArea (juce::Rectangle<int> panel)
    {
        const float h = panel == focusArea ? 92.0f : 66.0f;
        return { (float) panel.getX() + 24.0f, (float) panel.getBottom() - 16.0f - h, (float) panel.getWidth() - 48.0f, h };
    }
}

PhragmasterFacade::PhragmasterFacade (PhragmasterAudioProcessor& p)
    : audioProcessor (p),
      presetBar (p.presets, [this] (float size, bool bold, float tracking) { return lookAndFeel.font (size, bold, tracking); })
{
    setLookAndFeel (&lookAndFeel);
    setSize (width, height);

    knob (characterKnob, P::characterId, "CHARACTER",
          { characterArea.getCentreX() - 105, characterArea.getY() + 20, 210, 216 }, true, L::accent());
    knob (focusKnob, P::lowFocusId, "LOW FOCUS",
          { focusArea.getCentreX() - 80, focusArea.getY() + 12, 160, 166 }, true, L::lilac());

    // Bas : cinq petits boutons sous LOW FOCUS
    {
        struct K { juce::Slider* s; const char* id; const char* name; bool bip; };
        const K ks[] = { { &driveKnob, P::lowDriveId, "DRIVE", false }, { &clipKnob, P::lowClipId, "CLIP", false },
                         { &balanceKnob, P::balanceId, "BALANCE", true }, { &punchKnob, P::punchId, "PUNCH", true },
                         { &tailKnob, P::tailId, "TAIL", true } };
        int x = focusArea.getX() + 17;
        for (const auto& k : ks)
        {
            knob (*k.s, k.id, k.name, { x, focusArea.getY() + 200, 72, 82 }, false, L::lilac());
            if (k.bip) k.s->getProperties().set ("bipolar", true);
            x += 78;
        }
    }

    // Modes de saturation, juste sous CHARACTER
    {
        const auto names = P::satModeNames();
        const int w = 72, gap = 6, total = phragmaster::numSatModes * w + (phragmaster::numSatModes - 1) * gap;
        int x = characterArea.getCentreX() - total / 2;
        for (int m = 0; m < phragmaster::numSatModes; ++m)
        {
            auto& b = modeButtons[m];
            b.setButtonText (names[m]);
            b.setComponentID ("mode" + juce::String (m));
            b.setBounds (x, characterArea.getY() + 246, w, 24);
            b.setWantsKeyboardFocus (false);
            b.onClick = [this, m] { if (modeAttachment != nullptr) modeAttachment->setValueAsCompleteGesture ((float) m); };
            addAndMakeVisible (b);
            x += w + gap;
        }
        modeAttachment = std::make_unique<juce::ParameterAttachment> (*audioProcessor.apvts.getParameter (P::satModeId),
                                                                       [this] (float value) { modeIndex = juce::roundToInt (value); updateChoiceButtons(); });
        modeAttachment->sendInitialUpdate();
    }

    // Sortie
    crossoverButton.setComponentID ("crossover");
    crossoverButton.setBounds (outputArea.getX() + 96, outputArea.getY() + 36, 74, 30);
    crossoverButton.setWantsKeyboardFocus (false);
    crossoverButton.onClick = [this] { showCrossoverMenu(); };
    addAndMakeVisible (crossoverButton);
    crossoverAttachment = std::make_unique<juce::ParameterAttachment> (*audioProcessor.apvts.getParameter (P::crossoverId),
                                                                        [this] (float value) { crossoverIndex = juce::roundToInt (value); updateCrossoverText(); });
    crossoverAttachment->sendInitialUpdate();

    // Phase de la séparation
    {
        const auto names = P::phaseNames();
        const int widths[] = { 66, 92 };
        int x = outputArea.getX() + 184;
        for (int i = 0; i < 2; ++i)
        {
            auto& b = phaseButtons[i];
            b.setButtonText (names[i]);
            b.setComponentID (i == 0 ? "phaseLinear" : "phaseNonLinear");
            b.setBounds (x, outputArea.getY() + 36, widths[i], 30);
            b.setWantsKeyboardFocus (false);
            b.getProperties().set ("colour", (juce::int64) L::lilac().getARGB());
            b.onClick = [this, i] { if (phaseAttachment != nullptr) phaseAttachment->setValueAsCompleteGesture ((float) i); };
            addAndMakeVisible (b);
            x += widths[i] + 4;
        }
        phaseAttachment = std::make_unique<juce::ParameterAttachment> (*audioProcessor.apvts.getParameter (P::phaseId),
                                                                        [this] (float value) { phaseIndex = juce::roundToInt (value); updateChoiceButtons(); });
        phaseAttachment->sendInitialUpdate();
    }

    knob (trimKnob, P::trimId, "TRIM", { outputArea.getX() + 352, outputArea.getY() + 10, 66, 74 }, false, L::accent());
    trimKnob.getProperties().set ("bipolar", true);
    toggle (deltaButton, P::deltaId, { outputArea.getX() + 430, outputArea.getY() + 36, 60, 30 });
    toggle (soloButton, P::lowSoloId, { outputArea.getX() + 496, outputArea.getY() + 36, 88, 30 });
    toggle (bypassButton, P::bypassId, { outputArea.getX() + 590, outputArea.getY() + 36, 68, 30 });
    soloButton.getProperties().set ("colour", (juce::int64) L::lilac().getARGB());
    deltaButton.getProperties().set ("colour", (juce::int64) L::mauve().getARGB());

    // Presets
    addAndMakeVisible (presetBar);
    presetBar.setBounds (width - 24 - 70 - 12 - phragma::PresetBar::idealWidth, 24, phragma::PresetBar::idealWidth, 28);
    presetBar.attachSavePanelTo (*this);

    startTimerHz (20);
}

PhragmasterFacade::~PhragmasterFacade()
{
    stopTimer();
    crossoverAttachment.reset();
    modeAttachment.reset();
    phaseAttachment.reset();
    setLookAndFeel (nullptr);
}

juce::Component* PhragmasterFacade::findControl (const juce::String& componentId)
{
    for (auto* c : getChildren())
        if (c->getComponentID() == componentId)
            return c;
    return nullptr;
}

void PhragmasterFacade::knob (juce::Slider& s, const char* id, const juce::String& name, juce::Rectangle<int> area, bool big, juce::Colour colour)
{
    s.setName (name);
    s.setComponentID (id);
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    s.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    s.setMouseDragSensitivity (big ? 320 : 220);
    s.setVelocityBasedMode (false);
    s.getProperties().set ("big", big);
    s.getProperties().set ("colour", (juce::int64) colour.getARGB());
    s.setBounds (area);
    addAndMakeVisible (s);
    sliderAttachments.push_back (std::make_unique<APVTS::SliderAttachment> (audioProcessor.apvts, id, s));
    s.setDoubleClickReturnValue (true, (double) audioProcessor.apvts.getParameter (id)->convertFrom0to1 (audioProcessor.apvts.getParameter (id)->getDefaultValue()));
}

void PhragmasterFacade::toggle (juce::TextButton& b, const char* id, juce::Rectangle<int> area)
{
    b.setComponentID (id);
    b.setClickingTogglesState (true);
    b.setBounds (area);
    b.setWantsKeyboardFocus (false);
    addAndMakeVisible (b);
    buttonAttachments.push_back (std::make_unique<APVTS::ButtonAttachment> (audioProcessor.apvts, id, b));
}

void PhragmasterFacade::updateChoiceButtons()
{
    for (int m = 0; m < phragmaster::numSatModes; ++m)
        modeButtons[m].setToggleState (m == modeIndex, juce::dontSendNotification);
    for (int i = 0; i < 2; ++i)
        phaseButtons[i].setToggleState (i == phaseIndex, juce::dontSendNotification);
    repaint();
}

void PhragmasterFacade::updateCrossoverText()
{
    const int index = crossoverIndex;
    crossoverButton.setButtonText (P::crossoverNames()[juce::jlimit (0, phragmaster::numCrossovers - 1, index)]);
    repaint();
}

void PhragmasterFacade::showCrossoverMenu()
{
    const int current = (int) audioProcessor.apvts.getRawParameterValue (P::crossoverId)->load();
    juce::PopupMenu menu;
    const auto names = P::crossoverNames();
    for (int i = 0; i < names.size(); ++i)
        menu.addItem (i + 1, names[i], true, i == current);

    juce::Component::SafePointer<PhragmasterFacade> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&crossoverButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result <= 0 || safe->crossoverAttachment == nullptr)
                                return;
                            safe->crossoverAttachment->setValueAsCompleteGesture ((float) (result - 1));
                        });
}

void PhragmasterFacade::timerCallback()
{
    shownClip = juce::jmax (audioProcessor.getLowClipDb(), shownClip * 0.85f);
    shownCorr += 0.3f * (audioProcessor.getLowCorrelation() - shownCorr);
    const float sub = audioProcessor.getSubCutDb();
    shownSub += 0.35f * (sub - shownSub);
    const float harm = juce::jlimit (-60.0f, 0.0f, audioProcessor.getHarmonicsDb());
    shownHarm += 0.35f * (harm - shownHarm);

    auto toDb = [] (float g) { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; };
    inLevel = juce::jmax (toDb (audioProcessor.takeInputPeak()), inLevel - 2.5f);
    outLevel = juce::jmax (toDb (audioProcessor.takeOutputPeak()), outLevel - 2.5f);

    repaint (readoutArea (characterArea).toNearestInt().expanded (2));
    repaint (readoutArea (focusArea).toNearestInt().expanded (2));
    repaint (outputArea.withTrimmedLeft (656));
}

void PhragmasterFacade::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff24343c), 0.0f, 0.0f, L::ground(), 0.0f, (float) height, false));
    g.fillAll();

    // En-tête
    g.setColour (L::lilac());
    g.setFont (lookAndFeel.font (24.0f, true, 0.14f));
    g.drawText ("PHRAGMASTER", juce::Rectangle<float> (26.0f, 14.0f, 300.0f, 40.0f), juce::Justification::centredLeft, false);
    g.setColour (L::dim());
    g.setFont (lookAndFeel.font (9.0f, true, 0.22f));
    g.drawText ("MASTER CHARACTER", juce::Rectangle<float> (262.0f, 20.0f, 160.0f, 14.0f), juce::Justification::centredLeft, false);
    g.drawText ("BY PHRAGMA", juce::Rectangle<float> (262.0f, 36.0f, 160.0f, 14.0f), juce::Justification::centredLeft, false);
    g.setColour (L::dim().withAlpha (0.8f));
    g.drawText ("V" PHRAGMASTER_VERSION, juce::Rectangle<float> ((float) width - 94.0f, 24.0f, 70.0f, 28.0f), juce::Justification::centredRight, false);

    juce::ColourGradient line (L::accent(), 24.0f, 0.0f, L::mauve(), (float) width - 24.0f, 0.0f, false);
    g.setGradientFill (line);
    g.fillRect (24.0f, 64.0f, (float) width - 48.0f, 1.5f);

    const auto titleFont = lookAndFeel.font (10.5f, true, 0.28f);
    L::drawPanel (g, characterArea.toFloat(), {}, titleFont);
    L::drawPanel (g, focusArea.toFloat(), {}, titleFont);
    L::drawPanel (g, outputArea.toFloat(), "OUTPUT", titleFont);

    const int index = crossoverIndex;
    const auto xo = P::crossoverNames()[juce::jlimit (0, phragmaster::numCrossovers - 1, index)].toUpperCase();

    g.setColour (L::dim());
    g.setFont (lookAndFeel.font (9.0f, true, 0.2f));
    g.drawText (juce::String (modeCaption (modeIndex)) + "  /  ABOVE " + xo, characterArea.toFloat().withY ((float) characterArea.getY() + 280.0f).withHeight (14.0f),
                juce::Justification::centred, false);
    g.drawText ("MONO BELOW " + xo + "  /  SUB RUMBLE CONTROL", focusArea.toFloat().withY ((float) focusArea.getY() + 180.0f).withHeight (14.0f),
                juce::Justification::centred, false);

    g.setFont (lookAndFeel.font (9.5f, true, 0.18f));
    g.drawText ("CROSSOVER", juce::Rectangle<float> ((float) outputArea.getX() + 14.0f, (float) outputArea.getY() + 36.0f, 80.0f, 30.0f),
                juce::Justification::centredLeft, false);
    g.setFont (lookAndFeel.font (8.5f, true, 0.2f));
    g.drawText ("PHASE  " + juce::String (phaseIndex == 0 ? "/  ~70 MS LATENCY" : "/  ~1 MS LATENCY"),
                juce::Rectangle<float> ((float) outputArea.getX() + 184.0f, (float) outputArea.getY() + 16.0f, 170.0f, 16.0f),
                juce::Justification::centredLeft, false);
}

void PhragmasterFacade::paintOverChildren (juce::Graphics& g)
{
    auto screen = [&] (juce::Rectangle<float> area)
    {
        const auto shape = L::chamfered (area, 6.0f);
        g.setColour (L::screen());
        g.fillPath (shape);
        g.setColour (L::edge());
        g.strokePath (shape, juce::PathStrokeType (0.6f));
    };

    auto bar = [&] (juce::Rectangle<float> row, float t, juce::Colour a, juce::Colour b)
    {
        g.setColour (juce::Colour (0xff1e2e35));
        g.fillRect (row);
        g.setGradientFill (juce::ColourGradient (a, row.getX(), 0.0f, b, row.getRight(), 0.0f, false));
        g.fillRect (row.withWidth (row.getWidth() * juce::jlimit (0.0f, 1.0f, t)));
    };

    const float character = audioProcessor.apvts.getRawParameterValue (P::characterId)->load();
    const float focus = audioProcessor.apvts.getRawParameterValue (P::lowFocusId)->load();
    const bool bypass = audioProcessor.apvts.getRawParameterValue (P::bypassId)->load() > 0.5f;

    // CHARACTER : harmoniques ajoutées
    {
        auto area = readoutArea (characterArea);
        screen (area);
        g.setFont (lookAndFeel.font (9.0f, true, 0.2f));
        g.setColour (L::dim());
        g.drawText ("HARMONICS", area.withHeight (20.0f).translated (12.0f, 6.0f), juce::Justification::centredLeft, false);
        const bool active = character > 0.05f && ! bypass && shownHarm > -59.0f;
        g.setColour (L::accent());
        g.setFont (lookAndFeel.font (22.0f, true, 0.04f));
        g.drawText (active ? juce::String (shownHarm, 1) + " dB" : "OFF",
                    area.withTrimmedTop (24.0f).withTrimmedLeft (12.0f).withWidth (140.0f), juce::Justification::centredLeft, false);
        bar (area.withTrimmedLeft (170.0f).reduced (12.0f, 27.0f), active ? (shownHarm + 40.0f) / 34.0f : 0.0f, L::steel(), L::accent());
    }

    // LOW FOCUS : sub retiré, mono, clip, corrélation, repère du kick
    {
        auto area = readoutArea (focusArea);
        screen (area);
        const bool active = ! bypass;
        g.setFont (lookAndFeel.font (9.0f, true, 0.2f));
        g.setColour (L::dim());
        g.drawText ("SUB", area.withHeight (20.0f).translated (12.0f, 6.0f), juce::Justification::centredLeft, false);
        g.setColour (L::lilac());
        g.setFont (lookAndFeel.font (22.0f, true, 0.04f));
        g.drawText (active && focus > 0.05f ? (shownSub > 0.05f ? "-" : "") + juce::String (shownSub, 1) + " dB" : "OFF",
                    juce::Rectangle<float> (area.getX() + 12.0f, area.getY() + 24.0f, 120.0f, 28.0f), juce::Justification::centredLeft, false);

        const bool locked = audioProcessor.isKickLocked();
        const float balance = audioProcessor.apvts.getRawParameterValue (P::balanceId)->load();
        g.setFont (lookAndFeel.font (8.5f, true, 0.18f));
        g.setColour (std::abs (balance) > 0.5f && ! locked ? L::lilac() : L::dim());
        g.drawText (locked ? "KICK LOCKED" : "PLAY TO LOCK KICK",
                    juce::Rectangle<float> (area.getX() + 12.0f, area.getBottom() - 34.0f, 140.0f, 12.0f), juce::Justification::centredLeft, false);
        g.setColour (L::dim());
        g.drawText ("LOW CORR  " + juce::String (shownCorr >= 0.0f ? "+" : "") + juce::String (shownCorr, 2),
                    juce::Rectangle<float> (area.getX() + 12.0f, area.getBottom() - 20.0f, 140.0f, 12.0f), juce::Justification::centredLeft, false);

        auto right = area.withTrimmedLeft (150.0f).reduced (12.0f, 9.0f);
        g.setFont (lookAndFeel.font (9.0f, true, 0.2f));
        const int mono = juce::roundToInt (juce::jmin (100.0f, focus * 2.0f));
        g.drawText ("MONO LOW END  " + juce::String (active ? mono : 0) + " %", right.removeFromTop (13.0f), juce::Justification::centredLeft, false);
        bar (right.removeFromTop (5.0f), active ? (float) mono / 100.0f : 0.0f, L::mauve(), L::lilac());
        right.removeFromTop (6.0f);
        g.setColour (L::dim());
        g.drawText ("SUB CUT", right.removeFromTop (13.0f), juce::Justification::centredLeft, false);
        bar (right.removeFromTop (5.0f), active ? shownSub / 15.0f : 0.0f, L::mauve(), L::lilac());
        right.removeFromTop (6.0f);
        g.setColour (L::dim());
        g.drawText ("LOW CLIP  " + juce::String (shownClip, 1) + " dB", right.removeFromTop (13.0f), juce::Justification::centredLeft, false);
        bar (right.removeFromTop (5.0f), active ? shownClip / 6.0f : 0.0f, L::mauve(), L::lilac());
    }

    // Crêtes entrée / sortie
    {
        auto area = juce::Rectangle<float> ((float) outputArea.getX() + 672.0f, (float) outputArea.getY() + 30.0f, 166.0f, 44.0f);
        for (int i = 0; i < 2; ++i)
        {
            auto row = area.removeFromTop (22.0f).reduced (0.0f, 5.0f);
            g.setColour (L::dim());
            g.setFont (lookAndFeel.font (8.5f, true, 0.2f));
            g.drawText (i == 0 ? "IN" : "OUT", row.removeFromLeft (30.0f), juce::Justification::centredLeft, false);
            const float level = i == 0 ? inLevel : outLevel;
            auto valueArea = row.removeFromRight (56.0f);
            bar (row, (level + 60.0f) / 63.0f, L::steel(), level > -0.1f ? L::mauve() : L::accent());
            g.setColour (level > -0.1f ? L::lilac() : L::text());
            g.drawText (level > -99.0f ? juce::String (level, 1) : "-INF", valueArea, juce::Justification::centredRight, false);
        }
    }
}

//==============================================================================
PhragmasterAudioProcessorEditor::PhragmasterAudioProcessorEditor (PhragmasterAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), facade (p)
{
    addAndMakeVisible (facade);

    const int savedWidth = (int) audioProcessor.apvts.state.getProperty ("editorWidth", PhragmasterFacade::width);

    setResizable (true, true);
    setResizeLimits (juce::roundToInt (PhragmasterFacade::width * 0.6), juce::roundToInt (PhragmasterFacade::height * 0.6),
                     juce::roundToInt (PhragmasterFacade::width * 1.5), juce::roundToInt (PhragmasterFacade::height * 1.5));
    getConstrainer()->setFixedAspectRatio ((double) PhragmasterFacade::width / (double) PhragmasterFacade::height);

    facade.getPresetBar().getScale = [this] { return getUiScale(); };
    facade.getPresetBar().setScale = [this] (float scale) { setUiScale (scale); };

    const int shownWidth = juce::jlimit (juce::roundToInt (PhragmasterFacade::width * 0.6), juce::roundToInt (PhragmasterFacade::width * 1.5), savedWidth);
    setSize (shownWidth, juce::roundToInt ((double) shownWidth * PhragmasterFacade::height / PhragmasterFacade::width));
    sized = true;
    resized();
}

PhragmasterAudioProcessorEditor::~PhragmasterAudioProcessorEditor() = default;

void PhragmasterAudioProcessorEditor::setUiScale (float scale)
{
    scale = juce::jlimit (0.6f, 1.5f, scale);
    setSize (juce::roundToInt ((float) PhragmasterFacade::width * scale), juce::roundToInt ((float) PhragmasterFacade::height * scale));
}

void PhragmasterAudioProcessorEditor::resized()
{
    facade.setTransform (juce::AffineTransform::scale (getUiScale()));
    facade.getPresetBar().refresh();

    if (sized)
        audioProcessor.apvts.state.setProperty ("editorWidth", getWidth(), nullptr);
}
