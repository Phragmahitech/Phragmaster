#pragma once

#include "PluginProcessor.h"
#include "PresetBar.h"

/**
    Look Phragma (le même que Phlick / Phocus) : skin « Phragma electricity » éclairci — panneaux bleu nuit,
    texte clair, accents bleu clair (#3CD2F8) et mauve (#9850E8), lilas (#C898F8), traits fins.
    Police Chakra Petch embarquée.
*/
class PhragmasterLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    PhragmasterLookAndFeel();

    static juce::Colour ground()      { return juce::Colour (0xff1d2a31); }
    static juce::Colour panelTop()    { return juce::Colour (0xff344a53); }
    static juce::Colour panelBottom() { return juce::Colour (0xff2b3e46); }
    static juce::Colour edge()        { return juce::Colour (0xff557282); }
    static juce::Colour screen()      { return juce::Colour (0xff17262d); }
    static juce::Colour text()        { return juce::Colour (0xfff2f7fa); }
    static juce::Colour dim()         { return juce::Colour (0xffb3c6d0); }
    static juce::Colour accent()      { return juce::Colour (0xff3cd2f8); }
    static juce::Colour mauve()       { return juce::Colour (0xff9850e8); }
    static juce::Colour lilac()       { return juce::Colour (0xffc898f8); }
    static juce::Colour steel()       { return juce::Colour (0xff5a8cf0); }

    static juce::Colour bandColour (int band);
    static juce::Path chamfered (juce::Rectangle<float> r, float cut);
    static void drawPanel (juce::Graphics&, juce::Rectangle<float> r, const juce::String& title, const juce::Font& font);

    juce::Font font (float height, bool bold, float tracking = 0.0f) const;

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;

    juce::Font getPopupMenuFont() override                  { return font (12.0f, true, 0.06f); }
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon, const juce::Colour* textColour) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight, int& w, int& h) override;

private:
    juce::Typeface::Ptr semiBoldFace, boldFace;
};

//==============================================================================
/** La façade à taille fixe ; l'éditeur la met à l'échelle. */
class PhragmasterFacade final : public juce::Component,
                                private juce::Timer
{
public:
    static constexpr int width = 900, height = 600;

    explicit PhragmasterFacade (PhragmasterAudioProcessor&);
    ~PhragmasterFacade() override;

    phragma::PresetBar& getPresetBar() noexcept         { return presetBar; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;

    // Pour les tests
    juce::Component* findControl (const juce::String& componentId);

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    void knob (juce::Slider&, const char* id, const juce::String& name, juce::Rectangle<int> area, bool big, juce::Colour colour);
    void toggle (juce::TextButton&, const char* id, juce::Rectangle<int> area);
    void timerCallback() override;
    void showCrossoverMenu();
    void updateCrossoverText();
    void updateChoiceButtons();

    PhragmasterAudioProcessor& audioProcessor;
    PhragmasterLookAndFeel lookAndFeel;

    juce::Slider characterKnob, focusKnob, trimKnob;
    juce::Slider driveKnob, clipKnob, balanceKnob, punchKnob, tailKnob;
    juce::TextButton deltaButton { "DELTA" }, bypassButton { "BYPASS" }, soloButton { "LOW SOLO" }, crossoverButton { "140 Hz" };
    std::unique_ptr<juce::ParameterAttachment> crossoverAttachment, modeAttachment, phaseAttachment;
    juce::TextButton modeButtons[phragmaster::numSatModes];
    juce::TextButton phaseButtons[2];
    int modeIndex = (int) phragmaster::SatMode::console, phaseIndex = 0;

    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonAttachments;

    int crossoverIndex = 2;
    float shownClip = 0.0f, shownCorr = 1.0f;
    float shownSub = 0.0f, shownHarm = -60.0f, inLevel = -60.0f, outLevel = -60.0f;

    // Barre des presets et de la taille : déclarée en dernier, détruite en premier.
    phragma::PresetBar presetBar;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PhragmasterFacade)
};

//==============================================================================
class PhragmasterAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PhragmasterAudioProcessorEditor (PhragmasterAudioProcessor&);
    ~PhragmasterAudioProcessorEditor() override;

    void resized() override;

    PhragmasterFacade& getFacade() noexcept             { return facade; }
    float getUiScale() const                            { return (float) getWidth() / (float) PhragmasterFacade::width; }
    void setUiScale (float scale);

private:
    PhragmasterAudioProcessor& audioProcessor;
    PhragmasterFacade facade;
    bool sized = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PhragmasterAudioProcessorEditor)
};
