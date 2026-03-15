# Build System Guide

## Purpose

This project uses a deliberately small build system to solve a narrow problem:

- build the `coff_loader` executable with the Microsoft toolchain
- compile a few raw COFF object fixtures for end-to-end testing
- keep developer setup predictable on Windows without requiring a pre-opened Developer Command Prompt

The result is a CMake-based build that is intentionally biased toward Windows, MSVC, and repo-local tooling.

## Build System Components

### `CMakeLists.txt`

[`CMakeLists.txt`](/C:/Users/wammu/source/repos/coff_loader/CMakeLists.txt) is the authoritative build definition.

It does four main jobs:

1. Declares the project languages and language standards.
2. Builds the `coff_loader` executable from [`coff_loader.cpp`](/C:/Users/wammu/source/repos/coff_loader/coff_loader.cpp).
3. Applies compiler definitions and warning levels.
4. Defines the fixture compilation and test registration logic.

Important decisions in this file:

- `project(coff_loader LANGUAGES C CXX)` enables both C and C++ because the loader itself is C++, while the test fixtures are plain C source files compiled into `.obj` files.
- `CMAKE_C_STANDARD 11` and `CMAKE_CXX_STANDARD 20` lock the language levels to known baselines. This reduces ambiguity across machines and makes the build intent explicit.
- `CMAKE_CXX_EXTENSIONS OFF` disables compiler-specific C++ dialect extensions. That improves consistency and makes it clearer when the code depends on standard language behavior.
- `target_compile_definitions(coff_loader PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)` trims the Windows header surface and prevents `min`/`max` macro collisions. That is a common defensive choice in Windows-native C++ projects.
- The warning policy is compiler-aware:
  - MSVC gets `/W4 /EHsc /permissive-`
  - non-MSVC compilers get `-Wall -Wextra -Wpedantic`

Those flags reflect two goals:

- keep the project warning-clean at a reasonably strict level
- make the code compile in a standards-conforming mode rather than silently accepting permissive behavior

### `add_coff_fixture(...)`

The custom `add_coff_fixture` function in [`CMakeLists.txt`](/C:/Users/wammu/source/repos/coff_loader/CMakeLists.txt) is the key build-system abstraction.

Each fixture:

- starts as a C source file under [`tests/fixtures`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures)
- is compiled directly into a COFF `.obj`
- is wired into CTest as an end-to-end execution test

This design is intentional. The loader is not supposed to load a final executable or DLL. It is supposed to load relocatable COFF object files. Compiling test fixtures directly into `.obj` files keeps the tests aligned with the product's real input format.

Key choices in the fixture compile command:

- `add_custom_command(...)` is used instead of `add_library(...)` or `add_executable(...)` because the desired artifact is the raw object file itself, not a linked binary.
- `COMMAND "${CMAKE_C_COMPILER}" ...` invokes the compiler directly. That keeps the output shape under precise control and avoids extra linker behavior.
- `/c` tells `cl.exe` to compile only and not link.
- `/TC` forces C compilation. This prevents accidental C++ interpretation if file handling or future naming changes introduce ambiguity.
- `/GS-` disables buffer security checks in the fixture objects.

The `/GS-` choice deserves explicit explanation. The fixtures are not general-purpose application code. They are small loader inputs meant to exercise relocation, import resolution, and entry-point execution. Stack-cookie instrumentation would introduce extra compiler-generated dependencies and runtime expectations that are unrelated to the loader behavior being tested. Disabling it keeps the fixture objects minimal and focused.

The function also creates:

- an output directory under `${CMAKE_CURRENT_BINARY_DIR}/fixtures`
- a custom target named `<fixture>_obj`
- a CTest entry with the same fixture name

The custom target is marked `ALL`, which means fixture objects are produced during a normal build without requiring a separate manual target selection. That lowers friction for local development and keeps `ctest` inputs available after a standard build.

### `cmake/RunLoaderTest.cmake`

[`cmake/RunLoaderTest.cmake`](/C:/Users/wammu/source/repos/coff_loader/cmake/RunLoaderTest.cmake) is the test harness executed by CTest.

It:

- validates that the loader path, object path, and expected output were passed in
- runs `coff_loader <fixture.obj>`
- captures `stdout`, `stderr`, and the exit code
- normalizes Windows line endings
- fails if the process exits non-zero
- fails if `stdout` does not exactly match the expected string

