// Tests du plugin complet (processeur JUCE + interface), sans DAW.
// Usage : PhragmasterPluginTests [dossier où écrire les captures de l'interface]

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <random>

static int failures = 0;

static void check (bool condition, const juce::String& message)
{
    if (! condition)
    {
        ++failures;
        std::cout << "  ECHEC : " << message << std::endl;
    }
}

#include "PresetTests.h"

using Ids = PhragmasterAudioProcessor;

static PhragmasterAudioProcessor& asPm (juce::AudioProcessor& p)    { return dynamic_cast<PhragmasterAudioProcessor&> (p); }

static void setParam (juce::AudioProcessor& p, const juce::String& id, float realValue)
{
    auto* param = asPm (p).apvts.getParameter (id);
    jassert (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (realValue));
}

static std::unique_ptr<juce::AudioProcessor> makePlugin (double fs = 48000.0, int block = 512)
{
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
    p->setRateAndBufferSizeDetails (fs, block);
    p->prepareToPlay (fs, block);
    return p;
}

static juce::AudioBuffer<float> run (juce::AudioProcessor& p, const juce::AudioBuffer<float>& in, int block)
{
    juce::AudioBuffer<float> out (2, in.getNumSamples());
    juce::AudioBuffer<float> io (2, block);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < in.getNumSamples(); pos += block)
    {
        const int n = juce::jmin (block, in.getNumSamples() - pos);
        io.setSize (2, n, false, false, true);
        for (int c = 0; c < 2; ++c)
            io.copyFrom (c, 0, in, c, pos, n);
        p.processBlock (io, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, pos, io, c, 0, n);
    }
    return out;
}

/** Kick 180 BPM + basse + bruit coloré en stéréo. */
static juce::AudioBuffer<float> music (int n, double fs, unsigned seed = 1)
{
    juce::AudioBuffer<float> b (2, n);
    std::mt19937 rng (seed);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    float a = 0, c = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs, beat = std::fmod (t, 60.0 / 180.0);
        const double kick = std::exp (-beat * 30.0) * std::sin (juce::MathConstants<double>::twoPi * (55.0 + 120.0 * std::exp (-beat * 60.0)) * beat);
        const double bass = beat > 0.08 ? 0.3 * std::sin (juce::MathConstants<double>::twoPi * 48.0 * t) : 0.0;
        a += 0.2f * (nd (rng) - a); c += 0.2f * (nd (rng) - c);
        b.setSample (0, i, (float) (0.45 * kick + bass + 0.12 * a));
        b.setSample (1, i, (float) (0.45 * kick + bass + 0.12 * c));
    }
    return b;
}

static void testParameters()
{
    std::cout << "- parametres" << std::endl;
    auto p = makePlugin();
    auto& pm = asPm (*p);
    for (auto* id : { Ids::characterId, Ids::lowFocusId, Ids::crossoverId, Ids::satModeId, Ids::phaseId, Ids::trimId, Ids::deltaId, Ids::bypassId,
                      Ids::lowDriveId, Ids::lowClipId, Ids::balanceId, Ids::punchId, Ids::tailId, Ids::lowSoloId })
        check (pm.apvts.getParameter (id) != nullptr, juce::String ("parametre manquant : ") + id);
    check (p->getParameters().size() == 14, "nombre de parametres : " + juce::String (p->getParameters().size()));
    check (std::abs (pm.apvts.getRawParameterValue (Ids::characterId)->load() - 50.0f) < 1.0e-4f, "CHARACTER par defaut 50 %");
    check (Ids::crossoverNames()[(int) pm.apvts.getRawParameterValue (Ids::crossoverId)->load()] == "140 Hz", "coupure par defaut 140 Hz");
    check (p->getLatencySamples() > 0, "latence non annoncee");
}

