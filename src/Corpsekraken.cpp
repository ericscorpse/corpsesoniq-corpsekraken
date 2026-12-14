// corpse/KRAKEN - Corpsesoniq
//
// SPDX-License-Identifier: MIT
//
// Eldritch decay and distortion. A fuzz (the corpse) and a nest of writhing feedback delays
// (the kraken), in either order.
//
//   MODE = DIRT:  in -> FUZZ -> EQ ---------+---------------------------> mix -> VOLUME -> out
//                                           '-> ARMS -> SUBMERGE -> BRINE -^
//
//   MODE = DRIP:  in --------------+-------------------------> mix -> FUZZ -> EQ -> VOLUME -> out
//                                  '-> ARMS -> SUBMERGE -> BRINE -^
//
// DIRT is a fuzz with something living in its echoes. DRIP feeds the writhing arms into the
// fuzz, so their pitch-swaying repeats get clipped together with the note: much nastier.
//
// The left footswitch is bypass (amber lamp). The right one wakes the kraken (green lamp):
// with it off, the arms go quiet and it is a fuzz pedal.
//
// The engine is in kraken.h.

#include "mpc_plugin.h"
#include "kraken.h"

#include <algorithm>
#include <cstdio>
#include <string>

class Corpsekraken : public mpc::Plugin
{
public:
    // Parameter order is permanent once anyone has a project saved: new ones go on the end.
    enum { kVolume = 0, kGain, kCorrosion, kDecay, kLow, kMid, kHigh,
           kDepth, kTentacles, kResonance, kBrine, kMix,
           kVoicing, kClip, kSubmerge, kMode, kBypass, kKraken, kMeter, kNumParams };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Corpsekraken";
        i.vendor = "Corpsesoniq";
        i.uniqueId = MPC_FOURCC('C', 'k', 'r', 'k');
        i.version = 1100;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.tailSamples = 88200;   // two seconds: the arms ring a long way at full RESONANCE
        return i;
    }

    Corpsekraken() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        // Parameter 0 is nudged by the host on every load, so it is the one that only changes
        // level.
        addParam(floatParam("volume", "Volume", 0.0f, 100.0f, 70.0f, "%", 0));
        // -- the corpse --
        addParam(floatParam("gain", "Gain", 0.0f, 100.0f, 60.0f, "%", 0));
        // How flat the battery is: the gate threshold and how much the bias slides as a note
        // dies. Up past halfway the tails splutter; at the top they break into pieces.
        addParam(floatParam("corrosion", "Corrosion", 0.0f, 100.0f, 15.0f, "%", 0));
        // How long each note lives before it rots away: 60 ms (choked) to 4 s, and at the top
        // it never does. Every pick starts the clock again.
        addParam(floatParam("decay", "Decay", 0.0f, 100.0f, 85.0f, "%", 0));
        addParam(floatParam("low", "Low", 0.0f, 100.0f, 55.0f, "%", 0));
        addParam(floatParam("mid", "Mid", 0.0f, 100.0f, 45.0f, "%", 0));
        addParam(floatParam("high", "High", 0.0f, 100.0f, 50.0f, "%", 0));
        // -- the kraken --
        // How far the arms sway, and how fast. At zero they are still: plain multi-tap echoes.
        addParam(floatParam("depth", "Depth", 0.0f, 100.0f, 40.0f, "%", 0));
        // How many arms, one to eight. In between, the next arm fades in.
        addParam(floatParam("tentacles", "Tentacles", 0.0f, 100.0f, 43.0f, "%", 0));
        // How much each arm feeds itself. High, the arms sing at their own pitches.
        addParam(floatParam("resonance", "Resonance", 0.0f, 100.0f, 35.0f, "%", 0));
        // Salt: darkens and saturates every pass round the arms, and crushes their output.
        addParam(floatParam("brine", "Brine", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(floatParam("mix", "Mix", 0.0f, 100.0f, 35.0f, "%", 0));
        // -- the switches --
        // CORPSE: tight, one clipping stage, the low end cut before the diodes.
        // KRAKEN: full range, two stages stacked. Sustain for days.
        addParam(choiceParam("voicing", "Voicing", {"CORPSE", "KRAKEN"}, 0));
        addParam(choiceParam("clip", "Clip", {"SILICON", "GERMANIUM"}, 0));
        addParam(choiceParam("submerge", "Submerge", {"OFF", "ON"}, 0));
        addParam(choiceParam("mode", "Mode", {"DIRT", "DRIP"}, 0));
        addParam(choiceParam("bypass", "Bypass", {"BYPASS", "ON"}, 1));
        addParam(choiceParam("kraken", "Decay/Crush", {"ASLEEP", "AWAKE"}, 1));
        // Added in 1.1.0. Driven by the plugin, not the user: where the porthole's needle
        // points. 0 is the needle at rest, 60 is +3 VU. Steps are equal in voltage, the way a
        // real VU movement deflects, so the painted scale's crowding at the top is where the
        // needle's own resolution is.
        addParam(intParam("meter", "Meter", 0, kMeterFrames - 1, 0, ""));

        if (numParams() != kNumParams) mpc::log("Corpsekraken: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlock*/) override
    {
        sr_ = (float)sampleRate;
        fuzzL_.setSampleRate(sr_);
        fuzzR_.setSampleRate(sr_);
        for (int a = 0; a < kraken::kMaxArms; ++a)
        {
            arm_[a].setSampleRate(sr_);
            // Spread the starting phases so the arms do not set off in step.
            arm_[a].setPhase(0.137f * (float)a + 0.05f);
        }
        clearAll();
        volSm_ = mixSm_ = 0.0f;
        onSm_ = get(kBypass) >= 0.5f ? 1.0f : 0.0f;
        awakeSm_ = get(kKraken) >= 0.5f ? 1.0f : 0.0f;
        subSm_ = get(kSubmerge) >= 0.5f ? 1.0f : 0.0f;
        mode_ = get(kMode) >= 0.5f ? 1 : 0;
        modeGain_ = 1.0f;
        for (float& g : armSm_) g = 0.0f;
        armInit_ = true;
        subPhase_ = 0.0f;
        lastEq_[0] = lastEq_[1] = lastEq_[2] = -1.0f;
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char b[32];
        switch (index)
        {
        case kVolume:   std::snprintf(b, sizeof b, "%+.1f dB", (double)volumeDb(v)); break;
        case kGain:     std::snprintf(b, sizeof b, "+%.0f dB", (double)gainDb(v)); break;
        case kDecay:
        {
            if (v >= 99.5f) { out = "forever"; return true; }
            const float t = decaySeconds(v);
            if (t < 1.0f) std::snprintf(b, sizeof b, "%.0f ms", (double)(t * 1000.0f));
            else std::snprintf(b, sizeof b, "%.2f s", (double)t);
            break;
        }
        case kLow: case kMid: case kHigh:
            std::snprintf(b, sizeof b, "%+.1f dB", (double)eqDb(v)); break;
        case kTentacles: std::snprintf(b, sizeof b, "%.1f arms", (double)armsFrom(v)); break;
        default: return false;
        }
        out = b;
        return true;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1) return;

        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        const float* inL = (ctx.numInputs > 0 && ctx.inputs) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.numInputs > 1 && ctx.inputs) ? ctx.inputs[1] : inL;

        // ---- everything with a pow, exp or sin in it happens here, once a block ----
        kraken::FuzzSettings fs;
        fs.gain = std::pow(10.0f, gainDb(get(kGain)) / 20.0f);
        fs.kraken = get(kVoicing) >= 0.5f;
        fs.germanium = get(kClip) >= 0.5f;
        fs.corrosion = get(kCorrosion) * 0.01f;
        // -64 dB with no corrosion (only true silence is gated) to -30 dB at full.
        fs.gateThr = 0.0006f + fs.corrosion * fs.corrosion * 0.03f;
        fs.gateClose = 1.0f - std::exp(-1.0f / (0.06f * sr_));
        // DECAY: per-sample factor for a 60 dB fall over the chosen time; exactly 1 at the top.
        const float dpct = get(kDecay);
        const float rotK = dpct >= 99.5f ? 1.0f : std::exp(-6.9f / (decaySeconds(dpct) * sr_));

        const float eq[3] = { get(kLow), get(kMid), get(kHigh) };
        if (eq[0] != lastEq_[0] || eq[1] != lastEq_[1] || eq[2] != lastEq_[2])
        {
            for (kraken::Biquad* e : { eqL_, eqR_ })
            {
                e[0].lowShelf(110.0f, eqDb(eq[0]), sr_);
                e[1].peak(750.0f, 0.7f, eqDb(eq[1]), sr_);
                e[2].highShelf(3200.0f, eqDb(eq[2]), sr_);
            }
            lastEq_[0] = eq[0]; lastEq_[1] = eq[1]; lastEq_[2] = eq[2];
        }

        const float depth = get(kDepth) * 0.01f;
        const float arms = armsFrom(get(kTentacles));
        const float fb = get(kResonance) * 0.01f * 0.93f;
        const float brine = get(kBrine) * 0.01f;
        const float dampHz = 13000.0f * std::pow(0.065f, brine);   // 13 kHz to 850 Hz
        float armTgt[kraken::kMaxArms], panL[kraken::kMaxArms], panR[kraken::kMaxArms];
        float active = 0.0f;
        for (int a = 0; a < kraken::kMaxArms; ++a)
        {
            const float ms = kraken::kArmMs[a];
            // The longer arms reach further: sway grows with the arm's length.
            arm_[a].set(ms, depth * (0.15f + 0.08f * ms), kraken::kArmHz[a] * (0.6f + 1.8f * depth), fb, dampHz);
            armTgt[a] = kraken::clampf(arms - (float)a, 0.0f, 1.0f);
            active += armTgt[a];
            // Alternate sides, each arm further out than the last. Equal power.
            const float pos = ((a & 1) ? 1.0f : -1.0f) * std::min(0.98f, 0.35f + 0.09f * (float)a);
            const float ang = (pos + 1.0f) * 0.25f * kraken::kPi;
            panL[a] = std::cos(ang);
            panR[a] = std::sin(ang);
        }
        // Fewer arms each get more level, so turning TENTACLES changes the density more than the
        // loudness. Feedback builds level too (a comb at feedback g peaks at 1 / (1 - g)), so
        // RESONANCE gives some of it back.
        const float armNorm = 1.3f / std::sqrt(std::max(1.0f, active)) * (1.0f - 0.6f * fb);

        // BRINE's crust: off below 2%, then down to ~2.9 kHz and 5 bits.
        const bool crushing = brine > 0.02f;
        if (crushing) crush_.set(1.0f / (1.0f + brine * brine * 14.0f), std::pow(2.0f, 15.0f - brine * 10.0f));

        // SUBMERGE: a resonant low-pass that sways slowly between 300 Hz and 1 kHz.
        subPhase_ += (float)n * 0.09f / sr_;
        if (subPhase_ >= 1.0f) subPhase_ -= 1.0f;
        const float subHz = 300.0f * std::pow(3.5f, 0.5f + 0.5f * std::sin(2.0f * kraken::kPi * subPhase_));
        subL_.set(subHz, 2.5f, sr_);
        subR_.set(subHz, 2.5f, sr_);

        const float volTgt = std::pow(10.0f, volumeDb(get(kVolume)) / 20.0f);
        const float mixTgt = get(kMix) * 0.01f;
        const bool on = get(kBypass) >= 0.5f;
        const bool awake = get(kKraken) >= 0.5f;
        const float onTgt = on ? 1.0f : 0.0f;
        const float awakeTgt = awake ? 1.0f : 0.0f;
        const float subTgt = get(kSubmerge) >= 0.5f ? 1.0f : 0.0f;
        const int modeWanted = get(kMode) >= 0.5f ? 1 : 0;
        const float sm = 1.0f - std::exp(-1.0f / (0.004f * sr_));
        const float modeStep = 1.0f / (0.006f * sr_);   // 6 ms down, swap, 6 ms up

        // A guitar on an MPC track usually arrives as the same signal on both sides. Then one
        // fuzz does for both, which is most of this plugin's cost, and the right one is kept
        // in step by copying so a stereo source can take over at any moment.
        bool monoIn = (inL == inR) || !inL;
        if (!monoIn && inL && inR) { monoIn = true; for (int i = 0; i < n; ++i) if (inL[i] != inR[i]) { monoIn = false; break; } }
        monoIn = monoIn && mode_ == 0 && modeWanted == 0;

        if (armInit_)
        {
            // The first block starts the arms where the knob is, rather than fading them in.
            for (int a = 0; a < kraken::kMaxArms; ++a) armSm_[a] = armTgt[a];
            armInit_ = false;
        }

        for (int i = 0; i < n; ++i)
        {
            const float dryL = inL ? inL[i] : 0.0f;
            const float dryR = inR ? inR[i] : dryL;

            volSm_ += (volTgt - volSm_) * sm;
            mixSm_ += (mixTgt - mixSm_) * sm;
            onSm_ += (onTgt - onSm_) * sm;
            awakeSm_ += (awakeTgt - awakeSm_) * sm;
            subSm_ += (subTgt - subSm_) * sm;

            // Fully bypassed: pass the dry through untouched and let everything go quiet.
            // It is cleared once on the way in, so coming back starts from silence rather
            // than replaying a fragment of what was playing when the pedal went off.
            if (!on && onSm_ < 1.0e-4f)
            {
                onSm_ = 0.0f;
                if (!bypassCleared_) { clearAll(); bypassCleared_ = true; }
                outL[i] = dryL;
                if (outR != outL) outR[i] = dryR;
                continue;
            }
            bypassCleared_ = false;

            // MODE re-routes the whole chain, which no crossfade can hide. So the output dips
            // for 6 ms, the order changes at the bottom, and it comes back up.
            if (modeWanted != mode_)
            {
                modeGain_ -= modeStep;
                if (modeGain_ <= 0.0f) { modeGain_ = 0.0f; mode_ = modeWanted; }
            }
            else if (modeGain_ < 1.0f) modeGain_ = std::min(1.0f, modeGain_ + modeStep);

            float l, r;
            if (mode_ == 0)
            {
                // DIRT: fuzz first, the arms grow out of it.
                const float rot = rotTick(0.5f * (dryL + dryR), rotK);
                float fl, fr;
                if (monoIn)
                {
                    fl = fr = eq3(eqL_, fuzzL_.tick(dryL, fs)) * rot;
                }
                else
                {
                    fl = eq3(eqL_, fuzzL_.tick(dryL, fs)) * rot;
                    fr = eq3(eqR_, fuzzR_.tick(dryR, fs)) * rot;
                }
                float wl = 0.0f, wr = 0.0f;
                wet(0.5f * (fl + fr), armTgt, panL, panR, armNorm, crushing, wl, wr);
                const float m = mixSm_ * awakeSm_;
                l = fl + (wl - fl) * m;
                r = fr + (wr - fr) * m;
            }
            else
            {
                // DRIP: the arms first, then everything into the fuzz together.
                float wl = 0.0f, wr = 0.0f;
                wet(0.5f * (dryL + dryR), armTgt, panL, panR, armNorm, crushing, wl, wr);
                const float m = mixSm_ * awakeSm_;
                const float pl = dryL + (wl - dryL) * m, pr = dryR + (wr - dryR) * m;
                const float rot = rotTick(0.5f * (pl + pr), rotK);
                l = eq3(eqL_, fuzzL_.tick(pl, fs)) * rot;
                r = eq3(eqR_, fuzzR_.tick(pr, fs)) * rot;
            }

            l = kraken::clampf(l * volSm_ * modeGain_, -4.0f, 4.0f);
            r = kraken::clampf(r * volSm_ * modeGain_, -4.0f, 4.0f);
            outL[i] = dryL + (l - dryL) * onSm_;
            if (outR != outL) outR[i] = dryR + (r - dryR) * onSm_;
        }
        if (monoIn) { fuzzR_ = fuzzL_; for (int k = 0; k < 3; ++k) eqR_[k] = eqL_[k]; }
        meter(outL, outR, n);
    }

    // The host restores every parameter on load, the meter included, and runs reset() after.
    // Take the needle from the restored value and leave it alone for 100 ms, so the first few
    // blocks do not overwrite the value the host is about to read back (Corpsewall 1.2.0).
    void reset() override
    {
        vu_ = (float)get(kMeter) / (float)(kMeterFrames - 1) * kVuFull;
        lastMeter_ = (int)(get(kMeter) + 0.5f);
        meterQuiet_ = (int)(0.1f * sr_);
    }

private:
    // VU ballistics: the average of the rectified output through a one-pole with a 65 ms time
    // constant, which reaches 99% in 300 ms - the standard VU rise time, and slow enough that
    // the needle swings rather than twitches. 0 VU is a sine at -18 dBFS RMS, the usual
    // digital alignment, so the programs swing round the middle and a hot one pins it.
    static constexpr int kMeterFrames = 61;
    static constexpr float kVu0 = 0.1133f;               // rectified average of a -18 dBFS RMS sine
    static constexpr float kVuFull = kVu0 * 1.4125f;      // +3 VU, the end of the scale
    void meter(const float* l, const float* r, int n)
    {
        const float k = vuK_;
        for (int i = 0; i < n; ++i)
        {
            const float a = 0.5f * (std::fabs(l[i]) + std::fabs(r[i]));
            vu_ = kraken::undenorm(vu_ + (a - vu_) * k);
        }
        int f = (int)(vu_ / kVuFull * (float)(kMeterFrames - 1) + 0.5f);
        f = f < 0 ? 0 : (f > kMeterFrames - 1 ? kMeterFrames - 1 : f);
        if (meterQuiet_ > 0) { meterQuiet_ -= n; return; }
        if (f != lastMeter_)
        {
            lastMeter_ = f;
            set(kMeter, (float)f);
            notifyHostParameterChanged(kMeter);
        }
    }

    // DECAY's envelope: back to full on each pick (over 2 ms, so it does not click), then
    // falling by rotK every sample.
    float rotTick(float x, float rotK)
    {
        if (onset_.tick(x, 0.7f)) rotTgt_ = 1.0f;
        else rotTgt_ = kraken::undenorm(rotTgt_ * rotK);
        if (rotTgt_ > rot_) rot_ += (rotTgt_ - rot_) * rotRise_;
        else rot_ = rotTgt_;
        return rot_;
    }

    // The arms, SUBMERGE and BRINE, from one mono input to a stereo wet signal.
    void wet(float x, const float* armTgt, const float* panL, const float* panR, float norm,
             bool crushing, float& wl, float& wr)
    {
        // Asleep: once the fade has finished, clear the arms and stop running them.
        if (awakeSm_ < 1.0e-4f && get(kKraken) < 0.5f)
        {
            awakeSm_ = 0.0f;
            if (!armsCleared_) { for (auto& a : arm_) a.clear(); subL_.clear(); subR_.clear(); crush_.clear(); armsCleared_ = true; }
            return;
        }
        armsCleared_ = false;

        const float asm_ = armSmooth_;
        for (int a = 0; a < kraken::kMaxArms; ++a)
        {
            armSm_[a] += (armTgt[a] - armSm_[a]) * asm_;
            if (armSm_[a] < 1.0e-4f && armTgt[a] == 0.0f)
            {
                armSm_[a] = 0.0f;
                arm_[a].feed(x);
                continue;
            }
            const float y = arm_[a].tick(x) * armSm_[a];
            wl += y * panL[a];
            wr += y * panR[a];
        }
        wl *= norm;
        wr *= norm;
        if (subSm_ > 1.0e-4f)
        {
            const float sl = subL_.tick(wl) * 1.4f, sr = subR_.tick(wr) * 1.4f;
            wl += (sl - wl) * subSm_;
            wr += (sr - wr) * subSm_;
        }
        if (crushing) crush_.tick(wl, wr);
    }

    static float eq3(kraken::Biquad* e, float x) { return e[2].tick(e[1].tick(e[0].tick(x))); }

    void clearAll()
    {
        fuzzL_.clear(); fuzzR_.clear();
        for (auto& b : eqL_) b.clear();
        for (auto& b : eqR_) b.clear();
        for (auto& a : arm_) a.clear();
        subL_.clear(); subR_.clear(); crush_.clear();
        armSmooth_ = 1.0f - std::exp(-1.0f / (0.02f * sr_));
        onset_.setSampleRate(sr_);
        rotRise_ = 1.0f - std::exp(-1.0f / (0.002f * sr_));
        rot_ = rotTgt_ = 1.0f;
        vuK_ = 1.0f - std::exp(-1.0f / (0.065f * sr_));
    }

    // 0..100 to drive: none to +48 dB.
    static float gainDb(float pct) { return pct * 0.48f; }
    // Unity at 70, +15 dB at the top.
    static float volumeDb(float pct) { return (pct - 70.0f) * 0.5f; }
    // 60 ms to 4.2 s to fall 60 dB, logarithmic.
    static float decaySeconds(float pct) { return 0.06f * std::pow(70.0f, pct * 0.01f); }
    // 50 is flat; +/-15 dB at the ends.
    static float eqDb(float pct) { return (pct - 50.0f) * 0.3f; }
    // One arm at the bottom, eight at the top.
    static float armsFrom(float pct) { return 1.0f + pct * 0.07f; }

    void addPrograms()
    {
        // vol gain corr dcy low mid high | depth tent res brine mix | voi clip sub mode
        auto p = [&](const char* name, std::vector<float> v)
        {
            v.push_back(1.0f);   // bypass: on
            v.push_back(1.0f);   // kraken: awake
            addProgram(name, v);
        };
        p("Eldritch Decay",     {70, 60, 15, 85, 55, 45, 50,   40, 43, 35, 20, 35,  0, 0, 0, 0});
        p("Shipwreck",          {58, 78, 30, 100, 62, 40, 46,   55, 72, 55, 45, 45,  1, 1, 0, 0});
        p("Dying Battery",      {73, 55, 78, 30, 50, 55, 48,   20, 15, 20, 10, 15,  0, 1, 0, 0});
        p("Into The Trench",    {54, 70, 20, 100, 65, 35, 40,   65, 86, 62, 35, 55,  1, 0, 1, 0});
        p("Ink Cloud",          {48, 85, 25, 100, 58, 40, 52,   45, 58, 70, 55, 50,  1, 0, 0, 1});
        p("Barnacle Choke",     {67, 62, 55, 10, 45, 60, 55,   25, 30, 25, 65, 30,  0, 0, 0, 0});
        p("Sunken Choir",       {64, 40, 10, 100, 50, 45, 42,   35, 100, 85, 30, 60, 1, 1, 1, 0});
        p("Tentacle Grip",      {66, 66, 18, 100, 56, 48, 52,   80, 58, 45, 25, 50,  0, 1, 0, 1});
        p("Salt Rot",           {74, 58, 35, 60, 54, 46, 50,   30, 43, 50, 90, 45,  0, 0, 0, 0});
        p("Clean Corpse",       {66, 48, 12, 100, 55, 45, 50,    0,  0, 0, 0, 0,     0, 0, 0, 0});
        p("Abyssal Drip",       {52, 90, 40, 100, 60, 38, 44,   70, 86, 78, 50, 65,  1, 1, 1, 1});
        p("Kraken Wakes",       {59, 75, 22, 100, 60, 42, 48,   60, 100, 65, 40, 55, 1, 0, 0, 0});
    }

    float sr_ = 44100.0f;
    kraken::Fuzz fuzzL_, fuzzR_;
    kraken::Biquad eqL_[3], eqR_[3];
    kraken::Arm arm_[kraken::kMaxArms];
    kraken::Svf subL_, subR_;
    kraken::Crush crush_;
    kraken::Onset onset_;
    float rot_ = 1.0f, rotTgt_ = 1.0f, rotRise_ = 0.1f;
    bool armInit_ = true;
    float armSm_[kraken::kMaxArms] = {};
    float volSm_ = 0.0f, mixSm_ = 0.0f, onSm_ = 1.0f, awakeSm_ = 1.0f, subSm_ = 0.0f;
    float modeGain_ = 1.0f, subPhase_ = 0.0f, armSmooth_ = 0.001f;
    float lastEq_[3] = { -1.0f, -1.0f, -1.0f };
    int mode_ = 0;
    bool bypassCleared_ = false, armsCleared_ = false;
    float vu_ = 0.0f, vuK_ = 0.0003f;
    int lastMeter_ = -1, meterQuiet_ = 0;
};

MPC_PLUGIN_ENTRY(Corpsekraken)
