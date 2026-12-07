// Deep Field — UI: a deep-field sky with five orbit knobs, a freeze switch, and the twinkle constellation panel.

#include "DistrhoUI.hpp"
#include "DeepFieldPlugin.hpp"
#include "DeepFieldArt.hpp"
#include "Fonts.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#ifdef DEEPFIELD_DEV
#include <algorithm>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>
#endif

START_NAMESPACE_DISTRHO

using DGL_NAMESPACE::Color;
using DGL_NAMESPACE::IdleCallback;
using DGL_NAMESPACE::NanoImage;

namespace {

namespace art = deepfield::art;

constexpr float kPiF = 3.14159265358979f;
constexpr float kArcStart = 0.75f * kPiF;   // bottom-left
constexpr float kArcEnd   = 2.25f * kPiF;   // bottom-right, sweeping clockwise over the top
constexpr float kCX       = art::kW * 0.5f; // horizontal centre

struct KnobDef {
    uint32_t param;
    float cx, cy, R;
    const char* label;
    const char* hint;
    int r, g, b; // accent
};

const KnobDef kBig[5] = {
    { kParamDepth,    art::kMainX[0], art::kMainY, art::kMainR, "DEPTH",    "decay time",    132, 140, 255 }, // indigo
    { kParamBloom,    art::kMainX[1], art::kMainY, art::kMainR, "BLOOM",    "slow swell",    188, 142, 255 }, // nebula violet
    { kParamMovement, art::kMainX[2], art::kMainY, art::kMainR, "MOVEMENT", "morph & drift",  92, 214, 226 }, // cyan
    { kParamShimmer,  art::kMainX[3], art::kMainY, art::kMainR, "SHIMMER",  "octave halo",   255, 208, 140 }, // starlight gold
    { kParamTwinkle,  art::kMainX[4], art::kMainY, art::kMainR, "TWINKLE",  "star glints",   246, 152, 214 }, // rose
};

const KnobDef kMini[4] = {
    { kParamTwReverb, art::kMiniX[0], art::kMiniY, art::kMiniR, "REVERB", nullptr, 246, 152, 214 },
    { kParamTwDelay,  art::kMiniX[1], art::kMiniY, art::kMiniR, "DELAY",  nullptr, 246, 152, 214 },
    { kParamTwEchoes, art::kMiniX[2], art::kMiniY, art::kMiniR, "ECHOES", nullptr, 246, 152, 214 },
    { kParamTwCutoff, art::kMiniX[3], art::kMiniY, art::kMiniR, "CUTOFF", nullptr, 246, 152, 214 },
};

// the glint envelope: small knobs on the left of the twinkle panel
const KnobDef kEnv[4] = {
    { kParamTwAttack,  art::kEnvX[0], art::kEnvY, art::kEnvR, "ATTACK",  nullptr, 246, 152, 214 },
    { kParamTwDecay,   art::kEnvX[1], art::kEnvY, art::kEnvR, "DECAY",   nullptr, 246, 152, 214 },
    { kParamTwSustain, art::kEnvX[2], art::kEnvY, art::kEnvR, "SUSTAIN", nullptr, 246, 152, 214 },
    { kParamTwRelease, art::kEnvX[3], art::kEnvY, art::kEnvR, "RELEASE", nullptr, 246, 152, 214 },
};

// icon: 0 = text, 1 = up, 2 = down, 3 = up + down
struct PillDef { uint32_t param; int value; float x, y, w, h; const char* text; int icon; };

const PillDef kPills[7] = {
    { kParamShimmerMode, 0, 628.0f, 345.0f, 38.0f, 20.0f, nullptr, 1 },
    { kParamShimmerMode, 1, 671.0f, 345.0f, 38.0f, 20.0f, nullptr, 2 },
    { kParamShimmerMode, 2, 714.0f, 345.0f, 38.0f, 20.0f, nullptr, 3 },
    { kParamTwMode, 0, art::kTwModeX - 43.0f, 444.0f, 40.0f, 20.0f, "OCT", 0 },
    { kParamTwMode, 1, art::kTwModeX + 3.0f,  444.0f, 40.0f, 20.0f, "5TH", 0 },
    { kParamTwMode, 2, art::kTwModeX - 43.0f, 470.0f, 40.0f, 20.0f, "4TH", 0 },
    { kParamTwMode, 3, art::kTwModeX + 3.0f,  470.0f, 40.0f, 20.0f, "3RD", 0 },
};

// hover / click ids
constexpr int kIdBig = 0, kIdMini = 10, kIdPill = 20, kIdFreeze = 30, kIdEnv = 40;

const char* const kShimmerHints[3] = { "octave up", "octave down", "up + sub octave" };
const char* const kTwinkleModeNames[4] = { "OCTAVES", "FIFTHS", "FOURTHS", "THIRDS" };

inline Color rgba(int r, int g, int b, float a) { return Color(r, g, b, a); }
inline Color accent(const KnobDef& k, float a) { return Color(k.r, k.g, k.b, a); }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// The CPU-side artwork is the same for every instance at a given scale, so render it once per process.
struct ArtCache {
    float scale = 0.0f;
    art::Image background;
    std::vector<art::TwinkleStar> twinkle;
    art::Image drift;
};
ArtCache& artCache()
{
    static ArtCache cache;
    return cache;
}

} // namespace

class DeepFieldUI : public UI, public IdleCallback
{
public:
    DeepFieldUI()
        : UI(art::kW, art::kH, true)
    {
        for (uint32_t i = 0; i < kParamCount; ++i)
            fValues[i] = kParamDefaults[i];

        fFontThin  = createFontFromMemory("mont200", montserrat_200, montserrat_200_len, false);
        fFontLight = createFontFromMemory("mont300", montserrat_300, montserrat_300_len, false);
        fFontMed   = createFontFromMemory("mont500", montserrat_500, montserrat_500_len, false);

        fStart = fLastFrame = std::chrono::steady_clock::now();
        addIdleCallback(this, 33); // ~30 fps animation
#ifdef DEEPFIELD_DEV
        if (const char* const e = std::getenv("DEEPFIELD_DEMO"))
            fDemoDir = e; // demo/DemoRender.inc
        if (const char* const e = std::getenv("DEEPFIELD_ASSETS"))
            fAssetDir = e; // store images, also demo/DemoRender.inc
#endif
    }

    ~DeepFieldUI() override
    {
        removeIdleCallback(this);
    }

protected:
    // ---------------------------------------------------------------------------------------------------- host -> UI

    void parameterChanged(uint32_t index, float value) override
    {
        if (index >= kParamCount)
            return;
        fValues[index] = value;
        repaint();
    }

