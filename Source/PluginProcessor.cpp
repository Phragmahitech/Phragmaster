#include "PluginProcessor.h"
#include "PluginEditor.h"

using P = PhragmasterAudioProcessor;

juce::StringArray PhragmasterAudioProcessor::crossoverNames()
{
    juce::StringArray names;
    for (auto f : phragmaster::crossoverFrequencies)
        names.add (juce::String (juce::roundToInt (f)) + " Hz");
    return names;
}

juce::StringArray PhragmasterAudioProcessor::satModeNames()
{
    juce::StringArray names;
    for (auto* n : phragmaster::satModeNames)
        names.add (n);
    return names;
}

juce::AudioProcessorValueTreeState::ParameterLayout PhragmasterAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto percent = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 0) + " %"; })
                                                              .withLabel ("%");
    const auto db = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                         { return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB"; })
                                                         .withLabel ("dB");

    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { characterId, 1 }, "Character",
                                                             juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, percent));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { lowFocusId, 1 }, "Low Focus",
                                                             juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, percent));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { crossoverId, 1 }, "Crossover", crossoverNames(), 2));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { satModeId, 1 }, "Mode", satModeNames(),
                                                              (int) phragmaster::SatMode::console));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { phaseId, 1 }, "Phase", phaseNames(), 0));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { trimId, 1 }, "Trim",
                                                             juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, db));
    const auto bip = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                          { return (v > 0.05f ? "+" : "") + juce::String (v, 0) + " %"; }).withLabel ("%");
    const auto bal = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                          { return std::abs (v) < 0.5f ? juce::String ("CENTER")
                                                                   : (v > 0.0f ? "BASS " : "KICK ") + juce::String (std::abs (v), 0) + " %"; });
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { lowDriveId, 1 }, "Low Drive",
                                                             juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, percent));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { lowClipId, 1 }, "Low Clip",
                                                             juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, percent));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { balanceId, 1 }, "Kick / Bass Balance",
                                                             juce::NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f, bal));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { punchId, 1 }, "Low Punch",
                                                             juce::NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f, bip));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { tailId, 1 }, "Low Tail",
                                                             juce::NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f, bip));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { lowSoloId, 1 }, "Low Solo", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { deltaId, 1 }, "Delta", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { bypassId, 1 }, "Bypass", false));
    return layout;
}

//==============================================================================
// Points de départ d'usine (réglés sur des mesures, pas encore à l'oreille)
namespace
{
    struct FactoryPreset
    {
        const char* name;
        std::vector<std::pair<juce::String, float>> values;   // le reste : valeur par défaut
    };

    const std::vector<FactoryPreset>& factoryPresets()
    {
        static const std::vector<FactoryPreset> list {
            // satMode : 0 TUBE, 1 TAPE, 2 IRON, 3 CONSOLE, 4 CLIP ; phase : 0 LINEAR, 1 NON-LINEAR
            { "DEFAULT", {} },
            { "LIGHT TOUCH", { { "character", 35.0f }, { "lowFocus", 50.0f } } },
            { "PHRAGMA", { { "character", 70.0f }, { "lowFocus", 75.0f } } },
            { "WARM TUBE", { { "character", 60.0f }, { "lowFocus", 60.0f }, { "satMode", 0.0f } } },
            { "TAPE GLUE", { { "character", 60.0f }, { "lowFocus", 60.0f }, { "satMode", 1.0f } } },
            { "IRON WEIGHT", { { "character", 65.0f }, { "lowFocus", 60.0f }, { "satMode", 2.0f } } },
            { "CLIP PEAKS", { { "character", 60.0f }, { "lowFocus", 60.0f }, { "satMode", 4.0f } } },
            { "MIXING (LOW LATENCY)", { { "character", 50.0f }, { "lowFocus", 60.0f }, { "phase", 1.0f } } },
            { "SMALL SPEAKERS", { { "character", 50.0f }, { "lowFocus", 60.0f }, { "lowDrive", 60.0f }, { "lowClip", 40.0f } } },
            { "KICK TAME", { { "character", 50.0f }, { "lowFocus", 60.0f }, { "balance", 40.0f }, { "lowClip", 30.0f } } },
            { "LOUD HI-TECH", { { "character", 65.0f }, { "lowFocus", 75.0f }, { "lowClip", 60.0f }, { "punch", 20.0f }, { "satMode", 4.0f } } },
            { "FULL", { { "character", 100.0f }, { "lowFocus", 100.0f } } },
            { "LOW FOCUS ONLY", { { "character", 0.0f }, { "lowFocus", 100.0f } } },
            { "CHARACTER ONLY", { { "character", 60.0f }, { "lowFocus", 0.0f } } },
        };
        return list;
    }
}

int PhragmasterAudioProcessor::getNumFactoryPresets()                  { return (int) factoryPresets().size(); }
juce::String PhragmasterAudioProcessor::getFactoryPresetName (int i)   { return factoryPresets()[(size_t) juce::jlimit (0, getNumFactoryPresets() - 1, i)].name; }

void PhragmasterAudioProcessor::applyFactory (int index)
{
    const auto& preset = factoryPresets()[(size_t) juce::jlimit (0, getNumFactoryPresets() - 1, index)];
    const auto excluded = transientParameters();

    for (auto* p : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr || excluded.contains (ranged->getParameterID()))
            continue;

        float normalised = ranged->getDefaultValue();
        for (const auto& [id, value] : preset.values)
            if (id == ranged->getParameterID())
                normalised = ranged->convertTo0to1 (value);

        ranged->beginChangeGesture();
        ranged->setValueNotifyingHost (normalised);
        ranged->endChangeGesture();
    }
}

