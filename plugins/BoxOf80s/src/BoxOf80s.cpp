// Box of 80s - an MPC insert effect by DoctorDisco92
//
//   Rockman-style preamp (CLN1 / CLN2 / EDGE / DIST) + chorus + Hi-Z compensation
//   -> dual-echo delay (Halo-style rhythms)
//   -> stereo reverb with three modes (Nocturne / Spring / Plate)
//   + strobe-style tuner on the raw input.
//
// All of this is an original, approximate DSP model written for fun. It is not
// affiliated with, and is not a circuit copy of, any commercial pedal.

#include "mpc_plugin.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr int   kMaxCh = 2;

// Parameter order. Parameter 0 must be harmless: the MPC nudges it on every prepare.
enum ParamIndex
{
    kVolume = 0, kGain, kMode, kChorus, kHiZ, kOutput, kInput,
    kRvbOn, kRvbMode, kRvbLevel, kRvbDecay, kRvbTone, kRvbMod, kRvbHpf, kRvbPre,
    kDlyOn, kDlyRhythm, kDlyTime, kDlyFb, kDlyLevel, kDlyRate, kDlyDepth, kDlyHpf, kDlyTone, kDlySat, kDlyHold, kTempo,
    kTunerOn, kTunerRef, kTunerMute, kTunerNote, kTunerCents, kStrobe,
    kNumParams
};

enum { kCln1 = 0, kCln2, kEdge, kDist };
enum { kRvbNocturne = 0, kRvbSpring, kRvbPlate };
enum { kRhyHalo = 0, kRhyAnalog, kRhyTape, kRhyQuarter, kRhyDotted };

inline float dbToLin(float dB) { return std::pow(10.0f, dB * 0.05f); }
inline float flush(float x) { return (std::fabs(x) < 1e-20f) ? 0.0f : x; }

// ---------------------------------------------------------------- small DSP blocks
struct Smooth
{
    float v = 0.0f, k = 0.002f;
    void snap(float x) { v = x; }
    float next(float t) { v += k * (t - v); return v; }
};

struct OnePole
{
    float z = 0.0f, a = 0.0f;
    void setLp(float hz, float sr) { hz = mpc::clamp(hz, 10.0f, 0.45f * sr); a = std::exp(-2.0f * kPi * hz / sr); }
    float lp(float x) { z = (1.0f - a) * x + a * z; return z; }
    float hp(float x) { return x - lp(x); }
    void reset() { z = 0.0f; }
};

struct Biquad
{
    enum Type { LP, HP, Peak, HiShelf, LoShelf };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(Type t, float f, float q, float gainDb, float sr)
    {
        f = mpc::clamp(f, 10.0f, 0.45f * sr);
        const float w = 2.0f * kPi * f / sr, cw = std::cos(w), sw = std::sin(w);
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float al = sw / (2.0f * q);
        float B0, B1, B2, A0, A1, A2;
        switch (t)
        {
            case LP: B0 = (1 - cw) * 0.5f; B1 = 1 - cw; B2 = B0; A0 = 1 + al; A1 = -2 * cw; A2 = 1 - al; break;
            case HP: B0 = (1 + cw) * 0.5f; B1 = -(1 + cw); B2 = B0; A0 = 1 + al; A1 = -2 * cw; A2 = 1 - al; break;
            case Peak: B0 = 1 + al * A; B1 = -2 * cw; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * cw; A2 = 1 - al / A; break;
            case HiShelf:
            {
                const float s = 2.0f * std::sqrt(A) * al;
                B0 = A * ((A + 1) + (A - 1) * cw + s); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - s);
                A0 = (A + 1) - (A - 1) * cw + s; A1 = 2 * ((A - 1) - (A + 1) * cw); A2 = (A + 1) - (A - 1) * cw - s; break;
            }
            default: // LoShelf
            {
                const float s = 2.0f * std::sqrt(A) * al;
                B0 = A * ((A + 1) - (A - 1) * cw + s); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - s);
                A0 = (A + 1) + (A - 1) * cw + s; A1 = -2 * ((A - 1) + (A + 1) * cw); A2 = (A + 1) + (A - 1) * cw - s; break;
            }
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = flush(b1 * x - a1 * y + z2);
        z2 = flush(b2 * x - a2 * y);
        return y;
    }
    void reset() { z1 = z2 = 0.0f; }
};

