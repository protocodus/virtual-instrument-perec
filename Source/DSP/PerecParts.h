#pragma once

// The parts the Perec models are built from: vibrating surfaces with their
// mode shapes (circular membranes and plates, rectangular plates, bars), the
// dense high-frequency continuum above the modes, snare wires, jingles and
// rattles, and the stroke a hand or stick makes.

#include "PerecModal.h"

#include "ProtocodusDSP/Filters/Biquad.h"
#include "ProtocodusDSP/Filters/OnePole.h"
#include "ProtocodusDSP/Math/RandomBits.h"


namespace perec {

namespace pfilt = protocodus::dsp::filters;

constexpr double kAirDensity = 1.2;   // kg/m^3
constexpr double kSoundSpeed = 343.0; // m/s

// What lands on the surface: MalletContact's law, the patch it covers and
// the speed range velocity maps to. A hand may stay on the head after the
// stroke (a closed or muted stroke).
struct Striker
{
    double mass = 0.012;       // kg, effective
    double stiffness = 8.0e8;  // N / m^p
    double exponent = 1.5;
    double hysteresis = 0.15;  // s/m
    double patch = 0.004;      // m, contact patch radius
    double vMin = 1.0, vMax = 12.0;
    double holdForce = 0.0, holdGrip = 0.0, holdSeconds = 0.0;

    MalletContact::Setup Setup(double velocity01) const noexcept
    {
        MalletContact::Setup s;
        s.mass = mass;
        s.stiffness = stiffness;
        s.exponent = exponent;
        s.hysteresis = hysteresis;
        // Speed rises geometrically with MIDI velocity, as a player's does.
        s.velocity = vMin * pmath::Pow(vMax / vMin, pmath::Clamp(velocity01, 0.0, 1.0));
        return s;
    }
};

// A cardioid close mic, as drums are recorded. Its pressure-gradient half
// rises 6 dB per octave below c / r (the proximity effect), held finite by
// the mic's low shelf at 35 Hz and a low cut at 25 Hz: H = 1 + (c / 2r) / (s + w35).
class CloseMic
{
public:
    void Prepare(double fs, double distance) noexcept
    {
        on_ = distance > 0.0;
        if (!on_)
            return;
        constexpr double kShelfHz = 35.0;
        boost_ = 0.5 * kSoundSpeed / distance / (pmath::kTwoPi * kShelfHz);
        shelf_.SetLowPass(fs, kShelfHz);
        cut_ = pfilt::Design(pfilt::Shape::HighPass, 25.0, 0.7071, 0.0, fs);
    }
    double Process(double x) noexcept
    {
        if (!on_)
            return x;
        return cut_.Process(x + boost_ * shelf_.Process(x));
    }

private:
    bool on_ = false;
    double boost_ = 0.0;
    pfilt::OnePoleSection shelf_;
    pfilt::Biquad cut_;
};

inline double LogLerp(double a, double b, double t) noexcept
{
    return a * pmath::Pow(b / a, pmath::Clamp(t, 0.0, 1.0));
}
inline double Lerp(double a, double b, double t) noexcept { return a + (b - a) * pmath::Clamp(t, 0.0, 1.0); }

inline Striker Blend(const Striker& a, const Striker& b, double t) noexcept
{
    Striker s;
    s.mass = LogLerp(a.mass, b.mass, t);
    s.stiffness = LogLerp(a.stiffness, b.stiffness, t);
    s.exponent = Lerp(a.exponent, b.exponent, t);
    s.hysteresis = LogLerp(a.hysteresis, b.hysteresis, t);
    s.patch = LogLerp(a.patch, b.patch, t);
    s.vMin = LogLerp(a.vMin, b.vMin, t);
    s.vMax = LogLerp(a.vMax, b.vMax, t);
    s.holdForce = Lerp(a.holdForce, b.holdForce, t);
    s.holdGrip = Lerp(a.holdGrip, b.holdGrip, t);
    s.holdSeconds = Lerp(a.holdSeconds, b.holdSeconds, t);
    return s;
}

// Mean of a mode shape over a disc of radius rho: every mode shape solves
// the Helmholtz equation, so its disc mean is 2 J1(k rho) / (k rho) times
// its value at the disc's centre (the mean-value property).
inline double PatchMean(double k, double rho) noexcept
{
    const double x = k * rho;
    if (x < 1.0e-4)
        return 1.0;
    return 2.0 * BesselJ(1, x) / x;
}

// A circular membrane or plate.
struct CircularSpec
{
    double radius = 0.15;     // m
    double sigma = 0.3;       // kg/m^2
    double f01 = 200.0;       // Hz, the (0,1) mode in air before any cavity
    double air = 2.0;         // sides of air loading the membrane carries
    double t60Low = 0.6;      // s at f01
    double t60High = 0.15;    // s at 4 kHz
    double monopole = 0.6;    // T60 factor of the (0,n) modes: radiation loss
    double fMax = 4000.0;     // Hz, highest mode built
    int maxModes = 160;
    double split = 0.004;     // relative split of each degenerate pair
    double jitter = 0.0;      // random relative detuning of each mode
    double harmonic = 0.0;    // 0..1 pull toward m + 2n - 1 (a loaded tabla head)
    double ehEff = 0.0;       // E h / (1 - nu), N/m: tension modulation
    bool plate = false;       // plate (f ~ k^2) instead of membrane (f ~ k)
    double monopoleRad = 1.0, multipoleRad = 0.6, nearRad = 0.8; // radiation mix: far field and a close microphone
    // Hear each mode by its baffled far field instead (Rayleigh's integral,
    // Morse and Ingard 7.4): the mix above is then unused.
    bool rayleigh = false;
    // The (0,n) modes lose what they radiate as a baffled piston of their own
    // volume velocity, in place of the fixed monopole factor.
    bool radiationLoss = false;
    // Plates: T60 at 16 kHz, where a thin bronze plate nears coincidence and
    // radiates its top modes away; 0 = keep t60Low..t60High's slope.
    double t60Top = 0.0;
    // With rayleigh: a close microphone this high (m) over 0.55 of the
    // radius also hears nearRad of the surface's near field; 0 = far only.
    double micHeight = 0.0;
    std::uint64_t seed = 1;
};

// A rectangular plate simply supported on its edges (a cajon's tapa).
struct RectSpec
{
    double width = 0.30, height = 0.46; // m
    double sigma = 1.8;
    double f11 = 100.0;
    double aspect = 1.0;      // stiffness ratio across/along the grain
    double t60Low = 0.4, t60High = 0.08;
    double fMax = 4000.0;
    int maxModes = 120;
    double jitter = 0.01;
    std::uint64_t seed = 1;
};

// Points along the radius at which a circular mode's radial shape is kept.
constexpr int kRadialPoints = 64;

// The Bessel values every circular build reads: the zeros j_mn of J_m for
// m <= 28 and n <= 16, J_{m+1}(j_mn), and each (m, n) mode's radial shape
// J_m(j_mn r) at kRadialPoints + 1 points. They depend on nothing a design
// sets, and computing them was about 90 % of a drum's build, so the engine
// computes them once at setup and every build copies them.
struct BesselTable
{
    static constexpr int kM = 29;
    static constexpr int kN = 16;
    double zero[kM][kN];
    double next[kM][kN];
    float radial[kM][kN][kRadialPoints + 1];

