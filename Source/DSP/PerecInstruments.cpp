#include "PerecInstruments.h"

#include "PerecParts.h"

#include <new>

namespace perec {
namespace {

using protocodus::dsp::math::XorShift32Noise;

// Semitone ratio for a 0..1 Tune knob spanning `range` semitones.
double Tune(double p, double range) { return pmath::Exp2((p - 0.5) * range / 12.0); }

// ---------------------------------------------------------------------------
// Strikers. Hertz exponents and stiffnesses are estimates tuned so the
// contact times fall where drummers' strokes do: a palm about 6-10 ms, flat
// fingers 2-4 ms, a slap about 1 ms, a stick on a head under 1 ms.

Striker Palm()
{
    Striker s;
    s.mass = 0.30; s.stiffness = 3.0e5; s.exponent = 1.5; s.hysteresis = 1.5;
    s.patch = 0.040; s.vMin = 1.0; s.vMax = 5.5;
    return s;
}
Striker Fingers()
{
    Striker s;
    s.mass = 0.055; s.stiffness = 2.5e6; s.exponent = 1.5; s.hysteresis = 0.8;
    s.patch = 0.016; s.vMin = 1.5; s.vMax = 8.0;
    return s;
}
Striker SlapHand()
{
    Striker s;
    s.mass = 0.025; s.stiffness = 1.5e7; s.exponent = 1.5; s.hysteresis = 0.5;
    s.patch = 0.008; s.vMin = 2.5; s.vMax = 11.0;
    s.holdForce = 10.0; s.holdGrip = 20.0; s.holdSeconds = 0.045;
    return s;
}
Striker Fingertip()
{
    Striker s;
    s.mass = 0.012; s.stiffness = 6.0e6; s.exponent = 1.5; s.hysteresis = 0.6;
    s.patch = 0.006; s.vMin = 1.5; s.vMax = 9.0;
    return s;
}
Striker Stick()
{
    Striker s;
    s.mass = 0.013; s.stiffness = 8.0e8; s.exponent = 1.5; s.hysteresis = 0.12;
    s.patch = 0.004; s.vMin = 1.0; s.vMax = 13.0;
    return s;
}
Striker FeltMallet()
{
    Striker s;
    s.mass = 0.035; s.stiffness = 4.0e9; s.exponent = 2.5; s.hysteresis = 0.5;
    s.patch = 0.014; s.vMin = 0.8; s.vMax = 8.0;
    return s;
}

// A hand drum's stroke: bass (palm in the centre), open tone (flat fingers
// at the edge, bouncing off) and slap (cupped fingertips, the hand staying
// on the head an instant), with the place it lands (0..1 of the radius).
struct Stroke
{
    Striker striker;
    double u;
};
Stroke HandStroke(double stroke, double scale)
{
    const double openAt = 0.45;
    Stroke s;
    if (stroke <= openAt)
    {
        const double t = stroke / openAt;
        s.striker = Blend(Palm(), Fingers(), t);
        s.u = Lerp(0.05, 0.80, t * t);
    }
    else
    {
        const double t = (stroke - openAt) / (1.0 - openAt);
        s.striker = Blend(Fingers(), SlapHand(), t);
        s.u = Lerp(0.80, 0.70, t);
    }
    s.striker.patch *= scale;
    return s;
}

// ---------------------------------------------------------------------------
// Drums: one or two heads (or a cajon's tapa), the air between them or in a
// port, snare wires, jingles and a shell.

struct DrumDesign
{
    bool rect = false;
    CircularSpec top;
    RectSpec tapa;
    bool bottom = false;
    CircularSpec bot;
    double muffle = 1.0, bottomMuffle = 1.0;
    double cavityVolume = 0.0;
    double portArea = 0.0, portLength = 0.0, portT60 = 0.2, portRad = 1.0;
    Striker striker;
    double hitU = 0.3, hitV = 0.0, jitterU = 0.03, jitterV = 0.3;
    double restU = 0.6, restV = 3.14159, restPatch = 0.04, restGrip = 0.0;
    double residualLevel = 1.0, residualT60 = 0.05;
    double snareLevel = 0.0, snareTension = 0.5, snareScale = 1.0;
    int snareVoicing = 0;
    bool snareOnTop = false;
    double snareU = 0.0, snareV = 0.0;
    int jingles = 0;
    double jingleHz = 4000.0, jingleT60 = 0.3, jingleShake = 0.15, jingleLevel = 0.0;
    int shellModes = 0;
    double shellHz[12] {}, shellT60[12] {}, shellGain[12] {};
    double shellDrive = 1.0;
    // A press that raises the head's tension (a kanjira player's fingers
    // behind it): its tuning as a ratio, reached on the ringing drum within
    // squeezeSeconds.
    double squeeze = 1.0, squeezeSeconds = 0.06;
    // A two-headed hand drum struck on its bottom head as well: that head's
    // share of the stroke (0 the top alone, 1 the bottom alone, 0.5 both
    // struck together at full strength), with its own hand and place.
    double bottomShare = 0.0;
    Striker bottomStriker;
    double bottomHitU = 0.2;
    // How much of the bottom stroke's force reaches the residual: a palm on
    // a slack bass head is far quieter above the head's modes than its
    // force says (set against recorded bass strokes).
    double bottomResidual = 1.0;
};

using DrumDesigner = void (*)(const double* p, DrumDesign& d);

class Drum final : public Instrument
{
public:
    explicit Drum(DrumDesigner designer) : designer_(designer) {}

    void Prepare(double fs, std::uint32_t seed, const double* p, const BesselTable& bessel) override
    {
        fs_ = fs;
        seed_ = seed;
        bessel_ = &bessel;
        top_.Prepare(fs);
        bottom_.Prepare(fs);
        port_.Prepare(fs);
        shell_.Prepare(fs);
        snare_.Prepare(fs, seed * 7u + 1u);
        jingles_.Prepare(fs, seed * 13u + 5u);
        noise_.Seed(seed * 31u + 7u);
        DrumDesign d;
        designer_(p, d);
        // A new drum is built as it is held: under the squeeze already.
        squeezeNow_ = d.squeeze;
        Build(d);
    }

    bool Update(const double* p) override
    {
        // Strokes, damping and the extras change on the ringing drum; a new
        // tuning or size is a new drum.
        DrumDesign d;
        designer_(p, d);
        if (!SameStructure(d, d_))
            return false;
        ApplyDetails(d);
        return true;
    }

    void Bend(double ratio) override
    {
        top_.modes.Bend(ratio);
        bottom_.modes.Bend(ratio);
        port_.modes.Bend(ratio);
        shell_.modes.Bend(ratio);
    }

    void Process(double& left, double& right) override
    {
        if (squeezeNow_ != d_.squeeze && ++squeezeClock_ >= kRetuneInterval)
        {
            squeezeClock_ = 0;
            const double coef = 1.0 - pmath::Exp(-kRetuneInterval / (fs_ * d_.squeezeSeconds));
            squeezeNow_ += coef * (d_.squeeze - squeezeNow_);
            if (pmath::Abs(d_.squeeze - squeezeNow_) < 1.0e-5)
                squeezeNow_ = d_.squeeze;
            top_.modes.Retune(squeezeNow_);
            if (d_.bottom)
                bottom_.modes.Retune(squeezeNow_);
        }
        ProcessOne(left, right);
    }

    void Strike(double velocity) override
    {
        const int s = next_;
        next_ ^= 1;
        const Striker& st = d_.striker;
        double u = d_.hitU + d_.jitterU * noise_.Bipolar();
        double v = d_.hitV + d_.jitterV * noise_.Bipolar();
        if (d_.rect)
        {
            u = pmath::Clamp(u, 0.03, 0.97);
            v = pmath::Clamp(v, 0.03, 0.97);
        }
        else
            u = pmath::Clamp(pmath::Abs(u), 0.0, 0.97);
        top_.SetHit(s, u, v, st.patch);
        top_.modes.Finalize();
        // A head's modes see the stick's patch at their own wavelengths; the
        // mass-law residual radiates from the wavenumbers below the air's,
        // which a patch this small passes up to well past hearing.
        residual_.SetPatchCutoff(!d_.rect && d_.top.rayleigh ? 0.45 * fs_ : top_.FrequencyAt(2.2 / st.patch));
        const double vel = pmath::Clamp(velocity * (1.0 + 0.03 * noise_.Bipolar()), 0.0, 1.0);
        const double share = d_.bottom ? d_.bottomShare : 0.0;
        if (share < 1.0)
        {
            top_.modes.Strike(s, st.Setup(share > 0.5 ? vel * 2.0 * (1.0 - share) : vel));
            if (st.holdSeconds > 0.0)
                top_.modes.Hold(s, st.holdForce, st.holdGrip, st.holdSeconds);
        }
        if (share > 0.0)
        {
            const Striker& b = d_.bottomStriker;
            const double bu = pmath::Clamp(pmath::Abs(d_.bottomHitU + d_.jitterU * noise_.Bipolar()), 0.0, 0.97);
            bottom_.SetHit(s, bu, v, b.patch);
            bottom_.modes.Finalize();
            bottom_.modes.Strike(s, b.Setup(share < 0.5 ? vel * 2.0 * share : vel));
            if (b.holdSeconds > 0.0)
                bottom_.modes.Hold(s, b.holdForce, b.holdGrip, b.holdSeconds);
        }
    }

private:
    void ProcessOne(double& left, double& right)
    {
        double pressure = 0.0;
        if (stiffness_ > 0.0)
        {
            double v = top_.modes.Volume();
            if (d_.bottom)
                v += bottom_.modes.Volume();
            if (hasPort_)
                v += port_.modes.Volume();
            pressure = stiffness_ * v;
        }
        double l = 0.0, r = 0.0;
        top_.modes.Step(pressure, l, r);
        if (d_.bottom)
            bottom_.modes.Step(pressure, l, r);
        if (hasPort_)
        {
            double pl = 0.0, pr = 0.0;
            port_.modes.Step(pressure, pl, pr);
            const double z = port_.modes.Probe();
            const double acc = (z - 2.0 * z1_ + z2_) * fs_ * fs_;
            z2_ = z1_;
            z1_ = z;
            const double mono = portWeight_ * acc;
            l += mono;
            r += mono;
        }
        double force = top_.modes.LastForce();
        if (d_.bottomShare > 0.0)
            force += d_.bottomResidual * bottom_.modes.LastForce();
        const double res = residual_.Process(force);

        l += res;
        r += res;
        if (d_.snareLevel > 0.0)
        {
            const double surface = d_.snareOnTop || !d_.bottom ? top_.modes.Probe() : bottom_.modes.Probe();
            const double buzz = snareGain_ * snare_.Process(surface);
            l += buzz;
            r += buzz;
        }
        if (d_.jingles > 0)
        {
            double jl = 0.0, jr = 0.0;
            jingles_.Process(force, jl, jr);
            l += jingleGain_ * jl;
            r += jingleGain_ * jr;
        }
        if (d_.shellModes > 0)
        {
            const double push = (force + pressure * shellArea_) * d_.shellDrive / fs_;
            if (push != 0.0)
                for (int k = 0; k < shell_.modes.Count(); ++k)
                    shell_.modes.Kick(k, push);
            shell_.modes.Step(0.0, l, r);
        }
        left += l;
        right += r;
    }

    static bool SameCircle(const CircularSpec& a, const CircularSpec& b)
    {
        return a.radius == b.radius && a.sigma == b.sigma && a.f01 == b.f01 && a.air == b.air &&
               a.t60Low == b.t60Low && a.t60High == b.t60High && a.monopole == b.monopole &&
               a.fMax == b.fMax && a.maxModes == b.maxModes && a.harmonic == b.harmonic &&
               a.ehEff == b.ehEff && a.seed == b.seed;
    }
    static bool SameStructure(const DrumDesign& a, const DrumDesign& b)
    {
        if (a.rect != b.rect || a.bottom != b.bottom)
            return false;
        if (a.rect ? (a.tapa.f11 != b.tapa.f11) : !SameCircle(a.top, b.top))
            return false;
        if (a.bottom && !SameCircle(a.bot, b.bot))
            return false;
        if (a.cavityVolume != b.cavityVolume || a.portArea != b.portArea || a.portLength != b.portLength)
            return false;
        if (a.jingles != b.jingles || a.shellModes != b.shellModes)
            return false;
        for (int i = 0; i < a.shellModes; ++i)
            if (a.shellHz[i] != b.shellHz[i])
                return false;
        return true;
    }

