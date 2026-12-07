// Renders the procedural background to a PPM so it can be inspected without a GPU.
#include "../DeepFieldArt.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
    const char* path = argc > 1 ? argv[1] : "bg.ppm";
    const float scale = argc > 2 ? (float)std::atof(argv[2]) : 1.0f;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<deepfield::art::TwinkleStar> tw;
    const auto img = deepfield::art::renderBackground(scale, &tw);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%dx%d in %.0f ms, %zu twinkle stars\n", img.w, img.h, ms, tw.size());
    FILE* f = std::fopen(path, "wb");
    std::fprintf(f, "P6\n%d %d\n255\n", img.w, img.h);
    for (size_t i = 0; i < img.rgba.size(); i += 4) std::fwrite(&img.rgba[i], 1, 3, f);
    std::fclose(f);
    return 0;
}
