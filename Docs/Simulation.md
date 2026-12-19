# Simulation guide

One run starts with a generated crust at elapsed time zero. Myr denotes
one million years. The default simulation advances ten two-Myr intervals.
This is an experimental model for fictional planets.

Read the [model equations](Model.md) alongside the parameter tables.
The [Atlas workflow](Atlas.md) explains how to compare two runs.

## Controls

Start from [example.json](../Data/example.json). Version 2
rejects unknown keys. The CLI reads reference files from Data by default.
Use --data to select another directory.

| Parameter | Example | Meaning and useful changes |
| --- | --- | --- |
| version | 2 | Schema version for this input. |
| seed | 42 | Unsigned 32-bit world identity. Magnetic randomness runs on a separate stream. |
| mesh_level | 4 | Integer 0–7. Levels 0, 3, 4 and 5 have 12, 642, 2562 and 10242 cells. Each refinement splits a triangle into four. |
| radius_km | 6371.2 | 100–100000. A larger planet moves through a smaller angle at the same linear speed. |
| plate_count | 14 | 1–256, bounded by cell count. One plate isolates rigid drift. |
| plate_speed_cm_yr | 5 | 0–100. Maximum speed at right angles to each Euler axis. Zero freezes drift. |
| continental_fraction | 0.38 | 0–1. Selects the highest ranked regions of a seeded smooth field, rounded to whole cells. |
| crust_mixing | 0.25 | 0–1. Sets the maximum share of upper crust exchanged with an equal mass of lower crust before the run. Zero preserves pure layers. |
| erosion_m_myr | 35 | 0–5000. Upper limit in equivalent meters of material at 2700 kg/m³ per Myr. Zero disables erosion, including the stream-power term. |
| field_model | procedural | procedural or igrf14_2025. The Earth preset requires radius_km = 6371.2 and ignores the three synthetic field controls. |
| equatorial_field_uT | 30 | 0–500. Dipole strength at the magnetic equator in microtesla. Zero removes the synthetic field. |
| tilt_deg | 11 | 0–180. Tilts the dipole away from the spin axis. Longitude is seeded. |
| multipole_fraction | 0.12 | 0–1. Perturbs the dipole with degree n = 2–6 coefficients bounded by this fraction of dipole strength divided by n². Zero gives a pure dipole. |
| step_myr | 2 | Greater than zero and at most 100. Smaller steps resolve changes in neighboring parcels. |
| steps | 10 | 0–10000. Zero exports initial conditions. Event and layer memory grow with transfers. Avoid combining the maximum grid and step counts. |
| log_level | info | quiet, info or debug. Debug adds one record per committed step. |

Try two runs with the same seed and erosion disabled. Change only the
dipole tilt. The normals, layer masses and plate IDs should match exactly.


## Process controls

Use a small JSON file with --override to change only selected settings.
Objects merge recursively. The final snapshot includes the merged input.
For example, use the following to slow tectonic transport and favor
copper extraction.

```json
{
  "plate_speed_cm_yr": 2,
  "log_level": "debug",
  "processes": {
    "partition": { "Cu": 0.08 },
    "boundary_response": 0.06
  }
}
```

```sh
build/world/Geoscience/DeriviaSim --config Data/example.json --override Workspace/tuning.json --log Workspace/run.jsonl --output Workspace/new.json
```

The CLI uses a per-run spdlog logger. The default sink is stderr. The
optional file sink appends JSON Lines. Debug adds elapsed time and event
counts after each commit. Fatal CLI errors go to stderr. Use a different
path for the snapshot. The snapshot is the authoritative event journal.

