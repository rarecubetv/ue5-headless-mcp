#Requires -Version 5.1
param(
    [ValidateSet("start", "demo", "play", "editor")]
    [string]$Command = "start",
    [int]$Port = 8000,
    [switch]$Offscreen,
    [string]$Map = "/Game/Maps/PortalCanyon",
    [string]$UeDir = ""
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($UeDir)) {
    $UeDir = if ($env:UE_DIR) { $env:UE_DIR } else { Join-Path $RootDir "UnrealEngine" }
}
$ProjectFile = Join-Path $RootDir "HeadlessDemo\HeadlessDemo.uproject"

function Find-EditorBin([bool]$PreferCmd) {
    $candidates = if ($PreferCmd) {
        @(
            (Join-Path $RootDir "HeadlessDemo\Binaries\Win64\HeadlessAIEditor-Cmd.exe"),
            (Join-Path $RootDir "HeadlessDemo\Binaries\Win64\HeadlessAIEditor.exe"),
            (Join-Path $UeDir "Engine\Binaries\Win64\UnrealEditor-Cmd.exe")
        )
    } else {
        @(
            (Join-Path $RootDir "HeadlessDemo\Binaries\Win64\HeadlessAIEditor.exe"),
            (Join-Path $UeDir "Engine\Binaries\Win64\UnrealEditor.exe")
        )
    }
    foreach ($c in $candidates) {
        if (Test-Path $c) { return $c }
    }
    throw "No compiled HeadlessAIEditor binary found. Run .\scripts\setup-win-slim.ps1 and .\scripts\build-win-slim.ps1 first."
}

function Show-ShaderBanner([string]$MapName) {
    Write-Host "================================================================="
    Write-Host " ue5-headless-mcp :: Launching Playable 3D Viewport"
    Write-Host " Map      : $MapName"
    Write-Host " Controls : WASD Move | Shift Sprint | Space Jump | F Walk/Fly"
    Write-Host "            Tab Release/Lock Mouse | H Hide/Show HUD"
    Write-Host " Shaders  : First visual launch compiles GPU shaders into local"
    Write-Host "            DDC; an in-window HUD shows live shader progress."
    Write-Host "================================================================="
}

switch ($Command) {
    "start" {
        $bin = Find-EditorBin $true
        $rhi = if ($Offscreen) { "-RenderOffscreen" } else { "-nullrhi" }
        & $bin $ProjectFile -run=McpDaemon $rhi -unattended -nop4 -nosplash -nosound -stdout -FullStdOutLogOutput -ModelContextProtocolStartServer "-Port=$Port"
    }
    "demo" {
        python (Join-Path $RootDir "demos\mcp_smoke_test.py") --url "http://127.0.0.1:$Port/mcp"
    }
    "play" {
        $bin = Find-EditorBin $false
        Show-ShaderBanner $Map
        & $bin $ProjectFile $Map -game -windowed -ResX=1440 -ResY=900 -ExecCmds="DisableAllScreenMessages"
    }
    "editor" {
        $bin = Find-EditorBin $false
        Show-ShaderBanner $Map
        & $bin $ProjectFile $Map
    }
}
