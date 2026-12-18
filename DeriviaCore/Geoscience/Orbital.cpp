#include "Orbital.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
Math::Vec GravityAccel(const Math::Vec& r, double mu) noexcept
{
  const double r2 = r.squaredNorm();
  const double rMag = std::sqrt(r2);
  if (!(rMag > 1e-12))
    return Math::Vec::Zero();
  return (-mu / (r2 * rMag)) * r;
}
} // namespace

void OrbitalState::Validate() const
{
  if (!std::isfinite(timeYears) || !positionAU.allFinite() || !velocityAUYr.allFinite())
    throw std::invalid_argument("orbital_state_nan");
  if (!(positionAU.norm() > 1e-4))
    throw std::invalid_argument("orbital_radius");
  if (!std::isfinite(muAU3Yr2) || muAU3Yr2 <= 0.0)
    throw std::invalid_argument("orbital_mu");
  if (!std::isfinite(meanObliquityDeg) || meanObliquityDeg < 0.0 || meanObliquityDeg > 90.0)
    throw std::invalid_argument("orbital_obliquity");
  if (!std::isfinite(solarConstantWM2) || solarConstantWM2 < 0.0)
    throw std::invalid_argument("solar_constant");
}

OrbitalState IntegrateOrbit(OrbitalState state, double dtYears, int substeps)
{
  state.Validate();
  if (!std::isfinite(dtYears) || dtYears < 0.0 || substeps < 1)
    throw std::invalid_argument("orbital_integration_step");
  if (dtYears == 0.0)
    return state;

  // 4th-order Forest-Ruth / Yoshida symplectic coefficients.
  constexpr double kTheta = 1.3512071919596578;
  constexpr double kW0 = -1.7024143839193153;
  constexpr double kW1 = kTheta;
  constexpr double c1 = 0.5 * kW1;
  constexpr double c2 = 0.5 * (kW0 + kW1);
  constexpr double c3 = c2;
  constexpr double c4 = c1;
  constexpr double d1 = kW1;
  constexpr double d2 = kW0;
  constexpr double d3 = kW1;

  // Exact Keplerian period folding for secular multi-kyr jumps when orbit is bound,
  // preserving long-term phase while keeping symplectic substeps bounded (h <= 1/144 yr).
  double dtIntegrate = dtYears;
  const double energy = SpecificOrbitalEnergy(state);
  if (energy < -1.0e-9 && dtYears > 4.0)
  {
    const double semiMajor = -state.muAU3Yr2 / (2.0 * energy);
    const double periodYr = 2.0 * std::numbers::pi * std::sqrt((semiMajor * semiMajor * semiMajor) / state.muAU3Yr2);
    if (std::isfinite(periodYr) && periodYr > 1.0e-3)
      dtIntegrate = std::fmod(dtYears, periodYr);
  }

  const int effSubsteps = std::max(substeps, static_cast<int>(std::ceil(dtIntegrate * 144.0)));
  const double h = effSubsteps > 0 ? dtIntegrate / static_cast<double>(effSubsteps) : 0.0;
  Math::Vec r = state.positionAU;
  Math::Vec v = state.velocityAUYr;
  const double mu = state.muAU3Yr2;

  for (int s = 0; s < effSubsteps; ++s)
  {
    r += (c1 * h) * v;
    v += (d1 * h) * GravityAccel(r, mu);
    r += (c2 * h) * v;
    v += (d2 * h) * GravityAccel(r, mu);
    r += (c3 * h) * v;
    v += (d3 * h) * GravityAccel(r, mu);
    r += (c4 * h) * v;
  }

  state.positionAU = r;
  state.velocityAUYr = v;
  state.timeYears += dtYears;
  if (state.moonPeriodDays > 0.0)
  {
    const double moonCycles = (dtYears * 365.25) / state.moonPeriodDays;
    state.moonPhaseRad = std::fmod(state.moonPhaseRad + 2.0 * std::numbers::pi * moonCycles, 2.0 * std::numbers::pi);
    if (state.moonPhaseRad < 0.0)
      state.moonPhaseRad += 2.0 * std::numbers::pi;
  }
  return state;
}

double SpecificOrbitalEnergy(const OrbitalState& state)
{
  state.Validate();
  return 0.5 * state.velocityAUYr.squaredNorm() - state.muAU3Yr2 / state.positionAU.norm();
}

double SpecificAngularMomentum(const OrbitalState& state)
{
  state.Validate();
  return state.positionAU.cross(state.velocityAUYr).norm();
}

double InstantaneousObliquityRad(const OrbitalState& state)
{
  state.Validate();
  const double cycle = state.obliquityPeriodYr > 0.0 ? std::sin(2.0 * std::numbers::pi * state.timeYears / state.obliquityPeriodYr) : 0.0;
  const double deg = std::clamp(state.meanObliquityDeg + state.obliquityAmpDeg * cycle, 0.0, 90.0);
  return deg * (std::numbers::pi / 180.0);
}

double TidalForcingFactor(const OrbitalState& state)
{
  state.Validate();
  const double rNorm = std::max(0.2, state.positionAU.norm());
  const double solarTerm = 0.30 / (rNorm * rNorm * rNorm);
  const double lunarSyzygy = std::abs(std::cos(state.moonPhaseRad));
  return std::clamp(0.70 + 0.40 * lunarSyzygy + 0.25 * solarTerm, 0.7, 1.4);
}

double SeasonalInsolation(double latRad, int seasonIndex, int slicesPerYear, const OrbitalState& state)
{
  state.Validate();
  if (slicesPerYear < 1)
    throw std::invalid_argument("slices_per_year");
  const double phase = (2.0 * std::numbers::pi * static_cast<double>(seasonIndex)) / static_cast<double>(slicesPerYear)
                       + (state.precessionPeriodYr > 0.0 ? 2.0 * std::numbers::pi * state.timeYears / state.precessionPeriodYr : 0.0);
  const double obliq = InstantaneousObliquityRad(state);
  const double decl = obliq * std::sin(phase);
  const double rAU = std::max(0.1, state.positionAU.norm());
  const double tanProd = -std::tan(std::clamp(latRad, -1.56, 1.56)) * std::tan(decl);
  double h0 = 0.0;
  if (tanProd <= -1.0)
    h0 = std::numbers::pi;
  else if (tanProd >= 1.0)
    h0 = 0.0;
  else
    h0 = std::acos(tanProd);

  const double geom = h0 * std::sin(latRad) * std::sin(decl) + std::cos(latRad) * std::cos(decl) * std::sin(h0);
  return std::max(0.0, (state.solarConstantWM2 / (std::numbers::pi * rAU * rAU)) * geom);
}

void PlanetProfile::Validate() const
{
  orbit.Validate();
  if (!std::isfinite(baseTempEquatorC) || !std::isfinite(baseTempPoleC) || baseTempEquatorC < baseTempPoleC)
    throw std::invalid_argument("planet_temp_bounds");
  if (!std::isfinite(basePrecipMYr) || basePrecipMYr < 0.0)
    throw std::invalid_argument("planet_precip");
  if (!std::isfinite(meanOceanDepthMeters) || meanOceanDepthMeters < 0.0)
    throw std::invalid_argument("planet_ocean_depth");
  if (biosphereSteps < 1 || !std::isfinite(biosphereDtKyr) || biosphereDtKyr <= 0.0 || civilizationSteps < 1 || equilibriumMonths < 12)
    throw std::invalid_argument("planet_era_steps");
}

PlanetProfile DefaultPlanetProfile()
{
  PlanetProfile p{};
  p.Validate();
  return p;
}
} // namespace Derivia::Geo
