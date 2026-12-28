#!/usr/bin/env python3
"""kimia_agent.py — walk around inside a running KIMIA world, like a person.

This is the remote pilot's hand tool: it talks to the `/api/agent/*`
surface of a running `kimia_world` server (see Documentation/AgentWalker.md)
and turns it into human verbs — start walking, look around, jump, walk
forward for a while, take a picture of what you see.

Examples:
    python3 Tools/kimia_agent.py start --mode follow
    python3 Tools/kimia_agent.py observe
    python3 Tools/kimia_agent.py walk --seconds 2 --sprint
    python3 Tools/kimia_agent.py look --dyaw 90
    python3 Tools/kimia_agent.py jump
    python3 Tools/kimia_agent.py screenshot --out /tmp/view.jpg
    python3 Tools/kimia_agent.py stop

The server to talk to comes from --url, else $KIMIA_AGENT_URL, else
http://127.0.0.1:8131. If the server was started with --auth TOKEN, pass
--token (or set $KIMIA_AGENT_TOKEN); it is sent as a Bearer header.

Movement is heading-relative and held: `move` leaves the stick pushed
until you set it back to zero or `stop`. `walk` pushes it, watches the
observation until the time (or distance) is spent, then lets go.
Every command prints the server's JSON observation, so the position,
facing, speed, gait and nearest things are always in your hands — and
/screenshot saves the actual frame from the walker's own camera.
"""

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request


def call(base, token, path, params=None):
    query = urllib.parse.urlencode(params or {})
    url = base.rstrip("/") + path + ("?" + query if query else "")
    request = urllib.request.Request(url, method="GET")
    if token:
        request.add_header("Authorization", "Bearer " + token)
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            return response.read()
    except urllib.error.HTTPError as error:
        body = error.read().decode("utf-8", "replace")
        raise SystemExit("server said %d: %s" % (error.code, body.strip())) from error
    except urllib.error.URLError as error:
        raise SystemExit(
            "cannot reach %s (%s) — is kimia_world running there?" % (url, error.reason)
        ) from error


def call_json(base, token, path, params=None):
    return json.loads(call(base, token, path, params).decode("utf-8"))


def show(document):
    print(json.dumps(document, ensure_ascii=False, indent=2))


def observe(base, token):
    return call_json(base, token, "/api/agent/observe", {"near": 8})