int PhragmasterAudioProcessor::matchingFactory() const
{
    const auto excluded = transientParameters();

    for (int i = 0; i < getNumFactoryPresets(); ++i)
    {
        const auto& preset = factoryPresets()[(size_t) i];
        bool same = true;

        for (auto* p : getParameters())
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
            if (ranged == nullptr || excluded.contains (ranged->getParameterID()))
                continue;

            float target = ranged->getDefaultValue();
            for (const auto& [id, value] : preset.values)
                if (id == ranged->getParameterID())
                    target = ranged->convertTo0to1 (value);

            if (std::abs (ranged->getValue() - target) > 1.0e-4f)
            {
                same = false;
                break;
            }
        }

        if (same)
            return i;
    }
    return -1;
}

PresetLibrary::Factory PhragmasterAudioProcessor::makeFactory()
{
    return { [] { return getNumFactoryPresets(); },
             [] (int i) { return getFactoryPresetName (i); },
             [this] (int i) { applyFactory (i); },
             [this] { return matchingFactory(); } };
}

//==============================================================================
PhragmasterAudioProcessor::PhragmasterAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Phragmaster", createParameterLayout()),
      presets (apvts, "Phragmaster", ".phmpreset", makeFactory(), transientParameters(), "UNTITLED")
{
    presets.restoreFromState();   // projet neuf : DEFAULT
}

bool PhragmasterAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
}

void PhragmasterAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.setLinearPhase (apvts.getRawParameterValue (phaseId)->load() < 0.5f);
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (engine.getLatency());
}

void PhragmasterAudioProcessor::reset()
{
    engine.reset();
}

void PhragmasterAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels());
    if (n == 0 || numCh == 0)
        return;

    phragmaster::Settings s;
    s.character = apvts.getRawParameterValue (characterId)->load() * 0.01f;
    s.lowFocus  = apvts.getRawParameterValue (lowFocusId)->load() * 0.01f;
    s.crossover = (int) apvts.getRawParameterValue (crossoverId)->load();
    s.satMode   = (int) apvts.getRawParameterValue (satModeId)->load();
    s.linearPhase = apvts.getRawParameterValue (phaseId)->load() < 0.5f;
    s.trimDb    = apvts.getRawParameterValue (trimId)->load();
    s.lowDrive  = apvts.getRawParameterValue (lowDriveId)->load() * 0.01f;
    s.lowClip   = apvts.getRawParameterValue (lowClipId)->load() * 0.01f;
    s.balance   = apvts.getRawParameterValue (balanceId)->load() * 0.01f;
    s.punch     = apvts.getRawParameterValue (punchId)->load() * 0.01f;
    s.tail      = apvts.getRawParameterValue (tailId)->load() * 0.01f;
    s.lowSolo   = apvts.getRawParameterValue (lowSoloId)->load() > 0.5f;

    // Tempo et position de l'hôte (BALANCE se cale sur les temps)
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            s.hostPlaying = pos->getIsPlaying();
            if (const auto bpm = pos->getBpm())          s.hostBpm = *bpm;
            if (const auto ppq = pos->getPpqPosition())  s.hostPpq = *ppq;
            else                                         s.hostPlaying = false;
        }
    s.delta     = apvts.getRawParameterValue (deltaId)->load() > 0.5f;
    s.bypass    = apvts.getRawParameterValue (bypassId)->load() > 0.5f;

    float* left = buffer.getWritePointer (0);
    float* right = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    float inPk = 0.0f;
    for (int c = 0; c < numCh; ++c)
        inPk = juce::jmax (inPk, buffer.getMagnitude (c, 0, n));

    if (right != nullptr)
    {
        engine.process (left, right, n, s);
    }
    else
    {
        // Mono : les deux côtés reçoivent le même signal
        float tmp[512];
        for (int pos = 0; pos < n; pos += 512)
        {
            const int m = juce::jmin (512, n - pos);
            std::memcpy (tmp, left + pos, sizeof (float) * (size_t) m);
            engine.process (left + pos, tmp, m, s);
        }
    }

    for (int c = numCh; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, n);

    float outPk = 0.0f;
    for (int c = 0; c < numCh; ++c)
        outPk = juce::jmax (outPk, buffer.getMagnitude (c, 0, n));

    // Bascule LINEAR / NON-LINEAR : la latence change, on la signale à l'hôte
    if (engine.getLatency() != getLatencySamples())
        setLatencySamples (engine.getLatency());

    subCut.store (engine.getSubCutDb(), std::memory_order_relaxed);
    lowClipDb.store (engine.getLowClipDb(), std::memory_order_relaxed);
    lowCorr.store (engine.getLowCorrelation(), std::memory_order_relaxed);
    kickLocked.store (engine.getKickPhase() >= 0.0f, std::memory_order_relaxed);
    harmonics.store (engine.getHarmonicsDb(), std::memory_order_relaxed);
    inputPeak.store (juce::jmax (inputPeak.load (std::memory_order_relaxed), inPk), std::memory_order_relaxed);
    outputPeak.store (juce::jmax (outputPeak.load (std::memory_order_relaxed), outPk), std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* PhragmasterAudioProcessor::createEditor()
{
    return new PhragmasterAudioProcessorEditor (*this);
}

void PhragmasterAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void PhragmasterAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        presets.restoreFromState();
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PhragmasterAudioProcessor();
}
