// Deep Field — procedural "deep field" artwork: nebula wash, stars with diffraction spikes, tiny distant galaxies.
// Pure C++ (no GL) so it can be previewed offline; the UI uploads the result as NanoVG images.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace deepfield {
namespace art {

static constexpr int kW = 1000; // logical UI size
static constexpr int kH = 600;

struct Rgb { float r, g, b; };

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

// ---- layout shared with the UI (logical pixels)
static constexpr float kMainY = 210.0f, kMainR = 52.0f;
static constexpr float kMainX[5] = { 120.0f, 310.0f, 500.0f, 690.0f, 880.0f }; // depth, bloom, movement, shimmer, twinkle
static constexpr float kMiniY = 470.0f, kMiniR = 24.0f;
static constexpr float kMiniX[4] = { 532.0f, 618.0f, 704.0f, 790.0f };          // reverb, delay, echoes, cutoff
static constexpr float kEnvY = 486.0f, kEnvR = 15.0f;                            // twinkle envelope (small knobs)
static constexpr float kEnvX[4] = { 238.0f, 302.0f, 366.0f, 430.0f };           // attack, decay, sustain, release
static constexpr float kEnvCurveX0 = 214.0f, kEnvCurveX1 = 454.0f, kEnvCurveY0 = 426.0f, kEnvCurveY1 = 454.0f;
static constexpr float kTwModeX = 907.0f;                                        // centre of the interval buttons
static constexpr float kFreezeX = 120.0f, kFreezeY = 466.0f, kFreezeR = 30.0f;
static constexpr float kPanelX0 = 196.0f, kPanelY0 = 395.0f, kPanelX1 = 975.0f, kPanelY1 = 565.0f; // twinkle panel

// Areas the UI draws on top of; bright features avoid them.
struct Circle { float x, y, r; };
struct Rect { float x0, y0, x1, y1; };
static const Circle kZoneCircles[] = {
    { kMainX[0], kMainY, 92.f }, { kMainX[1], kMainY, 92.f }, { kMainX[2], kMainY, 92.f }, { kMainX[3], kMainY, 92.f },
    { kMainX[4], kMainY, 92.f }, { kFreezeX, kFreezeY, 54.f },
};
static const Rect kZoneRects[] = {
    { 330.f, 26.f, 670.f, 96.f },    // title + subtitle
    { 42.f, 290.f, 958.f, 334.f },   // knob labels + hints
    { 618.f, 338.f, 762.f, 372.f },  // shimmer mode buttons
    { 60.f, 500.f, 180.f, 546.f },   // freeze label
    { kPanelX0, kPanelY0, kPanelX1, kPanelY1 }, // twinkle panel
    { 420.f, 572.f, 580.f, 600.f },  // footer
};

struct TwinkleStar { float x, y, size, phase, speed; Rgb col; };

// ---------------------------------------------------------------------------------------------------------------------

inline uint32_t hash3(int x, int y, uint32_t seed)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// 2D gradient noise, optionally periodic (period in lattice cells), range ~[-1, 1]
inline float gradNoise(float x, float y, uint32_t seed, int period = 0)
{
    const int xi = (int)std::floor(x), yi = (int)std::floor(y);
    const float fx = x - (float)xi, fy = y - (float)yi;
    auto grad = [&](int ix, int iy, float dx, float dy) {
        if (period > 0) { ix = ((ix % period) + period) % period; iy = ((iy % period) + period) % period; }
        const float a = (float)(hash3(ix, iy, seed) & 0xffff) * (6.2831853f / 65536.0f);
        return std::cos(a) * dx + std::sin(a) * dy;
    };
    const float u = fx * fx * fx * (fx * (fx * 6 - 15) + 10);
    const float v = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    const float n00 = grad(xi, yi, fx, fy), n10 = grad(xi + 1, yi, fx - 1, fy);
    const float n01 = grad(xi, yi + 1, fx, fy - 1), n11 = grad(xi + 1, yi + 1, fx - 1, fy - 1);
    const float a = n00 + (n10 - n00) * u, b = n01 + (n11 - n01) * u;
    return 1.41f * (a + (b - a) * v);
}

// fBm in ~[0, 1]
inline float fbm(float x, float y, int octaves, uint32_t seed, int period = 0)
{
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < octaves; ++o)
    {
        sum += amp * gradNoise(x, y, seed + (uint32_t)o * 1013u, period);
        norm += amp;
        x *= 2.0f; y *= 2.0f; amp *= 0.5f;
        if (period > 0) period *= 2;
    }
    return 0.5f + 0.5f * sum / norm;
}

