// Renders a short listening demo: the same phrase through two settings (dry + wet mixed like an FL slot at ~45%).
#include "../DeepFieldDSP.hpp"
#include <cstdio>
#include <string>
#include <vector>
using namespace deepfield;

static void phrase(int fs, double secs, std::vector<float>& L, std::vector<float>& R)
{
    const size_t n = (size_t)(secs * fs);
    L.assign(n, 0); R.assign(n, 0);
    // D minor pentatonic, soft bell-ish plucks
    const int notes[] = { 62, 65, 69, 72, 74, 72, 69, 67, 65, 62, 57, 62 };
    const double times[] = { 0.0, 0.55, 1.1, 1.65, 2.6, 3.3, 3.85, 4.4, 5.4, 6.1, 6.9, 7.6 };
    for (int k = 0; k < 12; ++k)
    {
        const double hz = 440.0 * std::pow(2.0, (notes[k] - 69) / 12.0);
        const size_t a = (size_t)(times[k] * fs);
        const double pan = 0.35 * std::sin(k * 1.3);
        for (size_t i = 0; i < (size_t)(1.6 * fs) && a + i < n; ++i)
        {
            const double t = (double)i / fs;
            const double env = (1 - std::exp(-t / 0.003)) * std::exp(-t / 0.45);
            double v = std::sin(6.2831853 * hz * t) + 0.35 * std::sin(6.2831853 * hz * 2.0 * t) * std::exp(-t / 0.2)
                     + 0.12 * std::sin(6.2831853 * hz * 3.01 * t) * std::exp(-t / 0.1);
            v *= 0.16 * env;
            L[a + i] += (float)(v * std::sqrt(0.5 * (1 - pan)));
            R[a + i] += (float)(v * std::sqrt(0.5 * (1 + pan)));
        }
    }
}

int main(int argc, char** argv)
{
    const int fs = 48000;
    const char* out = argc > 1 ? argv[1] : "demo.wav";
    struct Cfg { float d, m, s; double len; };
    const Cfg cfgs[] = { { 0.60f, 0.35f, 0.0f, 17.0 }, { 0.85f, 0.65f, 0.5f, 27.0 } };
    std::vector<float> L, R;
    for (const Cfg& c : cfgs)
    {
        std::vector<float> dl, dr; phrase(fs, c.len, dl, dr);
        Engine e; e.setSampleRate(fs); e.setParams(c.d, c.m, c.s); e.reset();
        std::vector<float> wl(dl.size()), wr(dl.size());
        for (size_t i = 0; i < dl.size(); i += 256)
        {
            const uint32_t n = (uint32_t)std::min<size_t>(256, dl.size() - i);
            e.process(&dl[i], &dr[i], &wl[i], &wr[i], n);
        }
        const size_t fade = (size_t)(3.0 * fs);
        for (size_t i = 0; i < dl.size(); ++i)
        {
            const float g = i + fade > dl.size() ? (float)(dl.size() - i) / fade : 1.0f;
            L.push_back((0.7f * dl[i] + 0.9f * wl[i]) * g);
            R.push_back((0.7f * dr[i] + 0.9f * wr[i]) * g);
        }
        for (int i = 0; i < fs / 2; ++i) { L.push_back(0); R.push_back(0); }
    }
    FILE* f = std::fopen(out, "wb");
    const uint32_t n = (uint32_t)L.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(fs); u32(fs * 4); u16(4); u16(16); std::fwrite("data", 1, 4, f); u32(bytes);
    float peak = 0; for (size_t i = 0; i < n; ++i) peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
    const float norm = 0.89f / peak;
    for (size_t i = 0; i < n; ++i) { int16_t a = (int16_t)(L[i] * norm * 32767), b = (int16_t)(R[i] * norm * 32767); std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f); }
    std::fclose(f);
    std::printf("wrote %s (%.1f s, peak normalised from %.3f)\n", out, n / (double)fs, peak);
}