    // What changes on the ringing drum: decays, stroke, extras' levels.
    void ApplyDetails(const DrumDesign& d)
    {
        d_ = d;
        top_.SetRestingHand(d.restU, d.restV, d.restPatch, d.restGrip);
        for (int k = 0; k < top_.Modes(); ++k)
            top_.modes.SetT60(k, top_.DecayFor(k, d.muffle, top_.modes.Mass(k)));
        top_.modes.Finalize();
        if (d.bottom)
        {
            for (int k = 0; k < bottom_.Modes(); ++k)
                bottom_.modes.SetT60(k, bottom_.BaseT60(k) * d.bottomMuffle);
            bottom_.modes.Finalize();
        }
        // Wires and shell are set against the head's fundamental: what it
        // radiates per newton second of stroke.
        const double head = HeadPerImpulse();
        snare_.Set(d.snareLevel > 0.0 ? 1.0 : 0.0, d.snareTension, d.snareScale, d.snareVoicing);
        snareGain_ = d.snareLevel * head * kWireImpulse;
        jingleGain_ = d.jingleLevel;
        for (int i = 0; i < shell_.modes.Count(); ++i)
        {
            // shellGain: a shell mode's peak against the fundamental's for
            // the same push.
            shell_.modes.SetT60(i, d.shellT60[i]);
            const double omega = shell_.modes.BaseOmega(i) * fs_;
            const double left = d.shellGain[i] * head * kShellMass / omega;
            shell_.modes.SetRadiation(i, left, left * 0.9);
        }
        shell_.modes.Finalize();
        UpdateResidualGain();
    }

    double HeadPerImpulse() const
    {
        if (top_.Modes() == 0)
            return 0.0;
        const double omega = top_.modes.BaseOmega(0) * fs_;
        return pmath::Abs(top_.modes.RadiationLeft(0)) / (top_.modes.Mass(0) * omega);
    }

    void UpdateResidualGain()
    {
        if (!d_.rect && d_.top.rayleigh)
        {
            // Heard by their far field, the modes above the built ones sum to
            // the mass law: a point force F on a head of surface density
            // sigma radiates as a volume acceleration F / sigma (an infinite
            // membrane or plate below coincidence, Cremer and Heckl 6.6). In
            // the far-field units above that is F / (sigma A), flat in
            // frequency; the residual spreads it over its taps.
            const double massLaw = 1.0 / (top_.Density() * top_.Area());
            residual_.SetGain(d_.residualLevel * massLaw / pmath::Sqrt(residual_.TapEnergy()));
            return;
        }
        // The residual matches the density of the modes it stands for.
        const double toHz = pmath::Min(14000.0, 0.45 * fs_);
        const double between = top_.ModesBetween(toHz);
        const double gain = d_.residualLevel * top_.HighModeResponse() * pmath::Sqrt(0.5 * between / residual_.TapsPerSample()) / fs_;
        residual_.SetGain(between > 0.0 ? gain : 0.0);
    }

    void Build(const DrumDesign& d)
    {
        d_ = d;
        if (d.rect)
            top_.BuildRect(d.tapa);
        else
            top_.BuildCircular(d.top, *bessel_);
        top_.modes.SetPressureSign(1.0);
        if (d.snareOnTop || d.rect)
            top_.SetProbe(d.snareU, d.snareV);
        if (d.bottom)
        {
            bottom_.BuildCircular(d.bot, *bessel_);
            bottom_.modes.SetPressureSign(-1.0);
            bottom_.SetProbe(d.snareU, d.snareV);
        }
        if (squeezeNow_ != 1.0)
        {
            // A new pitch under a squeeze that is still held.
            top_.modes.SetTuneRatio(squeezeNow_);
            bottom_.modes.SetTuneRatio(squeezeNow_);
        }

        const double area = d.rect ? d.tapa.width * d.tapa.height : pmath::kPi * d.top.radius * d.top.radius;
        stiffness_ = d.cavityVolume > 0.0 ? kAirDensity * kSoundSpeed * kSoundSpeed / d.cavityVolume : 0.0;
        hasPort_ = stiffness_ > 0.0 && d.portArea > 0.0;
        if (hasPort_)
        {
            port_.modes.ClearModes();
            const double mass = kAirDensity * d.portArea * d.portLength;
            const int k = port_.modes.AddMode(2.0, d.portT60, mass, d.portArea, 0.0);
            port_.modes.SetProbe(k, 1.0);
            port_.modes.SetPressureSign(-1.0);
            port_.modes.Finalize();
            portWeight_ = d.portRad * d.portArea / area;
        }
        z1_ = z2_ = 0.0;
        shellArea_ = area * 0.05;

        residual_.Prepare(fs_, top_.TopHz(), d.residualT60, 0.0, seed_ * 3u + 11u);
        if (d.jingles > 0)
            jingles_.Build(d.jingles, d.jingleHz, d.jingleT60, d.jingleShake, 1.0, seed_ * 5u + 3u);
        shell_.modes.ClearModes();
        for (int i = 0; i < d.shellModes; ++i)
            shell_.modes.AddMode(d.shellHz[i], d.shellT60[i], kShellMass);
        ApplyDetails(d);
    }

