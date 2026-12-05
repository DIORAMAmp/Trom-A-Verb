// Parts.h — LDR (LED/CdS) switches, pot tapers, 555 tremolo oscillator,
// spring-reverb tank, small utility filters.
#pragma once
#include <cmath>
#include <vector>
#include <algorithm>

namespace tov {

constexpr double kPi = 3.14159265358979323846;

//--------------------------------------------------------------------------
// Pot tapers. x in [0,1] = rotation. Returns fraction of track between the
// CCW end and the wiper.
inline double taperLin(double x) { return std::clamp(x, 0.0, 1.0); }
inline double taperAudio(double x) {          // 10% at mid-rotation ("A")
    x = std::clamp(x, 0.0, 1.0);
    const double b = 81.0;
    return (std::pow(b, x) - 1.0) / (b - 1.0);
}
// split a pot of value R at fraction f -> (upper, lower) legs, never zero
inline void potSplit(double R, double f, double& up, double& lo) {
    f = std::clamp(f, 0.0, 1.0);
    lo = std::max(R * f, 5.0); up = std::max(R * (1.0 - f), 5.0);
}

//--------------------------------------------------------------------------
// CdS photoresistor driven by an LED. Conductance responds to LED current
// with a power law and asymmetric (fast on / slow off) dynamics.
struct Ldr {
    double R1mA = 1200.0, gamma = 0.9, Rdark = 2.0e7;
    double tauOn = 0.004, tauOff = 0.035;
    double g = 1.0 / 2.0e7;                     // present conductance
    double targetG(double ImA) const {
        double gl = ImA > 1e-6 ? std::pow(ImA, gamma) / R1mA : 0.0;
        return gl + 1.0 / Rdark;
    }
    void setInstant(double ImA) { g = targetG(ImA); }
    // advance by dt with LED current ImA; works in log-conductance domain
    void step(double ImA, double dt) {
        double gt = targetG(ImA);
        double tau = gt > g ? tauOn : tauOff;
        double a = 1.0 - std::exp(-dt / tau);
        g = std::exp(std::log(g) + a * (std::log(gt) - std::log(g)));
    }
    double R() const { return 1.0 / g; }
};

//--------------------------------------------------------------------------
// 555 astable + LED/100uF + LDR21 (switching matrix pt.2 tremolo circuit)
struct Tremolo555 {
    // timing: Ra = 10K + speed(100K lin), Rb = 22K, Ct = 3.3uF, Vcc = 12 V
    double Ct = 3.3e-6, Rb = 22e3, Vcc = 12.0;
    double vc = 4.0; bool outHigh = true;       // timing-cap voltage, 555 output state
    double u = 0.0;                              // LED/100uF voltage
    double Cled = 100e-6;
    double speed = 0.5, depth = 0.5; bool running = false;
    Ldr ldr;
    Tremolo555() { ldr.R1mA = 1500; ldr.gamma = 1.1; ldr.tauOn = 0.003; ldr.tauOff = 0.025; }

