#!/usr/bin/env python3
"""
vodka_mcp_server.py — Zero-dependency MCP (Model Context Protocol) stdio server
for controlling VODKA (GTA VI) + VodkaMCPBridge.asi.

Exposes low-token tools:
  vodka_lock_status, vodka_lock_acquire, vodka_lock_release,
  vodka_start, vodka_stop, vodka_status, vodka_peds, vodka_reload, vodka_deploy_mod,
  vodka_cam_frame, vodka_cam_set, vodka_cam_focus, vodka_cam_release,
  vodka_probe_point, vodka_scan_area, vodka_find_spot,
  vodka_set_time, vodka_set_weather,
  vodka_tp, vodka_bring_npc, vodka_spawn, vodka_key, vodka_click,
  vodka_screenshot, vodka_logs, vodka_run_scenario
"""

from __future__ import annotations

import base64
import json
import os
from pathlib import Path
import sys
from typing import Any

import game_ctl

SERVER_NAME = "vodka-mcp"
SERVER_VERSION = "1.4.0"
MCP_LOCK_OWNER = f"mcp-{os.getpid()}"
game_ctl.set_lock_context(owner=MCP_LOCK_OWNER, wait_lock_s=0.0, reason="vodka-mcp")

TOOLS: list[dict[str, Any]] = [
    {
        "name": "vodka_lock_status",
        "description": "Check whether another QA agent/session currently holds the global VODKA exclusive session lock.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "vodka_lock_acquire",
        "description": "Acquire (or wait in queue for) the global VODKA exclusive session lock so no other chat/agent can collide with this test.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "owner": {"type": "string", "description": "Optional owner ID (defaults to this MCP server instance)"},
                "wait_s": {"type": "number", "default": 300.0},
                "ttl_s": {"type": "number", "default": 180.0},
                "reason": {"type": "string", "default": ""},
                "force": {"type": "boolean", "default": False},
            },
        },
    },
    {
        "name": "vodka_lock_release",
        "description": "Release the global VODKA exclusive session lock.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "owner": {"type": "string"},
                "force": {"type": "boolean", "default": False},
            },
        },
    },
    {
        "name": "vodka_start",
        "description": (
            "Launch vodka.exe with the user's launcher-config.json settings, wait for the game window, "
            "automatically press Enter on the title/character-select screen, and wait until the player "
            "is loaded in-world (verified via VodkaMCPBridge.asi)."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "timeout_s": {"type": "integer", "default": 180},
                "auto_enter": {"type": "boolean", "default": True},
                "wait_ingame": {"type": "boolean", "default": True},
            },
        },
    },
    {
        "name": "vodka_stop",
        "description": "Gracefully close vodka.exe (fallback force-kill) and wait for .asi file locks to release.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "vodka_status",
        "description": (
            "Instant zero-screenshot game state via VodkaMCPBridge.asi: ingame flag, player coords/heading/model, "
            "camera pos/rot/fov, nearby adult NPCs with distances and gender, uptime."
        ),
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "vodka_peds",
        "description": (
            "List the player and up to 16 nearby human NPCs with unique 128-bit IDs ('0xA:0xB'), "
            "distances, headings, models, gender, and live 3D head/pelvis world coordinates."
        ),
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "vodka_cam_frame",
        "description": (
            "Aim a drift-free scripted MCP camera directly at 1 or 2 specified characters (or exact body parts/bones) "
            "with continuous native DoF autofocus locked onto them. Immune to desktop mouse/keyboard input. "
            "Ped selectors: 'player'/'p0', 'nearest'/'partner'/'p1', 'nearest_female'/'female', 'nearest_male'/'male', "
            "'nearby:<idx>', or exact 128-bit ID '0xA:0xB' from vodka_peds/vodka_status. "
            "Parts: 'auto'/'body', 'head'/'face', 'neck', 'chest', 'belly', 'pelvis'/'groin'/'vulva', 'thighs', 'knees', 'floor'/'ground', or any GTA bone name. "
            "When 2 peds are given, azimuth=0 frames them cleanly side-by-side (ped1 left, ped2 right), +90 looks from behind ped2 toward ped1, -90 from behind ped1 toward ped2. "
            "When 1 ped is given, azimuth=0 looks straight at their front, 180 straight at their back. "
            "Set dist=0 for automatic framing fit, or explicit meters (e.g. 0.55 for tight macro). "
            "focus='sharp' eliminates close-up foreground blur; 'bokeh' keeps both peds sharp while blurring background; 'manual' uses explicit focus_dist."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "ped1": {"type": "string", "default": "player"},
                "ped2": {"type": "string", "description": "Optional 2nd character selector (e.g. 'nearest_female' or '0xA:0xB')"},
                "part": {"type": "string", "default": "auto"},
                "part2": {"type": "string", "description": "Optional separate body part for ped2 (defaults to part)"},
                "bias": {"type": "number", "default": 0.5, "description": "Target blend 0.0=ped1 .. 0.5=midpoint .. 1.0=ped2"},
                "dist": {"type": "number", "default": 0.0, "description": "Distance in meters (0 = auto-fit both characters)"},
                "azimuth": {"type": "number", "default": 0.0, "description": "Horizontal angle in degrees relative to pair/ped (or world if world_az=true)"},
                "elev": {"type": "number", "default": 12.0, "description": "Camera elevation in degrees (-89..+89)"},
                "fov": {"type": "number", "default": 40.0, "description": "Vertical FOV in degrees (10..110)"},
                "roll": {"type": "number", "default": 0.0},
                "world_az": {"type": "boolean", "default": False},
                "off_x": {"type": "number", "default": 0.0},
                "off_y": {"type": "number", "default": 0.0},
                "off_z": {"type": "number", "default": 0.0},
                "track": {"type": "string", "enum": ["static", "aim", "full"], "default": "aim"},
                "focus": {"type": "string", "enum": ["auto", "sharp", "bokeh", "manual"], "default": "auto"},
                "focus_dist": {"type": "number", "default": 0.0},
                "dof": {"type": "number", "description": "DoF blur strength 0..1 (0=tack-sharp deep focus, 0.65=bokeh)"},
                "near_clip": {"type": "number", "default": 0.04},
                "avoid_wall": {"type": "boolean", "default": True, "description": "Raycast target->cam to prevent camera clipping inside walls/vehicles"},
            },
        },
    },
    {
        "name": "vodka_cam_set",
        "description": "Place the drift-free MCP camera at exact world (x,y,z) looking at (tx,ty,tz) or (yaw,pitch) with native DoF control.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "z": {"type": "number"},
                "tx": {"type": "number"},
                "ty": {"type": "number"},
                "tz": {"type": "number"},
                "yaw": {"type": "number", "default": 0.0},
                "pitch": {"type": "number", "default": 0.0},
                "roll": {"type": "number", "default": 0.0},
                "fov": {"type": "number", "default": 40.0},
                "focus": {"type": "string", "enum": ["auto", "sharp", "bokeh", "manual"], "default": "auto"},
                "focus_dist": {"type": "number", "default": 0.0},
                "dof": {"type": "number"},
                "near_clip": {"type": "number", "default": 0.04},
            },
            "required": ["x", "y", "z"],
        },
    },
    {
        "name": "vodka_cam_focus",
        "description": "Update live native DoF autofocus target (1 or 2 peds), manual focus distance, or bokeh strength on the active MCP camera.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "mode": {"type": "string", "enum": ["auto", "sharp", "bokeh", "manual"], "default": "auto"},
                "ped1": {"type": "string"},
                "ped2": {"type": "string"},
                "part": {"type": "string"},
                "part2": {"type": "string"},
                "focus_dist": {"type": "number"},
                "dof": {"type": "number"},
            },
        },
    },
    {
        "name": "vodka_cam_release",
        "description": "Destroy the active MCP camera and cleanly restore normal game/mod camera control.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "vodka_probe_point",
        "description": (
            "Inspect terrain elevation (ground Z, normal, slope_deg, roughness_cm curb/ledge check), "
            "8-direction obstacle & vehicle clearance radar, open-sky ceiling height, physical sun-raycast "
            "direct sunlight vs shadow, estimated light_level/light_tag, and optimal sun_face_heading at (x,y) "
            "(defaults to player position) with zero screenshots."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "z": {"type": "number"},
                "radius": {"type": "number", "default": 4.5},
            },
        },
    },
    {
        "name": "vodka_scan_area",
        "description": (
            "Scan a grid around the player (or x,y) in <40ms with zero screenshots: returns environment clock/sun vector, "
            "terrain elevation & flatness stats, detected nearby vehicles with coordinates, top-5 ranked flat/clear/sunlit "
            "spots, and a north-up ASCII map (*=best @=center S=flat+sun .=flat+shade V=vehicle #=obstacle ^=slope/curb R=roof)."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "radius": {"type": "number", "default": 15.0},
                "step": {"type": "number", "default": 3.0},
                "min_clear": {"type": "number", "default": 2.2},
                "prefer_sun": {"type": "boolean", "default": True},
            },
        },
    },
    {
        "name": "vodka_find_spot",
        "description": (
            "Automatically find the highest-scoring flat, vehicle-free, obstacle-free, sunlit open area nearby "
            "and teleport the player directly there (optionally rotated to face the sun for clean front lighting)."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "radius": {"type": "number", "default": 18.0},
                "step": {"type": "number", "default": 2.5},
                "min_clear": {"type": "number", "default": 2.2},
                "prefer_sun": {"type": "boolean", "default": True},
                "tp": {"type": "boolean", "default": True},
                "face_sun": {"type": "boolean", "default": True},
            },
        },
    },
    {
        "name": "vodka_reload",
        "description": "Hot-reload all ViceHook .asi plugins (via requestPluginReload / Insert) and wait for bridge.",
        "inputSchema": {
            "type": "object",
            "properties": {"wait_s": {"type": "number", "default": 12.0}},
        },
    },
    {
        "name": "vodka_deploy_mod",
        "description": "Deploy an .asi file into %LOCALAPPDATA%\\VODKA\\mods\\ via hot-reload or full restart.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "asi_path": {"type": "string", "description": "Absolute path to compiled .asi file"},
                "mode": {"type": "string", "enum": ["hot", "restart"], "default": "hot"},
                "start_after": {"type": "boolean", "default": True},
            },
            "required": ["asi_path"],
        },
    },
    {
        "name": "vodka_tp",
        "description": "Teleport the player to absolute (x, y, z, optional heading) or relative (dx, dy, dz) coordinates.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "z": {"type": "number"},
                "heading": {"type": "number"},
                "relative": {"type": "boolean", "default": False},
            },
            "required": ["x", "y", "z"],
        },
    },
    {
        "name": "vodka_set_time",
        "description": "Set GTA VI in-game clock (hour 0-23, minute 0-59, second 0-59) and optionally lock it via safe periodic refresh (no PAUSE_CLOCK crash).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "hour": {"type": "integer"},
                "minute": {"type": "integer", "default": 0},
                "second": {"type": "integer", "default": 0},
                "lock": {"type": "boolean", "default": False},
            },
            "required": ["hour"],
        },
    },
    {
        "name": "vodka_set_weather",
        "description": "Set GTA VI weather immediately (e.g. EXTRASUNNY, CLEAR, CLOUDS, OVERCAST, RAIN, THUNDER, FOGGY, or 0xHASH).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "weather": {"type": "string", "default": "EXTRASUNNY"},
            },
            "required": ["weather"],
        },
    },
    {
        "name": "vodka_bring_npc",
        "description": "Find nearest living human NPC within radius and teleport them in front of the player.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "radius": {"type": "number", "default": 45.0},
                "dist": {"type": "number", "default": 1.5},
            },
        },
    },
    {
        "name": "vodka_spawn",
        "description": "Spawn a ped or vehicle in front of the player by model name or 64-bit hex model key.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "kind": {"type": "string", "enum": ["ped", "vehicle"], "default": "ped"},
                "model": {"type": "string"},
                "dist": {"type": "number", "default": 1.8},
            },
            "required": ["model"],
        },
    },
    {
        "name": "vodka_key",
        "description": (
            "Send key press(es) to vodka.exe with ZERO focus steal by default "
            "(dispatched in-process via VodkaMCPBridge.asi ViceHook KeyboardHandler pipe, "
            "falling back to background PostMessage; set focus=true only if raw foreground SendInput is explicitly required)."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "key": {"type": "string"},
                "hold_ms": {"type": "integer", "default": 60},
                "repeat": {"type": "integer", "default": 1},
                "gap_ms": {"type": "integer", "default": 80},
                "focus": {"type": "boolean", "default": False},
            },
            "required": ["key"],
        },
    },
    {
        "name": "vodka_click",
        "description": "Click inside the vodka.exe window at pixel (or normalized 0..1) coordinates.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "button": {"type": "string", "enum": ["left", "right"], "default": "left"},
                "normalized": {"type": "boolean", "default": False},
            },
            "required": ["x", "y"],
        },
    },
    {
        "name": "vodka_screenshot",
        "description": (
            "Capture a compressed screenshot of the vodka.exe window without stealing focus "
            "(Parsec VDD / WGC / PrintWindow + optional ViceHookOverlay compositing). "
            "Set inline_image=true to also return the image directly in the tool response."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "name": {"type": "string"},
                "max_width": {"type": "integer", "default": 1280},
                "quality": {"type": "integer", "default": 85},
                "focus": {"type": "boolean", "default": False},
                "overlay": {"type": "boolean", "default": True, "description": "Composite ViceHookOverlay 2D UI/toasts (set false for clean 3D-only captures)."},
                "inline_image": {"type": "boolean", "default": False},
            },
        },
    },
    {
        "name": "vodka_logs",
        "description": "Read the last N lines of ViceHook.log, vodka_last.log, or launcher.log (optional grep filter).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "which": {"type": "string", "enum": ["vicehook", "vodka", "launcher"], "default": "vicehook"},
                "lines": {"type": "integer", "default": 40},
                "grep": {"type": "string", "default": ""},
            },
        },
    },
    {
        "name": "vodka_run_scenario",
        "description": (
            "Run a batch list of steps in one call (actions: start, stop, status, peds, cam_frame, cam_set, cam_sweep, "
            "cam_focus, cam_release, probe_point, scan_area, find_spot, set_time, set_weather, tp, tp_rel, bring_npc, "
            "spawn_ped, spawn_veh, notify, invincible, freeze, key, key_hold, click, mouse_hold, sleep, shot, "
            "record_clip, measure_fps, logs, reload). Saves tokens by executing multi-step tests without round-trips."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "steps": {
                    "type": "array",
                    "items": {"type": "object"},
                }
            },
            "required": ["steps"],
        },
    },
]


