---
name: design-verify-flora
description: >-
  Design, author, tune, and verify procedural botanical species morphology DAGs (.flora.morph.json),
  planetary & micro-site flora distribution rules (.flora.dist.json), and 3-registry decoupled ECS
  flora bindings in Derivia + The Uncharted Earth with canopy competitive exclusion, per-stratum
  species caps, freshwater/shoreline/marine aquatic habitats, and GPU impostor alignment.
---

# Flora Morphology, Ecological Distribution & 3-Registry Verification

Use this skill whenever adding, upgrading, or auditing flora species (`<species_id>`), morphology DAGs
(`.flora.morph.json`), or ecological distribution guilds (`.flora.dist.json`). Every flora addition
MUST preserve the **3-registry decoupling**, **silhouette differentiation**, **stand dominance**,
**zero submerged dry-land spawns**, and **292+ grounded procedural mesh coverage**.

## 1. Strict 3-Registry Decoupled Architecture

Never collapse species biology, ecological distribution, and 3D model generation into one blob:

```mermaid
flowchart LR
    S["1. FloraSpeciesRegistry\n(flora.json: taxonomy, tags,\nwild_origin, functional_groups,\nheight_m, floating_aquatic)"]
    D["2. FloraDistributionRegistry\n(flora_distribution.json +\n*.flora.dist.json: stratum,\nexclusive_group, preferred_biomes,\ndominant_share, micro_site)"]
    M["3. FloraModelRegistry\n(*.flora.morph.json +\nC++ FloraMorphologyEngine v2\nDAG + ImpostorAtlas)"]

    S -->|"matched by tags & climate"| D
    D -->|"ChunkSampler LOD0 & LOD1/2\n(category: flora / aquatic_flora / marine_flora)"| W["WorldECS + ChunkStreamer"]
    M -->|"ArrayMesh & Impostor lookup"| W
    S -->|"picking bounds, i18n, yields"| W
```

- **C++ Core (`DeriviaCore/WorldGen/FloraRegistries.hpp`)**:
  - `FloraSpeciesRegistry`: pure species biology & climate compatibility (`FloraClimateCompatible`, `IsWildSpawnable`, `IsFloatingAquatic`).
  - `FloraDistributionRegistry`: planetary/micro-site guilds, `stratum`, `exclusiveGroup`, `preferredBiomes`, `dominantShare`, `maxSpeciesPerChunk`, and `BiomeFloraOverride`.
  - `FloraModelRegistry`: authored `.flora.morph.json` + automatic C++ fallback DAG + runtime hot-override (`RegisterOverride`).
- **Godot ECS (`TheUnchartedEarth/game/scripts/ecs/`)**:
  - `flora_species_registry.gd` -> `WorldECS.get_species_registry()`
  - `flora_distribution_registry.gd` -> `WorldECS.get_distribution_registry()`
  - `flora_model_registry.gd` -> `WorldECS.get_model_registry()` (single source of truth consumed by `RegionBuilder`, `CodexPreviewBuilder`, and `FloraGrammarLab`).

## 2. Competitive Stand Exclusion & Regional Species Budget

Real landscapes have dominant stands (pure bamboo hillsides, pine taigas, redwood groves) rather than 20 random tree species mixed in one chunk:

1. **Ecological Strata (`stratum`) & Competitive Exclusion (`exclusive_group`)**:
   - `canopy` (`exclusive_group: "canopy_dominant"`): Overstory guilds compete across domain-warped stands (`stand_scale_m` = `380–480 m`). Only **1 winning canopy guild** spawns in each stand!
     - `preferred_biomes` grants a **2.25×** competitive advantage (e.g., `bamboo_highland` -> `bamboo_monoculture_groves`; `redwood_fog_forest` -> `old_growth_redwood_groves`; `mediterranean_scrub` -> `mediterranean_sclerophyll_groves`).
     - Monoculture groves (`distribution_mode: "monoculture_grove"`) enforce `dominant_share >= 0.94` and `max_species_per_chunk: 1`.
   - `understory` (`exclusive_group: ""`): Max **2** species per chunk.
   - `groundcover` (`exclusive_group: ""`): Max **2** species per chunk.
   - `specialty` (`exclusive_group: "specialty_pocket"`): Mineral indicators, wild crop progenitors, medicinal herbs, and wild forage compete in `specialty_pocket` (at most **1** specialty species per chunk!).
   - `aquatic` (`domain: "freshwater"` or `"shoreline"`): Max **3** species per water chunk.
   - `marine` (`domain: "ocean"`, `exclusive_group: "marine_benthic"`): Cold-water `temperate_kelp_seagrass_beds` and warm-water `tropical_coral_reef_gardens` compete cleanly by ocean temperature & preferred marine biome (`temperate_kelp_sea` vs `tropical_coral_shelf`).
   - **Global Terrestrial Chunk Cap**: Never exceed **6 unique terrestrial species per 128 m chunk**.
   - **LOD1/LOD2 Impostors**: `BuildChunkData` uses the exact same `evalStandScore` + dominant stand species selection so distant forests match LOD0 1:1.

2. **Wild vs. Domesticated Guard (`wild_origin`)**:
   - `wild_native`: spawns naturally in matching wild guilds.
   - `wild_progenitor`: spawns ONLY in sparse `wild_crop_progenitors_refugia` pockets (`density_per_chunk <= 4.0`).
   - `cultivated_only`: `wild_spawn_enabled = false`, MUST NEVER spawn in wild chunks or LOD impostors (`leaked_into_wild == 0`).

## 3. Habitat Domains & Water-Surface Anchoring

