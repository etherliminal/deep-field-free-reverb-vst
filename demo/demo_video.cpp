// Deep Field demo video: one timeline drives both halves of the video.
//
//  * The soundtrack is rendered through the real engine (DeepFieldDSP.hpp): one fresh engine per section, so every
//    effect starts from a clean reverb, with crossfades between sections.
//  * frames.tsv / captions.tsv describe every video frame (knob values, camera, cursor, captions, reverb glow). The dev
//    build of the plugin UI renders them offscreen (DEEPFIELD_DEMO=<outdir>, see make_video.sh).
//
//   g++ -std=c++17 -O2 -march=x86-64-v2 -ffast-math -fno-finite-math-only -o demo_video demo/demo_video.cpp
//   ./demo_video <sample: 48 kHz stereo float WAV> <outdir>

#include "../DeepFieldDSP.hpp"
#include "../DeepFieldArt.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace art = deepfield::art;

constexpr int kFs = 48000;
constexpr int kFps = 30;
constexpr int kBlock = kFs / kFps; // one video frame of audio
constexpr double kOutW = 1920.0, kOutH = 1080.0;
constexpr double kPi = 3.14159265358979323846;

// host parameter order and units (DeepFieldPlugin.hpp): 0..100 %, modes 0..n-1, freeze 0/1
enum { pDepth, pMovement, pShimmer, pTwinkle, pBloom, pFreeze, pShimMode, pTwReverb, pTwDelay, pTwEchoes, pTwCutoff,
       pTwMode, kNumP };

double clamp01(double x) { return x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x); }
double ease(double x) { x = clamp01(x); return x * x * (3.0 - 2.0 * x); }
double easeCam(double x) { x = clamp01(x); return x * x * x * (x * (x * 6.0 - 15.0) + 10.0); }

// ------------------------------------------------------------------------------------------------ automation

struct Track {
    double initial = 0.0;
    struct Ramp { double t0, t1, v; };
    std::vector<Ramp> ramps; // added in time order

    void to(double t0, double t1, double v) { ramps.push_back({ t0, t1, v }); }
    void step(double t, double v) { ramps.push_back({ t, t, v }); }
    double at(double t) const
    {
        double v = initial;
        for (const Ramp& r : ramps)
        {
            if (t < r.t0) break;
            if (t >= r.t1) { v = r.v; continue; }
            return v + (r.v - v) * ease((t - r.t0) / (r.t1 - r.t0));
        }
        return v;
    }
};

// ------------------------------------------------------------------------------------------------ camera

// centre in UI units, zoom in output pixels per UI unit, and a soft spotlight on (fx, fy) with radius spotR (UI units)
struct View { double cx, cy, z, fx = 500, fy = 300, spot = 0, spotR = 120; };

View clampView(View v)
{
    const double vw = kOutW / v.z, vh = kOutH / v.z;
    v.cx = vw >= art::kW ? art::kW * 0.5 : std::min(std::max(v.cx, vw * 0.5), art::kW - vw * 0.5);
    v.cy = vh >= art::kH ? art::kH * 0.5 : std::min(std::max(v.cy, vh * 0.5), art::kH - vh * 0.5);
    return v;
}

// van Wijk & Nuij "smooth and efficient zooming and panning" (the d3-interpolate-zoom formulation): far moves pull
// back, travel, and push in again; near moves are close to a straight pan.
View zoomPath(View a, View b, double s)
{
    const double rho = 1.3, rho2 = rho * rho, rho4 = rho2 * rho2;
    const double w0 = kOutW / a.z, w1 = kOutW / b.z;
    const double dx = b.cx - a.cx, dy = b.cy - a.cy, d2 = dx * dx + dy * dy;
    View out = a;
    out.fx = a.fx + (b.fx - a.fx) * s;
    out.fy = a.fy + (b.fy - a.fy) * s;
    out.spot = a.spot + (b.spot - a.spot) * s;
    out.spotR = a.spotR + (b.spotR - a.spotR) * s;
    if (d2 < 1e-9)
    {
        const double S = std::log(w1 / w0) / rho;
        out.z = kOutW / (w0 * std::exp(rho * s * S));
        return out;
    }
    const double d1 = std::sqrt(d2);
    const double b0 = (w1 * w1 - w0 * w0 + rho4 * d2) / (2.0 * w0 * rho2 * d1);
    const double b1 = (w1 * w1 - w0 * w0 - rho4 * d2) / (2.0 * w1 * rho2 * d1);
    const double r0 = std::log(std::sqrt(b0 * b0 + 1.0) - b0);
    const double r1 = std::log(std::sqrt(b1 * b1 + 1.0) - b1);
    const double S = (r1 - r0) / rho;
    const double ss = s * S;
    const double u = w0 / (rho2 * d1) * (std::cosh(r0) * std::tanh(rho * ss + r0) - std::sinh(r0));
    const double w = w0 * std::cosh(r0) / std::cosh(rho * ss + r0);
    out.cx = a.cx + u * dx;
    out.cy = a.cy + u * dy;
    out.z = kOutW / w;
    return out;
}