    void Compute() noexcept
    {
        for (int m = 0; m < kM; ++m)
            for (int n = 1; n <= kN; ++n)
            {
                const double j = BesselZero(m, n);
                zero[m][n - 1] = j;
                next[m][n - 1] = BesselJ(m + 1, j);
                for (int s = 0; s <= kRadialPoints; ++s)
                    radial[m][n - 1][s] = static_cast<float>(BesselJ(m, j * s / kRadialPoints));
            }
    }
};

class Surface
{
public:
    ModalObject modes;

    void Prepare(double fs) noexcept
    {
        fs_ = fs;
        modes.Prepare(fs);
    }

    // Builds a circular membrane or plate.
    void BuildCircular(const CircularSpec& spec, const BesselTable& bessel) noexcept
    {
        circular_ = true;
        plate_ = spec.plate;
        a_ = spec.radius;
        modes.ClearModes();
        SetupRandom rng(spec.seed);

        // Candidate (m, n) with their zeros, sorted by frequency.
        struct Cand { int m, n; double j, ratio; };
        static constexpr int kMaxCand = 640;
        static_assert(kMaxCand >= BesselTable::kM * BesselTable::kN, "every tabled (m, n) fits");
        Cand cand[kMaxCand];
        int nc = 0;
        const double j01 = 2.404825557695773;
        const double sigmaAir = kAirDensity * spec.air;
        auto airFactor = [&](double k) { return pmath::Sqrt(spec.sigma / (spec.sigma + sigmaAir / k)); };
        const double base = spec.plate ? j01 * j01 : j01 * airFactor(j01 / a_);
        for (int m = 0; m < BesselTable::kM && nc < kMaxCand; ++m)
            for (int n = 1; n <= BesselTable::kN && nc < kMaxCand; ++n)
            {
                const double j = bessel.zero[m][n - 1];
                const double k = j / a_;
                double ratio = spec.plate ? (j * j) / base : (j * airFactor(k)) / base;
                const double h = m + 2.0 * n - 1.0;
                ratio = ratio + spec.harmonic * (h - ratio);
                if (ratio * spec.f01 > spec.fMax * 1.05)
                    break;
                cand[nc++] = {m, n, j, ratio};
            }
        for (int i = 1; i < nc; ++i)
            for (int k = i; k > 0 && cand[k].ratio < cand[k - 1].ratio; --k)
            {
                const Cand t = cand[k];
                cand[k] = cand[k - 1];
                cand[k - 1] = t;
            }

        const double area = pmath::kPi * a_ * a_;
        const double t60Slope = pmath::Log(spec.t60High / spec.t60Low) / pmath::Log(4000.0 / spec.f01);
        // Wave speed that puts (0,1) at f01: tension T0 = sigma c^2.
        const double c = 2.0 * pmath::kPi * spec.f01 * a_ / (spec.plate ? 1.0 : j01 * airFactor(j01 / a_));
        tension_ = spec.sigma * c * c;
        sigma_ = spec.sigma;
        count_ = 0;
        for (int i = 0; i < nc && modes.Count() < spec.maxModes; ++i)
        {
            const Cand& cd = cand[i];
            const double k = cd.j / a_;
            const double jm1 = bessel.next[cd.m][cd.n - 1];
            const double norm = jm1 * jm1 * (cd.m == 0 ? 1.0 : 0.5);
            const double mass = spec.sigma * area * norm;
            const double vol = cd.m == 0 ? 2.0 * pmath::kPi * a_ * a_ * jm1 / cd.j : 0.0;
            const double strain = spec.plate ? 0.0 : k * k * norm / 8.0;
            const int pairs = cd.m == 0 ? 1 : 2;
            for (int p = 0; p < pairs && modes.Count() < spec.maxModes; ++p)
            {
                double hz = spec.f01 * cd.ratio * (1.0 + spec.jitter * rng.Bipolar());
                if (p == 1)
                    hz *= 1.0 + spec.split * (0.5 + rng.Unit());
                double t60 = spec.t60Low * pmath::Pow(pmath::Max(hz, 1.0) / spec.f01, t60Slope);
                if (spec.t60Top > 0.0 && hz > 4000.0)
                    t60 = spec.t60High * pmath::Pow(hz / 4000.0, pmath::Log(spec.t60Top / spec.t60High) / pmath::Log(4.0));
                if (cd.m == 0 && spec.radiationLoss)
                {
                    // Loss factor of a mode whose volume velocity Q = omega q vol
                    // radiates W = rho c Rhat Q^2 / (2 S), with Rhat the
                    // baffled piston's 1 - J1(2ka) / ka (Kinsler et al. 7.5):
                    // eta = rho c Rhat vol^2 / (S M omega). T60 = 2.2 / (eta f).
                    const double ka = 2.0 * pmath::kPi * hz / kSoundSpeed * a_;
                    const double rHat = 1.0 - BesselJ(1, 2.0 * ka) / ka;
                    const double eta = kAirDensity * kSoundSpeed * rHat * vol * vol / (area * mass * 2.0 * pmath::kPi * hz);
                    t60 = 1.0 / (1.0 / t60 + eta * hz / 2.2);
                }
                else if (cd.m == 0)
                    t60 *= spec.monopole;
                const int idx = modes.AddMode(hz, t60, mass, vol, strain);
                if (idx < 0)
                    break;
                m_[idx] = cd.m;
                sine_[idx] = p == 1;
                k_[idx] = k;
                baseT60_[idx] = t60;
                baseHz_[idx] = hz;
                for (int s = 0; s <= kRadialPoints; ++s)
                    radial_[idx][s] = bessel.radial[cd.m][cd.n - 1][s];
                // Radiation: the (0,n) modes move air as a piston; the others
                // radiate as multipoles, efficiently only once the head spans
                // about m/2 wavelengths.
                const double kAir = 2.0 * pmath::kPi * hz / kSoundSpeed;
                double rad;
                if (cd.m == 0)
                    rad = spec.monopoleRad * vol / area;
                else
                {
                    const double x = pmath::Pow(kAir * a_ / cd.m, static_cast<double>(cd.m));
                    rad = spec.multipoleRad * 0.4 * x / (1.0 + x);
                }
                if (spec.rayleigh)
                {
                    const double w = FarField(cd.m, cd.j, jm1, kAir);
                    const double ang = cd.m * 0.9;
                    const double l = p == 1 ? pmath::Sin(ang) : pmath::Cos(ang);
                    const double r = p == 1 ? -pmath::Sin(ang) : pmath::Cos(ang);
                    // A close microphone also hears the surface under it:
                    // nearRad of the local displacement, fading as a pattern
                    // of wavenumber k's near field does with height h,
                    // e^(-kappa h) with kappa^2 = k^2 - k_air^2 (Morse and
                    // Ingard 7.4). nearRad and h stand for a real mic's
                    // place and pattern; the designs set them against
                    // recordings of the instrument.
                    double nl = 0.0, nr = 0.0;
                    if (spec.micHeight > 0.0 && spec.nearRad > 0.0)
                    {
                        const double kap = pmath::Sqrt(pmath::Max(0.0, k * k - kAir * kAir));
                        const double fade = spec.nearRad * pmath::Exp(-kap * spec.micHeight);
                        nl = fade * Shape(idx, 0.55, 0.9);
                        nr = fade * Shape(idx, 0.55, -0.9);
                    }
                    modes.SetRadiation(idx, w * l + nl, w * r + nr);
                }
                else
                {
                    const double nearL = Shape(idx, 0.55, 0.9), nearR = Shape(idx, 0.55, -0.9);
                    modes.SetRadiation(idx, rad + spec.nearRad * nearL, rad + spec.nearRad * nearR);
                }
                ++count_;
            }
        }
        modes.SetGlide(spec.ehEff > 0.0 ? spec.ehEff / tension_ : 0.0, 1.35);
        topHz_ = count_ > 0 ? baseHz_[count_ - 1] : spec.f01;
    }

