#pragma once

// A struck vibrating object as a set of modes in physical units (modal
// coordinates in metres, modal masses in kg), driven through
// ProtocodusDSP's MalletContact. Each mode is the impulse-invariant
// resonator y[n] = 2 r cos(w) y[n-1] - r^2 y[n-2] + input, whose state is
// the mode's displacement, so the contact sees the surface it lands on.
//
// Not ModalBank: ModalBank's band-pass (1 - z^-2) modes give no
// displacement to predict before the step, which a Hertz contact needs.
// The pole design, the phase-preserving retune and the amplitude estimate
// are ModalBank.h's (ModalResonatorPoles, RetuneDirectResonatorState,
// DirectResonatorEnergy).
//
// Three couplings ride on the modes:
//   - a cavity pressure (Pa) from the caller, acting on each mode through its
//     net volume (membranes and plates over an air cavity, a port's air);
//   - tension modulation: every few samples the frequencies scale by
//     sqrt(1 + kappa E), E the mean-square strain the modes hold, which is
//     the pitch glide of a loud drum hit (kappa > 0) or, with kappa < 0, a
//     gong whose pitch rises as it decays;
//   - a cubic hardening coupling from the potential (g / 4) sum_j S_j^4,
//     S_j = sum_k c_jk y_k, bounded beyond a saturation, which conserves
//     energy in continuous time and moves energy between modes: the bloom
//     of a cymbal or tam-tam. The explicit step that carries it does not
//     conserve energy exactly, and is held to never gain any on balance
//     (BalanceNonlinear).

#include "PerecMath.h"

#include "ProtocodusDSP/Modal/ModalBank.h"
#include "ProtocodusDSP/Physics/HertzContact.h"

namespace perec {

namespace pmodal = protocodus::dsp::modal;
using protocodus::dsp::physics::MalletContact;

constexpr int kMaxModes = 384;
constexpr int kStrikers = 2;
constexpr int kProjections = 4;
constexpr int kRetuneInterval = 16;

class ModalObject
{
public:
    void Prepare(double sampleRate) noexcept
    {
        fs_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        directCoef_ = 1.0 - pmath::Exp(-pmath::kTwoPi * 4000.0 / sampleRate);
        // A new object starts unbent; ClearModes keeps the bend, so an object
        // rebuilt in place stays at the player's pitch.
        bend_ = 1.0;
        ClearModes();
    }

    void ClearModes() noexcept
    {
        count_ = 0;
        projections_ = 0;
        nlGain_ = 0.0;
        kappa_ = 0.0;
        pressureSign_ = 1.0;
        ratio_ = 1.0;
        for (int s = 0; s < kStrikers; ++s)
        {
            contact_[s].Reset();
            holdLeft_[s] = 0;
        }
        Reset();
    }

    // Adds a mode at `hz` decaying by 60 dB in `t60` seconds. `mass` is the
    // modal mass for the shape the builder uses (kg), `volume` the net volume
    // the shape sweeps per metre (m^2), `strain` its weight in the mean-square
    // strain (k^2 N / 8 for a membrane). Returns -1 above 0.45 fs or when full.
    int AddMode(double hz, double t60, double mass, double volume = 0.0, double strain = 0.0) noexcept
    {
        if (count_ >= kMaxModes || !(hz > 0.0) || hz >= 0.45 * fs_ || !(mass > 0.0))
            return -1;
        const int k = count_++;
        double r = 0.0, w = 0.0, a1 = 0.0, a2 = 0.0;
        pmodal::ModalResonatorPoles(hz, t60, fs_, r, w, a1, a2);
        w0_[k] = w;
        w_[k] = w;
        r_[k] = r;
        mass_[k] = mass;
        vol_[k] = volume;
        strain_[k] = strain;
        radL_[k] = radR_[k] = accL_[k] = accR_[k] = 0.0;
        probe_[k] = 0.0;
        for (int s = 0; s < kStrikers; ++s)
            hit_[s][k] = 0.0;
        for (int j = 0; j < kProjections; ++j)
            nl_[j][k] = 0.0;
        y1_[k] = y2_[k] = input_[k] = 0.0;
        return k;
    }