struct Camera {
    View start {};
    struct Move { double t0, t1; View to; };
    std::vector<Move> moves; // in time order

    void move(double t0, double t1, View to) { moves.push_back({ t0, t1, to }); }
    View at(double t) const
    {
        View v = start;
        for (const Move& m : moves)
        {
            if (t < m.t0) break;
            if (t >= m.t1) { v = m.to; continue; }
            return clampView(zoomPath(clampView(v), clampView(m.to), easeCam((t - m.t0) / (m.t1 - m.t0))));
        }
        return clampView(v);
    }
};

// ------------------------------------------------------------------------------------------------ cursor

struct CurKey { double t, x, y, a; bool down; };
struct CurState { double x, y, a; bool down; };

struct Cursor {
    std::vector<CurKey> keys; // in time order

    void add(double t, double x, double y, double a, bool down) { keys.push_back({ t, x, y, a, down }); }
    CurState at(double t) const
    {
        if (keys.empty() || t < keys.front().t) return { 0, 0, 0, false };
        for (size_t i = 0; i + 1 < keys.size(); ++i)
        {
            const CurKey& k0 = keys[i];
            const CurKey& k1 = keys[i + 1];
            if (t >= k0.t && t < k1.t)
            {
                const double u = (t - k0.t) / (k1.t - k0.t), e = ease(u);
                return { k0.x + (k1.x - k0.x) * e, k0.y + (k1.y - k0.y) * e, k0.a + (k1.a - k0.a) * u, k0.down };
            }
        }
        const CurKey& k = keys.back();
        return { k.x, k.y, k.a, k.down };
    }
};

// ------------------------------------------------------------------------------------------------ captions / audio

struct Caption {
    double t0, t1;      // start of fade-in, end of fade-out
    const char* style;  // center | lower | line
    const char* align;  // left | right | center
    int r, g, b;        // accent
    std::string title, sub;
};

struct Section {
    const char* name;
    double t0, t1;              // engine runs t0..t1; t1 is the end of the fade-out
    double fadeOut;
    bool wet;
    std::vector<double> plays;  // sample start times
    double gDry, gWet;
};

struct Timeline {
    Track p[kNumP];
    Track dim, black;
    Camera cam;
    Cursor cur;
    std::vector<Caption> caps;
    std::vector<Section> sections;
    double end = 0.0;

    // drag a knob like a user would: grab it, move up/down, let go
    void drag(int param, double kx, double ky, double R, double t0, double t1, double v1)
    {
        const double v0 = p[param].at(t0);
        p[param].to(t0, t1, v1);
        const double gx = kx + 0.62 * R, gy = ky + 0.50 * R; // lower right of the knob, clear of the readout
        const double travel = std::max(-110.0, std::min(110.0, (v1 - v0) * 1.15)) * (R < 30.0 ? 0.6 : 1.0);
        const double ax = gx + 64.0, ay = gy + 70.0;
        cur.add(t0 - 0.95, ax, ay, 0, false);
        cur.add(t0 - 0.70, ax - 12.0, ay - 14.0, 1, false);
        cur.add(t0 - 0.16, gx, gy, 1, false);
        cur.add(t0 - 0.06, gx, gy, 1, true);
        cur.add(t0, gx, gy, 1, true);
        cur.add(t1, gx, gy - travel, 1, true);
        cur.add(t1 + 0.10, gx, gy - travel, 1, false);
        cur.add(t1 + 0.45, gx, gy - travel, 1, false);
        cur.add(t1 + 0.95, gx + 34.0, gy - travel + 40.0, 0, false);
    }