    void idleCallback() override
    {
#ifdef DEEPFIELD_DEV
        // dev builds only: DEEPFIELD_UI_TEST="v0,v1,..." (host values in parameter order) pushes values once (screenshots)
        if (!fDevApplied)
        {
            fDevApplied = true;
            if (const char* e = std::getenv("DEEPFIELD_UI_TEST"))
            {
                for (uint32_t i = 0; i < kParamCount && *e; ++i)
                {
                    char* end = nullptr;
                    const float v = std::strtof(e, &end);
                    if (end == e) break;
                    setFromUI(i, v);
                    e = *end == ',' ? end + 1 : end;
                }
            }
            if (const char* const e = std::getenv("DEEPFIELD_UI_HOVER"))
                fHover = std::atoi(e);
        }
#endif
        if (DeepFieldPlugin* const p = static_cast<DeepFieldPlugin*>(getPluginInstancePointer()))
        {
            const float lv = p->getWetLevel();
            const float db = lv > 1e-6f ? 20.0f * std::log10(lv) : -120.0f;
            const float target = clampf((db + 54.0f) / 44.0f, 0.0f, 1.0f);
            fGlow += (target - fGlow) * (target > fGlow ? 0.25f : 0.06f);
        }
        repaint();
    }

    // ---------------------------------------------------------------------------------------------------- drawing

    void onNanoDisplay() override
    {
#ifdef DEEPFIELD_DEV
        if (!fDemoDir.empty())
        {
            runDemo(); // renders the demo video offscreen and exits
            return;
        }
        if (!fAssetDir.empty())
        {
            runAssets(); // renders the store cover and thumbnail and exits
            return;
        }
#endif
        ensureImages();
        const auto now = std::chrono::steady_clock::now();
        const float t = std::chrono::duration<float>(now - fStart).count();
        const float frameDt = clampf(std::chrono::duration<float>(now - fLastFrame).count(), 0.0f, 0.2f);
        fLastFrame = now;
        drawScene(t, frameDt);
    }

    // the whole plugin face in logical units; t drives the animation, frameDt the drifting wisps
    void drawScene(float t, float frameDt)
    {
        const float W = (float)art::kW, H = (float)art::kH;
        const float movement = fValues[kParamMovement] * 0.01f;
        const float shimmer  = fValues[kParamShimmer] * 0.01f;
        const bool frozen = fValues[kParamFreeze] > 0.5f;
        fFrozenGlow += ((frozen ? 1.0f : 0.0f) - fFrozenGlow) * 0.12f;

        // ---- sky
        if (fBg && fBg->isValid())
        {
            beginPath();
            rect(0, 0, W, H);
            fillPaint(imagePattern(0, 0, W, H, 0, *fBg, 1.0f));
            fill();
        }
        else
        {
            beginPath();
            rect(0, 0, W, H);
            fillColor(rgba(5, 6, 14, 1.0f));
            fill();
        }

        // ---- drifting wisps (speed follows Movement; nearly still while frozen)
        if (fDrift && fDrift->isValid())
        {
            const float speed = (2.0f + 16.0f * movement) * (1.0f - 0.85f * fFrozenGlow);
            fDriftPos += frameDt * speed;
            const float ox = -std::fmod(fDriftPos, 256.0f), oy = -std::fmod(fDriftPos * 0.35f, 256.0f);
            beginPath();
            rect(0, 0, W, H);
            fillPaint(imagePattern(ox, oy, 256, 256, 0, *fDrift, 0.075f));
            fill();
        }

        // ---- reverb energy aura behind the knobs
        if (fGlow > 0.002f)
        {
            save();
            translate(kCX, art::kMainY + 4.0f);
            scale(3.3f, 1.0f);
            beginPath();
            rect(-200, -170, 400, 340);
            fillPaint(radialGradient(0, 0, 10.0f, 165.0f, rgba(110, 96, 230, 0.16f * fGlow), rgba(110, 96, 230, 0.0f)));
            fill();
            restore();
        }

        // ---- frozen: a faint icy veil
        if (fFrozenGlow > 0.01f)
        {
            beginPath();
            rect(0, 0, W, H);
            fillPaint(radialGradient(art::kFreezeX, art::kFreezeY, 20.0f, 900.0f,
                                     rgba(150, 210, 255, 0.10f * fFrozenGlow), rgba(150, 210, 255, 0.02f * fFrozenGlow)));
            fill();
        }

        drawTwinkles(t, movement, fValues[kParamTwinkle] * 0.01f);
        if (shimmer > 0.003f)
            drawSparkles(t, shimmer, modeOf(kParamShimmerMode, 3));

        drawTitle();
        drawTwinklePanel();
        for (int i = 0; i < 5; ++i)
            drawKnob(kBig[i], fHover == kIdBig + i || fDrag == (int)kBig[i].param);
        for (int i = 0; i < 7; ++i)
            drawPill(i);
        for (int i = 0; i < 4; ++i)
            drawMiniKnob(kMini[i], fHover == kIdMini + i || fDrag == (int)kMini[i].param);
        for (int i = 0; i < 4; ++i)
            drawMiniKnob(kEnv[i], fHover == kIdEnv + i || fDrag == (int)kEnv[i].param, true);
        drawFreeze(t);
    }

    int modeOf(uint32_t param, int count) const
    {
        const int m = (int)(fValues[param] + 0.5f);
        return m < 0 ? 0 : (m >= count ? count - 1 : m);
    }

    // Live stars: flicker speed follows Movement, flicker depth and the odd bright glint follow Twinkle.
    void drawTwinkles(float t, float movement, float twinkle)
    {
        const float rate = 0.6f + 1.2f * movement;
        const float depth = 0.25f + 0.75f * twinkle;
        int idx = 0;
        for (const auto& s : artCache().twinkle)
        {
            const float w = 0.5f + 0.5f * std::sin(t * s.speed * rate + s.phase);
            const float a = 1.0f - depth * (1.0f - w * w);
            const int r = (int)(s.col.r * 255), g = (int)(s.col.g * 255), b = (int)(s.col.b * 255);

            if (twinkle > 0.003f)
            {
                // each star flares now and then; flares get more frequent as Twinkle goes up
                const uint32_t h = art::hash3(idx, 3, 999);
                const float period = (3.0f + 9.0f * (float)(h % 1000u) * 0.001f) / (0.15f + 1.1f * twinkle);
                const float tt = std::fmod(t + (float)((h >> 10) % 1000u) * 0.013f, period);
                if (tt < 0.45f)
                {
                    const float f = 1.0f - tt / 0.45f;
                    const float fa = f * f * (0.35f + 0.65f * twinkle);
                    const float len = s.size * (5.0f + 6.0f * twinkle) * (0.4f + 0.6f * f);
                    lineCap(ROUND);
                    strokeWidth(0.9f);
                    for (int d = 0; d < 4; ++d) // four arms, each fading out from the star
                    {
                        const float ex = s.x + (d == 0 ? len : d == 1 ? -len : 0.0f);
                        const float ey = s.y + (d == 2 ? len : d == 3 ? -len : 0.0f);
                        beginPath();
                        moveTo(s.x, s.y);
                        lineTo(ex, ey);
                        strokePaint(linearGradient(s.x, s.y, ex, ey, rgba(r, g, b, 0.7f * fa), rgba(r, g, b, 0.0f)));
                        stroke();
                    }
                    beginPath();
                    circle(s.x, s.y, s.size * 6.0f);
                    fillPaint(radialGradient(s.x, s.y, 0.0f, s.size * 6.0f, rgba(r, g, b, 0.30f * fa), rgba(r, g, b, 0.0f)));
                    fill();
                }
            }
            ++idx;

            const float halo = s.size * 3.2f;
            beginPath();
            circle(s.x, s.y, halo);
            fillPaint(radialGradient(s.x, s.y, 0.0f, halo, rgba(r, g, b, 0.22f * a), rgba(r, g, b, 0.0f)));
            fill();
            beginPath();
            circle(s.x, s.y, s.size * 0.5f);
            fillColor(rgba(r, g, b, 0.55f + 0.45f * a));
            fill();
        }
    }