    DrumDesigner designer_;
    const BesselTable* bessel_ = nullptr;
    double fs_ = 48000.0;
    std::uint32_t seed_ = 1;
    DrumDesign d_;
    Surface top_, bottom_, port_, shell_;
    Residual residual_;
    SnareWires snare_;
    Jingles jingles_;
    static constexpr double kShellMass = 0.4;     // kg per shell mode
    static constexpr double kWireImpulse = 0.02;  // N s: the wires' buzz at level 1 sounds like a stroke of this
    XorShift32Noise noise_;
    int next_ = 0;
    bool hasPort_ = false;
    double stiffness_ = 0.0, portWeight_ = 0.0, shellArea_ = 0.0, z1_ = 0.0, z2_ = 0.0;
    double snareGain_ = 0.0, jingleGain_ = 0.0;
    double squeezeNow_ = 1.0;
    int squeezeClock_ = 0;
};

// Resting-hand grip for a Damp knob (N s / m).
double DampGrip(double p) { return p <= 0.0 ? 0.0 : 60.0 * p * p; }

void DesignKick(const double* p, DrumDesign& d)
{
    // 22 x 16 in bass drum: mylar batter, front head with a port.
    d.top.radius = 0.279;
    d.top.sigma = 0.36;
    d.top.f01 = LogLerp(39.0, 78.0, p[0]);
    d.top.t60Low = 1.5;
    d.top.t60High = 0.12;
    d.top.monopole = 0.6;
    d.top.fMax = 1600.0;
    d.top.maxModes = 150;
    d.top.ehEff = 1.43e6;
    d.top.seed = 101;
    d.muffle = LogLerp(1.4, 0.10, p[1]);
    const Striker felt = [] {
        Striker s;
        s.mass = 0.11; s.stiffness = 1.0e9; s.exponent = 2.5; s.hysteresis = 0.6;
        s.patch = 0.030; s.vMin = 0.7; s.vMax = 4.5;
        return s;
    }();
    const Striker plastic = [] {
        Striker s;
        s.mass = 0.11; s.stiffness = 6.0e9; s.exponent = 1.5; s.hysteresis = 0.15;
        s.patch = 0.016; s.vMin = 0.7; s.vMax = 4.5;
        return s;
    }();
    d.striker = Blend(felt, plastic, p[2]);
    d.hitU = 0.08;
    d.jitterU = 0.02;
    const double reso = p[3];
    if (reso > 0.15)
    {
        d.bottom = true;
        d.bot = d.top;
        d.bot.sigma = 0.30;
        d.bot.f01 = d.top.f01 * 1.08;
        d.bot.t60Low = 1.4;
        d.bot.seed = 102;
        d.bot.nearRad = 0.0;
        d.bottomMuffle = LogLerp(0.5, 1.0, (reso - 0.15) / 0.85);
        d.cavityVolume = pmath::kPi * 0.279 * 0.279 * 0.406;
        const double t = (reso - 0.15) / 0.85;
        // A 5 in port at the low end of the range closing to a sealed head.
        d.portArea = t < 0.95 ? LogLerp(0.0127, 0.0012, t / 0.95) : 0.0;
        d.portLength = 0.003 + 0.85 * pmath::Sqrt(d.portArea / pmath::kPi);
        d.portT60 = 0.25;
    }
    d.residualLevel = 0.4;
    d.residualT60 = 0.04;
    d.shellModes = 4;
    const double hz[4] = {190.0, 330.0, 520.0, 760.0};
    for (int i = 0; i < 4; ++i)
    {
        d.shellHz[i] = hz[i];
        d.shellT60[i] = 0.15;
        d.shellGain[i] = 0.2;
    }
}

void DesignSnare(const double* p, DrumDesign& d)
{
    // 14 x 5.5 in: coated batter, thin snare-side head, wires under it.
    d.top.radius = 0.178;
    d.top.sigma = 0.29;
    d.top.f01 = LogLerp(165.0, 300.0, p[0]);
    d.top.t60Low = 0.8;
    d.top.t60High = 0.14;
    d.top.monopole = 0.45;
    d.top.fMax = 5000.0;
    d.top.maxModes = 190;
    d.top.ehEff = 1.43e6;
    d.top.seed = 201;
    d.top.rayleigh = true;
    d.top.micHeight = 0.05;
    d.bottom = true;
    d.bot = d.top;
    d.bot.sigma = 0.09;
    d.bot.f01 = d.top.f01 * 1.45;
    d.bot.t60Low = 0.5;
    d.bot.fMax = 3500.0;
    d.bot.maxModes = 90;
    d.bot.nearRad = 0.05;
    d.bot.seed = 202;
    d.bot.rayleigh = true;
    d.cavityVolume = pmath::kPi * 0.178 * 0.178 * 0.14;
    d.muffle = LogLerp(1.0, 0.12, p[2]);
    d.striker = Stick();
    d.hitU = Lerp(0.05, 0.88, p[3]);
    d.jitterU = 0.03;
    const double snares = p[1];
    d.snareLevel = snares < 0.02 ? 0.0 : Lerp(0.5, 1.3, snares);
    d.snareTension = Lerp(0.85, 0.1, snares);
    d.snareScale = 0.5;
    d.snareVoicing = 1;
    d.bottomMuffle = snares < 0.02 ? 1.0 : Lerp(0.85, 0.6, snares); // wires load the snare head
    d.residualLevel = 0.2;
    d.residualT60 = 0.06;
    d.shellModes = 5;
    const double hz[5] = {540.0, 870.0, 1310.0, 1850.0, 2500.0};
    for (int i = 0; i < 5; ++i)
    {
        d.shellHz[i] = hz[i];
        d.shellT60[i] = 0.12;
        d.shellGain[i] = 0.2;
    }
}

void DesignTom(const double* p, DrumDesign& d)
{
    const double radius = LogLerp(0.127, 0.203, p[0]);
    d.top.radius = radius;
    d.top.sigma = 0.30;
    d.top.f01 = LogLerp(140.0, 72.0, p[0]) * Tune(p[1], 10.0);
    // Decays and glide set against six recorded toms (Freesound CC0 111661,
    // 221484, 378378, 529546, 809330, 809399): each band's decay sits in their
    // range up to 2 kHz, and a firm stroke starts about 5 % sharp.
    d.top.t60Low = 3.5;
    d.top.t60High = 0.35;
    d.top.monopole = 0.5;
    d.top.fMax = 3500.0;
    d.top.maxModes = 170;
    d.top.ehEff = 6.0e6;
    d.top.seed = 301;
    d.top.rayleigh = true;
    d.top.micHeight = 0.008;
    d.bottom = true;
    d.bot = d.top;
    d.bot.sigma = 0.25;
    d.bot.f01 = d.top.f01 * 1.06;
    d.bot.maxModes = 80;
    d.bot.fMax = 2000.0;
    d.bot.nearRad = 0.0;
    d.bot.seed = 302;
    // The resonant head is driven only through the air and moves far less
    // than the batter, so its own glide is left out. With both heads gliding
    // through the stiff air of a small shell, the two retunes pumped each
    // other into a self-sustained ring at size 0 with the head open.
    d.bot.ehEff = 0.0;
    d.cavityVolume = pmath::kPi * radius * radius * LogLerp(0.20, 0.40, p[0]);
    d.muffle = LogLerp(1.0, 0.15, p[2]);
    d.striker = Blend(Stick(), FeltMallet(), p[3]);
    d.hitU = 0.25;
    d.residualLevel = 1.0;
    d.residualT60 = 0.06;
}

void DesignConga(const double* p, DrumDesign& d)
{
    // Rawhide on a 75 cm stave shell open at the bottom: the air column
    // below the head is its quarter-wave resonance, lumped as a port.
    const double radius = LogLerp(0.124, 0.160, p[3]);
    d.top.radius = radius;
    d.top.sigma = 0.50;
    d.top.f01 = LogLerp(240.0, 165.0, p[3]) * Tune(p[0], 10.0);
    d.top.t60Low = 1.0;
    d.top.t60High = 0.09;
    d.top.monopole = 0.45;
    d.top.fMax = 3500.0;
    d.top.maxModes = 160;
    d.top.ehEff = 3.6e5;
    d.top.seed = 601;
    const double length = 0.75;
    d.cavityVolume = pmath::kPi * radius * radius * length * 0.85;
    d.portArea = pmath::kPi * 0.105 * 0.105;
    d.portLength = 0.4 * length;
    d.portT60 = 0.3;
    d.portRad = 1.0;
    const Stroke s = HandStroke(p[1], radius / 0.14);
    d.striker = s.striker;
    d.hitU = s.u;
    d.restU = 0.55;
    d.restGrip = DampGrip(p[2]);
    d.residualLevel = 0.25;
    d.residualT60 = 0.04;
    d.shellModes = 4;
    const double hz[4] = {310.0, 560.0, 890.0, 1300.0};
    for (int i = 0; i < 4; ++i)
    {
        d.shellHz[i] = hz[i];
        d.shellT60[i] = 0.10;
        d.shellGain[i] = 0.15;
    }
}

void DesignBongo(const double* p, DrumDesign& d)
{
    const double radius = LogLerp(0.090, 0.108, p[3]);
    d.top.radius = radius;
    d.top.sigma = 0.35;
    d.top.f01 = LogLerp(430.0, 320.0, p[3]) * Tune(p[0], 10.0);
    d.top.t60Low = 0.6;
    d.top.t60High = 0.07;
    d.top.monopole = 0.5;
    d.top.fMax = 6000.0;
    d.top.maxModes = 160;
    d.top.ehEff = 3.0e5;
    d.top.seed = 701;
    const double length = 0.15;
    d.cavityVolume = pmath::kPi * radius * radius * length;
    d.portArea = pmath::kPi * 0.085 * 0.085;
    d.portLength = 0.4 * length + 0.05;
    d.portT60 = 0.08;
    const Stroke s = HandStroke(p[1], radius / 0.14);
    d.striker = s.striker;
    d.hitU = s.u;
    d.restU = 0.55;
    d.restGrip = DampGrip(p[2]);
    d.residualLevel = 0.25;
    d.residualT60 = 0.03;
}


void DesignDarbuka(const double* p, DrumDesign& d)
{
    // Synthetic head on a goblet; the shell is clay or spun aluminium. As
    // the djembe: the head's piston modes radiate their energy away, the
    // goblet's air (near 97 Hz) is the doum.
    d.top.radius = 0.110;
    d.top.sigma = 0.25;
    d.top.f01 = 300.0 * Tune(p[0], 10.0);
    d.top.t60Low = 0.9;
    d.top.t60High = 0.12;
    d.top.radiationLoss = true;
    d.top.rayleigh = true;
    // Fitted with portRad and portT60 to four recorded strokes (Freesound
    // CC0 381442, 268709 doum; 691753, 757913 tek and ka).
    d.top.micHeight = 0.02;
    d.top.fMax = 6000.0;
    d.top.maxModes = 170;
    d.top.ehEff = 1.1e6;
    d.top.seed = 901;
    d.cavityVolume = 0.0045;
    d.portArea = 0.00636;
    d.portLength = 0.215;
    d.portT60 = 0.5;
    d.portRad = 0.5;
    // doum (flat hand near the centre), tek (fingertip at the rim), ka/slap.
    const double st = p[1];
    if (st <= 0.5)
    {
        const double t = st / 0.5;
        Striker flat = Blend(Palm(), Fingers(), 0.5);
        flat.patch = 0.03;
        d.striker = Blend(flat, Fingertip(), t);
        d.hitU = Lerp(0.0, 0.93, t);
    }
    else
    {
        const double t = (st - 0.5) / 0.5;
        d.striker = Blend(Fingertip(), SlapHand(), t);
        d.hitU = Lerp(0.93, 0.65, t);
    }
    d.restU = 0.6;
    d.restGrip = DampGrip(p[2]);
    d.residualLevel = 0.5;
    d.residualT60 = 0.05;
    const double body = p[3];
    d.shellModes = 6;
    const double hz[6] = {1180.0, 1720.0, 2460.0, 3310.0, 4270.0, 5600.0};
    for (int i = 0; i < 6; ++i)
    {
        d.shellHz[i] = hz[i];
        d.shellT60[i] = LogLerp(0.05, 1.1, body) * (1.0 - 0.1 * i);
        d.shellGain[i] = LogLerp(0.02, 1.0, body);
    }
    d.shellDrive = 1.0;
}

void DesignTaiko(const double* p, DrumDesign& d)
{
    // Thick cowhide pegged to a keyaki barrel, both ends, coupled by the air.
    const double size = p[0];
    const double radius = LogLerp(0.16, 0.55, size);
    d.top.radius = radius;
    d.top.sigma = LogLerp(1.0, 2.6, size);
    // Shime near 400 Hz, a nagado near 65 Hz (three recorded nagado strokes,
    // Freesound CC0 486140, 486141, 801857: 56-61 Hz), o-daiko near 45 Hz.
    d.top.f01 = LogLerp(250.0, 28.0, pmath::Pow(size, 0.7)) * Tune(p[1], 10.0);
    d.top.t60Low = LogLerp(1.5, 5.0, size);
    // The recorded strokes still ring at 1-2 kHz a fifth of a second on.
    d.top.t60High = 0.2;
    d.top.monopole = 0.55;
    d.top.radiationLoss = true;
    d.top.fMax = 4000.0;
    d.top.maxModes = 300;
    d.top.ehEff = 7.7e5;
    d.top.seed = 1001;
    d.bottom = true;
    d.bot = d.top;
    d.bot.f01 = d.top.f01 * 1.03;
    d.bot.maxModes = 90;
    d.bot.fMax = 1500.0;
    d.bot.seed = 1002;
    d.bot.nearRad = 0.0;
    d.cavityVolume = pmath::kPi * radius * radius * LogLerp(0.12, 1.1, size) * 1.25;
    const Striker light = [] {
        Striker s;
        s.mass = 0.05; s.stiffness = 3.0e7; s.exponent = 2.0; s.hysteresis = 0.3;
        s.patch = 0.010; s.vMin = 1.5; s.vMax = 12.0;
        return s;
    }();
    const Striker heavy = [] {
        Striker s;
        s.mass = 0.13; s.stiffness = 3.0e8; s.exponent = 2.0; s.hysteresis = 0.12;
        s.patch = 0.013; s.vMin = 1.5; s.vMax = 12.0;
        return s;
    }();
    d.striker = Blend(light, heavy, p[2]);
    d.hitU = Lerp(0.0, 0.9, p[3]);
    d.jitterU = 0.04;
    d.residualLevel = 0.2;
    d.residualT60 = 0.06;
    d.shellModes = 4;
    const double hz[4] = {230.0, 410.0, 640.0, 930.0};
    for (int i = 0; i < 4; ++i)
    {
        d.shellHz[i] = hz[i] * LogLerp(1.6, 0.6, size);
        d.shellT60[i] = 0.2;
        d.shellGain[i] = 0.15;
    }
}

void DesignTabla(const double* p, DrumDesign& d)
{
    // The dayan: the syahi's loading makes the modes nearly harmonic
    // (Raman 1934: (0,1), (1,1), (2,1)+(0,2), (3,1)+(1,2), ...).
    d.top.radius = 0.072;
    d.top.sigma = 0.6;
    // Three recorded dayan strokes (Freesound CC0 418377, 689550, 130428)
    // sound 346-348 Hz, or 853 Hz for a high-tuned na.
    d.top.f01 = 340.0 * Tune(p[0], 10.0);
    d.top.harmonic = 0.985 * p[3];
    d.top.jitter = 0.002;
    d.top.t60Low = 1.2;
    // Their partials above the third harmonic sit 24 dB or more down.
    d.top.t60High = 0.15;
    d.top.monopole = 0.45;
    d.top.fMax = 6000.0;
    d.top.maxModes = 150;
    d.top.split = 0.002;
    d.top.ehEff = 2.0e5;
    d.top.seed = 1101;
    // Tun (centre, open), tin (maidan), na (kinar, ring finger resting).
    const double st = p[1];
    Striker index = Fingertip();
    index.mass = 0.010;
    index.patch = 0.005;
    d.striker = index;
    if (st <= 0.5)
        d.hitU = Lerp(0.12, 0.78, st / 0.5);
    else
        d.hitU = Lerp(0.78, 0.95, (st - 0.5) / 0.5);
    d.jitterU = 0.015;
    const double ring = st > 0.5 ? (st - 0.5) / 0.5 : 0.0;
    d.restU = 0.52;
    d.restV = 3.14159 * 0.5;
    d.restPatch = 0.006;
    d.restGrip = 1.2 * ring + DampGrip(p[2]);
    d.residualLevel = 0.2;
    d.residualT60 = 0.04;
}

void DesignCajon(const double* p, DrumDesign& d)
{
    // 3 mm plywood tapa over a 30 x 30 x 46 cm box with a rear port; guitar
    // strings or snare wires touch the tapa's upper part.
    d.rect = true;
    d.tapa.width = 0.30;
    d.tapa.height = 0.46;
    d.tapa.sigma = 1.8;
    d.tapa.f11 = 105.0 * Tune(p[0], 8.0);
    d.tapa.aspect = 0.55;
    d.tapa.t60Low = 0.45;
    d.tapa.t60High = 0.05;
    d.tapa.fMax = 5000.0;
    d.tapa.maxModes = 150;
    d.tapa.seed = 1201;
    d.cavityVolume = 0.041;
    d.portArea = 0.0113;
    d.portLength = 0.114;
    d.portT60 = 0.3;
    const double st = p[1];
    if (st <= 0.5)
    {
        const double t = st / 0.5;
        d.striker = Blend(Palm(), Fingers(), t);
        d.hitV = Lerp(0.5, 0.82, t);
    }
    else
    {
        const double t = (st - 0.5) / 0.5;
        d.striker = Blend(Fingers(), SlapHand(), t);
        d.hitV = Lerp(0.82, 0.94, t);
    }
    d.striker.holdSeconds = 0.0;
    d.hitU = 0.5;
    d.jitterU = 0.06;
    d.jitterV = 0.02;
    d.restU = 0.25;
    d.restV = 0.5;
    d.restPatch = 0.05;
    d.restGrip = DampGrip(p[2]) * 3.0;
    d.snareLevel = p[3] < 0.02 ? 0.0 : Lerp(0.3, 1.4, p[3]);
    d.snareTension = Lerp(0.7, 0.2, p[3]);
    d.snareScale = 0.25;
    d.snareOnTop = true;
    d.snareU = 0.5;
    d.snareV = 0.88;
    d.residualLevel = 1.0;
    d.residualT60 = 0.04;
}

void DesignFrameDrum(const double* p, DrumDesign& d)
{
    // A 40 cm goatskin frame, open behind; jingles in the frame turn it into
    // a tambourine.
    d.top.radius = 0.20;
    d.top.sigma = 0.25;
    d.top.f01 = 105.0 * Tune(p[0], 10.0);
    d.top.air = 2.0;
    d.top.t60Low = 0.6;
    d.top.t60High = 0.10;
    d.top.monopole = 0.4;
    d.top.fMax = 3000.0;
    d.top.maxModes = 180;
    d.top.ehEff = 4.0e5;
    d.top.seed = 1301;
    const double st = p[1];
    Striker flat = Fingers();
    flat.patch = 0.025;
    d.striker = Blend(flat, Fingertip(), st);
    d.hitU = Lerp(0.15, 0.93, st);
    d.restU = 0.6;
    d.restGrip = DampGrip(p[2]);
    d.residualLevel = 0.25;
    d.residualT60 = 0.04;
    d.jingles = p[3] > 0.01 ? 10 : 0;
    d.jingleHz = 2700.0;
    d.jingleT60 = 0.35;
    d.jingleShake = 0.08;
    d.jingleLevel = 0.25 * p[3];
}

// ---------------------------------------------------------------------------
// Metal plates: cymbals, hi-hats and gongs. Thin plates whose many modes
// trade energy through their large-amplitude stiffening.

struct MetalDesign
{
    CircularSpec plate;
    bool second = false;
    CircularSpec bottom;
    Striker striker;
    double hitU = 0.8, jitterU = 0.02;
    double t60Factor = 1.0;
    double nonlinear = 0.0;  // dimensionless bloom amount
    double bend = 0.0;       // relative pitch shift at a reference stroke's energy
    double chatter = 0.0;    // hi-hat plates touching
    double residualLevel = 1.0, residualT60 = 0.4;
};

using MetalDesigner = void (*)(const double* p, MetalDesign& d);

class Metal final : public Instrument
{
public:
    explicit Metal(MetalDesigner designer) : designer_(designer) {}

