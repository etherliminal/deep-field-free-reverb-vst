#pragma once

#include "DistrhoPlugin.hpp"
#include "DeepFieldDSP.hpp"

#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#define DEEPFIELD_HAVE_SSE 1
#elif defined(__aarch64__) || defined(__arm64__)
#define DEEPFIELD_HAVE_ARM64_FPCR 1 // Apple Silicon and 64-bit ARM Linux
#endif

START_NAMESPACE_DISTRHO

// The first four keep their v1.0/1.1 positions so saved FL projects load with the same knob values; later additions
// only ever go on the end (v1.3: the twinkle envelope).
enum DeepFieldParams : uint32_t {
    kParamDepth = 0,
    kParamMovement,
    kParamShimmer,
    kParamTwinkle,
    kParamBloom,
    kParamFreeze,
    kParamShimmerMode,
    kParamTwReverb,
    kParamTwDelay,
    kParamTwEchoes,
    kParamTwCutoff,
    kParamTwMode,
    kParamTwAttack,
    kParamTwDecay,
    kParamTwSustain,
    kParamTwRelease,
    kParamCount
};

// host-facing values: continuous controls are 0..100 % (the UI shows seconds / ms / Hz), modes are 0..N-1, freeze 0/1
static constexpr float kParamDefaults[kParamCount] = {
    60.0f, // depth (21 s)
    40.0f, // movement
    0.0f,  // shimmer
    0.0f,  // twinkle
    40.0f, // bloom
    0.0f,  // freeze
    0.0f,  // shimmer mode: octave up
    35.0f, // twinkle reverb send
    57.0f, // twinkle delay (~375 ms)
    30.0f, // twinkle echoes
    80.0f, // twinkle cutoff (~10.5 kHz)
    0.0f,  // twinkle mode: octaves
    30.0f, // twinkle attack (~10 ms)
    45.0f, // twinkle decay (~150 ms)
    25.0f, // twinkle sustain (25 %)
    53.0f, // twinkle release (~300 ms)
};

inline bool isDiscreteParam(uint32_t i) { return i == kParamFreeze || i == kParamShimmerMode || i == kParamTwMode; }
inline float paramMax(uint32_t i)
{
    switch (i)
    {
    case kParamFreeze: return 1.0f;
    case kParamShimmerMode: return (float)(deepfield::kShimmerModeCount - 1);
    case kParamTwMode: return (float)(deepfield::kTwinkleModeCount - 1);
    default: return 100.0f;
    }
}

class DeepFieldPlugin : public Plugin
{
public:
    DeepFieldPlugin()
        : Plugin(kParamCount, 0, 0)
    {
        for (uint32_t i = 0; i < kParamCount; ++i)
            fValues[i] = kParamDefaults[i];
        pushParams();
        fEngine.setSampleRate(getSampleRate());
    }

