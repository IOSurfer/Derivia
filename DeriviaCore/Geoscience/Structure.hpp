#pragma once
#include "Landscape.hpp"

namespace Derivia::Geo
{
/// Sinusoidal bedrock folding perpendicular to strike.
struct FoldParameters
{
  double strikeRad = 0.0;             ///< Fold hinge strike azimuth in radians (0 = +east, pi/2 = +north).
  double wavelengthMeters = 150000.0; ///< Spatial wavelength perpendicular to strike (m).
  double amplitudeMeters = 600.0;     ///< Peak vertical deflection amplitude (m).
  double phaseRad = 0.0;              ///< Spatial phase offset (rad).
  void Validate() const;
};

/// Dipping planar fault offsetting subcell columns across the strike trace.
struct FaultParameters
{
  double originEastMeters = 0.0;  ///< Fault trace east coordinate (m).
  double originNorthMeters = 0.0; ///< Fault trace north coordinate (m).
  double strikeRad = 0.0;         ///< Fault strike azimuth in radians.
  double dipRad = 1.0472;         ///< Fault dip angle in radians from horizontal.
  double throwMeters = 800.0;     ///< Hanging-wall vertical displacement relative to footwall (m).
  void Validate() const;
};

/// Ellipsoidal magmatic intrusion inserted directly into intersected stratigraphic columns.
struct IntrusionParameters
{
  double centerEastMeters = 0.0;           ///< Ellipsoid center east offset (m).
  double centerNorthMeters = 0.0;          ///< Ellipsoid center north offset (m).
  double centerDepthMeters = 2000.0;       ///< Burial depth of intrusion center below top surface (m).
  double radiusEastMeters = 40000.0;       ///< Semi-axis along east (m).
  double radiusNorthMeters = 40000.0;      ///< Semi-axis along north (m).
  double halfHeightMeters = 600.0;         ///< Vertical half-thickness (m).
  std::uint64_t originId = 900000;         ///< Ledger origin assigned to the intrusive body.
  Mixture densityKgM3{ 0.0, 2900.0, 0.0 }; ///< Channel density vector (kg / m^3); at least one positive component.
  Eigen::VectorXd elementFractions;        ///< Optional normalized catalog element mass fractions summing to 1.
  void Validate() const;
};

/// Mohr-Coulomb / angle-of-repose rockfall relaxation along oversteepened scarps.
struct CollapseParameters
{
  double maxSlopeTangent = 0.65; ///< Maximum stable subcell-to-subcell surface slope tan(theta).
  int iterations = 12;           ///< Number of iterative gravity collapse relaxation sweeps.
  void Validate() const;
};

/// Apply sinusoidal structural folding while preserving all stratigraphic columns and masses.
LocalChunk ApplyFold(const LocalChunk& initial, const FoldParameters& params = {});

/// Offset hanging-wall columns relative to footwall across a planar fault while conserving all masses.
LocalChunk ApplyFault(const LocalChunk& initial, const FaultParameters& params = {});

/// Insert a 3D ellipsoidal magmatic body into host stratigraphic columns, splitting host strata conservatively.
LocalChunk ApplyIntrusion(const LocalChunk& initial, const IntrusionParameters& params = {});

/// Relax slopes exceeding maxSlopeTangent via top-down conserved scarp-to-talus mass transfers.
LocalLandscape ApplySlopeCollapse(const LocalChunk& initial, const CollapseParameters& params = {});
} // namespace Derivia::Geo