    void Prepare(double fs, std::uint32_t seed, const double* p, const BesselTable& bessel) override
    {
        fs_ = fs;
        seed_ = seed;
        bessel_ = &bessel;
        plate_.Prepare(fs);
        bottom_.Prepare(fs);
        noise_.Seed(seed * 17u + 3u);
        MetalDesign d;
        designer_(p, d);
        Build(d);
    }

    bool Update(const double* p) override
    {
        MetalDesign d;
        designer_(p, d);
        const bool same = d.plate.radius == d_.plate.radius && d.plate.f01 == d_.plate.f01 &&
                          d.plate.sigma == d_.plate.sigma && d.second == d_.second &&
                          (!d.second || d.bottom.f01 == d_.bottom.f01);
        if (!same)
            return false;
        ApplyDetails(d);
        return true;
    }

    void Bend(double ratio) override
    {
        plate_.modes.Bend(ratio);
        bottom_.modes.Bend(ratio);
    }

    void Strike(double velocity) override
    {
        const int s = next_;
        next_ ^= 1;
        const double u = pmath::Clamp(d_.hitU + d_.jitterU * noise_.Bipolar(), 0.02, 0.98);
        plate_.SetHit(s, u, 0.3 * noise_.Bipolar(), d_.striker.patch);
        plate_.modes.Finalize();
        // See the Drum's: the mass-law residual is not filtered by the patch.
        residual_.SetPatchCutoff(d_.plate.rayleigh ? 0.45 * fs_ : plate_.FrequencyAt(2.2 / d_.striker.patch));
        const double vel = pmath::Clamp(velocity * (1.0 + 0.03 * noise_.Bipolar()), 0.0, 1.0);
        plate_.modes.Strike(s, d_.striker.Setup(vel));
        if (d_.striker.holdSeconds > 0.0)
            plate_.modes.Hold(s, d_.striker.holdForce, d_.striker.holdGrip, d_.striker.holdSeconds);
    }

    void Process(double& left, double& right) override
    {
        double l = 0.0, r = 0.0;
        if (d_.chatter > 0.0 && !plate_.modes.Sleeping())
        {
            // The plates touch at random where they meet: each touch is an
            // impulse on both, opposite in sign, at a rate the motion sets.
            if (++chatterClock_ >= 16)
            {
                chatterClock_ = 0;
                energy_ = plate_.modes.Energy() + (d_.second ? bottom_.modes.Energy() : 0.0);
            }
            const double level = pmath::Sqrt(energy_ / eRef_);
            const double rate = d_.chatter * 9000.0 * pmath::Min(1.0, level);
            if (level > 1.0e-4 && noise_.Unit() < rate / fs_)
            {
                const int j = static_cast<int>(noise_.Unit() * kRing) % kRing;
                const double impulse = chatterImpulse_ * level * (0.2 + noise_.Unit());
                plate_.modes.KickPattern(ring_[j], impulse);
                if (d_.second)
                    bottom_.modes.KickPattern(ringBottom_[j], -impulse);
            }
        }
        plate_.modes.Step(0.0, l, r);
        if (d_.second)
            bottom_.modes.Step(0.0, l, r);
        const double res = residual_.Process(plate_.modes.LastForce());
        l += res;
        r += res;
        left += l;
        right += r;
    }

private:
    static constexpr int kRing = 6;

    void Build(const MetalDesign& d)
    {
        d_ = d;
        plate_.BuildCircular(d.plate, *bessel_);
        if (d.second)
            bottom_.BuildCircular(d.bottom, *bessel_);
        const int n = plate_.Modes();
        for (int j = 0; j < kRing; ++j)
        {
            const double angle = pmath::kTwoPi * j / kRing;
            for (int k = 0; k < kMaxModes; ++k)
            {
                ring_[j][k] = k < n ? plate_.Shape(k, 0.97, angle) : 0.0;
                ringBottom_[j][k] = (d.second && k < bottom_.Modes()) ? bottom_.Shape(k, 0.97, angle) : 0.0;
            }
        }
        residual_.Prepare(fs_, plate_.TopHz(), d.residualT60, 0.0, seed_ * 3u + 29u);
        ApplyDetails(d);
    }

    void ApplyDetails(const MetalDesign& d)
    {
        d_ = d;
        const int n = plate_.Modes();
        for (int k = 0; k < n; ++k)
            plate_.modes.SetT60(k, plate_.BaseT60(k) * d.t60Factor);
        // A reference stroke's energy: a quarter of the striker's at 70 %
        // of its top speed.
        const double vRef = 0.7 * d.striker.vMax;
        eRef_ = 0.25 * 0.5 * d.striker.mass * vRef * vRef;
        // Only modes below fs/4 take part: there the explicit step has room
        // for the cubic's stiffness, while the top octave still rings from
        // the stroke itself.
        int coupled = 0;
        for (int k = 0; k < n; ++k)
            coupled += plate_.modes.BaseOmega(k) < 0.25 * pmath::kTwoPi ? 1 : 0;
        SetupRandom rng(d.plate.seed * 7 + 1);
        const double norm = 1.0 / pmath::Sqrt(static_cast<double>(pmath::Max(coupled, 1)));
        for (int j = 0; j < kProjections; ++j)
            for (int k = 0; k < n; ++k)
            {
                const double omega = plate_.modes.BaseOmega(k) * fs_;
                const double c = (rng.Unit() < 0.5 ? -1.0 : 1.0) * (0.5 + rng.Unit()) * pmath::Sqrt(plate_.modes.Mass(k)) * omega * norm;
                const bool low = plate_.modes.BaseOmega(k) < 0.25 * pmath::kTwoPi;
                plate_.modes.SetProjection(j, k, d.nonlinear > 0.0 && low ? c : 0.0);
            }
        // V = g/4 S^4. A stroke of energy E leaves S^2 ~ E / n, so g = 4 n^2 a / E_ref
        // makes the coupling hold about a share `a` of a reference stroke's energy.
        const double g = 4.0 * coupled * coupled * d.nonlinear / eRef_;
        plate_.modes.SetNonlinear(g);
        if (d.bend != 0.0)
        {
            for (int k = 0; k < n; ++k)
            {
                const double omega = plate_.modes.BaseOmega(k) * fs_;
                plate_.modes.SetStrain(k, 0.5 * plate_.modes.Mass(k) * omega * omega / eRef_);
            }
            plate_.modes.SetGlide(2.0 * d.bend, 1.25);
        }
        else
            plate_.modes.SetGlide(0.0, 1.0);
        plate_.modes.Finalize();

        if (d.second)
        {
            for (int k = 0; k < bottom_.Modes(); ++k)
                bottom_.modes.SetT60(k, bottom_.BaseT60(k) * d.t60Factor);
            bottom_.modes.Finalize();
        }
        // A touch carries a share of the reference stroke's momentum.
        chatterImpulse_ = 0.02 * d.striker.mass * vRef;

        if (d.plate.rayleigh)
        {
            // As a drum head's: the modes above the built ones sum to the
            // mass law, F / (sigma A) in the far-field units, flat in
            // frequency up to coincidence (Cremer and Heckl 6.6).
            residual_.SetGain(d.residualLevel / (plate_.Density() * plate_.Area()) / pmath::Sqrt(residual_.TapEnergy()));
            return;
        }
        const double toHz = pmath::Min(16000.0, 0.45 * fs_);
        const double between = plate_.ModesBetween(toHz);
        const double gain = d.residualLevel * plate_.HighModeResponse() * pmath::Sqrt(0.5 * between / residual_.TapsPerSample()) / fs_;
        residual_.SetGain(between > 0.0 ? gain : 0.0);
    }