| `domain` | Valid Water / Ground Condition | Vertical Anchor (`sp.y`) | ECS `category` |
| :--- | :--- | :--- | :--- |
| `"land"` | Dry land only (`waterDepth <= 0.015`, `rivM <= 0.02`, 4 m dry clearance) | `py - 0.18` | `"flora"` |
| `"freshwater"` | Inland non-ocean water (`waterDepth in [0.08, 3.5]`, `iceMask < 0.25`) | Floating (`sacred_lotus`, `giant_waterlily`, `water_hyacinth`, `floating_aquatic` tag): `waterSurfaceY - 0.03` (zero tilt); Emergent (`waterDepth <= 1.35`): `py - 0.08` | `"aquatic_flora"` |
| `"shoreline"` | Shallow water (`<= 1.6 m`; mangroves allow shallow ocean `<= 1.8 m`) OR damp bank (`nearWaterMask > 0.05` / `wetness >= 0.32`), no 4 m dry buffer | `py - 0.14` | `"aquatic_flora"` in/near water, else `"flora"` |
| `"ocean"` | `WaterBodyType::Ocean`, playable `waterDepth in [0.6, 95.0]`, `iceMask < 0.45` (coastal shelf fallback active when `midCell` is coastal land) | `py - 0.14` (kelp auto-scales beneath surface) | `"marine_flora"` |

## 4. FloraMorphology Engine v2 Authoring Standard (Silhouette Diversity)

All 292+ species use unified procedural morphology (`prefer_morph_graph = true`). Never fall back to generic blobs:

- **13 DAG Nodes**:
  - Skeleton generators: `TrunkSpline` (`profile_mode`: `smooth`, `fluted_buttress`, `bottle_swollen`, `segmented_culm`, `gnarled_twisted`, `columnar_ribbed`, `stilt_prop`), `BranchWhorl`, `LSystemTurtle` (envelopes: `natural`, `umbrella`, `conical`, `weeping`, `columnar`, `vase`, `spreading`), `SpaceColonization`, `ClumpArray` (bamboo/reed/grain/sedge/mushroom/coral clusters), `PhyllotaxisRosette` (lotus/fern/agave/pineapple/cactus rosettes), `VineClimber` (helical/draping vines).
  - Modifiers/combiners: `AerialRoots`, `DeformModifier`, `SkeletonMerge`, `GeometryMerge`.
  - Geometry/output: `FoliagePrimitive` (**28 shapes**: `needle_fan`, `conifer_tier`, `broadleaf_cluster`, `umbrella_canopy`, `palm_frond`, `bamboo_tuft`, `cactus_pad`, `fern_frond`, `reed_blade`, `mushroom_cap`, `coral_fan`, `moss_cushion`, `flower_petal`, `weeping_curtain`, `lily_pad`, `grain_ear`, `agave_blade`, `banana_paddle`, `pitcher_cup`, `kelp_ribbon`, `cypress_plume`, `rosette_head`, `willow_frond`, `bell_bloom`, `succulent_leaf`, `vine_leaf`, `pine_cloud`, `mangrove_crown`), `FruitFlowerAccent` (**10 shapes**: `berry`, `fruit_pome`, `cone`, `blossom_star`, `blossom_cup`, `flower_spike`, `catkin_tassel`, `pod_hang`, `grain_panicle`, `spore_gill`), `OutputFlora` (grounds mesh AFTER `target_height_m` scaling!).
- **Strict Grounding & Scale**: Every authored `.flora.morph.json` and fallback recipe must satisfy `ok == true`, `allFinite == true`, `isGrounded == true`, `triCount > 16`, and LOD1 `triCount <= LOD0 triCount`.
- **Localization**: Every species MUST have a Chinese name in `i18n_zh.json` or `name_zh`, and every woody canopy species (`>= 3 m`) MUST be baked into the GPU octahedral impostor atlas via `tools/bake_impostors.gd`.

## 5. Mandatory Verification Checklist Before Commit

1. **C++ Formatting & Unit Tests**:
   - `clang-format --style=file --dry-run --Werror` across `DeriviaCore`, `Tests`, `DeriviaApps` (0 errors).
   - Build `GeoTests` and run `ctest --test-dir D:\CProject\Derivia\build\world --output-on-failure` (100% pass, including `[worldgen][flora]` registry/morph/aquatic tests).
2. **GDExtension & Headless Godot Audits**:
   - Rebuild DLLs: `powershell -ExecutionPolicy Bypass -File "D:\CProject\TheUnchartedEarth\tools\build_native.ps1"`.
   - Run `test_flora_system.gd` and verify:
     - `292/292` grounded procedural meshes + `292/292` Chinese names + `0` box fallbacks in Codex.
     - `ECS_3REG` species/distribution/model registry checks pass.
     - `STAND_EXCLUSION`: `max_terrestrial_unique_species <= 6`, strong canopy dominance.
     - `AQUATIC_FLORA` > 0 (floating lotus/waterlily anchored on water surface) & `MARINE_FLORA` > 0 (kelp + coral reefs).
     - `HABITAT_MATRIX`: coral reefs, floating lotus accuracy, and `bamboo_highland` purity pass.
     - `submerged_terrestrial == 0` and `cultivated_only` `leaked_into_wild == 0`.
   - Run `test_volumetric_water.gd` (`0` curtains, `0` submerged dry spawns, `0.000000 m` seams, `0` floating water) and `test_biome_m2_audit.gd` (33/33 biomes).
3. **Impostors & Client PCK**:
   - If woody canopy species or their morphology changed significantly, re-bake via `tools/bake_impostors.gd` (non-headless GPU run) and verify `exact_woody_match`.
   - Repackage client PCK: `powershell -ExecutionPolicy Bypass -File "D:\CProject\TheUnchartedEarth\tools\package_client.ps1" -PackOnly`.
