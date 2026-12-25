#include "DeriviaCore/WorldGen/RuleGraph.hpp"

#include "DeriviaCore/WorldGen/GeomorphOperators.hpp"
#include "DeriviaCore/WorldGen/TerrainSolvers.hpp"

#include "DeriviaCore/Math/Noise.hpp"
#include "DeriviaCore/Math/Spatial/SpatialHashGrid.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <numeric>
#include <queue>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Derivia::WorldGen
{
namespace
{
using json = nlohmann::json;

struct InternalParamDef
{
  std::string name;
  std::string type; // "float", "int", "bool", "string", "enum"
  json defaultVal;
  double minVal = -1e9;
  double maxVal = 1e9;
  std::vector<std::string> enumValues;
};

struct InternalNodeDef
{
  std::string type;
  std::string category;
  std::string title;
  std::vector<PinDef> inputs;
  std::vector<PinDef> outputs;
  std::vector<InternalParamDef> params;
};

struct GraphNode
{
  std::string id;
  std::string type;
  double posX = 0.0;
  double posY = 0.0;
  json params = json::object();
};

struct GraphEdge
{
  std::string fromNode;
  std::string fromPin;
  std::string toNode;
  std::string toPin;
};

struct ParsedGraph
{
  bool ok = false;
  std::string error;
  std::vector<GraphNode> nodes;
  std::vector<GraphEdge> edges;
  std::unordered_map<std::string, size_t> nodeIndex;
};

struct ScalarGrid
{
  int stride = 0;
  std::vector<double> data;
  double Sample(int ix, int iz) const
  {
    ix = std::clamp(ix, 0, stride - 1);
    iz = std::clamp(iz, 0, stride - 1);
    return data[iz * stride + ix];
  }
  double SampleBilinear(double fx, double fz) const
  {
    fx = std::clamp(fx, 0.0, static_cast<double>(stride - 1) - 1e-6);
    fz = std::clamp(fz, 0.0, static_cast<double>(stride - 1) - 1e-6);
    const int x0 = static_cast<int>(std::floor(fx));
    const int z0 = static_cast<int>(std::floor(fz));
    const double tx = fx - x0;
    const double tz = fz - z0;
    const double a = Sample(x0, z0);
    const double b = Sample(x0 + 1, z0);
    const double c = Sample(x0, z0 + 1);
    const double d = Sample(x0 + 1, z0 + 1);
    const double top = a + (b - a) * tx;
    const double bot = c + (d - c) * tx;
    return top + (bot - top) * tz;
  }
};

struct CategoryGrid
{
  int stride = 0;
  std::vector<std::string> ids;
  std::vector<double> scores;
};

std::string FormatDouble(double v, int prec = 2)
{
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(prec) << v;
  return oss.str();
}

const std::vector<InternalNodeDef>& GetRegistry()
{
  static const std::vector<InternalNodeDef> kDefs = {
    // Inputs
    { "InputMacroElev", "Input", "Macro Elevation", {}, { { "elev", PinType::Scalar }, { "signed_elev", PinType::Scalar } }, { { "relief_gain", "float", 1.0, 0.0, 4.0, {} } } },
    { "InputClimate",
      "Input",
      "Macro Climate & River",
      {},
      {
        { "temp_c", PinType::Scalar },
        { "precip_m", PinType::Scalar },
        { "river_mask", PinType::Scalar },
        { "snowline_m", PinType::Scalar },
        { "river_discharge", PinType::Scalar },
        { "wind_x", PinType::Scalar },
        { "wind_z", PinType::Scalar },
        { "wind_speed", PinType::Scalar },
        { "valley_mask", PinType::Scalar },
      },
      {} },
    { "InputGeology",
      "Input",
      "Geology & Tectonics",
      {},
      {
        { "weathering", PinType::Scalar },
        { "tectonic_strain", PinType::Scalar },
        { "crust_age", PinType::Scalar },
        { "coastal_dist", PinType::Scalar },
        { "slope_dir_x", PinType::Scalar },
        { "slope_dir_z", PinType::Scalar },
        { "strike_x", PinType::Scalar },
        { "strike_z", PinType::Scalar },
      },
      {} },
    { "InputSlope", "Input", "Slope (deg)", { { "height", PinType::Scalar } }, { { "slope_deg", PinType::Scalar } }, {} },
    // Terrain / Scalar Field (Full Procedural Noise Suite)
    { "NoiseFbm2D",
      "Field",
      "FBM Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 0.008, 0.0002, 0.25, {} },
        { "octaves", "int", 4, 1, 10, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.5, 0.1, 0.9, {} },
        { "basis", "enum", "simplex", 0.0, 0.0, { "simplex", "perlin", "value" } },
        { "amp", "float", 24.0, -250.0, 250.0, {} },
        { "seed_offset", "int", 11, -9999, 9999, {} },
      } },
    { "NoiseRidged2D",
      "Field",
      "Ridged Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 0.006, 0.0002, 0.25, {} },
        { "octaves", "int", 4, 1, 10, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.5, 0.1, 0.9, {} },
        { "power", "float", 1.6, 0.5, 4.0, {} },
        { "basis", "enum", "simplex", 0.0, 0.0, { "simplex", "perlin", "value" } },
        { "amp", "float", 42.0, 0.0, 280.0, {} },
        { "seed_offset", "int", 37, -9999, 9999, {} },
      } },
    { "NoiseBillow2D",
      "Field",
      "Billow Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 0.006, 0.0002, 0.25, {} },
        { "octaves", "int", 4, 1, 10, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.5, 0.1, 0.9, {} },
        { "sharpness", "float", 1.0, 0.4, 3.0, {} },
        { "basis", "enum", "simplex", 0.0, 0.0, { "simplex", "perlin", "value" } },
        { "amp", "float", 36.0, -250.0, 250.0, {} },
        { "seed_offset", "int", 43, -9999, 9999, {} },
      } },
    { "NoiseWorley2D",
      "Field",
      "Worley / Voronoi Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar }, { "edge_mask", PinType::Scalar }, { "cell_id", PinType::Scalar } },
      {
        { "freq", "float", 0.005, 0.0002, 0.25, {} },
        { "jitter", "float", 0.92, 0.0, 1.0, {} },
        { "metric", "enum", "euclidean", 0.0, 0.0, { "euclidean", "manhattan", "chebyshev" } },
        { "output_mode", "enum", "f2_minus_f1", 0.0, 0.0, { "f1", "f2", "f2_minus_f1", "f1_plus_f2", "cell_id" } },
        { "smoothness", "float", 0.0, 0.0, 1.0, {} },
        { "octaves", "int", 2, 1, 6, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.45, 0.1, 0.9, {} },
        { "amp", "float", 32.0, -250.0, 250.0, {} },
        { "seed_offset", "int", 53, -9999, 9999, {} },
      } },
    { "NoiseCurl2D",
      "Field",
      "Curl Flow Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "vx", PinType::Scalar }, { "vz", PinType::Scalar }, { "magnitude", PinType::Scalar }, { "streamfunction", PinType::Scalar } },
      {
        { "freq", "float", 0.004, 0.0002, 0.25, {} },
        { "octaves", "int", 3, 1, 8, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.5, 0.1, 0.9, {} },
        { "amp", "float", 1.0, 0.0, 200.0, {} },
        { "seed_offset", "int", 59, -9999, 9999, {} },
      } },
    { "NoiseGabor2D",
      "Field",
      "Gabor Anisotropic Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 0.004, 0.0002, 0.15, {} },
        { "bandwidth", "float", 0.45, 0.08, 2.5, {} },
        { "angle_deg", "float", 30.0, -180.0, 180.0, {} },
        { "impulses", "int", 8, 1, 16, {} },
        { "isotropy", "float", 0.12, 0.0, 1.0, {} },
        { "align_mode", "enum", "strike", 0.0, 0.0, { "none", "slope", "strike", "wind" } },
        { "amp", "float", 34.0, -250.0, 250.0, {} },
        { "seed_offset", "int", 61, -9999, 9999, {} },
      } },
    { "NoiseSwiss2D",
      "Field",
      "Swiss Erosion Turbulence 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar }, { "slope_factor", PinType::Scalar } },
      {
        { "freq", "float", 0.004, 0.0002, 0.25, {} },
        { "octaves", "int", 5, 1, 10, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.52, 0.1, 0.9, {} },
        { "warp_strength", "float", 0.18, 0.0, 2.0, {} },
        { "slope_damp", "float", 1.1, 0.0, 4.0, {} },
        { "amp", "float", 56.0, 0.0, 300.0, {} },
        { "seed_offset", "int", 67, -9999, 9999, {} },
      } },
    { "NoiseMultifractal2D",
      "Field",
      "Multifractal Terrain Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "mode", "enum", "hybrid", 0.0, 0.0, { "hybrid", "hetero", "ridged_hybrid" } },
        { "freq", "float", 0.0035, 0.0002, 0.25, {} },
        { "octaves", "int", 5, 1, 10, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "h_exp", "float", 0.72, 0.1, 2.0, {} },
        { "offset", "float", 0.75, 0.1, 2.5, {} },
        { "ridge_power", "float", 1.8, 0.5, 4.0, {} },
        { "basis", "enum", "simplex", 0.0, 0.0, { "simplex", "perlin", "value" } },
        { "amp", "float", 72.0, 0.0, 320.0, {} },
        { "seed_offset", "int", 71, -9999, 9999, {} },
      } },
    // PDE Geomorphology Solvers
    { "StreamPowerPDE2D",
      "PDE",
      "Stream-Power Fastscape PDE 2D",
      { { "height", PinType::Scalar }, { "uplift_mod", PinType::Scalar }, { "erodibility_mod", PinType::Scalar } },
      { { "height", PinType::Scalar },
        { "drainage_area", PinType::Scalar },
        { "erosion_mask", PinType::Scalar },
        { "ridge_mask", PinType::Scalar },
        { "stream_order", PinType::Scalar } },
      {
        { "iterations", "int", 24, 1, 160, {} },
        { "dt", "float", 0.35, 0.02, 4.0, {} },
        { "uplift_rate", "float", 0.35, 0.0, 15.0, {} },
        { "erodibility_k", "float", 0.045, 0.0005, 1.5, {} },
        { "area_exp_m", "float", 0.5, 0.1, 1.2, {} },
        { "slope_exp_n", "float", 1.0, 0.5, 2.0, {} },
        { "diffusion_d", "float", 0.08, 0.0, 4.0, {} },
        { "sea_level_m", "float", 0.0, -500.0, 500.0, {} },
        { "pin_boundary", "bool", true, 0.0, 1.0, {} },
      } },
    { "NonlinearDiffusionPDE2D",
      "PDE",
      "Nonlinear Hillslope Diffusion PDE 2D",
      { { "height", PinType::Scalar }, { "diff_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "flux_mag", PinType::Scalar }, { "curvature", PinType::Scalar } },
      {
        { "mode", "enum", "roering", 0.0, 0.0, { "roering", "perona_malik", "linear", "anisotropic" } },
        { "iterations", "int", 20, 1, 160, {} },
        { "dt", "float", 0.25, 0.02, 1.0, {} },
        { "diffusivity", "float", 1.0, 0.02, 4.0, {} },
        { "critical_slope_deg", "float", 32.0, 6.0, 75.0, {} },
        { "anisotropy", "float", 0.65, 0.0, 0.95, {} },
        { "strike_deg", "float", 30.0, -180.0, 180.0, {} },
        { "pin_boundary", "bool", true, 0.0, 1.0, {} },
      } },
    { "ShallowWaterPDE2D",
      "PDE",
      "Shallow-Water Pipe Erosion PDE 2D",
      { { "height", PinType::Scalar }, { "rain_mod", PinType::Scalar } },
      { { "height", PinType::Scalar },
        { "water_depth", PinType::Scalar },
        { "flow_speed", PinType::Scalar },
        { "sediment_deposit", PinType::Scalar },
        { "erosion_depth", PinType::Scalar } },
      {
        { "iterations", "int", 32, 1, 160, {} },
        { "dt", "float", 0.12, 0.02, 0.45, {} },
        { "rain_rate", "float", 0.025, 0.001, 0.5, {} },
        { "evap_rate", "float", 0.03, 0.0, 0.4, {} },
        { "sediment_capacity", "float", 1.8, 0.05, 12.0, {} },
        { "dissolve_rate", "float", 0.28, 0.0, 0.9, {} },
        { "deposit_rate", "float", 0.24, 0.0, 0.9, {} },
        { "gravity", "float", 9.81, 1.0, 25.0, {} },
        { "pin_boundary", "bool", true, 0.0, 1.0, {} },
      } },
    { "ReactionDiffusionPDE2D",
      "PDE",
      "Reaction-Diffusion Turing PDE 2D",
      { { "feed_mod", PinType::Scalar } },
      { { "height_delta", PinType::Scalar }, { "field_u", PinType::Scalar }, { "field_v", PinType::Scalar } },
      {
        { "iterations", "int", 60, 1, 240, {} },
        { "dt", "float", 1.0, 0.1, 1.2, {} },
        { "feed_f", "float", 0.037, 0.005, 0.12, {} },
        { "kill_k", "float", 0.06, 0.02, 0.09, {} },
        { "diff_u", "float", 0.16, 0.02, 0.22, {} },
        { "diff_v", "float", 0.08, 0.01, 0.16, {} },
        { "amp_m", "float", 18.0, -150.0, 150.0, {} },
        { "seed_freq", "float", 0.012, 0.0005, 0.1, {} },
        { "seed_offset", "int", 89, -9999, 9999, {} },
      } },
    // Graph-Theory Geomorphology & Hydrology Solvers
    { "DrainageGraph2D",
      "Graph",
      "Drainage Graph & Strahler River 2D",
      { { "height", PinType::Scalar } },
      { { "height", PinType::Scalar },
        { "strahler_order", PinType::Scalar },
        { "drainage_area", PinType::Scalar },
        { "river_mask", PinType::Scalar },
        { "lake_mask", PinType::Scalar },
        { "watershed_id", PinType::Scalar },
        { "dist_to_river", PinType::Scalar } },
      {
        { "carve_depth_m", "float", 14.0, 0.0, 120.0, {} },
        { "carve_width_exp", "float", 0.45, 0.1, 1.5, {} },
        { "min_order", "int", 2, 1, 6, {} },
        { "valley_spread_m", "float", 120.0, 12.0, 1200.0, {} },
        { "fill_depressions", "bool", true, 0.0, 1.0, {} },
        { "lake_threshold_m", "float", 0.6, 0.05, 25.0, {} },
        { "sea_level_m", "float", 0.0, -500.0, 500.0, {} },
      } },
    { "RidgeSkeletonGraph2D",
      "Graph",
      "Ridge Skeleton MST Graph 2D",
      { { "amp_mod", PinType::Scalar } },
      { { "height", PinType::Scalar },
        { "ridge_mask", PinType::Scalar },
        { "order_field", PinType::Scalar },
        { "node_mask", PinType::Scalar },
        { "dist_to_ridge", PinType::Scalar } },
      {
        { "node_spacing_m", "float", 480.0, 80.0, 4000.0, {} },
        { "branch_factor", "float", 0.72, 0.15, 1.0, {} },
        { "loop_ratio", "float", 0.18, 0.0, 0.8, {} },
        { "trunk_height_m", "float", 140.0, 5.0, 600.0, {} },
        { "taper_exp", "float", 0.85, 0.2, 2.5, {} },
        { "ridge_width_m", "float", 220.0, 25.0, 1800.0, {} },
        { "profile_sharpness", "float", 1.45, 0.6, 3.5, {} },
        { "warp_m", "float", 95.0, 0.0, 600.0, {} },
        { "strike_deg", "float", 30.0, -180.0, 180.0, {} },
        { "anisotropy", "float", 0.45, 0.0, 0.95, {} },
        { "seed_offset", "int", 97, -9999, 9999, {} },
      } },
    { "GeodesicPathGraph2D",
      "Graph",
      "Dijkstra Geodesic Path Graph 2D",
      { { "height", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "path_mask", PinType::Scalar }, { "cost_field", PinType::Scalar }, { "dist_to_path", PinType::Scalar } },
      {
        { "path_count", "int", 4, 1, 16, {} },
        { "cost_slope_weight", "float", 3.2, 0.0, 20.0, {} },
        { "cost_noise_weight", "float", 1.6, 0.0, 10.0, {} },
        { "carve_depth_m", "float", 24.0, 0.0, 180.0, {} },
        { "channel_width_m", "float", 65.0, 8.0, 600.0, {} },
        { "meander_freq", "float", 0.0025, 0.0002, 0.05, {} },
        { "seed_offset", "int", 101, -9999, 9999, {} },
      } },
    { "DomainWarp2D",
      "Field",
      "Domain Warp 2D",
      { { "field", PinType::Scalar }, { "warp_mod", PinType::Scalar } },
      { { "field", PinType::Scalar } },
      {
        { "warp_freq", "float", 0.005, 0.0005, 0.2, {} },
        { "warp_amp", "float", 22.0, 0.0, 120.0, {} },
        { "seed_offset", "int", 73, -9999, 9999, {} },
      } },
    { "Terrace",
      "Field",
      "Terrace",
      { { "field", PinType::Scalar }, { "strength_mod", PinType::Scalar } },
      { { "field", PinType::Scalar } },
      {
        { "step_m", "float", 12.0, 1.0, 80.0, {} },
        { "strength", "float", 0.45, 0.0, 1.0, {} },
        { "sharpness", "float", 0.44, 0.1, 0.95, {} },
        { "jitter_m", "float", 0.0, 0.0, 25.0, {} },
      } },
    { "MathCombine",
      "Field",
      "Math Combine",
      { { "a", PinType::Scalar }, { "b", PinType::Scalar } },
      { { "out", PinType::Scalar } },
      {
        { "op", "enum", "add", 0.0, 0.0, { "add", "sub", "mul", "min", "max", "lerp" } },
        { "weight", "float", 1.0, -5.0, 5.0, {} },
        { "bias", "float", 0.0, -200.0, 200.0, {} },
      } },
    { "CustomExpr",
      "Field",
      "Custom Math Expr",
      { { "a", PinType::Scalar }, { "b", PinType::Scalar }, { "c", PinType::Scalar }, { "d", PinType::Scalar } },
      { { "out", PinType::Scalar } },
      {
        { "expr", "string", "a + b * p1", 0.0, 0.0, {} },
        { "p1", "float", 1.0, -1000.0, 1000.0, {} },
        { "p2", "float", 0.0, -1000.0, 1000.0, {} },
      } },
    { "ResponseCurve",
      "Constraint",
      "Response Curve",
      { { "field", PinType::Scalar } },
      { { "fitness", PinType::Scalar } },
      {
        { "mode", "enum", "bell", 0.0, 0.0, { "bell", "band", "ramp_up", "ramp_down" } },
        { "min_val", "float", 0.0, -1000000.0, 1000000.0, {} },
        { "opt_low", "float", 0.25, -1000000.0, 1000000.0, {} },
        { "opt_high", "float", 0.75, -1000000.0, 1000000.0, {} },
        { "max_val", "float", 1.0, -1000000.0, 1000000.0, {} },
      } },
    { "ValleyCarve",
      "Field",
      "Valley Carve",
      { { "height", PinType::Scalar }, { "river_mask", PinType::Scalar }, { "depth_mod", PinType::Scalar } },
      { { "height", PinType::Scalar } },
      {
        { "depth_m", "float", 9.0, 0.0, 60.0, {} },
        { "flat_bed_strength", "float", 0.85, 0.0, 1.0, {} },
        { "levee_height_m", "float", 0.0, 0.0, 12.0, {} },
        { "floodplain_flatness", "float", 0.0, 0.0, 1.0, {} },
      } },
    { "MeanderBelt2D",
      "Field",
      "Meander Belt & Levee 2D",
      { { "width_mod", PinType::Scalar } },
      {
        { "channel_mask", PinType::Scalar },
        { "levee_mask", PinType::Scalar },
        { "floodplain_mask", PinType::Scalar },
        { "oxbow_mask", PinType::Scalar },
        { "point_bar_mask", PinType::Scalar },
      },
      {
        { "belt_freq", "float", 0.0018, 0.0003, 0.02, {} },
        { "warp_amp", "float", 68.0, 0.0, 240.0, {} },
        { "channel_width_m", "float", 22.0, 4.0, 120.0, {} },
        { "levee_width_m", "float", 38.0, 6.0, 180.0, {} },
        { "floodplain_width_m", "float", 165.0, 20.0, 600.0, {} },
        { "oxbow_strength", "float", 0.65, 0.0, 1.0, {} },
        { "asymmetry", "float", 0.65, 0.0, 1.0, {} },
        { "align_to_river", "bool", true, 0.0, 0.0, {} },
        { "seed_offset", "int", 89, -9999, 9999, {} },
      } },
    { "AeolianDune2D",
      "Field",
      "Aeolian Dune Field 2D",
      { { "amp_mod", PinType::Scalar }, { "spacing_mod", PinType::Scalar } },
      {
        { "dune_height", PinType::Scalar },
        { "slipface_mask", PinType::Scalar },
        { "crest_mask", PinType::Scalar },
        { "interdune_mask", PinType::Scalar },
      },
      {
        { "wavelength_m", "float", 88.0, 20.0, 360.0, {} },
        { "height_m", "float", 24.0, 2.0, 110.0, {} },
        { "stoss_ratio", "float", 0.74, 0.52, 0.92, {} },
        { "crescent_bow", "float", 0.45, 0.0, 1.2, {} },
        { "interdune_flat", "float", 0.28, 0.0, 0.72, {} },
        { "ripple_amp_m", "float", 0.35, 0.0, 3.0, {} },
        { "align_to_wind", "bool", true, 0.0, 0.0, {} },
        { "fallback_wind_deg", "float", 28.0, -180.0, 180.0, {} },
        { "pattern", "enum", "transverse", 0.0, 0.0, { "transverse", "linear", "star" } },
        { "seed_offset", "int", 67, -9999, 9999, {} },
      } },
    { "KarstTower2D",
      "Field",
      "Karst Tower & Cockpit 2D",
      { { "amp_mod", PinType::Scalar }, { "density_mod", PinType::Scalar } },
      {
        { "tower_height", PinType::Scalar },
        { "doline_depth", PinType::Scalar },
        { "joint_mask", PinType::Scalar },
        { "cell_hash", PinType::Scalar },
      },
      {
        { "cell_size_m", "float", 115.0, 24.0, 600.0, {} },
        { "tower_height_m", "float", 68.0, 5.0, 240.0, {} },
        { "doline_depth_m", "float", 12.0, 0.0, 60.0, {} },
        { "tower_coverage", "float", 0.54, 0.12, 0.92, {} },
        { "cone_steepness", "float", 1.85, 0.6, 4.0, {} },
        { "warp_amp_m", "float", 24.0, 0.0, 180.0, {} },
        { "jitter", "float", 0.86, 0.0, 1.0, {} },
        { "seed_offset", "int", 31, -9999, 9999, {} },
      } },
    { "GlacialTrough2D",
      "Field",
      "Glacial U-Trough & Arete 2D",
      { { "height", PinType::Scalar }, { "ice_mod", PinType::Scalar } },
      {
        { "height", PinType::Scalar },
        { "trough_mask", PinType::Scalar },
        { "arete_mask", PinType::Scalar },
        { "tarn_mask", PinType::Scalar },
        { "moraine_mask", PinType::Scalar },
      },
      {
        { "trough_spacing_m", "float", 340.0, 120.0, 2400.0, {} },
        { "trough_half_width_m", "float", 92.0, 30.0, 640.0, {} },
        { "trough_depth_m", "float", 56.0, 8.0, 180.0, {} },
        { "u_exponent", "float", 2.35, 1.5, 4.0, {} },
        { "arete_height_m", "float", 34.0, 0.0, 140.0, {} },
        { "arete_sharpness", "float", 1.75, 1.0, 3.5, {} },
        { "cirque_strength", "float", 0.72, 0.0, 1.0, {} },
        { "align_to_slope", "bool", true, 0.0, 0.0, {} },
        { "fallback_slope_deg", "float", 0.0, -180.0, 180.0, {} },
        { "seed_offset", "int", 103, -9999, 9999, {} },
      } },
    { "CoastalProfile2D",
      "Field",
      "Coastal Cliff & Platform 2D",
      { { "signed_elev", PinType::Scalar }, { "rough_mod", PinType::Scalar } },
      {
        { "height", PinType::Scalar },
        { "cliff_mask", PinType::Scalar },
        { "platform_mask", PinType::Scalar },
        { "beach_mask", PinType::Scalar },
        { "stack_mask", PinType::Scalar },
      },
      {
        { "cliff_height_m", "float", 42.0, 8.0, 140.0, {} },
        { "cliff_steepness", "float", 0.84, 0.3, 0.98, {} },
        { "platform_width_m", "float", 36.0, 8.0, 140.0, {} },
        { "bay_indent_m", "float", 78.0, 0.0, 240.0, {} },
        { "bay_freq", "float", 0.0025, 0.0006, 0.01, {} },
        { "stack_strength", "float", 0.68, 0.0, 1.0, {} },
        { "beach_strength", "float", 0.72, 0.0, 1.0, {} },
        { "seed_offset", "int", 131, -9999, 9999, {} },
      } },
    { "TiltedStrata2D",
      "Field",
      "Tilted Strata Cuesta 2D",
      { { "base_height", PinType::Scalar }, { "strain_mod", PinType::Scalar } },
      {
        { "height", PinType::Scalar },
        { "scarp_mask", PinType::Scalar },
        { "dip_mask", PinType::Scalar },
        { "vale_mask", PinType::Scalar },
      },
      {
        { "bed_wavelength_m", "float", 155.0, 35.0, 2000.0, {} },
        { "relief_m", "float", 42.0, 6.0, 150.0, {} },
        { "dip_ratio", "float", 0.78, 0.55, 0.92, {} },
        { "fold_warp_m", "float", 64.0, 0.0, 600.0, {} },
        { "bed_steps", "int", 4, 1, 8, {} },
        { "align_to_strike", "bool", true, 0.0, 0.0, {} },
        { "fallback_strike_deg", "float", 35.0, -180.0, 180.0, {} },
        { "seed_offset", "int", 149, -9999, 9999, {} },
      } },
    { "NoiseBillow2D",
      "Field",
      "Billow Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 0.008, 0.0005, 0.25, {} },
        { "octaves", "int", 4, 1, 8, {} },
        { "lacunarity", "float", 2.0, 1.1, 4.0, {} },
        { "gain", "float", 0.5, 0.1, 0.9, {} },
        { "power", "float", 1.8, 0.5, 4.0, {} },
        { "amp", "float", 28.0, -200.0, 200.0, {} },
        { "seed_offset", "int", 53, -9999, 9999, {} },
      } },
    { "NoiseVoronoi2D",
      "Field",
      "Voronoi Noise 2D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 0.012, 0.0005, 0.25, {} },
        { "mode", "enum", "f1", 0.0, 0.0, { "f1", "edge", "crater" } },
        { "jitter", "float", 0.9, 0.0, 1.0, {} },
        { "power", "float", 1.0, 0.25, 4.0, {} },
        { "amp", "float", 32.0, -200.0, 200.0, {} },
        { "seed_offset", "int", 67, -9999, 9999, {} },
      } },
    { "DirectionalWave2D",
      "Field",
      "Directional Wave 2D",
      { { "warp", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "angle_deg", "float", 28.0, -180.0, 180.0, {} },
        { "wavelength_m", "float", 75.0, 8.0, 400.0, {} },
        { "asymmetry", "float", 0.28, 0.05, 0.95, {} },
        { "warp_strength", "float", 18.0, 0.0, 120.0, {} },
        { "amp", "float", 16.0, -120.0, 120.0, {} },
      } },
    { "ClampRemap",
      "Field",
      "Clamp & Remap",
      { { "field", PinType::Scalar } },
      { { "field", PinType::Scalar } },
      {
        { "in_min", "float", 0.0, -5000.0, 10000.0, {} },
        { "in_max", "float", 1.0, -5000.0, 10000.0, {} },
        { "gamma", "float", 1.0, 0.15, 6.0, {} },
        { "out_min", "float", 0.0, -5000.0, 10000.0, {} },
        { "out_max", "float", 50.0, -5000.0, 10000.0, {} },
        { "smooth", "bool", true, 0.0, 0.0, {} },
      } },
    { "MaskBlend",
      "Field",
      "Mask Blend",
      { { "a", PinType::Scalar }, { "b", PinType::Scalar }, { "mask", PinType::Scalar } },
      { { "out", PinType::Scalar } },
      {
        { "invert_mask", "bool", false, 0.0, 0.0, {} },
        { "bias", "float", 0.0, -1.0, 1.0, {} },
        { "gain", "float", 1.0, 0.1, 5.0, {} },
      } },
    { "ThermalTalus2D",
      "Erosion",
      "Thermal Talus Erosion",
      { { "height", PinType::Scalar }, { "strength_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "talus_mask", PinType::Scalar } },
      {
        { "iterations", "int", 8, 1, 24, {} },
        { "talus_angle_deg", "float", 34.0, 18.0, 55.0, {} },
        { "strength", "float", 0.5, 0.05, 1.0, {} },
      } },
    { "StreamErosion2D",
      "Erosion",
      "Stream Power Erosion",
      { { "height", PinType::Scalar }, { "rain_mask", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "flow_mask", PinType::Scalar } },
      {
        { "iterations", "int", 5, 1, 12, {} },
        { "erode_rate", "float", 0.4, 0.0, 1.5, {} },
        { "deposit_rate", "float", 0.25, 0.0, 1.0, {} },
        { "min_slope_deg", "float", 4.0, 1.0, 35.0, {} },
      } },
    { "AlluvialSmooth2D",
      "Erosion",
      "Alluvial Deposition Smooth",
      { { "height", PinType::Scalar }, { "mask", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "deposition_mask", PinType::Scalar } },
      {
        { "iterations", "int", 2, 1, 8, {} },
        { "max_slope_deg", "float", 10.0, 2.0, 45.0, {} },
        { "strength", "float", 0.55, 0.05, 1.0, {} },
        { "fill_bias", "float", 0.65, 0.0, 1.0, {} },
      } },
    { "FoldRidges2D",
      "Field",
      "Fold Belt Ridges 2D",
      { { "base_height", PinType::Scalar }, { "amp_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "crest_mask", PinType::Scalar }, { "valley_mask", PinType::Scalar } },
      {
        { "wavelength_m", "float", 520.0, 60.0, 4000.0, {} },
        { "relief_m", "float", 140.0, 5.0, 600.0, {} },
        { "asymmetry", "float", 0.25, 0.0, 1.0, {} },
        { "plunge_wavelength_m", "float", 1800.0, 200.0, 12000.0, {} },
        { "ridge_sharpness", "float", 1.6, 0.6, 4.0, {} },
        { "crag_amp_m", "float", 18.0, 0.0, 120.0, {} },
        { "align_to_strike", "bool", true, 0.0, 0.0, {} },
        { "fallback_strike_deg", "float", 35.0, -180.0, 180.0, {} },
        { "seed_offset", "int", 211, -9999, 9999, {} },
      } },
    { "BraidedChannels2D",
      "Field",
      "Braided Channels 2D",
      { { "width_mod", PinType::Scalar } },
      { { "depth", PinType::Scalar }, { "channel_mask", PinType::Scalar }, { "bar_mask", PinType::Scalar }, { "belt_mask", PinType::Scalar } },
      {
        { "belt_mode", "enum", "full", 0.0, 0.0, { "full", "river" } },
        { "channel_width_m", "float", 14.0, 2.0, 120.0, {} },
        { "channel_count", "int", 5, 1, 12, {} },
        { "lane_width_m", "float", 70.0, 8.0, 600.0, {} },
        { "depth_m", "float", 2.4, 0.2, 20.0, {} },
        { "wander_m", "float", 120.0, 0.0, 800.0, {} },
        { "wander_wavelength_m", "float", 480.0, 40.0, 4000.0, {} },
        { "fallback_deg", "float", 0.0, -180.0, 180.0, {} },
        { "seed_offset", "int", 223, -9999, 9999, {} },
      } },
    { "DistributaryFan2D",
      "Field",
      "Distributary Fan & Delta 2D",
      { { "amp_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "channel_mask", PinType::Scalar }, { "lobe_mask", PinType::Scalar }, { "fan_mask", PinType::Scalar } },
      {
        { "spacing_m", "float", 2400.0, 200.0, 12000.0, {} },
        { "radius_m", "float", 1400.0, 60.0, 9000.0, {} },
        { "apex_height_m", "float", 38.0, 0.0, 300.0, {} },
        { "profile_exp", "float", 1.6, 1.05, 4.0, {} },
        { "half_angle_deg", "float", 70.0, 15.0, 170.0, {} },
        { "channel_count", "int", 3, 1, 12, {} },
        { "bifurcation_radius_m", "float", 380.0, 40.0, 4000.0, {} },
        { "channel_width_m", "float", 10.0, 1.0, 120.0, {} },
        { "channel_depth_m", "float", 2.2, 0.0, 30.0, {} },
        { "meander_m", "float", 40.0, 0.0, 400.0, {} },
        { "jitter", "float", 0.7, 0.0, 1.0, {} },
        { "seed_offset", "int", 227, -9999, 9999, {} },
      } },
    { "VolcanoCone2D",
      "Field",
      "Volcanic Edifice 2D",
      { { "amp_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "crater_mask", PinType::Scalar }, { "flank_mask", PinType::Scalar }, { "lava_mask", PinType::Scalar } },
      {
        { "cell_size_m", "float", 3200.0, 100.0, 16000.0, {} },
        { "presence", "float", 0.65, 0.0, 1.0, {} },
        { "radius_ratio", "float", 0.42, 0.1, 0.9, {} },
        { "height_m", "float", 320.0, 5.0, 900.0, {} },
        { "profile_a", "float", 1.0, 0.5, 4.0, {} },
        { "profile_b", "float", 2.0, 1.0, 4.0, {} },
        { "crater_radius_ratio", "float", 0.12, 0.0, 0.45, {} },
        { "crater_depth_m", "float", 40.0, 0.0, 300.0, {} },
        { "gully_count", "int", 18, 0, 64, {} },
        { "gully_depth_m", "float", 10.0, 0.0, 80.0, {} },
        { "lava_lobe_amp_m", "float", 8.0, 0.0, 60.0, {} },
        { "jitter", "float", 0.7, 0.0, 1.0, {} },
        { "seed_offset", "int", 229, -9999, 9999, {} },
      } },
    { "GullyNetwork2D",
      "Field",
      "Dendritic Gully Network 2D",
      { { "amp_mod", PinType::Scalar } },
      { { "incision", PinType::Scalar }, { "gully_mask", PinType::Scalar }, { "interfluve_mask", PinType::Scalar } },
      {
        { "spacing_m", "float", 180.0, 20.0, 3000.0, {} },
        { "depth_m", "float", 28.0, 0.5, 400.0, {} },
        { "width_ratio", "float", 0.22, 0.03, 0.6, {} },
        { "sharpness", "float", 1.8, 0.6, 4.0, {} },
        { "orders", "int", 3, 1, 4, {} },
        { "anisotropy", "float", 0.55, 0.0, 1.0, {} },
        { "plateau_fraction", "float", 0.0, 0.0, 0.9, {} },
        { "warp_m", "float", 60.0, 0.0, 400.0, {} },
        { "fallback_deg", "float", 0.0, -180.0, 180.0, {} },
        { "seed_offset", "int", 233, -9999, 9999, {} },
      } },
    { "FaultBlocks2D",
      "Field",
      "Fault Blocks & Rift 2D",
      { { "amp_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "scarp_mask", PinType::Scalar }, { "graben_mask", PinType::Scalar } },
      {
        { "mode", "enum", "basin_range", 0.0, 0.0, { "basin_range", "rift" } },
        { "block_width_m", "float", 900.0, 100.0, 8000.0, {} },
        { "throw_m", "float", 120.0, 0.0, 600.0, {} },
        { "tilt_fraction", "float", 0.6, 0.0, 1.0, {} },
        { "scarp_width_m", "float", 40.0, 4.0, 800.0, {} },
        { "rift_spacing_m", "float", 7000.0, 1000.0, 40000.0, {} },
        { "rift_width_m", "float", 2200.0, 100.0, 12000.0, {} },
        { "rift_depth_m", "float", 180.0, 0.0, 800.0, {} },
        { "step_count", "int", 3, 1, 6, {} },
        { "shoulder_m", "float", 40.0, 0.0, 300.0, {} },
        { "align_to_strike", "bool", true, 0.0, 0.0, {} },
        { "fallback_strike_deg", "float", 0.0, -180.0, 180.0, {} },
        { "seed_offset", "int", 239, -9999, 9999, {} },
      } },
    { "IceSheet2D",
      "Field",
      "Ice Sheet Surface 2D",
      { { "bed_height", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "crevasse_mask", PinType::Scalar }, { "nunatak_mask", PinType::Scalar }, { "ice_mask", PinType::Scalar } },
      {
        { "thickness_m", "float", 160.0, 0.0, 800.0, {} },
        { "undulation_m", "float", 6.0, 0.0, 60.0, {} },
        { "undulation_wavelength_m", "float", 1800.0, 200.0, 12000.0, {} },
        { "crevasse_spacing_m", "float", 36.0, 6.0, 300.0, {} },
        { "crevasse_depth_m", "float", 5.0, 0.0, 40.0, {} },
        { "crevasse_field_fraction", "float", 0.25, 0.0, 1.0, {} },
        { "sastrugi_amp_m", "float", 0.4, 0.0, 4.0, {} },
        { "seed_offset", "int", 241, -9999, 9999, {} },
      } },
    { "FeatureStamp2D",
      "Field",
      "Landform Feature Stamp 2D",
      { { "base_height", PinType::Scalar }, { "density_mod", PinType::Scalar }, { "amp_mod", PinType::Scalar } },
      { { "height", PinType::Scalar }, { "delta", PinType::Scalar }, { "mask", PinType::Scalar }, { "water_mask", PinType::Scalar } },
      {
        { "shape", "enum", "dome", 0.0, 0.0, { "cone", "crater", "bowl", "dome", "column", "mesa", "ridge" } },
        { "cell_size_m", "float", 220.0, 8.0, 6000.0, {} },
        { "density", "float", 0.35, 0.0, 1.0, {} },
        { "radius_ratio", "float", 0.3, 0.02, 1.2, {} },
        { "height_m", "float", 12.0, -400.0, 600.0, {} },
        { "elongation", "float", 1.0, 1.0, 8.0, {} },
        { "rim_ratio", "float", 0.25, 0.0, 1.0, {} },
        { "crater_ratio", "float", 0.0, 0.0, 0.6, {} },
        { "jitter", "float", 0.85, 0.0, 1.0, {} },
        { "warp_m", "float", 0.0, 0.0, 400.0, {} },
        { "size_variation", "float", 0.45, 0.0, 0.9, {} },
        { "align", "enum", "none", 0.0, 0.0, { "none", "wind", "slope", "strike" } },
        { "fallback_deg", "float", 0.0, -180.0, 180.0, {} },
        { "water_fill", "bool", false, 0.0, 0.0, {} },
        { "seed_offset", "int", 251, -9999, 9999, {} },
      } },
    { "OutputTerrain",
      "Output",
      "Terrain Output",
      {
        { "height", PinType::Scalar },
        { "moisture", PinType::Scalar },
        { "biome_mask", PinType::Scalar },
        { "talus_mask", PinType::Scalar },
        { "flow_mask", PinType::Scalar },
        { "water_mask", PinType::Scalar },
      },
      {},
      {} },
    // Biome / Category
    { "BiomeRuleScore",
      "Biome",
      "Biome Rule Score",
      { { "temp_c", PinType::Scalar }, { "precip_m", PinType::Scalar }, { "elev", PinType::Scalar }, { "slope_deg", PinType::Scalar } },
      { { "score", PinType::Scalar }, { "biome", PinType::Category } },
      {
        { "biome_id", "string", "temperate_forest", 0.0, 0.0, {} },
        { "min_temp", "float", -2.0, -60.0, 60.0, {} },
        { "max_temp", "float", 22.0, -60.0, 60.0, {} },
        { "min_precip", "float", 0.4, 0.0, 12.0, {} },
        { "max_precip", "float", 4.0, 0.0, 12.0, {} },
        { "min_elev", "float", 0.0, -1000.0, 9000.0, {} },
        { "max_elev", "float", 2800.0, -1000.0, 9000.0, {} },
        { "max_slope_deg", "float", 38.0, 1.0, 90.0, {} },
        { "weight", "float", 1.0, 0.0, 5.0, {} },
      } },
    { "CategorySelect",
      "Biome",
      "Category Select",
      { { "a", PinType::Category }, { "b", PinType::Category }, { "c", PinType::Category } },
      { { "winner", PinType::Category }, { "confidence", PinType::Scalar } },
      {} },
    // PCG Scatter & Filters
    { "SurfaceSampler",
      "Scatter",
      "Surface Sampler",
      { { "height", PinType::Scalar }, { "density", PinType::Scalar } },
      { { "points", PinType::Points } },
      {
        { "spacing_m", "float", 14.0, 3.0, 64.0, {} },
        { "jitter", "float", 0.72, 0.0, 1.0, {} },
        { "min_density", "float", 0.12, 0.0, 1.0, {} },
        { "species_id", "string", "scots_pine", 0.0, 0.0, {} },
        { "category", "enum", "flora", 0.0, 0.0, { "flora", "rock_outcrop", "vibe_prop" } },
        { "seed_offset", "int", 101, -9999, 9999, {} },
      } },
    { "ConstraintFilter",
      "Constraint",
      "Constraint Filter",
      { { "points", PinType::Points }, { "field", PinType::Scalar } },
      { { "points", PinType::Points } },
      {
        { "rule_name", "string", "slope_limit", 0.0, 0.0, {} },
        { "min_val", "float", 0.0, -5000.0, 10000.0, {} },
        { "max_val", "float", 32.0, -5000.0, 10000.0, {} },
        { "invert", "bool", false, 0.0, 0.0, {} },
      } },
    { "ClusterMaskFilter",
      "Constraint",
      "Cluster Mask",
      { { "points", PinType::Points } },
      { { "points", PinType::Points } },
      {
        { "rule_name", "string", "grove_cluster", 0.0, 0.0, {} },
        { "cluster_freq", "float", 0.022, 0.002, 0.25, {} },
        { "threshold", "float", 0.42, 0.0, 1.0, {} },
        { "grove_id", "int", 1, 0, 999, {} },
        { "seed_offset", "int", 211, -9999, 9999, {} },
      } },
    { "PoissonPrune",
      "Scatter",
      "Poisson Prune",
      { { "points", PinType::Points } },
      { { "points", PinType::Points } },
      {
        { "rule_name", "string", "poisson_spacing", 0.0, 0.0, {} },
        { "min_radius_m", "float", 10.0, 1.0, 60.0, {} },
        { "scale_min", "float", 0.72, 0.2, 3.0, {} },
        { "scale_max", "float", 1.28, 0.2, 4.0, {} },
      } },
    { "OutputScatter", "Output", "Scatter Output", { { "a", PinType::Points }, { "b", PinType::Points }, { "c", PinType::Points } }, {}, {} },
    // Planetary Distribution Graph (Spherical DAG over all planet cells)
    { "InputPlanetCell",
      "PlanetInput",
      "Planet Cell Inputs",
      {},
      {
        { "elev_m", PinType::Scalar },
        { "temp_c", PinType::Scalar },
        { "precip_m", PinType::Scalar },
        { "weathering", PinType::Scalar },
        { "tectonic_strain", PinType::Scalar },
        { "crust_age", PinType::Scalar },
        { "coastal_dist", PinType::Scalar },
        { "sediment_index", PinType::Scalar },
        { "snowline_m", PinType::Scalar },
        { "snowline_excess_m", PinType::Scalar },
        { "ice_thickness_m", PinType::Scalar },
        { "wind_speed", PinType::Scalar },
        { "subsidence", PinType::Scalar },
        { "aridity_index", PinType::Scalar },
        { "continentality", PinType::Scalar },
        { "ocean_depth_m", PinType::Scalar },
        { "divergent_strength", PinType::Scalar },
        { "trench_strength", PinType::Scalar },
        { "convergent_strength", PinType::Scalar },
        { "passive_margin", PinType::Scalar },
        { "is_land", PinType::Scalar },
      },
      {} },
    { "InputPlanetGlobal",
      "PlanetInput",
      "Planet Global Topology",
      {},
      {
        { "tpi_1ring", PinType::Scalar },
        { "tpi_3ring", PinType::Scalar },
        { "relief_1ring", PinType::Scalar },
        { "basin_enclosure", PinType::Scalar },
        { "river_order", PinType::Scalar },
        { "latitude_abs", PinType::Scalar },
        { "rain_shadow", PinType::Scalar },
        { "river_discharge", PinType::Scalar },
      },
      {} },
    { "InputLithologyMask",
      "PlanetInput",
      "Lithology Mask",
      {},
      { { "match", PinType::Scalar } },
      {
        { "lithology", "enum", "Sedimentary", 0.0, 0.0, { "Sedimentary", "Granitic", "Basaltic", "Limestone", "Gneiss", "HydrothermalVein" } },
        { "fallback_floor", "float", 0.15, 0.0, 1.0, {} },
      } },
    { "InputLandformMask",
      "PlanetInput",
      "Landform Mask",
      {},
      { { "match", PinType::Scalar } },
      {
        { "landform_id", "string", "", 0.0, 0.0, {} },
        { "tag", "string", "", 0.0, 0.0, {} },
        { "fallback_floor", "float", 0.15, 0.0, 1.0, {} },
      } },
    { "InputBiomeMask",
      "PlanetInput",
      "Biome Mask",
      {},
      { { "match", PinType::Scalar } },
      {
        { "biome_id", "string", "", 0.0, 0.0, {} },
        { "tag", "string", "", 0.0, 0.0, {} },
        { "fallback_floor", "float", 0.15, 0.0, 1.0, {} },
      } },
    { "SphereNeighborhood",
      "Sphere",
      "Sphere Neighborhood",
      { { "field", PinType::Scalar } },
      { { "out", PinType::Scalar } },
      {
        { "op", "enum", "mean", 0.0, 0.0, { "mean", "max", "min", "diff_from_mean", "diff_from_max", "frac_above" } },
        { "radius_hops", "int", 1, 1, 4, {} },
        { "threshold", "float", 0.5, -5000.0, 10000.0, {} },
        { "land_only", "bool", true, 0.0, 0.0, {} },
      } },
    { "SphereDistanceField",
      "Sphere",
      "Sphere BFS Distance",
      { { "mask", PinType::Scalar } },
      { { "dist_norm", PinType::Scalar } },
      {
        { "threshold", "float", 0.5, -5000.0, 10000.0, {} },
        { "max_hops", "int", 6, 1, 16, {} },
        { "invert", "bool", false, 0.0, 0.0, {} },
      } },
    { "SphereNoise3D",
      "Sphere",
      "Sphere Noise 3D",
      { { "amp_mod", PinType::Scalar }, { "freq_mod", PinType::Scalar } },
      { { "value", PinType::Scalar } },
      {
        { "freq", "float", 2.6, 0.3, 16.0, {} },
        { "octaves", "int", 3, 1, 6, {} },
        { "amp", "float", 1.0, -2.0, 2.0, {} },
        { "offset", "float", 0.5, -2.0, 2.0, {} },
        { "seed_offset", "int", 41, -9999, 9999, {} },
      } },
    { "OutputSuitability",
      "Output",
      "Suitability Output",
      { { "suitability", PinType::Scalar } },
      {},
      {
        { "weight", "float", 1.0, 0.0, 5.0, {} },
        { "coherence", "float", 1.0, 0.0, 3.0, {} },
        { "domain", "enum", "land", 0.0, 0.0, { "land", "ocean", "any" } },
      } },
    // Local Surface Cover Graph (post-terrain biome surface cover, vertical zonation & water optics)
    { "InputSurfaceContext",
      "Surface",
      "Surface Context",
      {},
      {
        { "local_elev_m", PinType::Scalar },
        { "local_temp_c", PinType::Scalar },
        { "precip_m", PinType::Scalar },
        { "slope_deg", PinType::Scalar },
        { "aspect_sun", PinType::Scalar },
        { "tpi_local", PinType::Scalar },
        { "river_mask", PinType::Scalar },
        { "valley_mask", PinType::Scalar },
        { "ice_mask", PinType::Scalar },
        { "snowline_m", PinType::Scalar },
        { "talus_mask", PinType::Scalar },
        { "flow_mask", PinType::Scalar },
        { "weathering", PinType::Scalar },
        { "coastal_dist", PinType::Scalar },
      },
      {} },
    { "OutputSurface",
      "Output",
      "Surface Cover Output",
      {
        { "veg_cover", PinType::Scalar },
        { "dry_blend", PinType::Scalar },
        { "wetness", PinType::Scalar },
        { "rock_exposure", PinType::Scalar },
        { "soil_depth", PinType::Scalar },
        { "snow_bias", PinType::Scalar },
        { "water_turbidity", PinType::Scalar },
      },
      {},
      {
        { "veg_r", "float", 0.26, 0.0, 1.0, {} },    { "veg_g", "float", 0.56, 0.0, 1.0, {} },       { "veg_b", "float", 0.30, 0.0, 1.0, {} },
        { "dry_r", "float", 0.62, 0.0, 1.0, {} },    { "dry_g", "float", 0.54, 0.0, 1.0, {} },       { "dry_b", "float", 0.40, 0.0, 1.0, {} },
        { "wet_r", "float", 0.18, 0.0, 1.0, {} },    { "wet_g", "float", 0.34, 0.0, 1.0, {} },       { "wet_b", "float", 0.24, 0.0, 1.0, {} },
        { "shore_r", "float", 0.82, 0.0, 1.0, {} },  { "shore_g", "float", 0.74, 0.0, 1.0, {} },     { "shore_b", "float", 0.52, 0.0, 1.0, {} },
        { "water_r", "float", 0.11, 0.0, 1.0, {} },  { "water_g", "float", 0.48, 0.0, 1.0, {} },     { "water_b", "float", 0.68, 0.0, 1.0, {} },
        { "turbid_r", "float", 0.26, 0.0, 1.0, {} }, { "turbid_g", "float", 0.44, 0.0, 1.0, {} },    { "turbid_b", "float", 0.36, 0.0, 1.0, {} },
        { "ground_fabric_id", "int", 0, 0, 7, {} },  { "soil_base_m", "float", 0.85, 0.0, 4.0, {} },
      } },
  };
  return kDefs;
}

const InternalNodeDef* FindNodeDef(const std::string& type)
{
  for (const auto& d : GetRegistry())
    if (d.type == type)
      return &d;
  return nullptr;
}

const PinDef* FindPin(const std::vector<PinDef>& pins, const std::string& name)
{
  for (const auto& p : pins)
    if (p.name == name)
      return &p;
  return nullptr;
}

double GetDoubleParam(const GraphNode& n, const InternalNodeDef* def, const std::string& name, double fallback = 0.0)
{
  if (n.params.is_object() && n.params.contains(name) && n.params[name].is_number())
    return n.params[name].get<double>();
  if (def)
    for (const auto& p : def->params)
      if (p.name == name && p.defaultVal.is_number())
        return p.defaultVal.get<double>();
  return fallback;
}

int GetIntParam(const GraphNode& n, const InternalNodeDef* def, const std::string& name, int fallback = 0)
{
  return static_cast<int>(std::llround(GetDoubleParam(n, def, name, static_cast<double>(fallback))));
}

bool GetBoolParam(const GraphNode& n, const InternalNodeDef* def, const std::string& name, bool fallback = false)
{
  if (n.params.is_object() && n.params.contains(name) && n.params[name].is_boolean())
    return n.params[name].get<bool>();
  if (def)
    for (const auto& p : def->params)
      if (p.name == name && p.defaultVal.is_boolean())
        return p.defaultVal.get<bool>();
  return fallback;
}

std::string GetStringParam(const GraphNode& n, const InternalNodeDef* def, const std::string& name, const std::string& fallback = "")
{
  if (n.params.is_object() && n.params.contains(name) && n.params[name].is_string())
    return n.params[name].get<std::string>();
  if (def)
    for (const auto& p : def->params)
      if (p.name == name && p.defaultVal.is_string())
        return p.defaultVal.get<std::string>();
  return fallback;
}

ParsedGraph ParseGraph(const std::string& graphJson)
{
  ParsedGraph pg;
  const std::string& raw = graphJson;
  json doc;
  try
  {
    doc = json::parse(raw);
  }
  catch (const std::exception& e)
  {
    pg.error = std::string("JSON parse error: ") + e.what();
    return pg;
  }
  if (!doc.is_object())
  {
    pg.error = "Graph root must be a JSON object.";
    return pg;
  }
  if (doc.contains("nodes") && doc["nodes"].is_array())
  {
    for (const auto& jn : doc["nodes"])
    {
      if (!jn.is_object())
        continue;
      GraphNode gn;
      gn.id = jn.value("id", "");
      gn.type = jn.value("type", "");
      gn.posX = jn.value("x", 0.0);
      gn.posY = jn.value("y", 0.0);
      if (jn.contains("params") && jn["params"].is_object())
        gn.params = jn["params"];
      if (gn.type == "OutputSuitability")
      {
        if (!gn.params.is_object())
          gn.params = json::object();
        if (!gn.params.contains("weight") && doc.contains("weight") && doc["weight"].is_number())
          gn.params["weight"] = doc["weight"];
        if (!gn.params.contains("coherence") && doc.contains("coherence") && doc["coherence"].is_number())
          gn.params["coherence"] = doc["coherence"];
        if (!gn.params.contains("domain") && doc.contains("domain") && doc["domain"].is_string())
          gn.params["domain"] = doc["domain"];
      }
      if (gn.id.empty())
      {
        pg.error = "Every node must have a non-empty 'id'.";
        return pg;
      }
      if (pg.nodeIndex.count(gn.id))
      {
        pg.error = "Duplicate node id: " + gn.id;
        return pg;
      }
      pg.nodeIndex[gn.id] = pg.nodes.size();
      pg.nodes.push_back(std::move(gn));
    }
  }
  if (doc.contains("edges") && doc["edges"].is_array())
  {
    for (const auto& je : doc["edges"])
    {
      if (!je.is_object())
        continue;
      GraphEdge ge;
      ge.fromNode = je.value("from_node", "");
      ge.fromPin = je.value("from_pin", "");
      ge.toNode = je.value("to_node", "");
      ge.toPin = je.value("to_pin", "");
      pg.edges.push_back(std::move(ge));
    }
  }
  pg.ok = true;
  return pg;
}

struct ValidationResult
{
  bool ok = true;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  std::vector<std::string> topoOrder;
};

// ---------------------------------------------------------------------------
// Safe bytecode stack-VM expression evaluator for CustomExpr nodes
// ---------------------------------------------------------------------------
enum class ExprOp : uint8_t
{
  PushConst,
  PushVar, // arg = 0:a, 1:b, 2:c, 3:d, 4:p1, 5:p2, 6:x, 7:z, 8:pi
  Neg,
  Add,
  Sub,
  Mul,
  Div,
  Pow,
  Sin,
  Cos,
  Tan,
  Abs,
  Sqrt,
  Exp,
  Log,
  Floor,
  Ceil,
  Fract,
  Sign,
  Min,
  Max,
  Step,
  Clamp,
  Lerp,
  Smoothstep,
};

struct ExprInst
{
  ExprOp op = ExprOp::PushConst;
  double val = 0.0;
  int arg = 0;
};

struct CompiledExpr
{
  std::vector<ExprInst> code;
};

class ExprCompiler
{
public:
  ExprCompiler(const std::string& s, CompiledExpr& out)
    : src_(s)
    , out_(out)
  {
  }

  bool Compile(std::string& err)
  {
    SkipWs();
    if (pos_ >= src_.size())
    {
      err = "Empty expression.";
      return false;
    }
    if (!ParseAddSub(err))
      return false;
    SkipWs();
    if (pos_ < src_.size())
    {
      err = "Unexpected character '" + std::string(1, src_[pos_]) + "' at position " + std::to_string(pos_) + ".";
      return false;
    }
    return true;
  }

private:
  void SkipWs()
  {
    while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_])))
      ++pos_;
  }

  bool Match(char ch)
  {
    SkipWs();
    if (pos_ < src_.size() && src_[pos_] == ch)
    {
      ++pos_;
      return true;
    }
    return false;
  }

  bool ParseAddSub(std::string& err)
  {
    if (!ParseMulDiv(err))
      return false;
    while (true)
    {
      SkipWs();
      if (Match('+'))
      {
        if (!ParseMulDiv(err))
          return false;
        out_.code.push_back({ ExprOp::Add, 0.0, 0 });
      }
      else if (Match('-'))
      {
        if (!ParseMulDiv(err))
          return false;
        out_.code.push_back({ ExprOp::Sub, 0.0, 0 });
      }
      else
        break;
    }
    return true;
  }

  bool ParseMulDiv(std::string& err)
  {
    if (!ParseUnary(err))
      return false;
    while (true)
    {
      SkipWs();
      if (Match('*'))
      {
        if (!ParseUnary(err))
          return false;
        out_.code.push_back({ ExprOp::Mul, 0.0, 0 });
      }
      else if (Match('/'))
      {
        if (!ParseUnary(err))
          return false;
        out_.code.push_back({ ExprOp::Div, 0.0, 0 });
      }
      else
        break;
    }
    return true;
  }

  bool ParseUnary(std::string& err)
  {
    SkipWs();
    if (Match('+'))
      return ParseUnary(err);
    if (Match('-'))
    {
      if (!ParseUnary(err))
        return false;
      out_.code.push_back({ ExprOp::Neg, 0.0, 0 });
      return true;
    }
    return ParsePow(err);
  }

  bool ParsePow(std::string& err)
  {
    if (!ParsePrimary(err))
      return false;
    SkipWs();
    if (Match('^'))
    {
      // Right-associative; allow unary minus in exponent like 2^-3
      if (!ParseUnary(err))
        return false;
      out_.code.push_back({ ExprOp::Pow, 0.0, 0 });
    }
    return true;
  }

  bool ParsePrimary(std::string& err)
  {
    SkipWs();
    if (pos_ >= src_.size())
    {
      err = "Unexpected end of expression.";
      return false;
    }
    const char c = src_[pos_];
    if (c == '(')
    {
      ++pos_;
      if (!ParseAddSub(err))
        return false;
      if (!Match(')'))
      {
        err = "Missing closing parenthesis ')'.";
        return false;
      }
      return true;
    }
    if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
    {
      const size_t start = pos_;
      bool hasDot = false;
      while (pos_ < src_.size())
      {
        const char d = src_[pos_];
        if (std::isdigit(static_cast<unsigned char>(d)))
          ++pos_;
        else if (d == '.' && !hasDot)
        {
          hasDot = true;
          ++pos_;
        }
        else
          break;
      }
      if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E'))
      {
        ++pos_;
        if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-'))
          ++pos_;
        size_t expDigits = 0;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])))
        {
          ++pos_;
          ++expDigits;
        }
        if (expDigits == 0)
        {
          err = "Malformed exponent in number literal.";
          return false;
        }
      }
      try
      {
        const double v = std::stod(src_.substr(start, pos_ - start));
        out_.code.push_back({ ExprOp::PushConst, v, 0 });
        return true;
      }
      catch (...)
      {
        err = "Invalid number literal near position " + std::to_string(start) + ".";
        return false;
      }
    }
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_')
    {
      const size_t start = pos_;
      while (pos_ < src_.size() && (std::isalnum(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '_'))
        ++pos_;
      std::string ident = src_.substr(start, pos_ - start);
      for (char& ch : ident)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      SkipWs();
      if (pos_ < src_.size() && src_[pos_] == '(')
      {
        ++pos_;
        int arity = 0;
        if (!Match(')'))
        {
          while (true)
          {
            if (!ParseAddSub(err))
              return false;
            ++arity;
            if (Match(','))
              continue;
            if (Match(')'))
              break;
            err = "Expected ',' or ')' in call to '" + ident + "'.";
            return false;
          }
        }
        return EmitFunc(ident, arity, err);
      }
      return EmitVar(ident, err);
    }
    err = "Unexpected character '" + std::string(1, c) + "' at position " + std::to_string(pos_) + ".";
    return false;
  }

  bool EmitVar(const std::string& name, std::string& err)
  {
    int idx = -1;
    if (name == "a")
      idx = 0;
    else if (name == "b")
      idx = 1;
    else if (name == "c")
      idx = 2;
    else if (name == "d")
      idx = 3;
    else if (name == "p1")
      idx = 4;
    else if (name == "p2")
      idx = 5;
    else if (name == "x")
      idx = 6;
    else if (name == "z")
      idx = 7;
    else if (name == "pi")
      idx = 8;
    if (idx < 0)
    {
      err = "Unknown identifier '" + name + "' (allowed: a,b,c,d,p1,p2,x,z,pi).";
      return false;
    }
    out_.code.push_back({ ExprOp::PushVar, 0.0, idx });
    return true;
  }

  bool EmitFunc(const std::string& name, int arity, std::string& err)
  {
    auto requireArity = [&](int want, ExprOp op)
    {
      if (arity != want)
      {
        err = "Function '" + name + "' expects " + std::to_string(want) + " arg(s), got " + std::to_string(arity) + ".";
        return false;
      }
      out_.code.push_back({ op, 0.0, 0 });
      return true;
    };
    if (name == "sin")
      return requireArity(1, ExprOp::Sin);
    if (name == "cos")
      return requireArity(1, ExprOp::Cos);
    if (name == "tan")
      return requireArity(1, ExprOp::Tan);
    if (name == "abs")
      return requireArity(1, ExprOp::Abs);
    if (name == "sqrt")
      return requireArity(1, ExprOp::Sqrt);
    if (name == "exp")
      return requireArity(1, ExprOp::Exp);
    if (name == "log")
      return requireArity(1, ExprOp::Log);
    if (name == "floor")
      return requireArity(1, ExprOp::Floor);
    if (name == "ceil")
      return requireArity(1, ExprOp::Ceil);
    if (name == "fract")
      return requireArity(1, ExprOp::Fract);
    if (name == "sign")
      return requireArity(1, ExprOp::Sign);
    if (name == "pow")
      return requireArity(2, ExprOp::Pow);
    if (name == "min")
      return requireArity(2, ExprOp::Min);
    if (name == "max")
      return requireArity(2, ExprOp::Max);
    if (name == "step")
      return requireArity(2, ExprOp::Step);
    if (name == "clamp")
      return requireArity(3, ExprOp::Clamp);
    if (name == "lerp")
      return requireArity(3, ExprOp::Lerp);
    if (name == "smoothstep")
      return requireArity(3, ExprOp::Smoothstep);
    err = "Unknown function '" + name + "'.";
    return false;
  }

  const std::string& src_;
  CompiledExpr& out_;
  size_t pos_ = 0;
};

bool CompileExpr(const std::string& src, CompiledExpr& out, std::string& err)
{
  out.code.clear();
  ExprCompiler c(src, out);
  return c.Compile(err);
}

double EvalExpr(const CompiledExpr& ce, double a, double b, double c, double d, double p1, double p2, double x, double z)
{
  double st[64];
  int sp = 0;
  auto push = [&](double v)
  {
    if (sp < 64)
      st[sp++] = v;
  };
  auto pop = [&]() -> double { return sp > 0 ? st[--sp] : 0.0; };
  for (const auto& inst : ce.code)
  {
    switch (inst.op)
    {
      case ExprOp::PushConst: push(inst.val); break;
      case ExprOp::PushVar:
        switch (inst.arg)
        {
          case 0: push(a); break;
          case 1: push(b); break;
          case 2: push(c); break;
          case 3: push(d); break;
          case 4: push(p1); break;
          case 5: push(p2); break;
          case 6: push(x); break;
          case 7: push(z); break;
          case 8: push(std::numbers::pi); break;
          default: push(0.0); break;
        }
        break;
      case ExprOp::Neg: push(-pop()); break;
      case ExprOp::Add:
      {
        const double r = pop(), l = pop();
        push(l + r);
        break;
      }
      case ExprOp::Sub:
      {
        const double r = pop(), l = pop();
        push(l - r);
        break;
      }
      case ExprOp::Mul:
      {
        const double r = pop(), l = pop();
        push(l * r);
        break;
      }
      case ExprOp::Div:
      {
        const double r = pop(), l = pop();
        push(std::abs(r) > 1e-12 ? (l / r) : 0.0);
        break;
      }
      case ExprOp::Pow:
      {
        const double r = pop(), l = pop();
        if (l == 0.0 && r <= 0.0)
          push(0.0);
        else if (l < 0.0 && std::floor(r) != r)
          push(0.0);
        else
        {
          const double v = std::pow(l, std::clamp(r, -64.0, 64.0));
          push(std::isfinite(v) ? v : 0.0);
        }
        break;
      }
      case ExprOp::Sin: push(std::sin(pop())); break;
      case ExprOp::Cos: push(std::cos(pop())); break;
      case ExprOp::Tan:
      {
        const double v = std::tan(pop());
        push(std::isfinite(v) ? std::clamp(v, -1e6, 1e6) : 0.0);
        break;
      }
      case ExprOp::Abs: push(std::abs(pop())); break;
      case ExprOp::Sqrt:
      {
        const double v = pop();
        push(std::sqrt(std::max(0.0, v)));
        break;
      }
      case ExprOp::Exp:
      {
        const double v = std::exp(std::clamp(pop(), -40.0, 40.0));
        push(std::isfinite(v) ? v : 0.0);
        break;
      }
      case ExprOp::Log:
      {
        const double v = pop();
        push(std::log(std::max(1e-12, v)));
        break;
      }
      case ExprOp::Floor: push(std::floor(pop())); break;
      case ExprOp::Ceil: push(std::ceil(pop())); break;
      case ExprOp::Fract:
      {
        const double v = pop();
        push(v - std::floor(v));
        break;
      }
      case ExprOp::Sign:
      {
        const double v = pop();
        push(v > 0.0 ? 1.0 : (v < 0.0 ? -1.0 : 0.0));
        break;
      }
      case ExprOp::Min:
      {
        const double r = pop(), l = pop();
        push(std::min(l, r));
        break;
      }
      case ExprOp::Max:
      {
        const double r = pop(), l = pop();
        push(std::max(l, r));
        break;
      }
      case ExprOp::Step:
      {
        const double v = pop(), e = pop();
        push(v >= e ? 1.0 : 0.0);
        break;
      }
      case ExprOp::Clamp:
      {
        const double hi = pop(), lo = pop(), v = pop();
        push(std::clamp(v, lo, hi));
        break;
      }
      case ExprOp::Lerp:
      {
        const double t = pop(), v1 = pop(), v0 = pop();
        push(v0 + (v1 - v0) * t);
        break;
      }
      case ExprOp::Smoothstep:
      {
        const double v = pop(), e1 = pop(), e0 = pop();
        if (std::abs(e1 - e0) < 1e-12)
          push(v >= e1 ? 1.0 : 0.0);
        else
        {
          const double t = std::clamp((v - e0) / (e1 - e0), 0.0, 1.0);
          push(t * t * (3.0 - 2.0 * t));
        }
        break;
      }
    }
  }
  const double res = sp > 0 ? st[sp - 1] : 0.0;
  return std::isfinite(res) ? res : 0.0;
}

// ---------------------------------------------------------------------------
// Reusable encapsulated Macro / Subgraph registry & height-grid cache
// ---------------------------------------------------------------------------
struct CachedHeightGraph
{
  ParsedGraph pg;
  ValidationResult vr;
  std::unordered_map<std::string, CompiledExpr> compiledExprs;
};

std::mutex s_heightGraphCacheMutex;
std::unordered_map<std::string, std::shared_ptr<const CachedHeightGraph>> s_heightGraphCache;

bool ExpandMacros(ParsedGraph& pg, std::string& outErr, int maxDepth = 4);
ValidationResult ValidateParsed(const ParsedGraph& pg);

std::shared_ptr<const CachedHeightGraph> GetOrCompileCachedGraph(const std::string& graphJson)
{
  {
    std::lock_guard<std::mutex> lk(s_heightGraphCacheMutex);
    auto it = s_heightGraphCache.find(graphJson);
    if (it != s_heightGraphCache.end())
      return it->second;
  }
  auto cg = std::make_shared<CachedHeightGraph>();
  cg->pg = ParseGraph(graphJson);
  std::string expErr;
  ExpandMacros(cg->pg, expErr);
  cg->vr = ValidateParsed(cg->pg);
  for (const auto& nd : cg->pg.nodes)
  {
    if (nd.type == "CustomExpr")
    {
      const auto* def = FindNodeDef(nd.type);
      const std::string expr = GetStringParam(nd, def, "expr", "a + b * p1");
      CompiledExpr ce;
      std::string exprErr;
      if (CompileExpr(expr, ce, exprErr))
        cg->compiledExprs.emplace(nd.id, std::move(ce));
    }
  }
  std::lock_guard<std::mutex> lk(s_heightGraphCacheMutex);
  if (s_heightGraphCache.size() >= 512)
    s_heightGraphCache.clear();
  auto& slot = s_heightGraphCache[graphJson];
  if (!slot)
    slot = cg;
  return slot;
}

void ClearHeightGraphCache()
{
  std::lock_guard<std::mutex> lk(s_heightGraphCacheMutex);
  s_heightGraphCache.clear();
}

struct MacroInputMap
{
  std::string name;
  PinType type = PinType::Scalar;
  std::vector<std::pair<std::string, std::string>> targets;
};

struct MacroOutputMap
{
  std::string name;
  PinType type = PinType::Scalar;
  std::string sourceNode;
  std::string sourcePin;
};

struct MacroParamMap
{
  InternalParamDef def;
  std::string targetNode;
  std::string targetParam;
};

struct MacroDef
{
  std::string macroId;
  std::string name;
  std::string description;
  std::vector<MacroInputMap> inputs;
  std::vector<MacroOutputMap> outputs;
  std::vector<MacroParamMap> params;
  std::vector<GraphNode> nodes;
  std::vector<GraphEdge> edges;
};

std::mutex s_macroMutex;
std::map<std::string, MacroDef> s_macros;

PinType StringToPinType(const std::string& s)
{
  if (s == "category")
    return PinType::Category;
  if (s == "points")
    return PinType::Points;
  if (s == "grammar")
    return PinType::Grammar;
  return PinType::Scalar;
}

bool ParseMacroJson(const std::string& raw, MacroDef& out, std::string& err)
{
  json doc;
  try
  {
    doc = json::parse(raw);
  }
  catch (const std::exception& e)
  {
    err = std::string("Macro JSON parse error: ") + e.what();
    return false;
  }
  if (!doc.is_object())
  {
    err = "Macro root must be a JSON object.";
    return false;
  }
  out = MacroDef{};
  out.macroId = doc.value("macro_id", "");
  if (out.macroId.empty())
  {
    err = "Macro requires non-empty 'macro_id'.";
    return false;
  }
  out.name = doc.value("name", out.macroId);
  out.description = doc.value("description", "");

  if (doc.contains("nodes") && doc["nodes"].is_array())
  {
    for (const auto& jn : doc["nodes"])
    {
      if (!jn.is_object())
        continue;
      GraphNode gn;
      gn.id = jn.value("id", "");
      gn.type = jn.value("type", "");
      gn.posX = jn.value("x", 0.0);
      gn.posY = jn.value("y", 0.0);
      if (jn.contains("params") && jn["params"].is_object())
        gn.params = jn["params"];
      if (gn.type == "OutputSuitability")
      {
        if (!gn.params.is_object())
          gn.params = json::object();
        if (!gn.params.contains("weight") && doc.contains("weight") && doc["weight"].is_number())
          gn.params["weight"] = doc["weight"];
        if (!gn.params.contains("coherence") && doc.contains("coherence") && doc["coherence"].is_number())
          gn.params["coherence"] = doc["coherence"];
        if (!gn.params.contains("domain") && doc.contains("domain") && doc["domain"].is_string())
          gn.params["domain"] = doc["domain"];
      }
      if (gn.id.empty() || gn.type.empty())
      {
        err = "Macro '" + out.macroId + "' contains a node with empty id or type.";
        return false;
      }
      out.nodes.push_back(std::move(gn));
    }
  }
  if (out.nodes.empty())
  {
    err = "Macro '" + out.macroId + "' must contain at least 1 inner node.";
    return false;
  }

  if (doc.contains("edges") && doc["edges"].is_array())
  {
    for (const auto& je : doc["edges"])
    {
      if (!je.is_object())
        continue;
      GraphEdge ge;
      ge.fromNode = je.value("from_node", "");
      ge.fromPin = je.value("from_pin", "");
      ge.toNode = je.value("to_node", "");
      ge.toPin = je.value("to_pin", "");
      out.edges.push_back(std::move(ge));
    }
  }

  if (doc.contains("inputs") && doc["inputs"].is_array())
  {
    for (const auto& ji : doc["inputs"])
    {
      if (!ji.is_object())
        continue;
      MacroInputMap im;
      im.name = ji.value("name", "");
      im.type = StringToPinType(ji.value("type", "scalar"));
      if (ji.contains("targets") && ji["targets"].is_array())
      {
        for (const auto& jt : ji["targets"])
        {
          if (!jt.is_object())
            continue;
          const std::string tn = jt.value("node", "");
          const std::string tp = jt.value("pin", "");
          if (!tn.empty() && !tp.empty())
            im.targets.emplace_back(tn, tp);
        }
      }
      else if (ji.contains("target_node") && ji.contains("target_pin"))
      {
        const std::string tn = ji.value("target_node", "");
        const std::string tp = ji.value("target_pin", "");
        if (!tn.empty() && !tp.empty())
          im.targets.emplace_back(tn, tp);
      }
      if (!im.name.empty() && !im.targets.empty())
        out.inputs.push_back(std::move(im));
    }
  }

  if (doc.contains("outputs") && doc["outputs"].is_array())
  {
    for (const auto& jo : doc["outputs"])
    {
      if (!jo.is_object())
        continue;
      MacroOutputMap om;
      om.name = jo.value("name", "");
      om.type = StringToPinType(jo.value("type", "scalar"));
      om.sourceNode = jo.value("source_node", "");
      om.sourcePin = jo.value("source_pin", "");
      if (!om.name.empty() && !om.sourceNode.empty() && !om.sourcePin.empty())
        out.outputs.push_back(std::move(om));
    }
  }

  if (doc.contains("params") && doc["params"].is_array())
  {
    for (const auto& jp : doc["params"])
    {
      if (!jp.is_object())
        continue;
      MacroParamMap pm;
      pm.def.name = jp.value("name", "");
      pm.def.type = jp.value("type", "float");
      if (pm.def.type != "float" && pm.def.type != "int" && pm.def.type != "bool" && pm.def.type != "string" && pm.def.type != "enum")
        pm.def.type = "float";
      pm.def.defaultVal = jp.contains("default") ? jp["default"] : json(0.0);
      pm.def.minVal = jp.value("min", -1000.0);
      pm.def.maxVal = jp.value("max", 1000.0);
      if (jp.contains("enum_values") && jp["enum_values"].is_array())
      {
        for (const auto& ev : jp["enum_values"])
          if (ev.is_string())
            pm.def.enumValues.push_back(ev.get<std::string>());
      }
      pm.targetNode = jp.value("target_node", "");
      pm.targetParam = jp.value("target_param", pm.def.name);
      if (!pm.def.name.empty() && !pm.targetNode.empty())
        out.params.push_back(std::move(pm));
    }
  }
  return true;
}

bool ExpandMacros(ParsedGraph& pg, std::string& outErr, int maxDepth)
{
  if (!pg.ok)
    return true; // Let ValidateParsed report JSON parse error.

  for (int pass = 0; pass < maxDepth; ++pass)
  {
    bool hasMacro = false;
    for (const auto& n : pg.nodes)
    {
      if (n.type.rfind("Macro:", 0) == 0)
      {
        hasMacro = true;
        break;
      }
    }
    if (!hasMacro)
      return true;

    std::map<std::string, MacroDef> macroSnap;
    {
      std::lock_guard<std::mutex> lk(s_macroMutex);
      macroSnap = s_macros;
    }

    std::unordered_map<std::string, const MacroDef*> expandedByOuter;
    std::vector<GraphNode> newNodes;
    std::vector<GraphEdge> newEdges;

    for (const auto& n : pg.nodes)
    {
      if (n.type.rfind("Macro:", 0) != 0)
      {
        newNodes.push_back(n);
        continue;
      }
      const std::string mId = n.type.substr(6);
      auto mit = macroSnap.find(mId);
      if (mit == macroSnap.end())
      {
        outErr = "Unknown macro type '" + n.type + "' on node '" + n.id + "'.";
        pg.ok = false;
        pg.error = outErr;
        return false;
      }
      const MacroDef& md = mit->second;
      expandedByOuter[n.id] = &md;

      // Map outer param overrides onto inner target nodes.
      std::unordered_map<std::string, json> innerOverrides;
      for (const auto& pm : md.params)
      {
        json val = pm.def.defaultVal;
        if (n.params.is_object() && n.params.contains(pm.def.name))
          val = n.params[pm.def.name];
        innerOverrides[pm.targetNode][pm.targetParam] = val;
      }

      for (const auto& inNode : md.nodes)
      {
        GraphNode cloned = inNode;
        cloned.id = n.id + "__" + inNode.id;
        if (!cloned.params.is_object())
          cloned.params = json::object();
        auto ovIt = innerOverrides.find(inNode.id);
        if (ovIt != innerOverrides.end())
        {
          for (auto it = ovIt->second.begin(); it != ovIt->second.end(); ++it)
            cloned.params[it.key()] = it.value();
        }
        newNodes.push_back(std::move(cloned));
      }
      for (const auto& ie : md.edges)
      {
        GraphEdge cloned = ie;
        cloned.fromNode = n.id + "__" + ie.fromNode;
        cloned.toNode = n.id + "__" + ie.toNode;
        newEdges.push_back(std::move(cloned));
      }
    }

    // Rewrite original edges across macro boundaries (including macro -> macro).
    for (const auto& e : pg.edges)
    {
      auto fIt = expandedByOuter.find(e.fromNode);
      auto tIt = expandedByOuter.find(e.toNode);

      std::pair<std::string, std::string> srcPair{ e.fromNode, e.fromPin };
      if (fIt != expandedByOuter.end())
      {
        const MacroDef* md = fIt->second;
        bool matched = false;
        for (const auto& om : md->outputs)
        {
          if (om.name == e.fromPin)
          {
            srcPair = { e.fromNode + "__" + om.sourceNode, om.sourcePin };
            matched = true;
            break;
          }
        }
        if (!matched)
        {
          outErr = "Missing output pin '" + e.fromPin + "' on macro node '" + e.fromNode + "' (" + md->macroId + ").";
          pg.ok = false;
          pg.error = outErr;
          return false;
        }
      }

      if (tIt != expandedByOuter.end())
      {
        const MacroDef* md = tIt->second;
        bool matched = false;
        for (const auto& im : md->inputs)
        {
          if (im.name == e.toPin)
          {
            for (const auto& tgt : im.targets)
              newEdges.push_back({ srcPair.first, srcPair.second, e.toNode + "__" + tgt.first, tgt.second });
            matched = true;
            break;
          }
        }
        if (!matched)
        {
          outErr = "Missing input pin '" + e.toPin + "' on macro node '" + e.toNode + "' (" + md->macroId + ").";
          pg.ok = false;
          pg.error = outErr;
          return false;
        }
      }
      else
      {
        newEdges.push_back({ srcPair.first, srcPair.second, e.toNode, e.toPin });
      }
    }

    pg.nodes = std::move(newNodes);
    pg.edges = std::move(newEdges);
    pg.nodeIndex.clear();
    for (size_t i = 0; i < pg.nodes.size(); ++i)
    {
      if (pg.nodeIndex.count(pg.nodes[i].id))
      {
        outErr = "Macro expansion produced duplicate node id '" + pg.nodes[i].id + "'.";
        pg.ok = false;
        pg.error = outErr;
        return false;
      }
      pg.nodeIndex[pg.nodes[i].id] = i;
    }
  }

  for (const auto& n : pg.nodes)
  {
    if (n.type.rfind("Macro:", 0) == 0)
    {
      outErr = "Macro nesting depth exceeded (" + std::to_string(maxDepth) + ") or cyclic macro reference at '" + n.id + "' (" + n.type + ").";
      pg.ok = false;
      pg.error = outErr;
      return false;
    }
  }
  return true;
}

ValidationResult ValidateParsed(const ParsedGraph& pg)
{
  ValidationResult vr;
  if (!pg.ok)
  {
    vr.ok = false;
    vr.errors.push_back(pg.error);
    return vr;
  }
  if (pg.nodes.empty())
  {
    vr.ok = false;
    vr.errors.push_back("Graph contains no nodes.");
    return vr;
  }

  for (const auto& n : pg.nodes)
  {
    const auto* def = FindNodeDef(n.type);
    if (!def)
    {
      vr.errors.push_back("Unknown node type '" + n.type + "' on node '" + n.id + "'.");
      continue;
    }
    if (n.type == "ConstraintFilter")
    {
      const double lo = GetDoubleParam(n, def, "min_val");
      const double hi = GetDoubleParam(n, def, "max_val");
      if (lo > hi)
        vr.errors.push_back("Inverted range on ConstraintFilter '" + n.id + "' (min_val=" + FormatDouble(lo) + " > max_val=" + FormatDouble(hi) + ").");
    }
    else if (n.type == "ResponseCurve")
    {
      const double mn = GetDoubleParam(n, def, "min_val");
      const double ol = GetDoubleParam(n, def, "opt_low");
      const double oh = GetDoubleParam(n, def, "opt_high");
      const double mx = GetDoubleParam(n, def, "max_val");
      if (ol > oh)
        vr.errors.push_back("Inverted opt range on ResponseCurve '" + n.id + "' (opt_low > opt_high).");
      if (mn > mx)
        vr.errors.push_back("Inverted domain on ResponseCurve '" + n.id + "' (min_val > max_val).");
    }
    else if (n.type == "BiomeRuleScore")
    {
      if (GetDoubleParam(n, def, "min_temp") > GetDoubleParam(n, def, "max_temp"))
        vr.errors.push_back("Inverted temperature range on BiomeRuleScore '" + n.id + "'.");
      if (GetDoubleParam(n, def, "min_precip") > GetDoubleParam(n, def, "max_precip"))
        vr.errors.push_back("Inverted precipitation range on BiomeRuleScore '" + n.id + "'.");
      if (GetDoubleParam(n, def, "min_elev") > GetDoubleParam(n, def, "max_elev"))
        vr.errors.push_back("Inverted elevation range on BiomeRuleScore '" + n.id + "'.");
    }
    else if (n.type == "SurfaceSampler")
    {
      if (GetDoubleParam(n, def, "spacing_m") <= 0.1)
        vr.errors.push_back("Invalid spacing_m <= 0.1 on SurfaceSampler '" + n.id + "'.");
    }
    else if (n.type == "PoissonPrune")
    {
      if (GetDoubleParam(n, def, "scale_min") > GetDoubleParam(n, def, "scale_max"))
        vr.errors.push_back("Inverted scale range on PoissonPrune '" + n.id + "'.");
    }
    else if (n.type == "CustomExpr")
    {
      CompiledExpr ce;
      std::string exprErr;
      const std::string expr = GetStringParam(n, def, "expr", "a + b * p1");
      if (!CompileExpr(expr, ce, exprErr))
        vr.errors.push_back("Invalid CustomExpr on node '" + n.id + "': " + exprErr);
    }
  }

  std::unordered_map<std::string, int> inDeg;
  std::unordered_map<std::string, std::vector<std::string>> adj;
  std::unordered_set<std::string> connected;
  for (const auto& n : pg.nodes)
    inDeg[n.id] = 0;

  for (const auto& e : pg.edges)
  {
    auto itF = pg.nodeIndex.find(e.fromNode);
    auto itT = pg.nodeIndex.find(e.toNode);
    if (itF == pg.nodeIndex.end() || itT == pg.nodeIndex.end())
    {
      vr.errors.push_back("Edge references missing node: " + e.fromNode + " -> " + e.toNode);
      continue;
    }
    const auto* defF = FindNodeDef(pg.nodes[itF->second].type);
    const auto* defT = FindNodeDef(pg.nodes[itT->second].type);
    if (!defF || !defT)
      continue;
    const auto* pF = FindPin(defF->outputs, e.fromPin);
    const auto* pT = FindPin(defT->inputs, e.toPin);
    if (!pF)
    {
      vr.errors.push_back("Missing output pin '" + e.fromPin + "' on node '" + e.fromNode + "'.");
      continue;
    }
    if (!pT)
    {
      vr.errors.push_back("Missing input pin '" + e.toPin + "' on node '" + e.toNode + "'.");
      continue;
    }
    if (pF->type != pT->type)
    {
      vr.errors.push_back("Pin type mismatch: " + e.fromNode + "." + e.fromPin + " (" + PinTypeToString(pF->type) + ") -> " + e.toNode + "." + e.toPin + " ("
                          + PinTypeToString(pT->type) + ").");
      continue;
    }
    adj[e.fromNode].push_back(e.toNode);
    inDeg[e.toNode] += 1;
    connected.insert(e.fromNode);
    connected.insert(e.toNode);
  }

  // Kahn's topological sort for cycle detection
  std::queue<std::string> q;
  for (const auto& n : pg.nodes)
    if (inDeg[n.id] == 0)
      q.push(n.id);
  while (!q.empty())
  {
    const std::string cur = q.front();
    q.pop();
    vr.topoOrder.push_back(cur);
    for (const auto& nxt : adj[cur])
    {
      inDeg[nxt] -= 1;
      if (inDeg[nxt] == 0)
        q.push(nxt);
    }
  }
  if (vr.topoOrder.size() != pg.nodes.size())
    vr.errors.push_back("Cycle detected in graph DAG (topological sort visited " + std::to_string(vr.topoOrder.size()) + " of " + std::to_string(pg.nodes.size()) + " nodes).");

  for (const auto& n : pg.nodes)
  {
    if (!connected.count(n.id))
      vr.warnings.push_back("Unconnected orphan node: '" + n.id + "' (" + n.type + ").");
  }

  // Seam-safety static lint: warn if non-local StreamErosion2D.height feeds OutputTerrain.height in pure terrain graphs.
  bool hasScatterOut = false;
  std::string terrainOutId;
  for (const auto& n : pg.nodes)
  {
    if (n.type == "OutputScatter")
      hasScatterOut = true;
    else if (n.type == "OutputTerrain")
      terrainOutId = n.id;
  }
  if (!terrainOutId.empty() && !hasScatterOut)
  {
    std::unordered_map<std::string, std::vector<GraphEdge>> revEdges;
    for (const auto& e : pg.edges)
      revEdges[e.toNode + ":" + e.toPin].push_back(e);
    std::unordered_set<std::string> visitedPins;
    std::queue<std::string> pq;
    pq.push(terrainOutId + ":height");
    visitedPins.insert(terrainOutId + ":height");
    while (!pq.empty())
    {
      const std::string curPin = pq.front();
      pq.pop();
      auto itR = revEdges.find(curPin);
      if (itR == revEdges.end())
        continue;
      for (const auto& e : itR->second)
      {
        const auto& srcNode = pg.nodes[pg.nodeIndex.at(e.fromNode)];
        if (srcNode.type == "StreamErosion2D" && e.fromPin == "height")
        {
          vr.warnings.push_back("Seam hazard: StreamErosion2D '" + srcNode.id
                                + "' height reaches OutputTerrain.height (non-local D8 drainage causes chunk-border steps; route pre-erosion height to OutputTerrain.height and "
                                  "keep StreamErosion2D.flow_mask for shading).");
        }
        for (const auto& ip : FindNodeDef(srcNode.type)->inputs)
        {
          const std::string nextPin = srcNode.id + ":" + ip.name;
          if (!visitedPins.count(nextPin))
          {
            visitedPins.insert(nextPin);
            pq.push(nextPin);
          }
        }
      }
    }
  }

  vr.ok = vr.errors.empty();
  return vr;
}

std::uint64_t HashU64(std::uint64_t x)
{
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ULL;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebULL;
  x ^= x >> 31;
  return x;
}

double Hash01(std::uint64_t h)
{
  return static_cast<double>(HashU64(h) & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
}

double Smoothstep(double e0, double e1, double x)
{
  if (std::abs(e1 - e0) < 1e-6)
    return x >= e1 ? 1.0 : 0.0;
  const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

double EvalResponseCurve(double v, const std::string& mode, double mn, double ol, double oh, double mx)
{
  if (mode == "ramp_up")
    return Smoothstep(mn, mx, v);
  if (mode == "ramp_down")
    return 1.0 - Smoothstep(mn, mx, v);
  if (mode == "band")
    return (v >= mn && v <= mx) ? 1.0 : 0.0;
  // bell (trapezoidal smooth plateau)
  if (v <= mn || v >= mx)
    return 0.0;
  if (v >= ol && v <= oh)
    return 1.0;
  if (v < ol)
    return Smoothstep(mn, ol, v);
  return 1.0 - Smoothstep(oh, mx, v);
}

void ColorRampHeatmap(double t, uint8_t& r, uint8_t& g, uint8_t& b)
{
  t = std::clamp(t, 0.0, 1.0);
  // Crisp scientific Viridis-inspired ramp for instant readability
  const double stops[5][3] = {
    { 0.17, 0.14, 0.38 }, { 0.16, 0.44, 0.62 }, { 0.18, 0.70, 0.56 }, { 0.68, 0.85, 0.25 }, { 0.99, 0.88, 0.18 },
  };
  const double f = t * 4.0;
  const int i0 = std::clamp(static_cast<int>(std::floor(f)), 0, 3);
  const double lt = f - i0;
  r = static_cast<uint8_t>(std::clamp((stops[i0][0] + (stops[i0 + 1][0] - stops[i0][0]) * lt) * 255.0, 0.0, 255.0));
  g = static_cast<uint8_t>(std::clamp((stops[i0][1] + (stops[i0 + 1][1] - stops[i0][1]) * lt) * 255.0, 0.0, 255.0));
  b = static_cast<uint8_t>(std::clamp((stops[i0][2] + (stops[i0 + 1][2] - stops[i0][2]) * lt) * 255.0, 0.0, 255.0));
}

struct EvalState
{
  std::unordered_map<std::string, ScalarGrid> scalars;
  std::unordered_map<std::string, CategoryGrid> cats;
  std::unordered_map<std::string, std::vector<PointCandidate>> points;
  std::vector<FunnelEntry> funnel;
  std::vector<std::string> warnings;
  std::map<std::string, double> nodeTimingsMs;
  std::vector<MacroCellSample> macroGrid;
  std::string outTerrainNode;
  std::string outScatterNode;
  std::vector<std::string> biomeRuleNodes;
  std::string outHeightKey;
  std::string outMoistureKey;
  std::string outBiomeMaskKey;
  std::string outTalusMaskKey;
  std::string outFlowMaskKey;
  std::string outWaterMaskKey;
  std::vector<PointCandidate> allCandidates; // includes rejected for Explain()
  std::vector<PointCandidate> finalPoints;
  double totalMs = 0.0;
};

struct TileAxisCache
{
  const MacroSampleFn* sampleMacro = nullptr;
  struct Entry
  {
    double slopeX = 1.0, slopeZ = 0.0;
    double strikeX = 0.0, strikeZ = 1.0;
    double windX = 1.0, windZ = 0.0;
    double windSpeed = 0.0;
    double riverFlowX = 1.0, riverFlowZ = 0.0;
    double riverMask = 0.0;
  };
  mutable std::unordered_map<std::uint64_t, Entry> entries;

  static bool Query(const void* ctx, double px, double pz, Geomorph::AlignMode mode, double& ax, double& az)
  {
    const auto* self = static_cast<const TileAxisCache*>(ctx);
    if (!self || !self->sampleMacro || !(*self->sampleMacro))
      return false;
    const auto qx = static_cast<std::int64_t>(std::llround(px * 4.0));
    const auto qz = static_cast<std::int64_t>(std::llround(pz * 4.0));
    const std::uint64_t key = (static_cast<std::uint64_t>(qx) * 0x9E3779B97F4A7C15ULL) ^ (static_cast<std::uint64_t>(qz) * 0xBF58476D1CE4E5B9ULL);
    auto it = self->entries.find(key);
    if (it == self->entries.end())
    {
      const MacroCellSample ms = (*self->sampleMacro)(px, pz);
      Entry e;
      e.slopeX = ms.slopeDirX;
      e.slopeZ = ms.slopeDirZ;
      e.strikeX = ms.strikeX;
      e.strikeZ = ms.strikeZ;
      e.windX = ms.windX;
      e.windZ = ms.windZ;
      e.windSpeed = ms.windSpeedMS;
      e.riverFlowX = ms.riverFlowX;
      e.riverFlowZ = ms.riverFlowZ;
      e.riverMask = std::max(ms.riverMask, ms.valleyMask);
      it = self->entries.emplace(key, e).first;
    }
    const Entry& e = it->second;
    if (mode == Geomorph::AlignMode::Wind)
    {
      if (e.windSpeed <= 0.15)
        return false;
      ax = e.windX;
      az = e.windZ;
      return true;
    }
    if (mode == Geomorph::AlignMode::River)
    {
      if (e.riverMask > 0.01)
      {
        ax = e.riverFlowX;
        az = e.riverFlowZ;
      }
      else
      {
        ax = e.slopeX;
        az = e.slopeZ;
      }
      return true;
    }
    if (mode == Geomorph::AlignMode::Slope)
    {
      ax = e.slopeX;
      az = e.slopeZ;
      return true;
    }
    if (mode == Geomorph::AlignMode::Strike)
    {
      ax = e.strikeX;
      az = e.strikeZ;
      return true;
    }
    return false;
  }
};

Geomorph::LocalFrame MakeLocalFrame(const MacroCellSample& ms, double wx, double wz, const TileAxisCache* axisCache)
{
  Geomorph::LocalFrame lf{};
  lf.wx = wx;
  lf.wz = wz;
  lf.strikeX = ms.strikeX;
  lf.strikeZ = ms.strikeZ;
  lf.slopeX = ms.slopeDirX;
  lf.slopeZ = ms.slopeDirZ;
  lf.windX = ms.windX;
  lf.windZ = ms.windZ;
  lf.windSpeed = ms.windSpeedMS;
  lf.riverFlowX = ms.riverFlowX;
  lf.riverFlowZ = ms.riverFlowZ;
  lf.riverSignedDistM = ms.riverSignedDistM;
  lf.riverMask = std::max(ms.riverMask, ms.valleyMask);
  if (axisCache && axisCache->sampleMacro && *axisCache->sampleMacro)
  {
    lf.axisQuery = &TileAxisCache::Query;
    lf.axisCtx = axisCache;
  }
  return lf;
}

/// Evaluate the analytic pointwise geomorphology operators (see GeomorphOperators.hpp).
/// All of them depend on world coordinates only, so they need no evaluation halo.
template <typename GetScalarFn, typename MakeScalarFn>
void ExecuteGeomorphNode(const GraphNode& n,
                         const InternalNodeDef* def,
                         const std::string& nid,
                         EvalState& es,
                         GetScalarFn& getScalarIn,
                         MakeScalarFn& makeScalar,
                         double x0,
                         double z0,
                         double step,
                         int stride,
                         std::uint64_t seed,
                         const TileAxisCache* axisCache,
                         std::string& latestHeightKey)
{
  const auto nodeSeed = [&](int fallbackOffset, std::uint64_t mul)
  { return HashU64(seed ^ static_cast<std::uint64_t>(static_cast<std::int64_t>(GetIntParam(n, def, "seed_offset", fallbackOffset)) * static_cast<std::int64_t>(mul))); };
  const auto modAt = [](const ScalarGrid* g, int idx, double lo, double hi) { return g ? std::clamp(g->data[idx], lo, hi) : 1.0; };
  const auto forEach = [&](auto&& fn)
  {
    for (int iz = 0; iz < stride; ++iz)
    {
      const double wz = z0 + iz * step;
      for (int ix = 0; ix < stride; ++ix)
      {
        const int idx = iz * stride + ix;
        fn(idx, MakeLocalFrame(es.macroGrid[idx], x0 + ix * step, wz, axisCache));
      }
    }
  };
  const auto baseAt = [&](const ScalarGrid* g, int idx) { return g ? g->data[idx] : es.macroGrid[idx].playableY; };

  if (n.type == "FoldRidges2D")
  {
    Geomorph::FoldParams p;
    p.wavelengthM = GetDoubleParam(n, def, "wavelength_m", p.wavelengthM);
    p.reliefM = GetDoubleParam(n, def, "relief_m", p.reliefM);
    p.asymmetry = GetDoubleParam(n, def, "asymmetry", p.asymmetry);
    p.plungeWavelengthM = GetDoubleParam(n, def, "plunge_wavelength_m", p.plungeWavelengthM);
    p.ridgeSharpness = GetDoubleParam(n, def, "ridge_sharpness", p.ridgeSharpness);
    p.cragAmpM = GetDoubleParam(n, def, "crag_amp_m", p.cragAmpM);
    p.alignToStrike = GetBoolParam(n, def, "align_to_strike", true);
    p.fallbackStrikeDeg = GetDoubleParam(n, def, "fallback_strike_deg", p.fallbackStrikeDeg);
    p.seed = nodeSeed(211, 26017);
    const auto* bIn = getScalarIn(nid, "base_height");
    const auto* aMod = getScalarIn(nid, "amp_mod");
    auto h = makeScalar(0.0), c = makeScalar(0.0), v = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const auto s = Geomorph::SampleFoldRidges(p, lf, modAt(aMod, idx, 0.0, 2.5));
        h.data[idx] = baseAt(bIn, idx) + s.height;
        c.data[idx] = s.crest;
        v.data[idx] = s.valley;
      });
    es.scalars[nid + ":height"] = std::move(h);
    es.scalars[nid + ":crest_mask"] = std::move(c);
    es.scalars[nid + ":valley_mask"] = std::move(v);
    latestHeightKey = nid + ":height";
  }
  else if (n.type == "BraidedChannels2D")
  {
    Geomorph::BraidParams p;
    p.riverBelt = GetStringParam(n, def, "belt_mode", "full") == "river";
    p.channelWidthM = GetDoubleParam(n, def, "channel_width_m", p.channelWidthM);
    p.channelCount = GetIntParam(n, def, "channel_count", p.channelCount);
    p.laneWidthM = GetDoubleParam(n, def, "lane_width_m", p.laneWidthM);
    p.depthM = GetDoubleParam(n, def, "depth_m", p.depthM);
    p.wanderM = GetDoubleParam(n, def, "wander_m", p.wanderM);
    p.wanderWavelengthM = GetDoubleParam(n, def, "wander_wavelength_m", p.wanderWavelengthM);
    p.fallbackDeg = GetDoubleParam(n, def, "fallback_deg", p.fallbackDeg);
    p.seed = nodeSeed(223, 26053);
    const auto* wMod = getScalarIn(nid, "width_mod");
    auto d = makeScalar(0.0), c = makeScalar(0.0), b = makeScalar(0.0), bl = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const double corridor = std::max(es.macroGrid[idx].riverMask, es.macroGrid[idx].valleyMask * 0.85);
        const auto s = Geomorph::SampleBraidedChannels(p, lf, corridor, modAt(wMod, idx, 0.3, 3.0));
        d.data[idx] = s.depth;
        c.data[idx] = s.channel;
        b.data[idx] = s.bar;
        bl.data[idx] = s.belt;
      });
    es.scalars[nid + ":depth"] = std::move(d);
    es.scalars[nid + ":channel_mask"] = std::move(c);
    es.scalars[nid + ":bar_mask"] = std::move(b);
    es.scalars[nid + ":belt_mask"] = std::move(bl);
  }
  else if (n.type == "DistributaryFan2D")
  {
    Geomorph::FanParams p;
    p.spacingM = GetDoubleParam(n, def, "spacing_m", p.spacingM);
    p.radiusM = GetDoubleParam(n, def, "radius_m", p.radiusM);
    p.apexHeightM = GetDoubleParam(n, def, "apex_height_m", p.apexHeightM);
    p.profileExp = GetDoubleParam(n, def, "profile_exp", p.profileExp);
    p.halfAngleDeg = GetDoubleParam(n, def, "half_angle_deg", p.halfAngleDeg);
    p.channelCount = GetIntParam(n, def, "channel_count", p.channelCount);
    p.bifurcationRadiusM = GetDoubleParam(n, def, "bifurcation_radius_m", p.bifurcationRadiusM);
    p.channelWidthM = GetDoubleParam(n, def, "channel_width_m", p.channelWidthM);
    p.channelDepthM = GetDoubleParam(n, def, "channel_depth_m", p.channelDepthM);
    p.meanderM = GetDoubleParam(n, def, "meander_m", p.meanderM);
    p.jitter = GetDoubleParam(n, def, "jitter", p.jitter);
    p.seed = nodeSeed(227, 26083);
    const auto* aMod = getScalarIn(nid, "amp_mod");
    auto h = makeScalar(0.0), c = makeScalar(0.0), l = makeScalar(0.0), fm = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const auto s = Geomorph::SampleDistributaryFan(p, lf, modAt(aMod, idx, 0.0, 2.5));
        h.data[idx] = s.height;
        c.data[idx] = s.channel;
        l.data[idx] = s.lobe;
        fm.data[idx] = s.fan;
      });
    es.scalars[nid + ":height"] = std::move(h);
    es.scalars[nid + ":channel_mask"] = std::move(c);
    es.scalars[nid + ":lobe_mask"] = std::move(l);
    es.scalars[nid + ":fan_mask"] = std::move(fm);
  }
  else if (n.type == "VolcanoCone2D")
  {
    Geomorph::VolcanoParams p;
    p.cellSizeM = GetDoubleParam(n, def, "cell_size_m", p.cellSizeM);
    p.presence = GetDoubleParam(n, def, "presence", p.presence);
    p.radiusRatio = GetDoubleParam(n, def, "radius_ratio", p.radiusRatio);
    p.heightM = GetDoubleParam(n, def, "height_m", p.heightM);
    p.profileA = GetDoubleParam(n, def, "profile_a", p.profileA);
    p.profileB = GetDoubleParam(n, def, "profile_b", p.profileB);
    p.craterRadiusRatio = GetDoubleParam(n, def, "crater_radius_ratio", p.craterRadiusRatio);
    p.craterDepthM = GetDoubleParam(n, def, "crater_depth_m", p.craterDepthM);
    p.gullyCount = GetIntParam(n, def, "gully_count", p.gullyCount);
    p.gullyDepthM = GetDoubleParam(n, def, "gully_depth_m", p.gullyDepthM);
    p.lavaLobeAmpM = GetDoubleParam(n, def, "lava_lobe_amp_m", p.lavaLobeAmpM);
    p.jitter = GetDoubleParam(n, def, "jitter", p.jitter);
    p.seed = nodeSeed(229, 26107);
    const auto* aMod = getScalarIn(nid, "amp_mod");
    auto h = makeScalar(0.0), c = makeScalar(0.0), fl = makeScalar(0.0), lv = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const auto s = Geomorph::SampleVolcanoCone(p, lf, modAt(aMod, idx, 0.0, 2.5));
        h.data[idx] = s.height;
        c.data[idx] = s.crater;
        fl.data[idx] = s.flank;
        lv.data[idx] = s.lava;
      });
    es.scalars[nid + ":height"] = std::move(h);
    es.scalars[nid + ":crater_mask"] = std::move(c);
    es.scalars[nid + ":flank_mask"] = std::move(fl);
    es.scalars[nid + ":lava_mask"] = std::move(lv);
  }
  else if (n.type == "GullyNetwork2D")
  {
    Geomorph::GullyParams p;
    p.spacingM = GetDoubleParam(n, def, "spacing_m", p.spacingM);
    p.depthM = GetDoubleParam(n, def, "depth_m", p.depthM);
    p.widthRatio = GetDoubleParam(n, def, "width_ratio", p.widthRatio);
    p.sharpness = GetDoubleParam(n, def, "sharpness", p.sharpness);
    p.orders = GetIntParam(n, def, "orders", p.orders);
    p.anisotropy = GetDoubleParam(n, def, "anisotropy", p.anisotropy);
    p.plateauFraction = GetDoubleParam(n, def, "plateau_fraction", p.plateauFraction);
    p.warpM = GetDoubleParam(n, def, "warp_m", p.warpM);
    p.fallbackDeg = GetDoubleParam(n, def, "fallback_deg", p.fallbackDeg);
    p.seed = nodeSeed(233, 26111);
    const auto* aMod = getScalarIn(nid, "amp_mod");
    auto inc = makeScalar(0.0), g = makeScalar(0.0), it = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const auto s = Geomorph::SampleGullyNetwork(p, lf, modAt(aMod, idx, 0.0, 2.5));
        inc.data[idx] = s.incision;
        g.data[idx] = s.gully;
        it.data[idx] = s.interfluve;
      });
    es.scalars[nid + ":incision"] = std::move(inc);
    es.scalars[nid + ":gully_mask"] = std::move(g);
    es.scalars[nid + ":interfluve_mask"] = std::move(it);
  }
  else if (n.type == "FaultBlocks2D")
  {
    Geomorph::FaultParams p;
    p.rift = GetStringParam(n, def, "mode", "basin_range") == "rift";
    p.blockWidthM = GetDoubleParam(n, def, "block_width_m", p.blockWidthM);
    p.throwM = GetDoubleParam(n, def, "throw_m", p.throwM);
    p.tiltFraction = GetDoubleParam(n, def, "tilt_fraction", p.tiltFraction);
    p.scarpWidthM = GetDoubleParam(n, def, "scarp_width_m", p.scarpWidthM);
    p.riftSpacingM = GetDoubleParam(n, def, "rift_spacing_m", p.riftSpacingM);
    p.riftWidthM = GetDoubleParam(n, def, "rift_width_m", p.riftWidthM);
    p.riftDepthM = GetDoubleParam(n, def, "rift_depth_m", p.riftDepthM);
    p.stepCount = GetIntParam(n, def, "step_count", p.stepCount);
    p.shoulderM = GetDoubleParam(n, def, "shoulder_m", p.shoulderM);
    p.alignToStrike = GetBoolParam(n, def, "align_to_strike", true);
    p.fallbackStrikeDeg = GetDoubleParam(n, def, "fallback_strike_deg", p.fallbackStrikeDeg);
    p.seed = nodeSeed(239, 26119);
    const auto* aMod = getScalarIn(nid, "amp_mod");
    auto h = makeScalar(0.0), sc = makeScalar(0.0), gr = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const auto s = Geomorph::SampleFaultBlocks(p, lf, modAt(aMod, idx, 0.0, 2.5));
        h.data[idx] = s.height;
        sc.data[idx] = s.scarp;
        gr.data[idx] = s.graben;
      });
    es.scalars[nid + ":height"] = std::move(h);
    es.scalars[nid + ":scarp_mask"] = std::move(sc);
    es.scalars[nid + ":graben_mask"] = std::move(gr);
  }
  else if (n.type == "IceSheet2D")
  {
    Geomorph::IceParams p;
    p.thicknessM = GetDoubleParam(n, def, "thickness_m", p.thicknessM);
    p.undulationM = GetDoubleParam(n, def, "undulation_m", p.undulationM);
    p.undulationWavelengthM = GetDoubleParam(n, def, "undulation_wavelength_m", p.undulationWavelengthM);
    p.crevasseSpacingM = GetDoubleParam(n, def, "crevasse_spacing_m", p.crevasseSpacingM);
    p.crevasseDepthM = GetDoubleParam(n, def, "crevasse_depth_m", p.crevasseDepthM);
    p.crevasseFieldFraction = GetDoubleParam(n, def, "crevasse_field_fraction", p.crevasseFieldFraction);
    p.sastrugiAmpM = GetDoubleParam(n, def, "sastrugi_amp_m", p.sastrugiAmpM);
    p.seed = nodeSeed(241, 26141);
    const auto* bIn = getScalarIn(nid, "bed_height");
    auto h = makeScalar(0.0), cv = makeScalar(0.0), nu = makeScalar(0.0), ic = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const double macro = es.macroGrid[idx].playableY;
        const auto s = Geomorph::SampleIceSheet(p, lf, bIn ? bIn->data[idx] : macro, macro);
        h.data[idx] = s.height;
        cv.data[idx] = s.crevasse;
        nu.data[idx] = s.nunatak;
        ic.data[idx] = s.ice;
      });
    es.scalars[nid + ":height"] = std::move(h);
    es.scalars[nid + ":crevasse_mask"] = std::move(cv);
    es.scalars[nid + ":nunatak_mask"] = std::move(nu);
    es.scalars[nid + ":ice_mask"] = std::move(ic);
    latestHeightKey = nid + ":height";
  }
  else if (n.type == "FeatureStamp2D")
  {
    Geomorph::StampParams p;
    p.shape = Geomorph::ParseStampShape(GetStringParam(n, def, "shape", "dome"));
    p.cellSizeM = GetDoubleParam(n, def, "cell_size_m", p.cellSizeM);
    p.density = GetDoubleParam(n, def, "density", p.density);
    p.radiusRatio = GetDoubleParam(n, def, "radius_ratio", p.radiusRatio);
    p.heightM = GetDoubleParam(n, def, "height_m", p.heightM);
    p.elongation = GetDoubleParam(n, def, "elongation", p.elongation);
    p.rimRatio = GetDoubleParam(n, def, "rim_ratio", p.rimRatio);
    p.craterRatio = GetDoubleParam(n, def, "crater_ratio", p.craterRatio);
    p.jitter = GetDoubleParam(n, def, "jitter", p.jitter);
    p.warpM = GetDoubleParam(n, def, "warp_m", p.warpM);
    p.sizeVariation = GetDoubleParam(n, def, "size_variation", p.sizeVariation);
    p.align = Geomorph::ParseAlignMode(GetStringParam(n, def, "align", "none"));
    p.fallbackDeg = GetDoubleParam(n, def, "fallback_deg", p.fallbackDeg);
    p.waterFill = GetBoolParam(n, def, "water_fill", false);
    p.seed = nodeSeed(251, 26153);
    const auto* bIn = getScalarIn(nid, "base_height");
    const auto* dMod = getScalarIn(nid, "density_mod");
    const auto* aMod = getScalarIn(nid, "amp_mod");
    auto h = makeScalar(0.0), dl = makeScalar(0.0), mk = makeScalar(0.0), wm = makeScalar(0.0);
    forEach(
      [&](int idx, const Geomorph::LocalFrame& lf)
      {
        const auto s = Geomorph::SampleFeatureStamp(p, lf, dMod ? std::clamp(dMod->data[idx], 0.0, 3.0) : 1.0, modAt(aMod, idx, 0.0, 2.5));
        h.data[idx] = baseAt(bIn, idx) + s.delta;
        dl.data[idx] = s.delta;
        mk.data[idx] = s.mask;
        wm.data[idx] = s.water;
      });
    es.scalars[nid + ":height"] = std::move(h);
    es.scalars[nid + ":delta"] = std::move(dl);
    es.scalars[nid + ":mask"] = std::move(mk);
    es.scalars[nid + ":water_mask"] = std::move(wm);
    latestHeightKey = nid + ":height";
  }
}