    MetalDesigner designer_;
    const BesselTable* bessel_ = nullptr;
    double fs_ = 48000.0;
    std::uint32_t seed_ = 1;
    MetalDesign d_;
    Surface plate_, bottom_;
    Residual residual_;
    XorShift32Noise noise_;
    int next_ = 0, chatterClock_ = 0;
    double eRef_ = 1.0, energy_ = 0.0, chatterImpulse_ = 0.0;
    double ring_[kRing][kMaxModes] {}, ringBottom_[kRing][kMaxModes] {};
};

Striker CymbalStick(double p)
{
    // Tip of a hickory stick to a yarn mallet.
    Striker tip = Stick();
    tip.vMax = 12.0;
    Striker mallet;
    mallet.mass = 0.04; mallet.stiffness = 3.0e9; mallet.exponent = 2.5; mallet.hysteresis = 0.6;
    mallet.patch = 0.016; mallet.vMin = 0.8; mallet.vMax = 8.0;
    return Blend(tip, mallet, p);
}

void DesignCymbal(const double* p, MetalDesign& d)
{
    const double size = p[0];
    d.plate.plate = true;
    d.plate.radius = LogLerp(0.178, 0.279, size);
    d.plate.sigma = 7850.0 * 0.0011;
    d.plate.f01 = LogLerp(260.0, 120.0, size);
    // Decays per band from the Iowa MIS 21 in ride (mf, ff) and 18 in crash
    // (ff): T60 about 6-12 s at 0.5-1 kHz, 2.5-3 s at 4 kHz, under 0.5 s at
    // 16 kHz, where the thin bronze nears coincidence and radiates its modes
    // away.
    d.plate.t60Low = LogLerp(6.0, 10.0, size);
    d.plate.t60High = LogLerp(2.5, 3.0, size);
    d.plate.t60Top = 0.4;
    // Heard by its far field from a microphone over the bow: no near term.
    d.plate.rayleigh = true;
    d.plate.monopole = 1.0;
    // Above 8 kHz the mass-law residual stands for the modes.
    d.plate.fMax = 8000.0;
    d.plate.maxModes = 300;
    d.plate.jitter = 0.03;
    d.plate.split = 0.01;
    d.plate.monopoleRad = 0.6;
    d.plate.multipoleRad = 1.0;
    d.plate.nearRad = 0.0;
    d.plate.seed = 501;
    d.striker = CymbalStick(p[3]);
    d.hitU = Lerp(0.1, 0.97, p[2]);
    d.nonlinear = LogLerp(0.004, 0.03, p[1]);
    d.residualLevel = 1.0;
    d.residualT60 = 0.2;
}

void DesignHiHat(const double* p, MetalDesign& d)
{
    const double open = p[0];
    d.plate.plate = true;
    d.plate.radius = LogLerp(0.19, 0.165, p[1]);
    d.plate.sigma = 7850.0 * LogLerp(0.0008, 0.0014, p[3]);
    d.plate.f01 = LogLerp(330.0, 520.0, p[1]) * LogLerp(0.85, 1.2, p[3]);
    d.plate.t60Low = 3.0;
    d.plate.t60High = 2.0;
    d.plate.rayleigh = true;
    d.plate.fMax = 8000.0;
    d.plate.maxModes = 200;
    d.plate.jitter = 0.03;
    d.plate.split = 0.01;
    d.plate.monopoleRad = 0.6;
    d.plate.multipoleRad = 1.0;
    d.plate.nearRad = 0.0;
    d.plate.seed = 401;
    d.second = true;
    d.bottom = d.plate;
    d.bottom.f01 *= 1.12;
    d.bottom.sigma *= 1.2;
    d.bottom.maxModes = 140;
    d.bottom.seed = 402;
    d.bottom.nearRad = 0.0;
    // Closed: the plates clamped together ring about a quarter of a second
    // (four recorded closed hi-hats, Iowa MIS mf and ff and Freesound CC0
    // 378377 and 529538, fall 20 dB in 80-120 ms in every band); open, they
    // ring freely.
    d.t60Factor = LogLerp(0.1, 0.8, open);
    d.chatter = open < 0.85 ? Lerp(0.5, 1.0, open / 0.85) * (1.0 - pmath::Max(0.0, open - 0.6) / 0.25) : 0.0;
    Striker tip = Stick();
    Striker shank = Stick();
    shank.mass = 0.03;
    shank.patch = 0.010;
    shank.stiffness = 2.0e9;
    d.striker = Blend(tip, shank, p[2]);
    d.hitU = Lerp(0.55, 0.97, p[2]);
    d.nonlinear = 0.03;
    // Fitted to the same recordings, a hundred times the mass law: the
    // residual stands for the two plates clashing all round the rim, which
    // the chatter builds only in part, and puts the energy at 8-16 kHz.
    d.residualLevel = 100.0;
    // The residual is built with the hat, and the pedal reaches the ringing
    // plates through t60Factor and chatter alone, so its decay is the nearly
    // closed hat's (Open 0.1) wherever the pedal is: the residual the
    // hi-hat was chosen with (2026-12-16).
    d.residualT60 = LogLerp(0.25, 0.8, 0.1);
}


void DesignChineseGong(const double* p, MetalDesign& d)
{
    // A chau gong (tam-tam): a large, thin, nearly flat bronze plate. Bend
    // gives the Chinese opera gong's glide: down for the daluo, up for the
    // xiaoluo (Rossing and Fletcher: by up to three and two semitones).
    const double size = p[0];
    d.plate.plate = true;
    d.plate.radius = LogLerp(0.25, 0.50, size);
    d.plate.sigma = 8600.0 * 0.0018;
    // The strongest low partial falls as 1 / r^2, as a plate's does: 137 Hz
    // on a 22 in and 84 Hz on a 28 in tam-tam (Iowa MIS ff strokes).
    d.plate.f01 = LogLerp(171.0, 42.0, size);
    d.plate.t60Low = LogLerp(20.0, 40.0, size);
    // Fitted to the Iowa MIS 22 and 28 in strokes' octave bands over their
    // first 5 s: the low bands lose 10-20 dB in that time, the top ones 30-40.
    d.plate.t60High = 2.5;
    d.plate.t60Top = 1.0;
    d.plate.rayleigh = true;
    d.plate.fMax = 6000.0;
    d.plate.maxModes = 360;
    d.plate.jitter = 0.04;
    d.plate.split = 0.006;
    d.plate.monopoleRad = 0.6;
    d.plate.multipoleRad = 1.0;
    d.plate.nearRad = 0.0;
    d.plate.seed = 1601;
    Striker soft;
    soft.mass = 0.35; soft.stiffness = 3.0e7; soft.exponent = 2.5; soft.hysteresis = 0.8;
    soft.patch = 0.045; soft.vMin = 0.5; soft.vMax = 5.0;
    Striker hard;
    hard.mass = 0.25; hard.stiffness = 1.0e9; hard.exponent = 2.0; hard.hysteresis = 0.3;
    hard.patch = 0.02; hard.vMin = 0.5; hard.vMax = 5.0;
    d.striker = Blend(soft, hard, p[1]);
    // Struck halfway out, where the beater meets the low asymmetric modes as
    // well as the axial ones.
    d.hitU = 0.55;
    // A recorded stroke's 4 kHz band climbs 14-17 dB over its first half
    // second; this coupling gives 7-9. A coupling held to neighbouring
    // octaves gave the full climb, but with the falling Bend it sustained
    // itself into a steady tone, so it is not used.
    d.nonlinear = LogLerp(0.002, 0.25, p[2]);
    // Bend: 0 falls (hardening, a daluo), 0.5 none, 1 rises (softening, a
    // xiaoluo), each about as far as Rossing and Fletcher report at a firm
    // stroke: three semitones down, two up.
    d.bend = p[3] < 0.5 ? (0.5 - p[3]) * 2.0 * 0.12 : (0.5 - p[3]) * 2.0 * 0.045;
    d.residualLevel = 1.0;
    d.residualT60 = 1.2;
}

// ---------------------------------------------------------------------------
// Bars and shells with a listed set of modes: triangle, claves, woodblock.

struct ListedMode
{
    double hz, t60, mass, hitA, hitB, left, right;
};

constexpr int kBarModes = 192;

struct BarDesign
{
    int count = 0;
    ListedMode modes[kBarModes];
    Striker striker;
    double position = 0.0; // blends hitA -> hitB
    double residualLevel = 0.5, residualT60 = 0.05, residualFrom = 6000.0, residualCutoff = 12000.0;
    // A second, struck-back object (the other clave): its modes ring from
    // the contact's reaction.
    int backCount = 0;
    ListedMode back[16];
    // Air the object encloses (a pot's mouth, a log's hollow): modes pushed
    // by the stroke's force through their hitA/hitB weights, and retuned on
    // the ringing object to airTune.
    int airCount = 0;
    ListedMode air[4];
    // How fast the air's drive falls from hitA to hitB along position: 1 is
    // linear; higher keeps the air to strokes at the position-0 end (a palm
    // that seals a hole).
    double airFalloff = 1.0;
    double airTune = 1.0, airSeconds = 0.05;
};

using BarDesigner = void (*)(const double* p, BarDesign& d);

class Bar final : public Instrument
{
public:
    explicit Bar(BarDesigner designer) : designer_(designer) {}

    void Prepare(double fs, std::uint32_t seed, const double* p, const BesselTable&) override
    {
        fs_ = fs;
        seed_ = seed;
        modes_.Prepare(fs);
        back_.Prepare(fs);
        air_.Prepare(fs);
        noise_.Seed(seed * 19u + 5u);
        Set(p, true);
    }

    bool Update(const double* p) override { return Set(p, false); }

    void Bend(double ratio) override
    {
        modes_.Bend(ratio);
        back_.Bend(ratio);
        air_.Bend(ratio);
    }

    void Strike(double velocity) override
    {
        const int s = next_;
        next_ ^= 1;
        SetHit(s, pmath::Clamp(d_.position + 0.04 * noise_.Bipolar(), 0.0, 1.0));
        modes_.Finalize();
        const double vel = pmath::Clamp(velocity * (1.0 + 0.03 * noise_.Bipolar()), 0.0, 1.0);
        modes_.Strike(s, d_.striker.Setup(vel));
        if (d_.striker.holdSeconds > 0.0)
            modes_.Hold(s, d_.striker.holdForce, d_.striker.holdGrip, d_.striker.holdSeconds);
    }

private:
    // The design for p, built as a new object when `build` is true, or set
    // on the ringing one; that returns false, changing nothing, when its
    // modes would move.
    bool Set(const double* p, bool build)
    {
        BarDesign d = d_;
        designer_(p, d);
        bool same = d.count == d_.count && d.backCount == d_.backCount && d.airCount == d_.airCount;
        for (int i = 0; same && i < d.count; ++i)
            same = d.modes[i].hz == d_.modes[i].hz;
        for (int i = 0; same && i < d.backCount; ++i)
            same = d.back[i].hz == d_.back[i].hz;
        for (int i = 0; same && i < d.airCount; ++i)
            same = d.air[i].hz == d_.air[i].hz;
        if (!build && !same)
            return false;
        d_ = d;
        // A new object is built with its air as it is held: the mouth
        // already covered.
        if (build)
            airNow_ = d_.airTune;
        if (!build)
        {
            // A choke, a grip or a new stroke on the ringing object.
            for (int i = 0; i < d_.count; ++i)
            {
                modes_.SetT60(index_[i], d_.modes[i].t60);
                modes_.SetRadiation(index_[i], d_.modes[i].left, d_.modes[i].right);
            }
            for (int i = 0; i < d_.backCount; ++i)
                back_.SetT60(i, d_.back[i].t60);
            back_.Finalize();
            for (int i = 0; i < d_.airCount; ++i)
            {
                air_.SetT60(i, d_.air[i].t60);
                air_.SetRadiation(i, d_.air[i].left, d_.air[i].right);
            }
            air_.Finalize();
        }
        else
        {
            modes_.ClearModes();
            for (int i = 0; i < d_.count; ++i)
            {
                const ListedMode& m = d_.modes[i];
                index_[i] = modes_.AddMode(m.hz, m.t60, m.mass);
                if (index_[i] >= 0)
                    modes_.SetRadiation(index_[i], m.left, m.right);
            }
            back_.ClearModes();
            for (int i = 0; i < d_.backCount; ++i)
            {
                const ListedMode& m = d_.back[i];
                const int k = back_.AddMode(m.hz, m.t60, m.mass);
                if (k >= 0)
                    back_.SetRadiation(k, m.left, m.right);
            }
            back_.Finalize();
            air_.ClearModes();
            for (int i = 0; i < d_.airCount; ++i)
            {
                const ListedMode& m = d_.air[i];
                const int k = air_.AddMode(m.hz, m.t60, m.mass);
                if (k >= 0)
                    air_.SetRadiation(k, m.left, m.right);
            }
            air_.SetTuneRatio(airNow_);
            air_.Finalize();
            residual_.Prepare(fs_, d_.residualFrom, d_.residualT60, 0.0, seed_ * 3u + 41u);
        }
        SetHit(0, d_.position);
        SetHit(1, d_.position);
        modes_.Finalize();
        residual_.SetPatchCutoff(d_.residualCutoff);
        // Scaled against the listed modes' own response to an impulse.
        double sum = 0.0;
        int n = 0;
        for (int k = modes_.Count() / 2; k < modes_.Count(); ++k, ++n)
            sum += pmath::Abs(modes_.RadiationLeft(k)) * 0.5 / (modes_.Mass(k) * modes_.BaseOmega(k) * fs_);
        residual_.SetGain(n > 0 ? d_.residualLevel * (sum / n) * 6.0 / fs_ / pmath::Sqrt(residual_.TapsPerSample()) : 0.0);
        return true;
    }

public:
    void Process(double& left, double& right) override
    {
        double l = 0.0, r = 0.0;
        modes_.Step(0.0, l, r);
        const double force = modes_.LastForce();
        if (d_.backCount > 0)
        {
            if (force != 0.0)
                for (int k = 0; k < back_.Count(); ++k)
                    back_.Kick(k, -force / fs_);
            back_.Step(0.0, l, r);
        }
        if (d_.airCount > 0)
        {
            if (airNow_ != d_.airTune && ++airClock_ >= kRetuneInterval)
            {
                airClock_ = 0;
                airNow_ += (1.0 - pmath::Exp(-kRetuneInterval / (fs_ * d_.airSeconds))) * (d_.airTune - airNow_);
                if (pmath::Abs(d_.airTune - airNow_) < 1.0e-5)
                    airNow_ = d_.airTune;
                air_.Retune(airNow_);
            }
            if (force != 0.0)
                for (int i = 0; i < air_.Count(); ++i)
                    air_.Kick(i, force * airWeight_[i] / fs_);
            air_.Step(0.0, l, r);
        }
        const double res = residual_.Process(force);
        left += l + res;
        right += r + res;
    }

private:
    void SetHit(int s, double position)
    {
        for (int i = 0; i < d_.count; ++i)
        {
            const ListedMode& m = d_.modes[i];
            if (index_[i] >= 0)
                modes_.SetHit(s, index_[i], Lerp(m.hitA, m.hitB, position));
        }
        for (int i = 0; i < d_.airCount && i < 4; ++i)
            airWeight_[i] = d_.air[i].hitB + (d_.air[i].hitA - d_.air[i].hitB) * pmath::Pow(1.0 - position, d_.airFalloff);
    }

