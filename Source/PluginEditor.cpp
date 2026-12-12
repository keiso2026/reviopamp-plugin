#include "PluginProcessor.h"
#include "PluginEditor.h"
// Layout budget - VERIFY ARITHMETICALLY before every build (FM Synth
// lesson: a knob row once overflowed the window by ~140 px).
// Window 680x420 (SPEC section 6), padding 16 -> inner 648 wide,
// y 16..404 (388 high):
//  title 30 + gap6 + selector 28 + gap10 + type/supply 28 + gap12
//  + knob row 170 (label 20 + slider 150) + gap12 + meter row 26
//  + gap12 + toggle row 24 = 358 <= 388, leaving 30 px spare at
//  the bottom; the version label sits in the bottom-right strip.
//  Selector row: ON toggle 76 + gap8 + B26+4+copy28+4+A26 + gap8
//  = 180 from the right; Preset label 56+6 + trigger 220 = 282 from
//  the left; 462 <= 648.
//  Type/supply row: Type label 40 + 5 buttons x 62 = 350, gap 12,
//  Supply label 48 + 4 buttons x 58 = 280; 350+12+280 = 642 <= 648.
//  Knob row: Drive / Bias / Character / Mix / Output,
//  5 columns x 129 = 645 <= 648.
//  Meter row: Out label 40 + gap6 + bar 372 + gap14 + Sat label 32
//  + gap6 + bar 176 = 646 <= 648.
//  Toggle row: Noise 90 + gap12 + Comp 90 + gap16 + hint 300
//  = 508 <= 648 (version label bottom-right, no overlap).
ReviOpAmpAudioProcessorEditor::ReviOpAmpAudioProcessorEditor (ReviOpAmpAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    auto& apvts = audioProcessor.getValueTreeState();
    // Factory preset names come from the preset parameter itself, so
    // the menu can never drift from the processor's list.
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter (ReviOpAmpAudioProcessor::presetParameterID)))
        factoryPresetNames = choice->choices;
    titleLabel.setText (JucePlugin_Name, juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::whitesmoke);
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);
    presetLabel.setText ("Preset", juce::dontSendNotification);
    presetLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    presetLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (presetLabel);
    addAndMakeVisible (presetBox);
    rebuildPresetMenu();
    // The preset trigger is a plain button (see PresetMenuButton
    // in the header): onClick -> openPresetMenu(), no latched
    // popup state anywhere, so the menu opens on every click.
    presetBox.onClick = [this] { openPresetMenu(); };
    for (auto* b : { &abButtonA, &abButtonB })
    {
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3a3a40));
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4da3ff));
        b->setColour (juce::TextButton::textColourOffId, juce::Colours::lightgrey);
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (*b);
    }
    abButtonA.onClick = [this] { audioProcessor.setActiveABSlot (0); updateABButtons(); };
    abButtonB.onClick = [this] { audioProcessor.setActiveABSlot (1); updateABButtons(); };
    // ">" ASCII at 28 px wide - do NOT change back to U+2192: it
    // rendered as "..." in Studio One (ReviComp 2A bug, fixed v1.0.1).
    abCopyButton.setButtonText (">");
    abCopyButton.setTitle ("Copy A to B"); abCopyButton.setTooltip ("Copy A to B");
    abCopyButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3a3a40));
    abCopyButton.setColour (juce::TextButton::textColourOffId, juce::Colours::lightgrey);
    abCopyButton.onClick = [this] { audioProcessor.copyABSlotAToB(); updateABButtons(); };
    addAndMakeVisible (abCopyButton);
    updateABButtons();
    powerToggle.setColour (juce::ToggleButton::textColourId, juce::Colours::whitesmoke);
    powerToggle.setColour (juce::ToggleButton::tickColourId, juce::Colour (0xff4da3ff));
    powerToggle.setToggleState (apvts.getRawParameterValue (ReviOpAmpAudioProcessor::bypassParameterID)->load() < 0.5f, juce::dontSendNotification);
    powerToggle.onClick = [this]
    {
        const bool on = powerToggle.getToggleState();
        if (auto* param = audioProcessor.getValueTreeState().getParameter (ReviOpAmpAudioProcessor::bypassParameterID))
        { param->beginChangeGesture(); param->setValueNotifyingHost (param->convertTo0to1 (on ? 0.0f : 1.0f)); param->endChangeGesture(); }
    };
    addAndMakeVisible (powerToggle);
    setupSegmented (typeButtons, typeLabel, "Type", { "5532", "4558", "TL072", "741", "308" },
                    ReviOpAmpAudioProcessor::typeParameterID, 201, 5);
    refreshSegmented (typeButtons, ReviOpAmpAudioProcessor::typeParameterID, 5);
    setupSegmented (supplyButtons, supplyLabel, "Supply", { "9V", "+/-12", "+/-15", "+/-18" },
                    ReviOpAmpAudioProcessor::supplyParameterID, 202, 4);
    refreshSegmented (supplyButtons, ReviOpAmpAudioProcessor::supplyParameterID, 4);
    setupRotarySlider (driveSlider.slider, driveSlider.label, "Drive", 90, 20, true);
    setupRotarySlider (biasSlider.slider, biasSlider.label, "Bias", 90, 20, true);
    setupRotarySlider (characterSlider.slider, characterSlider.label, "Character", 90, 20, true);
    setupRotarySlider (mixSlider.slider, mixSlider.label, "Mix", 90, 20, true);
    setupRotarySlider (outputSlider.slider, outputSlider.label, "Output", 90, 20, true);
    driveAttachment = std::make_unique<SliderAttachment> (apvts, ReviOpAmpAudioProcessor::driveParameterID, driveSlider.slider);
    biasAttachment = std::make_unique<SliderAttachment> (apvts, ReviOpAmpAudioProcessor::biasParameterID, biasSlider.slider);
    characterAttachment = std::make_unique<SliderAttachment> (apvts, ReviOpAmpAudioProcessor::characterParameterID, characterSlider.slider);
    mixAttachment = std::make_unique<SliderAttachment> (apvts, ReviOpAmpAudioProcessor::mixParameterID, mixSlider.slider);
    outputAttachment = std::make_unique<SliderAttachment> (apvts, ReviOpAmpAudioProcessor::outputParameterID, outputSlider.slider);
    for (auto* toggle : { &noiseToggle, &compToggle })
    {
        toggle->setColour (juce::ToggleButton::textColourId, juce::Colours::whitesmoke);
        toggle->setColour (juce::ToggleButton::tickColourId, juce::Colour (0xff4da3ff));
        addAndMakeVisible (*toggle);
    }
    noiseAttachment = std::make_unique<ButtonAttachment> (apvts, ReviOpAmpAudioProcessor::noiseParameterID, noiseToggle);
    compAttachment = std::make_unique<ButtonAttachment> (apvts, ReviOpAmpAudioProcessor::compParameterID, compToggle);
    meterLabel.setText ("Out", juce::dontSendNotification);
    satLabel.setText ("Sat", juce::dontSendNotification);
    for (auto* label : { &meterLabel, &satLabel })
    {
        label->setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        label->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (*label);
    }
    addAndMakeVisible (outputMeter);
    addAndMakeVisible (satMeter);
    hintLabel.setText ("0 dBFS = 10 V peak", juce::dontSendNotification);
    hintLabel.setFont (juce::FontOptions (11.0f));
    hintLabel.setColour (juce::Label::textColourId, juce::Colours::grey);
    hintLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (hintLabel);
    versionLabel.setText ("v" + juce::String (ProjectInfo::versionString), juce::dontSendNotification);
    versionLabel.setFont (juce::FontOptions (11.0f));
    versionLabel.setJustificationType (juce::Justification::bottomRight);
    versionLabel.setColour (juce::Label::textColourId, juce::Colours::grey);
    addAndMakeVisible (versionLabel);
    setSize (680, 420);
    startTimerHz (15);
}
ReviOpAmpAudioProcessorEditor::~ReviOpAmpAudioProcessorEditor() { stopTimer(); }
void ReviOpAmpAudioProcessorEditor::setupRotarySlider (juce::Slider& slider, juce::Label& label, const juce::String& name, int tw, int th, bool)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, tw, th);
    slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffffb74d));
    slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff3a3a3a));
    slider.setColour (juce::Slider::thumbColourId, juce::Colours::whitesmoke);
    slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::lightgrey);
    addAndMakeVisible (slider);
    label.setText (name, juce::dontSendNotification);
    label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (label);
}
void ReviOpAmpAudioProcessorEditor::setupSegmented (juce::TextButton* buttons, juce::Label& label, const juce::String& name,
                                                    const juce::StringArray& texts, const char* parameterID, int radioGroup, int count)
{
    label.setText (name, juce::dontSendNotification);
    label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    label.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (label);
    for (int i = 0; i < count; ++i)
    {
        auto& b = buttons[i];
        b.setButtonText (texts[i]);
        b.setRadioGroupId (radioGroup);
        b.setClickingTogglesState (true);
        b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3a3a40));
        b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4da3ff));
        b.setColour (juce::TextButton::textColourOffId, juce::Colours::lightgrey);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        b.onClick = [this, parameterID, i]
        {
            if (auto* param = audioProcessor.getValueTreeState().getParameter (parameterID))
            { param->beginChangeGesture(); param->setValueNotifyingHost (param->convertTo0to1 ((float) i)); param->endChangeGesture(); }
        };
        addAndMakeVisible (b);
    }
}
void ReviOpAmpAudioProcessorEditor::refreshSegmented (juce::TextButton* buttons, const char* parameterID, int count)
{
    const int selected = (int) audioProcessor.getValueTreeState().getRawParameterValue (parameterID)->load();
    for (int i = 0; i < count; ++i)
        if (buttons[i].getToggleState() != (i == selected))
            buttons[i].setToggleState (i == selected, juce::dontSendNotification);
}
void ReviOpAmpAudioProcessorEditor::timerCallback()
{
    const bool on = audioProcessor.getValueTreeState().getRawParameterValue (ReviOpAmpAudioProcessor::bypassParameterID)->load() < 0.5f;
    if (powerToggle.getToggleState() != on) powerToggle.setToggleState (on, juce::dontSendNotification);
    updateABButtons();
    if (currentUserPresetName.isEmpty()) refreshPresetSelectionDisplay();
    refreshSegmented (typeButtons, ReviOpAmpAudioProcessor::typeParameterID, 5);
    refreshSegmented (supplyButtons, ReviOpAmpAudioProcessor::supplyParameterID, 4);
    meterLevel = juce::jmax (audioProcessor.consumeMeterPeak(), meterLevel * 0.80f);
    satLevel = juce::jmax (audioProcessor.consumeSatDepth(), satLevel * 0.85f);
    outputMeter.setValue (meterLevel);
    satMeter.setValue (satLevel);
}
namespace { constexpr int userPresetIdBase = 1000; constexpr int saveActionId = 9001; constexpr int deleteActionId = 9002; }
void ReviOpAmpAudioProcessorEditor::openPresetMenu()
{
    // The editor's own preset menu, with the currently shown
    // item ticked. A PopupMenu reports every chosen id -
    // including the currently shown preset - and reports 0 when
    // dismissed, so re-selecting applies and cancelling changes
    // nothing. Reached from a plain button click with no
    // ComboBox menuActive latch in between (see the header), so
    // it runs on every click, indefinitely.
    juce::PopupMenu menu;
    const int currentId = currentPresetMenuId();
    for (int i = 0; i < factoryPresetNames.size(); ++i)
        menu.addItem (i + 1, factoryPresetNames[i], true, currentId == i + 1);
    if (! userPresetNames.isEmpty())
    {
        menu.addSeparator();
        menu.addSectionHeader ("User Presets");
        for (int i = 0; i < userPresetNames.size(); ++i)
            menu.addItem (userPresetIdBase + i, "User: " + userPresetNames[i], true, currentId == userPresetIdBase + i);
    }
    menu.addSeparator();
    menu.addItem (saveActionId, "Save Current as User Preset...");
    menu.addItem (deleteActionId, "Delete User Preset...");
    ++presetMenuOpenCount;
    juce::Component::SafePointer<ReviOpAmpAudioProcessorEditor> safeThis (this);
    auto callback = [safeThis] (int result)
    {
        if (auto* self = safeThis.getComponent())
            self->handlePresetMenuResult (result);
    };
    if (presetMenuPresenter != nullptr)
        presetMenuPresenter (menu, callback);   // test hook only
    else
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBox), callback);
}
void ReviOpAmpAudioProcessorEditor::handlePresetMenuResult (int result)
{
    if (result == 0) return;   // dismissed: change nothing
    displayedPresetId = result;
    applyPresetMenuChoice (result);
    refreshPresetSelectionDisplay();
}
int ReviOpAmpAudioProcessorEditor::currentPresetMenuId()
{
    if (currentUserPresetName.isNotEmpty()) { const int idx = userPresetNames.indexOf (currentUserPresetName); if (idx >= 0) return userPresetIdBase + idx; currentUserPresetName.clear(); }
    const int fi = (int) audioProcessor.getValueTreeState().getRawParameterValue (ReviOpAmpAudioProcessor::presetParameterID)->load();
    return juce::jlimit (0, factoryPresetNames.size() - 1, fi) + 1;
}
void ReviOpAmpAudioProcessorEditor::rebuildPresetMenu()
{
    // The menu items live only in openPresetMenu()'s PopupMenu
    // (the trigger button holds no item list), so rebuilding
    // just refreshes the names and the display.
    userPresetNames = audioProcessor.getUserPresetNames();
    refreshPresetSelectionDisplay();
}
void ReviOpAmpAudioProcessorEditor::refreshPresetSelectionDisplay()
{
    displayedPresetId = currentPresetMenuId();
    juce::String text;
    if (displayedPresetId >= userPresetIdBase && displayedPresetId < userPresetIdBase + userPresetNames.size())
        text = "User: " + userPresetNames[displayedPresetId - userPresetIdBase];
    else if (displayedPresetId >= 1 && displayedPresetId <= factoryPresetNames.size())
        text = factoryPresetNames[displayedPresetId - 1];
    presetBox.setDisplayedText (text);
}
void ReviOpAmpAudioProcessorEditor::applyPresetMenuChoice (int id)
{
    if (id >= 1 && id <= factoryPresetNames.size()) { currentUserPresetName.clear(); if (auto* param = audioProcessor.getValueTreeState().getParameter (ReviOpAmpAudioProcessor::presetParameterID)) { param->beginChangeGesture(); param->setValueNotifyingHost (param->convertTo0to1 ((float) (id - 1))); param->endChangeGesture(); audioProcessor.requestPresetReapply (id - 1); } return; }
    // The requestPresetReapply() call above matters: if this
    // preset was already current, setting the parameter changed
    // nothing, so the processor's change poll would never
    // re-apply it. When the value DID change, the request is
    // harmless - the poll applies the preset exactly once
    // either way.
    if (id >= userPresetIdBase && id < userPresetIdBase + userPresetNames.size()) { const auto name = userPresetNames[id - userPresetIdBase]; if (audioProcessor.loadUserPreset (name)) currentUserPresetName = name; refreshPresetSelectionDisplay(); return; }
    if (id == saveActionId) { saveUserPresetFlow(); return; }
    if (id == deleteActionId) { deleteUserPresetFlow(); return; }
}
void ReviOpAmpAudioProcessorEditor::saveUserPresetFlow()
{
    auto* window = new juce::AlertWindow ("Save User Preset", "Enter a name for the current settings:", juce::AlertWindow::NoIcon);
    window->addTextEditor ("name", currentUserPresetName);
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([this, window] (int result)
    {
        if (result != 1) { refreshPresetSelectionDisplay(); return; }
        const auto name = keisoplug::sanitiseUserPresetName (window->getTextEditorContents ("name"));
        if (name.isEmpty()) { refreshPresetSelectionDisplay(); return; }
        auto doSave = [this, name] { if (audioProcessor.saveUserPreset (name)) currentUserPresetName = name; rebuildPresetMenu(); };
        if (audioProcessor.userPresetExists (name) && name != currentUserPresetName)
            juce::AlertWindow::showOkCancelBox (juce::AlertWindow::QuestionIcon, "Overwrite User Preset?", "A user preset named \"" + name + "\" already exists. Overwrite it?", "Overwrite", "Cancel", nullptr, juce::ModalCallbackFunction::create ([this, doSave] (int c) { if (c == 1) doSave(); else refreshPresetSelectionDisplay(); }));
        else doSave();
    }), true);
}
void ReviOpAmpAudioProcessorEditor::deleteUserPresetFlow()
{
    if (userPresetNames.isEmpty()) { juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "Delete User Preset", "There are no user presets to delete."); refreshPresetSelectionDisplay(); return; }
    auto* window = new juce::AlertWindow ("Delete User Preset", "Choose the user preset to delete:", juce::AlertWindow::NoIcon);
    window->addComboBox ("presetList", userPresetNames);
    if (currentUserPresetName.isNotEmpty()) if (auto* box = window->getComboBoxComponent ("presetList")) box->setSelectedItemIndex (userPresetNames.indexOf (currentUserPresetName), juce::dontSendNotification);
    window->addButton ("Delete", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([this, window] (int result)
    {
        if (result != 1) { refreshPresetSelectionDisplay(); return; }
        juce::String name;
        if (auto* box = window->getComboBoxComponent ("presetList")) { const int idx = box->getSelectedItemIndex(); if (idx >= 0 && idx < userPresetNames.size()) name = userPresetNames[idx]; }
        if (name.isEmpty()) { refreshPresetSelectionDisplay(); return; }
        juce::AlertWindow::showOkCancelBox (juce::AlertWindow::WarningIcon, "Delete User Preset?", "Delete the user preset \"" + name + "\"? This cannot be undone.", "Delete", "Cancel", nullptr, juce::ModalCallbackFunction::create ([this, name] (int c) { if (c == 1) { audioProcessor.deleteUserPreset (name); if (currentUserPresetName == name) currentUserPresetName.clear(); } rebuildPresetMenu(); }));
    }), true);
}
void ReviOpAmpAudioProcessorEditor::updateABButtons()
{
    const bool aActive = audioProcessor.getActiveABSlot() == 0;
    if (abButtonA.getToggleState() != aActive) abButtonA.setToggleState (aActive, juce::dontSendNotification);
    if (abButtonB.getToggleState() == aActive) abButtonB.setToggleState (! aActive, juce::dontSendNotification);
}
void ReviOpAmpAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff202024)); }
void ReviOpAmpAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16); // 648 wide, 388 high at 680x420
    titleLabel.setBounds (area.removeFromTop (30)); area.removeFromTop (6);
    auto selectorRow = area.removeFromTop (28);
    powerToggle.setBounds (selectorRow.removeFromRight (76)); selectorRow.removeFromRight (8);
    abButtonB.setBounds (selectorRow.removeFromRight (26)); selectorRow.removeFromRight (4);
    abCopyButton.setBounds (selectorRow.removeFromRight (28)); selectorRow.removeFromRight (4);
    abButtonA.setBounds (selectorRow.removeFromRight (26)); selectorRow.removeFromRight (8);
    presetLabel.setBounds (selectorRow.removeFromLeft (56)); selectorRow.removeFromLeft (6);
    presetBox.setBounds (selectorRow.removeFromLeft (220));
    area.removeFromTop (10);
    auto typeRow = area.removeFromTop (28);
    typeLabel.setBounds (typeRow.removeFromLeft (40));
    for (auto& b : typeButtons) b.setBounds (typeRow.removeFromLeft (62));
    typeRow.removeFromLeft (12);
    supplyLabel.setBounds (typeRow.removeFromLeft (48));
    for (auto& b : supplyButtons) b.setBounds (typeRow.removeFromLeft (58));
    area.removeFromTop (12);
    auto knobRow = area.removeFromTop (170);
    for (auto* item : { &driveSlider, &biasSlider, &characterSlider, &mixSlider, &outputSlider })
    {
        auto col = knobRow.removeFromLeft (129);
        item->label.setBounds (col.removeFromTop (20));
        item->slider.setBounds (col.removeFromTop (150));
    }
    area.removeFromTop (12);
    auto meterRow = area.removeFromTop (26);
    meterLabel.setBounds (meterRow.removeFromLeft (40)); meterRow.removeFromLeft (6);
    outputMeter.setBounds (meterRow.removeFromLeft (372)); meterRow.removeFromLeft (14);
    satLabel.setBounds (meterRow.removeFromLeft (32)); meterRow.removeFromLeft (6);
    satMeter.setBounds (meterRow.removeFromLeft (176));
    area.removeFromTop (12);
    auto toggleRow = area.removeFromTop (24);
    noiseToggle.setBounds (toggleRow.removeFromLeft (90)); toggleRow.removeFromLeft (12);
    compToggle.setBounds (toggleRow.removeFromLeft (90)); toggleRow.removeFromLeft (16);
    hintLabel.setBounds (toggleRow.removeFromLeft (300));
    versionLabel.setBounds (getWidth() - 8 - 70, getHeight() - 16, 70, 14);
}