// Power-of-two circular buffer with fractional read. Read BEFORE write: read(d) = the sample written d writes ago.
struct DelayLine
{
    std::vector<float> b;
    int mask = 0, w = 0;
    void alloc(int n) { int s = 16; while (s < n + 4) s <<= 1; b.assign((size_t)s, 0.0f); mask = s - 1; w = 0; }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); }
    void write(float x) { b[(size_t)w] = x; w = (w + 1) & mask; }
    float read(float d) const
    {
        const float p = (float)w - d;
        const int i = (int)std::floor(p);
        const float f = p - (float)i;
        return b[(size_t)(i & mask)] * (1.0f - f) + b[(size_t)((i + 1) & mask)] * f;
    }
};

struct Allpass
{
    std::vector<float> b; int w = 0, len = 1; float g = 0.5f;
    void init(int n, float gain) { len = std::max(1, n); b.assign((size_t)len, 0.0f); w = 0; g = gain; }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); }
    float process(float x)
    {
        const float d = b[(size_t)w];
        const float v = x - g * d;
        b[(size_t)w] = flush(v);
        if (++w >= len) w = 0;
        return d + g * v;
    }
};

// Soft-knee-ish feed-forward compressor, gain computed every 8 samples.
struct Compressor
{
    float env = 0, gain = 1, target = 1, atk = 0.01f, rel = 0.0002f; int ctr = 0;
    void setup(float sr) { atk = 1.0f - std::exp(-1.0f / (0.004f * sr)); rel = 1.0f - std::exp(-1.0f / (0.150f * sr)); }
    void reset() { env = 0; gain = target = 1; ctr = 0; }
    float process(float x, float thrDb, float ratio)
    {
        const float a = std::fabs(x);
        env += (a > env ? atk : rel) * (a - env);
        if ((++ctr & 7) == 0)
        {
            const float db = 20.0f * std::log10(env + 1e-9f);
            const float over = db - thrDb;
            target = over > 0.0f ? dbToLin(-over * (1.0f - 1.0f / ratio)) : 1.0f;
        }
        gain += 0.02f * (target - gain);
        return x * gain;
    }
};

struct Lfo
{
    float ph = 0;
    float next(float rateHz, float sr) { ph += rateHz / sr; if (ph >= 1.0f) ph -= 1.0f; return std::sin(2.0f * kPi * ph); }
};

// ---------------------------------------------------------------- chorus (stereo, two voices)
struct Chorus
{
    DelayLine l, r; Lfo lfo; Smooth mix; float sr = 44100.0f;
    void prepare(float s) { sr = s; l.alloc((int)(0.05f * s)); r.alloc((int)(0.05f * s)); mix.snap(0); mix.k = 0.0015f; }
    void reset() { l.clear(); r.clear(); mix.snap(0); }
    // in: mono. Returns left/right outputs.
    void process(float in, bool on, bool stereo, float& oL, float& oR)
    {
        const float m = mix.next(on ? 1.0f : 0.0f);
        const float s = lfo.next(0.8f, sr);
        const float s2 = std::sin(2.0f * kPi * (lfo.ph + 0.5f));
        const float baseD = 0.011f * sr, depth = 0.0035f * sr;
        const float vl = l.read(baseD + depth * s);
        const float vr = r.read(baseD + depth * s2);
        l.write(in); r.write(in);
        if (stereo) { oL = in * (1.0f - 0.5f * m) + vl * 0.5f * m; oR = in * (1.0f - 0.5f * m) + vr * 0.5f * m; }
        else { const float x = in * (1.0f - 0.5f * m) + (vl + vr) * 0.25f * m; oL = oR = x; }
    }
};

// ---------------------------------------------------------------- reverb: 8-line feedback delay network
struct Reverb
{
    static constexpr int N = 8, kMaxLen = 4608;
    DelayLine line[N];
    Allpass diffL[4], diffR[4], disp[20];
    DelayLine preL, preR;
    float lp[N] = {}, lfoPh[N] = {}, lfoRate[N] = {};
    OnePole hpL, hpR, toneL, toneR;
    float sr = 44100.0f;
    int mode = 0, lens[N] = {};
    float gFb[N] = {}, damp = 0.5f, modDepth = 0.0f;

