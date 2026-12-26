# Kernel architecture

| Target | Owns | Depends on |
| --- | --- | --- |
| DeriviaMath | Surface grids, edge fluxes, rotations, harmonic gradients, 2D/3D procedural noise (`Noise.hpp`), SOTA spatial acceleration structures (`Spatial/`: `Aabb`, `Bvh`, `DynamicBvh`, `KdTree`, `SpatialHashGrid`) | Eigen |
| DeriviaGeo | Parcels, layer stacks, parameters, processes, multi-era drivers (`Orbital`, `Biosphere`, `Civilization`, `Equilibrium`), regional generation (`Terrain`, `SubsurfaceMesh`, `Specimen`) | DeriviaMath |
| DeriviaRuntime | JSON validation, unified `DataRegistry`, hybrid binary `ChunkStore` &amp; delta log (`Persistence`), sparse-set `WorldECS`, session lifetime | DeriviaGeo, nlohmann/json |
| DeriviaWorldGen | Engine-agnostic procedural rule-graph DAG engine (`RuleGraph`), `CustomExpr` bytecode VM, reusable `*.macro.json` subgraphs, spherical spatial operators, PDE &amp; graph-theory terrain solvers (`TerrainSolvers`), global topology fields &amp; 2-pass Potts/MRF Softmax landform &amp; biome competition (`LandformCompetition`), procedural L-System &amp; botanical/exotic primitive morphology DAGs (`FloraMorphology`), macro planetary &amp; micro-site flora distribution DAGs (`FloraDistribution`), tangent/Mercator projection &amp; deterministic hashes (`WorldProjection`), data-driven tuning (`WorldGenTuning`), 4-layer JSON worldgen catalogs (`WorldCatalog`), planetary hydrology/Great Lakes/geochemistry/wonder/settlement post-processing (`PlanetPostProcess`), deterministic 1890s structure placement, Beardifier terrain adaptation &amp; `/locate` tag search (`StructureSystem`), C2 spherical PBR globe &amp; Mercator atlas baking (`PlanetAtlas`), whole-cell &amp; connected multi-cell PDE simulation (`CellSimulation`), Hillaire (2020) physical sky atmosphere LUT baking (`SkyAtmosphere`), and server-authoritative continuous surface &amp; chunk spawn sampling (`ChunkSampler`) | DeriviaGeo, nlohmann/json |
| DeriviaLifeSim | Pure headless Sims-3-grade household life simulation kernel (`LifeTypes`, `LifeCatalog`, `LifeEngine`, `LifeScorer`, `LifePolicyNet`): realistic 6-motive physiology &amp; circadian sleep, timed moodlets, 20 traits, 10 skills, 12 materials, 16 crafting recipes &amp; royalties, 6 careers &times; 10 ranks, complex social tone ladder &amp; visitor Move-In, 1&ndash;3 long-term + 3&ndash;5 short-term wishes with cooldowns, autonomous buy/remodel/expand/career-switch, random events, JSON replay &amp; Markdown chronicle export, 6-axis emergence scorer, and compact `16&rarr;24&rarr;8` OpenAI-ES RL policy MLP | nlohmann/json |
| DeriviaSim | Paths, flags, JSON output and stderr diagnostics | DeriviaRuntime, CLI11, nlohmann/json, spdlog |
| DeriviaLifeBench | Headless CLI benchmark, replay/chronicle exporter, and OpenAI-ES RL trainer for `DeriviaLifeSim` | DeriviaLifeSim, CLI11, nlohmann/json |

The original DeriviaWorld and DeriviaCLI remain separate for replaying
Atlas v1. No rendering engine is required for either build.

## Reader guide

Follow the [simulation guide](Simulation.md) for controls and data layout,
[model reference](Model.md) for the governing equations and approximations,
and [Atlas workflow](Atlas.md) for visual inspection and replay.

## Hierarchical multi-scale simulation

Derivia separates planetary-scale evolution from local refinement while
keeping the **stratigraphic column** as the authoritative data backbone from
global cells down to regional drill-core specimens:

| Tier | Owns | Time and Spatial Scale |
| --- | --- | --- |
| Tier 0 · Planetary Tectonics &amp; Ledger | Plate rotation, boundary/mantle-plume fluxes, 73-element conservation (`Evolution`, `Geodynamics`) | Coarse icosphere parcels, Myr steps |
| Tier 1 · Planetary Surface Physics | Airy isostasy, GDH1 thermal subsidence, glacio-eustatic sea level, 3D three-cell wind, Stommel ocean gyres, coupled thermal advection, Priority-Flood, reefs/dunes, hypsometry (`Surface`, `SurfaceProcesses`) | Fixed dual cells after conservative remap; `GeologicalCoarse` vs `RegionalFine` presets |
| Tier 2 · Local Chunk &amp; Regolith Geomorphology | Gnomonic subcell placement, depth-ordered columns, local relief, outcrops, aeolian/impact redistribution (`Chunks`, `Landscape`, `SurfaceProcesses`) | Fine subcell grid inside one fixed cell, shorter geomorphologic sub-steps |
| Tier 3 · Regional 3D Structure, Hydrogeology &amp; Low-Poly Terrain | Stratigraphic-column-hosted faults/folds/intrusions/collapse (`Structure`), Darcy/Kozeny–Carman karst conduits (`Hydrogeology`), P–T facies &amp; drill cores (`Petrology`), hierarchical low-poly surface synthesis (`Terrain`) | Regional sampling volume &amp; watertight faceted mesh |

