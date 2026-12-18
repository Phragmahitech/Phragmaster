// Tests du moteur seul (sans JUCE).
#include "../Source/MasterEngine.h"

#include <cstdio>
#include <random>

static int failures = 0;
static void check (bool ok, const char* what, double value = 0.0)
{
    if (! ok) { ++failures; std::printf ("  ECHEC : %s (%g)\n", what, value); }
}

using namespace phragmaster;

static void run (Engine& e, std::vector<float>& l, std::vector<float>& r, const Settings& s, int block = 256)
{
    for (size_t pos = 0; pos < l.size(); pos += (size_t) block)
        e.process (l.data() + pos, r.data() + pos, (int) std::min<size_t> ((size_t) block, l.size() - pos), s);
}

/** Musique d'essai : kick 55 Hz toutes les 333 ms, basse 45/90 Hz, bruit coloré, sinus aigus. */
static void music (std::vector<float>& l, std::vector<float>& r, double fs, unsigned seed = 1)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    float lp1 = 0, lp2 = 0;
    for (size_t i = 0; i < l.size(); ++i)
    {
        const double t = (double) i / fs;
        const double beat = std::fmod (t, 60.0 / 180.0);
        const double kick = std::exp (-beat * 30.0) * std::sin (2.0 * pi * (55.0 + 120.0 * std::exp (-beat * 60.0)) * beat);
        const double bass = beat > 0.08 ? 0.35 * std::sin (2.0 * pi * 45.0 * t) + 0.2 * std::sin (2.0 * pi * 90.0 * t) : 0.0;
        lp1 += 0.2f * (nd (rng) - lp1); lp2 += 0.2f * (nd (rng) - lp2);
        const double hiL = 0.1 * lp1 + 0.08 * std::sin (2.0 * pi * 1500.0 * t) + 0.05 * std::sin (2.0 * pi * 7000.0 * t);
        const double hiR = 0.1 * lp2 + 0.08 * std::sin (2.0 * pi * 1500.0 * t + 0.7) + 0.05 * std::sin (2.0 * pi * 7300.0 * t);
        l[i] = (float) (0.5 * kick + bass * 0.6 + hiL);
        r[i] = (float) (0.5 * kick + bass * 0.6 + hiR);
    }
}

static double rmsDb (const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return 10.0 * std::log10 (s / (double) (b - a) + 1e-30);
}