    // click a button (mode pill, freeze)
    void click(int param, double x, double y, double t, double v)
    {
        p[param].step(t, v);
        cur.add(t - 0.95, x + 64.0, y + 70.0, 0, false);
        cur.add(t - 0.70, x + 52.0, y + 56.0, 1, false);
        cur.add(t - 0.18, x, y, 1, false);
        cur.add(t - 0.05, x, y, 1, true);
        cur.add(t + 0.10, x, y, 1, false);
        cur.add(t + 0.45, x, y, 1, false);
        cur.add(t + 0.95, x + 34.0, y + 40.0, 0, false);
    }
};

// knob and button positions (DeepFieldArt.hpp layout, pills from DeepFieldUI.cpp)
constexpr double kBigR = art::kMainR, kMiniR = art::kMiniR;
constexpr double xDepth = art::kMainX[0], xBloom = art::kMainX[1], xMovement = art::kMainX[2],
                 xShimmer = art::kMainX[3], xTwinkle = art::kMainX[4], yMain = art::kMainY;
constexpr double xTwRev = art::kMiniX[0], xTwDelay = art::kMiniX[1], xTwEcho = art::kMiniX[2], yMini = art::kMiniY;
constexpr double xShimBoth = 714.0 + 19.0, yShimPill = 355.0;
constexpr double xTwFifth = 898.0 + 20.0, yTwPillTop = 454.0;
constexpr double xTwFourth = 852.0 + 20.0, xTwThird = 898.0 + 20.0, yTwPillBottom = 480.0;