```mermaid
flowchart LR
  T0["Tier 0: Coarse Myr Tectonics & Ledger"] -->|Conservative Remap| T1C["Tier 1: Coarse Geological Climate & Ocean Gyres"]
  T1C -->|Finer steps & sharper Stommel boundary| T1F["Tier 1: Fine Hydro-Climatic Equilibrium"]
  T1C -->|Low-frequency datum & neighbor slope| LP["Tier 3: Hierarchical Low-Poly Terrain"]
  T1F -->|Rainfall, runoff & sea level| T2["Tier 2: Local Subcell Landscape Evolution"]
  T2 -->|Faulted & eroded strata relief| T3["Tier 3: Column Structure, Karst & Drill Cores"]
  T3 -->|High-frequency subcell surface & outcrops| LP
```

In this layered architecture, coarse planetary stages establish global sea level,
low-frequency topographic gradients, and continental-scale climate belts without
fine-grid overhead, while local stages refine subcell drainage, fault offsets,
and rock-hardness outcrops that combine into faceted `LowPolyTerrain` patches
with watertight shared patch boundaries.

## Spatial ownership

SurfaceGrid exposes read-only centers, solid angles, point location,
cyclic neighbor lists and unique shared edges. Icosphere owns the
hierarchy. Step caches spatial membership once after rotation. Geological
operators see the abstract grid. DiffusiveFlux and NetInflow accept
numeric arrays and have no knowledge of rock types or the ledger.
Hillslope selects samples, applies a donor budget and emits directed
diffusion requests. The ledger preserves both endpoints and provenance.
A parcel ID indexes its reference area even after it changes bins.

## Fixed-cell generation

DeriviaMath owns ConservativeRemap. It accepts unit sites and a convex
SurfaceGrid and returns sparse target rows. ESMF and TempestRemap provide
reference algorithms. The in-memory Eigen implementation uses the existing
mesh directly and avoids an offline mesh conversion step. D3 provides a
second Voronoi area calculation in the Atlas integration test.

DeriviaMath also exposes `LocalFrame`, `TangentOffset`, `CellPolygons` and `SubdivideCell` to build a local East-North-Up tangent chart on convex cells and intersect a uniform gnomonic grid with the cell's contributing moving Voronoi regions.

DeriviaGeo owns the immutable ChunkIndex. Build one per committed epoch
and reuse it for requested cells. For example, given a Runtime session,
radius in meters and local subcell resolution, use

```cpp
Derivia::Geo::ChunkIndex index(session.Grid(), session.Read(), radiusMeters);
auto chunk = index.Generate(cellId);
auto local = index.Subdivide(cellId, 4);
```

The index copies the state once. `Generate` builds independent columns with
parcel and plate IDs, footprint area and four original stack orders.
`Subdivide` partitions the fixed cell into spatially ordered `Subcell` tiles
using `LocalFrame` and `SubdivideCell`, computes depth-ordered crustal
`Stratum` thicknesses from the reference densities, tracks elevation relative
to the 12 km datum, flags multi-plate `plateBoundary` contacts and indexes
traceable differentiated `DepositSite` records in the crust, fluid and melt
stacks. Look up each surviving origin with `Session::Trace` in the same run.
Keep that event journal alongside the index. Cache keys should include run
identity, epoch, mesh level, subcell resolution and cell ID.

For finer-scale terrain relaxation and outcrop stripping, `Landscape.hpp`
inside `DeriviaGeo` provides `LandscapeParameters`, `LocalLandscape` and
`EvolveLandscape(localChunk, params)`. It evolves differential bedrock datum
uplift, 4-neighbor hillslope diffusion and 8-neighbor D8 stream-power incision
over closed subcell columns while keeping every crustal rock channel,
differentiated element mass and stratum origin strictly conserved.

## Adding a process

