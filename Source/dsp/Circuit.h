// Circuit.h — generic nonlinear nodal-analysis solver (DK-method style).
//
// A stage is described as a netlist of R, C, L, ideal voltage sources and
// current sources plus nonlinear "devices" (triodes, pentode pairs, diodes,
// saturating cores). Reactive parts are discretised with the trapezoidal rule
// (backward Euler during DC warm-up). The linear part is solved once per
// component-value change (matrix inverse), and per sample only the nonlinear
// port equations  v = Ez*z + K*i(v)  are solved with Newton's method.
//
// No allocation happens in process(); rebuild() only works on pre-sized buffers.
#pragma once
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstring>

namespace tov {

//--------------------------------------------------------------------------
// small dense helpers
struct Mat {
    int r = 0, c = 0;
    std::vector<double> d;
    void resize(int rr, int cc) { r = rr; c = cc; d.assign((size_t)rr * cc, 0.0); }
    double& operator()(int i, int j) { return d[(size_t)i * c + j]; }
    double operator()(int i, int j) const { return d[(size_t)i * c + j]; }
    void zero() { std::fill(d.begin(), d.end(), 0.0); }
};

// Solve A x = b in place for small n (partial pivoting). A is n*n row-major.
inline bool smallSolve(double* A, double* b, int n) {
    for (int k = 0; k < n; ++k) {
        int p = k; double mx = std::fabs(A[k * n + k]);
        for (int i = k + 1; i < n; ++i) { double v = std::fabs(A[i * n + k]); if (v > mx) { mx = v; p = i; } }
        if (mx < 1e-300) return false;
        if (p != k) { for (int j = 0; j < n; ++j) std::swap(A[k * n + j], A[p * n + j]); std::swap(b[k], b[p]); }
        double inv = 1.0 / A[k * n + k];
        for (int i = k + 1; i < n; ++i) {
            double f = A[i * n + k] * inv;
            if (f == 0.0) continue;
            for (int j = k; j < n; ++j) A[i * n + j] -= f * A[k * n + j];
            b[i] -= f * b[k];
        }
    }
    for (int k = n - 1; k >= 0; --k) {
        double s = b[k];
        for (int j = k + 1; j < n; ++j) s -= A[k * n + j] * b[j];
        b[k] = s / A[k * n + k];
    }
    return true;
}

//--------------------------------------------------------------------------
// Nonlinear device interface. A device reads nCtrl controlling voltages
// (each = V(a) - V(b)) and injects nCur port currents (each flowing through
// the device from node a to node b, i.e. leaving a, entering b).
struct Device {
    virtual ~Device() = default;
    std::vector<int> ctrlA, ctrlB, curA, curB;
    int nCtrl() const { return (int)ctrlA.size(); }
    int nCur() const { return (int)curA.size(); }
    // v: nCtrl voltages; out i: nCur currents; out J: nCur x nCtrl (row major) di/dv
    virtual void eval(const double* v, double* i, double* J) = 0;
    // called once per sample with the converged voltages
    virtual void commit(const double* /*v*/) {}
    virtual void setTimeStep(double /*T*/, bool /*trap*/) {}
    // optional Newton step limiting on this device's controlling voltages (e.g. SPICE's
    // pn-junction limiting): vNew may be modified given the previous iterate vOld
    virtual void limitStep(const double* /*vOld*/, double* /*vNew*/) const {}
    virtual void reset() {}
};

//--------------------------------------------------------------------------
class Circuit {
public:
    static constexpr int kMaxNL = 8;   // x2 = max controlling voltages per circuit

    // ---- netlist construction ------------------------------------------
    int addNode() { return ++nNodes; }                  // node 0 = ground
    int addR(int a, int b, double R) { res.push_back({a, b, R}); dirty = true; return (int)res.size() - 1; }
    int addC(int a, int b, double C) { caps.push_back({a, b, C}); return (int)caps.size() - 1; }
    int addL(int a, int b, double L) { inds.push_back({a, b, L}); return (int)inds.size() - 1; }
    // ideal voltage source V(a) - V(b) = u[input]
    int addVsrc(int a, int b) { vs.push_back({a, b, nInputs}); return nInputs++; }
    // voltage-controlled voltage source: V(a)-V(b) = gain*(V(c)-V(d))
    void addVCVS(int a, int b, int c, int d, double gain) { vcvs.push_back({a, b, c, d, gain}); }
    // current source injecting u[input] into node a (and out of node b)
    int addIsrc(int a, int b) { is.push_back({a, b, nInputs}); return nInputs++; }
    void addDevice(Device* d) { devs.push_back(d); }
    // hot outputs are computed every sample; cold ones only when allOutputs is set
    int addOutput(int node, bool hot = true) { outs.push_back(node); outHot.push_back(hot); return (int)outs.size() - 1; }
    bool allOutputs = true;