    // read by the UI through DISTRHO_PLUGIN_WANT_DIRECT_ACCESS (just an atomic float)
    float getWetLevel() const noexcept { return fEngine.getLevel(); }

protected:
    const char* getLabel() const override { return "DeepField"; }
    const char* getDescription() const override
    {
        return "Deep space reverb: very long, slowly blooming, morphing tails with octave shimmer and twinkling star glints.";
    }
    const char* getMaker() const override { return "EtherLiminal"; }
    const char* getLicense() const override { return "MIT"; }
    uint32_t getVersion() const override { return d_version(1, 3, 1); }
    int64_t getUniqueId() const override { return d_cconst('D', 'p', 'F', 'd'); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override
    {
        port.groupId = kPortGroupStereo;
        Plugin::initAudioPort(input, index, port);
    }

    void initParameter(uint32_t index, Parameter& p) override
    {
        p.hints = kParameterIsAutomatable;
        p.unit = "%";
        p.ranges.min = 0.0f;
        p.ranges.max = paramMax(index);
        p.ranges.def = kParamDefaults[index];

        switch (index)
        {
        case kParamDepth:
            p.name = "Depth";
            p.symbol = "depth";
            p.description = "Decay time, 1.5 s to 120 s (logarithmic). Deeper also sounds more distant.";
            break;
        case kParamMovement:
            p.name = "Movement";
            p.symbol = "movement";
            p.description = "The tail morphs and moves: formant colours sweep, the low, mid and high bands swell, ebb "
                            "and wander across the stereo field, the top end breathes. No pitch wobble.";
            break;
        case kParamShimmer:
            p.name = "Shimmer";
            p.symbol = "shimmer";
            p.description = "Octave feedback that blooms through the tail (direction set by Shimmer Mode).";
            break;
        case kParamTwinkle:
            p.name = "Twinkle";
            p.symbol = "twinkle";
            p.description = "Star glints: short pitched grains picked out of the tail and scattered in stereo.";
            break;
        case kParamBloom:
            p.name = "Bloom";
            p.symbol = "bloom";
            p.description = "How slowly the reverb swells in: each sound keeps flowing into the reverb, louder and "
                            "louder, for up to 6 seconds (about 1 s at 40 %). Also pre-delay and fewer early reflections.";
            break;
        case kParamFreeze:
            p.name = "Freeze";
            p.symbol = "freeze";
            p.unit = "";
            p.hints |= kParameterIsBoolean | kParameterIsInteger;
            p.description = "Hold the current tail forever (new input is ignored) so you can play over it.";
            break;
        case kParamShimmerMode: {
            p.name = "Shimmer Mode";
            p.symbol = "shimmer_mode";
            p.unit = "";
            p.hints |= kParameterIsInteger;
            p.description = "Octave up, octave down, or both (up in the loop plus a sub-octave layer).";
            ParameterEnumerationValue* const v = new ParameterEnumerationValue[3];
            v[0].value = 0.0f; v[0].label = "Octave up";
            v[1].value = 1.0f; v[1].label = "Octave down";
            v[2].value = 2.0f; v[2].label = "Up + down";
            p.enumValues.count = 3;
            p.enumValues.restrictedMode = true;
            p.enumValues.values = v;
            break;
        }
        case kParamTwReverb:
            p.name = "Twinkle Reverb";
            p.symbol = "tw_reverb";
            p.description = "How much of the glints (and their echoes) is sent back into the reverb.";
            break;
        case kParamTwDelay:
            p.name = "Twinkle Delay";
            p.symbol = "tw_delay";
            p.description = "Echo time for the glints, 60 ms to 1.5 s (logarithmic).";
            break;
        case kParamTwEchoes:
            p.name = "Twinkle Echoes";
            p.symbol = "tw_echoes";
            p.description = "Echo level and feedback for the glints (ping-pong). 0 = no echoes.";
            break;
        case kParamTwCutoff:
            p.name = "Twinkle Cutoff";
            p.symbol = "tw_cutoff";
            p.description = "Low-pass cutoff for the glints and their echoes, 1.2 kHz to 18 kHz (logarithmic).";
            break;
        case kParamTwMode: {
            p.name = "Twinkle Mode";
            p.symbol = "tw_mode";
            p.unit = "";
            p.hints |= kParameterIsInteger;
            p.description = "Interval of the glints above the tail.";
            ParameterEnumerationValue* const v = new ParameterEnumerationValue[4];
            v[0].value = 0.0f; v[0].label = "Octaves";
            v[1].value = 1.0f; v[1].label = "Fifths";
            v[2].value = 2.0f; v[2].label = "Fourths";
            v[3].value = 3.0f; v[3].label = "Thirds";
            p.enumValues.count = 4;
            p.enumValues.restrictedMode = true;
            p.enumValues.values = v;
            break;
        }
        case kParamTwAttack:
            p.name = "Twinkle Attack";
            p.symbol = "tw_attack";
            p.description = "Glint envelope: how fast each glint rises, 1 ms to 2 s (logarithmic).";
            break;
        case kParamTwDecay:
            p.name = "Twinkle Decay";
            p.symbol = "tw_decay";
            p.description = "Glint envelope: fall from the peak to the sustain level, 10 ms to 4 s (logarithmic).";
            break;
        case kParamTwSustain:
            p.name = "Twinkle Sustain";
            p.symbol = "tw_sustain";
            p.description = "Glint envelope: the level each glint holds briefly after its decay (0 = a pure ping).";
            break;
        case kParamTwRelease:
            p.name = "Twinkle Release";
            p.symbol = "tw_release";
            p.description = "Glint envelope: fade-out from the sustain level, 10 ms to 6 s (logarithmic).";
            break;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        return index < kParamCount ? fValues[index] : 0.0f;
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index >= kParamCount)
            return;
        fValues[index] = value;
        pushParams();
    }

    void activate() override { fEngine.reset(); }

    void sampleRateChanged(double newSampleRate) override { fEngine.setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        // flush denormals to zero while we run (long tails decay into the denormal range)
#ifdef DEEPFIELD_HAVE_SSE
        const unsigned int oldCsr = _mm_getcsr();
        _mm_setcsr(oldCsr | 0x8040);
#elif defined(DEEPFIELD_HAVE_ARM64_FPCR)
        uint64_t oldFpcr;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(oldFpcr));
        __asm__ __volatile__("msr fpcr, %0" : : "r"(oldFpcr | (uint64_t(1) << 24))); // FZ bit
#endif
        fEngine.process(inputs[0], inputs[1], outputs[0], outputs[1], frames);
#ifdef DEEPFIELD_HAVE_SSE
        _mm_setcsr(oldCsr);
#elif defined(DEEPFIELD_HAVE_ARM64_FPCR)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(oldFpcr));
#endif
    }

private:
    static int toIndex(float v, int count)
    {
        const int i = (int)(v + 0.5f);
        return i < 0 ? 0 : (i >= count ? count - 1 : i);
    }

    void pushParams()
    {
        deepfield::Settings s;
        s.depth = fValues[kParamDepth] * 0.01f;
        s.movement = fValues[kParamMovement] * 0.01f;
        s.shimmer = fValues[kParamShimmer] * 0.01f;
        s.twinkle = fValues[kParamTwinkle] * 0.01f;
        s.bloom = fValues[kParamBloom] * 0.01f;
        s.freeze = fValues[kParamFreeze] > 0.5f;
        s.shimmerMode = toIndex(fValues[kParamShimmerMode], deepfield::kShimmerModeCount);
        s.twReverb = fValues[kParamTwReverb] * 0.01f;
        s.twDelay = fValues[kParamTwDelay] * 0.01f;
        s.twEchoes = fValues[kParamTwEchoes] * 0.01f;
        s.twCutoff = fValues[kParamTwCutoff] * 0.01f;
        s.twinkleMode = toIndex(fValues[kParamTwMode], deepfield::kTwinkleModeCount);
        s.twAttack = fValues[kParamTwAttack] * 0.01f;
        s.twDecay = fValues[kParamTwDecay] * 0.01f;
        s.twSustain = fValues[kParamTwSustain] * 0.01f;
        s.twRelease = fValues[kParamTwRelease] * 0.01f;
        fEngine.setSettings(s);
    }

    deepfield::Engine fEngine;
    float fValues[kParamCount];

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeepFieldPlugin)
};

END_NAMESPACE_DISTRHO
