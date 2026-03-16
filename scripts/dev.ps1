param(
    [ValidateSet("configure", "build", "test", "all")]
    [string]$Action = "all",

    [ValidateSet("msvc-debug", "msvc-release")]
    [string]$Preset = "msvc-debug"
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$VsWhere = Join-Path $RepoRoot "build-tools\vswhere.exe"
$Ninja = Join-Path $RepoRoot "build-tools\ninja-win\ninja.exe"
$CMake = "C:\Program Files\CMake\bin\cmake.exe"

if (-not (Test-Path $VsWhere)) {
    throw "vswhere.exe was not found at $VsWhere"
}

if (-not (Test-Path $Ninja)) {
    throw "ninja.exe was not found at $Ninja"
}

if (-not (Test-Path $CMake)) {
    throw "cmake.exe was not found at $CMake"
}

$VsInstall = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $VsInstall) {
    throw "Unable to locate a Visual Studio Build Tools installation."
}

$VsDevCmd = Join-Path $VsInstall "Common7\Tools\VsDevCmd.bat"
if (-not (Test-Path $VsDevCmd)) {
    throw "VsDevCmd.bat was not found at $VsDevCmd"
}

function Invoke-InVsDevShell {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Command
    )

    $fullCommand = ('call "{0}" -no_logo -arch=x64 -host_arch=x64 && "{1}" {2}' -f $VsDevCmd, $CMake, $Command)
    cmd.exe /c $fullCommand
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code $LASTEXITCODE"
    }
}

function Get-BinaryDir {
    param(
        [Parameter(Mandatory = $true)]
        [string]$PresetName
    )

    switch ($PresetName) {
        "msvc-debug" { return Join-Path $RepoRoot "out/build/msvc-debug" }
        "msvc-release" { return Join-Path $RepoRoot "out/build/msvc-release" }
        default { throw "Unsupported preset: $PresetName" }
    }
}

function Ensure-Configured {
    param(
        [Parameter(Mandatory = $true)]
        [string]$PresetName
    )

    $binaryDir = Get-BinaryDir -PresetName $PresetName
    $buildNinja = Join-Path $binaryDir "build.ninja"
    if ((-not (Test-Path $binaryDir)) -or (-not (Test-Path $buildNinja))) {
        Invoke-InVsDevShell "--preset $PresetName"
    }
}

switch ($Action) {
    "configure" {
        Invoke-InVsDevShell "--preset $Preset"
    }
    "build" {
        Ensure-Configured -PresetName $Preset
        Invoke-InVsDevShell "--build --preset $Preset"
    }
    "test" {
        Ensure-Configured -PresetName $Preset
        Invoke-InVsDevShell "--build --preset $Preset"
        Invoke-InVsDevShell "--build --preset $Preset --target test"
    }
    "all" {
        Invoke-InVsDevShell "--preset $Preset"
        Invoke-InVsDevShell "--build --preset $Preset"
        Invoke-InVsDevShell "--build --preset $Preset --target test"
    }
}
