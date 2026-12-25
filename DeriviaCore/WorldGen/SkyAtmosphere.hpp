#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{

/// Physical parameters for a spherical planetary atmosphere following
/// Sebastien Hillaire (EGSR 2020), "A Scalable and Production Ready Sky and
/// Atmosphere Rendering Technique". All distances are in kilometers (km) and
/// scattering/absorption coefficients are in km^-1.
struct AtmosphereParameters
{
  std::string presetId = "earth";

  // Planet & atmosphere shell radii (km)
  double bottomRadiusKm = 6360.0;
  double topRadiusKm = 6460.0;

  // Rayleigh scattering (molecules, lambda^-4) in km^-1 and exponential scale height (km)
  std::array<double, 3> rayleighScattering = { 5.802e-3, 13.558e-3, 33.100e-3 };
  double rayleighDensityExpScale = -1.0 / 8.0; // -1 / H_R (km^-1)

  // Mie scattering & absorption (aerosols / dust) in km^-1, phase asymmetry g, scale height (km)
  std::array<double, 3> mieScattering = { 3.996e-3, 3.996e-3, 3.996e-3 };
  std::array<double, 3> mieAbsorption = { 0.404e-3, 0.404e-3, 0.404e-3 }; // extinction = 4.40e-3
  double miePhaseG = 0.80;
  double mieDensityExpScale = -1.0 / 1.2; // -1 / H_M (km^-1)

  // Ozone Chappuis-band absorption (tent profile centered at absorptionPeakKm)
  std::array<double, 3> absorptionExtinction = { 0.650e-3, 1.881e-3, 0.085e-3 };
  double absorptionPeakKm = 25.0;
  double absorptionHalfWidthKm = 15.0;

  // Planetary ground diffuse albedo & top-of-atmosphere solar irradiance scale
  std::array<double, 3> groundAlbedo = { 0.30, 0.30, 0.30 };
  std::array<double, 3> solarIlluminance = { 1.0, 1.0, 1.0 };
};

struct AtmosphereLutSet
{
  AtmosphereParameters params{};
  int transmittanceWidth = 256;
  int transmittanceHeight = 64;
  // Row-major RGBA32F (4 floats per texel, alpha = 1.0)
  std::vector<float> transmittanceRgba;

  int multiScatterSize = 32;
  // Row-major RGBA32F (4 floats per texel, alpha = 1.0)
  std::vector<float> multiScatterRgba;
};

struct SkyViewLut
{
  int width = 192;
  int height = 108;
  std::vector<float> skyViewRgba;
};

/// Return built-in physical atmosphere presets:
/// "earth" (Hillaire 2020 Table 1), "vivid_ozone", "mars", "titan".
AtmosphereParameters MakeAtmospherePreset(const std::string& presetId);

/// Parse an atmosphere parameter override from JSON (supports "preset" base + field overrides).
AtmosphereParameters ParseAtmosphereParametersJson(const std::string& jsonStr);

/// Serialize AtmosphereParameters to a compact JSON object string.
std::string SerializeAtmosphereParametersJson(const AtmosphereParameters& params);

/// Sample local medium scattering, absorption and extinction at altitude hKm >= 0.
void SampleAtmosphereMedium(const AtmosphereParameters& p,
                            double altitudeKm,
                            std::array<double, 3>& outRayleighScat,
                            std::array<double, 3>& outMieScat,
                            std::array<double, 3>& outExtinction);

/// Hillaire 2020 / Bruneton 2008 UV <-> (viewHeight, viewZenithCosAngle) mapping for Transmittance LUT.
void TransmittanceUvToParams(const AtmosphereParameters& p, double u, double v, double& outViewHeightKm, double& outCosZenith);

void TransmittanceParamsToUv(const AtmosphereParameters& p, double viewHeightKm, double cosZenith, double& outU, double& outV);

/// Bake the Hillaire 2020 Transmittance LUT (256x64) and Multi-Scattering LUT (32x32)
/// in linear RGBA32F float buffers ready for direct GPU upload.
AtmosphereLutSet BakeAtmosphereLuts(const AtmosphereParameters& params, int transmittanceWidth = 256, int transmittanceHeight = 64, int multiScatterSize = 32);

/// Bilinearly sample Transmittance LUT at (altitudeKm, cosZenith).
std::array<double, 3> SampleTransmittanceLut(const AtmosphereLutSet& luts, double altitudeKm, double cosZenith);

/// Bilinearly sample Multi-Scattering LUT at (altitudeKm, cosSunZenith).
std::array<double, 3> SampleMultiScatterLut(const AtmosphereLutSet& luts, double altitudeKm, double cosSunZenith);

/// CPU reference integrator for Hillaire 2020 Section 5.4 nonlinear Sky-View LUT (192x108).
/// Useful for unit tests, headless audits, and server-side lighting evaluation.
SkyViewLut BakeSkyViewLut(const AtmosphereLutSet& luts,
                          double viewAltitudeKm,
                          const std::array<double, 3>& sunDirUnit,
                          int width = 192,
                          int height = 108,
                          int integrationSteps = 30);

/// Evaluate ray-sphere distance to outer atmosphere (or negative if no hit).
double RaySphereIntersectNearest(const std::array<double, 3>& ro, const std::array<double, 3>& rd, double sphereRadius);

} // namespace Derivia::WorldGen
