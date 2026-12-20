#pragma once

#include "DeriviaCore/Math/Sphere/Grid.hpp"

#include <cstdint>
#include <string_view>
#include <utility>

namespace Derivia::WorldGen
{
/// SplitMix64 integer hash mixer for deterministic procedural seeding.
std::uint64_t HashU64(std::uint64_t x);

/// Deterministic uniform pseudo-random value in [0, 1) keyed by seed and 2D integer indices.
double Hash01(std::uint64_t seed, int a, int b);

/// Cross-platform deterministic 64-bit FNV-1a hash for identifiers and rule IDs.
std::uint64_t HashString64(std::string_view text);

/// Local East-North-Up tangent plane chart anchored at a planetary dual cell.
struct TangentFrame
{
  Math::Vec originDir{ 0.0, 0.0, 1.0 };
  Math::Vec eastAxis{ 1.0, 0.0, 0.0 };
  Math::Vec northAxis{ 0.0, 1.0, 0.0 };
  double playableRadiusM = 127424.0; ///< Planet radius divided by horizontal scale (m).
};

/// Build a tangent plane chart centered on originCellId with playable radius in meters.
TangentFrame BuildTangentFrame(const Math::SurfaceGrid& grid, int originCellId, double planetRadiusMeters, double horizontalScale);

/// Map local tangent coordinates (wx east, wz south, in m) to a unit sphere direction.
Math::Vec LocalToSphereDir(const TangentFrame& frame, double wx, double wz);

/// Project a unit sphere direction onto the local tangent chart (outX east, outZ south, in m).
void ProjectSphereToLocal(const TangentFrame& frame, const Math::Vec& dirUnit, double& outX, double& outZ);

/// Map a sphere direction to clamped Mercator UV coordinates in [0, 1]^2 (+/-80 deg latitude).
std::pair<double, double> SphereDirToMercatorUv(const Math::Vec& dir);

/// Map Mercator UV coordinates in [0, 1]^2 (+/-80 deg latitude) to a unit sphere direction.
Math::Vec MercatorUvToSphereDir(double u, double v);

/// Locate the SurfaceGrid cell corresponding to Mercator UV coordinates in [0, 1]^2.
int MercatorUvToCell(const Math::SurfaceGrid& grid, double u, double v);
} // namespace Derivia::WorldGen
