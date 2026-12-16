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
    struct Settings
    {
        float character = 0.5f;      // 0..1
        float lowFocus  = 0.5f;      // 0..1
        int crossover   = 2;         // index dans crossoverFrequencies
        float trimDb    = 0.0f;
        bool delta      = false;     // n'écouter que ce que le plugin ajoute ou retire
        bool bypass     = false;     // sans effet, latence gardée
    };

    static constexpr float crossoverFrequencies[] = { 100.0f, 120.0f, 140.0f, 160.0f, 180.0f, 200.0f };
    static constexpr int numCrossovers = 6;

    /** Réglages internes (la « signature »). Calés sur les mesures du 2026-12-16 (voir notes de projet). */
    struct Voicing
    {
        float driveMinDb     = 0.0f;     // drive à CHARACTER = 0 (+ fondu d'entrée)
        float driveMaxDb     = 12.0f;    // drive à CHARACTER = 100 %
        float asymmetry      = 0.22f;    // part d'harmoniques paires
        float attackProtect  = 0.7f;     // 1 = attaques épargnées
        float peakRef        = 5.0f;     // crête typique au-dessus du RMS (×) où la saturation commence à 0 dB de drive
        float subTargetDb    = -20.0f;   // sub / corps (55–130 Hz) visé : les masters de référence (Xenrox, Inner Coma) restent intacts
        float subMaxCutDb    = 15.0f;    // baisse maximale de la bande sub
        float subSplitHz     = 35.0f;    // bande sub : passe-bas à phase linéaire, -6 dB ici, ~0 au-dessus de 60 Hz
    };

    //==========================================================================
    class Engine
    {
    public:
        Voicing voicing;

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
            latency = firDelay + Oversampler4::latency;
            for (auto& d : highDelay) d.prepare (firDelay);
            for (auto& d : lowDelay)  d.prepare (Oversampler4::latency);
            for (auto& d : directHigh) d.prepare (Oversampler4::latency);
            for (auto& d : dryDelay)  d.prepare (latency);

            envCoef  = coef (0.25);
            slowCoef = coef (0.030);
            fastRel  = coef (0.008);
            fastAtt  = coef (0.0003);
            compCoef = coef (1.5);
            smooth   = coef (0.02);
            subEnvCoef = coef (0.06);
            subAtt = coef (0.03);
            subRel = coef (0.2);

            reset();
        }

        void reset()
        {
            for (auto& c : conv) c.reset();
            subConv.reset();
            for (auto& d : highDelay) d.reset();
            for (auto& d : lowDelay) d.reset();
            for (auto& d : directHigh) d.reset();
            for (auto& d : dryDelay) d.reset();
            for (auto& o : os) o.reset();
            for (auto& b : residualHp) b.reset();
            for (auto& b : bodyF) b.reset();
            env = 1.0e-6; slowEnv = 1.0e-6; fastEnv = 0.0;
            pIn = pOut = 1.0e-9; compGain = 1.0;
            pSub = pBody = 1.0e-12;
            subCut = 0.0;
            charNow = focusNow = 0.0f; bypassNow = 0.0f;
            residualPower = highPower = 1.0e-12;
        }

        int getLatency() const noexcept         { return latency; }

        /** Ce qui est retiré au sub en ce moment (dB, positif). */
        float getSubCutDb() const noexcept      { return (float) subCut; }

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
            {
                b.highpass (xoverHz, fs);
            }
            bodyF[0].lowpass (130.0, fs); bodyF[1].highpass (55.0, fs);
        }

        void process (float* left, float* right, int n, const Settings& s)
        {
            setCrossover (s.crossover, false);
            const auto& v = voicing;
            const float trim = std::pow (10.0f, s.trimDb / 20.0f);
            const double sech2 = 1.0 - std::tanh ((double) v.asymmetry) * std::tanh ((double) v.asymmetry);
            const double tb = std::tanh ((double) v.asymmetry);

            for (int i = 0; i < n; ++i)
            {
                charNow  += (1.0 - smooth) * ((double) s.character - charNow);
                focusNow += (1.0 - smooth) * ((double) s.lowFocus - focusNow);
                bypassNow += (1.0 - smooth) * ((s.bypass ? 1.0 : 0.0) - bypassNow);
                if (std::abs (bypassNow - (s.bypass ? 1.0 : 0.0)) < 1.0e-6) bypassNow = s.bypass ? 1.0 : 0.0;

                const float xl = left[i], xr = right[i];
                const float dl = dryDelay[0].process (xl), dr = dryDelay[1].process (xr);

                // Séparation
                const float mIn = 0.5f * (xl + xr), sIn = 0.5f * (xl - xr);
                float lowM = conv[0].process (mIn);
                float lowS = conv[1].process (sIn);
                const float subM = subConv.process (mIn);
                const float xlD = highDelay[0].process (xl), xrD = highDelay[1].process (xr);
                const float hl = xlD - (lowM + lowS), hr = xrD - (lowM - lowS);

                // ---- LOW FOCUS
                const double f = focusNow;
                lowS *= (float) (1.0 - std::min (1.0, 2.0 * f));

                {
                    const double sub = subM;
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

                    // Bande sub à phase linéaire (même retard que le bas) : on la baisse sans tourner la phase,
                    // donc sans faire monter les crêtes du kick.
                    const double g = std::pow (10.0, -subCut / 20.0);
                    lowM -= (float) ((1.0 - g) * subM);
                }

                const float lowL = lowDelay[0].process (lowM + lowS);
                const float lowR = lowDelay[1].process (lowM - lowS);

                // ---- CHARACTER (haut)
                const double c = charNow;
                const double powH = 0.5 * ((double) hl * hl + (double) hr * hr);
                env = envCoef * env + (1.0 - envCoef) * powH;
                slowEnv = slowCoef * slowEnv + (1.0 - slowCoef) * powH;
                const double mag = std::max (std::abs ((double) hl), std::abs ((double) hr));
                fastEnv = mag > fastEnv ? fastAtt * fastEnv + (1.0 - fastAtt) * mag : fastRel * fastEnv + (1.0 - fastRel) * mag;

                const double rms = std::sqrt (env) + 1.0e-6;
                const double transientDb = 20.0 * std::log10 ((fastEnv + 1.0e-9) / (std::sqrt (slowEnv) * 1.41421356 + 1.0e-9)) - 3.0;
                const double driveDb = v.driveMinDb + c * (v.driveMaxDb - v.driveMinDb)
                                     - v.attackProtect * std::max (0.0, transientDb);
                const double G = std::pow (10.0, driveDb / 20.0) / ((double) v.peakRef * rms);
                const double wet = std::min (1.0, c / 0.12);

                float res[2];
                const float hin[2] = { hl, hr };
                for (int ch = 0; ch < 2; ++ch)
                {
                    float u[4], r[4];
                    os[ch].up (hin[ch], u);
                    for (int p = 0; p < 4; ++p)
                    {
                        const double vv = (double) u[p] * G;
                        const double sat = (std::tanh (vv + v.asymmetry) - tb) / sech2;
                        r[p] = (float) (sat / G - (double) u[p]);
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

                if (s.delta)
                {
                    yl -= dl;
                    yr -= dr;
                }

                const float b = (float) bypassNow;
                left[i]  = yl + b * (dl - yl);
                right[i] = yr + b * (dr - yr);
            }
        }

    private:
        double coef (double seconds) const      { return std::exp (-1.0 / (seconds * fs)); }

        double fs = 48000.0;
        int firLength = 2047, firBlock = 2048, latency = 0, currentXover = -1;
        float xoverHz = 140.0f;
        std::vector<float> kernels[numCrossovers];

        FirConvolver conv[2], subConv;
        DelayLine highDelay[2], lowDelay[2], directHigh[2], dryDelay[2];
        Oversampler4 os[2];
        Biquad residualHp[2], bodyF[2];

        double envCoef = 0, slowCoef = 0, fastRel = 0, fastAtt = 0, compCoef = 0, smooth = 0;
        double subEnvCoef = 0, subAtt = 0, subRel = 0;
        double env = 1e-6, slowEnv = 1e-6, fastEnv = 0;
        double pIn = 1e-9, pOut = 1e-9, compGain = 1.0;
        double pSub = 1e-12, pBody = 1e-12, subCut = 0;
        double residualPower = 1e-12, highPower = 1e-12;
        double charNow = 0, focusNow = 0, bypassNow = 0;
    };
}
