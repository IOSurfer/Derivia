#include "DeriviaCore/WorldGen/SkyAtmosphere.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

namespace Derivia::WorldGen
{
namespace
{

constexpr double kPi = 3.14159265358979323846;

inline double Clamp(double x, double lo, double hi)
{
  return std::max(lo, std::min(hi, x));
}

inline double SafeSqrt(double x)
{
  return std::sqrt(std::max(0.0, x));
}

inline double RayleighPhase(double cosTheta)
{
  return (3.0 / (16.0 * kPi)) * (1.0 + cosTheta * cosTheta);
}

inline double CornetteShanksMiePhase(double cosTheta, double g)
{
  const double g2 = g * g;
  const double num = 3.0 * (1.0 - g2) * (1.0 + cosTheta * cosTheta);
  const double denom = 8.0 * kPi * (2.0 + g2) * std::pow(std::max(1e-4, 1.0 + g2 - 2.0 * g * cosTheta), 1.5);
  return num / denom;
}

inline std::array<double, 3> SampleRgbaBilinear(const std::vector<float>& buf, int w, int h, double u, double v)
{
  if (w <= 0 || h <= 0 || buf.size() < static_cast<size_t>(w * h * 4))
  {
    return { 1.0, 1.0, 1.0 };
  }
  const double fx = Clamp(u, 0.0, 1.0) * static_cast<double>(w - 1);
  const double fy = Clamp(v, 0.0, 1.0) * static_cast<double>(h - 1);
  const int x0 = static_cast<int>(std::floor(fx));
  const int y0 = static_cast<int>(std::floor(fy));
  const int x1 = std::min(x0 + 1, w - 1);
  const int y1 = std::min(y0 + 1, h - 1);
  const double tx = fx - static_cast<double>(x0);
  const double ty = fy - static_cast<double>(y0);

  auto fetch = [&](int x, int y, int c) -> double { return static_cast<double>(buf[static_cast<size_t>((y * w + x) * 4 + c)]); };

  std::array<double, 3> out{};
  for (int c = 0; c < 3; ++c)
  {
    const double a = fetch(x0, y0, c) * (1.0 - tx) + fetch(x1, y0, c) * tx;
    const double b = fetch(x0, y1, c) * (1.0 - tx) + fetch(x1, y1, c) * tx;
    out[c] = a * (1.0 - ty) + b * ty;
  }
  return out;
}

inline std::array<double, 3> ComputeOpticalTransmittanceToTop(const AtmosphereParameters& p, double viewHeightKm, double cosZenith, int steps = 40)
{
  const double r = Clamp(viewHeightKm, p.bottomRadiusKm + 1e-4, p.topRadiusKm - 1e-4);
  const double sinZenith = SafeSqrt(1.0 - cosZenith * cosZenith);
  const std::array<double, 3> ro = { 0.0, r, 0.0 };
  const std::array<double, 3> rd = { sinZenith, cosZenith, 0.0 };

  const double tTop = RaySphereIntersectNearest(ro, rd, p.topRadiusKm);
  if (tTop <= 0.0)
  {
    return { 1.0, 1.0, 1.0 };
  }

  std::array<double, 3> opticalDepth = { 0.0, 0.0, 0.0 };
  const double dt = tTop / static_cast<double>(steps);
  for (int i = 0; i < steps; ++i)
  {
    const double t = (static_cast<double>(i) + 0.5) * dt;
    const double px = ro[0] + rd[0] * t;
    const double py = ro[1] + rd[1] * t;
    const double alt = std::sqrt(px * px + py * py) - p.bottomRadiusKm;
    std::array<double, 3> rScat{}, mScat{}, ext{};
    SampleAtmosphereMedium(p, alt, rScat, mScat, ext);
    opticalDepth[0] += ext[0] * dt;
    opticalDepth[1] += ext[1] * dt;
    opticalDepth[2] += ext[2] * dt;
  }
  return {
    std::exp(-opticalDepth[0]),
    std::exp(-opticalDepth[1]),
    std::exp(-opticalDepth[2]),
  };
}

} // namespace

double RaySphereIntersectNearest(const std::array<double, 3>& ro, const std::array<double, 3>& rd, double sphereRadius)
{
  const double a = rd[0] * rd[0] + rd[1] * rd[1] + rd[2] * rd[2];
  const double b = 2.0 * (ro[0] * rd[0] + ro[1] * rd[1] + ro[2] * rd[2]);
  const double c = (ro[0] * ro[0] + ro[1] * ro[1] + ro[2] * ro[2]) - sphereRadius * sphereRadius;
  const double disc = b * b - 4.0 * a * c;
  if (disc < 0.0)
  {
    return -1.0;
  }
  const double s = std::sqrt(disc);
  const double t0 = (-b - s) / (2.0 * a);
  const double t1 = (-b + s) / (2.0 * a);
  if (t1 < 0.0)
  {
    return -1.0;
  }
  return (t0 >= 0.0) ? t0 : t1;
}

AtmosphereParameters MakeAtmospherePreset(const std::string& presetId)
{
  AtmosphereParameters p{};
  if (presetId == "vivid_ozone")
  {
    p.presetId = "vivid_ozone";
    // Enriched ozone & crisp marine aerosol for dramatic indigo-violet twilight + fiery sunsets
    p.rayleighScattering = { 5.802e-3, 13.558e-3, 33.100e-3 };
    p.mieScattering = { 5.40e-3, 4.90e-3, 4.20e-3 };
    p.mieAbsorption = { 0.55e-3, 0.55e-3, 0.55e-3 };
    p.miePhaseG = 0.82;
    p.absorptionExtinction = { 1.150e-3, 3.150e-3, 0.120e-3 };
    p.groundAlbedo = { 0.26, 0.28, 0.30 };
  }
  else if (presetId == "mars")
  {
    p.presetId = "mars";
    // Thin CO2 Rayleigh + iron-oxide suspended dust (butterscotch day sky, blue-tinted sunset!)
    p.bottomRadiusKm = 3389.5;
    p.topRadiusKm = 3489.5;
    p.rayleighScattering = { 19.918e-3 * 0.22, 13.57e-3 * 0.22, 5.75e-3 * 0.22 };
    p.rayleighDensityExpScale = -1.0 / 11.1;
    p.mieScattering = { 21.0e-3, 12.2e-3, 5.8e-3 };
    p.mieAbsorption = { 2.4e-3, 5.8e-3, 11.5e-3 };
    p.miePhaseG = 0.72;
    p.mieDensityExpScale = -1.0 / 4.5;
    p.absorptionExtinction = { 0.0, 0.0, 0.0 };
    p.groundAlbedo = { 0.42, 0.22, 0.14 };
  }
  else if (presetId == "titan")
  {
    p.presetId = "titan";
    // Dense golden nitrogen-methane organic tholin haze
    p.bottomRadiusKm = 2574.7;
    p.topRadiusKm = 2774.7;
    p.rayleighScattering = { 8.4e-3, 16.2e-3, 34.0e-3 };
    p.rayleighDensityExpScale = -1.0 / 21.0;
    p.mieScattering = { 18.5e-3, 13.8e-3, 5.2e-3 };
    p.mieAbsorption = { 1.8e-3, 4.6e-3, 14.5e-3 };
    p.miePhaseG = 0.76;
    p.mieDensityExpScale = -1.0 / 14.0;
    p.absorptionExtinction = { 0.35e-3, 1.25e-3, 3.80e-3 };
    p.absorptionPeakKm = 45.0;
    p.absorptionHalfWidthKm = 30.0;
    p.groundAlbedo = { 0.36, 0.27, 0.12 };
  }
  else
  {
    p.presetId = "earth";
  }
  return p;
}

AtmosphereParameters ParseAtmosphereParametersJson(const std::string& jsonStr)
{
  if (jsonStr.empty())
  {
    return MakeAtmospherePreset("earth");
  }
  try
  {
    const auto j = nlohmann::json::parse(jsonStr);
    if (!j.is_object())
    {
      return MakeAtmospherePreset("earth");
    }
    const std::string preset = j.value("preset", std::string("earth"));
    AtmosphereParameters p = MakeAtmospherePreset(preset);
    if (j.contains("bottom_radius_km"))
    {
      p.bottomRadiusKm = std::max(500.0, j.at("bottom_radius_km").get<double>());
    }
    if (j.contains("top_radius_km"))
    {
      p.topRadiusKm = std::max(p.bottomRadiusKm + 20.0, j.at("top_radius_km").get<double>());
    }
    auto readVec3 = [&](const char* key, std::array<double, 3>& dst)
    {
      if (j.contains(key) && j.at(key).is_array() && j.at(key).size() >= 3)
      {
        dst[0] = std::max(0.0, j.at(key)[0].get<double>());
        dst[1] = std::max(0.0, j.at(key)[1].get<double>());
        dst[2] = std::max(0.0, j.at(key)[2].get<double>());
      }
    };
    readVec3("rayleigh_scattering", p.rayleighScattering);
    readVec3("mie_scattering", p.mieScattering);
    readVec3("mie_absorption", p.mieAbsorption);
    readVec3("absorption_extinction", p.absorptionExtinction);
    readVec3("ground_albedo", p.groundAlbedo);
    readVec3("solar_illuminance", p.solarIlluminance);
    if (j.contains("rayleigh_scale_height_km"))
    {
      p.rayleighDensityExpScale = -1.0 / std::max(0.5, j.at("rayleigh_scale_height_km").get<double>());
    }
    if (j.contains("mie_scale_height_km"))
    {
      p.mieDensityExpScale = -1.0 / std::max(0.2, j.at("mie_scale_height_km").get<double>());
    }
    if (j.contains("mie_phase_g"))
    {
      p.miePhaseG = Clamp(j.at("mie_phase_g").get<double>(), -0.95, 0.96);
    }
    if (j.contains("absorption_peak_km"))
    {
      p.absorptionPeakKm = std::max(1.0, j.at("absorption_peak_km").get<double>());
    }
    if (j.contains("absorption_half_width_km"))
    {
      p.absorptionHalfWidthKm = std::max(1.0, j.at("absorption_half_width_km").get<double>());
    }
    return p;
  }
  catch (...)
  {
    return MakeAtmospherePreset("earth");
  }
}

std::string SerializeAtmosphereParametersJson(const AtmosphereParameters& p)
{
  nlohmann::json j;
  j["preset"] = p.presetId;
  j["bottom_radius_km"] = p.bottomRadiusKm;
  j["top_radius_km"] = p.topRadiusKm;
  j["rayleigh_scattering"] = p.rayleighScattering;
  j["rayleigh_density_exp_scale"] = p.rayleighDensityExpScale;
  j["mie_scattering"] = p.mieScattering;
  j["mie_absorption"] = p.mieAbsorption;
  j["mie_phase_g"] = p.miePhaseG;
  j["mie_density_exp_scale"] = p.mieDensityExpScale;
  j["absorption_extinction"] = p.absorptionExtinction;
  j["absorption_peak_km"] = p.absorptionPeakKm;
  j["absorption_half_width_km"] = p.absorptionHalfWidthKm;
  j["ground_albedo"] = p.groundAlbedo;
  j["solar_illuminance"] = p.solarIlluminance;
  return j.dump();
}

void SampleAtmosphereMedium(const AtmosphereParameters& p,
                            double altitudeKm,
                            std::array<double, 3>& outRayleighScat,
                            std::array<double, 3>& outMieScat,
                            std::array<double, 3>& outExtinction)
{
  const double h = std::max(0.0, altitudeKm);
  const double rDens = std::exp(h * p.rayleighDensityExpScale);
  const double mDens = std::exp(h * p.mieDensityExpScale);
  const double oDens = std::max(0.0, 1.0 - std::abs(h - p.absorptionPeakKm) / std::max(1e-3, p.absorptionHalfWidthKm));

  for (int c = 0; c < 3; ++c)
  {
    const double rs = p.rayleighScattering[c] * rDens;
    const double ms = p.mieScattering[c] * mDens;
    const double ma = p.mieAbsorption[c] * mDens;
    const double oa = p.absorptionExtinction[c] * oDens;
    outRayleighScat[c] = rs;
    outMieScat[c] = ms;
    outExtinction[c] = rs + ms + ma + oa;
  }
}

void TransmittanceUvToParams(const AtmosphereParameters& p, double u, double v, double& outViewHeightKm, double& outCosZenith)
{
  const double Rb = p.bottomRadiusKm;
  const double Rt = p.topRadiusKm;
  const double H = SafeSqrt(Rt * Rt - Rb * Rb);
  const double rho = H * Clamp(v, 0.0, 1.0);
  outViewHeightKm = SafeSqrt(rho * rho + Rb * Rb);

  const double dMin = Rt - outViewHeightKm;
  const double dMax = rho + H;
  const double d = dMin + Clamp(u, 0.0, 1.0) * (dMax - dMin);
  if (d <= 1e-6)
  {
    outCosZenith = 1.0;
  }
  else
  {
    outCosZenith = Clamp((H * H - rho * rho - d * d) / (2.0 * outViewHeightKm * d), -1.0, 1.0);
  }
}

void TransmittanceParamsToUv(const AtmosphereParameters& p, double viewHeightKm, double cosZenith, double& outU, double& outV)
{
  const double Rb = p.bottomRadiusKm;
  const double Rt = p.topRadiusKm;
  const double r = Clamp(viewHeightKm, Rb, Rt);
  const double H = SafeSqrt(Rt * Rt - Rb * Rb);
  const double rho = SafeSqrt(r * r - Rb * Rb);

  const double disc = r * r * (cosZenith * cosZenith - 1.0) + Rt * Rt;
  const double d = std::max(0.0, -r * cosZenith + SafeSqrt(disc));
  const double dMin = Rt - r;
  const double dMax = rho + H;
  outU = (dMax > dMin + 1e-6) ? Clamp((d - dMin) / (dMax - dMin), 0.0, 1.0) : 0.0;
  outV = (H > 1e-6) ? Clamp(rho / H, 0.0, 1.0) : 0.0;
}

AtmosphereLutSet BakeAtmosphereLuts(const AtmosphereParameters& params, int transmittanceWidth, int transmittanceHeight, int multiScatterSize)
{
  AtmosphereLutSet out{};
  out.params = params;
  out.transmittanceWidth = std::max(16, transmittanceWidth);
  out.transmittanceHeight = std::max(8, transmittanceHeight);
  out.multiScatterSize = std::max(8, multiScatterSize);

  // 1. Transmittance LUT (Hillaire 2020 Section 5.2)
  out.transmittanceRgba.resize(static_cast<size_t>(out.transmittanceWidth * out.transmittanceHeight * 4), 1.0f);
  for (int y = 0; y < out.transmittanceHeight; ++y)
  {
    const double v = (static_cast<double>(y) + 0.5) / static_cast<double>(out.transmittanceHeight);
    for (int x = 0; x < out.transmittanceWidth; ++x)
    {
      const double u = (static_cast<double>(x) + 0.5) / static_cast<double>(out.transmittanceWidth);
      double r = 0.0;
      double mu = 0.0;
      TransmittanceUvToParams(params, u, v, r, mu);
      const auto tr = ComputeOpticalTransmittanceToTop(params, r, mu, 40);
      const size_t idx = static_cast<size_t>((y * out.transmittanceWidth + x) * 4);
      out.transmittanceRgba[idx + 0] = static_cast<float>(tr[0]);
      out.transmittanceRgba[idx + 1] = static_cast<float>(tr[1]);
      out.transmittanceRgba[idx + 2] = static_cast<float>(tr[2]);
      out.transmittanceRgba[idx + 3] = 1.0f;
    }
  }

  // 2. Multi-Scattering LUT (Hillaire 2020 Section 5.3, isotropic infinite-order series)
  out.multiScatterRgba.resize(static_cast<size_t>(out.multiScatterSize * out.multiScatterSize * 4), 1.0f);

  // 64 uniform Fibonacci sphere directions
  constexpr int kDirSamples = 64;
  constexpr int kRaySteps = 20;
  constexpr double kIsoPhase = 1.0 / (4.0 * kPi);
  constexpr double kGoldenAngle = 2.39996322972865332;
  std::array<std::array<double, 3>, kDirSamples> dirs{};
  for (int i = 0; i < kDirSamples; ++i)
  {
    const double z = 1.0 - (2.0 * (static_cast<double>(i) + 0.5)) / static_cast<double>(kDirSamples);
    const double rxy = SafeSqrt(1.0 - z * z);
    const double phi = static_cast<double>(i) * kGoldenAngle;
    dirs[i] = { rxy * std::cos(phi), z, rxy * std::sin(phi) };
  }

  const double atmThickness = params.topRadiusKm - params.bottomRadiusKm;
  for (int y = 0; y < out.multiScatterSize; ++y)
  {
    const double v = (static_cast<double>(y) + 0.5) / static_cast<double>(out.multiScatterSize);
    const double alt = Clamp(v, 0.0, 1.0) * atmThickness;
    const double r0 = params.bottomRadiusKm + Clamp(alt, 0.005, atmThickness - 0.005);
    const std::array<double, 3> ro = { 0.0, r0, 0.0 };

    for (int x = 0; x < out.multiScatterSize; ++x)
    {
      const double u = (static_cast<double>(x) + 0.5) / static_cast<double>(out.multiScatterSize);
      const double cosSun = Clamp(u * 2.0 - 1.0, -1.0, 1.0);
      const double sinSun = SafeSqrt(1.0 - cosSun * cosSun);
      const std::array<double, 3> sunDir = { sinSun, cosSun, 0.0 };

      std::array<double, 3> l2nd = { 0.0, 0.0, 0.0 };
      std::array<double, 3> fMs = { 0.0, 0.0, 0.0 };

      for (int di = 0; di < kDirSamples; ++di)
      {
        const auto& rd = dirs[di];
        const double tGround = RaySphereIntersectNearest(ro, rd, params.bottomRadiusKm);
        const double tTop = RaySphereIntersectNearest(ro, rd, params.topRadiusKm);
        double tMax = tTop;
        bool hitGround = false;
        if (tGround >= 0.0 && (tMax < 0.0 || tGround < tMax))
        {
          tMax = tGround;
          hitGround = true;
        }
        if (tMax <= 0.0)
        {
          continue;
        }

        const double dt = tMax / static_cast<double>(kRaySteps);
        std::array<double, 3> throughput = { 1.0, 1.0, 1.0 };
        std::array<double, 3> lum = { 0.0, 0.0, 0.0 };
        std::array<double, 3> fAcc = { 0.0, 0.0, 0.0 };

        for (int s = 0; s < kRaySteps; ++s)
        {
          const double t = (static_cast<double>(s) + 0.5) * dt;
          const std::array<double, 3> pos = { ro[0] + rd[0] * t, ro[1] + rd[1] * t, ro[2] + rd[2] * t };
          const double pr = std::sqrt(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
          const double pAlt = pr - params.bottomRadiusKm;

          std::array<double, 3> rScat{}, mScat{}, ext{};
          SampleAtmosphereMedium(params, pAlt, rScat, mScat, ext);

          const double invR = 1.0 / std::max(1e-6, pr);
          const double pCosSun = (pos[0] * sunDir[0] + pos[1] * sunDir[1] + pos[2] * sunDir[2]) * invR;
          const double tShadow = RaySphereIntersectNearest(pos, sunDir, params.bottomRadiusKm);
          const double vis = (tShadow >= 0.0) ? 0.0 : 1.0;
          const auto tSun = SampleTransmittanceLut(out, pAlt, pCosSun);

          for (int c = 0; c < 3; ++c)
          {
            const double scat = rScat[c] + mScat[c];
            const double segT = std::exp(-ext[c] * dt);
            const double invExt = (ext[c] > 1e-7) ? ((1.0 - segT) / ext[c]) : dt;

            // Hillaire 2020 analytical segment integration (Eq. 6)
            const double sIn = vis * tSun[c] * scat * kIsoPhase;
            lum[c] += throughput[c] * sIn * invExt;
            fAcc[c] += throughput[c] * scat * invExt;
            throughput[c] *= segT;
          }
        }

        // Diffuse planetary ground bounce contribution
        if (hitGround)
        {
          const std::array<double, 3> gPos = { ro[0] + rd[0] * tMax, ro[1] + rd[1] * tMax, ro[2] + rd[2] * tMax };
          const double gr = std::sqrt(gPos[0] * gPos[0] + gPos[1] * gPos[1] + gPos[2] * gPos[2]);
          const double ndotl = std::max(0.0, (gPos[0] * sunDir[0] + gPos[1] * sunDir[1] + gPos[2] * sunDir[2]) / std::max(1e-6, gr));
          if (ndotl > 0.0)
          {
            const auto tSunG = SampleTransmittanceLut(out, 0.0, ndotl);
            for (int c = 0; c < 3; ++c)
            {
              lum[c] += throughput[c] * tSunG[c] * ndotl * (params.groundAlbedo[c] / kPi);
            }
          }
        }

        const double wDir = 1.0 / static_cast<double>(kDirSamples);
        for (int c = 0; c < 3; ++c)
        {
          l2nd[c] += lum[c] * wDir;
          fMs[c] += fAcc[c] * wDir;
        }
      }

      const size_t idx = static_cast<size_t>((y * out.multiScatterSize + x) * 4);
      for (int c = 0; c < 3; ++c)
      {
        // Infinite geometric series sum: Psi_ms = L_2nd / (1 - f_ms)
        const double denom = std::max(0.05, 1.0 - Clamp(fMs[c], 0.0, 0.95));
        out.multiScatterRgba[idx + c] = static_cast<float>(std::max(0.0, l2nd[c] / denom));
      }
      out.multiScatterRgba[idx + 3] = 1.0f;
    }
  }

  return out;
}

std::array<double, 3> SampleTransmittanceLut(const AtmosphereLutSet& luts, double altitudeKm, double cosZenith)
{
  double u = 0.0;
  double v = 0.0;
  TransmittanceParamsToUv(luts.params, luts.params.bottomRadiusKm + std::max(0.0, altitudeKm), Clamp(cosZenith, -1.0, 1.0), u, v);
  return SampleRgbaBilinear(luts.transmittanceRgba, luts.transmittanceWidth, luts.transmittanceHeight, u, v);
}

std::array<double, 3> SampleMultiScatterLut(const AtmosphereLutSet& luts, double altitudeKm, double cosSunZenith)
{
  const double atmThick = std::max(1.0, luts.params.topRadiusKm - luts.params.bottomRadiusKm);
  const double u = Clamp(cosSunZenith * 0.5 + 0.5, 0.0, 1.0);
  const double v = Clamp(altitudeKm / atmThick, 0.0, 1.0);
  return SampleRgbaBilinear(luts.multiScatterRgba, luts.multiScatterSize, luts.multiScatterSize, u, v);
}

SkyViewLut BakeSkyViewLut(const AtmosphereLutSet& luts, double viewAltitudeKm, const std::array<double, 3>& sunDirUnit, int width, int height, int integrationSteps)
{
  SkyViewLut out{};
  out.width = std::max(16, width);
  out.height = std::max(16, height);
  out.skyViewRgba.resize(static_cast<size_t>(out.width * out.height * 4), 1.0f);

  const auto& p = luts.params;
  const double alt = Clamp(viewAltitudeKm, 0.002, p.topRadiusKm - p.bottomRadiusKm - 0.1);
  const double r0 = p.bottomRadiusKm + alt;
  const std::array<double, 3> ro = { 0.0, r0, 0.0 };

  // Canonical sun in XY plane (matches Sky-View relative azimuth convention)
  const double cosSunZ = Clamp(sunDirUnit[1], -1.0, 1.0);
  const double sinSunZ = SafeSqrt(1.0 - cosSunZ * cosSunZ);
  const std::array<double, 3> sunDir = { sinSunZ, cosSunZ, 0.0 };
  const int steps = std::max(8, integrationSteps);

  for (int y = 0; y < out.height; ++y)
  {
    const double v = (static_cast<double>(y) + 0.5) / static_cast<double>(out.height);
    // Hillaire 2020 Section 5.4 nonlinear latitude mapping (dense near horizon v=0.5)
    double adjV = 0.0;
    if (v < 0.5)
    {
      const double c = 1.0 - 2.0 * v;
      adjV = -c * c;
    }
    else
    {
      const double c = 2.0 * v - 1.0;
      adjV = c * c;
    }
    const double lat = adjV * (kPi * 0.5);
    const double cosLat = std::cos(lat);
    const double sinLat = std::sin(lat);

    for (int x = 0; x < out.width; ++x)
    {
      const double u = (static_cast<double>(x) + 0.5) / static_cast<double>(out.width);
      const double az = (u * 2.0 - 1.0) * kPi;
      const std::array<double, 3> rd = { cosLat * std::cos(az), sinLat, cosLat * std::sin(az) };

      const double tGround = RaySphereIntersectNearest(ro, rd, p.bottomRadiusKm);
      const double tTop = RaySphereIntersectNearest(ro, rd, p.topRadiusKm);
      double tMax = tTop;
      if (tGround >= 0.0 && (tMax < 0.0 || tGround < tMax))
      {
        tMax = tGround;
      }

      std::array<double, 3> lum = { 0.0, 0.0, 0.0 };
      if (tMax > 0.0)
      {
        const double cosTheta = Clamp(rd[0] * sunDir[0] + rd[1] * sunDir[1] + rd[2] * sunDir[2], -1.0, 1.0);
        const double phR = RayleighPhase(cosTheta);
        const double phM = CornetteShanksMiePhase(cosTheta, p.miePhaseG);

        std::array<double, 3> throughput = { 1.0, 1.0, 1.0 };
        double tPrev = 0.0;
        for (int s = 1; s <= steps; ++s)
        {
          // Quadratic step distribution concentrates samples near the observer (lower dense atmosphere)
          const double f = static_cast<double>(s) / static_cast<double>(steps);
          const double tCur = tMax * f * f;
          const double dt = tCur - tPrev;
          const double tMid = 0.5 * (tPrev + tCur);
          tPrev = tCur;

          const std::array<double, 3> pos = { ro[0] + rd[0] * tMid, ro[1] + rd[1] * tMid, ro[2] + rd[2] * tMid };
          const double pr = std::sqrt(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
          const double pAlt = pr - p.bottomRadiusKm;
          const double pCosSun = (pos[0] * sunDir[0] + pos[1] * sunDir[1] + pos[2] * sunDir[2]) / std::max(1e-6, pr);

          std::array<double, 3> rScat{}, mScat{}, ext{};
          SampleAtmosphereMedium(p, pAlt, rScat, mScat, ext);

          const double tShadow = RaySphereIntersectNearest(pos, sunDir, p.bottomRadiusKm);
          const double vis = (tShadow >= 0.0) ? 0.0 : 1.0;
          const auto tSun = SampleTransmittanceLut(luts, pAlt, pCosSun);
          const auto psiMs = SampleMultiScatterLut(luts, pAlt, pCosSun);

          for (int c = 0; c < 3; ++c)
          {
            const double segT = std::exp(-ext[c] * dt);
            const double invExt = (ext[c] > 1e-7) ? ((1.0 - segT) / ext[c]) : dt;
            const double singleScat = vis * tSun[c] * (rScat[c] * phR + mScat[c] * phM);
            const double multiScat = psiMs[c] * (rScat[c] + mScat[c]);
            lum[c] += throughput[c] * (singleScat + multiScat) * p.solarIlluminance[c] * invExt;
            throughput[c] *= segT;
          }
        }
      }

      const size_t idx = static_cast<size_t>((y * out.width + x) * 4);
      out.skyViewRgba[idx + 0] = static_cast<float>(lum[0]);
      out.skyViewRgba[idx + 1] = static_cast<float>(lum[1]);
      out.skyViewRgba[idx + 2] = static_cast<float>(lum[2]);
      out.skyViewRgba[idx + 3] = 1.0f;
    }
  }
  return out;
}

} // namespace Derivia::WorldGen
