---
name: design-verify-landform
description: >-
  Design, author, tune, and verify realistic planetary landform distribution graphs (.dist.json)
  and local terrain morphology graphs (.terrain.json) in Derivia + The Uncharted Earth using
  physical geomorphology principles, pure-terrain isolation mode, and automated seam/visual audits.
---

# Landform Genesis, Rule-Graph Authoring & Pure-Terrain Verification

Use this skill whenever creating, upgrading, or batch-producing a landform (`<landform_id>`).
Every landform MUST pass **both** planetary genesis distribution validation (`.dist.json`) and
local pure-terrain morphology & seam validation (`.terrain.json`) with Wonders, Flora, Settlements,
and Roads disabled (`set_worldgen_layer_flags(false, false, false, false)`) before being committed.

## 1. End-to-End Closed-Loop Workflow

```mermaid
flowchart LR
    A["1. Physical Genesis & Scale Spec"] --> B["2. Planet Distribution DAG (.dist.json)"]
    B --> C["3. Local Morphology DAG (.terrain.json)"]
    C --> D["4. Missing Operator? Extend DeriviaCore C++"]
    D --> E["5. 1-Command Audit & 7 Pure-Terrain Shots"]
    E --> F{"6. Pass Quantitative & Visual Gates?"}
    F -- "No (tune params / fix seam)" --> B
    F -- "Yes" --> G["7. Bind in landforms.json & Commit"]
```

## 2. Ten Empirical Laws (Mandatory Guardrails for All Models)

These laws were uncovered and verified across 6 mutually orthogonal geomorphology benchmarks
(`alluvial_river_plain`, `barchan_dune_field`, `karst_tower_peaks`, `glacial_arete_uvalley`,
`coastal_sea_cliffs`, `cuesta_ridge_valley`):

1. **Discrete Coastal Hop Scaling (`coastal_dist = distHops / 6.0`)**:
   - Ocean cells have `coastal_dist = 0.0`.
   - **1st-ring coastal land cells ALWAYS have `coastal_dist = 1/6 = 0.1667`**; 2nd-ring `= 0.3333`; 3rd-ring `= 0.5000`; $\ge 6$ hops inland `= 1.0`.
   - Never set `ramp_down` `max_val < 0.22` on coastal landforms or 100% of land cells will score `0`! For strict 1st-ring ocean margins (`coastal_sea_cliffs`, `fjord_trough`), use `ResponseCurve(mode="ramp_down", min_val=0.18, max_val=0.28..0.32)`.
   - Also remember `glob.tpi_1ring` and `glob.relief_1ring` include `-4000 m` ocean neighbors; for land-only neighborhood relief/TPI on lowlands, use `SphereNeighborhood(field=cell.elev_m, op="diff_from_mean" | "max", land_only=true)`.
2. **Continental Rain-Shadow Aridity–Elevation Coupling**:
   - On Derivia's coupled ocean-advection L4 planet (~`861` land cells out of `2,562`), hyper-arid cells (`precip_m < 0.28 m/yr`) sit predominantly in continental rain-shadow interiors at `elev_m = 400..2250 m` and `temp_c = 0..24 °C` (analogous to Earth's Tarim/Taklamakan/Gobi).
   - Never restrict general arid landforms (`erg_dune_sea`, `barchan_dune_field`, `yardang_ridges`, `badlands_gullies`) to `elev_m < 500 m` or `temp_c > 16 °C`; allow `temp_c` `ramp_up(-1.5 .. 11.0 °C)` and `elev_m` up to `2250 m` so only polar ice deserts are excluded.
3. **Unified Planetary Elevation Datum (`InputMacroElev.relief_gain = 1.0`)**:
   - Always set `"relief_gain": 1.0` on `InputMacroElev` in every live-world `.terrain.json`!
   - Scaling `macro.elev` by `< 1.0` scales the entire altitude above sea level (`mElev / vScale`), dropping high-elevation cells hundreds of meters below adjacent landforms and misaligning `climate.snowline_m` and `riverWaterY`. Control local flatness via `AlluvialSmooth2D` and bounded local operator amplitudes.
4. **Exogenous River Clearance, Coastal-Safe Floor Clamps & Downward Incision**:
   - Any planet cell can be crossed by an exogenous macro river (`climate.river_mask > 0`, e.g., the Nile crossing a dune sea or the Li River crossing Guilin karst).
   - Whenever a graph adds positive local relief $\Delta h > 0$ (`AeolianDune2D`, `KarstTower2D`, `TiltedStrata2D`, domes/cones), multiply $\Delta h$ by `1.0 - smoothstep(0.02, 0.45, climate.river_mask)`, pass the combined height through `ValleyCarve(depth_m=6..9, flat_bed_strength=0.92..0.95)` driven by `climate.river_mask`, and wire `OutputTerrain.water_mask` (`climate.river_mask` or `max(local_water, climate.river_mask)`). Otherwise water triangles will paint blue water climbing up dune or tower flanks!
   - **Coastal-Safe Floor Clamp**: NEVER hardcode `max(a, C)` (e.g., `max(a, 2.5)`) on a `floor_clamp` node! When a landform blends with an adjacent ocean cell or coastal estuary (`macro.signed_elev < 0`), a constant floor lifts the seabed into an artificial `+2.5 m` coastal shelf wall. ALWAYS wire `macro.signed_elev -> floor_clamp.b` and write `max(a, min(C, b))` so inland floors stay protected while submerged shelves and estuaries remain smoothly below sea level.
