#!/usr/bin/env python3
"""
fal.ai -> ue5-headless-mcp zero-dependency generative asset pipeline.

Generates 3D meshes (.glb via Hunyuan3D/Trellis/Tripo/Rodin) or 2D textures/360 skyboxes
(.png via Flux) on fal.ai's Queue API, downloads the result locally, and imports/spawns it
directly into a live headless UE 5.9 MCP daemon (-nullrhi, ~980 MB RAM) with zero GUI.

Also supports `--local-file /path/to/model.glb` for offline/CI testing without FAL_KEY.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

from mcp_client import DEFAULT_TIMEOUT, DEFAULT_URL, McpClient, McpError, result_text

FAL_JOB_TIMEOUT = 900.0


def fal_json_request(url: str, fal_key: str, body: dict | None = None, method: str = "POST") -> dict:
    headers = {
        "Authorization": f"Key {fal_key}",
        "Content-Type": "application/json",
    }
    data = json.dumps(body).encode("utf-8") if body is not None else None
    req = urllib.request.Request(url, data=data, headers=headers, method=method)
    with urllib.request.urlopen(req, timeout=60) as resp:
        return json.loads(resp.read().decode("utf-8"))


def find_media_url(obj: object, preferred_exts: tuple[str, ...]) -> str | None:
    """Recursively locates the generated .glb / .png / .jpg URL in any fal.ai response schema."""
    if isinstance(obj, dict):
        # Prioritize canonical fal fields (model_mesh, glb, mesh, images, image)
        for key in ("model_mesh", "glb", "mesh", "images", "image", "url"):
            if key in obj:
                found = find_media_url(obj[key], preferred_exts)
                if found:
                    return found
        for val in obj.values():
            found = find_media_url(val, preferred_exts)
            if found:
                return found
    elif isinstance(obj, list):
        for item in obj:
            found = find_media_url(item, preferred_exts)
            if found:
                return found
    elif isinstance(obj, str) and obj.startswith(("http://", "https://")):
        lower = obj.split("?", 1)[0].lower()
        if any(lower.endswith(ext) for ext in preferred_exts):
            return obj
    return None


def run_fal_generation(model: str, payload: dict, fal_key: str, out_dir: Path, stem: str, preferred_exts: tuple[str, ...]) -> Path:
    submit_url = f"https://queue.fal.run/{model.lstrip('/')}"
    print(f"[fal.ai] Submitting job to {submit_url} ...")
    queued = fal_json_request(submit_url, fal_key, body=payload, method="POST")

    status_url = queued.get("status_url")
    response_url = queued.get("response_url")
    if not status_url or not response_url:
        # Some synchronous endpoints return result immediately
        result = queued
    else:
        print(f"[fal.ai] Queued request_id={queued.get('request_id')} — polling status...")
        deadline = time.monotonic() + FAL_JOB_TIMEOUT
        while True:
            if time.monotonic() > deadline:
                raise RuntimeError(f"fal.ai job {queued.get('request_id')} did not finish within {FAL_JOB_TIMEOUT:g} s")
            st = fal_json_request(status_url, fal_key, method="GET")
            state = st.get("status", "UNKNOWN")
            if state == "COMPLETED":
                break
            if state in ("FAILED", "CANCELLED"):
                raise RuntimeError(f"fal.ai job failed: {json.dumps(st)}")
            time.sleep(2.0)
        result = fal_json_request(response_url, fal_key, method="GET")

    media_url = find_media_url(result, preferred_exts)
    if not media_url:
        raise RuntimeError(f"Could not find {preferred_exts} URL in fal.ai response: {json.dumps(result)[:600]}")

    ext = Path(media_url.split("?", 1)[0]).suffix or preferred_exts[0]
    out_dir.mkdir(parents=True, exist_ok=True)
    out_path = out_dir / f"{stem}{ext}"
    print(f"[fal.ai] Downloading {media_url} -> {out_path} ...")
    with urllib.request.urlopen(media_url, timeout=120) as resp, open(out_path, "wb") as out_file:
        shutil.copyfileobj(resp, out_file)
    return out_path


def mesh_payload(model: str, image_url: str, textured: bool) -> dict:
    """fal's image-to-3D endpoints do not agree on the name of the image field."""
    if "rodin" in model:
        return {"input_image_urls": [image_url]}
    if "hunyuan3d" in model:
        payload = {"input_image_url": image_url}
        if textured:
            payload["textured_mesh"] = True
        return payload
    return {"image_url": image_url}


