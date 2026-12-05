// FastMath.h — branch-light exp/log with ~1e-12 relative accuracy,
// used inside the tube models (the per-sample Newton solves are dominated by these).
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>

namespace tov {

inline double fexp(double x) {
    if (x > 700.0) x = 700.0;
    if (x < -700.0) return 0.0;
    const double L2E = 1.4426950408889634;
    double t = x * L2E;
    double k = std::floor(t + 0.5);
    double r = (t - k) * 0.6931471805599453;        // r in [-0.347, 0.347]
    // e^r, degree-11 Taylor/Horner (|err| < 2e-14 on the interval)
    double p = 1.0 + r * (1.0 + r * (1.0 / 2 + r * (1.0 / 6 + r * (1.0 / 24 + r * (1.0 / 120 + r * (1.0 / 720 +
               r * (1.0 / 5040 + r * (1.0 / 40320 + r * (1.0 / 362880 + r * (1.0 / 3628800 + r * (1.0 / 39916800)))))))))));
    int64_t ki = (int64_t)k;
    uint64_t bits = (uint64_t)(ki + 1023) << 52;
    double s; std::memcpy(&s, &bits, 8);
    return p * s;
}

inline double flog(double x) {
    if (x <= 0.0) return -745.0;
    uint64_t bits; std::memcpy(&bits, &x, 8);
    int e = (int)((bits >> 52) & 0x7FF) - 1023;
    bits = (bits & 0x000FFFFFFFFFFFFFull) | 0x3FF0000000000000ull;
    double m; std::memcpy(&m, &bits, 8);              // m in [1,2)
    if (m > 1.4142135623730951) { m *= 0.5; ++e; }    // m in [0.707, 1.414]
    double s = (m - 1.0) / (m + 1.0), s2 = s * s;
    double p = s * (2.0 + s2 * (2.0 / 3 + s2 * (2.0 / 5 + s2 * (2.0 / 7 + s2 * (2.0 / 9 + s2 * (2.0 / 11 + s2 * (2.0 / 13 + s2 * (2.0 / 15))))))));
    return p + e * 0.6931471805599453;
}

// softplus log(1+e^a) and logistic sigmoid sharing one exponential
inline void softplusSig(double a, double& sp, double& sg) {
    if (a > 34.0) { sp = a; sg = 1.0; return; }
    if (a < -34.0) { double e = fexp(a); sp = e; sg = e; return; }
    double e = fexp(a);
    double ope = 1.0 + e;
    sp = (e < 1e-8) ? e : flog(ope);
    sg = e / ope;
}

inline double fpow(double x, double y) { return x > 0 ? fexp(y * flog(x)) : 0.0; }

} // namespace tov
