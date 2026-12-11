# ue5-headless-mcp

![ue5-headless-mcp Benchmarks](assets/benchmark-860x720.png)

> **License & Attribution Notice (Unreal Engine 5.9 EULA):**  
> `ue5-headless-mcp` is an **independently maintained build kit, custom Editor target, and MCP plugin for Unreal Engine 5.9**, not affiliated with or endorsed by Epic Games, Inc. This repository contains **zero Unreal Engine source files** and requires **zero patches to `Engine/Source`**: setup scripts fetch official `UnrealEngine/UnrealEngine` (`5.9.0-release`) directly on your machine after EULA acceptance. Unreal Engine 5.9 and any compiled binaries or modified forks built from it are governed by the Unreal Engine End User License Agreement (`UnrealEngine/LICENSE.txt` / https://www.unrealengine.com/eula).

---

## Why This Exists

Unreal Engine 5.9 introduced a native **Model Context Protocol (MCP)** server (`ModelContextProtocol` + `ToolsetRegistry`), public EULA source redistribution, and experimental WebAssembly/WebGPU (`Wasm`) support. Out of the box, however, building the full desktop Editor still pulls **93.4 GB** of multi-platform binary dependencies, compiles ~400 default-on plugins (6,000+ C++ actions), and runs a heavy GUI viewport that quickly saturates 16 GB laptops.

**`ue5-headless-mcp`** composes cleanly on top of upstream UE `5.9.0-release` with **no engine source forks**:

- **Persistent Headless MCP Daemon (`McpDaemonCommandlet`):** Boots in `-nullrhi` (no Slate GUI, no GPU viewport spin, zero first-boot shader compilation) or `-RenderOffscreen` (on-demand offscreen rendering), serving UE 5.9's native Streamable HTTP/SSE MCP endpoint on any chosen port (`http://127.0.0.1:8000/mcp`).
- **Declarative + Incremental "Unreal as Code" MCP Tools (`UnrealHeadlessMCP` — 9 tools):**
  - `headless_status` — RHI mode, physical RSS memory (`FPlatformMemory::GetStats`), uptime, active world, and registered MCP tool count.
  - `headless_apply_scene` — declaratively build/reset levels from JSON: procedural watertight outward-wound meshes, inline `.glb` `source_file` imports, `skybox_file` 360° equirect skyboxes, per-poly collision (`CTF_UseComplexAsSimple`), Mesh Distance Fields, PBR + HDR emissive + world-space procedural ALU breakup material (`M_HeadlessPBR`), movable lights, `SkyAtmosphere`, `SkyLight`, `ExponentialHeightFog`, Lumen `PostProcessVolume`, `GameMode` override, `PlayerStart`, tags, and `.umap` save.
  - `headless_import_asset` — native headless glTF 2.0 (`.glb`, with embedded `baseColorTexture` extraction + collision + Distance Fields) and image (`.png`/`.jpg` texture or 360° equirect skybox) importer under `-nullrhi`, plus generic `AssetTools` fallback.
  - `headless_upsert_actor` / `headless_delete_actor` — surgical incremental level editing by actor label without resetting the map.
  - `headless_set_game_mode` / `headless_save_map` — switch per-level `WorldSettings` GameMode overrides and persist `.umap` changes on demand.
  - `headless_inspect_scene` — export active world actors, transforms, tags, meshes, lights, and GameMode as clean Git-diffable JSON.
  - `headless_shutdown` — graceful commandlet exit.
- **Zero-Dependency `fal.ai` Generative Asset Bridge (`scripts/fal-to-ue.py`):**
  - Generates 3D `.glb` assets (`fal-ai/flux/schnell` → `fal-ai/hunyuan3d/v2`, or any `--model` such as `fal-ai/trellis`) and 360° equirectangular skyboxes/textures on `fal.ai`'s Queue API, then imports & spawns them directly into the running headless UE 5.9 daemon over MCP at ~980 MB RAM (zero GUI, zero heavy Interchange plugin bloat). Also supports `--local-file` for offline/CI `.glb` testing.
- **Playable First-Person Rig & Shader-Progress HUD:**
  - `AHeadlessFirstPersonCharacter` (`ACharacter` capsule collision, gravity, stair climbing, sprint, jump, subtle head-bob, `F` Walk/Fly toggle, `Tab` mouse capture toggle, `H` HUD toggle).
  - `AHeadlessDemoHUD` polls `GShaderCompilingManager->GetNumRemainingJobs()` and renders a centered progress overlay whenever GPU shaders are warming so users never see an unexplained black screen.
- **Slim 16 GB Laptop Build Kit:**
  - `scripts/setup-mac-slim.sh` / `scripts/setup-win-slim.ps1` trims `GitDependencies` from **93.4 GB → ~22 GB** (`8.6 GiB` download on Mac arm64) while keeping `Engine/Platforms/Wasm` and `ShaderFormatWGSL` (`libue_tint.a`) intact.
  - `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` sets `bBuildAllModules = false`, `bAllowEnginePluginsEnabledByDefault = false`, `bCompileCEF3 = false`, and `DebugInfoMode.None` on macOS.
  - `config/BuildConfiguration.mac16gb.xml` caps `MaxParallelActions=2` to avoid linker OOMs and swap thrashing on 16 GB Apple Silicon.

---

## Measured Benchmarks (Apple M1 Pro, 16 GB RAM, macOS 15.7.7, Xcode 16.4)

Measured on UE `5.9.0-release` (`HeadlessAIEditor`, Mac arm64 Development):

| Metric | Stock UE 5.9 Reference | **`ue5-headless-mcp` (Measured)** |
|---|---|---|
| Binary dependencies (`Commit.gitdeps.xml`) | **93.4 GB** uncompressed (all platforms) | **8.6 GiB download (~22 GB on disk)** |
| First-time C++ build graph | ~6,000–8,000+ actions (all default plugins) | **2,175 actions** (`bAllowEnginePluginsEnabledByDefault = false`) |
| Incremental plugin rebuild (`UnrealHeadlessMCP`) | — | **6.6 – 8.9 seconds** |
| Cold boot to live MCP (`-nullrhi`) | First-launch GUI shader warm-up | **20 – 22 seconds** (0 shaders / 0 GPU) |
| Live physical RAM (`headless_status`) | Typical GUI Editor: ~8–12 GB | **978 – 981 MB** |
| Procedural `PortalCanyon.umap` build over MCP | — | **< 1.5 seconds** (18 meshes, 5 lights, saved `.umap`) |

---

## Quick Start

### macOS (Apple Silicon — Verified End-to-End)
*Prerequisites: Xcode + ~60 GB free disk space (external SSD supported via `BUILD_STORAGE_DIR`).*

```bash
# 1. Fetch UE 5.9.0-release (prompts for EULA) + pull trimmed Mac arm64 deps (~8.6 GiB)
./scripts/setup-mac-slim.sh

# (Optional) Offload build artifacts & DDC to an external drive:
# BUILD_STORAGE_DIR=/Volumes/YourSSD/UnrealHeadlessBuild ./scripts/setup-mac-slim.sh

# 2. Build ShaderCompileWorker + slim HeadlessAIEditor (safe defaults for 16 GB RAM)
#    Tip: pass MAX_PARALLEL=4 on 32+ GB Macs for faster first compile
./scripts/build-mac-slim.sh

# 3. Start the headless MCP daemon (no Unreal Editor GUI, ~980 MB RAM)
./scripts/ue-mcpd start --port 8000

# 4. In another terminal, procedurally build & save PortalCanyon.umap over live MCP
./scripts/ue-mcpd demo

# 5. Open the generated map in a playable Lumen Metal window
#    Controls: WASD Move | Shift Sprint | Space Jump | F Walk/Fly | Tab Cursor | H Hide HUD
./scripts/ue-mcpd play /Game/Maps/PortalCanyon
```

Need on-demand GPU captures (`SceneCaptureToolset`) without opening the editor GUI?
```bash
./scripts/ue-mcpd start --offscreen --port 8000
```

### Generative 3D & Skybox Pipeline (`fal.ai` → Headless UE 5.9 MCP)

UE 5.9's **Unreal Canvas** integrates `fal.ai` via a separate local `unrealcanvas-server` sidecar + `UnrealCanvasBridge` MCP tools (`SpawnMeshAt`, `SetSkybox`, `ExportAsset`). With **`ue5-headless-mcp`**, agents can either enable `UnrealCanvasBridge` + `GaussianSplat` in `HeadlessAIEditor.Target.cs` **or** drive `fal.ai` directly from the terminal with **zero GUI and zero sidecar** at ~980 MB RAM:

```bash
export FAL_KEY="your-fal-api-key"

# 1. Text -> 3D .glb (Flux -> Hunyuan3D v2) -> native headless UStaticMesh + embedded Texture2D + collision -> spawn & save
./scripts/ue-mcpd fal \
  --mode mesh \
  --prompt "weathered obsidian sci-fi obelisk with glowing cyan runes" \
  --name FalObelisk \
  --location 450,250,0 \
  --save-map /Game/Maps/PortalCanyon

# 2. Text -> 2:1 360° equirectangular skybox (Flux) -> headless UTexture2D + unlit skybox sphere
./scripts/ue-mcpd fal \
  --mode skybox \
  --prompt "crimson and indigo alien desert twilight sky with twin moons" \
  --name FalTwilightSky \
  --save-map /Game/Maps/PortalCanyon

# 3. Offline / CI test with any local .glb (no FAL_KEY required)
./scripts/ue-mcpd fal --mode mesh --local-file ./my_prop.glb --name MyProp
```

### Connect Any MCP Client (Claude Code, Cursor, Custom Agents)

UE 5.9's native MCP server speaks **Streamable HTTP** (`protocolVersion: "2025-06-18"`):

```json
{
  "mcpServers": {
    "unreal-headless": {
      "type": "http",
      "url": "http://127.0.0.1:8000/mcp"
    }
  }
}
```

### Windows (Win64 — Experimental / Community Testing)
*Prerequisites: Visual Studio 2022 (Game Development with C++ workload), Git, Python 3.*

```powershell
.\scripts\setup-win-slim.ps1
.\scripts\build-win-slim.ps1 -MaxParallel 4
.\scripts\ue-mcpd.ps1 -Command start -Port 8000
.\scripts\ue-mcpd.ps1 -Command demo
.\scripts\ue-mcpd.ps1 -Command play
```

---

## Using With an Existing UE 5.9 Project

Because `ue5-headless-mcp` patches **zero engine files**, you can drop the headless daemon into any existing UE 5.9 C++ project:

1. Copy `HeadlessDemo/Plugins/UnrealHeadlessMCP/` into `<YourProject>/Plugins/UnrealHeadlessMCP/`.
2. Enable `ModelContextProtocol`, `ToolsetRegistry`, and `UnrealHeadlessMCP` in `<YourProject>.uproject` (optionally add a lean `<YourProject>HeadlessEditor.Target.cs` modeled on `HeadlessAIEditor.Target.cs` if you want a smaller compile graph).
3. Launch headlessly against any existing map:
   ```bash
   UnrealEditor-Cmd "<YourProject>.uproject" -run=McpDaemon -nullrhi -Map=/Game/Maps/YourLevel -Port=8000 -unattended -nop4 -nosplash -nosound -stdout
   ```

---

## Engine Feature Support & Opt-In Toolsets

Core UE 5.9 engine runtime systems (**Nanite**, **Software Lumen GI & Reflections**, **Virtual Shadow Maps**, **Chaos Physics**, **Enhanced Input**, **Skeletal Meshes & Animation Blueprints**) remain built into `Engine`. What `HeadlessAIEditor.Target.cs` disables by default are the ~400 optional editor plugins so first builds stay fast on 16 GB laptops.

Enable any UE 5.9 subsystem by adding its plugin name to `EnablePlugins` in `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` and `Plugins` in `HeadlessDemo/HeadlessDemo.uproject`, then running `./scripts/build-mac-slim.sh` (incremental delta compile):

| Subsystem | UE 5.9 Plugin Name(s) |
|---|---|
| **Animation & Control Rig** | `ControlRig`, `ControlRigSpline`, `IKRig`, `AnimationLocomotionLibrary` |
| **Niagara VFX** | `Niagara`, `NiagaraToolsets` |
| **Procedural Content Generation** | `PCG`, `PCGToolset` |
| **Procedural Audio (MetaSounds)** | `Metasound`, `MetaSoundToolset` |
| **Materials & Texture Graph** | `TextureGraphToolset` |
| **Cinematics & Offline Rendering** | `MovieRenderPipelineToolset`, `SequencerAnimMixerToolset` |
| **Gameplay, AI & Physics** | `PhysicsToolsets`, `AIModuleToolset`, `StateTreeToolset`, `NavMeshToolset`, `GASToolsets` |
| **Unreal Canvas (`fal.ai` / GenAI Sidecar Bridge)** | `UnrealCanvasBridge`, `UnrealCanvasGraph`, `GLTFExporter`, `GaussianSplat` |
| **Native Gaussian Splatting** | `GaussianSplat` |

*(Note: Authoring, editing, compiling, and saving assets works under `-nullrhi`; use `--offscreen` or `./scripts/ue-mcpd play` whenever you want GPU rendering, captures, or shader previews.)*

---

## Experimental UE 5.9 Web Export (WebAssembly + WebGPU)

UE 5.9 ships a native `Wasm` platform (`Engine/Platforms/Wasm`) compiling projects to **wasm64 + WebGPU** (mobile forward `SP_WEBGPU_ES3_1` and mobile deferred `SP_WEBGPU_ES3_1_DEFERRED` tiers; note that Nanite and Virtual Shadow Maps fall back on web per `Engine/Platforms/Wasm/Docs/SupportMatrix.md`).

`HeadlessDemo` includes a standalone `HeadlessDemo.Target.cs` game target, and our slim setup preserves `Engine/Platforms/Wasm` + `ShaderFormatWGSL` (`libue_tint.a`). To package for Web:

1. Install **Emscripten `6.0.10`** (`Engine/Platforms/Wasm/Config/Wasm_SDK.json`) and export `WASM_EMSDK_ROOT=/path/to/emsdk`.
2. Run:
   ```bash
   ./scripts/ue-mcpd package-web
   ```
   See Epic's `Engine/Platforms/Wasm/Docs/GettingStarted.md` and `Deploy.md` for COOP/COEP headers, Brotli, and browser hosting requirements.

---

## Repository Layout

- `HeadlessDemo/Plugins/UnrealHeadlessMCP/` — `McpDaemonCommandlet`, `HeadlessProceduralBuilder` (watertight outward-wound procedural meshes + per-poly collision + `M_HeadlessPBR`), `HeadlessAssetImporter` (native headless glTF 2.0 `.glb` + embedded texture/skybox importer), and 9 agentic MCP tools
- `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` — Lean Desktop Editor target (`bAllowEnginePluginsEnabledByDefault = false`, `bCompileCEF3 = false`)
- `HeadlessDemo/Source/HeadlessDemo.Target.cs` — Standalone Game target for Desktop & UE 5.9 Wasm/WebGPU packaging
- `HeadlessDemo/Source/HeadlessDemo/` — Playable `AHeadlessFirstPersonCharacter`, `AHeadlessDemoHUD` (live shader-compile progress + controls pill), and `AHeadlessDemoGameMode`
- `config/BuildConfiguration.mac16gb.xml` — 16 GB Apple Silicon UBT profile
- `scripts/` — macOS bash (`setup-mac-slim.sh`, `build-mac-slim.sh`, `ue-mcpd`), Windows PowerShell (`setup-win-slim.ps1`, `build-win-slim.ps1`, `ue-mcpd.ps1`), and `fal-to-ue.py` (`fal.ai` → headless UE 5.9 MCP bridge)
- `demos/portal-canyon.json`, `demos/neon-alley.json` & `demos/mcp_smoke_test.py` — declarative JSON scene specs & zero-dependency Streamable HTTP MCP smoke test

---

## License & Attribution

- Original scripts, plugin wrapper, targets, and demo specs in this repository are licensed under the [MIT License](LICENSE).
- Unreal Engine 5.9 source code and compiled binaries / Modified Code are governed by the **Unreal Engine EULA** (`UnrealEngine/LICENSE.txt` / https://www.unrealengine.com/eula).
- Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere.
- Unreal® Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved.
