---
name: design-verify-biome
description: >-
  Design, author, tune, and verify realistic terrestrial and marine planetary biome distribution
  graphs (.biome.dist.json) and local post-terrain surface cover graphs (.surface.json) in
  Derivia + The Uncharted Earth using Holdridge/Whittaker climatology, unidirectional
  Landform->Biome coupling, and zero-overhead LOD-safe surface evaluation.
---

# Biome Distribution, Surface Cover & Ecological Verification

Use this skill whenever creating, upgrading, or batch-producing a terrestrial or marine biome
(`<biome_id>`). Every biome MUST pass **both** planetary climate/bathymetry distribution validation
(`.biome.dist.json`) and local post-terrain surface cover validation (`.surface.json`) before being
committed.

## 1. Strict Architectural Ownership Boundaries

```mermaid
flowchart LR
    P["1. Planet Climate & Bathymetry"] --> L["2. Landform Competition (.dist.json)"]
    L --> B["3. Biome Competition (.biome.dist.json)"]
    L --> T["4. Local Terrain Height (.terrain.json) + Hydrology/Ice"]
    B --> S["5. Local Surface Cover (.surface.json)"]
    T --> S
    B --> F["6. Flora / Fauna / Resource Filters"]
    S --> F
```

- **Biomes DIRECTLY own**:
  1. Planetary suitability & spatial competition (`biomes_dist/<id>.biome.dist.json`, Softmax + MRF, split cleanly across `"domain": "land"` and `"domain": "ocean"`).
  2. Local post-terrain surface cover (`surfaces/<id>.surface.json`): vegetation cover `veg_cover`, dry substrate `dry_blend`, wetness `wetness`, soil depth `soil_depth`, rock exposure bias `rock_exposure`, shady/alpine snow bias `snow_bias`, water optics (`water_r/g/b`, `turbid_r/g/b`, `water_turbidity`), shore tint, and flat-ground procedural fabric ID (`ground_fabric_id` `0..7`).
- **Biomes INDIRECTLY influence**:
  - Flora/Fauna pools & densities (via `biome_tags` and local `soil_depth` / `veg_cover` / `wetness`).
  - Micro-climate flavor, expedition acoustics/hazards, and Codex/HUD localization.
- **Biomes MUST NEVER own or mutate**:
  - Macro elevation, terrain relief, rivers, or cryosphere ice heightfields (strictly unidirectional `Landform -> Biome`, `Terrain + Hydrology/Ice -> SurfaceCover`).
  - Hardcoded ocean/land cross-bleeding: land biomes (`"domain": "land"`) compete only on `elev_m > 0` cells; marine biomes (`"domain": "ocean"`) compete only on `elev_m <= 0` cells, and MRF neighbor coherence never crosses the shoreline.

## 2. Empirical Climatology & Surface Guardrails

1. **Holdridge Aridity Index (`aridity_index`) Over Raw Precipitation**:
   - `aridity_index = precip_m / max(0.18, 0.05893 * max(0.0, temp_c) + 0.12)`.
   - `0.5 m/yr` precipitation is humid boreal taiga at `2 °C` (`AI ≈ 2.1`) but arid shrubland at `24 °C` (`AI ≈ 0.33`).
   - Prefer `cell.aridity_index` paired with `cell.temp_c` for vegetation moisture bands; reserve raw `precip_m` for physical rainfall effects.
2. **Marine Bathymetry & Shelf Calibration (`ocean_depth_m`)**:
   - On L4–L6 Derivia planets, continental shelf ocean cells span `ocean_depth_m ≈ 100..2200 m` while abyssal pelagic cells sit at `2200..5500 m`.
   - Use `ResponseCurve(mode="ramp_down", min_val=350..800, max_val=1850..2850)` on `ocean_depth_m` for shelf biomes (`tropical_coral_shelf`, `temperate_kelp_sea`, `continental_shelf_sea`) and `ramp_up(min_val=1200, max_val=2600)` for `pelagic_deep_ocean`.
3. **Unidirectional Landform Coupling (`InputLandformMask`)**:
   - Use `InputLandformMask(landform_id=..., tag=..., fallback_floor=0.55..0.75)` as a **soft ecological modifier** (e.g., boosting `alpine_meadow` on `alpine` landforms or `hot_desert` on `arid` landforms), NEVER as a hard zero-gate that erases valid climate belts when another landform wins.