_READ_ONLY_TOOLS = {
    "vodka_status", "vodka_peds", "vodka_logs", "vodka_probe_point", "vodka_scan_area",
    "vodka_lock_status", "vodka_lock_acquire", "vodka_lock_release",
}


def call_tool(name: str, args: dict[str, Any]) -> tuple[list[dict[str, Any]], bool]:
    args = args or {}
    if name not in _READ_ONLY_TOOLS and name not in {"vodka_start", "vodka_stop", "vodka_deploy_mod", "vodka_run_scenario"}:
        err, _, _ = game_ctl.ensure_lock_access(auto_acquire=False)
        if err:
            return [{"type": "text", "text": json.dumps(err, ensure_ascii=False)}], True
    if name == "vodka_start":
        res = game_ctl.start_game(
            timeout_s=int(args.get("timeout_s", 180)),
            auto_enter=bool(args.get("auto_enter", True)),
            wait_ingame=bool(args.get("wait_ingame", True)),
        )
    elif name == "vodka_stop":
        res = game_ctl.stop_game()
    elif name == "vodka_status":
        res = game_ctl.pipe_command("STATUS")
    elif name == "vodka_peds":
        res = game_ctl.list_peds()
    elif name == "vodka_cam_frame":
        res = game_ctl.cam_frame(
            ped1=str(args.get("ped1", "player")),
            ped2=args.get("ped2"),
            part=str(args.get("part", "auto")),
            part2=args.get("part2"),
            bias=float(args.get("bias", 0.5)),
            dist=float(args.get("dist", 0.0)),
            azimuth=float(args.get("azimuth", 0.0)),
            elev=float(args.get("elev", 12.0)),
            fov=float(args.get("fov", 40.0)),
            roll=float(args.get("roll", 0.0)),
            world_az=bool(args.get("world_az", False)),
            off_x=float(args.get("off_x", 0.0)),
            off_y=float(args.get("off_y", 0.0)),
            off_z=float(args.get("off_z", 0.0)),
            track=str(args.get("track", "aim")),
            focus=str(args.get("focus", "auto")),
            focus_dist=float(args.get("focus_dist", 0.0)),
            dof=args.get("dof"),
            near_clip=float(args.get("near_clip", 0.04)),
        )
    elif name == "vodka_cam_set":
        res = game_ctl.cam_set(
            x=float(args["x"]),
            y=float(args["y"]),
            z=float(args["z"]),
            tx=args.get("tx"),
            ty=args.get("ty"),
            tz=args.get("tz"),
            yaw=float(args.get("yaw", 0.0)),
            pitch=float(args.get("pitch", 0.0)),
            roll=float(args.get("roll", 0.0)),
            fov=float(args.get("fov", 40.0)),
            focus=str(args.get("focus", "auto")),
            focus_dist=float(args.get("focus_dist", 0.0)),
            dof=args.get("dof"),
            near_clip=float(args.get("near_clip", 0.04)),
        )
    elif name == "vodka_cam_focus":
        res = game_ctl.cam_focus(
            mode=str(args.get("mode", "auto")),
            ped1=args.get("ped1"),
            ped2=args.get("ped2"),
            part=args.get("part"),
            part2=args.get("part2"),
            focus_dist=args.get("focus_dist"),
            dof=args.get("dof"),
        )
    elif name == "vodka_cam_release":
        res = game_ctl.cam_release()
    elif name == "vodka_probe_point":
        res = game_ctl.probe_point(
            x=args.get("x"), y=args.get("y"), z=args.get("z"),
            radius=float(args.get("radius", 4.5)),
        )
    elif name == "vodka_scan_area":
        res = game_ctl.scan_area(
            x=args.get("x"), y=args.get("y"),
            radius=float(args.get("radius", 15.0)),
            step=float(args.get("step", 3.0)),
            min_clear=float(args.get("min_clear", 2.2)),
            prefer_sun=bool(args.get("prefer_sun", True)),
        )
    elif name == "vodka_find_spot":
        res = game_ctl.find_spot(
            radius=float(args.get("radius", 18.0)),
            step=float(args.get("step", 2.5)),
            min_clear=float(args.get("min_clear", 2.2)),
            prefer_sun=bool(args.get("prefer_sun", True)),
            tp=bool(args.get("tp", True)),
            face_sun=bool(args.get("face_sun", True)),
            x=args.get("x"), y=args.get("y"),
        )
    elif name == "vodka_reload":
        res = game_ctl.reload_plugins(wait_s=float(args.get("wait_s", 12.0)))
    elif name == "vodka_deploy_mod":
        res = game_ctl.deploy_mod(
            str(args["asi_path"]),
            mode=str(args.get("mode", "hot")),
            start_after=bool(args.get("start_after", True)),
        )
    elif name == "vodka_tp":
        if args.get("relative"):
            res = game_ctl.pipe_command(f"TP_REL {args['x']} {args['y']} {args['z']}")
        else:
            hdg = f" {args['heading']}" if args.get("heading") is not None else ""
            res = game_ctl.pipe_command(f"TP {args['x']} {args['y']} {args['z']}{hdg}")
    elif name == "vodka_set_time":
        res = game_ctl.set_time(
            int(args["hour"]),
            int(args.get("minute", 0)),
            int(args.get("second", 0)),
            lock=bool(args.get("lock", False)),
        )
    elif name == "vodka_set_weather":
        res = game_ctl.set_weather(str(args.get("weather", "EXTRASUNNY")))
    elif name == "vodka_bring_npc":
        res = game_ctl.pipe_command(f"BRING_NPC {args.get('radius', 45.0)} {args.get('dist', 1.5)}")
    elif name == "vodka_spawn":
        verb = "SPAWN_VEH" if args.get("kind") == "vehicle" else "SPAWN_PED"
        res = game_ctl.pipe_command(f"{verb} {args['model']} {args.get('dist', 1.8)}")
    elif name == "vodka_key":
        res = game_ctl.send_key(
            str(args["key"]),
            hold_ms=int(args.get("hold_ms", 60)),
            repeat=int(args.get("repeat", 1)),
            gap_ms=int(args.get("gap_ms", 80)),
            focus=bool(args.get("focus", False)),
        )
    elif name == "vodka_click":
        res = game_ctl.send_click(
            float(args["x"]),
            float(args["y"]),
            button=str(args.get("button", "left")),
            normalized=bool(args.get("normalized", False)),
        )
    elif name == "vodka_screenshot":
        res = game_ctl.take_screenshot(
            name=args.get("name"),
            max_width=int(args.get("max_width", 1280)),
            quality=int(args.get("quality", 85)),
            focus=bool(args.get("focus", False)),
            overlay=bool(args.get("overlay", True)),
        )
        content: list[dict[str, Any]] = [{"type": "text", "text": json.dumps(res, ensure_ascii=False)}]
        if res.get("ok") and args.get("inline_image"):
            p = Path(res["path"])
            mime = "image/png" if p.suffix.lower() == ".png" else "image/jpeg"
            b64 = base64.b64encode(p.read_bytes()).decode("ascii")
            content.append({"type": "image", "data": b64, "mimeType": mime})
        return content, not bool(res.get("ok"))
    elif name == "vodka_logs":
        res = game_ctl.read_logs(
            which=str(args.get("which", "vicehook")),
            lines=int(args.get("lines", 40)),
            grep=str(args.get("grep", "")),
        )
    elif name == "vodka_lock_status":
        res = game_ctl.lock_status()
    elif name == "vodka_lock_acquire":
        res = game_ctl.lock_acquire(
            owner=str(args.get("owner") or MCP_LOCK_OWNER),
            reason=str(args.get("reason", "")),
            ttl_s=float(args.get("ttl_s", game_ctl.DEFAULT_LOCK_TTL_S)),
            wait_s=float(args.get("wait_s", 300.0)),
            pid_bound=False,
            force=bool(args.get("force", False)),
        )
    elif name == "vodka_lock_release":
        res = game_ctl.lock_release(
            owner=args.get("owner") or MCP_LOCK_OWNER,
            force=bool(args.get("force", False)),
        )
    elif name == "vodka_run_scenario":
        res = game_ctl.run_scenario(list(args.get("steps", [])))
    else:
        res = {"ok": False, "error": f"unknown tool: {name}"}

    return [{"type": "text", "text": json.dumps(res, ensure_ascii=False)}], not bool(res.get("ok"))


