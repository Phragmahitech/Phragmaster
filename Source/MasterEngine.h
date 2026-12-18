#pragma once

#include "RealFFT.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

/**
    Moteur de Phragmaster (sans JUCE, testable seul).

    Chemin du signal (stéréo) :

      entrée ──┬─ M/S ─ passe-bas à phase linéaire (FIR, FFT) ─ BAS ── LOW FOCUS ──────────┐
               └─ retard ─ (entrée − BAS) = HAUT ── CHARACTER (saturation ×4, résidu) ──────┴─ somme ─ TRIM

    - La séparation est exacte : HAUT + BAS = entrée retardée, à l'échantillon près.
    - CHARACTER : saturation dont l'attaque dépend du niveau moyen (même effet quel que soit le niveau d'entrée),
      moins poussée pendant les attaques (le punch passe), calculée à 4× et ajoutée sous forme de résidu
      (seules les harmoniques passent par les filtres de suréchantillonnage, le son direct reste intact).
      Le résidu est filtré sous la fréquence de coupure : aucune intermodulation ne retombe dans le bas.
    - LOW FOCUS : mono sous la coupure (complet à 50 %), puis contrôle dynamique du sub (< ~40 Hz)
      quand il dépasse le corps du bas (55–130 Hz) au-delà d'une cible tirée des masters de référence.
*/
namespace phragmaster
{
    constexpr double pi = 3.14159265358979323846;

