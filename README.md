# ue5-headless-mcp

![ue5-headless-mcp Benchmarks](assets/benchmark-860x720.png)

> **NOTICE (Unreal Engine 5.9 EULA Section 7 Disclosure):**  
> `ue5-headless-mcp` is an **independently maintained modified fork / build kit for Unreal Engine 5.9**, not affiliated with or endorsed by Epic Games, Inc. Unreal Engine 5.9 and any compiled Engine Products are governed by the Unreal Engine End User License Agreement (`UnrealEngine/LICENSE.txt` / https://www.unrealengine.com/eula).

---

## Why This Exists

Unreal Engine 5.9 introduced a native **Model Context Protocol (MCP)** server and made public forks legally redistributable — but stock Unreal Editor still pulls **93.4 GB** of cross-platform dependencies, builds **~7,000+ C++ actions** across 400+ default-on plugins, and runs a heavy GUI consuming 8–12 GB of RAM.

**`ue5-headless-mcp`** turns UE 5.9 into a lightweight, laptop-friendly, AI-native terminal daemon:

- **Persistent Headless MCP Daemon (`McpDaemonCommandlet`):** Boots in `-nullrhi` (zero Slate GUI, zero Metal/DirectX viewport spin) or `-RenderOffscreen` (on-demand rendering), prints the EULA §7 disclosure banner, and serves MCP over HTTP/SSE (`http://127.0.0.1:8000/mcp`).
- **"Unreal as Code" Declarative Scene & Procedural 3D Tools:**
  - `headless_status` — RHI mode, physical RAM footprint, uptime, active world, and tool count.
  - `headless_apply_scene` — declaratively build/reset a level from JSON (`actors` with procedural 3D meshes, PBR + HDR emissive materials, movable `lights`, `sky_atmosphere`, `sky_light`, volumetric `fog`, Lumen `post_process`, `player_start`, and `.umap` save).
  - `headless_inspect_scene` — export the live world back as clean, Git-diffable JSON.
  - `headless_shutdown` — graceful daemon exit.
- **Slim 16 GB Laptop Build Kit:**
  - `scripts/setup-mac-slim.sh` (and `scripts/setup-win-slim.ps1`) fetches UE `5.9.0-release` and trims `GitDependencies` from **93.4 GB → ~22 GB** (`8.6 GiB` download on Mac arm64).
  - `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` sets `bAllowEnginePluginsEnabledByDefault = false`, `bCompileCEF3 = false`, and `DebugInfoMode.None` on macOS.
  - `config/BuildConfiguration.mac16gb.xml` caps `MaxParallelActions=2` to prevent swap-thrashing on 16 GB Macs.

---

## Verified Benchmarks (Apple M1 Pro, 16 GB RAM, macOS)

| Metric | Stock UE 5.9 Source | **`ue5-headless-mcp`** |
|---|---|---|
| Binary dependencies (`Commit.gitdeps.xml`) | **93.4 GB** uncompressed | **8.6 GiB download (~22 GB on disk)** |
| First-time C++ build graph | ~6,000–8,000+ actions | **2,175 actions** (`bAllowEnginePluginsEnabledByDefault = false`) |
| Incremental plugin rebuild (`UnrealHeadlessMCP`) | — | **6.6 – 8.9 seconds** |
| Cold boot to live MCP (`-nullrhi`) | 15+ min (first Metal shaders) | **20 – 22 seconds** (0 shaders / 0 GPU) |
| Live physical RAM (`headless_status`) | ~8–12 GB (GUI Editor) | **978 MB (~0.98 GB)** |

---

## Quick Start

### macOS (Apple Silicon — Live-Verified End-to-End)
*Prerequisites: Xcode + ~60 GB free disk space.*

```bash
# 1. Fetch UE 5.9.0-release (prompts for EULA) + pull trimmed Mac arm64 deps (~8.6 GiB)
./scripts/setup-mac-slim.sh

# (Optional) Offload build artifacts & DDC to an external drive:
# BUILD_STORAGE_DIR=/Volumes/YourSSD/UnrealHeadlessBuild ./scripts/setup-mac-slim.sh

# 2. Build ShaderCompileWorker + slim HeadlessAIEditor (safe defaults for 16 GB RAM)
#    Tip: pass MAX_PARALLEL=4 on 32+ GB Macs for faster first compile
./scripts/build-mac-slim.sh

# 3. Start the headless MCP daemon (no Unreal Editor GUI, ~1 GB RAM)
./scripts/ue-mcpd start --port 8000

# 4. In another terminal, procedurally build & save the Portal Canyon 3D demo over live MCP (< 1s)
./scripts/ue-mcpd demo

# 5. Open the generated map in a playable high-end Lumen Metal window (WASD + Q/E + mouse-look)
./scripts/ue-mcpd play /Game/Maps/PortalCanyon
```

Need on-demand GPU snapshots (`SceneCaptureToolset`) without opening the editor GUI?
```bash
./scripts/ue-mcpd start --offscreen --port 8000
```

---

## Opt-In Modular UE 5.9 Toolsets

The default build stays slim (**2,175 actions**) by disabling all ~400 default-on plugins and enabling only core Blueprint, Geometry, Editor, FileSystem, SceneCapture, Perf, Python, and Automation toolsets.

You can opt into any other UE 5.9 subsystem by adding its plugin name to `EnablePlugins` in `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` and `Plugins` in `HeadlessDemo/HeadlessDemo.uproject`, then re-running `./scripts/build-mac-slim.sh` (incremental delta compile):

| Subsystem | UE 5.9 Plugin Name |
|---|---|
| **Niagara VFX** | `NiagaraToolsets` |
| **Procedural Content Generation** | `PCGToolset` |
| **Procedural Audio (MetaSounds)** | `MetaSoundToolset` |
| **Materials & Texture Graph** | `TextureGraphToolset` |
| **Cinematics & Offline Rendering** | `MovieRenderPipelineToolset`, `SequencerAnimMixerToolset` |
| **Gameplay, AI & Physics** | `PhysicsToolsets`, `AIModuleToolset`, `StateTreeToolset`, `NavMeshToolset`, `GASToolsets` |
| **Native Gaussian Splatting** | `GaussianSplat` |

*(Note: Authoring, compiling, and saving assets works headlessly under `-nullrhi`; use `--offscreen` or `./scripts/ue-mcpd play` when you want to visually render GPU particles or shaders.)*

### Windows (Win64 — Experimental / Community Testing)
*Prerequisites: Visual Studio 2022 (Game Development with C++ workload), Git, Python 3.*

```powershell
# 1. Fetch UE 5.9.0-release + pull trimmed Win64 deps
.\scripts\setup-win-slim.ps1

# 2. Build ShaderCompileWorker + slim HeadlessAIEditor
.\scripts\build-win-slim.ps1 -MaxParallel 4

# 3. Start the headless MCP daemon
.\scripts\ue-mcpd.ps1 -Command start -Port 8000

# 4. In another terminal, run the live MCP scene demo
.\scripts\ue-mcpd.ps1 -Command demo

# 5. Launch the playable 3D window
.\scripts\ue-mcpd.ps1 -Command play
```

---

## Repository Layout

- `HeadlessDemo/Plugins/UnrealHeadlessMCP/` — `McpDaemonCommandlet`, `HeadlessProceduralBuilder` (procedural `PortalRing`, `GlowRing`, `Octahedron`, `SteppedPedestal`, `CanyonTerrain`, `BasaltCliff`, `Boulder`, `M_HeadlessPBR`), and MCP tools (`headless_status`, `headless_apply_scene`, `headless_inspect_scene`, `headless_shutdown`)
- `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` — Lean desktop Editor target (`bAllowEnginePluginsEnabledByDefault = false`, `bCompileCEF3 = false`)
- `HeadlessDemo/Source/HeadlessDemo/` — Playable `AHeadlessDemoGameMode` (`ADefaultPawn` fly-cam)
- `config/BuildConfiguration.mac16gb.xml` — 16 GB Apple Silicon UBT profile
- `scripts/` — macOS bash (`setup-mac-slim.sh`, `build-mac-slim.sh`, `ue-mcpd`) and Windows PowerShell (`setup-win-slim.ps1`, `build-win-slim.ps1`, `ue-mcpd.ps1`)
- `demos/portal-canyon.json`, `demos/neon-alley.json` & `demos/mcp_smoke_test.py` — declarative JSON scene specs & zero-dependency MCP smoke test

---

## License & Attribution

- Original scripts, plugin wrapper, and demo specs in this repository are licensed under the [MIT License](LICENSE).
- Unreal Engine 5.9 source code and compiled binaries / Modified Code are governed by the **Unreal Engine EULA** (`UnrealEngine/LICENSE.txt` / https://www.unrealengine.com/eula).
- Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere.
- Unreal® Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved.