EvalState ExecuteGraph(const ParsedGraph& pg,
                       const ValidationResult& vr,
                       double centerWx,
                       double centerWz,
                       double spanM,
                       int res,
                       std::uint64_t seed,
                       const MacroSampleFn& sampleMacro,
                       double verticalScale,
                       const std::unordered_map<std::string, CompiledExpr>* precompiledExprs = nullptr)
{
  const auto tStart = std::chrono::steady_clock::now();
  EvalState es;
  res = std::clamp(res, 4, 112);
  spanM = std::clamp(spanM, 8.0, 32768.0);
  const int stride = res + 1;
  const int totalVerts = stride * stride;
  const double step = spanM / res;
  const double x0 = centerWx - spanM * 0.5;
  const double z0 = centerWz - spanM * 0.5;
  const double vScale = std::max(1.0, verticalScale);
  const TileAxisCache axisCache{ sampleMacro ? &sampleMacro : nullptr };

  // Build input edge lookup: "toNode:toPin" -> {fromNode, fromPin}
  std::unordered_map<std::string, GraphEdge> inEdge;
  for (const auto& e : pg.edges)
    inEdge[e.toNode + ":" + e.toPin] = e;

  auto getScalarIn = [&](const std::string& nid, const std::string& pin) -> const ScalarGrid*
  {
    auto it = inEdge.find(nid + ":" + pin);
    if (it == inEdge.end())
      return nullptr;
    auto sit = es.scalars.find(it->second.fromNode + ":" + it->second.fromPin);
    return sit != es.scalars.end() ? &sit->second : nullptr;
  };
  auto getCatIn = [&](const std::string& nid, const std::string& pin) -> const CategoryGrid*
  {
    auto it = inEdge.find(nid + ":" + pin);
    if (it == inEdge.end())
      return nullptr;
    auto cit = es.cats.find(it->second.fromNode + ":" + it->second.fromPin);
    return cit != es.cats.end() ? &cit->second : nullptr;
  };
  auto getPointsIn = [&](const std::string& nid, const std::string& pin) -> const std::vector<PointCandidate>*
  {
    auto it = inEdge.find(nid + ":" + pin);
    if (it == inEdge.end())
      return nullptr;
    auto pit = es.points.find(it->second.fromNode + ":" + it->second.fromPin);
    return pit != es.points.end() ? &pit->second : nullptr;
  };

  // Sample macro planet fields once across grid
  double activeMacroGain = 1.0;
  es.macroGrid.resize(totalVerts);
  Derivia::Math::FractalParameters fallbackP{};
  fallbackP.octaves = 3;
  fallbackP.frequency = 1.0;
  for (int iz = 0; iz < stride; ++iz)
  {
    const double wz = z0 + iz * step;
    for (int ix = 0; ix < stride; ++ix)
    {
      const double wx = x0 + ix * step;
      if (sampleMacro)
      {
        es.macroGrid[iz * stride + ix] = sampleMacro(wx, wz);
      }
      else
      {
        MacroCellSample m;
        const double n = Derivia::Math::Fbm2D(wx * 0.004, wz * 0.004, seed ^ 13ULL, fallbackP);
        m.macroElevM = 420.0 + n * 180.0;
        m.signedPlayableY = m.macroElevM / vScale;
        m.playableY = std::max(2.5, m.signedPlayableY);
        m.riverWaterY = m.playableY - 2.0;
        m.tempC = 14.0 - m.macroElevM * 0.004;
        m.precipM = 1.1 + 0.4 * n;
        const double rv = std::exp(-std::pow((wx - std::sin(wz * 0.01) * 35.0) / 26.0, 2.0));
        m.riverMask = rv;
        es.macroGrid[iz * stride + ix] = m;
      }
    }
  }

  auto makeScalar = [&](double init = 0.0)
  {
    ScalarGrid sg;
    sg.stride = stride;
    sg.data.assign(totalVerts, init);
    return sg;
  };

  // Track active height grid for surface sampling
  std::string latestHeightKey;

  for (const auto& nid : vr.topoOrder)
  {
    const auto tN0 = std::chrono::steady_clock::now();
    const auto& n = pg.nodes[pg.nodeIndex.at(nid)];
    const auto* def = FindNodeDef(n.type);
    if (!def)
      continue;

    if (n.type == "InputMacroElev")
    {
      auto out = makeScalar(0.0);
      auto sOut = makeScalar(0.0);
      const double gain = GetDoubleParam(n, def, "relief_gain", 1.0);
      activeMacroGain = gain;
      for (int i = 0; i < totalVerts; ++i)
      {
        out.data[i] = es.macroGrid[i].playableY * gain;
        sOut.data[i] = es.macroGrid[i].signedPlayableY * gain;
      }
      es.scalars[nid + ":elev"] = std::move(out);
      es.scalars[nid + ":signed_elev"] = std::move(sOut);
      latestHeightKey = nid + ":elev";
    }
    else if (n.type == "InputClimate")
    {
      auto tG = makeScalar(), pG = makeScalar(), rG = makeScalar(), sG = makeScalar(), qG = makeScalar();
      auto wxG = makeScalar(), wzG = makeScalar(), wsG = makeScalar(), vG = makeScalar();
      for (int i = 0; i < totalVerts; ++i)
      {
        tG.data[i] = es.macroGrid[i].tempC;
        pG.data[i] = es.macroGrid[i].precipM;
        rG.data[i] = es.macroGrid[i].riverMask;
        sG.data[i] = es.macroGrid[i].snowlineM / vScale;
        qG.data[i] = es.macroGrid[i].riverDischargeM3S;
        wxG.data[i] = es.macroGrid[i].windX;
        wzG.data[i] = es.macroGrid[i].windZ;
        wsG.data[i] = es.macroGrid[i].windSpeedMS;
        vG.data[i] = es.macroGrid[i].valleyMask;
      }
      es.scalars[nid + ":temp_c"] = std::move(tG);
      es.scalars[nid + ":precip_m"] = std::move(pG);
      es.scalars[nid + ":river_mask"] = std::move(rG);
      es.scalars[nid + ":snowline_m"] = std::move(sG);
      es.scalars[nid + ":river_discharge"] = std::move(qG);
      es.scalars[nid + ":wind_x"] = std::move(wxG);
      es.scalars[nid + ":wind_z"] = std::move(wzG);
      es.scalars[nid + ":wind_speed"] = std::move(wsG);
      es.scalars[nid + ":valley_mask"] = std::move(vG);
    }
    else if (n.type == "InputGeology")
    {
      auto wG = makeScalar(), tsG = makeScalar(), caG = makeScalar(), cdG = makeScalar();
      auto sdxG = makeScalar(), sdzG = makeScalar(), stxG = makeScalar(), stzG = makeScalar();
      for (int i = 0; i < totalVerts; ++i)
      {
        wG.data[i] = es.macroGrid[i].weathering01;
        tsG.data[i] = es.macroGrid[i].tectonicStrain;
        caG.data[i] = es.macroGrid[i].crustAgeNorm;
        cdG.data[i] = es.macroGrid[i].coastalDistNorm;
        sdxG.data[i] = es.macroGrid[i].slopeDirX;
        sdzG.data[i] = es.macroGrid[i].slopeDirZ;
        stxG.data[i] = es.macroGrid[i].strikeX;
        stzG.data[i] = es.macroGrid[i].strikeZ;
      }
      es.scalars[nid + ":weathering"] = std::move(wG);
      es.scalars[nid + ":tectonic_strain"] = std::move(tsG);
      es.scalars[nid + ":crust_age"] = std::move(caG);
      es.scalars[nid + ":coastal_dist"] = std::move(cdG);
      es.scalars[nid + ":slope_dir_x"] = std::move(sdxG);
      es.scalars[nid + ":slope_dir_z"] = std::move(sdzG);
      es.scalars[nid + ":strike_x"] = std::move(stxG);
      es.scalars[nid + ":strike_z"] = std::move(stzG);
    }
    else if (n.type == "InputSlope")
    {
      auto out = makeScalar(0.0);
      const auto* hIn = getScalarIn(nid, "height");
      if (hIn)
      {
        for (int iz = 0; iz < stride; ++iz)
        {
          for (int ix = 0; ix < stride; ++ix)
          {
            const double gx = (hIn->Sample(ix + 1, iz) - hIn->Sample(ix - 1, iz)) / (2.0 * step);
            const double gz = (hIn->Sample(ix, iz + 1) - hIn->Sample(ix, iz - 1)) / (2.0 * step);
            const double slopeRad = std::atan(std::hypot(gx, gz));
            out.data[iz * stride + ix] = slopeRad * (180.0 / std::numbers::pi);
          }
        }
      }
      es.scalars[nid + ":slope_deg"] = std::move(out);
    }
    else if (n.type == "NoiseFbm2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 4), 1, 10);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.gain = std::clamp(GetDoubleParam(n, def, "gain", 0.5), 0.1, 0.9);
      const std::string basisStr = GetStringParam(n, def, "basis", "simplex");
      fp.basis = (basisStr == "perlin") ? Derivia::Math::NoiseBasis::Perlin : ((basisStr == "value") ? Derivia::Math::NoiseBasis::Value : Derivia::Math::NoiseBasis::Simplex);
      const double freq = GetDoubleParam(n, def, "freq", 0.008);
      const double amp = GetDoubleParam(n, def, "amp", 24.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 11) * 7919LL));
      for (int iz = 0; iz < stride; ++iz)
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          out.data[idx] = Derivia::Math::Fbm2D((x0 + ix * step) * freqEff, (z0 + iz * step) * freqEff, ns, fp) * ampEff;
        }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "NoiseRidged2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 4), 1, 10);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.gain = std::clamp(GetDoubleParam(n, def, "gain", 0.5), 0.1, 0.9);
      fp.ridgePower = std::clamp(GetDoubleParam(n, def, "power", 1.6), 0.5, 4.0);
      const std::string basisStr = GetStringParam(n, def, "basis", "simplex");
      fp.basis = (basisStr == "perlin") ? Derivia::Math::NoiseBasis::Perlin : ((basisStr == "value") ? Derivia::Math::NoiseBasis::Value : Derivia::Math::NoiseBasis::Simplex);
      const double freq = GetDoubleParam(n, def, "freq", 0.006);
      const double amp = GetDoubleParam(n, def, "amp", 42.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 37) * 65537LL));
      for (int iz = 0; iz < stride; ++iz)
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          out.data[idx] = Derivia::Math::Ridged2D((x0 + ix * step) * freqEff, (z0 + iz * step) * freqEff, ns, fp) * ampEff;
        }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "NoiseBillow2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 4), 1, 10);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.gain = std::clamp(GetDoubleParam(n, def, "gain", 0.5), 0.1, 0.9);
      const double sharp = std::clamp(GetDoubleParam(n, def, "sharpness", 1.0), 0.4, 3.0);
      const std::string basisStr = GetStringParam(n, def, "basis", "simplex");
      fp.basis = (basisStr == "perlin") ? Derivia::Math::NoiseBasis::Perlin : ((basisStr == "value") ? Derivia::Math::NoiseBasis::Value : Derivia::Math::NoiseBasis::Simplex);
      const double freq = GetDoubleParam(n, def, "freq", 0.006);
      const double amp = GetDoubleParam(n, def, "amp", 36.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 43) * 14951LL));
      for (int iz = 0; iz < stride; ++iz)
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          const double b = Derivia::Math::Billow2D((x0 + ix * step) * freqEff, (z0 + iz * step) * freqEff, ns, fp);
          out.data[idx] = std::pow(std::clamp(b, 0.0, 1.0), sharp) * ampEff;
        }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "NoiseWorley2D")
    {
      auto vOut = makeScalar(0.0);
      auto eOut = makeScalar(0.0);
      auto cOut = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      const double freq = GetDoubleParam(n, def, "freq", 0.005);
      const double jitter = std::clamp(GetDoubleParam(n, def, "jitter", 0.92), 0.0, 1.0);
      const std::string mStr = GetStringParam(n, def, "metric", "euclidean");
      const auto metric =
        (mStr == "manhattan") ? Derivia::Math::WorleyMetric::Manhattan : ((mStr == "chebyshev") ? Derivia::Math::WorleyMetric::Chebyshev : Derivia::Math::WorleyMetric::Euclidean);
      const std::string outMode = GetStringParam(n, def, "output_mode", "f2_minus_f1");
      const double smooth = std::clamp(GetDoubleParam(n, def, "smoothness", 0.0), 0.0, 1.0);
      const int octs = std::clamp(GetIntParam(n, def, "octaves", 2), 1, 6);
      const double lac = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      const double gain = std::clamp(GetDoubleParam(n, def, "gain", 0.45), 0.1, 0.9);
      const double amp = GetDoubleParam(n, def, "amp", 32.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 53) * 18313LL));
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          double fEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          double sum = 0.0, norm = 0.0, aW = 1.0;
          double edge0 = 0.0, cell0 = 0.0;
          for (int o = 0; o < octs; ++o)
          {
            const auto ws = Derivia::Math::Worley2DMetric(wx * fEff, wz * fEff, ns ^ static_cast<std::uint64_t>(o) * 0x9E3779B97F4A7C15ULL, jitter, metric, smooth);
            if (o == 0)
            {
              edge0 = 1.0 - Smoothstep(0.0, 0.25, ws.edge);
              cell0 = Derivia::Math::Hash01(ws.cellId);
            }
            double val = ws.edge;
            if (outMode == "f1")
              val = ws.f1;
            else if (outMode == "f2")
              val = ws.f2;
            else if (outMode == "f1_plus_f2")
              val = 0.5 * (ws.f1 + ws.f2);
            else if (outMode == "cell_id")
              val = Derivia::Math::Hash01(ws.cellId);
            sum += aW * val;
            norm += aW;
            aW *= gain;
            fEff *= lac;
          }
          vOut.data[idx] = (norm > 1e-9 ? sum / norm : 0.0) * ampEff;
          eOut.data[idx] = edge0;
          cOut.data[idx] = cell0;
        }
      }
      es.scalars[nid + ":value"] = std::move(vOut);
      es.scalars[nid + ":edge_mask"] = std::move(eOut);
      es.scalars[nid + ":cell_id"] = std::move(cOut);
    }
    else if (n.type == "NoiseCurl2D")
    {
      auto vxOut = makeScalar(0.0);
      auto vzOut = makeScalar(0.0);
      auto magOut = makeScalar(0.0);
      auto psiOut = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 3), 1, 8);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.gain = std::clamp(GetDoubleParam(n, def, "gain", 0.5), 0.1, 0.9);
      const double freq = GetDoubleParam(n, def, "freq", 0.004);
      const double amp = GetDoubleParam(n, def, "amp", 1.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 59) * 19417LL));
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          const auto c = Derivia::Math::CurlFbm2D(wx * freqEff, wz * freqEff, ns, fp);
          vxOut.data[idx] = c.vx * ampEff;
          vzOut.data[idx] = c.vy * ampEff;
          magOut.data[idx] = std::hypot(c.vx, c.vy) * ampEff;
          psiOut.data[idx] = c.streamfunction * ampEff;
        }
      }
      es.scalars[nid + ":vx"] = std::move(vxOut);
      es.scalars[nid + ":vz"] = std::move(vzOut);
      es.scalars[nid + ":magnitude"] = std::move(magOut);
      es.scalars[nid + ":streamfunction"] = std::move(psiOut);
    }
    else if (n.type == "NoiseGabor2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      const double freq = GetDoubleParam(n, def, "freq", 0.004);
      const double bw = std::clamp(GetDoubleParam(n, def, "bandwidth", 0.45), 0.08, 2.5);
      const double angDeg = GetDoubleParam(n, def, "angle_deg", 30.0);
      const int imp = std::clamp(GetIntParam(n, def, "impulses", 8), 1, 16);
      const double iso = std::clamp(GetDoubleParam(n, def, "isotropy", 0.12), 0.0, 1.0);
      const auto alignMode = Geomorph::ParseAlignMode(GetStringParam(n, def, "align_mode", "strike"));
      const double amp = GetDoubleParam(n, def, "amp", 34.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 61) * 20411LL));
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.25);
          double ax = std::cos(angDeg * (std::numbers::pi / 180.0));
          double az = std::sin(angDeg * (std::numbers::pi / 180.0));
          if (alignMode != Geomorph::AlignMode::None)
          {
            const auto lf = MakeLocalFrame(es.macroGrid[idx], wx, wz, &axisCache);
            Geomorph::ResolveAxis(lf, alignMode, angDeg, ax, az);
          }
          const double effAng = std::atan2(az, ax);
          out.data[idx] = Derivia::Math::Gabor2D(wx, wz, ns, freqEff, bw, effAng, imp, iso) * ampEff;
        }
      }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "NoiseSwiss2D")
    {
      auto vOut = makeScalar(0.0);
      auto sfOut = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 5), 1, 10);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.gain = std::clamp(GetDoubleParam(n, def, "gain", 0.52), 0.1, 0.9);
      const double freq = GetDoubleParam(n, def, "freq", 0.004);
      const double warpStr = std::clamp(GetDoubleParam(n, def, "warp_strength", 0.18), 0.0, 2.0);
      const double slopeDamp = std::clamp(GetDoubleParam(n, def, "slope_damp", 1.1), 0.0, 4.0);
      const double amp = GetDoubleParam(n, def, "amp", 56.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 67) * 21491LL));
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          const auto sw = Derivia::Math::Swiss2D(wx * freqEff, wz * freqEff, ns, fp, warpStr, slopeDamp);
          vOut.data[idx] = sw.value * ampEff;
          sfOut.data[idx] = sw.slopeFactor;
        }
      }
      es.scalars[nid + ":value"] = std::move(vOut);
      es.scalars[nid + ":slope_factor"] = std::move(sfOut);
    }
    else if (n.type == "NoiseMultifractal2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 5), 1, 10);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.ridgePower = std::clamp(GetDoubleParam(n, def, "ridge_power", 1.8), 0.5, 4.0);
      const std::string basisStr = GetStringParam(n, def, "basis", "simplex");
      fp.basis = (basisStr == "perlin") ? Derivia::Math::NoiseBasis::Perlin : ((basisStr == "value") ? Derivia::Math::NoiseBasis::Value : Derivia::Math::NoiseBasis::Simplex);
      const std::string mStr = GetStringParam(n, def, "mode", "hybrid");
      const auto mode = (mStr == "hetero") ? Derivia::Math::MultifractalMode::HeteroTerrain
                                           : ((mStr == "ridged_hybrid") ? Derivia::Math::MultifractalMode::RidgedHybrid : Derivia::Math::MultifractalMode::Hybrid);
      const double freq = GetDoubleParam(n, def, "freq", 0.0035);
      const double hExp = std::clamp(GetDoubleParam(n, def, "h_exp", 0.72), 0.1, 2.0);
      const double offset = std::clamp(GetDoubleParam(n, def, "offset", 0.75), 0.1, 2.5);
      const double amp = GetDoubleParam(n, def, "amp", 72.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 71) * 22483LL));
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0001, 0.5);
          out.data[idx] = Derivia::Math::Multifractal2D(wx * freqEff, wz * freqEff, ns, fp, mode, hExp, offset) * ampEff;
        }
      }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "StreamPowerPDE2D")
    {
      const auto* hIn = getScalarIn(nid, "height");
      const auto* uMod = getScalarIn(nid, "uplift_mod");
      const auto* kMod = getScalarIn(nid, "erodibility_mod");
      std::vector<double> initH(totalVerts, 0.0);
      for (int i = 0; i < totalVerts; ++i)
        initH[i] = hIn ? hIn->data[i] : es.macroGrid[i].playableY;
      Solvers::StreamPowerParams sp{};
      sp.iterations = GetIntParam(n, def, "iterations", 24);
      sp.dt = GetDoubleParam(n, def, "dt", 0.35);
      sp.upliftRate = GetDoubleParam(n, def, "uplift_rate", 0.35);
      sp.erodibilityK = GetDoubleParam(n, def, "erodibility_k", 0.045);
      sp.areaExpM = GetDoubleParam(n, def, "area_exp_m", 0.5);
      sp.slopeExpN = GetDoubleParam(n, def, "slope_exp_n", 1.0);
      sp.diffusionD = GetDoubleParam(n, def, "diffusion_d", 0.08);
      sp.seaLevelM = GetDoubleParam(n, def, "sea_level_m", 0.0);
      sp.pinBoundary = GetBoolParam(n, def, "pin_boundary", true);
      const auto r = Solvers::SolveStreamPowerPDE(initH, stride, step, sp, uMod ? &uMod->data : nullptr, kMod ? &kMod->data : nullptr);
      auto hG = makeScalar(), daG = makeScalar(), erG = makeScalar(), rgG = makeScalar(), soG = makeScalar();
      hG.data = r.height;
      daG.data = r.drainageArea;
      erG.data = r.erosionMask;
      rgG.data = r.ridgeMask;
      soG.data = r.streamOrder;
      es.scalars[nid + ":height"] = std::move(hG);
      es.scalars[nid + ":drainage_area"] = std::move(daG);
      es.scalars[nid + ":erosion_mask"] = std::move(erG);
      es.scalars[nid + ":ridge_mask"] = std::move(rgG);
      es.scalars[nid + ":stream_order"] = std::move(soG);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "NonlinearDiffusionPDE2D")
    {
      const auto* hIn = getScalarIn(nid, "height");
      const auto* dMod = getScalarIn(nid, "diff_mod");
      std::vector<double> initH(totalVerts, 0.0);
      for (int i = 0; i < totalVerts; ++i)
        initH[i] = hIn ? hIn->data[i] : es.macroGrid[i].playableY;
      Solvers::NonlinearDiffusionParams dp{};
      dp.mode = Solvers::ParseDiffusionMode(GetStringParam(n, def, "mode", "roering"));
      dp.iterations = GetIntParam(n, def, "iterations", 20);
      dp.dt = GetDoubleParam(n, def, "dt", 0.25);
      dp.diffusivity = GetDoubleParam(n, def, "diffusivity", 1.0);
      dp.criticalSlopeDeg = GetDoubleParam(n, def, "critical_slope_deg", 32.0);
      dp.anisotropy = GetDoubleParam(n, def, "anisotropy", 0.65);
      dp.strikeDeg = GetDoubleParam(n, def, "strike_deg", 30.0);
      dp.pinBoundary = GetBoolParam(n, def, "pin_boundary", true);
      const auto r = Solvers::SolveNonlinearDiffusionPDE(initH, stride, step, dp, dMod ? &dMod->data : nullptr);
      auto hG = makeScalar(), flG = makeScalar(), cvG = makeScalar();
      hG.data = r.height;
      flG.data = r.fluxMag;
      cvG.data = r.curvature;
      es.scalars[nid + ":height"] = std::move(hG);
      es.scalars[nid + ":flux_mag"] = std::move(flG);
      es.scalars[nid + ":curvature"] = std::move(cvG);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "ShallowWaterPDE2D")
    {
      const auto* hIn = getScalarIn(nid, "height");
      const auto* rMod = getScalarIn(nid, "rain_mod");
      std::vector<double> initH(totalVerts, 0.0);
      for (int i = 0; i < totalVerts; ++i)
        initH[i] = hIn ? hIn->data[i] : es.macroGrid[i].playableY;
      Solvers::ShallowWaterParams wp{};
      wp.iterations = GetIntParam(n, def, "iterations", 32);
      wp.dt = GetDoubleParam(n, def, "dt", 0.12);
      wp.rainRate = GetDoubleParam(n, def, "rain_rate", 0.025);
      wp.evapRate = GetDoubleParam(n, def, "evap_rate", 0.03);
      wp.sedimentCapacity = GetDoubleParam(n, def, "sediment_capacity", 1.8);
      wp.dissolveRate = GetDoubleParam(n, def, "dissolve_rate", 0.28);
      wp.depositRate = GetDoubleParam(n, def, "deposit_rate", 0.24);
      wp.gravity = GetDoubleParam(n, def, "gravity", 9.81);
      wp.pinBoundary = GetBoolParam(n, def, "pin_boundary", true);
      const auto r = Solvers::SolveShallowWaterPDE(initH, stride, step, wp, rMod ? &rMod->data : nullptr);
      auto hG = makeScalar(), wdG = makeScalar(), fsG = makeScalar(), sdG = makeScalar(), edG = makeScalar();
      hG.data = r.height;
      wdG.data = r.waterDepth;
      fsG.data = r.flowSpeed;
      sdG.data = r.sedimentDeposit;
      edG.data = r.erosionDepth;
      es.scalars[nid + ":height"] = std::move(hG);
      es.scalars[nid + ":water_depth"] = std::move(wdG);
      es.scalars[nid + ":flow_speed"] = std::move(fsG);
      es.scalars[nid + ":sediment_deposit"] = std::move(sdG);
      es.scalars[nid + ":erosion_depth"] = std::move(edG);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "ReactionDiffusionPDE2D")
    {
      const auto* fMod = getScalarIn(nid, "feed_mod");
      Solvers::ReactionDiffusionParams rp{};
      rp.iterations = GetIntParam(n, def, "iterations", 60);
      rp.dt = GetDoubleParam(n, def, "dt", 1.0);
      rp.feedF = GetDoubleParam(n, def, "feed_f", 0.037);
      rp.killK = GetDoubleParam(n, def, "kill_k", 0.06);
      rp.diffU = GetDoubleParam(n, def, "diff_u", 0.16);
      rp.diffV = GetDoubleParam(n, def, "diff_v", 0.08);
      rp.ampM = GetDoubleParam(n, def, "amp_m", 18.0);
      rp.seedFreq = GetDoubleParam(n, def, "seed_freq", 0.012);
      rp.seed = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 89) * 23497LL));
      const auto r = Solvers::SolveReactionDiffusionPDE(stride, x0, z0, step, rp, fMod ? &fMod->data : nullptr);
      auto dG = makeScalar(), uG = makeScalar(), vG = makeScalar();
      dG.data = r.heightDelta;
      uG.data = r.fieldU;
      vG.data = r.fieldV;
      es.scalars[nid + ":height_delta"] = std::move(dG);
      es.scalars[nid + ":field_u"] = std::move(uG);
      es.scalars[nid + ":field_v"] = std::move(vG);
    }
    else if (n.type == "DrainageGraph2D")
    {
      const auto* hIn = getScalarIn(nid, "height");
      std::vector<double> initH(totalVerts, 0.0);
      for (int i = 0; i < totalVerts; ++i)
        initH[i] = hIn ? hIn->data[i] : es.macroGrid[i].playableY;
      Solvers::DrainageGraphParams dg{};
      dg.carveDepthM = GetDoubleParam(n, def, "carve_depth_m", 14.0);
      dg.carveWidthExp = GetDoubleParam(n, def, "carve_width_exp", 0.45);
      dg.minOrder = GetIntParam(n, def, "min_order", 2);
      dg.valleySpreadM = GetDoubleParam(n, def, "valley_spread_m", 120.0);
      dg.fillDepressions = GetBoolParam(n, def, "fill_depressions", true);
      dg.lakeThresholdM = GetDoubleParam(n, def, "lake_threshold_m", 0.6);
      dg.seaLevelM = GetDoubleParam(n, def, "sea_level_m", 0.0);
      const auto r = Solvers::SolveDrainageGraph(initH, stride, x0, z0, step, dg);
      auto hG = makeScalar(), soG = makeScalar(), daG = makeScalar(), rmG = makeScalar(), lmG = makeScalar(), wsG = makeScalar(), drG = makeScalar();
      hG.data = r.height;
      soG.data = r.strahlerOrder;
      daG.data = r.drainageArea;
      rmG.data = r.riverMask;
      lmG.data = r.lakeMask;
      wsG.data = r.watershedId;
      drG.data = r.distToRiver;
      es.scalars[nid + ":height"] = std::move(hG);
      es.scalars[nid + ":strahler_order"] = std::move(soG);
      es.scalars[nid + ":drainage_area"] = std::move(daG);
      es.scalars[nid + ":river_mask"] = std::move(rmG);
      es.scalars[nid + ":lake_mask"] = std::move(lmG);
      es.scalars[nid + ":watershed_id"] = std::move(wsG);
      es.scalars[nid + ":dist_to_river"] = std::move(drG);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "RidgeSkeletonGraph2D")
    {
      const auto* aMod = getScalarIn(nid, "amp_mod");
      Solvers::RidgeSkeletonParams rs{};
      rs.nodeSpacingM = GetDoubleParam(n, def, "node_spacing_m", 480.0);
      rs.branchFactor = GetDoubleParam(n, def, "branch_factor", 0.72);
      rs.loopRatio = GetDoubleParam(n, def, "loop_ratio", 0.18);
      rs.trunkHeightM = GetDoubleParam(n, def, "trunk_height_m", 140.0);
      rs.taperExp = GetDoubleParam(n, def, "taper_exp", 0.85);
      rs.ridgeWidthM = GetDoubleParam(n, def, "ridge_width_m", 220.0);
      rs.profileSharpness = GetDoubleParam(n, def, "profile_sharpness", 1.45);
      rs.warpM = GetDoubleParam(n, def, "warp_m", 95.0);
      rs.strikeDeg = GetDoubleParam(n, def, "strike_deg", 30.0);
      rs.anisotropy = GetDoubleParam(n, def, "anisotropy", 0.45);
      rs.seed = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 97) * 24509LL));
      const auto r = Solvers::SolveRidgeSkeletonGraph(stride, x0, z0, step, rs, aMod ? &aMod->data : nullptr);
      auto hG = makeScalar(), rmG = makeScalar(), ofG = makeScalar(), nmG = makeScalar(), drG = makeScalar();
      hG.data = r.height;
      rmG.data = r.ridgeMask;
      ofG.data = r.orderField;
      nmG.data = r.nodeMask;
      drG.data = r.distToRidge;
      es.scalars[nid + ":height"] = std::move(hG);
      es.scalars[nid + ":ridge_mask"] = std::move(rmG);
      es.scalars[nid + ":order_field"] = std::move(ofG);
      es.scalars[nid + ":node_mask"] = std::move(nmG);
      es.scalars[nid + ":dist_to_ridge"] = std::move(drG);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "GeodesicPathGraph2D")
    {
      const auto* hIn = getScalarIn(nid, "height");
      std::vector<double> initH(totalVerts, 0.0);
      for (int i = 0; i < totalVerts; ++i)
        initH[i] = hIn ? hIn->data[i] : es.macroGrid[i].playableY;
      Solvers::GeodesicPathParams gp{};
      gp.pathCount = GetIntParam(n, def, "path_count", 4);
      gp.costSlopeWeight = GetDoubleParam(n, def, "cost_slope_weight", 3.2);
      gp.costNoiseWeight = GetDoubleParam(n, def, "cost_noise_weight", 1.6);
      gp.carveDepthM = GetDoubleParam(n, def, "carve_depth_m", 24.0);
      gp.channelWidthM = GetDoubleParam(n, def, "channel_width_m", 65.0);
      gp.meanderFreq = GetDoubleParam(n, def, "meander_freq", 0.0025);
      gp.seed = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 101) * 25523LL));
      const auto r = Solvers::SolveGeodesicPathGraph(initH, stride, x0, z0, step, gp);
      auto hG = makeScalar(), pmG = makeScalar(), cfG = makeScalar(), dpG = makeScalar();
      hG.data = r.height;
      pmG.data = r.pathMask;
      cfG.data = r.costField;
      dpG.data = r.distToPath;
      es.scalars[nid + ":height"] = std::move(hG);
      es.scalars[nid + ":path_mask"] = std::move(pmG);
      es.scalars[nid + ":cost_field"] = std::move(cfG);
      es.scalars[nid + ":dist_to_path"] = std::move(dpG);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "DomainWarp2D")
    {
      auto out = makeScalar(0.0);
      const auto* fIn = getScalarIn(nid, "field");
      const auto* warpMod = getScalarIn(nid, "warp_mod");
      const double wf = GetDoubleParam(n, def, "warp_freq", 0.005);
      const double wa = GetDoubleParam(n, def, "warp_amp", 22.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 73) * 131071LL));
      Derivia::Math::FractalParameters fp{};
      fp.octaves = 2;
      if (fIn)
      {
        for (int iz = 0; iz < stride; ++iz)
        {
          const double wz = z0 + iz * step;
          for (int ix = 0; ix < stride; ++ix)
          {
            const int idx = iz * stride + ix;
            const double wx = x0 + ix * step;
            const double waEff = wa * (warpMod ? warpMod->data[idx] : 1.0);
            const double dx = Derivia::Math::Fbm2D(wx * wf + 11.3, wz * wf - 5.7, ns, fp) * waEff / step;
            const double dz = Derivia::Math::Fbm2D(wx * wf - 17.9, wz * wf + 8.1, ns ^ 0xA5A5ULL, fp) * waEff / step;
            out.data[idx] = fIn->SampleBilinear(ix + dx, iz + dz);
          }
        }
      }
      es.scalars[nid + ":field"] = std::move(out);
    }
    else if (n.type == "Terrace")
    {
      auto out = makeScalar(0.0);
      const auto* fIn = getScalarIn(nid, "field");
      const auto* strMod = getScalarIn(nid, "strength_mod");
      const double stM = std::max(1.0, GetDoubleParam(n, def, "step_m", 12.0));
      const double str = std::clamp(GetDoubleParam(n, def, "strength", 0.45), 0.0, 1.0);
      const double sharpness = std::clamp(GetDoubleParam(n, def, "sharpness", 0.44), 0.1, 0.95);
      const double jitterM = std::clamp(GetDoubleParam(n, def, "jitter_m", 0.0), 0.0, 25.0);
      const double hw = 0.5 * (1.0 - sharpness);
      const std::uint64_t jSeed = HashU64(seed ^ 0x5EED7E11ULL);
      Derivia::Math::FractalParameters jFp{};
      jFp.octaves = 2;
      jFp.frequency = 1.0;
      if (fIn)
      {
        for (int iz = 0; iz < stride; ++iz)
        {
          const double wz = z0 + iz * step;
          for (int ix = 0; ix < stride; ++ix)
          {
            const int idx = iz * stride + ix;
            const double wx = x0 + ix * step;
            const double strEff = std::clamp(str * (strMod ? strMod->data[idx] : 1.0), 0.0, 1.0);
            const double h = fIn->data[idx];
            const double j = (jitterM > 1e-4) ? (Derivia::Math::Fbm2D(wx * 0.0022, wz * 0.0022, jSeed, jFp) * jitterM) : 0.0;
            const double hEff = h + j;
            const double q = std::floor(hEff / stM) * stM;
            const double f = (hEff - q) / stM;
            const double sm = Smoothstep(0.5 - hw, 0.5 + hw, f);
            const double stepped = q + sm * stM - j;
            out.data[idx] = h * (1.0 - strEff) + stepped * strEff;
          }
        }
      }
      es.scalars[nid + ":field"] = std::move(out);
    }
    else if (n.type == "MathCombine")
    {
      auto out = makeScalar(0.0);
      const auto* a = getScalarIn(nid, "a");
      const auto* b = getScalarIn(nid, "b");
      const std::string op = GetStringParam(n, def, "op", "add");
      const double w = GetDoubleParam(n, def, "weight", 1.0);
      const double bias = GetDoubleParam(n, def, "bias", 0.0);
      for (int i = 0; i < totalVerts; ++i)
      {
        const double va = a ? a->data[i] : 0.0;
        const double vb = b ? b->data[i] : 0.0;
        double r = va;
        if (op == "add")
          r = va + vb * w;
        else if (op == "sub")
          r = va - vb * w;
        else if (op == "mul")
          r = va * (b ? vb : 1.0) * w;
        else if (op == "min")
          r = std::min(va, vb);
        else if (op == "max")
          r = std::max(va, vb);
        else if (op == "lerp")
          r = va + (vb - va) * std::clamp(w, 0.0, 1.0);
        out.data[i] = r + bias;
      }
      es.scalars[nid + ":out"] = std::move(out);
    }
    else if (n.type == "CustomExpr")
    {
      auto out = makeScalar(0.0);
      const auto* a = getScalarIn(nid, "a");
      const auto* b = getScalarIn(nid, "b");
      const auto* c = getScalarIn(nid, "c");
      const auto* d = getScalarIn(nid, "d");
      const double p1 = GetDoubleParam(n, def, "p1", 1.0);
      const double p2 = GetDoubleParam(n, def, "p2", 0.0);
      const CompiledExpr* cePtr = nullptr;
      CompiledExpr localCe;
      std::string exprErr;
      if (precompiledExprs)
      {
        auto cit = precompiledExprs->find(nid);
        if (cit != precompiledExprs->end())
          cePtr = &cit->second;
      }
      if (!cePtr)
      {
        const std::string expr = GetStringParam(n, def, "expr", "a + b * p1");
        if (CompileExpr(expr, localCe, exprErr))
          cePtr = &localCe;
      }
      if (cePtr)
      {
        const CompiledExpr& ce = *cePtr;
        for (int iz = 0; iz < stride; ++iz)
        {
          const double wz = z0 + iz * step;
          for (int ix = 0; ix < stride; ++ix)
          {
            const int idx = iz * stride + ix;
            const double wx = x0 + ix * step;
            out.data[idx] = EvalExpr(ce, a ? a->data[idx] : 0.0, b ? b->data[idx] : 0.0, c ? c->data[idx] : 0.0, d ? d->data[idx] : 0.0, p1, p2, wx, wz);
          }
        }
      }
      else
      {
        es.warnings.push_back("CustomExpr '" + nid + "' compile failed: " + exprErr);
      }
      es.scalars[nid + ":out"] = std::move(out);
    }
    else if (n.type == "ResponseCurve")
    {
      auto out = makeScalar(0.0);
      const auto* fIn = getScalarIn(nid, "field");
      const std::string mode = GetStringParam(n, def, "mode", "bell");
      const double mn = GetDoubleParam(n, def, "min_val", 0.0);
      const double ol = GetDoubleParam(n, def, "opt_low", 0.25);
      const double oh = GetDoubleParam(n, def, "opt_high", 0.75);
      const double mx = GetDoubleParam(n, def, "max_val", 1.0);
      if (fIn)
      {
        for (int i = 0; i < totalVerts; ++i)
          out.data[i] = EvalResponseCurve(fIn->data[i], mode, mn, ol, oh, mx);
      }
      es.scalars[nid + ":fitness"] = std::move(out);
    }
    else if (n.type == "ValleyCarve")
    {
      auto out = makeScalar(0.0);
      const auto* hIn = getScalarIn(nid, "height");
      const auto* rIn = getScalarIn(nid, "river_mask");
      const auto* depthMod = getScalarIn(nid, "depth_mod");
      const double depth = GetDoubleParam(n, def, "depth_m", 9.0);
      const double flatStr = std::clamp(GetDoubleParam(n, def, "flat_bed_strength", 0.85), 0.0, 1.0);
      const double leveeH = std::clamp(GetDoubleParam(n, def, "levee_height_m", 0.0), 0.0, 12.0);
      const double fpFlat = std::clamp(GetDoubleParam(n, def, "floodplain_flatness", 0.0), 0.0, 1.0);
      for (int i = 0; i < totalVerts; ++i)
      {
        double h = hIn ? hIn->data[i] : es.macroGrid[i].playableY;
        const double rm = rIn ? std::clamp(rIn->data[i], 0.0, 1.0) : es.macroGrid[i].riverMask;
        const double depthEff = std::max(0.0, depth * (depthMod ? depthMod->data[i] : 1.0));
        if ((leveeH > 1e-4 || fpFlat > 1e-4) && rm > 0.02)
        {
          if (fpFlat > 1e-4)
          {
            const double fpT = Smoothstep(0.02, 0.28, rm) * (1.0 - Smoothstep(0.42, 0.72, rm));
            const double fpTarget = std::min(h, es.macroGrid[i].riverWaterY * activeMacroGain) + leveeH * 0.5;
            h = h * (1.0 - fpT * fpFlat * 0.65) + fpTarget * (fpT * fpFlat * 0.65);
          }
          if (leveeH > 1e-4)
          {
            const double levT = Smoothstep(0.06, 0.24, rm) * (1.0 - Smoothstep(0.24, 0.52, rm));
            h += levT * leveeH;
          }
        }
        if (rm > 0.04)
        {
          const double refWaterY = std::min(h, es.macroGrid[i].riverWaterY * activeMacroGain);
          const double targetBed = std::max(0.5, refWaterY - depthEff * 0.5);
          const double tBank = Smoothstep(0.04, 0.72, rm);
          h = h * (1.0 - tBank * flatStr) + targetBed * (tBank * flatStr);
        }
        out.data[i] = h;
      }
      es.scalars[nid + ":height"] = std::move(out);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "MeanderBelt2D")
    {
      auto chOut = makeScalar(0.0);
      auto lvOut = makeScalar(0.0);
      auto fpOut = makeScalar(0.0);
      auto oxOut = makeScalar(0.0);
      auto pbOut = makeScalar(0.0);
      const auto* wModIn = getScalarIn(nid, "width_mod");
      const double beltFreq = std::clamp(GetDoubleParam(n, def, "belt_freq", 0.0018), 0.0003, 0.02);
      const double warpAmp = std::clamp(GetDoubleParam(n, def, "warp_amp", 68.0), 0.0, 240.0);
      const double chW0 = std::clamp(GetDoubleParam(n, def, "channel_width_m", 22.0), 4.0, 120.0);
      const double lvW0 = std::clamp(GetDoubleParam(n, def, "levee_width_m", 38.0), 6.0, 180.0);
      const double fpW0 = std::clamp(GetDoubleParam(n, def, "floodplain_width_m", 165.0), 20.0, 600.0);
      const double oxStr = std::clamp(GetDoubleParam(n, def, "oxbow_strength", 0.65), 0.0, 1.0);
      const double asym = std::clamp(GetDoubleParam(n, def, "asymmetry", 0.65), 0.0, 1.0);
      const bool alignRiv = GetBoolParam(n, def, "align_to_river", true);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 89) * 19937LL));
      Derivia::Math::FractalParameters fp2{};
      fp2.octaves = 2;
      fp2.frequency = 1.0;
      const double warpFreq = beltFreq * 1.15;
      const double oxFreq = beltFreq * 2.15;
      const double patchFreq = beltFreq * 1.85;
      constexpr double kGradH = 2.5;

      auto evalWarpedBelt = [&](double wx, double wz, double freq, std::uint64_t sBase) -> double
      {
        const double dx = Derivia::Math::Fbm2D(wx * warpFreq + 13.7, wz * warpFreq - 9.1, sBase ^ 0x51A1ULL, fp2) * warpAmp;
        const double dz = Derivia::Math::Fbm2D(wx * warpFreq - 21.3, wz * warpFreq + 17.9, sBase ^ 0xB3C7ULL, fp2) * warpAmp;
        return Derivia::Math::Fbm2D((wx + dx) * freq, (wz + dz) * freq, sBase, fp2);
      };

      const std::uint64_t oxSeed = HashU64(ns ^ 0x0B0B1234ULL);
      const std::uint64_t patchSeed = HashU64(ns ^ 0x99F147A3ULL);
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const auto& ms = es.macroGrid[idx];
          const bool hasMacroRiv = alignRiv && (std::abs(ms.riverSignedDistM) < 1400.0);
          const double qScale = (hasMacroRiv && ms.riverDischargeM3S > 10.0) ? std::clamp(0.72 + 0.14 * std::log10(std::max(10.0, ms.riverDischargeM3S)), 0.78, 1.75) : 1.0;
          const double wMod = (wModIn ? std::clamp(wModIn->data[idx], 0.35, 2.5) : 1.0) * qScale;
          const double cw = chW0 * wMod;
          const double lw = lvW0 * wMod;
          const double fpw = fpW0 * wMod;

          double p0 = 0.0, pPx = 0.0, pMx = 0.0, pPz = 0.0, pMz = 0.0;
          double minGrad = 1.55 * beltFreq;
          if (hasMacroRiv)
          {
            const double nx = -ms.riverFlowZ;
            const double nz = ms.riverFlowX;
            const double swingAmp = std::max(38.0, warpAmp * 1.15);
            auto evalMacroPhi = [&](double ox, double oz) -> double
            {
              const double sLoc = ms.riverSignedDistM + ox * nx + oz * nz;
              return sLoc - swingAmp * evalWarpedBelt(wx + ox, wz + oz, beltFreq, ns);
            };
            p0 = evalMacroPhi(0.0, 0.0);
            pPx = evalMacroPhi(kGradH, 0.0);
            pMx = evalMacroPhi(-kGradH, 0.0);
            pPz = evalMacroPhi(0.0, kGradH);
            pMz = evalMacroPhi(0.0, -kGradH);
            minGrad = 0.35;
          }
          else
          {
            p0 = evalWarpedBelt(wx, wz, beltFreq, ns);
            pPx = evalWarpedBelt(wx + kGradH, wz, beltFreq, ns);
            pMx = evalWarpedBelt(wx - kGradH, wz, beltFreq, ns);
            pPz = evalWarpedBelt(wx, wz + kGradH, beltFreq, ns);
            pMz = evalWarpedBelt(wx, wz - kGradH, beltFreq, ns);
          }

          const double dfdx = (pPx - pMx) / (2.0 * kGradH);
          const double dfdz = (pPz - pMz) / (2.0 * kGradH);
          const double gradMag = std::max(std::hypot(dfdx, dfdz), minGrad);
          const double sM = p0 / gradMag;
          const double dM = std::abs(sM);
          const double lapPhi = (pPx + pMx + pPz + pMz - 4.0 * p0) / (kGradH * kGradH);
          const double kappa = lapPhi / gradMag;
          // Sign-invariant bend side: >0 = outer concave cut-bank, <0 = inner convex point-bar.
          const double bendSide = std::clamp(sM * kappa * 5.2, -1.0, 1.0) * asym;
          const double cutT = std::max(0.0, bendSide);
          const double barT = std::max(0.0, -bendSide);

          const double innerEdge = cw * (0.55 + 0.18 * cutT - 0.20 * barT);
          const double outerEdge = cw * (1.00 - 0.14 * cutT + 0.72 * barT);
          const double chM = 1.0 - Smoothstep(innerEdge, outerEdge, dM);
          const double lvPeak = outerEdge + 0.14 * cw;
          const double lvRaw = Smoothstep(outerEdge * 0.76, lvPeak, dM) * (1.0 - Smoothstep(lvPeak, lvPeak + lw, dM));
          const double lvM = lvRaw * std::clamp(1.0 + 0.30 * cutT - 0.65 * barT, 0.15, 1.35);
          const double fpM = 1.0 - Smoothstep(0.55 * fpw, fpw, dM);
          const double pbM = barT * Smoothstep(0.28 * cw, 0.85 * cw, dM) * (1.0 - Smoothstep(0.95 * cw, outerEdge + 0.38 * lw, dM));

          double oxM = 0.0;
          if (oxStr > 1e-4 && fpM > 0.02 && chM < 0.98 && lvM < 0.98)
          {
            // Horseshoe / crescent oxbow lakes: jittered cellular loops adjacent to the active channel whose horns open back toward the river.
            const double cellSz = 260.0;
            const int gx0 = static_cast<int>(std::floor(wx / cellSz));
            const int gz0 = static_cast<int>(std::floor(wz / cellSz));
            auto hash01Cell = [&](int cxCell, int czCell, std::uint64_t salt) -> double
            {
              const std::uint64_t h = HashU64(oxSeed ^ salt ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cxCell)) * 73856093ULL)
                                              ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(czCell)) * 19349663ULL));
              return static_cast<double>(h & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
            };
            auto evalSignedChannelAt = [&](double qx, double qz, double& outUnx, double& outUnz) -> double
            {
              double qc = 0.0, qPx = 0.0, qMx = 0.0, qPz = 0.0, qMz = 0.0;
              if (hasMacroRiv)
              {
                const double nx = -ms.riverFlowZ;
                const double nz = ms.riverFlowX;
                const double swingAmp = std::max(38.0, warpAmp * 1.15);
                auto evalQ = [&](double ax, double az) -> double
                {
                  const double sLoc = ms.riverSignedDistM + (ax - wx) * nx + (az - wz) * nz;
                  return sLoc - swingAmp * evalWarpedBelt(ax, az, beltFreq, ns);
                };
                qc = evalQ(qx, qz);
                qPx = evalQ(qx + kGradH, qz);
                qMx = evalQ(qx - kGradH, qz);
                qPz = evalQ(qx, qz + kGradH);
                qMz = evalQ(qx, qz - kGradH);
              }
              else
              {
                qc = evalWarpedBelt(qx, qz, beltFreq, ns);
                qPx = evalWarpedBelt(qx + kGradH, qz, beltFreq, ns);
                qMx = evalWarpedBelt(qx - kGradH, qz, beltFreq, ns);
                qPz = evalWarpedBelt(qx, qz + kGradH, beltFreq, ns);
                qMz = evalWarpedBelt(qx, qz - kGradH, beltFreq, ns);
              }
              const double gx = (qPx - qMx) / (2.0 * kGradH);
              const double gz = (qPz - qMz) / (2.0 * kGradH);
              const double gm = std::max(std::hypot(gx, gz), minGrad);
              const double sgn = (qc >= 0.0) ? 1.0 : -1.0;
              outUnx = sgn * (gx / gm);
              outUnz = sgn * (gz / gm);
              return qc / gm;
            };

            for (int dzC = -1; dzC <= 1; ++dzC)
            {
              for (int dxC = -1; dxC <= 1; ++dxC)
              {
                const int cxi = gx0 + dxC;
                const int czi = gz0 + dzC;
                if (hash01Cell(cxi, czi, 0x11ULL) > 0.56 * oxStr)
                  continue;
                const double cxOx = (static_cast<double>(cxi) + 0.20 + 0.60 * hash01Cell(cxi, czi, 0x23ULL)) * cellSz;
                const double czOx = (static_cast<double>(czi) + 0.20 + 0.60 * hash01Cell(cxi, czi, 0x37ULL)) * cellSz;
                const double loopR = std::clamp(cw * (1.70 + 0.65 * hash01Cell(cxi, czi, 0x4BULL)), 30.0, 76.0);
                const double tubeHalfW = std::clamp(cw * (0.42 + 0.14 * hash01Cell(cxi, czi, 0x5DULL)), 7.5, 22.0);
                const double rx = wx - cxOx;
                const double rz = wz - czOx;
                const double r = std::hypot(rx, rz);
                if (r > loopR + tubeHalfW + 4.0 || r < std::max(2.0, loopR - tubeHalfW - 4.0))
                  continue;
                double unx = 1.0, unz = 0.0;
                const double sCenter = std::abs(evalSignedChannelAt(cxOx, czOx, unx, unz));
                if (sCenter < cw * 2.45 || sCenter > fpw * 0.82)
                  continue;
                const double dRing = std::abs(r - loopR);
                const double ringMask = 1.0 - Smoothstep(0.36 * tubeHalfW, tubeHalfW, dRing);
                if (ringMask <= 1e-4)
                  continue;
                const double cosAway = (rx * unx + rz * unz) / std::max(1.0, r);
                // ~205-degree crescent horseshoe facing away from the active channel with tapered horns pointing toward the river.
                const double hornMask = Smoothstep(-0.20, 0.36, cosAway);
                const double cand = ringMask * hornMask;
                if (cand > oxM)
                  oxM = cand;
              }
            }
            const double bankClear = Smoothstep(cw * 1.55, cw * 2.15, dM);
            oxM = std::clamp(oxM * bankClear * fpM * (1.0 - chM) * (1.0 - lvM) * oxStr, 0.0, 1.0);
          }

          chOut.data[idx] = std::clamp(chM, 0.0, 1.0);
          lvOut.data[idx] = std::clamp(lvM, 0.0, 1.0);
          fpOut.data[idx] = std::clamp(fpM, 0.0, 1.0);
          oxOut.data[idx] = oxM;
          pbOut.data[idx] = std::clamp(pbM, 0.0, 1.0);
        }
      }
      es.scalars[nid + ":channel_mask"] = std::move(chOut);
      es.scalars[nid + ":levee_mask"] = std::move(lvOut);
      es.scalars[nid + ":floodplain_mask"] = std::move(fpOut);
      es.scalars[nid + ":oxbow_mask"] = std::move(oxOut);
      es.scalars[nid + ":point_bar_mask"] = std::move(pbOut);
    }
    else if (n.type == "NoiseBillow2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      Derivia::Math::FractalParameters fp{};
      fp.octaves = std::clamp(GetIntParam(n, def, "octaves", 4), 1, 8);
      fp.frequency = 1.0;
      fp.lacunarity = std::clamp(GetDoubleParam(n, def, "lacunarity", 2.0), 1.1, 4.0);
      fp.gain = std::clamp(GetDoubleParam(n, def, "gain", 0.5), 0.1, 0.9);
      const double power = std::clamp(GetDoubleParam(n, def, "power", 1.8), 0.5, 4.0);
      const double freq = GetDoubleParam(n, def, "freq", 0.008);
      const double amp = GetDoubleParam(n, def, "amp", 28.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 53) * 16381LL));
      for (int iz = 0; iz < stride; ++iz)
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0002, 0.5);
          const double b = std::clamp(Derivia::Math::Billow2D((x0 + ix * step) * freqEff, (z0 + iz * step) * freqEff, ns, fp), 0.0, 1.0);
          out.data[idx] = std::pow(b, power) * ampEff;
        }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "NoiseVoronoi2D")
    {
      auto out = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* freqMod = getScalarIn(nid, "freq_mod");
      const double freq = GetDoubleParam(n, def, "freq", 0.012);
      const std::string mode = GetStringParam(n, def, "mode", "f1");
      const double jitter = std::clamp(GetDoubleParam(n, def, "jitter", 0.9), 0.0, 1.0);
      const double power = std::clamp(GetDoubleParam(n, def, "power", 1.0), 0.25, 4.0);
      const double amp = GetDoubleParam(n, def, "amp", 32.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 67) * 32749LL));
      for (int iz = 0; iz < stride; ++iz)
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double ampEff = amp * (ampMod ? ampMod->data[idx] : 1.0);
          const double freqEff = std::clamp(freq * (freqMod ? freqMod->data[idx] : 1.0), 0.0002, 0.5);
          const auto ws = Derivia::Math::Worley2D((x0 + ix * step) * freqEff, (z0 + iz * step) * freqEff, ns, jitter);
          double v = ws.f1;
          if (mode == "edge")
            v = ws.edge;
          else if (mode == "crater")
            v = std::clamp(1.0 - std::abs(ws.f1 - 0.55) / 0.55, 0.0, 1.0) - std::clamp(1.0 - ws.f1 / 0.42, 0.0, 1.0) * 0.75;
          v = (v >= 0.0) ? std::pow(v, power) : -std::pow(-v, power);
          out.data[idx] = v * ampEff;
        }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "DirectionalWave2D")
    {
      auto out = makeScalar(0.0);
      const auto* wIn = getScalarIn(nid, "warp");
      const double ang = GetDoubleParam(n, def, "angle_deg", 28.0) * (std::numbers::pi / 180.0);
      const double wl = std::max(8.0, GetDoubleParam(n, def, "wavelength_m", 75.0));
      const double asym = std::clamp(GetDoubleParam(n, def, "asymmetry", 0.28), 0.05, 0.95);
      const double wstr = GetDoubleParam(n, def, "warp_strength", 18.0);
      const double amp = GetDoubleParam(n, def, "amp", 16.0);
      const double ca = std::cos(ang), sa = std::sin(ang);
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const double wx = x0 + ix * step;
          const double wp = wIn ? wIn->data[iz * stride + ix] * wstr : 0.0;
          const double u = (wx * ca + wz * sa + wp) / wl;
          const double ph = u - std::floor(u);
          double tri = 0.0;
          if (ph < asym)
            tri = ph / asym;
          else
            tri = 1.0 - (ph - asym) / (1.0 - asym);
          const double wave = tri * 0.65 + (0.5 - 0.5 * std::cos(ph * 2.0 * std::numbers::pi)) * 0.35;
          out.data[iz * stride + ix] = wave * amp;
        }
      }
      es.scalars[nid + ":value"] = std::move(out);
    }
    else if (n.type == "ClampRemap")
    {
      auto out = makeScalar(0.0);
      const auto* fIn = getScalarIn(nid, "field");
      const double inMin = GetDoubleParam(n, def, "in_min", 0.0);
      const double inMax = GetDoubleParam(n, def, "in_max", 1.0);
      const double gamma = std::clamp(GetDoubleParam(n, def, "gamma", 1.0), 0.15, 6.0);
      const double outMin = GetDoubleParam(n, def, "out_min", 0.0);
      const double outMax = GetDoubleParam(n, def, "out_max", 50.0);
      const bool sm = GetBoolParam(n, def, "smooth", true);
      const double denom = (std::abs(inMax - inMin) < 1e-6) ? 1.0 : (inMax - inMin);
      if (fIn)
      {
        for (int i = 0; i < totalVerts; ++i)
        {
          double t = std::clamp((fIn->data[i] - inMin) / denom, 0.0, 1.0);
          if (sm)
            t = t * t * (3.0 - 2.0 * t);
          t = std::pow(t, gamma);
          out.data[i] = outMin + t * (outMax - outMin);
        }
      }
      es.scalars[nid + ":field"] = std::move(out);
    }
    else if (n.type == "MaskBlend")
    {
      auto out = makeScalar(0.0);
      const auto* a = getScalarIn(nid, "a");
      const auto* b = getScalarIn(nid, "b");
      const auto* m = getScalarIn(nid, "mask");
      const bool inv = GetBoolParam(n, def, "invert_mask", false);
      const double bias = GetDoubleParam(n, def, "bias", 0.0);
      const double gain = GetDoubleParam(n, def, "gain", 1.0);
      for (int i = 0; i < totalVerts; ++i)
      {
        const double va = a ? a->data[i] : 0.0;
        const double vb = b ? b->data[i] : 0.0;
        double t = m ? std::clamp(m->data[i] * gain + bias, 0.0, 1.0) : 0.5;
        if (inv)
          t = 1.0 - t;
        out.data[i] = va * (1.0 - t) + vb * t;
      }
      es.scalars[nid + ":out"] = std::move(out);
    }
    else if (n.type == "ThermalTalus2D")
    {
      auto outH = makeScalar(0.0);
      auto talusM = makeScalar(0.0);
      const auto* hIn = getScalarIn(nid, "height");
      const auto* strMod = getScalarIn(nid, "strength_mod");
      if (hIn)
        outH.data = hIn->data;
      else
        for (int i = 0; i < totalVerts; ++i)
          outH.data[i] = es.macroGrid[i].playableY;
      const int iters = std::clamp(GetIntParam(n, def, "iterations", 8), 1, 24);
      const double angRad = std::clamp(GetDoubleParam(n, def, "talus_angle_deg", 34.0), 18.0, 55.0) * (std::numbers::pi / 180.0);
      const double strength = std::clamp(GetDoubleParam(n, def, "strength", 0.5), 0.05, 1.0);
      const double tanA = std::tan(angRad);
      static constexpr int kDx[8] = { -1, 1, 0, 0, -1, 1, -1, 1 };
      static constexpr int kDz[8] = { 0, 0, -1, 1, -1, -1, 1, 1 };
      static constexpr double kDist[8] = { 1.0, 1.0, 1.0, 1.0, 1.41421356, 1.41421356, 1.41421356, 1.41421356 };
      std::vector<double> delta(totalVerts, 0.0);
      for (int it = 0; it < iters; ++it)
      {
        std::fill(delta.begin(), delta.end(), 0.0);
        for (int iz = 1; iz < stride - 1; ++iz)
        {
          for (int ix = 1; ix < stride - 1; ++ix)
          {
            const int idx = iz * stride + ix;
            const double hc = outH.data[idx];
            double dSum = 0.0, dMax = 0.0;
            double excess[8] = { 0.0 };
            for (int k = 0; k < 8; ++k)
            {
              const int nIdx = (iz + kDz[k]) * stride + (ix + kDx[k]);
              const double d = hc - outH.data[nIdx];
              const double maxDiff = tanA * step * kDist[k];
              if (d > maxDiff)
              {
                const double ex = d - maxDiff;
                excess[k] = ex;
                dSum += ex;
                if (ex > dMax)
                  dMax = ex;
              }
            }
            if (dSum > 1e-6)
            {
              const double locStr = std::clamp(strength * (strMod ? strMod->data[idx] : 1.0), 0.0, 1.0);
              const double move = 0.5 * locStr * dMax;
              delta[idx] -= move;
              for (int k = 0; k < 8; ++k)
              {
                if (excess[k] > 0.0)
                {
                  const int nIdx = (iz + kDz[k]) * stride + (ix + kDx[k]);
                  const double dep = move * (excess[k] / dSum);
                  delta[nIdx] += dep;
                  talusM.data[nIdx] += dep;
                }
              }
            }
          }
        }
        for (int i = 0; i < totalVerts; ++i)
          outH.data[i] += delta[i];
      }
      double maxTalus = 1e-5;
      for (double v : talusM.data)
        if (v > maxTalus)
          maxTalus = v;
      for (double& v : talusM.data)
        v = std::clamp(v / std::max(0.6, maxTalus * 0.75), 0.0, 1.0);
      es.scalars[nid + ":height"] = std::move(outH);
      es.scalars[nid + ":talus_mask"] = std::move(talusM);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "StreamErosion2D")
    {
      auto outH = makeScalar(0.0);
      auto flowM = makeScalar(0.0);
      const auto* hIn = getScalarIn(nid, "height");
      const auto* rIn = getScalarIn(nid, "rain_mask");
      if (hIn)
        outH.data = hIn->data;
      else
        for (int i = 0; i < totalVerts; ++i)
          outH.data[i] = es.macroGrid[i].playableY;
      const int iters = std::clamp(GetIntParam(n, def, "iterations", 5), 1, 12);
      const double erodeRate = std::clamp(GetDoubleParam(n, def, "erode_rate", 0.4), 0.0, 1.5);
      const double depositRate = std::clamp(GetDoubleParam(n, def, "deposit_rate", 0.25), 0.0, 1.0);
      const double minSlope = std::tan(std::clamp(GetDoubleParam(n, def, "min_slope_deg", 4.0), 1.0, 35.0) * (std::numbers::pi / 180.0));
      static constexpr int kDx[8] = { -1, 1, 0, 0, -1, 1, -1, 1 };
      static constexpr int kDz[8] = { 0, 0, -1, 1, -1, -1, 1, 1 };
      static constexpr double kDist[8] = { 1.0, 1.0, 1.0, 1.0, 1.41421356, 1.41421356, 1.41421356, 1.41421356 };
      std::vector<int> order(totalVerts);
      std::iota(order.begin(), order.end(), 0);
      std::vector<double> flow(totalVerts, 1.0);
      std::vector<double> delta(totalVerts, 0.0);
      for (int it = 0; it < iters; ++it)
      {
        std::sort(order.begin(), order.end(), [&](int a, int b) { return outH.data[a] > outH.data[b]; });
        for (int i = 0; i < totalVerts; ++i)
          flow[i] = rIn ? std::max(0.1, rIn->data[i]) : 1.0;
        std::fill(delta.begin(), delta.end(), 0.0);
        for (int idx : order)
        {
          const int ix = idx % stride;
          const int iz = idx / stride;
          if (ix <= 0 || ix >= stride - 1 || iz <= 0 || iz >= stride - 1)
            continue;
          const double hc = outH.data[idx];
          int bestN = -1;
          double bestSlope = 0.0;
          for (int k = 0; k < 8; ++k)
          {
            const int nIdx = (iz + kDz[k]) * stride + (ix + kDx[k]);
            const double sl = (hc - outH.data[nIdx]) / (step * kDist[k]);
            if (sl > bestSlope)
            {
              bestSlope = sl;
              bestN = nIdx;
            }
          }
          if (bestN >= 0)
          {
            const double f = flow[idx];
            flow[bestN] += f;
            if (bestSlope > minSlope)
            {
              const double cut = std::min((hc - outH.data[bestN]) * 0.35, erodeRate * std::sqrt(f) * (bestSlope - minSlope) * 1.6);
              delta[idx] -= cut;
              delta[bestN] += cut * depositRate * 0.25;
            }
            else if (f > 2.5)
            {
              delta[bestN] += depositRate * 0.08 * std::sqrt(f);
            }
          }
        }
        for (int i = 0; i < totalVerts; ++i)
          outH.data[i] += delta[i];
      }
      double maxLogF = 1e-5;
      for (int i = 0; i < totalVerts; ++i)
      {
        const double lf = std::log(1.0 + std::max(0.0, flow[i] - 1.0));
        flowM.data[i] = lf;
        if (lf > maxLogF)
          maxLogF = lf;
      }
      for (double& v : flowM.data)
        v = std::clamp(v / std::max(1.2, maxLogF), 0.0, 1.0);
      es.scalars[nid + ":height"] = std::move(outH);
      es.scalars[nid + ":flow_mask"] = std::move(flowM);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "AlluvialSmooth2D")
    {
      auto outH = makeScalar(0.0);
      auto depM = makeScalar(0.0);
      const auto* hIn = getScalarIn(nid, "height");
      const auto* mIn = getScalarIn(nid, "mask");
      if (hIn)
        outH.data = hIn->data;
      else
        for (int i = 0; i < totalVerts; ++i)
          outH.data[i] = es.macroGrid[i].playableY;
      const int iters = std::clamp(GetIntParam(n, def, "iterations", 2), 1, 8);
      const double maxTan = std::tan(std::clamp(GetDoubleParam(n, def, "max_slope_deg", 10.0), 2.0, 45.0) * (std::numbers::pi / 180.0));
      const double strength = std::clamp(GetDoubleParam(n, def, "strength", 0.55), 0.05, 1.0);
      const double fillBias = std::clamp(GetDoubleParam(n, def, "fill_bias", 0.65), 0.0, 1.0);
      static constexpr int kDx[8] = { -1, 1, 0, 0, -1, 1, -1, 1 };
      static constexpr int kDz[8] = { 0, 0, -1, 1, -1, -1, 1, 1 };
      static constexpr double kDist[8] = { 1.0, 1.0, 1.0, 1.0, 1.41421356, 1.41421356, 1.41421356, 1.41421356 };
      std::vector<double> nextH(totalVerts, 0.0);
      for (int it = 0; it < iters; ++it)
      {
        nextH = outH.data;
        for (int iz = 1; iz < stride - 1; ++iz)
        {
          for (int ix = 1; ix < stride - 1; ++ix)
          {
            const int idx = iz * stride + ix;
            const double localMask = mIn ? std::clamp(mIn->data[idx], 0.0, 1.0) : 1.0;
            if (localMask <= 1e-4)
              continue;
            const double hc = outH.data[idx];
            double wSum = 0.0;
            double hSum = 0.0;
            for (int k = 0; k < 8; ++k)
            {
              const int nIdx = (iz + kDz[k]) * stride + (ix + kDx[k]);
              const double hn = outH.data[nIdx];
              const double sl = std::abs(hn - hc) / (step * kDist[k]);
              const double wn = 1.0 - Smoothstep(0.45 * maxTan, maxTan, sl);
              if (wn > 1e-5)
              {
                wSum += wn;
                hSum += hn * wn;
              }
            }
            if (wSum > 1e-5)
            {
              const double avg = hSum / wSum;
              const double diff = avg - hc;
              const double biasMult = (diff > 0.0) ? (fillBias * 1.4) : ((1.0 - fillBias) * 1.4);
              const double alpha = std::clamp(strength * localMask * biasMult, 0.0, 1.0);
              const double delta = diff * alpha;
              nextH[idx] = hc + delta;
              if (delta > 0.0)
                depM.data[idx] += delta;
            }
          }
        }
        outH.data.swap(nextH);
      }
      double maxDep = 1e-5;
      for (double v : depM.data)
        if (v > maxDep)
          maxDep = v;
      for (double& v : depM.data)
        v = std::clamp(v / std::max(0.4, maxDep * 0.8), 0.0, 1.0);
      es.scalars[nid + ":height"] = std::move(outH);
      es.scalars[nid + ":deposition_mask"] = std::move(depM);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "AeolianDune2D")
    {
      auto hOut = makeScalar(0.0);
      auto slipOut = makeScalar(0.0);
      auto crestOut = makeScalar(0.0);
      auto flatOut = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* spMod = getScalarIn(nid, "spacing_mod");
      const double wl0 = std::clamp(GetDoubleParam(n, def, "wavelength_m", 88.0), 20.0, 360.0);
      const double h0 = std::clamp(GetDoubleParam(n, def, "height_m", 24.0), 2.0, 110.0);
      const double stossR = std::clamp(GetDoubleParam(n, def, "stoss_ratio", 0.74), 0.52, 0.92);
      const double bow = std::clamp(GetDoubleParam(n, def, "crescent_bow", 0.45), 0.0, 1.2);
      const double flatF = std::clamp(GetDoubleParam(n, def, "interdune_flat", 0.28), 0.0, 0.72);
      const double ripAmp = std::clamp(GetDoubleParam(n, def, "ripple_amp_m", 0.35), 0.0, 3.0);
      const bool alignW = GetBoolParam(n, def, "align_to_wind", true);
      const std::string dunePattern = GetStringParam(n, def, "pattern", "transverse");
      const double fbDeg = GetDoubleParam(n, def, "fallback_wind_deg", 28.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 67) * 19793LL));

      Geomorph::TransverseDuneParams tp{};
      tp.stossRatio = stossR;
      tp.crescentBow = bow;
      tp.interduneFlat = flatF;
      tp.rippleAmpM = ripAmp;
      tp.alignToWind = alignW;
      tp.fallbackWindDeg = fbDeg;
      tp.seed = ns;

      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const auto& ms = es.macroGrid[idx];
          const double wl = wl0 * (spMod ? std::clamp(spMod->data[idx], 0.45, 2.4) : 1.0);
          const double hMax = h0 * (ampMod ? std::clamp(ampMod->data[idx], 0.0, 2.5) : 1.0);
          Geomorph::LocalFrame lf = MakeLocalFrame(ms, wx, wz, alignW ? &axisCache : nullptr);
          if (!alignW)
          {
            lf.windX = std::cos(fbDeg * (std::numbers::pi / 180.0));
            lf.windZ = std::sin(fbDeg * (std::numbers::pi / 180.0));
            lf.windSpeed = 1.0;
          }
          Geomorph::DunePatternSample ds{};
          if (dunePattern == "linear")
          {
            ds = Geomorph::SampleLinearDune(lf, wl, hMax, flatF, ns);
          }
          else if (dunePattern == "star")
          {
            ds = Geomorph::SampleStarDune(lf, wl, hMax, ns);
          }
          else
          {
            tp.wavelengthM = wl;
            tp.heightM = hMax;
            ds = Geomorph::SampleTransverseDune(tp, lf);
          }
          hOut.data[idx] = std::max(0.0, ds.height);
          slipOut.data[idx] = std::clamp(ds.slip, 0.0, 1.0);
          crestOut.data[idx] = std::clamp(ds.crest, 0.0, 1.0);
          flatOut.data[idx] = std::clamp(ds.interdune, 0.0, 1.0);
        }
      }
      es.scalars[nid + ":dune_height"] = std::move(hOut);
      es.scalars[nid + ":slipface_mask"] = std::move(slipOut);
      es.scalars[nid + ":crest_mask"] = std::move(crestOut);
      es.scalars[nid + ":interdune_mask"] = std::move(flatOut);
      latestHeightKey = nid + ":dune_height";
    }
    else if (n.type == "KarstTower2D")
    {
      auto twOut = makeScalar(0.0);
      auto dolOut = makeScalar(0.0);
      auto jntOut = makeScalar(0.0);
      auto hashOut = makeScalar(0.0);
      const auto* ampMod = getScalarIn(nid, "amp_mod");
      const auto* denMod = getScalarIn(nid, "density_mod");
      const double cellSz = std::clamp(GetDoubleParam(n, def, "cell_size_m", 115.0), 24.0, 600.0);
      const double twH0 = std::clamp(GetDoubleParam(n, def, "tower_height_m", 68.0), 5.0, 240.0);
      const double dolD0 = std::clamp(GetDoubleParam(n, def, "doline_depth_m", 12.0), 0.0, 60.0);
      const double cov0 = std::clamp(GetDoubleParam(n, def, "tower_coverage", 0.54), 0.12, 0.92);
      const double steep = std::clamp(GetDoubleParam(n, def, "cone_steepness", 1.85), 0.6, 4.0);
      const double warpM = std::clamp(GetDoubleParam(n, def, "warp_amp_m", 24.0), 0.0, 180.0);
      const double jit = std::clamp(GetDoubleParam(n, def, "jitter", 0.86), 0.0, 1.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 31) * 23311LL));
      Derivia::Math::FractalParameters fp2{};
      fp2.octaves = 2;
      fp2.frequency = 1.0;

      auto cellHash01 = [&](int cxCell, int czCell, std::uint64_t salt) -> double
      {
        const std::uint64_t h = HashU64(ns ^ salt ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cxCell)) * 73856093ULL)
                                        ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(czCell)) * 19349663ULL));
        return static_cast<double>(h & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
      };

      const double warpFreq = 1.0 / std::max(45.0, cellSz * 1.15);
      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const double qx = wx + Derivia::Math::Fbm2D(wx * warpFreq + 5.1, wz * warpFreq - 8.3, ns ^ 0x411ULL, fp2) * warpM;
          const double qz = wz + Derivia::Math::Fbm2D(wx * warpFreq - 12.7, wz * warpFreq + 3.9, ns ^ 0x729ULL, fp2) * warpM;
          const int gx0 = static_cast<int>(std::floor(qx / cellSz));
          const int gz0 = static_cast<int>(std::floor(qz / cellSz));

          double f1 = 1e9;
          double f2 = 1e9;
          double winHash = 0.5;
          double winRadiusScale = 1.0;
          for (int dzC = -1; dzC <= 1; ++dzC)
          {
            for (int dxC = -1; dxC <= 1; ++dxC)
            {
              const int cxC = gx0 + dxC;
              const int czC = gz0 + dzC;
              const double jx = 0.5 + (cellHash01(cxC, czC, 0x11ULL) - 0.5) * jit;
              const double jz = 0.5 + (cellHash01(cxC, czC, 0x22ULL) - 0.5) * jit;
              const double px = (static_cast<double>(cxC) + jx) * cellSz;
              const double pz = (static_cast<double>(czC) + jz) * cellSz;
              const double d = std::hypot(qx - px, qz - pz);
              if (d < f1)
              {
                f2 = f1;
                f1 = d;
                winHash = cellHash01(cxC, czC, 0x33ULL);
                winRadiusScale = 0.72 + 0.52 * cellHash01(cxC, czC, 0x44ULL);
              }
              else if (d < f2)
              {
                f2 = d;
              }
            }
          }

          const double locCov = std::clamp(cov0 * (denMod ? std::clamp(denMod->data[idx], 0.25, 1.8) : 1.0), 0.08, 0.95);
          const double locAmp = twH0 * (ampMod ? std::clamp(ampMod->data[idx], 0.0, 2.5) : 1.0);
          // Cells with winHash <= locCov host steep residual fenglin karst towers; remaining cells host flat corrosion plain / cockpit dolines!
          double towerH = 0.0;
          double dolineD = 0.0;
          const double baseR = cellSz * 0.44 * winRadiusScale;
          if (winHash <= locCov)
          {
            const double rNorm = std::clamp(f1 / std::max(8.0, baseR), 0.0, 1.0);
            if (rNorm < 1.0)
            {
              // Steep basal wall + rounded dome summit (classic tropical Guilin fenglin cone-tower silhouette)
              const double foot = 1.0 - rNorm * rNorm;
              const double dome = std::pow(foot, 1.0 / steep);
              const double peakScale = 0.52 + 0.48 * (winHash / std::max(0.05, locCov));
              const double crag = 1.0 + 0.08 * Derivia::Math::Fbm2D(wx * 0.035, wz * 0.035, ns ^ 0x991ULL, fp2);
              towerH = locAmp * peakScale * dome * crag;
            }
          }
          else
          {
            const double dolR = cellSz * 0.36 * winRadiusScale;
            const double rNorm = std::clamp(f1 / std::max(6.0, dolR), 0.0, 1.0);
            const double bowl = (1.0 - Smoothstep(0.0, 1.0, rNorm));
            dolineD = dolD0 * bowl * (0.55 + 0.45 * winHash);
          }

          const double jointGap = std::max(0.0, f2 - f1);
          const double jointM = 1.0 - Smoothstep(0.0, cellSz * 0.20, jointGap);
          twOut.data[idx] = std::max(0.0, towerH);
          dolOut.data[idx] = std::max(0.0, dolineD);
          jntOut.data[idx] = std::clamp(jointM, 0.0, 1.0);
          hashOut.data[idx] = winHash;
        }
      }
      es.scalars[nid + ":tower_height"] = std::move(twOut);
      es.scalars[nid + ":doline_depth"] = std::move(dolOut);
      es.scalars[nid + ":joint_mask"] = std::move(jntOut);
      es.scalars[nid + ":cell_hash"] = std::move(hashOut);
      latestHeightKey = nid + ":tower_height";
    }
    else if (n.type == "GlacialTrough2D")
    {
      auto hOut = makeScalar(0.0);
      auto trOut = makeScalar(0.0);
      auto arOut = makeScalar(0.0);
      auto tnOut = makeScalar(0.0);
      auto mrOut = makeScalar(0.0);
      const auto* hIn = getScalarIn(nid, "height");
      const auto* iceMod = getScalarIn(nid, "ice_mod");
      Geomorph::GlacialParams gp{};
      gp.spacingM = std::clamp(GetDoubleParam(n, def, "trough_spacing_m", 340.0), 120.0, 2400.0);
      gp.halfWidthM = std::clamp(GetDoubleParam(n, def, "trough_half_width_m", 92.0), 30.0, 640.0);
      gp.depthM = std::clamp(GetDoubleParam(n, def, "trough_depth_m", 56.0), 8.0, 180.0);
      gp.uExponent = std::clamp(GetDoubleParam(n, def, "u_exponent", 2.35), 1.5, 4.0);
      gp.areteHeightM = std::clamp(GetDoubleParam(n, def, "arete_height_m", 34.0), 0.0, 140.0);
      gp.areteSharpness = std::clamp(GetDoubleParam(n, def, "arete_sharpness", 1.75), 1.0, 3.5);
      gp.cirqueStrength = std::clamp(GetDoubleParam(n, def, "cirque_strength", 0.72), 0.0, 1.0);
      gp.alignToSlope = GetBoolParam(n, def, "align_to_slope", true);
      gp.fallbackSlopeDeg = GetDoubleParam(n, def, "fallback_slope_deg", 0.0);
      gp.seed = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 103) * 17389LL));

      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const auto& ms = es.macroGrid[idx];
          const double baseH = hIn ? hIn->data[idx] : ms.playableY;
          const double iceS = iceMod ? std::clamp(iceMod->data[idx], 0.15, 2.0) : 1.0;
          const auto lf = MakeLocalFrame(ms, wx, wz, &axisCache);
          const auto gs = Geomorph::SampleGlacialTrough(gp, lf, baseH, iceS);
          hOut.data[idx] = gs.height;
          trOut.data[idx] = gs.trough;
          arOut.data[idx] = gs.arete;
          tnOut.data[idx] = gs.tarn;
          mrOut.data[idx] = gs.moraine;
        }
      }
      es.scalars[nid + ":height"] = std::move(hOut);
      es.scalars[nid + ":trough_mask"] = std::move(trOut);
      es.scalars[nid + ":arete_mask"] = std::move(arOut);
      es.scalars[nid + ":tarn_mask"] = std::move(tnOut);
      es.scalars[nid + ":moraine_mask"] = std::move(mrOut);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "CoastalProfile2D")
    {
      auto hOut = makeScalar(0.0);
      auto clOut = makeScalar(0.0);
      auto plOut = makeScalar(0.0);
      auto bcOut = makeScalar(0.0);
      auto stOut = makeScalar(0.0);
      const auto* sIn = getScalarIn(nid, "signed_elev");
      const auto* rMod = getScalarIn(nid, "rough_mod");
      const double cliffH = std::clamp(GetDoubleParam(n, def, "cliff_height_m", 42.0), 8.0, 140.0);
      const double cliffSteep = std::clamp(GetDoubleParam(n, def, "cliff_steepness", 0.84), 0.3, 0.98);
      const double platW = std::clamp(GetDoubleParam(n, def, "platform_width_m", 36.0), 8.0, 140.0);
      const double bayIndent = std::clamp(GetDoubleParam(n, def, "bay_indent_m", 78.0), 0.0, 240.0);
      const double bayFreq = std::clamp(GetDoubleParam(n, def, "bay_freq", 0.0025), 0.0006, 0.01);
      const double stackStr = std::clamp(GetDoubleParam(n, def, "stack_strength", 0.68), 0.0, 1.0);
      const double beachStr = std::clamp(GetDoubleParam(n, def, "beach_strength", 0.72), 0.0, 1.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 131) * 21737LL));
      Derivia::Math::FractalParameters fp3{};
      fp3.octaves = 3;
      fp3.frequency = 1.0;

      auto stackCellHash = [&](int cxC, int czC, std::uint64_t salt) -> double
      {
        const std::uint64_t h = HashU64(ns ^ salt ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cxC)) * 73856093ULL)
                                        ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(czC)) * 19349663ULL));
        return static_cast<double>(h & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
      };

      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const auto& ms = es.macroGrid[idx];
          const double rawSignedY = sIn ? sIn->data[idx] : ms.signedPlayableY;
          const double rMult = rMod ? std::clamp(rMod->data[idx], 0.4, 2.0) : 1.0;

          // Headland (>0) vs sheltered pocket-bay (<0) shoreline indentation wave
          const double bayWave = Derivia::Math::Fbm2D(wx * bayFreq, wz * bayFreq, ns ^ 0xB47ULL, fp3);
          const double fineJut = Derivia::Math::Fbm2D(wx * bayFreq * 3.1 + 9.4, wz * bayFreq * 3.1 - 5.2, ns ^ 0xC0AULL, fp3) * 0.32;
          const double headland01 = Smoothstep(-0.22, 0.28, bayWave);
          const double pocketBay01 = (1.0 - headland01) * beachStr;

          // Convert signed macro elevation into equivalent onshore/offshore distance proxy (m)
          const double shoreEquivM = rawSignedY * 14.5 + (bayWave + fineJut) * bayIndent * rMult;
          const double cliffSpanM = std::max(6.5, 38.0 * (1.0 - 0.84 * cliffSteep));

          double h = 0.0;
          double cliffM = 0.0;
          double platM = 0.0;
          double beachM = 0.0;
          double stackM = 0.0;

          if (shoreEquivM < -platW)
          {
            // Nearshore marine shelf descending smoothly below wave-cut platform
            const double deepD = -platW - shoreEquivM;
            h = -1.4 - std::min(38.0, deepD * 0.14);
          }
          else if (shoreEquivM < 0.0)
          {
            // Wave-cut abrasion bench straddling sea level (-1.4m .. +0.8m)
            const double tp = (shoreEquivM + platW) / std::max(4.0, platW);
            const double microBench = Derivia::Math::Fbm2D(wx * 0.045, wz * 0.045, ns ^ 0x331ULL, fp3) * 0.45;
            h = -1.4 + tp * 2.1 + microBench * tp;
            platM = Smoothstep(0.05, 0.30, tp) * (1.0 - pocketBay01 * 0.5);
          }
          else
          {
            // Onshore: sharp headland sea cliff OR recessed shelving pocket-bay beach
            const double cliffT = Smoothstep(0.0, cliffSpanM, shoreEquivM);
            const double bayRampT = Smoothstep(0.0, cliffSpanM * 3.6 + 55.0, shoreEquivM);
            const double inlandSwell = std::max(0.0, rawSignedY - cliffH * 0.45) * 0.55 + Derivia::Math::Fbm2D(wx * 0.0045, wz * 0.0045, ns ^ 0x774ULL, fp3) * 6.5;
            // Stratified cliff bench ledges
            const double strataLedge = std::sin(cliffT * 3.0 * std::numbers::pi) * 1.15 * cliffT * (1.0 - cliffT);
            const double hHeadland = 0.7 + cliffT * cliffH * rMult + strataLedge + Smoothstep(0.7, 1.0, cliffT) * inlandSwell;
            const double hBay = 0.4 + std::pow(bayRampT, 1.35) * (cliffH * 0.72 * rMult) + Smoothstep(0.65, 1.0, bayRampT) * inlandSwell;
            h = hHeadland * (1.0 - pocketBay01) + hBay * pocketBay01;
            cliffM = (1.0 - pocketBay01) * Smoothstep(0.04, 0.22, cliffT) * (1.0 - Smoothstep(0.78, 0.98, cliffT));
            beachM = pocketBay01 * (1.0 - Smoothstep(2.8, 9.5, h));
          }

          // Offshore detached sea stacks in front of rocky headlands
          if (stackStr > 1e-4 && headland01 > 0.38 && shoreEquivM > -platW * 2.1 && shoreEquivM < -5.5)
          {
            const double scSz = 68.0;
            const int gx0 = static_cast<int>(std::floor(wx / scSz));
            const int gz0 = static_cast<int>(std::floor(wz / scSz));
            for (int dzC = -1; dzC <= 1; ++dzC)
            {
              for (int dxC = -1; dxC <= 1; ++dxC)
              {
                const int cxC = gx0 + dxC;
                const int czC = gz0 + dzC;
                if (stackCellHash(cxC, czC, 0x91ULL) > 0.42 * stackStr)
                  continue;
                const double sxP = (static_cast<double>(cxC) + 0.22 + 0.56 * stackCellHash(cxC, czC, 0x92ULL)) * scSz;
                const double szP = (static_cast<double>(czC) + 0.22 + 0.56 * stackCellHash(cxC, czC, 0x93ULL)) * scSz;
                const double stR = 9.5 + 8.5 * stackCellHash(cxC, czC, 0x94ULL);
                const double d = std::hypot(wx - sxP, wz - szP);
                if (d < stR)
                {
                  const double rn = d / stR;
                  // Flat-topped vertical sea stack pillar matching mainland cliff strata height
                  const double pillar = 1.0 - Smoothstep(0.58, 0.96, rn);
                  const double stTop = cliffH * rMult * (0.66 + 0.28 * stackCellHash(cxC, czC, 0x95ULL));
                  const double offshoreGate = Smoothstep(-platW * 2.2, -platW * 1.35, shoreEquivM) * (1.0 - Smoothstep(-12.0, -5.0, shoreEquivM));
                  const double candH = -1.5 + pillar * (stTop + 1.5) * headland01 * offshoreGate;
                  if (candH > h)
                  {
                    h = candH;
                    stackM = std::max(stackM, pillar * headland01 * offshoreGate);
                  }
                }
              }
            }
          }

          hOut.data[idx] = h;
          clOut.data[idx] = std::clamp(cliffM, 0.0, 1.0);
          plOut.data[idx] = std::clamp(platM, 0.0, 1.0);
          bcOut.data[idx] = std::clamp(beachM, 0.0, 1.0);
          stOut.data[idx] = std::clamp(stackM, 0.0, 1.0);
        }
      }
      es.scalars[nid + ":height"] = std::move(hOut);
      es.scalars[nid + ":cliff_mask"] = std::move(clOut);
      es.scalars[nid + ":platform_mask"] = std::move(plOut);
      es.scalars[nid + ":beach_mask"] = std::move(bcOut);
      es.scalars[nid + ":stack_mask"] = std::move(stOut);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "TiltedStrata2D")
    {
      auto hOut = makeScalar(0.0);
      auto scOut = makeScalar(0.0);
      auto dpOut = makeScalar(0.0);
      auto vlOut = makeScalar(0.0);
      const auto* bIn = getScalarIn(nid, "base_height");
      const auto* stMod = getScalarIn(nid, "strain_mod");
      Geomorph::StrataParams sp{};
      sp.wavelengthM = std::clamp(GetDoubleParam(n, def, "bed_wavelength_m", 155.0), 35.0, 2000.0);
      sp.reliefM = std::clamp(GetDoubleParam(n, def, "relief_m", 42.0), 6.0, 150.0);
      sp.dipRatio = std::clamp(GetDoubleParam(n, def, "dip_ratio", 0.78), 0.55, 0.92);
      sp.foldWarpM = std::clamp(GetDoubleParam(n, def, "fold_warp_m", 64.0), 0.0, 600.0);
      sp.bedSteps = std::clamp(GetIntParam(n, def, "bed_steps", 4), 1, 8);
      sp.alignToStrike = GetBoolParam(n, def, "align_to_strike", true);
      sp.fallbackStrikeDeg = GetDoubleParam(n, def, "fallback_strike_deg", 35.0);
      sp.seed = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 149) * 25117LL));

      for (int iz = 0; iz < stride; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix < stride; ++ix)
        {
          const int idx = iz * stride + ix;
          const double wx = x0 + ix * step;
          const auto& ms = es.macroGrid[idx];
          const double baseH = bIn ? bIn->data[idx] : ms.playableY;
          const double strainS = stMod ? std::clamp(stMod->data[idx], 0.3, 2.2) : 1.0;
          const auto lf = MakeLocalFrame(ms, wx, wz, &axisCache);
          const auto ss = Geomorph::SampleTiltedStrata(sp, lf, baseH, strainS);
          hOut.data[idx] = ss.height;
          scOut.data[idx] = ss.scarp;
          dpOut.data[idx] = ss.dip;
          vlOut.data[idx] = ss.vale;
        }
      }
      es.scalars[nid + ":height"] = std::move(hOut);
      es.scalars[nid + ":scarp_mask"] = std::move(scOut);
      es.scalars[nid + ":dip_mask"] = std::move(dpOut);
      es.scalars[nid + ":vale_mask"] = std::move(vlOut);
      latestHeightKey = nid + ":height";
    }
    else if (n.type == "FoldRidges2D" || n.type == "BraidedChannels2D" || n.type == "DistributaryFan2D" || n.type == "VolcanoCone2D" || n.type == "GullyNetwork2D"
             || n.type == "FaultBlocks2D" || n.type == "IceSheet2D" || n.type == "FeatureStamp2D")
    {
      ExecuteGeomorphNode(n, def, nid, es, getScalarIn, makeScalar, x0, z0, step, stride, seed, &axisCache, latestHeightKey);
    }
    else if (n.type == "OutputTerrain")
    {
      es.outTerrainNode = nid;
      if (inEdge.count(nid + ":height"))
        es.outHeightKey = inEdge[nid + ":height"].fromNode + ":" + inEdge[nid + ":height"].fromPin;
      if (inEdge.count(nid + ":moisture"))
        es.outMoistureKey = inEdge[nid + ":moisture"].fromNode + ":" + inEdge[nid + ":moisture"].fromPin;
      if (inEdge.count(nid + ":biome_mask"))
        es.outBiomeMaskKey = inEdge[nid + ":biome_mask"].fromNode + ":" + inEdge[nid + ":biome_mask"].fromPin;
      if (inEdge.count(nid + ":talus_mask"))
        es.outTalusMaskKey = inEdge[nid + ":talus_mask"].fromNode + ":" + inEdge[nid + ":talus_mask"].fromPin;
      if (inEdge.count(nid + ":flow_mask"))
        es.outFlowMaskKey = inEdge[nid + ":flow_mask"].fromNode + ":" + inEdge[nid + ":flow_mask"].fromPin;
      if (inEdge.count(nid + ":water_mask"))
        es.outWaterMaskKey = inEdge[nid + ":water_mask"].fromNode + ":" + inEdge[nid + ":water_mask"].fromPin;
    }
    else if (n.type == "BiomeRuleScore")
    {
      es.biomeRuleNodes.push_back(nid);
      auto sOut = makeScalar(0.0);
      CategoryGrid cOut;
      cOut.stride = stride;
      const std::string bid = GetStringParam(n, def, "biome_id", "temperate_forest");
      cOut.ids.assign(totalVerts, bid);
      cOut.scores.assign(totalVerts, 0.0);
      const auto* tIn = getScalarIn(nid, "temp_c");
      const auto* pIn = getScalarIn(nid, "precip_m");
      const auto* eIn = getScalarIn(nid, "elev");
      const auto* slIn = getScalarIn(nid, "slope_deg");
      const double minT = GetDoubleParam(n, def, "min_temp", -2.0), maxT = GetDoubleParam(n, def, "max_temp", 22.0);
      const double minP = GetDoubleParam(n, def, "min_precip", 0.4), maxP = GetDoubleParam(n, def, "max_precip", 4.0);
      const double minE = GetDoubleParam(n, def, "min_elev", 0.0), maxE = GetDoubleParam(n, def, "max_elev", 2800.0);
      const double maxS = GetDoubleParam(n, def, "max_slope_deg", 38.0);
      const double wt = GetDoubleParam(n, def, "weight", 1.0);
      for (int i = 0; i < totalVerts; ++i)
      {
        const double tc = tIn ? tIn->data[i] : es.macroGrid[i].tempC;
        const double pr = pIn ? pIn->data[i] : es.macroGrid[i].precipM;
        const double el = eIn ? eIn->data[i] : es.macroGrid[i].macroElevM;
        const double sl = slIn ? slIn->data[i] : 0.0;
        const double fT = EvalResponseCurve(tc, "bell", minT - 4.0, minT, maxT, maxT + 4.0);
        const double fP = EvalResponseCurve(pr, "bell", std::max(0.0, minP - 0.35), minP, maxP, maxP + 0.6);
        const double fE = EvalResponseCurve(el, "bell", minE - 120.0, minE, maxE, maxE + 240.0);
        const double fS = 1.0 - Smoothstep(maxS * 0.72, maxS + 6.0, sl);
        const double sc = fT * fP * fE * fS * wt;
        sOut.data[i] = sc;
        cOut.scores[i] = sc;
      }
      es.scalars[nid + ":score"] = std::move(sOut);
      es.cats[nid + ":biome"] = std::move(cOut);
    }
    else if (n.type == "CategorySelect")
    {
      CategoryGrid win;
      win.stride = stride;
      win.ids.assign(totalVerts, "none");
      win.scores.assign(totalVerts, 0.0);
      auto conf = makeScalar(0.0);
      const CategoryGrid* ins[3] = { getCatIn(nid, "a"), getCatIn(nid, "b"), getCatIn(nid, "c") };
      for (int i = 0; i < totalVerts; ++i)
      {
        double best = -1.0;
        std::string bid = "none";
        for (int k = 0; k < 3; ++k)
        {
          if (ins[k] && ins[k]->scores[i] > best)
          {
            best = ins[k]->scores[i];
            bid = ins[k]->ids[i];
          }
        }
        win.ids[i] = bid;
        win.scores[i] = std::max(0.0, best);
        conf.data[i] = std::clamp(best, 0.0, 1.0);
      }
      es.cats[nid + ":winner"] = std::move(win);
      es.scalars[nid + ":confidence"] = std::move(conf);
    }
    else if (n.type == "SurfaceSampler")
    {
      const double spacing = std::max(3.0, GetDoubleParam(n, def, "spacing_m", 14.0));
      const double jitter = std::clamp(GetDoubleParam(n, def, "jitter", 0.72), 0.0, 1.0);
      const double minDens = std::clamp(GetDoubleParam(n, def, "min_density", 0.12), 0.0, 1.0);
      const std::string spId = GetStringParam(n, def, "species_id", "scots_pine");
      const std::string cat = GetStringParam(n, def, "category", "flora");
      const std::uint64_t sSeed = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 101) * 4099LL));
      const auto* hIn = getScalarIn(nid, "height");
      const auto* dIn = getScalarIn(nid, "density");

      const int nx = std::max(1, static_cast<int>(std::floor(spanM / spacing)));
      const int nz = nx;
      std::vector<PointCandidate> outPts;
      int rawCount = 0;
      for (int gz = 0; gz < nz; ++gz)
      {
        for (int gx = 0; gx < nx; ++gx)
        {
          ++rawCount;
          const std::uint64_t h0 = HashU64(sSeed ^ (static_cast<std::uint64_t>(gx) * 73856093ULL) ^ (static_cast<std::uint64_t>(gz) * 19349663ULL));
          const double ox = (gx + 0.5 + (Hash01(h0) - 0.5) * jitter) * spacing;
          const double oz = (gz + 0.5 + (Hash01(h0 ^ 0x55AAULL) - 0.5) * jitter) * spacing;
          if (ox < 0.0 || oz < 0.0 || ox > spanM || oz > spanM)
            continue;
          const double wx = x0 + ox;
          const double wz = z0 + oz;
          const double fx = ox / step;
          const double fz = oz / step;
          const double dens = dIn ? dIn->SampleBilinear(fx, fz) : 1.0;
          const double yVal = hIn ? hIn->SampleBilinear(fx, fz) : 0.0;

          PointCandidate pc;
          pc.hashId = h0;
          pc.wx = wx;
          pc.wz = wz;
          pc.y = yVal;
          pc.yaw = Hash01(h0 ^ 0x1234ULL) * std::numbers::pi * 2.0;
          pc.maturity = 0.55 + Hash01(h0 ^ 0x9988ULL) * 0.65;
          pc.scale = pc.maturity;
          pc.fitness = dens;
          pc.speciesId = spId;
          pc.category = cat;
          if (dens < minDens)
          {
            pc.alive = false;
            pc.rejectReason = "Rejected by SurfaceSampler '" + nid + "' (density=" + FormatDouble(dens) + " < min_density=" + FormatDouble(minDens) + ")";
            es.allCandidates.push_back(pc);
            continue;
          }
          outPts.push_back(pc);
          es.allCandidates.push_back(pc);
        }
      }
      es.funnel.push_back({ nid, n.type, spId + " sampler", rawCount, static_cast<int>(outPts.size()) });
      if (outPts.empty() && rawCount > 0)
        es.warnings.push_back("Dead sampler '" + nid + "': 0/" + std::to_string(rawCount) + " candidates passed min_density.");
      es.points[nid + ":points"] = std::move(outPts);
    }
    else if (n.type == "ConstraintFilter")
    {
      const auto* pIn = getPointsIn(nid, "points");
      const auto* fIn = getScalarIn(nid, "field");
      const std::string rName = GetStringParam(n, def, "rule_name", nid);
      const double lo = GetDoubleParam(n, def, "min_val", 0.0);
      const double hi = GetDoubleParam(n, def, "max_val", 32.0);
      const bool inv = GetBoolParam(n, def, "invert", false);
      std::vector<PointCandidate> outPts;
      const int inCnt = pIn ? static_cast<int>(pIn->size()) : 0;
      if (pIn)
      {
        for (auto pc : *pIn)
        {
          const double fx = (pc.wx - x0) / step;
          const double fz = (pc.wz - z0) / step;
          const double v = fIn ? fIn->SampleBilinear(fx, fz) : 0.0;
          bool pass = (v >= lo && v <= hi);
          if (inv)
            pass = !pass;
          if (pass)
          {
            outPts.push_back(pc);
          }
          else
          {
            pc.alive = false;
            pc.rejectReason = "Rejected by '" + rName + "' (val=" + FormatDouble(v) + (inv ? " inside [" : " outside [") + FormatDouble(lo) + ", " + FormatDouble(hi) + "])";
            es.allCandidates.push_back(pc);
          }
        }
      }
      es.funnel.push_back({ nid, n.type, rName, inCnt, static_cast<int>(outPts.size()) });
      if (outPts.empty() && inCnt > 0)
        es.warnings.push_back("Dead rule '" + rName + "' (" + nid + "): rejected 100% of " + std::to_string(inCnt) + " candidates.");
      es.points[nid + ":points"] = std::move(outPts);
    }
    else if (n.type == "ClusterMaskFilter")
    {
      const auto* pIn = getPointsIn(nid, "points");
      const std::string rName = GetStringParam(n, def, "rule_name", "grove_cluster");
      const double freq = GetDoubleParam(n, def, "cluster_freq", 0.022);
      const double thr = std::clamp(GetDoubleParam(n, def, "threshold", 0.42), 0.0, 1.0);
      const int gid = GetIntParam(n, def, "grove_id", 1);
      const std::uint64_t cs = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(n, def, "seed_offset", 211) * 9199LL));
      Derivia::Math::FractalParameters fp{};
      fp.octaves = 2;
      std::vector<PointCandidate> outPts;
      const int inCnt = pIn ? static_cast<int>(pIn->size()) : 0;
      if (pIn)
      {
        for (auto pc : *pIn)
        {
          const double cm = 0.5 + 0.5 * Derivia::Math::Fbm2D(pc.wx * freq, pc.wz * freq, cs, fp);
          if (cm >= thr)
          {
            pc.clusterId = gid;
            pc.fitness *= std::clamp((cm - thr) / std::max(0.05, 1.0 - thr) * 0.5 + 0.5, 0.2, 1.0);
            outPts.push_back(pc);
          }
          else
          {
            pc.alive = false;
            pc.rejectReason = "Rejected by ClusterMask '" + rName + "' (mask=" + FormatDouble(cm) + " < threshold=" + FormatDouble(thr) + ")";
            es.allCandidates.push_back(pc);
          }
        }
      }
      es.funnel.push_back({ nid, n.type, rName, inCnt, static_cast<int>(outPts.size()) });
      if (outPts.empty() && inCnt > 0)
        es.warnings.push_back("Dead cluster mask '" + rName + "': 0/" + std::to_string(inCnt) + " passed threshold=" + FormatDouble(thr) + ".");
      es.points[nid + ":points"] = std::move(outPts);
    }
    else if (n.type == "PoissonPrune")
    {
      const auto* pIn = getPointsIn(nid, "points");
      const std::string rName = GetStringParam(n, def, "rule_name", "poisson_spacing");
      const double minR = std::max(1.0, GetDoubleParam(n, def, "min_radius_m", 10.0));
      const double sMin = GetDoubleParam(n, def, "scale_min", 0.72);
      const double sMax = std::max(sMin, GetDoubleParam(n, def, "scale_max", 1.28));
      std::vector<PointCandidate> outPts;
      const int inCnt = pIn ? static_cast<int>(pIn->size()) : 0;
      if (pIn && !pIn->empty())
      {
        std::vector<PointCandidate> sorted = *pIn;
        std::sort(sorted.begin(), sorted.end(), [](const PointCandidate& a, const PointCandidate& b) { return a.fitness > b.fitness; });
        double minX = sorted.front().wx, maxX = sorted.front().wx;
        double minZ = sorted.front().wz, maxZ = sorted.front().wz;
        for (const auto& pc : sorted)
        {
          minX = std::min(minX, pc.wx);
          maxX = std::max(maxX, pc.wx);
          minZ = std::min(minZ, pc.wz);
          maxZ = std::max(maxZ, pc.wz);
        }
        const double span = std::max({ 1.0, maxX - minX, maxZ - minZ });
        Derivia::Math::Spatial::DynamicHashGrid2 hashGrid;
        hashGrid.Reset(minX, minZ, span, std::max(1.0, minR));
        for (auto pc : sorted)
        {
          // Exact parity with dist < minR: pairRadiusBlend=0.5 * (minR + minR) == minR.
          const bool clash = hashGrid.HasConflict(pc.wx, pc.wz, minR, 0.5);
          if (!clash)
          {
            hashGrid.Insert(pc.wx, pc.wz, minR);
            pc.scale = sMin + (sMax - sMin) * Hash01(pc.hashId ^ 0xCAFEULL);
            outPts.push_back(pc);
          }
          else
          {
            pc.alive = false;
            pc.rejectReason = "Rejected by PoissonPrune '" + rName + "' (too close < " + FormatDouble(minR, 1) + " m)";
            es.allCandidates.push_back(pc);
          }
        }
      }
      es.funnel.push_back({ nid, n.type, rName, inCnt, static_cast<int>(outPts.size()) });
      es.points[nid + ":points"] = std::move(outPts);
    }
    else if (n.type == "OutputScatter")
    {
      es.outScatterNode = nid;
      const std::vector<PointCandidate>* ins[3] = { getPointsIn(nid, "a"), getPointsIn(nid, "b"), getPointsIn(nid, "c") };
      for (int k = 0; k < 3; ++k)
      {
        if (ins[k])
          for (const auto& pc : *ins[k])
            es.finalPoints.push_back(pc);
      }
    }

    const auto tN1 = std::chrono::steady_clock::now();
    es.nodeTimingsMs[nid] = std::chrono::duration<double, std::milli>(tN1 - tN0).count();
  }

  if (es.outHeightKey.empty())
    es.outHeightKey = latestHeightKey;

  const auto tEnd = std::chrono::steady_clock::now();
  es.totalMs = std::chrono::duration<double, std::milli>(tEnd - tStart).count();
  return es;
}
} // namespace