    //==========================================================================
    inline double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 60; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1.0e-12 * sum)
                break;
        }
        return sum;
    }

    /** Passe-bas FIR (sinus cardinal fenêtré Kaiser), longueur impaire, gain 1 au continu. fc en fraction de fs. */
    inline std::vector<float> designLowpass (int length, double fcOverFs, double beta)
    {
        std::vector<double> h ((size_t) length);
        const int mid = (length - 1) / 2;
        const double i0b = besselI0 (beta);
        double sum = 0.0;
        for (int n = 0; n < length; ++n)
        {
            const double t = (double) (n - mid);
            const double sinc = n == mid ? 2.0 * fcOverFs : std::sin (2.0 * pi * fcOverFs * t) / (pi * t);
            const double r = (double) (n - mid) / (double) mid;
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            h[(size_t) n] = sinc * w;
            sum += h[(size_t) n];
        }
        std::vector<float> out ((size_t) length);
        for (int n = 0; n < length; ++n)
            out[(size_t) n] = (float) (h[(size_t) n] / sum);
        return out;
    }

    //==========================================================================
    /** Biquad (forme directe transposée II, état en double). */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;

        void reset() noexcept               { z1 = z2 = 0.0; }

        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void set (double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
        {
            b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
        }

        void lowpass (double f, double fs, double q = 0.70710678) noexcept
        {
            const double w = 2.0 * pi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
            set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
        }

        void highpass (double f, double fs, double q = 0.70710678) noexcept
        {
            const double w = 2.0 * pi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
            set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
        }

        /** Passe-bas / passe-haut du 1er ordre (Butterworth, transformée bilinéaire). */
        void lowpass1 (double f, double fs) noexcept
        {
            const double K = std::tan (pi * f / fs);
            set (K, K, 0.0, K + 1.0, K - 1.0, 0.0);
        }

        void highpass1 (double f, double fs) noexcept
        {
            const double K = std::tan (pi * f / fs);
            set (1.0, -1.0, 0.0, K + 1.0, K - 1.0, 0.0);
        }

        /** Plateau aigu (RBJ, pente S = 1). Les versions +g et -g sont exactement inverses. */
        void highShelf (double f, double fs, double gainDb) noexcept
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double w = 2.0 * pi * f / fs, c = std::cos (w), sn = std::sin (w);
            const double al = sn / 2.0 * std::sqrt (2.0);
            const double sa = 2.0 * std::sqrt (A) * al;
            set (A * ((A + 1) + (A - 1) * c + sa),
                 -2 * A * ((A - 1) + (A + 1) * c),
                 A * ((A + 1) + (A - 1) * c - sa),
                 (A + 1) - (A - 1) * c + sa,
                 2 * ((A - 1) - (A + 1) * c),
                 (A + 1) - (A - 1) * c - sa);
        }

        /** Plateau grave (RBJ, pente S = 1) ; f = fréquence à mi-gain. */
        void lowShelf (double f, double fs, double gainDb) noexcept
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double w = 2.0 * pi * f / fs, c = std::cos (w), s = std::sin (w);
            const double al = s / 2.0 * std::sqrt (2.0);
            const double sa = 2.0 * std::sqrt (A) * al;
            set (A * ((A + 1) - (A - 1) * c + sa),
                 2 * A * ((A - 1) - (A + 1) * c),
                 A * ((A + 1) - (A - 1) * c - sa),
                 (A + 1) + (A - 1) * c + sa,
                 -2 * ((A - 1) + (A + 1) * c),
                 (A + 1) + (A - 1) * c - sa);
        }
    };

    //==========================================================================
    /** Retard fixe. */
    class DelayLine
    {
    public:
        void prepare (int samples)
        {
            delay = samples;
            buffer.assign ((size_t) std::max (1, samples), 0.0f);
            pos = 0;
        }

        void reset() noexcept                { std::fill (buffer.begin(), buffer.end(), 0.0f); pos = 0; }

        float process (float x) noexcept
        {
            if (delay == 0)
                return x;
            const float y = buffer[(size_t) pos];
            buffer[(size_t) pos] = x;
            if (++pos == delay)
                pos = 0;
            return y;
        }

    private:
        std::vector<float> buffer;
        int delay = 0, pos = 0;
    };

    //==========================================================================
    /**
        Convolution FIR par blocs (overlap-save), un canal. Retard : B échantillons (bloc)
        + le retard propre du filtre. Changement de filtre en fondu sur un bloc.
    */
    class FirConvolver
    {
    public:
        void prepare (int blockSize)
        {
            B = blockSize;
            fft.setSize (2 * B);
            frame.assign ((size_t) (2 * B), 0.0f);
            result.assign ((size_t) (2 * B), 0.0f);
            result2.assign ((size_t) (2 * B), 0.0f);
            inBlock.assign ((size_t) B, 0.0f);
            prevIn.assign ((size_t) B, 0.0f);
            outBlock.assign ((size_t) B, 0.0f);
            xRe.assign ((size_t) B + 1, 0.0f); xIm.assign ((size_t) B + 1, 0.0f);
            yRe.assign ((size_t) B + 1, 0.0f); yIm.assign ((size_t) B + 1, 0.0f);
            hRe.assign ((size_t) B + 1, 0.0f); hIm.assign ((size_t) B + 1, 0.0f);
            nRe.assign ((size_t) B + 1, 0.0f); nIm.assign ((size_t) B + 1, 0.0f);
            pos = 0;
            pending = false;
        }

        void reset() noexcept
        {
            std::fill (inBlock.begin(), inBlock.end(), 0.0f);
            std::fill (prevIn.begin(), prevIn.end(), 0.0f);
            std::fill (outBlock.begin(), outBlock.end(), 0.0f);
            pos = 0;
        }

        /** Filtre de longueur <= B + 1. immediate : sans fondu (préparation). Pas d'allocation. */
        void setKernel (const std::vector<float>& h, bool immediate)
        {
            std::fill (frame.begin(), frame.end(), 0.0f);
            for (size_t i = 0; i < h.size() && i < frame.size(); ++i)
                frame[i] = h[i];
            if (immediate)
            {
                fft.forward (frame.data(), hRe.data(), hIm.data());
                pending = false;
            }
            else
            {
                fft.forward (frame.data(), nRe.data(), nIm.data());
                pending = true;
            }
        }

        float process (float x) noexcept
        {
            inBlock[(size_t) pos] = x;
            const float y = outBlock[(size_t) pos];
            if (++pos == B)
            {
                computeBlock();
                pos = 0;
            }
            return y;
        }

    private:
        void multiply (const std::vector<float>& kr, const std::vector<float>& ki, std::vector<float>& out) noexcept
        {
            for (int k = 0; k <= B; ++k)
            {
                const float ar = xRe[(size_t) k], ai = xIm[(size_t) k];
                yRe[(size_t) k] = ar * kr[(size_t) k] - ai * ki[(size_t) k];
                yIm[(size_t) k] = ar * ki[(size_t) k] + ai * kr[(size_t) k];
            }
            fft.inverse (yRe.data(), yIm.data(), out.data());
        }

        void computeBlock() noexcept
        {
            std::memcpy (frame.data(), prevIn.data(), sizeof (float) * (size_t) B);
            std::memcpy (frame.data() + B, inBlock.data(), sizeof (float) * (size_t) B);
            std::memcpy (prevIn.data(), inBlock.data(), sizeof (float) * (size_t) B);

            fft.forward (frame.data(), xRe.data(), xIm.data());
            multiply (hRe, hIm, result);

            if (pending)
            {
                multiply (nRe, nIm, result2);
                for (int i = 0; i < B; ++i)
                {
                    const float w = ((float) i + 0.5f) / (float) B;
                    outBlock[(size_t) i] = result[(size_t) (B + i)] * (1.0f - w) + result2[(size_t) (B + i)] * w;
                }
                hRe.swap (nRe);
                hIm.swap (nIm);
                pending = false;
            }
            else
            {
                std::memcpy (outBlock.data(), result.data() + B, sizeof (float) * (size_t) B);
            }
        }

        RealFFT fft;
        int B = 0, pos = 0;
        bool pending = false;
        std::vector<float> frame, result, result2, inBlock, prevIn, outBlock;
        std::vector<float> xRe, xIm, yRe, yIm, hRe, hIm, nRe, nIm;
    };

    //==========================================================================
    /**
        Suréchantillonnage ×4 (FIR 129 coefficients, phase linéaire) pour la saturation.
        Retard total montée + descente : 32 échantillons à la fréquence de base.
    */
    class Oversampler4
    {
    public:
        static constexpr int taps = 129, factor = 4, latency = (taps - 1) / factor;

        Oversampler4()
        {
            // Coupure à 0,46 × fs de base (≈ 20,3 kHz à 44,1 kHz)
            h = designLowpass (taps, 0.46 / (double) factor, 9.0);
            for (int p = 0; p < factor; ++p)
            {
                phase[p].clear();
                for (int j = p; j < taps; j += factor)
                    phase[p].push_back (h[(size_t) j] * (float) factor);
            }
            reset();
        }

        void reset() noexcept
        {
            std::fill (std::begin (baseHist), std::end (baseHist), 0.0f);
            std::fill (std::begin (hiHist), std::end (hiHist), 0.0f);
            basePos = hiPos = 0;
        }

        /** Pousse un échantillon de base, rend les 4 échantillons suréchantillonnés. */
        void up (float x, float* out4) noexcept
        {
            basePos = (basePos + 1) % baseLen;
            baseHist[basePos] = x;
            for (int p = 0; p < factor; ++p)
            {
                const auto& c = phase[p];
                float acc = 0.0f;
                int idx = basePos;
                for (size_t k = 0; k < c.size(); ++k)
                {
                    acc += c[k] * baseHist[idx];
                    idx = idx == 0 ? baseLen - 1 : idx - 1;
                }
                out4[p] = acc;
            }
        }

        /** Rend 1 échantillon de base à partir de 4 échantillons suréchantillonnés. */
        float down (const float* in4) noexcept
        {
            float out = 0.0f;
            for (int p = 0; p < factor; ++p)
            {
                hiPos = (hiPos + 1) % hiLen;
                hiHist[hiPos] = in4[p];
                if (p == 0)
                {
                    int idx = hiPos;
                    float acc = 0.0f;
                    for (int j = 0; j < taps; ++j)
                    {
                        acc += h[(size_t) j] * hiHist[idx];
                        idx = idx == 0 ? hiLen - 1 : idx - 1;
                    }
                    out = acc;
                }
            }
            return out;
        }

    private:
        static constexpr int baseLen = 40, hiLen = taps + 3;
        std::vector<float> h;
        std::vector<float> phase[factor];
        float baseHist[baseLen] {};
        float hiHist[hiLen] {};
        int basePos = 0, hiPos = 0;
    };

    //==========================================================================
    //==========================================================================
    enum class SatMode { tube = 0, tape, iron, console, clip };
    static constexpr int numSatModes = 5;
    static constexpr const char* satModeNames[] = { "TUBE", "TAPE", "IRON", "CONSOLE", "CLIP" };

    struct Settings
    {
        float character = 0.5f;      // 0..1
        float lowFocus  = 0.5f;      // 0..1
        int crossover   = 2;         // index dans crossoverFrequencies
        int satMode     = (int) SatMode::console;
        bool linearPhase = true;     // false : séparation à phase minimale, latence ~0,7 ms
        float trimDb    = 0.0f;

        // Bas (v1.2)
        float lowDrive  = 0.0f;      // 0..1  harmoniques du bas placées au-dessus de ~90 Hz (petites enceintes)
        float lowClip   = 0.0f;      // 0..1  écrêtage doux des crêtes du bas (0 à 8 dB sous la crête)
        float balance   = 0.0f;      // -1..1 + : kick plus bas (la basse ressort), - : basse plus basse
        float punch     = 0.0f;      // -1..1 attaque du bas
        float tail      = 0.0f;      // -1..1 queue du bas
        bool lowSolo    = false;     // n'écouter que le bas traité

        // Hôte (pour BALANCE, calé sur le tempo)
        bool hostPlaying = false;
        double hostPpq   = 0.0;      // position en temps au début du bloc
        double hostBpm   = 120.0;

        bool delta      = false;     // n'écouter que ce que le plugin ajoute ou retire
        bool bypass     = false;     // sans effet, latence gardée
    };

    static constexpr float crossoverFrequencies[] = { 100.0f, 120.0f, 140.0f, 160.0f, 180.0f, 200.0f };
    static constexpr int numCrossovers = 6;

    /** Réglages internes. Calés sur les mesures (voir notes de projet). */
    struct Voicing
    {
        float driveMaxDb     = 12.0f;    // drive à CHARACTER = 100 % (inchangé depuis la v1.0)
        float driveCurve     = 1.0f;
        float peakRef        = 5.0f;     // crête typique au-dessus du RMS (×) où la saturation commence à 0 dB de drive
        float subTargetDb    = -20.0f;   // sub / corps (55–130 Hz) visé : les masters de référence (Xenrox, Inner Coma) restent intacts
        float subMaxCutDb    = 15.0f;    // baisse maximale de la bande sub
        float subSplitHz     = 35.0f;    // bande sub : passe-bas à phase linéaire, -6 dB ici, ~0 au-dessus de 60 Hz

        float balanceMaxDb   = 6.0f;     // BALANCE à ±100 %
        float shapeMaxDb     = 6.0f;     // PUNCH / TAIL au plus
        float lowClipMaxDb   = 4.0f;     // LOW CLIP à 100 % : seuil 4 dB sous la crête récente du bas (ne prend que les pics du kick)
        float lowDriveMaxDb  = 12.0f;    // LOW DRIVE à 100 %

        // Par mode : décalage de drive (même quantité d'harmoniques à réglage égal) et protection des attaques
        // Course du drive (dB entre 100 % et 0 %) : plus courte pour les courbes impaires (les harmoniques montent
        // 2 dB par dB de drive) et pour CLIP (seuil) : harmoniques ~ -55 à -60 dB à 1 %, montée régulière jusqu'à 100 %.
        float modeSpanDb[numSatModes]   = { 46.0f, 28.0f, 28.0f, 42.0f, 22.0f };
        float modeDriveDb[numSatModes]  = { 1.0f, -1.5f, 5.0f, 0.0f, 0.0f };
        float modeProtect[numSatModes]  = { 0.6f, 0.35f, 0.6f, 0.7f, 0.0f };
    };

    //==========================================================================
    /**
        Les cinq modèles de saturation, à 4× la fréquence d'échantillonnage. Chacun rend un RÉSIDU
        (ce qu'il ajoute), en unités du signal : sortie = entrée + résidu. À très bas niveau, le résidu tend vers 0
        (aucune coloration linéaire), sauf ce qui est propre au modèle.

        TUBE    triode simple : courbe asymétrique (conduction de grille côté positif = genou plus dur,
                coupure progressive côté négatif) → harmonique 2 dominante, spectre qui décroît ;
                point de repos qui se déplace avec le niveau (« bloom »), comme une grille qui se charge.
        TAPE    préaccentuation des aigus avant saturation puis désaccentuation exacte (comme l'égalisation
                d'enregistrement) → les aigus saturent plus tôt : compression des aigus propre à la bande ;
                courbe symétrique douce (harmonique 3) ; attaques un peu arrondies.
        IRON    transformateur : le noyau sature sur le flux (intégrale de la tension), donc d'autant plus
                que la fréquence est basse → harmoniques impaires surtout sur le bas-médium (poids), aigus quasi propres.
        CONSOLE étage classe A : tanh avec un peu d'asymétrie (2 + 3), doux, « colle ». (= courbe de la v1.0)
        CLIP    écrêteur doux à genou : rien sous le seuil, puis arrondi ; harmoniques impaires, retombée rapide ;
                pas de protection des attaques : il rabote les crêtes du haut (le bas n'y passe jamais).
    */
    class Saturator
    {
    public:
        void prepare (double sampleRate4x)
        {
            fs4 = sampleRate4x;
            tapePre.highShelf (5000.0, fs4, 8.0);
            tapeDe.highShelf (5000.0, fs4, -8.0);
            ironCoef = std::exp (-2.0 * pi * 200.0 / fs4);
            biasAtt = std::exp (-1.0 / (0.005 * fs4));
            biasRel = std::exp (-1.0 / (0.060 * fs4));
            reset();
        }

        void reset() noexcept
        {
            tapePre.reset(); tapeDe.reset();
            phi = 0.0; bias = 0.0;
        }

        /** u : échantillon (4×), G : gain de normalisation (u × G ≈ 1 sur les crêtes au drive 0 dB). */
        double residual (SatMode mode, double u, double G) noexcept
        {
            switch (mode)
            {
                case SatMode::tube:
                {
                    const double v = u * G;
                    const double target = std::max (0.0, v);
                    const double k = target > bias ? biasAtt : biasRel;
                    bias = k * bias + (1.0 - k) * target;
                    const double sh = std::min (1.5, 0.35 * bias);
                    const double slope = 1.0 / ((1.0 + 0.5 * sh) * (1.0 + 0.5 * sh));   // T'(-sh)
                    const double y = (triode (v - sh) - triode (-sh)) / slope;
                    return (y - v) / G;
                }
                case SatMode::tape:
                {
                    const double e = tapePre.process (u);
                    const double v = e * G;
                    const double r = (std::tanh (v) - v) / G;
                    return tapeDe.process (r);
                }
                case SatMode::iron:
                {
                    phi = ironCoef * phi + (1.0 - ironCoef) * u;
                    const double v = phi * G * 2.0;
                    return 0.5 * (std::tanh (v) - v) / G;
                }
                case SatMode::console:
                {
                    constexpr double b = 0.22;
                    static const double tb = std::tanh (b), sech2 = 1.0 - tb * tb;
                    const double v = u * G;
                    return ((std::tanh (v + b) - tb) / sech2 - v) / G;
                }
                case SatMode::clip:
                default:
                {
                    constexpr double knee = 0.55;
                    const double v = u * G, a = std::abs (v);
                    if (a <= knee)
                        return 0.0;
                    const double y = knee + (1.0 - knee) * std::tanh ((a - knee) / (1.0 - knee));
                    return (std::copysign (y, v) - v) / G;
                }
            }
        }

    private:
        /** Triode : genou plus dur côté positif (conduction de grille), coupure progressive côté négatif ; pente 1 en 0. */
        static double triode (double x) noexcept
        {
            return x >= 0.0 ? std::tanh (1.5 * x) / 1.5 : x / (1.0 - 0.5 * x);
        }

        double fs4 = 192000.0, ironCoef = 0.0, biasAtt = 0.0, biasRel = 0.0;
        Biquad tapePre, tapeDe;
        double phi = 0.0, bias = 0.0;
    };

    //==========================================================================
    class Engine
    {
    public:
        Voicing voicing;

        /** À appeler hors du fil audio, avant prepare() (ou après, puis prepare() à nouveau). */
        void setLinearPhase (bool linear) noexcept      { linearPhase = linear; }

        void prepare (double sampleRate, int /*maxBlock*/)
        {
            fs = sampleRate;
            const int mult = fs <= 50000.0 ? 1 : fs <= 100000.0 ? 2 : 4;
            firLength = 2047 * mult + (mult - 1);     // 2047, 4095, 8191
            firBlock = 2048 * mult;
            for (auto& c : conv)
                c.prepare (firBlock);
            for (int i = 0; i < numCrossovers; ++i)
                kernels[i] = designLowpass (firLength, crossoverFrequencies[i] / fs, 6.0);
            subConv.prepare (firBlock);
            subConv.setKernel (designLowpass (firLength, (double) voicing.subSplitHz / fs, 4.0), true);
            currentXover = -1;
            setCrossover (2, true);

            const int firDelay = firBlock + (firLength - 1) / 2;
            latencyLinear = firDelay + Oversampler4::latency;
            latencyMinimum = Oversampler4::latency;
            for (auto& d : highDelay) d.prepare (firDelay);
            for (auto& d : lowDelay)  d.prepare (Oversampler4::latency);
            for (auto& d : directHigh) d.prepare (Oversampler4::latency);
            for (auto& d : dryLinear) d.prepare (latencyLinear);
            for (auto& d : dryMinimum) d.prepare (latencyMinimum);
            for (auto& d : refMinimum) d.prepare (latencyMinimum);
            for (auto& ch : sat)
                for (auto& m : ch)
                    m.prepare (fs * 4.0);

            envCoef  = coef (0.25);
            slowCoef = coef (0.030);
            fastRel  = coef (0.008);
            fastAtt  = coef (0.0003);
            compCoef = coef (1.5);
            smooth   = coef (0.02);
            subEnvCoef = coef (0.06);
            subAtt = coef (0.03);
            subRel = coef (0.2);
            modeStep = 1.0 / (0.03 * fs);
            phaseOutStep = 1.0 / (0.004 * fs);
            phaseInStep = 1.0 / (0.012 * fs);

            subLpMin[0].lowpass (40.0, fs); subLpMin[1].lowpass (40.0, fs);
            driveHp[0].highpass (90.0, fs, 0.54119610); driveHp[1].highpass (90.0, fs, 1.30656296);
            driveLp.lowpass (1200.0, fs);
            lowRmsCoef = coef (0.2);
            att03 = coef (0.0003); att15 = coef (0.015); rel30 = coef (0.030); rel60 = coef (0.060); rel250 = coef (0.25);
            shapeSmooth = coef (0.0008);
            balSmooth = coef (0.003);
            peakRel = coef (1.5);
            corrCoef = coef (0.3);
            meterRel = coef (0.3);
            subShelf.lowShelf (30.0, fs, 0.0);
            appliedShelf = 0.0;

            reset();
        }

        void reset()
        {
            for (auto& c : conv) c.reset();
            subConv.reset();
            resetSplit();
            for (auto& o : os) o.reset();
            for (auto& b : residualHp) b.reset();
            for (auto& b : bodyF) b.reset();
            for (auto& ch : sat)
                for (auto& m : ch)
                    m.reset();
            env = 1.0e-6; slowEnv = 1.0e-6; fastEnv = 0.0;
            pIn = pOut = 1.0e-9; compGain = 1.0;
            pSub = pBody = 1.0e-12;
            subCut = 0.0;
            charNow = focusNow = 0.0; bypassNow = 0.0;
            residualPower = highPower = 1.0e-12;
            modeFade = 1.0;
            phaseGain = 1.0; pendingPhase = -1;
            for (auto& b : driveHp) b.reset();
            driveLp.reset();
            lowRms = 1.0e-8;
            e1 = e2 = e3 = e4 = 0.0; shapeGain = 1.0;
            std::fill (std::begin (phaseHist), std::end (phaseHist), 0.0);
            balanceReady = false; kickCentre = 0.0; kickWidth = 0.1; histBeats = 0.0; lastBeat = -1.0; balGain = 1.0;
            lowPeak = 0.0; lowClipShown = 0.0;
            lowLL = lowRR = 1.0e-12; lowLR = 0.0;
        }

        int getLatency() const noexcept         { return linearPhase ? latencyLinear : latencyMinimum; }
        bool isLinearPhase() const noexcept     { return linearPhase; }

        /** Ce qui est retiré au sub en ce moment (dB, positif). */
        float getSubCutDb() const noexcept      { return (float) subCut; }

        float getLowClipDb() const noexcept     { return (float) lowClipShown; }
        float getLowCorrelation() const noexcept { return (float) (lowLR / std::sqrt (lowLL * lowRR + 1.0e-30)); }
        /** Position du kick apprise dans le temps (0..1), -1 si BALANCE n'a pas encore de repère. */
        float getKickPhase() const noexcept     { return balanceReady ? (float) kickCentre : -1.0f; }
        float getKickWidth() const noexcept     { return (float) kickWidth; }

        /** Niveau des harmoniques ajoutées par rapport au haut (dB). */
        float getHarmonicsDb() const noexcept   { return (float) (10.0 * std::log10 ((residualPower + 1.0e-15) / (highPower + 1.0e-15))); }

        void setCrossover (int index, bool immediate)
        {
            index = std::clamp (index, 0, numCrossovers - 1);
            if (index == currentXover)
                return;
            currentXover = index;
            xoverHz = crossoverFrequencies[index];
            // Noyaux calculés dans prepare() : ici, rien n'est alloué (sûr dans le fil audio)
            for (auto& c : conv)
                c.setKernel (kernels[index], immediate);
            for (auto& b : residualHp)
                b.highpass (xoverHz, fs);
            for (int ch = 0; ch < 2; ++ch)
            {
                // Linkwitz-Riley 12 dB/oct (deux Butterworth du 1er ordre, haut inversé) : bas + haut = passe-tout
                // du 1er ordre. Choisi plutôt qu'un 24 dB/oct : la phase tourne deux fois moins, et les crêtes
                // du kick montent de < 1 dB au lieu de 2 à 4 dB (mesuré sur les premasters de Mael).
                lrLow[ch][0].lowpass1 (xoverHz, fs);  lrLow[ch][1].lowpass1 (xoverHz, fs);
                lrHigh[ch][0].highpass1 (xoverHz, fs); lrHigh[ch][1].highpass1 (xoverHz, fs);
                sideHp[ch].highpass (xoverHz, fs);
            }
            bodyF[0].lowpass (130.0, fs); bodyF[1].highpass (55.0, fs);
        }

        void process (float* left, float* right, int n, const Settings& s)
        {
            setCrossover (s.crossover, false);
            const auto& v = voicing;
            const float trim = std::pow (10.0f, s.trimDb / 20.0f);
            const int wantedMode = std::clamp (s.satMode, 0, numSatModes - 1);

            for (int i = 0; i < n; ++i)
            {
                // ---- Changement de phase : fondu de sortie, bascule, fondu d'entrée (la latence change)
                if (pendingPhase < 0 && s.linearPhase != linearPhase)
                    pendingPhase = s.linearPhase ? 1 : 0;
                if (pendingPhase >= 0)
                {
                    phaseGain -= phaseOutStep;
                    if (phaseGain <= 0.0)
                    {
                        phaseGain = 0.0;
                        linearPhase = pendingPhase == 1;
                        pendingPhase = -1;
                        resetSplit();
                    }
                }
                else if (phaseGain < 1.0)
                    phaseGain = std::min (1.0, phaseGain + phaseInStep);

                // ---- Changement de mode : fondu croisé de 30 ms entre l'ancien et le nouveau résidu
                if (wantedMode != activeMode && modeFade >= 1.0)
                {
                    previousMode = activeMode;
                    activeMode = wantedMode;
                    modeFade = 0.0;
                    for (auto& ch : sat)
                        ch[activeMode].reset();
                }
                if (modeFade < 1.0)
                    modeFade = std::min (1.0, modeFade + modeStep);

                charNow  += (1.0 - smooth) * ((double) s.character - charNow);
                focusNow += (1.0 - smooth) * ((double) s.lowFocus - focusNow);
                bypassNow += (1.0 - smooth) * ((s.bypass ? 1.0 : 0.0) - bypassNow);
                if (std::abs (bypassNow - (s.bypass ? 1.0 : 0.0)) < 1.0e-6) bypassNow = s.bypass ? 1.0 : 0.0;

                const float xl = left[i], xr = right[i];
                const float dl = linearPhase ? dryLinear[0].process (xl) : dryMinimum[0].process (xl);
                const float dr = linearPhase ? dryLinear[1].process (xr) : dryMinimum[1].process (xr);
                if (linearPhase) { dryMinimum[0].process (xl); dryMinimum[1].process (xr); }
                else             { dryLinear[0].process (xl);  dryLinear[1].process (xr); }

                // ---- Séparation
                const float mIn = 0.5f * (xl + xr), sIn = 0.5f * (xl - xr);
                float lowM, lowS, hl, hr, subM = 0.0f;
                float refL = 0.0f, refR = 0.0f;   // référence de DELTA en phase minimale (bas + haut non traités)

                if (linearPhase)
                {
                    lowM = conv[0].process (mIn);
                    lowS = conv[1].process (sIn);
                    subM = subConv.process (mIn);
                    const float xlD = highDelay[0].process (xl), xrD = highDelay[1].process (xr);
                    hl = xlD - (lowM + lowS);
                    hr = xrD - (lowM - lowS);
                }
                else
                {
                    lowM = (float) lrLow[0][1].process (lrLow[0][0].process (mIn));
                    lowS = (float) lrLow[1][1].process (lrLow[1][0].process (sIn));
                    const float hM = -(float) lrHigh[0][1].process (lrHigh[0][0].process (mIn));
                    const float hS = -(float) lrHigh[1][1].process (lrHigh[1][0].process (sIn));
                    refL = refMinimum[0].process ((lowM + lowS) + (hM + hS));
                    refR = refMinimum[1].process ((lowM - lowS) + (hM - hS));
                    // Pente douce : le côté du haut contient encore du grave. Pour le mono de LOW FOCUS,
                    // un passe-haut 24 dB/oct sur ce côté (comme un « mono maker ») complète la mise en mono.
                    const float hSf = (float) sideHp[1].process (sideHp[0].process (hS));
                    const float mono = (float) std::min (1.0, 2.0 * focusNow);
                    const float hSm = hS + mono * (hSf - hS);
                    hl = hM + hSm;
                    hr = hM - hSm;
                }

                // ---- LOW FOCUS
                const double f = focusNow;
                lowS *= (float) (1.0 - std::min (1.0, 2.0 * f));

                {
                    const double sub = linearPhase ? (double) subM : subLpMin[1].process (subLpMin[0].process (lowM));
                    const double body = bodyF[1].process (bodyF[0].process (lowM));
                    pSub  = subEnvCoef * pSub  + (1.0 - subEnvCoef) * sub * sub;
                    pBody = subEnvCoef * pBody + (1.0 - subEnvCoef) * body * body;
                    double target = 0.0;
                    if (pSub + pBody > 1.0e-7)   // sous -70 dB : on garde la valeur
                    {
                        const double excess = 10.0 * std::log10 ((pSub + 1.0e-15) / (pBody + 1.0e-15)) - v.subTargetDb;
                        target = f * std::clamp (excess, 0.0, (double) v.subMaxCutDb);
                    }
                    else
                        target = subCut;
                    const double k = target > subCut ? subAtt : subRel;
                    subCut = k * subCut + (1.0 - k) * target;

                    if (linearPhase)
                    {
                        // Bande sub à phase linéaire (même retard que le bas) : baissée sans tourner la phase
                        const double g = std::pow (10.0, -subCut / 20.0);
                        lowM -= (float) ((1.0 - g) * subM);
                    }
                    else
                    {
                        // Phase minimale : plateau grave dynamique (coefficients mis à jour toutes les 16 éch.)
                        if (++shelfCounter >= 16)
                        {
                            shelfCounter = 0;
                            if (std::abs (subCut - appliedShelf) > 0.02)
                            {
                                subShelf.lowShelf (30.0, fs, -subCut);
                                appliedShelf = subCut;
                            }
                        }
                        const float shelved = (float) subShelf.process (lowM);
                        if (appliedShelf > 0.0 || f > 0.0)
                            lowM = shelved;
                    }
                }

                // ---- Bas : BALANCE (calé sur le tempo), PUNCH / TAIL, LOW DRIVE, LOW CLIP
                {
                    const double a = std::abs ((double) lowM);

                    // BALANCE : on apprend où tombe le kick dans le temps (profil d'énergie du bas sur 64 cases),
                    // puis on baisse soit la zone du kick, soit le reste.
                    double bal = 1.0;
                    if (s.hostPlaying && s.hostBpm > 20.0)
                    {
                        const double ppq = s.hostPpq + (double) i * s.hostBpm / (60.0 * fs);
                        const double ph = ppq - std::floor (ppq);
                        const int bin = std::clamp ((int) (ph * (double) numBins), 0, numBins - 1);
                        binAcc[bin] += a * a; binCount[bin] += 1.0;
                        const double beat = std::floor (ppq);
                        if (beat != lastBeat)
                        {
                            if (lastBeat >= 0.0)
                                learnBeat();
                            lastBeat = beat;
                        }
                        if (balanceReady && std::abs (s.balance) > 1.0e-4)
                        {
                            double d = ph - kickCentre; d -= std::round (d);   // distance circulaire
                            const double half = 0.5 * kickWidth, edge = 0.03;
                            const double inKick = std::clamp ((half + edge - std::abs (d)) / edge, 0.0, 1.0);
                            const double db = (double) v.balanceMaxDb * (double) s.balance;
                            const double g = db > 0.0 ? -db * inKick : db * (1.0 - inKick);
                            bal = std::pow (10.0, g / 20.0);
                        }
                    }
                    balGain = balSmooth * balGain + (1.0 - balSmooth) * bal;

                    // PUNCH / TAIL : rapport d'enveloppes (indépendant du niveau)
                    e1 = a > e1 ? att03 * e1 + (1.0 - att03) * a : rel60 * e1 + (1.0 - rel60) * a;
                    e2 = a > e2 ? att15 * e2 + (1.0 - att15) * a : rel60 * e2 + (1.0 - rel60) * a;
                    e3 = a > e3 ? att03 * e3 + (1.0 - att03) * a : rel30 * e3 + (1.0 - rel30) * a;
                    e4 = a > e4 ? att03 * e4 + (1.0 - att03) * a : rel250 * e4 + (1.0 - rel250) * a;
                    double shapeDb = 0.0;
                    if (s.punch != 0.0f || s.tail != 0.0f)
                    {
                        const double atk = std::max (0.0, 20.0 * std::log10 ((e1 + 1.0e-9) / (e2 + 1.0e-9)));
                        const double sus = std::max (0.0, 20.0 * std::log10 ((e4 + 1.0e-9) / (e3 + 1.0e-9)));
                        shapeDb = std::clamp ((double) s.punch * 0.4 * atk + (double) s.tail * 0.4 * sus,
                                              -(double) v.shapeMaxDb, (double) v.shapeMaxDb);
                    }
                    shapeGain = shapeSmooth * shapeGain + (1.0 - shapeSmooth) * std::pow (10.0, shapeDb / 20.0);

                    const float lg = (float) (balGain * shapeGain);
                    lowM *= lg; lowS *= lg;

                    // LOW DRIVE : harmoniques du bas (2 et 3), gardées entre ~90 Hz et ~1,2 kHz : on entend le bas
                    // sur téléphone et petites enceintes, sans ajouter de sub.
                    lowRms = lowRmsCoef * lowRms + (1.0 - lowRmsCoef) * (double) lowM * lowM;
                    if (s.lowDrive > 0.0f)
                    {
                        const double d = (double) s.lowDrive;
                        const double G = std::pow (10.0, (-6.0 + (double) v.lowDriveMaxDb * d) / 20.0) / (3.0 * std::sqrt (lowRms) + 1.0e-6);
                        const double x = (double) lowM * G, t = std::tanh (x);
                        const double r = (t + 0.6 * t * t - x) / G;
                        const double h = driveLp.process (driveHp[1].process (driveHp[0].process (r)));
                        lowM += (float) (h * std::min (1.0, d / 0.05) * (0.6 + 2.4 * d));
                    }
                    else
                    {
                        driveLp.process (driveHp[1].process (driveHp[0].process (0.0)));
                    }
                }

                float lowLpre = lowM + lowS, lowRpre = lowM - lowS;

                // LOW CLIP : écrêtage doux, seuil sous la crête récente du bas (suit le niveau)
                {
                    const double pk = std::max (std::abs ((double) lowLpre), std::abs ((double) lowRpre));
                    lowPeak = pk > lowPeak ? pk : peakRel * lowPeak + (1.0 - peakRel) * pk;
                    double gr = 0.0;
                    if (s.lowClip > 0.0f && lowPeak > 1.0e-6)
                    {
                        const double T = lowPeak * std::pow (10.0, -(double) v.lowClipMaxDb * (double) s.lowClip / 20.0);
                        auto clip = [T] (double x)
                        {
                            constexpr double knee = 0.8;
                            const double u = std::abs (x) / T;
                            if (u <= knee) return x;
                            return std::copysign (T * (knee + (1.0 - knee) * std::tanh ((u - knee) / (1.0 - knee))), x);
                        };
                        const double yl = clip (lowLpre), yr = clip (lowRpre);
                        const double py = std::max (std::abs (yl), std::abs (yr));
                        if (pk > 1.0e-9 && py < pk) gr = 20.0 * std::log10 (pk / std::max (py, 1.0e-12));
                        lowLpre = (float) yl; lowRpre = (float) yr;
                    }
                    lowClipShown = gr > lowClipShown ? gr : meterRel * lowClipShown;
                }

                const float lowL = lowDelay[0].process (lowLpre);
                const float lowR = lowDelay[1].process (lowRpre);

                lowLL = corrCoef * lowLL + (1.0 - corrCoef) * (double) lowL * lowL;
                lowRR = corrCoef * lowRR + (1.0 - corrCoef) * (double) lowR * lowR;
                lowLR = corrCoef * lowLR + (1.0 - corrCoef) * (double) lowL * lowR;

                // ---- CHARACTER (haut)
                const double c = charNow;
                const double powH = 0.5 * ((double) hl * hl + (double) hr * hr);
                env = envCoef * env + (1.0 - envCoef) * powH;
                slowEnv = slowCoef * slowEnv + (1.0 - slowCoef) * powH;
                const double mag = std::max (std::abs ((double) hl), std::abs ((double) hr));
                fastEnv = mag > fastEnv ? fastAtt * fastEnv + (1.0 - fastAtt) * mag : fastRel * fastEnv + (1.0 - fastRel) * mag;

                const double rms = std::sqrt (env) + 1.0e-6;
                const double transientDb = std::max (0.0, 20.0 * std::log10 ((fastEnv + 1.0e-9) / (std::sqrt (slowEnv) * 1.41421356 + 1.0e-9)) - 3.0);
                // Courbe du bouton : 100 % = drive maximal ; en dessous, le drive descend vite (en dB),
                // pour que la quantité d'harmoniques (en dB) monte régulièrement sur toute la course.
                const double oneMinus = std::pow (1.0 - c, v.driveCurve);
                auto gainFor = [&] (int m)
                {
                    const double d = v.driveMaxDb - v.modeSpanDb[m] * oneMinus + v.modeDriveDb[m] - v.modeProtect[m] * transientDb;
                    return std::pow (10.0, d / 20.0) / ((double) v.peakRef * rms);
                };
                const double Gnew = gainFor (activeMode);
                const double Gold = modeFade < 1.0 ? gainFor (previousMode) : 0.0;
                const double wet = std::min (1.0, c / 0.02);   // seulement pour partir de zéro sans saut

                float res[2];
                const float hin[2] = { hl, hr };
                for (int ch = 0; ch < 2; ++ch)
                {
                    float u[4], r[4];
                    os[ch].up (hin[ch], u);
                    for (int p = 0; p < 4; ++p)
                    {
                        double rr = sat[ch][activeMode].residual ((SatMode) activeMode, (double) u[p], Gnew);
                        if (modeFade < 1.0)
                            rr = modeFade * rr + (1.0 - modeFade) * sat[ch][previousMode].residual ((SatMode) previousMode, (double) u[p], Gold);
                        r[p] = (float) rr;
                    }
                    const float z = os[ch].down (r);
                    res[ch] = (float) (residualHp[ch].process (z) * wet);
                }

                const float hlD = directHigh[0].process (hl), hrD = directHigh[1].process (hr);
                double outL = hlD + res[0], outR = hrD + res[1];

                // Gain compensé (lent) sur le haut
                pIn  = compCoef * pIn  + (1.0 - compCoef) * 0.5 * ((double) hlD * hlD + (double) hrD * hrD);
                pOut = compCoef * pOut + (1.0 - compCoef) * 0.5 * (outL * outL + outR * outR);
                const double want = std::clamp (std::sqrt ((pIn + 1.0e-12) / (pOut + 1.0e-12)), 0.7, 1.4);
                compGain = compCoef * compGain + (1.0 - compCoef) * want;
                const double cg = 1.0 + (compGain - 1.0) * wet;
                outL *= cg; outR *= cg;

                residualPower = compCoef * residualPower + (1.0 - compCoef) * 0.5 * ((double) res[0] * res[0] + (double) res[1] * res[1]);
                highPower = pIn;

                float yl = (float) (outL + lowL) * trim;
                float yr = (float) (outR + lowR) * trim;

                if (s.lowSolo)
                {
                    yl = lowL * trim;
                    yr = lowR * trim;
                }
                else if (s.delta)
                {
                    // En phase minimale, la référence est le signal séparé puis recombiné (même phase que la sortie)
                    yl -= linearPhase ? dl : refL;
                    yr -= linearPhase ? dr : refR;
                }

                const float b = (float) bypassNow;
                const float pg = (float) phaseGain;
                left[i]  = pg * (yl + b * (dl - yl));
                right[i] = pg * (yr + b * (dr - yr));
            }
        }

    private:
        double coef (double seconds) const      { return std::exp (-1.0 / (seconds * fs)); }

        static constexpr int numBins = 64;

        /** À chaque nouveau temps : met à jour le profil d'énergie du bas et la zone du kick. */
        void learnBeat()
        {
            const double k = histBeats < 4.0 ? 0.5 : 0.12;   // apprend vite au début, puis lisse sur ~8 temps
            for (int b = 0; b < numBins; ++b)
            {
                if (binCount[b] > 0.0)
                    phaseHist[b] = (1.0 - k) * phaseHist[b] + k * (binAcc[b] / binCount[b]);
                binAcc[b] = 0.0; binCount[b] = 0.0;
            }
            histBeats += 1.0;

            int best = 0; double mx = 0.0, mean = 0.0;
            for (int b = 0; b < numBins; ++b) { mean += phaseHist[b]; if (phaseHist[b] > mx) { mx = phaseHist[b]; best = b; } }
            mean /= numBins;
            if (histBeats < 2.0 || mx < 2.0 * mean || mx < 1.0e-10)
            {
                balanceReady = false;
                return;
            }
            // Zone du kick : départ = montée d'énergie juste avant le maximum ; largeur = jusqu'à ce que l'énergie
            // retombe à -6 dB, au plus une double croche (en hi-tech la basse suit de près et presque aussi fort).
            const double thr = mx * 0.25;   // -6 dB
            int lo = 0, hi = 0;
            const int maxSpan = numBins / 4;
            while (lo < 6 && phaseHist[(best - lo - 1 + numBins) % numBins] > mx * 0.1) ++lo;   // l'attaque, jusqu'à -10 dB
            while (hi + lo + 1 < maxSpan && phaseHist[(best + hi + 1) % numBins] > thr) ++hi;
            const double startBin = (double) best - (double) lo, width = (double) (lo + hi + 1);
            kickWidth = std::clamp (width / numBins, 2.0 / numBins, 0.25);
            double c = (startBin + 0.5 * width) / numBins;
            kickCentre = c - std::floor (c);
            balanceReady = true;
        }

        void resetSplit()
        {
            for (auto& c : conv) c.reset();
            subConv.reset();
            for (auto& d : highDelay) d.reset();
            for (auto& d : lowDelay) d.reset();
            for (auto& d : directHigh) d.reset();
            for (auto& d : dryLinear) d.reset();
            for (auto& d : dryMinimum) d.reset();
            for (auto& d : refMinimum) d.reset();
            for (auto& ch : lrLow)  for (auto& b : ch) b.reset();
            for (auto& ch : lrHigh) for (auto& b : ch) b.reset();
            for (auto& b : subLpMin) b.reset();
            for (auto& b : sideHp) b.reset();
            subShelf.reset();
        }

        double fs = 48000.0;
        bool linearPhase = true;
        int firLength = 2047, firBlock = 2048, latencyLinear = 0, latencyMinimum = 0, currentXover = -1;
        float xoverHz = 140.0f;
        std::vector<float> kernels[numCrossovers];

        FirConvolver conv[2], subConv;
        DelayLine highDelay[2], lowDelay[2], directHigh[2], dryLinear[2], dryMinimum[2], refMinimum[2];
        Oversampler4 os[2];
        Saturator sat[2][numSatModes];
        Biquad residualHp[2], bodyF[2];
        Biquad lrLow[2][2], lrHigh[2][2], sideHp[2], subLpMin[2], subShelf;

        double envCoef = 0, slowCoef = 0, fastRel = 0, fastAtt = 0, compCoef = 0, smooth = 0;
        double subEnvCoef = 0, subAtt = 0, subRel = 0;
        double env = 1e-6, slowEnv = 1e-6, fastEnv = 0;
        double pIn = 1e-9, pOut = 1e-9, compGain = 1.0;
        double pSub = 1e-12, pBody = 1e-12, subCut = 0, appliedShelf = 0;
        double residualPower = 1e-12, highPower = 1e-12;
        double charNow = 0, focusNow = 0, bypassNow = 0;
        int activeMode = (int) SatMode::console, previousMode = (int) SatMode::console;
        double modeFade = 1.0, modeStep = 0.001;
        double phaseGain = 1.0, phaseOutStep = 0.01, phaseInStep = 0.01;
        int pendingPhase = -1, shelfCounter = 0;

        // Bas (v1.2)
        Biquad driveHp[2], driveLp;
        double lowRmsCoef = 0, lowRms = 1e-8;
        double att03 = 0, att15 = 0, rel30 = 0, rel60 = 0, rel250 = 0, shapeSmooth = 0, balSmooth = 0, peakRel = 0, corrCoef = 0, meterRel = 0;
        double e1 = 0, e2 = 0, e3 = 0, e4 = 0, shapeGain = 1.0;
        double phaseHist[numBins] {}, binAcc[numBins] {}, binCount[numBins] {};
        bool balanceReady = false;
        double kickCentre = 0, kickWidth = 0.1, histBeats = 0, lastBeat = -1, balGain = 1.0;
        double lowPeak = 0, lowClipShown = 0, lowLL = 1e-12, lowRR = 1e-12, lowLR = 0;
    };
}