    // A clamped (m, n) mode's far field per unit modal acceleration, against
    // a compact piston of the whole area (so a (0, n) mode at low frequency
    // gives its swept volume over the area, as before). Rayleigh's integral
    // over the baffled disc; the angular part integrates to 2 pi i^m J_m,
    // the radial part has Lommel's closed form since J_m(j) = 0:
    //   int_0^a J_m(alpha r) J_m(beta r) r dr = a alpha J_{m+1}(j) J_m(beta a) / (alpha^2 - beta^2).
    // A modal pattern finer than the air's wavelength cancels itself: the
    // high modes of a head radiate little, as they do (Fletcher and Rossing
    // 18.2). The level is the rms over off-axis angles of 17, 33 and 53
    // degrees (sin 0.3, 0.55, 0.8), the spread a microphone above a head sees.
    double FarField(int m, double j, double jm1, double kAir) const noexcept
    {
        const double alpha = j / a_;
        auto at = [&](double s) {
            const double beta = kAir * s;
            const double den = alpha * alpha - beta * beta;
            const double radial = pmath::Abs(den) < 1.0e-9 * alpha * alpha
                                      ? 0.5 * a_ * a_ * jm1 * jm1
                                      : a_ * alpha * jm1 * BesselJ(m, beta * a_) / den;
            return 2.0 * radial / (a_ * a_);
        };
        const double f1 = at(0.3), f2 = at(0.55), f3 = at(0.8);
        const double mag = pmath::Sqrt((f1 * f1 + f2 * f2 + f3 * f3) / 3.0);
        return (f2 < 0.0 ? -mag : mag) * ((m % 4) < 2 ? 1.0 : -1.0);
    }