4. **Local Surface Cover Must Stay Pointwise & LOD-Safe**:
   - `RuleGraphEngine::EvaluateSurfaceGrid` runs with **zero halo** right after `ApplyPostTerrainHydrologyAndCryosphere`.
   - Use only pointwise nodes (`InputSurfaceContext`, `NoiseFbm2D`, `NoiseRidged2D`, `ClampRemap`, `ResponseCurve`, `MathCombine`, `CustomExpr`, `MaskBlend`, `OutputSurface`). Never add iterative PDE or erosion operators into `.surface.json`!
   - Always test `alpine_meadow` and `hot_desert`-style vertical/oasis variation across multiple Host Landforms in WorldGenLab Mode 5 (`地表覆被`) so flat plains, steep valleys, and high peaks all respond naturally to `local_temp_c`, `slope_deg`, `aspect_sun`, `tpi_local`, `river_mask`, and `valley_mask`.
5. **Procedural Flat-Ground Micro-Fabric Registry (`ground_fabric_id`, `0..7`)**:
   - `0` = `meadow` (alpine/temperate grass tufts)
   - `1` = `steppe` (dry bunchgrass / savanna / chaparral)
   - `2` = `forest_litter` (dappled canopy humus & needle litter)
   - `3` = `tundra_moss` (lichen / frost-polygon mottling)
   - `4` = `desert_sand` (wind-blown aeolian sand ripples / coral sand)
   - `5` = `salt_crust` (polygonal evaporite desiccation cracks)
   - `6` = `peat_wetland` (dark waterlogged bog / marsh / mangrove / kelp floor)
   - `7` = `alpine_scree` (angular frost-shattered cobble & scree)
   - Keep shader fabric contrast restrained (`±4–9%` albedo modulation) so it harmonizes with the low-poly rock texture operator and never introduces Moiré shimmer at LOD2–LOD4.

## 3. Node & Pin Reference

### 3.1 Biome Planetary Distribution (`.biome.dist.json`)
| Node `type` | Key Output Pins | Key `params` |
| :--- | :--- | :--- |
| `InputPlanetCell` | `elev_m`, `temp_c`, `precip_m`, `aridity_index`, `continentality`, `ocean_depth_m`, `is_land`, `coastal_dist`, `snowline_excess_m`, `ice_thickness_m`, `weathering` | `{}` |
| `InputPlanetGlobal` | `latitude_abs`, `rain_shadow`, `river_order`, `river_discharge`, `tpi_1ring`, `relief_1ring`, `basin_enclosure` | `{}` |
| `InputLandformMask` | `match` | `landform_id`, `tag`, `fallback_floor` (`0.0..1.0`) |
| `SphereNoise3D` / `ResponseCurve` / `CustomExpr` / `MathCombine` | `value` / `fitness` / `out` | Standard planetary graph ops (no `?:` or `mix` in `CustomExpr`) |
| `OutputSuitability` | (input `suitability`) | `weight` (`1.0..3.5`), `coherence` (`1.0..1.8`), `domain` (`"land"` / `"ocean"` / `"any"`) |

### 3.2 Local Surface Cover (`.surface.json`)
| Node `type` | Key Pins | Key `params` |
| :--- | :--- | :--- |
| `InputSurfaceContext` | Outputs: `local_elev_m`, `local_temp_c`, `precip_m`, `slope_deg`, `aspect_sun`, `tpi_local`, `river_mask`, `valley_mask`, `ice_mask`, `snowline_m`, `talus_mask`, `flow_mask`, `weathering`, `coastal_dist` | `{}` |
| `OutputSurface` | Inputs: `veg_cover`, `dry_blend`, `wetness`, `rock_exposure`, `soil_depth`, `snow_bias`, `water_turbidity` | `veg_r/g/b`, `dry_r/g/b`, `wet_r/g/b`, `shore_r/g/b`, `water_r/g/b`, `turbid_r/g/b`, `ground_fabric_id` (`0..7`), `soil_base_m` (`0..4.0`) |

## 4. Verification Checklist (Mandatory Before Commit)
1. **Static Graph Validation**: Every `.biome.dist.json` and `.surface.json` passes `validate_worldgen_graph` with **0 errors and 0 warnings**.
2. **Dual-Domain Planet Competition**:
   - All terrestrial benchmarks yield `winner_pct > 0` on land cells and `0` leaks onto ocean cells.
   - All 5 marine biomes compete cleanly across polar, tropical coral shelf, temperate kelp shelf, continental shelf, and pelagic deep ocean.
   - `evaluate_biome_dist_graph` populates `whittaker_pts` across the full Temp–Precip (land) or Temp–Depth (ocean) space.
3. **Surface Cover & LOD Safety**:
   - `evaluate_surface_cover_graph` succeeds across all 6 diagnostic modes (`material`, `veg_cover`, `soil_depth`, `wetness`, `local_temp`, `rock_exposure`) on multiple Host Landforms.
   - LOD0–LOD4 streaming chunk builds (`build_streaming_chunk` & async pool) remain fast and leak-free with valid `UV.x` fabric packing (`10..17`).