    // Pressure at the listener per unit modal acceleration (m/s^2).
    void SetRadiation(int k, double left, double right) noexcept
    {
        const double omega = w0_[k] * fs_;
        radL_[k] = left * omega * omega;
        radR_[k] = right * omega * omega;
        // Step radiates the state's second difference, scaled so a free mode
        // sounds at its omega^2 y exactly: a displacement held by a slow
        // force (a hand, the cavity's pressure) then radiates nothing, as a
        // real surface's acceleration would not.
        const double scale = -1.0 / (2.0 - 2.0 * pmath::Cos(w0_[k]));
        accL_[k] = radL_[k] * scale;
        accR_[k] = radR_[k] * scale;
    }
    void SetHit(int striker, int k, double phi) noexcept { hit_[striker][k] = phi; }
    // The modes above the built ones, seen from a contact: waves running off
    // into the surface, a dashpot of `resistance` N s/m whose push relaxes
    // within `seconds` (a Kelvin-Voigt element in series with the modes).
    // Without it a few hundred modes make the surface locally too heavy and
    // a stick's first samples bounce. Zero turns it off.
    void SetContactDamper(int striker, double resistance, double seconds) noexcept
    {
        if (resistance > 0.0 && seconds > 0.0)
        {
            damperKeep_[striker] = 1.0 / (1.0 + dt_ / seconds);
            damperGive_[striker] = dt_ / resistance * damperKeep_[striker];
        }
        else
            damperKeep_[striker] = damperGive_[striker] = 0.0;
    }
    void SetProbe(int k, double phi) noexcept { probe_[k] = phi; }
    void SetProjection(int j, int k, double c) noexcept
    {
        nl_[j][k] = c;
        if (j + 1 > projections_)
            projections_ = j + 1;
    }
    // g in N/m^3 of the projection. Finalize bounds each projection where
    // the explicit step would stop being stable.
    void SetNonlinear(double g) noexcept { nlGain_ = g; }
    void SetGlide(double kappa, double maxRatio) noexcept
    {
        kappa_ = kappa;
        maxRatio_ = maxRatio;
    }
    void SetPressureSign(double sign) noexcept { pressureSign_ = sign; }
    // Setup: a mode's decay (call Finalize after).
    void SetT60(int k, double t60) noexcept
    {
        double r = 0.0, w = 0.0, a1 = 0.0, a2 = 0.0;
        pmodal::ModalResonatorPoles(w0_[k] * fs_ / pmath::kTwoPi, t60, fs_, r, w, a1, a2);
        // A ringing mode keeps its amplitude and phase. Read with the new
        // radius, the old (y1, y2) would be another oscillation, off by about
        // (r' - r) / sin(w) of the amplitude: a damper or pedal moved block
        // by block added that up into energy the mode never had (a hi-hat's
        // pedal and stick automated together swelled it 6 dB after the
        // pedal reopened, Perec.ParameterMatrix, 2026-12-16).
        if (r != r_[k])
        {
            pmodal::RetuneDirectResonatorState(y1_[k], y2_[k], r_[k], w_[k], r, w_[k]);
            nlHistory_ = 0;
        }
        r_[k] = r;
    }
    // Setup: a mode's weight in the glide's strain measure.
    void SetStrain(int k, double weight) noexcept { strain_[k] = weight; }
    double Mass(int k) const noexcept { return mass_[k]; }
    double RadiationLeft(int k) const noexcept { return radL_[k]; }
    double BaseOmega(int k) const noexcept { return w0_[k]; }
    double Displacement(int k) const noexcept { return y1_[k]; }
    // Applies impulses (N s) along a pattern of modes at once: a contact
    // somewhere on the surface, such as two hi-hat cymbals chattering.
    void KickPattern(const double* pattern, double impulse) noexcept
    {
        for (int k = 0; k < count_; ++k)
            if (pattern[k] != 0.0)
                input_[k] += impulse * pattern[k] * gen_[k] / dt_;
        hasInput_ = true;
        sleeping_ = false;
    }
    // Base frequency scale (a tuning change), applied with the glide.
    void SetTuneRatio(double ratio) noexcept { tune_ = ratio; }
    // Moves the base tuning of the ringing object, keeping each mode's phase
    // and amplitude: a kanjira's press, a hand over an udu's mouth.
    void Retune(double ratio) noexcept
    {
        if (ratio == tune_)
            return;
        tune_ = ratio;
        ApplyRatio(tune_ * ratio_ * bend_, false);
        nlHistory_ = 0;
    }
    // The player's pitch bend: scales every mode of the ringing object on
    // top of its tuning and glide, keeping each mode's phase and amplitude,
    // as a hand pressing the head does. The nonlinear bound follows it, so
    // a bent-up plate stays as stable as its own tuning.
    void Bend(double ratio) noexcept
    {
        if (ratio == bend_)
            return;
        bend_ = ratio;
        ApplyRatio(tune_ * ratio_ * bend_, false);
        BoundNonlinear();
        nlHistory_ = 0;
    }
    // Recomputes the per-mode gains after modes, hits or tuning change.
    void Finalize() noexcept
    {
        ApplyRatio(tune_ * ratio_ * bend_, true);
        BoundNonlinear();
    }