    void setR(int id, double R) {
        R = std::max(R, 1e-3);
        if (std::fabs(res[id].R - R) > 1e-9 * std::max(1.0, R)) { res[id].R = R; dirty = true; }
    }
    double getR(int id) const { return res[id].R; }

    // Changing C or L keeps the element's present voltage/current (small transient
    // only). Used for tube-type and speaker-load switching, not per sample.
    void setC(int id, double C) {
        auto& c = caps[id];
        if (std::fabs(c.C - C) <= 1e-9 * C) return;
        z[nInputs + id] *= C / c.C;
        c.C = C; dirty = true;
    }
    void setL(int id, double L) {
        auto& l = inds[id];
        if (std::fabs(l.L - L) <= 1e-9 * L) return;
        const int k = (int)caps.size() + id;
        double i = indCurrent(id), v = lastVs.empty() ? 0.0 : lastVs[k];
        l.L = L;
        double Gl = trap ? T / (2.0 * L) : T / L;
        z[nInputs + k] = trap ? i + Gl * v : i;
        dirty = true;
    }
    double getC(int id) const { return caps[id].C; }
    double getL(int id) const { return inds[id].L; }

    // ---- block coupling ports ----------------------------------------------
    // For a voltage-source input that is driven by another block, the current the
    // source must deliver into this circuit is an affine function of its voltage:
    //   i = a*u + b(states, other inputs, nonlinear currents).
    // portLaw() returns a and b for the coming sample (nonlinear part from the
    // previous sample), so the driving block can include this circuit as an exact
    // linear load (see LinearPort) and both blocks stay consistent.
    void enablePort(int inputIdx) {
        for (size_t k = 0; k < vs.size(); ++k)
            if (vs[k].u == inputIdx) { ports.push_back({inputIdx, nNodes + (int)k, {}, {}}); return; }
    }
    void portLaw(int inputIdx, double& a, double& b) {
        if (dirty) rebuild();
        for (auto& p : ports) if (p.u == inputIdx) {
            double s = 0;
            for (int j = 0; j < nZ; ++j) s += p.P[j] * z[j];
            s -= p.P[inputIdx] * z[inputIdx];
            double q = 0; for (int j = 0; j < nI; ++j) q += p.Q[j] * iNL[j];
            // MNA branch variable = current leaving the node into the source;
            // the current the source delivers is its negative.
            a = -p.P[inputIdx]; b = -(s + q); p.lastQ = -q;
            return;
        }
        a = 0; b = 0;
    }
    // nonlinear part of the port current with this sample's converged currents
    // minus the value assumed in portLaw() (diagnostic for the coupling error)
    double portNLMismatch(int inputIdx) const {
        for (auto& p : ports) if (p.u == inputIdx) {
            double q = 0; for (int j = 0; j < nI; ++j) q += p.Q[j] * iNL[j];
            return -q - p.lastQ;
        }
        return 0.0;
    }

    // ---- setup -----------------------------------------------------------
    void finalize() {
        nM = nNodes + (int)vs.size() + (int)vcvs.size();
        nZ = nInputs + (int)caps.size() + (int)inds.size();
        nV = 0; nI = 0;
        for (auto* d : devs) { nV += d->nCtrl(); nI += d->nCur(); }
        G.resize(nM, nM); work.resize(nM, nM + nZ + nI);
        Bz.resize(nM, nZ); Ni.resize(nM, nI);
        Ez.resize(nV, nZ); K.resize(nV, nI);
        nS = (int)caps.size() + (int)inds.size();
        Sz.resize(nS, nZ); Si.resize(nS, nI);
        Oz.resize((int)outs.size(), nZ); Oi.resize((int)outs.size(), nI);
        z.assign(nZ, 0.0); vNL.assign(nV, 0.0); vNL1.assign(nV, 0.0); iNL.assign(nI, 0.0);
        sv.assign(nS, 0.0); outv.assign(outs.size(), 0.0); lastVs.assign(nS, 0.0);
        // device ownership of controls/currents (for sparse Jacobian products)
        devCtrl0.clear(); devCur0.clear();
        { int a = 0, b = 0; for (auto* d : devs) { devCtrl0.push_back(a); devCur0.push_back(b); a += d->nCtrl(); b += d->nCur(); } }
        tmpPZ.resize(nM, nZ); tmpPI.resize(nM, nI);
        dirty = true;
    }