    void BuildRect(const RectSpec& spec) noexcept
    {
        circular_ = false;
        plate_ = true;
        w_ = spec.width;
        h_ = spec.height;
        modes.ClearModes();
        SetupRandom rng(spec.seed);
        struct Cand { int m, n; double ratio; };
        static constexpr int kMaxCand = 400;
        Cand cand[kMaxCand];
        int nc = 0;
        const double base = 1.0 / (w_ * w_) + spec.aspect / (h_ * h_);
        for (int m = 1; m <= 30; ++m)
            for (int n = 1; n <= 30 && nc < kMaxCand; ++n)
            {
                const double ratio = (m * m / (w_ * w_) + spec.aspect * n * n / (h_ * h_)) / base;
                if (ratio * spec.f11 > spec.fMax)
                    break;
                cand[nc++] = {m, n, ratio};
            }
        for (int i = 1; i < nc; ++i)
            for (int k = i; k > 0 && cand[k].ratio < cand[k - 1].ratio; --k)
            {
                const Cand t = cand[k];
                cand[k] = cand[k - 1];
                cand[k - 1] = t;
            }
        const double area = w_ * h_;
        const double t60Slope = pmath::Log(spec.t60High / spec.t60Low) / pmath::Log(4000.0 / spec.f11);
        count_ = 0;
        for (int i = 0; i < nc && modes.Count() < spec.maxModes; ++i)
        {
            const Cand& cd = cand[i];
            const double hz = spec.f11 * cd.ratio * (1.0 + spec.jitter * rng.Bipolar());
            const double mass = spec.sigma * area * 0.25;
            const bool odd = (cd.m % 2 == 1) && (cd.n % 2 == 1);
            const double vol = odd ? (2.0 * w_ / (cd.m * pmath::kPi)) * (2.0 * h_ / (cd.n * pmath::kPi)) : 0.0;
            const double t60 = spec.t60Low * pmath::Pow(hz / spec.f11, t60Slope) * (odd ? 0.7 : 1.0);
            const int idx = modes.AddMode(hz, t60, mass, vol, 0.0);
            if (idx < 0)
                break;
            m_[idx] = cd.m;
            n_[idx] = cd.n;
            k_[idx] = pmath::kPi * pmath::Sqrt(cd.m * cd.m / (w_ * w_) + cd.n * cd.n / (h_ * h_));
            baseT60_[idx] = t60;
            baseHz_[idx] = hz;
            const double kAir = 2.0 * pmath::kPi * hz / kSoundSpeed;
            const double eff = odd ? vol / area : 0.25 * pmath::Min(1.0, kAir * kAir * area / 4.0);
            const double nearL = ShapeRect(idx, 0.35, 0.55), nearR = ShapeRect(idx, 0.65, 0.55);
            modes.SetRadiation(idx, eff + 0.2 * nearL, eff + 0.2 * nearR);
            ++count_;
        }
        topHz_ = count_ > 0 ? baseHz_[count_ - 1] : spec.f11;
    }