const char* PinTypeToString(PinType t)
{
  switch (t)
  {
    case PinType::Scalar: return "scalar";
    case PinType::Category: return "category";
    case PinType::Points: return "points";
    case PinType::Grammar: return "grammar";
  }
  return "scalar";
}

namespace
{
ParamDef ToPublicParam(const InternalParamDef& pr)
{
  ParamDef out;
  out.name = pr.name;
  out.type = pr.type;
  out.minVal = pr.minVal;
  out.maxVal = pr.maxVal;
  out.enumValues = pr.enumValues;
  if (pr.defaultVal.is_number_float())
    out.defaultDouble = pr.defaultVal.get<double>();
  else if (pr.defaultVal.is_number_integer())
  {
    out.defaultInt = pr.defaultVal.get<int>();
    out.defaultDouble = static_cast<double>(out.defaultInt);
  }
  else if (pr.defaultVal.is_boolean())
    out.defaultBool = pr.defaultVal.get<bool>();
  else if (pr.defaultVal.is_string())
    out.defaultString = pr.defaultVal.get<std::string>();
  return out;
}
} // namespace

void RuleGraphEngine::LoadMacroDir(const std::string& dirPath)
{
  namespace fs = std::filesystem;
  std::map<std::string, MacroDef> loaded;
  if (!dirPath.empty() && fs::exists(dirPath) && fs::is_directory(dirPath))
  {
    for (const auto& ent : fs::directory_iterator(dirPath))
    {
      if (!ent.is_regular_file())
        continue;
      const std::string fname = ent.path().filename().string();
      if (fname.size() < 11 || fname.substr(fname.size() - 11) != ".macro.json")
        continue;
      std::ifstream ifs(ent.path());
      if (!ifs.is_open())
        continue;
      std::ostringstream oss;
      oss << ifs.rdbuf();
      MacroDef md;
      std::string err;
      if (ParseMacroJson(oss.str(), md, err))
        loaded[md.macroId] = std::move(md);
    }
  }
  {
    std::lock_guard<std::mutex> lk(s_macroMutex);
    s_macros = std::move(loaded);
  }
  ClearHeightGraphCache();
}

