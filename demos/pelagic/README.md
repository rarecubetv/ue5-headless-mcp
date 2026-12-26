# Pelagic

An open sea made with Unreal Engine 5.9 that runs in a browser tab. You are a dolphin with a herd: find ten places and the pearl hidden in each, hunt fish, fight off orcas in slow time, and leave the water to flip and roll. Leave it alone and it plays itself, a demoscene show cut to the music.

![Five frames from Pelagic: dolphins leaping past a striped neon sun, a coral reef with a school of fish, a herd driving off an orca, and leaps at dawn and under the northern lights](../../assets/pelagic/moods.jpg)

It is here as a worked example of what this kit is for. The materials and the level were built through the headless MCP server, and the editor window was never opened. There is no model, texture or recording in the project: the animals, the reefs, the sea and the sound are all worked out in code.

| Path | What it does |
| --- | --- |
| `Tools/materials.py` | Builds all eleven materials and the level. Run it with `ue-mcpd python` |
| `Shaders/Pelagic.ush` | Every surface: waves, water, the light under it, sky, sand, coral, fish, skin, spray |
| `Plugins/Pelagic/Source/Pelagic/Private/` | `PelagicShow` (swimming, cameras, slow time, rings), `PelagicHunt` (fish, orcas, the herd, lining up and striking), `PelagicLand` (the sea bed and the ten places on it), `PelagicShapes` (meshes), `PelagicSea` (the same waves as the shader), `PelagicSynth` (music and effects), `PelagicMoods` (the five parts), `PelagicWire` (the line to a web page) |

## Build it

You need the engine and editor from this repository's [Quick Start](../../README.md#quick-start), and Emscripten 6.0.10. Run these from the root of the repository.

```bash
# 1. Build the materials and the level. The finished assets are in the repo, so this is only for changes.
./scripts/ue-mcpd start --project demos/pelagic/Pelagic.uproject
./scripts/ue-mcpd python demos/pelagic/Tools/materials.py     # in another terminal
./scripts/ue-mcpd call headless_shutdown

# 2. Compile, cook and package
./scripts/fetch-packaging-files.py
export WASM_EMSDK_ROOT=/path/to/emsdk
./scripts/ue-mcpd package-web --project demos/pelagic/Pelagic.uproject /path/to/output
```

Then `sh /path/to/output/play-pelagic.sh` serves it on your computer and opens it in your browser. To host it, upload the `Wasm` folder and send the headers in Epic's `Engine/Platforms/Wasm/Docs/Deploy.md`: the game needs shared memory, so the page has to be cross-origin isolated.

After a change to the C++, leave step 1 out. After a change to the shader or a material, add `--skip-build` to step 2. `--no-brotli` skips the compressed copies, which take minutes and are only needed for a release.

## Why it is light

- One renderer, Unreal's mobile forward path. The deferred tier is left out, which halves the shaders to download.
- Materials are unlit and carry their own light. No shadow maps, and no screen effect but bloom.
- The sea is Unreal's Single Layer Water, with its colour and refraction from the shader file.
- Bodies bend, waves roll and kelp sways in the vertex shader. The processor moves one matrix for each animal.
- Spray, bubbles, every fish, the kelp and each kind of coral are one instanced draw each. A drop is written once and flies by formula.
- Coral and rocks are only drawn near the camera, one kind refreshed a frame, so ten reefs cost what one does.
- The sea bed is one texture, made at the start. The shader and the swimming read the same heights, so nobody clips through it.
- `Pelagic.Target.cs` leaves out everything a dolphin does not need.
- Resolution steps down by itself when frames run long, never below half, and comes back when they stop.
- `t.MaxFPS=0`. Unreal's own cap runs a little late in a browser and cost it ten frames a second.

## Making it interactive

On its own the project plays the show and takes no input. `PelagicWire` is how a web page takes over, and how Rarecube's page adds menus, a sonar and a score: the game puts two short lists of numbers in shared memory, announces them with a `pelagic-wire` event, and reads steering, volume and mode from one while writing score, health, what is lined up, what is nearby and events to the other. Any page can do the same with a `Float32Array` on `Module.pelagic`. No engine changes, and nothing to serialise.

## Tested

Chrome on an Apple M1 Pro. Unreal's web target is experimental in 5.9, so treat Safari, Firefox and phones as untested.

## Licence

MIT, like the rest of this repository. The packaged game contains Unreal Engine and falls under the [Unreal Engine EULA](https://www.unrealengine.com/eula). Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere. Pelagic is not made, sponsored or endorsed by Epic Games.