def send_msg(msg: dict[str, Any]) -> None:
    sys.stdout.write(json.dumps(msg, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def main() -> None:
    for raw in sys.stdin:
        line = raw.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except Exception:
            continue

        req_id = req.get("id")
        method = req.get("method", "")
        params = req.get("params") or {}

        if method == "initialize":
            send_msg(
                {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "protocolVersion": params.get("protocolVersion", "2024-11-05"),
                        "capabilities": {"tools": {}},
                        "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
                    },
                }
            )
        elif method == "notifications/initialized":
            continue
        elif method == "ping":
            if req_id is not None:
                send_msg({"jsonrpc": "2.0", "id": req_id, "result": {}})
        elif method == "tools/list":
            send_msg({"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}})
        elif method == "tools/call":
            try:
                content, is_err = call_tool(params.get("name", ""), params.get("arguments") or {})
                send_msg(
                    {
                        "jsonrpc": "2.0",
                        "id": req_id,
                        "result": {"content": content, "isError": is_err},
                    }
                )
            except Exception as exc:
                send_msg(
                    {
                        "jsonrpc": "2.0",
                        "id": req_id,
                        "result": {
                            "content": [{"type": "text", "text": json.dumps({"ok": False, "error": str(exc)})}],
                            "isError": True,
                        },
                    }
                )
        elif req_id is not None:
            send_msg(
                {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "error": {"code": -32601, "message": f"Method not found: {method}"},
                }
            )


if __name__ == "__main__":
    main()
