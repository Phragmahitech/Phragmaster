#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PresetLibrary.h"
#include "MasterEngine.h"

class PhragmasterAudioProcessor final : public juce::AudioProcessor
{
public:
    // Identifiants des paramètres (ne pas les renommer : les projets DAW sauvegardés en dépendent)
    static constexpr const char* characterId = "character";
    static constexpr const char* lowFocusId  = "lowFocus";
    static constexpr const char* crossoverId = "crossover";
    static constexpr const char* satModeId   = "satMode";
    static constexpr const char* phaseId     = "phase";
    static constexpr const char* trimId      = "trim";
    static constexpr const char* lowDriveId  = "lowDrive";
    static constexpr const char* lowClipId   = "lowClip";
    static constexpr const char* balanceId   = "balance";
    static constexpr const char* punchId     = "punch";
    static constexpr const char* tailId      = "tail";
    static constexpr const char* lowSoloId   = "lowSolo";
    static constexpr const char* deltaId     = "delta";
    static constexpr const char* bypassId    = "bypass";

    /** Paramètres qui ne vont pas dans les presets (écoute, contournement). */
    static juce::StringArray transientParameters()      { return { deltaId, bypassId, lowSoloId }; }
    static juce::StringArray crossoverNames();
    static juce::StringArray satModeNames();
    static juce::StringArray phaseNames()               { return { "LINEAR", "NON-LINEAR" }; }

    PhragmasterAudioProcessor();
    ~PhragmasterAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }

    const juce::String getName() const override             { return "Phragmaster"; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    bool isMidiEffect() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 0.0; }

    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    PresetLibrary presets;

    // Lectures pour l'interface
    float getSubCutDb() const noexcept          { return subCut.load (std::memory_order_relaxed); }
    float getHarmonicsDb() const noexcept       { return harmonics.load (std::memory_order_relaxed); }
    float takeInputPeak() noexcept              { return inputPeak.exchange (0.0f, std::memory_order_relaxed); }
    float takeOutputPeak() noexcept             { return outputPeak.exchange (0.0f, std::memory_order_relaxed); }
    float getLowClipDb() const noexcept         { return lowClipDb.load (std::memory_order_relaxed); }
    float getLowCorrelation() const noexcept    { return lowCorr.load (std::memory_order_relaxed); }
    bool isKickLocked() const noexcept          { return kickLocked.load (std::memory_order_relaxed); }

    static int getNumFactoryPresets();
    static juce::String getFactoryPresetName (int index);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    PresetLibrary::Factory makeFactory();
    void applyFactory (int index);
    int matchingFactory() const;

    phragmaster::Engine engine;
    std::atomic<float> lowClipDb { 0.0f }, lowCorr { 1.0f };
    std::atomic<bool> kickLocked { false };
    std::atomic<float> subCut { 0.0f }, harmonics { -100.0f }, inputPeak { 0.0f }, outputPeak { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PhragmasterAudioProcessor)
};
