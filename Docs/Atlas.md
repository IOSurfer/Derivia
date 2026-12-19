# Atlas workflow

Atlas is a local TypeScript client for derivia.crust.v3 and legacy v2. The C++ engine
owns geological state. Atlas projects, filters and reconstructs exported
data. It never runs geological rules or uploads a snapshot. The original
Atlas v1 viewer remains in Archive/Atlas-v1 for old maps.

## Generate a world and open it

1. Build the simulation using the repository README. From the repository
   root create Workspace and generate a baseline.

```sh
cmake -E make_directory Workspace
build/world/Geoscience/DeriviaSim --config Data/example.json --eras --store Workspace/baseline_db --output Workspace/baseline.json
```

2. Use Node 22.18 or later and npm. Run these commands from the repository
   root. Installation downloads the packages in package-lock.json.

```sh
cd DeriviaApps/Atlas
npm ci
npm run build -- ../../Workspace/baseline.json
```

3. Open Workspace/baseline.atlas.html in a modern browser. This standalone
   file includes a copy of the snapshot. Only distribute it if the underlying
   data may be shared. The smaller build/Atlas/index.html has no data.
   Drop any compatible JSON on it. Run npm run build without the file
   argument to generate only the small viewer.

There is no development server, CDN or browser extension requirement.
The embedding step serializes JSON into an inert data block. Rebuild
the standalone copy after changing either data or viewer code.

## Replay a snapshot

```mermaid
flowchart TD
  A[Validate snapshot and index events] --> B[Choose a step]
  B --> C[Find latest relocation or initial center]
  C --> D[Rotate to selected time]
  B --> E[Select origins born by this step]
  E --> F[Add later withdrawals to surviving mass]
  F --> G[Group by parcel and reservoir]
  D --> H[Rebuild spherical Voronoi cells]
  G --> I[Compute field and mask unknown values]
  H --> J[Project and draw]
  I --> J
  J --> K[Inspect layers and follow parent events]
```

## Read a map

Drag to turn the globe. Switch to **3D Low-Poly** in the scene toolbar to
inspect the displaced icosphere planet in flat-shaded 3D with directional sun
lighting, adjustable relief exaggeration, **Terrain detail** (1-level watertight
subdivision with ridged mountain and valley relief mapped onto the sphere),
**Day / Night** (solar terminator band coupled to active seasonal declination
with night-side settlement lights), **Spin axis** (`N`/`S` rotation axis and
dashed Equator reference ring), a sea-level vs. seafloor bathymetry toggle,
interactive cell picking, and **Export Planet OBJ** (exporting `g land` and
`g ocean` groups in kilometers). Use the wheel or zoom controls, then click a
parcel. Map switches to a global equirectangular projection. Use the
parcel number box to locate the same parcel after changing fields.
The crosshair centers the current selection. On small screens the map
comes first and controls appear below it.

For v3 files, enable **Fixed dual mesh** to draw the exported shared
edges in gold. Enable **Parcel edges** to compare the moving territories
with the fixed grid. Rewind to step zero to check alignment, then advance
to see drift. The inspector reports the selected parcel's initial area
in square kilometers. The fixed overlay is unavailable on ring snapshots.

D3 projects spherical Voronoi polygons centered on the moving samples.
The polygons approximate nearest-sample territories. Their apparent
areas change with motion and projection. Compute inventories using
kilograms, never pixel area. The globe applies lighting for depth.
Use the flat view and inspector for quantitative comparisons.