    // Gold motes while Shimmer is up: rising for octave up, sinking for octave down, both ways for up + down.
    void drawSparkles(float t, float shimmer, int mode)
    {
        const int count = 12 + (int)(44.0f * shimmer);
        const float H = (float)art::kH;
        for (int i = 0; i < count; ++i)
        {
            const uint32_t h = art::hash3(i, 7, 1234);
            const float x0 = 30.0f + (float)(h % (uint32_t)(art::kW - 60));
            const float speed = 5.0f + (float)((h >> 10) % 100u) * 0.1f + 8.0f * shimmer;
            const float off = (float)((h >> 17) % 1000u) * 0.66f;
            const bool down = mode == 1 || (mode == 2 && (i & 1));
            const float travel = std::fmod(t * speed + off, H + 80.0f);
            const float y = down ? travel - 40.0f : H + 40.0f - travel;
            const float x = x0 + 7.0f * std::sin(t * 0.45f + (float)i * 1.7f);
            const float fade = art::smoothstep(H + 20.0f, H - 80.0f, y) * art::smoothstep(-20.0f, 140.0f, y);
            const float tw = 0.6f + 0.4f * std::sin(t * 3.1f + (float)i);
            const float a = fade * tw * (0.35f + 0.65f * shimmer);
            if (a < 0.01f)
                continue;
            beginPath();
            circle(x, y, 5.0f);
            fillPaint(radialGradient(x, y, 0.0f, 5.0f, rgba(255, 214, 150, 0.30f * a), rgba(255, 214, 150, 0.0f)));
            fill();
            beginPath();
            circle(x, y, 0.9f);
            fillColor(rgba(255, 240, 210, 0.9f * a));
            fill();
        }
    }

    void spacedText(float x, float y, float spacing, const char* str)
    {
        // letter spacing adds trailing space after the last glyph; shift so the text stays centred
        textLetterSpacing(spacing);
        text(x + spacing * 0.5f, y, str, nullptr);
        noteText(x + spacing * 0.5f, y, str);
    }

    // While the sky is being made (fTextBoxes set), note where each piece of lettering sits, so no star is drawn
    // touching a letter (at some sizes a faint star next to the "r" of "star glints" made it read "stat glints").
    void noteText(float x, float y, const char* str)
    {
        if (fTextBoxes == nullptr || str == nullptr || str[0] == '\0')
            return;
        DGL_NAMESPACE::Rectangle<float> b;
        textBounds(x, y, str, nullptr, b);
        fTextBoxes->push_back({ b.getX(), b.getY(), b.getX() + b.getWidth(), b.getY() + b.getHeight() });
    }
    // the room a changing value can take up (readouts get longer and shorter)
    void noteBox(float cx, float cy, float halfW, float halfH)
    {
        if (fTextBoxes != nullptr)
            fTextBoxes->push_back({ cx - halfW, cy - halfH, cx + halfW, cy + halfH });
    }

    void drawTitle()
    {
#ifdef DEEPFIELD_DEV
        if (fDemoNoTitle)
            return; // YouTube art draws its own, bigger title
#endif
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);

        fontFaceId(fFontThin);
        fontSize(31.0f);
        fillColor(rgba(236, 239, 255, 0.96f));
        spacedText(kCX, 52.0f, 15.0f, "DEEP FIELD");

        fontFaceId(fFontLight);
        fontSize(10.5f);
        fillColor(rgba(196, 201, 240, 0.95f));
        spacedText(kCX, 84.0f, 6.0f, "DEEP SPACE REVERB");

        // hairlines either side of the subtitle
        for (int side = -1; side <= 1; side += 2)
        {
            const float x0 = kCX + side * 118.0f, x1 = kCX + side * 196.0f;
            beginPath();
            moveTo(x0, 84.0f);
            lineTo(x1, 84.0f);
            strokeWidth(1.0f);
            strokePaint(linearGradient(x0, 84.0f, x1, 84.0f, rgba(160, 166, 220, 0.45f), rgba(160, 166, 220, 0.0f)));
            stroke();
        }