Timeline buildTimeline()
{
    Timeline T;

    // starting state
    const double init[kNumP] = { 20, 0, 0, 0, 0, 0, 0, 35, 57, 30, 80, 0 };
    for (int i = 0; i < kNumP; ++i) T.p[i].initial = init[i];
    T.black.initial = 1.0;
    T.dim.initial = 0.0;

    const View full { 500, 300, 1.5 };
    const auto knobView = [](double x) { return View { x, 240, 4.4, x, yMain, 0.55, 118 }; };
    const auto knobViewWide = [&](double x) { View v = knobView(x); v.z = 4.1; return v; }; // shots fade in from here
    const View shimView { xShimmer, 255, 3.9, xShimmer, 262, 0.5, 132 };
    const View panelView { 655, 420, 2.8, 655, 478, 0.25, 300 };
    const View freezeView { art::kFreezeX, art::kFreezeY, 4.4, art::kFreezeX, 480, 0.55, 112 };
    const double kDry = 1.0, kWet = 0.85;

    // ---- 0: the interface, 2 s -----------------------------------------------------------------------------------
    T.cam.start = View { 500, 300, 1.46 };
    T.cam.move(0.0, 3.0, full); // a slow push
    T.black.to(0.0, 0.3, 0.0);
    T.black.to(2.3, 3.0, 1.0);

    // ---- 1: dry strings, 3 s -------------------------------------------------------------------------------------
    const double D0 = 3.0;
    T.dim.step(D0, 0.8);
    T.cam.move(D0, D0 + 3.2, View { 500, 300, 1.54 });
    T.black.to(D0, D0 + 0.4, 0.0);
    T.caps.push_back({ D0, D0 + 3.2, "center", "center", 200, 205, 240, "DRY STRINGS", "" });
    T.black.to(D0 + 2.5, D0 + 3.2, 1.0);
    T.sections.push_back({ "dry", D0, D0 + 3.2, 0.9, false, { D0 + 0.05 }, 1.0, 0.0 });

    // ---- 2: Depth, 10 s ------------------------------------------------------------------------------------------
    const double P0 = D0 + 3.2;
    T.dim.step(P0, 0.0);
    T.cam.move(P0, P0, knobViewWide(xDepth)); // cut, under black
    T.cam.move(P0, P0 + 2.6, knobView(xDepth));
    T.black.to(P0, P0 + 0.6, 0.0);
    T.caps.push_back({ P0 + 0.4, P0 + 9.8, "line", "left", 132, 140, 255, "", "Decay time, from 1.5 seconds to 2 minutes" });
    T.drag(pDepth, xDepth, yMain, kBigR, P0 + 2.4, P0 + 4.4, 72);
    T.black.to(P0 + 9.2, P0 + 10.0, 1.0);
    T.sections.push_back({ "depth", P0, P0 + 10.0, 1.6, true, { P0 + 0.1 }, kDry, kWet });

    // ---- 3: Bloom: the strings start, then the dial goes up, down, and up again ------------------------------------
    // (it ends up where the old demo left it, so everything after sounds the same)
    const double B0 = P0 + 10.0;
    T.cam.move(B0, B0, knobViewWide(xBloom));
    T.cam.move(B0, B0 + 2.6, knobView(xBloom));
    T.black.to(B0, B0 + 0.6, 0.0);
    T.caps.push_back({ B0 + 0.4, B0 + 14.2, "line", "left", 188, 142, 255, "",
                       "Pre-delay and a slow swell, like sound arriving from far away" });
    T.drag(pBloom, xBloom, yMain, kBigR, B0 + 2.8, B0 + 4.0, 80);
    T.drag(pBloom, xBloom, yMain, kBigR, B0 + 7.6, B0 + 8.8, 0);
    T.drag(pBloom, xBloom, yMain, kBigR, B0 + 11.6, B0 + 12.6, 70);
    const double M0 = B0 + 14.0; // the camera leaves for Movement
    T.sections.push_back({ "bloom", B0, M0 + 2.2, 2.0, true, { B0 + 0.1, B0 + 7.4 }, kDry, kWet });

    // ---- 4: Movement ---------------------------------------------------------------------------------------------
    T.cam.move(M0, M0 + 1.6, knobView(xMovement));
    T.caps.push_back({ M0 + 1.4, M0 + 15.6, "line", "left", 92, 214, 226, "",
                       "The tail slowly morphs and drifts, with no detuning" });
    T.drag(pMovement, xMovement, yMain, kBigR, M0 + 4.2, M0 + 6.2, 85);
    const double S0 = M0 + 15.4;
    T.sections.push_back({ "movement", M0 + 1.2, S0 + 2.2, 2.0, true, { M0 + 2.6 }, kDry, kWet });

    // ---- 5: Shimmer (up, then up + sub octave) -------------------------------------------------------------------
    T.cam.move(S0, S0 + 1.6, shimView);
    T.caps.push_back({ S0 + 1.4, S0 + 16.8, "line", "left", 255, 208, 140, "", "An octave halo, going up, down, or both" });
    T.drag(pShimmer, xShimmer, yMain, kBigR, S0 + 3.2, S0 + 4.6, 70);
    T.click(pShimMode, xShimBoth, yShimPill, S0 + 8.8, 2);
    T.drag(pShimmer, xShimmer, yMain, kBigR, S0 + 15.4, S0 + 16.4, 0);
    const double W0 = S0 + 16.6;
    T.sections.push_back({ "shimmer", S0 + 1.2, W0 + 1.8, 2.0, true, { S0 + 2.6 }, kDry, kWet });

    // ---- 6: Twinkle, then its panel: echoes, fifths / fourths / thirds, reverb send ------------------------------
    View twView = knobView(xTwinkle);
    twView.cy = 232; // keeps the shimmer buttons below the frame
    T.cam.move(W0, W0 + 1.6, twView);
    T.caps.push_back({ W0 + 1.4, W0 + 9.4, "line", "right", 246, 152, 214, "", "Star glints picked out of the tail" });
    T.drag(pTwinkle, xTwinkle, yMain, kBigR, W0 + 2.8, W0 + 4.2, 80);
    T.cam.move(W0 + 9.6, W0 + 11.6, panelView);
    // no caption on the panel: its own labels say it all, and the UI's footer sits where a caption would
    T.drag(pTwEchoes, xTwEcho, yMini, kMiniR, W0 + 12.4, W0 + 13.6, 65);
    T.click(pTwMode, xTwFifth, yTwPillTop, W0 + 15.8, deepfield::kTwinkleFifths);
    T.click(pTwMode, xTwFourth, yTwPillBottom, W0 + 19.0, deepfield::kTwinkleFourths);
    T.click(pTwMode, xTwThird, yTwPillBottom, W0 + 22.2, deepfield::kTwinkleThirds);
    T.drag(pTwReverb, xTwRev, yMini, kMiniR, W0 + 25.2, W0 + 26.4, 75);
    const double F0 = W0 + 31.4; // the camera leaves for Freeze
    T.p[pTwinkle].to(F0 + 1.4, F0 + 2.4, 0); // tidy up off-screen while the camera travels
    T.sections.push_back({ "twinkle", W0 + 1.2, F0 + 2.2, 2.0, true, { W0 + 2.2, W0 + 14.0, W0 + 21.6 }, kDry, kWet });

    // ---- 7: Freeze -----------------------------------------------------------------------------------------------
    T.cam.move(F0, F0 + 2.8, freezeView);
    T.caps.push_back({ F0 + 2.6, F0 + 25.4, "line", "left", 170, 225, 255, "",
                       "Holds the tail forever, so you can play over it" });
    T.p[pTwMode].step(F0 + 6.0, deepfield::kTwinkleFifths); // back to fifths for the finale: off-screen, Twinkle at 0
    T.click(pFreeze, art::kFreezeX, art::kFreezeY, F0 + 7.9, 1);
    T.click(pFreeze, art::kFreezeX, art::kFreezeY, F0 + 22.6, 0);
    const double G0 = F0 + 25.2;
    // a frozen pad holds the level of the moment it was frozen, which sits above the strings: trim it
    T.sections.push_back({ "freeze", F0 + 1.6, G0 + 2.2, 2.0, true, { F0 + 3.4, F0 + 13.8 }, kDry, 0.6 });

    // ---- 8: everything together, then the title ------------------------------------------------------------------
    T.cam.move(G0, G0 + 2.8, full);
    T.p[pDepth].to(G0 + 0.8, G0 + 2.8, 82);
    T.p[pBloom].to(G0 + 0.8, G0 + 2.8, 60);
    T.p[pMovement].to(G0 + 0.8, G0 + 2.8, 55);
    T.p[pShimmer].to(G0 + 0.8, G0 + 2.8, 40);
    T.p[pTwinkle].to(G0 + 0.8, G0 + 2.8, 35);
    T.p[pTwEchoes].to(G0 + 0.8, G0 + 2.8, 45);
    T.caps.push_back({ G0 + 3.0, G0 + 10.8, "line", "center", 200, 205, 240, "", "All together" });
    T.dim.to(G0 + 11.2, G0 + 12.8, 0.9);
    T.caps.push_back({ G0 + 11.6, G0 + 22.8, "center", "center", 200, 205, 240, "DEEP FIELD", "Deep space reverb by EtherLiminal" });
    T.black.to(G0 + 19.2, G0 + 22.2, 1.0);
    T.sections.push_back({ "together", G0 + 1.8, G0 + 22.2, 3.6, true, { G0 + 3.4 }, kDry, 0.95 });

    T.end = G0 + 22.2;
    std::printf("shots: dry %.1f  depth %.1f  bloom %.1f  movement %.1f  shimmer %.1f  twinkle %.1f  freeze %.1f  "
                "together %.1f  end %.1f\n", D0, P0, B0, M0, S0, W0, F0, G0, T.end);
    return T;
}