    BarDesigner designer_;
    double fs_ = 48000.0;
    std::uint32_t seed_ = 1;
    BarDesign d_;
    ModalObject modes_, back_, air_;
    Residual residual_;
    XorShift32Noise noise_;
    int index_[kBarModes] {};
    int next_ = 0, airClock_ = 0;
    double airNow_ = 1.0, airWeight_[4] {};
};

void DesignTriangle(const double* p, BarDesign& d)
{
    // A 10 mm steel rod bent into a triangle: free-free bending modes in
    // and out of its plane, split and scattered by the bends, plus torsion.
    const double length = LogLerp(0.45, 0.75, p[0]);
    const double rodMass = 7850.0 * pmath::kPi * 0.005 * 0.005 * length;
    const double cL = 5050.0, gyration = 0.0025;
    const double damp = LogLerp(1.0, 0.03, p[3]);
    // Strike point along the unbent rod: inside the corner (a third of the
    // way along) to the middle of the bottom side.
    const double u = Lerp(0.36, 0.5, p[2]);
    SetupRandom rng(1401);
    d.count = 0;
    for (int plane = 0; plane < 2; ++plane)
        for (int n = 1; n <= 30 && d.count < 90; ++n)
        {
            const double b = FreeBarBeta(n);
            double hz = b * b / (2.0 * pmath::kPi * length * length) * cL * gyration;
            hz *= (plane == 0 ? 1.0 : 1.035) * (1.0 + 0.035 * rng.Bipolar());
            if (hz > 19000.0)
                break;
            // Steel rings long; air and the holding loop take the low modes
            // first, the material the high ones.
            const double t60 = damp * (hz < 1000.0 ? LogLerp(4.0, 9.0, hz / 1000.0) : 9.0 * pmath::Pow(hz / 1000.0, -0.45));
            ListedMode& m = d.modes[d.count++];
            m.hz = hz;
            m.t60 = t60;
            m.mass = rodMass;
            const double share = plane == 0 ? Lerp(0.75, 0.95, p[2]) : Lerp(0.75, 0.35, p[2]);
            m.hitA = m.hitB = FreeBarShape(n, u) * share;
            const double eff = pmath::Min(1.0, hz / 2500.0);
            const double side = 0.3 * rng.Bipolar();
            m.left = eff * (1.0 + side);
            m.right = eff * (1.0 - side);
        }
    // Torsional modes: a harmonic series from c_T / 2L.
    for (int n = 1; n <= 6 && d.count < 96; ++n)
    {
        const double hz = n * 3200.0 / (2.0 * length) * (1.0 + 0.01 * rng.Bipolar());
        if (hz > 19000.0)
            break;
        ListedMode& m = d.modes[d.count++];
        m.hz = hz;
        m.t60 = damp * 5.0;
        m.mass = rodMass;
        m.hitA = m.hitB = 0.12 * pmath::Cos(n * pmath::kPi * u);
        m.left = m.right = 0.5;
    }
    d.striker.mass = LogLerp(0.008, 0.035, p[1]);
    d.striker.stiffness = LogLerp(5.0e9, 1.0e10, p[1]);
    d.striker.exponent = 1.5;
    d.striker.hysteresis = 0.05;
    d.striker.patch = 0.0006;
    d.striker.vMin = 0.4;
    d.striker.vMax = 5.0;
    d.position = 0.0;
    d.residualLevel = 0.3;
    d.residualT60 = 0.03;
    d.residualFrom = 8000.0;
    d.residualCutoff = 18000.0;
}

void DesignClaves(const double* p, BarDesign& d)
{
    // Two 20 cm rosewood dowels. The struck one rests on the cupped hand at
    // its nodes; the other strikes it and rings too.
    const double pitch = Tune(p[0], 10.0);
    const double wood = p[1];
    const double f1 = 2350.0 * pitch * LogLerp(0.82, 1.0, wood);
    const double t60 = LogLerp(0.07, 0.32, wood) * LogLerp(1.6, 0.35, p[2]);
    const double mass = 0.09;
    const double u = Lerp(0.5, 0.88, p[3]);
    d.count = 0;
    for (int n = 1; n <= 4; ++n)
    {
        const double b = FreeBarBeta(n);
        const double hz = f1 * b * b / (4.730040744862704 * 4.730040744862704);
        if (hz > 20000.0)
            break;
        ListedMode& m = d.modes[d.count++];
        m.hz = hz;
        m.t60 = t60 * pmath::Pow(hz / f1, -0.9);
        m.mass = mass;
        m.hitA = m.hitB = FreeBarShape(n, u);
        m.left = m.right = 1.0;
    }
    // The cupped hand's air: a soft, low resonance under the bar.
    ListedMode& cup = d.modes[d.count++];
    cup.hz = 780.0 * pitch;
    cup.t60 = 0.03;
    cup.mass = 0.02;
    cup.hitA = cup.hitB = 0.08 * LogLerp(1.0, 2.0, p[2]);
    cup.left = cup.right = 1.0;
    d.backCount = 0;
    for (int n = 1; n <= 3; ++n)
    {
        const double b = FreeBarBeta(n);
        ListedMode& m = d.back[d.backCount++];
        m.hz = f1 * 1.07 * b * b / (4.730040744862704 * 4.730040744862704);
        m.t60 = 0.5 * t60 * pmath::Pow(m.hz / f1, -0.9);
        m.mass = mass * 1.5;
        m.left = m.right = 0.6;
    }
    d.striker.mass = 0.05;
    d.striker.stiffness = 1.2e9;
    d.striker.exponent = 1.5;
    d.striker.hysteresis = 0.1;
    d.striker.patch = 0.002;
    d.striker.vMin = 0.5;
    d.striker.vMax = 5.0;
    d.position = 0.0;
    d.residualLevel = 0.4;
    d.residualT60 = 0.015;
    d.residualFrom = 4000.0;
    d.residualCutoff = 14000.0;
}

void DesignWoodblock(const double* p, BarDesign& d)
{
    // A hollowed hardwood block with a slot: a few block modes and the
    // slot's air.
    const double f1 = LogLerp(620.0, 1500.0, p[0]);
    const double wood = p[1];
    constexpr double kRatio[10] = {1.0, 1.52, 2.11, 2.70, 3.38, 4.06, 4.93, 5.78, 6.85, 8.10};
    constexpr double kCentre[10] = {1.0, 0.35, 0.8, 0.45, 0.6, 0.5, 0.45, 0.4, 0.35, 0.3};
    constexpr double kSlot[10] = {0.7, 0.9, 0.5, 0.8, 0.5, 0.6, 0.55, 0.45, 0.4, 0.35};
    d.count = 0;
    for (int i = 0; i < 10; ++i)
    {
        const double hz = f1 * kRatio[i] * LogLerp(0.95, 1.05, wood);
        if (hz > 19000.0)
            break;
        ListedMode& m = d.modes[d.count++];
        m.hz = hz;
        m.t60 = LogLerp(0.10, 0.28, wood) * pmath::Pow(kRatio[i], -0.8);
        m.mass = 0.06;
        m.hitA = kCentre[i];
        m.hitB = kSlot[i];
        m.left = m.right = 1.0;
    }
    ListedMode& slot = d.modes[d.count++];
    slot.hz = 0.72 * f1;
    slot.t60 = 0.06;
    slot.mass = 0.01;
    slot.hitA = 0.1;
    slot.hitB = 0.35;
    slot.left = slot.right = 1.2;
    Striker mallet;
    mallet.mass = 0.04; mallet.stiffness = 2.0e7; mallet.exponent = 2.0; mallet.hysteresis = 0.8;
    mallet.patch = 0.01; mallet.vMin = 1.0; mallet.vMax = 8.0;
    d.striker = Blend(Stick(), mallet, p[2]);
    d.position = p[3];
    d.residualLevel = 0.5;
    d.residualT60 = 0.02;
    d.residualFrom = 5000.0;
    d.residualCutoff = LogLerp(15000.0, 3000.0, p[2]);
}


// ---------------------------------------------------------------------------
// Shaker: many grains in a shell (PhISEM, Cook 1997). A note is one stroke
// of the arm: the grains slide and tumble as the shell moves, then land
// together on its end.

class Shaker final : public Instrument
{
public:
    void Prepare(double fs, std::uint32_t seed, const double* p, const BesselTable&) override
    {
        fs_ = fs;
        noise_.Seed(seed * 23u + 9u);
        bend_ = 1.0;
        Update(p);
    }

    bool Update(const double* p) override
    {
        grains_ = LogLerp(8.0, 320.0, p[0]);
        // More grains collide more often; each is smaller, so the shake's
        // loudness stays roughly level across the range.
        grainLevel_ = pmath::Pow(50.0 / grains_, 0.8);
        stroke_ = static_cast<int>(LogLerp(0.025, 0.16, p[1]) * fs_);
        // The same arm energy spread over a longer stroke: longer, not louder.
        push_ = 0.004 * 0.058 * fs_ / stroke_;
        scale_ = LogLerp(1.35, 0.72, p[3]);
        shell_ = p[2];
        Bands();
        // Each grain's click: a burst of a few tenths of a millisecond.
        soundDecay_ = pmath::Exp(-1.0 / (fs_ * LogLerp(0.0004, 0.0009, p[3])));
        systemDecay_ = pmath::Exp(-1.0 / (fs_ * LogLerp(0.03, 0.07, p[1])));
        return true;
    }

    void Strike(double velocity) override
    {
        velocity_ = pmath::Clamp(velocity, 0.0, 1.0);
        position_ = 0;
    }

    // The shell's resonances are the shaker's only tuning.
    void Bend(double ratio) override
    {
        if (ratio == bend_)
            return;
        bend_ = ratio;
        Bands();
    }

    void Process(double& left, double& right) override
    {
        if (position_ >= 0)
        {
            const double v2 = velocity_ * velocity_;
            if (position_ < stroke_)
            {
                // The arm's push: the grains gain energy as the shell moves.
                const double t = static_cast<double>(position_) / stroke_;
                energy_ += push_ * v2 * pmath::Sin(pmath::kPi * t);
            }
            else if (position_ == stroke_)
                energy_ += 1.0 * v2; // they land on the end wall together
            if (++position_ > stroke_)
                position_ = -1;
        }
        energy_ *= systemDecay_;
        if (energy_ > 1.0e-7)
        {
            const double chance = grains_ * 0.0011 * pmath::Min(1.0, 4.0 * energy_ + 0.2);
            if (noise_.Unit() < chance)
                level_ += grainLevel_ * energy_ * (0.6 + 0.4 * noise_.Unit());
        }
        level_ *= soundDecay_;
        if (level_ < 1.0e-9 && energy_ <= 1.0e-7)
            return;
        const double x = level_ * noise_.Bipolar();
        double y = 0.0;
        for (int i = 0; i < 3; ++i)
            y += gain_[i] * band_[i].Process(x);
        left += y;
        right += y;
    }

private:
    void Bands() noexcept
    {
        // Plastic egg, wood, metal tube: centre (Hz), Q, gain.
        const double plastic[3][3] = {{4300.0, 1.6, 1.0}, {7200.0, 2.0, 0.6}, {2600.0, 1.4, 0.3}};
        const double metal[3][3] = {{6200.0, 9.0, 1.0}, {9400.0, 12.0, 0.7}, {3300.0, 7.0, 0.4}};
        for (int i = 0; i < 3; ++i)
        {
            const double hz = pmath::Min(LogLerp(plastic[i][0], metal[i][0], shell_) * scale_ * bend_, 0.45 * fs_);
            const double q = LogLerp(plastic[i][1], metal[i][1], shell_);
            band_[i].SetCoefficients(pfilt::Design(pfilt::Shape::BandPass, hz, q, 0.0, fs_));
            gain_[i] = Lerp(plastic[i][2], metal[i][2], shell_);
        }
    }