    void setTimeStep(double T_, bool trapezoidal) {
        T = T_; trap = trapezoidal; dirty = true;
        for (auto* d : devs) d->setTimeStep(T, trap);
    }

    // convert stored states between integration rules, preserving the
    // present cap voltages / inductor currents (used after DC warm-up).
    void switchMethod(double newT, bool newTrap) {
        int nc = (int)caps.size();
        std::vector<double> vC(nc), iL(inds.size());
        for (int k = 0; k < nc; ++k) vC[k] = lastVs[k];
        for (size_t k = 0; k < inds.size(); ++k) iL[k] = indCurrent((int)k);
        setTimeStep(newT, newTrap);
        rebuild();
        for (int k = 0; k < nc; ++k) {           // DC: i_C = 0
            double Gc = trap ? 2.0 * caps[k].C / T : caps[k].C / T;
            z[nInputs + k] = Gc * vC[k];
        }
        for (size_t k = 0; k < inds.size(); ++k) {
            double Gl = trap ? T / (2.0 * inds[k].L) : T / inds[k].L;
            double vL = lastVs[nc + k];
            z[nInputs + nc + k] = trap ? iL[k] + Gl * vL : iL[k];
        }
    }

    // ---- linear system (re)build ------------------------------------------
    void rebuild() {
        G.zero(); Bz.zero(); Ni.zero();
        auto stamp = [&](int a, int b, double g) {
            if (a) G(a - 1, a - 1) += g;
            if (b) G(b - 1, b - 1) += g;
            if (a && b) { G(a - 1, b - 1) -= g; G(b - 1, a - 1) -= g; }
        };
        for (auto& r : res) stamp(r.a, r.b, 1.0 / r.R);
        const int nc = (int)caps.size();
        for (int k = 0; k < nc; ++k) {
            auto& c = caps[k];
            double Gc = trap ? 2.0 * c.C / T : c.C / T;
            stamp(c.a, c.b, Gc);
            int col = nInputs + k;                     // history source s: +s into a
            if (c.a) Bz(c.a - 1, col) += 1.0;
            if (c.b) Bz(c.b - 1, col) -= 1.0;
        }
        for (size_t k = 0; k < inds.size(); ++k) {
            auto& l = inds[k];
            double Gl = trap ? T / (2.0 * l.L) : T / l.L;
            stamp(l.a, l.b, Gl);
            int col = nInputs + nc + (int)k;          // history h flows a->b
            if (l.a) Bz(l.a - 1, col) -= 1.0;
            if (l.b) Bz(l.b - 1, col) += 1.0;
        }
        for (size_t k = 0; k < vs.size(); ++k) {
            int row = nNodes + (int)k; auto& s = vs[k];
            if (s.a) { G(row, s.a - 1) += 1; G(s.a - 1, row) += 1; }
            if (s.b) { G(row, s.b - 1) -= 1; G(s.b - 1, row) -= 1; }
            Bz(row, s.u) = 1.0;
        }
        for (size_t k = 0; k < vcvs.size(); ++k) {
            int row = nNodes + (int)vs.size() + (int)k; auto& e = vcvs[k];
            if (e.a) { G(row, e.a - 1) += 1; G(e.a - 1, row) += 1; }
            if (e.b) { G(row, e.b - 1) -= 1; G(e.b - 1, row) -= 1; }
            if (e.c) G(row, e.c - 1) -= e.g;
            if (e.d) G(row, e.d - 1) += e.g;
        }
        for (auto& s : is) {
            if (s.a) Bz(s.a - 1, s.u) += 1.0;
            if (s.b) Bz(s.b - 1, s.u) -= 1.0;
        }
        int ic = 0;
        for (auto* d : devs)
            for (int p = 0; p < d->nCur(); ++p, ++ic) {
                if (d->curA[p]) Ni(d->curA[p] - 1, ic) -= 1.0;
                if (d->curB[p]) Ni(d->curB[p] - 1, ic) += 1.0;
            }
        // P = G^-1 Bz, Q = G^-1 Ni by one LU elimination on [G | Bz | Ni]
        solveAugmented();
        for (auto& p : ports) {
            p.P.assign(&tmpPZ.d[(size_t)p.row * nZ], &tmpPZ.d[(size_t)p.row * nZ] + nZ);
            p.Q.assign(nI, 0.0);
            for (int j = 0; j < nI; ++j) p.Q[j] = tmpPI(p.row, j);
        }
        // project onto controlling voltages / state voltages / outputs
        Ez.zero(); K.zero(); Sz.zero(); Si.zero(); Oz.zero(); Oi.zero();
        int iv = 0;
        for (auto* d : devs)
            for (int p = 0; p < d->nCtrl(); ++p, ++iv)
                diffRows(d->ctrlA[p], d->ctrlB[p], Ez, K, iv);
        for (int k = 0; k < nc; ++k) diffRows(caps[k].a, caps[k].b, Sz, Si, k);
        for (size_t k = 0; k < inds.size(); ++k) diffRows(inds[k].a, inds[k].b, Sz, Si, nc + (int)k);
        for (size_t k = 0; k < outs.size(); ++k) diffRows(outs[k], 0, Oz, Oi, (int)k);
        dirty = false; luValid = false;
    }