| Key in processes | Example | Effect |
| --- | --- | --- |
| diffusion_km2_myr | 0 | 0–1000000 km²/Myr. Zero disables shared-edge hillslope transport. Try 12 at level 3. Increasing this coefficient steepens the response to relief until the donor cap binds. |
| gap_reach | 1.25 | 0–4 equivalent cell widths. Repair nearby gaps by moving a surplus parcel to an empty adjacent cell. Zero disables correction. |
| mantle_km | 30 | 0–300 km of accessible source material. Uses the basalt endmember as a placeholder. Zero starts without a deep reserve. |
| boundary_response | 0.12 | 0–10. Converts normal strain to a transfer fraction, capped at 20% per step. Zero disables boundary events. |
| transform_ratio | 1.5 | Positive, up to 100. Shear speed above this multiple of normal speed produces a transform event. |
| stream_power_per_myr | 0.02 | 0–10. Larger values favor incision at steep drops with large upstream drainage. Zero retains the capped erosion rule alone. |
| melt_per_myr | 0.05 | Controls extraction when the top mantle batch is recycled crust. |
| emplacement_per_myr | 0.45 | Converts melt into solid crust. |
| leaching_per_myr | 0.03 | Transfers differentiated melt into the mobile fluid reservoir. |
| precipitation_per_myr | 0.5 | Deposits fluid-borne material into crust. |
| partition | {"Cu": 0.25, "Ni": 3, "La": 0.08, "U": 0.05} | Symbol to effective retention coefficient, 0.001–1000. Below one favors the extracted phase. Above one favors the residue. Unlisted elements use one. |

Reservoir rates range from 0 to 10 per Myr. A rate k requests the fraction
$1-\exp(-k\Delta t)$, capped at 45% per pathway. Processes can be disabled
independently. Omitting the entire processes object selects the older
drift and erosion controls without an initial mantle inventory. The
snapshot writer always emits version 3.

To migrate a configuration, change version to 2 and replace rings with
mesh_level. Choose the nearest cell count. For example, 32 rings and
level 4 represent 2048 and 2562 samples respectively. Check plate_count
against the new size. An unchanged seed generates a different planet.
The CLI rejects v1 inputs to avoid reinterpreting old experiments.
Atlas still reads existing v2 snapshots.

## Reading derivia.crust.v3

Cartesian +Z points north. +X crosses longitude zero and +Y crosses 90° E.
The mesh object has type icosphere-voronoi. Its centers are unit Cartesian
vectors in initial parcel order. Multiply solid_angles by $R^2$ with radius
in meters for parcel reference areas. Each edges entry contains four
values [lower cell ID, higher cell ID, first unit endpoint, second unit
endpoint]. Endpoint winding is unspecified. Positive flux runs from
lower to higher ID. Use the arc between endpoints for the interface and
the arc between centers for the gradient distance. The mesh stays fixed.
Each parcel retains its original array index and plate. Advance normals
with omega_rad_myr, then apply any relocation to the center of target_cell.
The final field_nT vector is Cartesian and static in the planet frame.

Each parcel contains four stacks, crust, mantle, melt and fluid. Read
each from bottom to top. A layer records origin, time_myr and kg in
three source channels. New layers have the ID of their creating event.
Initial layer IDs are assigned by parcel, crust bottom to top followed
by mantle. Use an override with steps set to zero for the initial ledger.

Each event identifies its process, source and destination reservoirs,
parcel indices, parent layer, creation time and source time. Traverse
parent IDs to trace provenance. Transform and relocation events have no
material or parent. Negative normal speed means convergence. A transform
reports unsigned shear speed. Withdraw all material before depositing
within a step. Remaining source layers retain their IDs.

For differentiated layers and events, use elements_kg in element_order.
Otherwise multiply the three source masses by the corresponding fractions
and sum. The three masses are provenance tracers after fractionation.
Coverage describes the proportion of source material represented by the
reference measurements. Missing analyses remain unknown. Only 50 of 73
elements have complete source coverage.

## Optional final remap

The v3 mesh can contain overlaps, one row per fixed cell. Each entry is
[source parcel ID, overlap in steradians, fraction of source stock].
The rows cover the target areas. Fractions sum to one **per source**.
This additive extension is emitted by default. Use --no-remap to omit it.
Existing v3 files and v2 snapshots remain readable. Generate a separate
stop to inspect the remap at another epoch.

