# Planet model v1

## Coordinates and data ownership

DeriviaWorld owns the simulation. PlanetCLI serializes its read-only
columns. Atlas reads exported data without running any simulation.
Future regional terrain, MUD and 3D clients should query the same planet
by seed, model version, location and epoch.

The grid has W even longitude cells (16–720) and H = W/2 rows. Cell
centers are at 360(x + 0.5)/W − 180 degrees east and
90 − 180(y + 0.5)/H degrees north. Longitude wraps. Rows stop short of
the poles. Weight global statistics by cosine of latitude.
Cartesian +X crosses Greenwich, +Y crosses 90° E and +Z points north.

The atlas stores rows from north to south, west to east within each row.
Read cells[y * W + x] using the fields array. Each history array uses
history_fields and epochs_ma, oldest first. A seed determines the initial
conditions. Climate iteration count depends on grid width. Reproduce a run
with the same width, seed, version and toolchain.

## Generation order

1. Seed 14 spherical Voronoi sites, Euler rotation vectors in radians per
   million years and buoyancies. Sample a continuous sum of spatial waves
   for background relief and copper availability. A tilted dipole supplies
   Bx, By and Bz in microtesla. It assumes a fixed magnetic axis.
2. Rotate sites every 5 million years over 40 million years. At each fixed
   column, project the nearest pair's relative velocity onto the boundary
   normal. Positive convergence raises terrain, divergence lowers it.
   Elevation relaxes toward buoyancy and relief. The first epoch starts
   from zero elevation. Plate centers in the file describe the present.
3. Boundary strain and opening drive hydrothermal activity. Accumulated
   vein potential depends on activity, strain and available copper.
   Iron and silica proxies depend on crustal buoyancy and tectonics.
   Iron, copper, silica, hydrothermal activity and vein potential are
   independent indices in [0, 1]. Convergence is signed and dimensionless.
   There is no mass balance or mineral grade prediction.
4. Elevation is in meters relative to sea level. Sediment thickness and
   total crustal thickness are in meters beneath the solid surface.
   Sample measures depth from the higher of sea level and land surface,
   traversing water, sediment, optional felsic crust, mafic crust and mantle.
5. Present-day temperature in °C depends on latitude and elevation.
   Prescribed wind belts drive deflected surface currents with coastal
   blocking. East and north components use m/s. Upstream mixing moves
   ocean heat and atmospheric moisture. Humidity is a relative index.
   The grid overrepresents polar regions and the transport scheme is
   resolution dependent.

## Next experiments

| Work package | Acceptance check |
| --- | --- |
| Plate reconstruction | Advect crustal parcels across the date line and track creation and destruction separately from fixed-cell history. |
| Stratigraphy and erosion | Track dated layers and balance eroded, transported and deposited mass in a closed basin. |
| Geochemistry | Conserve Fe, Cu and Si inventories through melting, fluid transport and precipitation. Extract connected veins along fractures. |
| Ocean and atmosphere | Introduce area-weighted fluxes, pressure and seasonal forcing. Report water and energy residuals at two resolutions. |
| Regional queries | Sample the same column through adjacent terrain tiles and verify matching boundary profiles. |

The present generator has prescribed kinematics, a static dipole and
heuristic climate. It cannot resolve dynamo evolution, subduction geometry,
individual ore bodies or coupled ocean and atmosphere dynamics.
