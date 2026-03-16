# Build System Guide

## Purpose

This project builds one Windows executable, `zant.exe`, plus raw COFF object fixtures and payload artifacts. The build is intentionally narrow:

- build the unified `zant.exe` CLI with the Microsoft toolchain
- compile raw `.obj` fixtures for end-to-end loader tests
- emit task payload objects for runtime delivery
- keep local setup predictable from a normal PowerShell session

## Build Graph

[`CMakeLists.txt`](../CMakeLists.txt) is the authoritative build definition.

It builds:

- `coff_loader_core`, the shared in-memory loader library from [`loader/coff_loader.cpp`](../loader/coff_loader.cpp)
- `zant`, the single executable from [`zant.cpp`](../zant.cpp) plus the runtime sources under [`runtime/`](../runtime)
- fixture `.obj` files under `out/build/<preset>/fixtures`
- payload `.obj` files under `out/build/<preset>/payloads`

The unified executable exposes two workflows:

- `zant load <path-to-obj> [entrypoint]` for local loader execution and test coverage
- `zant run ...` for the long-lived runtime loop

## Target Layout

[`zant.cpp`](../zant.cpp) now owns command dispatch. It keeps the old loader flow available while routing runtime flags into [`runtime/config.cpp`](../runtime/config.cpp) and [`runtime/runtime.cpp`](../runtime/runtime.cpp).

[`cmake/RunLoaderTest.cmake`](../cmake/RunLoaderTest.cmake) invokes `zant load <fixture.obj>` so the loader tests continue exercising the executable boundary instead of linking directly to internals.

The fixture and payload object compilation stays separate because the product input is a relocatable COFF object, not a linked DLL or EXE.

## Presets And Tooling

[`CMakePresets.json`](../CMakePresets.json) defines the supported configure, build, and test entry points:

- `msvc-debug`
- `msvc-release`

The presets deliberately pin:

- `Ninja` as the generator
- `cl.exe` as both C and C++ compilers
- [`build-tools/ninja-win/ninja.exe`](../build-tools/ninja-win/ninja.exe) as `CMAKE_MAKE_PROGRAM`

[`scripts/dev.ps1`](../scripts/dev.ps1) is the preferred entry point from PowerShell. It locates Visual Studio with [`build-tools/vswhere.exe`](../build-tools/vswhere.exe), enters `VsDevCmd.bat`, and runs the requested CMake stage inside that environment.
It also builds the Rust plugin worker from [`plugin-src/`](../plugin-src) and stages a release package for operators.

## Outputs

For each preset, the important build outputs are:

- `out/build/<preset>/zant.exe`
- `out/build/<preset>/fixtures/*.obj`
- `out/build/<preset>/payloads/whoami.obj`
- `out/release/zant-<version>/`
- `out/release/zant-<version>.zip`

The release package contains:

- `zant.exe`
- `plugin/plugin.json`
- `plugin/manifest.json`
- `plugin/bin/plugin.exe`
- `plugin/artifacts/*.obj`

## Test Strategy

The fixture tests cover distinct loader responsibilities:

- [`tests/fixtures/basic_return.c`](../tests/fixtures/basic_return.c): basic object loading and entrypoint execution
- [`tests/fixtures/relocation_data.c`](../tests/fixtures/relocation_data.c): relocation handling
- [`tests/fixtures/import_kernel32.c`](../tests/fixtures/import_kernel32.c): imported symbol resolution
- [`tasks/whoami.c`](../tasks/whoami.c): runtime-output path used for the payload artifact

Each fixture is compiled directly to `.obj`, then executed through `zant load` by CTest. That keeps the tests aligned with the real executable interface and the real loader input format.

## Recommended Workflow

From the repo root:

```powershell
.\scripts\dev.ps1 -Action all -Preset msvc-debug
```

Or run the stages separately:

```powershell
.\scripts\dev.ps1 -Action configure -Preset msvc-debug
.\scripts\dev.ps1 -Action build -Preset msvc-debug
.\scripts\dev.ps1 -Action test -Preset msvc-debug
```

To generate an operator-facing release package:

```powershell
.\scripts\dev.ps1 -Action package -Preset msvc-release
```

If you are already in a Visual Studio developer shell, you can invoke CMake directly:

```powershell
"C:\Program Files\CMake\bin\cmake.exe" --preset msvc-debug
"C:\Program Files\CMake\bin\cmake.exe" --build --preset msvc-debug
"C:\Program Files\CMake\bin\ctest.exe" --preset msvc-debug
```

## Notes

- The build is intentionally Windows- and MSVC-centric because the loader targets Microsoft COFF objects.
- The fixture compile rules invoke `cl.exe` directly to produce raw `.obj` files without linker involvement.
- `scripts/dev.ps1` remains the easiest way to guarantee `cl.exe` is on `PATH` before configure, build, or test.
- The `package` action also runs `cargo build --release` under `plugin-src/` and copies the worker into `plugin/bin/plugin.exe` inside the staged release bundle.