    static double ledI(double u) {               // red LED: Is=1e-18, n=2
        const double nVt = 2.0 * 0.02585;
        return 1e-18 * (std::exp(std::min(u, 3.0) / nVt) - 1.0);
    }
    void step(double dt) {
        double Ra = 10e3 + (1.0 - std::clamp(speed, 0.0, 1.0)) * 100e3;
        double Rdep = 10e3 + 100e3 * taperAudio(1.0 - std::clamp(depth, 0.0, 1.0));
        double ImA = 0.0;
        if (running) {
            // timing capacitor
            if (outHigh) {
                vc += dt * (Vcc - vc) / ((Ra + Rb) * Ct);
                if (vc >= 2.0 * Vcc / 3.0) outHigh = false;
            } else {
                vc += dt * (-vc) / (Rb * Ct);
                if (vc <= Vcc / 3.0) outHigh = true;
            }
        }
        double vOut = outHigh ? Vcc - 1.7 : 0.1;
        // implicit Euler on C du/dt = iR - I_led(u)
        double un = u;
        for (int k = 0; k < 6; ++k) {
            double iR = running ? (Vcc - un - vOut) / Rdep : 0.0;
            double diR = running ? -1.0 / Rdep : 0.0;
            const double nVt = 2.0 * 0.02585;
            double Il = ledI(un), dIl = (Il + 1e-18) / nVt;
            double F = Cled * (un - u) / dt - (iR - Il);
            double dF = Cled / dt - (diR - dIl);
            un -= F / dF;
        }
        u = std::clamp(un, -1.0, 3.0);
        ImA = std::max(ledI(u), 0.0) * 1000.0;
        ldr.step(ImA, dt);
    }
    double R() const { return ldr.R(); }
};

//--------------------------------------------------------------------------
struct OnePole {
    double a = 0, y = 0;
    void setLP(double fc, double fs) { a = std::exp(-2.0 * kPi * fc / fs); }
    double lp(double x) { y = x + a * (y - x); return y; }
    double hp(double x) { return x - lp(x); }
    void reset(double v = 0) { y = v; }
};

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void lp(double fc, double q, double fs) { design(fc, q, fs, 0); }
    void hp(double fc, double q, double fs) { design(fc, q, fs, 1); }
    void design(double fc, double q, double fs, int type) {
        double w = 2 * kPi * fc / fs, c = std::cos(w), s = std::sin(w), al = s / (2 * q);
        double a0 = 1 + al;
        if (type == 0) { b0 = (1 - c) / 2; b1 = 1 - c; b2 = (1 - c) / 2; }
        else { b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2; }
        a1 = -2 * c; a2 = 1 - al;
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
    double proc(double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }
};

//--------------------------------------------------------------------------
// Three-spring tank (the schematic shows 3 parallel springs). Each spring is a
// feedback delay loop containing a cascade of "stretched" all-pass sections
// that produce the characteristic dispersive chirps (Välimäki/Parker/Abel).
// Runs at the host rate; input is the drive-transformer secondary voltage,
// output the recovery-coil voltage.
class SpringTank {
public:
    void prepare(double fs_) {
        fs = fs_;
        const double lens[3] = {0.0331, 0.0373, 0.0412};
        const double t60s[3] = {2.6, 2.9, 3.2};
        for (int s = 0; s < 3; ++s) {
            auto& sp = spr[s];
            sp.K = std::max(1, (int)std::lround(fs / (2.0 * 4300.0)));
            sp.M = 60;
            sp.a = 0.62 + 0.03 * s;
            sp.ap.assign((size_t)sp.M * sp.K * 2, 0.0);
            sp.apIdx = 0;
            double gd = sp.M * sp.K * (1 - sp.a) / (1 + sp.a);
            sp.D = std::max(8, (int)std::lround(lens[s] * fs - gd));
            sp.line.assign((size_t)sp.D + 64, 0.0); sp.w = 0;
            sp.g = std::pow(10.0, -3.0 * (lens[s]) / t60s[s]);
            sp.loss.setLP(3800.0 - 300.0 * s, fs);
            sp.lfo = 0.0; sp.lfoRate = 0.7 + 0.23 * s;
        }
        inHP.hp(120.0, 0.6, fs); inLP.lp(4500.0, 0.7, fs);
        outHP.hp(90.0, 0.6, fs); outLP.lp(5200.0, 0.6, fs);
        reset();
    }
    void reset() {
        for (auto& sp : spr) { std::fill(sp.ap.begin(), sp.ap.end(), 0.0); std::fill(sp.line.begin(), sp.line.end(), 0.0); sp.loss.reset(); }
        inHP.reset(); inLP.reset(); outHP.reset(); outLP.reset();
    }
    double process(double x) {
        x = inLP.proc(inHP.proc(x));
        double y = 0;
        for (auto& sp : spr) y += sp.tick(x, fs);
        return outLP.proc(outHP.proc(y)) * (1.0 / 3.0);
    }
private:
    struct Spring {
        int K = 6, M = 60, D = 1000; double a = 0.65, g = 0.9, lfo = 0, lfoRate = 1;
        std::vector<double> ap; int apIdx = 0;   // per-section circular buffers of length K (x and y)
        std::vector<double> line; int w = 0;
        OnePole loss;
        double tick(double x, double fs) {
            // modulated read of the loop delay (small random-ish wobble)
            lfo += 2 * kPi * lfoRate / fs; if (lfo > 2 * kPi) lfo -= 2 * kPi;
            double rd = D + 3.0 * std::sin(lfo);
            int N = (int)line.size();
            double rp = w - rd; while (rp < 0) rp += N;
            int i0 = (int)rp; double fr = rp - i0; int i1 = (i0 + 1) % N;
            double fb = line[i0] * (1 - fr) + line[i1] * fr;
            double s = x + g * loss.lp(fb);
            // stretched all-pass cascade: y = a*x + x[n-K] - a*y[n-K]
            int idx = apIdx;
            for (int m = 0; m < M; ++m) {
                double* bx = &ap[(size_t)m * K * 2];
                double* by = bx + K;
                double xd = bx[idx], yd = by[idx];
                double yv = a * s + xd - a * yd;
                bx[idx] = s; by[idx] = yv;
                s = yv;
            }
            apIdx = (apIdx + 1) % K;
            line[w] = s; w = (w + 1) % N;
            return s;
        }
    } spr[3];
    double fs = 48000;
    Biquad inHP, inLP, outHP, outLP;
};

} // namespace tov