    // Mode k's shape at radius r (0..1 of the radius) and angle theta.
    double Shape(int k, double r, double theta) const noexcept
    {
        const double pos = pmath::Clamp(r, 0.0, 1.0) * kRadialPoints;
        const int i = pmath::Min(static_cast<int>(pos), kRadialPoints - 1);
        const double f = pos - i;
        const double radial = radial_[k][i] + f * (radial_[k][i + 1] - radial_[k][i]);
        const double ang = m_[k] * theta;
        return radial * (sine_[k] ? pmath::Sin(ang) : pmath::Cos(ang));
    }
    double ShapeRect(int k, double x, double y) const noexcept
    {
        return pmath::Sin(m_[k] * pmath::kPi * x) * pmath::Sin(n_[k] * pmath::kPi * y);
    }
    double ShapeAt(int k, double u, double v) const noexcept { return circular_ ? Shape(k, u, v) : ShapeRect(k, u, v); }

    // Where striker s lands, and over how large a patch.
    void SetHit(int s, double u, double v, double patch) noexcept
    {
        for (int k = 0; k < count_; ++k)
            modes.SetHit(s, k, ShapeAt(k, u, v) * PatchMean(k_[k], patch));
        // A membrane above its built modes: a patch of radius r drives an
        // outgoing wave against 2 pi r sqrt(T sigma) (kr above 1, true for the
        // frequencies a contact's first samples hold).
        if (circular_ && !plate_)
            modes.SetContactDamper(s, pmath::kTwoPi * pmath::Max(patch, 0.002) * pmath::Sqrt(tension_ * sigma_),
                                   1.0 / (pmath::kTwoPi * topHz_));
        else
            modes.SetContactDamper(s, 0.0, 0.0);
    }
    void SetProbe(double u, double v) noexcept
    {
        for (int k = 0; k < count_; ++k)
            modes.SetProbe(k, ShapeAt(k, u, v));
    }

    // Damping from a hand resting at (u, v): a dashpot of `grip` N s/m over a
    // patch adds grip phi^2 / (2 m) to each mode's decay rate.
    void SetRestingHand(double u, double v, double patch, double grip) noexcept
    {
        restU_ = u;
        restV_ = v;
        restPatch_ = patch;
        restGrip_ = grip;
    }