inline float smoothstep(float a, float b, float x)
{
    const float t = std::min(1.0f, std::max(0.0f, (x - a) / (b - a)));
    return t * t * (3 - 2 * t);
}

struct Rand {
    uint32_t s;
    explicit Rand(uint32_t seed) : s(seed) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * uni(); }
};

// Star colour from a 0..1 "temperature" (0 = warm orange, 1 = blue-white)
inline Rgb starColor(float t)
{
    const Rgb warm { 1.0f, 0.72f, 0.48f }, white { 1.0f, 0.96f, 0.92f }, blue { 0.70f, 0.80f, 1.0f };
    if (t < 0.5f) { const float k = t / 0.5f; return { warm.r + (white.r - warm.r) * k, warm.g + (white.g - warm.g) * k, warm.b + (white.b - warm.b) * k }; }
    const float k = (t - 0.5f) / 0.5f;
    return { white.r + (blue.r - white.r) * k, white.g + (blue.g - white.g) * k, white.b + (blue.b - white.b) * k };
}

// knobs, buttons, their labels, the title block, the twinkle panel and the footer: keep bright stars and galaxies out
inline bool inKnobZone(float x, float y, float pad)
{
    for (const Circle& c : kZoneCircles)
        if ((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) < (c.r + pad) * (c.r + pad)) return true;
    for (const Rect& r : kZoneRects)
        if (x > r.x0 - pad && x < r.x1 + pad && y > r.y0 - pad && y < r.y1 + pad) return true;
    return false;
}