For an end-to-end comparison run the same executable with and without
--no-remap using the timing protocol below. The measured overhead
includes JSON writing. The last row uses an unmoved initial grid.

| Level | Steps | Without (s) | With (s) | Extra bytes |
| --- | ---: | ---: | ---: | ---: |
| 3 | 10 | 0.727 | 0.767 | 133775 |
| 4 | 10 | 1.907 | 1.969 | 536000 |
| 5 | 0 | 0.375 | 0.511 | 355022 |

## Resolution and limitations

The model is designed for fictional worlds. A moving parcel carries
an effective thickness. Height relative to a 12 km datum controls routing.
The boundary solver transfers material between stacks without a continuous
slab surface or a dynamic mantle. Corrections reduce local holes but cannot
guarantee complete coverage. The strongest candidate per donor is used.
Hydrothermal fluid is a mobile mass proxy. Neither equilibrium chemistry
nor independent water, heat or isotope budgets are simulated.

Start with the default level 4 and 10 steps. Memory increases with layer
count and the event journal. Shorter steps resolve contacts more often
and can change the resulting history. No timestep convergence is implied.

## Local performance comparison

These are wall-clock seconds for the CLI including startup, generation,
simulation, magnetic synthesis and JSON output. Windows x64, MSVC
RelWithDebInfo, seed 42, 14 plates, 2 Myr per step. Compare revision
b41f2ce with the v3 writer using each revision's example and the
overrides below. Use a separate output on the same disk per variant.
Warm each once and alternate forward and reverse order for five timed
runs. Report the median. The zero-step case isolates generation and
export together.

| Grid | Cells | Steps | Diffusivity in km²/Myr | Events | Seconds | JSON MB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 18 rings | 648 | 10 | disabled | 16090 | 0.646 | 21.7 |
| Level 3 | 642 | 10 | 0 | 18136 | 0.704 | 24.0 |
| Level 3 | 642 | 10 | 12 | 57156 | 1.697 | 54.8 |
| 36 rings | 2592 | 10 | disabled | 48958 | 1.831 | 58.8 |
| Level 4 | 2562 | 10 | 0 | 55822 | 2.132 | 65.6 |
| 72 rings | 10368 | 0 | disabled | 0 | 0.239 | 3.9 |
| Level 5 | 10242 | 0 | 0 | 0 | 0.399 | 8.8 |

Level 4 took about 16% longer and recorded about 14% more events.
Geometry and per-layer history both contribute to file size. Different
seeds, resolutions and stack depths can change these ratios. These runs
cannot isolate the cost of point location. Leave hillslope diffusion
off for a compact baseline. Enable it explicitly when studying transport.

## Multi-era catalogs, custom events and chunk database

Beyond the tectonic baseline in [example.json](../Data/example.json), post-tectonic
planetary properties, ecological regimes, civilization rules, custom event
triggers and spatial chunk persistence are all configured externally in `Data/`:

| Catalog file | Controls | Key extensible structures |
| --- | --- | --- |
| [geochemistry.json](../Data/geochemistry.json) | Goldschmidt element partitioning & active transport preset | 26-element `partition` channels (`melt`/`fluid`) plus crust `erosion_m_myr`, `diffusion_km2_myr`, `stream_power_per_myr`, `melt_per_myr`, `leaching_per_myr` (auto-applied with `--eras` unless `--override` is set) |
| [planet.json](../Data/planet.json) | Orbit, solar flux, climate baseline & era step counts | `orbit` (`mean_obliquity_deg`, `solar_constant_w_m2`, `moon_period_days`), `climate` (`base_temp_equator_c`, `base_temp_pole_c`, `base_precip_m_yr`, `mean_ocean_depth_m`), `eras` (`biosphere_steps`, `biosphere_dt_kyr`, `civilization_steps`, `equilibrium_months`) |
| [biomes.json](../Data/biomes.json) | Biome classification, vegetation & soil templates | `biomes` (`id`, `priority`, `legacy_class`, `min_temp_c`..`max_elev_m`, `max_slope_rad`, `extra_conditions`, `soil_depth_m`, `canopy`, `shrub`, `grass`, `npp_scale`, `rgb`) and optional `succession` FSM |
| [ecology.json](../Data/ecology.json) | Orbital-biosphere dynamics & climate regime FSM | Relaxation rates, `veg_albedo_feedback_c`, `monsoon_amplitude`, `npp_max_kg_c_m2_yr`, `regime_machine` (`Interglacial`, `Glacial`, `Pluvial`) |
| [civilization.json](../Data/civilization.json) | Habitability, multi-agent traits, tech DAG & FSMs | `habitability`, `expansion` (`target_factions`, `max_global_settled_fraction`, `step_start_years`..`step_end_years`), `archetypes` (`when`, bonuses, `traits`), `tech_tree` DAG prerequisites, `tech_progression` and `diplomacy_machine` |
| [events.json](../Data/events.json) | Cross-era rule-driven custom simulation events | `rules` (`id`, `era`, `category`, `priority`, `cooldown_steps`, `probability`, `when` predicates, `effect`: `temp_delta_c`, `precip_scale`, `treasury_delta`, `culture_delta`, `custom_metric`, `custom_delta`) |

### Multi-era & spatial database CLI options

Pass `--eras` and `--store` to `DeriviaSim` alongside the standard snapshot flags
to enable climate-coupled deep-time erosion (`SessionOptions::climateCoupledErosion`),
run the C++ multi-era pipelines (`Biosphere`, `Civilization`, `Equilibrium`),
embed their outputs under `"eras"` (including 4-tier exploration metrics) in the
exported JSON snapshot, and materialize an indexed binary chunk store
(`manifest.json`, `.dvc` blobs, and `world.deltas`). Whenever `--no-remap` is not
set, `DeriviaSim` also exports the authoritative C++ planetary `"surface"`
payload (topography, climate, pressure, winds, Stommel/THC ocean currents, and
Priority-Flood hydrology) directly into the snapshot header.

```sh
build/world/Geoscience/DeriviaSim --config Data/example.json --data Data --eras --store Workspace/world_db --chunk-resolution 4 --chunk-limit 32 --output Workspace/world-eras.json
```

| CLI flag | Default | Meaning |
| --- | --- | --- |
| `--eras` | off | Load `planet.json`, `biomes.json`, `ecology.json`, `civilization.json` and `events.json`, execute all multi-era DAG pipelines, and embed `"eras"` into the snapshot (cannot combine with `--no-remap`). |
| `--store` | empty | Directory path where `WorldDatabase` writes checksummed binary `LocalChunk` files (`.dvc`), append-only delta log (`world.deltas`), and spatial `manifest.json` index. |
| `--chunk-resolution` | `4` | Per-axis gnomonic subdivision resolution in `[1, 16]` for stored chunks. |
| `--chunk-limit` | `32` | Maximum fixed cells written to `--store` (`0` materializes every cell on the grid). |

### Adding a custom event rule in `Data/events.json`

Every rule in `rules` is checked deterministically per era step against current
metrics (`mean_temp_c`, `mean_precip_m_yr`, `settled_fraction`, `progress`,
`mean_soil_moisture`, or any custom metric) and discrete tags (`Interglacial`,
`Glacial`, `Pluvial`, `coastal`):

```json
{
  "id": "custom_ice_bloom",
  "era": "biosphere",
  "category": "Custom",
  "priority": 40,
  "cooldown_steps": 5,
  "probability": 1.0,
  "summary": "Cool orbital phase accelerates boreal carbon storage",
  "when": {
    "match_all": true,
    "metrics": [{ "metric": "mean_temp_c", "op": "lt", "value": 14.0 }]
  },
  "effect": {
    "temp_delta_c": -0.4,
    "precip_scale": 1.02,
    "custom_metric": "boreal_pulse",
    "custom_delta": 1.0
  }
}
```