static void testProcessing()
{
    std::cout << "- traitement" << std::endl;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        auto p = makePlugin (fs, 512);
        const int lat = p->getLatencySamples();
        const int n = (int) (fs * 3.0);
        const auto in = music (n, fs);

        // Tout à zéro : sortie = entrée retardée
        setParam (*p, Ids::characterId, 0.0f);
        setParam (*p, Ids::lowFocusId, 0.0f);
        auto out = run (*p, in, 480);
        float err = 0.0f;
        for (int i = n / 2; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                err = juce::jmax (err, std::abs (out.getSample (c, i) - in.getSample (c, i - lat)));
        check (err < 5.0e-5f, "0 / 0 : entree retardee (" + juce::String (err) + ") a " + juce::String (fs));

        // Réglages par défaut : sortie finie, niveau proche, bas en mono
        auto p2 = makePlugin (fs, 256);
        auto out2 = run (*p2, in, 333);
        bool finite = true;
        double ein = 0, eout = 0, side = 0;
        for (int i = n / 2; i < n; ++i)
        {
            const float l = out2.getSample (0, i), r = out2.getSample (1, i);
            finite = finite && std::isfinite (l) && std::isfinite (r);
            eout += (double) l * l + (double) r * r;
            const float il = in.getSample (0, i - lat), ir = in.getSample (1, i - lat);
            ein += (double) il * il + (double) ir * ir;
            side += 0.25 * (double) (l - r) * (l - r);
        }
        check (finite, "sortie non finie");
        const double lvl = 10.0 * std::log10 (eout / ein);
        check (std::abs (lvl) < 1.0, "niveau par defaut : " + juce::String (lvl, 2) + " dB");
        check (asPm (*p2).getHarmonicsDb() > -60.0f, "harmoniques non mesurees");
    }

    // Bypass, delta, mono
    {
        auto p = makePlugin();
        const int lat = p->getLatencySamples();
        const auto in = music (96000, 48000.0, 4);
        setParam (*p, Ids::bypassId, 1.0f);
        setParam (*p, Ids::characterId, 100.0f);
        auto out = run (*p, in, 512);
        float err = 0.0f;
        for (int i = 60000; i < 96000; ++i)
            err = juce::jmax (err, std::abs (out.getSample (0, i) - in.getSample (0, i - lat)));
        check (err < 1.0e-5f, "bypass : entree retardee (" + juce::String (err) + ")");

        juce::AudioProcessor::BusesLayout mono;
        mono.inputBuses.add (juce::AudioChannelSet::mono());
        mono.outputBuses.add (juce::AudioChannelSet::mono());
        std::unique_ptr<juce::AudioProcessor> pm (createPluginFilter());
        check (pm->setBusesLayout (mono), "mono refuse");
        pm->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> b (1, 4096);
        for (int i = 0; i < 4096; ++i) b.setSample (0, i, 0.3f * std::sin ((float) i * 0.05f));
        juce::MidiBuffer midi;
        for (int k = 0; k < 20; ++k) pm->processBlock (b, midi);
        check (std::isfinite (b.getSample (0, 100)), "mono : sortie non finie");
    }
}

static void testState()
{
    std::cout << "- etat" << std::endl;
    auto p = makePlugin();
    setParam (*p, Ids::characterId, 73.0f);
    setParam (*p, Ids::lowFocusId, 12.0f);
    setParam (*p, Ids::crossoverId, 4.0f);
    setParam (*p, Ids::trimId, -2.5f);
    juce::MemoryBlock state;
    p->getStateInformation (state);

    auto q = makePlugin();
    q->setStateInformation (state.getData(), (int) state.getSize());
    auto& pm = asPm (*q);
    check (std::abs (pm.apvts.getRawParameterValue (Ids::characterId)->load() - 73.0f) < 0.06f, "etat : CHARACTER");
    check (std::abs (pm.apvts.getRawParameterValue (Ids::lowFocusId)->load() - 12.0f) < 0.06f, "etat : LOW FOCUS");
    check ((int) pm.apvts.getRawParameterValue (Ids::crossoverId)->load() == 4, "etat : coupure");
    check (std::abs (pm.apvts.getRawParameterValue (Ids::trimId)->load() + 2.5f) < 0.06f, "etat : TRIM");

    q->setStateInformation ("nimporte", 8);   // état abîmé : rien ne casse
    check (std::abs (pm.apvts.getRawParameterValue (Ids::characterId)->load() - 73.0f) < 0.06f, "etat abime : reglages perdus");
}

