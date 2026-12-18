#pragma once
#include "Chunks.hpp"

namespace Derivia::Geo
{
/// Controls for local subcell geomorphology and differential erosion.
struct LandscapeParameters
{
  int steps = 12;                         ///< Number of local geomorphic substeps.
  double dtMyr = 0.05;                    ///< Duration per substep in Myr.
  double diffusivityKm2Myr = 0.08;        ///< Hillslope diffusivity in km^2 per Myr.
  double streamPowerMyr = 0.15;           ///< Linear stream-power incision coefficient per Myr.
  double incisionCapMetersMyr = 120.0;    ///< Maximum vertical incision rate in meters per Myr.
  double upliftMetersMyr = 0.0;           ///< Differential bedrock datum uplift rate in meters per Myr.
  double precipitationMetersYr = 1.0;     ///< Local mean annual precipitation modulating fluvial discharge (m / yr).
  double seaLevelMeters = -1.0e9;         ///< Sea-level elevation datum; submarine subcells skip fluvial incision (m).
  double glacierErosionMetersMyr = 0.0;   ///< Basal glacial sliding erosion scale in meters per Myr.
  Mixture erodibility{ 1.0, 0.55, 0.35 }; ///< Relative erodibility multipliers for (UCC, LCC, NMORB).
  void Validate() const;
};

struct SubcellLandscape
{
  double baseElevationMeters;      ///< Bedrock datum elevation in meters (starts at -12000 m).
  double drainageAreaM2;           ///< Accumulated local D8 contributing area in square meters.
  double netElevationChangeMeters; ///< Final surface elevation minus initial surface elevation in meters.
  double netThicknessChangeMeters; ///< Final crustal thickness minus initial thickness in meters.
  int downstreamIndex;             ///< Steepest D8 neighbor index in chunk.subcells, or -1 for a sink.
  bool newlyExposedOutcrop;        ///< True when erosion exposed an older surface origin than initially present.
};

struct LocalLandscape
{
  LocalChunk chunk;
  std::vector<SubcellLandscape> metrics;
  double elapsedMyr;
  double totalTransportedKg;
  int exposedOutcropCount;
  int exposedDepositCount;
};

/// Evolve local hillslope diffusion, D8 fluvial incision and differential lithology erosion
/// on a subdivided chunk while conserving all rock channel and differentiated element masses.
LocalLandscape EvolveLandscape(const LocalChunk& initial, const LandscapeParameters& params = {});
} // namespace Derivia::Geo
