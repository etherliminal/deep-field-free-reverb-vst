// Offline tests for the Deep Field engine.  Build: see tests/run_tests.sh
#define DEEPFIELD_TEST 1
#include "../DeepFieldDSP.hpp"

#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace deepfield;

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int fs)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); return; }
    const uint32_t n = (uint32_t)L.size(), dataBytes = n * 2 * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + dataBytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(3); u16(2); u32(fs); u32(fs * 8); u16(8); u16(32);
    std::fwrite("data", 1, 4, f); u32(dataBytes);
    for (uint32_t i = 0; i < n; ++i) { std::fwrite(&L[i], 4, 1, f); std::fwrite(&R[i], 4, 1, f); }
    std::fclose(f);
}

struct Noise {
    uint32_t s = 12345;
    float white() { s = s * 1664525u + 1013904223u; return ((s >> 8) * (1.0f / 8388608.0f)) - 1.0f; }
    // Paul Kellet's economy pink filter
    float b0 = 0, b1 = 0, b2 = 0;
    float pink() { const float w = white(); b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f;
                   b2 = 0.57000f * b2 + w * 1.0526913f; return (b0 + b1 + b2 + w * 0.1848f) * 0.25f; }
};

static void run(Engine& e, std::vector<float>& inL, std::vector<float>& inR, std::vector<float>& outL, std::vector<float>& outR,
                uint32_t block = 256)
{
    outL.resize(inL.size()); outR.resize(inR.size());
    for (size_t i = 0; i < inL.size(); i += block)
    {
        const uint32_t n = (uint32_t)std::min<size_t>(block, inL.size() - i);
        e.process(&inL[i], &inR[i], &outL[i], &outR[i], n);
    }
}

// Schroeder backward integration -> T30-based RT60 estimate
static double measureRT60(const std::vector<float>& L, const std::vector<float>& R, int fs, double* edtOut = nullptr)
{
    const size_t n = L.size();
    std::vector<double> edc(n);
    double acc = 0;
    for (size_t i = n; i-- > 0;) { acc += (double)L[i] * L[i] + (double)R[i] * R[i]; edc[i] = acc; }
    const double e0 = edc[0];
    auto db = [&](size_t i) { return 10.0 * std::log10(edc[i] / e0 + 1e-30); };
    // linear regression between -5 dB and -35 dB
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int cnt = 0;
    for (size_t i = 0; i < n; i += 16)
    {
        const double d = db(i);
        if (d <= -5.0 && d >= -35.0) { const double t = (double)i / fs; sx += t; sy += d; sxx += t * t; sxy += t * d; ++cnt; }
    }
    if (edtOut) { size_t i = 0; while (i < n && db(i) > -10.0) ++i; *edtOut = 6.0 * (double)i / fs; }
    if (cnt < 10) return -1;
    const double slope = (cnt * sxy - sx * sy) / (cnt * sxx - sx * sx);
    return -60.0 / slope;
}

