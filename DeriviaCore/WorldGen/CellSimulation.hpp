#pragma once

#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"
#include "DeriviaCore/WorldGen/TerrainSolvers.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
/// Input configuration for whole-cell, connected multi-cell, or coupled river PDE simulation.
struct CellSimulationParams
{
  std::string simMode = "whole_cell"; ///< whole_cell | connected_cells | river_sim
  std::string graphJson;
  int originCellId = 0;
  double spanM = 0.0; ///< 0 selects automatic cell-diameter-scaled span.
  int resolution = 80;
  std::uint64_t seed = 0;
  bool connected = true;
  bool enableRiverSim = false;
  bool overrideCenterGraph = true;
  int pdeSteps = -1; ///< -1 defaults to 18 in river_sim mode, 0 otherwise.
  double pdeDt = 0.35;
  double pdeUplift = 0.28;
  double pdeK = 0.045;
  double pdeDiff = 0.06;
  int swSteps = 0;
  double swRain = 0.03;
  double carveDepthM = 12.0;
  int minOrder = 0; ///< 0 defaults to 3 in connected mode, 2 otherwise.
};

struct DrapedCellPolygon
{
  int cellId = 0;
  bool isCenter = false;
  std::string landformId;
  std::vector<Eigen::Vector3f> points; ///< Local mesh coordinates (x - x0, y + lift, z - z0).
};

/// Engine-agnostic whole-cell / multi-cell / coupled PDE hydrology simulation result.
struct CellSimulationResult
{
  bool ok = false;
  std::string error;
  int safeOrigin = 0;
  double effSpanM = 0.0;
  int res = 0;
  int stride = 0;
  double stepM = 0.0;
  double x0 = 0.0;
  double z0 = 0.0;
  double cellDiamM = 0.0;
  int neighborCount = 0;
  int pdeStepsUsed = 0;
  int swStepsUsed = 0;
  double meanErosionM = 0.0;

  std::vector<double> heights;
  std::vector<double> waterMask;
  std::vector<double> flowMask;
  std::vector<double> talusMask;
  std::vector<double> erosionField;
  std::vector<MacroCellSample> macroGrid;
  std::vector<Eigen::Vector3f> smoothNormals;
  Solvers::DrainageGraphResult drainage;
  std::vector<DrapedCellPolygon> cellPolygons;

  double minH = 0.0;
  double maxH = 0.0;
  double meanH = 0.0;
  double maxSlopeDeg = 0.0;
  double meanSlopeDeg = 0.0;
  double p90SlopeDeg = 0.0;
  double flatPct = 0.0;
  double cliffPct = 0.0;
};

/// Execute whole-cell, connected 1-ring multi-cell Soft-Voronoi, or coupled Fastscape/ShallowWater/Drainage simulation.
CellSimulationResult RunCellSimulation(const Math::SurfaceGrid& grid,
                                       const Geo::PlanetarySurface& surface,
                                       const PlanetDerivedData& derived,
                                       const WorldTerrainContext& tctx,
                                       const WorldGenCatalogs* wgPtr,
                                       double radiusMeters,
                                       double horizontalScale,
                                       double verticalScale,
                                       std::uint64_t planetSeed,
                                       const CellSimulationParams& params);
} // namespace Derivia::WorldGen
