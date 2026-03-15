# coff_loader

Windows COFF object loader that maps a relocatable `.obj` into memory, resolves symbols, applies relocations, sets section protections, and executes an entry symbol.

## Prerequisites

- Visual Studio Build Tools with the MSVC C/C++ toolset installed
- CMake installed at `C:\Program Files\CMake\bin\cmake.exe`
- `vswhere.exe` in [`build-tools\vswhere.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/vswhere.exe)
- `ninja.exe` in [`build-tools\ninja-win\ninja.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/ninja-win/ninja.exe)

## Repository Layout

- [`coff_loader.cpp`](/C:/Users/wammu/source/repos/coff_loader/coff_loader.cpp): loader implementation
- [`tests/fixtures/basic_return.c`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures/basic_return.c): minimal entry-point fixture
- [`tests/fixtures/relocation_data.c`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures/relocation_data.c): relocation coverage fixture
- [`tests/fixtures/import_kernel32.c`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures/import_kernel32.c): external import resolution fixture
- [`tasks/whoami.c`](/C:/Users/wammu/source/repos/coff_loader/tasks/whoami.c): identity-oriented payload source used for the `whoami.obj` artifact
- [`CMakeLists.txt`](/C:/Users/wammu/source/repos/coff_loader/CMakeLists.txt): build and test definitions
- [`CMakePresets.json`](/C:/Users/wammu/source/repos/coff_loader/CMakePresets.json): Ninja/MSVC configure, build, and test presets
- [`scripts/dev.ps1`](/C:/Users/wammu/source/repos/coff_loader/scripts/dev.ps1): helper that locates Build Tools, enters `VsDevCmd`, and runs the configured pipeline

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

## Direct CMake Usage

If you are already inside a Visual Studio developer shell, you can use the presets directly:

```powershell
"C:\Program Files\CMake\bin\cmake.exe" --preset msvc-debug
"C:\Program Files\CMake\bin\cmake.exe" --build --preset msvc-debug
"C:\Program Files\CMake\bin\ctest.exe" --preset msvc-debug
```

## Test Coverage

The current end-to-end tests verify:

- loading and executing a simple COFF object
- relocating data references inside the mapped image
- resolving an imported `kernel32.dll` symbol
- resolving the Windows identity APIs needed by the `whoami` payload

Each fixture is compiled into a raw `.obj`, then the test harness runs `coff_loader <fixture.obj>` and checks the process output.

The build also emits:

- `out/build/<preset>/payloads/whoami.obj`

That object is intended for teamserver-side task delivery.

## Notes

- The presets assume `cl.exe` is provided by `VsDevCmd.bat`.
- The presets point `CMAKE_MAKE_PROGRAM` at the repo-local Ninja binary.
- The loader currently targets native-host COFF objects only. Build the fixtures for the same architecture as the loader.
