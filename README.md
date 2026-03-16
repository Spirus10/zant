# zant

Windows COFF loader and implant runtime bundled into a single `zant.exe`.

## Commands

```powershell
zant load <path-to-obj> [entrypoint]
zant run [--url URL] [--heartbeat-seconds N] [--poll-seconds N] [--timeout-seconds N] [--clientid-path PATH] [--once]
```

`zant <path-to-obj> [entrypoint]` also works as a compatibility shortcut for `zant load`.

## Prerequisites

- Visual Studio Build Tools with the MSVC C/C++ toolset installed
- CMake installed at `C:\Program Files\CMake\bin\cmake.exe`
- `vswhere.exe` in [`build-tools/vswhere.exe`](build-tools/vswhere.exe)
- `ninja.exe` in [`build-tools/ninja-win/ninja.exe`](build-tools/ninja-win/ninja.exe)

## Repository Layout

- [`zant.cpp`](zant.cpp): unified CLI entrypoint for `load` and `run`
- [`loader/coff_loader.cpp`](loader/coff_loader.cpp): in-memory COFF object loader
- [`runtime/runtime.cpp`](runtime/runtime.cpp): registration, heartbeat, polling, and result upload loop
- [`tests/fixtures/basic_return.c`](tests/fixtures/basic_return.c): minimal entry-point fixture
- [`tests/fixtures/relocation_data.c`](tests/fixtures/relocation_data.c): relocation coverage fixture
- [`tests/fixtures/import_kernel32.c`](tests/fixtures/import_kernel32.c): import resolution fixture
- [`tasks/whoami.c`](tasks/whoami.c): identity-oriented payload source used for `whoami.obj`
- [`CMakeLists.txt`](CMakeLists.txt): build and test definitions
- [`CMakePresets.json`](CMakePresets.json): Ninja/MSVC configure, build, and test presets
- [`scripts/dev.ps1`](scripts/dev.ps1): helper that locates Build Tools, enters `VsDevCmd`, and runs the configured pipeline

## Recommended Workflow

Run the full configure, build, and test pipeline:

```powershell
.\scripts\dev.ps1 -Action all -Preset msvc-debug
```

Run stages individually:

```powershell
.\scripts\dev.ps1 -Action configure -Preset msvc-debug
.\scripts\dev.ps1 -Action build -Preset msvc-debug
.\scripts\dev.ps1 -Action test -Preset msvc-debug
```

Release build:

```powershell
.\scripts\dev.ps1 -Action all -Preset msvc-release
```

Operator release package:

```powershell
.\scripts\dev.ps1 -Action package -Preset msvc-release
```

## Direct CMake Usage

If you are already inside a Visual Studio developer shell, you can use the presets directly:

```powershell
"C:\Program Files\CMake\bin\cmake.exe" --preset msvc-debug
"C:\Program Files\CMake\bin\cmake.exe" --build --preset msvc-debug
"C:\Program Files\CMake\bin\ctest.exe" --preset msvc-debug
```

The main build output is:

- `out/build/<preset>/zant.exe`
- `out/build/<preset>/payloads/whoami.obj`
- `out/release/zant-<version>/`
- `out/release/zant-<version>.zip`

The release package contains only the operational artifacts:

- `zant.exe`
- `plugin/plugin.json`
- `plugin/manifest.json`
- `plugin/bin/plugin.exe`
- `plugin/artifacts/*.obj`

## Test Coverage

The current end-to-end tests verify:

- loading and executing a simple COFF object
- relocating data references inside the mapped image
- resolving an imported `kernel32.dll` symbol
- resolving the Windows identity APIs needed by the `whoami` payload

Each fixture is compiled into a raw `.obj`, then the harness runs `zant load <fixture.obj>` and checks the process output.

## Notes

- The presets assume `cl.exe` is provided by `VsDevCmd.bat`.
- The presets point `CMAKE_MAKE_PROGRAM` at the repo-local Ninja binary.
- The loader currently targets native-host COFF objects only. Build fixtures for the same architecture as `zant.exe`.
