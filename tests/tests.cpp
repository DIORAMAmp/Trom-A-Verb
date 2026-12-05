// Offline verification of the Trom-A-Verb DSP (no JUCE needed).
//   trom_tests  -> calibration, operating points, gains, power, NFB, tube capacitances,
//                  output transformer, speaker loads, block coupling, stability, CPU
#include "../Source/dsp/TremAmp.h"
#include <cstdio>
#include <chrono>
#include <complex>
#include <vector>
using namespace tov;

static const char* kMode[4] = {"Orange Clean", "Orange Vintage HG", "Red Blues", "Red Modern HG"};
static AmpSettings modeSettings(int m) { AmpSettings s; s.channel = m >= 2; s.orangeMode = m == 1; s.redMode = m == 3; return s; }

static double sineRun(TremAmp& a, double fs, double f, double amp, double secs, double* rmsOut = nullptr) {
    int N = (int)(fs * secs); double pk = 0, ss = 0;
    for (int n = 0; n < N; ++n) { double y = a.process(amp * std::sin(2 * kPi * f * n / fs)); if (n > N / 2) { pk = std::max(pk, std::fabs(y)); ss += y * y; } }
    if (rmsOut) *rmsOut = std::sqrt(ss / (N - N / 2));
    return pk;
}

// amplitude of the fundamental of the output for a sine input
static double fundamental(TremAmp& a, double fs, double f, double amp, double secs) {
    int N = (int)(fs * secs), n0 = N / 2; double re = 0, im = 0;
    for (int n = 0; n < N; ++n) { double y = a.process(amp * std::sin(2 * kPi * f * n / fs)); if (n >= n0) { re += y * std::cos(2 * kPi * f * n / fs); im += y * std::sin(2 * kPi * f * n / fs); } }
    return 2 * std::sqrt(re * re + im * im) / (N - n0);
}
static std::complex<double> speakerZ(const SpeakerLoad& L, double f) {
    const double w = 2 * kPi * f; const std::complex<double> j(0, 1);
    auto zl2 = (j * w * L.L2 * L.R2) / (L.R2 + j * w * L.L2);
    auto ym = 1.0 / L.Res + 1.0 / (j * w * L.Lces) + j * w * L.Ces;
    return L.Re + j * w * L.Le + zl2 + 1.0 / ym;
}

