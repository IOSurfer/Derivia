#pragma once

#include "DeriviaCore/WorldGen/RuleGraph.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
/// Typed wire categories enforced by the flora morphology DAG validator.
enum class FloraMorphPinType
{
  Skeleton, ///< Branching skeletal spine, nodes, tips, and trunk/branch geometry.
  Geometry  ///< Botanical foliage, flower/fruit, or deformed triangle geometry.
};

struct FloraMorphPinDef
{
  std::string name;
  FloraMorphPinType type = FloraMorphPinType::Geometry;
};

struct FloraMorphNodeDef
{
  std::string type;
  std::string category;
  std::string title;
  std::string description;
  std::vector<FloraMorphPinDef> inputs;
  std::vector<FloraMorphPinDef> outputs;
  std::vector<ParamDef> params;
};

struct FloraMorphValidation
{
  bool ok = false;
  int nodeCount = 0;
  int edgeCount = 0;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  std::vector<std::string> topoOrder;
};

/// Engine-agnostic procedural flora mesh output (Godot CW front-face convention: outward normal = normalize((c - a) x (b - a))).
struct FloraMorphMeshResult
{
  bool ok = false;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  double evalMs = 0.0; ///< Total evaluation duration (ms).
  int lodLevel = 0;    ///< 0 = full detail, 1 = simplified mid/far LOD.

  int triCount = 0;
  int skeletonTriCount = 0;
  int foliageTriCount = 0;
  int accentTriCount = 0;
  int anchorTipCount = 0;
  int anchorNodeCount = 0;

  float minY = 0.0f;            ///< Lowest vertex Y coordinate (m).
  float maxY = 0.0f;            ///< Highest vertex Y coordinate (m).
  float boundingRadiusM = 0.0f; ///< Horizontal + vertical bounding sphere radius around (0, midY, 0) (m).
  float roughness = 0.84f;      ///< Material PBR roughness in [0.15, 0.98].
  bool isGrounded = false;      ///< True when root base touches y in [-0.60, 0.12] m and maxY > 0.15 m.
  bool allFinite = true;        ///< True when all vertex positions, normals, colors, and UVs are finite.

  std::vector<float> positions; ///< Packed XYZ floats (triCount * 9).
  std::vector<float> normals;   ///< Packed unit outward normal XYZ floats (triCount * 9).
  std::vector<float> colors;    ///< Packed linear RGB floats (triCount * 9).
  std::vector<float> uvs;       ///< Packed UV floats (triCount * 6; v = normalized height for wind sway).
};

const char* FloraMorphPinTypeToString(FloraMorphPinType t);

/// Catalog-level description used to synthesize a fallback morphology graph.
struct FloraFallbackSpec
{
  std::string id;
  std::string grammar;  ///< Catalog grammar family (e.g. "conifer_weber_penn", "wetland_reed").
  double heightM = 4.0; ///< Nominal mature height (m).
  std::array<float, 3> trunkRgb{ 0.36f, 0.24f, 0.16f };
  std::array<float, 3> foliageRgb{ 0.22f, 0.50f, 0.30f };
  std::array<float, 3> accentRgb{ 0.30f, 0.58f, 0.34f };
  std::vector<std::string> tags;
  std::vector<std::string> functionalGroups;
};

/// Engine-agnostic procedural L-System & botanical/exotic primitive DAG evaluator.
/// Shared by headless servers, C++ unit tests, and Godot/Vulkan clients.
class FloraMorphologyEngine
{
public:
  /// Return the full catalog of supported flora morphology nodes, pins, and parameters.
  static std::vector<FloraMorphNodeDef> GetNodeDefs();

  /// Validate JSON syntax, node types, pin compatibility, acyclicity, and output reachability.
  static FloraMorphValidation ValidateGraph(const std::string& graphJson);

  /// Deterministically evaluate a .flora.morph.json DAG into flat POD triangle buffers.
  /// @param graphJson       JSON document with `nodes` and `edges`.
  /// @param seedOverride    When non-zero, mixed into all per-node RNG seeds for deterministic instance variation.
  /// @param lodLevel        0 = full detail, 1 = reduced-segment/reduced-density LOD1 mesh.
  /// @param maturityOverride Optional maturity scale multiplier (> 0 overrides final scale).
  static FloraMorphMeshResult EvaluateGraph(const std::string& graphJson, std::uint64_t seedOverride = 0, int lodLevel = 0, double maturityOverride = -1.0);

  /// Return curated built-in botanical & exotic archetype preset IDs.
  static std::vector<std::string> GetPresetIds();

  /// Return canonical JSON graph for a built-in preset ID (empty string if unknown).
  static std::string GetPresetGraphJson(const std::string& presetId);

  /// Build a deterministic fallback morphology graph for a catalog species that has no authored graph or imported model.
  static std::string BuildFallbackGraphJson(const FloraFallbackSpec& spec);
};
} // namespace Derivia::WorldGen
