// kraken.h - the engine inside corpse/KRAKEN.
//
// SPDX-License-Identifier: MIT
//
// Two halves, the way the panel is drawn.
//
// THE CORPSE (left): a fuzz. Gain into one clipping stage (CORPSE voicing) or two stacked
// (KRAKEN voicing), silicon or germanium diodes, run at 4x so the top end is fizz and not
// aliasing. CORROSION starves it like a dying battery: the bias shifts as a note fades, so the
// tail sputters and breaks up, and a gate closes under it. DECAY is how long a note lives
// before it rots: every pick restarts an envelope that dies away at that rate, so a fuzz with
// endless sustain can be made to choke like a palm mute. LOW / MID / HIGH come after.
//
// THE KRAKEN (right): up to eight arms reaching out of the signal. Each arm is a delay with
// its own feedback, swaying on its own slow, unrelated rate, so the pitch of each repeat
// writhes and no two arms ever line up. TENTACLES is how many arms, DEPTH how far they sway,
// RESONANCE how much each one feeds itself (high enough and they sing at their own pitch).
// BRINE corrodes everything that goes round: each pass is darker and grittier, and the
// arms' output is sample-and-held and bit-reduced. SUBMERGE drowns the arms under a slowly
// swaying low-pass, which is what sound does under water.
//
// Realtime rules: no allocation, no locks, no transcendental functions per sample. Every
// exp / pow / sin is per block.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace kraken
{

static constexpr float kPi = 3.14159265358979f;
static constexpr int kMaxArms = 8;

// Denormals on ARM cost far more than normal arithmetic (docs/NOTES.md, 2026-12-10). Every
// state that rings down towards zero goes through this.
inline float undenorm(float x) { return (x > -1e-20f && x < 1e-20f) ? 0.0f : x; }

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// --------------------------------------------------------------------------------------------
class OnePole
{
public:
    void setCutoff(float hz, float sr)
    {
        hz = clampf(hz, 5.0f, 0.45f * sr);
        a_ = 1.0f - std::exp(-2.0f * kPi * hz / sr);
    }
    void clear() { z_ = 0.0f; }
    float lp(float x) { z_ = undenorm(z_ + (x - z_) * a_); return z_; }
    float hp(float x) { return x - lp(x); }

private:
    float a_ = 0.5f, z_ = 0.0f;
};

// RBJ biquad, transposed direct form II. Coefficients are set per block, never per sample.
class Biquad
{
public:
    void clear() { z1_ = z2_ = 0.0f; }
    float tick(float x)
    {
        const float y = b0_ * x + z1_;
        z1_ = undenorm(b1_ * x - a1_ * y + z2_);
        z2_ = undenorm(b2_ * x - a2_ * y);
        return y;
    }
    void lowShelf(float hz, float db, float sr) { shelf(hz, db, sr, false); }
    void highShelf(float hz, float db, float sr) { shelf(hz, db, sr, true); }
    void peak(float hz, float q, float db, float sr)
    {
        const float A = std::pow(10.0f, db / 40.0f);
        const float w = 2.0f * kPi * hz / sr, c = std::cos(w), al = std::sin(w) / (2.0f * q);
        const float a0 = 1.0f + al / A;
        set((1.0f + al * A) / a0, (-2.0f * c) / a0, (1.0f - al * A) / a0, (-2.0f * c) / a0, (1.0f - al / A) / a0);
    }

private:
    void shelf(float hz, float db, float sr, bool high)
    {
        const float A = std::pow(10.0f, db / 40.0f);
        const float w = 2.0f * kPi * hz / sr, c = std::cos(w), s = std::sin(w);
        const float al = s / 2.0f * std::sqrt(2.0f);   // shelf slope 1
        const float sA = 2.0f * std::sqrt(A) * al;
        float b0, b1, b2, a0, a1, a2;
        if (!high)
        {
            b0 = A * ((A + 1) - (A - 1) * c + sA); b1 = 2 * A * ((A - 1) - (A + 1) * c);
            b2 = A * ((A + 1) - (A - 1) * c - sA); a0 = (A + 1) + (A - 1) * c + sA;
            a1 = -2 * ((A - 1) + (A + 1) * c);     a2 = (A + 1) + (A - 1) * c - sA;
        }
        else
        {
            b0 = A * ((A + 1) + (A - 1) * c + sA); b1 = -2 * A * ((A - 1) + (A + 1) * c);
            b2 = A * ((A + 1) + (A - 1) * c - sA); a0 = (A + 1) - (A - 1) * c + sA;
            a1 = 2 * ((A - 1) - (A + 1) * c);      a2 = (A + 1) - (A - 1) * c - sA;
        }
        set(b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0);
    }
    void set(float b0, float b1, float b2, float a1, float a2) { b0_ = b0; b1_ = b1; b2_ = b2; a1_ = a1; a2_ = a2; }
    float b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
};

// --------------------------------------------------------------------------------------------
// 2x up / down with a 39-tap halfband (remez, pass 0..0.2, stop 0.3..0.5 of the higher rate:
// -69 dB stopband, 0.00003 dB passband ripple). Half the taps of a halfband are zero, so each
// phase is a 20-tap FIR or a plain delay. Two of these in a row give the fuzz 4x.
class Halfband
{
public:
    void clear() { std::memset(up_, 0, sizeof up_); std::memset(ev_, 0, sizeof ev_); std::memset(od_, 0, sizeof od_); u_ = d_ = 0; }

    // One sample in, two out (gain 2 makes up for the zeros stuffed between them).
    void up(float x, float& a, float& b)
    {
        u_ = (u_ + 1) & 31;
        up_[u_] = x;
        up_[u_ + 32] = x;   // mirrored so a 20-sample window never wraps
        const float* h = up_ + u_ + 32 - 19;   // h[0] = x[n-19] ... h[19] = x[n]
        float s = 0.0f;
        for (int j = 0; j < 10; ++j) s += kC[j] * (h[9 - j] + h[10 + j]);
        a = 2.0f * s;
        b = 2.0f * kCentre * h[19 - 9];
    }

    // Two samples in, one out. The pair is (even, odd) of the fast stream, oldest first.
    // Kept on the even phase, so up() then down() is a whole 19-sample delay and not 18.5:
    // the centre tap lands on an odd sample ten steps back, the other 20 taps on the even
    // ones.
    float down(float even, float odd)
    {
        d_ = (d_ + 1) & 31;
        ev_[d_] = even;     ev_[d_ + 32] = even;
        od_[d_] = odd;      od_[d_ + 32] = odd;
        const float* h = ev_ + d_ + 32 - 19;
        float s = 0.0f;
        for (int j = 0; j < 10; ++j) s += kC[j] * (h[9 - j] + h[10 + j]);
        return s + kCentre * od_[d_ + 32 - 10];
    }

private:
    static constexpr float kCentre = 0.5001696716f;
    static constexpr float kC[10] = {
        3.1624106242e-01f, -9.9758867928e-02f, 5.3529681106e-02f, -3.2215832518e-02f,
        1.9788322205e-02f, -1.1886659457e-02f, 6.7759069813e-03f, -3.5509933905e-03f,
        1.6312553901e-03f, -6.3871058397e-04f };
    float up_[64] = {}, ev_[64] = {}, od_[64] = {};
    int u_ = 0, d_ = 0;
};

// --------------------------------------------------------------------------------------------
// The diodes. Both are algebraic (one sqrt at most), so they cost nothing at 4x.
//
// Silicon: a cubic that reaches its rail with zero slope at 1.5 and is flat beyond. Harder
// than tanh, still no corner, so the fizz is the oversampled kind.
inline float clipSilicon(float x)
{
    const float z = clampf(x, -1.5f, 1.5f);
    return z - (4.0f / 27.0f) * z * z * z;
}
// Germanium: softer, and lopsided - the positive half squashes sooner than the negative,
// which is where the even harmonics and the warmth come from. Its DC is removed afterwards.
inline float clipGermanium(float x)
{
    return x > 0.0f ? x / std::sqrt(1.0f + 2.6f * x * x) : x / std::sqrt(1.0f + 0.7f * x * x);
}

// --------------------------------------------------------------------------------------------
struct FuzzSettings
{
    float gain = 1.0f;          // linear drive into the first stage
    bool kraken = false;        // KRAKEN voicing: full range, two stages
    bool germanium = false;
    float corrosion = 0.0f;     // 0..1
    float gateClose = 0.0f;     // per-sample coefficient for the gate closing
    float gateThr = 0.0f;       // linear level the gate opens above
};

// One channel of the corpse.
class Fuzz
{
public:
    void setSampleRate(float sr)
    {
        sr_ = sr;
        tight_.setCutoff(720.0f, sr);      // CORPSE: lose the low end before the diodes
        full_.setCutoff(45.0f, sr);        // KRAKEN: keep it
        inter_.setCutoff(6000.0f, 4.0f * sr);   // between stacked stages, at the 4x rate
        dc_.setCutoff(12.0f, sr);
        envA_ = 1.0f - std::exp(-1.0f / (0.0008f * sr));
        envR_ = 1.0f - std::exp(-1.0f / (0.030f * sr));
        gateOpen_ = 1.0f - std::exp(-1.0f / (0.0015f * sr));
        clear();
    }
    void clear()
    {
        hb1_.clear(); hb2_.clear(); hb2d_.clear(); hb1d_.clear(); tight_.clear(); full_.clear(); inter_.clear(); dc_.clear();
        env_ = 0.0f; gate_ = 0.0f; open_ = false;
    }

    float tick(float x, const FuzzSettings& s)
    {
        // The envelope of what is being played, before the drive, decides the gate and how
        // starved the bias is.
        const float ax = std::fabs(x);
        env_ = undenorm(env_ + (ax - env_) * (ax > env_ ? envA_ : envR_));

        // A gate with hysteresis, so a note hovering at the threshold chatters only when
        // CORROSION asks for it.
        if (env_ > s.gateThr) open_ = true;
        else if (env_ < s.gateThr * 0.6f) open_ = false;
        gate_ = undenorm(gate_ + ((open_ ? 1.0f : 0.0f) - gate_) * (open_ ? gateOpen_ : s.gateClose));

        // The dying battery: as a note fades towards the gate, the operating point slides off
        // centre and the waveform clips on one side only - the splutter of a fuzz with a
        // flat battery. Full strength right at the threshold, nothing on a loud note.
        float bias = 0.0f;
        if (s.corrosion > 0.0f)
        {
            const float rel = clampf(env_ / (s.gateThr * 10.0f + 1e-6f), 0.0f, 1.0f);
            bias = s.corrosion * 0.9f * (1.0f - rel);
        }

        const float pre = (s.kraken ? full_.hp(x) : tight_.hp(x)) * s.gain;

        // 4x: the first 2x stage, then the second 2x stage run on its two outputs in order.
        float a, b, p[4], o[4];
        hb1_.up(pre, a, b);
        hb2_.up(a, p[0], p[1]);
        hb2_.up(b, p[2], p[3]);
        for (int k = 0; k < 4; ++k)
        {
            float v = p[k] + bias;
            v = s.germanium ? clipGermanium(v) - clipGermanium(bias) : clipSilicon(v) - clipSilicon(bias);
            if (s.kraken)
            {
                v = inter_.lp(v) * 3.5f;
                v = s.germanium ? clipGermanium(v) : clipSilicon(v);
            }
            o[k] = v;
        }
        const float e = hb2d_.down(o[0], o[1]);
        const float y = hb1d_.down(e, hb2d_.down(o[2], o[3]));
        // Starving a real fuzz also drops its level; the gate takes the rest. The trim puts a
        // flat-out fuzz around -3.5 dBFS, with room for the arms on top; the stacked KRAKEN
        // voicing is squarer, so louder for the same peak, and gets less.
        return dc_.hp(y) * gate_ * (1.0f - 0.35f * s.corrosion) * (s.kraken ? 0.50f : 0.67f);
    }

private:
    float sr_ = 44100.0f;
    Halfband hb1_, hb2_, hb2d_, hb1d_;
    OnePole tight_, full_, inter_, dc_;
    float env_ = 0.0f, gate_ = 0.0f, envA_ = 0.0f, envR_ = 0.0f, gateOpen_ = 0.0f;
    bool open_ = false;
};

// --------------------------------------------------------------------------------------------
// Pick detector for DECAY, taken from Corpsewall 1.2.0 unchanged: the energy of the last 20 ms
// against the 20 ms before it. That one was measured on held and chugged distorted chords in
// E, D and B and fires once per note on all of them, which matters here because DRIP feeds it
// a signal full of echoes.
class Onset
{
public:
    void setSampleRate(float sr)
    {
        sr_ = sr;
        hp_.setCutoff(900.0f, sr);
        win_ = (int)(0.020f * sr);
        if (win_ < 16) win_ = 16;
        if (2 * win_ > kRing - 1) win_ = (kRing - 1) / 2;
        inv_ = 1.0f / (float)win_;
        peakFall_ = 1.0f - std::exp(-1.0f / (1.2f * sr));   // peak memory ~1.2 s, about a bar
        clear();
    }
    void clear()
    {
        hp_.clear();
        std::memset(ring_, 0, sizeof ring_);
        w_ = 0; hold_ = 0; resum_ = 0;
        now_ = prev_ = 0.0; peak_ = 0.0f;
    }

    // sensitivity: 1 = anything, 0 = only hard hits. Returns true on the sample an onset starts.
    bool tick(float x, float sensitivity)
    {
        const float h = hp_.hp(x);
        const float e = h * h;
        // Two adjacent windows kept as running sums: a sample enters "now", moves into "prev"
        // win_ samples later, and leaves win_ after that.
        const float mid = ring_[(w_ - win_) & (kRing - 1)];
        const float old = ring_[(w_ - 2 * win_) & (kRing - 1)];
        now_ += (double)e - mid;
        prev_ += (double)mid - old;
        ring_[w_] = e;
        w_ = (w_ + 1) & (kRing - 1);
        // Running sums drift with rounding over hours. Rebuild them exactly once a second.
        if (++resum_ >= (int)sr_) resum();
        if (now_ < 0.0) now_ = 0.0;
        if (prev_ < 0.0) prev_ = 0.0;

        const float en = (float)now_ * inv_, ep = (float)prev_ * inv_;
        // A running peak, fast up and slow down, so "loud for this performance" has a meaning.
        if (en > peak_) peak_ = en;
        else peak_ = undenorm(peak_ + (en - peak_) * peakFall_);

        if (hold_ > 0) { --hold_; return false; }
        // The rise decides whether something started; a floor under the running peak decides
        // whether it was played hard enough to count. At full sensitivity the floor is out of
        // the way and every note re-rolls, which is what a rhythm part wants. Wound down, only
        // accents re-roll and the voices hold through a phrase.
        const float need = 2.5f + (1.0f - sensitivity) * 6.0f;
        const float f = (1.0f - sensitivity) * 0.5f;
        if (en > ep * need && en > 4.0e-8f && en >= peak_ * f * f)
        {
            hold_ = (int)(0.030f * sr_);   // 30 ms: a 16th at 150 bpm is 100 ms apart
            return true;
        }
        return false;
    }

private:
    void resum()
    {
        resum_ = 0;
        double a = 0.0, b = 0.0;
        for (int i = 1; i <= win_; ++i) a += ring_[(w_ - i) & (kRing - 1)];
        for (int i = win_ + 1; i <= 2 * win_; ++i) b += ring_[(w_ - i) & (kRing - 1)];
        now_ = a; prev_ = b;
    }

    static constexpr int kRing = 4096;     // two 20 ms windows at up to 96 kHz
    float ring_[kRing] = {};
    int w_ = 0, win_ = 882, hold_ = 0, resum_ = 0;
    double now_ = 0.0, prev_ = 0.0;
    float sr_ = 44100.0f, inv_ = 1.0f / 882.0f, peak_ = 0.0f, peakFall_ = 0.0f;
    OnePole hp_;
};

// --------------------------------------------------------------------------------------------
// A delay line long enough for the furthest arm at its deepest reach.
class Line
{
public:
    static constexpr int CAP = 8192;   // 186 ms at 44.1 kHz
    void clear() { std::memset(buf_, 0, sizeof buf_); w_ = 0; }
    void write(float v) { buf_[w_] = undenorm(v); w_ = (w_ + 1) & (CAP - 1); }

    // Linear interpolation. The arms sway slowly, so the extra brightness of cubic is not
    // worth its cost times eight; BRINE darkens the loop anyway.
    float read(float d) const
    {
        d = clampf(d, 2.0f, (float)CAP - 4.0f);
        const int di = (int)d;
        const float f = d - (float)di;
        const float y1 = buf_[(w_ - di) & (CAP - 1)];
        const float y2 = buf_[(w_ - di - 1) & (CAP - 1)];
        return y1 + (y2 - y1) * f;
    }

private:
    float buf_[CAP] = {};
    int w_ = 0;
};

// A sine LFO as a rotating phasor: two multiplies a sample, no sin().
class Lfo
{
public:
    void setRate(float hz, float sr)
    {
        const float w = 2.0f * kPi * hz / sr;
        c_ = std::cos(w);
        s_ = std::sin(w);
        // Rounding makes the phasor's length creep. Put it back on the circle once a block.
        const float r = std::sqrt(x_ * x_ + y_ * y_);
        if (r > 0.0f) { x_ /= r; y_ /= r; } else { x_ = 1.0f; y_ = 0.0f; }
    }
    void setPhase(float turns) { x_ = std::cos(2.0f * kPi * turns); y_ = std::sin(2.0f * kPi * turns); }
    float tick()
    {
        const float nx = x_ * c_ - y_ * s_;
        y_ = x_ * s_ + y_ * c_;
        x_ = nx;
        return y_;
    }

private:
    float c_ = 1.0f, s_ = 0.0f, x_ = 1.0f, y_ = 0.0f;
};

// One tentacle: a feedback delay whose length writhes.
class Arm
{
public:
    void setSampleRate(float sr) { sr_ = sr; clear(); }
    void clear() { line_.clear(); damp_.clear(); }

    // Per block. baseMs: where the arm sits; swayMs: how far it moves; damp: BRINE's
    // low-pass in the loop.
    void set(float baseMs, float swayMs, float rateHz, float feedback, float dampHz)
    {
        base_ = baseMs * 0.001f * sr_;
        sway_ = swayMs * 0.001f * sr_;
        fb_ = feedback;
        lfo_.setRate(rateHz, sr_);
        damp_.setCutoff(dampHz, sr_);
    }
    void setPhase(float turns) { lfo_.setPhase(turns); }

    float tick(float x)
    {
        const float d = base_ + sway_ * lfo_.tick();
        const float y = line_.read(d);
        // The loop is darkened by BRINE and saturated, so high RESONANCE sings and then
        // compresses instead of running away.
        float f = damp_.lp(y) * fb_;
        f = f / std::sqrt(1.0f + f * f);
        line_.write(x + f);
        return y;
    }
    // A switched-out arm keeps listening, so it does not replay old audio when it comes back
    // (the lesson of Corpsewall 1.1.0).
    void feed(float x) { line_.write(x); }

private:
    float sr_ = 44100.0f, base_ = 300.0f, sway_ = 0.0f, fb_ = 0.0f;
    Line line_;
    OnePole damp_;
    Lfo lfo_;
};

// BRINE's crust on the arms' output: sample-and-hold to a lower rate, then fewer bits.
class Crush
{
public:
    void clear() { ph_ = 1.0f; hl_ = hr_ = 0.0f; }
    void set(float holdStep, float levels) { step_ = holdStep; q_ = levels; iq_ = 1.0f / levels; }
    void tick(float& l, float& r)
    {
        ph_ += step_;
        if (ph_ >= 1.0f)
        {
            ph_ -= 1.0f;
            hl_ = std::floor(l * q_ + 0.5f) * iq_;
            hr_ = std::floor(r * q_ + 0.5f) * iq_;
        }
        l = hl_;
        r = hr_;
    }

private:
    float ph_ = 1.0f, step_ = 1.0f, q_ = 32768.0f, iq_ = 1.0f / 32768.0f, hl_ = 0.0f, hr_ = 0.0f;
};

// A state-variable low-pass (Chamberlin, the stable form), for SUBMERGE.
class Svf
{
public:
    void clear() { lp_ = bp_ = 0.0f; }
    void set(float hz, float q, float sr)
    {
        f_ = 2.0f * std::sin(kPi * clampf(hz, 20.0f, 0.2f * sr) / sr);
        damp_ = 1.0f / q;
    }
    float tick(float x)
    {
        lp_ = undenorm(lp_ + f_ * bp_);
        const float hp = x - lp_ - damp_ * bp_;
        bp_ = undenorm(bp_ + f_ * hp);
        return lp_;
    }

private:
    float f_ = 0.1f, damp_ = 0.5f, lp_ = 0.0f, bp_ = 0.0f;
};

// Where each arm sits, in ms. Not a series: the ratios are chosen so no two arms' repeats
// ever land together and build a pitch, until RESONANCE is up and they are meant to.
static constexpr float kArmMs[kMaxArms] = { 6.1f, 9.7f, 14.3f, 19.9f, 26.6f, 34.7f, 44.1f, 55.3f };
// And each arm's sway rate at DEPTH 0, in Hz: unrelated to each other, all slow.
static constexpr float kArmHz[kMaxArms] = { 0.13f, 0.21f, 0.17f, 0.29f, 0.37f, 0.23f, 0.43f, 0.31f };

} // namespace kraken