    void prepare(float s)
    {
        sr = s;
        for (int i = 0; i < N; ++i) { line[i].alloc(kMaxLen + 64); lfoPh[i] = (float)i / N; lfoRate[i] = 0.18f + 0.07f * (float)i; }
        preL.alloc((int)(0.26f * s)); preR.alloc((int)(0.26f * s));
        configure(0);
    }
    void clear()
    {
        for (int i = 0; i < N; ++i) { line[i].clear(); lp[i] = 0; }
        for (auto& a : diffL) a.clear();
        for (auto& a : diffR) a.clear();
        for (auto& a : disp) a.clear();
        preL.clear(); preR.clear(); hpL.reset(); hpR.reset(); toneL.reset(); toneR.reset();
    }
    void configure(int m)
    {
        mode = m;
        static const int nocturne[N] = {1117, 1327, 1567, 1873, 2143, 2459, 2837, 3217};
        static const int plate[N]    = {557, 641, 719, 829, 919, 1021, 1151, 1279};
        static const int spring[N]   = {307, 353, 401, 449, 503, 557, 617, 677};
        const int* src = m == kRvbNocturne ? nocturne : (m == kRvbPlate ? plate : spring);
        const float scale = sr / 44100.0f;
        for (int i = 0; i < N; ++i) lens[i] = std::min(kMaxLen, (int)std::lround((float)src[i] * scale));
        const float g = m == kRvbPlate ? 0.65f : 0.55f;
        static const int dl[4] = {142, 107, 379, 277}, dr[4] = {149, 113, 367, 263};
        for (int i = 0; i < 4; ++i) { diffL[i].init((int)(dl[i] * scale), g); diffR[i].init((int)(dr[i] * scale), g); }
        for (int i = 0; i < 20; ++i) disp[i].init((int)((4 + (i * 7) % 9) * scale) + 1, 0.62f);
    }
    // decay/tone/mod are 0..100. Called once per block.
    void update(float decay, float tone, float mod, float hpHz)
    {
        float t60lo, t60hi, modMax;
        if (mode == kRvbNocturne) { t60lo = 1.2f; t60hi = 12.0f; modMax = 14.0f; }
        else if (mode == kRvbPlate) { t60lo = 0.3f; t60hi = 5.0f; modMax = 3.0f; }
        else { t60lo = 0.4f; t60hi = 3.5f; modMax = 2.0f; }
        const float t60 = t60lo * std::pow(t60hi / t60lo, decay * 0.01f);
        for (int i = 0; i < N; ++i) gFb[i] = std::pow(10.0f, -3.0f * (float)lens[i] / (sr * t60));
        const float fc = 1500.0f * std::pow(9.0f, tone * 0.01f);          // 1.5k .. 13.5k
        OnePole d; d.setLp(fc * 0.7f, sr); damp = d.a;
        toneL.setLp(fc, sr); toneR.setLp(fc, sr);
        hpL.setLp(hpHz, sr); hpR.setLp(hpHz, sr);
        modDepth = modMax * mod * 0.01f;
    }
    void process(float inL, float inR, float preSamples, float& oL, float& oR)
    {
        // pre-delay
        float pl = inL, pr = inR;
        if (preSamples > 1.0f) { pl = preL.read(preSamples); pr = preR.read(preSamples); }
        preL.write(inL); preR.write(inR);
        pl = hpL.hp(pl); pr = hpR.hp(pr);
        // input diffusion (or spring dispersion)
        if (mode == kRvbSpring)
        {
            float m = 0.5f * (pl + pr);
            for (auto& a : disp) m = a.process(m);
            pl = pr = m;
        }
        else
        {
            for (int i = 0; i < 4; ++i) { pl = diffL[i].process(pl); pr = diffR[i].process(pr); }
        }
        float d[N];
        const float sr_ = sr;
        for (int i = 0; i < N; ++i)
        {
            lfoPh[i] += lfoRate[i] / sr_; if (lfoPh[i] >= 1.0f) lfoPh[i] -= 1.0f;
            const float m = modDepth * std::sin(2.0f * kPi * lfoPh[i]);
            d[i] = line[i].read((float)lens[i] + m + 2.0f);
            lp[i] = flush((1.0f - damp) * d[i] + damp * lp[i]);
            d[i] = lp[i] * gFb[i];
        }
        // outputs taken before the mix
        float wl = 0.0f, wr = 0.0f;
        for (int i = 0; i < N; i += 2) { wl += ((i & 2) ? -1.0f : 1.0f) * lp[i]; wr += ((i & 2) ? -1.0f : 1.0f) * lp[i + 1]; }
        // Walsh-Hadamard mix (orthogonal)
        for (int h = 1; h < N; h <<= 1)
            for (int i = 0; i < N; i += h << 1)
                for (int j = i; j < i + h; ++j) { const float a = d[j], b = d[j + h]; d[j] = a + b; d[j + h] = a - b; }
        const float norm = 0.35355339f;
        for (int i = 0; i < N; ++i)
        {
            const float in = (i & 1) ? pr : pl;
            line[i].write(flush(in * 0.5f + d[i] * norm));
        }
        oL = toneL.lp(wl) * 0.5f;
        oR = toneR.lp(wr) * 0.5f;
    }
};