This is a simple but deliberate testing strategy. The harness validates the loader through observable process behavior rather than internal implementation details. That keeps the tests stable even if the loader internals change.

### `CMakePresets.json`

[`CMakePresets.json`](/C:/Users/wammu/source/repos/coff_loader/CMakePresets.json) defines the supported configure, build, and test entry points.

The project currently exposes two presets:

- `msvc-debug`
- `msvc-release`

Important decisions in the preset file:

- `generator: "Ninja"` standardizes the backend generator across environments.
- `binaryDir` is placed under `out/build/<preset>` to keep generated files out of the source tree root and to separate debug and release outputs cleanly.
- `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER` are both pinned to `cl.exe`.
- `CMAKE_MAKE_PROGRAM` is pinned to the repo-local [`build-tools/ninja-win/ninja.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/ninja-win/ninja.exe).
- `CMAKE_TRY_COMPILE_TARGET_TYPE` is set to `STATIC_LIBRARY`.

Why these choices matter:

- Using presets removes guesswork. Everyone builds the same way with the same output layout.
- Pinning `cl.exe` reflects the actual platform assumption. The loader and fixtures target Microsoft COFF behavior, so the Microsoft compiler is the intended reference toolchain.
- Pinning Ninja to a repo-local path avoids dependency on a globally installed `ninja.exe` and makes setup more reproducible.
- `CMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY` avoids some configure-time linker requirements in CMake feature checks. That is useful when the important requirement is successful compilation inside the Visual Studio environment, not creation of test executables during compiler detection.

The test presets also enable `outputOnFailure`, which is a practical debugging choice. When a fixture test fails, the loader output is shown immediately instead of requiring another reproduction step.

### `scripts/dev.ps1`

[`scripts/dev.ps1`](/C:/Users/wammu/source/repos/coff_loader/scripts/dev.ps1) is the preferred developer entry point.

Its role is to make the build work from a normal PowerShell session by handling Visual Studio environment setup automatically.

The script:

1. Locates the repository root.
2. Verifies that `vswhere.exe`, repo-local `ninja.exe`, and `cmake.exe` exist where expected.
3. Uses `vswhere.exe` to locate the latest Visual Studio installation that includes the MSVC C/C++ tools.
4. Resolves `VsDevCmd.bat` from that installation.
5. Launches `cmd.exe`, enters the Visual Studio developer environment, and runs CMake commands from there.

Supported actions:

- `configure`
- `build`
- `test`
- `all`

Why this script exists instead of relying only on raw CMake commands:

- CMake presets alone do not guarantee that `cl.exe` is on `PATH`.
- The fixture build invokes the compiler directly, so the MSVC environment must be active.
- Requiring every developer to remember the exact Developer Command Prompt workflow is unnecessary overhead.

The script standardizes the workflow and makes the expected environment explicit.

## Why The Build Is Windows- and MSVC-Centric

The project is a Windows COFF loader, and the tests are meant to validate behavior against Microsoft-style object files and runtime expectations.

That leads to several intentional constraints:

- fixture compilation assumes `cl.exe` command-line flags
- the helper script depends on `vswhere.exe` and `VsDevCmd.bat`
- presets explicitly target MSVC
- Windows-specific compiler definitions are applied to the main target

In other words, this is not a generic cross-platform CMake design. The build system is shaped around the product's execution model and test artifacts rather than around broad portability.

## Test Fixture Strategy

The three current fixtures cover distinct loader responsibilities:

- [`tests/fixtures/basic_return.c`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures/basic_return.c): proves a basic object can be loaded and its entry point executed
- [`tests/fixtures/relocation_data.c`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures/relocation_data.c): exercises relocation handling for data references
- [`tests/fixtures/import_kernel32.c`](/C:/Users/wammu/source/repos/coff_loader/tests/fixtures/import_kernel32.c): verifies imported symbol resolution against `kernel32.dll`

This is a good fit for the current project maturity because:

- each fixture is small and easy to reason about
- each test validates one major loader concern
- failures are easier to diagnose than in a large shared fixture

## Prerequisites

Before building, ensure the following are installed or present:

- Visual Studio Build Tools, or Visual Studio, with the MSVC C/C++ toolset
- CMake at `C:\Program Files\CMake\bin\cmake.exe`
- [`build-tools/vswhere.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/vswhere.exe)
- [`build-tools/ninja-win/ninja.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/ninja-win/ninja.exe)

The repository currently assumes those exact tool locations. If you move them, you will need to update the script and/or presets.

## Recommended Build Workflow

From the repository root in PowerShell, run:

```powershell
.\scripts\dev.ps1 -Action all -Preset msvc-debug
```

That performs:

1. CMake configure using the `msvc-debug` preset
2. the normal build
3. the test target

For a release build:

```powershell
.\scripts\dev.ps1 -Action all -Preset msvc-release
```

To run the stages separately:

```powershell
.\scripts\dev.ps1 -Action configure -Preset msvc-debug
.\scripts\dev.ps1 -Action build -Preset msvc-debug
.\scripts\dev.ps1 -Action test -Preset msvc-debug
```

Notes:

- `test` currently rebuilds first, then runs the `test` target.
- Build output lands under `out/build/msvc-debug` or `out/build/msvc-release`.
- Fixture object files are generated under the selected build directory's `fixtures` subdirectory.

## Direct CMake Workflow

If you are already inside a Visual Studio developer shell where `cl.exe` is available, you can bypass `scripts/dev.ps1` and call CMake directly:

```powershell
"C:\Program Files\CMake\bin\cmake.exe" --preset msvc-debug
"C:\Program Files\CMake\bin\cmake.exe" --build --preset msvc-debug
"C:\Program Files\CMake\bin\ctest.exe" --preset msvc-debug
```

Release variant:

```powershell
"C:\Program Files\CMake\bin\cmake.exe" --preset msvc-release
"C:\Program Files\CMake\bin\cmake.exe" --build --preset msvc-release
"C:\Program Files\CMake\bin\ctest.exe" --preset msvc-release
```

Use this path only if the MSVC environment is already initialized. Otherwise CMake will not reliably find or invoke `cl.exe`.

## Output Layout

For `msvc-debug`, the relevant outputs are:

- `out/build/msvc-debug/coff_loader.exe`
- `out/build/msvc-debug/fixtures/*.obj`
- CMake and Ninja intermediate files under `out/build/msvc-debug`

The `msvc-release` preset uses the same structure under `out/build/msvc-release`.

Keeping generated outputs under `out/build` has two benefits:

- the source tree stays clean
- preset-specific build directories can coexist without clobbering each other

## Common Failure Modes

### `vswhere.exe was not found`

The helper script expects [`build-tools/vswhere.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/vswhere.exe) to exist. Restore or place the binary there.

### `ninja.exe was not found`

The helper script and presets both expect [`build-tools/ninja-win/ninja.exe`](/C:/Users/wammu/source/repos/coff_loader/build-tools/ninja-win/ninja.exe). Restore or place the binary there.

### `cmake.exe was not found`

The script expects CMake at `C:\Program Files\CMake\bin\cmake.exe`. Install CMake there or update the script.

### Visual Studio installation not detected

The script uses `vswhere.exe` with the `Microsoft.VisualStudio.Component.VC.Tools.x86.x64` requirement. Install the MSVC toolset workload or component.

### `cl.exe` or fixture compilation failures

This usually means the build was run outside the Visual Studio developer environment, or the detected installation is incomplete. Use [`scripts/dev.ps1`](/C:/Users/wammu/source/repos/coff_loader/scripts/dev.ps1) instead of calling CMake directly from a plain shell.

## Maintenance Notes

If the build system evolves, the first places to update should be:

- [`CMakeLists.txt`](/C:/Users/wammu/source/repos/coff_loader/CMakeLists.txt) for target and test graph changes
- [`CMakePresets.json`](/C:/Users/wammu/source/repos/coff_loader/CMakePresets.json) for supported workflows and output locations
- [`scripts/dev.ps1`](/C:/Users/wammu/source/repos/coff_loader/scripts/dev.ps1) for tool discovery and environment bootstrap changes
- this document for any change in required tools, commands, or rationale

Keeping those four files aligned is important. The build system is small enough that drift between them will create unnecessary confusion quickly.
