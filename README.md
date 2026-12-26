# ue5-headless-mcp

![Benchmark card for ue5-headless-mcp on a 16 GB Apple M1 Pro: 24.3 GB of dependencies instead of 93.4 GB, 0.98 GB of memory instead of an estimated 8 to 12 GB, 2,175 build actions instead of an estimated 6,000 to 8,000. The numbers are in the table below.](assets/benchmark.png)

> **License & Attribution Notice (Unreal Engine 5.9 EULA):**  
> `ue5-headless-mcp` is an **independently maintained build kit, custom Editor target, and MCP plugin for Unreal Engine 5.9**, not affiliated with or endorsed by Epic Games, Inc. This repository contains **zero Unreal Engine source files** and requires **zero patches to `Engine/Source`**: setup scripts fetch official `UnrealEngine/UnrealEngine` (`5.9.0-release`) directly on your machine after EULA acceptance. Unreal Engine 5.9 and any compiled binaries or modified forks built from it are governed by the Unreal Engine End User License Agreement (`UnrealEngine/LICENSE.txt` / https://www.unrealengine.com/eula).

---

## Why This Exists

Unreal Engine 5.9 introduced a native **Model Context Protocol (MCP)** server (`ModelContextProtocol` + `ToolsetRegistry`), public EULA source redistribution, and experimental WebAssembly/WebGPU (`Wasm`) support. Out of the box, however, building the full desktop Editor still pulls **93.4 GB** of multi-platform binary dependencies, compiles ~400 default-on plugins (an estimated 6,000+ C++ actions), and runs a heavy GUI viewport that quickly saturates 16 GB laptops.

**`ue5-headless-mcp`** composes cleanly on top of upstream UE `5.9.0-release` with **no engine source forks**:

- **Persistent Headless MCP Daemon (`McpDaemonCommandlet`):** Boots in `-nullrhi` (no Slate GUI, no GPU viewport spin, zero first-boot shader compilation) or, with `--offscreen`, with a real renderer but no window (material compilation and captures), serving UE 5.9's native Streamable HTTP/SSE MCP endpoint on any chosen port (`http://127.0.0.1:8000/mcp`).
- **Works on Your Own Project:** `./scripts/ue-mcpd start --project /path/to/Game.uproject` opens another project with the editor you already built, without copying the plugin or editing the `.uproject`.
- **Command-Line Client:** `./scripts/ue-mcpd tools`, `call` and `python` list tools, call one, or run an Unreal Python file inside the live editor, with readable errors and exit codes. Python 3 standard library only.
- **Declarative + Incremental "Unreal as Code" MCP Tools (`UnrealHeadlessMCP` — 9 tools):**
  - `headless_status` — RHI mode, physical RSS memory (`FPlatformMemory::GetStats`), uptime, active world, and registered MCP tool count.
  - `headless_apply_scene` — declaratively build/reset levels from JSON: procedural watertight outward-wound meshes, inline `.glb` `source_file` imports, `skybox_file` 360° equirect skyboxes, per-poly collision (`CTF_UseComplexAsSimple`), Mesh Distance Fields, PBR + HDR emissive + world-space procedural ALU breakup material (`M_HeadlessPBR`), movable lights, `SkyAtmosphere`, `SkyLight`, `ExponentialHeightFog`, Lumen `PostProcessVolume`, `GameMode` override, `PlayerStart`, tags, and `.umap` save.
  - `headless_import_asset` — native headless glTF 2.0 (`.glb`, with embedded `baseColorTexture` extraction + collision + Distance Fields) and image (`.png`/`.jpg` texture or 360° equirect skybox) importer under `-nullrhi`, plus generic `AssetTools` fallback.
  - `headless_upsert_actor` / `headless_delete_actor` — surgical incremental level editing by actor label without resetting the map.
  - `headless_set_game_mode` / `headless_save_map` — switch per-level `WorldSettings` GameMode overrides and persist `.umap` changes on demand.
  - `headless_inspect_scene` — export active world actors, transforms, tags, meshes, lights, and GameMode as clean Git-diffable JSON.
  - `headless_shutdown` — graceful commandlet exit (exit code 0).
- **Zero-Dependency `fal.ai` Generative Asset Bridge (`scripts/fal-to-ue.py`):**
  - Generates 3D `.glb` assets (`fal-ai/flux/schnell` → `fal-ai/hunyuan3d/v2`, or any `--model` such as `fal-ai/trellis`) and 360° equirectangular skyboxes/textures on `fal.ai`'s Queue API, then imports & spawns them directly into the running headless UE 5.9 daemon over MCP at ~980 MB RAM (zero GUI, zero heavy Interchange plugin bloat). Also supports `--local-file` for offline/CI `.glb` testing.
- **Playable First-Person Rig & Shader-Progress HUD:**
  - `AHeadlessFirstPersonCharacter` (`ACharacter` capsule collision, gravity, stair climbing, sprint, jump, subtle head-bob, `F` Walk/Fly toggle, `Tab` mouse capture toggle, `H` HUD toggle).
  - `AHeadlessDemoHUD` polls `GShaderCompilingManager->GetNumRemainingJobs()` and renders a centered progress overlay whenever GPU shaders are warming so users never see an unexplained black screen.
- **Slim 16 GB Laptop Build Kit:**
  - `scripts/setup-mac-slim.sh` / `scripts/setup-win-slim.ps1` trims `GitDependencies` from **93.4 GB → 24.3 GB** (`8.6 GiB` download on Mac arm64) while keeping `Engine/Platforms/Wasm` and `ShaderFormatWGSL` (`libue_tint.a`) intact.
  - `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` sets `bBuildAllModules = false`, `bAllowEnginePluginsEnabledByDefault = false`, `bCompileCEF3 = false`, and `DebugInfoMode.None` on macOS.
  - `config/BuildConfiguration.mac16gb.xml` caps `MaxParallelActions=2` to avoid linker OOMs and swap thrashing on 16 GB Apple Silicon.

---

## Measured Benchmarks (Apple M1 Pro, 16 GB RAM, macOS 15.7.7, Xcode 16.4)

Measured on UE `5.9.0-release` (`HeadlessAIEditor`, Mac arm64 Development):

| Metric | Stock UE 5.9 Reference | **`ue5-headless-mcp` (Measured)** |
|---|---|---|
| Binary dependencies (`Commit.gitdeps.xml`) | **93.4 GB** uncompressed (all platforms) | **24.3 GB** (8.6 GiB download) |
| First-time C++ build graph | ~6,000–8,000 actions (all default plugins; estimate) | **2,175 actions** (`bAllowEnginePluginsEnabledByDefault = false`) |
| Incremental plugin rebuild (`UnrealHeadlessMCP`) | — | **14 – 19 seconds** |
| Cold boot to live MCP (`-nullrhi`) | — (the GUI also compiles shaders on first launch) | **20 – 22 seconds** (0 shaders / 0 GPU) |
| Live physical RAM (`headless_status`) | ~8–12 GB for the GUI editor (estimate) | **978 – 981 MB** (peak ~1.0 GB while booting) |
| Procedural `PortalCanyon.umap` build over MCP | — | **< 1.5 seconds** (18 meshes, 5 lights, saved `.umap`) |

Stock figures marked *estimate* were not measured on this machine. The card at the top is drawn from this table: edit `assets/benchmark.svg`, then run `rsvg-convert -z 2 assets/benchmark.svg -o assets/benchmark.png`.

## Made With It: Pelagic

![Five frames from Pelagic: dolphins leaping past a striped neon sun, a coral reef with a school of fish, a herd driving off an orca, and leaps at dawn and under the northern lights](assets/pelagic/moods.jpg)

**[Pelagic](demos/pelagic/)** is an open sea with dolphins, reefs and orcas, running on Unreal Engine 5.9 in a browser tab. Its eleven materials and its level were built over MCP by this kit's headless editor, then cooked and packaged for WebAssembly and WebGPU with `ue-mcpd package-web`. Nobody opened the editor window.

There are no models, textures or recordings in it. The animals, the reefs, the sea and the music are all worked out in code, so the whole project is source you can read:

| | |
|---|---|
| Water | Unreal's Single Layer Water, with waves, ripples and caustics from one shader file |
| Frame rate | 60 fps at 1440 × 810, full resolution, in Chrome on an M1 Pro |
| Download | about 33 MB, compressed |
| Build time | about 3 minutes to compile, cook, package and compress, with the engine already built |

[The project's page](demos/pelagic/README.md) explains how to build it and how a web page can take over the controls.

---

## Quick Start

### macOS (Apple Silicon — Verified End-to-End)
*Prerequisites: Xcode, Python 3 + ~60 GB free disk space (external SSD supported via `BUILD_STORAGE_DIR`).*

```bash
git clone https://github.com/rarecubetv/ue5-headless-mcp.git
cd ue5-headless-mcp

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
#    (this starts from a new empty level, in whichever project the daemon has open)
./scripts/ue-mcpd demo

# 5. Open the generated map in a playable Lumen Metal window
#    Controls: WASD Move | Shift Sprint | Space Jump | F Walk/Fly | Tab Cursor | H Hide HUD
./scripts/ue-mcpd play /Game/Maps/PortalCanyon
```

Need compiled materials or GPU captures (`SceneCaptureToolset`) without opening the editor GUI?
```bash
./scripts/ue-mcpd start --offscreen --port 8000
```
This passes `-RenderOffscreen` together with `-AllowCommandletRendering`; without the second flag a commandlet has no renderer and cannot compile shaders. It uses more memory than the `-nullrhi` figures above, and the first run compiles shaders.

### Drive the Daemon From the Command Line

```bash
# The daemon's top-level tools
./scripts/ue-mcpd tools

# Call one, with its arguments as a JSON object (inline, @file.json, or - for stdin)
./scripts/ue-mcpd call headless_status
./scripts/ue-mcpd call headless_upsert_actor '{"label": "Crate", "shape_or_mesh": "Cube", "location": [0, 0, 200]}'

# UE 5.9 groups the engine's own tools into toolsets: find one, then call it as <toolset>.<tool>
./scripts/ue-mcpd call list_toolsets
./scripts/ue-mcpd call describe_toolsets '{"toolset_names": ["editor_toolset.toolsets.python_scripting.PythonScriptingTools"]}'

# Run an Unreal Python file inside the editor. The value of its last expression is printed here;
# print() and unreal.log() go to the daemon's log.
./scripts/ue-mcpd python my_script.py

# Stop the daemon
./scripts/ue-mcpd call headless_shutdown
```

The exit code is `0` on success, `1` when the daemon or the tool reports an error, and `2` for bad arguments. Options: `--port`, `--url`, `--timeout` (seconds, default 120, or `UE_MCP_TIMEOUT`) and `--raw` for the full JSON result.

### Generative 3D & Skybox Pipeline (`fal.ai` → Headless UE 5.9 MCP)

UE 5.9's **Unreal Canvas** integrates `fal.ai` via a separate local `unrealcanvas-server` sidecar + `UnrealCanvasBridge` MCP tools (`SpawnMeshAt`, `SetSkybox`, `ExportAsset`). With **`ue5-headless-mcp`**, agents can either enable `UnrealCanvasBridge` + `GaussianSplat` in `HeadlessAIEditor.Target.cs` **or** drive `fal.ai` directly from the terminal with **zero GUI and zero sidecar** at ~980 MB RAM:

```bash
export FAL_KEY="your-fal-api-key"

# 1. Text -> 3D .glb (Flux -> Hunyuan3D v2) -> native headless UStaticMesh + embedded Texture2D + collision -> spawn & save
./scripts/ue-mcpd fal \
  --mode mesh \
  --prompt "weathered obsidian sci-fi obelisk with glowing cyan runes" \
  --name FalObelisk \
  --textured \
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

`--textured` asks Hunyuan3D for a textured mesh, which fal.ai charges three times the price for; without it the mesh is plain white.

The `.glb` importer merges every triangle mesh in the file into one StaticMesh with one material and its base color texture. It ignores node transforms, animation and skinning, and does not read Draco or meshopt compression, so apply transforms before exporting.

### Connect Any MCP Client (Claude Code, Cursor, Custom Agents)

UE 5.9's native MCP server speaks **Streamable HTTP** (this kit's own client uses `protocolVersion: "2025-06-18"`):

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

**Keep it local.** The MCP server listens on `127.0.0.1` only, but it has no password, and its tools can run Python and read and write files as you. Do not forward or expose the port. The engine's own trace control port (`1985`) is separate and listens on every network interface while the editor runs, so use a firewall on networks you do not trust.

### Windows (Win64 — Experimental / Community Testing)
*Prerequisites: Visual Studio 2022 (Game Development with C++ workload), Git, Python 3.*

```powershell
.\scripts\setup-win-slim.ps1
.\scripts\build-win-slim.ps1 -MaxParallel 4
.\scripts\ue-mcpd.ps1 -Command start -Port 8000
.\scripts\ue-mcpd.ps1 -Command demo
.\scripts\ue-mcpd.ps1 -Command call -Tool headless_status
.\scripts\ue-mcpd.ps1 -Command python -File my_script.py
.\scripts\ue-mcpd.ps1 -Command play
```
`start` also takes `-Offscreen` and `-Project C:\path\to\Game.uproject`.

---

## Using With an Existing UE 5.9 Project

### Without Touching the Project

Once `HeadlessAIEditor` is built, it can open any other UE 5.9 project:

```bash
./scripts/ue-mcpd start --project /path/to/Game.uproject
./scripts/ue-mcpd start --project /path/to/Game.uproject --offscreen -Map=/Game/Maps/YourLevel
```

Nothing is copied into the project and its `.uproject` is not edited: the kit's plugins are enabled on the command line. Things to know:

- It suits content-only projects and code projects whose modules the editor does not need to load, such as `CookedOnly` ones (the case this was tested with). A project with editor or runtime C++ modules has to be compiled against this editor first: use the method below.
- Plugins the project enables that this slim editor was built without are not available. Add them as described under [Opt-In Toolsets](#engine-feature-support--opt-in-toolsets).
- Assets the tools create are saved in that project, under `/Game/Materials`, `/Game/Generated` and similar folders.
- The shader cache goes into `DerivedDataCache` next to that `.uproject`. Set `BUILD_STORAGE_DIR` to put it in `$BUILD_STORAGE_DIR/<Project>` instead, or `UE_LocalDataCachePath` for an exact folder.
- If the map in `-Map=` cannot be loaded, the daemon says so and exits with code 1.

### Inside a C++ Project

`ue5-headless-mcp` patches **zero engine files**, so the plugin can also be compiled into an existing UE 5.9 C++ project:

1. Copy `HeadlessDemo/Plugins/UnrealHeadlessMCP/` into `<YourProject>/Plugins/UnrealHeadlessMCP/`.
2. Enable `ModelContextProtocol`, `ToolsetRegistry`, and `UnrealHeadlessMCP` in `<YourProject>.uproject` (optionally add a lean `<YourProject>HeadlessEditor.Target.cs` modeled on `HeadlessAIEditor.Target.cs` if you want a smaller compile graph).
3. Launch headlessly against any existing map:
   ```bash
   UnrealEditor-Cmd "/absolute/path/to/YourProject.uproject" -run=McpDaemon -nullrhi -Map=/Game/Maps/YourLevel -Port=8000 -unattended -nop4 -nosplash -nosound -notraceserver -stdout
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

Our slim setup preserves `Engine/Platforms/Wasm` + `ShaderFormatWGSL` (`libue_tint.a`), which is all the web target needs. [Pelagic](demos/pelagic/) was packaged with these steps on macOS. `HeadlessDemo` has a game target too (`HeadlessDemo.Target.cs`), but it has not been taken all the way to a browser yet:

1. Install **Emscripten `6.0.10`** (`Engine/Platforms/Wasm/Config/Wasm_SDK.json`) and export `WASM_EMSDK_ROOT=/path/to/emsdk`.
2. Fetch the few small files RunUAT needs that the slim setup leaves out (see below):
   ```bash
   ./scripts/fetch-packaging-files.py
   ```
3. Run:
   ```bash
   ./scripts/ue-mcpd package-web --project demos/pelagic/Pelagic.uproject /path/to/output
   ```
4. Play it with `sh /path/to/output/play-pelagic.sh`, a small server Unreal puts beside the game (`play-<project>.sh`). To host it, upload the `Wasm` folder and send the COOP/COEP headers described in Epic's `Engine/Platforms/Wasm/Docs/Deploy.md`. `GettingStarted.md` next to it covers browsers.

`package-web` compiles the game, cooks its content with the headless editor, and only then hands over to `RunUAT` to package it. Left to itself, `RunUAT` cooks with the full `UnrealEditor`, which this kit never builds.

| Option | What it does |
|---|---|
| `--project Game.uproject` | The project to package. The default is `HeadlessDemo` |
| `--config Shipping` | `Shipping` (default), `Test` or `Development`. The Unreal Engine EULA does not let you distribute Development builds to the public |
| `--no-brotli` | Skip the compressed copies. They take minutes, and only a release needs them |
| `--skip-build`, `--skip-cook` | Reuse the last compile or cook. After a material change, `--skip-build` is enough |

Three things that are easy to trip over:

- `RunUAT` wants a `<Project>Editor.Target.cs` to exist, even though it is never built.
- Web builds cap themselves at the screen's refresh rate with a timer that runs a little late, and lose about one frame in six. Pelagic went from 50 to 60 fps in Chrome with `t.MaxFPS=0` under `[ConsoleVariables]` in `DefaultEngine.ini`. The browser still keeps it in step with the screen.
- A page that blocks scripts from `blob:` addresses, as a strict content security policy does, has to load the game with `?blob=0`.

**Packaging for any platform** goes through `RunUAT BuildCookRun`, which first builds Epic's AutomationTool. Its C# projects reference a few small files (iOS resources, Oodle and Perforce libraries) that the slim setup's platform filters also drop, and so does `UnrealPak`, so without them packaging fails. `fetch-packaging-files.py` downloads only the missing ones (up to about 40 MB) from the same official source as `GitDependencies`, checks their hashes, and never overwrites a file; `--list` shows what is missing without downloading.

---

## Repository Layout

- `HeadlessDemo/Plugins/UnrealHeadlessMCP/` — `McpDaemonCommandlet`, `HeadlessProceduralBuilder` (watertight outward-wound procedural meshes + per-poly collision + `M_HeadlessPBR`), `HeadlessAssetImporter` (native headless glTF 2.0 `.glb` + embedded texture/skybox importer), and 9 agentic MCP tools
- `HeadlessDemo/Source/HeadlessAIEditor.Target.cs` — Lean Desktop Editor target (`bAllowEnginePluginsEnabledByDefault = false`, `bCompileCEF3 = false`)
- `HeadlessDemo/Source/HeadlessDemo.Target.cs` — Standalone Game target for Desktop & UE 5.9 Wasm/WebGPU packaging
- `HeadlessDemo/Source/HeadlessDemo/` — Playable `AHeadlessFirstPersonCharacter`, `AHeadlessDemoHUD` (live shader-compile progress + controls pill), and `AHeadlessDemoGameMode`
- `config/BuildConfiguration.mac16gb.xml` — 16 GB Apple Silicon UBT profile
- `scripts/` — macOS bash (`setup-mac-slim.sh`, `build-mac-slim.sh`, `ue-mcpd`), Windows PowerShell (`setup-win-slim.ps1`, `build-win-slim.ps1`, `ue-mcpd.ps1`), `mcp_client.py` (zero-dependency MCP client behind `ue-mcpd tools` / `call` / `python`), `fetch-packaging-files.py` (small engine files RunUAT needs), and `fal-to-ue.py` (`fal.ai` → headless UE 5.9 MCP bridge)
- `assets/benchmark.svg` & `assets/benchmark.png` — benchmark card source and its export
- `demos/pelagic/` — the Unreal project behind the web demo above: materials script, shaders, C++ plugin and targets
- `demos/portal-canyon.json`, `demos/neon-alley.json` & `demos/mcp_smoke_test.py` — declarative JSON scene specs & zero-dependency Streamable HTTP MCP smoke test

---

## License & Attribution

- Original scripts, plugin wrapper, targets, and demo specs in this repository are licensed under the [MIT License](LICENSE).
- Unreal Engine 5.9 source code and compiled binaries / Modified Code are governed by the **Unreal Engine EULA** (`UnrealEngine/LICENSE.txt` / https://www.unrealengine.com/eula).
- Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere.
- Unreal® Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved.