// ---------------------------------------------------------------- delay: two heads, Halo-style rhythms
struct DelayFx
{
    DelayLine hl, hr;
    OnePole hpL, hpR, lpL, lpR;
    Lfo lfo, wow;
    Smooth tL, tR;
    float sr = 44100.0f;
    void prepare(float s)
    {
        sr = s; const int n = (int)(1.65f * s);
        hl.alloc(n); hr.alloc(n);
        tL.k = tR.k = 0.0006f;
        tL.snap(0.3f * s); tR.snap(0.3f * s);
    }
    void clear() { hl.clear(); hr.clear(); hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset(); }
    static float sat(float x, float pre) { return std::tanh(x * pre) / std::tanh(pre); }
    void process(float inL, float inR, int rhythm, float timeMs, float fb, float level, float rateHz, float depth,
                 float hpHz, float toneHz, float satPct, bool hold, float& oL, float& oR)
    {
        const float maxS = 1.6f * sr;
        float t0 = mpc::clamp(timeMs * 0.001f * sr, 8.0f, maxS), t1 = t0;
        if (rhythm == kRhyHalo) t1 = t0 * 0.75f; else if (rhythm == kRhyTape) t1 = t0 * 1.03f;
        float tn = toneHz;
        if (rhythm == kRhyAnalog) tn = std::min(tn, 3500.0f); else if (rhythm == kRhyTape) tn = std::min(tn, 4800.0f);
        hpL.setLp(hpHz, sr); hpR.setLp(hpHz, sr); lpL.setLp(tn, sr); lpR.setLp(tn, sr);
        const float modScale = rhythm == kRhyAnalog ? 0.0040f : (rhythm == kRhyTape ? 0.0025f : 0.0015f);
        const float s = lfo.next(rateHz, sr), s2 = std::sin(2.0f * kPi * (lfo.ph + 0.5f));
        float w = 0.0f;
        if (rhythm == kRhyTape) w = 0.0007f * sr * (wow.next(0.45f, sr) * 0.7f + std::sin(2.0f * kPi * wow.ph * 11.0f) * 0.3f);
        const float md = depth * 0.01f * modScale * sr;
        const float dl = mpc::clamp(tL.next(t0) + md * s + w, 4.0f, maxS);
        const float dr = mpc::clamp(tR.next(t1) + md * s2 + w, 4.0f, maxS);
        float yl = hl.read(dl), yr = hr.read(dr);
        const float pre = 1.0f + satPct * 0.04f;
        const float g = hold ? 1.0f : mpc::clamp(fb * 0.0097f, 0.0f, 0.98f);
        float fl = lpL.lp(hpL.hp(sat(yl, pre))) * g;
        float fr = lpR.lp(hpR.hp(sat(yr, pre))) * g;
        const float m = 0.5f * (inL + inR), gate = hold ? 0.0f : 1.0f;
        hl.write(flush(m * gate + fl));
        hr.write(flush(m * gate + fr));
        float wl = yl, wr = yr;
        if (rhythm == kRhyTape)
        {
            wl += 0.45f * hl.read(dl / 3.0f) + 0.6f * hl.read(dl * 0.6667f);
            wr += 0.45f * hr.read(dr / 3.0f) + 0.6f * hr.read(dr * 0.6667f);
            wl *= 0.7f; wr *= 0.7f;
        }
        oL = wl * level; oR = wr * level;
    }
};