bool RuleGraphEngine::ReloadMacroJson(const std::string& macroJson, std::string* outError)
{
  MacroDef md;
  std::string err;
  if (!ParseMacroJson(macroJson, md, err))
  {
    if (outError)
      *outError = err;
    return false;
  }
  {
    std::lock_guard<std::mutex> lk(s_macroMutex);
    s_macros[md.macroId] = std::move(md);
  }
  ClearHeightGraphCache();
  return true;
}

std::vector<NodeDef> RuleGraphEngine::GetNodeDefs()
{
  std::vector<NodeDef> out;
  for (const auto& d : GetRegistry())
  {
    NodeDef nd;
    nd.type = d.type;
    nd.category = d.category;
    nd.title = d.title;
    nd.inputs = d.inputs;
    nd.outputs = d.outputs;
    for (const auto& pr : d.params)
      nd.params.push_back(ToPublicParam(pr));
    out.push_back(std::move(nd));
  }
  std::map<std::string, MacroDef> macroSnap;
  {
    std::lock_guard<std::mutex> lk(s_macroMutex);
    macroSnap = s_macros;
  }
  for (const auto& kv : macroSnap)
  {
    const MacroDef& md = kv.second;
    NodeDef nd;
    nd.type = "Macro:" + md.macroId;
    nd.category = "Macro";
    nd.title = md.name;
    nd.description = md.description;
    for (const auto& im : md.inputs)
      nd.inputs.push_back({ im.name, im.type });
    for (const auto& om : md.outputs)
      nd.outputs.push_back({ om.name, om.type });
    for (const auto& mp : md.params)
      nd.params.push_back(ToPublicParam(mp.def));
    out.push_back(std::move(nd));
  }
  return out;
}

