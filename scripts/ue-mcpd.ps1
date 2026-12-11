#Requires -Version 5.1
param(
    [ValidateSet("start", "demo", "play", "editor")]
    [string]$Command = "start",
    [int]$Port = 8000,
    [switch]$Offscreen,
    [string]$Map = "/Game/Maps/NeonAlleyHeadless",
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
        & $bin $ProjectFile $Map -game -windowed -ResX=1280 -ResY=720
    }
    "editor" {
        $bin = Find-EditorBin $false
        & $bin $ProjectFile $Map
    }
}
