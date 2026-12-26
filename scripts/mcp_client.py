#!/usr/bin/env python3
"""
Zero-dependency Streamable HTTP MCP client for ue5-headless-mcp: a small module plus a command line.

  ./scripts/ue-mcpd tools
  ./scripts/ue-mcpd call headless_status
  ./scripts/ue-mcpd call headless_save_map '{"map_path": "/Game/Maps/PortalCanyon"}'
  ./scripts/ue-mcpd call <toolset>.<tool> '{...}'      # toolset tools go through call_tool
  ./scripts/ue-mcpd python my_script.py                # Unreal Python inside the editor

Exits 0 on success, 1 when the daemon or a tool reports an error, 2 on bad arguments.
"""

from __future__ import annotations

import argparse
import http.client
import json
import os
import re
import socket
import sys
import urllib.error
import urllib.request
from pathlib import Path

DEFAULT_URL = "http://127.0.0.1:8000/mcp"
DEFAULT_TIMEOUT = 120.0
PROTOCOL_VERSION = "2025-06-18"
PYTHON_TOOLSET = "editor_toolset.toolsets.python_scripting.PythonScriptingTools"


class McpError(RuntimeError):
    """The daemon is unreachable, refused the request, or the tool reported an error."""


def parse_messages(body: str) -> list[dict]:
    """Accepts a direct JSON body or SSE ("data: {...}") framing and returns the JSON-RPC messages in it."""
    body = body.strip()
    if not body:
        return []
    if body[0] in "{[":
        parsed = json.loads(body)
        return parsed if isinstance(parsed, list) else [parsed]
    messages, data = [], []
    # Not str.splitlines(): it also splits on U+2028 and friends, which are legal inside JSON strings
    for line in re.split(r"\r\n|\n|\r", body) + [""]:
        if line.startswith("data:"):
            data.append(line[5:].strip())
        elif not line and data:
            messages.append(json.loads("\n".join(data)))
            data = []
    return messages


def describe_error(body: str) -> str:
    """Turns an error response body into one readable line (JSON-RPC error, or the raw text)."""
    try:
        for message in parse_messages(body):
            error = message.get("error") if isinstance(message, dict) else None
            if isinstance(error, dict):
                detail = f" {json.dumps(error['data'])}" if error.get("data") else ""
                return f"{error.get('message', 'unknown error')} (code {error.get('code')}){detail}"
            if isinstance(error, str):
                return error
    except ValueError:
        pass
    if body.lstrip().startswith("<"):
        return "a web page answered, so this is not an MCP daemon"
    return " ".join(body.split())[:600] or "empty response"


def result_text(result: dict) -> str:
    """Joins the text of a tools/call result; other content types are named, not dumped."""
    parts = []
    for item in result.get("content") or []:
        if item.get("type") == "text":
            parts.append(item.get("text", ""))
        else:
            parts.append(f"[{item.get('type')} {item.get('mimeType', '')}: use --raw for the data]")
    if not parts and result.get("structuredContent") is not None:
        parts.append(json.dumps(result["structuredContent"]))
    return "\n".join(parts)


class McpClient:
    def __init__(self, url: str = DEFAULT_URL, timeout: float = DEFAULT_TIMEOUT):
        self.url = url
        self.timeout = timeout
        self.session_id = None
        self.req_id = 0

    def _send(self, payload: dict | None, method: str = "POST") -> str:
        headers = {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
        }
        if self.session_id:
            headers["Mcp-Session-Id"] = self.session_id
        data = json.dumps(payload).encode("utf-8") if payload is not None else None
        req = urllib.request.Request(self.url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=self.timeout) as resp:
                self.session_id = resp.headers.get("Mcp-Session-Id") or self.session_id
                return resp.read().decode("utf-8", errors="replace")
        except urllib.error.HTTPError as err:
            body = err.read().decode("utf-8", errors="replace")
            raise McpError(f"HTTP {err.code}: {describe_error(body)}") from None
        except (socket.timeout, TimeoutError):
            raise McpError(f"No answer within {self.timeout:g} s. The editor may still be working on it; raise --timeout.") from None
        except urllib.error.URLError as err:
            raise McpError(f"No MCP daemon answers at {self.url} ({err.reason}). Start one with ./scripts/ue-mcpd start") from None
        except (OSError, http.client.HTTPException) as err:
            raise McpError(f"The daemon closed the connection before answering ({type(err).__name__}). Check its log.") from None

    def request(self, method: str, params: dict | None = None) -> dict:
        self.req_id += 1
        payload = {"jsonrpc": "2.0", "id": self.req_id, "method": method}
        if params is not None:
            payload["params"] = params
        body = self._send(payload)
        try:
            messages = parse_messages(body)
        except ValueError:
            raise McpError(f"{method}: the answer is not JSON: {body.strip()[:300]}") from None
        for message in messages:
            if isinstance(message, dict) and message.get("id") == self.req_id:
                if "error" in message:
                    raise McpError(f"{method}: {describe_error(json.dumps(message))}")
                return message
        raise McpError(f"{method}: the daemon sent no answer to request {self.req_id}")

    def notify(self, method: str, params: dict | None = None) -> None:
        payload = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            payload["params"] = params
        self._send(payload)

    def initialize(self, client_name: str) -> dict:
        """Runs the MCP handshake and returns the server info."""
        init = self.request(
            "initialize",
            {
                "protocolVersion": PROTOCOL_VERSION,
                "capabilities": {},
                "clientInfo": {"name": client_name, "version": "0.1.0"},
            },
        )
        self.notify("notifications/initialized")
        return init.get("result", {}).get("serverInfo", {})

    def list_tools(self) -> list[dict]:
        tools, params = [], {}
        while True:
            page = self.request("tools/list", params).get("result", {})
            tools += page.get("tools", [])
            if not page.get("nextCursor"):
                return tools
            params = {"cursor": page["nextCursor"]}

    def call_tool(self, name: str, arguments: dict | None = None) -> dict:
        """Calls a tool and returns its result. A dotted name is a toolset tool and goes through call_tool."""
        params = {"name": name, "arguments": arguments or {}}
        if "." in name:
            toolset, tool = name.rsplit(".", 1)
            params = {"name": "call_tool", "arguments": {"toolset_name": toolset, "tool_name": tool, "arguments": arguments or {}}}
        result = self.request("tools/call", params).get("result", {})
        if result.get("isError"):
            raise McpError(f"{name}: {result_text(result) or 'the tool reported an error without a message'}")
        return result

    def run_python(self, source: str) -> dict:
        """Runs Unreal Python in the editor. The result is the value of the script's last expression."""
        return self.call_tool(f"{PYTHON_TOOLSET}.execute_python", {"script": {"content": source, "language": "Python"}})

    def close(self) -> None:
        """Ends the session so one-shot calls do not pile up in the daemon. The daemon may already be gone."""
        if self.session_id:
            try:
                self._send(None, method="DELETE")
            except McpError:
                pass
            self.session_id = None


