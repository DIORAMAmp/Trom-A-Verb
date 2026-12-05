// TremAmp.h — component-level model of the Mesa/Boogie Dual Rectifier
// Trem-O-Verb head (RR-1E). JUCE-free; used by both plugins and the tests.
//
// Blocks (each a nonlinear nodal circuit; every tube's grid, plate and cathode are
// in the same block, so interelectrode capacitances — Miller effect — are solved
// exactly):
//
//  F: in ─ V1a ─ pads/gain pots ─ V2a ─ V2b ─ V3a ─ V3b(CF) ═╗ (exact port: S's input
//  S: tone stacks ─ masters ─ mixer(3M3) ─ V5b ─ trem LDR ───╝  admittance is a load in F)
//     (reverb send) V5a ─ tank ─ V1b ─> mixer                     [host rate]
//  [preamp plugin stops here: V6b grid]
//  PA: LTP PI (V6a/V6b) ─ .047/220K ─ 4×6L6|EL34 ─ OT (leakage, winding C, DCR,
//      saturating core) ─ speaker load ─ NFB, all solved simultaneously
#pragma once
#include "Circuit.h"
#include "Tubes.h"
#include "Parts.h"
#include <array>
#include <memory>

namespace tov {

struct AmpSettings {
    int channel = 0;            // 0 = Orange (Vintage), 1 = Red (Modern)
    int orangeMode = 0;         // 0 = Clean, 1 = Vintage High Gain
    int redMode = 1;            // 0 = Blues, 1 = Modern High Gain
    // per channel [0]=orange [1]=red, all 0..1 rotation
    double gain[2]{0.5, 0.7}, treble[2]{0.6, 0.6}, mid[2]{0.4, 0.4}, bass[2]{0.4, 0.35},
           presence[2]{0.5, 0.5}, reverb[2]{0.3, 0.2}, master[2]{0.5, 0.4};
    double tremDepth = 0.5, tremSpeed = 0.5;
    bool tremOrange = false, tremRed = false;
    bool spongy = false, siliconRect = false, el34 = false;
    double sag = 1.0;           // supply-impedance scale: 0 = stiff, 1 = stock, 2 = double
    int load = 1;               // 0 = resistive 8 Ω (tests), 1 = V30 4x12, 2 = V30 2x12, 3 = V30 1x12 (all closed back)
    int jack = 1;               // speaker jack: 0 = 4 Ω, 1 = 8 Ω, 2 = 16 Ω (the cabs are 8 Ω)
    int output = 0;             // 0 = Speaker, 1 = DI Out (the amp's slave jack), 2 = Preamp Out (no power amp)
    double diLevel = 0.5;       // DI Level: the SLAVE LEVEL 10K rheostat, 0..1
};

class TremAmp {
public:
    double fbSign;
    explicit TremAmp(bool preampOnly_, double fbSign_ = kFbSign) : fbSign(fbSign_), preampOnly(preampOnly_) { build(); }
    static constexpr double kFbSign = -1.0;
    bool debugStaticRails = false;
    // compute every internal node voltage each sample (tests / operating-point readout)
    void setDiagnostics(bool on) { diag = on; for (auto* c : all()) c->allOutputs = on; }

    // fsOS = rate the circuit runs at; os = oversampling factor (host rate = fsOS/os)
    void prepare(double fsOS_, int os_) {
        fsOS = fsOS_; os = std::max(1, os_);
        tank.prepare(fsOS / os);
        aaLP1.lp(5500.0, 0.6, fsOS); aaLP2.lp(5500.0, 0.6, fsOS);
        rvLP1.lp(6000.0, 0.6, fsOS); rvLP2.lp(6000.0, 0.6, fsOS);
        dcOut.setLP(6.0, fsOS);
        warmup();
    }

    // Switches take effect immediately (the LDRs provide the real cross-fade);
    // knob positions glide toward the new value (≈ 25 ms) to avoid zipper noise.
    void setSettings(const AmpSettings& s) { Tg = s; if (!initialised) S = s; }
    const AmpSettings& settings() const { return S; }

    // one oversampled sample, input in volts at the guitar input jack.
    // Returns volts: Preamp Out (or the preamp-only build) -> V6b grid signal; Speaker -> across the
    // speaker on the chosen jack; DI Out -> at the slave jack (into a 10K input).
    double process(double vin) {
        if (--ctrlCount <= 0) { controlTick(kCtrl / fsOS, false); ctrlCount = kCtrl; }
        if (--tremCount <= 0) { tremTick(kTrem / fsOS); tremCount = kTrem; }
        updateRails(1.0 / fsOS);
        return step(vin);
    }

    // diagnostics
    struct OpPoint { double v1p, v1k, v2ap, v2ak, v2bp, v2bk, v3ap, v3ak, v3bk, v5bp, v5bk, v5ap, v5ak, v1bp, v1bk,
                     v6ap, v6bp, v6k, vA, vB, vC, vD, vE, Iplate, Ig2, bias; };
    OpPoint opPoint() const;
    int newtonFailures() const;
    double lastPrimary() const { return PA.out(oN2); }
    // worst-case block-coupling error (nonlinear lag) relative to the port current scale
    double portCouplingError() const { return portErr / portRef; }
    // small-signal diagnostics for tests
    double v3aPlate() const { return F.out(oF_p3); }
    // test hook: drive the phase inverter directly with vin (preamp output ignored)
    bool powerAmpTest = false;
    void scaleOTLoss(double k) { PA.setR(rOT_ac1, 6.4e3 * k); PA.setR(rOT_ac2, 13.6e3 * k); }
    double v5bGridNode() const { return S_.out(oS_g6b); }

private:
    //------------------------------------------------------------------ build
    bool preampOnly;
    int outMode = 0;                       // the Output in force since the last warm-up
    bool pre() const { return preampOnly || outMode == 2; }   // power amp not computed
    AmpSettings S, Tg; bool initialised = false; bool diag = false;
    double fsOS = 192000; int os = 2;
    static constexpr int kCtrl = 32, kTrem = 16;
    int ctrlCount = 0, tremCount = 0;

    // LDRs (index = schematic LDR number)
    std::array<Ldr, 26> ldr;
    Tremolo555 trem;