    bool isDirty() const { return dirty; }

    // ---- per-sample --------------------------------------------------------
    void setInput(int idx, double u) { z[idx] = u; }
    double out(int idx) const { return outv[idx]; }

    // returns number of Newton iterations used
    int process() {
        if (dirty) rebuild();
        // linear prediction of controlling voltages
        double vE[kMaxNL * 2];
        for (int r = 0; r < nV; ++r) {
            const double* row = &Ez.d[(size_t)r * nZ];
            double s = 0; for (int j = 0; j < nZ; ++j) s += row[j] * z[j];
            vE[r] = s;
        }
        int it = 0;
        if (nV > 0) it = newton(vE);
        itTotal += it; ++itCalls;
        // node quantities needed for state update and outputs
        for (int k = 0; k < nS; ++k) {
            const double* rz = &Sz.d[(size_t)k * nZ];
            const double* ri = &Si.d[(size_t)k * nI];
            double s = 0; for (int j = 0; j < nZ; ++j) s += rz[j] * z[j];
            for (int j = 0; j < nI; ++j) s += ri[j] * iNL[j];
            lastVs[k] = s;
        }
        for (size_t k = 0; k < outs.size(); ++k) {
            if (!allOutputs && !outHot[k]) continue;
            const double* rz = &Oz.d[k * nZ];
            const double* ri = &Oi.d[k * nI];
            double s = 0; for (int j = 0; j < nZ; ++j) s += rz[j] * z[j];
            for (int j = 0; j < nI; ++j) s += ri[j] * iNL[j];
            outv[k] = s;
        }
        // state update
        const int nc = (int)caps.size();
        for (int k = 0; k < nc; ++k) {
            double Gc = trap ? 2.0 * caps[k].C / T : caps[k].C / T;
            double& s = z[nInputs + k];
            s = trap ? 2.0 * Gc * lastVs[k] - s : Gc * lastVs[k];
        }
        for (size_t k = 0; k < inds.size(); ++k) {
            double Gl = trap ? T / (2.0 * inds[k].L) : T / inds[k].L;
            double& h = z[nInputs + nc + k];
            double v = lastVs[nc + k];
            h = trap ? 2.0 * Gl * v + h : Gl * v + h;
        }
        int iv = 0;
        for (auto* d : devs) { d->commit(&vNL[iv]); iv += d->nCtrl(); }
        return it;
    }

    double indCurrent(int k) const {
        // trapezoidal: h = i + Gl*v  -> i = h - Gl*v ; BE: h = i
        const int nc = (int)caps.size();
        double h = z[nInputs + nc + k];
        if (!trap) return h;
        double Gl = T / (2.0 * inds[k].L);
        return h - Gl * lastVs[nc + k];
    }