// boxes (logical pixels) that stars must stay `pad` away from; none when `boxes` is null
inline bool inBoxes(const std::vector<Rect>* boxes, float x, float y, float pad)
{
    if (boxes == nullptr) return false;
    for (const Rect& r : *boxes)
        if (x > r.x0 - pad && x < r.x1 + pad && y > r.y0 - pad && y < r.y1 + pad) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------

class Canvas {
public:
    Canvas(int w, int h) : w(w), h(h), px((size_t)w * h, Rgb { 0, 0, 0 }) {}

    void add(int x, int y, Rgb c, float k)
    {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        Rgb& p = px[(size_t)y * w + x];
        p.r += c.r * k; p.g += c.g * k; p.b += c.b * k;
    }

    // Gaussian splat at sub-pixel position (pixel units)
    void splat(float cx, float cy, float sigma, Rgb c, float intensity)
    {
        const int rad = (int)std::ceil(sigma * 3.2f);
        const float inv = 1.0f / (2 * sigma * sigma);
        for (int y = (int)cy - rad; y <= (int)cy + rad + 1; ++y)
            for (int x = (int)cx - rad; x <= (int)cx + rad + 1; ++x)
            {
                const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
                add(x, y, c, intensity * std::exp(-(dx * dx + dy * dy) * inv));
            }
    }

    int w, h;
    std::vector<Rgb> px;
};

// ---------------------------------------------------------------------------------------------------------------------
// Background: everything static. `scale` = physical pixels per logical pixel.
// `clearText` lists the boxes the UI's lettering covers (the UI measures them on its first draw): stars that would
// touch a letter are left out. Only drawing is skipped, never a random draw, so the rest of the sky stays identical.

inline Image renderBackground(float scale, std::vector<TwinkleStar>* twinkleOut = nullptr,
                              const std::vector<Rect>* clearText = nullptr)
{
    const int W = std::max(1, (int)std::lround(kW * scale)), H = std::max(1, (int)std::lround(kH * scale));

    // ---- nebula at half logical resolution, then upsampled (it is soft anyway)
    const int nw = kW / 2, nh = kH / 2;
    std::vector<Rgb> neb((size_t)nw * nh);
    const Rgb violet { 0.40f, 0.16f, 0.72f }, magenta { 0.62f, 0.17f, 0.50f }, indigo { 0.14f, 0.20f, 0.78f }, teal { 0.05f, 0.46f, 0.56f };
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x)
        {
            const float u = (float)x / nh, v = (float)y / nh; // aspect-correct coordinates
            const float yn = (float)y / (nh - 1);

            // deep background: slightly lifted toward the top, darker at the bottom
            Rgb c { 0.0006f + 0.0009f * (1 - yn), 0.0007f + 0.0010f * (1 - yn), 0.0019f + 0.0028f * (1 - yn) };

            // domain-warped clouds
            const float qx = fbm(u * 1.4f, v * 1.4f, 4, 11), qy = fbm(u * 1.4f + 5.2f, v * 1.4f + 1.3f, 4, 12);
            const float n = fbm(u * 1.7f + 2.2f * qx, v * 1.7f + 2.2f * qy, 6, 21);
            const float hue = fbm(u * 0.9f + 3.1f, v * 0.9f, 3, 31);
            const float dust = fbm(u * 4.2f + 1.7f * qy, v * 4.2f, 5, 41);

            // a soft galactic band running from lower-left to upper-right
            const float bx = u - 0.5f * (float)kW / kH, by = v - 0.5f;
            const float d = (bx * 0.42f + by * 0.91f);
            const float band = std::exp(-(d * d) / (2 * 0.17f * 0.17f));

            float k = smoothstep(0.44f, 0.76f, n);
            k = k * std::sqrt(k) * (0.2f + 0.8f * band);
            k *= 1.0f - 0.75f * smoothstep(0.52f, 0.78f, dust); // dark dust lanes

            const float h1 = smoothstep(0.30f, 0.70f, hue);
            Rgb a { violet.r + (teal.r - violet.r) * h1, violet.g + (teal.g - violet.g) * h1, violet.b + (teal.b - violet.b) * h1 };
            const float h2 = smoothstep(0.55f, 0.80f, n);
            a = { a.r + (magenta.r - a.r) * h2 * 0.35f, a.g + (magenta.g - a.g) * h2 * 0.35f, a.b + (magenta.b - a.b) * h2 * 0.35f };
            const float h3 = band * 0.4f;
            a = { a.r + (indigo.r - a.r) * h3, a.g + (indigo.g - a.g) * h3, a.b + (indigo.b - a.b) * h3 };

            const float glow = 0.075f * k + 0.0045f * band;
            c.r += a.r * glow; c.g += a.g * glow; c.b += a.b * glow;
            neb[(size_t)y * nw + x] = c;
        }

    Canvas cv(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const float fx = std::min((float)nw - 1.001f, std::max(0.0f, ((float)x + 0.5f) / W * nw - 0.5f));
            const float fy = std::min((float)nh - 1.001f, std::max(0.0f, ((float)y + 0.5f) / H * nh - 0.5f));
            const int x0 = (int)fx, y0 = (int)fy;
            const float tx = fx - x0, ty = fy - y0;
            const Rgb& p00 = neb[(size_t)y0 * nw + x0]; const Rgb& p10 = neb[(size_t)y0 * nw + x0 + 1];
            const Rgb& p01 = neb[(size_t)(y0 + 1) * nw + x0]; const Rgb& p11 = neb[(size_t)(y0 + 1) * nw + x0 + 1];
            auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
            cv.px[(size_t)y * W + x] = { lerp(lerp(p00.r, p10.r, tx), lerp(p01.r, p11.r, tx), ty),
                                         lerp(lerp(p00.g, p10.g, tx), lerp(p01.g, p11.g, tx), ty),
                                         lerp(lerp(p00.b, p10.b, tx), lerp(p01.b, p11.b, tx), ty) };
        }

    Rand rnd(0xDEE9F1E1u);
    const float s = scale;

    // ---- faint star dust (many tiny stars), denser inside the band
    for (int i = 0; i < 3900; ++i)
    {
        const float x = rnd.range(0, kW), y = rnd.range(0, kH);
        const float u = x / kH, v = y / kH;
        const float d = (u - 0.5f * (float)kW / kH) * 0.42f + (v - 0.5f) * 0.91f;
        const float band = std::exp(-(d * d) / (2 * 0.2f * 0.2f));
        if (rnd.uni() > 0.35f + 0.65f * band) continue;
        const float m = std::pow(rnd.uni(), 3.0f);
        const Rgb col = starColor(rnd.uni());
        if (inBoxes(clearText, x, y, 2.0f)) continue;
        cv.splat(x * s, y * s, 0.40f * s, col, (0.04f + 0.45f * m) * (0.6f + 0.4f * band));
    }

    // ---- distant galaxies: tiny ellipses, a few with spiral structure
    for (int i = 0; i < 112; ++i)
    {
        const float x = rnd.range(8, kW - 8), y = rnd.range(8, kH - 8);
        const float size = 1.6f + 7.0f * std::pow(rnd.uni(), 2.0f); // semi-major axis, logical px
        if (inKnobZone(x, y, size > 3.0f ? 8.0f : 2.0f)) { --i; continue; }
        const float ratio = rnd.range(0.25f, 0.95f), rot = rnd.range(0, 3.14159f);
        const float tsel = rnd.uni();
        const Rgb col = tsel < 0.45f ? Rgb { 1.0f, 0.74f, 0.50f } : tsel < 0.7f ? Rgb { 1.0f, 0.55f, 0.40f }
                      : tsel < 0.88f ? Rgb { 0.92f, 0.90f, 1.0f } : Rgb { 0.62f, 0.74f, 1.0f };
        const bool spiral = size > 3.2f && rnd.uni() < 0.6f;
        const float bright = rnd.range(0.35f, 1.0f) * (spiral ? 1.0f : 0.8f);
        const float a = size * s, b = size * ratio * s;
        const float cr = std::cos(rot), sr = std::sin(rot);
        const int R = (int)std::ceil(a * 2.2f) + 1;
        const float cx = x * s, cy = y * s;
        const float twist = rnd.range(2.2f, 3.6f), arms = rnd.uni() < 0.7f ? 2.0f : 3.0f, ph = rnd.range(0, 6.28f);
        for (int py = (int)cy - R; py <= (int)cy + R; ++py)
            for (int px = (int)cx - R; px <= (int)cx + R; ++px)
            {
                const float dx = (float)px + 0.5f - cx, dy = (float)py + 0.5f - cy;
                const float gx = (dx * cr + dy * sr) / a, gy = (-dx * sr + dy * cr) / b;
                const float r = std::sqrt(gx * gx + gy * gy);
                if (r > 2.2f) continue;
                float I = 0.9f * std::exp(-r * r * 14.0f) + 0.45f * std::exp(-r * 2.6f);
                if (spiral)
                {
                    const float th = std::atan2(gy, gx);
                    const float arm = 0.5f + 0.5f * std::cos(arms * th - twist * std::log(r + 0.05f) * 2.0f + ph);
                    I = 0.9f * std::exp(-r * r * 18.0f) + 0.55f * std::exp(-r * 2.2f) * (0.35f + 0.9f * arm * arm);
                }
                cv.add(px, py, col, I * bright);
            }
    }

    // ---- brighter stars, a handful with 4-point diffraction spikes
    std::vector<TwinkleStar> tw;
    for (int i = 0; i < 300; ++i)
    {
        const float x = rnd.range(4, kW - 4), y = rnd.range(4, kH - 4);
        const float m = std::pow(rnd.uni(), 3.0f);
        const Rgb col = starColor(rnd.range(0.2f, 1.0f));
        if (m > 0.45f && inKnobZone(x, y, 14)) { --i; continue; }
        if (i < 110 && !inKnobZone(x, y, 4))
        {
            // twinkling stars are drawn live by the UI, not baked in
            tw.push_back({ x, y, 0.8f + 1.4f * m, rnd.range(0, 6.28f), rnd.range(0.35f, 1.4f), col });
            continue;
        }
        if (inBoxes(clearText, x, y, m > 0.25f ? 4.0f : 2.0f)) continue;
        cv.splat(x * s, y * s, (0.45f + 0.45f * m) * s, col, 0.25f + 2.2f * m);
        if (m > 0.25f) cv.splat(x * s, y * s, (1.8f + 2.5f * m) * s, col, 0.05f * m); // soft halo
    }
    for (int i = 0; i < 10; ++i)
    {
        float x, y;
        do { x = rnd.range(20, kW - 20); y = rnd.range(20, kH - 20); } while (inKnobZone(x, y, 30));
        const Rgb col = starColor(rnd.range(0.45f, 1.0f));
        const float bright = rnd.range(0.7f, 1.0f);
        const float len = rnd.range(9.0f, 17.0f) * bright;
        cv.splat(x * s, y * s, 0.9f * s, col, 3.2f * bright);
        cv.splat(x * s, y * s, 3.2f * s, col, 0.16f * bright);
        cv.splat(x * s, y * s, 9.0f * s, col, 0.022f * bright);
        for (int dir = 0; dir < 4; ++dir)
        {
            const float ang = 0.785398f * 0.0f + dir * 1.570796f;
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (float t = 1.5f; t < len; t += 0.35f)
            {
                const float k = std::exp(-t / (len * 0.28f)) * 0.42f * bright;
                cv.splat((x + ux * t) * s, (y + uy * t) * s, 0.42f * s, col, k * 0.35f);
            }
        }
    }
    if (twinkleOut) *twinkleOut = tw;

    // ---- vignette, tone map, sRGB, dither
    Image img;
    img.w = W; img.h = H;
    img.rgba.resize((size_t)W * H * 4);
    Rand dith(99);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const float vx = ((float)x / W - 0.5f) * 1.6f, vy = ((float)y / H - 0.5f) * 1.9f;
            const float vig = 1.0f - 0.38f * std::min(1.0f, vx * vx + vy * vy);
            const Rgb& p = cv.px[(size_t)y * W + x];
            const float rgb[3] = { p.r * vig, p.g * vig, p.b * vig };
            for (int c = 0; c < 3; ++c)
            {
                float t = 1.0f - std::exp(-rgb[c] * 1.15f);
                t = std::pow(std::max(0.0f, t), 1.0f / 2.2f);
                const float dn = (dith.uni() + dith.uni() - 1.0f) * 0.75f; // triangular dither, kills banding
                img.rgba[((size_t)y * W + x) * 4 + c] = (uint8_t)std::min(255.0f, std::max(0.0f, t * 255.0f + dn + 0.5f));
            }
            img.rgba[((size_t)y * W + x) * 4 + 3] = 255;
        }
    return img;
}

// Tileable wisp texture drawn over the background and slowly drifted (speed follows the Movement knob).
inline Image renderDriftLayer(int size = 256)
{
    Image img;
    img.w = img.h = size;
    img.rgba.resize((size_t)size * size * 4);
    const int period = 4;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const float u = (float)x / size * period, v = (float)y / size * period;
            const float w = fbm(u + 0.5f * fbm(u, v, 3, 7, period), v, 5, 77, period);
            const float a = smoothstep(0.52f, 0.85f, w);
            const float hue = fbm(u * 0.5f, v * 0.5f, 2, 88, period / 2);
            const uint8_t r = (uint8_t)(120 + 60 * hue), g = (uint8_t)(110 + 80 * (1 - hue)), b = 255;
            uint8_t* p = &img.rgba[((size_t)y * size + x) * 4];
            p[0] = r; p[1] = g; p[2] = b; p[3] = (uint8_t)(a * a * 255.0f);
        }
    return img;
}

} // namespace art
} // namespace deepfield