def parse_vec3(raw: str) -> list[float]:
    parts = [float(x.strip()) for x in raw.split(",")]
    if len(parts) != 3:
        raise argparse.ArgumentTypeError("Expected 3 comma-separated floats, e.g. '0,0,100'")
    return parts


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate 3D meshes / skyboxes on fal.ai and import directly into headless UE 5.9 over MCP")
    parser.add_argument("--mode", choices=["mesh", "skybox", "texture"], default="mesh", help="Asset pipeline mode")
    parser.add_argument("--prompt", default="", help="Text prompt for fal.ai generation")
    parser.add_argument("--image-url", default="", help="Optional input image URL for image-to-3D fal models (e.g. fal-ai/hunyuan3d/v2)")
    parser.add_argument("--model", default="", help="Override fal.ai endpoint (defaults: fal-ai/hunyuan3d/v2 for mesh, fal-ai/flux/schnell for texture/skybox)")
    parser.add_argument("--textured", action="store_true", help="Ask Hunyuan3D for a textured mesh (fal.ai charges 3x; without it the mesh is plain white)")
    parser.add_argument("--local-file", default="", help="Skip fal.ai API and import a local .glb/.png directly (great for offline/CI verification)")
    parser.add_argument("--name", default="FalAsset", help="UE asset name & actor label")
    parser.add_argument("--dest", default="/Game/Generated/Fal", help="Destination UE Content folder")
    parser.add_argument("--url", default=DEFAULT_URL, help="Live ue5-headless-mcp endpoint URL")
    parser.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT, help="Seconds to wait for the editor to import the asset")
    parser.add_argument("--location", type=parse_vec3, default=[0.0, 0.0, 80.0], help="Spawn location x,y,z (write --location=-100,0,0 when the first number is negative)")
    parser.add_argument("--rotation", type=parse_vec3, default=[0.0, 0.0, 0.0], help="Spawn rotation pitch,yaw,roll")
    parser.add_argument("--scale", type=parse_vec3, default=[1.0, 1.0, 1.0], help="Spawn scale x,y,z")
    parser.add_argument("--import-scale", type=float, default=1.0, help="GLB uniform import scale multiplier")
    parser.add_argument("--save-map", default="", help="Optional UE map path to save after importing/spawning (e.g. /Game/Maps/PortalCanyon)")
    args = parser.parse_args()

    root_dir = Path(__file__).resolve().parent.parent
    out_dir = root_dir / "HeadlessDemo" / "Saved" / "FalAssets"
    file_stem = re.sub(r"[^A-Za-z0-9_-]", "_", args.name)

    # Connect first: a generation should not be paid for when there is no editor to import it
    print(f"[MCP] Connecting to {args.url} ...")
    client = McpClient(args.url, args.timeout)
    client.initialize("fal-to-ue5-headless")

    if args.local_file:
        asset_file = Path(args.local_file).resolve()
        if not asset_file.is_file():
            print(f"ERROR: --local-file does not exist: {asset_file}", file=sys.stderr)
            return 1
    else:
        fal_key = os.environ.get("FAL_KEY", "").strip()
        if not fal_key:
            print("ERROR: Set FAL_KEY environment variable (from https://fal.ai/dashboard/keys), or pass --local-file <path>.", file=sys.stderr)
            return 1

        if args.mode == "mesh":
            if args.image_url:
                model = args.model or "fal-ai/hunyuan3d/v2"
                payload = mesh_payload(model, args.image_url, args.textured)
                asset_file = run_fal_generation(model, payload, fal_key, out_dir, file_stem, (".glb",))
            else:
                if not args.prompt:
                    print("ERROR: Provide --prompt or --image-url for mesh generation.", file=sys.stderr)
                    return 1
                # Two-step text -> clean studio reference PNG (Flux) -> 3D GLB (Hunyuan3D v2)
                img_model = "fal-ai/flux/schnell"
                img_prompt = f"{args.prompt}, isolated 3D game asset centered on neutral studio background, clean silhouette, high detail"
                img_path = run_fal_generation(img_model, {"prompt": img_prompt, "image_size": "square_hd"}, fal_key, out_dir, f"{file_stem}_ref", (".png", ".jpg", ".jpeg"))
                # Re-read image URL directly via fal data URI for zero extra upload dependency
                import base64
                b64 = base64.b64encode(img_path.read_bytes()).decode("ascii")
                mime = "image/jpeg" if img_path.suffix.lower() in (".jpg", ".jpeg") else "image/png"
                mesh_model = args.model or "fal-ai/hunyuan3d/v2"
                asset_file = run_fal_generation(mesh_model, mesh_payload(mesh_model, f"data:{mime};base64,{b64}", args.textured), fal_key, out_dir, file_stem, (".glb",))
        else:
            if not args.prompt:
                print("ERROR: Provide --prompt for skybox/texture generation.", file=sys.stderr)
                return 1
            model = args.model or "fal-ai/flux/schnell"
            prompt = (
                f"360 degree seamless equirectangular panorama skybox, {args.prompt}, cinematic HDR lighting"
                if args.mode == "skybox"
                else args.prompt
            )
            payload = {
                "prompt": prompt,
                "image_size": {"width": 2048, "height": 1024} if args.mode == "skybox" else "square_hd",
            }
            asset_file = run_fal_generation(model, payload, fal_key, out_dir, file_stem, (".png", ".jpg", ".jpeg"))

    import_args = {
        "file_path": str(asset_file),
        "dest_folder": args.dest,
        "asset_name": args.name,
        "import_scale": args.import_scale,
        "collision": True,
        "location": args.location,
        "rotation": args.rotation,
        "scale": args.scale,
    }
    if args.mode == "mesh":
        import_args["spawn_label"] = args.name
    elif args.mode == "skybox":
        import_args["apply_as_skybox"] = True
        import_args["spawn_label"] = args.name

    print(f"[MCP] Calling headless_import_asset for {asset_file.name} ...")
    print("[MCP] Import result:", result_text(client.call_tool("headless_import_asset", import_args)))

    if args.save_map:
        print(f"[MCP] Saving level to {args.save_map} ...")
        print("[MCP] Save result:", result_text(client.call_tool("headless_save_map", {"map_path": args.save_map})))

    client.close()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except urllib.error.HTTPError as err:
        print(f"ERROR: fal.ai answered HTTP {err.code}: {err.read().decode('utf-8', errors='replace')[:600]}", file=sys.stderr)
        sys.exit(1)
    except (McpError, RuntimeError, OSError, ValueError) as err:
        print(f"ERROR: {err}", file=sys.stderr)
        sys.exit(1)
