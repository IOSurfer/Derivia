---
name: verify-derivia
description: Build Derivia and audit spherical geometry, crust transfers, harmonic synthesis and elemental conservation after simulation or data changes.
---

Run from the repository root. Read Docs/Simulation.md for units. Use a clean output directory under Workspace. Preserve existing datasets.

1. Configure Product as described in README.md. Use an existing configured build/world if present. In an MSVC developer shell, use the configured compiler and Ninja. Check the native exit status before trusting cached executables. With MSVC and Ninja, inspect the Sim.cpp header dependencies as described in Docs/BuildDesign.md. Recover any zero-dependency build before testing.
2. Run `cmake --build build/world --parallel 4` and `ctest --test-dir build/world --output-on-failure`. Include the archived Atlas tests. If a test fails, isolate it with CTest -R and inspect the first failure.
3. Run the command below. Use the actual executable location for multi-config builds.

```sh
python .agents/skills/verify-derivia/scripts/audit.py build/world/Geoscience/DeriviaSim
```

4. Report the build mode, failing invariants, largest relative error and any coverage gaps. For reference coefficient changes, independently compare ppigrf.igrf_gc at the two positions in TestGeoscience.cpp using the same epoch and geocentric units. Never regenerate expected values from the implementation under test.
