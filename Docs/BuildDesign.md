# Build design

The repository root orchestrates external projects. Product is the inner
CMake project that can resolve installed dependencies. For planet-only
development use the direct build in the [README](../README.md). Disable
DERIVIA_BUILD_TESTS to omit Catch2. The simulation library links Eigen.
CLI11 handles executable options. The runtime uses nlohmann/json for configuration.

## Windows superbuild

With MSVC, Python, CMake and Ninja available, run from the repository root

```powershell
python Scripts/configure_derivia.py
python Scripts/build_derivia.py
ctest --test-dir build/DeriviaProduct-build --output-on-failure
```

The configure script accepts --disable-cgal, --disable-ceres,
--disable-python and repeatable --cmake-arg options. Set --http-proxy and
--https-proxy when a network proxy is required; both default to the
`HTTP_PROXY` and `HTTPS_PROXY` environment variables (empty when unset).
Rebuild product code directly in a developer shell with
`cmake --build build/DeriviaProduct-build`.

## Dependency maintenance

- Add a configuration under Superbuild, include it in SuperBuild.cmake
  after prerequisites, append the target to DEP_LIST and pass its package
  path through DeriviaProduct_CACHE_ARGS. Link imported targets only
  where needed.
- Use the packaged CGAL release with its generated files. Disable GMP in
  consumer scopes too, so CGAL uses Boost.Multiprecision. Keep optional
  libigl modules off to avoid nested downloads.
- Eigen skips BLAS and LAPACK probes. Ceres uses MINIGLOG. ImGui builds
  through a local CMake template with GLFW and OpenGL backends.
- CPython uses PCbuild and an explicit MSVC toolset. The batch wrapper
  preserves quoted MSBuild properties across ExternalProject scripts.
  Use forward slashes in generated CMake commands. Python DLLs are copied
  beside the smoke test and reflection tests. Embedding applications may
  still need to set Python home to locate the standard library.
- Preserve environment values containing equals signs when importing
  vcvars. Quote empty proxy and download arguments to retain their positions.


## MSVC incremental builds

Keep the console code page consistent across configure and build commands.
Localized MSVC include messages can be misdecoded by Ninja. A symptom is
a successful incremental link followed by a crash after changing a public
header. Inspect `ninja -C build/world -t deps` and check that the Sim.cpp
object lists Session.hpp and Evolution.hpp. Zero tracked headers indicate
an invalid build.

On a Simplified Chinese MSVC installation with this symptom, run
`chcp 936` in a dedicated developer shell before both steps. Configure
a fresh build directory and rebuild. Check the dependency list again.
Other locales should use their matching code page.
