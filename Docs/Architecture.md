# Kernel architecture

| Target | Owns | Depends on |
| --- | --- | --- |
| DeriviaMath | Equal-area addressing, rotations, harmonic gradients | Eigen |
| DeriviaGeo | Parcels, layer stacks, parameters, processes and transfer events | DeriviaMath |
| DeriviaRuntime | JSON validation, composition lookup, logging, session lifetime | DeriviaGeo, nlohmann/json |
| DeriviaSim | Paths, flags, JSON output and stderr diagnostics | DeriviaRuntime, CLI11, nlohmann/json |

The original DeriviaWorld and DeriviaCLI remain separate for replaying
Atlas v1. No rendering engine is required for either build.

## Adding a process

An Operator receives a read-only Step after plate rotation. It returns
mass transfer requests in kg, indexed by persistent parcel IDs. The
evolution kernel debits layers from the top, queues depositions and
validates each conserved channel before replacing the live state.
All operators see the same pre-withdrawal state. Conflicts follow
registration order. Excess withdrawals reject the entire step.
The current Session registers Erosion. Direct Evolution clients can pass
a different ordered operator span.

A process that introduces melt, fluid or atmospheric exchanges needs a
named reservoir on both sides of the ledger. A future reaction solver
should balance individual elements across those reservoirs. Avoid
overloading bulk erosion events with changes in mineral identity.

## Host boundary

The CLI demonstrates a host. It loads configuration and reference text
and passes them to Runtime::Parse. A Session owns one simulation, has no
global clock and emits structured records through a caller-supplied
callback. A callback must be nonthrowing and must not re-enter Tick.
Read returns a borrowed view. Copy the required values before stepping.

For a future Godot GDExtension, keep each Session on one worker. Load
resources through Godot's file API, enqueue commands at step boundaries
and publish copied arrays of positions, plate IDs and selected abundances
to the main thread. Route the log callback through a queue. Keep scene
nodes, engine types, file paths and render coordinates in the adapter.
Use double precision in the kernel and convert to local space before
rendering. No Godot binary or stable C ABI is shipped yet.

## Numerical choices

- [GPlates finite rotations](https://www.gplates.org/docs/pygplates/generated/pygplates.FiniteRotation.html)
  inform the Euler-axis representation. Derivia uses constant angular
  velocities and Eigen rotations.
- [S2 Geometry](https://github.com/google/s2geometry/blob/master/src/s2/s2cell.cc)
  is a candidate for a hierarchical spatial index. The current latitude
  rings use exact uniform areas and have no hierarchy.
- [SHTOOLS](https://github.com/SHTOOLS/SHTOOLS/blob/master/docs/pages/mydoc/real-spherical-harmonics.md)
  documents normalization conventions. Derivia evaluates Cartesian solid
  harmonics and differentiates the scalar potential with Eigen AutoDiff
  to avoid a polar longitude singularity. The supported maximum degree
  is 13. Tests use independent geocentric reference values.