| Field | Source and interpretation |
| --- | --- |
| Crust thickness | Channel mass divided by density and initial area. Fixed palette from 0 to 48 km. Higher values retain the top color. |
| Isostatic elevation | Water-loaded Airy + GDH1 bathymetry and land relief relative to solved sea level in meters (fixed-cell mode only). |
| Precipitation | Mean annual rainfall from 3-cell wind moisture advection, subsidence modulation and orographic uplift in m/yr (fixed-cell mode only). |
| Surface temperature | Coupled ocean–atmosphere air temperature including gyre heat transport and adiabatic subsidence warming in °C (fixed-cell mode; updates monthly in **1-Year Cycle**). |
| Soil moisture &amp; humidity | Fractional soil moisture bucket driven by seasonal rainfall and evaporation (fixed-cell mode only). |
| Surface pressure | Barometric air pressure in hPa from coupled land–sea sea-level pressure centers and hypsometric lapse scaling (fixed-cell mode; updates monthly in **1-Year Cycle**). |
| Snowpack &amp; glacier | Seasonal snow water equivalent and alpine/continental glacier storage in m (fixed-cell mode; updates monthly in **1-Year Cycle**). |
| Groundwater storage | Delayed subsurface aquifer thickness in m feeding baseflow and dry-channel recharge (fixed-cell mode only). |
| Dynamic lakes | Endorheic and floodplain lake depth in m expanding or drying across snowmelt and monsoon seasons (fixed-cell mode only). |
| Thermal anomaly | Departure $T - T_{\text{rad}}$ from uncoupled radiative equilibrium on a symmetric blue–white–red scale in °C (fixed-cell mode only). |
| Ocean currents | Barotropic Stommel ocean gyre speed in m/s over ocean cells (zero streamfunction on land; fixed-cell mode only). |
| 3-cell vertical air | Area-balanced Hadley–Ferrel–Polar vertical velocity in mm/s (+ ascent, − subsidence; fixed-cell mode only). |
| River discharge | Priority-Flood routed continental runoff in $\text{m}^3/\text{s}$, displayed on a logarithmic scale (fixed-cell mode only). |
| Biomes | Twelve Whittaker and marine biome classes (or C++ `BiomeCatalog` rules) driven by climate, altitude and slope (fixed-cell mode only). |
| Net primary productivity | Annual carbon fixation rate ($\text{kg C}/\text{m}^2/\text{yr}$) from the Biosphere pipeline (fixed-cell mode only). |
| Standing biomass | Equilibrium carbon pool ($\text{kg C}/\text{m}^2$) along ecological succession (fixed-cell mode only). |
| Soil depth | Regolith / organic soil thickness in meters driven by vegetation cover and moisture (fixed-cell mode only). |
| Civilizations | Geographically seeded multi-agent polities with bounded pre-1930s land/maritime expansion and historical keyframes (fixed-cell mode, `--eras`). |
| Exploration tiers | Highest per-cell Fog of War tier reached across polities: `Unknown`, `Rumored`, `Surveyed`, or `Detailed` (fixed-cell mode, `--eras`). |
| Wildness / Civilization | Complementary continental wilderness vs. settled civilization index in $[0, 1]$ ($1 =$ untamed wilderness; fixed-cell mode, `--eras`). |
| Artifact potential | Precomputed archaeological accumulation and climatic/burial preservation index (fixed-cell mode only). |
| Plate identity | Persistent zero-based plate ID. Colors are categorical. |
| Plate speed | Magnitude of the cross product of angular velocity and normal, multiplied by radius in km and divided by 10. Units are cm/yr. |
| Element abundance | Selected reservoir's known element mass divided by its total mass, multiplied by one million. Only shown with full reference coverage. |
| Reservoir mass | Sum of all three mass channels across the selected stack in kg. |
| Layer count | Surviving batches in the selected stack. |
| Event frequency | Events involving the parcel in this step, optionally filtered by process. A local movement counts once. |
| Magnetic intensity | Norm of the exported Cartesian field in µT. Only the final sample is available. |