    void Reset() noexcept
    {
        for (int k = 0; k < kMaxModes; ++k)
            y1_[k] = y2_[k] = input_[k] = 0.0;
        hasInput_ = false;
        sleeping_ = true;
        nlHistory_ = 0;
        nlCreated_ = 0.0;
        ratio_ = 1.0;
        counter_ = 0;
        directLpL_ = directLpR_ = 0.0;
        lastForce_ = 0.0;
    }

    // Starts a stroke of striker s. setup.velocity, mass and law come from
    // the caller; compliance and dt are filled in here.
    void Strike(int s, MalletContact::Setup setup) noexcept
    {
        setup.compliance = compliance_[s] + damperGive_[s];
        setup.dt = dt_;
        damper_[s] = 0.0;
        double at = 0.0;
        for (int k = 0; k < count_; ++k)
            at += hit_[s][k] * y1_[k];
        contact_[s].Start(setup, at);
        holdLeft_[s] = 0;
        sleeping_ = false;
    }

    // After the stroke lands, keep the hand on the surface for `seconds`.
    void Hold(int s, double force, double grip, double seconds) noexcept
    {
        contact_[s].Hold(force, grip);
        holdLeft_[s] = static_cast<int>(seconds * fs_);
    }

    // Applies a generalized force impulse (N s) to mode k: rattles, jingles.
    // It enters the next step as an input, so the radiated second difference
    // hears it as the push it is.
    void Kick(int k, double impulse) noexcept
    {
        input_[k] += impulse * gen_[k] / dt_;
        hasInput_ = true;
        sleeping_ = false;
    }

    bool StrikerActive(int s) const noexcept { return contact_[s].Active(); }
    double LastForce() const noexcept { return lastForce_; }
    bool Sleeping() const noexcept { return sleeping_; }
    int Count() const noexcept { return count_; }
    double ModeHz(int k) const noexcept { return w_[k] * fs_ / pmath::kTwoPi; }
    double Ratio() const noexcept { return ratio_; }

    // Net volume displaced into the cavity (m^3, signed by the pressure sign).
    double Volume() const noexcept
    {
        if (sleeping_)
            return 0.0;
        double v = 0.0;
        for (int k = 0; k < count_; ++k)
            v += vol_[k] * y1_[k];
        return pressureSign_ * v;
    }
    double Probe() const noexcept
    {
        if (sleeping_)
            return 0.0;
        double v = 0.0;
        for (int k = 0; k < count_; ++k)
            v += probe_[k] * y1_[k];
        return v;
    }

    // Vibrational energy (J).
    double Energy() const noexcept
    {
        double e = 0.0;
        for (int k = 0; k < count_; ++k)
        {
            const double omega = w_[k] * fs_;
            e += 0.5 * mass_[k] * omega * omega * Amplitude2(k);
        }
        return e;
    }

