#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
UE_DIR="${UE_DIR:-$ROOT_DIR/UnrealEngine}"
if [ ! -d "$UE_DIR/Engine" ]; then
  echo "ERROR: No Unreal Engine source at $UE_DIR. Run ./scripts/setup-mac-slim.sh first, or set UE_DIR."
  exit 1
fi
UE_DIR="$(cd -P "$UE_DIR" && pwd)"
PROJECT_FILE="$ROOT_DIR/HeadlessDemo/HeadlessDemo.uproject"
MAX_PARALLEL="${MAX_PARALLEL:-2}"
BUILD_STORAGE_DIR="${BUILD_STORAGE_DIR:-}"

# Auto-detect if HeadlessDemo/Intermediate is symlinked to an external build dir
if [ -z "$BUILD_STORAGE_DIR" ] && [ -L "$ROOT_DIR/HeadlessDemo/Intermediate" ]; then
  LINK_TARGET="$(cd -P "$ROOT_DIR/HeadlessDemo/Intermediate" && pwd)"
  BUILD_STORAGE_DIR="$(dirname "$(dirname "$LINK_TARGET")")"
fi

# Optionally keep temp/NuGet/Clang/DDC caches inside BUILD_STORAGE_DIR
if [ -n "$BUILD_STORAGE_DIR" ]; then
  mkdir -p "$BUILD_STORAGE_DIR/tmp" "$BUILD_STORAGE_DIR/nuget" "$BUILD_STORAGE_DIR/clang-cache" "$BUILD_STORAGE_DIR/ddc"
  export TMPDIR="$BUILD_STORAGE_DIR/tmp"
  export NUGET_PACKAGES="$BUILD_STORAGE_DIR/nuget"
  export CLANG_MODULE_CACHE_PATH="$BUILD_STORAGE_DIR/clang-cache"
  export UE_LocalDataCachePath="$BUILD_STORAGE_DIR/ddc"
fi
export DOTNET_CLI_TELEMETRY_OPTOUT=1
export DOTNET_NOLOGO=1

# Ensure 16 GB Mac BuildConfiguration.xml exists (without overwriting user's custom config unless missing)
UBT_CFG_DIR="$HOME/Library/Application Support/Unreal Engine/UnrealBuildTool"
mkdir -p "$UBT_CFG_DIR"
if [ ! -f "$UBT_CFG_DIR/BuildConfiguration.xml" ]; then
  cp "$ROOT_DIR/config/BuildConfiguration.mac16gb.xml" "$UBT_CFG_DIR/BuildConfiguration.xml"
fi

echo "Ensuring UnrealBuildTool is published..."
"$UE_DIR/Engine/Build/BatchFiles/BuildUBT.sh"

if [ ! -x "$UE_DIR/Engine/Binaries/Mac/ShaderCompileWorker" ]; then
  echo "Building ShaderCompileWorker (for Metal / WebGPU shaders)..."
  "$UE_DIR/Engine/Build/BatchFiles/Mac/Build.sh" \
    ShaderCompileWorker Mac Development \
    -MaxParallelActions="$MAX_PARALLEL" \
    -NoUBA \
    -Progress
fi

echo "Building slim HeadlessAIEditor (Mac arm64 Development, MaxParallelActions=$MAX_PARALLEL)..."
"$UE_DIR/Engine/Build/BatchFiles/Mac/Build.sh" \
  HeadlessAIEditor Mac Development \
  -Project="$PROJECT_FILE" \
  -MaxParallelActions="$MAX_PARALLEL" \
  -NoUBA \
  -Progress \
  "$@"