    double TopHz() const noexcept { return topHz_; }
    // The frequency of a mode of wavenumber k (1/m), past the built modes by
    // the surface's dispersion (f ~ k for a membrane, k^2 for a plate).
    double FrequencyAt(double k) const noexcept
    {
        if (count_ == 0)
            return 1000.0;
        const int top = count_ - 1;
        const double ratio = k / k_[top];
        return baseHz_[top] * (plate_ ? ratio * ratio : ratio);
    }
    // Pressure per unit impulse that one of the highest built modes gives,
    // struck at a typical point, and how many modes lie between the top and
    // `toHz`: what the residual stands for.
    double HighModeResponse() const noexcept
    {
        if (count_ < 4)
            return 0.0;
        double sum = 0.0;
        int n = 0;
        for (int k = count_ - count_ / 4; k < count_; ++k, ++n)
        {
            const double omega = modes.BaseOmega(k) * fs_;
            sum += pmath::Abs(modes.RadiationLeft(k)) * 0.35 / (modes.Mass(k) * omega);
        }
        return sum / n;
    }
    double ModesBetween(double toHz) const noexcept
    {
        if (topHz_ >= toHz)
            return 0.0;
        // A membrane holds N ~ f^2 modes below f, a plate N ~ f.
        const double r = toHz / topHz_;
        return count_ * (plate_ ? r - 1.0 : r * r - 1.0);
    }
    double Tension() const noexcept { return tension_; }
    double Density() const noexcept { return sigma_; }
    double Area() const noexcept { return circular_ ? pmath::kPi * a_ * a_ : w_ * h_; }
    int Modes() const noexcept { return count_; }
    double BaseHz(int k) const noexcept { return baseHz_[k]; }
    double BaseT60(int k) const noexcept { return baseT60_[k]; }
    double Radius() const noexcept { return a_; }

    // Rebuilds the decays from the base decays, a global factor and the
    // resting hand. Call before Finalize.
    double DecayFor(int k, double factor, double mass) const noexcept
    {
        double rate = 6.907755 / (baseT60_[k] * factor);
        if (restGrip_ > 0.0)
        {
            const double phi = ShapeAt(k, restU_, restV_) * PatchMean(k_[k], restPatch_);
            rate += restGrip_ * phi * phi / (2.0 * mass);
        }
        return 6.907755 / rate;
    }
    int M(int k) const noexcept { return m_[k]; }
    double K(int k) const noexcept { return k_[k]; }

private:
    double fs_ = 48000.0;
    bool circular_ = true, plate_ = false;
    double a_ = 0.15, w_ = 0.3, h_ = 0.46, tension_ = 1.0, sigma_ = 0.3, topHz_ = 1000.0;
    double restU_ = 0.0, restV_ = 0.0, restPatch_ = 0.0, restGrip_ = 0.0;
    int count_ = 0;
    int m_[kMaxModes] {}, n_[kMaxModes] {};
    bool sine_[kMaxModes] {};
    double k_[kMaxModes] {}, baseT60_[kMaxModes] {}, baseHz_[kMaxModes] {};
    float radial_[kMaxModes][kRadialPoints + 1] {};
};

// The dense modes above the highest one built, as one response: the stroke's
// force convolved with a sparse decaying noise (velvet noise, Valimaki et al.
// 2013), high-passed where the explicit modes stop. A soft hand's smooth
// force pulse keeps it dark; a stick's sharp one reaches the treble.
class Residual
{
public:
    static constexpr int kTaps = 160;
    static constexpr int kHistory = 8192;

    void Prepare(double fs, double fromHz, double t60, double gain, std::uint64_t seed) noexcept
    {
        fs_ = fs;
        gain_ = gain;
        SetupRandom rng(seed);
        const int span = pmath::Min(kHistory - 1, static_cast<int>(pmath::Max(0.02, t60) * fs * 0.8));
        const double density = static_cast<double>(span) / kTaps;
        for (int i = 0; i < kTaps; ++i)
        {
            delay_[i] = pmath::Min(span, static_cast<int>((i + rng.Unit()) * density));
            const double t = delay_[i] / fs;
            weight_[i] = (rng.Unit() < 0.5 ? -1.0 : 1.0) * pmath::Exp(-6.907755 * t / t60);
        }
        tapsPerSample_ = kTaps / static_cast<double>(span);
        maxDelay_ = span;
        hp1_ = pfilt::Design(pfilt::Shape::HighPass, pmath::Min(fromHz, 0.4 * fs), 0.7071, 0.0, fs);
        hp2_ = pfilt::Design(pfilt::Shape::HighPass, pmath::Min(fromHz, 0.4 * fs), 0.7071, 0.0, fs);
        SetPatchCutoff(0.45 * fs);
        for (int i = 0; i < kHistory; ++i)
            history_[i] = 0.0;
        head_ = 0;
        quiet_ = kHistory;
    }

    double Process(double force) noexcept
    {
        head_ = (head_ + 1) & (kHistory - 1);
        history_[head_] = force;
        quiet_ = force != 0.0 ? 0 : quiet_ + 1;
        if (quiet_ > maxDelay_ + 8 || gain_ == 0.0)
        {
            hp1_.Process(0.0);
            return hp2_.Process(0.0);
        }
        double y = 0.0;
        for (int i = 0; i < kTaps; ++i)
            y += weight_[i] * history_[(head_ - delay_[i]) & (kHistory - 1)];
        return lp2_.Process(lp1_.Process(hp2_.Process(hp1_.Process(y * gain_))));
    }