5. **Seam-Safety Invariant (`LIVE_SEAM max_edge_diff <= 0.05 m`)**:
   - `RuleGraphEngine::EvaluateHeightGrid` automatically sizes its chunk halo (up to `16` cells) to cover the exact domain of dependence of `DomainWarp2D(warp_amp <= 36 m)`, `ThermalTalus2D(iterations <= 3)`, `AlluvialSmooth2D(iterations <= 3)`, and `InputSlope`, guaranteeing `0.00000 m` seam on single-landform borders (`<= 0.03 m` on partial-blend borders).
   - **NEVER wire `StreamErosion2D.height` into `OutputTerrain.height`** (`StreamErosion2D` routes global D8 flow across the full grid width, causing `0.3–0.6 m` chunk steps; the static Linter emits a seam warning if detected). You MAY wire `height -> StreamErosion2D` and use `StreamErosion2D.flow_mask -> OutputTerrain.flow_mask` for rainwash gully shading.
6. **Softmax Anti-Crush & Weight Calibration**:
   - `CustomExpr` bytecode VM supports `clamp, min, max, abs, sqrt, pow, sin, cos, exp, log, floor, fract, step, smoothstep` and variables `a, b, c, d, p1, p2, x, z, pi` — **never use ternary `?:` or `mix`** (write `a + (b - a) * t`).
   - Keep hard physical zero-gates outside and take a fractional power of soft factors inside:
     $$s = \operatorname{clamp}\!\left(g_{\text{hard}} \cdot \bigl(\max(f_1 f_2 f_3, 0)\bigr)^{0.72} \cdot \eta_{\text{noise}},\, 0,\, 1\right)$$
   - Put `"weight"` (`1.3 .. 3.6`) and `"coherence"` (`1.1 .. 1.6`) inside `OutputSuitability.params` so `winner_pct` lands in its realistic abundance band (`2%–5%` specialized landforms; `5%–12%` major regional landforms).
7. **Two-Scale Authoring (macro vs gameplay scale)**:
   - The default world compresses distance $50\times$ and height $5\times$ (`world_gen.json`), so one planet landform cell is roughly `8–12 km` of playable ground and macro elevation arrives already divided by 5 through `InputMacroElev`.
   - Author local morphology at **gameplay + full-cell scale (Anti-Crowding Rule)**: meso features keep `1:1 – 1:5` of their real size (karst towers, dunes, cirques, sinkholes, gullies) so they feel grand to a walking character, while **macro landform-scale edifices and structural belts MUST be sized for the full `8–12 km` planet cell — NEVER shrunk to fit a `512 m` Lab window**:
     - Volcanoes (`stratovolcano`, `shield_volcano`, `volcanic_caldera`): `cell_size_m = 3600–5400 m`, `presence = 0.50–0.65` (~1–3 grand edifices per cell separated by broad volcanic aprons, never 40+ crammed craters).
     - Structural belts (`folded_gneiss_range`, `cuesta_ridge_valley`, `horst_graben`): `wavelength_m / block_width_m = 680–1900 m` with low-frequency massif/envelope modulation so wide valleys & basins breathe between ridges.
     - Glacial ranges (`glacial_arete_uvalley`, `alpine_high_range`): `trough_spacing_m = 880–1100 m`, `trough_half_width_m = 230–270 m` (grand Yosemite/Alpine scale).
     - Inspect macro landforms at `2048 m` or `4096 m` span in WorldGenLab / Codex / Regional Shaded-Relief Map.
   - Never add a constant offset larger than the local relief to `macro.elev`; positive edifices (volcanoes, ice sheets) must taper to `0 m` at their footprint so the `~680 m` Soft-Voronoi ecotone stays a gentle foothill ramp.
8. **Isolation Discipline for Parallel Authoring**:
   - A batch author owns exactly `terrains/<id>.terrain.json` and `distributions/<id>.dist.json`. Shared files (`landforms.json`, `landform_selection.json`, `i18n_zh.json`, macros, C++) are changed only by the coordinator; report missing operators or catalog edits instead of making them.
   - Because every new `.dist.json` shifts the softmax for all others, treat `winner_pct` as a coarse gate during authoring; the coordinator runs the final planet-wide abundance calibration.