        fontFaceId(fFontLight);
        fontSize(10.0f);
        fillColor(rgba(176, 182, 226, 0.88f));
        spacedText(kCX, 585.0f, 7.0f, "ETHERLIMINAL");
    }

    void valueText(uint32_t i, char* big, char* small, size_t n) const
    {
        const float v = fValues[i];
        switch (i)
        {
        case kParamDepth: {
            const float sec = deepfield::depthToDecay(v * 0.01f);
            std::snprintf(big, n, sec < 9.95f ? "%.1f" : "%.0f", sec);
            std::snprintf(small, n, "SECONDS");
            break;
        }
        case kParamShimmer:
        case kParamTwinkle:
            if (v < 0.5f) { std::snprintf(big, n, "OFF"); small[0] = '\0'; break; }
            // fall through
        default:
            std::snprintf(big, n, "%.0f", v);
            std::snprintf(small, n, "PERCENT");
            break;
        }
    }

    void miniValueText(uint32_t i, char* out, size_t n) const
    {
        const float v = fValues[i];
        switch (i)
        {
        case kParamTwReverb:
            if (v < 0.5f) std::snprintf(out, n, "DRY");
            else std::snprintf(out, n, "%.0f%%", v);
            break;
        case kParamTwDelay: {
            const float ms = deepfield::twDelayToMs(v * 0.01f);
            if (ms < 995.0f) std::snprintf(out, n, "%.0f ms", ms);
            else std::snprintf(out, n, "%.2f s", ms * 0.001f);
            break;
        }
        case kParamTwEchoes:
            if (v < 0.5f) std::snprintf(out, n, "OFF");
            else std::snprintf(out, n, "%.0f%%", v);
            break;
        case kParamTwCutoff:
            std::snprintf(out, n, "%.1f kHz", deepfield::twCutoffToHz(v * 0.01f) * 0.001f);
            break;
        case kParamTwAttack:
        case kParamTwDecay:
        case kParamTwRelease: {
            const float x = v * 0.01f;
            const float ms = i == kParamTwAttack ? deepfield::twAttackToMs(x)
                           : i == kParamTwDecay  ? deepfield::twDecayToMs(x) : deepfield::twReleaseToMs(x);
            if (ms < 9.95f) std::snprintf(out, n, "%.1f ms", ms);
            else if (ms < 995.0f) std::snprintf(out, n, "%.0f ms", ms);
            else std::snprintf(out, n, "%.2f s", ms * 0.001f);
            break;
        }
        case kParamTwSustain:
            std::snprintf(out, n, "%.0f%%", v);
            break;
        default:
            std::snprintf(out, n, "%.0f", v);
            break;
        }
    }

    void drawKnob(const KnobDef& k, bool hot)
    {
        const float norm = clampf(fValues[k.param] * 0.01f, 0.0f, 1.0f);
        const float cx = k.cx, cy = k.cy, R = k.R;
        const float av = kArcStart + (kArcEnd - kArcStart) * norm;
        const float lift = hot ? 1.0f : 0.0f;

        // ---- outer ring of star-dots
        const int dots = 41;
        const float rDots = R + 23.0f;
        for (int j = 0; j < dots; ++j)
        {
            const float f = (float)j / (dots - 1);
            const float a = kArcStart + (kArcEnd - kArcStart) * f;
            const float x = cx + rDots * std::cos(a), y = cy + rDots * std::sin(a);
            const bool lit = f <= norm + 1e-4f && norm > 0.001f;
            beginPath();
            if (lit)
            {
                circle(x, y, 1.35f);
                fillColor(accent(k, 0.9f));
            }
            else
            {
                circle(x, y, 1.0f);
                fillColor(rgba(200, 205, 240, 0.16f + 0.08f * lift));
            }
            fill();
        }

        // ---- track + value arc
        const float rArc = R + 11.0f;
        beginPath();
        arc(cx, cy, rArc, kArcStart, kArcEnd, CW);
        strokeWidth(2.0f);
        strokeColor(rgba(200, 205, 240, 0.09f + 0.05f * lift));
        lineCap(ROUND);
        stroke();

        if (norm > 0.002f)
        {
            beginPath();
            arc(cx, cy, rArc, kArcStart, av, CW);
            strokeWidth(10.0f);
            strokeColor(accent(k, 0.10f + 0.05f * lift));
            stroke();

            beginPath();
            arc(cx, cy, rArc, kArcStart, av, CW);
            strokeWidth(2.4f);
            strokeColor(accent(k, 0.95f));
            stroke();
        }

        drawPlanet(k, cx, cy, R, av, lift, 15.0f, 6.0f);

        // ---- orbiting moon at the value position
        {
            const float mx = cx + rArc * std::cos(av), my = cy + rArc * std::sin(av);
            const float gr = 13.0f + 3.0f * lift;
            beginPath();
            circle(mx, my, gr);
            fillPaint(radialGradient(mx, my, 0.0f, gr, accent(k, 0.55f), accent(k, 0.0f)));
            fill();
            beginPath();
            circle(mx, my, 3.4f);
            fillColor(rgba(255, 255, 255, 0.97f));
            fill();
        }

        // ---- readout inside the planet
        char big[32], small[32];
        valueText(k.param, big, small, sizeof(big));
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        const bool off = small[0] == '\0';
        fontFaceId(fFontLight);
        fontSize(off ? 19.0f : 24.0f);
        fillColor(off ? rgba(190, 195, 230, 0.55f) : rgba(240, 242, 255, 0.97f));
        spacedText(cx, off ? cy : cy - 4.0f, off ? 4.0f : 0.5f, big);
        if (!off)
        {
            fontFaceId(fFontMed);
            fontSize(7.0f);
            fillColor(accent(k, 0.85f));
            spacedText(cx, cy + 16.0f, 2.6f, small);
        }

        // ---- label + hint
#ifdef DEEPFIELD_DEV
        if (fDemoNoLabels)
            return; // store art sets its own type
#endif
        fontFaceId(fFontMed);
        fontSize(12.5f);
        fillColor(rgba(226, 229, 250, 0.95f));
        spacedText(cx, cy + R + 44.0f, 5.0f, k.label);

        const char* hint = k.hint;
        if (k.param == kParamShimmer)
            hint = kShimmerHints[modeOf(kParamShimmerMode, 3)];
        fontFaceId(fFontLight);
        fontSize(10.5f);
        fillColor(rgba(166, 172, 214, 0.95f));
        spacedText(cx, cy + R + 62.0f, 1.2f, hint);
        if (k.param == kParamShimmer) // the hint follows the mode: keep room for all of them
            for (const char* h : kShimmerHints)
                noteText(cx + 0.6f, cy + R + 62.0f, h);
    }

    // knob body: a small planet with a lit limb and a pointer notch
    void drawPlanet(const KnobDef& k, float cx, float cy, float R, float av, float lift, float notchIn, float notchOut)
    {
        beginPath();
        circle(cx, cy, R + 3.0f);
        fillPaint(radialGradient(cx, cy, R - 4.0f, R + 10.0f, rgba(0, 0, 0, 0.45f), rgba(0, 0, 0, 0.0f)));
        fill();

        beginPath();
        circle(cx, cy, R);
        fillPaint(radialGradient(cx - 0.32f * R, cy - 0.42f * R, 0.0f, 1.45f * R, rgba(38, 42, 78, 1.0f), rgba(6, 7, 17, 1.0f)));
        fill();

        beginPath();
        circle(cx, cy, R);
        fillPaint(radialGradient(cx - 0.45f * R, cy - 0.62f * R, 0.25f * R, 1.15f * R, accent(k, 0.10f + 0.04f * lift), accent(k, 0.0f)));
        fill();

        beginPath();
        circle(cx, cy, R - 0.5f);
        strokeWidth(1.0f);
        strokePaint(linearGradient(cx, cy - R, cx, cy + R, rgba(210, 215, 255, 0.30f + 0.12f * lift), rgba(210, 215, 255, 0.03f)));
        stroke();

        const float ca = std::cos(av), sa = std::sin(av);
        beginPath();
        moveTo(cx + ca * (R - notchIn), cy + sa * (R - notchIn));
        lineTo(cx + ca * (R - notchOut), cy + sa * (R - notchOut));
        strokeWidth(2.0f);
        strokeColor(accent(k, 0.85f));
        lineCap(ROUND);
        stroke();
    }

    // the twinkle panel's knobs; small = the glint envelope's (labels and values still line up with the others)
    void drawMiniKnob(const KnobDef& k, bool hot, bool small = false)
    {
        const float norm = clampf(fValues[k.param] * 0.01f, 0.0f, 1.0f);
        const float cx = k.cx, cy = k.cy, R = k.R;
        const float av = kArcStart + (kArcEnd - kArcStart) * norm;
        const float lift = hot ? 1.0f : 0.0f;

        const int dots = small ? 17 : 23;
        const float rDots = R + (small ? 9.0f : 12.0f);
        for (int j = 0; j < dots; ++j)
        {
            const float f = (float)j / (dots - 1);
            const float a = kArcStart + (kArcEnd - kArcStart) * f;
            const bool lit = f <= norm + 1e-4f && norm > 0.001f;
            beginPath();
            circle(cx + rDots * std::cos(a), cy + rDots * std::sin(a), lit ? (small ? 1.0f : 1.1f) : (small ? 0.75f : 0.8f));
            fillColor(lit ? accent(k, 0.85f) : rgba(200, 205, 240, 0.16f + 0.08f * lift));
            fill();
        }

        const float rArc = R + (small ? 4.5f : 6.0f);
        beginPath();
        arc(cx, cy, rArc, kArcStart, kArcEnd, CW);
        strokeWidth(small ? 1.2f : 1.5f);
        strokeColor(rgba(200, 205, 240, 0.09f + 0.05f * lift));
        lineCap(ROUND);
        stroke();
        if (norm > 0.002f)
        {
            beginPath();
            arc(cx, cy, rArc, kArcStart, av, CW);
            strokeWidth(small ? 1.6f : 1.9f);
            strokeColor(accent(k, 0.9f));
            stroke();
        }

        drawPlanet(k, cx, cy, R, av, lift, small ? 7.0f : 9.0f, small ? 2.8f : 3.5f);

        const float mx = cx + rArc * std::cos(av), my = cy + rArc * std::sin(av);
        const float gr = (small ? 5.5f : 7.0f) + (small ? 1.5f : 2.0f) * lift;
        beginPath();
        circle(mx, my, gr);
        fillPaint(radialGradient(mx, my, 0.0f, gr, accent(k, 0.5f), accent(k, 0.0f)));
        fill();
        beginPath();
        circle(mx, my, small ? 1.8f : 2.3f);
        fillColor(rgba(255, 255, 255, 0.95f));
        fill();

        char val[32];
        miniValueText(k.param, val, sizeof(val));
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontFaceId(fFontMed);
        fontSize(small ? 8.0f : 9.5f);
        fillColor(rgba(226, 229, 250, 0.92f));
        spacedText(cx, cy + R + (small ? 17.0f : 24.0f), small ? 2.0f : 3.5f, k.label);
        fontFaceId(fFontLight);
        fontSize(small ? 10.0f : 10.5f);
        fillColor(rgba(246, 200, 230, 0.9f));
        spacedText(cx, cy + R + (small ? 33.0f : 40.0f), 0.6f, val);
        noteBox(cx, cy + R + (small ? 33.0f : 40.0f), small ? 25.0f : 30.0f, 6.0f);
    }

    // The glint envelope as a little constellation above its knobs: attack, decay to the sustain level, a short hold,
    // release. Each segment's width follows its knob (the knobs are logarithmic, so this is a log time axis); the
    // segment under the mouse lights up.
    void drawEnvelope(bool on)
    {
        const float x0 = art::kEnvCurveX0, x1 = art::kEnvCurveX1, yTop = art::kEnvCurveY0, yBase = art::kEnvCurveY1;
        const float sus = clampf(fValues[kParamTwSustain] * 0.01f, 0.0f, 1.0f);
        const bool held = sus > 0.001f;
        const float wA = 6.0f + 62.0f * clampf(fValues[kParamTwAttack] * 0.01f, 0.0f, 1.0f);
        const float wD = 6.0f + 62.0f * clampf(fValues[kParamTwDecay] * 0.01f, 0.0f, 1.0f);
        const float wH = held ? 14.0f : 0.0f;
        const float wR = held ? 6.0f + 62.0f * clampf(fValues[kParamTwRelease] * 0.01f, 0.0f, 1.0f) : 0.0f;
        const float ys = yBase - (yBase - yTop) * sus;
        const float xa = x0 + wA, xd = xa + wD, xh = xd + wH, xr = xh + wR;
        const float e4 = std::exp(-4.0f), en = 1.0f / (1.0f - e4);
        auto expc = [&](float u) { return (std::exp(-4.0f * u) - e4) * en; }; // the engine's decay/release curve

        // points along the curve, segment by segment (0 attack, 1 decay, 2 hold, 3 release)
        float px[64], py[64];
        int seg[64], n = 0;
        auto add = [&](float x, float y, int sg) { if (n < 64) { px[n] = x; py[n] = y; seg[n] = sg; ++n; } };
        add(x0, yBase, 0);
        for (int i = 1; i <= 12; ++i) { const float u = i / 12.0f; add(x0 + wA * u, yBase - (yBase - yTop) * u * u * (3.0f - 2.0f * u), 0); }
        for (int i = 1; i <= 16; ++i) { const float u = i / 16.0f; add(xa + wD * u, ys + (yTop - ys) * expc(u), 1); }
        if (held)
        {
            add(xh, ys, 2);
            for (int i = 1; i <= 16; ++i) { const float u = i / 16.0f; add(xh + wR * u, yBase - (yBase - ys) * expc(u), 3); }
        }

        // baseline: the silence before and after
        beginPath();
        moveTo(x0, yBase);
        lineTo(x1, yBase);
        strokeWidth(1.0f);
        strokePaint(linearGradient(x0, yBase, x1, yBase, rgba(200, 205, 240, 0.16f), rgba(200, 205, 240, 0.03f)));
        stroke();

        // soft fill under the curve
        beginPath();
        moveTo(px[0], py[0]);
        for (int i = 1; i < n; ++i) lineTo(px[i], py[i]);
        lineTo(px[n - 1], yBase);
        closePath();
        fillPaint(linearGradient(0, yTop, 0, yBase, rgba(246, 152, 214, on ? 0.20f : 0.10f), rgba(246, 152, 214, 0.0f)));
        fill();

        // the curve: a faint wide glow, then the line; the hovered knob's segment brighter
        int hotSeg = -1;
        for (int i = 0; i < 4; ++i)
            if (fHover == kIdEnv + i || fDrag == (int)kEnv[i].param) hotSeg = i;
        if (hotSeg == 2 && !held) hotSeg = 1; // sustain 0: the decay runs to the bottom
        lineCap(ROUND);
        lineJoin(ROUND);
        for (int pass = 0; pass < 2; ++pass)
        {
            beginPath();
            moveTo(px[0], py[0]);
            for (int i = 1; i < n; ++i) lineTo(px[i], py[i]);
            strokeWidth(pass == 0 ? 4.0f : 1.3f);
            strokeColor(rgba(246, 152, 214, pass == 0 ? (on ? 0.12f : 0.06f) : (on ? 0.85f : 0.5f)));
            stroke();
        }
        if (hotSeg >= 0)
        {
            beginPath();
            bool started = false;
            for (int i = 1; i < n; ++i)
            {
                if (seg[i] != hotSeg) continue;
                if (!started) { moveTo(px[i - 1], py[i - 1]); started = true; }
                lineTo(px[i], py[i]);
            }
            if (started)
            {
                strokeWidth(2.2f);
                strokeColor(rgba(255, 226, 244, 0.95f));
                stroke();
            }
        }

        // stars at the corners: peak, sustain, release start, end
        const float sx[4] = { xa, xd, xh, xr }, sy[4] = { yTop, ys, ys, yBase };
        for (int i = 0; i < 4; ++i)
        {
            if (!held && i >= 2) break;
            beginPath();
            circle(sx[i], sy[i], 5.0f);
            fillPaint(radialGradient(sx[i], sy[i], 0.0f, 5.0f, rgba(246, 152, 214, on ? 0.45f : 0.25f), rgba(246, 152, 214, 0.0f)));
            fill();
            beginPath();
            circle(sx[i], sy[i], 1.5f);
            fillColor(rgba(255, 236, 248, on ? 0.95f : 0.6f));
            fill();
        }
    }

    // The twinkle panel: a faint glass plate tied to the Twinkle knob, its knobs joined like a constellation.
    void drawTwinklePanel()
    {
        const float x0 = art::kPanelX0, y0 = art::kPanelY0, x1 = art::kPanelX1, y1 = art::kPanelY1;
        const float tx = art::kMainX[4];
        const bool on = fValues[kParamTwinkle] > 0.5f;

        beginPath();
        roundedRect(x0, y0, x1 - x0, y1 - y0, 14.0f);
        fillPaint(linearGradient(0, y0, 0, y1, rgba(28, 20, 48, 0.30f), rgba(10, 8, 24, 0.42f)));
        fill();
        strokeWidth(1.0f);
        strokeColor(rgba(246, 152, 214, on ? 0.20f : 0.11f));
        stroke();

        // tether from the Twinkle knob's hint down to the panel
        beginPath();
        moveTo(tx, 340.0f);
        lineTo(tx, y0);
        strokeWidth(1.0f);
        strokePaint(linearGradient(tx, 340.0f, tx, y0, rgba(246, 152, 214, 0.0f), rgba(246, 152, 214, on ? 0.45f : 0.22f)));
        stroke();
        beginPath();
        circle(tx, y0, 2.2f);
        fillColor(rgba(255, 220, 240, on ? 0.9f : 0.45f));
        fill();

        // constellation line through the four knobs and on to the interval buttons
        const float pts[5][2] = { { art::kMiniX[0], art::kMiniY }, { art::kMiniX[1], art::kMiniY },
                                  { art::kMiniX[2], art::kMiniY }, { art::kMiniX[3], art::kMiniY },
                                  { art::kTwModeX, art::kMiniY - 3.0f } };
        for (int i = 0; i < 4; ++i)
        {
            const float ax = pts[i][0], ay = pts[i][1], bx = pts[i + 1][0], by = pts[i + 1][1];
            const float len = std::sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
            const float ux = (bx - ax) / len, uy = (by - ay) / len;
            const float s0 = art::kMiniR + 16.0f, s1 = i == 3 ? 52.0f : art::kMiniR + 16.0f;
            if (len <= s0 + s1) continue;
            beginPath();
            moveTo(ax + ux * s0, ay + uy * s0);
            lineTo(bx - ux * s1, by - uy * s1);
            strokeWidth(0.8f);
            strokeColor(rgba(246, 152, 214, on ? 0.30f : 0.16f));
            stroke();
        }
        // and a shorter one through the envelope knobs
        for (int i = 0; i < 3; ++i)
        {
            const float s0 = art::kEnvR + 12.0f, ax = art::kEnvX[i] + s0, bx = art::kEnvX[i + 1] - s0;
            if (bx <= ax) continue;
            beginPath();
            moveTo(ax, art::kEnvY);
            lineTo(bx, art::kEnvY);
            strokeWidth(0.8f);
            strokeColor(rgba(246, 152, 214, on ? 0.30f : 0.16f));
            stroke();
        }

        // a faint divider between the glint envelope and the echoes & tone, fading out at both ends
        {
            const float dx = 0.5f * (art::kEnvX[3] + art::kMiniX[0]) - 3.0f;
            const float ya = y0 + 30.0f, ym = 0.5f * (y0 + y1) + 10.0f, yb = y1 - 14.0f;
            const Color mid = rgba(246, 152, 214, on ? 0.22f : 0.12f), none = rgba(246, 152, 214, 0.0f);
            strokeWidth(1.0f);
            beginPath();
            moveTo(dx, ya);
            lineTo(dx, ym);
            strokePaint(linearGradient(dx, ya, dx, ym, none, mid));
            stroke();
            beginPath();
            moveTo(dx, ym);
            lineTo(dx, yb);
            strokePaint(linearGradient(dx, ym, dx, yb, mid, none));
            stroke();
        }

        drawEnvelope(on);

        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fontFaceId(fFontMed);
        fontSize(9.5f);
        fillColor(rgba(246, 152, 214, on ? 0.95f : 0.6f));
        textLetterSpacing(4.0f);
        text(x0 + 22.0f, y0 + 19.0f, "TWINKLE", nullptr);
        noteText(x0 + 22.0f, y0 + 19.0f, "TWINKLE");
        fontFaceId(fFontLight);
        fontSize(9.5f);
        fillColor(rgba(176, 182, 226, 0.75f));
        textLetterSpacing(1.0f);
        text(x0 + 116.0f, y0 + 19.0f, "glint envelope, echoes & tone", nullptr);
        noteText(x0 + 116.0f, y0 + 19.0f, "glint envelope, echoes & tone");

        // interval label under the mode buttons
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontFaceId(fFontMed);
        fontSize(9.5f);
        fillColor(rgba(226, 229, 250, 0.92f));
        spacedText(art::kTwModeX, art::kMiniY + art::kMiniR + 24.0f, 3.5f, "INTERVAL");
        fontFaceId(fFontLight);
        fontSize(10.5f);
        fillColor(rgba(246, 200, 230, 0.9f));
        spacedText(art::kTwModeX, art::kMiniY + art::kMiniR + 40.0f, 1.5f, kTwinkleModeNames[modeOf(kParamTwMode, 4)]);
        noteBox(art::kTwModeX, art::kMiniY + art::kMiniR + 40.0f, 36.0f, 6.0f);
    }

    void drawPill(int i)
    {
        const PillDef& p = kPills[i];
        const bool sel = modeOf(p.param, p.param == kParamTwMode ? 4 : 3) == p.value;
        const bool hot = fHover == kIdPill + i;
        const bool gold = p.param == kParamShimmerMode;
        const int r = gold ? 255 : 246, g = gold ? 208 : 152, b = gold ? 140 : 214;

        beginPath();
        roundedRect(p.x, p.y, p.w, p.h, p.h * 0.5f);
        if (sel)
        {
            fillColor(rgba(r, g, b, 0.20f));
            fill();
        }
        else
        {
            fillColor(rgba(8, 9, 22, 0.85f));
            fill();
        }
        strokeWidth(1.0f);
        strokeColor(sel ? rgba(r, g, b, 0.85f) : rgba(200, 205, 240, hot ? 0.40f : 0.18f));
        stroke();

        const float cx = p.x + p.w * 0.5f, cy = p.y + p.h * 0.5f;
        const Color ink = sel ? rgba(255, 250, 240, 0.97f) : rgba(200, 205, 240, hot ? 0.85f : 0.55f);
        if (p.icon == 0)
        {
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fontFaceId(fFontMed);
            fontSize(9.0f);
            fillColor(ink);
            spacedText(cx, cy + 0.5f, 1.2f, p.text);
            return;
        }
        auto tri = [&](float x, float y, float s, bool up) {
            beginPath();
            if (up) { moveTo(x, y - s); lineTo(x + s * 1.05f, y + s * 0.75f); lineTo(x - s * 1.05f, y + s * 0.75f); }
            else    { moveTo(x, y + s); lineTo(x + s * 1.05f, y - s * 0.75f); lineTo(x - s * 1.05f, y - s * 0.75f); }
            closePath();
            fillColor(ink);
            fill();
        };
        if (p.icon == 1) tri(cx, cy + 0.5f, 4.6f, true);
        else if (p.icon == 2) tri(cx, cy - 0.5f, 4.6f, false);
        else { tri(cx - 5.5f, cy + 0.5f, 3.6f, true); tri(cx + 5.5f, cy - 0.5f, 3.6f, false); }
    }

    // Freeze: a six-armed crystal in a ring; lit and slowly turning while the tail is held.
    void drawFreeze(float t)
    {
        const float cx = art::kFreezeX, cy = art::kFreezeY, R = art::kFreezeR;
        const float on = fFrozenGlow;
        const bool hot = fHover == kIdFreeze;

        if (on > 0.01f)
        {
            const float pulse = 0.85f + 0.15f * std::sin(t * 2.0f);
            beginPath();
            circle(cx, cy, R * 2.2f);
            fillPaint(radialGradient(cx, cy, R * 0.6f, R * 2.2f, rgba(160, 220, 255, 0.22f * on * pulse), rgba(160, 220, 255, 0.0f)));
            fill();
        }

        beginPath();
        circle(cx, cy, R);
        fillPaint(radialGradient(cx - 0.3f * R, cy - 0.4f * R, 0.0f, 1.4f * R,
                                 rgba((int)(30 + 40 * on), (int)(38 + 70 * on), (int)(70 + 80 * on), 1.0f), rgba(6, 8, 18, 1.0f)));
        fill();
        strokeWidth(1.2f);
        strokeColor(rgba(170, 225, 255, 0.25f + 0.15f * (hot ? 1.0f : 0.0f) + 0.6f * on));
        stroke();

        // crystal
        const float rot = on * t * 0.25f;
        const float arm = R * 0.55f;
        const Color ink = rgba(225, 245, 255, 0.45f + 0.15f * (hot ? 1.0f : 0.0f) + 0.5f * on);
        lineCap(ROUND);
        strokeWidth(1.4f);
        strokeColor(ink);
        for (int k = 0; k < 6; ++k)
        {
            const float a = rot + kPiF * 0.5f + (float)k * kPiF / 3.0f;
            const float ux = std::cos(a), uy = std::sin(a);
            beginPath();
            moveTo(cx + ux * 2.5f, cy + uy * 2.5f);
            lineTo(cx + ux * arm, cy + uy * arm);
            stroke();
            // little side branches
            const float bx = cx + ux * arm * 0.62f, by = cy + uy * arm * 0.62f;
            for (int sgn = -1; sgn <= 1; sgn += 2)
            {
                const float ba = a + sgn * 0.75f;
                beginPath();
                moveTo(bx, by);
                lineTo(bx + std::cos(ba) * 4.2f, by + std::sin(ba) * 4.2f);
                stroke();
            }
        }

        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontFaceId(fFontMed);
        fontSize(12.0f);
        fillColor(rgba(226, 229, 250, 0.95f));
        spacedText(cx, cy + R + 22.0f, 5.0f, "FREEZE");
        fontFaceId(fFontLight);
        fontSize(10.5f);
        fillColor(on > 0.5f ? rgba(180, 228, 255, 0.95f) : rgba(166, 172, 214, 0.95f));
        spacedText(cx, cy + R + 40.0f, 1.2f, on > 0.5f ? "holding the tail" : "hold the tail");
        noteText(cx + 0.6f, cy + R + 40.0f, "holding the tail");
    }

    // ---------------------------------------------------------------------------------------------------- input

    // DPF hands the top-level UI raw window pixels; only sub-widgets get them divided by the display scale.
    // Convert with the same factor DPF uses for drawing: current window size / logical size.
    double inputScale() const
    {
        const DGL_NAMESPACE::Size<uint> sz = getWindow().getSize();
        if (sz.getWidth() == 0 || sz.getHeight() == 0)
            return 1.0;
        const double sx = sz.getWidth() / (double)art::kW;
        const double sy = sz.getHeight() / (double)art::kH;
        const double f = sx < sy ? sx : sy;
        return f > 0.25 ? f : 1.0;
    }

    // id of whatever is under (x, y), or -1
    int hitTest(double x, double y) const
    {
        for (int i = 0; i < 5; ++i)
        {
            const double dx = x - kBig[i].cx, dy = y - kBig[i].cy, r = kBig[i].R + 28.0;
            if (dx * dx + dy * dy <= r * r) return kIdBig + i;
        }
        for (int i = 0; i < 4; ++i)
        {
            const double dx = x - kMini[i].cx, dy = y - kMini[i].cy, r = kMini[i].R + 17.0;
            if (dx * dx + dy * dy <= r * r) return kIdMini + i;
        }
        for (int i = 0; i < 4; ++i)
        {
            const double dx = x - kEnv[i].cx, dy = y - kEnv[i].cy, r = kEnv[i].R + 12.0;
            if (dx * dx + dy * dy <= r * r) return kIdEnv + i;
        }
        for (int i = 0; i < 7; ++i)
        {
            const PillDef& p = kPills[i];
            if (x >= p.x - 2 && x <= p.x + p.w + 2 && y >= p.y - 3 && y <= p.y + p.h + 3) return kIdPill + i;
        }
        {
            const double dx = x - art::kFreezeX, dy = y - art::kFreezeY, r = art::kFreezeR + 8.0;
            if (dx * dx + dy * dy <= r * r) return kIdFreeze;
        }
        return -1;
    }

    static bool isKnobId(int id)
    {
        return (id >= kIdBig && id < kIdBig + 5) || (id >= kIdMini && id < kIdMini + 4) || (id >= kIdEnv && id < kIdEnv + 4);
    }
    static uint32_t knobParam(int id)
    {
        if (id >= kIdEnv) return kEnv[id - kIdEnv].param;
        return id < kIdMini ? kBig[id - kIdBig].param : kMini[id - kIdMini].param;
    }

    void setFromUI(uint32_t i, float value)
    {
        value = clampf(value, 0.0f, paramMax(i));
        if (isDiscreteParam(i))
            value = std::floor(value + 0.5f);
        if (value == fValues[i])
            return;
        fValues[i] = value;
        setParameterValue(i, value);
        repaint();
    }

    // one host gesture around a single change (clicks, resets, scroll steps)
    void setWithGesture(uint32_t i, float value)
    {
        editParameter(i, true);
        setFromUI(i, value);
        editParameter(i, false);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button != 1)
            return false;

        const double sc = inputScale();
        if (ev.press)
        {
            const int id = hitTest(ev.pos.getX() / sc, ev.pos.getY() / sc);
            if (id < 0)
                return false;

            if (id >= kIdPill && id < kIdPill + 7)
            {
                setWithGesture(kPills[id - kIdPill].param, (float)kPills[id - kIdPill].value);
                return true;
            }
            if (id == kIdFreeze)
            {
                setWithGesture(kParamFreeze, fValues[kParamFreeze] > 0.5f ? 0.0f : 1.0f);
                return true;
            }

            const uint32_t param = knobParam(id);
            const auto now = std::chrono::steady_clock::now();
            const bool dbl = id == fLastClickId && now - fLastClick < std::chrono::milliseconds(450);
            fLastClick = now;
            fLastClickId = id;

#ifdef DISTRHO_OS_MAC
            const uint resetMods = kModifierControl | kModifierSuper; // Mac users expect Cmd+click
#else
            const uint resetMods = kModifierControl;
#endif
            if (dbl || (ev.mod & resetMods))
            {
                setWithGesture(param, kParamDefaults[param]); // reset to default
                fLastClickId = -1;
                return true;
            }

            fDrag = (int)param;
            fLastY = ev.pos.getY() / sc;
            editParameter(param, true);
            repaint();
            return true;
        }

        if (fDrag >= 0)
        {
            editParameter((uint32_t)fDrag, false);
            fDrag = -1;
            repaint();
            return true;
        }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = inputScale();
        if (fDrag >= 0)
        {
            const double y = ev.pos.getY() / sc;
            const float perPixel = (ev.mod & kModifierShift) ? 0.08f : 0.45f; // % per pixel; shift = fine
            setFromUI((uint32_t)fDrag, fValues[fDrag] + (float)(fLastY - y) * perPixel);
            fLastY = y;
            return true;
        }

        const int h = hitTest(ev.pos.getX() / sc, ev.pos.getY() / sc);
        if (h != fHover)
        {
            fHover = h;
            repaint();
        }
        return false;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const double sc = inputScale();
        const int id = hitTest(ev.pos.getX() / sc, ev.pos.getY() / sc);
        if (!isKnobId(id))
            return false;
        const uint32_t param = knobParam(id);
        const float step = (ev.mod & kModifierShift) ? 0.5f : 2.0f;
        editParameter(param, true);
        setFromUI(param, fValues[param] + (float)ev.delta.getY() * step);
        editParameter(param, false);
        return true;
    }