Continuous fields other than thickness use the current frame's range.
Compare numerical values when switching steps. Gray means empty or
partially covered on the abundance map. Zero with full coverage is a
measurement. Use **Currents &amp; wind** when remapped to fixed cells to
overlay cyan Stommel ocean current arrows on oceans and gold surface trade/westerly
wind arrows on continents, and toggle **Roads &amp; cities** to overlay polity trade
corridors and tiered settlements. Use Run details to see planetary surface
diagnostics (sea level, land fraction, bimodal hypsometric separation, mean
precipitation and ocean/ice volumes) plus **Multi-Era &amp; Equilibrium**
metrics (active biomes, polity settlement fraction, roads, and 10-year
thermal drift stability) alongside global initial and final element masses,
source coverage and the merged input settings. Reported drift
compares the totals supplied by the writer. An independent ledger audit
is required to verify those totals.

## Compare moving and fixed inventories

At the final step enable Fixed dual mesh and toggle Remap to fixed cells.
Keep the camera still and compare crust thickness using its fixed scale.
The inspector reports the moving thickness at the fixed cell center and
the number of contributors. Other continuous legends can rescale. Check
the displayed numbers before comparing colors.

Plate identity uses the largest individual footprint. The layer count
counts fragments. Layers lists their source parcels in reverse origin
order across columns. Choose one to follow its original lineage.
Locating an event switches to moving parcels. Speed, event frequency
and magnetic intensity remain parcel-only. Stepping back returns to the
moving view. Remapping requires a snapshot with final overlap rows.

Open the **Subcells** tab while remapped to fixed cells to inspect a $4 \times 4$
gnomonic East-North partition of the selected cell. Colors follow the
active map field using each tile's physical area, dashed borders mark
subcells crossed by a plate contact, and selecting any polygon displays
its local elevation relative to the 12 km datum and depth-ordered crustal
strata from surface outcrop down to the base. A West–East stratigraphic
cross-section below the plan view slices the active row by physical base
and surface elevation (coloring upper, lower, oceanic crust and
gold-highlighted differentiated layers), while each stratum card reports its
top-down drill-core rock unit, diagnostic mineral assemblage, P–T metamorphic
facies, temperature, pressure and any matched metallogenic deposit system with
ore minerals. Toggle **Local relief &amp; outcrops**
to run closed-chunk hillslope diffusion, D8 incision and outcrop stripping in
place and inspect net thickness change and drainage area. Selecting a stratum
opens its **Origin** event chain.

Open the **Eras** tab while remapped to fixed cells to inspect planetary/orbital
state (obliquity, solar constant, tidal forcing, climate regime), live
**Heliocentric Planet Orbit** and **Lunar Tide** diagrams (including land-only
vs. global soil moisture), spatial
`ChunkStore` / `WorldDatabase` statistics when exported with `--store`, a
**Civilization History** scrubber (`Final` / step slider) that replays past
polity territory keyframes on the **Civilizations** map layer, a polity summary table (`Scale`, `Era`, `Techs`, `Det / Surv / Rum`, `Pop`) &amp; color-coded diplomacy matrix, an inline 120-month equilibrium SVG time
series (mean temperature vs. economic balance), and a filterable list of
biosphere, civilization, natural/tech discovery, equilibrium and custom rule events (`All`, `Biosphere`,
`Civilization`, `Discoveries`, `Equilibrium`, `Custom rules`). Selecting any era event focuses
the map directly on the affected fixed cell. Atlas uses the C++ `"surface"` and
`"eras"` payloads as its single source of truth; eras-only layers and the **Eras**
tab are enabled only for snapshots exported with `--eras`.

Note on **1-Year Cycle**: while remapped at the final step, enable **1-Year
Cycle** below the timeline and press **Play Year** or scrub **Jan–Dec** to
animate monthly changes in atmospheric ITCZ &amp; vertical wind, rotating 2D
seasonal monsoon winds and reversing ocean gyre vectors (**Currents &amp; wind**),
temperature, soil moisture, river runoff, planetary heliocentric position, lunar
phase &amp; tides, and harvest productivity.

