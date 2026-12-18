# Simulation guide

One run starts with a generated crust at elapsed time zero. Myr denotes
one million years. The default simulation advances ten two-Myr intervals.
This is an experimental model for fictional planets.

## Controls

Supply every key from [example.json](../Data/example.json). Version 1
rejects unknown keys. The CLI reads reference files from Data by default.
Use --data to select another directory.

| Parameter | Meaning and useful changes |
| --- | --- |
| seed | Unsigned 32-bit world identity. Magnetic randomness runs on a separate stream. |
| rings | 2–256. Doubling the count quadruples the parcel count. Start at 32. |
| radius_km | 100–100000. A larger planet moves through a smaller angle at the same linear speed. |
| plate_count | 1–256, bounded by cell count. One plate isolates rigid drift. |
| plate_speed_cm_yr | 0–100. Maximum speed at right angles to each Euler axis. Zero freezes drift. |
| continental_fraction | 0–1. Selects the highest ranked regions of a seeded smooth field, rounded to whole cells. |
| crust_mixing | 0–1. Sets the maximum share of upper crust exchanged with an equal mass of lower crust before the run. Zero preserves pure layers. |
| erosion_m_myr | 0–5000. Upper limit in equivalent meters of material at 2700 kg/m³ per Myr. Zero disables erosion. |
| field_model | procedural or igrf14_2025. The Earth preset requires radius_km = 6371.2 and ignores the three synthetic field controls. |
| equatorial_field_uT | 0–500. Dipole strength at the magnetic equator in microtesla. Zero removes the synthetic field. |
| tilt_deg | 0–180. Tilts the dipole away from the spin axis. Longitude is seeded. |
| multipole_fraction | 0–1. Perturbs the dipole with degree n = 2–6 coefficients bounded by this fraction of dipole strength divided by n². Zero gives a pure dipole. |
| step_myr | Greater than zero and at most 100. Smaller steps resolve changes in neighboring parcels. |
| steps | 0–10000. Zero exports initial conditions. Event and layer memory grow with transfers. Avoid combining the maximum grid and step counts. |
| log_level | quiet, info or debug. Debug adds one record per committed step. |

Try two runs with the same seed and erosion disabled. Change only the
dipole tilt. The normals, layer masses and plate IDs should match exactly.

## Reading derivia.crust.v1

Cartesian +Z points north. +X crosses longitude zero and +Y crosses 90° E.
The initial grid uses equal intervals in longitude and sine of latitude.
Each of 2 × rings² cells has area 4πR² / cell count. Near the poles,
equal area still allows elongated cells.

Parcel ID is the zero-based array index. The initial position is its grid
center. Use the plate's omega_rad_myr to reconstruct any intermediate
position by rigid rotation. The final normal is unit length. field_nT is
a Cartesian vector on the reference sphere. The field is static in the
planet frame, including when the 2025 Earth preset is selected.

Layers run from bottom to top. Each entry contains the deposition time
and three masses in kilograms, ordered by channels. Initial layers have
time zero. Each event records withdrawal from a source parcel, the
source layer's deposition time and deposition on a destination parcel.
Within a step, apply all withdrawals in event order before any deposits.

To compute a layer's known elemental mass, take the dot product of its
mass vector and the element's fractions. The dot product with known gives
the mass covered by measurements. Divide by covered mass to estimate the
fraction in the measured portion only. Zero coverage means unknown.
The global elements table includes both inventories and final coverage.

## Model boundaries

Material follows plates through fixed spatial bins. Collisions can put
multiple parcels in a bin and leave others empty. There is no subduction,
crust creation or collision resolution yet. Height is a routing proxy
derived from thickness above a 12 km datum. Erosion selects the lowest
parcel in the same or an edge-adjacent bin and caps removal at one quarter
of the relief. This omits drainage networks, isostasy and compaction.

The three-component representation conserves the known elemental budget
during bulk transport. Chemical reactions, individual mineral species,
isotopes, independent metal enrichment and selective leaching require
additional reservoirs and transfer rules. Climate and hydrothermal indices
remain in the archived experiment.