// ------------------------------------------------------------------------------------------------ WAV I/O

bool readWav(const char* path, std::vector<float>& L, std::vector<float>& R)
{
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::vector<uint8_t> d;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) d.insert(d.end(), buf, buf + n);
    std::fclose(f);
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return false;
    int fmt = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    for (size_t i = 12; i + 8 <= d.size();)
    {
        uint32_t sz;
        std::memcpy(&sz, d.data() + i + 4, 4);
        const uint8_t* c = d.data() + i + 8;
        if (!std::memcmp(d.data() + i, "fmt ", 4))
        {
            uint16_t v16;
            std::memcpy(&v16, c, 2); fmt = v16;
            std::memcpy(&v16, c + 2, 2); ch = v16;
            std::memcpy(&rate, c + 4, 4);
            std::memcpy(&v16, c + 14, 2); bits = v16;
            if (fmt == 0xFFFE) { std::memcpy(&v16, c + 24, 2); fmt = v16; } // extensible: subformat GUID
        }
        else if (!std::memcmp(d.data() + i, "data", 4))
        {
            if (fmt != 3 || ch != 2 || bits != 32 || rate != (uint32_t)kFs)
            {
                std::fprintf(stderr, "need 48 kHz stereo float WAV (got fmt %d, %d ch, %d bit, %u Hz)\n", fmt, ch, bits, rate);
                return false;
            }
            const size_t frames = std::min<size_t>(sz, d.size() - (i + 8)) / 8;
            L.resize(frames); R.resize(frames);
            for (size_t k = 0; k < frames; ++k)
            {
                std::memcpy(&L[k], c + k * 8, 4);
                std::memcpy(&R[k], c + k * 8 + 4, 4);
            }
            return true;
        }
        i += 8 + sz + (sz & 1);
    }
    return false;
}