Open the **Terrain** tab while remapped to fixed cells to inspect the interactive
3D hierarchical low-poly terrain mesh synthesized from coarse neighbor slopes
and refined `LocalChunk` subcell strata. Drag to orbit, scroll to zoom, adjust
vertical exaggeration, switch flat-shaded modes (**Elevation &amp; ice**, **Biomes
&amp; coast**, **Rock lithology**, **Metallogenic deposits**), toggle **Local
relief &amp; outcrops**, inspect fluvial channels and coastline facets, or
download either the surface mesh (**Export OBJ**) or **Subsurface Caves &amp; Ore**
grouped geometry (**Export Caves &amp; Ore OBJ**).

## Trace one deposit

1. Select a process such as precipitation. Choose a parcel with a high
   event count on the map. The event list includes matching events
   through the displayed step. The map counts just that step.
2. Select a record to follow its parent chain. A zero-parent movement
   represents geometry alone. Material records terminate at an initial
   layer. Selecting a chain record locates its destination at the current
   time. Use the time slider to see that parcel at deposition.
3. Select the crust reservoir. Layers are ordered newest first. The
   colored strip shows their mass shares. Choose Cu or Ni and compare
   layer concentrations with the aggregate in the inspector.
4. Rewind to generation and advance one step at a time. The timeline
   histogram counts all events per step regardless of map filters.
   Elapsed time increases from zero. A value of 20 Myr means twenty
   million years after generation.

## Run a controlled experiment

Keep the same executable, reference files, seed, grid and step duration.
Save a one-variable override in Workspace/experiment.json, for example
`{"processes":{"leaching_per_myr":0}}`. Run from the repository root.

```sh
build/world/Geoscience/DeriviaSim --config Data/example.json --override Workspace/experiment.json --output Workspace/control.json
```

With the default initial conditions, an empty fluid stack and disabled
leaching should yield no precipitation. Check that both runs still
conserve known element masses. Save the two inputs, revision, seed,
observed parcel IDs and numeric values with the experiment.

### Check hillslope transport

Set mesh_level to 3. Inside processes, set diffusion_km2_myr to 0 for
the control and 12 for the experiment. Keep erosion_m_myr at zero in both runs to isolate hillslope
movement. Filter events by diffusion in the second run. Trace one
deposit back to its donor. Diffusion events should be absent in the
control. Compare known global element masses in both runs.

## Implementation and validation

| Module | Responsibility |
| --- | --- |
| src/model.ts | Validate format, index events, reconstruct frames and trace parents |
| src/fields.ts | Compute physical quantities, units, missing values and colors |
| src/map.ts | Project and pick spherical cells using d3-geo and d3-geo-voronoi |
| src/main.ts | Coordinate selections, timeline, file handling and inspector |
| build.mjs | TypeScript bundling via esbuild, dependency notices and optional snapshot packaging |

A new field should define its unit, valid time range, missing-data rule,
aggregation and legend. Add a test with a known answer. A new snapshot
version should have an explicit reader instead of silently changing the
interpretation of existing files. Dependencies are locked. The generated
HTML includes the bundled packages' license notices.

Run npm test in DeriviaApps/Atlas after building the kernel. Set
DERIVIA_SIM to the absolute executable path for a nonstandard build.
The test generates short histories and compares positions, layer IDs and
element masses with independently stopped runs. A browser smoke test
uses installed Chrome through playwright-core. Set ATLAS_BROWSER to
msedge for Edge. Pass the input and optional embedded copy as arguments.

```sh
npm run test:browser -- ../../Workspace/baseline.json ../../Workspace/baseline.atlas.html
```

The browser test assumes the example scenario with at least one step.
It checks loading, picking, map modes, inspector navigation, invalid
input recovery and mobile width. It writes a screenshot in Workspace.

The current implementation reads the whole file, stores event indices
and rebuilds the tessellation when the timeline changes. Its memory use
grows with parcels, layer batches and event history. Reduce mesh level or
steps before trying very large worlds. The current reader assumes a
constant time step and constant plate angular velocities. Variable
steps or changing plate IDs would need explicit frame metadata.