def ensure_started(base, token, mode="follow"):
    state = call_json(base, token, "/api/agent/state")
    if not state.get("agentActive"):
        call_json(base, token, "/api/agent/start", {"mode": mode})
    return state


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--url", default=os.environ.get("KIMIA_AGENT_URL", "http://127.0.0.1:8131"))
    parser.add_argument("--token", default=os.environ.get("KIMIA_AGENT_TOKEN", ""))
    commands = parser.add_subparsers(dest="command", required=True)

    start = commands.add_parser("start", help="enter play and start the walker session")
    start.add_argument("--mode", choices=["follow", "first"], default="follow")
    start.add_argument("--yaw", type=float, help="initial facing, degrees (0 = -Z, + turns left)")
    start.add_argument("--pitch", type=float, help="initial look elevation, degrees (+ up)")
    start.add_argument("--at", metavar="X,Z", help="spawn at this ground point (a teleport)")
    start.add_argument("--near", type=int, default=8)

    commands.add_parser("stop", help="end the session (stick up, pace restored)")

    obs = commands.add_parser("observe", help="where am I, what is near me")
    obs.add_argument("--near", type=int, default=8)
    obs.add_argument("--radius", type=float, default=30.0)

    move = commands.add_parser("move", help="hold the stick (heading-relative, -1..1)")
    move.add_argument("--forward", type=float, default=0.0)
    move.add_argument("--strafe", type=float, default=0.0)
    move.add_argument("--sprint", action="store_true")

    walk = commands.add_parser("walk", help="hold a direction, then let go")
    walk.add_argument("--seconds", type=float, default=1.0)
    walk.add_argument("--distance", type=float, help="stop after covering this many metres")
    walk.add_argument("--forward", type=float, default=1.0)
    walk.add_argument("--strafe", type=float, default=0.0)
    walk.add_argument("--sprint", action="store_true")
    walk.add_argument("--hold", action="store_true", help="keep holding after the walk")

    look = commands.add_parser("look", help="turn the head")
    look.add_argument("--yaw", type=float, help="face this absolute yaw, degrees")
    look.add_argument("--pitch", type=float, help="look at this elevation, degrees")
    look.add_argument("--dyaw", type=float, help="turn by this many degrees (+ = left)")
    look.add_argument("--dpitch", type=float, help="nod by this many degrees (+ = up)")
    look.add_argument("--zoom", type=float, help="follow-camera zoom factor")

    commands.add_parser("jump", help="jump (buffered by the character controller)")
    commands.add_parser("state", help="just the walker's own state, no surroundings")

    goto = commands.add_parser("goto", help="teleport to a ground point (repositioning)")
    goto.add_argument("--at", metavar="X,Z", required=True)
    goto.add_argument("--near", type=int, default=8)

    step = commands.add_parser("step", help="advance the sim by exact fixed steps")
    step.add_argument("--count", type=int, default=60)
    step.add_argument("--dt", type=float, default=1.0 / 60.0)
    step.add_argument("--near", type=int, default=8)

    camera = commands.add_parser("camera", help="switch follow/first-person camera")
    camera.add_argument("--mode", choices=["follow", "first"], required=True)

    shot = commands.add_parser("screenshot", help="save the walker's current frame")
    shot.add_argument("--out", required=True)
    shot.add_argument("--wait", type=float, default=0.5, help="seconds to let the frame settle")

    args = parser.parse_args()
    base, token = args.url, args.token

    if args.command == "start":
        params = {"mode": args.mode, "near": args.near}
        if args.yaw is not None:
            params["yaw"] = args.yaw
        if args.pitch is not None:
            params["pitch"] = args.pitch
        if args.at:
            x, z = args.at.split(",")
            params["x"] = float(x)
            params["z"] = float(z)
        show(call_json(base, token, "/api/agent/start", params))

    elif args.command == "stop":
        show(call_json(base, token, "/api/agent/stop"))

    elif args.command == "observe":
        show(call_json(base, token, "/api/agent/observe",
                       {"near": args.near, "radius": args.radius}))

    elif args.command == "state":
        show(call_json(base, token, "/api/agent/state"))

    elif args.command == "move":
        ensure_started(base, token)
        show(call_json(base, token, "/api/agent/move", {
            "forward": args.forward, "strafe": args.strafe,
            "sprint": 1 if args.sprint else 0}))

    elif args.command == "walk":
        ensure_started(base, token)
        before = observe(base, token)
        start_pos = before["position"]
        call_json(base, token, "/api/agent/move", {
            "forward": args.forward, "strafe": args.strafe,
            "sprint": 1 if args.sprint else 0})
        deadline = time.monotonic() + max(0.0, args.seconds)
        while True:
            if args.distance is not None:
                now = observe(base, token)
                dx = now["position"][0] - start_pos[0]
                dz = now["position"][2] - start_pos[2]
                if (dx * dx + dz * dz) ** 0.5 >= args.distance:
                    break
            if time.monotonic() >= deadline:
                break
            time.sleep(0.2)
        if not args.hold:
            call_json(base, token, "/api/agent/move",
                      {"forward": 0, "strafe": 0, "sprint": 0})
        show(observe(base, token))

    elif args.command == "look":
        ensure_started(base, token)
        params = {}
        for key in ("yaw", "pitch", "dyaw", "dpitch", "zoom"):
            value = getattr(args, key)
            if value is not None:
                params[key] = value
        show(call_json(base, token, "/api/agent/look", params))

    elif args.command == "jump":
        ensure_started(base, token)
        show(call_json(base, token, "/api/agent/jump"))

    elif args.command == "goto":
        x, z = args.at.split(",")
        show(call_json(base, token, "/api/agent/goto",
                       {"x": float(x), "z": float(z), "near": args.near}))

    elif args.command == "step":
        show(call_json(base, token, "/api/agent/step",
                       {"count": args.count, "dt": args.dt, "near": args.near}))

    elif args.command == "camera":
        show(call_json(base, token, "/api/agent/camera", {"mode": args.mode}))

    elif args.command == "screenshot":
        ensure_started(base, token)
        if args.wait > 0:
            time.sleep(args.wait)
        data = call(base, token, "/frame.jpg")
        with open(args.out, "wb") as handle:
            handle.write(data)
        print("saved %s (%d bytes)" % (args.out, len(data)))

    return 0


if __name__ == "__main__":
    sys.exit(main())