    double fs_ = 48000.0, grains_ = 50.0, energy_ = 0.0, level_ = 0.0, velocity_ = 0.0;
    double soundDecay_ = 0.0, systemDecay_ = 0.0, grainLevel_ = 1.0, push_ = 0.004;
    double scale_ = 1.0, shell_ = 0.0, bend_ = 1.0;
    int stroke_ = 2000, position_ = -1;
    pfilt::Biquad band_[3];
    double gain_[3] {};
    XorShift32Noise noise_;
};

// ---------------------------------------------------------------------------
// Vessels, slit drums and bowls, built on the Bar's listed modes.

void DesignUdu(const double* p, BarDesign& d)
{
    // Igbo udu: a fired clay pot with a side hole. A palm slapped over the
    // hole drives the air inside, which rings as a Helmholtz resonator;
    // fingers on the belly ring the clay. Five recorded strokes (Freesound
    // CC0 479245, 479248, 479250, 479252, 479253): hole strokes at 98 Hz
    // with 85 to 94 % of their energy, 20 dB down in about 0.6 s; a second
    // air resonance at 169 to 172 Hz; belly strokes put the clay's 900,
    // 1840 and 2200 Hz modes on top, gone in 30 to 140 ms. Air drives,
    // clay masses and the slap's noise are set against them: octave-band
    // shares within 5.6 dB of the hole strokes and 3.8 dB of the belly
    // strokes (tools/score.py).
    const double scale = LogLerp(1.35, 0.75, p[0]);
    constexpr double kClay[8] = {903.0, 1442.0, 1527.0, 1844.0, 2195.0, 2643.0, 3310.0, 4100.0};
    constexpr double kT60[8] = {0.35, 0.22, 0.25, 0.2, 0.18, 0.14, 0.11, 0.09};
    constexpr double kBelly[8] = {1.0, 0.6, 0.7, 0.8, 0.9, 0.5, 0.45, 0.35};
    const double damp = LogLerp(1.0, 0.3, p[3]);
    d.count = 0;
    for (int i = 0; i < 8; ++i)
    {
        ListedMode& m = d.modes[d.count++];
        m.hz = kClay[i] * scale;
        m.t60 = kT60[i] * damp;
        m.mass = 0.03;
        m.hitA = 0.03 * kBelly[i];
        m.hitB = kBelly[i];
        m.left = m.right = 1.0;
    }
    d.airCount = 2;
    d.air[0] = ListedMode {98.0 * scale, 1.8, 0.02, 1.0, 0.0, 1.0, 1.0};
    d.air[1] = ListedMode {171.0 * scale, 0.7, 0.02, 0.03, 0.15, 0.8, 0.8};
    // A palm seals the hole: the air takes the stroke only near it.
    d.airFalloff = 3.0;
    // The other hand over the pot's top mouth narrows it: the air's pitch
    // falls on the ringing note (a Helmholtz resonator goes as the square
    // root of its opening's area).
    d.airTune = LogLerp(1.0, 0.6, p[2]);
    d.airSeconds = 0.08;
    // The hole stroke is a palm slapped flat over the hole; the belly stroke
    // is played with the fingertips.
    d.striker = Blend(Blend(Palm(), SlapHand(), 0.8), Fingertip(), p[1]);
    d.position = p[1];
    d.residualLevel = Lerp(1.0, 2.0, p[1]);
    d.residualT60 = 0.02;
    d.residualFrom = 2500.0;
    d.residualCutoff = 9000.0;
    d.backCount = 0;
}



void DesignTeponaztli(const double* p, BarDesign& d)
{
    // Aztec teponaztli: a hollowed hardwood log with an H-shaped cut in its
    // top that leaves two tongues tuned apart (from a major second to a
    // fifth on surviving instruments), hollowed through a long opening
    // underneath, struck with rubber-tipped sticks (olmaitl). Each tongue
    // is a cantilever plate (bending 1 : 6.27, with torsion near 2.9 when
    // struck off its centre line, estimate); the hollow is an air resonance
    // both tongues drive. Recorded slit drums (Freesound 11867, 375701,
    // 373449) carry a strong fundamental and decay 20 dB in 50 to 190 ms.
    // Against them octave-band shares come within 5 dB for a low pair and
    // 8.5 dB for a high tongue (whose recording was struck softer still).
    const double fLow = LogLerp(110.0, 420.0, p[0]);
    const double fHigh = fLow * pmath::Exp2(Lerp(2.0, 7.0, p[1]) / 12.0);
    constexpr double kRatio[4] = {1.0, 2.9, 6.27, 9.0};
    // Struck at the tongue's tip on its centre line: the torsion barely
    // moves (estimate); the upper bending modes are set so the attack's
    // 1-2 kHz share stays near the recordings'.
    constexpr double kShape[4] = {2.0, 0.15, 0.3, 0.1};
    d.count = 0;
    for (int t = 0; t < 2; ++t)
    {
        const double f = t == 0 ? fLow : fHigh;
        for (int i = 0; i < 4; ++i)
        {
            ListedMode& m = d.modes[d.count++];
            m.hz = f * kRatio[i];
            m.t60 = 0.45 / kRatio[i];
            m.mass = 0.05;
            // The struck tongue rings; the other answers weakly through the log.
            const double own = kShape[i], other = 0.12 * kShape[i];
            m.hitA = t == 0 ? own : other;
            m.hitB = t == 0 ? other : own;
            m.left = m.right = 1.0;
        }
    }
    d.airCount = 1;
    d.air[0] = ListedMode {0.8 * fLow, 0.12, 0.02, 0.15, 0.15, 1.0, 1.0};
    d.airTune = 1.0;
    Striker olli;
    olli.mass = 0.05; olli.stiffness = 1.0e6; olli.exponent = 2.0; olli.hysteresis = 0.8;
    olli.patch = 0.012; olli.vMin = 0.8; olli.vMax = 7.0;
    Striker wood;
    wood.mass = 0.04; wood.stiffness = 6.0e8; wood.exponent = 1.5; wood.hysteresis = 0.2;
    wood.patch = 0.006; wood.vMin = 0.8; wood.vMax = 7.0;
    d.striker = Blend(olli, wood, p[3]);
    d.position = p[2];
    d.residualLevel = 0.1;
    d.residualT60 = 0.02;
    d.residualFrom = 4000.0;
    d.residualCutoff = LogLerp(5000.0, 12000.0, p[3]);
    d.backCount = 0;
}

void DesignMridangam(const double* p, DrumDesign& d)
{
    // Mridangam of South Indian (Carnatic) music: a jackwood barrel some
    // 55 cm long with a treble head (valanthalai, right) loaded at its
    // centre with the black soru, nearly harmonic as the tabla's dayan
    // (Raman 1934), and a bass head (thoppi, left) with a lump of wet
    // semolina paste pressed on before playing. Six recorded strokes on a
    // drum tuned to D (Freesound 228624 thom, 228199 tha, 227765 dheem,
    // 227777 dhin, 227753 cha, 228523 thi) put the treble head's partials at
    // 290, 436, 581, 873 and 1161 Hz, the harmonics 2, 3, 4, 6 and 8 of
    // 145 Hz: the tonic, D, is its (1,1) mode, an octave above (0,1). The
    // open bass sounds at 82 to 91 Hz and rings 20 dB down in about 0.4 s;
    // closed strokes fall 20 dB in 30 ms.
    d.top.radius = 0.065;
    d.top.sigma = 0.7;
    d.top.f01 = 146.8 * Tune(p[0], 10.0);
    d.top.harmonic = 0.985;
    d.top.jitter = 0.002;
    d.top.t60Low = 1.0;
    d.top.t60High = 0.15;
    d.top.monopole = 0.45;
    d.top.fMax = 6000.0;
    d.top.maxModes = 150;
    d.top.split = 0.002;
    d.top.ehEff = 2.0e5;
    d.top.seed = 2801;
    // The thoppi: more paste is a heavier, lower, longer-ringing head
    // (estimate: 80 Hz bare to 42 Hz fully loaded before the barrel's air
    // stiffens it, which a slack head this size feels strongly; at the
    // default paste the open thom sounds near the recorded 82 Hz). A slack
    // head glides far in pitch as its stretch eases; the paste-loaded hide
    // is taken as a quarter as stiff to stretch as the treble head
    // (estimate).
    const double paste = p[3];
    d.bottom = true;
    d.bot = d.top;
    d.bot.radius = 0.085;
    // The paste is a lump of 50 to 100 g on the head's middle: it, more
    // than the tension, sets the open bass's pitch against the air's
    // stiffness (estimate, as an even load).
    d.bot.sigma = LogLerp(0.35, 2.5, paste);
    d.bot.f01 = LogLerp(80.0, 42.0, paste) * Tune(p[0], 4.0);
    d.bot.ehEff = 5.0e4;
    d.bot.harmonic = 0.0;
    d.bot.t60Low = LogLerp(0.3, 1.2, paste);
    d.bot.t60High = 0.06;
    d.bot.maxModes = 90;
    d.bot.fMax = 2500.0;
    d.bot.seed = 2802;
    // A 55 cm barrel some 15 cm across inside (estimate).
    d.cavityVolume = 0.009;
    // Head: thoppi alone, both together (as in dheem), or valanthalai alone.
    d.bottomShare = 1.0 - p[1];
    // Stroke: open strokes lift the hand off at once (nam and dhin near the
    // soru's edge, thom with the palm); closed ones leave it pressed on the
    // head (thi on the soru, tha with the palm).
    const double closed = p[2];
    Striker finger = Fingertip();
    finger.mass = 0.012;
    finger.patch = 0.006;
    Striker flat = Fingers();
    flat.patch = 0.02;
    flat.holdForce = 8.0; flat.holdGrip = 25.0; flat.holdSeconds = 0.25;
    d.striker = Blend(finger, flat, closed);
    d.striker.holdSeconds = closed > 0.5 ? 0.25 : 0.0;
    d.hitU = Lerp(0.8, 0.1, closed);
    d.jitterU = 0.015;
    Striker palm = Palm();
    palm.holdForce = 10.0; palm.holdGrip = 30.0;
    palm.holdSeconds = closed > 0.5 ? 0.2 : 0.0;
    d.bottomStriker = palm;
    d.bottomHitU = 0.3;
    // The recorded thom and tha put 0.1 % of their energy above 1.4 kHz.
    d.bottomResidual = 0.15;
    d.restU = 0.6;
    d.restGrip = 0.0;
    d.residualLevel = 0.3;
    d.residualT60 = 0.04;
}

void DesignKendang(const double* p, DrumDesign& d)
{
    // Javanese kendang: a jackwood barrel with a large head (bem) and a
    // small one (kempyang), cow- or goatskin laced together over it, played
    // with both hands. Two recorded kendang (Freesound 348234, 670423)
    // sound near 76 Hz from the bem and 276 to 284 Hz from the kempyang,
    // with its (1,1) 1.66 times higher, 20 dB down in 0.2 to 0.4 s.
    // Sizes are typical of a kendang gending: 33 and 21 cm heads, 70 cm
    // long (estimates).
    d.top.radius = 0.105;
    d.top.sigma = 0.3;
    d.top.f01 = 230.0 * Tune(p[0], 8.0);
    d.top.t60Low = 0.8;
    d.top.t60High = 0.08;
    d.top.monopole = 0.5;
    d.top.fMax = 5000.0;
    d.top.maxModes = 150;
    d.top.ehEff = 4.0e5;
    d.top.seed = 3001;
    d.bottom = true;
    d.bot = d.top;
    d.bot.radius = 0.165;
    d.bot.sigma = 0.8;
    d.bot.f01 = 45.0 * Tune(p[0], 8.0);
    d.bot.t60Low = 1.0;
    d.bot.t60High = 0.06;
    d.bot.maxModes = 120;
    d.bot.fMax = 2500.0;
    d.bot.seed = 3002;
    d.cavityVolume = 0.037;
    d.bottomShare = 1.0 - p[1];
    // Stroke: open (the hand bounces) to slap (fingers left on the head).
    const double st = p[2];
    d.striker = Blend(Fingers(), SlapHand(), st);
    d.hitU = Lerp(0.45, 0.85, st);
    d.jitterU = 0.02;
    Striker palm = Blend(Palm(), SlapHand(), st);
    d.bottomStriker = palm;
    d.bottomHitU = Lerp(0.3, 0.75, st);
    d.restU = 0.6;
    d.restGrip = DampGrip(p[3]);
    d.residualLevel = 0.4;
    d.residualT60 = 0.04;
}

void DesignKanjira(const double* p, DrumDesign& d)
{
    // Kanjira of South Indian (Carnatic) music: an 18 cm jackwood frame,
    // 5 to 10 cm deep, under a single monitor-lizard skin (today often
    // goat), with one pair of small brass discs in a slot. Players dampen
    // the skin to lower it into a deep, bending bass and press it from
    // inside with the holding hand's fingers to bend the pitch up. Two
    // recorded kanjira (Freesound 26442 low, 26436 high) ring at 82 Hz,
    // 20 dB down in 0.27 to 0.41 s, and at 313 Hz with (0,2) at 2.3 times
    // it, 20 dB down in 0.08 s.
    d.top.radius = 0.09;
    d.top.sigma = 0.12;
    d.top.f01 = LogLerp(80.0, 320.0, p[0]);
    d.top.air = 2.0;
    d.top.t60Low = 1.0;
    d.top.t60High = 0.08;
    d.top.monopole = 0.4;
    d.top.fMax = 5000.0;
    d.top.maxModes = 150;
    d.top.ehEff = 3.0e4;
    d.top.seed = 2901;
    const double st = p[1];
    Striker flat = Fingers();
    flat.patch = 0.02;
    d.striker = Blend(flat, Fingertip(), st);
    d.hitU = Lerp(0.0, 0.9, st);
    // The recorded strokes carry (0,1) and (0,2) and no (1,1) a tenth of
    // the way out: they land within a centimetre of the centre.
    d.jitterU = 0.01;
    d.restU = 0.7;
    d.restGrip = 0.0;
    // The fingers pressing from inside raise the skin's tension: up to a
    // fifth here (estimate), reached within 60 ms on the ringing skin.
    d.squeeze = pmath::Exp2(p[2] * 7.0 / 12.0);
    d.squeezeSeconds = 0.06;
    d.residualLevel = 0.3;
    d.residualT60 = 0.03;
    d.jingles = p[3] > 0.01 ? 2 : 0;
    d.jingleHz = 4300.0;
    d.jingleT60 = 0.25;
    d.jingleShake = 0.1;
    d.jingleLevel = 0.35 * p[3];
}

void DesignSingingBowl(const double* p, BarDesign& d)
{
    // A hand-beaten bronze bowl of the Himalaya, resting on a cushion and
    // struck on the rim with a suede-covered or bare wooden striker. Its
    // modes are a ring's bending modes (n, 0), n = 2 to 7, in the ratios
    // n (n^2 - 1) / sqrt(n^2 + 1) (Rossing, Science of Percussion
    // Instruments, on bells and bowls): 1 : 2.83 : 5.42 : 8.77 : 12.9.
    // Three recorded struck bowls (Freesound CC0 271370, 835396, 841989) put
    // the second at 2.69 to 2.95 times the first, the third at 4.87 to 5.53
    // and the fourth at 7.4 to 8.6, and ring 20 dB down in about 2.6 s
    // (698 Hz) and 4.7 s (481 Hz) at the first, their fourth mode in 0.3 s.
    const double size = p[0];
    const double f1 = LogLerp(900.0, 200.0, size);
    const double t1 = LogLerp(6.0, 22.0, size) * LogLerp(1.0, 0.04, p[3]);
    // A bowl is never quite round: each ring mode splits into a pair a few
    // hertz apart, which a stroke between their axes rings together, so
    // the note beats (estimate: 0.05 to 0.6 % apart).
    const double split = LogLerp(0.0005, 0.006, p[2]);
    constexpr double kAngle = 0.15; // radians from one pair's axis (estimate)
    const double ring2 = 2.0 * 3.0 / pmath::Sqrt(5.0);
    // A 14 to 30 cm rim (estimate). Mode n is a 2n-pole round the rim and
    // radiates well only once the rim spans about n/2 wavelengths: the
    // membranes' multipole law, (ka / n)^n against 1. It is why the
    // recorded bowls' second mode sounds 6 dB over their first.
    const double radius = LogLerp(0.07, 0.15, size);
    d.count = 0;
    for (int n = 2; n <= 7; ++n)
    {
        const double hz = f1 * (n * (n * n - 1.0) / pmath::Sqrt(n * n + 1.0)) / ring2;
        if (hz > 18000.0)
            break;
        const double x = pmath::Pow(2.0 * pmath::kPi * hz / kSoundSpeed * radius / n, static_cast<double>(n));
        const double rad = 2.0 * x / (1.0 + x);
        for (int pair = 0; pair < 2; ++pair)
        {
            ListedMode& m = d.modes[d.count++];
            m.hz = hz * (pair == 0 ? 1.0 : 1.0 + split);
            // The recorded bowls' upper modes fall faster than 1/f.
            m.t60 = t1 * pmath::Pow(hz / f1, -1.2);
            m.mass = 0.2; // a quarter of a 0.8 kg bowl
            m.hitA = m.hitB = pair == 0 ? pmath::Cos(n * kAngle) : pmath::Sin(n * kAngle);
            m.left = m.right = rad;
        }
    }
    Striker suede;
    suede.mass = 0.08; suede.stiffness = 2.0e7; suede.exponent = 2.0; suede.hysteresis = 0.6;
    suede.patch = 0.01; suede.vMin = 0.5; suede.vMax = 4.0;
    Striker wood;
    wood.mass = 0.08; wood.stiffness = 8.0e8; wood.exponent = 1.5; wood.hysteresis = 0.2;
    wood.patch = 0.004; wood.vMin = 0.5; wood.vMax = 4.0;
    d.striker = Blend(suede, wood, p[1]);
    d.position = 0.0;
    d.residualLevel = 0.15;
    d.residualT60 = 0.01;
    d.residualFrom = 4000.0;
    d.residualCutoff = LogLerp(6000.0, 14000.0, p[1]);
    d.backCount = 0;
}



void DesignMaguare(const double* p, BarDesign& d)
{
    // Maguare of the Murui (Uitoto) and their neighbours in the north-west
    // Amazon: a pair of hollowed logs, the larger called female and the
    // smaller male, each 1.5 to 2 m long, hollowed through a long slit in
    // its top and struck on the slit's lips with heavy sticks headed with
    // natural rubber. No recording of one was found, so every value here
    // is an estimate. The lips are the wall either side of the slit,
    // bending between the log's closed ends as a clamped beam (1 : 2.76 :
    // 5.40 : 8.93); the hollow is a Helmholtz resonator through the slit,
    // about 50 Hz for 0.2 m^3 behind a 0.8 x 0.05 m slit in a 5 cm wall.
    // Hardwood's loss factor near 0.012 gives the lips a T60 of
    // 2.2 / (0.012 f), shortened by the ground and the log's supports.
    const double f1 = LogLerp(95.0, 170.0, p[0]);
    const double damp = LogLerp(1.0, 0.1, p[3]);
    constexpr double kRatio[5] = {1.0, 2.76, 5.40, 8.93, 13.34};
    d.count = 0;
    for (int lip = 0; lip < 2; ++lip)
        for (int i = 0; i < 5; ++i)
        {
            ListedMode& m = d.modes[d.count++];
            // The two lips are never cut alike (2 %, estimate).
            m.hz = f1 * kRatio[i] * (lip == 0 ? 1.0 : 1.02);
            m.t60 = 0.7 * 2.2 / (0.012 * m.hz) * damp;
            m.mass = 1.0;
            // The struck lip rings; the other answers through the log.
            const double own = FreeBarShape(i + 1, Lerp(0.5, 0.85, p[2]));
            m.hitA = m.hitB = lip == 0 ? own : 0.15 * own;
            m.left = m.right = 1.0;
        }
    d.airCount = 1;
    d.air[0] = ListedMode {0.5 * f1, 0.6 * damp, 0.05, 0.06, 0.06, 1.0, 1.0};
    d.airTune = 1.0;
    Striker rubber;
    rubber.mass = 0.4; rubber.stiffness = 1.0e7; rubber.exponent = 2.0; rubber.hysteresis = 0.6;
    rubber.patch = 0.03; rubber.vMin = 0.8; rubber.vMax = 6.0;
    Striker hard;
    hard.mass = 0.4; hard.stiffness = 2.0e8; hard.exponent = 1.8; hard.hysteresis = 0.4;
    hard.patch = 0.015; hard.vMin = 0.8; hard.vMax = 6.0;
    d.striker = Blend(rubber, hard, p[1]);
    d.position = 0.0;
    d.residualLevel = 0.15;
    d.residualT60 = 0.03;
    d.residualFrom = 1500.0;
    d.residualCutoff = LogLerp(3000.0, 8000.0, p[1]);
    d.backCount = 0;
}

} // namespace

namespace {
constexpr std::size_t MaxSize(std::size_t a, std::size_t b) { return a > b ? a : b; }
constexpr std::size_t kBytes = MaxSize(MaxSize(sizeof(Drum), sizeof(Metal)), MaxSize(sizeof(Bar), sizeof(Shaker)));
static_assert(alignof(Drum) <= 8 && alignof(Metal) <= 8 && alignof(Bar) <= 8 && alignof(Shaker) <= 8,
              "the Rack's heap aligns to 8 bytes");
} // namespace

std::size_t InstrumentBytes() noexcept
{
    return (kBytes + 7u) / 8u * 8u;
}

Instrument* Construct(Model model, void* storage) noexcept
{
    switch (model)
    {
    case Model::Kick: return new (storage) Drum(DesignKick);
    case Model::Snare: return new (storage) Drum(DesignSnare);
    case Model::Tom: return new (storage) Drum(DesignTom);
    case Model::HiHat: return new (storage) Metal(DesignHiHat);
    case Model::Cymbal: return new (storage) Metal(DesignCymbal);
    case Model::Conga: return new (storage) Drum(DesignConga);
    case Model::Bongo: return new (storage) Drum(DesignBongo);
    case Model::Darbuka: return new (storage) Drum(DesignDarbuka);
    case Model::Taiko: return new (storage) Drum(DesignTaiko);
    case Model::Tabla: return new (storage) Drum(DesignTabla);
    case Model::Cajon: return new (storage) Drum(DesignCajon);
    case Model::FrameDrum: return new (storage) Drum(DesignFrameDrum);
    case Model::Triangle: return new (storage) Bar(DesignTriangle);
    case Model::ChineseGong: return new (storage) Metal(DesignChineseGong);
    case Model::Shaker: return new (storage) Shaker();
    case Model::Claves: return new (storage) Bar(DesignClaves);
    case Model::Woodblock: return new (storage) Bar(DesignWoodblock);
    case Model::Udu: return new (storage) Bar(DesignUdu);
    case Model::Teponaztli: return new (storage) Bar(DesignTeponaztli);
    case Model::Mridangam: return new (storage) Drum(DesignMridangam);
    case Model::Kanjira: return new (storage) Drum(DesignKanjira);
    case Model::Kendang: return new (storage) Drum(DesignKendang);
    case Model::SingingBowl: return new (storage) Bar(DesignSingingBowl);
    case Model::Maguare: return new (storage) Bar(DesignMaguare);
    case Model::Count: break;
    }
    return nullptr;
}

} // namespace perec