    void resetStates() {
        for (int j = nInputs; j < nZ; ++j) z[j] = 0.0;
        std::fill(vNL.begin(), vNL.end(), 0.0); std::fill(vNL1.begin(), vNL1.end(), 0.0);
        std::fill(iNL.begin(), iNL.end(), 0.0);
        lastVs.assign(nS, 0.0);
        for (auto* d : devs) d->reset();
    }

    const std::vector<double>& nlVoltages() const { return vNL; }
    int newtonFailures = 0;
    long itTotal = 0, itCalls = 0;      // Newton iteration statistics

private:
    struct R_ { int a, b; double R; };
    struct C_ { int a, b; double C; };
    struct L_ { int a, b; double L; };
    struct S_ { int a, b, u; };
    struct E_ { int a, b, c, d; double g; };
    struct Port_ { int u, row; std::vector<double> P, Q; double lastQ = 0; };
    std::vector<E_> vcvs;
    std::vector<Port_> ports;

    int nNodes = 0, nInputs = 0, nM = 0, nZ = 0, nV = 0, nI = 0, nS = 0;
    std::vector<R_> res; std::vector<C_> caps; std::vector<L_> inds;
    std::vector<S_> vs, is; std::vector<Device*> devs; std::vector<int> outs; std::vector<bool> outHot;
    Mat G, work, Bz, Ni, Ez, K, Sz, Si, Oz, Oi, tmpPZ, tmpPI;
    std::vector<double> z, vNL, vNL1, iNL, sv, outv, lastVs;
    double T = 1.0 / 96000.0; bool trap = true, dirty = true;

    // row(out) = node a row - node b row of P and Q
    void diffRows(int a, int b, Mat& OZ, Mat& OI, int row) {
        for (int j = 0; j < nZ; ++j)
            OZ(row, j) = (a ? tmpPZ(a - 1, j) : 0.0) - (b ? tmpPZ(b - 1, j) : 0.0);
        for (int j = 0; j < nI; ++j)
            OI(row, j) = (a ? tmpPI(a - 1, j) : 0.0) - (b ? tmpPI(b - 1, j) : 0.0);
    }
    // Gaussian elimination with partial pivoting on the augmented matrix,
    // then back substitution for all right-hand sides: ~n^3/3 + n^2*(nZ+nI).
    void solveAugmented() {
        const int n = nM, w = nM + nZ + nI;
        for (int i = 0; i < n; ++i) {
            double* r = &work.d[(size_t)i * w];
            for (int j = 0; j < n; ++j) r[j] = G(i, j);
            for (int j = 0; j < nZ; ++j) r[n + j] = Bz(i, j);
            for (int j = 0; j < nI; ++j) r[n + nZ + j] = Ni(i, j);
        }
        for (int k = 0; k < n; ++k) {
            int p = k; double mx = std::fabs(work(k, k));
            for (int i = k + 1; i < n; ++i) { double v = std::fabs(work(i, k)); if (v > mx) { mx = v; p = i; } }
            if (p != k) for (int j = 0; j < w; ++j) std::swap(work(k, j), work(p, j));
            const double* rk = &work.d[(size_t)k * w];
            const double inv = 1.0 / rk[k];
            for (int i = k + 1; i < n; ++i) {
                double* ri = &work.d[(size_t)i * w];
                double f = ri[k] * inv; if (f == 0.0) continue;
                for (int j = k; j < w; ++j) ri[j] -= f * rk[j];
            }
        }
        const int m = nZ + nI;
        for (int k = n - 1; k >= 0; --k) {
            double* rk = &work.d[(size_t)k * w];
            const double inv = 1.0 / rk[k];
            for (int c = 0; c < m; ++c) {
                double s = rk[n + c];
                for (int j = k + 1; j < n; ++j) s -= rk[j] * work(j, n + c);
                rk[n + c] = s * inv;
            }
        }
        for (int i = 0; i < n; ++i) {
            const double* r = &work.d[(size_t)i * w];
            for (int j = 0; j < nZ; ++j) tmpPZ(i, j) = r[n + j];
            for (int j = 0; j < nI; ++j) tmpPI(i, j) = r[n + nZ + j];
        }
    }

