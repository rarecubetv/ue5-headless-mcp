#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
UE_DIR="${UE_DIR:-$ROOT_DIR/UnrealEngine}"
BUILD_STORAGE_DIR="${BUILD_STORAGE_DIR:-}"
ACCEPT_EULA=0
EXTRA_GITDEPS_ARGS=()

for arg in "$@"; do
  case "$arg" in
    --accept-eula) ACCEPT_EULA=1 ;;
    *) EXTRA_GITDEPS_ARGS+=("$arg") ;;
  esac
done

echo "================================================================================"
echo "  Unreal-Headless-MCP — Slim Apple Silicon (arm64) Setup"
echo "  Trims Commit.gitdeps.xml from ~93.4 GB down to ~22 GB for headless Mac builds."
echo "================================================================================"

# Verify macOS + Xcode CLI tools
if [ "$(uname)" != "Darwin" ]; then
  echo "WARNING: This script is verified on Apple Silicon macOS. Proceeding anyway..."
fi
if ! command -v xcodebuild >/dev/null 2>&1; then
  echo "ERROR: Xcode is required to compile Unreal Engine on macOS. Install Xcode and run 'xcode-select --install'."
  exit 1
fi

# Fetch Unreal Engine 5.9.0-release source if not already present
if [ ! -d "$UE_DIR/Engine" ]; then
  echo ""
  echo "Unreal Engine 5.9 source was not found at: $UE_DIR"
  echo "By downloading or using Unreal Engine 5.9, you agree to be bound by the"
  echo "Unreal Engine End User License Agreement (https://www.unrealengine.com/eula)."
  if [ "$ACCEPT_EULA" -ne 1 ]; then
    read -r -p "Accept Unreal Engine EULA and download 5.9.0-release (~586 MB compressed / 3.2 GB extracted)? [y/N] " REPLY
    case "$REPLY" in
      [yY]|[yY][eE][sS]) ;;
      *) echo "Aborted. Pass --accept-eula or place Unreal Engine 5.9 at UE_DIR=/path/to/UnrealEngine."; exit 1 ;;
    esac
  fi

  mkdir -p "$UE_DIR"
  echo "Fetching UnrealEngine/UnrealEngine tag 5.9.0-release -> $UE_DIR ..."
  if git clone --depth 1 --single-branch -b 5.9.0-release https://github.com/UnrealEngine/UnrealEngine.git "$UE_DIR"; then
    echo "Cloned 5.9.0-release via git."
  else
    echo "Git clone unavailable; falling back to official GitHub 5.9.0-release tarball..."
    rm -rf "$UE_DIR" && mkdir -p "$UE_DIR"
    curl -fSL --retry 3 "https://api.github.com/repos/UnrealEngine/UnrealEngine/tarball/5.9.0-release" \
      | tar -xz --strip-components=1 -C "$UE_DIR"
  fi
fi

# Optional: offload heavy build/DDC directories to an external drive when BUILD_STORAGE_DIR is set
if [ -n "$BUILD_STORAGE_DIR" ]; then
  mkdir -p \
    "$BUILD_STORAGE_DIR/HeadlessDemo/Binaries" \
    "$BUILD_STORAGE_DIR/HeadlessDemo/Intermediate" \
    "$BUILD_STORAGE_DIR/HeadlessDemo/Saved" \
    "$BUILD_STORAGE_DIR/HeadlessDemo/Content/Maps" \
    "$BUILD_STORAGE_DIR/Plugin/Binaries" \
    "$BUILD_STORAGE_DIR/Plugin/Intermediate"

  ln -sfn "$BUILD_STORAGE_DIR/HeadlessDemo/Binaries" "$ROOT_DIR/HeadlessDemo/Binaries"
  ln -sfn "$BUILD_STORAGE_DIR/HeadlessDemo/Intermediate" "$ROOT_DIR/HeadlessDemo/Intermediate"
  ln -sfn "$BUILD_STORAGE_DIR/HeadlessDemo/Saved" "$ROOT_DIR/HeadlessDemo/Saved"
  ln -sfn "$BUILD_STORAGE_DIR/HeadlessDemo/Content" "$ROOT_DIR/HeadlessDemo/Content"
  ln -sfn "$BUILD_STORAGE_DIR/Plugin/Binaries" "$ROOT_DIR/HeadlessDemo/Plugins/UnrealHeadlessMCP/Binaries"
  ln -sfn "$BUILD_STORAGE_DIR/Plugin/Intermediate" "$ROOT_DIR/HeadlessDemo/Plugins/UnrealHeadlessMCP/Intermediate"
  ln -sfn "$ROOT_DIR/HeadlessDemo/HeadlessDemo.uproject" "$BUILD_STORAGE_DIR/HeadlessDemo/HeadlessDemo.uproject"
  ln -sfn "$ROOT_DIR/HeadlessDemo/Config" "$BUILD_STORAGE_DIR/HeadlessDemo/Config"
  ln -sfn "$ROOT_DIR/HeadlessDemo/Source" "$BUILD_STORAGE_DIR/HeadlessDemo/Source"
  ln -sfn "$ROOT_DIR/HeadlessDemo/Plugins" "$BUILD_STORAGE_DIR/HeadlessDemo/Plugins"
  echo "Linked HeadlessDemo build directories -> $BUILD_STORAGE_DIR"
fi

# Install 16 GB Mac BuildConfiguration.xml if user does not already have one
UBT_CFG_DIR="$HOME/Library/Application Support/Unreal Engine/UnrealBuildTool"
mkdir -p "$UBT_CFG_DIR"
if [ ! -f "$UBT_CFG_DIR/BuildConfiguration.xml" ]; then
  cp "$ROOT_DIR/config/BuildConfiguration.mac16gb.xml" "$UBT_CFG_DIR/BuildConfiguration.xml"
  echo "Installed 16 GB Mac BuildConfiguration.xml -> $UBT_CFG_DIR/BuildConfiguration.xml"
fi

UE_REAL_DIR="$(cd -P "$UE_DIR" && pwd)"
cd "$UE_REAL_DIR"

EXCLUDES=(
  --no-cache
  --threads=6
  --exclude=Win64 --exclude=Win32 --exclude=Windows --exclude=win-x64 --exclude=win-arm64 --exclude=WinGDK --exclude=HoloLens
  --exclude=Linux --exclude=LinuxArm64 --exclude=Unix --exclude=linux-x64 --exclude=linux-arm64
  --exclude=x86_64-unknown-linux-gnu --exclude=aarch64-unknown-linux-gnueabi --exclude=x86_64-unknown-linux-gnueabi
  --exclude=Android --exclude=IOS --exclude=TVOS --exclude=VisionOS --exclude=osx-x64
  --exclude=Samples --exclude=FeaturePacks --exclude=Templates --exclude=UnrealHordeServer.msi
  --exclude=MetaHuman --exclude=Localization --exclude=CEF3 --exclude=NNERuntimeIREE
  --exclude=ProceduralVegetationEditor --exclude=GeoReferencing --exclude=USDCore
  --exclude=OpenVDB --exclude=Perforce --exclude=EOSSDK
  --exclude=Fab --exclude=Bridge --exclude=ChaosCloth --exclude=HairStrands
  --exclude=OpenXR --exclude=SteamVR --exclude=Oculus
)

echo "Running trimmed Mac arm64 GitDependencies (~8.6 GiB download)..."
./Engine/Build/BatchFiles/Mac/GitDependencies.sh "${EXCLUDES[@]}" ${EXTRA_GITDEPS_ARGS[@]+"${EXTRA_GITDEPS_ARGS[@]}"}
echo "Done! Trimmed Mac dependencies are ready."
