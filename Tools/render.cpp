// Outil de calibrage : passe un WAV (PCM 16/24 bits ou float 32) dans le moteur.
// Usage : PhragmasterRender in.wav out.wav character(0..1) focus(0..1) [crossoverIndex] [start_s] [dur_s]
#include "../Source/MasterEngine.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>

static bool readWav (const char* path, std::vector<float>& L, std::vector<float>& R, int& sr)
{
    FILE* f = std::fopen (path, "rb");
    if (! f) return false;
    char id[4]; uint32_t sz;
    std::fread (id, 1, 4, f); std::fread (&sz, 4, 1, f); std::fread (id, 1, 4, f);
    int fmt = 0, ch = 0, bits = 0;
    while (std::fread (id, 1, 4, f) == 4 && std::fread (&sz, 4, 1, f) == 1)
    {
        if (std::string (id, 4) == "fmt ")
        {
            std::vector<uint8_t> b (sz); std::fread (b.data(), 1, sz, f);
            fmt = b[0] | (b[1] << 8); ch = b[2] | (b[3] << 8);
            sr = (int) (b[4] | (b[5] << 8) | (b[6] << 16) | ((uint32_t) b[7] << 24));
            bits = b[14] | (b[15] << 8);
            if (fmt == 0xFFFE && sz >= 26) fmt = b[24] | (b[25] << 8);
        }
        else if (std::string (id, 4) == "data")
        {
            const int bps = bits / 8;
            const size_t frames = sz / (size_t) (bps * ch);
            std::vector<uint8_t> b ((size_t) sz); std::fread (b.data(), 1, sz, f);
            L.resize (frames); R.resize (frames);
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < 2 && c < ch; ++c)
                {
                    const uint8_t* p = b.data() + (i * (size_t) ch + (size_t) c) * (size_t) bps;
                    float v = 0;
                    if (fmt == 3 && bits == 32) { std::memcpy (&v, p, 4); }
                    else if (bits == 24) { int32_t s = (p[0] << 8) | (p[1] << 16) | (p[2] << 24); v = (float) s / 2147483648.0f; }
                    else if (bits == 16) { int16_t s = (int16_t) (p[0] | (p[1] << 8)); v = s / 32768.0f; }
                    (c == 0 ? L : R)[i] = v;
                    if (ch == 1) R[i] = v;
                }
            std::fclose (f);
            return true;
        }
        else
            std::fseek (f, (long) (sz + (sz & 1)), SEEK_CUR);
    }
    std::fclose (f);
    return false;
}

static void writeWav (const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen (path, "wb");
    const uint32_t frames = (uint32_t) L.size(), data = frames * 8;
    auto u32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + data); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (3); u16 (2); u32 ((uint32_t) sr); u32 ((uint32_t) sr * 8); u16 (8); u16 (32);
    std::fwrite ("data", 1, 4, f); u32 (data);
    for (uint32_t i = 0; i < frames; ++i) { std::fwrite (&L[i], 4, 1, f); std::fwrite (&R[i], 4, 1, f); }
    std::fclose (f);
}

int main (int argc, char** argv)
{
    if (argc < 5) { std::printf ("usage\n"); return 1; }
    std::vector<float> L, R; int sr = 0;
    if (! readWav (argv[1], L, R, sr)) { std::printf ("lecture impossible\n"); return 1; }
    const int xo = argc > 5 ? std::atoi (argv[5]) : 2;
    const double start = argc > 6 ? std::atof (argv[6]) : 0.0, dur = argc > 7 ? std::atof (argv[7]) : 1.0e9;
    size_t a = (size_t) (start * sr), n = std::min (L.size() - a, (size_t) (dur * sr));

    phragmaster::Engine e;
    if (const char* v = std::getenv ("PM_DRIVEMAX")) e.voicing.driveMaxDb = (float) std::atof (v);
    if (const char* v = std::getenv ("PM_SPANS"))
    {
        std::string str (v); size_t p0 = 0;
        for (int m = 0; m < phragmaster::numSatModes; ++m) { e.voicing.modeSpanDb[m] = std::stof (str.substr (p0)); p0 = str.find (',', p0); if (p0 == std::string::npos) break; ++p0; }
    }
    if (const char* v = std::getenv ("PM_CURVE")) e.voicing.driveCurve = (float) std::atof (v);
    if (const char* v = std::getenv ("PM_MODEDB"))
    {
        std::string str (v); size_t p0 = 0;
        for (int m = 0; m < phragmaster::numSatModes; ++m) { e.voicing.modeDriveDb[m] = std::stof (str.substr (p0)); p0 = str.find (',', p0); if (p0 == std::string::npos) break; ++p0; }
    }
    if (const char* v = std::getenv ("PM_SUBTARGET")) e.voicing.subTargetDb = (float) std::atof (v);
    const bool linear = ! (std::getenv ("PM_MINPHASE") && std::atoi (std::getenv ("PM_MINPHASE")) == 1);
    e.setLinearPhase (linear);
    e.prepare (sr, 512);
    const int lat = e.getLatency();
    phragmaster::Settings s; s.character = (float) std::atof (argv[3]); s.lowFocus = (float) std::atof (argv[4]); s.crossover = xo; s.linearPhase = linear;
    if (const char* v = std::getenv ("PM_MODE")) s.satMode = std::atoi (v);
    auto envf = [] (const char* k, float d) { const char* v = std::getenv (k); return v ? (float) std::atof (v) : d; };
    s.lowDrive = envf ("PM_LOWDRIVE", 0); s.lowClip = envf ("PM_LOWCLIP", 0); s.balance = envf ("PM_BALANCE", 0);
    s.punch = envf ("PM_PUNCH", 0); s.tail = envf ("PM_TAIL", 0); s.lowSolo = envf ("PM_SOLO", 0) > 0.5f;
    const double bpm = envf ("PM_BPM", 0); s.hostPlaying = bpm > 0; s.hostBpm = bpm > 0 ? bpm : 120.0;

    std::vector<float> l (n + (size_t) lat, 0.0f), r (n + (size_t) lat, 0.0f);
    for (size_t i = 0; i < n; ++i) { l[i] = L[a + i]; r[i] = R[a + i]; }
    // Réglages appliqués d'emblée (pas de fondu d'entrée)
    for (size_t pos = 0; pos < l.size(); pos += 512)
    {
        s.hostPpq = (double) pos / sr * s.hostBpm / 60.0;
        e.process (l.data() + pos, r.data() + pos, (int) std::min<size_t> (512, l.size() - pos), s);
    }
    std::vector<float> ol (l.begin() + lat, l.end()), orr (r.begin() + lat, r.end());
    writeWav (argv[2], ol, orr, sr);
    std::printf ("ok latence %d, sub %.2f dB, harm %.1f dB, lowclip %.1f dB, kick %.3f w %.3f, corr %.2f\n", lat, e.getSubCutDb(), e.getHarmonicsDb(),
                 e.getLowClipDb(), e.getKickPhase(), e.getKickWidth(), e.getLowCorrelation());
    return 0;
}