ValidationReport RuleGraphEngine::ValidateGraph(const std::string& graphJson)
{
  ParsedGraph pg = ParseGraph(graphJson);
  std::string expErr;
  ExpandMacros(pg, expErr);
  const ValidationResult vr = ValidateParsed(pg);
  ValidationReport out;
  out.ok = vr.ok;
  out.nodeCount = static_cast<int>(pg.nodes.size());
  out.edgeCount = static_cast<int>(pg.edges.size());
  out.errors = vr.errors;
  out.warnings = vr.warnings;
  out.topoOrder = vr.topoOrder;
  return out;
}

GraphEvalResult RuleGraphEngine::EvaluateGraph(const std::string& graphJson,
                                               int originCellId,
                                               double centerWx,
                                               double centerWz,
                                               double spanM,
                                               int resolution,
                                               std::int64_t seed,
                                               const std::string& inspectNodeId,
                                               const MacroSampleFn& sampleMacro,
                                               double verticalScale)
{
  GraphEvalResult out;
  ParsedGraph pg = ParseGraph(graphJson);
  std::string expErr;
  ExpandMacros(pg, expErr);
  const ValidationResult vr = ValidateParsed(pg);
  out.errors = vr.errors;
  out.warnings = vr.warnings;
  if (!vr.ok)
    return out;

  const int res = std::clamp(resolution, 8, 112);
  spanM = std::clamp(spanM, 32.0, 32768.0);
  const int stride = res + 1;
  const int nVerts = std::max(1, stride * stride);
  const double step = spanM / res;
  const double x0 = centerWx - spanM * 0.5;
  const double z0 = centerWz - spanM * 0.5;

  const EvalState es = ExecuteGraph(pg, vr, centerWx, centerWz, spanM, res, static_cast<std::uint64_t>(seed), sampleMacro, verticalScale);
  out.warnings.insert(out.warnings.end(), es.warnings.begin(), es.warnings.end());
  out.ok = true;
  out.originCellId = originCellId;
  out.x0 = x0;
  out.z0 = z0;
  out.spanM = spanM;
  out.res = res;
  out.stride = stride;
  out.evalMs = es.totalMs;
  out.nodeTimingsMs = es.nodeTimingsMs;
  out.macroGrid = es.macroGrid;
  out.finalPoints = es.finalPoints;
  out.funnel = es.funnel;

  const ScalarGrid* hGrid = (!es.outHeightKey.empty() && es.scalars.count(es.outHeightKey)) ? &es.scalars.at(es.outHeightKey) : nullptr;
  out.heights.assign(nVerts, 0.0);
  double minH = 1e9, maxH = -1e9, sumH = 0.0;
  for (int i = 0; i < nVerts; ++i)
  {
    const double h = hGrid ? hGrid->data[i] : es.macroGrid[i].playableY;
    out.heights[i] = h;
    minH = std::min(minH, h);
    maxH = std::max(maxH, h);
    sumH += h;
  }
  out.minHeightM = minH;
  out.maxHeightM = maxH;
  out.reliefM = maxH - minH;
  out.meanHeightM = sumH / static_cast<double>(nVerts);

  const ScalarGrid* talusGrid = (!es.outTalusMaskKey.empty() && es.scalars.count(es.outTalusMaskKey)) ? &es.scalars.at(es.outTalusMaskKey) : nullptr;
  const ScalarGrid* flowGrid = (!es.outFlowMaskKey.empty() && es.scalars.count(es.outFlowMaskKey)) ? &es.scalars.at(es.outFlowMaskKey) : nullptr;
  const ScalarGrid* waterGrid = (!es.outWaterMaskKey.empty() && es.scalars.count(es.outWaterMaskKey)) ? &es.scalars.at(es.outWaterMaskKey) : nullptr;
  out.hasTalusMask = (talusGrid != nullptr);
  out.hasFlowMask = (flowGrid != nullptr);
  out.hasWaterMask = (waterGrid != nullptr);
  if (talusGrid)
  {
    out.talusMask = talusGrid->data;
    double sum = 0.0;
    for (double v : out.talusMask)
      sum += v;
    out.talusMean = sum / static_cast<double>(nVerts);
  }
  if (flowGrid)
  {
    out.flowMask = flowGrid->data;
    double sum = 0.0;
    for (double v : out.flowMask)
      sum += v;
    out.flowMean = sum / static_cast<double>(nVerts);
  }
  if (waterGrid)
  {
    out.waterMask = waterGrid->data;
    double sum = 0.0;
    for (double v : out.waterMask)
      sum += v;
    out.waterMean = sum / static_cast<double>(nVerts);
  }

  std::vector<double> slopeSamples;
  slopeSamples.reserve(nVerts);
  double maxSlopeDeg = 0.0, sumSlopeDeg = 0.0;
  int flatCount = 0, cliffCount = 0;
  out.slopeHistogram.fill(0);
  for (int iz = 0; iz < stride; ++iz)
  {
    for (int ix = 0; ix < stride; ++ix)
    {
      const double hL = out.heights[iz * stride + std::max(0, ix - 1)];
      const double hR = out.heights[iz * stride + std::min(res, ix + 1)];
      const double hU = out.heights[std::max(0, iz - 1) * stride + ix];
      const double hD = out.heights[std::min(res, iz + 1) * stride + ix];
      const double dx = (ix == 0 || ix == res) ? step : 2.0 * step;
      const double dz = (iz == 0 || iz == res) ? step : 2.0 * step;
      const double nx = (hL - hR) / dx;
      const double nz = (hU - hD) / dz;
      const double ny = 1.0 / std::sqrt(nx * nx + 1.0 + nz * nz);
      const double sd = std::acos(std::clamp(ny, -1.0, 1.0)) * (180.0 / std::numbers::pi);
      slopeSamples.push_back(sd);
      sumSlopeDeg += sd;
      maxSlopeDeg = std::max(maxSlopeDeg, sd);
      if (sd < 15.0)
        ++flatCount;
      if (sd > 42.0)
        ++cliffCount;
      const int sb = std::clamp(static_cast<int>((sd / 80.0) * 16.0), 0, 15);
      out.slopeHistogram[sb] += 1;
    }
  }
  std::sort(slopeSamples.begin(), slopeSamples.end());
  out.maxSlopeDeg = maxSlopeDeg;
  out.meanSlopeDeg = sumSlopeDeg / static_cast<double>(nVerts);
  out.p90SlopeDeg = slopeSamples.empty() ? 0.0 : slopeSamples[std::min<size_t>(slopeSamples.size() - 1, static_cast<size_t>(slopeSamples.size() * 0.90))];
  out.flatPct = 100.0 * static_cast<double>(flatCount) / static_cast<double>(nVerts);
  out.cliffPct = 100.0 * static_cast<double>(cliffCount) / static_cast<double>(nVerts);

  const int midZ = res / 2;
  out.profileHeights.resize(stride);
  double profWaterSum = 0.0;
  for (int ix = 0; ix < stride; ++ix)
  {
    out.profileHeights[ix] = static_cast<float>(out.heights[midZ * stride + ix]);
    profWaterSum += es.macroGrid[midZ * stride + ix].riverWaterY;
  }
  out.profileWaterY = profWaterSum / static_cast<double>(stride);

  const ScalarGrid* hmap = nullptr;
  std::string hmapLabel = "height";
  if (!inspectNodeId.empty())
  {
    for (const auto& kv : es.scalars)
    {
      if (kv.first.rfind(inspectNodeId + ":", 0) == 0)
      {
        hmap = &kv.second;
        hmapLabel = kv.first;
        break;
      }
    }
    if (!hmap)
    {
      for (const auto& kv : es.scalars)
      {
        if (kv.first.rfind(inspectNodeId + "__", 0) == 0)
        {
          hmap = &kv.second;
          hmapLabel = kv.first;
        }
      }
    }
    if (!hmap && es.cats.count(inspectNodeId + ":biome"))
      hmapLabel = inspectNodeId + ":biome";
  }
  if (!hmap && hGrid)
  {
    hmap = hGrid;
    hmapLabel = es.outHeightKey;
  }

  out.heatmap.label = hmapLabel;
  out.heatmap.width = stride;
  out.heatmap.height = stride;
  out.heatmap.rgbBytes.assign(static_cast<size_t>(nVerts) * 3, 0);
  out.heatmap.histogram.fill(0);
  double vMin = 1e9, vMax = -1e9, vSum = 0.0;
  if (hmap)
  {
    for (double v : hmap->data)
    {
      vMin = std::min(vMin, v);
      vMax = std::max(vMax, v);
      vSum += v;
    }
    const double span = std::max(1e-5, vMax - vMin);
    for (int i = 0; i < nVerts; ++i)
    {
      const double t = std::clamp((hmap->data[i] - vMin) / span, 0.0, 1.0);
      uint8_t r = 0, g = 0, b = 0;
      ColorRampHeatmap(t, r, g, b);
      out.heatmap.rgbBytes[i * 3 + 0] = r;
      out.heatmap.rgbBytes[i * 3 + 1] = g;
      out.heatmap.rgbBytes[i * 3 + 2] = b;
      const int bin = std::clamp(static_cast<int>(t * 15.99), 0, 15);
      out.heatmap.histogram[bin] += 1;
    }
  }
  else
  {
    vMin = 0.0;
    vMax = 1.0;
  }
  out.heatmap.minVal = vMin;
  out.heatmap.maxVal = vMax;
  out.heatmap.meanVal = vSum / static_cast<double>(nVerts);
  return out;
}

