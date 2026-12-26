#!/usr/bin/env python3
"""
Fetches the few small engine files that packaging a game needs and setup-mac-slim.sh leaves out.

RunUAT builds AutomationTool and UnrealPak first, and both need files that the --exclude flags for
other platforms and Perforce also drop (~40 MB). This downloads only the missing ones, from the same
official source as GitDependencies (Engine/Build/Commit.gitdeps.xml), checks every hash, and never
overwrites a file that is already there.

  ./scripts/fetch-packaging-files.py              # engine at UE_DIR, or ./UnrealEngine
  ./scripts/fetch-packaging-files.py --list       # only show what is missing
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import http.client
import os
import sys
import urllib.request
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path

NEEDED_FOLDERS = (
    "Engine/Source/Programs/AutomationTool/",
    "Engine/Source/Programs/Shared/",
    # UnrealPak, which packs the cooked game, links Perforce's libraries
    "Engine/Source/ThirdParty/Perforce/p4api-2022.1/Lib/Mac/",
)
NEEDED_FILES = (
    "Engine/Binaries/DotNET/EpicGames.Perforce.Native/linux-x64/Release/EpicGames.Perforce.Native.so",
    "Engine/Binaries/DotNET/EpicGames.Perforce.Native/win-x64/Release/EpicGames.Perforce.Native.dll",
)


def is_needed(name: str) -> bool:
    return name in NEEDED_FILES or (name.startswith(NEEDED_FOLDERS) and "/SourceArt/" not in name)


def write_new_file(path: Path, body: bytes, executable: bool) -> None:
    """Creates the file, and leaves nothing behind when that fails halfway (e.g. on a full disk)."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "xb") as out_file:
        try:
            out_file.write(body)
            out_file.flush()
        except OSError:
            path.unlink()
            raise
    if executable:
        path.chmod(path.stat().st_mode | 0o111)


def main() -> int:
    root_dir = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Fetch the small engine files RunUAT needs that the slim setup leaves out")
    parser.add_argument("--ue-dir", default=os.environ.get("UE_DIR") or str(root_dir / "UnrealEngine"), help="Engine folder (default: UE_DIR, or ./UnrealEngine)")
    parser.add_argument("--list", action="store_true", help="Only list the missing files")
    args = parser.parse_args()

    ue_dir = Path(args.ue_dir)
    manifest_path = ue_dir / "Engine" / "Build" / "Commit.gitdeps.xml"
    if not manifest_path.is_file():
        print(f"ERROR: {manifest_path} not found. Run ./scripts/setup-mac-slim.sh first, or pass --ue-dir.", file=sys.stderr)
        return 1

    manifest = ET.parse(manifest_path).getroot()
    missing = [f for f in manifest.iter("File") if is_needed(f.get("Name", "")) and not os.path.lexists(ue_dir / f.get("Name"))]
    if not missing:
        print("Nothing to fetch: every file packaging needs is already there.")
        return 0

    hashes = {f.get("Hash") for f in missing}
    blobs = {b.get("Hash"): b for b in manifest.iter("Blob") if b.get("Hash") in hashes}
    pack_hashes = {b.get("PackHash") for b in blobs.values()}
    packs = {p.get("Hash"): p for p in manifest.iter("Pack") if p.get("Hash") in pack_hashes}

    # Several files can share one pack: group them, so each pack is downloaded once and not kept
    by_pack: dict[str, list] = {}
    for item in missing:
        by_pack.setdefault(blobs[item.get("Hash")].get("PackHash"), []).append(item)

    total_mb = sum(int(blobs[f.get("Hash")].get("Size")) for f in missing) / 1e6
    download_mb = sum(int(p.get("CompressedSize")) for p in packs.values()) / 1e6
    print(f"{len(missing)} files missing ({total_mb:.1f} MB on disk, {download_mb:.1f} MB download)")
    if args.list:
        for item in missing:
            print(" ", item.get("Name"))
        return 0

    for pack_hash, items in by_pack.items():
        url = "/".join((manifest.get("BaseUrl"), packs[pack_hash].get("RemotePath"), pack_hash))
        with urllib.request.urlopen(url, timeout=120) as resp:
            data = gzip.decompress(resp.read())
        for item in items:
            blob = blobs[item.get("Hash")]
            start = int(blob.get("PackOffset"))
            body = data[start:start + int(blob.get("Size"))]
            if hashlib.sha1(body).hexdigest() != item.get("Hash"):
                raise ValueError(f"wrong hash for {item.get('Name')}, nothing was written for it")
            write_new_file(ue_dir / item.get("Name"), body, item.get("IsExecutable") == "true")
            print("  fetched", item.get("Name"))
    print("Done! RunUAT can build AutomationTool now.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, EOFError, KeyError, ValueError, ET.ParseError, zlib.error, http.client.HTTPException) as err:
        print(f"ERROR: Could not fetch the packaging files: {err}", file=sys.stderr)
        sys.exit(1)
