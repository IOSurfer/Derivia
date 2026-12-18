# Derivia

Derivia is a C++20 laboratory for procedural planetary geology. The first
prototype generates a spherical world, records its tectonic history and
exports an atlas for offline inspection. All fields are synthetic.

## Generate a planet

Use CMake 3.20+, a C++20 compiler, Eigen 3.4, CLI11, nlohmann/json and
Catch2 v3. Install their CMake packages or set CMAKE_PREFIX_PATH to the
installation prefixes. For a single-configuration Ninja build, run

```sh
cmake -S Product -B build/world -G Ninja -DDERIVIA_WORLD_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/world
ctest --test-dir build/world --output-on-failure
cmake -E make_directory Workspace
build/world/World/DeriviaCLI --seed 42 --width 180 --output Workspace/planet.json
```

Open [Atlas.html](DeriviaApps/Atlas.html) in a browser and select the JSON
file. Move over the map to inspect a column. The time slider applies to
the first five layers. Wind and current arrows show direction.

See [planet model](Docs/Planet.md) for assumptions, field units and next
steps, and [build design](Docs/BuildDesign.md) for the Windows superbuild.

## Contributing

Keep public code, documentation, diagnostics and tests in English. Add
invariant tests for new fields and document units, coordinate conventions
and seed behavior. Keep local datasets, one-off scripts, scaffolding and
generated atlases under the ignored Workspace directory.

Licensed under [GPL v3](LICENSE).