    // One sample. `pressure`: the cavity's pressure this step (Pa).
    void Step(double pressure, double& left, double& right) noexcept
    {
        const bool striking = contact_[0].Active() || contact_[1].Active();
        if (sleeping_)
        {
            if (!striking && pressure == 0.0)
                return;
            sleeping_ = false;
        }

        const int n = count_;
        for (int k = 0; k < n; ++k)
            pred_[k] = c_[k] * y1_[k] - s_[k] * y2_[k];
        if (hasInput_)
        {
            for (int k = 0; k < n; ++k)
            {
                pred_[k] += input_[k];
                input_[k] = 0.0;
            }
            hasInput_ = false;
        }

        if (pressure != 0.0)
        {
            const double p = pressureSign_ * pressure;
            for (int k = 0; k < n; ++k)
                pred_[k] -= p * genVol_[k];
        }

        if (nlGain_ != 0.0 && projections_ > 0)
        {
            double cubes[kProjections];
            double created = 0.0;
            for (int j = 0; j < projections_; ++j)
            {
                double sum = 0.0;
                for (int k = 0; k < n; ++k)
                    sum += nl_[j][k] * y1_[k];
                cubes[j] = -NonlinearForce(j, sum);
                const double potential = NonlinearPotential(j, sum);
                // The last step moved S from nlS_[j][0] to `sum` under the
                // force taken at nlS_[j][1]: its work fell short of the
                // potential's change by this much, energy the step created.
                created += potential - nlPotential_[j][0] + nlForce_[j] * (sum - nlS_[j][0]);
                nlS_[j][0] = nlS_[j][1];
                nlS_[j][1] = sum;
                nlPotential_[j][0] = nlPotential_[j][1];
                nlPotential_[j][1] = potential;
                nlForce_[j] = cubes[j];
            }
            if (nlHistory_ == 2)
                nlCreated_ += created;
            else
                ++nlHistory_;
            // A damped mode's invariant takes this step's force as
            // f (y[n+1] - s y[n-1]), not f (y[n+1] - y[n-1]) as the
            // projections count it: the difference is a tenth of what a
            // hard-struck hat's step creates, and of either sign.
            double damped = 0.0;
            for (int k = 0; k < n; ++k)
            {
                double f = 0.0;
                for (int j = 0; j < projections_; ++j)
                    f += nl_[j][k] * cubes[j];
                pred_[k] += gen_[k] * f;
                damped += f * (1.0 - s_[k]) * y2_[k];
            }
            if (nlHistory_ == 2)
                nlCreated_ += damped;
        }

        double total = 0.0, directL = 0.0, directR = 0.0;
        if (striking)
        {
            for (int s = 0; s < kStrikers; ++s)
            {
                if (!contact_[s].Active())
                    continue;
                double free = damper_[s] * damperKeep_[s];
                for (int k = 0; k < n; ++k)
                    free += hit_[s][k] * pred_[k];
                const double force = contact_[s].Step(free);
                damper_[s] = damper_[s] * damperKeep_[s] + damperGive_[s] * force;
                total += force;
                directL += force * directL_[s];
                directR += force * directR_[s];
                if (force != 0.0)
                    for (int k = 0; k < n; ++k)
                        pred_[k] += bhit_[s][k] * force;
                if (holdLeft_[s] > 0 && --holdLeft_[s] == 0)
                    contact_[s].Lift();
            }
        }
        lastForce_ = total;

        // The contact force reaches the radiated acceleration directly, as
        // the mass-controlled response of every mode. Truncated to a few
        // hundred modes the surface is locally too heavy, so a stroke's first
        // samples spike; that path is heard through a 4 kHz low-pass, the
        // bandwidth a real stick or hand stroke's force has.
        directLpL_ += directCoef_ * (directL - directLpL_);
        directLpR_ += directCoef_ * (directR - directLpR_);
        double l = directLpL_ - directL, r = directLpR_ - directR;
        for (int k = 0; k < n; ++k)
        {
            const double y = pred_[k];
            const double acc = y - 2.0 * y1_[k] + y2_[k];
            y2_[k] = y1_[k];
            y1_[k] = y;
            l += accL_[k] * acc;
            r += accR_[k] * acc;
        }
        left += l;
        right += r;

        if (++counter_ >= kRetuneInterval)
        {
            counter_ = 0;
            if (kappa_ != 0.0)
            {
                double e = 0.0;
                for (int k = 0; k < n; ++k)
                    e += strain_[k] * Amplitude2(k);
                const double target = pmath::Sqrt(pmath::Clamp(1.0 + kappa_ * e, 1.0 / (maxRatio_ * maxRatio_), maxRatio_ * maxRatio_));
                if (pmath::Abs(target - ratio_) > 1.0e-6)
                {
                    ratio_ = target;
                    ApplyRatio(tune_ * ratio_ * bend_, false);
                    nlHistory_ = 0;
                }
            }
            if (nlCreated_ > 0.0 && !striking)
                BalanceNonlinear();
            if (++sleepCounter_ >= 16)
            {
                sleepCounter_ = 0;
                if (!striking && Energy() < kSleepEnergy)
                {
                    for (int k = 0; k < n; ++k)
                        y1_[k] = y2_[k] = 0.0;
                    sleeping_ = true;
                    nlHistory_ = 0;
                    nlCreated_ = 0.0;
                    if (ratio_ != 1.0)
                    {
                        ratio_ = 1.0;
                        ApplyRatio(tune_ * bend_, false);
                    }
                }
            }
        }
    }

private:
    // The cubic's stiffness along projection j adds 3 g S^2 * sum(gen c^2) to
    // the one-step update; summed over projections it must stay well inside
    // the margin the most fragile coupled mode has before the explicit step
    // turns unstable (a mode at w is stable while the added term stays under
    // 2 r cos w + 1 + r^2). Bounding S keeps the slope of the bounded cubic,
    // at most 0.558 g a^2, under that share however hard the stroke.
    void BoundNonlinear() noexcept
    {
        if (nlGain_ <= 0.0 || projections_ == 0)
            return;
        const double stretch = kappa_ != 0.0 ? maxRatio_ : 1.0;
        double margin = 2.0;
        for (int k = 0; k < count_; ++k)
        {
            bool coupled = false;
            for (int j = 0; j < projections_; ++j)
                coupled = coupled || nl_[j][k] != 0.0;
            nlMode_[k] = coupled;
            if (!coupled)
                continue;
            const double w = pmath::Min(w0_[k] * tune_ * bend_ * stretch, 0.47 * pmath::kTwoPi);
            margin = pmath::Min(margin, 2.0 * r_[k] * pmath::Cos(w) + 1.0 + r_[k] * r_[k]);
        }
        const double share = 0.5 * pmath::Max(margin, 0.0) / projections_;
        for (int j = 0; j < projections_; ++j)
        {
            double loop = 0.0;
            for (int k = 0; k < count_; ++k)
                loop += gen_[k] * nl_[j][k] * nl_[j][k];
            const double saturation = loop > 0.0 ? pmath::Sqrt(share / (0.558 * nlGain_ * loop)) : 1.0;
            // A new force law leaves the step's stored potentials stale; the
            // same one (a stroke, unchanged parameters) keeps the account.
            if (saturation != nlSaturation_[j] || nlGain_ != nlAccountGain_)
                nlHistory_ = 0;
            nlSaturation_[j] = saturation;
        }
        nlAccountGain_ = nlGain_;
    }