int main() {
#if defined(__AVX2__)
    std::printf("(this build: AVX2 / FMA)\n");
#else
    std::printf("(this build: baseline SSE2 / no AVX2)\n");
#endif
    const double fs = 192000; int fails = 0;
    printf("== Input calibration ==\n");
    for (double dBu : {12.0, 0.0, 20.0}) {
        double vpk = 0.7745967 * std::pow(10.0, dBu / 20.0) * std::sqrt(2.0);
        printf("  %+5.1f dBu full scale -> 0 dBFS sine = %.3f V peak at the amp input (%.1f dB above v1's 1 V)\n", dBu, vpk, 20 * log10(vpk));
    }
    printf("== DC operating points (Orange Clean, 6L6, tube rectifier, Bold) vs schematic ==\n");
    {
        TremAmp a(false); a.setSettings(modeSettings(0)); a.prepare(fs, 2);
        auto o = a.opPoint();
        struct Row { const char* n; double model, sch; } rows[] = {
            {"V1a plate", o.v1p, 195}, {"V2a plate", o.v2ap, 280}, {"V2b plate", o.v2bp, 390}, {"V2b cathode", o.v2bk, 5},
            {"V3a plate", o.v3ap, 215}, {"V3b cathode", o.v3bk, 220}, {"V5b plate", o.v5bp, 290}, {"V5a plate", o.v5ap, 425},
            {"V1b plate", o.v1bp, 250}, {"V6a plate", o.v6ap, 280}, {"V6b plate", o.v6bp, 280}, {"PI cathodes", o.v6k, 48},
            {"Node A", o.vA, 460}, {"Node B", o.vB, 455}, {"Node C", o.vC, 422}, {"Node D", o.vD, 406}, {"Node E", o.vE, 380}};
        for (auto& r : rows) {
            double err = (r.model - r.sch) / r.sch * 100;
            bool ok = std::fabs(err) < 12.0 || std::fabs(r.model - r.sch) < 2.0;
            if (!ok) ++fails;
            printf("  %-12s model %7.1f V   schematic %5.0f V   %+5.1f%% %s\n", r.n, r.model, r.sch, err, ok ? "" : "<-- check");
        }
        printf("  4x6L6 idle plate current %.0f mA (%.1f mA/tube), bias %.0f V\n", o.Iplate * 1e3, o.Iplate * 250, o.bias);
    }
    printf("\n== Gain and NFB per mode (440 Hz) ==\n");
    for (int m = 0; m < 4; ++m) {
        TremAmp a(false); a.setSettings(modeSettings(m)); a.prepare(fs, 2);
        double r1, r2;
        sineRun(a, fs, 440, 0.01, 0.3, &r1); sineRun(a, fs, 440, 0.3, 0.3, &r2);
        TremAmp b(false, 0.0); b.setSettings(modeSettings(m)); b.prepare(fs, 2);
        double r3; sineRun(b, fs, 440, 0.002, 0.3, &r3);
        TremAmp c(false); c.setSettings(modeSettings(m)); c.prepare(fs, 2);
        double r4; sineRun(c, fs, 440, 0.002, 0.3, &r4);
        printf("  %-18s 10 mV -> %5.1f Vrms, 300 mV -> %5.1f Vrms | NFB amount %.1f dB\n", kMode[m], r1, r2, 20 * log10(r3 / r4));
    }
    printf("\n== Max power into 8 Ω resistive (1 kHz, hard clip) ==\n");
    for (int el = 0; el < 2; ++el) for (int si = 0; si < 2; ++si) {
        TremAmp a(false); AmpSettings s = modeSettings(0); s.load = 0; s.el34 = el; s.siliconRect = si; s.master[0] = 1; s.reverb[0] = 0;
        a.setSettings(s); a.prepare(fs, 2); double r; sineRun(a, fs, 1000, 0.3, 0.5, &r);
        printf("  %s %-8s %5.0f W\n", el ? "EL34" : "6L6 ", si ? "Silicon" : "5U4", r * r / 8);
    }
    printf("\n== Sag control (Red Modern, 110 Hz, 5U4): idle rails must not move ==\n");
    for (double sg : {0.0, 1.0, 2.0}) {
        TremAmp a(false); AmpSettings s = modeSettings(3); s.sag = sg; s.master[1] = 0.8; s.reverb[1] = 0; s.load = 0;
        a.setSettings(s); a.prepare(fs, 2); double idle = a.opPoint().vA, vmin = 1e9, ss = 0; int N = (int)(fs * 0.6);
        for (int n = 0; n < N; ++n) { double y = a.process(0.5 * std::sin(2 * kPi * 110 * n / fs)); vmin = std::min(vmin, a.opPoint().vA); if (n > N / 2) ss += y * y; }
        double W = ss / (N - N / 2) / 8;
        printf("  Sag slider %4.1f: idle B+ %.0f V, under load %.0f V (drop %.0f V), %.0f W\n", sg * 5, idle, vmin, idle - vmin, W);
        if (std::fabs(idle - 461) > 6 || W > 200) ++fails;
    }
    printf("\n== Preamp small-signal response with tube capacitances (dB re 1 kHz) ==\n");
    printf("  %-18s %7s %7s %7s %7s\n", "", "3 kHz", "6 kHz", "10 kHz", "15 kHz");
    for (int m = 0; m < 4; ++m) {
        double lvl = m == 0 ? 0.02 : 0.0005, r = 0, v[4]; const double fr[4] = {3000, 6000, 10000, 15000};
        { TremAmp a(true); AmpSettings s = modeSettings(m); s.reverb[0] = s.reverb[1] = 0; a.setSettings(s); a.prepare(fs, 2); r = fundamental(a, fs, 1000, lvl, 0.12); }
        for (int k = 0; k < 4; ++k) { TremAmp a(true); AmpSettings s = modeSettings(m); s.reverb[0] = s.reverb[1] = 0; a.setSettings(s); a.prepare(fs, 2); v[k] = 20 * log10(fundamental(a, fs, fr[k], lvl, 0.12) / r); }
        printf("  %-18s %+7.1f %+7.1f %+7.1f %+7.1f\n", kMode[m], v[0], v[1], v[2], v[3]);
    }
    printf("\n== Block coupling (front end <-> tone stacks), worst error over 0.5 s of loud playing ==\n");
    {
        TremAmp a(false); AmpSettings s = modeSettings(3); s.gain[1] = 1.0; a.setSettings(s); a.prepare(fs, 2);
        sineRun(a, fs, 220, 1.0, 0.5);
        double e = a.portCouplingError();
        printf("  lagged nonlinear part / port current = %.2e %s\n", e, e < 1e-3 ? "ok" : "CHECK");
        if (e >= 1e-3) ++fails;
    }
    printf("\n== Power amp + output transformer, small signal into resistive 8 Ω (dB re 1 kHz) ==\n");
    for (int m : {3, 0}) {
        double r = 0; const double fr[5] = {10000, 20000, 30000, 40000, 60000}; double v[5];
        auto mk = [&](TremAmp& a) { AmpSettings s = modeSettings(m); s.load = 0; s.reverb[0] = s.reverb[1] = 0; a.powerAmpTest = true; a.setSettings(s); a.prepare(384000, 4); };
        { TremAmp a(false); mk(a); r = fundamental(a, 384000, 1000, 0.5, 0.1); }
        for (int k = 0; k < 5; ++k) { TremAmp a(false); mk(a); v[k] = 20 * log10(fundamental(a, 384000, fr[k], 0.5, 0.05) / r); }
        printf("  %-14s 10k %+5.1f  20k %+5.1f  30k %+5.1f  40k %+5.1f  60k %+5.1f\n", m == 3 ? "Modern (no NFB)" : "Clean (NFB)", v[0], v[1], v[2], v[3], v[4]);
    }
    printf("\n== Speaker loads (impedance at the 8 Ω tap) ==\n");
    {
        SpeakerLoad cabs[3] = {v30_4x12(), v30_2x12(), v30_1x12()}; const char* cn[3] = {"4x12", "2x12", "1x12"};
        printf("  %8s %10s %10s %10s\n", "freq", "4x12", "2x12", "1x12");
        for (double f : {60.0, 90.0, 104.0, 115.0, 140.0, 200.0, 430.0, 1000.0, 3000.0, 5000.0, 10000.0})
            printf("  %6.0f Hz %8.1f Ω %8.1f Ω %8.1f Ω\n", f, std::abs(speakerZ(cabs[0], f)), std::abs(speakerZ(cabs[1], f)), std::abs(speakerZ(cabs[2], f)));
        for (int c = 0; c < 3; ++c) {
            double pk = 0, fp = 0, mn = 1e9, fm = 0;
            for (double f = 30; f < 2000; f *= 1.002) { double z = std::abs(speakerZ(cabs[c], f)); if (z > pk) { pk = z; fp = f; } if (f > 150 && z < mn) { mn = z; fm = f; } }
            printf("  %s: peak %.1f Ω @ %.0f Hz, minimum %.2f Ω @ %.0f Hz\n", cn[c], pk, fp, mn, fm);
        }
        printf("  Modern HG power-amp output into each load (dB re resistive):\n");
        const double fr[4] = {60, 115, 1000, 5000};
        for (int ld = 1; ld < 4; ++ld) {
            printf("    %-9s", ld == 1 ? "4x12" : (ld == 2 ? "2x12" : "1x12"));
            for (double f : fr) {
                double y[2];
                for (int q = 0; q < 2; ++q) { TremAmp a(false); AmpSettings s = modeSettings(3); s.load = q ? ld : 0; s.reverb[1] = 0; a.powerAmpTest = true; a.setSettings(s); a.prepare(fs, 2); y[q] = fundamental(a, fs, f, 0.5, 0.2); }
                printf("  %4.0f Hz %+5.1f", f, 20 * log10(y[1] / y[0]));
            }
            printf("\n");
        }
    }
    printf("\n== Stability (idle after 1 V bursts, all modes x tubes x loads) ==\n");
    for (int m = 0; m < 4; ++m) for (int el = 0; el < 2; ++el) for (int ld = 1; ld < 4; ++ld) {
        TremAmp a(false); AmpSettings s = modeSettings(m); s.el34 = el; s.load = ld; s.master[0] = s.master[1] = 0.7; s.reverb[0] = s.reverb[1] = 0;
        a.setSettings(s); a.prepare(fs, 2);
        for (double f : {80.0, 1000.0, 8000.0}) sineRun(a, fs, f, 1.0, 0.1);
        for (int n = 0; n < fs * 0.8; ++n) a.process(0.0);
        double pk = 0; for (int n = 0; n < fs * 0.2; ++n) pk = std::max(pk, std::fabs(a.process(0.0)));
        bool ok = pk < 0.5 && a.newtonFailures() < 200;
        if (!ok) ++fails;
        printf("  %-18s %s %-9s residual %.4f V  solver misses %d %s\n", kMode[m], el ? "EL34" : "6L6 ", ld == 1 ? "4x12" : (ld == 2 ? "2x12" : "1x12"), pk, a.newtonFailures(), ok ? "ok" : "FAIL");
    }
    printf("\n== Stability, worst case: presence 0 (max HF feedback), 1x/2x/4x at 96 kHz ==\n");
    for (double fsx : {96000.0, 192000.0, 384000.0}) {
        int bad = 0; double worst = 0;
        for (int m = 0; m < 4; ++m) for (int el = 0; el < 2; ++el) for (int ld = 1; ld < 4; ++ld) {
            TremAmp a(false); AmpSettings s = modeSettings(m); s.el34 = el; s.load = ld; s.reverb[0] = s.reverb[1] = 0;
            s.presence[0] = s.presence[1] = 0.0; s.master[0] = s.master[1] = 0.8; a.setSettings(s); a.prepare(fsx, 1);
            for (int n = 0; n < fsx * 0.05; ++n) a.process(0.7 * std::sin(2 * kPi * 2000 * n / fsx));
            for (int n = 0; n < fsx * 0.8; ++n) a.process(0.0);
            double pk = 0; for (int n = 0; n < fsx * 0.05; ++n) pk = std::max(pk, std::fabs(a.process(0.0)));
            if (pk > 0.5) ++bad; worst = std::max(worst, pk);
        }
        printf("  internal %6.0f Hz: %d/24 unstable, worst residual %.4f V %s\n", fsx, bad, worst, bad ? "FAIL" : "ok");
        if (bad) ++fails;
    }
    printf("\n== Idle silence: silent input right after loading, and after playing (peak dBFS) ==\n");
    for (int pre = 0; pre < 2; ++pre) for (int m = 0; m < 4; ++m) {
        TremAmp a(pre); AmpSettings s = modeSettings(m); s.gain[0] = s.gain[1] = 1.0; a.setSettings(s); a.prepare(fs, 2);
        const double FS = pre ? 30.0 : 40.0; double pk0 = 0, pk1 = 0;
        for (int n = 0; n < fs * 0.25; ++n) pk0 = std::max(pk0, std::fabs(a.process(0.0)) / FS);
        for (int n = 0; n < fs * 0.5; ++n) a.process(std::sin(2 * kPi * 110 * n / fs) * std::exp(-3.0 * n / fs));
        // after a full-scale hit the amp recovers (rails recharge, bias caps discharge) at ≈ 20 dB/s;
        // the floor is checked once that physical recovery is over
        for (int n = 0; n < fs * 12; ++n) { double y = std::fabs(a.process(0.0)) / FS; if (n > fs * 10) pk1 = std::max(pk1, y); }
        double d0 = 20 * log10(pk0 + 1e-30), d1 = 20 * log10(pk1 + 1e-30);
        bool ok = d0 < -100 && d1 < -140;
        if (!ok) ++fails;
        printf("  %s %-18s first 250 ms after load %6.0f dBFS | 10-12 s after playing %6.0f dBFS %s\n", pre ? "preamp" : "full  ", kMode[m], d0, d1, ok ? "ok" : "FAIL");
    }
    printf("\n== Hard picks on high notes (v0.09: the solver no longer gives up when a stage snaps\n");
    printf("   between saturation and cut-off within one sample): plucks of 1.4 / 4 V at 82 / 659 / 1318 Hz,\n");
    printf("   96 kHz, every mode at its default knobs and loud (gain and master 0.8 / 1.0) ==\n");
    for (int pre = 0; pre < 2; ++pre)
        for (int m = 0; m < 4; ++m)
            for (int loud = 0; loud < 2; ++loud) {
                const double fsP = 96000, FS = pre ? 30.0 : 40.0;
                int worstFail = 0; double worstPk = 0, worstLo = 1e30; bool finite = true;
                for (double f : {82.4, 659.3, 1318.5})
                    for (double amp : {1.4, 4.0}) {
                        AmpSettings st = modeSettings(m);
                        if (loud) { const int c = st.channel; st.gain[c] = 0.8; st.master[c] = 1.0; }
                        TremAmp a(pre); a.setSettings(st); a.prepare(fsP, 1);
                        double ph = 0, w = 2 * kPi * f / fsP, pk = 0, lo = 1e30; const int blk = (int) (0.05 * fsP);
                        for (int b = 0; b < 24; ++b) {
                            double e = 0;
                            for (int n = 0; n < blk; ++n) {
                                const double t = (b * blk + n) / fsP, env = t < 0.05 ? 0.0 : std::exp(-(t - 0.05) / 1.0);
                                if (b * blk + n == (int) (0.05 * fsP)) ph = 0;            // the pick starts at a zero crossing
                                const double y = a.process(amp * env * std::sin(ph)); ph += w;
                                if (!std::isfinite(y)) finite = false;
                                if (t > 0.06) pk = std::max(pk, std::fabs(y));
                                e += y * y;
                            }
                            if (b >= 2 && b < 16) lo = std::min(lo, std::sqrt(e / blk));
                        }
                        worstFail = std::max(worstFail, a.newtonFailures()); worstPk = std::max(worstPk, pk); worstLo = std::min(worstLo, lo);
                    }
                const bool ok = finite && worstPk < 10 * FS && worstLo > 1e-3 * FS && worstFail <= 40;
                if (!ok) ++fails;
                printf("  %s %-18s %-7s peak %6.1f dBFS, quietest 50 ms while ringing %6.1f dBFS, most solver failures %d %s\n",
                       pre ? "preamp" : "full  ", kMode[m], loud ? "loud" : "default", 20 * log10(worstPk / FS), 20 * log10(worstLo / FS), worstFail, ok ? "ok" : "FAIL");
            }
    printf("\n== Reverb sleep (Reverb at 0 for 8 s) ==\n");
    {
        // A: reverb in use from the start. B: Reverb 0 for 9 s (the tank sleeps), then turned up.
        // Both then get the same pluck; B's reverb tail must be there, with no click on waking.
        const double FS = 40.0; double tail[2] = {0, 0}, dry = 0, click = 0; bool finite = true;
        for (int k = 0; k < 3; ++k) {       // k = 2: Reverb stays at 0 (the dry reference)
            TremAmp a(false); AmpSettings s = modeSettings(0);
            s.reverb[0] = s.reverb[1] = (k == 0) ? 0.6 : 0.0;
            a.setSettings(s); a.prepare(96000.0, 1);
            const double fs = 96000.0; const int n9 = (int) (9.0 * fs), n1 = (int) (1.0 * fs);
            for (int n = 0; n < n9; ++n) a.process(0.0);
            if (k == 1) { s.reverb[0] = s.reverb[1] = 0.6; a.setSettings(s); }
            for (int n = 0; n < n1; ++n) { double y = a.process(0.0); if (k == 1) click = std::max(click, std::fabs(y)); }
            double e = 0; int cnt = 0;
            for (int n = 0; n < 2 * n1; ++n) {
                double t = n / fs, x = t < 0.1 ? 0.2 * std::sin(2 * kPi * 330 * t) * std::exp(-t / 0.03) : 0.0;
                double y = a.process(x); if (!std::isfinite(y)) finite = false;
                if (t > 0.8 && t < 1.8) { e += y * y; ++cnt; }
            }
            (k == 2 ? dry : tail[k]) = std::sqrt(e / cnt);
        }
        const double dT = 20 * log10(tail[1] / tail[0]);
        const bool ok = finite && std::fabs(dT) < 3.0 && tail[1] > 10 * dry && click < 1e-3 * FS;
        if (!ok) ++fails;
        printf("  tail 0.8-1.8 s after a pluck: woken %.1f dBFS, never slept %.1f dBFS (%.1f dB apart), Reverb 0 %.1f dBFS; wake-up click %.1f dBFS %s\n",
               20 * log10(tail[1] / FS), 20 * log10(tail[0] / FS), dT, 20 * log10(dry / FS + 1e-30), 20 * log10(click / FS + 1e-30), ok ? "ok" : "FAIL");
    }
    printf("\n== Output menu (v0.11): Preamp Out / DI Out / Speaker jacks (96 kHz, 1x) ==\n");
    {
        const double f2 = 96000;
        auto run = [&](AmpSettings s, bool preCtor, double A, std::vector<double>& y, double secs = 0.4) {
            TremAmp a(preCtor); a.setSettings(s); a.prepare(f2, 1); y.clear();
            for (int n = 0; n < (int) (secs * f2); ++n) y.push_back(a.process(A * std::sin(2 * kPi * 220 * n / f2)));
            return a.newtonFailures();
        };
        auto rmsTail = [](const std::vector<double>& y) { double e = 0; size_t n0 = y.size() / 2; for (size_t i = n0; i < y.size(); ++i) e += y[i] * y[i]; return std::sqrt(e / (double) (y.size() - n0)); };
        AmpSettings s = modeSettings(0); s.reverb[0] = 0; s.master[0] = 0.3;
        std::vector<double> yPre, yOld, ySp, yDi, yDi5, y4, y16;
        AmpSettings q = s; q.output = 2; run(q, false, 0.1, yPre);
        run(s, true, 0.1, yOld);
        double md = 0; for (size_t i = 0; i < yPre.size(); ++i) md = std::max(md, std::fabs(yPre[i] - yOld[i]));
        printf("  Preamp Out vs the old Trom-A-Verb Preamp plugin: max difference %.1e V\n", md);
        if (!(md == 0.0)) ++fails;
        printf("  %-70s %s\n", "Preamp Out = Trom-A-Verb Preamp, sample for sample", md == 0.0 ? "ok" : "FAIL");
        run(s, false, 0.1, ySp);
        q = s; q.output = 1; q.diLevel = 1.0; run(q, false, 0.1, yDi);
        q.diLevel = 0.5; run(q, false, 0.1, yDi5);
        const double rS = rmsTail(ySp), rD = rmsTail(yDi), rD5 = rmsTail(yDi5);
        const double gD = 20 * log10(rD / rS), gD5 = 20 * log10(rD5 / rD);
        printf("  DI Out (SLAVE: 4 ohm tap, 6K8, 10K rheostat, 10K input) re speaker on 8 ohm: Level 10 %.2f dB (expected -10.47), Level 5 vs 10 %.2f dB (expected -2.20)\n", gD, gD5);
        const bool okDi = std::fabs(gD + 10.47) < 0.1 && std::fabs(gD5 + 2.20) < 0.1;
        if (!okDi) ++fails;
        printf("  %-70s %s\n", "DI Out follows the schematic's slave network", okDi ? "ok" : "FAIL");
        // speaker jacks with the 8 ohm 4x12: power-tube load halves / doubles
        q = s; q.master[0] = 0.8; q.jack = 1; std::vector<double> y8; int nf = run(q, false, 0.4, y8);
        q.jack = 0; nf += run(q, false, 0.4, y4);
        q.jack = 2; nf += run(q, false, 0.4, y16);
        const double r8 = rmsTail(y8), r4 = rmsTail(y4), r16 = rmsTail(y16);
        printf("  8 ohm 4x12, Orange Clean Master 8, 0.4 V: speaker on the 4 / 8 / 16 ohm jack %.1f / %.1f / %.1f W\n", r4 * r4 / 8, r8 * r8 / 8, r16 * r16 / 8);
        const bool okJ = nf == 0 && r4 != r8 && r16 != r8 && std::isfinite(r4 + r16);
        if (!okJ) ++fails;
        printf("  %-70s %s\n", "every jack works, no solver failures", okJ ? "ok" : "FAIL");
        auto cpu = [&](int out) {
            TremAmp a(false); AmpSettings c = modeSettings(3); c.output = out; a.setSettings(c); a.prepare(f2, 1);
            auto t0 = std::chrono::steady_clock::now();
            for (int n = 0; n < (int) (1.0 * f2); ++n) a.process(0.2 * std::sin(2 * kPi * 220 * n / f2));
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 100.0;
        };
        const double cS = cpu(0), cP = cpu(2);
        printf("  CPU at 96 kHz, 1x: Speaker %.0f %%, Preamp Out %.0f %% of one core\n", cS, cP);
        if (!(cP < 0.75 * cS)) ++fails;
        printf("  %-70s %s\n", "Preamp Out uses clearly less CPU", cP < 0.75 * cS ? "ok" : "FAIL");
    }

    printf("\n== CPU (this machine), 192 kHz internal ==\n");
    for (int pre = 0; pre < 2; ++pre) {
        TremAmp a(pre); a.setSettings(modeSettings(3)); a.prepare(fs, 2);
        auto t0 = std::chrono::steady_clock::now(); sineRun(a, fs, 220, 0.3, 2.0);
        double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        printf("  %s: %.2fx real-time (%.0f%% of one core)\n", pre ? "Preamp" : "Full amp", 2.0 / dt, dt / 2.0 * 100);
    }
    printf("\n%s (%d checks flagged)\n", fails ? "SOME CHECKS FLAGGED" : "ALL CHECKS PASSED", fails);
    return fails ? 1 : 0;
}
