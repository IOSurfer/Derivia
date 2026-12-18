# Derivia

Derivia is a C++20 laboratory for procedural planetary geology. The current
kernel moves layered crust on a sphere and tracks the provenance of eroded
material. A synthetic magnetic field and an Earth reference field share
the same numerical evaluator.

## Build and run

Use CMake 3.20+, a C++20 compiler, Eigen 3.4, CLI11, nlohmann/json and
Catch2 v3. The CLI uses spdlog 1.12 or newer. If missing, CMake
downloads the checksum-pinned 1.15.3 archive during configuration. Install their CMake packages or set CMAKE_PREFIX_PATH to the
installation prefixes. Run from the repository root in a developer shell.

```sh
cmake -S Product -B build/world -G Ninja -DDERIVIA_WORLD_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/world
ctest --test-dir build/world --output-on-failure
cmake -E make_directory Workspace
build/world/Geoscience/DeriviaSim --config Data/example.json --output Workspace/crust.json
```

Copy [the example](Data/example.json) to Workspace before experimenting.
See [simulation controls and output](Docs/Simulation.md),
[architecture](Docs/Architecture.md), [data sources](Data/README.md)
and [Windows superbuild](Docs/BuildDesign.md).

## Atlas and model handbook

- [Atlas workflow](Docs/Atlas.md) covers building the offline viewer,
  replaying a history, following a deposit and testing a hypothesis.
- [Planet generation and evolution](Docs/Model.md) gives equations,
  units, assumptions, implementation rules and scientific sources.
- [Simulation controls](Docs/Simulation.md) lists parameter limits and
  the v3 snapshot contract and mesh benchmarks.

From DeriviaApps/Atlas, run `npm ci` and `npm run build`. Open
build/Atlas/index.html under the repository root and drop a v3 or legacy v2 snapshot.

Use a Markdown reader with math and Mermaid support for the illustrated
handbook. Doxygen renders the same formulas with MathJax 3. Its default
uses jsDelivr. For offline use, install MathJax under Workspace with
`npm install --prefix Workspace/mathjax mathjax@3.2.2` and configure the
build/world tree with
`-DDERIVIA_MATHJAX_PATH=../../../../Workspace/mathjax/node_modules/mathjax`.
This path is relative to the generated HTML directory. It must point to
the package root containing es5.

## API documentation

Install Doxygen 1.9 or later. Reconfigure, then build the DeriviaDocs
target and open build/world/Docs/html/index.html. Pass
`-DDERIVIA_BUILD_DOCS=ON` at configure time to generate documentation
with every default build. Warnings fail the documentation target.

## Archived Atlas v1

The [offline viewer](Archive/Atlas-v1/Atlas.html) accepts the original
[atlas format](Archive/Atlas-v1/Model.md). Generate a matching file with
`build/world/World/DeriviaCLI --seed 42 --width 180 --output Workspace/planet.json`.
Open the HTML file and select planet.json. The new crust format has
moving parcels and requires a separate client. Set DERIVIA_BUILD_ATLAS_V1
to OFF to omit the legacy targets.

## Contributing

Use English in code, documentation, diagnostics and tests. Include model
units, limits and an invariant test with each new process. Keep datasets
specific to a run, import experiments and temporary scaffolding in Workspace.

[GPL v3](LICENSE) · [Third-party data and licensing](Data/README.md)
