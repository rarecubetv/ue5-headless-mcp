#!/usr/bin/env python3
"""Zero-dependency Streamable HTTP MCP smoke test for ue5-headless-mcp."""

import argparse
import json
import sys
import urllib.request
from pathlib import Path


class McpClient:
    def __init__(self, url: str):
        self.url = url
        self.session_id = None
        self.req_id = 0

    def request(self, method: str, params: dict | None = None) -> dict:
        self.req_id += 1
        payload = {"jsonrpc": "2.0", "id": self.req_id, "method": method}
        if params is not None:
            payload["params"] = params

        data = json.dumps(payload).encode("utf-8")
        headers = {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
        }
        if self.session_id:
            headers["Mcp-Session-Id"] = self.session_id

        req = urllib.request.Request(self.url, data=data, headers=headers, method="POST")
        with urllib.request.urlopen(req, timeout=30) as resp:
            sid = resp.headers.get("Mcp-Session-Id")
            if sid:
                self.session_id = sid
            body = resp.read().decode("utf-8", errors="replace").strip()

        # Handle either direct JSON or SSE ("data: {...}") framing
        if body.startswith("data:") or "\ndata:" in body:
            for line in reversed(body.splitlines()):
                if line.startswith("data:"):
                    return json.loads(line[5:].strip())
        return json.loads(body)

    def notify(self, method: str, params: dict | None = None) -> None:
        payload = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            payload["params"] = params
        headers = {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
        }
        if self.session_id:
            headers["Mcp-Session-Id"] = self.session_id
        req = urllib.request.Request(self.url, data=json.dumps(payload).encode("utf-8"), headers=headers, method="POST")
        with urllib.request.urlopen(req, timeout=15):
            pass


def main() -> int:
    parser = argparse.ArgumentParser(description="Smoke-test ue5-headless-mcp daemon")
    parser.add_argument("--url", default="http://127.0.0.1:8000/mcp", help="MCP endpoint URL")
    parser.add_argument("--scene", default=str(Path(__file__).with_name("portal-canyon.json")), help="Scene JSON path")
    parser.add_argument("--shutdown", action="store_true", help="Call headless_shutdown after inspecting the scene")
    args = parser.parse_args()

    client = McpClient(args.url)

    print(f"1) Connecting to {args.url} ...")
    init = client.request(
        "initialize",
        {
            "protocolVersion": "2025-06-18",
            "capabilities": {},
            "clientInfo": {"name": "ue5-headless-mcp-smoke-test", "version": "0.1.0"},
        },
    )
    print("   Initialized:", json.dumps(init.get("result", {}).get("serverInfo", {}), indent=2))
    client.notify("notifications/initialized")

    print("2) Listing MCP tools ...")
    tools_resp = client.request("tools/list", {})
    tools = tools_resp.get("result", {}).get("tools", [])
    names = [t.get("name") for t in tools]
    print(f"   Found {len(names)} tools. Headless tools:", [n for n in names if n and n.startswith("headless_")])

    print("3) Calling headless_status ...")
    status = client.request("tools/call", {"name": "headless_status", "arguments": {}})
    print("  ", status.get("result", {}).get("content", [{}])[0].get("text", status))

    print(f"4) Applying declarative scene spec ({args.scene}) ...")
    scene_spec = json.loads(Path(args.scene).read_text(encoding="utf-8"))
    apply_resp = client.request("tools/call", {"name": "headless_apply_scene", "arguments": scene_spec})
    print("  ", apply_resp.get("result", {}).get("content", [{}])[0].get("text", apply_resp))

    print("5) Inspecting resulting scene as diffable JSON ...")
    inspect_resp = client.request("tools/call", {"name": "headless_inspect_scene", "arguments": {}})
    inspect_text = inspect_resp.get("result", {}).get("content", [{}])[0].get("text", "{}")
    parsed = json.loads(inspect_text)
    print(f"   World `{parsed.get('world')}` now has {parsed.get('count')} actors:")
    for a in parsed.get("actors", [])[:12]:
        print(f"    - {a.get('label')} ({a.get('class')}) @ {a.get('location')}")

    if args.shutdown:
        print("6) Requesting graceful daemon shutdown ...")
        shut = client.request("tools/call", {"name": "headless_shutdown", "arguments": {}})
        print("  ", shut.get("result", {}).get("content", [{}])[0].get("text", shut))

    return 0


if __name__ == "__main__":
    sys.exit(main())
