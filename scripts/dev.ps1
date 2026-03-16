param(
    [ValidateSet("configure", "build", "test", "package", "all")]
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

function Invoke-Cargo {
    param(
        [Parameter(Mandatory = $true)]
        [string[]]$Arguments,

        [Parameter(Mandatory = $true)]
        [string]$WorkingDirectory
    )

    Push-Location $WorkingDirectory
    try {
        & cargo @Arguments
        if ($LASTEXITCODE -ne 0) {
            throw "Cargo command failed with exit code $LASTEXITCODE"
        }
    }
    finally {
        Pop-Location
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

function Get-ReleaseRoot {
    return Join-Path $RepoRoot "out/release"
}

function Get-PluginVersion {
    $pluginDescriptorPath = Join-Path $RepoRoot "plugin/plugin.json"
    $pluginDescriptor = Get-Content $pluginDescriptorPath | ConvertFrom-Json
    return $pluginDescriptor.version
}

function Publish-ReleasePackage {
    param(
        [Parameter(Mandatory = $true)]
        [string]$PresetName,

        [bool]$SkipNativeBuild = $false
    )

    Ensure-Configured -PresetName $PresetName
    if (-not $SkipNativeBuild) {
        Invoke-InVsDevShell "--build --preset $PresetName"
    }

    $workerProjectRoot = Join-Path $RepoRoot "plugin-src"
    Invoke-Cargo -Arguments @("build", "--release") -WorkingDirectory $workerProjectRoot

    $binaryDir = Get-BinaryDir -PresetName $PresetName
    $pluginVersion = Get-PluginVersion
    $releaseRoot = Get-ReleaseRoot
    $releaseName = "zant-$pluginVersion"
    $stagingRoot = Join-Path $releaseRoot $releaseName
    $pluginStagingRoot = Join-Path $stagingRoot "plugin"
    $archivePath = Join-Path $releaseRoot "$releaseName.zip"

    Remove-Item -Recurse -Force $stagingRoot -ErrorAction SilentlyContinue
    Remove-Item -Force $archivePath -ErrorAction SilentlyContinue

    New-Item -ItemType Directory -Force -Path $pluginStagingRoot | Out-Null

    Copy-Item -Recurse -Force (Join-Path $RepoRoot "plugin/*") $pluginStagingRoot
    Copy-Item -Force (Join-Path $binaryDir "zant.exe") (Join-Path $stagingRoot "zant.exe")
    Copy-Item -Force `
        (Join-Path $workerProjectRoot "target/release/malice-zant-plugin.exe") `
        (Join-Path $pluginStagingRoot "bin/plugin.exe")

    Compress-Archive -Path (Join-Path $stagingRoot "*") -DestinationPath $archivePath

    Write-Host "Release package staged at: $stagingRoot"
    Write-Host "Release archive written to: $archivePath"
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
    "package" {
        Publish-ReleasePackage -PresetName $Preset
    }
    "all" {
        Invoke-InVsDevShell "--preset $Preset"
        Invoke-InVsDevShell "--build --preset $Preset"
        Invoke-InVsDevShell "--build --preset $Preset --target test"
        Publish-ReleasePackage -PresetName $Preset -SkipNativeBuild $true
    }
}