void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    const uint32_t frames = (uint32_t)L.size(), dataBytes = frames * 8, riff = 36 + dataBytes, fmtSize = 16, rate = kFs,
                   byteRate = kFs * 8;
    const uint16_t fmt = 3, ch = 2, align = 8, bits = 32;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmtSize, 4, 1, f); std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&rate, 4, 1, f);
    std::fwrite(&byteRate, 4, 1, f); std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&dataBytes, 4, 1, f);
    for (uint32_t i = 0; i < frames; ++i) { std::fwrite(&L[i], 4, 1, f); std::fwrite(&R[i], 4, 1, f); }
    std::fclose(f);
}

deepfield::Settings settingsAt(const Timeline& T, double t)
{
    auto idx = [](double v, int n) { const int i = (int)std::lround(v); return i < 0 ? 0 : (i >= n ? n - 1 : i); };
    deepfield::Settings s;
    s.depth = (float)(T.p[pDepth].at(t) * 0.01);
    s.movement = (float)(T.p[pMovement].at(t) * 0.01);
    s.shimmer = (float)(T.p[pShimmer].at(t) * 0.01);
    s.twinkle = (float)(T.p[pTwinkle].at(t) * 0.01);
    s.bloom = (float)(T.p[pBloom].at(t) * 0.01);
    s.freeze = T.p[pFreeze].at(t) > 0.5;
    s.shimmerMode = idx(T.p[pShimMode].at(t), deepfield::kShimmerModeCount);
    s.twReverb = (float)(T.p[pTwReverb].at(t) * 0.01);
    s.twDelay = (float)(T.p[pTwDelay].at(t) * 0.01);
    s.twEchoes = (float)(T.p[pTwEchoes].at(t) * 0.01);
    s.twCutoff = (float)(T.p[pTwCutoff].at(t) * 0.01);
    s.twinkleMode = idx(T.p[pTwMode].at(t), deepfield::kTwinkleModeCount);
    return s;
}