def print_result(result: dict, raw: bool) -> None:
    if raw:
        print(json.dumps(result, indent=2, ensure_ascii=False))
        return
    text = result_text(result)
    try:
        value = json.loads(text)
        # Toolset tools wrap what they return in {"returnValue": ...}
        if isinstance(value, dict) and set(value) == {"returnValue"}:
            value = value["returnValue"]
        text = value if isinstance(value, str) else json.dumps(value, indent=2, ensure_ascii=False)
    except ValueError:
        pass
    if text:
        print(text)


def read_file(path: str) -> str:
    """Reads a UTF-8 file, or stdin for "-"."""
    data = sys.stdin.buffer.read() if path == "-" else Path(path).read_bytes()
    return data.decode("utf-8-sig")


def read_arguments(raw: str) -> dict:
    """Tool arguments as inline JSON, @file.json, or - for stdin."""
    if raw == "-" or raw.startswith("@"):
        raw = read_file(raw.lstrip("@"))
    arguments = json.loads(raw)
    if not isinstance(arguments, dict):
        raise ValueError("expected a JSON object")
    return arguments


def main() -> int:
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--url", default="", help=f"MCP endpoint URL (default: {DEFAULT_URL})")
    common.add_argument("--port", type=int, default=8000, help="Port of a daemon on this machine (default: 8000)")
    common.add_argument("--timeout", type=float, default=float(os.environ.get("UE_MCP_TIMEOUT") or DEFAULT_TIMEOUT), help="Seconds to wait for an answer (default: 120, or UE_MCP_TIMEOUT)")
    common.add_argument("--raw", action="store_true", help="Print the full JSON result")

    parser = argparse.ArgumentParser(prog="ue-mcpd", description="Talk to a running ue5-headless-mcp daemon")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("tools", parents=[common], help="List the daemon's top-level tools")
    call = commands.add_parser("call", parents=[common], help="Call one tool")
    call.add_argument("tool", help="Tool name, or <toolset>.<tool>")
    call.add_argument("arguments", nargs="?", default="{}", help="JSON object, @file.json, or - for stdin")
    python = commands.add_parser("python", parents=[common], help="Run an Unreal Python file inside the editor")
    python.add_argument("file", help="Python file, or - for stdin. print() goes to the daemon log; the last expression is returned")
    args = parser.parse_args()
    # A Windows console may not have every character an editor answer contains
    sys.stdout.reconfigure(errors="replace")

    arguments, source = {}, ""
    try:
        if args.command == "call":
            arguments = read_arguments(args.arguments)
        elif args.command == "python":
            source = read_file(args.file)
    except (OSError, ValueError) as err:
        print(f"ERROR: Could not read the {'arguments' if args.command == 'call' else 'script'}: {err}", file=sys.stderr)
        return 2

    client = McpClient(args.url or f"http://127.0.0.1:{args.port}/mcp", args.timeout)
    try:
        client.initialize("ue-mcpd")
        if args.command == "tools":
            tools = client.list_tools()
            if args.raw:
                print(json.dumps(tools, indent=2, ensure_ascii=False))
            else:
                for tool in tools:
                    print(f"{tool.get('name')}\n    {' '.join((tool.get('description') or '').split())[:200]}")
        elif args.command == "call":
            print_result(client.call_tool(args.tool, arguments), args.raw)
        else:
            print_result(client.run_python(source), args.raw)
    except McpError as err:
        print(f"ERROR: {err}", file=sys.stderr)
        return 1
    finally:
        client.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