static void testEditor (const juce::File& outputDir)
{
    std::cout << "- interface" << std::endl;
    auto p = makePlugin();
    // un peu de son pour les lectures
    auto in = music (48000, 48000.0);
    run (*p, in, 512);

    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorAndMakeActive());
    auto* editor = dynamic_cast<PhragmasterAudioProcessorEditor*> (ed.get());
    check (editor != nullptr, "pas d'editeur");
    if (editor == nullptr)
        return;

    auto& facade = editor->getFacade();
    for (auto* id : { "character", "lowFocus", "trim", "delta", "bypass", "crossover", "mode0", "mode4", "phaseLinear", "phaseNonLinear",
                      "lowDrive", "lowClip", "balance", "punch", "tail", "lowSolo" })
        check (facade.findControl (id) != nullptr, juce::String ("controle manquant : ") + id);

    // Le bouton DELTA pilote le paramètre
    if (auto* b = dynamic_cast<juce::Button*> (facade.findControl ("delta")))
    {
        b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (asPm (*p).apvts.getRawParameterValue (Ids::deltaId)->load() > 0.5f, "DELTA ne pilote pas le parametre");
        b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    }

    // Les boutons de mode et de phase pilotent les paramètres
    if (auto* b = dynamic_cast<juce::Button*> (facade.findControl ("mode1")))
    {
        b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check ((int) asPm (*p).apvts.getRawParameterValue (Ids::satModeId)->load() == 1, "bouton TAPE");
        check (b->getToggleState(), "bouton TAPE non allume");
    }
    if (auto* b = dynamic_cast<juce::Button*> (facade.findControl ("phaseNonLinear")))
    {
        b->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check ((int) asPm (*p).apvts.getRawParameterValue (Ids::phaseId)->load() == 1, "bouton NON-LINEAR");
        juce::AudioBuffer<float> io (2, 4096); juce::MidiBuffer midi; io.clear();
        for (int k = 0; k < 30; ++k) p->processBlock (io, midi);
        check (p->getLatencySamples() == phragmaster::Oversampler4::latency, "latence NON-LINEAR : " + juce::String (p->getLatencySamples()));
        if (auto* lin = dynamic_cast<juce::Button*> (facade.findControl ("phaseLinear")))
            lin->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        for (int k = 0; k < 30; ++k) p->processBlock (io, midi);
        check (p->getLatencySamples() > 1000, "latence LINEAR revenue");
    }

    // Le bouton de coupure suit le paramètre
    setParam (*p, Ids::crossoverId, 5.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    if (auto* b = dynamic_cast<juce::Button*> (facade.findControl ("crossover")))
        check (b->getButtonText() == "200 Hz", "texte de la coupure : " + b->getButtonText());

    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    if (outputDir != juce::File())
    {
        outputDir.createDirectory();
        for (float scale : { 1.0f, 0.6f, 1.5f })
        {
            editor->setUiScale (scale);
            const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream os (outputDir.getChildFile ("phragmaster_" + juce::String (juce::roundToInt (scale * 100)) + ".png"));
            if (os.openedOk())
            {
                os.setPosition (0);
                os.truncate();
                png.writeImageToStream (img, os);
            }
        }
        editor->setUiScale (1.0f);
    }
}

static void testFuzz()
{
    std::cout << "- reglages au hasard" << std::endl;
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    for (double fs : { 44100.0, 88200.0, 192000.0 })
    {
        auto p = makePlugin (fs, 1024);
        auto in = music ((int) fs * 2, fs, 9);
        juce::AudioBuffer<float> io (2, 1024);
        juce::MidiBuffer midi;
        bool finite = true;
        for (int pos = 0; pos + 1024 <= in.getNumSamples(); )
        {
            const int n = 1 + (int) (u (rng) * 1023.0f);
            if (pos + n > in.getNumSamples()) break;
            for (auto* prm : p->getParameters())
                if (u (rng) < 0.15f)
                    prm->setValueNotifyingHost (u (rng));
            io.setSize (2, n, false, false, true);
            for (int c = 0; c < 2; ++c) io.copyFrom (c, 0, in, c, pos, n);
            p->processBlock (io, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    finite = finite && std::isfinite (io.getSample (c, i)) && std::abs (io.getSample (c, i)) < 30.0f;
            pos += n;
        }
        check (finite, "reglages au hasard : sortie anormale a " + juce::String (fs));
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto outputDir = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])) : juce::File();

    testParameters();
    testProcessing();
    testState();
    testEditor (outputDir);
    testFuzz();
    testPresetsAndWindowSize<PhragmasterAudioProcessor, PhragmasterAudioProcessorEditor, PhragmasterFacade> (Ids::transientParameters(), outputDir,
                                                                                                             Ids::getNumFactoryPresets());

    std::cout << (failures == 0 ? "TOUS LES TESTS PASSENT" : juce::String (failures) + " ECHEC(S)") << std::endl;
    return failures == 0 ? 0 : 1;
}