// ---------------------------------------------------------------- tuner: YIN on a 2:1 decimated, low-passed copy
struct Tuner
{
    static constexpr int kW = 1024, kTau = 512, kBuf = 2048, kHop = 1024;
    float ring[kBuf] = {}; int rw = 0, cnt = 0;
    float work[kW + kTau] = {}, d[kTau] = {};
    int tau = 0; bool busy = false, odd = false;
    float prev = 0.0f, sr = 44100.0f, freq = 0.0f, energy = 0.0f;
    Biquad pre;
    void prepare(float s) { sr = s; pre.set(Biquad::LP, 1800.0f, 0.7071f, 0, s); reset(); }
    void reset() { std::memset(ring, 0, sizeof(ring)); rw = cnt = 0; busy = false; freq = 0; prev = 0; pre.reset(); }
    // returns true when a new estimate is ready (freq = 0 means no pitch)
    bool push(float x)
    {
        const float y = pre.process(x);
        if (!odd) { prev = y; odd = true; return false; }
        odd = false;
        ring[rw] = 0.5f * (prev + y); rw = (rw + 1) % kBuf; ++cnt;
        bool done = false;
        if (!busy && cnt >= kHop)
        {
            cnt = 0;
            int p = (rw - (kW + kTau) + kBuf) % kBuf;
            energy = 0.0f;
            for (int i = 0; i < kW + kTau; ++i) { work[i] = ring[(p + i) % kBuf]; energy += work[i] * work[i]; }
            energy /= (float)(kW + kTau);
            busy = true; tau = 1;
        }
        if (busy)
        {
            float s = 0.0f;
            for (int j = 0; j < kW; ++j) { const float e = work[j] - work[j + tau]; s += e * e; }
            d[tau] = s;
            if (++tau >= kTau) { busy = false; finish(); done = true; }
        }
        return done;
    }
    void finish()
    {
        if (energy < 2e-6f) { freq = 0.0f; return; }
        static float cm[kTau];
        float run = 0.0f; cm[0] = 1.0f;
        for (int t = 1; t < kTau; ++t) { run += d[t]; cm[t] = run > 0.0f ? d[t] * (float)t / run : 1.0f; }
        const float fs = sr * 0.5f;
        const int tmin = std::max(2, (int)(fs / 1400.0f));
        int best = -1;
        for (int t = tmin; t < kTau - 1; ++t)
            if (cm[t] < 0.15f) { while (t + 1 < kTau - 1 && cm[t + 1] < cm[t]) ++t; best = t; break; }
        if (best < 0) { freq = 0.0f; return; }
        float tp = (float)best;
        const float a = cm[best - 1], b = cm[best], c = cm[best + 1], den = a - 2.0f * b + c;
        if (std::fabs(den) > 1e-9f) tp += 0.5f * (a - c) / den;
        freq = fs / tp;
    }
};

const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

} // namespace