    std::vector<int> devCtrl0, devCur0;
    double residual(const double* vE, const double* v, double* i, double* Jl) {
        int jo = 0;
        for (size_t d = 0; d < devs.size(); ++d) { auto* dv = devs[d]; dv->eval(&v[devCtrl0[d]], &i[devCur0[d]], &Jl[jo]); jo += dv->nCur() * dv->nCtrl(); }
        double err = 0;
        for (int r = 0; r < nV; ++r) {
            double s = vE[r] - v[r];
            const double* kr = &K.d[(size_t)r * nI];
            for (int j = 0; j < nI; ++j) s += kr[j] * i[j];
            err = std::max(err, std::fabs(s));
        }
        return err;
    }
public:
    double tol = 1e-4;          // volts on the controlling voltages (signals are 1–500 V): loosest
    double tolMin = 1e-10;      // tightest (idle)
private:
    // Newton–Raphson on  F(v) = vE + K·i(v) − v = 0, with the Jacobian K·∂i/∂v − I
    // factored every iteration (cheaper here than the extra device evaluations a
    // reused Jacobian would need).
    double luA[kMaxNL * 2 * kMaxNL * 2]; int luPiv[kMaxNL * 2]; bool luValid = false;
    double lastErr = 1e300;
    bool damped = false;
public:
    bool reuseJacobian = false;   // chord steps cost more device evaluations than they save here
private:
    bool factor(const double* Jl) {
        const int n = nV;
        for (int r = 0; r < n * n; ++r) luA[r] = 0.0;
        for (int r = 0; r < n; ++r) luA[r * n + r] = -1.0;
        int jo = 0;
        for (size_t d = 0; d < devs.size(); ++d) {
            auto* dv = devs[d];
            const int nc = dv->nCtrl(), ni = dv->nCur(), c0 = devCtrl0[d], i0 = devCur0[d];
            for (int r = 0; r < n; ++r) {
                const double* kr = &K.d[(size_t)r * nI + i0];
                double* ar = &luA[r * n + c0];
                for (int a = 0; a < ni; ++a) {
                    const double k = kr[a]; if (k == 0.0) continue;
                    const double* jr = &Jl[jo + a * nc];
                    for (int b = 0; b < nc; ++b) ar[b] += k * jr[b];
                }
            }
            jo += ni * nc;
        }
        for (int k = 0; k < n; ++k) {
            int p = k; double mx = std::fabs(luA[k * n + k]);
            for (int i = k + 1; i < n; ++i) { double v = std::fabs(luA[i * n + k]); if (v > mx) { mx = v; p = i; } }
            if (mx < 1e-300) return false;
            luPiv[k] = p;
            if (p != k) for (int j = 0; j < n; ++j) std::swap(luA[k * n + j], luA[p * n + j]);
            const double inv = 1.0 / luA[k * n + k];
            for (int i = k + 1; i < n; ++i) {
                double f = luA[i * n + k] * inv; luA[i * n + k] = f;
                if (f == 0.0) continue;
                for (int j = k + 1; j < n; ++j) luA[i * n + j] -= f * luA[k * n + j];
            }
        }
        return true;
    }
    void luSolve(double* b) const {
        const int n = nV;
        for (int k = 0; k < n; ++k) { int p = luPiv[k]; if (p != k) std::swap(b[k], b[p]); }
        for (int i = 1; i < n; ++i) { double s = b[i]; for (int j = 0; j < i; ++j) s -= luA[i * n + j] * b[j]; b[i] = s; }
        for (int i = n - 1; i >= 0; --i) { double s = b[i]; for (int j = i + 1; j < n; ++j) s -= luA[i * n + j] * b[j]; b[i] = s / luA[i * n + i]; }
    }
    int newton(const double* vE) {
        constexpr int MX = kMaxNL * 2;
        double v[MX], i[MX], F[MX], Jl[MX * MX];
        // Adaptive tolerance: 1e-3 of how far the controlling voltages moved last sample,
        // between tolMin and tol. With signal present the error tracks the signal (masked);
        // at idle it tightens to near machine precision, so an idle amp is truly silent
        // (a fixed loose tolerance lets states drift and re-snap: audible low-level noise).
        double motion = 0;
        for (int r = 0; r < nV; ++r) motion = std::max(motion, std::fabs(vNL[r] - vNL1[r]));
        const double tolEff = std::clamp(1e-3 * motion, tolMin, tol);
        for (int r = 0; r < nV; ++r) v[r] = 2.0 * vNL[r] - vNL1[r];       // linear extrapolation predictor
        for (int d = 0; d < (int)devs.size(); ++d) devs[d]->limitStep(&vNL[devCtrl0[d]], &v[devCtrl0[d]]);
        for (int r = 0; r < nV; ++r) vNL1[r] = vNL[r];
        int it = 0; bool converged = false;
        lastErr = 1e300;
        const int nd = (int)devs.size();
        int itMax = 40; bool retried = false; damped = false;
        for (; it < itMax; ++it) {
            int jo = 0;
            for (int d = 0; d < nd; ++d) {
                auto* dv = devs[d];
                dv->eval(&v[devCtrl0[d]], &i[devCur0[d]], &Jl[jo]);
                jo += dv->nCur() * dv->nCtrl();
            }
            double err = 0;
            for (int r = 0; r < nV; ++r) {
                double s = vE[r] - v[r];
                const double* kr = &K.d[(size_t)r * nI];
                for (int j = 0; j < nI; ++j) s += kr[j] * i[j];
                F[r] = s; err = std::max(err, std::fabs(s));
            }
            if (err < tolEff) { converged = true; break; }
            // at the round-off floor: below the signal tolerance and no longer shrinking
            if (it >= 2 && err < tol && err > 0.3 * lastErr) { converged = true; break; }
            if (it == itMax - 1 && !retried) {
                // not converged from the extrapolated start (a stage snapping between
                // saturation and cut-off within one sample): restart once from the last
                // converged solution, with damped (line-searched) steps from the first one
                retried = true; itMax += 60; damped = true;
                for (int r = 0; r < nV; ++r) v[r] = vNL1[r];
                luValid = false; lastErr = 1e300;
                continue;
            }
            if (!(err < 1e30)) {                 // non-finite: restart from the last converged point
                for (int r = 0; r < nV; ++r) v[r] = vNL1[r];
                luValid = false; lastErr = 1e300; continue;
            }
            // chord steps: reuse the previous factorisation while it keeps converging fast
            // (one refactor per few samples instead of one per iteration); refactor when the
            // residual stops shrinking quickly
            const bool chord = reuseJacobian && trap && luValid && it < 3 && err < 0.25 * lastErr;
            lastErr = err;
            if (!chord) {
                if (!factor(Jl)) { luValid = false; break; }
                luValid = true;
            }
            double dv[MX];
            for (int r = 0; r < nV; ++r) dv[r] = -F[r];
            luSolve(dv);
            double mx = 0; for (int r = 0; r < nV; ++r) mx = std::max(mx, std::fabs(dv[r]));
            double sc = mx > 60.0 ? 60.0 / mx : 1.0;
            if (it < 3 && !damped) {
                double vo[MX]; for (int r = 0; r < nV; ++r) { vo[r] = v[r]; v[r] += sc * dv[r]; }
                for (int d = 0; d < nd; ++d) devs[d]->limitStep(&vo[devCtrl0[d]], &v[devCtrl0[d]]);
                continue;
            }
            // later iterations: backtracking line search on the residual
            double v0[MX]; for (int r = 0; r < nV; ++r) v0[r] = v[r];
            for (int bt = 0; bt < (damped ? 12 : 6); ++bt) {
                for (int r = 0; r < nV; ++r) v[r] = v0[r] + sc * dv[r];
                for (int d = 0; d < nd; ++d) devs[d]->limitStep(&v0[devCtrl0[d]], &v[devCtrl0[d]]);
                double err2 = residual(vE, v, i, Jl);
                if (err2 < err || err2 < tolEff) break;
                sc *= 0.5;
            }
        }
        if (!converged) {
            ++newtonFailures; luValid = false;
            int jo = 0;
            for (int d = 0; d < nd; ++d) { auto* dv = devs[d]; dv->eval(&v[devCtrl0[d]], &i[devCur0[d]], &Jl[jo]); jo += dv->nCur() * dv->nCtrl(); }
        }
        for (int r = 0; r < nV; ++r) vNL[r] = v[r];
        for (int r = 0; r < nI; ++r) iNL[r] = i[r];
        return it;
    }
};

} // namespace tov
