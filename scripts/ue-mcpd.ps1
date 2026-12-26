#Requires -Version 5.1
param(
    [ValidateSet("start", "tools", "call", "python", "demo", "play", "editor")]
    [string]$Command = "start",
    [ValidateRange(1, 65535)]
    [int]$Port = 8000,
    [switch]$Offscreen,
    [string]$Map = "/Game/Maps/PortalCanyon",
    [string]$UeDir = "",
    # start: any other .uproject to open instead of HeadlessDemo
    [string]$Project = "",
    # call: tool name (or <toolset>.<tool>) and its arguments as a JSON object
    [string]$Tool = "",
    [string]$Json = "{}",
    # python: Unreal Python file to run inside the editor
    [string]$File = "",
    [int]$Timeout = 120
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($UeDir)) {
    $UeDir = if ($env:UE_DIR) { $env:UE_DIR } else { Join-Path $RootDir "UnrealEngine" }
}
$ProjectFile = Join-Path $RootDir "HeadlessDemo\HeadlessDemo.uproject"
$KitPlugin = Join-Path $RootDir "HeadlessDemo\Plugins\UnrealHeadlessMCP\UnrealHeadlessMCP.uplugin"
$McpClient = Join-Path $RootDir "scripts\mcp_client.py"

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
        # A commandlet has no renderer, and cannot compile shaders, without -AllowCommandletRendering
        $rhi = if ($Offscreen) { @("-RenderOffscreen", "-AllowCommandletRendering") } else { @("-nullrhi") }
        $projectToOpen = $ProjectFile
        $pluginArgs = @()
        if ($Project) {
            if (-not (Test-Path -LiteralPath $Project -PathType Leaf) -or [IO.Path]::GetExtension($Project) -ne ".uproject") {
                throw "Project file not found: $Project (pass the path of a .uproject file)"
            }
            $projectToOpen = (Resolve-Path -LiteralPath $Project).ProviderPath
        }
        if ($projectToOpen -ne $ProjectFile) {
            # Any other project: this binary already holds the plugin, so nothing is copied into the project
            $kit = Get-Content -LiteralPath $ProjectFile -Raw | ConvertFrom-Json
            $plugins = ($kit.Plugins | Where-Object { $_.Enabled } | ForEach-Object { $_.Name }) -join ","
            $ddc = Join-Path (Split-Path -Parent $projectToOpen) "DerivedDataCache"
            $pluginArgs = @("-PLUGIN=$KitPlugin", "-EnablePlugins=$plugins", "-LocalDataCachePath=$ddc")
        }
        # -notraceserver: do not leave UnrealTraceServer running and listening on every network interface
        & $bin $projectToOpen -run=McpDaemon @rhi -unattended -nop4 -nosplash -nosound -notraceserver -stdout -FullStdOutLogOutput "-Port=$Port" @pluginArgs
        exit $LASTEXITCODE
    }
    "tools" {
        python $McpClient tools --port $Port --timeout $Timeout
        exit $LASTEXITCODE
    }
    "call" {
        if (-not $Tool) { throw "Pass the tool to call, e.g. -Command call -Tool headless_status" }
        # Through stdin: Windows PowerShell drops the double quotes of a JSON argument
        $OutputEncoding = New-Object System.Text.UTF8Encoding $false
        $Json | python $McpClient call $Tool - --port $Port --timeout $Timeout
        exit $LASTEXITCODE
    }
    "python" {
        if (-not $File) { throw "Pass the script to run, e.g. -Command python -File my_script.py" }
        python $McpClient python $File --port $Port --timeout $Timeout
        exit $LASTEXITCODE
    }
    "demo" {
        python (Join-Path $RootDir "demos\mcp_smoke_test.py") --url "http://127.0.0.1:$Port/mcp"
        exit $LASTEXITCODE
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
