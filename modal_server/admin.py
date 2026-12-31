#!/usr/bin/env python3
"""Admin CLI for managing DJ 101 VocalCloner beta invite codes and tester accounts.

Usage:
    export DJ101_SERVER_URL="https://<your-user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run"
    export DJ101_ADMIN_TOKEN="<your DJ101_API_TOKEN>"

    python modal_server/admin.py create-invite --code DJ101-BETA --uses 10 --trains 2 --conversions 50
    python modal_server/admin.py list-invites
    python modal_server/admin.py list-users
    python modal_server/admin.py set-quota mike@studio.com --trains 5 --conversions 200
    python modal_server/admin.py disable-user mike@studio.com
    python modal_server/admin.py enable-user mike@studio.com
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request


def _api(method: str, base_url: str, token: str, path: str, body: dict | None = None) -> dict:
    url = base_url.rstrip("/") + path
    data = json.dumps(body).encode("utf-8") if body is not None else None
    req = urllib.request.Request(url, data=data, method=method)
    req.add_header("Authorization", f"Bearer {token}")
    if data is not None:
        req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=30) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        detail = e.read().decode("utf-8", errors="replace")
        print(f"HTTP {e.code}: {detail}", file=sys.stderr)
        sys.exit(1)


def main() -> None:
    parser = argparse.ArgumentParser(description="DJ 101 VocalCloner Beta Admin CLI")
    parser.add_argument("--url", default=os.environ.get("DJ101_SERVER_URL", ""), help="Backend base URL")
    parser.add_argument("--token", default=os.environ.get("DJ101_ADMIN_TOKEN", ""), help="Admin master token")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_ci = sub.add_parser("create-invite", help="Create a beta invite code")
    p_ci.add_argument("--code", default=None, help="Custom code (optional, auto-generated if omitted)")
    p_ci.add_argument("--uses", type=int, default=5, help="Max testers who can register with this code")
    p_ci.add_argument("--trains", type=int, default=2, help="Voice training slots per tester")
    p_ci.add_argument("--conversions", type=int, default=50, help="Vocal clone conversions per tester")
    p_ci.add_argument("--note", default="", help="Optional note")

    sub.add_parser("list-invites", help="List all invite codes")

    p_di = sub.add_parser("revoke-invite", help="Deactivate an invite code")
    p_di.add_argument("code")

    sub.add_parser("list-users", help="List all beta testers and their usage")

    p_q = sub.add_parser("set-quota", help="Update a tester's training/conversion limits")
    p_q.add_argument("email")
    p_q.add_argument("--trains", type=int, default=None)
    p_q.add_argument("--conversions", type=int, default=None)

    p_dis = sub.add_parser("disable-user", help="Disable a tester and revoke their active sessions")
    p_dis.add_argument("email")

    p_en = sub.add_parser("enable-user", help="Re-enable a tester account")
    p_en.add_argument("email")

    args = parser.parse_args()
    if not args.url or not args.token:
        print("Error: set DJ101_SERVER_URL and DJ101_ADMIN_TOKEN (or pass --url and --token).", file=sys.stderr)
        sys.exit(2)

    if args.cmd == "create-invite":
        res = _api("POST", args.url, args.token, "/admin/invites", {
            "code": args.code,
            "max_uses": args.uses,
            "max_trains": args.trains,
            "max_conversions": args.conversions,
            "note": args.note,
        })
        print(json.dumps(res, indent=2))
    elif args.cmd == "list-invites":
        print(json.dumps(_api("GET", args.url, args.token, "/admin/invites"), indent=2))
    elif args.cmd == "revoke-invite":
        print(json.dumps(_api("DELETE", args.url, args.token, f"/admin/invites/{urllib.parse.quote(args.code)}"), indent=2))
    elif args.cmd == "list-users":
        print(json.dumps(_api("GET", args.url, args.token, "/admin/users"), indent=2))
    elif args.cmd == "set-quota":
        payload = {}
        if args.trains is not None:
            payload["max_trains"] = args.trains
        if args.conversions is not None:
            payload["max_conversions"] = args.conversions
        print(json.dumps(_api("POST", args.url, args.token, f"/admin/users/{urllib.parse.quote(args.email)}/update", payload), indent=2))
    elif args.cmd == "disable-user":
        print(json.dumps(_api("POST", args.url, args.token, f"/admin/users/{urllib.parse.quote(args.email)}/update", {"disabled": True, "revoke_sessions": True}), indent=2))
    elif args.cmd == "enable-user":
        print(json.dumps(_api("POST", args.url, args.token, f"/admin/users/{urllib.parse.quote(args.email)}/update", {"disabled": False}), indent=2))


if __name__ == "__main__":
    main()