    // The contact patch averages away the modes shorter than it: about
    // 2 J1(x)/x, which a two-pole low-pass where k rho = 2.2 follows.
    void SetPatchCutoff(double hz) noexcept
    {
        const double f = pmath::Clamp(hz, 200.0, 0.45 * fs_);
        lp1_.SetLowPass(fs_, f);
        lp2_.SetLowPass(fs_, f);
    }
    // Velvet taps per sample, for matching a mode density.
    double TapsPerSample() const noexcept { return tapsPerSample_; }
    // Sum of the squared tap weights: the energy one unit impulse leaves.
    double TapEnergy() const noexcept
    {
        double e = 0.0;
        for (int i = 0; i < kTaps; ++i)
            e += weight_[i] * weight_[i];
        return e;
    }
    void SetGain(double gain) noexcept { gain_ = gain; }

private:
    double fs_ = 48000.0, gain_ = 0.0, tapsPerSample_ = 0.01;
    pfilt::OnePoleSection lp1_, lp2_;
    int delay_[kTaps] {};
    double weight_[kTaps] {};
    int maxDelay_ = 0, head_ = 0, quiet_ = 0;
    double history_[kHistory] {};
    pfilt::Biquad hp1_, hp2_;
};

// Snare wires (or a cajon's strings) against a vibrating surface. While the
// surface moves faster than the wires can follow they part from it and slap
// back: a rain of small impacts whose rate follows how far the surface's
// speed exceeds what the wires' tension holds. Each impact rings the wires'
// own short resonances.
class SnareWires
{
public:
    void Prepare(double fs, std::uint32_t seed) noexcept
    {
        fs_ = fs;
        noise_.Seed(seed);
        for (int i = 0; i < 5; ++i)
            band_[i] = pfilt::Biquad {};
        Set(0.0, 0.5, 1.0);
    }

    // level: 0 = off. tension 0..1: loose (low threshold, long buzz) to tight.
    // scale: the surface speed (m/s) a firm stroke reaches at the wires.
    // voicing 0: a cajon's wires against its tapa. 1: a snare drum's,
    // heard through the snare-side head: four recorded snares (Freesound
    // CC0 434861, 449870, 556182, 614402) put their buzz's energy in the
    // 2 kHz octave and less in each above (about -1, -5, -12 dB).
    void Set(double level, double tension, double scale, int voicing = 0) noexcept
    {
        level_ = level;
        threshold_ = scale * Lerp(0.004, 0.05, tension);
        release_ = pmath::Exp(-1.0 / (fs_ * Lerp(0.045, 0.012, tension)));
        attack_ = pmath::Exp(-1.0 / (fs_ * 0.0004));
        scale_ = scale;
        constexpr double kHz[2][5] = {{2400.0, 3600.0, 5200.0, 7400.0, 10500.0}, {1300.0, 2100.0, 3200.0, 4800.0, 7500.0}};
        constexpr double kQ[2][5] = {{2.0, 2.5, 3.0, 3.0, 2.0}, {1.5, 2.0, 2.5, 2.5, 2.0}};
        constexpr double kDb[2][5] = {{-2.0, 0.0, -1.0, -4.0, -8.0}, {-2.0, 0.0, -2.0, -6.0, -12.0}};
        const int v = voicing == 1 ? 1 : 0;
        // The snare's buzz holds nothing below the snare head's own modes;
        // without this the band-passes' skirts reach the close mic's
        // proximity boost.
        cutOn_ = v == 1;
        if (cutOn_)
        {
            cutA_.SetCoefficients(pfilt::Design(pfilt::Shape::HighPass, 600.0, 0.7071, 0.0, fs_));
            cutB_.SetCoefficients(pfilt::Design(pfilt::Shape::HighPass, 600.0, 0.7071, 0.0, fs_));
        }
        for (int i = 0; i < 5; ++i)
        {
            band_[i].SetCoefficients(pfilt::Design(pfilt::Shape::BandPass, pmath::Min(kHz[v][i], 0.45 * fs_), kQ[v][i], 0.0, fs_));
            gain_[i] = pmath::DecibelsToGain(kDb[v][i]);
        }
        prev_ = 0.0;
        env_ = 0.0;
    }

