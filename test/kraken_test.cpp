// corpse/KRAKEN measurements. Drives the real plugin class, not a copy of its engine.
//   c++ -O2 -std=c++17 -I../../../framework -I../src kraken_test.cpp -o kraken_test
#include "../src/Corpsekraken.cpp"
#include <chrono>
#include <cstdio>
#include <vector>
#include <cmath>

static constexpr float SR = 44100.0f;
using Buf = std::vector<float>;

// A guitar-ish source: a low E string, plucked on a grid, peak about -12 dBFS. Harmonics at
// falling level and a short pick noise, so the fuzz has something real to chew on.
static Buf chug(float secs, float bpm, float perBeat, float decay, unsigned seed = 7)
{
    const int n = (int)(secs * SR); Buf x((size_t)n, 0.0f);
    kraken::Lfo dummy; (void)dummy;
    uint32_t s = seed;
    auto rnd = [&]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) / 8388608.0f - 1.0f; };
    const int stride = (int)(60.0f / bpm / perBeat * SR);
    for (int st = 0; st < n; st += stride)
        for (int i = 0; i < stride && st + i < n; ++i)
        {
            const double t = i / (double)SR;
            double v = 0; for (int h = 1; h <= 8; ++h) v += std::sin(2 * M_PI * 82.41 * h * t) / (h * 1.3);
            x[(size_t)(st + i)] = (float)(0.25 * (0.55 * v * std::exp(-t * decay) + 0.6 * rnd() * std::exp(-t * 600)));
        }
    return x;
}

static float decay(float pct) { return 0.06f * std::pow(70.0f, pct * 0.01f); }

struct Result { float peakDb, rmsDb; Buf l, r; };

static Result render(Corpsekraken& p, const Buf& in, int block = 128)
{
    Result res; const int n = (int)in.size(); res.l.assign((size_t)n, 0.0f); res.r.assign((size_t)n, 0.0f);
    Buf il(in), ir(in);
    for (int s = 0; s < n; s += block)
    {
        const int m = std::min(block, n - s);
        const float* ins[2] = { il.data() + s, ir.data() + s };
        float* outs[2] = { res.l.data() + s, res.r.data() + s };
        mpc::ProcessContext c; c.inputs = ins; c.outputs = outs; c.numInputs = 2; c.numOutputs = 2; c.numFrames = m; c.sampleRate = SR;
        p.process(c);
    }
    double pk = 0, e = 0; for (int i = 0; i < n; ++i) { pk = std::max(pk, (double)std::max(std::fabs(res.l[i]), std::fabs(res.r[i]))); e += 0.5 * (res.l[i] * res.l[i] + res.r[i] * res.r[i]); }
    res.peakDb = (float)(20 * std::log10(pk + 1e-12)); res.rmsDb = (float)(10 * std::log10(e / n + 1e-24));
    return res;
}

static Corpsekraken* fresh(int program = -1)
{
    auto* p = new Corpsekraken();
    if (program >= 0) p->setProgram(program);
    p->prepare(SR, 512);
    return p;
}