int main()
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::printf ("- fs %.0f\n", fs);
        const size_t n = (size_t) (fs * 3.0);

        // 1) Tout à zéro : sortie = entrée retardée (séparation exacte)
        {
            Engine e; e.prepare (fs, 512);
            const int lat = e.getLatency();
            std::vector<float> l (n), r (n); music (l, r, fs);
            auto il = l, ir = r;
            Settings s; s.character = 0; s.lowFocus = 0;
            run (e, l, r, s);
            double err = 0;
            for (size_t i = (size_t) lat; i < n; ++i)
                err = std::max (err, (double) std::max (std::abs (l[i] - il[i - lat]), std::abs (r[i] - ir[i - lat])));
            check (err < 2.0e-5, "reconstruction exacte (0 / 0)", err);
        }

        // 2) Bypass et DELTA
        {
            Engine e; e.prepare (fs, 512);
            const int lat = e.getLatency();
            std::vector<float> l (n), r (n); music (l, r, fs);
            auto il = l;
            Settings s; s.bypass = true; s.character = 1; s.lowFocus = 1;
            // le bypass démarre déjà fondu : on le laisse s'installer
            run (e, l, r, s);
            double err = 0;
            for (size_t i = n / 2; i < n; ++i) err = std::max (err, (double) std::abs (l[i] - il[i - lat]));
            check (err < 1.0e-5, "bypass = entree retardee", err);
        }
        {
            Engine e; e.prepare (fs, 512);
            std::vector<float> l (n), r (n); music (l, r, fs);
            Settings s; s.delta = true; s.character = 0; s.lowFocus = 0;
            run (e, l, r, s);
            double m = 0; for (size_t i = (size_t) e.getLatency(); i < n; ++i) m = std::max (m, (double) std::abs (l[i]));
            check (m < 2.0e-5, "delta a zero = silence", m);
        }

        // 3) LOW FOCUS : bas en mono, sub réduit, haut intact
        {
            Engine e; e.prepare (fs, 512);
            const int lat = e.getLatency();
            std::vector<float> l (n), r (n);
            for (size_t i = 0; i < n; ++i)
            {
                const double t = (double) i / fs;
                l[i] = (float) (0.4 * std::sin (2.0 * pi * 30.0 * t) + 0.1 * std::sin (2.0 * pi * 80.0 * t) + 0.2 * std::sin (2.0 * pi * 3000.0 * t));
                r[i] = (float) (0.1 * std::sin (2.0 * pi * 30.0 * t + 1.5) + 0.1 * std::sin (2.0 * pi * 80.0 * t) + 0.2 * std::sin (2.0 * pi * 3000.0 * t));
            }
            auto il = l, ir = r;
            Settings s; s.character = 0; s.lowFocus = 1;
            run (e, l, r, s);
            const size_t a = n - (size_t) fs, b = n;
            // mono sous la coupure : L - R ne contient plus que le haut (identique des deux côtés) -> ~0
            std::vector<float> side (n);
            for (size_t i = 0; i < n; ++i) side[i] = 0.5f * (l[i] - r[i]);
            check (rmsDb (side, a, b) < -60.0, "bas en mono", rmsDb (side, a, b));
            check (e.getSubCutDb() > 3.0, "sub reduit", e.getSubCutDb());
            // 3 kHz intact
            double err = 0;
            for (size_t i = a; i < b; ++i)
            {
                const double t = (double) (i - (size_t) lat) / fs;
                (void) t;
            }
            Biquad hp1, hp2; hp1.highpass (1000.0, fs); hp2.highpass (1000.0, fs);
            Biquad ih1, ih2; ih1.highpass (1000.0, fs); ih2.highpass (1000.0, fs);
            std::vector<float> ho (n), hi (n);
            for (size_t i = 0; i < n; ++i) { ho[i] = (float) hp2.process (hp1.process (l[i])); hi[i] = i >= (size_t) lat ? (float) ih2.process (ih1.process (il[i - lat])) : 0.0f; }
            for (size_t i = a; i < b; ++i) err = std::max (err, (double) std::abs (ho[i] - hi[i]));
            check (err < 1.0e-3, "haut intact avec LOW FOCUS", err);
        }

        // 4) CHARACTER : moins de crête dans le haut, pas d'effet sur le bas, niveau gardé, pas de NaN
        {
            Engine e; e.prepare (fs, 512);
            std::vector<float> l (n), r (n); music (l, r, fs, 3);
            auto il = l;
            Settings s; s.character = 1; s.lowFocus = 0;
            run (e, l, r, s, 333);
            bool finite = true; for (auto v : l) finite = finite && std::isfinite (v);
            check (finite, "sortie finie");
            const int lat = e.getLatency();
            // bas (< 60 Hz) identique : le résidu est filtré sous la coupure
            Biquad a1, a2, b1, b2; a1.lowpass (60.0, fs); a2.lowpass (60.0, fs); b1.lowpass (60.0, fs); b2.lowpass (60.0, fs);
            std::vector<float> lo (n), li (n);
            for (size_t i = 0; i < n; ++i) { lo[i] = (float) a2.process (a1.process (l[i])); li[i] = i >= (size_t) lat ? (float) b2.process (b1.process (il[i - lat])) : 0.0f; }
            std::vector<float> d (n); for (size_t i = 0; i < n; ++i) d[i] = lo[i] - li[i];
            const double rel = rmsDb (d, n / 2, n) - rmsDb (li, n / 2, n);
            check (rel < -30.0, "bas intact avec CHARACTER", rel);
            const double lvl = rmsDb (l, n / 2, n) - rmsDb (il, n / 2 - (size_t) lat, n - (size_t) lat);
            check (std::abs (lvl) < 0.6, "niveau garde", lvl);
            check (e.getHarmonicsDb() > -40.0 && e.getHarmonicsDb() < -6.0, "harmoniques dans la plage", e.getHarmonicsDb());
        }

        // 5) Changement de coupure en cours de route : pas de saut
        {
            Engine e; e.prepare (fs, 512);
            std::vector<float> l (n), r (n); music (l, r, fs);
            Settings s; s.character = 0.5f; s.lowFocus = 0.5f;
            double maxStep = 0; float prev = 0;
            for (size_t pos = 0; pos < n; pos += 256)
            {
                s.crossover = (int) ((pos / 20000) % numCrossovers);
                const int m = (int) std::min<size_t> (256, n - pos);
                e.process (l.data() + pos, r.data() + pos, m, s);
                for (int i = 0; i < m; ++i) { maxStep = std::max (maxStep, (double) std::abs (l[pos + (size_t) i] - prev)); prev = l[pos + (size_t) i]; }
            }
            check (maxStep < 0.5, "pas de saut au changement de coupure", maxStep);
        }


        // 7) Phase minimale : latence courte, 0/0 = passe-tout (énergie gardée), DELTA nul, LOW FOCUS mono
        {
            Engine e; e.setLinearPhase (false); e.prepare (fs, 512);
            check (e.getLatency() == Oversampler4::latency, "latence phase minimale", e.getLatency());
            std::vector<float> l (n), r (n); music (l, r, fs, 5);
            auto il = l;
            Settings s; s.linearPhase = false; s.character = 0; s.lowFocus = 0;
            run (e, l, r, s);
            const double d = rmsDb (l, n / 2, n) - rmsDb (il, n / 2, n);
            check (std::abs (d) < 0.25, "phase minimale : niveau garde", d);

            Engine e2; e2.setLinearPhase (false); e2.prepare (fs, 512);
            std::vector<float> l2 (n), r2 (n); music (l2, r2, fs, 5);
            Settings s2 = s; s2.delta = true;
            run (e2, l2, r2, s2);
            double m = 0; for (size_t i = n / 2; i < n; ++i) m = std::max (m, (double) std::abs (l2[i]));
            check (m < 1.0e-4, "phase minimale : delta a zero = silence", m);

            Engine e3; e3.setLinearPhase (false); e3.prepare (fs, 512);
            std::vector<float> l3 (n), r3 (n);
            for (size_t i = 0; i < n; ++i)
            {
                const double t = (double) i / fs;
                l3[i] = (float) (0.4 * std::sin (2.0 * pi * 45.0 * t));
                r3[i] = (float) (0.4 * std::sin (2.0 * pi * 45.0 * t + 1.2));
            }
            Settings s3 = s; s3.lowFocus = 1;
            run (e3, l3, r3, s3);
            std::vector<float> side (n); for (size_t i = 0; i < n; ++i) side[i] = 0.5f * (l3[i] - r3[i]);
            check (rmsDb (side, n / 2, n) - rmsDb (l3, n / 2, n) < -30.0, "phase minimale : bas en mono", rmsDb (side, n / 2, n) - rmsDb (l3, n / 2, n));
        }

        // 8) Chaque mode : sortie finie, niveau gardé ; changements de mode et de phase sans saut
        for (int mode = 0; mode < numSatModes; ++mode)
        {
            Engine e; e.prepare (fs, 512);
            std::vector<float> l (n), r (n); music (l, r, fs, 11);
            auto il = l;
            Settings s; s.character = 1; s.lowFocus = 0.5f; s.satMode = mode;
            run (e, l, r, s, 300);
            bool finite = true; for (auto x : l) finite = finite && std::isfinite (x);
            check (finite, "mode : sortie finie", mode);
            const int lat = e.getLatency();
            const double lvl = rmsDb (l, n / 2, n) - rmsDb (il, n / 2 - (size_t) lat, n - (size_t) lat);
            check (std::abs (lvl) < 1.0, "mode : niveau garde", lvl);
        }
        {
            Engine e; e.prepare (fs, 512);
            std::vector<float> l (n), r (n); music (l, r, fs, 13);
            Settings s; s.character = 0.8f; s.lowFocus = 0.5f;
            double maxOut = 0; bool finite = true;
            for (size_t pos = 0, k = 0; pos < n; pos += 256, ++k)
            {
                s.satMode = (int) ((k / 7) % numSatModes);
                s.linearPhase = ((k / 40) % 2) == 0;
                const int m = (int) std::min<size_t> (256, n - pos);
                e.process (l.data() + pos, r.data() + pos, m, s);
                for (int i = 0; i < m; ++i) { finite = finite && std::isfinite (l[pos + (size_t) i]); maxOut = std::max (maxOut, (double) std::abs (l[pos + (size_t) i])); }
            }
            check (finite && maxOut < 2.0, "changements de mode et de phase", maxOut);
        }

        // 6) Silence puis signal énorme : pas d'explosion
        {
            Engine e; e.prepare (fs, 512);
            std::vector<float> l (n, 0.0f), r (n, 0.0f);
            for (size_t i = n / 2; i < n; ++i) { l[i] = (i / 50) % 2 ? 4.0f : -4.0f; r[i] = l[i]; }
            Settings s; s.character = 1; s.lowFocus = 1;
            run (e, l, r, s);
            double m = 0; bool finite = true;
            for (auto v : l) { finite = finite && std::isfinite (v); m = std::max (m, (double) std::abs (v)); }
            check (finite && m < 20.0, "pas d'explosion", m);
        }
    }

    std::printf (failures == 0 ? "OK\n" : "%d echec(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
