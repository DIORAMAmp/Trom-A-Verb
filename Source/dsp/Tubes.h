// Tubes.h — nonlinear device models (Koren triode / pentode, grid conduction,
// push-pull output pair, saturating output-transformer core).
#pragma once
#include "Circuit.h"
#include "FastMath.h"
#include <cmath>

namespace tov {

inline double softplus(double x) { return x > 30 ? x : (x < -30 ? std::exp(x) : std::log1p(std::exp(x))); }
inline double sigmoid(double x) { return 1.0 / (1.0 + std::exp(-x)); }

// Smooth grid-conduction law: I = k * (w*softplus((v - v0)/w))^1.5
struct GridLaw {
    double k = 6e-4, v0 = 0.2, w = 0.08;
    inline void eval(double v, double& I, double& dI) const {
        double x = (v - v0) / w;
        if (x < -25.0) { I = 0.0; dI = 0.0; return; }   // far below conduction: exactly zero
        double sp, sg; softplusSig(x, sp, sg);
        double s = w * sp;
        double r = std::sqrt(s);
        I = k * s * r;
        dI = k * 1.5 * r * sg;
    }
};

//--------------------------------------------------------------------------
// Koren triode. Ctrl: [vpk, vgk]. Currents: plate (p->k), optional grid (g->k).
struct TriodeParams { double mu, ex, kg1, kp, kvb; };
inline TriodeParams k12AX7() { return {100.0, 1.4, 1060.0, 600.0, 300.0}; }

struct Triode : Device {
    TriodeParams P = k12AX7();
    GridLaw grid;
    bool withGrid;
    Triode(int p, int g, int k, bool gridCurrent) : withGrid(gridCurrent) {
        ctrlA = {p, g}; ctrlB = {k, k};
        curA = {p}; curB = {k};
        if (withGrid) { curA.push_back(g); curB.push_back(k); }
    }
    static inline void plate(const TriodeParams& P, double vpk, double vgk, double& I, double& dIdvp, double& dIdvg) {
        double s = std::sqrt(P.kvb + vpk * vpk);
        double a = P.kp * (1.0 / P.mu + vgk / s);
        double sp, sg; softplusSig(a, sp, sg);
        double E1 = vpk / P.kp * sp;
        if (E1 <= 1e-12) {
            // leakage keeps Jacobian non-singular
            I = 1e-9 * vpk; dIdvp = 1e-9; dIdvg = 0; return;
        }
        double Ep = fexp((P.ex - 1.0) * flog(E1));
        double c = 2.0 / P.kg1;
        I = c * Ep * E1 + 1e-9 * vpk;
        double dIdE = c * P.ex * Ep;
        double dEdvg = vpk * sg / s;
        double dEdvp = sp / P.kp - vpk * vpk * sg * vgk / (s * s * s);
        dIdvp = dIdE * dEdvp + 1e-9;
        dIdvg = dIdE * dEdvg;
    }
    void eval(const double* v, double* i, double* J) override {
        double Ip, dp, dg;
        plate(P, v[0], v[1], Ip, dp, dg);
        i[0] = Ip; J[0] = dp; J[1] = dg;
        if (withGrid) {
            double Ig, dIg; grid.eval(v[1], Ig, dIg);
            i[1] = Ig; J[2] = 0.0; J[3] = dIg;
        }
    }
};

//--------------------------------------------------------------------------
// Linear load representing another block's input: current a*v + b drawn from
// node n to ground (parameters may change every sample without a rebuild).
struct LinearPort : Device {
    double a = 0.0, b = 0.0;
    explicit LinearPort(int n) { ctrlA = {n}; ctrlB = {0}; curA = {n}; curB = {0}; }
    void eval(const double* v, double* i, double* J) override { i[0] = a * v[0] + b; J[0] = a; }
};

// Resistor whose value changes continuously (e.g. the tremolo LDR): solved with
// the nonlinear devices so it never triggers a matrix rebuild.
struct VarR : Device {
    double g = 1e-9;
    VarR(int x, int y) { ctrlA = {x}; ctrlB = {y}; curA = {x}; curB = {y}; }
    void eval(const double* v, double* i, double* J) override { i[0] = g * v[0]; J[0] = g; }
};

//--------------------------------------------------------------------------
// Grid diode from node g to ground, referenced to an externally supplied
// cathode voltage (previous-sample cathode of the *next* stage).
struct GridDiode : Device {
    GridLaw law; double vref = 0.0; double mult = 1.0; bool enabled = true;
    GridDiode(int g) { ctrlA = {g}; ctrlB = {0}; curA = {g}; curB = {0}; }
    void eval(const double* v, double* i, double* J) override {
        if (!enabled) { i[0] = 0; J[0] = 0; return; }
        double I, dI; law.eval(v[0] - vref, I, dI);
        i[0] = mult * I; J[0] = mult * dI;
    }
};

//--------------------------------------------------------------------------
// Koren beam tetrode / pentode
struct PentodeParams { double mu, ex, kg1, kg2, kp, kvb, vEarly; };
// Koren 6L6GC with the knee (KVB) refit to data-sheet curves: ~55 % of saturated
// plate current at 50 V (Koren's KVB=12 gives ~87 %, i.e. an unrealistically low knee)
// Plate-resistance term (1 + Va/vEarly): RCA 6L6GC class-A data, rp ≈ 33 kΩ at 54 mA
// -> vEarly ≈ 1800 V; kg1 rescaled so idle current at the schematic bias is unchanged.
inline PentodeParams k6L6GC() { return {8.7, 1.35, 1400.0 * (1.0 + 460.0 / 1800.0), 4500.0, 48.0, 43.0, 1800.0}; }
// EL34: Koren set, kg1 refit so the schematic's -39 V bias gives ~37 mA idle at 460 V; knee as above
// EL34 (Philips data): rp ≈ 15 kΩ at 100 mA -> vEarly ≈ 1500 V.
inline PentodeParams kEL34() { return {11.0, 1.35, 1000.0 * (1.0 + 460.0 / 1500.0), 4200.0, 60.0, 40.0, 1500.0}; }

struct Pentode {
    PentodeParams P = k6L6GC();
    GridLaw g1{2.0e-3, 0.3, 0.1};
    // plate current and d/dVa (Vg1, Vg2 fixed during the solve)
    // plate current, d/dVa and d/dVg1 (Vg2 held for the sample)
    inline void plate(double vg1, double vg2, double va, double& I, double& dI, double& dIg) const {
        double vg2e = std::max(vg2, 1.0);
        double a = P.kp * (1.0 / P.mu + vg1 / vg2e);
        double sp, sg; softplusSig(a, sp, sg);
        double E1 = vg2e / P.kp * sp;
        double Ep = E1 > 1e-12 ? fexp((P.ex - 1.0) * flog(E1)) : 0.0;
        double base = 2.0 / P.kg1 * Ep * E1;
        double dbase = 2.0 / P.kg1 * P.ex * Ep * sg;
        double x = va / P.kvb;
        double vaC = va > 0 ? std::atan(x) : 0.0;
        const double ea = va > 0 ? 1.0 + va / P.vEarly : 1.0;     // finite plate resistance
        I = base * vaC * ea + 1e-7 * va;
        dI = (va > 0 ? base / (P.kvb * (1 + x * x)) * ea + base * vaC / P.vEarly : 0.0) + 1e-7;
        dIg = dbase * vaC * ea;
    }
    inline void plate(double vg1, double vg2, double va, double& I, double& dI) const { double g; plate(vg1, vg2, va, I, dI, g); }
    inline double screen(double vg1, double vg2, double va) const {
        // Koren: Ig2 = (Vg1 + Vg2/mu)^Ex / Kg2
        double x = vg1 + vg2 / P.mu;
        if (x <= 0) return 0.0;
        double base = std::pow(x, P.ex) / P.kg2;
        // screen current rises when the plate swings low (current division)
        double vaE = std::max(va, 0.0);
        double knee = 1.0 + 2.5 * (1.0 - std::atan(vaE / 30.0) / 1.5707963);
        return base * knee;
    }
};

//--------------------------------------------------------------------------
// Push-pull output pair. Two sides of N parallel tubes each, centre-tapped
// primary. Control: V = full primary voltage (node P). Current: equivalent
// primary current (I1 - I2)/2 injected into P.
// Ctrl: [V(P) full primary, Vg1 side 1, Vg1 side 2]
struct PushPull : Device {
    Pentode tube; int nPar = 2;
    double vA = 460, vg2a = 455, vg2b = 455;
    double I1 = 0, I2 = 0, vg1a = -51, vg1b = -51;
    PushPull(int P, int g1, int g2) { ctrlA = {P, g1, g2}; ctrlB = {0, 0, 0}; curA = {0}; curB = {P}; }
    void eval(const double* v, double* i, double* J) override {
        double V = v[0];
        double i1, d1, g1, i2, d2, g2;
        tube.plate(v[1], vg2a, vA - 0.5 * V, i1, d1, g1);
        tube.plate(v[2], vg2b, vA + 0.5 * V, i2, d2, g2);
        I1 = nPar * i1; I2 = nPar * i2; vg1a = v[1]; vg1b = v[2];
        i[0] = 0.5 * (I1 - I2);
        J[0] = 0.5 * nPar * (-0.5 * d1 - 0.5 * d2);
        J[1] = 0.5 * nPar * g1;
        J[2] = -0.5 * nPar * g2;
    }
};

//--------------------------------------------------------------------------
// Output-transformer magnetising branch (referred to full primary) with
// soft core saturation: i = phi/Lm * (1 + (phi/phiS)^6), phi = integral v dt.
struct SatCore : Device {
    double Lm = 60.0, phiS = 4.0, T = 1e-5, phi = 0, vPrev = 0, leak = 0.995;
    bool trap = true;
    SatCore(int n) { ctrlA = {n}; ctrlB = {0}; curA = {n}; curB = {0}; }
    void setTimeStep(double T_, bool t) override { T = T_; trap = t; }
    void reset() override { phi = 0; vPrev = 0; }
    inline double phiOf(double v) const { return trap ? phi + 0.5 * T * (v + vPrev) : phi + T * v; }
    void eval(const double* v, double* i, double* J) override {
        double p = phiOf(v[0]);
        double r = p / phiS, r2 = r * r, r6 = r2 * r2 * r2;
        i[0] = p / Lm * (1.0 + r6);
        double didp = (1.0 + 7.0 * r6) / Lm;
        J[0] = didp * (trap ? 0.5 * T : T);
    }
    void commit(const double* v) override {
        phi = phiOf(v[0]);
        // tiny remanence decay keeps flux bounded with DC offsets (hysteresis not modelled)
        phi *= (1.0 - 1e-7);
        vPrev = v[0];
    }
};

} // namespace tov