static float peakOf(const std::vector<float>& v, size_t a = 0, size_t b = (size_t)-1)
{
    float p = 0; b = std::min(b, v.size());
    for (size_t i = a; i < b; ++i) p = std::max(p, std::fabs(v[i]));
    return p;
}
static double rmsOf(const std::vector<float>& v, size_t a, size_t b)
{
    double s = 0; b = std::min(b, v.size());
    for (size_t i = a; i < b; ++i) s += (double)v[i] * v[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}
static double db(double x) { return 20.0 * std::log10(x + 1e-30); }
static bool allFinite(const std::vector<float>& v) { for (float x : v) if (!std::isfinite(x)) return false; return true; }

// ---- spectrum helpers (tone purity checks)
static void fftInPlace(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * 3.141592653589793 / (double)len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1.0);
            for (size_t j = 0; j < len / 2; ++j)
            {
                const std::complex<double> u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
struct Spectrum {
    std::vector<double> p; double binHz = 1;
    double band(double f0, double f1) const
    {
        double s = 0;
        for (size_t k = (size_t)std::max(0.0, std::floor(f0 / binHz)); k <= (size_t)std::ceil(f1 / binHz) && k < p.size(); ++k) s += p[k];
        return s;
    }
};
// Hann-windowed power spectrum of (L+R)/2 over [a, a+len), zero padded to 2^18 (0.18 Hz bins at 48 kHz)
static Spectrum spectrumOf(const std::vector<float>& L, const std::vector<float>& R, size_t a, size_t len, int fs)
{
    const size_t nfft = 1u << 18;
    std::vector<std::complex<double>> x(nfft);
    for (size_t i = 0; i < len && i < nfft; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * (double)i / (double)len);
        x[i] = w * 0.5 * ((double)L[a + i] + (double)R[a + i]);
    }
    fftInPlace(x);
    Spectrum s; s.binHz = (double)fs / nfft; s.p.resize(nfft / 2);
    for (size_t k = 0; k < nfft / 2; ++k) s.p[k] = std::norm(x[k]);
    return s;
}

static Settings cfg(float depth, float movement, float shimmer = 0.0f, float twinkle = 0.0f, float bloom = 0.4f)
{
    Settings s;
    s.depth = depth; s.movement = movement; s.shimmer = shimmer; s.twinkle = twinkle; s.bloom = bloom;
    return s;
}

static void sineBurst(int fs, double hz, double secs, double total, float amp, std::vector<float>& L, std::vector<float>& R)
{
    L.assign((size_t)(total * fs), 0.0f); R.assign(L.size(), 0.0f);
    const size_t n = (size_t)(secs * fs), fade = fs / 50;
    for (size_t i = 0; i < n && i < L.size(); ++i)
    {
        float g = amp;
        if (i < fade) g *= (float)i / fade;
        if (i + fade > n) g *= (float)(n - i) / fade;
        L[i] = R[i] = g * (float)std::sin(2.0 * 3.141592653589793 * hz * (double)i / fs);
    }
}

// A gentle ambient source: a few soft chord swells and a plucked melody, 48 kHz
static void makeMusic(int fs, double seconds, std::vector<float>& L, std::vector<float>& R)
{
    const size_t n = (size_t)(seconds * fs);
    L.assign(n, 0); R.assign(n, 0);
    struct Note { double t, dur, hz, amp, pan; bool pluck; };
    const double A = 220.0;
    auto st = [&](int semis) { return A * std::pow(2.0, semis / 12.0); };
    std::vector<Note> notes = {
        {0.0, 3.0, st(-9), 0.10, -0.3, false}, {0.0, 3.0, st(-5), 0.08, 0.3, false}, {0.0, 3.0, st(-2), 0.07, 0.0, false},
        {3.5, 0.6, st(7), 0.22, -0.4, true}, {4.1, 0.6, st(10), 0.20, 0.4, true}, {4.7, 0.6, st(14), 0.18, -0.1, true},
        {5.3, 1.2, st(12), 0.20, 0.2, true},
    };
    for (const Note& nt : notes)
    {
        const size_t a = (size_t)(nt.t * fs), len = (size_t)(nt.dur * fs);
        for (size_t i = 0; i < len && a + i < n; ++i)
        {
            const double t = (double)i / fs;
            double env;
            if (nt.pluck) env = (1 - std::exp(-t / 0.004)) * std::exp(-t / 0.25);
            else env = std::sin(3.14159265 * t / nt.dur);
            double v = 0;
            for (int h = 1; h <= 6; ++h) v += std::sin(6.2831853 * nt.hz * h * t) / (h * h);
            v *= env * nt.amp;
            L[a + i] += (float)(v * std::sqrt(0.5 * (1 - nt.pan)));
            R[a + i] += (float)(v * std::sqrt(0.5 * (1 + nt.pan)));
        }
    }
}

int main(int argc, char** argv)
{
    const std::string outDir = argc > 1 ? argv[1] : ".";
    const char* only = (argc > 2 && argv[2][0]) ? argv[2] : nullptr; // optional: run one section, e.g. "4"
    const int fs = 48000;
    int failures = 0;
    auto check = [&](bool ok, const char* what) { std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what); if (!ok) ++failures; };
    auto want = [&](const char* id) { return !only || std::strcmp(only, id) == 0; };

    // ---------------------------------------------------------------- 1. sustain level vs depth and bloom
    if (want("1"))
    {
        std::printf("1) sustained level (pink noise in, shimmer 0)\n");
        const float depths[4] = { 0.0f, 0.3f, 0.6f, 1.0f };
        double ref[4] = {};
        for (float bloom : { 0.0f, 0.4f, 1.0f })
            for (int di = 0; di < 4; ++di)
            {
                const float depth = depths[di];
                Engine e; e.setSampleRate(fs); e.setSettings(cfg(depth, 0.4f, 0.0f, 0.0f, bloom)); e.reset();
                const double t60 = depthToDecay(depth);
                const double secs = std::min(70.0, 0.6 * t60 + 6.0);
                Noise nz; std::vector<float> inL((size_t)(secs * fs)), inR(inL.size()), oL, oR;
                for (size_t i = 0; i < inL.size(); ++i) { inL[i] = 0.2f * nz.pink(); inR[i] = 0.2f * nz.pink(); }
                run(e, inL, inR, oL, oR);
                const size_t a = inL.size() - 3 * fs;
                const double inRms = rmsOf(inL, a, inL.size());
                const double outRms = std::sqrt(0.5 * (std::pow(rmsOf(oL, a, oL.size()), 2) + std::pow(rmsOf(oR, a, oR.size()), 2)));
                const double lvl = db(outRms / inRms);
                if (bloom == 0.0f) ref[di] = lvl;
                std::printf("   bloom %.1f depth %.1f  T60 %6.1fs  wet/in %+5.1f dB  (vs bloom 0: %+4.1f dB)\n",
                            bloom, depth, t60, lvl, lvl - ref[di]);
                if (bloom > 0.0f) check(std::fabs(lvl - ref[di]) < 2.5, "bloom keeps the sustained level within 2.5 dB");
            }
    }

    // ---------------------------------------------------------------- 2. decay accuracy
    if (want("2"))
    {
        std::printf("2) RT60 from impulse response (movement 0.4, shimmer 0)\n");
        for (float bloom : { 0.0f, 0.4f, 1.0f })
            for (float depth : { 0.0f, 0.25f, 0.5f, 0.75f })
            {
                Engine e; e.setSampleRate(fs); e.setSettings(cfg(depth, 0.4f, 0.0f, 0.0f, bloom)); e.reset();
                const double t60 = depthToDecay(depth);
                const size_t n = (size_t)(std::min(1.3 * t60 + 2.0, 60.0) * fs);
                std::vector<float> inL(n, 0), inR(n, 0), oL, oR; inL[0] = inR[0] = 1.0f;
                run(e, inL, inR, oL, oR);
                double edt = 0; const double rt = measureRT60(oL, oR, fs, &edt);
                // where the loudest 50 ms of the envelope sits: how slowly the tail swells in
                size_t best = 0; double bestE = 0;
                for (size_t i = 0; i + fs / 20 < std::min(n, (size_t)(6 * fs)); i += fs / 100)
                { const double e2 = rmsOf(oL, i, i + fs / 20) + rmsOf(oR, i, i + fs / 20); if (e2 > bestE) { bestE = e2; best = i; } }
                std::printf("   bloom %.1f depth %.2f  target %6.1fs  measured %6.1fs  (EDT %5.1fs)  loudest at %.2fs  peak %.3f\n",
                            bloom, depth, t60, rt, edt, (double)best / fs, peakOf(oL));
                check(rt > 0.75 * t60 && rt < 1.3 * t60, "RT60 within 25% of target");
                if (depth == 0.5f && bloom == 0.4f) writeWav(outDir + "/ir_depth50.wav", oL, oR, fs);
            }
    }

    // ---------------------------------------------------------------- 3. movement must not detune
    if (want("3"))
    {
        std::printf("3) movement keeps pitch: 440 Hz tone, share of tail energy within +-3 Hz (12 cents) of 440 Hz\n");
        for (float mv : { 0.0f, 0.4f, 1.0f })
        {
            Engine e; e.setSampleRate(fs); e.setSettings(cfg(0.7f, mv)); e.reset();
            std::vector<float> inL, inR, oL, oR; sineBurst(fs, 440.0, 2.5, 9.0, 0.2f, inL, inR);
            run(e, inL, inR, oL, oR);
            const Spectrum sp = spectrumOf(oL, oR, 4 * fs, 4 * fs, fs);
            const double inBand = sp.band(437, 443), wide = sp.band(380, 500);
            std::printf("   movement %.1f   %.1f%% within 12 cents\n", mv, 100.0 * inBand / wide);
            check(inBand / wide > 0.9, "no audible detune (> 90% of the 440 Hz energy stays within 12 cents)");
        }
    }

    // ---------------------------------------------------------------- 4. shimmer purity
    if (want("4"))
    {
        std::printf("4) shimmer purity: 440 Hz tone, shimmer 100%%, share of tail energy within 1.5%% of an octave of 440 Hz\n");
        for (int mode : { kShimmerUp, kShimmerDown, kShimmerBoth })
        {
            Settings s = cfg(0.7f, 0.4f, 1.0f); s.shimmerMode = mode;
            Engine e; e.setSampleRate(fs); e.setSettings(s); e.reset();
            std::vector<float> inL, inR, oL, oR; sineBurst(fs, 440.0, 2.5, 10.0, 0.2f, inL, inR);
            run(e, inL, inR, oL, oR);
            const Spectrum sp = spectrumOf(oL, oR, 5 * fs, 4 * fs, fs);
            const double total = sp.band(40, 16000);
            double oct = 0; char line[256] = {}; int pos = 0;
            for (int k = -3; k <= 4; ++k)
            {
                const double f = 440.0 * std::pow(2.0, k);
                if (f < 40 || f > 16000) continue;
                const double e2 = sp.band(f * 0.985, f * 1.015);
                oct += e2;
                pos += std::snprintf(line + pos, sizeof(line) - (size_t)pos, " %g:%+.0f", f, 10 * std::log10(e2 / total + 1e-30));
            }
            std::printf("   %-5s %.1f%% on octaves   (dB re total:%s)\n", mode == kShimmerUp ? "up" : mode == kShimmerDown ? "down" : "both",
                        100.0 * oct / total, line);
            check(oct / total > 0.85, "> 85% of the tail sits exactly on octaves (no inharmonic junk)");
            writeWav(outDir + "/shimmer_tone_" + std::to_string(mode) + ".wav", oL, oR, fs);
        }
    }

    // ---------------------------------------------------------------- 5. twinkle intervals
    if (want("5"))
    {
        std::printf("5) twinkle modes: 500 Hz tone, energy at the mode's interval vs octave mode\n");
        auto twinkleRun = [&](int mode) {
            Settings s = cfg(0.5f, 0.0f, 0.0f, 1.0f, 0.0f); s.twinkleMode = mode; s.twEchoes = 0.0f;
            Engine e; e.setSampleRate(fs); e.setSettings(s); e.reset();
            std::vector<float> inL, inR, oL, oR; sineBurst(fs, 500.0, 9.0, 9.0, 0.2f, inL, inR);
            run(e, inL, inR, oL, oR);
            return spectrumOf(oL, oR, 4 * fs, 5 * fs, fs);
        };
        const Spectrum octs = twinkleRun(kTwinkleOctaves);
        const char* names[] = { "octaves", "fifths", "fourths", "thirds" };
        const int semis[] = { 12, 7, 5, 4 };
        for (int mode = 1; mode < 4; ++mode)
        {
            const Spectrum sp = twinkleRun(mode);
            const double f = 500.0 * std::pow(2.0, semis[mode] / 12.0);
            const double a = sp.band(f * 0.99, f * 1.01), b = octs.band(f * 0.99, f * 1.01);
            const double g = sp.band(f * 2 * 0.99, f * 2 * 1.01), h = octs.band(f * 2 * 0.99, f * 2 * 1.01);
            std::printf("   %-8s %6.1f Hz: %+5.1f dB vs octave mode   %6.1f Hz: %+5.1f dB\n", names[mode], f, 10 * std::log10(a / b),
                        2 * f, 10 * std::log10(g / h));
            check(a > 10.0 * b, "the mode's interval is present (> 10 dB above octave mode)");
        }
    }

    // ---------------------------------------------------------------- 6. freeze
    if (want("6"))
    {
        std::printf("6) freeze: noise 0-20 s, freeze on at 6 s (input keeps playing), off at 60 s; depth 0.3\n");
        // Movement 0: since v1.3 Movement makes the tail swell and wander on purpose (frozen or not), which would hide
        // what this measures
        Settings s = cfg(0.3f, 0.0f, 0.4f, 0.5f);
        Engine e; e.setSampleRate(fs); e.setSettings(s); e.reset();
        Noise nz; const size_t total = 90 * (size_t)fs, block = 256;
        std::vector<float> inL(total, 0), inR(total, 0), oL(total), oR(total);
        for (size_t i = 0; i < 20 * (size_t)fs; ++i) { inL[i] = 0.3f * nz.pink(); inR[i] = 0.3f * nz.pink(); }
        for (size_t i = 0; i < total; i += block)
        {
            s.freeze = i >= 6 * (size_t)fs && i < 60 * (size_t)fs;
            e.setSettings(s);
            e.process(&inL[i], &inR[i], &oL[i], &oR[i], (uint32_t)std::min(block, total - i));
        }
        // both channels
        auto rms2 = [&](size_t a, size_t b) { return std::sqrt(0.5 * (std::pow(rmsOf(oL, a, b), 2) + std::pow(rmsOf(oR, a, b), 2))); };
        const double r8 = rms2(8 * fs, 12 * fs), r25 = rms2(25 * fs, 29 * fs), r55 = rms2(55 * fs, 59 * fs);
        const double r75 = rms2(75 * fs, 79 * fs);
        std::printf("   rms 8-12 s %.4f   25-29 s %.4f   55-59 s %.4f   75-79 s (released) %.5f\n", r8, r25, r55, r75);
        check(std::fabs(db(r55 / r8)) < 2.0, "frozen tail holds its level (within 2 dB over 45 s)");
        check(std::fabs(db(r25 / r8)) < 1.5, "input arriving while frozen is ignored");
        check(db(r75 / r55) < -40.0, "tail decays again after release");
        check(allFinite(oL) && allFinite(oR), "finite");
        writeWav(outDir + "/freeze.wav", oL, oR, fs);
    }

    // ---------------------------------------------------------------- 7. stress at maximum everything
    if (want("7"))
    {
        std::printf("7) stress: every knob at max, shimmer up+down, echoes max; loud pink noise 40 s then 50 s silence\n");
        Settings s = cfg(1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        s.shimmerMode = kShimmerBoth; s.twReverb = 1.0f; s.twEchoes = 1.0f; s.twDelay = 0.2f; s.twCutoff = 1.0f; s.twinkleMode = kTwinkleFifths;
        Engine e; e.setSampleRate(fs); e.setSettings(s); e.reset();
        Noise nz; const size_t on = 40 * fs, total = 90 * fs;
        std::vector<float> inL(total, 0), inR(total, 0), oL, oR;
        for (size_t i = 0; i < on; ++i) { inL[i] = 1.4f * nz.pink(); inR[i] = 1.4f * nz.pink(); }
        std::printf("   input rms %.3f peak %.3f\n", rmsOf(inL, 0, on), peakOf(inL, 0, on));
        run(e, inL, inR, oL, oR);
        check(allFinite(oL) && allFinite(oR), "output finite");
        for (int t = 5; t <= 90; t += 5)
            std::printf("   t=%2ds  rms %.3f  peak %.3f\n", t, rmsOf(oL, (t - 5) * fs, t * fs), peakOf(oL, (t - 5) * fs, t * fs));
        const double r35 = rmsOf(oL, 30 * fs, 40 * fs), r20 = rmsOf(oL, 15 * fs, 25 * fs);
        check(r35 < 1.6 * r20, "no runaway build-up while input is held (rms 30-40 s < 1.6x rms 15-25 s)");
        check(rmsOf(oL, 85 * fs, 90 * fs) < rmsOf(oL, 40 * fs, 45 * fs), "tail decays after the input stops");
        check(peakOf(oL) <= 1.2f && peakOf(oR) <= 1.2f, "peak bounded by the safety clipper");
    }

    // ---------------------------------------------------------------- 8. music demos
    if (want("8"))
    {
        std::printf("8) music source through several settings -> WAV demos\n");
        std::vector<float> mL, mR;
        makeMusic(fs, 26.0, mL, mR);
        writeWav(outDir + "/demo_dry.wav", mL, mR, fs);
        struct Demo { const char* name; Settings s; };
        std::vector<Demo> demos;
        demos.push_back({ "default", Settings() });
        demos.push_back({ "deepest", cfg(1.0f, 0.4f, 0.0f, 0.0f, 0.6f) });
        demos.push_back({ "bloom0", cfg(0.6f, 0.4f, 0.0f, 0.0f, 0.0f) });
        demos.push_back({ "bloom100", cfg(0.6f, 0.4f, 0.0f, 0.0f, 1.0f) });
        demos.push_back({ "movement0", cfg(0.6f, 0.0f) });
        demos.push_back({ "movement100", cfg(0.6f, 1.0f) });
        for (int m = 0; m < 3; ++m)
        {
            Settings s = cfg(0.7f, 0.4f, 0.6f); s.shimmerMode = m;
            demos.push_back({ m == 0 ? "shimmer_up" : m == 1 ? "shimmer_down" : "shimmer_both", s });
            s.shimmer = 1.0f;
            demos.push_back({ m == 0 ? "shimmer_up_max" : m == 1 ? "shimmer_down_max" : "shimmer_both_max", s });
        }
        for (int m = 0; m < 4; ++m)
        {
            Settings s = cfg(0.7f, 0.4f, 0.0f, 0.7f); s.twinkleMode = m; s.twEchoes = 0.45f;
            demos.push_back({ m == 0 ? "twinkle_oct" : m == 1 ? "twinkle_5th" : m == 2 ? "twinkle_4th" : "twinkle_3rd", s });
        }
        { Settings s = cfg(0.8f, 0.5f, 0.0f, 1.0f); s.twReverb = 1.0f; s.twEchoes = 0.8f; demos.push_back({ "twinkle_max", s }); }
        for (const Demo& d : demos)
        {
            Engine e; e.setSampleRate(fs); e.setSettings(d.s); e.reset();
            std::vector<float> oL, oR; run(e, mL, mR, oL, oR);
            std::printf("   %-17s peak %.3f  rms(0-8s) %.4f  rms(18-26s) %.4f\n", d.name, std::max(peakOf(oL), peakOf(oR)),
                        rmsOf(oL, 0, 8 * fs), rmsOf(oL, 18 * fs, 26 * fs));
            check(allFinite(oL) && allFinite(oR), "finite");
            writeWav(outDir + "/demo_" + d.name + ".wav", oL, oR, fs);
        }
    }

    // ---------------------------------------------------------------- 9. other sample rates
    if (want("9"))
    {
        std::printf("9) sample rates (shimmer both + twinkle + echoes on)\n");
        for (int sr : { 44100, 88200, 96000, 192000 })
        {
            Settings s = cfg(0.25f, 0.5f, 0.3f, 0.5f); s.shimmerMode = kShimmerBoth;
            Engine e; e.setSampleRate(sr); e.setSettings(s); e.reset();
            const double t60 = depthToDecay(0.25f);
            std::vector<float> inL((size_t)(1.3 * t60 * sr + 2 * sr), 0), inR(inL.size(), 0), oL, oR; inL[0] = inR[0] = 1.0f;
            run(e, inL, inR, oL, oR, 512);
            const double rt = measureRT60(oL, oR, sr);
            std::printf("   %6d Hz  target %.1fs  measured %.1fs  peak %.3f\n", sr, t60, rt, peakOf(oL));
            check(allFinite(oL) && rt > 0.6 * t60 && rt < 1.4 * t60, "finite, RT60 plausible");
        }
    }

    // ---------------------------------------------------------------- 10. automation jumps / odd block sizes
    if (want("10"))
    {
        std::printf("10) random settings every 50 ms (modes, freeze included), random block sizes\n");
        Engine e; e.setSampleRate(fs); e.reset();
        Noise nz; Rng r(7);
        const size_t n = 40 * fs; std::vector<float> oL(n), oR(n);
        size_t i = 0, nextJump = 0; float maxStep = 0, prevL = 0;
        std::vector<float> inL(4096), inR(4096);
        while (i < n)
        {
            if (i >= nextJump)
            {
                Settings s;
                s.depth = r.uniform(); s.movement = r.uniform(); s.shimmer = r.uniform(); s.twinkle = r.uniform(); s.bloom = r.uniform();
                s.twReverb = r.uniform(); s.twDelay = r.uniform(); s.twEchoes = r.uniform(); s.twCutoff = r.uniform();
                s.shimmerMode = (int)(r.next() % 3); s.twinkleMode = (int)(r.next() % 4); s.freeze = (r.next() % 5) == 0;
                e.setSettings(s);
                nextJump += fs / 20;
            }
            const uint32_t blk = std::min<uint32_t>(1 + r.next() % 1500, (uint32_t)(n - i));
            for (uint32_t k = 0; k < blk; ++k) { inL[k] = 0.3f * nz.pink(); inR[k] = 0.3f * nz.pink(); }
            e.process(inL.data(), inR.data(), &oL[i], &oR[i], blk);
            for (uint32_t k = 0; k < blk; ++k) { maxStep = std::max(maxStep, std::fabs(oL[i + k] - prevL)); prevL = oL[i + k]; }
            i += blk;
        }
        std::printf("   peak %.3f  max sample-to-sample step %.3f\n", peakOf(oL), maxStep);
        check(allFinite(oL) && allFinite(oR), "finite under automation");
    }

    // ---------------------------------------------------------------- 11. CPU
    if (want("11"))
    {
        std::printf("11) CPU benchmark (60 s of stereo audio at 48 kHz, 128-sample blocks)\n");
        struct B { const char* name; Settings s; };
        Settings all = cfg(0.7f, 0.6f, 0.5f, 1.0f, 0.6f); all.shimmerMode = kShimmerBoth; all.twEchoes = 0.6f;
        for (const B& b : { B{ "defaults", Settings() }, B{ "everything on", all } })
        {
            Engine e; e.setSampleRate(fs); e.setSettings(b.s); e.reset();
            Noise nz; const size_t n = 60 * fs;
            std::vector<float> inL(n), inR(n), oL, oR;
            for (size_t i = 0; i < n; ++i) { inL[i] = 0.2f * nz.pink(); inR[i] = 0.2f * nz.pink(); }
            const auto t0 = std::chrono::steady_clock::now();
            run(e, inL, inR, oL, oR, 128);
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("   %-14s %.2f s for 60 s of audio  ->  %.2f%% of one core\n", b.name, secs, 100.0 * secs / 60.0);
        }
    }

    // ---------------------------------------------------------------- 12. moving Bloom must not bend pitch
    if (want("12"))
    {
        // Bloom sets the pre-delay (20..300 ms). Gliding that delay while sound plays would act like a tape-speed change
        // and bend the reverb's pitch by semitones; the engine must change it without any pitch glide.
        std::printf("12) Bloom swept 0 -> 80 -> 0 %% in 1 s moves while a 440 Hz tone plays: tone energy bent more than "
                    "20 Hz (0.8 semitone) away\n");
        Settings s = cfg(0.5f, 0.0f, 0.0f, 0.0f, 0.0f);
        Engine e; e.setSampleRate(fs); e.setSettings(s); e.reset();
        std::vector<float> inL, inR, oL, oR; sineBurst(fs, 440.0, 9.0, 9.0, 0.2f, inL, inR);
        oL.resize(inL.size()); oR.resize(inR.size());
        const uint32_t block = 256;
        for (size_t i = 0; i < inL.size(); i += block)
        {
            const double t = (double)i / fs;
            float b = 0.0f;
            if (t >= 2.0 && t < 3.0) b = 0.8f * (float)(t - 2.0);
            else if (t >= 3.0 && t < 4.5) b = 0.8f;
            else if (t >= 4.5 && t < 5.5) b = 0.8f * (float)(5.5 - t);
            s.bloom = b; e.setSettings(s);
            const uint32_t n = (uint32_t)std::min<size_t>(block, inL.size() - i);
            e.process(&inL[i], &inR[i], &oL[i], &oR[i], n);
        }
        const Spectrum sp = spectrumOf(oL, oR, 2 * fs, 6 * fs, fs);
        const double wide = sp.band(250, 650), near = sp.band(420, 460), tight = sp.band(437, 443);
        std::printf("   %.2f%% bent away (%.1f%% within 12 cents)\n", 100.0 * (1.0 - near / wide), 100.0 * tight / wide);
        check(1.0 - near / wide < 0.02, "< 2% of the tone bent more than 0.8 semitone while Bloom moves");
        writeWav(outDir + "/bloom_sweep_tone.wav", oL, oR, fs);
    }

    // ---------------------------------------------------------------- 13. Movement must be clearly audible at 100 %
    if (want("13"))
    {
        // v1.3: "Movement doesn't really do anything". Measure how much the tail's low, mid and high bands swing in level
        // and in left/right balance (200 ms windows) while pink noise plays, and that the average level holds.
        std::printf("13) movement: band level and L/R balance swings over 25 s of a sustained tail (pink noise in)\n");
        double lvl0 = 0;
        for (float mv : { 0.0f, 0.4f, 1.0f })
        {
            Engine e; e.setSampleRate(fs); e.setSettings(cfg(0.6f, mv)); e.reset();
            Noise nz; const size_t n = 45 * (size_t)fs;
            std::vector<float> inL(n), inR(n), oL, oR;
            for (size_t i = 0; i < n; ++i) { inL[i] = 0.2f * nz.pink(); inR[i] = 0.2f * nz.pink(); }
            run(e, inL, inR, oL, oR);
            // band split with the engine's own filters: low < 250 Hz, mid 700 Hz-1.8 kHz, high > 3.5 kHz
            Biquad lo[2], m1[2], m2[2], hi[2];
            for (int c = 0; c < 2; ++c)
            {
                lo[c].setLowpass(fs, 250.0, 0.707); hi[c].setHighpass(fs, 3500.0, 0.707);
                m1[c].setHighpass(fs, 700.0, 0.707); m2[c].setLowpass(fs, 1800.0, 0.707);
            }
            const size_t win = fs / 5, a = 20 * (size_t)fs;
            std::vector<double> lev[3][2];
            double acc[3][2] = {}, total = 0;
            for (size_t i = 0; i < n; ++i)
            {
                const float x[2] = { oL[i], oR[i] };
                for (int c = 0; c < 2; ++c)
                {
                    const float b0 = lo[c].process(x[c]), b1 = m2[c].process(m1[c].process(x[c])), b2 = hi[c].process(x[c]);
                    if (i < a) continue;
                    acc[0][c] += (double)b0 * b0; acc[1][c] += (double)b1 * b1; acc[2][c] += (double)b2 * b2;
                    total += (double)x[c] * x[c];
                }
                if (i >= a && (i - a + 1) % win == 0)
                    for (int b = 0; b < 3; ++b)
                        for (int c = 0; c < 2; ++c) { lev[b][c].push_back(10.0 * std::log10(acc[b][c] / win + 1e-30)); acc[b][c] = 0; }
            }
            auto range = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() * 95 / 100] - v[v.size() * 5 / 100]; };
            double levSwing = 0, balSwing = 0;
            for (int b = 0; b < 3; ++b)
            {
                std::vector<double> bal(lev[b][0].size());
                for (size_t k = 0; k < bal.size(); ++k) bal[k] = lev[b][0][k] - lev[b][1][k];
                levSwing += (range(lev[b][0]) + range(lev[b][1])) / 6.0;
                balSwing += range(bal) / 3.0;
            }
            const double lvl = 10.0 * std::log10(total / (2.0 * (double)(n - a)));
            if (mv == 0.0f) lvl0 = lvl;
            std::printf("   movement %.1f   band level swing %4.1f dB   L/R balance swing %4.1f dB   level %+4.1f dB vs movement 0\n",
                        mv, levSwing, balSwing, lvl - lvl0);
            if (mv == 1.0f)
            {
                check(levSwing > 7.0, "at 100 % the bands swing by more than 7 dB");
                check(balSwing > 8.0, "at 100 % the bands wander: L/R balance swings by more than 8 dB");
                check(std::fabs(lvl - lvl0) < 1.5, "average level within 1.5 dB of movement 0");
            }
            if (mv == 0.0f) check(levSwing < 3.0 && balSwing < 3.5, "at 0 the tail is steady");
            writeWav(outDir + "/movement_noise_" + std::to_string((int)(mv * 100)) + ".wav", oL, oR, fs);
        }
    }

    // ---------------------------------------------------------------- 14. Bloom must swell for seconds at 100 %
    if (want("14"))
    {
        // v1.3: "Bloom doesn't really do anything". A short pluck in; where is the tail loudest, and how long does it take
        // to get within 3 dB of that? (v1.2.1 at depth 0.5: loudest at 0.19 s / 0.66 s / 1.16 s for bloom 0 / 0.4 / 1.)
        std::printf("14) bloom swell: 30 ms pluck in, depth 0.5 (13 s); time of the loudest 100 ms and of the -3 dB point\n");
        for (float bloom : { 0.0f, 0.2f, 0.4f, 0.7f, 1.0f })
        {
            Engine e; e.setSampleRate(fs); e.setSettings(cfg(0.5f, 0.0f, 0.0f, 0.0f, bloom)); e.reset();
            std::vector<float> inL, inR, oL, oR; sineBurst(fs, 330.0, 0.03, 16.0, 0.5f, inL, inR);
            run(e, inL, inR, oL, oR);
            const size_t w = fs / 10;
            std::vector<double> r;
            for (size_t i = 0; i + w <= oL.size(); i += fs / 50) r.push_back(rmsOf(oL, i, i + w) + rmsOf(oR, i, i + w));
            size_t best = 0;
            for (size_t k = 0; k < r.size(); ++k) if (r[k] > r[best]) best = k;
            size_t near3 = 0;
            while (near3 < best && r[near3] < r[best] * 0.708) ++near3;
            const double tBest = best * 0.02, t3 = near3 * 0.02;
            std::printf("   bloom %.1f  loudest at %5.2f s   within 3 dB from %5.2f s   peak %.4f\n", bloom, tBest, t3, peakOf(oL));
            if (bloom == 0.0f) check(tBest < 0.4, "bloom 0: loudest within 0.4 s");
            if (bloom == 0.4f) check(tBest > 0.5 && tBest < 2.0, "bloom 40 %: loudest between 0.5 and 2 s");
            if (bloom == 1.0f) check(tBest > 3.0 && t3 > 2.0, "bloom 100 %: swells for seconds (loudest after 3 s)");
            check(allFinite(oL) && allFinite(oR), "finite");
            writeWav(outDir + "/bloom_pluck_" + std::to_string((int)(bloom * 100)) + ".wav", oL, oR, fs);
        }
    }

    // ---------------------------------------------------------------- 15. Twinkle ADSR
    if (want("15"))
    {
        std::printf("15) twinkle envelope: one glint on a steady 1 kHz tail, A 200 ms D 300 ms S 50 %% (hold 100 ms) R 600 ms\n");
        Twinkle tw; tw.init(fs);
        tw.setEcho(0.3f * fs, 0.0f, 0.0f, true);
        Rng rng(1);
        const size_t n = 2 * (size_t)fs;
        std::vector<float> L(n), R(n);
        // let the tail fill the buffer, then start one glint at ratio 1 (reads the tail as it is)
        float norm = 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (i == fs / 2) norm = tw.testSpawn(0.2f, 0.3f, 0.1f, 0.5f, 0.6f);
            float l, r;
            tw.process(0.5f * (float)std::sin(2.0 * 3.141592653589793 * 1000.0 * (double)i / fs), 0.0f, rng, l, r);
            L[i] = l; R[i] = r;
        }
        // envelope = rms in 10 ms windows relative to a full-level glint (0.5 amplitude sine * gain * norm * cos(pi/4))
        const double full = 0.5 / std::sqrt(2.0) * norm * std::cos(3.14159265 / 4.0);
        auto envAt = [&](double t) { const size_t a = (size_t)((0.5 + t) * fs); return rmsOf(L, a - fs / 200, a + fs / 200) / full; };
        const double e0 = envAt(0.0), eA = envAt(0.2), eAD = envAt(0.5), eH = envAt(0.55), eR = envAt(0.9), eEnd = envAt(1.25);
        size_t pk = 0; for (size_t i = fs / 2; i < fs; ++i) if (std::fabs(L[i]) > std::fabs(L[pk])) pk = i;
        std::printf("   start %.2f  attack end %.2f  decay end %.2f  hold %.2f  mid-release %.3f  after %.4f   peak at %.3f s\n",
                    e0, eA, eAD, eH, eR, eEnd, (double)pk / fs - 0.5);
        check(e0 < 0.05 && eA > 0.9 && eA < 1.1, "attack rises from 0 to full in 200 ms");
        check(std::fabs(eAD - 0.5) < 0.06 && std::fabs(eH - 0.5) < 0.06, "decays to the 50 % sustain and holds it");
        check(eR > 0.03 && eR < 0.1, "release is exponential (mid-release ~0.06)");
        check(eEnd < 0.005, "silent after the release");

        // very long envelope on a glint two octaves up: squeezed to fit the buffer, ends cleanly
        Twinkle t2; t2.init(fs); t2.setEcho(0.3f * fs, 0.0f, 0.0f, true);
        for (size_t i = 0; i < 9 * (size_t)fs; ++i)
        {
            if (i == fs / 2) t2.testSpawn(2.0f, 4.0f, 0.2f, 0.8f, 6.0f, 4.0f);
            float l, r; t2.process(0.3f * (float)std::sin(0.05 * (double)i), 0.0f, rng, l, r);
            if (!std::isfinite(l)) { check(false, "finite"); break; }
        }
        check(t2.activeGrains() == 0, "a 12 s envelope two octaves up is squeezed into the 8 s buffer and ends");

        // in the engine: long soft glints and short pings stay at a similar level to the default
        const char* names[3] = { "default", "slow swells", "short pings" };
        double ref = 0;
        for (int v = 0; v < 3; ++v)
        {
            Settings s = cfg(0.6f, 0.0f, 0.0f, 0.8f, 0.0f); s.twEchoes = 0.0f; s.twReverb = 0.0f;
            if (v == 1) { s.twAttack = 0.85f; s.twDecay = 0.8f; s.twSustain = 0.7f; s.twRelease = 0.85f; }
            if (v == 2) { s.twAttack = 0.0f; s.twDecay = 0.15f; s.twSustain = 0.0f; s.twRelease = 0.2f; }
            Engine e; e.setSampleRate(fs); e.setSettings(s); e.reset();
            std::vector<float> inL, inR, oL, oR; sineBurst(fs, 500.0, 12.0, 12.0, 0.2f, inL, inR);
            run(e, inL, inR, oL, oR);
            Settings s0 = s; s0.twinkle = 0.0f;
            Engine e0; e0.setSampleRate(fs); e0.setSettings(s0); e0.reset();
            std::vector<float> pL, pR; run(e0, inL, inR, pL, pR);
            for (size_t i = 0; i < oL.size(); ++i) { pL[i] = oL[i] - pL[i]; pR[i] = oR[i] - pR[i]; } // glints only
            const double lv = db(rmsOf(pL, 4 * fs, 12 * fs) + rmsOf(pR, 4 * fs, 12 * fs));
            if (v == 0) ref = lv;
            std::printf("   %-12s glint layer %+5.1f dB vs default\n", names[v], lv - ref);
            if (v > 0) check(std::fabs(lv - ref) < 6.0, "glint layer level within 6 dB of the default envelope");
            writeWav(outDir + "/twinkle_env_" + std::to_string(v) + ".wav", oL, oR, fs);
        }
    }

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