    static constexpr double kSleepEnergy = 1.0e-15; // J: about 130 dB under a firm stroke

    // Along projection j at S, with a its saturation and q = sqrt(1 + (S/a)^2):
    // the force g S^3 / q^3, cubic near rest and bounded beyond a so a very
    // hard stroke cannot run the explicit step away, and the potential it
    // derives from, g S^4 / ((1 + q)^2 q): g S^4 / 4 near rest, g a^3 |S|
    // far beyond a.
    double NonlinearForce(int j, double s) const noexcept
    {
        const double u = s / nlSaturation_[j];
        const double bounded = s / pmath::Sqrt(1.0 + u * u);
        return nlGain_ * bounded * bounded * bounded;
    }
    double NonlinearPotential(int j, double s) const noexcept
    {
        const double u = s / nlSaturation_[j];
        const double q = pmath::Sqrt(1.0 + u * u);
        const double s2 = s * s;
        return nlGain_ * s2 * s2 / ((1.0 + q) * (1.0 + q) * q);
    }

    // The explicit step evaluates the coupling's force once per step, so its
    // work along the step misses the potential's change by a third-order
    // term: a few % of a stroke's energy made or lost in the attack, either
    // way (cymbal at velocity 40: -2.7 %, at 127: +2.7 %), but at a deeply
    // saturated stroke a steady gain: a hi-hat struck at velocity 127 with
    // every knob at its top rang on at a level for seconds instead of
    // decaying (Perec.ParameterMatrix, 2026-12-16). Step counts that error
    // exactly from the projections, in the step's own energy (each mode's
    // q / gen, about twice its energy, plus the potential at both ends of
    // the step); whatever it has created on balance since the object woke
    // is taken back here out of the coupled modes, every
    // kRetuneInterval samples, scaling them together so the spectrum keeps
    // its shape. A stroke that loses energy is left exactly as stepped.
    void BalanceNonlinear() noexcept
    {
        double held = 0.0;
        for (int k = 0; k < count_; ++k)
            if (nlMode_[k])
                held += (y1_[k] * y1_[k] - c_[k] * y1_[k] * y2_[k] + s_[k] * y2_[k] * y2_[k]) / gen_[k];
        double potential = 0.0;
        for (int j = 0; j < projections_; ++j)
            potential += nlPotential_[j][0] + nlPotential_[j][1];
        const double target = held + potential - nlCreated_;
        // Scaling the modes by m scales every projection by m, so the step's
        // energy is m^2 held plus the potential at m S. Scaling the modes'
        // share alone by the excess would take the potential's fall on top:
        // up to 40 % of a hard-struck hat's energy at once. Newton from m = 1
        // falls on the convex energy from above, so it never takes too much;
        // what four steps leave stays on account.
        double keep = 0.0, energy = 0.0;
        if (target > 0.0)
        {
            keep = 1.0;
            for (int it = 0; it < 4; ++it)
            {
                energy = keep * keep * held;
                double slope = 2.0 * keep * held;
                for (int j = 0; j < projections_; ++j)
                    for (int h = 0; h < 2; ++h)
                    {
                        const double sj = nlS_[j][h];
                        energy += NonlinearPotential(j, keep * sj);
                        slope += NonlinearForce(j, keep * sj) * sj;
                    }
                if (energy <= target || slope <= 0.0)
                    break;
                keep -= (energy - target) / slope;
            }
        }
        for (int k = 0; k < count_; ++k)
            if (nlMode_[k])
            {
                y1_[k] *= keep;
                y2_[k] *= keep;
            }
        // The account goes on along the scaled trajectory: S is linear in
        // the modes, so the stored projections scale with them. Restarting
        // it instead would break the chain of steps whose errors cancel, and
        // taking back each restart's positive half would damp the modes.
        energy = keep * keep * held;
        for (int j = 0; j < projections_; ++j)
        {
            for (int h = 0; h < 2; ++h)
            {
                nlS_[j][h] *= keep;
                nlPotential_[j][h] = NonlinearPotential(j, nlS_[j][h]);
                energy += nlPotential_[j][h];
            }
            nlForce_[j] = -NonlinearForce(j, nlS_[j][1]);
        }
        nlCreated_ = target > 0.0 ? pmath::Max(energy - target, 0.0) : 0.0;
    }