9. **Physical Vector-Field Orientation (Zero Fixed-Angle Landforms)**:
   - NEVER disable vector-field alignment (`align_to_strike: false` or `align_to_wind: false`) on directional landforms! Every tectonic landform (`rift_valley`, `horst_graben`, `folded_gneiss_range`, `cuesta_ridge_valley`) MUST bind `align_to_strike: true` (driven by real planetary `cs.tectonicStrikeDir` + structural grain); every aeolian landform (`erg_dune_sea`, `barchan_dune_field`, `linear_seif_dunes`, `yardang_ridges`) MUST bind `align_to_wind: true` / `align: "wind"` (driven by planetary Hadley/Westerlies wind + synoptic curl + topographic contour deflection); every braided/fluvial landform (`braided_river_plain`, `floodplain_wetland`, `piedmont_fan`) MUST bind `belt_mode: "river"` aligned to `AlignMode::River` (`riverFlowX/Z`).
10. **Global Hydrology Sovereignty, Corridor Gating & Cryosphere Ice Heightfield**:
   - **No orphan full-cell water**: local `.terrain.json` graphs must NEVER paint full-cell river braids (`belt_mode: "full"`), ungated floodplain oxbows/channels across dry plains, or dense polka-dot water grids (`water_fill: true` at high density) independent of global hydrology. Gate fluvial floodplain/oxbow/braid water using `smoothstep(0.05, 0.28, max(climate.river_mask, climate.valley_mask))`, and keep glacial tarns (`Macro:f_cirque_tarn`), kettle lakes (`Macro:f_kettle_lakes`), and thermokarst ponds genuinely sparse (`density <= 0.16`, `cell_size_m >= 260 m`).
   - **Forced post-terrain carving to sea & biome water tinting**: global trunk rivers and Great Lakes are applied strictly AFTER landform rule graphs via `ApplyPostTerrainHydrologyAndCryosphere` (shared identically by `BuildChunkData` and `SampleAuthoritativeSurface`) using exact polyline distance, endpoint-pinned sinuous Catmull-Rom meanders with dynamic slope/discharge width, seaward estuary incision (`macroElevM > -40 m`), and biome/landform-aware river water tints (`ComputeBiomeWaterTint`) that blend seamlessly into ocean estuary plumes.
   - **Cryosphere freezing into terrain heightfield**: at sub-zero altitude-lapsed temperatures (`localTempC < -2°C`) or polar icecaps, lakes, tarns, rivers, tundra ponds, and polar ocean water automatically freeze into walkable solid ice heightfield (`ChunkData::iceMasks` & `SampleDetail::iceMask`), suppress liquid water rendering and flora/outcrop spawns (`iceMask > 0.28`), and suppress tiny liquid `order=1` headwater rills on high freezing peaks.

## 3. Complete Operator Pin & Parameter Reference

### 3.1 Planetary Distribution Nodes (`.dist.json`)
| Node `type` | Input Pins | Output Pins | Key `params` |
| :--- | :--- | :--- | :--- |
| `InputPlanetCell` | — | `elev_m`, `temp_c`, `precip_m`, `weathering`, `tectonic_strain`, `crust_age`, `coastal_dist`, `sediment_index`, `snowline_m`, `snowline_excess_m`, `ice_thickness_m`, `wind_speed`, `subsidence` | `{}` |
| `InputPlanetGlobal` | — | `tpi_1ring`, `tpi_3ring`, `relief_1ring`, `basin_enclosure`, `river_order`, `latitude_abs`, `rain_shadow`, `river_discharge` | `{}` |
| `InputLithologyMask` | — | `match` | `lithology` (`"Sedimentary"`, `"Limestone"`, `"Granitic"`, `"Basaltic"`, `"Gneiss"`, `"HydrothermalVein"`), `fallback_floor` (`0.05..0.68`) |
| `SphereNeighborhood` | `field` | `out` | `op` (`"mean"`, `"max"`, `"min"`, `"diff_from_mean"`, `"diff_from_max"`, `"fraction_above"`), `radius_hops` (`1..4`), `threshold`, `land_only` (`true`/`false`) |
| `SphereDistanceField` | `mask` | `dist_norm` | `threshold` (`0.3..0.6`), `max_hops` (`2..8`), `invert` (`false`) |
| `SphereNoise3D` | `amp_mod`, `freq_mod` | `value` | `freq` (`1.5..4.0`), `octaves` (`2..4`), `amp` (`0.18..0.35`), `offset` (`0.88..0.94`), `seed_offset` |
| `ResponseCurve` | `field` | `fitness` | `mode` (`"ramp_up"`, `"ramp_down"`, `"bell"`), `min_val`, `opt_low`, `opt_high`, `max_val` (`ramp_*` uses `min_val..max_val` only!) |
| `OutputSuitability` | `suitability` | — | `weight` (`1.0..3.8`), `coherence` (`1.0..1.7`) |

