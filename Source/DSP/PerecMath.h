#pragma once

// Setup-time special functions for the mode builders: Bessel functions of
// the first kind and their zeros (membrane and plate mode shapes). None of
// this runs per sample.

#include "ProtocodusDSP/Math/Builtins.h"
#include "ProtocodusDSP/Math/FastMath.h"

#include <cstdint>

namespace perec {

namespace pmath = protocodus::dsp::math;

// J_m(x), m >= 0, x >= 0, by Miller's backward recurrence normalised with
// J0 + 2 (J2 + J4 + ...) = 1 (Numerical Recipes' bessj): stable for every
// order and argument the builders use (m <= 24, x <= 80).
inline double BesselJ(int m, double x) noexcept
{
    if (x < 1.0e-12)
        return m == 0 ? 1.0 : 0.0;
    const int top = 2 * ((pmath::Max(m, static_cast<int>(x)) + 20 +
                          static_cast<int>(pmath::Sqrt(40.0 * pmath::Max(static_cast<double>(m), x)))) / 2);
    double above = 0.0, here = 1.0e-30, sum = 0.0, result = 0.0;
    for (int k = top; k > 0; --k)
    {
        const double below = 2.0 * k / x * here - above; // J_{k-1}
        above = here;
        here = below;
        if (pmath::Abs(here) > 1.0e200)
        {
            here *= 1.0e-200;
            above *= 1.0e-200;
            sum *= 1.0e-200;
            result *= 1.0e-200;
        }
        if (k - 1 == m)
            result = here;
        if ((k - 1) % 2 == 0 && k - 1 > 0)
            sum += 2.0 * here;
    }
    sum += here;
    return result / sum;
}

inline double BesselJPrime(int m, double x) noexcept
{
    if (m == 0)
        return -BesselJ(1, x);
    return 0.5 * (BesselJ(m - 1, x) - BesselJ(m + 1, x));
}

// The n-th positive zero (n >= 1) of J_m: McMahon's estimate, then Newton
// inside a bracket.
inline double BesselZero(int m, int n) noexcept
{
    const double beta = (n + 0.5 * m - 0.25) * pmath::kPi;
    const double mu = 4.0 * m * m;
    double x = beta - (mu - 1.0) / (8.0 * beta) - 4.0 * (mu - 1.0) * (7.0 * mu - 31.0) / (3.0 * pmath::Pow(8.0 * beta, 3.0));
    if (n == 1 && m > 0)
        x = m + 1.8557571 * pmath::Pow(static_cast<double>(m), 1.0 / 3.0) + 1.033150 * pmath::Pow(static_cast<double>(m), -1.0 / 3.0);
    if (m == 0 && n == 1)
        x = 2.404825557695773;
    for (int i = 0; i < 60; ++i)
    {
        const double f = BesselJ(m, x);
        const double d = BesselJPrime(m, x);
        if (d == 0.0)
            break;
        const double step = f / d;
        x -= pmath::Clamp(step, -0.5, 0.5);
        if (pmath::Abs(step) < 1.0e-13)
            break;
    }
    return x;
}

// Free-free bar: beta_n L for the n-th bending mode (n >= 1).
inline double FreeBarBeta(int n) noexcept
{
    constexpr double kFirst[4] = {4.730040744862704, 7.853204624095838, 10.99560783800167, 14.13716549125746};
    return n <= 4 ? kFirst[n - 1] : (2.0 * n + 1.0) * 0.5 * pmath::kPi;
}

// The n-th free-free bending mode's shape at x / L in [0, 1], peak near 2 at
// the ends.
inline double FreeBarShape(int n, double u) noexcept
{
    const double b = FreeBarBeta(n);
    const double z = b * u;
    // cosh z - s sinh z cancels for large b: written as 0.5 (1 - s) e^z +
    // 0.5 (1 + s) e^-z with 1 - s formed from e^-b terms.
    const double eb = pmath::Exp(-b);
    const double denom = 1.0 - eb * eb - 2.0 * pmath::Sin(b) * eb;
    const double oneMinusS = (pmath::Cos(b) - pmath::Sin(b) - eb) * 2.0 * eb / denom;
    const double s = 1.0 - oneMinusS;
    const double grow = (pmath::Cos(b) - pmath::Sin(b) - eb) * pmath::Exp(z - b) / denom;
    return grow + 0.5 * (1.0 + s) * pmath::Exp(-z) + pmath::Cos(z) - s * pmath::Sin(z);
}

// A deterministic setup-time random stream (SplitMix64), so every model's
// irregularities are the same on every machine.
struct SetupRandom
{
    std::uint64_t state;
    explicit SetupRandom(std::uint64_t seed) noexcept : state(seed * 0x9e3779b97f4a7c15u + 0x632be59bd9b4e019u) {}
    std::uint64_t Next() noexcept
    {
        std::uint64_t z = (state += 0x9e3779b97f4a7c15u);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9u;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebu;
        return z ^ (z >> 31);
    }
    double Unit() noexcept { return static_cast<double>(Next() >> 11) * 0x1.0p-53; }
    double Bipolar() noexcept { return 2.0 * Unit() - 1.0; }
};

} // namespace perec