ExplainResult RuleGraphEngine::ExplainPoint(const std::string& graphJson,
                                            int originCellId,
                                            double centerWx,
                                            double centerWz,
                                            double spanM,
                                            int resolution,
                                            std::int64_t seed,
                                            double queryWx,
                                            double queryWz,
                                            const MacroSampleFn& sampleMacro,
                                            double verticalScale)
{
  ExplainResult out;
  ParsedGraph pg = ParseGraph(graphJson);
  std::string expErr;
  ExpandMacros(pg, expErr);
  const ValidationResult vr = ValidateParsed(pg);
  if (!vr.ok)
  {
    out.ok = false;
    out.summary = "Graph validation failed.";
    return out;
  }
  const int res = std::clamp(resolution, 8, 112);
  spanM = std::clamp(spanM, 32.0, 32768.0);
  const double step = spanM / res;
  const double x0 = centerWx - spanM * 0.5;
  const double z0 = centerWz - spanM * 0.5;
  const double fx = (queryWx - x0) / step;
  const double fz = (queryWz - z0) / step;

  const EvalState es = ExecuteGraph(pg, vr, centerWx, centerWz, spanM, res, static_cast<std::uint64_t>(seed), sampleMacro, verticalScale);

  std::ostringstream oss;
  oss << "Explain(" << FormatDouble(queryWx, 1) << ", " << FormatDouble(queryWz, 1) << ") [cell #" << originCellId << "]\n";
  for (const auto& kv : es.scalars)
  {
    const double val = kv.second.SampleBilinear(fx, fz);
    out.nodeValues[kv.first] = val;
    oss << "  " << kv.first << " = " << FormatDouble(val, 2) << "\n";
  }

  for (const auto& bn : es.biomeRuleNodes)
  {
    const std::string key = bn + ":biome";
    if (es.cats.count(key))
    {
      const auto& cg = es.cats.at(key);
      const int ix = std::clamp(static_cast<int>(std::round(fx)), 0, cg.stride - 1);
      const int iz = std::clamp(static_cast<int>(std::round(fz)), 0, cg.stride - 1);
      out.biomeScores.push_back({ cg.ids[iz * cg.stride + ix], cg.scores[iz * cg.stride + ix] });
    }
  }
  std::sort(out.biomeScores.begin(), out.biomeScores.end(), [](const BiomeScoreEntry& a, const BiomeScoreEntry& b) { return a.score > b.score; });
  if (!out.biomeScores.empty())
    oss << "Biome scores:\n";
  for (const auto& bs : out.biomeScores)
    oss << "  " << bs.biomeId << ": " << FormatDouble(bs.score, 3) << "\n";

  struct NearCand
  {
    double dist;
    PointCandidate pc;
  };
  std::vector<NearCand> cands;
  constexpr double kExplainQueryRadiusM = 22.0;
  if (es.allCandidates.size() > 64)
  {
    std::vector<Eigen::Vector2d> pts;
    pts.reserve(es.allCandidates.size());
    for (const auto& pc : es.allCandidates)
      pts.emplace_back(pc.wx, pc.wz);
    Derivia::Math::Spatial::CompactHashGrid2 grid2;
    grid2.Build(pts, kExplainQueryRadiusM);
    grid2.QueryRadius(Eigen::Vector2d(queryWx, queryWz),
                      kExplainQueryRadiusM,
                      [&](int idx, double distSq)
                      {
                        cands.push_back({ std::sqrt(distSq), es.allCandidates[idx] });
                        return true;
                      });
  }
  else
  {
    for (const auto& pc : es.allCandidates)
    {
      const double d = std::hypot(pc.wx - queryWx, pc.wz - queryWz);
      if (d <= kExplainQueryRadiusM)
        cands.push_back({ d, pc });
    }
  }
  std::sort(cands.begin(), cands.end(), [](const NearCand& a, const NearCand& b) { return a.dist < b.dist; });
  const int limit = std::min<int>(8, static_cast<int>(cands.size()));
  if (limit > 0)
    oss << "Nearby PCG candidates (" << limit << "):\n";
  for (int i = 0; i < limit; ++i)
  {
    const auto& nc = cands[i];
    out.nearbyCandidates.push_back({ nc.pc.speciesId, nc.dist, nc.pc.alive, nc.pc.fitness, nc.pc.alive ? "SURVIVED" : nc.pc.rejectReason });
    oss << "  [" << (nc.pc.alive ? "KEEP" : "DROP") << "] " << nc.pc.speciesId << " (" << FormatDouble(nc.dist, 1) << " m): " << (nc.pc.alive ? "SURVIVED" : nc.pc.rejectReason)
        << "\n";
  }
  out.ok = true;
  out.summary = oss.str();
  return out;
}

