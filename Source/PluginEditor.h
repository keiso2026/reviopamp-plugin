#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// Editor skeleton (shared template code, based on ReviComp 2A
// v1.0.1). Already wired: title (plugin name ONLY - no vendor name,
// standing rule), preset menu with factory + "User: <name>" presets
// and Save / Delete actions, A / ">" copy / B buttons (">" is ASCII
// on purpose: U+2192 showed as "..." in Studio One; width 28 px),
// ON/OFF toggle, version label bottom-right taken from the project
// version. Plugin-specific controls go in the marked sections.

// Preset menu trigger - a plain juce::Button, NOT a ComboBox.
// Why: re-selecting the currently shown preset must re-apply
// it, but a stock ComboBox never fires onChange for an
// unchanged id (setSelectedId suppresses the notification).
// ReviDrum V v1.2.1 first worked around that by overriding
// ComboBox::showPopup() to show the editor's own PopupMenu -
// which introduced a worse bug: every route to a ComboBox
// menu funnels through ComboBox::showPopupIfNotActive(),
// which latches the private menuActive flag and only calls
// showPopup() while it is false; only the STOCK showPopup
// clears the latch (finished callback -> hidePopup()), so the
// override left menuActive true forever and the menu opened
// exactly once. Corrected in ReviDrum V v1.2.2: the trigger is
// a button carrying NO popup state - every click fires
// onClick, the editor shows its own PopupMenu (which reports
// EVERY chosen id, including the current preset, and 0 on
// dismiss), and the processor half (requestPresetReapply())
// makes the re-apply land. Keep the two halves together, and
// do not "simplify" this back into a ComboBox.
class PresetMenuButton final : public juce::Button
{
public:
    PresetMenuButton() : juce::Button ({}) {}
    void setDisplayedText (const juce::String& text) { displayedText = text; repaint(); }
    juce::String getDisplayedText() const { return displayedText; }
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff2f3b46));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (juce::Colour (0xff9aa4ac));
        g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 1.0f);
        const float arrowW = 26.0f;
        g.setColour (highlighted || down ? juce::Colour (0xff4da3ff) : juce::Colour (0xff8e8e96));
        juce::Path arrow;
        const float cx = bounds.getRight() - arrowW * 0.5f, cy = bounds.getCentreY();
        arrow.addTriangle (cx - 5.0f, cy - 3.0f, cx + 5.0f, cy - 3.0f, cx, cy + 4.0f);
        g.fillPath (arrow);
        g.setColour (juce::Colours::whitesmoke);
        g.setFont (juce::FontOptions (13.5f));
        g.drawText (displayedText, getLocalBounds().withWidth ((int) (bounds.getWidth() - arrowW - 4)).reduced (8, 0),
                    juce::Justification::centredLeft, true);
    }
private:
    juce::String displayedText;
};

// Output level bar (-60..+6 dB) and saturation-depth bar (0..1).
// Values are pushed in by the editor timer with decay applied there.
class MeterBar final : public juce::Component
{
public:
    explicit MeterBar (bool isSatBar) : satBar (isSatBar) {}
    void setValue (float newValue) { if (std::abs (newValue - value) > 0.002f) { value = newValue; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff141416));
        g.fillRect (bounds);
        float frac;
        juce::Colour colour;
        if (satBar)
        {
            frac = juce::jlimit (0.0f, 1.0f, value);
            colour = frac > 0.66f ? juce::Colour (0xffcc3333)
                   : frac > 0.33f ? juce::Colour (0xffffb74d) : juce::Colour (0xff4da34d);
        }
        else
        {
            const float db = juce::Decibels::gainToDecibels (juce::jmax (value, 1.0e-6f), -60.0f);
            frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
            colour = db > 0.0f ? juce::Colour (0xffcc3333)
                   : db > -12.0f ? juce::Colour (0xffffb74d) : juce::Colour (0xff4da34d);
        }
        if (frac > 0.0f)
        {
            g.setColour (colour);
            g.fillRect (juce::Rectangle<float> (bounds.getX(), bounds.getY() + 2.0f,
                                                bounds.getWidth() * frac, bounds.getHeight() - 4.0f));
        }
        g.setColour (juce::Colour (0xff3a3a40));
        g.drawRect (bounds, 1.0f);
    }
private:
    bool satBar;
    float value = 0.0f;
};

class ReviOpAmpAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ReviOpAmpAudioProcessorEditor (ReviOpAmpAudioProcessor& processor);
    ~ReviOpAmpAudioProcessorEditor() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
    // Applies one preset-menu choice (factory / user / Save /
    // Delete item id, same ids as the menu carries). Called by
    // the editor's popup-result handler; public so the test
    // harness can drive the exact menu path headlessly.
    void applyPresetMenuChoice (int itemId);
    // The preset menu path: the trigger button's onClick calls
    // openPresetMenu() and nothing else (no latched state, so
    // it works on every click); the async result lands in
    // handlePresetMenuResult() (0 = dismissed, change nothing).
    // Public, with a presenter test hook, so the headless
    // tests can verify the menu opens repeatedly - copy the
    // ReviDrum V v1.2.2 test pattern for new plugins.
    void openPresetMenu();
    void handlePresetMenuResult (int result);
    int getPresetMenuOpenCount() const noexcept { return presetMenuOpenCount; }
    using PresetMenuPresenter = std::function<void (juce::PopupMenu, std::function<void (int)>)>;
    void setPresetMenuPresenter (PresetMenuPresenter presenter) { presetMenuPresenter = std::move (presenter); }
private:
    void timerCallback() override;
    void setupRotarySlider (juce::Slider& slider, juce::Label& label, const juce::String& name, int textBoxWidth, int textBoxHeight, bool big);
    void setupSegmented (juce::TextButton* buttons, juce::Label& label, const juce::String& name,
                         const juce::StringArray& texts, const char* parameterID, int radioGroup, int count);
    void refreshSegmented (juce::TextButton* buttons, const char* parameterID, int count);
    int currentPresetMenuId();
    void rebuildPresetMenu(); void refreshPresetSelectionDisplay();
    void saveUserPresetFlow(); void deleteUserPresetFlow(); void updateABButtons();
    ReviOpAmpAudioProcessor& audioProcessor;
    juce::Label titleLabel, presetLabel, versionLabel;
    PresetMenuButton presetBox;
    int displayedPresetId = 0;
    int presetMenuOpenCount = 0;
    PresetMenuPresenter presetMenuPresenter;
    juce::ToggleButton powerToggle { "ON" };
    juce::TextButton abButtonA { "A" }, abCopyButton, abButtonB { "B" };
    juce::StringArray userPresetNames;
    juce::StringArray factoryPresetNames; // read from the preset parameter
    juce::String currentUserPresetName;
    struct SliderWithLabel { juce::Slider slider; juce::Label label; };
    SliderWithLabel driveSlider, biasSlider, characterSlider, mixSlider, outputSlider;
    juce::Label typeLabel, supplyLabel, meterLabel, satLabel, hintLabel;
    juce::TextButton typeButtons[5], supplyButtons[4];
    juce::ToggleButton noiseToggle { "Noise" }, compToggle { "Comp" };
    MeterBar outputMeter { false }, satMeter { true };
    float meterLevel = 0.0f, satLevel = 0.0f;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> driveAttachment, biasAttachment, characterAttachment, mixAttachment, outputAttachment;
    std::unique_ptr<ButtonAttachment> noiseAttachment, compAttachment;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReviOpAmpAudioProcessorEditor)
};