    // --- block F: V1a, pads, gain pots, V2a, V2b, V3a, V3b (cathode follower) ---
    Circuit F; std::unique_ptr<Triode> tV1a, tV2a, tV2b, tV3a, tV3b; std::unique_ptr<LinearPort> portS;
    int uF_in, uF_E, uF_D, uF_C;
    int rF_3a, rF_3b, rF_13, rF_45, rF_l1, rF_l2, rF_l8, rF_l9, rF_rgU, rF_rgL, rF_ogU, rF_ogL;
    int oF_p1, oF_k1, oF_pa, oF_ka, oF_pb, oF_kb, oF_p3, oF_k3, oF_cf;
    // --- block S: tone stacks, masters, mixer, reverb return, V5b, trem --------
    Circuit S_; std::unique_ptr<Triode> tV5b; std::unique_ptr<GridDiode> dG5a, dG6b; std::unique_ptr<VarR> ldr21;
    int uS_kb, uS_C, uS_rev;
    int rS_l11, rS_l12, rS_rtU, rS_rtL, rS_rb, rS_rmU, rS_rmL, rS_otU, rS_otL, rS_ob, rS_omU, rS_omL;
    int rS_rmsU, rS_rmsL, rS_omsU, rS_omsL, rS_l20, rS_l19, rS_rpres, rS_l10, rS_l17, rS_l18, rS_l25;
    int rS_l6, rS_l7, rS_rrU, rS_rrL, rS_orU, rS_orL;
    int oS_g6b, oS_g5a, oS_p5, oS_k5;
    double portErr = 0, portRef = 1e-12;
    // --- reverb driver V5a, recovery V1b (host rate) ---------------------------
    Circuit RD; std::unique_ptr<Triode> tV5a; int uRD_g, uRD_B, oRD_t, oRD_p, oRD_k;
    Circuit RR; std::unique_ptr<Triode> tV1b; int uRR_g, uRR_E, oRR_p, oRR_k;
    SpringTank tank; Biquad aaLP1, aaLP2, rvLP1, rvLP2;
    double revAcc = 0, vRevHost = 250, revDC = 250; int tankPhase = 0;
    double revOffTime = 0.0; bool warming = false;
    static constexpr double kRevSleep = 8.0;      // s; the tank's longest spring: T60 3.2 s
    // --- PI + power stage + OT + load + NFB, solved simultaneously ---------------
    Circuit PA; std::unique_ptr<Triode> tV6a, tV6b; std::unique_ptr<GridDiode> dS1, dS2;
    std::unique_ptr<PushPull> pp; std::unique_ptr<SatCore> core;
    int uPI_g, uPI_C, uPI_F, rPI_fb, rPI_pres, oPI_s1, oPI_s2, oPI_T, oPI_K, oPI_pa, oPI_pb;
    int cP_in1, cP_in2, cP_gp1, cP_gp2, cP_shunt;                       // power-tube capacitances
    int rSp_Re, rSp_LeS, lSp_Le, lSp_L2, rSp_R2, rSp_Res, lSp_Lces, cSp_Ces; // speaker load
    int oN2, oP, rOT_ac1, rOT_ac2;
    double vPrim = 0;

    // state shared between blocks (one-sample lagged references)
    double kV5a = 4, kPI = 48, tLP = 30, vRev = 250;
    OnePole tFilt, dcOut;
    double Ig2tube = 0.002;
    // rails
    double vA = 460, vB = 455, vC = 422, vD = 406, vE = 380, vF = -51;
    double lastIload = 0.142;
    // Rear-panel switches (Power, Rectifier, Tubes) glide instead of jumping: the mains
    // factor, the rectifier resistance and the 6L6/EL34 blend move with a ~0.25 s time
    // constant, and the bias follows its supply's filter (0.3 s). A one-sample jump went
    // straight through the output tubes / preamp rails as a low-frequency pop.
    double mGlide = 1.0, reqGlide = 260.0, tubeGlide = 0.0;
    static constexpr double kGlideTau = 0.25, kBiasTau = 0.3;
    double mainsTarget() const { return S.spongy ? 0.87 : 1.0; }
    double reqTarget() const { return S.siliconRect ? 100.0 : 260.0; }   // winding + diodes | winding + 5U4
    double idleNow() const { return 0.142 + (0.165 - 0.142) * tubeGlide; }
    double biasTarget() const { return (-51.0 + (51.0 - 39.0) * tubeGlide) * mGlide; }
    void glideTick(double dt, bool instant);