    double Amplitude2(int k) const noexcept
    {
        const double q = y1_[k] * y1_[k] - c_[k] * y1_[k] * y2_[k] + s_[k] * y2_[k] * y2_[k];
        return q / (sinW_[k] * sinW_[k]);
    }

    // Moves every mode to w0 * ratio, keeping each mode's phase and amplitude,
    // and refreshes the input gains and the contacts' compliance.
    void ApplyRatio(double ratio, bool force) noexcept
    {
        for (int k = 0; k < count_; ++k)
        {
            const double wNew = pmath::Min(w0_[k] * ratio, 0.47 * pmath::kTwoPi);
            if (!force && wNew != w_[k])
                pmodal::RetuneDirectResonatorState(y1_[k], y2_[k], r_[k], w_[k], r_[k], wNew);
            w_[k] = wNew;
            double sw = 0.0, cw = 1.0;
            pmath::SinCos(wNew, sw, cw);
            sinW_[k] = sw;
            c_[k] = 2.0 * r_[k] * cw;
            s_[k] = r_[k] * r_[k];
            const double omega = wNew * fs_;
            // An impulse J moves the state by J r sin(w) / (m omega) (impulse
            // invariance); a force held over the step is J = F dt.
            gen_[k] = dt_ * r_[k] * sw / (mass_[k] * omega);
            genVol_[k] = gen_[k] * vol_[k];
        }
        for (int s = 0; s < kStrikers; ++s)
        {
            double compliance = 0.0;
            for (int k = 0; k < count_; ++k)
            {
                bhit_[s][k] = hit_[s][k] * gen_[k];
                compliance += hit_[s][k] * bhit_[s][k];
            }
            // MalletContact's compliance: the surface's displacement within
            // one step per newton of the force applied over it.
            compliance_[s] = compliance;
            double dl = 0.0, dr = 0.0;
            for (int k = 0; k < count_; ++k)
            {
                dl += accL_[k] * bhit_[s][k];
                dr += accR_[k] * bhit_[s][k];
            }
            directL_[s] = dl;
            directR_[s] = dr;
            if (contact_[s].Active())
                contact_[s].SetCompliance(compliance_[s] + damperGive_[s]);
        }
    }

