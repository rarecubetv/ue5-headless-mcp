#Requires -Version 5.1
param(
    [switch]$AcceptEula,
    [string]$UeDir = ""
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($UeDir)) {
    $UeDir = if ($env:UE_DIR) { $env:UE_DIR } else { Join-Path $RootDir "UnrealEngine" }
}

Write-Host "================================================================================"
Write-Host "  ue5-headless-mcp — Slim Windows (Win64) Setup (Experimental)"
Write-Host "  Trims Commit.gitdeps.xml to Win64-only headless essentials."
Write-Host "================================================================================"

if (-not (Test-Path (Join-Path $UeDir "Engine"))) {
    Write-Host ""
    Write-Host "Unreal Engine 5.9 source was not found at: $UeDir"
    Write-Host "By downloading or using Unreal Engine 5.9, you agree to be bound by the"
    Write-Host "Unreal Engine End User License Agreement (https://www.unrealengine.com/eula)."
    if (-not $AcceptEula) {
        $reply = Read-Host "Accept Unreal Engine EULA and download 5.9.0-release? [y/N]"
        if ($reply -notin @("y", "Y", "yes", "YES")) {
            throw "Aborted. Pass -AcceptEula or place Unreal Engine 5.9 at -UeDir <path>."
        }
    }

    Write-Host "Fetching UnrealEngine/UnrealEngine tag 5.9.0-release -> $UeDir ..."
    git clone --depth 1 --single-branch -b 5.9.0-release https://github.com/UnrealEngine/UnrealEngine.git $UeDir
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Git clone unavailable; falling back to official GitHub 5.9.0-release tarball..."
        New-Item -ItemType Directory -Force -Path $UeDir | Out-Null
        $tmpTar = Join-Path $env:TEMP "ue-5.9.0-release.tar.gz"
        Invoke-WebRequest -Uri "https://api.github.com/repos/UnrealEngine/UnrealEngine/tarball/5.9.0-release" -OutFile $tmpTar
        tar -xzf $tmpTar --strip-components=1 -C $UeDir
        if ($LASTEXITCODE -ne 0) { throw "Could not unpack the download. Delete the incomplete $UeDir and run this script again." }
        Remove-Item -Force $tmpTar -ErrorAction SilentlyContinue
    }
}

Push-Location $UeDir
try {
    $gitDeps = Join-Path $UeDir "Engine\Binaries\DotNET\GitDependencies\win-x64\GitDependencies.exe"
    if (-not (Test-Path $gitDeps)) {
        throw "GitDependencies.exe not found at $gitDeps"
    }

    $excludes = @(
        "--no-cache",
        "--threads=6",
        "--exclude=Mac", "--exclude=osx-x64", "--exclude=osx-arm64", "--exclude=mac-arm64", "--exclude=mac-x64",
        "--exclude=Linux", "--exclude=LinuxArm64", "--exclude=Unix", "--exclude=linux-x64", "--exclude=linux-arm64",
        "--exclude=x86_64-unknown-linux-gnu", "--exclude=aarch64-unknown-linux-gnueabi", "--exclude=x86_64-unknown-linux-gnueabi",
        "--exclude=Android", "--exclude=IOS", "--exclude=TVOS", "--exclude=VisionOS", "--exclude=Win32", "--exclude=HoloLens",
        "--exclude=Samples", "--exclude=FeaturePacks", "--exclude=Templates", "--exclude=UnrealHordeServer.msi",
        "--exclude=MetaHuman", "--exclude=Localization", "--exclude=CEF3", "--exclude=NNERuntimeIREE",
        "--exclude=ProceduralVegetationEditor", "--exclude=GeoReferencing", "--exclude=USDCore",
        "--exclude=OpenVDB", "--exclude=Perforce", "--exclude=EOSSDK",
        "--exclude=Fab", "--exclude=Bridge", "--exclude=ChaosCloth", "--exclude=HairStrands",
        "--exclude=OpenXR", "--exclude=SteamVR", "--exclude=Oculus"
    )

    Write-Host "Running trimmed Win64 GitDependencies..."
    & $gitDeps @excludes --force
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Done! Trimmed Win64 dependencies are ready."
} finally {
    Pop-Location
}
