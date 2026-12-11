#Requires -Version 5.1
param(
    [int]$MaxParallel = 4,
    [string]$UeDir = ""
)

$ErrorActionPreference = "Stop"
$RootDir = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($UeDir)) {
    $UeDir = if ($env:UE_DIR) { $env:UE_DIR } else { Join-Path $RootDir "UnrealEngine" }
}
$ProjectFile = Join-Path $RootDir "HeadlessDemo\HeadlessDemo.uproject"
$BuildBat = Join-Path $UeDir "Engine\Build\BatchFiles\Build.bat"

$env:DOTNET_CLI_TELEMETRY_OPTOUT = "1"
$env:DOTNET_NOLOGO = "1"

$scwExe = Join-Path $UeDir "Engine\Binaries\Win64\ShaderCompileWorker.exe"
if (-not (Test-Path $scwExe)) {
    Write-Host "Building ShaderCompileWorker (Win64 Development)..."
    & $BuildBat ShaderCompileWorker Win64 Development "-MaxParallelActions=$MaxParallel" -NoUBA -Progress
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Building slim HeadlessAIEditor (Win64 Development, MaxParallelActions=$MaxParallel)..."
& $BuildBat HeadlessAIEditor Win64 Development "-Project=$ProjectFile" "-MaxParallelActions=$MaxParallel" -NoUBA -Progress
exit $LASTEXITCODE