bool RuleGraphEngine::EvaluateHeightGrid(const std::string& graphJson,
                                         double x0,
                                         double z0,
                                         double spanM,
                                         int res,
                                         std::uint64_t seed,
                                         const MacroSampleFn& sampleMacro,
                                         double verticalScale,
                                         std::vector<double>& outHeights,
                                         int haloCells,
                                         std::vector<double>* outWaterMask,
                                         std::vector<double>* outGradXZ)
{
  if (graphJson.empty() || res < 4)
    return false;

  const auto cachedPtr = GetOrCompileCachedGraph(graphJson);
  if (!cachedPtr || !cachedPtr->vr.ok)
    return false;
  const CachedHeightGraph& cached = *cachedPtr;

  const double step = spanM / static_cast<double>(res);
  // Exact topological DAG maximum halo along any data path (avoids over-summing parallel macro warps!).
  std::unordered_map<std::string, int> nodeHalo;
  nodeHalo.reserve(cached.pg.nodes.size());
  int maxPathHalo = 0;
  for (const auto& nid : cached.vr.topoOrder)
  {
    int inMax = 0;
    for (const auto& e : cached.pg.edges)
    {
      if (e.toNode == nid)
      {
        auto it = nodeHalo.find(e.fromNode);
        if (it != nodeHalo.end())
          inMax = std::max(inMax, it->second);
      }
    }
    const auto& nd = cached.pg.nodes[cached.pg.nodeIndex.at(nid)];
    const auto* def = FindNodeDef(nd.type);
    int selfHalo = 0;
    if (nd.type == "ThermalTalus2D")
      selfHalo = 2 * std::clamp(GetIntParam(nd, def, "iterations", 2), 0, 8);
    else if (nd.type == "AlluvialSmooth2D")
      selfHalo = std::clamp(GetIntParam(nd, def, "iterations", 2), 0, 8);
    else if (nd.type == "DomainWarp2D")
      selfHalo = static_cast<int>(std::ceil(std::max(0.0, GetDoubleParam(nd, def, "warp_amp", 0.0)) / std::max(0.5, step))) + 1;
    else if (nd.type == "InputSlope")
      selfHalo = 1;
    const int tot = inMax + selfHalo;
    nodeHalo[nid] = tot;
    maxPathHalo = std::max(maxPathHalo, tot);
  }
  const int neededHalo = 1 + maxPathHalo;
  const int halo = std::clamp(std::max(haloCells, neededHalo), 0, 16);
  const int evalRes = std::clamp(res + 2 * halo, 8, 112);
  const int effHalo = (evalRes - res) / 2;
  const double evalSpan = step * static_cast<double>(evalRes);
  const double cx = x0 + spanM * 0.5;
  const double cz = z0 + spanM * 0.5;

  const EvalState es = ExecuteGraph(cached.pg, cached.vr, cx, cz, evalSpan, evalRes, seed, sampleMacro, verticalScale, &cached.compiledExprs);
  const ScalarGrid* hGrid = (!es.outHeightKey.empty() && es.scalars.count(es.outHeightKey)) ? &es.scalars.at(es.outHeightKey) : nullptr;
  if (!hGrid)
    return false;
  const ScalarGrid* wGrid = (outWaterMask && !es.outWaterMaskKey.empty() && es.scalars.count(es.outWaterMaskKey)) ? &es.scalars.at(es.outWaterMaskKey) : nullptr;

  const int outStride = res + 1;
  outHeights.assign(outStride * outStride, 0.0);
  if (outWaterMask)
  {
    if (wGrid)
      outWaterMask->assign(outStride * outStride, 0.0);
    else
      outWaterMask->clear();
  }
  if (outGradXZ)
    outGradXZ->assign(static_cast<size_t>(outStride * outStride * 2), 0.0);
  for (int iz = 0; iz <= res; ++iz)
  {
    for (int ix = 0; ix <= res; ++ix)
    {
      const int ex = std::clamp(ix + effHalo, 0, hGrid->stride - 1);
      const int ez = std::clamp(iz + effHalo, 0, hGrid->stride - 1);
      const int outIdx = iz * outStride + ix;
      const int evalIdx = ez * hGrid->stride + ex;
      outHeights[outIdx] = hGrid->data[evalIdx];
      if (outWaterMask && wGrid)
        (*outWaterMask)[outIdx] = std::clamp(wGrid->data[evalIdx], 0.0, 1.0);
      if (outGradXZ)
      {
        const int exL = std::max(0, ex - 1);
        const int exR = std::min(hGrid->stride - 1, ex + 1);
        const int ezU = std::max(0, ez - 1);
        const int ezD = std::min(hGrid->stride - 1, ez + 1);
        const double scaleX = (exR - exL == 2) ? 1.0 : 2.0;
        const double scaleZ = (ezD - ezU == 2) ? 1.0 : 2.0;
        (*outGradXZ)[static_cast<size_t>(outIdx * 2)] = (hGrid->data[ez * hGrid->stride + exL] - hGrid->data[ez * hGrid->stride + exR]) * scaleX;
        (*outGradXZ)[static_cast<size_t>(outIdx * 2 + 1)] = (hGrid->data[ezU * hGrid->stride + ex] - hGrid->data[ezD * hGrid->stride + ex]) * scaleZ;
      }
    }
  }
  return true;
}