### 3.2 Local Pure-Terrain Morphology Nodes (`.terrain.json`)
| Node `type` | Input Pins | Output Pins | Key `params` & Physical Role |
| :--- | :--- | :--- | :--- |
| `InputMacroElev` | — | `elev`, `signed_elev` | `relief_gain: 1.0` (`elev >= 2.5 m` for inland; `signed_elev < 0` offshore for coastal/fjord graphs) |
| `InputClimate` | — | `temp_c`, `precip_m`, `river_mask`, `valley_mask`, `snowline_m`, `river_discharge`, `wind_x`, `wind_z`, `wind_speed` | Local projected prevailing wind `(wind_x, wind_z)`, routed macro river mask, and fluvial valley corridor `valley_mask` |
| `InputGeology` | — | `weathering`, `tectonic_strain`, `crust_age`, `coastal_dist`, `slope_dir_x`, `slope_dir_z`, `strike_x`, `strike_z` | 96 m regional downhill vector `(slope_dir_x, slope_dir_z)` & orthogonal tectonic strike `(strike_x, strike_z)` |
| `MeanderBelt2D` | `amp_mod`, `freq_mod` | `channel_mask`, `levee_mask`, `oxbow_mask`, `floodplain_mask`, `bank_asym` | `belt_freq`, `channel_width_m`, `floodplain_width_m`, `warp_amp_m`, `oxbow_strength`, `align_to_river` (`true`) — macro-river-coupled meandering trunk, asymmetrical cut-bank/point-bar, levee-detached crescent oxbows |
| `AeolianDune2D` | `amp_mod` | `dune_height`, `slipface_mask`, `crest_mask`, `interdune_mask` | `wavelength_m` (`85..220`), `height_m` (`10..42`), `stoss_ratio` (`0.65..0.78`), `crescent_bow` (`0.0..0.75`), `interdune_flat` (`0.15..0.40`), `ripple_amp_m`, `align_to_wind` (`true`) — enforces $\le 33^\circ$ dry-sand angle of repose |
| `KarstTower2D` | `amp_mod`, `density_mod` | `tower_height`, `doline_depth`, `joint_mask`, `cell_hash` | `cell_size_m` (`90..180`), `tower_height_m` (`45..110`), `doline_depth_m` (`6..18`), `tower_coverage` (`0.35..0.75`), `cone_steepness` (`1.6..2.8`), `warp_amp_m`, `jitter` |
| `GlacialTrough2D` | `height`, `ice_mod` | `height`, `trough_mask`, `arete_mask`, `tarn_mask`, `moraine_mask` | `trough_spacing_m` (`260..460`), `trough_half_width_m` (`70..140`), `trough_depth_m` (`40..95`), `u_exponent` (`2.1..3.0`), `arete_height_m`, `arete_sharpness`, `cirque_strength` |
| `CoastalProfile2D` | `signed_elev`, `rough_mod` | `height`, `cliff_mask`, `platform_mask`, `beach_mask`, `stack_mask` | `cliff_height_m` (`24..75`), `cliff_steepness` (`0.75..0.94`), `platform_width_m` (`24..65`), `bay_indent_m`, `bay_freq`, `stack_strength`, `beach_strength` — auto-centers Lab & verifier on `y = 0 m` shoreline |
| `TiltedStrata2D` | `base_height`, `strain_mod` | `height`, `scarp_mask`, `dip_mask`, `vale_mask` | `bed_wavelength_m` (`120..260`), `relief_m` (`25..75`), `dip_ratio` (`0.70..0.86`), `fold_warp_m`, `bed_steps` (`3..6`), `align_to_strike` (`true`) |
| `AlluvialSmooth2D` | `height`, `mask` | `height`, `deposition_mask` | `iterations` (`1..3`), `max_slope_deg` (`4..12`), `strength`, `fill_bias` — floodplain / playa / corrosion-plain leveling |
| `ThermalTalus2D` | `height`, `strength_mod` | `height`, `talus_mask` | `iterations` (`1..3`), `talus_angle_deg` (`32..62`), `strength` (`0.08..0.40`) — basal scree aprons |
| `Terrace` | `field`, `strength_mod` | `field` | `step_m` (`8..28`), `strength` (`0.4..0.92`), `hardness` (`0.5..0.9`), `jitter_m` — horizontal lava/limestone benches |
| `ValleyCarve` | `height`, `river_mask`, `depth_mod` | `height` | `depth_m` (`5..16`), `flat_bed_strength` (`0.85..0.95`), `levee_height_m`, `floodplain_flatness` — downward-only river incision |
| `NoiseFbm2D` / `NoiseRidged2D` / `VoronoiField2D` / `DomainWarp2D` | `amp_mod`, `freq_mod` / `field` | `value` / `field` | `freq`, `octaves`, `amp`, `warp_amp` (`<= 36 m`), `mode` (`"f1"`, `"edge"`, `"crater"`) |
| `MathCombine` / `CustomExpr` / `ClampRemap` / `MaskBlend` | `a, b` / `a, b, c, d` / `field` / `a, b, mask` | `out` / `field` | `op` (`"add"`, `"sub"`, `"mul"`, `"min"`, `"max"`, `"lerp"`), `expr` |
| `OutputTerrain` | `height`, `moisture`, `talus_mask`, `flow_mask`, `water_mask` | — | Terminal sink for `.terrain.json` |