class BoxOf80s : public mpc::Plugin
{
public:
    BoxOf80s() : mpc::Plugin(makeInfo())
    {
        addParam(mpc::floatParam("volume", "Volume", -12.0f, 12.0f, 0.0f, "dB", 1));           // 0 (harmless)
        addParam(mpc::floatParam("gain", "Input Gain", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(mpc::choiceParam("mode", "Mode", {"CLN1", "CLN2", "EDGE", "DIST"}, 1));
        addParam(mpc::boolParam("chorus", "Chorus", false));
        addParam(mpc::boolParam("hiz", "Hi-Z", true));
        addParam(mpc::choiceParam("output", "Output", {"Mono", "Stereo"}, 1));
        addParam(mpc::choiceParam("input", "Input", {"Both", "Left", "Right"}, 0));

        addParam(mpc::boolParam("rvb_on", "Reverb", true));
        addParam(mpc::choiceParam("rvb_mode", "Rvb Mode", {"Nocturne", "Spring", "Plate"}, 0));
        addParam(mpc::floatParam("rvb_level", "Rvb Level", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(mpc::floatParam("rvb_decay", "Rvb Decay", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(mpc::floatParam("rvb_tone", "Rvb Tone", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(mpc::floatParam("rvb_mod", "Rvb Mod", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(mpc::logParam("rvb_hpf", "Rvb HPF", 20.0f, 1000.0f, 80.0f, "Hz", 0));
        addParam(mpc::floatParam("rvb_pre", "Pre-Delay", 0.0f, 250.0f, 0.0f, "ms", 0));

        addParam(mpc::boolParam("dly_on", "Delay", false));
        addParam(mpc::choiceParam("dly_rhythm", "Rhythm", {"Halo", "Analog", "Tape", "Quarter", "Dotted 8th"}, 0));
        addParam(mpc::logParam("dly_time", "Dly Time", 20.0f, 1500.0f, 380.0f, "ms", 0));
        addParam(mpc::floatParam("dly_fb", "Dly Feedback", 0.0f, 100.0f, 35.0f, "%", 0));
        addParam(mpc::floatParam("dly_level", "Dly Level", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(mpc::floatParam("dly_rate", "Dly Rate", 0.1f, 8.0f, 1.0f, "Hz", 1));
        addParam(mpc::floatParam("dly_depth", "Dly Depth", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(mpc::logParam("dly_hpf", "Dly HPF", 20.0f, 2000.0f, 100.0f, "Hz", 0));
        addParam(mpc::logParam("dly_tone", "Dly Tone", 800.0f, 12000.0f, 5000.0f, "Hz", 0));
        addParam(mpc::floatParam("dly_sat", "Dly Saturate", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(mpc::boolParam("dly_hold", "Dly Hold", false));
        addParam(mpc::floatParam("tempo", "Tempo", 40.0f, 240.0f, 120.0f, "BPM", 0));

        addParam(mpc::boolParam("tuner_on", "Tuner", false));
        addParam(mpc::intParam("tuner_ref", "Ref Pitch", 430, 450, 440, "Hz"));
        addParam(mpc::boolParam("tuner_mute", "Tuner Mute", true));
        { mpc::Param p = mpc::floatParam("tuner_note", "Tuner Note", 0.0f, 127.0f, 0.0f, "", 0); p.automatable = false; addParam(p); }
        { mpc::Param p = mpc::floatParam("tuner_cents", "Tuner Cents", -50.0f, 50.0f, 0.0f, "ct", 0); p.automatable = false; addParam(p); }
        { mpc::Param p = mpc::floatParam("tuner_strobe", "Strobe Phase", 0.0f, 1.0f, 0.0f, "", 3); p.automatable = false; addParam(p); }

        addProgram("Rockman Clean", preset({{kMode, 1}, {kGain, 45}, {kChorus, 1}, {kRvbLevel, 18}}));
        addProgram("Rockman Lead", preset({{kMode, 3}, {kGain, 70}, {kChorus, 1}, {kDlyOn, 1}, {kDlyLevel, 28}, {kRvbLevel, 22}}));
        addProgram("Edge Chime", preset({{kMode, 2}, {kGain, 50}, {kChorus, 1}, {kDlyOn, 1}, {kDlyRhythm, 4}, {kDlyLevel, 30}}));
        addProgram("Spring Clean", preset({{kMode, 0}, {kRvbMode, 1}, {kRvbLevel, 35}, {kRvbDecay, 45}}));
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = (float)sampleRate;
        chorus_.prepare(sr_); reverb_.prepare(sr_); delay_.prepare(sr_); tuner_.prepare(sr_);
        comp_.setup(sr_);
        lastRvbMode_ = -1; lastMode_ = -1;
        reset();
    }

    void reset() override
    {
        chorus_.reset(); reverb_.clear(); delay_.clear(); tuner_.reset(); comp_.reset();
        for (Biquad& b : eq_) b.reset();
        hiz1_.reset(); hiz2_.reset(); hpIn_.reset(); preLp_.reset(); postLp_.reset();
        vol_.k = 0.003f; vol_.snap(dbToLin(get(kVolume)));
        gain_.k = 0.003f; gain_.snap(1.0f);
        strobePhase_ = get(kStrobe); centsSm_ = 0.0f; blocksSinceNote_ = 1000; haveSignal_ = false;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        const int nOut = mpc::clamp(ctx.numOutputs, 0, kMaxCh);
        if (nOut == 0) return;
        auto inSample = [&](int ch, int i) -> float {
            return (ctx.inputs && ch < ctx.numInputs && ctx.inputs[ch]) ? ctx.inputs[ch][i] : 0.0f;
        };

        // ---- read parameters once per block
        const int mode = get(kMode) < 0 ? 0 : getInt(kMode);
        const float inGainPct = get(kGain);
        const bool chorusOn = getBool(kChorus), hiz = getBool(kHiZ), stereo = getInt(kOutput) == 1;
        const int inputSel = getInt(kInput);
        const float volTarget = dbToLin(get(kVolume));
        const bool rvbOn = getBool(kRvbOn), dlyOn = getBool(kDlyOn), tunerOn = getBool(kTunerOn);
        const int rvbMode = getInt(kRvbMode), rhythm = getInt(kDlyRhythm);

        if (mode != lastMode_) { configureAmp(mode); lastMode_ = mode; }
        // drive in dB per mode
        float driveDb, outTrim, thr, ratio;
        switch (mode)
        {
            case kCln1: driveDb = -3.0f + inGainPct * 0.15f; outTrim = 1.0f; thr = -26.0f; ratio = 3.0f; break;
            case kCln2: driveDb = -3.0f + inGainPct * 0.12f; outTrim = 1.0f; thr = -24.0f; ratio = 4.0f; break;
            case kEdge: driveDb = 6.0f + inGainPct * 0.26f; outTrim = 1.30f; thr = -30.0f; ratio = 4.0f; break;
            default:    driveDb = 16.0f + inGainPct * 0.32f; outTrim = 0.75f; thr = -34.0f; ratio = 6.0f; break;
        }
        const float gainTarget = dbToLin(driveDb);

        if (rvbMode != lastRvbMode_) { reverb_.configure(rvbMode); reverb_.clear(); lastRvbMode_ = rvbMode; }
        reverb_.update(get(kRvbDecay), get(kRvbTone), get(kRvbMod), get(kRvbHpf));
        const float rvbLevel = get(kRvbLevel) * 0.01f * 1.4f, preSamples = get(kRvbPre) * 0.001f * sr_;

        float bpm = (float)(ctx.transport.tempoValid ? ctx.transport.bpm : get(kTempo));
        if (bpm < 30.0f || bpm > 300.0f) bpm = get(kTempo);
        float timeMs = get(kDlyTime);
        if (rhythm == kRhyQuarter) timeMs = 60000.0f / bpm; else if (rhythm == kRhyDotted) timeMs = 45000.0f / bpm;
        const float dlyLevel = get(kDlyLevel) * 0.01f, dlyFb = get(kDlyFb), dlyRate = get(kDlyRate), dlyDepth = get(kDlyDepth);
        const float dlyHp = get(kDlyHpf), dlyTone = get(kDlyTone), dlySat = get(kDlySat);
        const bool hold = getBool(kDlyHold);
        const float tunerRef = get(kTunerRef);
        const bool tunerMute = getBool(kTunerMute);

        for (int i = 0; i < n; ++i)
        {
            // ---- input select
            const float l = inSample(0, i), r = inSample(ctx.numInputs > 1 ? 1 : 0, i);
            float x;
            if (inputSel == 1) x = l; else if (inputSel == 2) x = r; else x = (l + r) * 0.7071f;

            if (tunerOn && tuner_.push(x)) updateTuner(tunerRef);

            // ---- preamp
            const float g = gain_.next(gainTarget);
            float y = x;
            if (hiz) { y = hiz1_.process(y); y = hiz2_.process(y) * 1.26f; }
            y = ampStage(y, g, mode, thr, ratio) * outTrim * vol_.next(volTarget);

            // ---- chorus -> stereo
            float cl, cr;
            chorus_.process(y, chorusOn, stereo, cl, cr);

            float ol = cl, orr = cr;
            // ---- delay
            if (dlyOn || delayRing_ > 0)
            {
                float dl, dr;
                delay_.process(cl, cr, rhythm, timeMs, dlyOn ? dlyFb : 0.0f, dlyLevel, dlyRate, dlyDepth, dlyHp, dlyTone, dlySat,
                               hold && dlyOn, dl, dr);
                if (!dlyOn) { dl *= 0.0f; dr *= 0.0f; }
                ol += dl; orr += dr;
            }
            // ---- reverb
            if (rvbOn)
            {
                float wl, wr;
                reverb_.process(ol, orr, preSamples, wl, wr);
                ol += wl * rvbLevel; orr += wr * rvbLevel;
            }
            if (tunerOn && tunerMute) { ol = 0.0f; orr = 0.0f; }
            ctx.outputs[0][i] = ol;
            if (nOut > 1) ctx.outputs[1][i] = orr;
        }
        if (!dlyOn && delayRing_ > 0) delayRing_ -= n; else if (dlyOn) delayRing_ = (int)(2.0f * sr_);

        if (tunerOn) updateStrobe(n);
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index == kTunerNote)
        {
            const int m = (int)std::lround(plain);
            if (m <= 0) { out = "--"; return true; }
            out = std::string(kNoteNames[m % 12]) + std::to_string(m / 12 - 1);
            return true;
        }
        if (index == kTunerCents)
        {
            char b[24]; std::snprintf(b, sizeof(b), "%+d", (int)std::lround(plain)); out = b; return true;
        }
        if (index == kVolume || index == kGain) return false;
        return false;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Box of 80s";
        info.vendor = "DoctorDisco92";
        info.uniqueId = MPC_FOURCC('B', 'x', 'E', 'i');
        info.version = 1000;
        info.isInstrument = false;
        info.numInputs = 2;
        info.numOutputs = 2;
        info.tailSamples = 12 * 48000;
        return info;
    }

    std::vector<float> preset(std::initializer_list<std::pair<int, float>> over)
    {
        std::vector<float> v((size_t)kNumParams);
        for (int i = 0; i < kNumParams; ++i) v[(size_t)i] = param(i).def;
        for (const auto& o : over) v[(size_t)o.first] = o.second;
        return v;
    }

    // Per-mode EQ voicing. Called when the mode changes.
    void configureAmp(int mode)
    {
        const float s = sr_;
        hiz1_.set(Biquad::Peak, 3200.0f, 0.7f, 4.5f, s);
        hiz2_.set(Biquad::HiShelf, 5500.0f, 0.7f, 4.0f, s);
        preLp_.set(Biquad::LP, 9000.0f, 0.7071f, 0, s);
        switch (mode)
        {
            case kCln1:
                hpIn_.set(Biquad::HP, 150.0f, 0.7071f, 0, s);
                eq_[0].set(Biquad::Peak, 1200.0f, 1.0f, 4.0f, s);
                eq_[1].set(Biquad::Peak, 3500.0f, 1.0f, 1.0f, s);
                postLp_.set(Biquad::LP, 7000.0f, 0.7071f, 0, s); break;
            case kCln2:
                hpIn_.set(Biquad::HP, 60.0f, 0.7071f, 0, s);
                eq_[0].set(Biquad::Peak, 250.0f, 0.8f, -1.5f, s);
                eq_[1].set(Biquad::HiShelf, 8000.0f, 0.7f, 3.5f, s);
                postLp_.set(Biquad::LP, 13000.0f, 0.7071f, 0, s); break;
            case kEdge:
                hpIn_.set(Biquad::HP, 100.0f, 0.7071f, 0, s);
                eq_[0].set(Biquad::Peak, 1600.0f, 0.9f, 3.0f, s);
                eq_[1].set(Biquad::Peak, 400.0f, 0.8f, -1.0f, s);
                postLp_.set(Biquad::LP, 6500.0f, 0.7071f, 0, s); break;
            default:
                hpIn_.set(Biquad::HP, 150.0f, 0.7071f, 0, s);
                eq_[0].set(Biquad::Peak, 700.0f, 0.7f, -3.5f, s);
                eq_[1].set(Biquad::Peak, 3500.0f, 0.9f, 3.0f, s);
                postLp_.set(Biquad::LP, 5500.0f, 0.7071f, 0, s); break;
        }
    }

    float ampStage(float x, float g, int mode, float thr, float ratio)
    {
        float y = hpIn_.process(x);
        y = preLp_.process(y);
        y *= g;
        if (mode == kCln1 || mode == kCln2)
        {
            y = comp_.process(y, thr, ratio) * 1.4f;
            y = std::tanh(y * 0.8f) * 1.25f;                       // gentle limiting only
        }
        else if (mode == kEdge)
        {
            y = comp_.process(y, thr, ratio);
            y = std::tanh(y + 0.12f) - std::tanh(0.12f);           // asymmetric soft clip
        }
        else
        {
            y = comp_.process(y, thr, ratio);
            y = std::tanh(y * 1.6f + 0.18f) - std::tanh(0.18f);    // two cascaded stages
            y = std::tanh(y * 2.2f);
        }
        y = eq_[0].process(y);
        y = eq_[1].process(y);
        return postLp_.process(y);
    }

    void updateTuner(float ref)
    {
        if (tuner_.freq <= 0.0f) { if (++blocksSinceNote_ > 2) haveSignal_ = false; return; }
        blocksSinceNote_ = 0; haveSignal_ = true;
        const float midi = 69.0f + 12.0f * std::log2(tuner_.freq / ref);
        const float note = std::round(midi);
        float cents = (midi - note) * 100.0f;
        centsSm_ += 0.5f * (cents - centsSm_);
        if (note >= 1.0f && note <= 127.0f) set(kTunerNote, note);
        set(kTunerCents, mpc::clamp(centsSm_, -50.0f, 50.0f));
    }

    // Strobe phase: spins faster the further from pitch. The skin shows it as a looping film strip.
    void updateStrobe(int frames)
    {
        if (!haveSignal_) return;
        const float revPerSec = mpc::clamp(centsSm_ * 0.12f, -4.0f, 4.0f);
        strobePhase_ += revPerSec * (float)frames / sr_;
        strobePhase_ -= std::floor(strobePhase_);
        const float q = std::round(strobePhase_ * 16.0f) / 16.0f;     // 16 steps = 16 frames of the strip
        if (std::fabs(q - get(kStrobe)) > 0.001f) set(kStrobe, q);
    }

    float sr_ = 44100.0f;
    int lastMode_ = -1, lastRvbMode_ = -1, delayRing_ = 0, blocksSinceNote_ = 1000;
    float strobePhase_ = 0.0f, centsSm_ = 0.0f; bool haveSignal_ = false;
    Smooth vol_, gain_;
    Biquad hiz1_, hiz2_, hpIn_, preLp_, postLp_, eq_[2];
    Compressor comp_;
    Chorus chorus_;
    Reverb reverb_;
    DelayFx delay_;
    Tuner tuner_;
};

MPC_PLUGIN_ENTRY(BoxOf80s)
