#pragma once

#include "DeriviaCore/Geoscience/Biosphere.hpp"
#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Geoscience/Evolution.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"

#include <cstdint>
#include <filesystem>
#include <string>

namespace Derivia::WorldGen
{
/// Complete versioned binary archive of a generated planet enabling instant reload without re-running simulation eras.
struct PlanetSnapshotArchive
{
  int subdivision = 4;
  std::uint64_t seed = 42;
  double radiusMeters = 6371200.0;
  double generationMs = 0.0;
  bool hasEras = false;
  int capitalCell = 0;
  std::string capitalName = "Capital";
  std::string overrideJson;
  double tempOffsetC = 0.0;
  double precipScale = 1.0;
  std::string worldgenContentHash;
  double horizontalScale = 50.0;
  double verticalScale = 5.0;

  Geo::State geoState{};
  Geo::PlanetarySurface surface{};
  Geo::BiosphereResult biosphere{};
  Geo::CivState civilization{};
  PlanetDerivedData derived{};
};

/// Atomically persist a checksum-protected binary planet snapshot (magic DRVPLNT1, schema v1).
bool SavePlanetSnapshotFile(const std::filesystem::path& path, const PlanetSnapshotArchive& archive, std::string* errorOut = nullptr);

/// Load and verify a binary planet snapshot, rebuilding transient KD-tree spatial indices on success.
bool LoadPlanetSnapshotFile(const std::filesystem::path& path, PlanetSnapshotArchive& archiveOut, std::string* errorOut = nullptr);
} // namespace Derivia::WorldGen