### 3.3 Analytic Genesis Operators (`GeomorphOperators.cpp`, pointwise, halo-free, seam-exact)
| Node `type` | Input Pins | Output Pins | Key `params` & Physical Role |
| :--- | :--- | :--- | :--- |
| `FoldRidges2D` | `base_height`, `amp_mod` | `height`, `crest_mask`, `valley_mask` | `wavelength_m` (`260..1600`), `relief_m` (`40..400`), `asymmetry` (vergence), `plunge_wavelength_m`, `ridge_sharpness`, `crag_amp_m`, `align_to_strike` — strike-parallel anticline/syncline belts (Alps, Zagros, Appalachians) |
| `BraidedChannels2D` | `width_mod` | `depth`, `channel_mask`, `bar_mask`, `belt_mask` | `belt_mode` (`full` braidplain / `river` corridor), `channel_count`, `lane_width_m`, `channel_width_m`, `depth_m` (`1..4`), `wander_m`, `wander_wavelength_m` — slope-aligned interweaving threads and gravel bars. Subtract `depth`; wire `channel_mask` into `water_mask` |
| `DistributaryFan2D` | `amp_mod` | `height`, `channel_mask`, `lobe_mask`, `fan_mask` | `spacing_m`, `radius_m`, `apex_height_m` (fan `20..60`, delta `1..6`), `profile_exp`, `half_angle_deg`, `channel_count`, `bifurcation_radius_m`, `channel_width_m`, `channel_depth_m`, `meander_m` — downslope-opening bajada fans or bird's-foot/lobate deltas. `height` already includes channel incision |
| `VolcanoCone2D` | `amp_mod` | `height`, `crater_mask`, `flank_mask`, `lava_mask` | `cell_size_m`, `presence`, `radius_ratio`, `height_m`, profile $h = H(1-\rho^a)^b$ via `profile_a`/`profile_b` (strato `a=1,b=2`; shield `a=2.2,b=1`; cinder `a=1,b=1.15`), `crater_radius_ratio`, `crater_depth_m`, `gully_count`, `gully_depth_m`, `lava_lobe_amp_m` |
| `GullyNetwork2D` | `amp_mod` | `incision`, `gully_mask`, `interfluve_mask` | `spacing_m`, `depth_m`, `width_ratio`, `sharpness`, `orders` (`1..4`, dendritic hierarchy), `anisotropy` (downslope elongation), `plateau_fraction` (flat loess *yuan* tablelands), `warp_m` — subtract `incision` |
| `FaultBlocks2D` | `amp_mod` | `height`, `scarp_mask`, `graben_mask` | `mode` (`basin_range` tilted horst/graben blocks; `rift` stepped central graben with shoulders), `block_width_m`, `throw_m`, `tilt_fraction`, `scarp_width_m`, `rift_spacing_m`, `rift_width_m`, `rift_depth_m`, `step_count`, `shoulder_m` — add `height` |
| `IceSheet2D` | `bed_height` | `height`, `crevasse_mask`, `nunatak_mask`, `ice_mask` | `thickness_m`, `undulation_m`, `crevasse_spacing_m`, `crevasse_depth_m`, `crevasse_field_fraction`, `sastrugi_amp_m` — ice surface $\max(\text{bed}, \text{macro} + \text{thickness})$, nunataks where bedrock pierces |
| `FeatureStamp2D` | `base_height`, `density_mod`, `amp_mod` | `height`, `delta`, `mask`, `water_mask` | `shape` (`cone`, `crater`, `bowl`, `dome`, `column`, `mesa`, `ridge`), `cell_size_m`, `density`, `radius_ratio`, `height_m` (bowls negative), `elongation`, `align` (`none`/`wind`/`slope`/`strike`), `warp_m`, `crater_ratio`, `rim_ratio`, `water_fill` — generic F-layer scatter stamp |
| `AeolianDune2D.pattern` | — | — | `transverse` (default barchanoid), `linear` (seif ridges parallel to wind), `star` (pyramidal multi-arm peaks); all capped at the $33^\circ$ angle of repose |

### 3.4 F-Layer Feature Macros (`catalogs/landform_features.json`)
F-layer elements (10 m – 2 km) never compete in the planet softmax. Each is a `Macro:f_*` node
(`macros/f_*.macro.json`) with input `height` and outputs `height`, `mask` (and `water_mask` for lakes).
Embed them in the **host** `.terrain.json` listed in `host_landforms`, after the main morphology and
before the final `ValleyCarve` / floor clamp; `max()` every `water_mask` into `OutputTerrain.water_mask`
and `max()` scree/scarp masks into `talus_mask`. Gate them with host-internal conditions (river mask,
snowline, slope, near-sea-level band) rather than new distribution rules. Natural arches and lava tubes
need overhangs and stay out of the height-field F-layer (wonder/mesh structures only).

## 4. Verification Command & Quantitative Pass Gates

Always run the turnkey verification harness (without `--headless` so Vulkan Forward+ renders all 7 pure-terrain screenshots with Wonders/Flora/Settlements/Roads automatically OFF):

