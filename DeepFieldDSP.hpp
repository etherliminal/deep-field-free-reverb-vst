// Deep Field — deep space reverb engine (EtherLiminal)
//
// Signal flow (all wet, no dry path — use FL Studio's slot Mix knob or a send track):
//
//   in L/R -> input HP/LP -> x (1 - Freeze) -> long input line, read by the pre-delay tap and by 32 fixed "swell" taps
//          up to 6 s back (Bloom: how far back the taps reach and how the energy is spread over them; the spread rises
//          towards the end, so each sound keeps flowing into the tank, louder and louder, for up to 6 s)
//          -> (+ shimmer return + twinkle send) -> 16-ch diffuser -> Bloom "clouds" (two short 16-line networks in
//          series; feeding the tank through them smooths the swell, S-shaped) -> main tank
//   main tank: 16-line feedback delay network. Feedback = Hadamard followed by slowly turning Givens rotations
//          (Movement: the echo pattern itself morphs, with no pitch change), 3-band decay (Depth) whose top band
//          breathes (Movement). Delay lengths drift only by a few hundredths of a percent, so nothing detunes.
//   late out -> stereo swirl -> three drifting formant peaks per side -> three bands that each swell, ebb and wander
//          across the stereo field on their own slow cycles (all Movement; filters and gains only, so pitch-neutral) -> out
//   shimmer: late out -> phase-vocoder octave shifter -> back into the diffuser (up, or down). "Both" keeps the octave
//            up in the loop and adds the octave down as a sub layer on the output: with both directions inside the loop,
//            f -> 2f -> f lands on the same pitch in phase and whistles at the tank's resonances.
//   twinkle: grains read from the tail at a musical interval (Mode), each shaped by its own ADSR envelope
//            -> cutoff -> ping-pong echoes -> out, and (Reverb) sent back into the tank
//
// This header has no plugin-framework dependency so it can be tested offline.

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace deepfield {

static constexpr int   kCh  = 16;
static constexpr float kPi  = 3.14159265358979f;
static constexpr float kTau = 6.28318530717959f;

// ---------------------------------------------------------------------------------------------------------------------
// Parameter mapping (shared with the UI so the readouts match the sound)

static constexpr float kDecayMin = 1.5f;   // seconds at depth 0
static constexpr float kDecayMax = 120.0f; // seconds at depth 1
inline float depthToDecay(float depth01) { return kDecayMin * std::pow(kDecayMax / kDecayMin, depth01); }

// Bloom: pre-delay, the decay of the cloud that feeds the main tank (longer cloud = smoother swell), and the swell:
// how long each sound keeps flowing into the tank (0 s at Bloom 0, 1 s at 40 %, 6 s at 100 %).
inline float bloomToPreDelayMs(float b01) { return 20.0f + 280.0f * std::pow(b01, 1.2f); }
inline float bloomToCloudDecay(float b01) { return 0.3f + 5.2f * std::pow(b01, 1.5f); } // per cloud stage
static constexpr float kSwellMaxSec = 6.0f;
inline float bloomToSwellSec(float b01) { return kSwellMaxSec * b01 * b01; }

static constexpr float kTwDelayMinMs = 60.0f, kTwDelayMaxMs = 1500.0f;
inline float twDelayToMs(float x01) { return kTwDelayMinMs * std::pow(kTwDelayMaxMs / kTwDelayMinMs, x01); }
static constexpr float kTwCutoffMinHz = 1200.0f, kTwCutoffMaxHz = 18000.0f;
inline float twCutoffToHz(float x01) { return kTwCutoffMinHz * std::pow(kTwCutoffMaxHz / kTwCutoffMinHz, x01); }

// Twinkle glint envelope (ADSR). Times are logarithmic; sustain is a level, 0..1.
static constexpr float kTwAttackMinMs = 1.0f, kTwAttackMaxMs = 2000.0f;
static constexpr float kTwDecayMinMs = 10.0f, kTwDecayMaxMs = 4000.0f;
static constexpr float kTwReleaseMinMs = 10.0f, kTwReleaseMaxMs = 6000.0f;
inline float twAttackToMs(float x01) { return kTwAttackMinMs * std::pow(kTwAttackMaxMs / kTwAttackMinMs, x01); }
inline float twDecayToMs(float x01) { return kTwDecayMinMs * std::pow(kTwDecayMaxMs / kTwDecayMinMs, x01); }
inline float twReleaseToMs(float x01) { return kTwReleaseMinMs * std::pow(kTwReleaseMaxMs / kTwReleaseMinMs, x01); }

enum ShimmerMode : int { kShimmerUp = 0, kShimmerDown, kShimmerBoth, kShimmerModeCount };
enum TwinkleMode : int { kTwinkleOctaves = 0, kTwinkleFifths, kTwinkleFourths, kTwinkleThirds, kTwinkleModeCount };

// Everything the engine listens to. Continuous values are 0..1.
struct Settings {
    float depth = 0.6f, movement = 0.4f, shimmer = 0.0f, twinkle = 0.0f, bloom = 0.4f;
    float twReverb = 0.35f, twDelay = 0.57f, twEchoes = 0.3f, twCutoff = 0.8f;
    float twAttack = 0.30f, twDecay = 0.45f, twSustain = 0.25f, twRelease = 0.53f; // ~10 ms, 150 ms, 25 %, 300 ms
    int shimmerMode = kShimmerUp, twinkleMode = kTwinkleOctaves;
    bool freeze = false;
};

// ---------------------------------------------------------------------------------------------------------------------

// NaN/Inf test that survives -ffast-math (which lets the compiler assume std::isfinite is always true)
inline bool isNonFinite(float x)
{
    uint32_t bits;
    std::memcpy(&bits, &x, sizeof(bits));
    return (bits & 0x7f800000u) == 0x7f800000u;
}

inline uint32_t nextPow2(uint32_t v) { uint32_t p = 1; while (p < v) p <<= 1; return p; }
inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }

// Deterministic PRNG: every instance (and every session) sounds identical.
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9e3779b9u) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uniform() { return (float)(next() >> 8) * (1.0f / 16777216.0f); } // [0, 1)
};

// Very slow sine LFO with an explicit phase, so its speed can change without jumps
struct SlowLfo {
    float hz = 0.05f, phase = 0.0f, phase0 = 0.0f;
    void init(float h, float p) { hz = h; phase = phase0 = p; }
    void reset() { phase = phase0; }
    float step(float dt)
    {
        phase += kTau * hz * dt;
        if (phase >= kTau) phase -= kTau;
        return std::sin(phase);
    }
};

class DelayLine {
public:
    void init(uint32_t maxDelay)
    {
        buf.assign(nextPow2(maxDelay + 8), 0.0f);
        mask = (uint32_t)buf.size() - 1;
        pos = 0;
    }
    void clear() { std::fill(buf.begin(), buf.end(), 0.0f); pos = 0; }

    inline void write(float x) { buf[pos] = x; pos = (pos + 1) & mask; }

    // d >= 1: the sample written d writes ago (d == 1 is the most recent write)
    inline float read(uint32_t d) const { return buf[(pos - d) & mask]; }

    inline float readLinear(float d) const
    {
        const uint32_t i = (uint32_t)d;
        const float f = d - (float)i;
        const float a = read(i), b = read(i + 1);
        return a + (b - a) * f;
    }

    // 4-point cubic Hermite; requires d >= 2
    inline float readCubic(float d) const
    {
        const uint32_t i = (uint32_t)d;
        const float f = d - (float)i;
        const float x0 = read(i - 1), x1 = read(i), x2 = read(i + 1), x3 = read(i + 2);
        const float c1 = 0.5f * (x2 - x0);
        const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
        const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
        return ((c3 * f + c2) * f + c1) * f + x1;
    }

private:
    std::vector<float> buf;
    uint32_t mask = 0, pos = 0;
};

// In-place orthonormal Hadamard transform, N = 16
inline void hadamard16(float* x)
{
    for (int h = 1; h < kCh; h <<= 1)
        for (int i = 0; i < kCh; i += h << 1)
            for (int j = i; j < i + h; ++j)
            {
                const float a = x[j], b = x[j + h];
                x[j] = a + b;
                x[j + h] = a - b;
            }
    for (int i = 0; i < kCh; ++i)
        x[i] *= 0.25f;
}

// In-place Householder reflection I - 2/N * 11^T (orthogonal, cheap)
inline void householder16(float* x)
{
    float s = 0.0f;
    for (int i = 0; i < kCh; ++i)
        s += x[i];
    s *= 2.0f / kCh;
    for (int i = 0; i < kCh; ++i)
        x[i] -= s;
}

// RBJ biquad, transposed direct form II. Setters only touch the coefficients, so they can run while audio flows.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void setLowpass(double fs, double f, double q)
    {
        double cw, alpha;
        prep(fs, f, q, cw, alpha);
        const double a0 = 1.0 + alpha;
        b0 = (float)((1.0 - cw) * 0.5 / a0);
        b1 = (float)((1.0 - cw) / a0);
        b2 = b0;
        a1 = (float)(-2.0 * cw / a0);
        a2 = (float)((1.0 - alpha) / a0);
    }
    void setHighpass(double fs, double f, double q)
    {
        double cw, alpha;
        prep(fs, f, q, cw, alpha);
        const double a0 = 1.0 + alpha;
        b0 = (float)((1.0 + cw) * 0.5 / a0);
        b1 = (float)(-(1.0 + cw) / a0);
        b2 = b0;
        a1 = (float)(-2.0 * cw / a0);
        a2 = (float)((1.0 - alpha) / a0);
    }
    void setPeak(double fs, double f, double q, double gainDb)
    {
        double cw, alpha;
        prep(fs, f, q, cw, alpha);
        const double A = std::pow(10.0, gainDb / 40.0);
        const double a0 = 1.0 + alpha / A;
        b0 = (float)((1.0 + alpha * A) / a0);
        b1 = (float)(-2.0 * cw / a0);
        b2 = (float)((1.0 - alpha * A) / a0);
        a1 = b1;
        a2 = (float)((1.0 - alpha / A) / a0);
    }
    void clear() { z1 = z2 = 0; }

    inline float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    static void prep(double fs, double f, double q, double& cw, double& alpha)
    {
        f = std::min(f, fs * 0.45);
        const double w = 2.0 * 3.141592653589793 * f / fs;
        cw = std::cos(w);
        alpha = std::sin(w) / (2.0 * q);
    }
};