An Operator receives a read-only Step after plate rotation. It returns
mass transfer requests in kg, indexed by persistent parcel IDs. The
evolution kernel debits layers from the top, queues depositions and
validates each conserved channel before replacing the live state.
All operators see the same pre-withdrawal state. Conflicts follow
registration order. Excess withdrawals reject the entire step.
The session registers reconstruction, tectonics, magmatism,
hydrothermal exchange and erosion as separate operators. Geometry changes
and new deposits are visible to operators on the next step. The ledger
checks the three source channels and all known element masses before
committing. Its relative tolerance is 1e-10 with a 1 kg reference floor.

A layer retains a compressed three-component mixture until selective
melting or leaching occurs. The ledger then expands element masses using
the ordered catalog. For an effective partition coefficient D and trial
fraction f, the extracted share is $f/(D(1-f)+f)$. A scalar search
matches the requested mass. Solving the smaller phase directly avoids
cancellation near complete depletion. Use Session::Mass on a specific
layer. Session::Query is for original bulk reference values.

For a new reservoir, add a stack, include it in both inventory checks
and the serializer, and update the independent audit. Every material
movement has a unique source layer and a unique deposit ID. A transfer
that crosses layers produces multiple journal entries.

### Decoupled multi-era DAGs and state machines

Post-tectonic eras (`Biosphere`, `Civilization`, `Equilibrium`) decouple
individual physical, ecological, and socioeconomic rules into explicit nodes
scheduled by `MechanismGraph<StateT>` (`Mechanism.hpp`). Each node declares
its `id`, `dependsOn` edges, optional `guard` predicate, and `execute` step,
and runs in deterministic topological order with runtime `Register`, `Replace`,
`Remove`, and `SetEnabled` hooks.

```mermaid
flowchart LR
  subgraph BioDAG["DefaultBiospherePipeline (kyr)"]
    BO["orbital_climate"] --> BP["geological_pulse"]
    BO --> BS["biome_succession (BiomeCatalog + FSM)"]
    BP --> BS
    BS --> BR["regime_state_machine (EcologyCatalog FSM)"]
  end
  subgraph CivDAG["DefaultCivilizationPipeline (dynamic yr)"]
    CE["expansion_migration"] --> CT["tech_culture_economy (Tech FSM)"]
    CE --> CD["diplomacy_warfare (Diplomacy FSM)"]
    CT --> CD
    CT --> CA["artifact_precompute"]
  end
  subgraph EqDAG["DefaultEquilibriumPipeline (monthly)"]
    EO["orbital_insolation"] --> ET["thermal_hydrology"] --> EB["biome_harvest"] --> EE["economic_balance"]
  end
```

All biome envelopes, climate regime transitions, civilization archetypes, tech
eras, and diplomacy transitions are parsed inside `DeriviaRuntime` (`Registry.hpp`)
from JSON catalogs (`Data/biomes.json`, `Data/ecology.json`, `Data/civilization.json`)
and validated as pure-value structs in `DeriviaGeo` without introducing JSON
dependencies across the `DeriviaGeo` target boundary.

## Host boundary

The CLI demonstrates a host. It loads configuration and reference text
and passes them to Runtime::Parse. A Session owns one simulation, has no
global clock and emits structured records through a caller-supplied
callback. A callback must be nonthrowing and must not re-enter Tick.
Read returns a borrowed view. Copy the required values before stepping.

Session::Tick accepts an explicit duration and an optional observer
that receives the committed state, elapsed interval and an event span.
The span expires on callback return. A regional solver can subdivide
that interval on a separate clock. Feed changes back as requests at a
later geological boundary. Callbacks run after commit and should not throw.
No finer-scale solver is active by default.

For a future Godot GDExtension, keep each Session on one worker. Load
resources through Godot's file API, enqueue commands at step boundaries
and publish copied arrays of positions, plate IDs and selected abundances
to the main thread. Route the log callback through a queue. Keep scene
nodes, engine types, file paths and render coordinates in the adapter.
Use double precision in the kernel and convert to local space before
rendering. No Godot binary or stable C ABI is shipped yet.

### Engine-agnostic procedural worldgen boundary

`DeriviaWorldGen` (`DeriviaCore/WorldGen/`) isolates the complete deterministic,
server-authoritative world generation pipeline from any rendering engine or
network transport:

- `WorldProjection`: tangent-plane charts (`TangentFrame`), Mercator UV round-trip
  mapping, and cross-platform 64-bit hashes (`HashU64`, `Hash01`, FNV-1a `HashString64`).
- `WorldGenTuning`: data-driven hydrology, geochemistry, settlement plateau,
  terrain synthesis, and chunk spawn parameters loaded from `Data/worldgen_tuning.json`
  (mirrored into client `worldgen/` directories).
- `WorldCatalog`: data-driven 4-layer catalogs (`lithologies`, `landforms`, `biomes`,
  `flora`, `props`, `wonders`) and environmental binding rules loaded from JSON.
- `PlanetPostProcess`: Barnes (2014) Priority-Flood hydrology with Strahler orders,
  1-ring road index, weathering/geochemistry/alteration fields, wonder placement, and
  settlement plateau pads (`PlanetDerivedData`).