private:
    void ensureImages()
    {
        float sc = clampf((float)getScaleFactor(), 1.0f, 3.0f);
        int bgFlags = 0;
#ifdef DEEPFIELD_DEV
        if (fDemoImageScale > 0.0f)
        {
            sc = fDemoImageScale;
            bgFlags = IMAGE_GENERATE_MIPMAPS;
        }
#endif
        ArtCache& cache = artCache();
        if (cache.scale != sc)
        {
            // draw the face once (it is drawn over straight away) only to note where its lettering sits; the sky then
            // leaves out the stars that would touch a letter. Needs an open NanoVG frame, as in onNanoDisplay.
            std::vector<art::Rect> boxes;
            fTextBoxes = &boxes;
            save();
            drawScene(0.0f, 0.0f);
            restore();
            fTextBoxes = nullptr;
            cache.background = art::renderBackground(sc, &cache.twinkle, &boxes);
            if (cache.drift.rgba.empty())
                cache.drift = art::renderDriftLayer(256);
            cache.scale = sc;
            fBg.reset();
        }
        if (!fBg)
            fBg.reset(new NanoImage(createImageFromRGBA((uint)cache.background.w, (uint)cache.background.h,
                                                        cache.background.rgba.data(), bgFlags)));
        if (!fDrift)
            fDrift.reset(new NanoImage(createImageFromRGBA(256, 256, cache.drift.rgba.data(), IMAGE_REPEAT_X | IMAGE_REPEAT_Y)));
    }

    float fValues[kParamCount];
    FontId fFontThin = -1, fFontLight = -1, fFontMed = -1;
    std::vector<art::Rect>* fTextBoxes = nullptr; // set while measuring the lettering (see noteText)
    std::unique_ptr<NanoImage> fBg, fDrift; // destroyed before the NanoVG context (base class)

    int fHover = -1, fDrag = -1, fLastClickId = -1;
    double fLastY = 0.0;
    std::chrono::steady_clock::time_point fStart, fLastClick, fLastFrame;
    float fGlow = 0.0f, fFrozenGlow = 0.0f, fDriftPos = 0.0f;
#ifdef DEEPFIELD_DEV
    bool fDevApplied = false;
#include "demo/DemoRender.inc"
#endif

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeepFieldUI)
};

UI* createUI()
{
    return new DeepFieldUI();
}

END_NAMESPACE_DISTRHO