    double fs_ = 48000.0, dt_ = 1.0 / 48000.0;
    int count_ = 0, projections_ = 0, counter_ = 0, sleepCounter_ = 0;
    bool sleeping_ = true, hasInput_ = false;
    double kappa_ = 0.0, maxRatio_ = 1.5, ratio_ = 1.0, tune_ = 1.0, bend_ = 1.0;
    double nlGain_ = 0.0, pressureSign_ = 1.0, lastForce_ = 0.0;
    double nlSaturation_[kProjections] {};
    // The energy account of the coupling's explicit step: the last two
    // projections, their potentials and the last force, how many of them are
    // from the step (a retune or new parameters move the modes outside it),
    // and the energy created on balance (BalanceNonlinear).
    double nlS_[kProjections][2] {}, nlPotential_[kProjections][2] {}, nlForce_[kProjections] {};
    double nlCreated_ = 0.0, nlAccountGain_ = 0.0;
    int nlHistory_ = 0;
    bool nlMode_[kMaxModes] {};

    double w0_[kMaxModes] {}, w_[kMaxModes] {}, r_[kMaxModes] {}, c_[kMaxModes] {}, s_[kMaxModes] {};
    double sinW_[kMaxModes] {}, mass_[kMaxModes] {}, vol_[kMaxModes] {}, strain_[kMaxModes] {};
    double gen_[kMaxModes] {}, genVol_[kMaxModes] {}, radL_[kMaxModes] {}, radR_[kMaxModes] {};
    double accL_[kMaxModes] {}, accR_[kMaxModes] {};
    double probe_[kMaxModes] {}, y1_[kMaxModes] {}, y2_[kMaxModes] {}, pred_[kMaxModes] {};
    double input_[kMaxModes] {};
    double hit_[kStrikers][kMaxModes] {}, bhit_[kStrikers][kMaxModes] {};
    double nl_[kProjections][kMaxModes] {};
    double compliance_[kStrikers] {};
    double directL_[kStrikers] {}, directR_[kStrikers] {};
    double damper_[kStrikers] {}, damperKeep_[kStrikers] {}, damperGive_[kStrikers] {};
    double directCoef_ = 0.4, directLpL_ = 0.0, directLpR_ = 0.0;
    int holdLeft_[kStrikers] {};
    MalletContact contact_[kStrikers];
};

} // namespace perec