PlanetGraphEvalResult RuleGraphEngine::EvaluatePlanetGraph(const std::string& graphJson, const PlanetCellInputs& planet, std::uint64_t seed)
{
  const auto tStart = std::chrono::steady_clock::now();
  PlanetGraphEvalResult res;
  const int n = planet.nCells;
  if (n <= 0)
  {
    res.errors.push_back("Planet inputs contain zero cells.");
    return res;
  }

  ParsedGraph pg = ParseGraph(graphJson);
  std::string expErr;
  ExpandMacros(pg, expErr);
  const ValidationResult vr = ValidateParsed(pg);
  res.errors = vr.errors;
  res.warnings = vr.warnings;
  if (!vr.ok)
    return res;

  std::unordered_map<std::string, GraphEdge> inEdge;
  for (const auto& e : pg.edges)
    inEdge[e.toNode + ":" + e.toPin] = e;

  auto getIn = [&](const std::string& nid, const std::string& pin) -> const std::vector<double>*
  {
    auto it = inEdge.find(nid + ":" + pin);
    if (it == inEdge.end())
      return nullptr;
    auto sit = res.nodeOutputs.find(it->second.fromNode + ":" + it->second.fromPin);
    return sit != res.nodeOutputs.end() ? &sit->second : nullptr;
  };

  auto copyVec = [&](const std::vector<double>& src, double fallback = 0.0)
  {
    std::vector<double> v(n, fallback);
    const size_t cnt = std::min<size_t>(static_cast<size_t>(n), src.size());
    for (size_t i = 0; i < cnt; ++i)
      v[i] = src[i];
    return v;
  };

  auto isLandCell = [&](int i) -> bool { return i >= 0 && i < static_cast<int>(planet.isLand.size()) && planet.isLand[i] != 0; };

  std::string latestKey;
  std::string outSuitKey;

  for (const auto& nid : vr.topoOrder)
  {
    const auto tN0 = std::chrono::steady_clock::now();
    const auto& gn = pg.nodes[pg.nodeIndex.at(nid)];
    const auto* def = FindNodeDef(gn.type);
    if (!def)
      continue;

    if (gn.type == "InputPlanetCell")
    {
      res.nodeOutputs[nid + ":elev_m"] = copyVec(planet.elevM, 0.0);
      res.nodeOutputs[nid + ":temp_c"] = copyVec(planet.tempC, 14.0);
      res.nodeOutputs[nid + ":precip_m"] = copyVec(planet.precipM, 1.0);
      res.nodeOutputs[nid + ":weathering"] = copyVec(planet.weathering01, 0.45);
      res.nodeOutputs[nid + ":tectonic_strain"] = copyVec(planet.tectonicStrain, 0.45);
      res.nodeOutputs[nid + ":crust_age"] = copyVec(planet.crustAgeNorm, 0.50);
      res.nodeOutputs[nid + ":coastal_dist"] = copyVec(planet.coastalDistNorm, 0.50);
      res.nodeOutputs[nid + ":sediment_index"] = copyVec(planet.sedimentIndex, 0.35);
      res.nodeOutputs[nid + ":snowline_m"] = copyVec(planet.snowlineM, 2400.0);
      res.nodeOutputs[nid + ":snowline_excess_m"] = copyVec(planet.snowlineExcessM, -1200.0);
      res.nodeOutputs[nid + ":ice_thickness_m"] = copyVec(planet.iceThicknessM, 0.0);
      res.nodeOutputs[nid + ":wind_speed"] = copyVec(planet.windSpeedMS, 6.0);
      res.nodeOutputs[nid + ":subsidence"] = copyVec(planet.subsidenceMS, 0.0);
      res.nodeOutputs[nid + ":aridity_index"] = copyVec(planet.aridityIndex, 1.0);
      res.nodeOutputs[nid + ":continentality"] = copyVec(planet.continentality, 0.5);
      res.nodeOutputs[nid + ":ocean_depth_m"] = copyVec(planet.oceanDepthM, 0.0);
      res.nodeOutputs[nid + ":divergent_strength"] = copyVec(planet.divergentStrength, 0.0);
      res.nodeOutputs[nid + ":trench_strength"] = copyVec(planet.trenchStrength, 0.0);
      res.nodeOutputs[nid + ":convergent_strength"] = copyVec(planet.convergentStrength, 0.0);
      res.nodeOutputs[nid + ":passive_margin"] = copyVec(planet.passiveMargin, 0.0);
      {
        std::vector<double> landV(n, 0.0);
        for (int i = 0; i < n; ++i)
          landV[i] = isLandCell(i) ? 1.0 : 0.0;
        res.nodeOutputs[nid + ":is_land"] = std::move(landV);
      }
      latestKey = nid + ":elev_m";
    }
    else if (gn.type == "InputPlanetGlobal")
    {
      res.nodeOutputs[nid + ":tpi_1ring"] = copyVec(planet.tpi1Ring, 0.0);
      res.nodeOutputs[nid + ":tpi_3ring"] = copyVec(planet.tpi3Ring, 0.0);
      res.nodeOutputs[nid + ":relief_1ring"] = copyVec(planet.relief1Ring, 0.0);
      res.nodeOutputs[nid + ":basin_enclosure"] = copyVec(planet.basinEnclosure, 0.0);
      res.nodeOutputs[nid + ":river_order"] = copyVec(planet.riverOrder, 0.0);
      res.nodeOutputs[nid + ":latitude_abs"] = copyVec(planet.latitudeAbs, 0.0);
      res.nodeOutputs[nid + ":rain_shadow"] = copyVec(planet.rainShadow, 0.0);
      res.nodeOutputs[nid + ":river_discharge"] = copyVec(planet.riverDischarge, 0.0);
      latestKey = nid + ":tpi_1ring";
    }
    else if (gn.type == "InputLithologyMask")
    {
      const std::string want = GetStringParam(gn, def, "lithology", "Sedimentary");
      const double floorVal = std::clamp(GetDoubleParam(gn, def, "fallback_floor", 0.15), 0.0, 1.0);
      std::vector<double> out(n, floorVal);
      for (int i = 0; i < n; ++i)
      {
        if (i < static_cast<int>(planet.lithology.size()) && planet.lithology[i] == want)
          out[i] = 1.0;
      }
      latestKey = nid + ":match";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "InputLandformMask")
    {
      const std::string wantId = GetStringParam(gn, def, "landform_id", "");
      const std::string wantTag = GetStringParam(gn, def, "tag", "");
      const double floorVal = std::clamp(GetDoubleParam(gn, def, "fallback_floor", 0.15), 0.0, 1.0);
      std::vector<double> out(n, floorVal);
      for (int i = 0; i < n; ++i)
      {
        bool matched = false;
        if (!wantId.empty() && i < static_cast<int>(planet.landformId.size()) && planet.landformId[i] == wantId)
          matched = true;
        if (!matched && !wantTag.empty() && i < static_cast<int>(planet.landformTags.size()))
        {
          for (const auto& t : planet.landformTags[i])
          {
            if (t == wantTag)
            {
              matched = true;
              break;
            }
          }
        }
        if (matched)
          out[i] = 1.0;
      }
      latestKey = nid + ":match";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "InputBiomeMask")
    {
      const std::string wantId = GetStringParam(gn, def, "biome_id", "");
      const std::string wantTag = GetStringParam(gn, def, "tag", "");
      const double floorVal = std::clamp(GetDoubleParam(gn, def, "fallback_floor", 0.15), 0.0, 1.0);
      std::vector<double> out(n, floorVal);
      for (int i = 0; i < n; ++i)
      {
        bool matched = false;
        if (!wantId.empty() && i < static_cast<int>(planet.biomeId.size()) && planet.biomeId[i] == wantId)
          matched = true;
        if (!matched && !wantTag.empty() && i < static_cast<int>(planet.biomeTags.size()))
        {
          for (const auto& t : planet.biomeTags[i])
          {
            if (t == wantTag)
            {
              matched = true;
              break;
            }
          }
        }
        if (matched)
          out[i] = 1.0;
      }
      latestKey = nid + ":match";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "SphereNeighborhood")
    {
      const auto* fIn = getIn(nid, "field");
      const std::string op = GetStringParam(gn, def, "op", "mean");
      const int radiusHops = std::clamp(GetIntParam(gn, def, "radius_hops", 1), 1, 4);
      const double thr = GetDoubleParam(gn, def, "threshold", 0.5);
      const bool landOnly = GetBoolParam(gn, def, "land_only", true);
      std::vector<double> out(n, 0.0);
      if (fIn)
      {
        std::vector<int> seen(n, -1);
        std::vector<int> frontier;
        std::vector<int> nextFrontier;
        frontier.reserve(64);
        nextFrontier.reserve(64);
        for (int i = 0; i < n; ++i)
        {
          if (landOnly && !isLandCell(i))
            continue;
          frontier.clear();
          seen[i] = i;
          frontier.push_back(i);
          double sum = 0.0, mx = -1e18, mn = 1e18;
          int cnt = 0, above = 0;
          for (int h = 0; h < radiusHops; ++h)
          {
            nextFrontier.clear();
            for (int u : frontier)
            {
              if (u < 0 || u >= static_cast<int>(planet.neighbors.size()))
                continue;
              for (int nb : planet.neighbors[u])
              {
                if (nb < 0 || nb >= n || seen[nb] == i)
                  continue;
                seen[nb] = i;
                nextFrontier.push_back(nb);
                if (landOnly && !isLandCell(nb))
                  continue;
                const double v = (*fIn)[nb];
                sum += v;
                if (v > mx)
                  mx = v;
                if (v < mn)
                  mn = v;
                if (v >= thr)
                  ++above;
                ++cnt;
              }
            }
            frontier.swap(nextFrontier);
            if (frontier.empty())
              break;
          }
          if (cnt == 0)
          {
            out[i] = (op == "diff_from_mean" || op == "diff_from_max" || op == "frac_above") ? 0.0 : (*fIn)[i];
          }
          else if (op == "mean")
            out[i] = sum / static_cast<double>(cnt);
          else if (op == "max")
            out[i] = mx;
          else if (op == "min")
            out[i] = mn;
          else if (op == "diff_from_mean")
            out[i] = (*fIn)[i] - (sum / static_cast<double>(cnt));
          else if (op == "diff_from_max")
            out[i] = mx - (*fIn)[i];
          else if (op == "frac_above")
            out[i] = static_cast<double>(above) / static_cast<double>(cnt);
        }
      }
      latestKey = nid + ":out";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "SphereDistanceField")
    {
      const auto* mIn = getIn(nid, "mask");
      const double thr = GetDoubleParam(gn, def, "threshold", 0.5);
      const int maxHops = std::clamp(GetIntParam(gn, def, "max_hops", 6), 1, 16);
      const bool invert = GetBoolParam(gn, def, "invert", false);
      std::vector<int> dist(n, -1);
      std::queue<int> bfs;
      if (mIn)
      {
        for (int i = 0; i < n; ++i)
        {
          if ((*mIn)[i] >= thr)
          {
            dist[i] = 0;
            bfs.push(i);
          }
        }
      }
      while (!bfs.empty())
      {
        const int u = bfs.front();
        bfs.pop();
        if (dist[u] >= maxHops)
          continue;
        if (u < 0 || u >= static_cast<int>(planet.neighbors.size()))
          continue;
        for (int nb : planet.neighbors[u])
        {
          if (nb >= 0 && nb < n && dist[nb] < 0)
          {
            dist[nb] = dist[u] + 1;
            bfs.push(nb);
          }
        }
      }
      std::vector<double> out(n, invert ? 0.0 : 1.0);
      for (int i = 0; i < n; ++i)
      {
        const double d = dist[i] < 0 ? 1.0 : std::clamp(static_cast<double>(dist[i]) / static_cast<double>(maxHops), 0.0, 1.0);
        out[i] = invert ? (1.0 - d) : d;
      }
      latestKey = nid + ":dist_norm";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "SphereNoise3D")
    {
      const auto* ampMod = getIn(nid, "amp_mod");
      const auto* freqMod = getIn(nid, "freq_mod");
      const double freq = GetDoubleParam(gn, def, "freq", 2.6);
      const int octaves = std::clamp(GetIntParam(gn, def, "octaves", 3), 1, 6);
      const double amp = GetDoubleParam(gn, def, "amp", 1.0);
      const double offset = GetDoubleParam(gn, def, "offset", 0.5);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(gn, def, "seed_offset", 41) * 10007LL));
      std::vector<double> out(n, offset);
      for (int i = 0; i < n; ++i)
      {
        const double dx = i < static_cast<int>(planet.dirX.size()) ? planet.dirX[i] : 0.0;
        const double dy = i < static_cast<int>(planet.dirY.size()) ? planet.dirY[i] : 0.0;
        const double dz = i < static_cast<int>(planet.dirZ.size()) ? planet.dirZ[i] : 1.0;
        const double fEff = std::clamp(freq * (freqMod ? (*freqMod)[i] : 1.0), 0.1, 24.0);
        const double aEff = amp * (ampMod ? (*ampMod)[i] : 1.0);
        double fSum = 0.0, aSum = 0.0, curA = 1.0, curF = fEff;
        for (int o = 0; o < octaves; ++o)
        {
          fSum += curA * Derivia::Math::Simplex3D(Eigen::Vector3d(dx * curF, dy * curF, dz * curF), ns ^ (static_cast<std::uint64_t>(o) * 0x9E37ULL));
          aSum += curA;
          curA *= 0.5;
          curF *= 2.02;
        }
        const double nVal = aSum > 1e-6 ? (fSum / aSum) : 0.0;
        out[i] = offset + nVal * 0.5 * aEff;
      }
      latestKey = nid + ":value";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "MathCombine")
    {
      const auto* a = getIn(nid, "a");
      const auto* b = getIn(nid, "b");
      const std::string op = GetStringParam(gn, def, "op", "add");
      const double w = GetDoubleParam(gn, def, "weight", 1.0);
      const double bias = GetDoubleParam(gn, def, "bias", 0.0);
      std::vector<double> out(n, 0.0);
      for (int i = 0; i < n; ++i)
      {
        const double va = a ? (*a)[i] : 0.0;
        const double vb = b ? (*b)[i] : 0.0;
        double r = va;
        if (op == "add")
          r = va + vb * w;
        else if (op == "sub")
          r = va - vb * w;
        else if (op == "mul")
          r = va * (b ? vb : 1.0) * w;
        else if (op == "min")
          r = std::min(va, vb);
        else if (op == "max")
          r = std::max(va, vb);
        else if (op == "lerp")
          r = va + (vb - va) * std::clamp(w, 0.0, 1.0);
        out[i] = r + bias;
      }
      latestKey = nid + ":out";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "CustomExpr")
    {
      const auto* a = getIn(nid, "a");
      const auto* b = getIn(nid, "b");
      const auto* c = getIn(nid, "c");
      const auto* d = getIn(nid, "d");
      const std::string expr = GetStringParam(gn, def, "expr", "a + b * p1");
      const double p1 = GetDoubleParam(gn, def, "p1", 1.0);
      const double p2 = GetDoubleParam(gn, def, "p2", 0.0);
      std::vector<double> out(n, 0.0);
      CompiledExpr ce;
      std::string exprErr;
      if (CompileExpr(expr, ce, exprErr))
      {
        for (int i = 0; i < n; ++i)
        {
          const double dx = i < static_cast<int>(planet.dirX.size()) ? planet.dirX[i] : 0.0;
          const double dy = i < static_cast<int>(planet.dirY.size()) ? planet.dirY[i] : 0.0;
          const double dz = i < static_cast<int>(planet.dirZ.size()) ? planet.dirZ[i] : 0.0;
          const double lonDeg = std::atan2(dy, dx) * (180.0 / std::numbers::pi);
          const double latDeg = std::asin(std::clamp(dz, -1.0, 1.0)) * (180.0 / std::numbers::pi);
          out[i] = EvalExpr(ce, a ? (*a)[i] : 0.0, b ? (*b)[i] : 0.0, c ? (*c)[i] : 0.0, d ? (*d)[i] : 0.0, p1, p2, lonDeg, latDeg);
        }
      }
      latestKey = nid + ":out";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "ResponseCurve")
    {
      const auto* fIn = getIn(nid, "field");
      const std::string mode = GetStringParam(gn, def, "mode", "bell");
      const double mn = GetDoubleParam(gn, def, "min_val", 0.0);
      const double ol = GetDoubleParam(gn, def, "opt_low", 0.25);
      const double oh = GetDoubleParam(gn, def, "opt_high", 0.75);
      const double mx = GetDoubleParam(gn, def, "max_val", 1.0);
      std::vector<double> out(n, 0.0);
      if (fIn)
      {
        for (int i = 0; i < n; ++i)
          out[i] = EvalResponseCurve((*fIn)[i], mode, mn, ol, oh, mx);
      }
      latestKey = nid + ":fitness";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "ClampRemap")
    {
      const auto* fIn = getIn(nid, "field");
      const double inMin = GetDoubleParam(gn, def, "in_min", 0.0);
      const double inMax = GetDoubleParam(gn, def, "in_max", 1.0);
      const double gamma = std::clamp(GetDoubleParam(gn, def, "gamma", 1.0), 0.15, 6.0);
      const double outMin = GetDoubleParam(gn, def, "out_min", 0.0);
      const double outMax = GetDoubleParam(gn, def, "out_max", 1.0);
      const bool sm = GetBoolParam(gn, def, "smooth", true);
      const double denom = (std::abs(inMax - inMin) < 1e-6) ? 1.0 : (inMax - inMin);
      std::vector<double> out(n, outMin);
      if (fIn)
      {
        for (int i = 0; i < n; ++i)
        {
          double t = std::clamp(((*fIn)[i] - inMin) / denom, 0.0, 1.0);
          if (sm)
            t = t * t * (3.0 - 2.0 * t);
          t = std::pow(t, gamma);
          out[i] = outMin + t * (outMax - outMin);
        }
      }
      latestKey = nid + ":field";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "MaskBlend")
    {
      const auto* a = getIn(nid, "a");
      const auto* b = getIn(nid, "b");
      const auto* m = getIn(nid, "mask");
      const bool inv = GetBoolParam(gn, def, "invert_mask", false);
      const double bias = GetDoubleParam(gn, def, "bias", 0.0);
      const double gain = GetDoubleParam(gn, def, "gain", 1.0);
      std::vector<double> out(n, 0.0);
      for (int i = 0; i < n; ++i)
      {
        const double va = a ? (*a)[i] : 0.0;
        const double vb = b ? (*b)[i] : 0.0;
        double t = m ? std::clamp((*m)[i] * gain + bias, 0.0, 1.0) : 0.5;
        if (inv)
          t = 1.0 - t;
        out[i] = va * (1.0 - t) + vb * t;
      }
      latestKey = nid + ":out";
      res.nodeOutputs[latestKey] = std::move(out);
    }
    else if (gn.type == "OutputSuitability")
    {
      auto it = inEdge.find(nid + ":suitability");
      if (it != inEdge.end())
        outSuitKey = it->second.fromNode + ":" + it->second.fromPin;
      res.outputWeight = std::max(0.0, GetDoubleParam(gn, def, "weight", 1.0));
      res.outputCoherence = std::clamp(GetDoubleParam(gn, def, "coherence", 1.0), 0.0, 3.0);
      res.outputDomain = GetStringParam(gn, def, "domain", "land");
      res.hasWeightOverride = true;
      res.hasCoherenceOverride = true;
    }

    const auto tN1 = std::chrono::steady_clock::now();
    res.nodeTimingsMs[nid] = std::chrono::duration<double, std::milli>(tN1 - tN0).count();
  }

  const std::string chosenKey = (!outSuitKey.empty() && res.nodeOutputs.count(outSuitKey)) ? outSuitKey : latestKey;
  res.suitability.assign(n, 0.0);
  if (!chosenKey.empty() && res.nodeOutputs.count(chosenKey))
  {
    const auto& src = res.nodeOutputs.at(chosenKey);
    const bool allowOcean = (res.outputDomain == "ocean" || res.outputDomain == "any");
    const bool allowLand = (res.outputDomain != "ocean");
    for (int i = 0; i < n; ++i)
    {
      const bool okDomain = isLandCell(i) ? allowLand : allowOcean;
      res.suitability[i] = okDomain ? std::clamp(src[i], 0.0, 1.0) : 0.0;
    }
  }
  res.ok = true;
  const auto tEnd = std::chrono::steady_clock::now();
  res.evalMs = std::chrono::duration<double, std::milli>(tEnd - tStart).count();
  return res;
}

SurfaceGridResult RuleGraphEngine::EvaluateSurfaceGrid(const std::string& graphJson,
                                                       int stride,
                                                       const std::vector<SurfaceContextSample>& samples,
                                                       std::uint64_t seed,
                                                       bool keepNodeOutputs)
{
  const auto tStart = std::chrono::steady_clock::now();
  SurfaceGridResult res{};
  const int n = static_cast<int>(samples.size());
  if (n <= 0 || stride <= 0)
  {
    res.errors.push_back("Empty surface sample grid.");
    return res;
  }

  const auto cachedPtr = GetOrCompileCachedGraph(graphJson);
  if (!cachedPtr)
    return res;
  const ParsedGraph& pg = cachedPtr->pg;
  const ValidationResult& vr = cachedPtr->vr;

  res.errors = vr.errors;
  res.warnings = vr.warnings;
  if (!vr.ok)
    return res;

  std::unordered_map<std::string, GraphEdge> inEdge;
  for (const auto& e : pg.edges)
    inEdge[e.toNode + ":" + e.toPin] = e;

  std::unordered_map<std::string, std::vector<double>> outputs;
  auto getIn = [&](const std::string& nid, const std::string& pin) -> const std::vector<double>*
  {
    auto it = inEdge.find(nid + ":" + pin);
    if (it == inEdge.end())
      return nullptr;
    auto sit = outputs.find(it->second.fromNode + ":" + it->second.fromPin);
    return sit != outputs.end() ? &sit->second : nullptr;
  };

  res.stride = stride;
  res.surfR.assign(n, 0.30f);
  res.surfG.assign(n, 0.56f);
  res.surfB.assign(n, 0.32f);
  res.shoreR.assign(n, 0.82f);
  res.shoreG.assign(n, 0.74f);
  res.shoreB.assign(n, 0.52f);
  res.waterR.assign(n, 0.11f);
  res.waterG.assign(n, 0.48f);
  res.waterB.assign(n, 0.68f);
  res.soilDepthM.assign(n, 0.85f);
  res.rockExposure.assign(n, 0.0f);
  res.wetness.assign(n, 0.0f);
  res.snowBias.assign(n, 0.0f);
  res.vegCover.assign(n, 0.65f);
  res.groundFabricId.assign(n, 0);

  bool sawOutput = false;
  for (const auto& nid : vr.topoOrder)
  {
    const auto& gn = pg.nodes[pg.nodeIndex.at(nid)];
    const auto* def = FindNodeDef(gn.type);
    if (!def)
      continue;

    if (gn.type == "InputSurfaceContext")
    {
      auto fillField = [&](const char* pin, auto getter)
      {
        std::vector<double> v(n, 0.0);
        for (int i = 0; i < n; ++i)
          v[i] = getter(samples[i]);
        outputs[nid + ":" + pin] = std::move(v);
      };
      fillField("local_elev_m", [](const SurfaceContextSample& s) { return s.localElevM; });
      fillField("local_temp_c", [](const SurfaceContextSample& s) { return s.localTempC; });
      fillField("precip_m", [](const SurfaceContextSample& s) { return s.precipM; });
      fillField("slope_deg", [](const SurfaceContextSample& s) { return s.slopeDeg; });
      fillField("aspect_sun", [](const SurfaceContextSample& s) { return s.aspectSun; });
      fillField("tpi_local", [](const SurfaceContextSample& s) { return s.tpiLocalM; });
      fillField("river_mask", [](const SurfaceContextSample& s) { return s.riverMask; });
      fillField("valley_mask", [](const SurfaceContextSample& s) { return s.valleyMask; });
      fillField("ice_mask", [](const SurfaceContextSample& s) { return s.iceMask; });
      fillField("snowline_m", [](const SurfaceContextSample& s) { return s.snowlineM; });
      fillField("talus_mask", [](const SurfaceContextSample& s) { return s.talusMask; });
      fillField("flow_mask", [](const SurfaceContextSample& s) { return s.flowMask; });
      fillField("weathering", [](const SurfaceContextSample& s) { return s.weathering01; });
      fillField("coastal_dist", [](const SurfaceContextSample& s) { return s.coastalDistNorm; });
    }
    else if (gn.type == "NoiseFbm2D" || gn.type == "NoiseRidged2D" || gn.type == "NoiseBillow2D")
    {
      const auto* ampMod = getIn(nid, "amp_mod");
      const auto* freqMod = getIn(nid, "freq_mod");
      const double freq = GetDoubleParam(gn, def, "freq", 0.008);
      const int octaves = std::clamp(GetIntParam(gn, def, "octaves", 3), 1, 8);
      const double lac = GetDoubleParam(gn, def, "lacunarity", 2.0);
      const double gain = GetDoubleParam(gn, def, "gain", 0.5);
      const double amp = GetDoubleParam(gn, def, "amp", 1.0);
      const std::uint64_t ns = HashU64(seed ^ static_cast<std::uint64_t>(GetIntParam(gn, def, "seed_offset", 11) * 10007LL));
      Derivia::Math::FractalParameters fp{};
      fp.octaves = octaves;
      fp.lacunarity = lac;
      fp.gain = gain;
      std::vector<double> out(n, 0.0);
      const bool isRidged = (gn.type == "NoiseRidged2D");
      const bool isBillow = (gn.type == "NoiseBillow2D");
      const double ridgePow = isRidged ? GetDoubleParam(gn, def, "power", 1.5) : 1.0;
      for (int i = 0; i < n; ++i)
      {
        const double fEff = freq * (freqMod ? std::clamp((*freqMod)[i], 0.1, 8.0) : 1.0);
        const double aEff = amp * (ampMod ? (*ampMod)[i] : 1.0);
        double v = 0.0;
        if (isRidged)
          v = std::pow(std::max(0.0, Derivia::Math::Ridged2D(samples[i].wx * fEff, samples[i].wz * fEff, ns, fp)), ridgePow);
        else if (isBillow)
          v = std::abs(Derivia::Math::Fbm2D(samples[i].wx * fEff, samples[i].wz * fEff, ns, fp));
        else
          v = Derivia::Math::Fbm2D(samples[i].wx * fEff, samples[i].wz * fEff, ns, fp);
        out[i] = v * aEff;
      }
      outputs[nid + ":value"] = std::move(out);
    }
    else if (gn.type == "MathCombine")
    {
      const auto* a = getIn(nid, "a");
      const auto* b = getIn(nid, "b");
      const std::string op = GetStringParam(gn, def, "op", "add");
      const double w = GetDoubleParam(gn, def, "weight", 1.0);
      const double bias = GetDoubleParam(gn, def, "bias", 0.0);
      std::vector<double> out(n, 0.0);
      for (int i = 0; i < n; ++i)
      {
        const double va = a ? (*a)[i] : 0.0;
        const double vb = b ? (*b)[i] : 0.0;
        double r = va;
        if (op == "add")
          r = va + vb * w;
        else if (op == "sub")
          r = va - vb * w;
        else if (op == "mul")
          r = va * (b ? vb : 1.0) * w;
        else if (op == "min")
          r = std::min(va, vb);
        else if (op == "max")
          r = std::max(va, vb);
        else if (op == "lerp")
          r = va + (vb - va) * std::clamp(w, 0.0, 1.0);
        out[i] = r + bias;
      }
      outputs[nid + ":out"] = std::move(out);
    }
    else if (gn.type == "CustomExpr")
    {
      const auto* a = getIn(nid, "a");
      const auto* b = getIn(nid, "b");
      const auto* c = getIn(nid, "c");
      const auto* d = getIn(nid, "d");
      const std::string expr = GetStringParam(gn, def, "expr", "a + b * p1");
      const double p1 = GetDoubleParam(gn, def, "p1", 1.0);
      const double p2 = GetDoubleParam(gn, def, "p2", 0.0);
      std::vector<double> out(n, 0.0);
      CompiledExpr ce;
      std::string exprErr;
      if (CompileExpr(expr, ce, exprErr))
      {
        for (int i = 0; i < n; ++i)
          out[i] = EvalExpr(ce, a ? (*a)[i] : 0.0, b ? (*b)[i] : 0.0, c ? (*c)[i] : 0.0, d ? (*d)[i] : 0.0, p1, p2, samples[i].wx, samples[i].wz);
      }
      outputs[nid + ":out"] = std::move(out);
    }
    else if (gn.type == "ResponseCurve")
    {
      const auto* fIn = getIn(nid, "field");
      const std::string mode = GetStringParam(gn, def, "mode", "bell");
      const double mn = GetDoubleParam(gn, def, "min_val", 0.0);
      const double ol = GetDoubleParam(gn, def, "opt_low", 0.25);
      const double oh = GetDoubleParam(gn, def, "opt_high", 0.75);
      const double mx = GetDoubleParam(gn, def, "max_val", 1.0);
      std::vector<double> out(n, 0.0);
      if (fIn)
      {
        for (int i = 0; i < n; ++i)
          out[i] = EvalResponseCurve((*fIn)[i], mode, mn, ol, oh, mx);
      }
      outputs[nid + ":fitness"] = std::move(out);
    }
    else if (gn.type == "ClampRemap")
    {
      const auto* fIn = getIn(nid, "field");
      const double inMin = GetDoubleParam(gn, def, "in_min", 0.0);
      const double inMax = GetDoubleParam(gn, def, "in_max", 1.0);
      const double gamma = std::clamp(GetDoubleParam(gn, def, "gamma", 1.0), 0.15, 6.0);
      const double outMin = GetDoubleParam(gn, def, "out_min", 0.0);
      const double outMax = GetDoubleParam(gn, def, "out_max", 1.0);
      const bool sm = GetBoolParam(gn, def, "smooth", true);
      const double denom = (std::abs(inMax - inMin) < 1e-6) ? 1.0 : (inMax - inMin);
      std::vector<double> out(n, outMin);
      if (fIn)
      {
        for (int i = 0; i < n; ++i)
        {
          double t = std::clamp(((*fIn)[i] - inMin) / denom, 0.0, 1.0);
          if (sm)
            t = t * t * (3.0 - 2.0 * t);
          t = std::pow(t, gamma);
          out[i] = outMin + t * (outMax - outMin);
        }
      }
      outputs[nid + ":field"] = std::move(out);
    }
    else if (gn.type == "MaskBlend")
    {
      const auto* a = getIn(nid, "a");
      const auto* b = getIn(nid, "b");
      const auto* m = getIn(nid, "mask");
      const bool inv = GetBoolParam(gn, def, "invert_mask", false);
      const double bias = GetDoubleParam(gn, def, "bias", 0.0);
      const double gain = GetDoubleParam(gn, def, "gain", 1.0);
      std::vector<double> out(n, 0.0);
      for (int i = 0; i < n; ++i)
      {
        const double va = a ? (*a)[i] : 0.0;
        const double vb = b ? (*b)[i] : 0.0;
        double t = m ? std::clamp((*m)[i] * gain + bias, 0.0, 1.0) : 0.5;
        if (inv)
          t = 1.0 - t;
        out[i] = va * (1.0 - t) + vb * t;
      }
      outputs[nid + ":out"] = std::move(out);
    }
    else if (gn.type == "OutputSurface")
    {
      sawOutput = true;
      const auto* vegIn = getIn(nid, "veg_cover");
      const auto* dryIn = getIn(nid, "dry_blend");
      const auto* wetIn = getIn(nid, "wetness");
      const auto* rockIn = getIn(nid, "rock_exposure");
      const auto* soilIn = getIn(nid, "soil_depth");
      const auto* snowIn = getIn(nid, "snow_bias");
      const auto* turbIn = getIn(nid, "water_turbidity");

      const float vegR = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "veg_r", 0.26), 0.0, 1.0));
      const float vegG = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "veg_g", 0.56), 0.0, 1.0));
      const float vegB = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "veg_b", 0.30), 0.0, 1.0));
      const float dryR = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "dry_r", 0.62), 0.0, 1.0));
      const float dryG = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "dry_g", 0.54), 0.0, 1.0));
      const float dryB = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "dry_b", 0.40), 0.0, 1.0));
      const float wetR = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "wet_r", 0.18), 0.0, 1.0));
      const float wetG = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "wet_g", 0.34), 0.0, 1.0));
      const float wetB = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "wet_b", 0.24), 0.0, 1.0));
      const float shR = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "shore_r", 0.82), 0.0, 1.0));
      const float shG = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "shore_g", 0.74), 0.0, 1.0));
      const float shB = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "shore_b", 0.52), 0.0, 1.0));
      const float wtR = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "water_r", 0.11), 0.0, 1.0));
      const float wtG = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "water_g", 0.48), 0.0, 1.0));
      const float wtB = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "water_b", 0.68), 0.0, 1.0));
      const float tbR = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "turbid_r", 0.26), 0.0, 1.0));
      const float tbG = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "turbid_g", 0.44), 0.0, 1.0));
      const float tbB = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "turbid_b", 0.36), 0.0, 1.0));
      const int fabricId = std::clamp(GetIntParam(gn, def, "ground_fabric_id", 0), 0, 7);
      const float soilBase = static_cast<float>(std::clamp(GetDoubleParam(gn, def, "soil_base_m", 0.85), 0.0, 4.0));

      for (int i = 0; i < n; ++i)
      {
        const float veg = vegIn ? static_cast<float>(std::clamp((*vegIn)[i], 0.0, 1.0)) : 0.75f;
        const float dry = dryIn ? static_cast<float>(std::clamp((*dryIn)[i], 0.0, 1.0)) : 0.0f;
        const float wet = wetIn ? static_cast<float>(std::clamp((*wetIn)[i], 0.0, 1.0)) : 0.0f;
        const float rock = rockIn ? static_cast<float>(std::clamp((*rockIn)[i], -0.5, 0.5)) : 0.0f;
        const float soil = soilIn ? static_cast<float>(std::clamp((*soilIn)[i], 0.0, 4.0)) : (soilBase * (0.30f + 0.70f * veg));
        const float snb = snowIn ? static_cast<float>(std::clamp((*snowIn)[i], -0.5, 0.5)) : 0.0f;
        const float turb = turbIn ? static_cast<float>(std::clamp((*turbIn)[i], 0.0, 1.0)) : 0.0f;

        float cr = dryR * (1.0f - veg) + vegR * veg;
        float cg = dryG * (1.0f - veg) + vegG * veg;
        float cb = dryB * (1.0f - veg) + vegB * veg;
        if (dryIn)
        {
          cr = cr * (1.0f - dry) + dryR * dry;
          cg = cg * (1.0f - dry) + dryG * dry;
          cb = cb * (1.0f - dry) + dryB * dry;
        }
        const float wm = wet * 0.72f;
        cr = cr * (1.0f - wm) + wetR * wm;
        cg = cg * (1.0f - wm) + wetG * wm;
        cb = cb * (1.0f - wm) + wetB * wm;

        res.surfR[i] = cr;
        res.surfG[i] = cg;
        res.surfB[i] = cb;
        res.shoreR[i] = shR;
        res.shoreG[i] = shG;
        res.shoreB[i] = shB;
        res.waterR[i] = wtR * (1.0f - turb) + tbR * turb;
        res.waterG[i] = wtG * (1.0f - turb) + tbG * turb;
        res.waterB[i] = wtB * (1.0f - turb) + tbB * turb;
        res.soilDepthM[i] = soil;
        res.rockExposure[i] = rock;
        res.wetness[i] = wet;
        res.snowBias[i] = snb;
        res.vegCover[i] = veg;
        res.groundFabricId[i] = fabricId;
      }
    }
  }

  if (keepNodeOutputs)
    res.nodeOutputs = std::move(outputs);
  res.ok = sawOutput;
  if (!sawOutput)
    res.errors.push_back("Surface graph missing OutputSurface node.");
  const auto tEnd = std::chrono::steady_clock::now();
  res.evalMs = std::chrono::duration<double, std::milli>(tEnd - tStart).count();
  return res;
}
} // namespace Derivia::WorldGen