- `StructureSystem`: deterministic placement of 1890s modular templates, terrain-adaptive
  curved spline structures, and expedition ruins with C1 Hermite Beardifier pads,
  viaduct endpoint abutments that preserve rivers, 3D KD-tree queries, and `/locate`
  tag search across structures, settlements, and wonders.
- `RuleGraph` and `LandformCompetition`: procedural DAGs, `CustomExpr` bytecode VM,
  `*.macro.json` subgraphs, spherical topology indices, and Potts/MRF Softmax
  landform competition.
- `ChunkSampler`: continuous `SampleWorldSurface` queries and pure POD `ChunkData`
  heightfields, seamless border normals, and deterministic `ChunkSpawnInstance` lists.

Clients convert `ChunkData` to engine meshes and MultiMesh instances, while CLI
audits and dedicated servers consume the exact same coordinates, heights, and
interactable spawn identifiers directly.

```mermaid
flowchart LR
  CAT["WorldCatalog (JSON)"] --> PP["PlanetPostProcess"]
  PRJ["WorldProjection"] --> PP
  PP --> CS["ChunkSampler (ChunkData & Spawns)"]
  RG["RuleGraph & LandformCompetition"] --> PP
  RG --> CS
  CS --> CLI["DeriviaSim / Offline Audits"]
  CS --> SRV["Dedicated Server Authoritative State"]
  CS --> GDE["Godot GDExtension Adapter (ArrayMesh & UI)"]
```

## Numerical choices

- [GPlates finite rotations](https://www.gplates.org/docs/pygplates/generated/pygplates.FiniteRotation.html)
  inform the Euler-axis representation. Derivia uses constant angular
  velocities and Eigen rotations.
- [libigl upsample](https://libigl.github.io/dox/namespaceigl.html)
  provides triangle refinement. The kernel uses existing Eigen primitives
  to retain site IDs and adjacency at each normalization step. It builds
  the dual directly from known connectivity. Atlas tests independently
  recompute areas with [D3](https://github.com/Fil/d3-geo-voronoi).
- [SHTOOLS](https://github.com/SHTOOLS/SHTOOLS/blob/master/docs/pages/mydoc/real-spherical-harmonics.md)
  documents normalization conventions. Derivia evaluates Cartesian solid
  harmonics and differentiates the scalar potential with Eigen AutoDiff
  to avoid a polar longitude singularity. The supported maximum degree
  is 13. Tests use independent geocentric reference values.


## Modeling references

- [Cortial et al. (2019), Procedural Tectonic Planets](https://doi.org/10.1111/cgf.13614)
  motivated procedural contacts. Relative motion at the midpoint is
  projected onto the direction between the parcels and its tangent.
  Convergence moves thin crust to the overriding mantle reservoir or
  thickens continental crust. Divergence draws from a finite reserve
  into neighboring melt. Emplacement creates crust on later steps.
- [Tackley (2025), tracer nudging](https://doi.org/10.5194/gmd-18-8651-2025)
  describes gaps and excess sampling after advection. The local discrete
  repair in Derivia uses neighboring surplus bins. It does not implement
  the paper's continuity-based correction equation.
- [Physically-based analytical erosion for fast terrain generation (2024)](https://www-sop.inria.fr/reves/Basilic/2024/TGSC24/)
  inspired a local linear stream-power approximation. The drainage graph
  follows strictly descending edges. With downstream height frozen, the
  model removes a fraction $1-\exp(-K\Delta t\sqrt{A}/L)$ of local relief, limited
  by available height, a rate cap and one quarter of the drop.
- [pyMelt batch chemistry](https://pymelt.readthedocs.io/en/latest/_modules/pyMelt/chemistry.html)
  informed the retention rule. The same tunable rule drives leaching in
  this game model. The coefficients are illustrative.
- Spatial acceleration structures in `DeriviaCore/Math/Spatial/` follow
  [Wald (2007)](https://www.sci.utah.edu/~wald/Publications/2007/ParallelBVHBuild/fastbuild.pdf)
  16-bucket binned-SAH flat preorder BVH construction,
  Erin Catto's Box2D dynamic fat-AABB BVH (branch-and-bound SAH sibling search with
  AVL rotations, GDC 2019),
  [Maneewongvatana &amp; Mount (1999)](https://www.cs.umd.edu/~mount/Papers/cgc99-smkd.pdf)
  sliding-midpoint KD-trees (`KdTree2`/`KdTree3`), and
  [Teschner et al. (2003)](https://matthias-research.github.io/pages/publications/tetraederCollision.pdf) /
  Müller (2022) compact 2-pass CSR spatial hash grids (`CompactHashGrid2`/`3`,
  `DynamicHashGrid2`).
