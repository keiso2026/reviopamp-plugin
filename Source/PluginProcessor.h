#pragma once
#include <JuceHeader.h>
#include "ParameterSnapshot.h"
#include "PluginDSP.h"

// Processor skeleton (shared template code, based on ReviComp 2A
// v1.0.1). Already wired: APVTS, user presets, A/B comparison slots
// persisted in the DAW state, factory preset hook, ~40 ms bypass
// crossfade with the DSP running while bypassed, Mix / Output
// smoothing, latency reporting. Plugin-specific work is confined to
// the sections marked "PLUGIN-SPECIFIC".
class ReviOpAmpAudioProcessor final : public juce::AudioProcessor
{
public:
    ReviOpAmpAudioProcessor(); ~ReviOpAmpAudioProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }   // instrument: true
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    keisoplug::ParameterSnapshot captureParameterSnapshot();
    void applyParameterSnapshot (const keisoplug::ParameterSnapshot& snapshot);
    int getActiveABSlot() const { return activeABSlot; }
    void setActiveABSlot (int slot);
    void copyABSlotAToB();
    const keisoplug::ParameterSnapshot& getABSlot (int slot) const { return slot == 1 ? abSlotB : abSlotA; }
    juce::StringArray getUserPresetNames() const { return keisoplug::listUserPresetNames(); }
    bool userPresetExists (const juce::String& name) const { return keisoplug::userPresetExists (name); }
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::String& name);
    // GUI preset-menu re-selection: choosing the factory preset
    // that is ALREADY current changes no parameter value, so the
    // processBlock change poll (applyPresetIfChanged) would never
    // re-apply it. The editor calls this right after setting the
    // preset parameter from the menu; the next processBlock then
    // applies that preset once more. (Pattern proven in ReviDrum V
    // v1.2.1 - the editor half is PresetComboBox + the editor's
    // own PopupMenu; keep the two halves together.)
    void requestPresetReapply (int index) { pendingPresetReapply.store (index); }
    bool deleteUserPreset (const juce::String& name) { return keisoplug::deleteUserPreset (name); }
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    // Standard parameter IDs (identifiers: never change after shipping).
    static constexpr const char* bypassParameterID = "bypass";
    static constexpr const char* mixParameterID = "mix";
    static constexpr const char* outputParameterID = "output";
    static constexpr const char* presetParameterID = "preset";
    // === PLUGIN-SPECIFIC parameter IDs (SPEC section 4) ===
    static constexpr const char* typeParameterID = "type";
    static constexpr const char* supplyParameterID = "supply";
    static constexpr const char* driveParameterID = "drive";
    static constexpr const char* biasParameterID = "bias";
    static constexpr const char* characterParameterID = "character";
    static constexpr const char* noiseParameterID = "noise";
    static constexpr const char* compParameterID = "comp";
    // Meter taps for the editor (peak since last call, 0..1+;
    // saturation depth since last call, 0..1).
    float consumeMeterPeak() { return dsp.consumeMeterPeak(); }
    float consumeSatDepth() { return dsp.consumeSatDepth(); }
private:
    void applyPresetIfChanged();
    void applyFactoryPreset (int index);
    void setParameterValue (const char* parameterID, float plainValue);
    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* bypassParameter = nullptr; std::atomic<float>* mixParameter = nullptr;
    std::atomic<float>* outputParameter = nullptr; std::atomic<float>* presetParameter = nullptr;
    std::atomic<float>* typeParameter = nullptr; std::atomic<float>* supplyParameter = nullptr;
    std::atomic<float>* driveParameter = nullptr; std::atomic<float>* biasParameter = nullptr;
    std::atomic<float>* characterParameter = nullptr; std::atomic<float>* noiseParameter = nullptr;
    std::atomic<float>* compParameter = nullptr;
    void pushParametersToDSP();
    int lastPreset = -1;
    // Editor-requested re-application of the current factory
    // preset; consumed by applyPresetIfChanged(). -1 = none.
    std::atomic<int> pendingPresetReapply { -1 };
    keisoplug::ParameterSnapshot abSlotA, abSlotB; int activeABSlot = 0;
    double currentSampleRate = 44100.0;
    keisoplug::PluginDSP dsp;
    juce::AudioBuffer<float> wetBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedMix, smoothedOutput, smoothedBypassGain;
    // (This plugin's parameters are smoothed inside the DSP.)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReviOpAmpAudioProcessor)
};