double rmsDb(const std::vector<float>& L, const std::vector<float>& R, double t0, double t1)
{
    const size_t a = (size_t)std::max(0.0, t0 * kFs), b = std::min(L.size(), (size_t)(t1 * kFs));
    double e = 0.0;
    for (size_t i = a; i < b; ++i) e += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i]);
    return b > a ? 10.0 * std::log10(e / (double)(b - a) + 1e-20) : -200.0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: %s sample48k.wav outdir\n", argv[0]);
        return 1;
    }
    std::vector<float> sL, sR;
    if (!readWav(argv[1], sL, sR)) { std::fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    const std::string out = argv[2];
    const Timeline T = buildTimeline();

    const int nFrames = (int)std::ceil(T.end * kFps);
    const size_t total = (size_t)nFrames * kBlock;
    std::vector<float> mixL(total, 0.0f), mixR(total, 0.0f), dryL(total, 0.0f), dryR(total, 0.0f),
                       wetL(total, 0.0f), wetR(total, 0.0f);
    std::vector<double> frameLevel(nFrames, 0.0);

    std::vector<float> inL(kBlock), inR(kBlock), oL(kBlock), oR(kBlock);
    for (const Section& s : T.sections)
    {
        std::unique_ptr<deepfield::Engine> e(new deepfield::Engine());
        e->setSampleRate(kFs);
        e->setSettings(settingsAt(T, s.t0));
        e->reset();
        const int f0 = (int)std::floor(s.t0 * kFps), f1 = std::min(nFrames, (int)std::ceil(s.t1 * kFps));
        for (int fr = f0; fr < f1; ++fr)
        {
            const double tb = (double)fr / kFps;
            e->setSettings(settingsAt(T, tb));
            for (int k = 0; k < kBlock; ++k)
            {
                const size_t n = (size_t)fr * kBlock + k;
                float l = 0.0f, r = 0.0f;
                for (double tp : s.plays)
                {
                    const long long j = (long long)n - (long long)std::llround(tp * kFs);
                    if (j >= 0 && j < (long long)sL.size()) { l += sL[(size_t)j]; r += sR[(size_t)j]; }
                }
                inL[k] = l;
                inR[k] = r;
            }
            if (s.wet) e->process(inL.data(), inR.data(), oL.data(), oR.data(), kBlock);
            else std::fill(oL.begin(), oL.end(), 0.0f), std::fill(oR.begin(), oR.end(), 0.0f);

            double envEnd = 0.0;
            for (int k = 0; k < kBlock; ++k)
            {
                const size_t n = (size_t)fr * kBlock + k;
                const double t = (double)n / kFs;
                double env = 1.0;
                if (t < s.t0) env = 0.0;
                else if (t < s.t0 + 0.25) env = std::sin(0.5 * kPi * (t - s.t0) / 0.25);
                if (t > s.t1 - s.fadeOut) env *= std::cos(0.5 * kPi * clamp01((t - (s.t1 - s.fadeOut)) / s.fadeOut));
                envEnd = env;
                const float g = (float)env;
                dryL[n] += g * (float)s.gDry * inL[k];
                dryR[n] += g * (float)s.gDry * inR[k];
                wetL[n] += g * (float)s.gWet * oL[k];
                wetR[n] += g * (float)s.gWet * oR[k];
            }
            if (s.wet) frameLevel[fr] = std::max(frameLevel[fr], envEnd * e->getLevel());
        }
    }
    for (size_t n = 0; n < total; ++n) { mixL[n] = dryL[n] + wetL[n]; mixR[n] = dryR[n] + wetR[n]; }

    // ---- stats: dry vs wet per section, while the strings play and in the tail after them
    std::printf("%-10s %22s %22s\n", "section", "phrase: dry / wet dB", "tail: wet dB");
    for (const Section& s : T.sections)
    {
        const double tp = s.plays.front();
        std::printf("%-10s %10.1f / %6.1f %18.1f\n", s.name, rmsDb(dryL, dryR, tp + 0.8, tp + 8.0),
                    rmsDb(wetL, wetR, tp + 0.8, tp + 8.0), rmsDb(wetL, wetR, tp + 9.0, std::min(s.t1 - s.fadeOut, tp + 14.0)));
    }
    float peak = 0.0f;
    for (size_t n = 0; n < total; ++n) peak = std::max(peak, std::max(std::fabs(mixL[n]), std::fabs(mixR[n])));
    std::printf("mix peak %.3f (%.1f dBFS), %d frames, %.1f s\n", peak, 20.0 * std::log10(peak), nFrames, T.end);

    writeWav(out + "/soundtrack.wav", mixL, mixR);

    // ---- per-frame UI script
    FILE* f = std::fopen((out + "/frames.tsv").c_str(), "w");
    std::fprintf(f, "# frame t depth movement shimmer twinkle bloom freeze shmode twrev twdelay twechoes twcutoff twmode "
                    "glow camx camy zoom dim black curx cury cura curdown spotx spoty spot spotr\n");
    double glow = 0.0;
    for (int fr = 0; fr < nFrames; ++fr)
    {
        const double t = (double)fr / kFps;
        const double lv = frameLevel[fr];
        const double db = lv > 1e-6 ? 20.0 * std::log10(lv) : -120.0;
        const double target = clamp01((db + 54.0) / 44.0);
        glow += (target - glow) * (target > glow ? 0.25 : 0.06); // same smoothing as the plugin UI (~30 Hz)
        const View v = T.cam.at(t);
        const CurState c = T.cur.at(t);
        std::fprintf(f, "%d %.4f", fr, t);
        for (int i = 0; i < kNumP; ++i) std::fprintf(f, " %.3f", T.p[i].at(t));
        std::fprintf(f, " %.4f %.3f %.3f %.4f %.4f %.4f %.3f %.3f %.3f %d %.3f %.3f %.4f %.3f\n", glow, v.cx, v.cy, v.z,
                     T.dim.at(t), T.black.at(t), c.x, c.y, c.a, c.down ? 1 : 0, v.fx, v.fy, v.spot, v.spotR);
    }
    std::fclose(f);

    f = std::fopen((out + "/captions.tsv").c_str(), "w");
    for (const Caption& c : T.caps)
        std::fprintf(f, "%.3f\t%.3f\t%s\t%s\t%d\t%d\t%d\t%s\t%s\n", c.t0, c.t1, c.style, c.align, c.r, c.g, c.b,
                     c.title.c_str(), c.sub.c_str());
    std::fclose(f);
    std::printf("wrote %s/soundtrack.wav, frames.tsv, captions.tsv\n", out.c_str());
    return 0;
}