    double Process(double surface) noexcept
    {
        const double speed = (surface - prev_) * fs_;
        prev_ = surface;
        if (level_ == 0.0)
            return 0.0;
        const double drive = pmath::Max(0.0, pmath::Abs(speed) - threshold_) / scale_;
        env_ = drive > env_ ? drive + attack_ * (env_ - drive) : drive + release_ * (env_ - drive);
        if (env_ < 1.0e-7)
            return 0.0;
        // Impacts: sparse when the drive is low, dense when high.
        const double u = noise_.Unit();
        const double impact = u < pmath::Min(1.0, 0.15 + 2.0 * env_) ? noise_.Bipolar() : 0.0;
        // The buzz's level follows the drive less than proportionally: the
        // wires keep rattling audibly well into the drum's decay.
        const double x = impact * pmath::Pow(env_, 0.4);
        double y = 0.0;
        for (int i = 0; i < 5; ++i)
            y += gain_[i] * band_[i].Process(x);
        return level_ * (cutOn_ ? cutA_.Process(cutB_.Process(y)) : y);
    }

private:
    double fs_ = 48000.0, level_ = 0.0, threshold_ = 0.0, release_ = 0.0, attack_ = 0.0, scale_ = 1.0;
    double prev_ = 0.0, env_ = 0.0;
    double gain_[5] {};
    pfilt::Biquad band_[5];
    pfilt::Biquad cutA_, cutB_;
    bool cutOn_ = false;
    protocodus::dsp::math::XorShift32Noise noise_;
};

// Loose metal pieces on a frame: tambourine zils, a kanjira's jingle.
// The frame's shaking is an energy store filled by each stroke's force and
// drained by friction; collisions arrive at random at a rate that store
// sets (PhISEM, Cook 1997), and each rings one jingle's modes.
class Jingles
{
public:
    static constexpr int kMaxJingles = 10;
    static constexpr int kModesPer = 4;

    void Prepare(double fs, std::uint32_t seed) noexcept
    {
        fs_ = fs;
        noise_.Seed(seed);
        bank_.Prepare(fs);
        count_ = 0;
        energy_ = 0.0;
    }

    // Builds `count` jingles around `baseHz` (their lowest mode), ringing
    // for t60 seconds, with a stored energy decaying over `shakeSeconds`.
    void Build(int count, double baseHz, double t60, double shakeSeconds, double level, std::uint64_t seed) noexcept
    {
        bank_.ClearModes();
        SetupRandom rng(seed);
        count_ = pmath::Min(count, kMaxJingles);
        constexpr double kRatio[kModesPer] = {1.0, 1.71, 2.55, 3.62};
        for (int j = 0; j < count_; ++j)
        {
            const double base = baseHz * (1.0 + 0.12 * rng.Bipolar());
            for (int i = 0; i < kModesPer; ++i)
            {
                const double hz = base * kRatio[i] * (1.0 + 0.03 * rng.Bipolar());
                const int k = bank_.AddMode(hz, t60 * pmath::Pow(kRatio[i], -0.6), 0.004);
                first_[j][i] = k;
                if (k >= 0)
                {
                    const double side = rng.Bipolar();
                    bank_.SetRadiation(k, 1.0 + 0.3 * side, 1.0 - 0.3 * side);
                }
            }
        }
        bank_.Finalize();
        decay_ = pmath::Exp(-1.0 / (fs_ * shakeSeconds));
        level_ = level;
    }

    // `push`: the frame's excitation this sample (N of stroke force, or any
    // proportional measure).
    void Process(double push, double& left, double& right) noexcept
    {
        if (count_ == 0 || level_ == 0.0)
            return;
        energy_ = energy_ * decay_ + pmath::Abs(push) / fs_;
        if (energy_ > 1.0e-9)
        {
            // Collisions thin out with the energy left, not its square root:
            // the sizzle then dies with the shake, as a tambourine's does.
            const double rate = 1800.0 * pmath::Min(1.0, energy_ * 40.0) * count_ / 8.0;
            if (noise_.Unit() < rate / fs_)
            {
                const int j = static_cast<int>(noise_.Unit() * count_) % count_;
                const double strength = pmath::Sqrt(energy_) * (0.3 + noise_.Unit());
                for (int i = 0; i < kModesPer; ++i)
                    if (first_[j][i] >= 0)
                        bank_.Kick(first_[j][i], 2.0e-4 * strength * (i == 0 ? 1.0 : 0.6));
            }
        }
        double l = 0.0, r = 0.0;
        bank_.Step(0.0, l, r);
        left += level_ * l;
        right += level_ * r;
    }

private:
    double fs_ = 48000.0, energy_ = 0.0, decay_ = 0.0, level_ = 0.0;
    int count_ = 0;
    int first_[kMaxJingles][kModesPer] {};
    ModalObject bank_;
    protocodus::dsp::math::XorShift32Noise noise_;
};

} // namespace perec