// One step of a multichannel diffuser: per-channel delays spread over a range, shuffle + polarity flip, Hadamard mix.
struct DiffuserStep {
    DelayLine line[kCh];
    uint32_t delay[kCh] = {};
    int perm[kCh] = {};
    float flip[kCh] = {};

    void init(double fs, float rangeSec, Rng& rng)
    {
        const float range = rangeSec * (float)fs;
        for (int c = 0; c < kCh; ++c)
        {
            const float lo = range * c / kCh, hi = range * (c + 1) / kCh;
            delay[c] = std::max<uint32_t>(1, (uint32_t)(lo + rng.uniform() * (hi - lo)));
            line[c].init(delay[c] + 1);
            flip[c] = (rng.next() & 1) ? -1.0f : 1.0f;
            perm[c] = c;
        }
        for (int c = kCh - 1; c > 0; --c) // Fisher-Yates
            std::swap(perm[c], perm[rng.next() % (uint32_t)(c + 1)]);
    }
    void clear() { for (auto& l : line) l.clear(); }

    inline void process(float* x)
    {
        float t[kCh];
        for (int c = 0; c < kCh; ++c)
        {
            t[c] = line[c].read(delay[c]);
            line[c].write(x[c]);
        }
        for (int c = 0; c < kCh; ++c)
            x[c] = t[perm[c]] * flip[c];
        hadamard16(x);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Radix-2 complex FFT (split real/imaginary arrays), unnormalised in both directions.

class FFT {
public:
    void init(int n)
    {
        size = n;
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        rev.assign(n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[i] = r;
        }
        cosT.resize(n / 2);
        sinT.resize(n / 2);
        for (int i = 0; i < n / 2; ++i)
        {
            const double a = 2.0 * 3.141592653589793 * i / n;
            cosT[i] = (float)std::cos(a);
            sinT[i] = (float)std::sin(a);
        }
    }

    void run(float* re, float* im, bool inverse) const
    {
        const int n = size;
        for (int i = 0; i < n; ++i)
        {
            const int j = rev[i];
            if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
        }
        const float sgn = inverse ? 1.0f : -1.0f;
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    const float wr = cosT[j * step], wi = sgn * sinT[j * step];
                    const int a = i + j, b = a + half;
                    const float xr = re[b] * wr - im[b] * wi;
                    const float xi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - xr;
                    im[b] = im[a] - xi;
                    re[a] += xr;
                    im[a] += xi;
                }
        }
    }

    int size = 0;

private:
    std::vector<int> rev;
    std::vector<float> cosT, sinT;
};

// ---------------------------------------------------------------------------------------------------------------------
// Shimmer pitch shifter: a phase vocoder with identity phase locking (each spectral peak carries its neighbours, so
// partials stay clean instead of going "phasey"). Octave up = stretch x2 then decimate x2, octave down = compress x2
// then interpolate x2; the resampling is folded into the inverse FFT size. Stereo: L and R share one complex FFT.
// Source band is limited in the spectrum (up: 180 Hz – 6.8 kHz in, down: 150 Hz – 9.5 kHz in), which doubles as
// anti-aliasing and keeps stacked octaves from turning shrill or muddy.

class SpectralShifter {
public:
    bool wantUp = false, wantDown = false;

    void init(double sampleRate)
    {
        N = sampleRate <= 50000.0 ? 2048 : (sampleRate <= 100000.0 ? 4096 : 8192);
        H = N / 8;
        K = N / 2;
        fwd.init(N);
        invUp.init(N / 2);
        invDn.init(2 * N);
        hann(winA, N);
        hann(winUp, N / 2);
        hann(winDn, 2 * N);

        const double binHz = sampleRate / N;
        wUp.assign(K + 1, 0.0f);
        wDn.assign(K + 1, 0.0f);
        kLo = K;
        kHi = 0;
        for (int k = 0; k <= K; ++k)
        {
            const double f = k * binHz;
            if (k < N / 4 - 2)
                wUp[k] = (float)(ramp(f, 180.0, 320.0) * (1.0 - ramp(f, 4800.0, 6800.0)));
            wDn[k] = (float)(ramp(f, 150.0, 260.0) * (1.0 - ramp(f, 7000.0, 9500.0)));
            if (wUp[k] > 0.0f || wDn[k] > 0.0f) { kLo = std::min(kLo, k); kHi = std::max(kHi, k); }
        }
        kLo = std::max(2, kLo - 3);
        kHi = std::min(K - 3, kHi + 3);

        inL.assign(N, 0.0f); inR.assign(N, 0.0f);
        outUpL.assign(H, 0.0f); outUpR.assign(H, 0.0f); outDnL.assign(H, 0.0f); outDnR.assign(H, 0.0f);
        accUpL.assign(N / 2, 0.0f); accUpR.assign(N / 2, 0.0f); accDnL.assign(2 * N, 0.0f); accDnR.assign(2 * N, 0.0f);
        re.assign(2 * N, 0.0f); im.assign(2 * N, 0.0f);
        for (Chan& c : ch)
            for (std::vector<float>* v : { &c.xr, &c.xi, &c.pr, &c.pi, &c.ur, &c.ui, &c.dr, &c.di, &c.pw })
                v->assign(K + 1, 0.0f);
        peaks.assign(K + 1, 0);
        clear();
    }

    void clear()
    {
        for (std::vector<float>* v : { &inL, &inR, &outUpL, &outUpR, &outDnL, &outDnR, &accUpL, &accUpR, &accDnL, &accDnR })
            std::fill(v->begin(), v->end(), 0.0f);
        for (Chan& c : ch)
        {
            for (std::vector<float>* v : { &c.pr, &c.pi, &c.ur, &c.ui, &c.dr, &c.di })
                std::fill(v->begin(), v->end(), 0.0f);
            c.havePrev = false;
        }
        upPrev = dnPrev = false;
        pos = 0;
    }

    int latency() const { return N; }

    inline void process(float xl, float xr, float& upL, float& upR, float& dnL, float& dnR)
    {
        inL[N - H + pos] = xl;
        inR[N - H + pos] = xr;
        upL = outUpL[pos];
        upR = outUpR[pos];
        dnL = outDnL[pos];
        dnR = outDnR[pos];
        if (++pos == H)
        {
            pos = 0;
            frame();
        }
    }

private:
    struct Chan {
        std::vector<float> xr, xi; // this frame's analysis spectrum
        std::vector<float> pr, pi; // previous analysis spectrum
        std::vector<float> ur, ui; // synthesis spectrum, octave up (doubles as last frame's, for phase propagation)
        std::vector<float> dr, di; // synthesis spectrum, octave down
        std::vector<float> pw;     // power
        bool havePrev = false;
    };