```powershell
& "C:\Users\zzh\Downloads\Godot_v4.3-stable_win64.exe\Godot_v4.3-stable_win64_console.exe" `
  --path "D:\CProject\TheUnchartedEarth\game" `
  --script "D:\CProject\TheUnchartedEarth\tools\verify_landform.gd" `
  -- "--landform=<id>" "--out=<absolute_output_dir>"
```

Use `--audit-only` during fast parameter tuning (~3 s/landform), then run full GPU capture and inspect all **7 PNGs** via `read_file`:
1. **Static Lint Gate**: `VALIDATE terrain_ok=true errs=[] warns=[]` and `VALIDATE dist_ok=true errs=[] warns=[]`.
2. **Planet Genesis Gate (`DIST_EVAL` & `<id>_lab_dist.png`)**: `winner_pct` within target abundance band (`1.5%–12%`); `SAMPLE_CELL` elevation, temperature, precipitation, and lithology match real-world genesis.
3. **Multi-Seed Morphology Gate (`EVAL` across seeds `20261219, 1337, 9001` at `512m` & `1024m`)**: Relief, `flat(<15°)%`, `cliff(>42°)%`, and `p90` slope match target geomorphology and stay consistent (`< 25%` drift) across seeds.
4. **Live Chunk Seam & Cross-Landform Boundary Gate (`LIVE_SEAM` & `CROSS_LF_SEAM`)**:
   - `LIVE_SEAM`: `matched == 72` and `max_edge_diff == 0.00000 m` (`<= 0.05000 m`).
   - `CROSS_LF_SEAM`: `matched == 72` and `max_edge_diff == 0.00000 m` (`<= 0.05000 m`) right on the chunk border straddling the transition between `<id>` and its neighboring landform (`ChunkSampler` automatically blends all active landforms' `.terrain.json` graphs via 2-ring $C^1$ Soft-Voronoi weights over a `~680 m` ecotone belt on a 1-cell-padded `(res+3)^2` grid).
5. **Pure-Terrain Visual Gate (`read_file` on all 7 PNGs)**:
   - `<id>_lab_{material,clay,contour,slope}.png`: unmistakable textbook 3D silhouette in clay & contour views; no corrugated 1D sine stripes, no needle spikes, no floating water.
   - `<id>_world_{aerial,eye}.png`: seamless bare terrain to the horizon, flat water surfaces (`normal.y > 0.94`), and clear human-scale geological readability.

## 5. Batch Production Blueprint for Remaining Catalog Landforms

Cheaper models (`flash` / `flash_lite`) can batch-produce all remaining landforms in `catalogs/landforms.json` (plus new classic Earth landforms) by following these verified operator blueprints:

| `landform_id` | Branch & Real-World Archetype | `.dist.json` Key Genesis Gates | `.terrain.json` Primary Operator Composition | Target Metrics (`512m`) |
| :--- | :--- | :--- | :--- | :--- |
| `erg_dune_sea` | Aeolian · Sahara / Rub' al Khali Star & Draa Erg | Hyper-arid `precip < 0.26 m`, `temp > 4 °C`, broad interior basin `coastal_dist > 0.25`, `sediment_index > 0.45` | Two cross-angled `AeolianDune2D` layers (`wavelength_m=210, height_m=36, crescent_bow=0.22` + secondary `110 m` oblique draa arms) + river clearance + `ValleyCarve` | Relief `28–48 m`, `cliff == 0%`, `max_slope <= 36°` |
| `yardang_ridges` | Aeolian Erosional · Lop Nur / Lut Wind-Fluted Yardangs | Hyper-arid `precip < 0.22 m`, high `wind_speed > 3.5 m/s`, `Sedimentary`, `sediment_index < 0.65` | Wind-aligned `AeolianDune2D(stoss_ratio=0.28, crescent_bow=0.08, interdune_flat=0.46)` inverted/sculpted with `Terrace(step_m=7)` + `ThermalTalus2D` | Relief `18–38 m`, streamlined wind corridors `flat 45–65%` |
| `salt_pan_basin` | Endorheic Playa · Salar de Uyuni / Bonneville | Closed basin `glob.basin_enclosure > 0.50`, `precip < 0.30 m`, `temp > 6 °C`, negative land TPI | `AlluvialSmooth2D(iterations=3, max_slope_deg=3.5, strength=0.92)` + `VoronoiField2D(mode="edge", freq=0.028, amp=0.55)` polygonal salt-crust ridges + shallow seasonal brine `water_mask` | Relief `2–10 m`, `flat >= 95%`, `cliff == 0%` |
| `limestone_plateau` | Karst Pavement · Causse / Burren / Yunnan Shilin | `Limestone` (`fallback_floor=0.12`), `elev 450..2100 m`, temperate/subtropical `precip 0.65..1.65 m` | `Terrace(step_m=18, strength=0.82)` + `KarstTower2D(tower_height_m=16, doline_depth_m=14, tower_coverage=0.28)` sinkhole pavement + grike `joint_mask -> flow_mask` | Relief `24–55 m`, `flat 55–75%`, sinkhole bowls |
| `fjord_trough` | Glacio-Marine · Geirangerfjord / Milford Sound | 1st-ring coast `coastal_dist <= 0.26`, cold `temp < 5.5 °C` or high `ice_thickness_m`, high `relief_1ring > 900 m` | `InputMacroElev.signed_elev` -> `GlacialTrough2D(trough_spacing_m=420, trough_depth_m=88, u_exponent=2.6)` + `CoastalProfile2D(cliff_height_m=64, cliff_steepness=0.92)` drowned below $y = 0\text{ m}$ | `min_h < -18 m`, sheer `60°–78°` fjord walls plunging into sea |
| `rolling_moraine_hills` | Periglacial · Kettle-Kame & Drumlin Drift Plain | Cool `temp -6..10 °C`, `elev 120..1200 m`, within `SphereDistanceField(max_hops=4)` of glaciated `snowline_excess_m > -200` mountains | `AlluvialSmooth2D` + flow-aligned hummocky `NoiseFbm2D` + `KarstTower2D(tower_coverage=0.0, doline_depth_m=11)` kettle-hole lakes (`water_mask`) | Relief `16–36 m`, `flat 65–82%`, `cliff == 0%`, kettle ponds |
| `basalt_flood_terrace` | Effusive Volcanic · Deccan / Columbia River Traps | `Basaltic` (`fallback_floor=0.14`), `elev 300..1900 m`, low-to-mid `crust_age < 0.35` | `DomainWarp2D(warp_amp=22)` + multi-tier `Terrace(step_m=16, strength=0.90, hardness=0.82)` + `ThermalTalus2D(iterations=2, talus_angle_deg=44)` + canyon `ValleyCarve(depth_m=14)` | Relief `45–85 m`, stepped flat trap benches + columnar scarps |
| `volcanic_caldera` | Explosive Volcanic · Crater Lake / Ngorongoro | `HydrothermalVein` or `Basaltic`, young `crust_age < 0.22`, high `tectonic_strain > 0.55`, `elev > 900 m` | `VoronoiField2D(mode="crater", freq=0.0024, amp=78)` + radial `StreamErosion2D.flow_mask` parasitic gullies + central caldera lake `water_mask` + `ThermalTalus2D` | Relief `65–120 m`, annular rim + flat crater floor/lake |
| `badlands_gullies` | Semi-Arid Fluvial · White River / Zhangye Badlands | Semi-arid `precip 0.16..0.52 m`, `Sedimentary`, `elev 350..1850 m`, moderate `relief_1ring` | High-frequency `NoiseRidged2D(freq=0.009, power=1.8, amp=38)` + `Terrace(step_m=9, strength=0.55)` + `ThermalTalus2D` + dense `StreamErosion2D.flow_mask` (`height` NOT wired!) | Relief `35–68 m`, dissected dendritic fin ridges |
| `piedmont_fan` | Alluvial Bajada · Death Valley / Tian Shan Piedmont | `SphereNeighborhood(op="diff_from_max", land_only=true) > 450 m` mountain wall + `elev 80..1350 m` | Regional slope-aligned `GlacialTrough2D`/`CustomExpr` radial fan cone + braided distributary `MeanderBelt2D(channel_width_m=12, oxbow_strength=0.1)` + `ThermalTalus2D` | Relief `22–48 m`, gentle `4°–11°` braided gravel apron |
| `folded_gneiss_range` | Orogenic Metamorphic · Alps / Appalachian Fold Belt | `Gneiss` (`fallback_floor=0.18`), `elev > 1350 m`, `tectonic_strain > 0.58` | `TiltedStrata2D(bed_wavelength_m=220, relief_m=62, dip_ratio=0.62, fold_warp_m=95)` + `NoiseRidged2D(amp=34)` + `ThermalTalus2D(talus_angle_deg=42)` | Relief `90–165 m`, high folded metamorphic ridges |
| `granite_highlands` | Plutonic Exfoliation · Sierra Nevada / Yosemite Domes | `Granitic`, `elev 750..2800 m`, moderate `weathering` | Broad `KarstTower2D(cell_size_m=175, tower_height_m=58, cone_steepness=1.45, tower_coverage=0.68)` exfoliation bornhardt domes + `NoiseRidged2D` + `ValleyCarve` | Relief `60–115 m`, rounded granite domes & joint valleys |
| `shield_peneplain` | Cratonic Shield · Canadian / Baltic Shield | Old `crust_age > 0.55`, `Granitic` / `Gneiss`, `elev < 780 m`, low `tectonic_strain < 0.48` | `AlluvialSmooth2D(iterations=3, max_slope_deg=7)` + low-amp `NoiseFbm2D(amp=11)` + glacial-scoured rock-basin lakes (`water_mask` in negative FBM hollows) | Relief `10–26 m`, `flat >= 82%`, shield lake network |

## 6. Marine / Ocean Landforms (`"domain": "ocean"`)

Planetary landform competition is **dual-domain**: `"domain": "land"` rules compete exclusively on subaerial cells (`elevation > 0 m`), while `"domain": "ocean"` rules compete exclusively on marine cells (`water_depth > 0 m`), with zero cross-domain MRF bleed.

### 6.1 Marine Tectonic Pins on `InputPlanetCell`
In addition to `ocean_depth_m`, `temp_c`, `crust_age`, `coastal_dist`, and `InputPlanetGlobal.relief_1ring` / `latitude_abs`, marine `.dist.json` graphs read real plate-tectonic boundary intensities directly from `Geo::CellSurface`:
- `divergent_strength` (`[0, 1]`): mid-ocean spreading ridge proximity & intensity.
- `trench_strength` (`[0, 1]`): oceanic subduction trench intensity.
- `convergent_strength` (`[0, 1]`): convergent subduction/collision belt intensity (drives volcanic island arcs behind trenches).
- `passive_margin` (`[0, 1]`): passive continental shelf & margin proximity score.

### 6.2 Mandatory Rules for Marine `.terrain.json` Graphs
1. **Always wire `InputMacroElev.signed_elev` (NEVER `elev`)**: `elev` is clamped at `+2.5 m` for land, whereas `signed_elev = macroElevM / vScale` preserves negative marine bathymetry.
2. **Match `SampleWorldSurface` ocean depth compression**: compress the macro bathymetry with `clamp(signed_elev / 6.0, -110.0, 1.5)` before adding local seafloor relief so shorelines (`-60..+10 m`) and cross-landform Soft-Voronoi transitions stay 100% continuous with zero vertical steps.
3. **Never clamp the seabed floor above `0 m`** (except intentionally emergent archipelagos):
   - Submerged bathymetric landforms (`continental_shelf_terrace`, `submarine_canyon_slope`, `mid_ocean_ridge`, `subduction_trench`, `abyssal_plain_hills`, `seamount_guyot_chain`) stay below `0 m`.
   - Emergent marine landforms (`volcanic_island_arc`, `coral_atoll_reef`) rise cleanly above `y = 0 m` (emergent volcanic cones or `+2..+6 m` annular coral motu rings enclosing `-3..-10 m` shallow lagoons) while remaining `"domain": "ocean"` so their surrounding seafloor and drop-off blend naturally into neighboring ocean cells.
4. **Catalog & Bindings**: mark `"domain": "ocean"` and include `"marine"` in `"tags"` inside `catalogs/landforms.json`, add `"domain": "ocean"` to the matching entry in `bindings/landform_selection.json` plus `OutputSuitability.domain = "ocean"` in `distributions/<id>.dist.json`. `ChunkSampler` automatically applies an inverted smoothstep `oceanMask` over `-60..+10 m` so marine graphs never leak onto inland continents.

## 7. Planetary GeoEdifice Layer (Discrete Volcanoes, 1D Island Arcs, Guyot Chains & Coral Atolls)

**NEVER use 2D cellular stamp operators (`VolcanoCone2D`, `FeatureStamp2D`) to tile volcanoes, calderas, volcanic islands, seamounts, or coral atolls across a cell!** Cellular stamping at `1–5 km` spacing fills a `16 km` L4 cell with dozens of identical circular cones/donuts ("trypophobia polka-dots").

Instead, discrete tectonic edifices and 1D volcanic/reef chains are solved **planet-wide** in `RebuildPlanetGeoEdifices` (`PlanetPostProcess.cpp`), stored in `PlanetDerivedData::placedEdifices` + `KdTree3 edificeIndex`, and evaluated organically (with multi-octave domain warping, rift buttresses, radial barrancos, submerged connecting arc ridges, and deep tidal Hoa passes) inside `ChunkSampler` (`ApplyGeoEdificesToPoint`) and `CellSimulation`:
- **Host `.terrain.json` graphs** (`stratovolcano`, `volcanic_caldera`, `shield_volcano`, `volcanic_island_arc`, `seamount_guyot_chain`, `coral_atoll_reef`) MUST remain clean continuous background terrain (ignimbrite plateaus, lava sheets, open ocean arc/pelagic basins) with zero cellular cone/ring spam.
- **Tectonic sparsity & 1D alignment**:
  - `Stratovolcano` / `Caldera` / `ShieldVolcano`: 1 grand asymmetric edifice per `7–9.5 km` cluster (+ at most 1 smaller rift-aligned satellite cone for stratovolcanoes, or 1 central caldera lake + resurgent dome for calderas).
  - `IslandArcVolcano` & `SeamountGuyot`: **1D curved/linear chains** aligned to `tectonicStrikeDir` / `tectonicMotionDir` (2–4 distinct organic islands or age-progressive guyots connected by a continuous underwater ridge, surrounded by open ocean).
  - `CoralAtoll`: 1–2 large (`2.7–5.2 km`) kidney/crescent-warped rings broken by 3–5 deep tidal Hoa passes into emergent motu islets (+ ~32% Bora-Bora barrier-reef stage with eroded central volcanic island).