int main()
{
    bool failed = false;
    const Buf src = chug(6, 120, 2, 3.0f);
    { double pk=0,e=0; for(float v:src){pk=std::max(pk,(double)std::fabs(v)); e+=v*v;} std::printf("source: peak %.1f dBFS, rms %.1f dBFS\n\n", 20*std::log10(pk), 10*std::log10(e/src.size())); }

    std::printf("== level of every program (want peak under 0 dBFS, rms near the source) ==\n");
    for (int prog = 0; prog < 12; ++prog)
    {
        Corpsekraken* p = fresh(prog);
        auto r = render(*p, src);
        std::printf("   %-18s peak %+6.1f dBFS  rms %+6.1f dBFS  needle at frame %2d of 60\n", p->programName(prog), r.peakDb, r.rmsDb, (int)p->get(18));
        if (r.peakDb > 0.0f) failed = true;
        delete p;
    }
    // Set every parameter by index on a fresh instance: the 16 front-panel values, then both
    // footswitches on.
    // prepare() again afterwards, as a host does after loading a project, so the switches start
    // in their set positions instead of being switched on the first block.
    auto setup = [](Corpsekraken& p, std::vector<float> v) { for (size_t i = 0; i < v.size(); ++i) p.set((int)i, v[i]); p.set(16, 1); p.set(17, 1); p.prepare(SR, 512); };
    //                         vol gain corr dcy low mid high depth tent res brine mix voi clip sub mode

    {
        std::printf("\n== aliasing: top-E (659 Hz) and 3.1 kHz sines at full gain, energy that is not a harmonic of it ==\n");
        // Everything the clipper makes is a harmonic of 3.1 kHz. Anything else in the output
        // is aliasing folded back from above Nyquist.
        const int n = 65536; Buf x((size_t)n);
        for (double f0 : {659.3, 3100.0})
        for (int clip = 0; clip < 2; ++clip)
        {
            for (int i = 0; i < n; ++i) x[(size_t)i] = (float)(0.25 * std::sin(2 * M_PI * f0 * i / SR));
            Corpsekraken* p = fresh(); setup(*p, {70, 100, 0, 100, 50, 50, 50, 0, 0, 0, 0, 0, 0, (float)clip, 0, 0});
            auto r = render(*p, x);
            // A plain DFT over the second half at bins near each frequency: power at harmonics vs the rest.
            const int N = 32768; const float* y = r.l.data() + n - N; double harm = 0, other = 0;
            for (int k = 1; k < N / 2; k += 3)
            {
                const double f = k * SR / N; double re = 0, im = 0;
                for (int i = 0; i < N; i += 1) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / N); re += y[i] * w * std::cos(2 * M_PI * k * i / N); im -= y[i] * w * std::sin(2 * M_PI * k * i / N); }
                const double pw = re * re + im * im;
                const double hr = f / f0; const bool isH = std::fabs(hr - std::round(hr)) * f0 < 40.0;
                (isH ? harm : other) += pw;
            }
            std::printf("   %6.0f Hz %s: aliasing %.1f dB below the harmonics\n", f0, clip ? "germanium" : "silicon  ", 10 * std::log10(harm / other));
            delete p;
        }
    }
    {
        std::printf("\n== DECAY: one long note, time until it has fallen 60 dB from its peak ==\n");
        Buf x = chug(6.0f, 10, 1, 0.4f);
        for (float d : {0.0f, 25.0f, 50.0f, 85.0f, 100.0f})
        {
            Corpsekraken* p = fresh(); setup(*p, {70, 60, 0, d, 50, 50, 50, 0, 0, 0, 0, 0, 0, 0, 0, 0});
            auto r = render(*p, x);
            float pk = 0; for (float v : r.l) pk = std::max(pk, std::fabs(v));
            int last = 0; for (int i = 0; i < (int)r.l.size(); ++i) if (std::fabs(r.l[(size_t)i]) > pk * 0.001f) last = i;
            std::printf("   decay %3.0f -> %5.0f ms (dial says %s)\n", d, last * 1000.0 / SR, d >= 99.5f ? "forever" : (std::to_string((int)(decay(d) * 1000)) + " ms").c_str());
            delete p;
        }
    }
    {
        std::printf("\n== the arms: an impulse with DEPTH 0, where the repeats land ==\n");
        Buf x((size_t)SR, 0.0f); x[100] = 0.5f;
        Corpsekraken* p = fresh(); setup(*p, {70, 0, 0, 100, 50, 50, 50, 0, 100, 0, 0, 100, 1, 0, 0, 1});
        auto r = render(*p, x);
        std::printf("   peaks at (ms):");
        for (int i = 102; i < 4000; ++i) { const float a = std::fabs(r.l[(size_t)i]) + std::fabs(r.r[(size_t)i]); if (a > 0.02f && a >= std::fabs(r.l[(size_t)i - 1]) + std::fabs(r.r[(size_t)i - 1]) && a >= std::fabs(r.l[(size_t)i + 1]) + std::fabs(r.r[(size_t)i + 1])) std::printf(" %.1f", (i - 100) * 1000.0 / SR); }
        std::printf("\n   (expect 6.8 10.4 15.0 20.6 27.3 35.4 44.8 56.0: each arm plus the fuzz's 0.66 ms of oversampling latency)\n");
        delete p;
    }
    {
        std::printf("\n== worst case: everything up, 20 s of noise bursts, then 10 s of silence ==\n");
        Buf x((size_t)(30 * SR), 0.0f); uint32_t s = 99;
        for (int i = 0; i < (int)(20 * SR); ++i) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; x[(size_t)i] = ((i / 4410) % 3 == 0) ? 0.5f * ((float)(s >> 8) / 8388608.0f - 1.0f) : 0.0f; }
        Corpsekraken* p = fresh(); setup(*p, {100, 100, 0, 100, 100, 100, 100, 100, 100, 100, 0, 100, 1, 0, 1, 1});
        auto r = render(*p, x);
        int tiny = 0; for (int i = (int)(20 * SR); i < (int)r.l.size(); ++i) if (std::fpclassify(r.l[(size_t)i]) == FP_SUBNORMAL || std::fpclassify(r.r[(size_t)i]) == FP_SUBNORMAL) ++tiny;
        double tail = 0; for (int i = (int)(29 * SR); i < (int)r.l.size(); ++i) tail = std::max(tail, (double)std::fabs(r.l[(size_t)i]));
        std::printf("   peak %.1f dBFS (output clamp at +12), %d denormal samples in the silence, level 9 s after: %.1f dB\n", r.peakDb, tiny, 20 * std::log10(tail + 1e-12));
        if (r.peakDb > 12.1f || !std::isfinite(r.peakDb) || tiny) failed = true;
        delete p;
    }
    {
        std::printf("\n== switching MODE mid-note: the largest jump between neighbouring samples ==\n");
        Buf x = chug(2, 120, 2, 3.0f);
        Corpsekraken* p = fresh(0); auto a = render(*p, Buf(x.begin(), x.begin() + 44100));
        float steady = 0; for (int i = 1; i < 44100; ++i) steady = std::max(steady, std::fabs(a.l[(size_t)i] - a.l[(size_t)i - 1]));
        p->set(15, 1); auto b = render(*p, Buf(x.begin() + 44100, x.end()));
        float sw = std::fabs(b.l[0] - a.l.back()); for (int i = 1; i < 2000; ++i) sw = std::max(sw, std::fabs(b.l[(size_t)i] - b.l[(size_t)i - 1]));
        // DRIP is brighter than DIRT, so the bar is the steadier of the two modes' own playing.
        for (int i = 4000; i < (int)b.l.size(); ++i) steady = std::max(steady, std::fabs(b.l[(size_t)i] - b.l[(size_t)i - 1]));
        std::printf("   playing (either mode): %.3f   across the switch: %.3f\n", steady, sw);
        if (sw > steady * 1.5f) failed = true;
        delete p;
    }
    {
        std::printf("\n== CPU, this machine (x86, one core): worst-case settings ==\n");
        Buf x = chug(20, 120, 4, 2.0f);
        Corpsekraken* p = fresh(); setup(*p, {70, 100, 50, 100, 60, 40, 60, 100, 100, 80, 60, 60, 1, 1, 1, 1});
        auto t0 = std::chrono::steady_clock::now(); render(*p, x); auto t1 = std::chrono::steady_clock::now();
        const double secs = std::chrono::duration<double>(t1 - t0).count();
        std::printf("   %.2f%% of real time (20 s of audio in %.0f ms)\n", 100.0 * secs / 20.0, secs * 1000.0);
        delete p;
    }
    std::printf("\n%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