    static double ramp(double f, double a, double b)
    {
        if (f <= a) return 0.0;
        if (f >= b) return 1.0;
        return 0.5 - 0.5 * std::cos(3.141592653589793 * (f - a) / (b - a));
    }
    static void hann(std::vector<float>& w, int n)
    {
        w.resize(n);
        for (int i = 0; i < n; ++i)
            w[i] = (float)(0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * i / n));
    }

    void frame()
    {
        const bool doUp = wantUp, doDn = wantDown;
        if (doUp || doDn)
        {
            for (int i = 0; i < N; ++i)
            {
                re[i] = inL[i] * winA[i];
                im[i] = inR[i] * winA[i];
            }
            fwd.run(re.data(), im.data(), false);
            for (int k = kLo; k <= kHi; ++k)
            {
                const int nk = (N - k) & (N - 1);
                ch[0].xr[k] = 0.5f * (re[k] + re[nk]);
                ch[0].xi[k] = 0.5f * (im[k] - im[nk]);
                ch[1].xr[k] = 0.5f * (im[k] + im[nk]);
                ch[1].xi[k] = 0.5f * (re[nk] - re[k]);
            }
            for (Chan& c : ch)
                shift(c, doUp, doDn, doUp && upPrev, doDn && dnPrev);

            if (doUp)
            {
                const int M = N / 2;
                std::fill(re.begin(), re.begin() + M, 0.0f);
                std::fill(im.begin(), im.begin() + M, 0.0f);
                const int top = std::min(kHi, M / 2 - 1);
                for (int k = kLo; k <= top; ++k)
                    pack(k, M, ch[0].ur[k], ch[0].ui[k], ch[1].ur[k], ch[1].ui[k]);
                invUp.run(re.data(), im.data(), true);
                const float g = 1.0f / (1.5f * (float)N);
                for (int i = 0; i < M; ++i)
                {
                    const float w = winUp[i] * g;
                    accUpL[i] += re[i] * w;
                    accUpR[i] += im[i] * w;
                }
            }
            if (doDn)
            {
                const int M = 2 * N;
                std::fill(re.begin(), re.end(), 0.0f);
                std::fill(im.begin(), im.end(), 0.0f);
                for (int k = kLo; k <= kHi; ++k)
                    pack(k, M, ch[0].dr[k], ch[0].di[k], ch[1].dr[k], ch[1].di[k]);
                invDn.run(re.data(), im.data(), true);
                const float g = 1.0f / (6.0f * (float)N);
                for (int i = 0; i < M; ++i)
                {
                    const float w = winDn[i] * g;
                    accDnL[i] += re[i] * w;
                    accDnR[i] += im[i] * w;
                }
            }
        }
        else
        {
            for (Chan& c : ch)
                c.havePrev = false;
        }
        upPrev = doUp;
        dnPrev = doDn;

        hop(accUpL, outUpL);
        hop(accUpR, outUpR);
        hop(accDnL, outDnL);
        hop(accDnR, outDnR);
        std::memmove(inL.data(), inL.data() + H, sizeof(float) * (size_t)(N - H));
        std::memmove(inR.data(), inR.data() + H, sizeof(float) * (size_t)(N - H));
    }

    // two real spectra (L, R) -> one complex spectrum whose inverse is L + iR
    inline void pack(int k, int M, float a, float b, float c, float d)
    {
        re[k] = a - d;
        im[k] = b + c;
        re[M - k] = a + d;
        im[M - k] = c - b;
    }

    void hop(std::vector<float>& acc, std::vector<float>& out)
    {
        std::copy(acc.begin(), acc.begin() + H, out.begin());
        std::memmove(acc.data(), acc.data() + H, sizeof(float) * (acc.size() - (size_t)H));
        std::fill(acc.end() - H, acc.end(), 0.0f);
    }

    void shift(Chan& c, bool doUp, bool doDn, bool upOk, bool dnOk)
    {
        float maxP = 0.0f;
        for (int k = kLo; k <= kHi; ++k)
        {
            const float p = c.xr[k] * c.xr[k] + c.xi[k] * c.xi[k];
            c.pw[k] = p;
            maxP = std::max(maxP, p);
        }
        const float thr = std::max(maxP * 1e-7f, 1e-18f);
        int np = 0;
        for (int k = kLo + 2; k <= kHi - 2; ++k)
        {
            const float p = c.pw[k];
            if (p > thr && p > c.pw[k - 1] && p >= c.pw[k + 1] && p > c.pw[k - 2] && p >= c.pw[k + 2])
                peaks[np++] = k;
        }
        if (np == 0)
        {
            for (int k = kLo; k <= kHi; ++k)
                c.ur[k] = c.ui[k] = c.dr[k] = c.di[k] = 0.0f;
        }

        for (int i = 0; i < np; ++i)
        {
            const int p = peaks[i];
            const int lo = i == 0 ? kLo : (peaks[i - 1] + p) / 2 + 1;
            const int hi = i == np - 1 ? kHi : (p + peaks[i + 1]) / 2;
            const float am = std::sqrt(c.pw[p]);
            const float ar = c.xr[p] / am, ai = c.xi[p] / am; // analysis phasor at the peak

            // measured phase advance at the peak since the previous frame, as a unit phasor
            float er = 1.0f, ei = 0.0f;
            bool adv = false;
            if (c.havePrev)
            {
                const float qr = c.xr[p] * c.pr[p] + c.xi[p] * c.pi[p];
                const float qi = c.xi[p] * c.pr[p] - c.xr[p] * c.pi[p];
                const float qm = qr * qr + qi * qi;
                if (qm > 1e-36f)
                {
                    const float inv = 1.0f / std::sqrt(qm);
                    er = qr * inv;
                    ei = qi * inv;
                    adv = true;
                }
            }

            if (doUp)
            {
                float sr = ar, si = ai; // phase reset unless we can continue last frame's synthesis phase
                const float pr = c.ur[p], pi = c.ui[p], pm = pr * pr + pi * pi;
                if (adv && upOk && pm > 1e-36f)
                {
                    const float inv = 1.0f / std::sqrt(pm);
                    const float tr = er * er - ei * ei, ti = 2.0f * er * ei; // twice the advance (stretch x2)
                    sr = (pr * tr - pi * ti) * inv;
                    si = (pr * ti + pi * tr) * inv;
                }
                const float rr = sr * ar + si * ai, ri = si * ar - sr * ai; // synthesis phasor * conj(analysis)
                for (int k = lo; k <= hi; ++k)
                {
                    const float w = wUp[k];
                    c.ur[k] = w * (c.xr[k] * rr - c.xi[k] * ri);
                    c.ui[k] = w * (c.xr[k] * ri + c.xi[k] * rr);
                }
            }
            if (doDn)
            {
                float sr = ar, si = ai;
                const float pr = c.dr[p], pi = c.di[p], pm = pr * pr + pi * pi;
                if (adv && dnOk && pm > 1e-36f)
                {
                    // half the true advance needs it unwrapped: expected 2*pi*p*H/N (taken mod 4*pi) + deviation
                    const float expct = kTau * (float)(p & 15) * 0.125f;
                    float dev = std::atan2(ei, er) - expct;
                    dev -= kTau * std::floor(dev / kTau + 0.5f);
                    const float half = 0.5f * (expct + dev);
                    const float hr = std::cos(half), hs = std::sin(half);
                    const float inv = 1.0f / std::sqrt(pm);
                    sr = (pr * hr - pi * hs) * inv;
                    si = (pr * hs + pi * hr) * inv;
                }
                const float rr = sr * ar + si * ai, ri = si * ar - sr * ai;
                for (int k = lo; k <= hi; ++k)
                {
                    const float w = wDn[k];
                    c.dr[k] = w * (c.xr[k] * rr - c.xi[k] * ri);
                    c.di[k] = w * (c.xr[k] * ri + c.xi[k] * rr);
                }
            }
        }

        for (int k = kLo; k <= kHi; ++k)
        {
            c.pr[k] = c.xr[k];
            c.pi[k] = c.xi[k];
        }
        c.havePrev = true;
    }

    int N = 2048, H = 256, K = 1024, kLo = 2, kHi = 100, pos = 0;
    bool upPrev = false, dnPrev = false;
    FFT fwd, invUp, invDn;
    std::vector<float> winA, winUp, winDn, wUp, wDn;
    std::vector<float> inL, inR, outUpL, outUpR, outDnL, outDnR, accUpL, accUpR, accDnL, accDnR, re, im;
    std::vector<int> peaks;
    Chan ch[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Twinkle: short grains read from the late tail at a musical interval above it (Mode), each shaped by an ADSR envelope
// (attack, decay to the sustain level, a short hold, release) and panned somewhere random. Then a cutoff filter and
// ping-pong echoes (the cutoff also darkens each repeat). Each glint varies its times a little (+-25 %), so they never
// sound stamped out. Loudness is roughly normalised for the envelope's length, so ADSR shapes the glints rather than
// turning the whole layer up or down.

class Twinkle {
public:
    int mode = kTwinkleOctaves;

    void init(double sampleRate)
    {
        fs = (float)sampleRate;
        // a transposed grain reads the tail faster than it is written, so it has to start (ratio - 1) x its length back
        buf.init((uint32_t)(kBufSec * sampleRate) + 64);
        maxDelay = (kBufSec - 0.02f) * fs;
        // 4th-order Butterworth before the grains read the tail at up to 4x speed (anti-aliasing)
        src[0].setLowpass(sampleRate, 6000.0, 0.5412);
        src[1].setLowpass(sampleRate, 6000.0, 1.3066);
        for (Biquad& b : hp)
            b.setHighpass(sampleRate, 420.0, 0.707);
        const uint32_t maxEcho = (uint32_t)(kTwDelayMaxMs * 0.001f * fs) + 16;
        echo[0].init(maxEcho);
        echo[1].init(maxEcho);
        echoHpCoef = 1.0f - std::exp(-kTau * 200.0f / fs);
        echoSmooth = 1.0f - std::exp(-1.0f / (0.12f * fs));
        setCutoff(twCutoffToHz(0.8f));
        echoTarget = echoTime = twDelayToMs(0.57f) * 0.001f * fs;
        setEnvelope(twAttackToMs(0.30f), twDecayToMs(0.45f), 0.25f, twReleaseToMs(0.53f));
        clear();
    }
    void clear()
    {
        buf.clear();
        for (Grain& g : grains) g.active = false;
        for (Biquad* b : { &src[0], &src[1], &hp[0], &hp[1], &lp[0], &lp[1], &fbLp[0], &fbLp[1] }) b->clear();
        echo[0].clear();
        echo[1].clear();
        echoHp[0] = echoHp[1] = 0.0f;
        echoTime = echoTarget;
        countdown = 0.0f;
    }

    void setCutoff(float hz)
    {
        for (int c = 0; c < 2; ++c)
        {
            lp[c].setLowpass(fs, hz, 0.707);
            fbLp[c].setLowpass(fs, hz, 0.707);
        }
    }
    void setEcho(float timeSamples, float feedback, float level, bool snap = false)
    {
        echoTarget = timeSamples;
        echoFb = feedback;
        echoLevel = level;
        if (snap) echoTime = timeSamples;
    }
    // envelope for glints spawned from now on (glints already playing keep theirs)
    void setEnvelope(float attackMs, float decayMs, float sustain01, float releaseMs)
    {
        envA = attackMs * 0.001f;
        envD = decayMs * 0.001f;
        envS = sustain01 < 0.0f ? 0.0f : (sustain01 > 1.0f ? 1.0f : sustain01);
        envR = releaseMs * 0.001f;
    }

    // mono tail in, stereo glints (with echoes) out. density in grains per second (0 = none).
    inline void process(float tailMono, float density, Rng& rng, float& outL, float& outR)
    {
        buf.write(src[1].process(src[0].process(tailMono)));

        if (density > 0.01f)
        {
            countdown -= 1.0f;
            if (countdown <= 0.0f)
            {
                spawn(rng);
                // exponential gaps: glints arrive irregularly, like real twinkling
                const float u = std::max(1e-4f, rng.uniform());
                countdown = -std::log(u) * fs / density;
            }
        }
        else
        {
            countdown = 0.0f;
        }

        float l = 0.0f, r = 0.0f;
        for (Grain& g : grains)
        {
            if (!g.active) continue;
            const float y = buf.readLinear(g.delay) * envelopeStep(g);
            g.delay -= g.step;
            l += y * g.gL;
            r += y * g.gR;
            if (g.delay < 2.0f) g.active = false;
        }
        const float gl = lp[0].process(hp[0].process(l));
        const float gr = lp[1].process(hp[1].process(r));

        // ping-pong echoes: each side's repeats cross to the other side, darkening as they go
        echoTime += (echoTarget - echoTime) * echoSmooth;
        const float eL = echo[0].readLinear(echoTime), eR = echo[1].readLinear(echoTime);
        float fL = fbLp[0].process(eR), fR = fbLp[1].process(eL);
        echoHp[0] += (fL - echoHp[0]) * echoHpCoef;
        echoHp[1] += (fR - echoHp[1]) * echoHpCoef;
        fL -= echoHp[0];
        fR -= echoHp[1];
        echo[0].write(gl + echoFb * fL);
        echo[1].write(gr + echoFb * fR);

        outL = gl + echoLevel * eL;
        outR = gr + echoLevel * eR;
    }

    // semitones above the tail for one glint; each mode leans on its interval, with octaves mixed in for sparkle
    static float pickInterval(int mode, float u)
    {
        switch (mode)
        {
        case kTwinkleFifths:  return u < 0.30f ? 7.0f : u < 0.65f ? 19.0f : u < 0.85f ? 12.0f : 24.0f;
        case kTwinkleFourths: return u < 0.30f ? 5.0f : u < 0.65f ? 17.0f : u < 0.85f ? 12.0f : 24.0f;
        case kTwinkleThirds:  return u < 0.30f ? 4.0f : u < 0.65f ? 16.0f : u < 0.85f ? 12.0f : 24.0f;
        default:              return u < 0.55f ? 12.0f : 24.0f;
        }
    }

    int activeGrains() const { int n = 0; for (const Grain& g : grains) n += g.active ? 1 : 0; return n; }

#ifdef DEEPFIELD_TEST
    // one glint with exact times (no random variation): ratio 1 reads the tail as it is, so the output is the envelope
    // times the input. Returns the loudness normalisation it was given.
    float testSpawn(float aSec, float dSec, float hSec, float sus, float rSec, float ratio = 1.0f)
    {
        return start(grains[0], ratio, aSec, dSec, hSec, sus, rSec, 0.01f * fs, 0.5f, 1.0f);
    }
#endif

private:
    struct Grain {
        bool active = false;
        int stage = 0;                       // 0 attack, 1 decay, 2 hold, 3 release
        uint32_t left = 0;                   // samples left in this stage
        uint32_t nA = 0, nD = 0, nH = 0, nR = 0;
        float delay = 0, step = 0, gL = 0, gR = 0;
        float u = 0, du = 0, sus = 0;        // attack progress; sustain level
        double ex = 1.0, mulD = 1.0, mulR = 1.0; // exponential segments: ex runs from 1 down to e^-k
    };
    static constexpr int kMaxGrains = 40;
    static constexpr float kBufSec = 8.0f;
    static constexpr double kExpK = 4.0;     // curvature of decay and release (e^-4 = -35 dB, then the last bit is ramped)
    // energy of v1.2's fixed glint envelope at its average length: the loudness reference for any ADSR setting
    static constexpr float kERef = 0.0314f;

    // decay/release curve: exponential, rescaled to run exactly from 1 to 0
    static inline float expCurve(double ex)
    {
        const double e = std::exp(-kExpK);
        const float c = (float)((ex - e) / (1.0 - e));
        return c > 0.0f ? c : 0.0f;
    }

    inline float envelopeStep(Grain& g)
    {
        float e;
        switch (g.stage)
        {
        case 0: { const float u = g.u; e = u * u * (3.0f - 2.0f * u); g.u += g.du; break; }
        case 1: e = g.sus + (1.0f - g.sus) * expCurve(g.ex); g.ex *= g.mulD; break;
        case 2: e = g.sus; break;
        default: e = g.sus * expCurve(g.ex); g.ex *= g.mulR; break;
        }
        if (--g.left == 0)
            advance(g);
        return e;
    }

    // move on to the next stage that has any length; past the release the glint is done
    static void advance(Grain& g)
    {
        for (;;)
        {
            ++g.stage;
            if (g.stage == 1) { g.left = g.nD; g.ex = 1.0; }
            else if (g.stage == 2) g.left = g.nH;
            else if (g.stage == 3) { g.left = g.nR; g.ex = 1.0; }
            else { g.active = false; return; }
            if (g.left > 0) return;
        }
    }

    // integral of the envelope squared, in seconds (closed forms for each stage; I1, I2 = integrals of the curve and
    // of its square over one stage)
    static float envelopeEnergy(float a, float d, float h, float sus, float r)
    {
        const double e = std::exp(-kExpK), n = 1.0 - e;
        const double i1 = ((1.0 - e) / kExpK - e) / n;
        const double i2 = ((1.0 - e * e) / (2.0 * kExpK) - 2.0 * e * (1.0 - e) / kExpK + e * e) / n / n;
        const double s = sus;
        const double ea = 13.0 / 35.0 * a; // smoothstep squared
        const double ed = d * (s * s + 2.0 * s * (1.0 - s) * i1 + (1.0 - s) * (1.0 - s) * i2);
        return (float)(ea + ed + s * s * h + s * s * i2 * r);
    }

    float start(Grain& g, float ratio, float a, float d, float h, float sus, float r, float offset, float pan, float gain)
    {
        if (sus < 1e-3f) { h = 0.0f; r = 0.0f; } // nothing left to hold or release
        // a glint can only be as long as the buffer lets it read ahead: squeeze very long envelopes on high glints
        const float len = (a + d + h + r) * fs;
        const float room = maxDelay - offset;
        if ((ratio - 1.0f) * len > room)
        {
            const float f = room / ((ratio - 1.0f) * len);
            a *= f; d *= f; h *= f; r *= f;
        }
        g.nA = std::max<uint32_t>(1, (uint32_t)(a * fs));
        g.nD = std::max<uint32_t>(1, (uint32_t)(d * fs));
        g.nH = (uint32_t)(h * fs);
        g.nR = sus < 1e-3f ? 0u : std::max<uint32_t>(1, (uint32_t)(r * fs));
        g.stage = 0;
        g.left = g.nA;
        g.u = 0.0f;
        g.du = 1.0f / (float)g.nA;
        g.sus = sus;
        g.mulD = std::exp(-kExpK / (double)g.nD);
        g.mulR = g.nR > 0 ? std::exp(-kExpK / (double)g.nR) : 1.0;
        g.ex = 1.0;
        const float total = (float)(g.nA + g.nD + g.nH + g.nR);
        g.delay = (ratio - 1.0f) * total + offset;
        g.step = ratio - 1.0f;

        // long glints come out softer, short ones louder, so the layer's level stays about the same
        const float energy = std::max(1e-4f, envelopeEnergy((float)g.nA / fs, (float)g.nD / fs, (float)g.nH / fs, sus, (float)g.nR / fs));
        float norm = std::pow(kERef / energy, 0.45f);
        norm = norm < 0.15f ? 0.15f : (norm > 1.8f ? 1.8f : norm);
        g.gL = gain * norm * std::cos(pan * kPi * 0.5f);
        g.gR = gain * norm * std::sin(pan * kPi * 0.5f);
        g.active = true;
        return norm;
    }

    void spawn(Rng& rng)
    {
        Grain* g = nullptr;
        for (Grain& c : grains) if (!c.active) { g = &c; break; }
        if (!g) return;
        const float ratio = std::pow(2.0f, pickInterval(mode, rng.uniform()) / 12.0f);
        const float scale = ratio > 3.5f ? 0.7f : 1.0f; // two octaves up: a little shorter, like a real high partial
        const float a = envA * scale * (0.75f + 0.5f * rng.uniform());
        const float d = envD * scale * (0.75f + 0.5f * rng.uniform());
        const float h = (0.03f + 0.09f * rng.uniform()) * scale;
        const float r = envR * scale * (0.75f + 0.5f * rng.uniform());
        const float offset = (0.03f + 0.40f * rng.uniform()) * fs;
        const float pan = rng.uniform();
        const float gain = 0.55f + 0.45f * rng.uniform();
        start(*g, ratio, a, d, h, envS, r, offset, pan, gain);
    }

    float fs = 48000.0f, countdown = 0.0f, maxDelay = 1000.0f;
    float envA = 0.01f, envD = 0.15f, envS = 0.25f, envR = 0.3f;
    DelayLine buf;
    Grain grains[kMaxGrains];
    Biquad src[2], hp[2], lp[2], fbLp[2];
    DelayLine echo[2];
    float echoTime = 1000.0f, echoTarget = 1000.0f, echoFb = 0.0f, echoLevel = 0.0f, echoSmooth = 0.001f;
    float echoHp[2] = {}, echoHpCoef = 0.02f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Bloom cloud: a short, dark 16-line feedback network. Two of them sit in series between the diffuser and the main tank;
// feeding the tank through them spreads every onset over their decay, so the tail swells in (energy rises like
// t^2 at first, an S-curve) instead of starting at full strength.

class Cloud {
public:
    void init(double sampleRate, Rng& rng, float shortestSec, float longestSec)
    {
        fs = (float)sampleRate;
        float lens[kCh];
        for (int i = 0; i < kCh; ++i)
            lens[i] = shortestSec * std::pow(longestSec / shortestSec, (float)i / (kCh - 1)) * (1.0f + 0.06f * (rng.uniform() - 0.5f));
        for (int i = kCh - 1; i > 0; --i)
            std::swap(lens[i], lens[rng.next() % (uint32_t)(i + 1)]);
        meanSec = 0.0f;
        for (int i = 0; i < kCh; ++i)
        {
            len[i] = std::max<uint32_t>(2, (uint32_t)(lens[i] * fs));
            line[i].init(len[i] + 2);
            meanSec += lens[i] / kCh;
        }
        setDecay(1.0f, 0.5f);
        clear();
    }
    void clear()
    {
        for (auto& l : line) l.clear();
        std::fill(lp, lp + kCh, 0.0f);
    }
    void setDecay(float rt60, float lpCoefIn)
    {
        for (int i = 0; i < kCh; ++i)
            g[i] = std::pow(10.0f, -3.0f * (float)len[i] / (fs * rt60));
        lpCoef = lpCoefIn;
    }

    inline void process(const float* in, float* out, const int (*pairs)[2], const float* rc, const float* rs)
    {
        float v[kCh];
        for (int i = 0; i < kCh; ++i)
        {
            const float y = line[i].read(len[i]);
            out[i] = y;
            lp[i] += (y - lp[i]) * lpCoef;
            v[i] = g[i] * lp[i];
        }
        householder16(v);
        for (int k = 0; k < kCh / 2; ++k)
        {
            const int a = pairs[k][1], b = pairs[k][0]; // crossed relative to the main tank, so the two differ
            const float va = v[a], vb = v[b];
            v[a] = rc[k] * va - rs[k] * vb;
            v[b] = rs[k] * va + rc[k] * vb;
        }
        for (int i = 0; i < kCh; ++i)
            line[i].write(in[i] + v[i]);
    }

    float meanSec = 0.08f;

private:
    float fs = 48000.0f;
    DelayLine line[kCh];
    uint32_t len[kCh] = {};
    float g[kCh] = {}, lp[kCh] = {}, lpCoef = 0.5f;
};

// ---------------------------------------------------------------------------------------------------------------------

class Engine {
public:
    // ---- non-realtime ----

    void setSampleRate(double sampleRate)
    {
        fs = sampleRate;
        Rng rng(0x0E7E41u); // fixed seed -> identical sound everywhere

        inHP[0].setHighpass(fs, 55.0, 0.707);  inHP[1] = inHP[0];
        inLP[0].setLowpass(fs, 11500.0, 0.707); inLP[1] = inLP[0];
        // one long input line per side: the pre-delay tap and the swell taps (up to ~6.2 s) both read it
        const uint32_t maxPd = (uint32_t)((kSwellMaxSec * 1.05 + 0.05) * fs) + 4;
        preDelay[0].init(maxPd);
        preDelay[1].init(maxPd);

        static const float diffRanges[4] = { 0.013f, 0.024f, 0.043f, 0.071f };
        for (int s = 0; s < 4; ++s)
            diffuser[s].init(fs, diffRanges[s], rng);

        // FDN delays: exponentially spread 75..260 ms, jittered, then shuffled so output pairs are unrelated.
        float lens[kCh];
        for (int i = 0; i < kCh; ++i)
            lens[i] = 0.075f * std::pow(0.260f / 0.075f, (float)i / (kCh - 1)) * (1.0f + 0.05f * (rng.uniform() - 0.5f));
        for (int i = kCh - 1; i > 0; --i)
            std::swap(lens[i], lens[rng.next() % (uint32_t)(i + 1)]);

        meanDelaySec = 0.0f;
        for (int i = 0; i < kCh; ++i)
        {
            baseDelay[i] = lens[i] * (float)fs;
            meanDelaySec += lens[i] / kCh;
            line[i].init((uint32_t)(baseDelay[i] + kMaxModSec * fs) + 8);
            lfoHz[i] = 0.08f * std::pow(0.5f / 0.08f, rng.uniform());
            lfoPhase0[i] = kTau * rng.uniform();
        }
        for (int k = 0; k < kCh / 2; ++k)
        {
            swirlHz[k] = 0.025f + 0.09f * rng.uniform();
            swirlPhase0[k] = kTau * rng.uniform();
        }

        // ---- v1.2 additions (drawn after the v1.1 values so the tank itself is unchanged)
        cloudA.init(fs, rng, 0.029f, 0.083f);
        cloudB.init(fs, rng, 0.043f, 0.137f);
        // Each of these LFOs takes two draws, the phase first. They used to be the two arguments of one init() call,
        // and C++ leaves the order of function arguments open: GCC (the Windows and Linux builds) drew the phase
        // first, clang (macOS) the rate, so the Mac got different LFOs and more pitch smear at high Movement. Drawing
        // them in GCC's order keeps the Windows and Linux sound bit-identical and gives the Mac the same LFOs.
        auto lfoInit = [&rng](SlowLfo& lfo, float hzBase, float hzSpan) {
            const float phase = kTau * rng.uniform();
            lfo.init(hzBase + hzSpan * rng.uniform(), phase);
        };
        for (int k = 0; k < kCh / 2; ++k)
        {
            // pairs whose indices differ in several bits, so a rotation never just undoes a Hadamard butterfly
            rotPairs[k][0] = k;
            rotPairs[k][1] = kCh - 1 - k;
            lfoInit(rotLfo[k][0], 0.013f, 0.045f);
            lfoInit(rotLfo[k][1], 0.031f, 0.080f);
        }
        for (int c = 0; c < 2; ++c)
            for (int j = 0; j < 4; ++j)
                lfoInit(morphLfo[c][j], (j & 1) ? 0.05f : 0.022f, (j & 1) ? 0.08f : 0.038f);
        lfoInit(breathLfo, 0.017f, 0.012f);

        // ---- v1.3 additions (drawn after everything above, so the tank and the clouds are unchanged)
        for (int c = 0; c < 2; ++c)
            for (int j = 0; j < 2; ++j)
                lfoInit(morphLfo3[c][j], j ? 0.06f : 0.03f, j ? 0.09f : 0.04f);
        for (int k = 0; k < 3; ++k)
        {
            lfoInit(waveLfo[k][0], 0.06f, 0.05f);   // swell and ebb
            lfoInit(waveLfo[k][1], 0.045f, 0.045f); // wander across the stereo field
        }
        for (int c = 0; c < 2; ++c)
        {
            bandLo[c].setLowpass(fs, 280.0, 0.707);
            bandMid[c].setLowpass(fs, 2400.0, 0.707);
        }
        // Bloom swell taps: 32 fixed times from 70 ms to 6 s, spaced geometrically with a little jitter. Alternate ones
        // go to the left and the right channels, and every channel gets one early and one late tap. They never move,
        // so turning Bloom only changes their gains: no pitch bends.
        {
            constexpr int n = 2 * kSwellTapsPerSide;
            float t[n];
            for (int i = 0; i < n; ++i)
                t[i] = kSwellFirst * std::pow(kSwellMaxSec / kSwellFirst, (float)i / (n - 1)) * (1.0f + 0.06f * (rng.uniform() - 0.5f));
            std::sort(t, t + n);
            for (int side = 0; side < 2; ++side)
            {
                float ts[kSwellTapsPerSide], cover[kSwellTapsPerSide];
                for (int k = 0; k < kSwellTapsPerSide; ++k)
                    ts[k] = t[2 * k + side];
                // each tap stands for the time around it: half the gap to either neighbour
                for (int k = 0; k < kSwellTapsPerSide; ++k)
                {
                    const float lo = k > 0 ? 0.5f * (ts[k] + ts[k - 1]) : ts[k] - 0.5f * (ts[k + 1] - ts[k]);
                    const float hi = k < kSwellTapsPerSide - 1 ? 0.5f * (ts[k] + ts[k + 1]) : ts[k] + 0.5f * (ts[k] - ts[k - 1]);
                    cover[k] = hi - lo;
                    if (k == 0) swellStart[side] = lo;
                }
                int order[kCh / 2];
                for (int i = 0; i < kCh / 2; ++i) order[i] = i;
                for (int i = kCh / 2 - 1; i > 0; --i)
                    std::swap(order[i], order[rng.next() % (uint32_t)(i + 1)]);
                for (int k = 0; k < kSwellTapsPerSide; ++k)
                {
                    const int ch = 2 * order[k % (kCh / 2)] + side, slot = k / (kCh / 2);
                    tapSec[ch][slot] = ts[k];
                    tapCover[ch][slot] = cover[k];
                    tapDelay[ch][slot] = std::max<uint32_t>(1, (uint32_t)(ts[k] * (float)fs));
                }
            }
        }

        dampLoCoef = onePoleCoef(160.0);
        dampHiCoef = onePoleCoef(3800.0);

        shifter.init(fs);
        twinkle.init(fs);

        dcR = 1.0f - kTau * 8.0f / (float)fs;
        smoothCoef = 1.0f - std::exp(-(float)kBlock / (0.06f * (float)fs));
        pdFadeStep = 1.0f / (kPdFadeSec * (float)fs);
        pdJump = 0.0005f * (float)fs;
        freezeCoef = 1.0f - std::exp(-(float)kBlock / (0.04f * (float)fs));
        levelCoef  = 1.0f - std::exp(-(float)kBlock / (0.25f * (float)fs));

        ready = true;
        reset();
    }

    void reset()
    {
        for (auto& b : inHP) b.clear();
        for (auto& b : inLP) b.clear();
        for (auto& c : morph) for (auto& b : c) b.clear();
        for (auto& b : bandLo) b.clear();
        for (auto& b : bandMid) b.clear();
        for (auto& d : preDelay) d.clear();
        for (auto& d : diffuser) d.clear();
        cloudA.clear();
        cloudB.clear();
        shifter.clear();
        twinkle.clear();
        twRng = Rng(0x57A2u);
        for (int i = 0; i < kCh; ++i)
        {
            line[i].clear();
            lpLo[i] = lpHi[i] = 0.0f;
            lfoC[i] = std::cos(lfoPhase0[i]);
            lfoS[i] = std::sin(lfoPhase0[i]);
        }
        for (auto& p : rotLfo) { p[0].reset(); p[1].reset(); }
        for (auto& c : morphLfo) for (auto& l : c) l.reset();
        for (auto& c : morphLfo3) for (auto& l : c) l.reset();
        for (auto& c : waveLfo) for (auto& l : c) l.reset();
        breathLfo.reset();
        swirlTime = 0.0;
        shimRet[0] = shimRet[1] = 0.0f;
        twRet[0] = twRet[1] = 0.0f;
        dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.0f;

        // jump straight to the current settings
        snapCur();
        freezeAmt = target.freeze ? 1.0f : 0.0f;
        shimUpG = modeUpGain(target.shimmerMode);
        shimDnG = modeDownGain(target.shimmerMode);
        shimSubG = modeSubGain(target.shimmerMode);
        updateBlockCoefs(true, 0.0f);
        level.store(0.0f);
        levelAcc = 0.0f;
    }

    // ---- realtime ----

    void setSettings(const Settings& s)
    {
        target.depth    = clamp01(s.depth);
        target.movement = clamp01(s.movement);
        target.shimmer  = clamp01(s.shimmer);
        target.twinkle  = clamp01(s.twinkle);
        target.bloom    = clamp01(s.bloom);
        target.twReverb = clamp01(s.twReverb);
        target.twDelay  = clamp01(s.twDelay);
        target.twEchoes = clamp01(s.twEchoes);
        target.twCutoff = clamp01(s.twCutoff);
        target.twAttack  = clamp01(s.twAttack);
        target.twDecay   = clamp01(s.twDecay);
        target.twSustain = clamp01(s.twSustain);
        target.twRelease = clamp01(s.twRelease);
        target.shimmerMode = std::min(std::max(s.shimmerMode, 0), (int)kShimmerModeCount - 1);
        target.twinkleMode = std::min(std::max(s.twinkleMode, 0), (int)kTwinkleModeCount - 1);
        target.freeze = s.freeze;
    }

    // the four main knobs only (everything else keeps its current setting)
    void setParams(float depth, float movement, float shimmer, float twinkleAmt = 0.0f)
    {
        Settings s = target;
        s.depth = depth;
        s.movement = movement;
        s.shimmer = shimmer;
        s.twinkle = twinkleAmt;
        setSettings(s);
    }

    const Settings& getSettings() const { return target; }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t frames)
    {
        if (!ready) {
            std::fill(outL, outL + frames, 0.0f);
            std::fill(outR, outR + frames, 0.0f);
            return;
        }
        uint32_t done = 0;
        while (done < frames)
        {
            const uint32_t n = std::min<uint32_t>(kBlock, frames - done);
            processBlock(inL + done, inR + done, outL + done, outR + done, n);
            done += n;
        }
    }

    // Smoothed wet output level (0..~1), for the UI
    float getLevel() const { return level.load(std::memory_order_relaxed); }

private:
    static constexpr uint32_t kBlock = 32;
    static constexpr float kMaxModSec = 0.030f;
    static constexpr float kHiDecayRatio = 0.38f; // T60 above ~3.8 kHz relative to the mid T60
    static constexpr float kLoDecayRatio = 0.72f; // T60 below ~160 Hz relative to the mid T60
    static constexpr float kFreezeDecay = 3600.0f; // "infinite": an hour-long T60 keeps the loop just below unity
    static constexpr float kPdFadeSec = 0.08f;     // pre-delay change: crossfade time to the new tap
    static constexpr float kPdGlide = 0.0005f;     // changes under ~0.5 ms glide instead, at < 0.05 % speed (< 1 cent)

    struct Cur { float depth, movement, shimmer, twinkle, bloom, twReverb, twDelay, twEchoes, twCutoff; };

    static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
    float onePoleCoef(double hz) const { return (float)(1.0 - std::exp(-2.0 * 3.141592653589793 * hz / fs)); }
    // Shimmer routing per mode: octave up in the loop, octave down in the loop, and octave down as an output layer.
    // Never both directions in the loop (see the note at the top of the file).
    static float modeUpGain(int mode) { return mode == kShimmerDown ? 0.0f : 1.0f; }
    static float modeDownGain(int mode) { return mode == kShimmerDown ? 1.0f : 0.0f; }
    static float modeSubGain(int mode) { return mode == kShimmerBoth ? 1.0f : 0.0f; }

    void snapCur()
    {
        cur = { target.depth, target.movement, target.shimmer, target.twinkle, target.bloom,
                target.twReverb, target.twDelay, target.twEchoes, target.twCutoff };
    }

    void updateBlockCoefs(bool snap, float dt)
    {
        const float m = cur.movement, fz = freezeAmt;
        const float decay = depthToDecay(cur.depth);
        // The mid-band decay is set slightly longer than the displayed time: the faster-decaying lows and highs pull the
        // broadband (Schroeder) RT60 down, and this makes the measured broadband RT60 match the readout.
        const float t60 = decay * kDecayCal;

        // ---- Movement, part 1: the top band's decay breathes (the tail slowly darkens and clears; at 100 % the highs die
        // up to twice as fast at the dark end, on a 10-20 s cycle)
        const float rate = 0.5f + 1.0f * m;
        const float breath = 0.5f + 0.5f * breathLfo.step(dt * (0.5f + 2.5f * m));
        const float hiRatio = kHiDecayRatio * (1.0f - 0.55f * m * breath);

        // ---- decay (Freeze glides every band to "infinite")
        const float loR = kLoDecayRatio + (1.0f - kLoDecayRatio) * fz;
        const float hiR = hiRatio + (1.0f - hiRatio) * fz;
        for (int i = 0; i < kCh; ++i)
        {
            const float pn = -60.0f * baseDelay[i] / ((float)fs * t60);
            const float pf = -60.0f * baseDelay[i] / ((float)fs * kFreezeDecay);
            const float passDb = pn + (pf - pn) * fz;
            gain[i] = dbToGain(passDb);
            rLo[i]  = dbToGain(passDb * (1.0f / loR - 1.0f));
            rHi[i]  = dbToGain(passDb * (1.0f / hiR - 1.0f));
        }

        // ---- Movement, part 2: delay lengths barely drift (fractional pitch deviation per pass ~0.00012..0.0002,
        // a fraction of a cent) — just enough to stop long tails ringing metallically.
        const float dev = 0.00012f + 0.00008f * m;
        const float lfoRate = 0.5f + 0.5f * m;
        for (int i = 0; i < kCh; ++i)
        {
            const float hz = lfoHz[i] * lfoRate;
            const float w = kTau * hz / (float)fs;
            lfoRotC[i] = std::cos(w);
            lfoRotS[i] = std::sin(w);
            float depthSamp = dev / (kTau * hz) * (float)fs;
            depthSamp = std::min(depthSamp, kMaxModSec * (float)fs * 0.95f);
            modTarget[i] = depthSamp;
            if (snap) modDepth[i] = depthSamp;
        }

        // ---- Movement, part 3: the feedback matrix slowly turns (echo pattern morphs, energy and pitch untouched)
        // The bloom clouds always turn a little (their long, unmodulated decays would otherwise ring).
        const float rotAmt = 1.1f * m, cloudRotAmt = 0.35f + 0.75f * m;
        for (int k = 0; k < kCh / 2; ++k)
        {
            const float lfo = 0.62f * rotLfo[k][0].step(dt * rate) + 0.38f * rotLfo[k][1].step(dt * rate);
            rotCos[k] = std::cos(rotAmt * lfo);
            rotSin[k] = std::sin(rotAmt * lfo);
            cRotCos[k] = std::cos(cloudRotAmt * lfo);
            cRotSin[k] = std::sin(cloudRotAmt * lfo);
        }

        // ---- Movement, part 4: stereo swirl of the output pairs
        const float swirlAmt = 1.15f * m;
        for (int k = 0; k < kCh / 2; ++k)
        {
            const float ang = swirlAmt * std::sin(kTau * swirlHz[k] * (float)swirlTime + swirlPhase0[k]);
            swC[k] = std::cos(ang);
            swS[k] = std::sin(ang);
        }

        // ---- Movement, part 5: three formant-like peaks per side drift through the spectrum (the timbre morphs; at 100 %
        // the peaks are 5-7 dB and sweep on 3-20 s cycles, independently on each side)
        const float md = std::pow(m, 1.2f);
        const float mrate = 0.5f + 2.0f * m;
        for (int c = 0; c < 2; ++c)
        {
            const float u1 = 0.5f + 0.5f * (0.62f * morphLfo[c][0].step(dt * mrate) + 0.38f * morphLfo[c][1].step(dt * mrate));
            const float u2 = 0.5f + 0.5f * (0.62f * morphLfo[c][2].step(dt * mrate) + 0.38f * morphLfo[c][3].step(dt * mrate));
            const float u3 = 0.5f + 0.5f * (0.62f * morphLfo3[c][0].step(dt * mrate) + 0.38f * morphLfo3[c][1].step(dt * mrate));
            morph[c][0].setPeak(fs, 250.0 * std::pow(5.2, (double)u1), 1.3, 7.0 * md);
            morph[c][1].setPeak(fs, 1000.0 * std::pow(5.2, (double)u2), 1.6, 6.0 * md);
            morph[c][2].setPeak(fs, 480.0 * std::pow(5.5, (double)u3), 2.2, 5.0 * md);
        }
        morphComp = dbToGain(-kMorphComp * md);

        // ---- Movement, part 6: the low, mid and high bands each swell and ebb (up to 8 dB) and wander across the stereo
        // field, each on its own 4-11 s cycle at 100 %. Gains only: pitch-neutral. Normalised so the average level holds.
        const float wrate = 0.4f + 1.6f * m;
        const float amDepth = 0.62f * md, panDepth = 0.75f * md;
        const float waveNorm = 1.0f / std::sqrt(1.0f - amDepth + 0.375f * amDepth * amDepth);
        for (int k = 0; k < 3; ++k)
        {
            const float a = 0.5f + 0.5f * waveLfo[k][0].step(dt * wrate);
            const float g = (1.0f - amDepth * a) * waveNorm;
            const float p = (k == 0 ? 0.5f : 1.0f) * panDepth * waveLfo[k][1].step(dt * wrate); // bass stays nearer the middle
            waveL[k] = g * std::sqrt(1.0f - p);
            waveR[k] = g * std::sqrt(1.0f + p);
        }

        // ---- output gain: partial loudness compensation for decay (from the unfrozen decay, so Freeze holds level)
        const float gMean = std::pow(10.0f, -3.0f * meanDelaySec / t60);
        const float oneMinusG2 = std::max(1e-5f, 1.0f - gMean * gMean);
        const float sustainNorm = std::sqrt(oneMinusG2) / kLateSustain;
        outGain = kOutScale * std::pow(oneMinusG2, kOutExp);

        // ---- Bloom: pre-delay, and how much of the tank's input comes through the swelling cloud
        const float b = cur.bloom;
        const float w = std::min(1.0f, b / 0.6f);
        const float rtC = std::min(bloomToCloudDecay(b), 0.45f * decay);
        const float cloudLp = onePoleCoef(9500.0 - 5000.0 * b);
        cloudA.setDecay(rtC, cloudLp);
        cloudB.setDecay(rtC, cloudLp);
        // each stage's sustained gain is ~1/sqrt(1 - g^2): normalise it away so Bloom shapes time, not level
        const float ga = std::pow(10.0f, -3.0f * cloudA.meanSec / rtC), gb = std::pow(10.0f, -3.0f * cloudB.meanSec / rtC);
        normA = std::sqrt(std::max(1e-5f, 1.0f - ga * ga));
        injDirect = std::cos(w * kPi * 0.5f);
        injCloud = std::sin(w * kPi * 0.5f) * kCloudNorm * (1.0f + kCloudTilt * b) * std::sqrt(std::max(1e-5f, 1.0f - gb * gb));
        earlyGain = 0.55f * (1.0f - 0.75f * cur.depth) * (1.0f - w) * (1.0f - w); // deeper / more bloom = fewer walls
        pdTarget = bloomToPreDelayMs(b) * 0.001f * (float)fs;
        if (snap) { pdTap = pdOld = pdTarget; pdFade = 1.0f; }

        // ---- Bloom, part 2: the swell. Each sound keeps flowing into the tank for the swell time T, and more and more of
        // it arrives as T goes on: the energy density over the taps follows u*sqrt(1-u) (u = time / T), which peaks at
        // 2/3 of T and fades to nothing at T (so a tap that T just reached starts from zero: no jumps). Whatever would
        // arrive before the first tap goes in straight away. Normalised per side, so the sustained level stays put.
        // T is capped at 60 % of the decay time, so short reverbs stay short.
        const float T = std::min(bloomToSwellSec(b), 0.6f * decay);
        swellOn = T > std::min(swellStart[0], swellStart[1]);
        for (int side = 0; side < 2; ++side)
        {
            float eDirect = 1.0f, sum = 1.0f;
            if (swellOn)
            {
                // cumulative density from 0 to u: 15/4 * integral of u sqrt(1-u)
                auto cum = [](float u) {
                    const float v = 1.0f - std::min(1.0f, std::max(0.0f, u));
                    return 3.75f * ((2.0f / 3.0f) * (1.0f - v * std::sqrt(v)) - 0.4f * (1.0f - v * v * std::sqrt(v)));
                };
                eDirect = cum(swellStart[side] / T);
                sum = eDirect;
                for (int c = side; c < kCh; c += 2)
                    for (int j = 0; j < 2; ++j)
                    {
                        const float u = tapSec[c][j] / T;
                        const float e = u < 1.0f ? 3.75f * u * std::sqrt(1.0f - u) * tapCover[c][j] / T : 0.0f;
                        tapGain[c][j] = e;
                        sum += e;
                    }
            }
            const float inv = 1.0f / std::max(1e-6f, sum);
            swellDirect[side] = std::sqrt(eDirect * inv);
            for (int c = side; c < kCh; c += 2)
                for (int j = 0; j < 2; ++j)
                    tapGain[c][j] = swellOn ? std::sqrt(tapGain[c][j] * inv) : 0.0f;
        }

        inGain = 1.0f - fz;

        // ---- Shimmer return, normalised by the network's sustain gain so each octave generation is weaker than the
        // last. Late sustain amplitude ~= kLateSustain / sqrt(1 - g^2), so the per-generation gain is shimCurve*kShimScale.
        const float s = cur.shimmer;
        const float shimCurve = s * (0.35f + 0.65f * s);
        shimGain = shimCurve * kShimScale * sustainNorm * (1.0f - fz);
        subGain = kSubLevel * shimCurve * shimSubG;
        const bool shimOn = shimCurve > 1e-5f;
        shifter.wantUp = shimOn && (shimUpG > 1e-3f || target.shimmerMode != kShimmerDown);
        shifter.wantDown = shimOn && (shimDnG > 1e-3f || shimSubG > 1e-3f || target.shimmerMode != kShimmerUp);

        // ---- Twinkle: glints per second, how loud they sit, how much goes back into the space, echoes and tone
        const float tw = cur.twinkle, rv = cur.twReverb, ec = cur.twEchoes;
        twinkle.mode = target.twinkleMode;
        twDensity = tw > 0.002f ? 0.6f + 15.0f * std::pow(tw, 1.6f) : 0.0f;
        twDirect = 1.25f * std::pow(tw, 0.6f) * (1.0f - 0.35f * rv); // more reverb = glints sink into the cloud
        twFeed = kTwSend * rv * sustainNorm * (1.0f - fz);
        twinkle.setCutoff(twCutoffToHz(cur.twCutoff));
        twinkle.setEcho(twDelayToMs(cur.twDelay) * 0.001f * (float)fs, 0.86f * ec, 0.8f * std::min(1.0f, 3.0f * ec), snap);
        // (read when a glint starts, so no smoothing needed)
        twinkle.setEnvelope(twAttackToMs(target.twAttack), twDecayToMs(target.twDecay), target.twSustain,
                            twReleaseToMs(target.twRelease));
    }

    void processBlock(const float* inL, const float* inR, float* outL, float* outR, uint32_t n)
    {
        // smooth knobs once per block
        float* const curv[] = { &cur.depth, &cur.movement, &cur.shimmer, &cur.twinkle, &cur.bloom,
                                &cur.twReverb, &cur.twDelay, &cur.twEchoes, &cur.twCutoff };
        const float tgtv[] = { target.depth, target.movement, target.shimmer, target.twinkle, target.bloom,
                               target.twReverb, target.twDelay, target.twEchoes, target.twCutoff };
        for (int i = 0; i < 9; ++i)
            *curv[i] += (tgtv[i] - *curv[i]) * smoothCoef;
        freezeAmt += ((target.freeze ? 1.0f : 0.0f) - freezeAmt) * freezeCoef;
        shimUpG += (modeUpGain(target.shimmerMode) - shimUpG) * smoothCoef;
        shimDnG += (modeDownGain(target.shimmerMode) - shimDnG) * smoothCoef;
        shimSubG += (modeSubGain(target.shimmerMode) - shimSubG) * smoothCoef;
        const float dt = (float)n / (float)fs;
        updateBlockCoefs(false, dt);
        swirlTime += (double)n / fs;

        // per-sample ramps (avoid read-head jumps)
        float modStep[kCh];
        for (int i = 0; i < kCh; ++i)
            modStep[i] = (modTarget[i] - modDepth[i]) / (float)n;
        // pre-delay: once a crossfade has finished, a change of more than ~0.5 ms starts the next one; smaller residues
        // (the tail of the knob smoothing) glide, too slowly to hear as pitch
        float pdStep = 0.0f;
        if (pdFade >= 1.0f)
        {
            const float diff = pdTarget - pdTap;
            if (std::fabs(diff) > pdJump) { pdOld = pdTap; pdTap = pdTarget; pdFade = 0.0f; }
            else pdStep = std::max(-kPdGlide, std::min(kPdGlide, diff / (float)n));
        }

        const float inScale = 0.35355339f; // 1/sqrt(8): stereo -> 16 channels, energy preserving
        float blockEnergy = 0.0f;

        for (uint32_t s = 0; s < n; ++s)
        {
            // ---- input conditioning + pre-delay. Freeze closes the line itself, so sound played while frozen never gets
            // in, not even seconds later through the swell taps.
            preDelay[0].write(inLP[0].process(inHP[0].process(inL[s])) * inGain);
            preDelay[1].write(inLP[1].process(inHP[1].process(inR[s])) * inGain);
            float pl = preDelay[0].readLinear(pdTap), pr = preDelay[1].readLinear(pdTap);
            if (pdFade < 1.0f)
            {
                pdFade = std::min(1.0f, pdFade + pdFadeStep);
                const float g = pdFade * pdFade * (3.0f - 2.0f * pdFade); // smoothstep: the two gains sum to 1
                const float ol = preDelay[0].readLinear(pdOld), orr = preDelay[1].readLinear(pdOld);
                pl = ol + g * (pl - ol);
                pr = orr + g * (pr - orr);
            }
            else pdTap += pdStep;
            const float xl = pl * swellDirect[0] + shimRet[0] + twRet[0];
            const float xr = pr * swellDirect[1] + shimRet[1] + twRet[1];

            // ---- diffusion (the Bloom swell taps join here: one early and one late tap per channel)
            float d[kCh];
            for (int c = 0; c < kCh; c += 2) { d[c] = xl * inScale; d[c + 1] = xr * inScale; }
            if (swellOn)
                for (int c = 0; c < kCh; ++c)
                {
                    const DelayLine& src = preDelay[c & 1];
                    d[c] += tapGain[c][0] * src.read(tapDelay[c][0]) + tapGain[c][1] * src.read(tapDelay[c][1]);
                }
            for (auto& step : diffuser)
                step.process(d);

            float earlyL = 0.0f, earlyR = 0.0f;
            for (int c = 0; c < kCh; c += 2) { earlyL += d[c]; earlyR += d[c + 1]; }

            // ---- bloom clouds (two in series)
            float ca[kCh], cb[kCh], inj[kCh];
            cloudA.process(d, ca, rotPairs, cRotCos, cRotSin);
            for (int i = 0; i < kCh; ++i)
                ca[i] *= normA;
            cloudB.process(ca, cb, rotPairs, cRotCos, cRotSin);
            for (int i = 0; i < kCh; ++i)
                inj[i] = injDirect * d[i] + injCloud * cb[i];

            // ---- main tank
            float z[kCh];
            for (int i = 0; i < kCh; ++i)
            {
                // LFO: rotate (cos, sin) phasor
                const float co = lfoC[i] * lfoRotC[i] - lfoS[i] * lfoRotS[i];
                const float sn = lfoS[i] * lfoRotC[i] + lfoC[i] * lfoRotS[i];
                lfoC[i] = co;
                lfoS[i] = sn;
                modDepth[i] += modStep[i];

                const float y = line[i].readCubic(baseDelay[i] + modDepth[i] * sn);

                // three-band decay: low shelf below ~160 Hz, high shelf above ~3.8 kHz
                lpLo[i] += (y - lpLo[i]) * dampLoCoef;
                lpHi[i] += (y - lpHi[i]) * dampHiCoef;
                const float lo = lpLo[i];
                const float hi = y - lpHi[i];
                const float mid = y - lo - hi;
                z[i] = gain[i] * (rLo[i] * lo + mid + rHi[i] * hi);
            }

            float lateL = 0.0f, lateR = 0.0f;
            for (int k = 0; k < kCh / 2; ++k)
            {
                const float a = z[2 * k], b = z[2 * k + 1];
                lateL += a * swC[k] - b * swS[k];
                lateR += a * swS[k] + b * swC[k];
            }

            hadamard16(z);
            for (int k = 0; k < kCh / 2; ++k)
            {
                const int a = rotPairs[k][0], b = rotPairs[k][1];
                const float za = z[a], zb = z[b];
                z[a] = rotCos[k] * za - rotSin[k] * zb;
                z[b] = rotSin[k] * za + rotCos[k] * zb;
            }
            for (int i = 0; i < kCh; ++i)
                line[i].write(z[i] + inj[i]);
#ifdef DEEPFIELD_TEST
            dbgLateEnergy += lateL * lateL + lateR * lateR;
            for (int i = 0; i < kCh; ++i) dbgDiffEnergy += inj[i] * inj[i];
#endif

            // ---- shimmer (returned into the space on the next sample)
            float uL, uR, dL, dR;
            shifter.process(lateL, lateR, uL, uR, dL, dR);
            // (soft-limited: transparent at any sane level, but no feedback path can ever run away)
            shimRet[0] = softClip(shimGain * (shimUpG * uL + shimDnG * dL));
            shimRet[1] = softClip(shimGain * (shimUpG * uR + shimDnG * dR));

            // ---- twinkle glints from the tail (partly returned into the space on the next sample)
            float twL = 0.0f, twR = 0.0f;
            twinkle.process(0.5f * (lateL + lateR), twDensity, twRng, twL, twR);
            twRet[0] = softClip(twFeed * twL);
            twRet[1] = softClip(twFeed * twR);

            // ---- output: Movement on the tail (+ the shimmer's sub-octave layer): morphing formants, then three bands that
            // swell and wander (lo + mid + hi rebuilds the signal exactly when they are all at unity); early cloud; glints
            float ml = lateL + subGain * dL, mr = lateR + subGain * dR;
            ml = morph[0][2].process(morph[0][1].process(morph[0][0].process(ml)));
            mr = morph[1][2].process(morph[1][1].process(morph[1][0].process(mr)));
            {
                const float loL = bandLo[0].process(ml), lmL = bandMid[0].process(ml);
                const float loR = bandLo[1].process(mr), lmR = bandMid[1].process(mr);
                ml = (waveL[0] * loL + waveL[1] * (lmL - loL) + waveL[2] * (ml - lmL)) * morphComp;
                mr = (waveR[0] * loR + waveR[1] * (lmR - loR) + waveR[2] * (mr - lmR)) * morphComp;
            }
            float wl = (earlyL * earlyGain + ml + twDirect * twL) * outGain;
            float wr = (earlyR * earlyGain + mr + twDirect * twR) * outGain;

            // DC blocker
            const float yl = wl - dcX[0] + dcR * dcY[0]; dcX[0] = wl; dcY[0] = yl;
            const float yr = wr - dcX[1] + dcR * dcY[1]; dcX[1] = wr; dcY[1] = yr;

            outL[s] = softClip(yl);
            outR[s] = softClip(yr);
            blockEnergy += yl * yl + yr * yr;
        }

        // Safety net: if anything ever goes non-finite, silently start over instead of emitting garbage.
        if (isNonFinite(blockEnergy) || isNonFinite(dcY[0]) || isNonFinite(dcY[1]) || isNonFinite(shimRet[0]) || isNonFinite(twRet[0]))
        {
            reset();
            std::fill(outL, outL + n, 0.0f);
            std::fill(outR, outR + n, 0.0f);
            return;
        }

        // renormalise LFO phasors (rotation drift)
        for (int i = 0; i < kCh; ++i)
        {
            const float g = 1.0f / std::sqrt(lfoC[i] * lfoC[i] + lfoS[i] * lfoS[i]);
            lfoC[i] *= g;
            lfoS[i] *= g;
        }

        const float rms = std::sqrt(blockEnergy / (2.0f * (float)n));
        levelAcc += (rms - levelAcc) * levelCoef;
        level.store(levelAcc, std::memory_order_relaxed);
    }

    static inline float softClip(float x)
    {
        // transparent below 0.9, smoothly saturates towards 1.2 above it
        const float ax = std::fabs(x);
        if (ax <= 0.9f) return x;
        const float y = 0.9f + 0.3f * std::tanh((ax - 0.9f) / 0.3f);
        return x < 0.0f ? -y : y;
    }

    // tuning constants (fitted with tests/engine_test.cpp)
public:
    float kOutScale = 0.92f;
    float kOutExp = 0.36f;
    float kShimScale = 0.74f;
    float kLateSustain = 0.78f;
    float kDecayCal = 1.22f;
    float kCloudNorm = 1.0f;
    float kCloudTilt = 0.15f;
    float kTwSend = 0.7f;
    float kSubLevel = 0.6f;
    float kMorphComp = 4.9f; // dB of make-down at Movement 100 % for the formant peaks
#ifdef DEEPFIELD_TEST
    double dbgLateEnergy = 0.0, dbgDiffEnergy = 0.0;
#endif
private:

    double fs = 48000.0;
    bool ready = false;

    Biquad inHP[2], inLP[2];
    Biquad morph[2][3];
    Biquad bandLo[2], bandMid[2]; // Movement's band split: below ~280 Hz, ~280 Hz-2.4 kHz, above
    DelayLine preDelay[2];
    // Pre-delay (Bloom). A new time crossfades to a second read tap instead of gliding the tap: a gliding tap acts like
    // a tape-speed change and bends the pitch by semitones while the knob moves. pdOld -> pdTap over kPdFadeSec.
    float pdTarget = 1000.0f, pdTap = 1000.0f, pdOld = 1000.0f, pdFade = 1.0f, pdFadeStep = 0.01f, pdJump = 24.0f;
    DiffuserStep diffuser[4];
    Cloud cloudA, cloudB;
    SpectralShifter shifter;
    Twinkle twinkle;
    Rng twRng { 0x57A2u };
    float twDensity = 0.0f, twDirect = 0.0f, twFeed = 0.0f, twRet[2] = {};

    DelayLine line[kCh];
    float baseDelay[kCh] = {}, meanDelaySec = 0.17f;
    float lfoHz[kCh] = {}, lfoPhase0[kCh] = {}, lfoC[kCh] = {}, lfoS[kCh] = {}, lfoRotC[kCh] = {}, lfoRotS[kCh] = {};
    float modDepth[kCh] = {}, modTarget[kCh] = {};
    float gain[kCh] = {}, rLo[kCh] = {}, rHi[kCh] = {}, lpLo[kCh] = {}, lpHi[kCh] = {};
    float dampLoCoef = 0.0f, dampHiCoef = 0.0f;

    int rotPairs[kCh / 2][2] = {};
    float rotCos[kCh / 2] = {}, rotSin[kCh / 2] = {}, cRotCos[kCh / 2] = {}, cRotSin[kCh / 2] = {};
    SlowLfo rotLfo[kCh / 2][2], morphLfo[2][4], breathLfo, morphLfo3[2][2], waveLfo[3][2];
    float morphComp = 1.0f, waveL[3] = { 1.0f, 1.0f, 1.0f }, waveR[3] = { 1.0f, 1.0f, 1.0f };

    // Bloom swell: two fixed taps per channel into the input lines (preDelay), their gains, and the direct share
    static constexpr int kSwellTapsPerSide = 16;
    static constexpr float kSwellFirst = 0.07f;
    uint32_t tapDelay[kCh][2] = {};
    float tapSec[kCh][2] = {}, tapCover[kCh][2] = {}, tapGain[kCh][2] = {};
    float swellStart[2] = { 0.065f, 0.065f }, swellDirect[2] = { 1.0f, 1.0f };
    bool swellOn = false;

    float swirlHz[kCh / 2] = {}, swirlPhase0[kCh / 2] = {}, swC[kCh / 2] = {}, swS[kCh / 2] = {};
    double swirlTime = 0.0;

    float outGain = 0.5f, earlyGain = 0.3f, shimGain = 0.0f, shimUpG = 1.0f, shimDnG = 0.0f, shimSubG = 0.0f, subGain = 0.0f;
    float injDirect = 1.0f, injCloud = 0.0f, normA = 1.0f, inGain = 1.0f, freezeAmt = 0.0f;
    float shimRet[2] = {};
    float dcR = 0.999f, dcX[2] = {}, dcY[2] = {};

    Settings target;
    Cur cur {};
    float smoothCoef = 0.1f, freezeCoef = 0.1f, levelCoef = 0.1f, levelAcc = 0.0f;
    std::atomic<float> level { 0.0f };
};

} // namespace deepfield
