#include "DeriviaCore/WorldGen/FloraMorphology.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
namespace
{
using Json = nlohmann::json;

std::uint64_t HashStr64(const std::string& s)
{
  std::uint64_t h = 0xcbf29ce484222325ULL;
  for (unsigned char c : s)
  {
    h ^= static_cast<std::uint64_t>(c);
    h *= 0x100000001b3ULL;
  }
  return h;
}
} // namespace

namespace
{
std::string RgbToHex(const std::array<float, 3>& c)
{
  char buf[8];
  auto ch = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", ch(c[0]), ch(c[1]), ch(c[2]));
  return buf;
}

bool HasAny(const std::vector<std::string>& v, std::initializer_list<const char*> keys)
{
  for (const auto* k : keys)
    if (std::find(v.begin(), v.end(), k) != v.end())
      return true;
  return false;
}

bool IdHasAny(const std::string& id, std::initializer_list<const char*> keys)
{
  for (const auto* k : keys)
    if (id.find(k) != std::string::npos)
      return true;
  return false;
}
} // namespace

std::string FloraMorphologyEngine::BuildFallbackGraphJson(const FloraFallbackSpec& spec)
{
  const double h = std::clamp(spec.heightM, 0.20, 42.0);
  const std::string bark = RgbToHex(spec.trunkRgb);
  const std::string leaf = RgbToHex(spec.foliageRgb);
  const std::string tip = RgbToHex(spec.accentRgb);
  const std::string& id = spec.id;
  const std::string& g = spec.grammar;
  const bool marine = HasAny(spec.tags, { "marine", "ocean" });
  const bool flowering = HasAny(spec.functionalGroups, { "ornamental_flower", "nectar_honey" });
  const bool fruiting = HasAny(spec.functionalGroups, { "fruit", "nut_crop" });
  const std::uint64_t seedBase = HashStr64(spec.id) % 90000ULL;
  auto seedOf = [&](int salt) { return static_cast<int>((seedBase + static_cast<std::uint64_t>(salt) * 97ULL) % 99999ULL); };
  // Per-species subtle variation in [0, 1] so sibling species within the same archetype still vary organically
  auto spU = [&](int salt) { return static_cast<double>((HashStr64(spec.id + "#" + std::to_string(salt)) % 1000ULL)) / 1000.0; };

  Json nodes = Json::array();
  Json edges = Json::array();
  auto addNode = [&](const std::string& nid, const std::string& type, Json params)
  { nodes.push_back({ { "id", nid }, { "type", type }, { "x", 40 + 280 * static_cast<int>(nodes.size()) }, { "y", 80 }, { "params", std::move(params) } }); };
  auto link = [&](const std::string& a, const std::string& ap, const std::string& b, const std::string& bp)
  { edges.push_back({ { "from_node", a }, { "from_pin", ap }, { "to_node", b }, { "to_pin", bp } }); };

  std::string skel = "skel";
  std::string foliageShape = "leaf_cluster";
  std::string attach = "tips";
  double foliageSize = std::max(0.25, 0.22 * h);
  double aspect = 0.72;
  double density = 1.0;
  std::string accentShape;
  double accentSize = std::clamp(0.05 * h, 0.08, 0.36);
  int accentCount = 1;
  std::string accentCol = tip;
  std::string secondFoliageShape;
  std::string secondFoliageAttach = "tips";
  double secondFoliageSize = 0.5;
  double secondFoliageAspect = 1.0;
  bool noFoliage = false;

  // =========================================================================
  // 1. MARINE SPECIES (Coral, Kelp, Seagrass)
  // =========================================================================
  if (marine && IdHasAny(id, { "red_coral" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A][-A]" },
              { "iterations", 3 },
              { "step_length", std::max(0.25, h * 0.35) },
              { "length_decay", 0.76 },
              { "base_radius", std::max(0.05, h * 0.09) },
              { "radius_decay", 0.72 },
              { "angle_deg", 36.0 },
              { "roll_deg", 128.0 },
              { "tropism", 0.20 },
              { "gnarl", 0.14 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "coral_fan";
    attach = "tips";
    foliageSize = std::max(0.25, 0.32 * h);
    aspect = 0.95;
    density = 0.75;
  }
  else if (marine && (g == "fungi_cluster" || IdHasAny(id, { "coral" })))
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", 0.8 },
              { "base_radius", 0.16 },
              { "top_radius", 0.09 },
              { "buttress_flare", 1.45 },
              { "steps", 3 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "coral_fan";
    attach = "apex";
    foliageSize = std::max(0.45, 0.95 * h);
    aspect = 1.15;
  }
  else if (marine && IdHasAny(id, { "seagrass" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 11 },
              { "clump_radius_m", 0.45 },
              { "height_m", std::max(0.5, h) },
              { "height_variance", 0.30 },
              { "base_radius", 0.025 },
              { "top_radius", 0.01 },
              { "splay_angle_deg", 24.0 },
              { "arch_droop", 0.32 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "kelp_ribbon";
    attach = "tips";
    foliageSize = std::max(0.25, 0.35 * h);
    aspect = 1.25;
  }
  else if (marine)
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 4 },
              { "clump_radius_m", 0.45 },
              { "height_m", std::max(1.2, h) },
              { "height_variance", 0.22 },
              { "base_radius", 0.08 },
              { "top_radius", 0.03 },
              { "splay_angle_deg", 12.0 },
              { "arch_droop", 0.08 },
              { "steps", 6 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "kelp_ribbon";
    attach = "nodes";
    foliageSize = std::max(0.35, 0.18 * h);
    aspect = 1.35;
    accentShape = "glow_pod";
    accentSize = std::clamp(0.025 * h, 0.08, 0.22);
    accentCount = 1;
  }
  // =========================================================================
  // 2. DEADWOOD / SNAGS (No Foliage -- Gnarled Weathered Skeletons)
  // =========================================================================
  else if (g == "vine_deadwood" || HasAny(spec.tags, { "deadwood" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.6)->F[+&A][-&A]; A(0.4)->F[+A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.4, h * 0.42) },
              { "length_decay", 0.72 },
              { "base_radius", std::max(0.10, 0.07 * h) },
              { "radius_decay", 0.66 },
              { "angle_deg", 42.0 },
              { "roll_deg", 112.0 },
              { "tropism", -0.18 },
              { "gnarl", 0.34 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", tip } });
    noFoliage = true;
    if (IdHasAny(id, { "mossy", "ivy", "liana" }))
    {
      noFoliage = false;
      foliageShape = "hanging_vine";
      attach = "tips";
      foliageSize = std::max(0.4, 0.35 * h);
      aspect = 1.1;
    }
    else if (IdHasAny(id, { "lichen" }))
    {
      accentShape = "spore_cap";
      accentSize = std::clamp(0.08 * h, 0.12, 0.35);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 3. CONIFERS -- 6 DISTINCT SILHOUETTES (Spruce/Fir, Gnarled Pine, Pagoda Cedar,
  //    Araucaria Candelabra, Giant Fluted Redwood, Swamp Buttress Cypress)
  // =========================================================================
  else if (IdHasAny(id, { "araucaria" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.0, h) },
              { "base_radius", 0.08 + 0.025 * h },
              { "top_radius", 0.08 + 0.008 * h },
              { "buttress_flare", 1.32 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.04 },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 6 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.48 },
              { "end_frac", 0.96 },
              { "length_m", std::max(1.2, 0.24 * h) },
              { "pitch_deg", 68.0 },
              { "droop", -0.22 },
              { "radius_scale", 0.42 },
              { "twig_split", false },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", skel, "skeleton");
    foliageShape = "needle_plume";
    attach = "tips";
    foliageSize = std::max(0.6, 0.11 * h);
    aspect = 0.65;
  }
  else if (IdHasAny(id, { "scots_pine", "bristlecone", "korean_pine" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(1.5, h * 0.62) },
              { "base_radius", 0.08 + 0.032 * h },
              { "top_radius", 0.05 + 0.016 * h },
              { "buttress_flare", 1.38 },
              { "profile_mode", "gnarled_twist" },
              { "bend_amp", 0.34 + 0.16 * spU(2) },
              { "spiral_turns", 0.28 },
              { "steps", 7 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", tip } });
    addNode("cr",
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+A]/>[-&A]; A(0.35)->F[+&A]/>A" },
              { "iterations", 2 },
              { "step_length", std::max(0.6, h * 0.20) },
              { "length_decay", 0.78 },
              { "base_radius", 0.06 + 0.014 * h },
              { "radius_decay", 0.72 },
              { "angle_deg", 46.0 },
              { "roll_deg", 126.0 },
              { "tropism", 0.06 },
              { "gnarl", 0.28 },
              { "envelope_shape", "umbrella" },
              { "envelope_radius_m", std::max(1.8, 0.38 * h) },
              { "segments", 5 },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel, "SkeletonMerge", { { "offset_y_m", h * 0.56 }, { "scale_b", 1.0 } });
    link("tr", "skeleton", skel, "a");
    link("cr", "skeleton", skel, "b");
    foliageShape = "needle_plume";
    attach = "tips";
    foliageSize = std::max(0.65, 0.18 * h);
    aspect = 0.58;
    accentShape = "cone_fruit";
    accentSize = std::clamp(0.02 * h, 0.12, 0.28);
  }
  else if (IdHasAny(id, { "atlas_cedar", "hinoki", "kauri" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.0, h) },
              { "base_radius", 0.08 + 0.030 * h },
              { "top_radius", 0.05 + 0.008 * h },
              { "buttress_flare", 1.42 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.08 + 0.06 * spU(3) },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 5 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.42 },
              { "end_frac", 0.96 },
              { "length_m", std::max(1.2, 0.28 * h) },
              { "pitch_deg", 74.0 },
              { "droop", 0.04 },
              { "radius_scale", 0.44 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", skel, "skeleton");
    foliageShape = "pagoda_tier";
    attach = "tips";
    foliageSize = std::max(0.7, 0.16 * h);
    aspect = 0.46;
  }
  else if (g == "giant_redwood_spire" || IdHasAny(id, { "redwood", "sequoia", "sugi", "taiwania", "sitka", "redcedar", "noble_fir" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(3.0, h) },
              { "base_radius", 0.14 + 0.032 * h },
              { "top_radius", 0.05 + 0.006 * h },
              { "buttress_flare", 1.65 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.04 },
              { "steps", 9 },
              { "segments", 8 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("br",
            "BranchWhorl",
            { { "tiers", 6 },
              { "branches_per_tier", 6 },
              { "start_frac", 0.44 + 0.14 * spU(1) },
              { "end_frac", 0.97 },
              { "length_m", std::max(1.2, 0.19 * h) },
              { "pitch_deg", 64.0 },
              { "droop", 0.16 },
              { "radius_scale", 0.36 },
              { "twig_split", false },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "buttress_fin" },
              { "count", 6 },
              { "start_height_frac", 0.22 },
              { "spread_m", std::clamp(0.10 * h, 1.0, 3.8) },
              { "radius_m", std::clamp(0.018 * h, 0.12, 0.42) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "br", "skeleton");
    link("br", "skeleton", skel, "skeleton");
    foliageShape = "layered_bough";
    attach = "branches";
    foliageSize = std::max(0.8, 0.21 * h);
    aspect = 0.64;
  }
  else if (g == "dawn_redwood_buttress")
  {
    const bool broadleafSwamp = IdHasAny(id, { "alder", "tupelo", "gum" });
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.0, h) },
              { "base_radius", 0.12 + 0.032 * h },
              { "top_radius", 0.05 + 0.008 * h },
              { "buttress_flare", 1.75 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.08 },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("br",
            "BranchWhorl",
            { { "tiers", 5 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.38 },
              { "end_frac", 0.95 },
              { "length_m", std::max(1.0, 0.24 * h) },
              { "pitch_deg", broadleafSwamp ? 52.0 : 62.0 },
              { "droop", 0.14 },
              { "radius_scale", 0.42 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "buttress_fin" },
              { "count", 7 },
              { "start_height_frac", 0.28 },
              { "spread_m", std::clamp(0.14 * h, 1.0, 3.4) },
              { "radius_m", std::clamp(0.016 * h, 0.10, 0.34) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "br", "skeleton");
    link("br", "skeleton", skel, "skeleton");
    foliageShape = broadleafSwamp ? "leaf_cluster" : "layered_bough";
    attach = broadleafSwamp ? "tips" : "branches";
    foliageSize = std::max(0.7, (broadleafSwamp ? 0.17 : 0.23) * h);
    aspect = 0.68;
    if (IdHasAny(id, { "bald_cypress", "pond_cypress", "swamp_cypress" }))
    {
      secondFoliageShape = "hanging_vine";
      secondFoliageAttach = "tips";
      secondFoliageSize = std::clamp(0.16 * h, 0.8, 2.8);
      secondFoliageAspect = 1.2;
    }
  }
  else if (g == "conifer_weber_penn")
  {
    const bool drooping = IdHasAny(id, { "norway_spruce", "larch", "hemlock" });
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(1.5, h) },
              { "base_radius", 0.06 + 0.025 * h },
              { "top_radius", 0.03 },
              { "buttress_flare", 1.28 },
              { "profile_mode", "taper" },
              { "bend_amp", 0.05 + 0.04 * spU(1) },
              { "steps", 8 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 6 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.24 },
              { "end_frac", 0.94 },
              { "length_m", std::max(0.8, 0.23 * h) },
              { "pitch_deg", drooping ? 72.0 : 58.0 },
              { "droop", drooping ? 0.36 : 0.14 },
              { "radius_scale", 0.40 },
              { "twig_split", false },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", skel, "skeleton");
    foliageShape = drooping ? "drooping_bough" : "layered_bough";
    attach = "branches";
    foliageSize = std::max(0.6, 0.24 * h);
    aspect = drooping ? 0.82 : 0.74;
    accentShape = "cone_fruit";
    accentSize = std::clamp(0.018 * h, 0.10, 0.24);
  }
  // =========================================================================
  // 4. PALMS, BANANA & MONOCOT TREES (4 Distinct Silhouettes)
  // =========================================================================
  else if (IdHasAny(id, { "banana", "travelers_palm" }))
  {
    const bool banana = IdHasAny(id, { "banana" });
    addNode(skel,
            "ClumpArray",
            { { "stem_count", banana ? 3 : 2 },
              { "clump_radius_m", 0.42 },
              { "height_m", std::max(1.5, h * 0.68) },
              { "height_variance", 0.18 },
              { "base_radius", std::clamp(0.05 * h, 0.14, 0.34) },
              { "top_radius", std::clamp(0.03 * h, 0.09, 0.22) },
              { "splay_angle_deg", 12.0 },
              { "arch_droop", 0.06 },
              { "internode_rings", true },
              { "steps", 5 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "banana_paddle";
    attach = "tips";
    foliageSize = std::max(0.9, 0.42 * h);
    aspect = 0.85;
    if (banana)
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.06 * h, 0.18, 0.36);
      accentCount = 2;
    }
  }
  else if (g == "palm_frond" && IdHasAny(id, { "fan_palm", "carnauba" }))
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(1.8, h * 0.86) },
              { "base_radius", 0.08 + 0.018 * h },
              { "top_radius", 0.06 + 0.012 * h },
              { "buttress_flare", 1.32 },
              { "profile_mode", "ringed_culm" },
              { "bend_amp", 0.16 + 0.14 * spU(1) },
              { "steps", 8 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "fan_palm_frond";
    attach = "apex";
    foliageSize = std::max(0.8, 0.30 * h);
    aspect = 0.95;
  }
  else if (g == "palm_frond" && IdHasAny(id, { "sago" }))
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(0.8, h * 0.55) },
              { "base_radius", 0.16 + 0.04 * h },
              { "top_radius", 0.14 + 0.03 * h },
              { "buttress_flare", 1.25 },
              { "profile_mode", "ringed_culm" },
              { "bend_amp", 0.06 },
              { "steps", 5 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "fern_frond";
    attach = "apex";
    foliageSize = std::max(0.7, 0.48 * h);
    aspect = 0.78;
  }
  else if (g == "palm_frond")
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(1.8, h * 0.88) },
              { "base_radius", 0.08 + 0.018 * h },
              { "top_radius", 0.05 + 0.010 * h },
              { "buttress_flare", 1.34 },
              { "profile_mode", "ringed_culm" },
              { "bend_amp", IdHasAny(id, { "royal_palm" }) ? 0.05 : (0.24 + 0.16 * spU(1)) },
              { "steps", 8 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "palm_frond";
    attach = "apex";
    foliageSize = std::max(0.8, 0.34 * h);
    aspect = 1.05;
    if (fruiting || IdHasAny(id, { "coconut", "date", "oil_palm", "sugar_palm" }))
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.035 * h, 0.16, 0.34);
      accentCount = 3;
    }
  }
  // =========================================================================
  // 5. BAMBOO GROVES, SUGARCANE & MAIZE (Multi-Stem Ringed Culms!)
  // =========================================================================
  else if (g == "bamboo_culm" && IdHasAny(id, { "maize", "sugarcane" }))
  {
    const bool maize = IdHasAny(id, { "maize" });
    addNode(skel,
            "ClumpArray",
            { { "stem_count", maize ? 5 : 9 },
              { "clump_radius_m", std::clamp(0.18 * h, 0.25, 0.75) },
              { "height_m", std::max(0.8, h) },
              { "height_variance", 0.14 },
              { "base_radius", maize ? 0.045 : 0.038 },
              { "top_radius", maize ? 0.022 : 0.020 },
              { "splay_angle_deg", maize ? 8.0 : 14.0 },
              { "arch_droop", 0.08 },
              { "internode_rings", true },
              { "steps", 6 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "broad_blade";
    attach = "nodes";
    foliageSize = std::max(0.35, 0.30 * h);
    aspect = 0.78;
    accentShape = maize ? "grain_tassel" : "grain_tassel";
    accentSize = std::clamp(0.08 * h, 0.14, 0.34);
    accentCount = 1;
  }
  else if (g == "bamboo_culm")
  {
    const bool tallGrove = (h >= 4.0);
    addNode(skel,
            "ClumpArray",
            { { "stem_count", tallGrove ? (12 + static_cast<int>(spU(1) * 4.0)) : (8 + static_cast<int>(spU(1) * 4.0)) },
              { "clump_radius_m", tallGrove ? std::clamp(0.22 * h, 1.45, 2.75) : std::clamp(0.18 * h, 0.45, 1.25) },
              { "height_m", std::max(1.2, h) },
              { "height_variance", 0.22 },
              { "base_radius", std::clamp(0.0085 * h, 0.032, 0.105) },
              { "top_radius", std::clamp(0.0030 * h, 0.012, 0.036) },
              { "splay_angle_deg", tallGrove ? (6.5 + 3.5 * spU(2)) : (11.0 + 6.0 * spU(2)) },
              { "arch_droop", tallGrove ? (0.10 + 0.06 * spU(3)) : (0.14 + 0.08 * spU(3)) },
              { "internode_rings", true },
              { "steps", 6 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "bamboo_tuft";
    attach = "nodes";
    foliageSize = tallGrove ? std::max(1.55, 0.24 * h) : std::max(0.55, 0.22 * h);
    aspect = 0.72;
  }
  // =========================================================================
  // 6. CACTI, AGAVES, YUCCAS & SUCCULENTS (4 Distinct Silhouettes)
  // =========================================================================
  else if (IdHasAny(id, { "joshua_tree" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FFA" },
              { "rule_1", "A->F[+A][-A]/>[&A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.6, h * 0.30) },
              { "length_decay", 0.80 },
              { "base_radius", std::clamp(0.055 * h, 0.14, 0.36) },
              { "radius_decay", 0.78 },
              { "angle_deg", 46.0 },
              { "roll_deg", 125.0 },
              { "tropism", 0.16 },
              { "gnarl", 0.20 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "agave_sword";
    attach = "apex";
    foliageSize = std::max(0.45, 0.18 * h);
    aspect = 1.05;
    // Also put spiky rosettes on all tips
    attach = "tips";
    foliageShape = "agave_sword";
    secondFoliageShape = "crystal_shard";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.35, 0.14 * h);
    secondFoliageAspect = 1.1;
  }
  else if (IdHasAny(id, { "agave", "aloe", "yucca" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 16 },
              { "layers", 3 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::clamp(0.45 * h, 0.25, 1.4) },
              { "height_m", std::clamp(0.28 * h, 0.12, 0.75) },
              { "pitch_inner_deg", 72.0 },
              { "pitch_outer_deg", 18.0 },
              { "stem_radius", std::clamp(0.08 * h, 0.05, 0.22) },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "agave_sword";
    attach = "tips";
    foliageSize = std::max(0.32, 0.65 * h);
    aspect = 1.35;
    if (IdHasAny(id, { "yucca" }))
    {
      accentShape = "flower_spike";
      accentSize = std::clamp(0.14 * h, 0.12, 0.35);
      accentCount = 1;
    }
  }
  else if (IdHasAny(id, { "golden_barrel" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 6 },
              { "layers", 1 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.18, 0.38 * h) },
              { "height_m", std::max(0.12, 0.22 * h) },
              { "pitch_inner_deg", 82.0 },
              { "pitch_outer_deg", 60.0 },
              { "stem_radius", std::max(0.14, 0.34 * h) },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "cushion_dome";
    attach = "apex";
    foliageSize = std::max(0.35, 0.62 * h);
    aspect = 1.15;
    accentShape = "blossom";
    accentSize = std::clamp(0.14 * h, 0.08, 0.24);
    accentCount = 3;
  }
  else if (g == "cactus_columnar" && IdHasAny(id, { "organ_pipe", "senita", "blue_torch", "trichocereus", "candelabra" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 5 + static_cast<int>(spU(1) * 4.0) },
              { "clump_radius_m", std::clamp(0.16 * h, 0.28, 0.95) },
              { "height_m", std::max(1.0, h) },
              { "height_variance", 0.28 },
              { "base_radius", std::clamp(0.055 * h, 0.09, 0.26) },
              { "top_radius", std::clamp(0.048 * h, 0.08, 0.22) },
              { "splay_angle_deg", 15.0 },
              { "arch_droop", -0.10 },
              { "steps", 5 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "succulent_pad";
    attach = "tips";
    foliageSize = std::max(0.24, 0.14 * h);
    aspect = 1.45;
    density = 0.65;
    accentShape = "blossom";
    accentSize = std::clamp(0.045 * h, 0.10, 0.24);
  }
  else if (g == "cactus_columnar")
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(1.2, h) },
              { "base_radius", 0.08 + 0.048 * h },
              { "top_radius", 0.07 + 0.038 * h },
              { "buttress_flare", 1.15 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.04 },
              { "steps", 6 },
              { "segments", 8 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "succulent_pad";
    attach = "branches";
    foliageSize = std::max(0.32, 0.24 * h);
    aspect = 1.65;
    density = 0.72;
    accentShape = "blossom";
    accentSize = std::clamp(0.045 * h, 0.10, 0.25);
    accentCount = 2;
  }
  // =========================================================================
  // 7. CEREALS, REEDS, CATTAILS, PAPYRUS & GRASSES (5 Distinct Silhouettes)
  // =========================================================================
  else if (g == "wetland_reed" && (HasAny(spec.functionalGroups, { "cereal_grain" }) || IdHasAny(id, { "wheat", "rice", "barley", "oat", "millet" })))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 13 },
              { "clump_radius_m", std::clamp(0.30 * h, 0.18, 0.55) },
              { "height_m", std::max(0.4, h * 0.85) },
              { "height_variance", 0.18 },
              { "base_radius", 0.016 },
              { "top_radius", 0.008 },
              { "splay_angle_deg", 18.0 },
              { "arch_droop", 0.26 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "cereal_ear";
    attach = "tips";
    foliageSize = std::max(0.20, 0.26 * h);
    aspect = 1.25;
  }
  else if (g == "wetland_reed" && IdHasAny(id, { "cattail", "bulrush", "papyrus", "horsetail" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 10 },
              { "clump_radius_m", std::clamp(0.24 * h, 0.20, 0.65) },
              { "height_m", std::max(0.5, h * 0.90) },
              { "height_variance", 0.22 },
              { "base_radius", 0.022 },
              { "top_radius", 0.012 },
              { "splay_angle_deg", 12.0 },
              { "arch_droop", 0.06 },
              { "internode_rings", IdHasAny(id, { "horsetail" }) },
              { "steps", 5 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", leaf } });
    foliageShape = IdHasAny(id, { "papyrus" }) ? "fan_palm_frond" : "cattail_spike";
    attach = "tips";
    foliageSize = std::max(0.22, 0.24 * h);
    aspect = 1.15;
  }
  else if (g == "wetland_reed" && IdHasAny(id, { "iris", "leek", "arrowroot", "spinach" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 9 },
              { "clump_radius_m", 0.28 },
              { "height_m", std::max(0.35, h * 0.82) },
              { "height_variance", 0.20 },
              { "base_radius", 0.020 },
              { "top_radius", 0.010 },
              { "splay_angle_deg", 22.0 },
              { "arch_droop", 0.16 },
              { "steps", 3 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = IdHasAny(id, { "arrowroot" }) ? "banana_paddle" : "agave_sword";
    attach = "tips";
    foliageSize = std::max(0.24, 0.42 * h);
    aspect = 1.15;
    if (IdHasAny(id, { "iris", "leek" }))
    {
      accentShape = IdHasAny(id, { "iris" }) ? "blossom" : "flower_spike";
      accentSize = std::clamp(0.14 * h, 0.10, 0.26);
      accentCount = 1;
    }
  }
  else if (g == "wetland_reed")
  {
    // Reeds, pampas plume, cottongrass, pasture grasses
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 14 },
              { "clump_radius_m", std::clamp(0.28 * h, 0.20, 0.70) },
              { "height_m", std::max(0.35, h * 0.85) },
              { "height_variance", 0.26 },
              { "base_radius", 0.016 },
              { "top_radius", 0.008 },
              { "splay_angle_deg", 24.0 },
              { "arch_droop", 0.24 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "broad_blade";
    attach = "nodes";
    foliageSize = std::max(0.22, 0.34 * h);
    aspect = 0.85;
    accentShape = IdHasAny(id, { "cotton", "pampas", "reed" }) ? "grain_tassel" : "cereal_ear";
    if (accentShape == "cereal_ear")
      accentShape = "grain_tassel";
    accentSize = std::clamp(0.10 * h, 0.10, 0.28);
    accentCount = 1;
  }
  // =========================================================================
  // 8. AQUATIC LOTUS/WATERLILY, GIANT PADDLE LEAVES, CABBAGES & FERNS
  // =========================================================================
  else if (IdHasAny(id, { "lotus", "waterlily", "water_hyacinth" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 7 },
              { "layers", 1 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::clamp(0.75 * h, 0.45, 1.8) },
              { "height_m", 0.10 },
              { "pitch_inner_deg", 12.0 },
              { "pitch_outer_deg", 5.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "lily_pad";
    attach = "tips";
    foliageSize = std::max(0.35, 0.58 * h);
    aspect = 0.25;
    accentShape = "blossom";
    accentSize = std::clamp(0.24 * h, 0.14, 0.40);
    accentCount = 1;
  }
  else if (IdHasAny(id, { "taro", "elephant_ear", "alocasia", "monstera" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 8 },
              { "layers", 2 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::clamp(0.45 * h, 0.30, 1.4) },
              { "height_m", std::clamp(0.42 * h, 0.20, 1.0) },
              { "pitch_inner_deg", 62.0 },
              { "pitch_outer_deg", 26.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "banana_paddle";
    attach = "tips";
    foliageSize = std::max(0.40, 0.72 * h);
    aspect = 0.85;
  }
  else if (IdHasAny(id, { "cabbage", "sugar_beet" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 10 },
              { "layers", 2 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.22, 0.45 * h) },
              { "height_m", std::max(0.14, 0.30 * h) },
              { "pitch_inner_deg", 74.0 },
              { "pitch_outer_deg", 24.0 },
              { "stem_radius", 0.08 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "cushion_dome";
    attach = "apex";
    foliageSize = std::max(0.30, 0.65 * h);
    aspect = 0.75;
    secondFoliageShape = "leaf_cluster";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.22, 0.42 * h);
    secondFoliageAspect = 0.65;
  }
  else if (IdHasAny(id, { "pitcher_plant" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 8 },
              { "layers", 2 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.25, 0.40 * h) },
              { "height_m", std::max(0.30, 0.55 * h) },
              { "pitch_inner_deg", 60.0 },
              { "pitch_outer_deg", 28.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "pitcher_trap";
    attach = "tips";
    foliageSize = std::max(0.26, 0.42 * h);
    aspect = 1.25;
  }
  else if (g == "fern_rosette")
  {
    const bool treeFern = (h >= 2.2) || IdHasAny(id, { "tree_fern" });
    if (treeFern)
    {
      addNode(skel,
              "TrunkSpline",
              { { "height_m", std::max(1.2, h * 0.78) },
                { "base_radius", 0.14 + 0.025 * h },
                { "top_radius", 0.09 + 0.015 * h },
                { "buttress_flare", 1.25 },
                { "bend_amp", 0.22 },
                { "steps", 6 },
                { "segments", 6 },
                { "seed", seedOf(1) },
                { "bark_color", bark } });
      foliageShape = "fern_frond";
      attach = "apex";
      foliageSize = std::max(0.7, 0.55 * h);
      aspect = 0.90;
    }
    else
    {
      addNode(skel,
              "PhyllotaxisRosette",
              { { "leaf_count", 9 },
                { "layers", 2 },
                { "divergence_deg", 137.5 },
                { "radius_m", std::max(0.20, 0.45 * h) },
                { "height_m", std::max(0.12, 0.28 * h) },
                { "pitch_inner_deg", 65.0 },
                { "pitch_outer_deg", 22.0 },
                { "stem_radius", 0.05 },
                { "seed", seedOf(1) },
                { "bark_color", bark } });
      foliageShape = IdHasAny(id, { "orchid" }) ? "flower_rosette" : "fern_frond";
      attach = IdHasAny(id, { "orchid" }) ? "tips" : "apex";
      foliageSize = std::max(0.32, 0.85 * h);
      aspect = 0.88;
    }
  }
  // =========================================================================
  // 9. ALPINE CUSHIONS & MOSS HUMMOCKS
  // =========================================================================
  else if (g == "alpine_cushion")
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 6 },
              { "layers", 1 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.18, 0.55 * h) },
              { "height_m", std::max(0.08, 0.28 * h) },
              { "pitch_inner_deg", 45.0 },
              { "pitch_outer_deg", 15.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "cushion_dome";
    attach = "apex";
    foliageSize = std::max(0.32, 0.82 * h);
    aspect = 0.52;
    if (flowering || IdHasAny(id, { "campion", "edelweiss", "gentian", "saxifrage", "thrift", "strawberry", "clover", "heather", "crocus", "avens", "pennycress" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.14 * h, 0.07, 0.18);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 10. FUNGI CLUSTERS & RAFFLESIA (Multi-Stem Fairy-Ring Caps!)
  // =========================================================================
  else if (IdHasAny(id, { "rafflesia" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 5 },
              { "layers", 1 },
              { "divergence_deg", 72.0 },
              { "radius_m", 0.30 },
              { "height_m", 0.14 },
              { "pitch_inner_deg", 30.0 },
              { "pitch_outer_deg", 10.0 },
              { "stem_radius", 0.12 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "flower_rosette";
    attach = "apex";
    foliageSize = std::max(0.55, 1.15 * h);
    aspect = 0.38;
    accentShape = "sunflower_disc";
    accentSize = std::max(0.22, 0.42 * h);
    accentCount = 1;
  }
  else if (g == "fungi_cluster")
  {
    const bool coralFungus = IdHasAny(id, { "coral_fungus" });
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 5 + static_cast<int>(spU(1) * 3.0) },
              { "clump_radius_m", std::clamp(0.45 * h, 0.16, 0.65) },
              { "height_m", std::max(0.25, h * 0.78) },
              { "height_variance", 0.34 },
              { "base_radius", std::clamp(0.11 * h, 0.03, 0.18) },
              { "top_radius", std::clamp(0.06 * h, 0.02, 0.11) },
              { "splay_angle_deg", 18.0 },
              { "arch_droop", 0.10 },
              { "steps", 4 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", bark } });
    foliageShape = coralFungus ? "coral_fan" : "mushroom_cap";
    attach = "tips";
    foliageSize = std::max(0.16, 0.42 * h);
    aspect = IdHasAny(id, { "morel", "ink_cap" }) ? 1.15 : 0.56;
    if (IdHasAny(id, { "glowcap" }))
    {
      accentShape = "glow_pod";
      accentSize = std::clamp(0.10 * h, 0.06, 0.18);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 11. ICONIC SPECIALTY TREES (Baobab, Umbrella Acacia, Banyan, Mangrove,
  //     Weeping Willow, Multi-Stem Birch/Aspen, Sakura/Maple/Jacaranda,
  //     Emergent Buttressed Rainforest, Gnarled Olive/Cork, Orchards)
  // =========================================================================
  else if (IdHasAny(id, { "baobab" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(3.0, h * 0.72) },
              { "base_radius", 0.16 * h },
              { "top_radius", 0.11 * h },
              { "buttress_flare", 1.35 },
              { "profile_mode", "bottle_swollen" },
              { "bend_amp", 0.05 },
              { "steps", 7 },
              { "segments", 9 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("cr",
            "BranchWhorl",
            { { "tiers", 2 },
              { "branches_per_tier", 7 },
              { "start_frac", 0.84 },
              { "end_frac", 0.99 },
              { "length_m", std::max(1.5, 0.24 * h) },
              { "pitch_deg", 42.0 },
              { "droop", -0.10 },
              { "radius_scale", 0.26 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", "cr", "skeleton");
    skel = "cr";
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.7, 0.16 * h);
    aspect = 0.55;
    density = 0.85;
  }
  else if (IdHasAny(id, { "umbrella_acacia", "wattle_acacia", "dragons_blood", "frankincense" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FFA" },
              { "rule_1", "A->F[+A][-A]/>[&A]" },
              { "iterations", 3 },
              { "step_length", std::max(0.6, h * 0.25) },
              { "length_decay", 0.78 },
              { "base_radius", std::clamp(0.042 * h, 0.10, 0.52) },
              { "radius_decay", 0.70 },
              { "angle_deg", 44.0 },
              { "roll_deg", 122.0 },
              { "tropism", 0.08 },
              { "gnarl", 0.18 },
              { "envelope_shape", "umbrella" },
              { "envelope_radius_m", std::max(2.2, 0.62 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "canopy_umbrella";
    attach = "tips";
    foliageSize = std::max(0.7, 0.24 * h);
    aspect = 0.42;
  }
  else if (IdHasAny(id, { "banyan" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.5, h * 0.70) },
              { "base_radius", 0.075 * h },
              { "top_radius", 0.036 * h },
              { "buttress_flare", 1.68 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.12 },
              { "steps", 6 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("wh",
            "BranchWhorl",
            { { "tiers", 3 },
              { "branches_per_tier", 6 },
              { "start_frac", 0.55 },
              { "end_frac", 0.96 },
              { "length_m", std::max(1.6, 0.36 * h) },
              { "pitch_deg", 58.0 },
              { "droop", 0.14 },
              { "radius_scale", 0.48 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "banyan_drop" },
              { "count", 12 },
              { "start_height_frac", 0.62 },
              { "spread_m", std::clamp(0.30 * h, 1.5, 4.5) },
              { "radius_m", std::clamp(0.009 * h, 0.06, 0.15) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "wh", "skeleton");
    link("wh", "skeleton", skel, "skeleton");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.8, 0.22 * h);
    aspect = 0.60;
    secondFoliageShape = "hanging_vine";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::clamp(0.22 * h, 1.2, 3.2);
    secondFoliageAspect = 1.2;
  }
  else if (IdHasAny(id, { "mangrove" }))
  {
    addNode("ls",
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A->F[+&A][-&A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.5, h * 0.28) },
              { "length_decay", 0.76 },
              { "base_radius", std::clamp(0.045 * h, 0.10, 0.38) },
              { "radius_decay", 0.70 },
              { "angle_deg", 38.0 },
              { "roll_deg", 116.0 },
              { "tropism", 0.12 },
              { "gnarl", 0.22 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "mangrove_prop" },
              { "count", 11 },
              { "start_height_frac", 0.42 },
              { "spread_m", std::clamp(0.32 * h, 1.2, 3.2) },
              { "radius_m", std::clamp(0.012 * h, 0.05, 0.12) },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("ls", "skeleton", skel, "skeleton");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.6, 0.24 * h);
    aspect = 0.65;
  }
  else if (IdHasAny(id, { "willow" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A->F[+&A][-&A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.6, h * 0.27) },
              { "length_decay", 0.78 },
              { "base_radius", std::clamp(0.048 * h, 0.12, 0.50) },
              { "radius_decay", 0.68 },
              { "angle_deg", 42.0 },
              { "roll_deg", 112.0 },
              { "tropism", -0.22 },
              { "gnarl", 0.16 },
              { "envelope_shape", "weeping" },
              { "envelope_radius_m", std::max(2.0, 0.50 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "hanging_vine";
    attach = "tips";
    foliageSize = std::max(1.0, 0.34 * h);
    aspect = 1.35;
    secondFoliageShape = "leaf_cluster";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.6, 0.18 * h);
    secondFoliageAspect = 0.58;
  }
  else if (IdHasAny(id, { "birch", "aspen" }))
  {
    addNode("cl",
            "ClumpArray",
            { { "stem_count", 3 },
              { "clump_radius_m", std::clamp(0.05 * h, 0.22, 0.65) },
              { "height_m", std::max(2.5, h * 0.88) },
              { "height_variance", 0.16 },
              { "base_radius", std::clamp(0.022 * h, 0.08, 0.24) },
              { "top_radius", std::clamp(0.006 * h, 0.02, 0.07) },
              { "splay_angle_deg", 11.0 },
              { "arch_droop", 0.06 },
              { "internode_rings", true },
              { "steps", 7 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 5 },
              { "branches_per_tier", 4 },
              { "start_frac", 0.36 },
              { "end_frac", 0.96 },
              { "length_m", std::max(0.8, 0.20 * h) },
              { "pitch_deg", 46.0 },
              { "droop", 0.16 },
              { "radius_scale", 0.38 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("cl", "skeleton", skel, "skeleton");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.55, 0.18 * h);
    aspect = 0.72;
  }
  else if (IdHasAny(id, { "sakura", "japanese_maple", "japanese_red_maple", "jacaranda" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+A]/>[-&A]A; A(0.35)->F[+&A][-A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.55, h * 0.26) },
              { "length_decay", 0.76 },
              { "base_radius", std::clamp(0.042 * h, 0.10, 0.44) },
              { "radius_decay", 0.68 },
              { "angle_deg", 40.0 },
              { "roll_deg", 124.0 },
              { "tropism", 0.06 },
              { "gnarl", 0.22 },
              { "envelope_shape", "vase" },
              { "envelope_radius_m", std::max(1.8, 0.54 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = IdHasAny(id, { "maple" }) ? "pagoda_tier" : "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.6, 0.22 * h);
    aspect = 0.56;
    if (flowering || IdHasAny(id, { "sakura", "jacaranda" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.045 * h, 0.14, 0.38);
      accentCount = 2;
    }
  }
  else if (IdHasAny(id, { "kapok", "brazil_nut", "teak", "mahogany", "ebony", "hevea", "gutta_percha" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(4.0, h * 0.76) },
              { "base_radius", 0.036 * h },
              { "top_radius", 0.018 * h },
              { "buttress_flare", 1.72 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.06 },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("cr",
            "BranchWhorl",
            { { "tiers", 3 },
              { "branches_per_tier", 6 },
              { "start_frac", 0.68 },
              { "end_frac", 0.98 },
              { "length_m", std::max(1.5, 0.30 * h) },
              { "pitch_deg", 56.0 },
              { "droop", 0.06 },
              { "radius_scale", 0.46 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "buttress_fin" },
              { "count", 6 },
              { "start_height_frac", 0.24 },
              { "spread_m", std::clamp(0.14 * h, 1.0, 3.6) },
              { "radius_m", std::clamp(0.016 * h, 0.10, 0.34) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "cr", "skeleton");
    link("cr", "skeleton", skel, "skeleton");
    foliageShape = "canopy_umbrella";
    attach = "tips";
    foliageSize = std::max(0.9, 0.20 * h);
    aspect = 0.52;
    secondFoliageShape = "leaf_cluster";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.7, 0.18 * h);
    secondFoliageAspect = 0.65;
  }
  else if (IdHasAny(id, { "olive", "cork_oak", "sandalwood", "myrrh" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(1.0, h * 0.42) },
              { "base_radius", std::clamp(0.075 * h, 0.12, 0.65) },
              { "top_radius", std::clamp(0.050 * h, 0.08, 0.42) },
              { "buttress_flare", 1.48 },
              { "profile_mode", "gnarled_twist" },
              { "bend_amp", 0.36 },
              { "spiral_turns", 0.35 },
              { "steps", 6 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("cr",
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A->F[+A][-A]/>[&A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.45, h * 0.22) },
              { "length_decay", 0.78 },
              { "base_radius", std::clamp(0.042 * h, 0.08, 0.32) },
              { "radius_decay", 0.70 },
              { "angle_deg", 46.0 },
              { "roll_deg", 124.0 },
              { "tropism", 0.06 },
              { "gnarl", 0.30 },
              { "envelope_shape", "sphere" },
              { "envelope_radius_m", std::max(1.2, 0.48 * h) },
              { "segments", 5 },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel, "SkeletonMerge", { { "offset_y_m", h * 0.38 }, { "scale_b", 1.0 } });
    link("tr", "skeleton", skel, "a");
    link("cr", "skeleton", skel, "b");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.45, 0.24 * h);
    aspect = 0.65;
    if (fruiting || IdHasAny(id, { "olive" }))
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.032 * h, 0.09, 0.22);
      accentCount = 2;
    }
  }
  else if (g == "fruit_orchard_tree")
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A][-A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.45, h * 0.27) },
              { "length_decay", 0.76 },
              { "base_radius", std::clamp(0.046 * h, 0.09, 0.42) },
              { "radius_decay", 0.68 },
              { "angle_deg", 38.0 + 8.0 * spU(1) },
              { "roll_deg", 122.0 },
              { "tropism", 0.08 },
              { "gnarl", 0.18 },
              { "envelope_shape", "vase" },
              { "envelope_radius_m", std::max(1.4, 0.50 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.55, 0.24 * h);
    aspect = 0.66;
    accentShape = IdHasAny(id, { "cherry" }) ? "blossom" : "hanging_fruit";
    accentSize = std::clamp(0.045 * h, 0.12, 0.30);
    accentCount = 2;
  }
  // =========================================================================
  // 12. VINES, CREEPERS, ARCHING BRAMBLES, FLOWER SPIKES, SUNFLOWERS & SHRUBS
  // =========================================================================
  else if (IdHasAny(id, { "sweet_potato", "yam", "squash", "pumpkin", "pepper_vine", "grapevine" }))
  {
    const bool climber = IdHasAny(id, { "pepper_vine", "grapevine", "yam" });
    addNode(skel,
            "VineClimber",
            { { "style", climber ? "helical_vine" : "ground_stolon" },
              { "strand_count", climber ? 4 : 6 },
              { "length_m", std::max(0.9, 1.45 * h) },
              { "height_m", std::max(0.35, h) },
              { "coil_turns", climber ? 2.2 : 0.0 },
              { "radius_m", std::clamp(0.025 * h, 0.018, 0.06) },
              { "steps", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "nodes";
    foliageSize = std::max(0.24, 0.34 * h);
    aspect = 0.58;
    accentShape = IdHasAny(id, { "grape", "pepper" }) ? "berry_cluster" : "hanging_fruit";
    accentSize = std::clamp(0.12 * h, 0.09, 0.32);
    accentCount = 2;
  }
  else if (g == "berry_bush_cluster" && IdHasAny(id, { "blackberry", "raspberry", "rosehip", "briar" }))
  {
    addNode(skel,
            "VineClimber",
            { { "style", "arching_cane" },
              { "strand_count", 7 },
              { "length_m", std::max(0.9, 1.25 * h) },
              { "height_m", std::max(0.5, h) },
              { "radius_m", std::clamp(0.022 * h, 0.018, 0.05) },
              { "steps", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "nodes";
    foliageSize = std::max(0.22, 0.30 * h);
    aspect = 0.65;
    accentShape = "berry_cluster";
    accentSize = std::clamp(0.08 * h, 0.08, 0.22);
    accentCount = 2;
  }
  else if (IdHasAny(id, { "sunflower", "chamomile", "peony", "hibiscus", "rose_bush", "copper_flower" }))
  {
    const bool tallSun = IdHasAny(id, { "sunflower" });
    if (tallSun)
    {
      addNode(skel,
              "ClumpArray",
              { { "stem_count", 3 },
                { "clump_radius_m", 0.26 },
                { "height_m", std::max(0.8, h) },
                { "height_variance", 0.16 },
                { "base_radius", 0.045 },
                { "top_radius", 0.025 },
                { "splay_angle_deg", 8.0 },
                { "arch_droop", 0.08 },
                { "steps", 5 },
                { "segments", 5 },
                { "seed", seedOf(1) },
                { "bark_color", leaf } });
      foliageShape = "leaf_cluster";
      attach = "nodes";
      foliageSize = std::max(0.28, 0.24 * h);
      aspect = 0.70;
      accentShape = "sunflower_disc";
      accentSize = std::clamp(0.18 * h, 0.20, 0.45);
      accentCount = 1;
    }
    else
    {
      addNode(skel,
              "ClumpArray",
              { { "stem_count", 8 },
                { "clump_radius_m", std::clamp(0.32 * h, 0.18, 0.65) },
                { "height_m", std::max(0.35, h * 0.85) },
                { "height_variance", 0.22 },
                { "base_radius", std::clamp(0.024 * h, 0.015, 0.05) },
                { "top_radius", 0.010 },
                { "splay_angle_deg", 26.0 },
                { "arch_droop", 0.14 },
                { "steps", 4 },
                { "segments", 4 },
                { "seed", seedOf(1) },
                { "bark_color", bark } });
      foliageShape = "leaf_cluster";
      attach = "nodes";
      foliageSize = std::max(0.22, 0.34 * h);
      aspect = 0.68;
      accentShape = IdHasAny(id, { "chamomile" }) ? "sunflower_disc" : "blossom";
      accentSize = std::clamp(0.16 * h, 0.10, 0.32);
      accentCount = 2;
    }
  }
  else if (IdHasAny(id, { "lavender", "rosemary", "heather", "lupin", "mint", "flax", "alfalfa", "rapeseed", "canola", "sesame", "indigo", "sagebrush", "artemisia", "soapwort" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 11 },
              { "clump_radius_m", std::clamp(0.30 * h, 0.16, 0.60) },
              { "height_m", std::max(0.35, h * 0.82) },
              { "height_variance", 0.20 },
              { "base_radius", 0.018 },
              { "top_radius", 0.008 },
              { "splay_angle_deg", 24.0 },
              { "arch_droop", 0.12 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "leaf_cluster";
    attach = "nodes";
    foliageSize = std::max(0.20, 0.30 * h);
    aspect = 0.65;
    accentShape = "flower_spike";
    accentSize = std::clamp(0.11 * h, 0.07, 0.22);
    accentCount = 1;
  }
  else if (IdHasAny(id, { "cotton", "hemp", "ramie", "nettle" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 7 },
              { "clump_radius_m", std::clamp(0.26 * h, 0.20, 0.65) },
              { "height_m", std::max(0.5, h * 0.90) },
              { "height_variance", 0.18 },
              { "base_radius", std::clamp(0.022 * h, 0.018, 0.05) },
              { "top_radius", 0.010 },
              { "splay_angle_deg", 16.0 },
              { "arch_droop", 0.06 },
              { "steps", 5 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "leaf_cluster";
    attach = "all";
    foliageSize = std::max(0.24, 0.28 * h);
    aspect = 0.68;
    if (IdHasAny(id, { "cotton" }))
    {
      accentShape = "berry_cluster";
      accentSize = std::clamp(0.10 * h, 0.09, 0.20);
      accentCount = 2;
    }
  }
  else if (g == "shrub_lsystem" && (h < 1.6 || HasAny(spec.functionalGroups, { "tuber_starch", "protein_legume", "vegetable", "forage_fodder" })))
  {
    // Compact herbaceous/legume/tuber/vegetable multi-stem bush
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 8 },
              { "clump_radius_m", std::clamp(0.32 * h, 0.16, 0.62) },
              { "height_m", std::max(0.30, h * 0.80) },
              { "height_variance", 0.20 },
              { "base_radius", std::clamp(0.022 * h, 0.014, 0.05) },
              { "top_radius", 0.010 },
              { "splay_angle_deg", 28.0 },
              { "arch_droop", 0.18 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.22, 0.40 * h);
    aspect = 0.68;
    if (IdHasAny(id, { "tomato" }) || fruiting)
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.11 * h, 0.08, 0.20);
      accentCount = 2;
    }
    else if (flowering || IdHasAny(id, { "potato", "bean", "pea", "buckwheat", "ginseng", "stevia" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.10 * h, 0.06, 0.18);
      accentCount = 1;
    }
  }
  else if (g == "shrub_lsystem" || g == "berry_bush_cluster")
  {
    const bool coniferShrub = IdHasAny(id, { "juniper", "ephedra" });
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.6)->F[+&A][-&A]/>A; A(0.4)->F[+A]/>[-A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.28, h / 2.6) },
              { "length_decay", 0.78 },
              { "base_radius", std::max(0.035, 0.035 * h) },
              { "radius_decay", 0.70 },
              { "angle_deg", 40.0 + 10.0 * spU(1) },
              { "roll_deg", 120.0 },
              { "tropism", 0.08 },
              { "gnarl", 0.20 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = coniferShrub ? "needle_plume" : "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.26, 0.34 * h);
    aspect = 0.70;
    if (g == "berry_bush_cluster" || fruiting || IdHasAny(id, { "coffee", "blueberry", "cranberry", "cloudberry", "elderberry", "buckthorn", "goji", "pomegranate", "bayberry" }))
    {
      accentShape = "berry_cluster";
      accentSize = std::clamp(0.06 * h, 0.08, 0.22);
      accentCount = 2;
    }
    else if (flowering || IdHasAny(id, { "rhododendron", "azalea", "bougainvillea", "gorse", "camellia", "manuka" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.07 * h, 0.10, 0.28);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 13. BROADLEAF & DECIDUOUS TREES -- Varied Crown Envelopes + Airy Leaf Sprays
  // =========================================================================
  else
  {
    const bool tallVase = IdHasAny(id, { "ginkgo", "maple", "ash", "locust", "laurel", "clove", "cinchona", "tallow", "soapberry", "soap_pod", "paper_mulberry" });
    const bool wideOak = IdHasAny(id, { "oak", "beech", "walnut", "chestnut", "linden", "shea", "cashew", "tung", "lacquer" });
    const std::string env = tallVase ? "vase" : (wideOak ? "sphere" : "umbrella");
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", tallVase ? "FFA" : "FA" },
              { "rule_1", "A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A]/>[-&A]A" },
              { "iterations", 3 },
              { "step_length", std::max(0.45, h / (tallVase ? 3.8 : 3.3)) },
              { "length_decay", 0.74 },
              { "base_radius", std::max(0.06, 0.040 * h) },
              { "radius_decay", 0.68 },
              { "angle_deg", (wideOak ? 38.0 : 32.0) + 6.0 * spU(1) },
              { "roll_deg", 118.0 + 14.0 * spU(2) },
              { "tropism", tallVase ? 0.18 : 0.10 },
              { "gnarl", 0.14 + 0.08 * spU(3) },
              { "envelope_shape", env },
              { "envelope_radius_m", std::max(1.2, (wideOak ? 0.46 : 0.38) * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.45, 0.23 * h);
    aspect = wideOak ? 0.68 : 0.76;
    if (flowering)
    {
      accentShape = IdHasAny(id, { "locust", "linden" }) ? "flower_spike" : "blossom";
      accentSize = std::clamp(0.04 * h, 0.12, 0.32);
      accentCount = 1;
    }
    else if (fruiting)
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.035 * h, 0.12, 0.28);
      accentCount = 1;
    }
  }

  link(skel, "skeleton", "out", "skeleton");

  if (!noFoliage)
  {
    addNode("fol",
            "FoliagePrimitive",
            { { "shape", foliageShape },
              { "attach_mode", attach },
              { "size_m", std::min(foliageSize, 10.0) },
              { "aspect_y", aspect },
              { "density", density },
              { "jitter", 0.18 },
              { "seed", seedOf(3) },
              { "color", leaf },
              { "tip_color", tip } });
    link(skel, "skeleton", "fol", "skeleton");

    if (!secondFoliageShape.empty())
    {
      addNode("fol2",
              "FoliagePrimitive",
              { { "shape", secondFoliageShape },
                { "attach_mode", secondFoliageAttach },
                { "size_m", std::min(secondFoliageSize, 10.0) },
                { "aspect_y", secondFoliageAspect },
                { "density", 0.85 },
                { "jitter", 0.20 },
                { "seed", seedOf(5) },
                { "color", leaf },
                { "tip_color", tip } });
      addNode("fmerge", "GeometryMerge", {});
      link(skel, "skeleton", "fol2", "skeleton");
      link("fol", "geometry", "fmerge", "a");
      link("fol2", "geometry", "fmerge", "b");
      link("fmerge", "geometry", "out", "foliage");
    }
    else
    {
      link("fol", "geometry", "out", "foliage");
    }
  }

  if (!accentShape.empty())
  {
    addNode("acc", "FruitFlowerAccent", { { "shape", accentShape }, { "size_m", accentSize }, { "count_per_anchor", accentCount }, { "seed", seedOf(4) }, { "color", accentCol } });
    link(skel, "skeleton", "acc", "skeleton");
    link("acc", "geometry", "out", "accent");
  }

  addNode("out", "OutputFlora", { { "roughness", marine ? 0.56 : 0.84 }, { "tri_budget", 3400 }, { "snap_to_ground", true }, { "target_height_m", h } });

  Json doc = { { "id", spec.id }, { "name", spec.id }, { "generated_fallback", true }, { "nodes", nodes }, { "edges", edges } };
  return doc.dump();
}

std::vector<std::string> FloraMorphologyEngine::GetPresetIds()
{
  return {
    "deciduous_oak_lsystem", "tiered_alpine_conifer", "banyan_aerial_roots",  "mangrove_prop_canopy", "savanna_umbrella_acacia", "saguaro_ribbed_cactus",
    "tropical_tree_fern",    "giant_glow_mushroom",   "crystal_spiral_lotus", "weeping_willow_liana", "marine_kelp_forest",      "marine_coral_fan",
  };
}

std::string FloraMorphologyEngine::GetPresetGraphJson(const std::string& presetId)
{
  if (presetId == "deciduous_oak_lsystem")
  {
    return R"({
  "id": "deciduous_oak_lsystem",
  "name": "Stochastic Broadleaf Oak",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A(0.68)->F[+&A][-&A]/>A; A(0.32)->F[+A]/>[-&A]A",
      "iterations": 3, "step_length": 2.45, "length_decay": 0.74, "base_radius": 0.44,
      "radius_decay": 0.68, "angle_deg": 33.0, "roll_deg": 122.0, "tropism": 0.14, "gnarl": 0.14,
      "envelope_shape": "sphere", "envelope_radius_m": 5.2, "segments": 6, "seed": 42,
      "bark_color": "#5c3f2b", "tip_bark_color": "#73533b"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 360, "y": 40, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 1.85, "aspect_y": 0.72,
      "density": 1.0, "jitter": 0.22, "seed": 43, "color": "#387e45", "tip_color": "#64ad54"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.86, "tri_budget": 3200}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "tiered_alpine_conifer")
  {
    return R"({
  "id": "tiered_alpine_conifer",
  "name": "Tiered Alpine Conifer",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 14.5, "base_radius": 0.44, "top_radius": 0.06, "buttress_flare": 1.28,
      "bend_amp": 0.07, "spiral_turns": 0.0, "steps": 8, "segments": 7, "seed": 15, "bark_color": "#4f3524"
    }},
    {"id": "cones", "type": "FoliagePrimitive", "x": 360, "y": 50, "params": {
      "shape": "tiered_cone", "attach_mode": "nodes", "size_m": 3.4, "aspect_y": 0.82,
      "density": 1.0, "jitter": 0.08, "seed": 15, "color": "#23583c", "tip_color": "#3c7c54"
    }},
    {"id": "pinecones", "type": "FruitFlowerAccent", "x": 360, "y": 270, "params": {
      "shape": "cone_fruit", "size_m": 0.22, "count_per_anchor": 1, "seed": 16, "color": "#7d4f2a"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.88}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "cones", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "pinecones", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "cones", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "pinecones", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "banyan_aerial_roots")
  {
    return R"({
  "id": "banyan_aerial_roots",
  "name": "Banyan with Aerial Roots",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 9.8, "base_radius": 0.78, "top_radius": 0.34, "buttress_flare": 1.65,
      "bend_amp": 0.14, "spiral_turns": 0.12, "steps": 6, "segments": 7, "seed": 101, "bark_color": "#59402e"
    }},
    {"id": "whorl", "type": "BranchWhorl", "x": 280, "y": 60, "params": {
      "tiers": 3, "branches_per_tier": 6, "start_frac": 0.56, "end_frac": 0.96,
      "length_m": 4.2, "pitch_deg": 56.0, "droop": 0.16, "radius_scale": 0.50, "twig_split": true, "seed": 102
    }},
    {"id": "roots", "type": "AerialRoots", "x": 520, "y": 60, "params": {
      "style": "banyan_drop", "count": 12, "start_height_frac": 0.62, "spread_m": 3.4, "radius_m": 0.10, "seed": 103, "bark_color": "#523a29"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 760, "y": 30, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 2.15, "aspect_y": 0.58,
      "density": 1.15, "jitter": 0.20, "seed": 104, "color": "#2b703d", "tip_color": "#4f9b53"
    }},
    {"id": "vines", "type": "FoliagePrimitive", "x": 760, "y": 240, "params": {
      "shape": "hanging_vine", "attach_mode": "tips", "size_m": 2.8, "aspect_y": 1.2,
      "density": 0.75, "jitter": 0.25, "seed": 105, "color": "#418c48"
    }},
    {"id": "out", "type": "OutputFlora", "x": 1020, "y": 100, "params": {"roughness": 0.86}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "whorl", "to_pin": "skeleton"},
    {"from_node": "whorl", "from_pin": "skeleton", "to_node": "roots", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "vines", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "vines", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "mangrove_prop_canopy")
  {
    return R"({
  "id": "mangrove_prop_canopy",
  "name": "Coastal Prop-Root Mangrove",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A->F[+&A][-&A]/>A",
      "iterations": 3, "step_length": 1.75, "length_decay": 0.76, "base_radius": 0.30,
      "radius_decay": 0.70, "angle_deg": 38.0, "roll_deg": 116.0, "tropism": 0.12, "gnarl": 0.18,
      "segments": 6, "seed": 211, "bark_color": "#584435"
    }},
    {"id": "roots", "type": "AerialRoots", "x": 320, "y": 80, "params": {
      "style": "mangrove_prop", "count": 10, "start_height_frac": 0.42, "spread_m": 2.4, "radius_m": 0.08, "seed": 212, "bark_color": "#4f3c2d"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 600, "y": 60, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 1.45, "aspect_y": 0.62,
      "density": 1.1, "jitter": 0.20, "seed": 213, "color": "#2f7848", "tip_color": "#4ea058"
    }},
    {"id": "out", "type": "OutputFlora", "x": 860, "y": 90, "params": {"roughness": 0.84}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "roots", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "savanna_umbrella_acacia")
  {
    return R"({
  "id": "savanna_umbrella_acacia",
  "name": "Savanna Umbrella Acacia",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FFA", "rule_1": "A->F[+A][-A]/>[&A]",
      "iterations": 3, "step_length": 2.1, "length_decay": 0.78, "base_radius": 0.38,
      "radius_decay": 0.68, "angle_deg": 42.0, "roll_deg": 120.0, "tropism": 0.08, "gnarl": 0.16,
      "envelope_shape": "umbrella", "envelope_radius_m": 6.4, "segments": 6, "seed": 311, "bark_color": "#5e4a38"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 360, "y": 60, "params": {
      "shape": "canopy_umbrella", "attach_mode": "tips", "size_m": 2.15, "aspect_y": 0.45,
      "density": 1.0, "jitter": 0.16, "seed": 312, "color": "#5d7d34", "tip_color": "#88a446"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.88}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "saguaro_ribbed_cactus")
  {
    return R"({
  "id": "saguaro_ribbed_cactus",
  "name": "Giant Ribbed Saguaro Cactus",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 5.8, "base_radius": 0.34, "top_radius": 0.26, "buttress_flare": 1.15,
      "bend_amp": 0.06, "spiral_turns": 0.0, "steps": 6, "segments": 7, "seed": 401,
      "bark_color": "#3d7a42", "tip_bark_color": "#4f944d"
    }},
    {"id": "arms", "type": "FoliagePrimitive", "x": 360, "y": 50, "params": {
      "shape": "succulent_pad", "attach_mode": "branches", "size_m": 1.35, "aspect_y": 1.65,
      "density": 0.72, "jitter": 0.20, "seed": 402, "color": "#428546", "tip_color": "#5ca356"
    }},
    {"id": "blooms", "type": "FruitFlowerAccent", "x": 360, "y": 260, "params": {
      "shape": "blossom", "size_m": 0.24, "count_per_anchor": 2, "seed": 403, "color": "#f2d65c"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.78}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "arms", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "blooms", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "arms", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "blooms", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "tropical_tree_fern")
  {
    return R"({
  "id": "tropical_tree_fern",
  "name": "Tropical Tree Fern",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 4.2, "base_radius": 0.24, "top_radius": 0.14, "buttress_flare": 1.25,
      "bend_amp": 0.18, "spiral_turns": 0.10, "steps": 6, "segments": 6, "seed": 501, "bark_color": "#4a3324"
    }},
    {"id": "fronds", "type": "FoliagePrimitive", "x": 360, "y": 60, "params": {
      "shape": "fern_frond", "attach_mode": "apex", "size_m": 2.45, "aspect_y": 0.95,
      "density": 1.0, "jitter": 0.10, "seed": 502, "color": "#348a41", "tip_color": "#6ac258"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.82}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "fronds", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fronds", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "giant_glow_mushroom")
  {
    return R"({
  "id": "giant_glow_mushroom",
  "name": "Bioluminescent Giant Mushroom",
  "nodes": [
    {"id": "stem", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 6.4, "base_radius": 0.62, "top_radius": 0.30, "buttress_flare": 1.42,
      "bend_amp": 0.26, "spiral_turns": 0.22, "steps": 7, "segments": 8, "seed": 71,
      "bark_color": "#d6ccb8", "tip_bark_color": "#ede3cf"
    }},
    {"id": "cap", "type": "FoliagePrimitive", "x": 360, "y": 40, "params": {
      "shape": "mushroom_cap", "attach_mode": "apex", "size_m": 3.4, "aspect_y": 0.56,
      "density": 1.0, "jitter": 0.06, "seed": 72, "color": "#3996b8", "tip_color": "#6ce4e0"
    }},
    {"id": "spores", "type": "FruitFlowerAccent", "x": 360, "y": 260, "params": {
      "shape": "glow_pod", "size_m": 0.26, "count_per_anchor": 3, "seed": 73, "color": "#78f5e0"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.45}}
  ],
  "edges": [
    {"from_node": "stem", "from_pin": "skeleton", "to_node": "cap", "to_pin": "skeleton"},
    {"from_node": "stem", "from_pin": "skeleton", "to_node": "spores", "to_pin": "skeleton"},
    {"from_node": "stem", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "cap", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "spores", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "crystal_spiral_lotus")
  {
    return R"({
  "id": "crystal_spiral_lotus",
  "name": "Spiral Crystal Lotus",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A->F/>[+A][-A]",
      "iterations": 3, "step_length": 1.65, "length_decay": 0.80, "base_radius": 0.26,
      "radius_decay": 0.72, "angle_deg": 42.0, "roll_deg": 137.5, "tropism": 0.22, "gnarl": 0.06,
      "segments": 6, "seed": 99, "bark_color": "#3f4663", "tip_bark_color": "#647299"
    }},
    {"id": "shards", "type": "FoliagePrimitive", "x": 320, "y": 40, "params": {
      "shape": "crystal_shard", "attach_mode": "tips", "size_m": 1.35, "aspect_y": 1.45,
      "density": 1.0, "jitter": 0.16, "seed": 100, "color": "#5ce0d6", "tip_color": "#c8fff9"
    }},
    {"id": "deform", "type": "DeformModifier", "x": 580, "y": 40, "params": {
      "maturity_scale": 1.0, "twist_deg": 32.0
    }},
    {"id": "blooms", "type": "FruitFlowerAccent", "x": 320, "y": 260, "params": {
      "shape": "blossom", "size_m": 0.34, "count_per_anchor": 1, "seed": 101, "color": "#f59ce0"
    }},
    {"id": "out", "type": "OutputFlora", "x": 840, "y": 110, "params": {"roughness": 0.28}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "shards", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "blooms", "to_pin": "skeleton"},
    {"from_node": "shards", "from_pin": "geometry", "to_node": "deform", "to_pin": "geometry"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "deform", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "blooms", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "weeping_willow_liana")
  {
    return R"({
  "id": "weeping_willow_liana",
  "name": "Weeping Willow & Curtain Vines",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A->F[+&A][-&A]/>A",
      "iterations": 3, "step_length": 2.1, "length_decay": 0.78, "base_radius": 0.46,
      "radius_decay": 0.68, "angle_deg": 42.0, "roll_deg": 110.0, "tropism": -0.20, "gnarl": 0.16,
      "segments": 6, "seed": 303, "bark_color": "#544132"
    }},
    {"id": "curtain", "type": "FoliagePrimitive", "x": 360, "y": 40, "params": {
      "shape": "hanging_vine", "attach_mode": "tips", "size_m": 3.2, "aspect_y": 1.35,
      "density": 1.15, "jitter": 0.22, "seed": 304, "color": "#5aa854", "tip_color": "#88d16e"
    }},
    {"id": "crown", "type": "FoliagePrimitive", "x": 360, "y": 260, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 1.35, "aspect_y": 0.55,
      "density": 0.85, "jitter": 0.18, "seed": 305, "color": "#4e9649", "tip_color": "#74bf62"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.86}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "curtain", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "crown", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "curtain", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "crown", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "marine_kelp_forest")
  {
    return R"({
  "id": "marine_kelp_forest",
  "name": "Buoyant Giant Marine Kelp",
  "nodes": [
    {"id": "stipe", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 8.5, "base_radius": 0.14, "top_radius": 0.05, "buttress_flare": 1.5,
      "bend_amp": 0.42, "spiral_turns": 0.45, "steps": 8, "segments": 5, "seed": 601,
      "bark_color": "#5c5924", "tip_bark_color": "#7c7a2e"
    }},
    {"id": "blades", "type": "FoliagePrimitive", "x": 360, "y": 50, "params": {
      "shape": "kelp_ribbon", "attach_mode": "nodes", "size_m": 1.65, "aspect_y": 1.35,
      "density": 1.0, "jitter": 0.18, "seed": 602, "color": "#4f6e26", "tip_color": "#8ea83c"
    }},
    {"id": "floats", "type": "FruitFlowerAccent", "x": 360, "y": 260, "params": {
      "shape": "glow_pod", "size_m": 0.16, "count_per_anchor": 1, "seed": 603, "color": "#b8a83b"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.52}}
  ],
  "edges": [
    {"from_node": "stipe", "from_pin": "skeleton", "to_node": "blades", "to_pin": "skeleton"},
    {"from_node": "stipe", "from_pin": "skeleton", "to_node": "floats", "to_pin": "skeleton"},
    {"from_node": "stipe", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "blades", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "floats", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "marine_coral_fan")
  {
    return R"({
  "id": "marine_coral_fan",
  "name": "Gorgonian Sea Coral Fan",
  "nodes": [
    {"id": "base", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 0.85, "base_radius": 0.22, "top_radius": 0.14, "buttress_flare": 1.45,
      "bend_amp": 0.08, "spiral_turns": 0.0, "steps": 3, "segments": 6, "seed": 701, "bark_color": "#b54858"
    }},
    {"id": "fan", "type": "FoliagePrimitive", "x": 360, "y": 60, "params": {
      "shape": "coral_fan", "attach_mode": "apex", "size_m": 1.85, "aspect_y": 1.15,
      "density": 1.0, "jitter": 0.12, "seed": 702, "color": "#d65268", "tip_color": "#ff9e78"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.62}}
  ],
  "edges": [
    {"from_node": "base", "from_pin": "skeleton", "to_node": "fan", "to_pin": "skeleton"},
    {"from_node": "base", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fan", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  return "";
}
} // namespace Derivia::WorldGen
