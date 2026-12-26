#!/usr/bin/env python3
"""Zero-dependency Streamable HTTP MCP smoke test for ue5-headless-mcp."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))
from mcp_client import DEFAULT_TIMEOUT, DEFAULT_URL, McpClient, McpError, result_text  # noqa: E402


def main() -> int:
    parser = argparse.ArgumentParser(description="Smoke-test ue5-headless-mcp daemon")
    parser.add_argument("--url", default=DEFAULT_URL, help="MCP endpoint URL")
    parser.add_argument("--scene", default=str(Path(__file__).with_name("portal-canyon.json")), help="Scene JSON path")
    parser.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT, help="Seconds to wait for each answer")
    parser.add_argument("--shutdown", action="store_true", help="Call headless_shutdown after inspecting the scene")
    args = parser.parse_args()

    scene_spec = json.loads(Path(args.scene).read_text(encoding="utf-8"))
    client = McpClient(args.url, args.timeout)

    print(f"1) Connecting to {args.url} ...")
    print("   Initialized:", json.dumps(client.initialize("ue5-headless-mcp-smoke-test"), indent=2))

    print("2) Listing MCP tools ...")
    names = [t.get("name") for t in client.list_tools()]
    print(f"   Found {len(names)} tools. Headless tools:", [n for n in names if n and n.startswith("headless_")])

    print("3) Calling headless_status ...")
    print("  ", result_text(client.call_tool("headless_status")))

    print(f"4) Applying declarative scene spec ({args.scene}) ...")
    applied = json.loads(result_text(client.call_tool("headless_apply_scene", scene_spec)))
    print("  ", json.dumps(applied))

    print("5) Inspecting resulting scene as diffable JSON ...")
    parsed = json.loads(result_text(client.call_tool("headless_inspect_scene")))
    print(f"   World `{parsed.get('world')}` now has {parsed.get('count')} actors:")
    for a in parsed.get("actors", [])[:12]:
        print(f"    - {a.get('label')} ({a.get('class')}) @ {a.get('location')}")

    if args.shutdown:
        print("6) Requesting graceful daemon shutdown ...")
        print("  ", result_text(client.call_tool("headless_shutdown")))
    client.close()

    # A scene that only half applied is a failed smoke test
    problems = list(applied.get("warnings") or [])
    if scene_spec.get("save_map") and not applied.get("saved"):
        problems.append(f"{scene_spec['save_map']} was not saved")
    for problem in problems:
        print("   PROBLEM:", problem, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (McpError, OSError, ValueError) as err:
        print(f"ERROR: {err}", file=sys.stderr)
        sys.exit(1)