    void build();
    void buildF(); void buildS(); void buildRev(); void buildPA();
    void applyLoadAndTubes();
    double tapOhms() const { return S.jack == 0 ? 4.0 : (S.jack == 2 ? 16.0 : 8.0); }
    void ledCurrents(std::array<double, 26>& I) const;
    void applyValues();
    void controlTick(double dt, bool instant);
    void tremTick(double dt);
    void railsStatic();
    void updateRails(double dt);
    double step(double vin);
    void warmup();
    std::vector<Circuit*> all();
    void setVar(Circuit& c, int id, double R) {
        double cur = c.getR(id);
        if (std::fabs(cur - R) > 2e-3 * cur) c.setR(id, R);
    }
};

//============================================================================
inline std::vector<Circuit*> TremAmp::all() { return {&F, &S_, &RD, &RR, &PA}; }

inline void TremAmp::build() {
    buildF(); buildS(); buildRev(); buildPA();
    S_.enablePort(uS_kb);
    for (auto* c : all()) c->finalize();
}

// ----------------------------------------------------- tube capacitances
// 12AX7 per section (RCA/GE data): grid–plate 1.7 pF, grid–cathode (input) 1.6 pF.
// Grid–plate gets +0.3 pF socket/wiring; every grid node gets 1 pF of wiring to
// chassis. Plate–cathode (0.3–0.5 pF) is omitted: its pole lies above 5 MHz.
constexpr double kCgp = 2.0e-12, kCgk = 1.6e-12, kCwire = 1.0e-12;
inline void addTriodeCaps(Circuit& c, int g, int p, int k, bool gridIsSource = false) {
    c.addC(g, p, kCgp);
    c.addC(g, k, kCgk);
    if (!gridIsSource) c.addC(g, 0, kCwire);
}

// ------------------------------------------- block F: V1a ... V3b (front end)
inline void TremAmp::buildF() {
    auto& c = F;
    int in = c.addNode(), nE = c.addNode(), nD = c.addNode(), nC = c.addNode();
    uF_in = c.addVsrc(in, 0); uF_E = c.addVsrc(nE, 0); uF_D = c.addVsrc(nD, 0); uF_C = c.addVsrc(nC, 0);
    // ---- V1a: 220K plate, 1K8 + (1µ + 47K||LDR3a) cathode
    int p1 = c.addNode(), k1 = c.addNode(), k1n = c.addNode();
    c.addR(nE, p1, 220e3);
    c.addR(k1, 0, 1.8e3); c.addC(k1, k1n, 1e-6); rF_3a = c.addR(k1n, 0, 47e3);
    // ---- V1a output pads and gain pots
    int X = c.addNode(), nA = c.addNode(), nB = c.addNode(), rT = c.addNode(), rW = c.addNode();
    int oT = c.addNode(), oW = c.addNode(), n13 = c.addNode(), g2a = c.addNode();
    c.addC(p1, X, 0.02e-6); c.addR(X, 0, 2.2e6);
    // SCHEMATIC: two series networks from the .02 coupling node: (.002 || 680K)
    // and (120p || 2M2); LDR4 (orange HG) / LDR5 (red ch.) parallel the first onto the second.
    c.addC(X, nA, 0.002e-6); c.addR(X, nA, 680e3);
    c.addC(X, nB, 120e-12);  c.addR(X, nB, 2.2e6);
    rF_45 = c.addR(nA, nB, 2e7);
    rF_l1 = c.addR(nB, rT, 2e7); rF_l2 = c.addR(nB, oT, 2e7);
    rF_rgU = c.addR(rT, rW, 125e3); rF_rgL = c.addR(rW, 0, 125e3); c.addC(rT, rW, 0.001e-6);   // red gain 250KA + .001 bright
    rF_ogU = c.addR(oT, oW, 125e3); rF_ogL = c.addR(oW, 0, 125e3);
    c.addC(oT, oW, 0.001e-6 + 680e-12);                                                        // SCHEMATIC: .001 and 680p both drawn across orange gain
    rF_l8 = c.addR(rW, n13, 2e7); rF_l9 = c.addR(oW, n13, 2e7);
    c.addR(n13, g2a, 470e3); c.addC(g2a, 0, 20e-12);                                          // 470K stopper + 20 pF (schematic)
    // ---- V2a: 100K plate, 1K8 + (1µ + 47K||LDR3b)
    int pa = c.addNode(), ka = c.addNode(), kan = c.addNode(), xa = c.addNode(), g2b = c.addNode();
    c.addR(nD, pa, 100e3);
    c.addR(ka, 0, 1.8e3); c.addC(ka, kan, 1e-6); rF_3b = c.addR(kan, 0, 47e3);
    c.addC(pa, xa, 0.02e-6); c.addR(xa, g2b, 470e3); c.addR(g2b, 0, 1e6);
    // ---- V2b: 100K || .001 plate, 39K unbypassed cathode
    int pb = c.addNode(), kb = c.addNode(), xb = c.addNode(), g3a = c.addNode();
    c.addR(nD, pb, 100e3); c.addC(nD, pb, 0.001e-6);
    c.addR(kb, 0, 39e3);
    c.addC(pb, xb, 0.02e-6); c.addR(xb, 0, 330e3); c.addR(xb, g3a, 220e3);
    // ---- V3a: 220K plate, 1K8 + (1µ + 47K||LDR13); V3b cathode follower, 100K
    int p3 = c.addNode(), k3 = c.addNode(), k3n = c.addNode(), cf = c.addNode();
    c.addR(nC, p3, 220e3);
    c.addR(k3, 0, 1.8e3); c.addC(k3, k3n, 1e-6); rF_13 = c.addR(k3n, 0, 47e3);
    c.addR(cf, 0, 100e3);
    // ---- interelectrode capacitances. V1a's grid is the (ideal) input, so its
    // capacitances only load nodes at > 1 MHz; V3b's grid–cathode C is bootstrapped
    // by the follower and its grid–plate C sits on V3a's plate (pole > 1 MHz):
    // those four are omitted to save CPU.
    addTriodeCaps(c, g2a, pa, ka);
    addTriodeCaps(c, g2b, pb, kb);
    addTriodeCaps(c, g3a, p3, k3);
    // ---- tubes (grid conduction included in every stage driven from a network)
    tV1a = std::make_unique<Triode>(p1, in, k1, false); c.addDevice(tV1a.get());
    tV2a = std::make_unique<Triode>(pa, g2a, ka, true);  c.addDevice(tV2a.get());
    tV2b = std::make_unique<Triode>(pb, g2b, kb, true);  c.addDevice(tV2b.get());
    tV3a = std::make_unique<Triode>(p3, g3a, k3, true);  c.addDevice(tV3a.get());
    tV3b = std::make_unique<Triode>(nC, p3, cf, true);   c.addDevice(tV3b.get());   // CF, grid conduction into V3a plate
    // ---- block S (tone stacks etc.) as an exact linear load on the CF cathode
    portS = std::make_unique<LinearPort>(cf); c.addDevice(portS.get());
    oF_p1 = c.addOutput(p1, false); oF_k1 = c.addOutput(k1, false); oF_pa = c.addOutput(pa, false); oF_ka = c.addOutput(ka, false);
    oF_pb = c.addOutput(pb, false); oF_kb = c.addOutput(kb, false); oF_p3 = c.addOutput(p3, false); oF_k3 = c.addOutput(k3, false);
    oF_cf = c.addOutput(cf);
}

// ---------------- block S: tone stacks, masters, mixer, V5b, tremolo network
inline void TremAmp::buildS() {
    auto& c = S_;
    int kb = c.addNode(), nC = c.addNode();
    uS_kb = c.addVsrc(kb, 0); uS_C = c.addVsrc(nC, 0);
    // ---- RED stack: 680p / 250K treble / 47K slope / .02 / .02 / 1M bass / 25K mid
    int ri = c.addNode(), rt = c.addNode(), rw = c.addNode(), rN = c.addNode(), rT = c.addNode(), rM = c.addNode(), rMw = c.addNode();
    rS_l11 = c.addR(kb, ri, 2e7);
    c.addC(ri, rt, 680e-12); c.addR(ri, rN, 47e3);
    rS_rtU = c.addR(rt, rw, 125e3); rS_rtL = c.addR(rw, rT, 125e3);
    c.addC(rN, rT, 0.02e-6);
    rS_rb = c.addR(rT, rM, 200e3);
    rS_rmU = c.addR(rM, rMw, 12.5e3); rS_rmL = c.addR(rMw, 0, 12.5e3);
    c.addC(rN, rMw, 0.02e-6);                       // SCHEMATIC: mid cap returns to the mid wiper
    // red master 1M, 82K bypass (LDR20), 22K/.003 presence leg
    int rmw = c.addNode(), rp1 = c.addNode(), rp2 = c.addNode();
    rS_rmsU = c.addR(rw, rmw, 500e3); rS_rmsL = c.addR(rmw, 0, 500e3);
    rS_l20 = c.addR(rmw, rw, 2e7);                  // LDR20 + 82K in series
    c.addR(rw, rp1, 22e3); c.addC(rp1, rp2, 0.003e-6);
    rS_rpres = c.addR(rp2, 0, 50e3);                // relay: Modern -> red presence rheostat, Blues -> ground
    // ---- ORANGE stack: 500p treble cap
    int oi = c.addNode(), ot = c.addNode(), ow = c.addNode(), oN = c.addNode(), oT = c.addNode(), oM = c.addNode(), oMw = c.addNode();
    rS_l12 = c.addR(kb, oi, 2e7);
    c.addC(oi, ot, 500e-12); c.addR(oi, oN, 47e3);
    rS_otU = c.addR(ot, ow, 125e3); rS_otL = c.addR(ow, oT, 125e3);
    c.addC(oN, oT, 0.02e-6);
    rS_ob = c.addR(oT, oM, 200e3);
    rS_omU = c.addR(oM, oMw, 12.5e3); rS_omL = c.addR(oMw, 0, 12.5e3);
    c.addC(oN, oMw, 0.02e-6);
    int omw = c.addNode(), op1 = c.addNode(), op2 = c.addNode();
    rS_omsU = c.addR(ow, omw, 500e3); rS_omsL = c.addR(omw, 0, 500e3);
    rS_l19 = c.addR(omw, ow, 2e7);                  // LDR19 + 82K
    c.addR(ow, op1, 22e3); c.addC(op1, op2, 0.003e-6);
    rS_l10 = c.addR(op2, 0, 2e7);                   // LDR10 + 10K
    // ---- master bus, reverb send, dry mixer into V5b grid
    int mb = c.addNode(), sendG = c.addNode(), s2 = c.addNode(), g5 = c.addNode(), d2 = c.addNode();
    rS_l17 = c.addR(rmw, mb, 2e7); rS_l18 = c.addR(omw, mb, 2e7);
    c.addR(mb, sendG, 1e6); c.addR(mb, s2, 470e3); c.addC(s2, sendG, 250e-12);
    // V5a runs at the host rate in its own block, so its input capacitance stays a
    // fixed estimate (Cgk + Cgp·(1+gain), gain ≈ 30): affects only the reverb send.
    c.addR(sendG, 0, 220e3); c.addC(sendG, 0, 60e-12);
    c.addR(mb, g5, 3.3e6); rS_l25 = c.addR(mb, d2, 2e7); c.addC(d2, g5, 20e-12);
    c.addR(g5, 0, 100e3);                                         // REV OUT 100K
    // ---- reverb return from V1b (Thevenin: open-circuit plate, 100K||rp)
    int rv = c.addNode(), rv1 = c.addNode(), rv2 = c.addNode();
    uS_rev = c.addVsrc(rv, 0);
    c.addR(rv, rv1, 40e3); c.addC(rv1, rv2, 0.005e-6);
    c.addR(rv2, 0, 10e6); c.addC(rv2, 0, 0.002e-6);
    int rrw = c.addNode(), rrt = c.addNode(), orw = c.addNode(), ort = c.addNode();
    rS_l6 = c.addR(rv2, rrw, 2e7);
    rS_rrL = c.addR(rrw, 0, 50e3); rS_rrU = c.addR(rrw, rrt, 50e3); c.addR(rrt, g5, 220e3);
    rS_l7 = c.addR(rv2, orw, 2e7);
    rS_orL = c.addR(orw, 0, 50e3); rS_orU = c.addR(orw, ort, 50e3); c.addR(ort, g5, 120e3);
    // ---- V5b mixer: 120K plate, 2K2 || 15µF cathode
    int p5 = c.addNode(), k5 = c.addNode();
    c.addR(nC, p5, 120e3); c.addR(k5, 0, 2.2e3); c.addC(k5, 0, 15e-6);
    addTriodeCaps(c, g5, p5, k5);
    // ---- loop-bypass relay node, .02 to V6b grid, tremolo LDR21 + .1µF shunt
    int a = c.addNode(), g6 = c.addNode(), n = c.addNode();
    c.addC(p5, a, 0.047e-6); c.addR(a, 0, 1e6);           // V4b grid leak keeps the relay node's DC defined
    // V6b (phase inverter) input capacitance: fixed estimate. In the full amp V6b sits
    // in block PA; its Miller pole (≈ 80 kHz here) is far above audio.
    c.addC(a, g6, 0.02e-6); c.addR(g6, 0, 1e6); c.addC(g6, 0, 45e-12);
    c.addC(n, 0, 0.1e-6);
    tV5b = std::make_unique<Triode>(p5, g5, k5, true); c.addDevice(tV5b.get());
    ldr21 = std::make_unique<VarR>(g6, n); c.addDevice(ldr21.get());
    dG5a = std::make_unique<GridDiode>(sendG); c.addDevice(dG5a.get());
    dG6b = std::make_unique<GridDiode>(g6); c.addDevice(dG6b.get());
    oS_g6b = c.addOutput(g6); oS_g5a = c.addOutput(sendG); oS_p5 = c.addOutput(p5, false); oS_k5 = c.addOutput(k5, false);
}

// ------------------------------------------------- reverb drive & recovery
inline void TremAmp::buildRev() {
    {   auto& c = RD;
        int g = c.addNode(), nB = c.addNode(), t = c.addNode(), p = c.addNode(), k = c.addNode();
        uRD_g = c.addVsrc(g, 0); uRD_B = c.addVsrc(nB, 0);
        c.addR(nB, t, 15e3);                    // SCHEMATIC: dropping resistor (gives 425 V plate at 1.8 mA)
        c.addL(t, p, 5.0); c.addR(t, p, 22e3);  // drive transformer primary: Lp || reflected tank load
        c.addR(k, 0, 2.2e3); c.addC(k, 0, 3.3e-6); c.addC(p, k, 0.001e-6);
        tV5a = std::make_unique<Triode>(p, g, k, false); c.addDevice(tV5a.get());
        oRD_t = c.addOutput(t); oRD_p = c.addOutput(p); oRD_k = c.addOutput(k);
    }
    {   auto& c = RR;
        int g = c.addNode(), nE = c.addNode(), p = c.addNode(), k = c.addNode();
        uRR_g = c.addVsrc(g, 0); uRR_E = c.addVsrc(nE, 0);
        c.addR(nE, p, 100e3); c.addR(k, 0, 1.5e3); c.addC(p, 0, 30e-12);
        tV1b = std::make_unique<Triode>(p, g, k, false); c.addDevice(tV1b.get());
        oRR_p = c.addOutput(p); oRR_k = c.addOutput(k);
    }
}

// ------------------------------------------------------- speaker loads
// Impedance seen at the 8 Ω tap. Electrical analogue of a closed-box speaker:
//   Re ─ Le ─ (L2 || R2) ─ (Res || Lces || Ces)
// Driver: Celestion Vintage 30. Celestion publishes fs = 75 Hz and Re = 7.3 Ω (8 Ω)
// / 12.9 Ω (16 Ω) but no Thiele–Small set, so Bl, Mms and Sd come from a
// measured V30-type driver (WGS Retro 30: Bl 13.88 T·m @ Re 6.9 Ω, Mms 27.7 g,
// Sd 532 cm²), with Bl scaled to the V30's Re and Cms set so fs = 75 Hz.
// Box: internal volume from the cabinets' outside dimensions minus 18 mm walls,
// recessed baffle, speakers and bracing, +10 % for panel flex/leakage; baffle
// air-load mass added to Mms. Mechanical Q in the box: 3.5 (typical paper-cone
// guitar speaker). Voice coil: lossy-inductance (LR-2) model, ≈10 Ω @ 1 kHz,
// ≈25 Ω @ 5 kHz for the 8 Ω driver.
struct SpeakerLoad { double Re, Le, L2, R2, Res, Lces, Ces; };
inline SpeakerLoad makeV30Cab(double litresPerDriver, double addedMass_g, double scale) {
    const double rho_c2 = 1.42e5;                   // ρc² of air [Pa]
    const double Sd = 0.0532, Bl2 = 13.88 * 13.88 * (7.3 / 6.9), Mms0 = 0.0277, fs = 75.0, Qmc = 3.5;
    const double Cms = 1.0 / (std::pow(2 * kPi * fs, 2) * Mms0);
    const double Mms = Mms0 + addedMass_g * 1e-3;
    const double Cab = litresPerDriver * 1e-3 / (rho_c2 * Sd * Sd);
    const double Cmt = Cms * Cab / (Cms + Cab);
    const double wc = 1.0 / std::sqrt(Mms * Cmt);
    const double Rms = wc * Mms / Qmc;
    SpeakerLoad L;                                   // 8 Ω-driver values, then impedance-scaled
    L.Re = 7.3 * scale; L.Le = 0.25e-3 * scale; L.L2 = 0.70e-3 * scale; L.R2 = 18.0 * scale;
    L.Res = Bl2 / Rms * scale; L.Lces = Cmt * Bl2 * scale; L.Ces = Mms / Bl2 / scale;
    return L;
}
// Mesa Rectifier Standard 4x12 (30" x 29" x 14.25"): four 8 Ω V30s series-parallel
// = 8 Ω, ≈ 37.8 L per driver.  Mesa 2x12 Horizontal (76.5 x 44.5 x 36 cm): two
// 16 Ω V30s in parallel = 8 Ω (Re 6.45 Ω), ≈ 45 L per driver.
// Mesa 1x12 Rectifier 23" (16.375" x 22.5" x 14.25", closed back): one 8 Ω V30,
// ≈ 61.7 L; single driver, so only its own baffle air load (no mutual coupling).
inline SpeakerLoad v30_4x12() { return makeV30Cab(37.8, 5.0, 1.0); }
inline SpeakerLoad v30_2x12() { return makeV30Cab(45.0, 3.0, 12.9 / 7.3 / 2.0); }
inline SpeakerLoad v30_1x12() { return makeV30Cab(61.7, 2.0, 1.0); }

// ---------------------------------------------- output tube capacitances
struct PowerTubeCaps { double cin, cgp, cout; };      // per tube, data sheet
inline PowerTubeCaps caps6L6GC() { return {10.0e-12, 0.6e-12, 6.5e-12}; }
inline PowerTubeCaps capsEL34()  { return {15.2e-12, 1.1e-12, 8.4e-12}; }

// ------------------------------------------------- output transformer (a-a)
// No published data for Mesa's 4×6L6 OT; values typical of 100 W push-pull guitar
// transformers, chosen so the HF corner into the rated load lands at ≈ 25 kHz:
constexpr double kOT_Rp  = 80.0;        // primary DCR, a-a
constexpr double kOT_Rs  = 0.15 * 250;  // secondary DCR (0.15 Ω) referred
constexpr double kOT_Ll1 = 6.0e-3;      // primary-side leakage
constexpr double kOT_Ll2 = 6.0e-3;      // secondary-side leakage, referred
constexpr double kOT_Cp  = 500e-12;     // primary self + primary-to-secondary (interwinding) capacitance, a-a
constexpr double kOT_Cs  = 10e-12;      // secondary self-capacitance (≈ 2.5 nF at the 8 Ω winding), referred
constexpr double kOT_Rc  = 60e3;        // core loss
// Winding AC (eddy/proximity) loss: R in parallel with each leakage half,
// R = (ωL)²/Rac at 60 kHz with Rac/Rdc ≈ 10 (multi-layer windings).
constexpr double kOT_Rac1 = 6.4e3;      // primary half
constexpr double kOT_Rac2 = 13.6e3;     // secondary half (referred)

// ------------------------- LTP PI + push-pull + OT + load + NFB (one circuit)
// Power section referred to the full primary (Raa = 2 kΩ, 8 Ω tap -> n² = 250).
inline void TremAmp::buildPA() {
    auto& c = PA;
    int gB = c.addNode(), nC = c.addNode(), nF = c.addNode(), nFB = c.addNode();
    int T = c.addNode(), K = c.addNode(), M = c.addNode(), gA = c.addNode(), pA = c.addNode(), pB = c.addNode();
    int cA = c.addNode(), cB = c.addNode(), s1 = c.addNode(), s2 = c.addNode(), fx = c.addNode(), pr = c.addNode();
    uPI_g = c.addVsrc(gB, 0); uPI_C = c.addVsrc(nC, 0); uPI_F = c.addVsrc(nF, 0);
    c.addR(gA, T, 1e6); c.addC(gA, M, 0.1e-6);
    c.addR(K, T, 470.0); c.addR(T, M, 10e3); c.addR(M, 0, 4.7e3);
    c.addR(nC, pB, 82e3); c.addC(nC, pB, 120e-12);
    c.addR(nC, pA, 100e3); c.addC(nC, pA, 120e-12);       // SCHEMATIC: drawn "90K"; 100K used
    c.addC(pA, pB, 75e-12);
    // V6b grid is driven from block S (its input C is accounted for there);
    // V6a's grid is AC-grounded through .1 µF to the tail.
    addTriodeCaps(c, gB, pB, K, true);
    addTriodeCaps(c, gA, pA, K);
    // coupling + 1K5 grid stoppers (two tubes per side in parallel -> 750 Ω)
    c.addC(pB, cB, 0.047e-6); c.addR(cB, nF, 220e3); c.addR(cB, s1, 750.0);
    c.addC(pA, cA, 0.047e-6); c.addR(cA, nF, 220e3); c.addR(cA, s2, 750.0);
    // NFB: 8 Ω tap (as drawn; v0.11 and older took the 16 Ω tap) -> .1 -> 47K / 47K(LDR24) -> LDR22|LDR23 -> tail node M
    c.addC(nFB, fx, 0.1e-6); rPI_fb = c.addR(fx, M, 2e7);
    // power-amp presence: .1 from M to the presence rheostat
    c.addC(M, pr, 0.1e-6); rPI_pres = c.addR(pr, 0, 25e3);
    tV6b = std::make_unique<Triode>(pB, gB, K, false); c.addDevice(tV6b.get());
    tV6a = std::make_unique<Triode>(pA, gA, K, false); c.addDevice(tV6a.get());
    dS1 = std::make_unique<GridDiode>(s1); dS2 = std::make_unique<GridDiode>(s2);
    for (auto* d : {dS1.get(), dS2.get()}) { d->law = GridLaw{2.0e-3, 0.3, 0.1}; d->mult = 2.0; c.addDevice(d); }
    // ---- output tubes: input (g1–k), g1–plate and plate capacitances, 2 tubes per side
    int P = c.addNode(), p1 = c.addNode(), p2 = c.addNode();
    c.addVCVS(p1, 0, P, 0, -0.5);            // side-1 plate swing  = -V(P)/2
    c.addVCVS(p2, 0, P, 0, +0.5);            // side-2 plate swing  = +V(P)/2
    auto tc = caps6L6GC();
    cP_in1 = c.addC(s1, 0, 2 * tc.cin + 5e-12);  cP_in2 = c.addC(s2, 0, 2 * tc.cin + 5e-12);   // +5 pF socket/wiring
    cP_gp1 = c.addC(s1, p1, 2 * tc.cgp);         cP_gp2 = c.addC(s2, p2, 2 * tc.cgp);
    // ---- output transformer
    int P1 = c.addNode(), Mg = c.addNode(), S1 = c.addNode(), N2 = c.addNode();
    cP_shunt = c.addC(P, 0, kOT_Cp + tc.cout);    // + tube plate C (2 per side, sides in series)
    c.addR(P, P1, kOT_Rp);
    c.addL(P1, Mg, kOT_Ll1); rOT_ac1 = c.addR(P1, Mg, kOT_Rac1);
    pp = std::make_unique<PushPull>(P, s1, s2); c.addDevice(pp.get());
    core = std::make_unique<SatCore>(Mg); c.addDevice(core.get());
    c.addR(Mg, 0, kOT_Rc);
    c.addL(Mg, S1, kOT_Ll2); rOT_ac2 = c.addR(Mg, S1, kOT_Rac2); c.addR(S1, N2, kOT_Rs);
    c.addC(N2, 0, kOT_Cs);
    // ---- speaker load (values set in applyLoadAndTubes)
    const double n2 = 2000.0 / 8.0;
    auto sp = v30_4x12();
    int a1 = c.addNode(), a2 = c.addNode(), a3 = c.addNode();
    rSp_Re = c.addR(N2, a1, sp.Re * n2);
    lSp_Le = c.addL(a1, a2, sp.Le * n2);  rSp_LeS = c.addR(a1, a2, 1e9);
    lSp_L2 = c.addL(a2, a3, sp.L2 * n2);  rSp_R2 = c.addR(a2, a3, sp.R2 * n2);
    rSp_Res = c.addR(a3, 0, sp.Res * n2); lSp_Lces = c.addL(a3, 0, sp.Lces * n2); cSp_Ces = c.addC(a3, 0, sp.Ces / n2);
    // feedback winding = the 8 Ω tap (schematic: FB wire on the 8 Ω tap, crossing the 16 Ω line)
    // = V(N2)/n, whichever jack the speaker is on
    c.addVCVS(nFB, 0, N2, 0, fbSign / std::sqrt(n2));
    oPI_s1 = c.addOutput(s1, false); oPI_s2 = c.addOutput(s2, false); oPI_T = c.addOutput(T); oPI_K = c.addOutput(K);
    oPI_pa = c.addOutput(pA, false); oPI_pb = c.addOutput(pB, false);
    oN2 = c.addOutput(N2); oP = c.addOutput(P);
}

inline void TremAmp::applyLoadAndTubes() {
    const double n2 = 2000.0 / tapOhms();      // speaker load referred to the full primary via its jack's tap
    auto tc = S.el34 ? capsEL34() : caps6L6GC();
    PA.setC(cP_in1, 2 * tc.cin + 5e-12); PA.setC(cP_in2, 2 * tc.cin + 5e-12);
    PA.setC(cP_gp1, 2 * tc.cgp);         PA.setC(cP_gp2, 2 * tc.cgp);
    PA.setC(cP_shunt, kOT_Cp + tc.cout);
    if (S.load == 0) {                     // resistive 8 Ω: short the reactive parts
        setVar(PA, rSp_Re, 8.0 * n2); setVar(PA, rSp_LeS, 1e-3); setVar(PA, rSp_R2, 1e-3); setVar(PA, rSp_Res, 1e-3);
        return;
    }
    auto sp = S.load == 3 ? v30_1x12() : (S.load == 2 ? v30_2x12() : v30_4x12());
    setVar(PA, rSp_Re, sp.Re * n2); setVar(PA, rSp_LeS, 1e9);
    PA.setL(lSp_Le, sp.Le * n2); PA.setL(lSp_L2, sp.L2 * n2); setVar(PA, rSp_R2, sp.R2 * n2);
    setVar(PA, rSp_Res, sp.Res * n2); PA.setL(lSp_Lces, sp.Lces * n2); PA.setC(cSp_Ces, sp.Ces / n2);
}

//============================================================================
// LED drive per LDR for the present front/back-panel settings
inline void TremAmp::ledCurrents(std::array<double, 26>& I) const {
    I.fill(0.0);
    const double on = 8.0;   // mA
    const bool red = S.channel == 1;
    const bool clean = !red && S.orangeMode == 0;
    const bool vhg = !red && S.orangeMode == 1;
    const bool blues = red && S.redMode == 0;
    const bool modern = red && S.redMode == 1;
    auto L = [&](int n) { I[n] = on; };
    if (red) { L(1); L(5); L(6); L(8); L(11); L(17); }
    else     { L(2); L(7); L(9); L(12); L(18); L(10); L(22); }   // orange bus incl. vintage voicing (10, 22)
    if (vhg || modern) { L(3); L(4); L(13); }
    if (clean) { L(19); L(25); L(23); L(24); }
    if (blues) { L(20); L(23); L(24); }
}

inline double par(double a, double b) { return a * b / (a + b); }

inline void TremAmp::applyValues() {
    auto R = [&](int n) { return ldr[n].R(); };
    const bool red = S.channel == 1;
    const bool blues = red && S.redMode == 0;
    double up, lo;
    // block F
    setVar(F, rF_3a, par(47e3, R(3)));
    setVar(F, rF_3b, par(47e3, R(3)));
    setVar(F, rF_13, par(47e3, R(13)));
    setVar(F, rF_45, par(R(4), R(5)));
    setVar(F, rF_l1, R(1)); setVar(F, rF_l2, R(2)); setVar(F, rF_l8, R(8)); setVar(F, rF_l9, R(9));
    potSplit(250e3, taperAudio(S.gain[1]), up, lo); setVar(F, rF_rgU, up); setVar(F, rF_rgL, lo);
    potSplit(250e3, taperAudio(S.gain[0]), up, lo); setVar(F, rF_ogU, up); setVar(F, rF_ogL, lo);
    // block S
    setVar(S_, rS_l11, R(11)); setVar(S_, rS_l12, R(12));
    potSplit(250e3, taperAudio(S.treble[1]), up, lo); setVar(S_, rS_rtU, up); setVar(S_, rS_rtL, lo);
    potSplit(250e3, taperAudio(S.treble[0]), up, lo); setVar(S_, rS_otU, up); setVar(S_, rS_otL, lo);
    setVar(S_, rS_rb, std::max(1e6 * taperAudio(S.bass[1]), 20.0));
    setVar(S_, rS_ob, std::max(1e6 * taperAudio(S.bass[0]), 20.0));
    potSplit(25e3, taperLin(S.mid[1]), up, lo); setVar(S_, rS_rmU, up); setVar(S_, rS_rmL, lo);
    potSplit(25e3, taperLin(S.mid[0]), up, lo); setVar(S_, rS_omU, up); setVar(S_, rS_omL, lo);
    potSplit(1e6, taperAudio(S.master[1]), up, lo); setVar(S_, rS_rmsU, up); setVar(S_, rS_rmsL, lo);
    potSplit(1e6, taperAudio(S.master[0]), up, lo); setVar(S_, rS_omsU, up); setVar(S_, rS_omsL, lo);
    setVar(S_, rS_l20, R(20) + 82e3); setVar(S_, rS_l19, R(19) + 82e3);
    setVar(S_, rS_l10, R(10) + 10e3);
    // RY-PRSNC: de-energised -> red pre-amp presence rheostat (Modern), energised (Blues) -> ground
    double redPreP = 100e3 * taperAudio(S.presence[1]) + 50.0;
    setVar(S_, rS_rpres, blues ? 50.0 : redPreP);
    setVar(S_, rS_l17, R(17)); setVar(S_, rS_l18, R(18)); setVar(S_, rS_l25, R(25));
    setVar(S_, rS_l6, R(6)); setVar(S_, rS_l7, R(7));
    potSplit(100e3, taperLin(S.reverb[1]), up, lo); setVar(S_, rS_rrU, up); setVar(S_, rS_rrL, lo);
    potSplit(100e3, taperLin(S.reverb[0]), up, lo); setVar(S_, rS_orU, up); setVar(S_, rS_orL, lo);
    // PI: NFB network and power-amp presence
    double fb = par(R(22), R(23)) + par(47e3, 47e3 + R(24));
    setVar(PA, rPI_fb, fb);
    double pres = blues ? 100e3 * taperAudio(1.0 - S.presence[1]) + 100.0      // red 100KA
                        : 25e3 * (1.0 - S.presence[0]) + 100.0;                   // orange 25KL
    setVar(PA, rPI_pres, pres);
    applyLoadAndTubes();
}

inline void TremAmp::controlTick(double dt, bool instant) {
    {   // settings: discrete immediately, continuous smoothed
        const double k = instant ? 1.0 : 1.0 - std::exp(-dt / 0.025);
        auto sm = [&](double& c, double t) { c += (t - c) * k; };
        for (int c = 0; c < 2; ++c) {
            sm(S.gain[c], Tg.gain[c]); sm(S.treble[c], Tg.treble[c]); sm(S.mid[c], Tg.mid[c]); sm(S.bass[c], Tg.bass[c]);
            sm(S.presence[c], Tg.presence[c]); sm(S.reverb[c], Tg.reverb[c]); sm(S.master[c], Tg.master[c]);
        }
        sm(S.tremDepth, Tg.tremDepth); sm(S.tremSpeed, Tg.tremSpeed); sm(S.sag, Tg.sag);
        S.channel = Tg.channel; S.orangeMode = Tg.orangeMode; S.redMode = Tg.redMode;
        S.tremOrange = Tg.tremOrange; S.tremRed = Tg.tremRed; S.spongy = Tg.spongy;
        S.siliconRect = Tg.siliconRect; S.el34 = Tg.el34; S.load = Tg.load; S.jack = Tg.jack;
        S.output = Tg.output; sm(S.diLevel, Tg.diLevel);
    }
    std::array<double, 26> I; ledCurrents(I);
    for (int n = 1; n < 26; ++n) { if (n == 21) continue; if (instant) ldr[n].setInstant(I[n]); else ldr[n].step(I[n], dt); }
    glideTick(dt, instant);
    applyValues();
    // tubes: 6L6GC <-> EL34 blended over the glide (kg1 in log, the rest linear)
    {
        const auto a = k6L6GC(), b = kEL34(); const double e = tubeGlide;
        auto L = [e](double x, double y) { return x + (y - x) * e; };
        PentodeParams P { L(a.mu, b.mu), L(a.ex, b.ex), std::exp(L(std::log(a.kg1), std::log(b.kg1))), L(a.kg2, b.kg2),
                          L(a.kp, b.kp), L(a.kvb, b.kvb), L(a.vEarly, b.vEarly) };
        pp->tube.P = P;
    }
}

inline void TremAmp::glideTick(double dt, bool instant) {
    const double k = instant ? 1.0 : 1.0 - std::exp(-dt / kGlideTau);
    mGlide += (mainsTarget() - mGlide) * k;
    reqGlide += (reqTarget() - reqGlide) * k;
    tubeGlide += ((S.el34 ? 1.0 : 0.0) - tubeGlide) * k;
    if (instant) vF = biasTarget();
}

inline void TremAmp::tremTick(double dt) {
    trem.running = (S.channel == 0 && S.tremOrange) || (S.channel == 1 && S.tremRed);
    trem.depth = S.tremDepth; trem.speed = S.tremSpeed;
    trem.step(dt);
    ldr21->g = 1.0 / trem.R();                 // continuous: no matrix rebuild
}

//============================================================================
// Power supply. Average-value rectifier model: reservoir 110 µF charged from
// the transformer peak through the rectifier/winding resistance.
inline void TremAmp::railsStatic() {
    const double Vpk = 497.0 * mGlide;
    vA = Vpk - idleNow() * reqGlide;
    vB = vA - 0.020 * 250.0;
    vC = vB - 0.012 * 2700.0;
    vD = vC - 0.00073 * 22e3; vE = vD - 0.0017 * 15e3;
    vF = biasTarget();
}

inline void TremAmp::updateRails(double dt) {
    const double m = mGlide;
    vF += (biasTarget() - vF) * (1.0 - std::exp(-dt / kBiasTau));        // bias supply filter
    if (debugStaticRails) { railsStatic(); return; }
    if (pre())
    {   // no power stage in this plugin: the supply carries the amp's idle load (the rails
        // keep the drawing's values, no signal sag), with its real filter time constants
        const double Req = reqGlide, Iidle = idleNow();
        vA += dt / 110e-6 * (std::max(0.0, 497.0 * m - vA) / Req - Iidle);
        vB += (vA - 0.020 * 250.0 - vB) * (1.0 - std::exp(-dt / 0.005));
        vC += (vB - 0.012 * 2700.0 - vC) * (1.0 - std::exp(-dt / (2700.0 * 30e-6)));
        vD += (vC - 0.00073 * 22e3 - vD) * (1.0 - std::exp(-dt / (22e3 * 30e-6)));
        vE += (vD - 0.0017 * 15e3 - vE) * (1.0 - std::exp(-dt / (15e3 * 30e-6)));
        return;
    }
    // Sag control scales the supply source impedance (rectifier + windings, choke).
    // The source voltage is re-referenced so the idle rails stay at the schematic
    // values for every setting: only the dynamic drop under load changes.
    const double k = std::clamp(S.sag, 0.0, 2.0);
    const double Req0 = reqGlide;
    const double Req = std::max(Req0 * k, 2.0);
    const double Iidle = idleNow();
    const double Vpk = 497.0 * m + Iidle * (Req - Req0);
    const double Cres = 110e-6;
    double Iin = std::max(0.0, Vpk - vA) / Req;
    vA += dt / Cres * (Iin - lastIload);
    // B: after the choke (screens + preamp draw)
    double vBt = vA - 250.0 * (k * (4.0 * Ig2tube + 0.012) + (1.0 - k) * 0.020);
    vB += (vBt - vB) * (1.0 - std::exp(-dt / 0.005));
    // RC decoupling chain, 30 µF per node (PSU page): B -2.7K- C -22K- D -15K- E
    const double IC = 0.0120, IE = 0.0017;                       // static branch currents (D draws 0.73 mA)
    vC += (vB - IC * 2700.0 - vC) * (1.0 - std::exp(-dt / (2700.0 * 30e-6)));
    vD += (vC - 0.00073 * 22e3 - vD) * (1.0 - std::exp(-dt / (22e3 * 30e-6)));
    vE += (vD - IE * 15e3 - vE) * (1.0 - std::exp(-dt / (15e3 * 30e-6)));
}

//============================================================================
inline double TremAmp::step(double vin) {
    // ---- block S's input law (exact linear part + previous-sample nonlinear part)
    dG5a->vref = kV5a;
    dG6b->enabled = !pre();
    dG6b->vref = kPI - tLP;
    S_.setInput(uS_C, vC); S_.setInput(uS_rev, vRev);
    S_.portLaw(uS_kb, portS->a, portS->b);
    // ---- front end V1a .. V3b with S as its load
    F.setInput(uF_in, vin); F.setInput(uF_E, vE); F.setInput(uF_D, vD); F.setInput(uF_C, vC);
    F.process();
    // ---- tone stacks, masters, mixer, V5b, tremolo
    S_.setInput(uS_kb, F.out(oF_cf)); S_.process();
    {   // coupling diagnostic: error of the lagged nonlinear part vs the port current scale
        double e = std::fabs(S_.portNLMismatch(uS_kb));
        portErr = std::max(portErr, e);
        portRef = std::max(portRef, std::fabs(portS->a * F.out(oF_cf) + portS->b));
    }
    // ---- reverb send -> V5a driver -> tank -> V1b recovery, at the host rate
    //      (the tank passes < 5 kHz, so these stages don't need oversampling)
    revAcc += aaLP2.proc(aaLP1.proc(S_.out(oS_g5a)));
    if (++tankPhase >= os) {
        RD.setInput(uRD_g, revAcc / os); RD.setInput(uRD_B, vB); RD.process();
        kV5a = RD.out(oRD_k);
        double drive = RD.out(oRD_t) - RD.out(oRD_p);         // drive-transformer primary voltage
        // Reverb off (both REVERB knobs at 0 for kRevSleep seconds, longer than the tank
        // rings): the tank and the recovery stage V1b stop. With the knobs at 0 their only
        // trace in the output is the leak past the pots' end stops, about -90 dB. By then the
        // tank is empty and V1b at rest, so turning a knob up resumes cleanly. The driver V5a
        // keeps running: its grid loads the dry signal.
        const bool revOff = S.reverb[0] <= 1e-6 && S.reverb[1] <= 1e-6 && Tg.reverb[0] <= 1e-6 && Tg.reverb[1] <= 1e-6;
        revOffTime = revOff ? std::min(revOffTime + os / fsOS, 2.0 * kRevSleep) : 0.0;
        // (the tank is the expensive part: ~2000 all-pass sections a sample at 96 kHz. When
        // a knob comes back up, the tank starts empty and the reverb builds from there)
        if (warming || revOffTime < kRevSleep) {
            double coil = tank.process(drive / 53.0) * 0.12;      // 22.5K:8Ω ≈ 53:1; recovery-coil EMF
            RR.setInput(uRR_g, coil); RR.setInput(uRR_E, vE); RR.process();
            vRevHost = RR.out(oRR_p);
        }
        revAcc = 0; tankPhase = 0;
    }
    vRev = rvLP2.proc(rvLP1.proc(vRevHost - revDC)) + revDC;
    double g6 = S_.out(oS_g6b);
    if (pre()) return dcOut.hp(g6);
    if (powerAmpTest) g6 = vin;

    // ---- phase inverter + power stage + NFB
    PA.setInput(uPI_g, g6 + tLP); PA.setInput(uPI_C, vC); PA.setInput(uPI_F, vF);
    pp->vA = vA;
    {   // screens: 1K per tube from node B, current from the previous sample
        double ig2a = pp->tube.screen(pp->vg1a, pp->vg2a, vA - 0.5 * vPrim);
        double ig2b = pp->tube.screen(pp->vg1b, pp->vg2b, vA + 0.5 * vPrim);
        pp->vg2a = vB - 1000.0 * ig2a; pp->vg2b = vB - 1000.0 * ig2b;
        Ig2tube = 0.5 * (ig2a + ig2b);
    }
    PA.process();
    kPI = PA.out(oPI_K);
    tLP = tFilt.lp(PA.out(oPI_T));
    vPrim = PA.out(oP);
    lastIload = pp->I1 + pp->I2 + 4.0 * Ig2tube + 0.012;
    // Speaker: the voltage across the speaker on the chosen tap (V(N2) is referred to the full
    // primary, 2 kΩ at the 8 Ω tap). DI Out: the SLAVE OUT network on the schematic, from the 4 Ω
    // tap: 6.8K in series, SLAVE LEVEL 10K rheostat to ground, into the next device's 10K input.
    double vOut;
    if (S.output == 1) {
        const double v4 = PA.out(oN2) * std::sqrt(4.0 / 2000.0);
        const double rv = std::max(10e3 * std::clamp(S.diLevel, 0.0, 1.0), 1e-3);
        const double rl = rv * 10e3 / (rv + 10e3);
        vOut = v4 * rl / (6.8e3 + rl);
    } else vOut = PA.out(oN2) * std::sqrt(tapOhms() / 2000.0);
    return dcOut.hp(vOut);
}

//============================================================================
inline void TremAmp::warmup() {
    S = Tg; initialised = true;
    outMode = S.output;
    warming = true; revOffTime = 0.0;
    for (auto* c : all()) c->allOutputs = true;
    glideTick(0.0, true);
    railsStatic();
    controlTick(0.0, true);
    trem.running = false; trem.u = 0; trem.ldr.setInstant(0.0); ldr21->g = 1.0 / trem.R();
    tFilt.setLP(2.0, fsOS);
    tank.reset(); revAcc = 0; tankPhase = 0;
    // DC settle with backward Euler (unconditionally stable), coarse to fine: the
    // 1 s steps put even the slowest parts (inactive tone stack charging through a
    // dark 20 MΩ LDR, supply filters, NFB/OT loop) at their true resting state, the
    // finer stages then settle the faster dynamics before real-time processing.
    static constexpr double kStages[][2] = { {1.0, 40}, {0.1, 40}, {0.01, 60}, {2e-3, 150}, {5e-4, 200} };
    for (auto* c : all()) { c->resetStates(); c->setTimeStep(kStages[0][0], false); c->rebuild(); }
    tLP = 30.0; vPrim = 0;
    const int osSave = os; os = 1;
    for (int st = 0; st < 5; ++st) {
        const double dt = kStages[st][0];
        if (st > 0) for (auto* c : all()) c->switchMethod(dt, false);
        const int sub = std::max(1, (int) std::ceil(dt / 2e-4));      // supply model: explicit, small substeps
        for (int n = 0; n < (int) kStages[st][1]; ++n) {
            for (int k = 0; k < sub; ++k) updateRails(dt / sub);
            revDC = vRevHost; rvLP1.reset(); rvLP2.reset();
            step(0.0);
            tLP = PA.out(oPI_T);
        }
    }
    os = osSave;
    for (auto* c : all()) c->switchMethod(1.0 / fsOS, true);
    RD.switchMethod(os / fsOS, true); RR.switchMethod(os / fsOS, true);
    revDC = vRevHost; rvLP1.reset(); rvLP2.reset(); aaLP1.reset(); aaLP2.reset();
    tFilt.reset(tLP);
    dcOut.reset(0.0);
    for (int n = 0; n < 8192; ++n) { updateRails(1.0 / fsOS); step(0.0); }
    dcOut.reset(pre() ? S_.out(oS_g6b) : 0.0);
    for (auto* c : all()) c->allOutputs = diag;
    portErr = 0; portRef = 1e-12;
    ctrlCount = kCtrl; tremCount = kTrem;
    // (the warm-up leaves the tank empty and V1b at rest: with Reverb at 0 they sleep at once)
    warming = false;
    revOffTime = (S.reverb[0] <= 1e-6 && S.reverb[1] <= 1e-6) ? kRevSleep : 0.0;
}

inline TremAmp::OpPoint TremAmp::opPoint() const {
    OpPoint o{};
    o.v1p = F.out(oF_p1); o.v1k = F.out(oF_k1);
    o.v2ap = F.out(oF_pa); o.v2ak = F.out(oF_ka); o.v2bp = F.out(oF_pb); o.v2bk = F.out(oF_kb);
    o.v3ap = F.out(oF_p3); o.v3ak = F.out(oF_k3); o.v3bk = F.out(oF_cf);
    o.v5bp = S_.out(oS_p5); o.v5bk = S_.out(oS_k5);
    o.v5ap = RD.out(oRD_p); o.v5ak = RD.out(oRD_k);
    o.v1bp = RR.out(oRR_p); o.v1bk = RR.out(oRR_k);
    o.v6ap = PA.out(oPI_pa); o.v6bp = PA.out(oPI_pb); o.v6k = PA.out(oPI_K);
    o.vA = vA; o.vB = vB; o.vC = vC; o.vD = vD; o.vE = vE;
    o.Iplate = pp->I1 + pp->I2; o.Ig2 = Ig2tube; o.bias = vF;
    return o;
}
inline int TremAmp::newtonFailures() const {
    int n = 0; for (auto* c : const_cast<TremAmp*>(this)->all()) n += c->newtonFailures; return n;
}

} // namespace tov
