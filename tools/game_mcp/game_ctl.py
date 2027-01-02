#!/usr/bin/env python3
"""
game_ctl.py — Standalone GTA VI automation CLI & Python library.

Controls the full game lifecycle (launch configured host, pass title/select screen,
wait until in-world, hot-reload or full restart, clean shutdown) AND in-game
automation via GameMCPBridge.asi Named Pipe + Win32 SendInput + screenshots.
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
from contextlib import contextmanager
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import threading
import time
from typing import Any

import psutil
from PIL import Image, ImageGrab
import win32con
import win32gui
import win32process
import win32ui

PIPE_NAME = r"\\.\pipe\GameMCPBridge"
SCRIPT_DIR = Path(__file__).resolve().parent
LOGS_DIR = SCRIPT_DIR / "logs"
SHOTS_DIR = SCRIPT_DIR / "shots"
VDD_STATE_PATH = SCRIPT_DIR / "vdd_state.json"


def _load_local_dotenv() -> None:
    env_file = SCRIPT_DIR / ".env"
    if not env_file.is_file():
        return
    try:
        for raw in env_file.read_text(encoding="utf-8-sig").splitlines():
            line = raw.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            k, v = line.split("=", 1)
            k = k.strip()
            v = v.strip().strip('"').strip("'")
            if k:
                os.environ.setdefault(k, v)
    except Exception:
        pass


_load_local_dotenv()

LOCALAPPDATA = Path(os.environ.get("LOCALAPPDATA") or (Path.home() / "AppData" / "Local"))
APPDATA = Path(os.environ.get("APPDATA") or (Path.home() / "AppData" / "Roaming"))
_ENV_RUNNER_EXE = os.environ.get("GTA6_RUNNER_EXE", "").strip()
RUNNER_EXE_PATH: Path | None = Path(_ENV_RUNNER_EXE) if _ENV_RUNNER_EXE else None
RUNNER_PROC_NAME: str = (
    os.environ.get("GTA6_RUNNER_PROC", "").strip()
    or (RUNNER_EXE_PATH.name if RUNNER_EXE_PATH else "")
).lower()
GAME_MODS_DIR = Path(
    os.environ.get("GTA6_MODS_DIR")
    or ((RUNNER_EXE_PATH.parent / "mods") if RUNNER_EXE_PATH else (SCRIPT_DIR / "mods"))
)
_ENV_LAUNCHER_CFG = os.environ.get("GTA6_LAUNCHER_CFG", "").strip()
LAUNCHER_CFG_PATH: Path | None = Path(_ENV_LAUNCHER_CFG) if _ENV_LAUNCHER_CFG else None
_ENV_LAUNCHER_LOG = os.environ.get("GTA6_LAUNCHER_LOG", "").strip()
LAUNCHER_LOG_PATH: Path | None = Path(_ENV_LAUNCHER_LOG) if _ENV_LAUNCHER_LOG else None
LOCK_FILE_PATH = LOGS_DIR / "game_mcp_session.lock"
LOCK_MUTEX_NAME = "Local\\GameMcpSessionLockMutex"
DEFAULT_LOCK_TTL_S = 180.0

_ACTIVE_OWNER: str | None = None
_ACTIVE_WAIT_LOCK_S: float = 0.0
_ACTIVE_LOCK_REASON: str = ""
_IN_SCENARIO_DEPTH: int = 0


# =============================================================================
#  Win32 SendInput (hardware scancodes for DirectInput / SDL3 / ViceHook)
# =============================================================================

user32 = ctypes.windll.user32
kernel32 = ctypes.windll.kernel32

INPUT_MOUSE = 0
INPUT_KEYBOARD = 1
KEYEVENTF_EXTENDEDKEY = 0x0001
KEYEVENTF_KEYUP = 0x0002
KEYEVENTF_SCANCODE = 0x0008
MOUSEEVENTF_MOVE = 0x0001
MOUSEEVENTF_LEFTDOWN = 0x0002
MOUSEEVENTF_LEFTUP = 0x0004
MOUSEEVENTF_RIGHTDOWN = 0x0008
MOUSEEVENTF_RIGHTUP = 0x0010
MOUSEEVENTF_ABSOLUTE = 0x8000

ULONG_PTR = ctypes.c_uint64 if ctypes.sizeof(ctypes.c_void_p) == 8 else ctypes.c_uint32


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [
        ("dx", wintypes.LONG),
        ("dy", wintypes.LONG),
        ("mouseData", wintypes.DWORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ULONG_PTR),
    ]


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [
        ("wVk", wintypes.WORD),
        ("wScan", wintypes.WORD),
        ("dwFlags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ULONG_PTR),
    ]


class HARDWAREINPUT(ctypes.Structure):
    _fields_ = [
        ("uMsg", wintypes.DWORD),
        ("wParamL", wintypes.WORD),
        ("wParamH", wintypes.WORD),
    ]


class _INPUT_UNION(ctypes.Union):
    _fields_ = [
        ("mi", MOUSEINPUT),
        ("ki", KEYBDINPUT),
        ("hi", HARDWAREINPUT),
    ]


class INPUT(ctypes.Structure):
    _anonymous_ = ("_u",)
    _fields_ = [
        ("type", wintypes.DWORD),
        ("_u", _INPUT_UNION),
    ]


VK_MAP: dict[str, tuple[int, bool]] = {
    "enter": (0x0D, False),
    "return": (0x0D, False),
    "esc": (0x1B, False),
    "escape": (0x1B, False),
    "space": (0x20, False),
    "tab": (0x09, False),
    "backspace": (0x08, False),
    "shift": (0x10, False),
    "lshift": (0xA0, False),
    "rshift": (0xA1, True),
    "ctrl": (0x11, False),
    "lctrl": (0xA2, False),
    "rctrl": (0xA3, True),
    "alt": (0x12, False),
    "lalt": (0xA4, False),
    "ralt": (0xA5, True),
    "insert": (0x2D, True),
    "ins": (0x2D, True),
    "delete": (0x2E, True),
    "del": (0x2E, True),
    "home": (0x24, True),
    "end": (0x23, True),
    "pageup": (0x21, True),
    "pgup": (0x21, True),
    "pagedown": (0x22, True),
    "pgdn": (0x22, True),
    "up": (0x26, True),
    "down": (0x28, True),
    "left": (0x25, True),
    "right": (0x27, True),
    ";": (0xBA, False),
    "semicolon": (0xBA, False),
    "oem_1": (0xBA, False),
    "'": (0xDE, False),
    "quote": (0xDE, False),
    "oem_7": (0xDE, False),
    ",": (0xBC, False),
    "comma": (0xBC, False),
    ".": (0xBE, False),
    "period": (0xBE, False),
    "/": (0xBF, False),
    "slash": (0xBF, False),
    "-": (0xBD, False),
    "minus": (0xBD, False),
    "=": (0xBB, False),
    "plus": (0xBB, False),
    "[": (0xDB, False),
    "]": (0xDD, False),
    "\\": (0xDC, False),
    "`": (0xC0, False),
    "tilde": (0xC0, False),
}
for _i in range(1, 13):
    VK_MAP[f"f{_i}"] = (0x6F + _i, False)
for _c in "abcdefghijklmnopqrstuvwxyz":
    VK_MAP[_c] = (ord(_c.upper()), False)
for _d in "0123456789":
    VK_MAP[_d] = (ord(_d), False)


def _resolve_vk(name: str) -> tuple[int, bool]:
    k = name.strip().lower()
    if k in VK_MAP:
        return VK_MAP[k]
    if k.startswith("0x"):
        return (int(k, 16), False)
    if k.startswith("vk_"):
        short = k[3:]
        if short in VK_MAP:
            return VK_MAP[short]
    raise ValueError(f"Unknown key name: {name}")


def _send_key_event(vk: int, extended: bool, key_up: bool) -> None:
    scan = user32.MapVirtualKeyW(vk, 0)  # MAPVK_VK_TO_VSC
    flags = KEYEVENTF_SCANCODE
    if extended:
        flags |= KEYEVENTF_EXTENDEDKEY
    if key_up:
        flags |= KEYEVENTF_KEYUP
    inp = INPUT(
        type=INPUT_KEYBOARD,
        ki=KEYBDINPUT(wVk=vk, wScan=scan, dwFlags=flags, time=0, dwExtraInfo=0),
    )
    user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT))


def _post_key_to_hwnd(hwnd: int, vk: int, extended: bool, hold_ms: int) -> None:
    scan = user32.MapVirtualKeyW(vk, 0) & 0xFF
    lparam_down = 1 | (scan << 16) | ((1 << 24) if extended else 0)
    lparam_up = 1 | (scan << 16) | ((1 << 24) if extended else 0) | (1 << 30) | (1 << 31)
    win32gui.PostMessage(hwnd, win32con.WM_KEYDOWN, vk, lparam_down)
    time.sleep(max(0.01, hold_ms / 1000.0))
    win32gui.PostMessage(hwnd, win32con.WM_KEYUP, vk, lparam_up)


def push_window_to_bottom(hwnd: int) -> None:
    """Drop the game process behind all other windows without activating it."""
    try:
        win32gui.SetWindowPos(
            hwnd,
            win32con.HWND_BOTTOM,
            0, 0, 0, 0,
            win32con.SWP_NOMOVE | win32con.SWP_NOSIZE | win32con.SWP_NOACTIVATE,
        )
    except Exception:
        pass


_HELD_FOCUS_DEPTH = 0


def _with_brief_focus(hwnd: int, fn: Any) -> Any:
    """Temporarily focus the game process for a RawInput op, then immediately release cursor clip and restore user's window + cursor.
    Reentrant when nested inside an active mouse_hold() so inner key/shot steps keep the held button intact."""
    global _HELD_FOCUS_DEPTH
    if _HELD_FOCUS_DEPTH > 0:
        return fn()
    prev = win32gui.GetForegroundWindow()
    try:
        orig_cursor = win32gui.GetCursorPos()
    except Exception:
        orig_cursor = None
    need_restore = bool(prev and prev != hwnd and win32gui.IsWindow(prev))
    focus_game_window(hwnd)
    _HELD_FOCUS_DEPTH += 1
    try:
        return fn()
    finally:
        _HELD_FOCUS_DEPTH = max(0, _HELD_FOCUS_DEPTH - 1)
        try:
            user32.ClipCursor(None)
        except Exception:
            pass
        if not is_window_on_virtual_display(hwnd):
            push_window_to_bottom(hwnd)
        if need_restore:
            try:
                fg_tid = win32process.GetWindowThreadProcessId(hwnd)[0]
                cur_tid = kernel32.GetCurrentThreadId()
                attached = bool(fg_tid and fg_tid != cur_tid and user32.AttachThreadInput(fg_tid, cur_tid, True))
                try:
                    win32gui.BringWindowToTop(prev)
                    win32gui.SetForegroundWindow(prev)
                finally:
                    if attached:
                        user32.AttachThreadInput(fg_tid, cur_tid, False)
            except Exception:
                pass
        try:
            user32.ClipCursor(None)
            if orig_cursor is not None:
                cur_x, cur_y = win32gui.GetCursorPos()
                vdd = get_vdd_state()
                jumped_to_vdd = False
                if vdd and vdd.get("bounds"):
                    vx, vy, vw, vh = vdd["bounds"]
                    jumped_to_vdd = (vx <= cur_x < vx + vw) and (vy <= cur_y < vy + vh)
                # Snap cursor back if the game pulled it onto the virtual display or clamped it to the edge (>180px jump)
                if jumped_to_vdd or abs(cur_x - orig_cursor[0]) > 180 or abs(cur_y - orig_cursor[1]) > 180:
                    user32.SetCursorPos(orig_cursor[0], orig_cursor[1])
        except Exception:
            pass


def send_key(combo: str, hold_ms: int = 60, repeat: int = 1, gap_ms: int = 80, focus: bool = False, restore_focus: bool = True) -> dict[str, Any]:
    parts = [p.strip() for p in combo.split("+") if p.strip()]
    resolved = [_resolve_vk(p) for p in parts]
    hwnd = find_game_window()
    if not hwnd:
        return {"ok": False, "error": "game window not found"}

    if not focus:
        # 1. Preferred: zero-focus in-process ViceHook KeyboardHandler dispatch via Named Pipe
        alt_vks = {0x12, 0xA4, 0xA5}
        non_alt = [(vk, ext) for vk, ext in resolved if vk not in alt_vks]
        with_alt = any(vk in alt_vks for vk, _ in resolved)
        if len(non_alt) == 1:
            vk, ext = non_alt[0]
            pipe_timeout = max(4000, repeat * (hold_ms + gap_ms) + 2500)
            pipe_res = pipe_command(
                f"KEY {vk} {hold_ms} {repeat} {gap_ms} {1 if ext else 0} {1 if with_alt else 0}",
                timeout_ms=pipe_timeout,
            )
            if pipe_res.get("ok"):
                return {
                    "ok": True,
                    "key": combo,
                    "hold_ms": hold_ms,
                    "repeat": repeat,
                    "mode": pipe_res.get("mode", "bridge_vh_dispatch"),
                    "handlers": pipe_res.get("handlers", 0),
                }

        # 2. Fallback (e.g. title/account screen before script fiber starts): zero-focus PostMessage
        for r in range(max(1, repeat)):
            if len(resolved) == 1:
                vk, ext = resolved[0]
                _post_key_to_hwnd(hwnd, vk, ext, hold_ms)
            else:
                for vk, ext in resolved:
                    scan = user32.MapVirtualKeyW(vk, 0) & 0xFF
                    lp = 1 | (scan << 16) | ((1 << 24) if ext else 0)
                    win32gui.PostMessage(hwnd, win32con.WM_KEYDOWN, vk, lp)
                time.sleep(max(0.01, hold_ms / 1000.0))
                for vk, ext in reversed(resolved):
                    scan = user32.MapVirtualKeyW(vk, 0) & 0xFF
                    lp = 1 | (scan << 16) | ((1 << 24) if ext else 0) | (1 << 30) | (1 << 31)
                    win32gui.PostMessage(hwnd, win32con.WM_KEYUP, vk, lp)
            if r + 1 < repeat:
                time.sleep(max(0.01, gap_ms / 1000.0))
        return {"ok": True, "key": combo, "hold_ms": hold_ms, "repeat": repeat, "mode": "background_postmessage"}

    def _do_send() -> None:
        for r in range(max(1, repeat)):
            for vk, ext in resolved:
                _send_key_event(vk, ext, False)
            time.sleep(max(0.01, hold_ms / 1000.0))
            for vk, ext in reversed(resolved):
                _send_key_event(vk, ext, True)
            if r + 1 < repeat:
                time.sleep(max(0.01, gap_ms / 1000.0))

    if restore_focus:
        _with_brief_focus(hwnd, _do_send)
        mode = "brief_focus_sendinput"
    else:
        focus_game_window(hwnd)
        _do_send()
        mode = "foreground_sendinput"
    return {"ok": True, "key": combo, "hold_ms": hold_ms, "repeat": repeat, "mode": mode}


def hold_key_async(key: str, duration_ms: int = 400, wait: bool = False) -> dict[str, Any]:
    """Hold a key asynchronously via GameMCPBridge NtUserGetAsyncKeyState hook (ZERO focus steal).
    Ideal for continuous FreeCam WASD/QE/Arrow motion & modifiers (shift/alt) while capturing frames!
    Pass key='clear' to release all synthetic holds immediately."""
    k = key.strip().lower()
    if k == "clear":
        return pipe_command("KEY_HOLD clear", timeout_ms=2000)
    vk, _ = _resolve_vk(key)
    dur = max(0, min(int(duration_ms), 15000))
    res = pipe_command(f"KEY_HOLD {vk} {dur}", timeout_ms=2500)
    if wait and res.get("ok") and dur > 0:
        time.sleep(dur / 1000.0)
    return res


def send_click(x: float, y: float, button: str = "left", normalized: bool = False, focus: bool = True) -> dict[str, Any]:
    hwnd = find_game_window()
    if not hwnd:
        return {"ok": False, "error": "game window not found"}
    if focus:
        focus_game_window(hwnd)
    left, top, right, bottom = get_client_screen_rect(hwnd)
    w = max(1, right - left)
    h = max(1, bottom - top)
    if normalized:
        sx = int(left + x * w)
        sy = int(top + y * h)
    else:
        sx = int(left + x)
        sy = int(top + y)

    user32.SetCursorPos(sx, sy)
    time.sleep(0.03)
    down = MOUSEEVENTF_RIGHTDOWN if button == "right" else MOUSEEVENTF_LEFTDOWN
    up = MOUSEEVENTF_RIGHTUP if button == "right" else MOUSEEVENTF_LEFTUP
    inp_down = INPUT(type=INPUT_MOUSE, mi=MOUSEINPUT(dwFlags=down))
    inp_up = INPUT(type=INPUT_MOUSE, mi=MOUSEINPUT(dwFlags=up))
    user32.SendInput(1, ctypes.byref(inp_down), ctypes.sizeof(INPUT))
    time.sleep(0.04)
    user32.SendInput(1, ctypes.byref(inp_up), ctypes.sizeof(INPUT))
    return {"ok": True, "screen_xy": [sx, sy], "button": button}


def mouse_hold(
    button: str = "right",
    duration_ms: int = 1200,
    during: list[dict[str, Any]] | None = None,
) -> dict[str, Any]:
    """Hold a mouse button (e.g. 'right' for GTA VI RMB/LT NPC interactive focus) via SendInput inside
    a reentrant _with_brief_focus block. Executes optional nested scenario `during` steps (sleep, shot,
    key, logs, etc.) while held, and ALWAYS sends the button-up event in finally."""
    hwnd = find_game_window()
    if not hwnd:
        return {"ok": False, "error": "game window not found"}
    btn = str(button).strip().lower()
    down = MOUSEEVENTF_RIGHTDOWN if btn in ("right", "rmb", "mouse2") else MOUSEEVENTF_LEFTDOWN
    up = MOUSEEVENTF_RIGHTUP if btn in ("right", "rmb", "mouse2") else MOUSEEVENTF_LEFTUP
    during_res: dict[str, Any] | None = None

    def _do_hold() -> None:
        nonlocal during_res
        left, top, right, bottom = get_client_screen_rect(hwnd)
        cx = int((left + right) // 2)
        cy = int((top + bottom) // 2)
        user32.SetCursorPos(cx, cy)
        time.sleep(0.03)
        inp_down = INPUT(type=INPUT_MOUSE, mi=MOUSEINPUT(dwFlags=down))
        inp_up = INPUT(type=INPUT_MOUSE, mi=MOUSEINPUT(dwFlags=up))
        user32.SendInput(1, ctypes.byref(inp_down), ctypes.sizeof(INPUT))
        try:
            if during:
                during_res = _run_scenario_impl(during)
            else:
                time.sleep(max(0.05, min(int(duration_ms), 20000) / 1000.0))
        finally:
            user32.SendInput(1, ctypes.byref(inp_up), ctypes.sizeof(INPUT))
            time.sleep(0.04)

    _with_brief_focus(hwnd, _do_hold)
    out: dict[str, Any] = {"ok": True, "button": btn}
    if during_res is not None:
        out["during"] = during_res
        if not during_res.get("ok", True):
            out["ok"] = False
    else:
        out["duration_ms"] = int(duration_ms)
    return out


# =============================================================================
#  Process & Window Management
# =============================================================================

def _resolve_target_proc_name() -> str:
    if RUNNER_PROC_NAME:
        return RUNNER_PROC_NAME
    if LAUNCHER_CFG_PATH and LAUNCHER_CFG_PATH.is_file():
        try:
            cfg = json.loads(LAUNCHER_CFG_PATH.read_text(encoding="utf-8"))
            paths_cfg = cfg.get("paths", {}) or {}
            cfg_key = os.environ.get("GTA6_RUNNER_EXE_CFG_KEY", "runnerExe")
            exe_val = paths_cfg.get(cfg_key)
            if exe_val:
                return Path(exe_val).name.lower()
        except Exception:
            pass
    return ""


def get_game_procs() -> list[psutil.Process]:
    target = _resolve_target_proc_name()
    if not target:
        return []
    procs = []
    for p in psutil.process_iter(["pid", "name"]):
        try:
            name = (p.info.get("name") or "").lower()
            if name == target:
                procs.append(p)
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            pass
    return procs


_NON_GAME_WINDOW_CLASSES = frozenset({
    "vicehookoverlay",
    "gta6voiceosd",
    "gta6voicepanel",
    "ime",
    "msctfime ui",
} | {
    c.strip().lower()
    for c in os.environ.get("GTA6_BACKDROP_CLASSES", "").split(",")
    if c.strip()
})


def find_game_window() -> int | None:
    pids = {p.pid for p in get_game_procs()}
    if not pids:
        return None
    matches: list[tuple[int, int, int]] = []

    def _cb(hwnd: int, _extra: Any) -> bool:
        if not win32gui.IsWindowVisible(hwnd):
            return True
        _, pid = win32process.GetWindowThreadProcessId(hwnd)
        if pid in pids:
            cls = (win32gui.GetClassName(hwnd) or "").lower()
            if cls in _NON_GAME_WINDOW_CLASSES or cls.endswith("-backdrop"):
                return True
            rect = win32gui.GetWindowRect(hwnd)
            area = max(0, rect[2] - rect[0]) * max(0, rect[3] - rect[1])
            if area > 10000:
                prio = 2 if cls == "sgawindowclass" else 1
                matches.append((prio, area, hwnd))
        return True

    win32gui.EnumWindows(_cb, None)
    if not matches:
        return None
    matches.sort(reverse=True)
    return matches[0][2]


def find_vicehook_overlay_window() -> int | None:
    pids = {p.pid for p in get_game_procs()}
    if not pids:
        return None
    found: list[int] = []

    def _cb(hwnd: int, _extra: Any) -> bool:
        if not win32gui.IsWindowVisible(hwnd):
            return True
        _, pid = win32process.GetWindowThreadProcessId(hwnd)
        if pid in pids and (win32gui.GetClassName(hwnd) or "").lower() == "vicehookoverlay":
            found.append(hwnd)
            return False
        return True

    try:
        win32gui.EnumWindows(_cb, None)
    except Exception:
        pass
    return found[0] if found else None


def get_client_screen_rect(hwnd: int) -> tuple[int, int, int, int]:
    cr = win32gui.GetClientRect(hwnd)
    tl = win32gui.ClientToScreen(hwnd, (cr[0], cr[1]))
    br = win32gui.ClientToScreen(hwnd, (cr[2], cr[3]))
    return (tl[0], tl[1], br[0], br[1])


def focus_game_window(hwnd: int | None = None) -> bool:
    hwnd = hwnd or find_game_window()
    if not hwnd:
        return False
    try:
        if win32gui.IsIconic(hwnd):
            win32gui.ShowWindow(hwnd, win32con.SW_RESTORE)
        fg = win32gui.GetForegroundWindow()
        if fg == hwnd:
            return True
        fg_tid = win32process.GetWindowThreadProcessId(fg)[0] if fg else 0
        cur_tid = kernel32.GetCurrentThreadId()
        attached = False
        if fg_tid and fg_tid != cur_tid:
            attached = bool(user32.AttachThreadInput(fg_tid, cur_tid, True))
        try:
            win32gui.BringWindowToTop(hwnd)
            win32gui.SetForegroundWindow(hwnd)
        finally:
            if attached:
                user32.AttachThreadInput(fg_tid, cur_tid, False)
        time.sleep(0.05)
        return True
    except Exception:
        return False


# =============================================================================
#  Named Pipe IPC to GameMCPBridge.asi
# =============================================================================

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

kernel32.CreateFileW.argtypes = [
    wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
    wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE,
]
kernel32.CreateFileW.restype = ctypes.c_void_p
kernel32.WriteFile.argtypes = [
    ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
]
kernel32.WriteFile.restype = wintypes.BOOL
kernel32.ReadFile.argtypes = [
    ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
]
kernel32.ReadFile.restype = wintypes.BOOL
kernel32.CloseHandle.argtypes = [ctypes.c_void_p]
kernel32.CloseHandle.restype = wintypes.BOOL
kernel32.WaitNamedPipeW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD]
kernel32.WaitNamedPipeW.restype = wintypes.BOOL


def pipe_command(cmd: str, timeout_ms: int = 3000) -> dict[str, Any]:
    """Send a single line command to \\\\.\\pipe\\GameMCPBridge and parse JSON reply."""
    deadline = time.monotonic() + timeout_ms / 1000.0
    h = INVALID_HANDLE_VALUE
    while time.monotonic() < deadline:
        h = kernel32.CreateFileW(
            PIPE_NAME,
            GENERIC_READ | GENERIC_WRITE,
            0,
            None,
            OPEN_EXISTING,
            0,
            None,
        )
        if h is not None and h != INVALID_HANDLE_VALUE:
            break
        err = kernel32.GetLastError()
        if err == 231:  # ERROR_PIPE_BUSY
            kernel32.WaitNamedPipeW(PIPE_NAME, 250)
        else:
            time.sleep(0.08)

    if h is None or h == INVALID_HANDLE_VALUE:
        return {"ok": False, "error": "GameMCPBridge pipe unavailable (game/ViceHook not loaded yet)"}

    try:
        payload = (cmd.strip() + "\n").encode("utf-8")
        written = wintypes.DWORD(0)
        ok = kernel32.WriteFile(h, payload, len(payload), ctypes.byref(written), None)
        if not ok:
            return {"ok": False, "error": f"pipe WriteFile failed (err={kernel32.GetLastError()})"}

        chunks = []
        buf = ctypes.create_string_buffer(8192)
        while True:
            nread = wintypes.DWORD(0)
            ok = kernel32.ReadFile(h, buf, 8192, ctypes.byref(nread), None)
            if not ok or nread.value == 0:
                break
            chunks.append(buf.raw[: nread.value])
            if b"\n" in chunks[-1]:
                break
        raw = b"".join(chunks).decode("utf-8", errors="replace").strip()
        if not raw:
            return {"ok": False, "error": "empty response from GameMCPBridge"}
        return json.loads(raw)
    except Exception as exc:
        return {"ok": False, "error": f"pipe exception: {exc}"}
    finally:
        kernel32.CloseHandle(h)


# =============================================================================
#  Parsec Virtual Display Helper (zero interference with user's main monitor)
# =============================================================================

def get_vdd_state() -> dict[str, Any] | None:
    if not VDD_STATE_PATH.is_file():
        return None
    try:
        st = json.loads(VDD_STATE_PATH.read_text(encoding="utf-8"))
        pid = st.get("pid")
        if st.get("ok") and pid and psutil.pid_exists(int(pid)):
            return st
    except Exception:
        pass
    return None


def ensure_virtual_display(timeout_s: float = 6.0) -> dict[str, Any]:
    existing = get_vdd_state()
    if existing:
        return existing
    vdd_exe = SCRIPT_DIR / "vdd_helper.exe"
    if not vdd_exe.is_file():
        return {"ok": False, "error": "vdd_helper.exe not found"}
    try:
        if VDD_STATE_PATH.is_file():
            VDD_STATE_PATH.unlink()
    except Exception:
        pass

    CREATE_NO_WINDOW = 0x08000000
    CREATE_NEW_PROCESS_GROUP = 0x00000200
    CREATE_BREAKAWAY_FROM_JOB = 0x01000000
    try:
        subprocess.Popen(
            [str(vdd_exe), "start", str(VDD_STATE_PATH)],
            creationflags=CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | CREATE_BREAKAWAY_FROM_JOB,
        )
    except OSError:
        subprocess.Popen(
            [str(vdd_exe), "start", str(VDD_STATE_PATH)],
            creationflags=CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP,
        )

    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        st = get_vdd_state()
        if st:
            time.sleep(0.4)  # let Windows finish display topology settle
            return st
        time.sleep(0.1)
    return {"ok": False, "error": "timed out waiting for Parsec virtual display"}


def stop_virtual_display() -> dict[str, Any]:
    vdd_exe = SCRIPT_DIR / "vdd_helper.exe"
    if vdd_exe.is_file():
        try:
            subprocess.run([str(vdd_exe), "stop"], capture_output=True, timeout=3, creationflags=0x08000000)
        except Exception:
            pass
    deadline = time.monotonic() + 2.5
    while time.monotonic() < deadline and get_vdd_state():
        time.sleep(0.15)
    for p in psutil.process_iter(["pid", "name"]):
        try:
            if (p.info.get("name") or "").lower() == "vdd_helper.exe":
                p.kill()
        except Exception:
            pass
    try:
        if VDD_STATE_PATH.is_file():
            VDD_STATE_PATH.unlink()
    except Exception:
        pass
    return {"ok": True}


def is_window_on_virtual_display(hwnd: int) -> bool:
    vdd = get_vdd_state()
    if not vdd or not vdd.get("bounds"):
        return False
    vx, vy, vw, vh = vdd["bounds"]
    left, top, right, bottom = win32gui.GetWindowRect(hwnd)
    cx = (left + right) // 2
    cy = (top + bottom) // 2
    return (vx <= cx < vx + vw) and (vy <= cy < vy + vh)


# =============================================================================
#  Game Launch / Stop / Reload / Deploy
# =============================================================================

def load_game_launch_spec(virtual_display_info: dict[str, Any] | None = None) -> tuple[list[str], dict[str, str], Path]:
    """Read local env / optional launcher-config.json and build runner args + env."""
    env_runner_exe = os.environ.get("GTA6_RUNNER_EXE", "").strip()
    env_game_dir = os.environ.get("GTA6_GAME_DIR", "").strip()
    runner_exe: Path | None = Path(env_runner_exe) if env_runner_exe else None
    game_dir: Path | None = Path(env_game_dir) if env_game_dir else None
    launch_cfg: dict[str, Any] = {}
    paths_cfg: dict[str, Any] = {}
    cfg_exe_key = os.environ.get("GTA6_RUNNER_EXE_CFG_KEY", "runnerExe")

    if LAUNCHER_CFG_PATH and LAUNCHER_CFG_PATH.is_file():
        try:
            cfg = json.loads(LAUNCHER_CFG_PATH.read_text(encoding="utf-8"))
            paths_cfg = cfg.get("paths", {}) or {}
            launch_cfg = dict(cfg.get("launch", {}) or {})
            active_prof = cfg.get("activeProfile")
            profiles = cfg.get("profiles", {}) or {}
            if active_prof and active_prof in profiles:
                prof_launch = (profiles[active_prof] or {}).get("launch", {})
                if isinstance(prof_launch, dict):
                    launch_cfg.update(prof_launch)
            if runner_exe is None and paths_cfg.get(cfg_exe_key):
                runner_exe = Path(paths_cfg[cfg_exe_key])
            if game_dir is None and paths_cfg.get("gameDir"):
                game_dir = Path(paths_cfg["gameDir"])
        except Exception:
            pass

    if runner_exe is None or not runner_exe.is_file():
        raise FileNotFoundError(
            f"Game runner executable not found ('{runner_exe}'). "
            "Set GTA6_RUNNER_EXE in environment or tools/game_mcp/.env."
        )
    if game_dir is None or not game_dir.is_dir():
        raise FileNotFoundError(
            "GTA VI game directory not found. Set GTA6_GAME_DIR in environment or tools/game_mcp/.env."
        )

    env_game_exe = os.environ.get("GTA6_GAME_EXE", "").strip()
    game_exe: Path | None = (game_dir / env_game_exe) if env_game_exe else None
    if game_exe is None or not game_exe.is_file():
        exes = sorted(game_dir.glob("*.exe")) if game_dir.is_dir() else []
        game_exe = exes[0] if exes else None
    if game_exe is None or not game_exe.is_file():
        raise FileNotFoundError(
            f"No game executable found in '{game_dir}'. Check GTA6_GAME_DIR / GTA6_GAME_EXE."
        )

    console = str(launch_cfg.get("console") or os.environ.get("GTA6_CONSOLE_PROFILE", "")).strip()
    args = [str(runner_exe), "run", str(game_exe), "--execute"]
    if console:
        args += ["--console", console]
    if launch_cfg.get("streamBudget"):
        args += ["--stream-budget", str(launch_cfg["streamBudget"])]
    if launch_cfg.get("cardBudget"):
        args += ["--card-budget", str(launch_cfg["cardBudget"])]

    env = os.environ.copy()
    cwd = runner_exe.parent
    prefix = os.environ.get("GTA6_RUNNER_ENV_PREFIX", "").strip()
    if prefix:
        p_ = prefix.rstrip("_") + "_"
        for sub, suffix in [("dlss", "DLSS_PATH"), ("streamline", "STREAMLINE_DIR"), ("fsr", "FSR_PATH")]:
            d = cwd / sub
            if d.is_dir():
                env[p_ + suffix] = str(d)
        if paths_cfg.get("dataDir"):
            env[p_ + "DATA_DIR"] = str(paths_cfg["dataDir"])
        if paths_cfg.get("cacheDir"):
            env[p_ + "CACHE_DIR"] = str(paths_cfg["cacheDir"])
        if launch_cfg.get("resolution"):
            env[p_ + "RESOLUTION"] = str(launch_cfg["resolution"])
        if launch_cfg.get("skipIntro") is not None:
            env[p_ + "SKIP_INTRO"] = "1" if launch_cfg["skipIntro"] else "0"
        if launch_cfg.get("rainFix") is not None:
            env[p_ + "RAIN_FIX"] = "1" if launch_cfg["rainFix"] else "0"
        if launch_cfg.get("ultrawide") is not None:
            env[p_ + "ULTRAWIDE"] = "1" if launch_cfg["ultrawide"] else "0"
        # Automated test runs disable tearing & window memory so brief input never triggers
        # DirectFlip/G-Sync black blinks or overwrites the user's saved window placement.
        env[p_ + "ALLOW_TEARING"] = "0"
        env[p_ + "WINDOW_MEMORY"] = "0"
        if virtual_display_info and virtual_display_info.get("ok") and virtual_display_info.get("display"):
            env[p_ + "DISPLAY"] = str(virtual_display_info["display"])
            bounds = virtual_display_info.get("bounds") or [0, 0, 1920, 1080]
            env[p_ + "RESOLUTION"] = f"{int(bounds[2])}x{int(bounds[3])}"
            env[p_ + "ULTRAWIDE"] = "0"
        if launch_cfg.get("vsync") is not None:
            env[p_ + "VSYNC"] = "1" if launch_cfg["vsync"] else "0"
        if launch_cfg.get("asyncCompute") is not None:
            env[p_ + "ASYNC_COMPUTE"] = "1" if launch_cfg["asyncCompute"] else "0"
        if launch_cfg.get("subrenderWorkers"):
            env[p_ + "SUBRENDER_WORKERS"] = str(launch_cfg["subrenderWorkers"])
        if launch_cfg.get("rt"):
            env[p_ + "RT"] = str(launch_cfg["rt"])
        if launch_cfg.get("ultimateEdition") is not None:
            env[p_ + "ULTIMATE_EDITION"] = "1" if launch_cfg["ultimateEdition"] else "0"
        if launch_cfg.get("viceCityPack") is not None:
            env[p_ + "VICE_CITY_PACK"] = "1" if launch_cfg["viceCityPack"] else "0"
        if launch_cfg.get("noLetterbox") is not None:
            env[p_ + "NO_LETTERBOX"] = "1" if launch_cfg["noLetterbox"] else "0"

    return args, env, cwd


# =============================================================================
#  Global Exclusive Session Lock (Cross-Chat / Cross-Process Collision Guard)
# =============================================================================

def set_lock_context(owner: str | None = None, wait_lock_s: float = 0.0, reason: str = "") -> None:
    """Configure process-default lock owner / wait timeout / reason."""
    global _ACTIVE_OWNER, _ACTIVE_WAIT_LOCK_S, _ACTIVE_LOCK_REASON
    _ACTIVE_OWNER = owner.strip() if owner and owner.strip() else None
    _ACTIVE_WAIT_LOCK_S = max(0.0, float(wait_lock_s))
    _ACTIVE_LOCK_REASON = reason.strip()


def resolve_lock_owner(explicit_owner: str | None = None) -> str | None:
    cand = explicit_owner or _ACTIVE_OWNER or os.environ.get("GAME_LOCK_OWNER")
    if cand and str(cand).strip():
        return str(cand).strip()
    return None


@contextmanager
def _with_lock_mutex(timeout_ms: int = 10000):
    """Atomic OS-level Win32 named mutex protecting read-modify-write of LOCK_FILE_PATH."""
    WAIT_OBJECT_0 = 0x00000000
    WAIT_ABANDONED = 0x00000080
    handle = kernel32.CreateMutexW(None, False, LOCK_MUTEX_NAME)
    if not handle:
        yield
        return
    acquired = False
    try:
        res = kernel32.WaitForSingleObject(handle, int(timeout_ms))
        if res in (WAIT_OBJECT_0, WAIT_ABANDONED):
            acquired = True
        yield
    finally:
        if acquired:
            kernel32.ReleaseMutex(handle)
        kernel32.CloseHandle(handle)


def _read_lock_unlocked() -> dict[str, Any] | None:
    if not LOCK_FILE_PATH.is_file():
        return None
    try:
        data = json.loads(LOCK_FILE_PATH.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else None
    except Exception:
        return None


def _write_lock_unlocked(info: dict[str, Any]) -> None:
    LOCK_FILE_PATH.parent.mkdir(parents=True, exist_ok=True)
    tmp = LOCK_FILE_PATH.with_suffix(".tmp")
    tmp.write_text(json.dumps(info, ensure_ascii=False, indent=2), encoding="utf-8")
    os.replace(tmp, LOCK_FILE_PATH)


def _remove_lock_unlocked() -> None:
    try:
        LOCK_FILE_PATH.unlink(missing_ok=True)
    except Exception:
        pass


def _is_lock_active(info: dict[str, Any] | None, now: float | None = None) -> bool:
    if not info or not info.get("owner"):
        return False
    if now is None:
        now = time.time()
    if info.get("pid_bound") and info.get("holder_pid"):
        try:
            if not psutil.pid_exists(int(info["holder_pid"])):
                return False
        except Exception:
            pass
    ttl_s = float(info.get("ttl_s", DEFAULT_LOCK_TTL_S))
    last_hb = float(info.get("last_heartbeat", info.get("acquired_at", 0.0)))
    return (now - last_hb) < ttl_s


def _locked_error(info: dict[str, Any], now: float) -> dict[str, Any]:
    ttl_s = float(info.get("ttl_s", DEFAULT_LOCK_TTL_S))
    acq = float(info.get("acquired_at", now))
    hb = float(info.get("last_heartbeat", acq))
    return {
        "ok": False,
        "error": "GAME_LOCKED",
        "locked_by": info.get("owner"),
        "reason": info.get("reason", ""),
        "holder_pid": info.get("holder_pid"),
        "game_pid": info.get("game_pid"),
        "age_s": round(max(0.0, now - acq), 1),
        "idle_s": round(max(0.0, now - hb), 1),
        "expires_in_s": round(max(0.0, ttl_s - (now - hb)), 1),
        "hint": (
            "Another QA agent/session currently owns the game session. Wait in queue using "
            "'--wait-lock 300' (or 'lock-acquire --owner <id> --wait 300'), or if the "
            "previous owner was manually killed, run 'lock-release --force'."
        ),
    }


def lock_status() -> dict[str, Any]:
    procs = get_game_procs()
    game_pids = [p.pid for p in procs]
    now = time.time()
    with _with_lock_mutex():
        info = _read_lock_unlocked()
        active = _is_lock_active(info, now)
        if info and not active:
            _remove_lock_unlocked()
            info = None
    if not active or not info:
        return {
            "ok": True,
            "locked": False,
            "lock": None,
            "game_running": bool(game_pids),
            "game_pids": game_pids,
        }
    ttl_s = float(info.get("ttl_s", DEFAULT_LOCK_TTL_S))
    hb = float(info.get("last_heartbeat", info.get("acquired_at", now)))
    return {
        "ok": True,
        "locked": True,
        "lock": info,
        "idle_s": round(max(0.0, now - hb), 1),
        "expires_in_s": round(max(0.0, ttl_s - (now - hb)), 1),
        "game_running": bool(game_pids),
        "game_pids": game_pids,
    }


def lock_acquire(
    owner: str,
    reason: str = "",
    ttl_s: float = DEFAULT_LOCK_TTL_S,
    wait_s: float = 0.0,
    pid_bound: bool = False,
    force: bool = False,
) -> dict[str, Any]:
    owner = owner.strip()
    if not owner:
        return {"ok": False, "error": "owner must be non-empty"}
    deadline = time.monotonic() + max(0.0, float(wait_s))
    while True:
        now = time.time()
        with _with_lock_mutex():
            info = _read_lock_unlocked()
            active = _is_lock_active(info, now)
            if active and info and info.get("owner") != owner and not force:
                if time.monotonic() < deadline:
                    pass  # sleep outside mutex below
                else:
                    return _locked_error(info, now)
            else:
                procs = get_game_procs()
                same_owner = bool(active and info and info.get("owner") == owner)
                new_info = {
                    "owner": owner,
                    "holder_pid": os.getpid(),
                    "pid_bound": bool(pid_bound) if not same_owner else bool(info.get("pid_bound", pid_bound)),
                    "game_pid": procs[0].pid if procs else None,
                    "acquired_at": info.get("acquired_at", now) if same_owner and info else now,
                    "last_heartbeat": now,
                    "ttl_s": float(ttl_s),
                    "reason": reason or (info.get("reason", "") if same_owner and info else ""),
                }
                _write_lock_unlocked(new_info)
                global _ACTIVE_OWNER
                if not _ACTIVE_OWNER:
                    _ACTIVE_OWNER = owner
                return {
                    "ok": True,
                    "owner": owner,
                    "reacquired": same_owner,
                    "lock": new_info,
                }
        time.sleep(1.5)


def lock_release(owner: str | None = None, force: bool = False) -> dict[str, Any]:
    global _ACTIVE_OWNER
    eff_owner = resolve_lock_owner(owner)
    now = time.time()
    with _with_lock_mutex():
        info = _read_lock_unlocked()
        if not info or not _is_lock_active(info, now):
            _remove_lock_unlocked()
            if _ACTIVE_OWNER and (force or not eff_owner or _ACTIVE_OWNER == eff_owner):
                _ACTIVE_OWNER = None
            return {"ok": True, "released": False, "note": "not locked"}
        if not force and eff_owner != info.get("owner"):
            return {
                "ok": False,
                "error": "GAME_LOCK_NOT_OWNER",
                "locked_by": info.get("owner"),
                "requested_by": eff_owner,
            }
        prev = info.get("owner")
        _remove_lock_unlocked()
        if _ACTIVE_OWNER == prev or force:
            _ACTIVE_OWNER = None
        return {"ok": True, "released": True, "previous_owner": prev}


def lock_heartbeat(owner: str) -> None:
    now = time.time()
    procs = get_game_procs()
    with _with_lock_mutex(timeout_ms=2000):
        info = _read_lock_unlocked()
        if info and info.get("owner") == owner:
            info["last_heartbeat"] = now
            if procs:
                info["game_pid"] = procs[0].pid
            _write_lock_unlocked(info)


class _LockHeartbeatGuard:
    """Keeps the session lease fresh during long-running start/run/record calls."""

    def __init__(self, owner: str | None, interval_s: float = 15.0) -> None:
        self._owner = owner
        self._interval_s = interval_s
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None

    def __enter__(self) -> "_LockHeartbeatGuard":
        if self._owner:
            self._thread = threading.Thread(target=self._run, daemon=True)
            self._thread.start()
        return self

    def _run(self) -> None:
        while not self._stop.wait(self._interval_s):
            if self._owner:
                try:
                    lock_heartbeat(self._owner)
                except Exception:
                    pass

    def __exit__(self, *exc: Any) -> None:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=1.0)


def ensure_lock_access(
    owner: str | None = None,
    wait_s: float | None = None,
    auto_acquire: bool = False,
    reason: str = "",
    pid_bound: bool = False,
) -> tuple[dict[str, Any] | None, str | None, bool]:
    """
    Verify caller is allowed to mutate the game session.
    Returns (error_dict_or_None, effective_owner, auto_acquired_by_this_call).
    """
    eff_owner = resolve_lock_owner(owner)
    eff_wait = _ACTIVE_WAIT_LOCK_S if wait_s is None else max(0.0, float(wait_s))
    eff_reason = reason or _ACTIVE_LOCK_REASON

    if eff_owner:
        if auto_acquire:
            res = lock_acquire(eff_owner, reason=eff_reason, wait_s=eff_wait, pid_bound=pid_bound)
            if not res.get("ok"):
                return res, None, False
            return None, eff_owner, not bool(res.get("reacquired"))
        deadline = time.monotonic() + eff_wait
        while True:
            now = time.time()
            with _with_lock_mutex():
                info = _read_lock_unlocked()
                active = _is_lock_active(info, now)
                if active and info and info.get("owner") != eff_owner:
                    if time.monotonic() < deadline:
                        pass
                    else:
                        return _locked_error(info, now), None, False
                else:
                    if active and info and info.get("owner") == eff_owner:
                        info["last_heartbeat"] = now
                        procs = get_game_procs()
                        if procs:
                            info["game_pid"] = procs[0].pid
                        _write_lock_unlocked(info)
                    return None, eff_owner, False
            time.sleep(1.5)

    # No explicit owner: block if ANY active lock exists; optionally auto-acquire ephemeral owner.
    deadline = time.monotonic() + eff_wait
    while True:
        now = time.time()
        with _with_lock_mutex():
            info = _read_lock_unlocked()
            active = _is_lock_active(info, now)
            if active and info:
                if time.monotonic() < deadline:
                    pass
                else:
                    return _locked_error(info, now), None, False
            else:
                if info and not active:
                    _remove_lock_unlocked()
                if auto_acquire:
                    gen_owner = f"{'run' if pid_bound else 'cli'}-{os.getpid()}"
                    procs = get_game_procs()
                    new_info = {
                        "owner": gen_owner,
                        "holder_pid": os.getpid(),
                        "pid_bound": bool(pid_bound),
                        "game_pid": procs[0].pid if procs else None,
                        "acquired_at": now,
                        "last_heartbeat": now,
                        "ttl_s": DEFAULT_LOCK_TTL_S,
                        "reason": eff_reason or ("run_scenario" if pid_bound else "start_game"),
                    }
                    _write_lock_unlocked(new_info)
                    return None, gen_owner, True
                return None, None, False
        time.sleep(1.5)


def start_game(timeout_s: int = 180, auto_enter: bool = True, wait_ingame: bool = True, virtual_display: bool = True) -> dict[str, Any]:
    err, lock_owner, _auto_acq = ensure_lock_access(
        auto_acquire=(_IN_SCENARIO_DEPTH == 0),
        reason="start_game",
        pid_bound=False,
    )
    if err:
        return err
    with _LockHeartbeatGuard(lock_owner):
        res = _start_game_impl(timeout_s=timeout_s, auto_enter=auto_enter, wait_ingame=wait_ingame, virtual_display=virtual_display)
    if lock_owner:
        res.setdefault("lock_owner", lock_owner)
        lock_heartbeat(lock_owner)
    return res


def _start_game_impl(timeout_s: int = 180, auto_enter: bool = True, wait_ingame: bool = True, virtual_display: bool = True) -> dict[str, Any]:
    t0 = time.monotonic()
    vdd_info: dict[str, Any] | None = None

    # Check if already running and in-game
    existing = get_game_procs()
    if existing:
        st = pipe_command("STATUS", timeout_ms=1000)
        if st.get("ok") and (not wait_ingame or st.get("ingame")):
            return {
                "ok": True,
                "already_running": True,
                "pid": existing[0].pid,
                "elapsed_s": round(time.monotonic() - t0, 2),
                "vdd": get_vdd_state(),
                "status": st,
            }
        pid = existing[0].pid
    else:
        if virtual_display:
            vdd_info = ensure_virtual_display()
        # Ensure GameMCPBridge.asi is deployed if built locally
        local_bridge = SCRIPT_DIR / "GameMCPBridge.asi"
        dst_bridge = GAME_MODS_DIR / "GameMCPBridge.asi"
        if local_bridge.is_file() and (
            not dst_bridge.is_file() or local_bridge.stat().st_mtime > dst_bridge.stat().st_mtime
        ):
            try:
                GAME_MODS_DIR.mkdir(parents=True, exist_ok=True)
                shutil.copy2(local_bridge, dst_bridge)
            except Exception:
                pass

        try:
            args, env, cwd = load_game_launch_spec(vdd_info)
        except FileNotFoundError as exc:
            return {"ok": False, "error": str(exc)}
        LOGS_DIR.mkdir(parents=True, exist_ok=True)
        log_path = LOGS_DIR / "game_last.log"
        log_f = open(log_path, "wb")
        CREATE_NEW_PROCESS_GROUP = 0x00000200
        DETACHED_PROCESS = 0x00000008
        CREATE_BREAKAWAY_FROM_JOB = 0x01000000
        si = subprocess.STARTUPINFO()
        si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        si.wShowWindow = win32con.SW_SHOWNOACTIVATE
        try:
            proc = subprocess.Popen(
                args,
                cwd=str(cwd),
                env=env,
                stdout=log_f,
                stderr=subprocess.STDOUT,
                startupinfo=si,
                creationflags=CREATE_NEW_PROCESS_GROUP | DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB,
            )
        except OSError:
            proc = subprocess.Popen(
                args,
                cwd=str(cwd),
                env=env,
                stdout=log_f,
                stderr=subprocess.STDOUT,
                startupinfo=si,
                creationflags=CREATE_NEW_PROCESS_GROUP | DETACHED_PROCESS,
            )
        pid = proc.pid

    deadline = t0 + timeout_s
    user_hwnd = win32gui.GetForegroundWindow()
    try:
        user_cursor = win32gui.GetCursorPos()
    except Exception:
        user_cursor = None
    win_seen_at: float | None = None
    pipe_seen_at: float | None = None
    last_enter_at = 0.0
    enter_count = 0
    last_status: dict[str, Any] = {}

    while time.monotonic() < deadline:
        if not get_game_procs():
            return {
                "ok": False,
                "error": "the game process exited unexpectedly during startup (check logs/game_last.log)",
                "elapsed_s": round(time.monotonic() - t0, 2),
            }

        hwnd = find_game_window()
        now = time.monotonic()
        if hwnd and win_seen_at is None:
            win_seen_at = now
            # Only intervene if the game process actually stole foreground or pulled the cursor onto the virtual display.
            try:
                user32.ClipCursor(None)
            except Exception:
                pass
            if not is_window_on_virtual_display(hwnd):
                push_window_to_bottom(hwnd)
            if win32gui.GetForegroundWindow() == hwnd and user_hwnd and user_hwnd != hwnd and win32gui.IsWindow(user_hwnd):
                try:
                    win32gui.SetForegroundWindow(user_hwnd)
                except Exception:
                    pass
            try:
                if user_cursor is not None:
                    cur_x, cur_y = win32gui.GetCursorPos()
                    vdd = get_vdd_state()
                    if vdd and vdd.get("bounds"):
                        vx, vy, vw, vh = vdd["bounds"]
                        if (vx <= cur_x < vx + vw) and (vy <= cur_y < vy + vh):
                            user32.SetCursorPos(user_cursor[0], user_cursor[1])
            except Exception:
                pass

        st = pipe_command("STATUS", timeout_ms=400)
        if st.get("ok"):
            last_status = st
            if pipe_seen_at is None:
                pipe_seen_at = now
            if not wait_ingame:
                return {
                    "ok": True,
                    "pid": pid,
                    "elapsed_s": round(now - t0, 2),
                    "enters_sent": enter_count,
                    "status": st,
                }
            if st.get("ingame"):
                time.sleep(1.5)  # brief settle after spawn/fade-in
                st2 = pipe_command("STATUS", timeout_ms=1000)
                return {
                    "ok": True,
                    "pid": pid,
                    "elapsed_s": round(time.monotonic() - t0, 2),
                    "enters_sent": enter_count,
                    "status": st2 if st2.get("ok") else st,
                }

        # Once the game window has been visible for >= 18s (title/account picker is up),
        # send AT MOST 2 brief Enter taps (at +18s and +44s if still not in-game).
        # All in-game keys afterwards go through GameMCPBridge pipe with ZERO focus steal.
        if auto_enter and hwnd and win_seen_at is not None and enter_count < 2:
            since_win = now - win_seen_at
            due = (enter_count == 0 and since_win >= 18.0) or (
                enter_count == 1 and (now - last_enter_at) >= 26.0
            )
            if due:
                send_key("enter", hold_ms=90, repeat=1, focus=True, restore_focus=True)
                last_enter_at = now
                enter_count += 1

        time.sleep(0.8)

    return {
        "ok": False,
        "error": f"timeout after {timeout_s}s waiting for game to load",
        "pid": pid,
        "window_seen": win_seen_at is not None,
        "bridge_seen": pipe_seen_at is not None,
        "enters_sent": enter_count,
        "last_status": last_status,
    }


def stop_game(force_after_s: float = 5.0, keep_vdd: bool = False, release_lock: bool = True) -> dict[str, Any]:
    err, lock_owner, _ = ensure_lock_access(auto_acquire=False)
    if err:
        return err
    procs = get_game_procs()
    if not procs:
        if not keep_vdd:
            stop_virtual_display()
        if release_lock and _IN_SCENARIO_DEPTH == 0 and lock_owner:
            lock_release(owner=lock_owner)
        return {"ok": True, "stopped_pids": [], "note": "the game process was not running"}

    pids = [p.pid for p in procs]
    hwnd = find_game_window()
    if hwnd:
        try:
            win32gui.PostMessage(hwnd, win32con.WM_CLOSE, 0, 0)
        except Exception:
            pass

    deadline = time.monotonic() + force_after_s
    while time.monotonic() < deadline and get_game_procs():
        time.sleep(0.25)

    for p in get_game_procs():
        try:
            p.kill()
        except Exception:
            pass

    # Wait briefly until processes are completely gone so .asi files are unlocked
    wait_end = time.monotonic() + 5.0
    while time.monotonic() < wait_end and get_game_procs():
        time.sleep(0.2)

    if not keep_vdd:
        stop_virtual_display()

    still = [p.pid for p in get_game_procs()]
    if release_lock and _IN_SCENARIO_DEPTH == 0 and lock_owner:
        lock_release(owner=lock_owner)
    return {"ok": len(still) == 0, "stopped_pids": pids, "remaining_pids": still}


def reload_plugins(wait_s: float = 12.0) -> dict[str, Any]:
    if not get_game_procs():
        return {"ok": False, "error": "the game process is not running"}

    method = "pipe"
    res = pipe_command("RELOAD", timeout_ms=1500)
    if not res.get("ok"):
        method = "insert_key"
        send_key("insert", hold_ms=90, repeat=1, focus=True)

    time.sleep(1.5)
    deadline = time.monotonic() + wait_s
    while time.monotonic() < deadline:
        st = pipe_command("STATUS", timeout_ms=500)
        if st.get("ok") and st.get("fiber_ready", True):
            return {"ok": True, "method": method, "status": st}
        time.sleep(0.4)
    return {"ok": False, "method": method, "error": "bridge did not come back after reload"}


def deploy_mod(src_asi: str, mode: str = "hot", start_after: bool = True) -> dict[str, Any]:
    err, lock_owner, auto_acq = ensure_lock_access(
        auto_acquire=(_IN_SCENARIO_DEPTH == 0),
        reason=f"deploy_mod:{Path(src_asi).name}",
        pid_bound=False,
    )
    if err:
        return err
    src = Path(src_asi).resolve()
    if not src.is_file():
        return {"ok": False, "error": f"file not found: {src}"}
    dst = GAME_MODS_DIR / src.name
    running = bool(get_game_procs())

    if mode == "hot" and running:
        try:
            shutil.copy2(src, dst)
        except PermissionError:
            # File is locked; fall back to full restart
            mode = "restart"
        else:
            rel = reload_plugins()
            return {"ok": rel.get("ok", False), "mode": "hot", "dst": str(dst), "reload": rel}

    stop_res = stop_game(release_lock=not start_after) if running else {"ok": True, "stopped_pids": []}
    GAME_MODS_DIR.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    out: dict[str, Any] = {"ok": True, "mode": "restart", "dst": str(dst), "stop": stop_res}
    if start_after:
        st = start_game()
        out["start"] = st
        out["ok"] = bool(st.get("ok"))
    elif auto_acq and lock_owner:
        lock_release(owner=lock_owner)
    return out


# =============================================================================
#  Screenshots & Logs
# =============================================================================

def _capture_window_printwindow(hwnd: int) -> Image.Image | None:
    """Capture a D3D12/DWM window without stealing focus using PrintWindow(PW_RENDERFULLCONTENT)."""
    left, top, right, bottom = win32gui.GetWindowRect(hwnd)
    w = right - left
    h = bottom - top
    if w < 10 or h < 10:
        return None
    hwnd_dc = win32gui.GetWindowDC(hwnd)
    mfc_dc = win32ui.CreateDCFromHandle(hwnd_dc)
    save_dc = mfc_dc.CreateCompatibleDC()
    bmp = win32ui.CreateBitmap()
    bmp.CreateCompatibleBitmap(mfc_dc, w, h)
    save_dc.SelectObject(bmp)
    try:
        PW_RENDERFULLCONTENT = 2
        ok = user32.PrintWindow(hwnd, save_dc.GetSafeHdc(), PW_RENDERFULLCONTENT)
        if not ok:
            return None
        bmpinfo = bmp.GetInfo()
        bmpstr = bmp.GetBitmapBits(True)
        img = Image.frombuffer(
            "RGB",
            (bmpinfo["bmWidth"], bmpinfo["bmHeight"]),
            bmpstr,
            "raw",
            "BGRX",
            0,
            1,
        )
        return img
    finally:
        win32gui.DeleteObject(bmp.GetHandle())
        save_dc.DeleteDC()
        mfc_dc.DeleteDC()
        win32gui.ReleaseDC(hwnd, hwnd_dc)


def _capture_window_wgc(hwnd: int) -> Image.Image | None:
    """Capture a D3D12 window behind other windows with ZERO focus steal via wgc_shot.exe."""
    wgc_exe = SCRIPT_DIR / "wgc_shot.exe"
    if not wgc_exe.is_file():
        return None
    tmp_bmp = SHOTS_DIR / f"_tmp_wgc_{os.getpid()}.bmp"
    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    try:
        r = subprocess.run(
            [str(wgc_exe), str(hwnd), str(tmp_bmp)],
            capture_output=True,
            timeout=5,
            creationflags=0x08000000,  # CREATE_NO_WINDOW
        )
        if r.returncode == 0 and tmp_bmp.is_file():
            with Image.open(tmp_bmp) as im:
                return im.convert("RGB").copy()
    except Exception:
        return None
    finally:
        try:
            if tmp_bmp.is_file():
                tmp_bmp.unlink()
        except Exception:
            pass
    return None


def _capture_window_wgc_bgra(hwnd: int) -> Image.Image | None:
    """Capture a window as RGBA (preserving alpha) with ZERO focus steal via wgc_shot.exe --bgra."""
    wgc_exe = SCRIPT_DIR / "wgc_shot.exe"
    if not wgc_exe.is_file():
        return None
    tmp_raw = SHOTS_DIR / f"_tmp_wgc_{os.getpid()}.bgra"
    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    try:
        r = subprocess.run(
            [str(wgc_exe), str(hwnd), str(tmp_raw), "--bgra"],
            capture_output=True,
            timeout=5,
            creationflags=0x08000000,  # CREATE_NO_WINDOW
        )
        if r.returncode == 0 and tmp_raw.is_file():
            raw = tmp_raw.read_bytes()
            if len(raw) >= 8:
                w, h = struct.unpack("<II", raw[:8])
                if w > 0 and h > 0 and len(raw) >= 8 + w * h * 4:
                    return Image.frombuffer("RGBA", (w, h), raw[8:8 + w * h * 4], "raw", "BGRA", 0, 1).copy()
    except Exception:
        return None
    finally:
        try:
            if tmp_raw.is_file():
                tmp_raw.unlink()
        except Exception:
            pass
    return None


def _composite_vicehook_overlay(base_img: Image.Image, client_size: tuple[int, int] | None = None) -> tuple[Image.Image, bool]:
    """Composite ViceHook 2D overlay onto base_img with ZERO focus steal.
    1. Fast path: live visible ViceHookOverlay window captured via WGC.
    2. Background/unfocused fallback: GameMCPBridge OVERLAY_SHOT (triggers ViceHook's native
       offscreen ViceOverlay.png capture even when the game process is unfocused on the Parsec VDD)."""
    ov_hwnd = find_vicehook_overlay_window()
    if ov_hwnd:
        ov = _capture_window_wgc_bgra(ov_hwnd)
        if ov is not None:
            if ov.size != base_img.size:
                ov = ov.resize(base_img.size, Image.Resampling.BILINEAR)
            alpha_ext = ov.getchannel("A").getextrema()
            if alpha_ext[1] > 0 and alpha_ext[0] < 255:
                merged = Image.alpha_composite(base_img.convert("RGBA"), ov)
                return merged.convert("RGB"), True

    # Fallback: zero-focus offscreen ViceOverlay.png capture via GameMCPBridge OVERLAY_SHOT
    res = pipe_command("OVERLAY_SHOT", timeout_ms=2500)
    if res.get("ok") and res.get("saved") and res.get("path"):
        png_path = Path(res["path"])
        if png_path.is_file():
            try:
                with Image.open(png_path) as im:
                    ov_crop = im.convert("RGBA").copy()
            except Exception:
                ov_crop = None
            finally:
                try:
                    png_path.unlink()
                except Exception:
                    pass
            if ov_crop is not None:
                alpha_ext = ov_crop.getchannel("A").getextrema()
                if alpha_ext[1] > 0:
                    cw, ch = client_size if (client_size and client_size[0] > 0 and client_size[1] > 0) else base_img.size
                    ox = int(res.get("x", 0))
                    oy = int(res.get("y", 0))
                    full_ov = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
                    full_ov.paste(ov_crop, (ox, oy))
                    if full_ov.size != base_img.size:
                        full_ov = full_ov.resize(base_img.size, Image.Resampling.BILINEAR)
                    merged = Image.alpha_composite(base_img.convert("RGBA"), full_ov)
                    return merged.convert("RGB"), True
    return base_img, False


def _is_nearly_black(img: Image.Image) -> bool:
    extrema = img.convert("L").getextrema()
    return extrema[1] <= 3


def take_screenshot(name: str | None = None, max_width: int = 1280, quality: int = 85, focus: bool = False, overlay: bool = True) -> dict[str, Any]:
    hwnd = find_game_window()
    if not hwnd:
        return {"ok": False, "error": "game window not found"}

    capture_mode = "virtual_display_imagegrab"
    img: Image.Image | None = None

    # 0. Best case: the game process is on the Parsec virtual display — it is completely uncovered,
    #    so ImageGrab captures the 3D D3D12 game with ZERO focus steal, and when overlay=True
    #    we also composite ViceHookOverlay (WS_EX_LAYERED) via zero-focus WGC/OVERLAY_SHOT.
    if is_window_on_virtual_display(hwnd):
        bbox = get_client_screen_rect(hwnd)
        if bbox[2] - bbox[0] < 10 or bbox[3] - bbox[1] < 10:
            bbox = win32gui.GetWindowRect(hwnd)
        cand = ImageGrab.grab(bbox=bbox, all_screens=True)
        if not _is_nearly_black(cand):
            if overlay:
                cand, has_ov = _composite_vicehook_overlay(cand, client_size=(bbox[2] - bbox[0], bbox[3] - bbox[1]))
                if has_ov:
                    capture_mode = "virtual_display_imagegrab+overlay"
            img = cand

    if img is None and not focus:
        # 1. Try Windows Graphics Capture (zero focus steal — never switches screens!)
        capture_mode = "wgc"
        cand = _capture_window_wgc(hwnd)
        if cand is not None and not _is_nearly_black(cand):
            if overlay:
                cand, has_ov = _composite_vicehook_overlay(cand)
                if has_ov:
                    capture_mode = "wgc+overlay"
            img = cand
        # 2. Fallback: PrintWindow (zero focus steal)
        if img is None:
            capture_mode = "printwindow"
            try:
                cand = _capture_window_printwindow(hwnd)
                if cand is not None and not _is_nearly_black(cand):
                    img = cand
            except Exception:
                img = None

    # 3. Only switch/focus the window if the caller explicitly passed focus=True.
    #    When focus=False, never steal focus or flash the user's screen.
    if img is None:
        if not focus:
            return {
                "ok": False,
                "error": "background screenshot capture failed (WGC/PrintWindow returned black); refusing to steal focus when focus=False",
            }
        capture_mode = "foreground_imagegrab"
        focus_game_window(hwnd)
        time.sleep(0.28)  # allow D3D12/Streamline + ViceHook overlay to present
        bbox = get_client_screen_rect(hwnd)
        if bbox[2] - bbox[0] < 10 or bbox[3] - bbox[1] < 10:
            bbox = win32gui.GetWindowRect(hwnd)
        img = ImageGrab.grab(bbox=bbox, all_screens=True)

    orig_size = img.size
    if max_width > 0 and img.width > max_width:
        new_h = max(1, int(img.height * (max_width / img.width)))
        img = img.resize((max_width, new_h), Image.Resampling.LANCZOS)

    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    if not name:
        name = f"shot_{int(time.time())}.jpg"
    out_path = Path(name)
    if not out_path.is_absolute():
        out_path = SHOTS_DIR / out_path
    if out_path.suffix.lower() not in (".jpg", ".jpeg", ".png"):
        out_path = out_path.with_suffix(".jpg")
    out_path.parent.mkdir(parents=True, exist_ok=True)

    if out_path.suffix.lower() in (".jpg", ".jpeg"):
        img.convert("RGB").save(out_path, format="JPEG", quality=quality, optimize=True)
    else:
        img.save(out_path, format="PNG")

    return {
        "ok": True,
        "path": str(out_path),
        "capture_mode": capture_mode,
        "orig_size": list(orig_size),
        "saved_size": list(img.size),
        "bytes": out_path.stat().st_size,
    }


def read_logs(which: str = "vicehook", lines: int = 40, grep: str = "") -> dict[str, Any]:
    if which == "runner":
        p = LOGS_DIR / "game_last.log"
    elif which == "launcher":
        if LAUNCHER_LOG_PATH is None:
            return {"ok": False, "error": "GTA6_LAUNCHER_LOG is not configured"}
        p = LAUNCHER_LOG_PATH
    else:
        p = GAME_MODS_DIR / "ViceHook.log"

    if not p.is_file():
        return {"ok": False, "error": f"log file not found: {p}"}

    text = p.read_text(encoding="utf-8", errors="replace").splitlines()
    if grep:
        g = grep.lower()
        text = [ln for ln in text if g in ln.lower()]
    tail = text[-max(1, lines) :]
    return {"ok": True, "path": str(p), "total_lines": len(text), "lines": tail}


def _find_ffmpeg() -> str | None:
    ff = shutil.which("ffmpeg")
    if ff:
        return ff
    winget_root = LOCALAPPDATA / "Microsoft" / "WinGet" / "Packages"
    if winget_root.is_dir():
        for cand in winget_root.rglob("ffmpeg.exe"):
            return str(cand)
    return None


def record_clip(
    name: str | None = None,
    duration_s: float = 4.5,
    fps: int = 16,
    width: int = 800,
    keep_mp4: bool = False,
    during_steps: list[dict[str, Any]] | None = None,
) -> dict[str, Any]:
    """Record a smooth GIF (and optional MP4) of the game window with ZERO focus steal via ffmpeg gdigrab."""
    ffmpeg = _find_ffmpeg()
    if not ffmpeg:
        return {"ok": False, "error": "ffmpeg not found in PATH or WinGet packages"}
    hwnd = find_game_window()
    if not hwnd:
        return {"ok": False, "error": "game window not found"}

    # Determine whether the game process sits unobstructed on a secondary Parsec virtual display
    # within the CURRENT Windows virtual desktop (monitors can sleep/disconnect mid-session).
    vscr_x = int(ctypes.windll.user32.GetSystemMetrics(76))  # SM_XVIRTUALSCREEN
    vscr_y = int(ctypes.windll.user32.GetSystemMetrics(77))  # SM_YVIRTUALSCREEN
    vscr_w = int(ctypes.windll.user32.GetSystemMetrics(78))  # SM_CXVIRTUALSCREEN
    vscr_h = int(ctypes.windll.user32.GetSystemMetrics(79))  # SM_CYVIRTUALSCREEN

    def _rect_inside_vscreen(r: tuple[int, int, int, int]) -> bool:
        return (
            r[0] >= vscr_x and r[1] >= vscr_y
            and r[2] <= vscr_x + vscr_w and r[3] <= vscr_y + vscr_h
            and (r[2] - r[0]) >= 16 and (r[3] - r[1]) >= 16
        )

    def _has_secondary_monitor() -> bool:
        try:
            return len(win32api.EnumDisplayMonitors()) > 1
        except Exception:
            return False

    use_gdigrab = False
    if _has_secondary_monitor():
        if not is_window_on_virtual_display(hwnd):
            vdd = get_vdd_state()
            if vdd and isinstance(vdd.get("bounds"), (list, tuple)) and len(vdd["bounds"]) == 4:
                vx, vy, vw, vh = [int(v) for v in vdd["bounds"]]
                if _rect_inside_vscreen((vx, vy, vx + vw, vy + vh)):
                    try:
                        win32gui.SetWindowPos(hwnd, 0, vx, vy, vw, vh, 0x0004 | 0x0010)
                        time.sleep(0.15)
                    except Exception:
                        pass
        cand_bbox = get_client_screen_rect(hwnd)
        if is_window_on_virtual_display(hwnd) and _rect_inside_vscreen(cand_bbox):
            use_gdigrab = True

    bbox = get_client_screen_rect(hwnd)
    w = bbox[2] - bbox[0]
    h = bbox[3] - bbox[1]
    if w < 16 or h < 16:
        bbox = win32gui.GetWindowRect(hwnd)
        w = bbox[2] - bbox[0]
        h = bbox[3] - bbox[1]
    # libx264 requires even dimensions
    w = (w // 2) * 2
    h = (h // 2) * 2
    if w < 16 or h < 16:
        return {"ok": False, "error": f"invalid game window bounds: {bbox}"}

    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    if not name:
        name = f"clip_{int(time.time() * 1000)}.gif"
    out_path = Path(name)
    if not out_path.is_absolute():
        out_path = SHOTS_DIR / out_path
    if out_path.suffix.lower() not in (".gif", ".mp4"):
        out_path = out_path.with_suffix(".gif")
    out_path.parent.mkdir(parents=True, exist_ok=True)

    want_gif = out_path.suffix.lower() == ".gif"
    mp4_path = out_path.with_suffix(".mp4") if want_gif else out_path
    pal_path = out_path.with_name(out_path.stem + "_palette.png")

    dur = max(0.5, min(float(duration_s), 30.0))
    cap_fps = max(8, min(int(fps), 30))
    out_w = max(320, min(int(width), 1280))
    out_w = (out_w // 2) * 2

    CREATE_NO_WINDOW = 0x08000000
    during_res: dict[str, Any] | None = None
    capture_backend = "gdigrab_vdd"

    if use_gdigrab:
        cmd_cap = [
            ffmpeg, "-y",
            "-f", "gdigrab",
            "-framerate", str(cap_fps),
            "-offset_x", str(bbox[0]),
            "-offset_y", str(bbox[1]),
            "-video_size", f"{w}x{h}",
            "-draw_mouse", "0",
            "-t", f"{dur:.2f}",
            "-i", "desktop",
            "-c:v", "libx264",
            "-preset", "ultrafast",
            "-pix_fmt", "yuv420p",
            "-crf", "20",
            str(mp4_path),
        ]

        proc = subprocess.Popen(
            cmd_cap,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            creationflags=CREATE_NO_WINDOW,
        )

        if during_steps:
            # Give ffmpeg ~150ms to grab its first frame before firing triggered actions
            time.sleep(0.15)
            during_res = run_scenario(during_steps)

        try:
            _, stderr_b = proc.communicate(timeout=dur + 20.0)
        except subprocess.TimeoutExpired:
            proc.kill()
            return {"ok": False, "error": "ffmpeg capture timed out"}

        if proc.returncode != 0 or not mp4_path.is_file():
            err_txt = (stderr_b or b"").decode("utf-8", errors="replace")[-400:]
            return {"ok": False, "error": f"ffmpeg capture failed (rc={proc.returncode}): {err_txt}"}
    else:
        # Zero-focus direct window capture (works even when the game process is covered behind IDE/desktop!)
        import threading
        first_im = _capture_window_printwindow(hwnd)
        use_wgc_fb = False
        if first_im is None or _is_nearly_black(first_im):
            first_im = _capture_window_wgc(hwnd)
            use_wgc_fb = True
        if first_im is None or _is_nearly_black(first_im):
            return {"ok": False, "error": "zero-focus PrintWindow/WGC capture failed for record_clip"}
        capture_backend = "wgc_window" if use_wgc_fb else "printwindow"
        fw, fh = first_im.size
        fw = (fw // 2) * 2
        fh = (fh // 2) * 2
        if (fw, fh) != first_im.size:
            first_im = first_im.crop((0, 0, fw, fh))

        frames_bytes: list[bytes] = [first_im.convert("RGB").tobytes()]
        during_box: dict[str, Any] = {}
        during_thread: threading.Thread | None = None
        if during_steps:
            def _run_during() -> None:
                time.sleep(0.15)
                during_box["res"] = run_scenario(during_steps)
            during_thread = threading.Thread(target=_run_during, daemon=True)
            during_thread.start()

        t_start = time.monotonic()
        period = 1.0 / float(cap_fps)
        next_t = t_start + period
        while time.monotonic() - t_start < dur:
            now = time.monotonic()
            if now < next_t:
                time.sleep(min(next_t - now, 0.02))
                continue
            next_t = max(next_t + period, time.monotonic())
            im = _capture_window_wgc(hwnd) if use_wgc_fb else _capture_window_printwindow(hwnd)
            if im is None:
                continue
            if im.size != (fw, fh):
                im = im.resize((fw, fh), Image.Resampling.BILINEAR)
            frames_bytes.append(im.convert("RGB").tobytes())

        if during_thread is not None:
            during_thread.join(timeout=15.0)
            during_res = during_box.get("res")

        elapsed = max(0.25, time.monotonic() - t_start)
        actual_fps = max(4.0, min(float(cap_fps), len(frames_bytes) / elapsed))
        cap_fps = max(6, int(round(actual_fps)))
        cmd_raw = [
            ffmpeg, "-y",
            "-f", "rawvideo",
            "-vcodec", "rawvideo",
            "-pix_fmt", "rgb24",
            "-s", f"{fw}x{fh}",
            "-r", f"{actual_fps:.2f}",
            "-i", "-",
            "-c:v", "libx264",
            "-preset", "ultrafast",
            "-pix_fmt", "yuv420p",
            "-crf", "20",
            str(mp4_path),
        ]
        proc = subprocess.Popen(
            cmd_raw,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            creationflags=CREATE_NO_WINDOW,
        )
        assert proc.stdin is not None
        for fb in frames_bytes:
            proc.stdin.write(fb)
        proc.stdin.close()
        try:
            _, stderr_b = proc.communicate(timeout=30.0)
        except subprocess.TimeoutExpired:
            proc.kill()
            return {"ok": False, "error": "ffmpeg rawvideo encode timed out"}
        if proc.returncode != 0 or not mp4_path.is_file():
            err_txt = (stderr_b or b"").decode("utf-8", errors="replace")[-400:]
            return {"ok": False, "error": f"ffmpeg rawvideo encode failed (rc={proc.returncode}): {err_txt}"}

    if want_gif:
        vf_base = f"fps={cap_fps},scale={out_w}:-1:flags=lanczos"
        r1 = subprocess.run(
            [ffmpeg, "-y", "-i", str(mp4_path), "-vf", f"{vf_base},palettegen=stats_mode=diff", str(pal_path)],
            capture_output=True, timeout=30, creationflags=CREATE_NO_WINDOW,
        )
        if r1.returncode != 0 or not pal_path.is_file():
            return {"ok": False, "error": f"ffmpeg palettegen failed: {r1.stderr.decode('utf-8', errors='replace')[-300:]}"}
        r2 = subprocess.run(
            [
                ffmpeg, "-y", "-i", str(mp4_path), "-i", str(pal_path),
                "-lavfi", f"{vf_base} [x]; [x][1:v] paletteuse=dither=sierra2_4a",
                "-loop", "0",
                str(out_path),
            ],
            capture_output=True, timeout=45, creationflags=CREATE_NO_WINDOW,
        )
        try:
            pal_path.unlink(missing_ok=True)
        except Exception:
            pass
        if r2.returncode != 0 or not out_path.is_file():
            return {"ok": False, "error": f"ffmpeg paletteuse failed: {r2.stderr.decode('utf-8', errors='replace')[-300:]}"}
        if not keep_mp4:
            try:
                mp4_path.unlink(missing_ok=True)
            except Exception:
                pass

    out: dict[str, Any] = {
        "ok": True,
        "path": str(out_path),
        "bytes": out_path.stat().st_size,
        "duration_s": dur,
        "fps": cap_fps,
        "width": out_w,
        "bbox": list(bbox),
    }
    if want_gif and keep_mp4 and mp4_path.is_file():
        out["mp4_path"] = str(mp4_path)
    if during_res is not None:
        out["during"] = during_res
    return out


# =============================================================================
#  Direct Drift-Free MCP Camera Framing & Native DoF Autofocus
# =============================================================================

def list_peds() -> dict[str, Any]:
    """List player + nearby living human NPCs with unique 128-bit IDs and live head/pelvis world coords."""
    return pipe_command("PEDS")


def cam_frame(
    ped1: str = "player",
    ped2: str | None = None,
    part: str = "auto",
    part2: str | None = None,
    bias: float = 0.5,
    dist: float = 0.0,
    azimuth: float = 0.0,
    elev: float = 12.0,
    fov: float = 40.0,
    roll: float = 0.0,
    world_az: bool = False,
    off_x: float = 0.0,
    off_y: float = 0.0,
    off_z: float = 0.0,
    track: str = "aim",
    focus: str = "auto",
    focus_dist: float = 0.0,
    dof: float | None = None,
    near_clip: float = 0.04,
    avoid_wall: bool = True,
) -> dict[str, Any]:
    """Aim a drift-free scripted camera directly at 1 or 2 specified characters (or body parts) with native DoF autofocus."""
    parts = [
        "CAM_FRAME",
        f"ped1={ped1}",
        f"part={part}",
        f"bias={float(bias):.3f}",
        f"dist={float(dist):.3f}",
        f"azimuth={float(azimuth):.2f}",
        f"elev={float(elev):.2f}",
        f"fov={float(fov):.2f}",
        f"roll={float(roll):.2f}",
        f"world_az={1 if world_az else 0}",
        f"off_x={float(off_x):.3f}",
        f"off_y={float(off_y):.3f}",
        f"off_z={float(off_z):.3f}",
        f"track={track}",
        f"focus={focus}",
        f"near_clip={float(near_clip):.3f}",
        f"avoid_wall={1 if avoid_wall else 0}",
    ]
    if ped2 is not None and str(ped2).strip() != "":
        parts.append(f"ped2={ped2}")
    if part2 is not None and str(part2).strip() != "":
        parts.append(f"part2={part2}")
    if float(focus_dist) > 0.0:
        parts.append(f"focus_dist={float(focus_dist):.3f}")
    if dof is not None:
        parts.append(f"dof={float(dof):.3f}")
    return pipe_command(" ".join(parts))


def cam_set(
    x: float,
    y: float,
    z: float,
    tx: float | None = None,
    ty: float | None = None,
    tz: float | None = None,
    yaw: float = 0.0,
    pitch: float = 0.0,
    roll: float = 0.0,
    fov: float = 40.0,
    focus: str = "auto",
    focus_dist: float = 0.0,
    dof: float | None = None,
    near_clip: float = 0.04,
) -> dict[str, Any]:
    """Place the drift-free MCP camera at exact world coords looking at (tx,ty,tz) or (yaw,pitch) with DoF control."""
    parts = [
        "CAM_SET",
        f"x={float(x):.4f}",
        f"y={float(y):.4f}",
        f"z={float(z):.4f}",
        f"fov={float(fov):.2f}",
        f"roll={float(roll):.2f}",
        f"focus={focus}",
        f"near_clip={float(near_clip):.3f}",
    ]
    if tx is not None and ty is not None and tz is not None:
        parts.extend([f"tx={float(tx):.4f}", f"ty={float(ty):.4f}", f"tz={float(tz):.4f}"])
    else:
        parts.extend([f"yaw={float(yaw):.2f}", f"pitch={float(pitch):.2f}"])
    if float(focus_dist) > 0.0:
        parts.append(f"focus_dist={float(focus_dist):.3f}")
    if dof is not None:
        parts.append(f"dof={float(dof):.3f}")
    return pipe_command(" ".join(parts))


def cam_sweep(
    mode: str = "yaw",
    amp: float = 9.0,
    freq: float = 1.15,
    duration_s: float = 3.0,
    hz: float = 30.0,
    x: float | None = None,
    y: float | None = None,
    z: float | None = None,
    yaw: float | None = None,
    pitch: float | None = None,
    roll: float = 0.0,
    fov: float | None = None,
    focus: str = "sharp",
    focus_dist: float = 0.0,
    near_clip: float = 0.04,
) -> dict[str, Any]:
    """Drive smooth sinusoidal yaw/pitch shake or lateral strafe via CAM_SET at ~30 Hz (for render-sync / parallax QA)."""
    st = pipe_command("STATUS")
    mc = st.get("mcp_cam", {}) if isinstance(st, dict) else {}
    base_pos = mc.get("cam_pos") if mc.get("active") else st.get("cam_pos", [0.0, 0.0, 0.0])
    base_rot = mc.get("cam_rot_deg") if mc.get("active") else [0.0, 0.0, 0.0]
    bx = float(base_pos[0]) if x is None else float(x)
    by = float(base_pos[1]) if y is None else float(y)
    bz = float(base_pos[2]) if z is None else float(z)
    bp = float(base_rot[0]) if pitch is None else float(pitch)
    byaw = float(base_rot[2]) if yaw is None else float(yaw)
    bfov = float(mc.get("fov", st.get("cam_fov", 40.0))) if fov is None else float(fov)

    rad = math.radians(byaw)
    right_x, right_y = math.cos(rad), math.sin(rad)
    step_dt = 1.0 / max(1.0, float(hz))
    t0 = time.perf_counter()
    calls = 0
    while True:
        elapsed = time.perf_counter() - t0
        if elapsed >= float(duration_s):
            break
        s = math.sin(2.0 * math.pi * float(freq) * elapsed)
        cx, cy, cz, cyaw, cpitch = bx, by, bz, byaw, bp
        if mode == "yaw":
            cyaw = byaw + float(amp) * s
        elif mode == "pitch":
            cpitch = bp + float(amp) * s
        elif mode == "strafe":
            cx = bx + right_x * float(amp) * s
            cy = by + right_y * float(amp) * s
        cam_set(cx, cy, cz, yaw=cyaw, pitch=cpitch, roll=roll, fov=bfov,
                focus=focus, focus_dist=focus_dist, near_clip=near_clip)
        calls += 1
        nxt = t0 + calls * step_dt
        rem = nxt - time.perf_counter()
        if rem > 0.0:
            time.sleep(rem)
    cam_set(bx, by, bz, yaw=byaw, pitch=bp, roll=roll, fov=bfov,
            focus=focus, focus_dist=focus_dist, near_clip=near_clip)
    total_s = time.perf_counter() - t0
    return {"ok": True, "mode": mode, "calls": calls, "duration_s": round(total_s, 3),
            "actual_hz": round(calls / max(total_s, 1e-3), 1)}


def cam_focus(
    mode: str = "auto",
    ped1: str | None = None,
    ped2: str | None = None,
    part: str | None = None,
    part2: str | None = None,
    focus_dist: float | None = None,
    dof: float | None = None,
) -> dict[str, Any]:
    """Adjust live DoF autofocus target, distance, or bokeh strength on the active MCP camera."""
    parts = ["CAM_FOCUS", f"mode={mode}"]
    if ped1 is not None and str(ped1).strip() != "":
        parts.append(f"ped1={ped1}")
    if ped2 is not None and str(ped2).strip() != "":
        parts.append(f"ped2={ped2}")
    if part is not None and str(part).strip() != "":
        parts.append(f"part={part}")
    if part2 is not None and str(part2).strip() != "":
        parts.append(f"part2={part2}")
    if focus_dist is not None:
        parts.append(f"focus_dist={float(focus_dist):.3f}")
    if dof is not None:
        parts.append(f"dof={float(dof):.3f}")
    return pipe_command(" ".join(parts))


def cam_release() -> dict[str, Any]:
    """Release the MCP camera and cleanly restore normal game/mod camera control."""
    return pipe_command("CAM_RELEASE")


def probe_point(
    x: float | None = None,
    y: float | None = None,
    z: float | None = None,
    radius: float = 4.5,
) -> dict[str, Any]:
    """Inspect terrain (ground Z, normal, slope, roughness/curbs), 8-ray obstacle/vehicle radar, open sky, direct sun vs shadow, and lighting at a point (defaults to player pos)."""
    parts = ["PROBE_POINT", f"radius={float(radius):.2f}"]
    if x is not None:
        parts.append(f"x={float(x):.3f}")
    if y is not None:
        parts.append(f"y={float(y):.3f}")
    if z is not None:
        parts.append(f"z={float(z):.3f}")
    return pipe_command(" ".join(parts))


def scan_area(
    x: float | None = None,
    y: float | None = None,
    radius: float = 15.0,
    step: float = 3.0,
    min_clear: float = 2.2,
    prefer_sun: bool = True,
) -> dict[str, Any]:
    """Scan surrounding terrain, vehicles, obstacles, open sky, direct sunlight, lighting level, top-5 clean spots, and a compact ASCII map with zero screenshots."""
    parts = [
        "SCAN_AREA",
        f"radius={float(radius):.2f}",
        f"step={float(step):.2f}",
        f"min_clear={float(min_clear):.2f}",
        f"prefer_sun={1 if prefer_sun else 0}",
    ]
    if x is not None:
        parts.append(f"x={float(x):.3f}")
    if y is not None:
        parts.append(f"y={float(y):.3f}")
    return pipe_command(" ".join(parts))


def find_spot(
    radius: float = 18.0,
    step: float = 2.5,
    min_clear: float = 2.2,
    prefer_sun: bool = True,
    tp: bool = True,
    face_sun: bool = True,
    x: float | None = None,
    y: float | None = None,
) -> dict[str, Any]:
    """Find the best flat, obstacle/vehicle-free, sunlit spot nearby and optionally teleport the player there facing the sun."""
    parts = [
        "FIND_SPOT",
        f"radius={float(radius):.2f}",
        f"step={float(step):.2f}",
        f"min_clear={float(min_clear):.2f}",
        f"prefer_sun={1 if prefer_sun else 0}",
        f"tp={1 if tp else 0}",
        f"face_sun={1 if face_sun else 0}",
    ]
    if x is not None:
        parts.append(f"x={float(x):.3f}")
    if y is not None:
        parts.append(f"y={float(y):.3f}")
    return pipe_command(" ".join(parts))


def set_time(hour: int, minute: int = 0, second: int = 0, lock: bool = False) -> dict[str, Any]:
    """Set GTA VI in-game clock (0-23h, 0-59m, 0-59s) and optionally lock it via safe periodic refresh (no PAUSE_CLOCK crash)."""
    return pipe_command(f"SET_TIME {int(hour)} {int(minute)} {int(second)} {1 if lock else 0}")


def set_weather(weather: str = "EXTRASUNNY") -> dict[str, Any]:
    """Set GTA VI weather immediately (e.g. EXTRASUNNY, CLEAR, CLOUDS, OVERCAST, RAIN, THUNDER, FOGGY, or 0xHASH)."""
    return pipe_command(f"SET_WEATHER {str(weather).strip()}")


# =============================================================================
#  Batch Scenario Runner (multiple actions in 1 call -> minimal tokens)
# =============================================================================

def run_scenario(steps: list[dict[str, Any]]) -> dict[str, Any]:
    global _IN_SCENARIO_DEPTH
    err, lock_owner, auto_acq = ensure_lock_access(
        auto_acquire=True,
        reason="run_scenario",
        pid_bound=True,
    )
    if err:
        return err
    _IN_SCENARIO_DEPTH += 1
    try:
        with _LockHeartbeatGuard(lock_owner):
            return _run_scenario_impl(steps)
    finally:
        _IN_SCENARIO_DEPTH -= 1
        if auto_acq and lock_owner:
            lock_release(owner=lock_owner)


def _run_scenario_impl(steps: list[dict[str, Any]]) -> dict[str, Any]:
    results = []
    for idx, step in enumerate(steps):
        act = str(step.get("action", "")).lower()
        res: dict[str, Any]
        if act == "start":
            res = start_game(
                timeout_s=int(step.get("timeout_s", 180)),
                auto_enter=bool(step.get("auto_enter", True)),
                wait_ingame=bool(step.get("wait_ingame", True)),
            )
        elif act == "stop":
            res = stop_game()
        elif act == "status":
            res = pipe_command("STATUS")
        elif act == "peds":
            res = list_peds()
        elif act == "cam_frame":
            res = cam_frame(
                ped1=str(step.get("ped1", "player")),
                ped2=step.get("ped2"),
                part=str(step.get("part", "auto")),
                part2=step.get("part2"),
                bias=float(step.get("bias", 0.5)),
                dist=float(step.get("dist", 0.0)),
                azimuth=float(step.get("azimuth", 0.0)),
                elev=float(step.get("elev", 12.0)),
                fov=float(step.get("fov", 40.0)),
                roll=float(step.get("roll", 0.0)),
                world_az=bool(step.get("world_az", False)),
                off_x=float(step.get("off_x", 0.0)),
                off_y=float(step.get("off_y", 0.0)),
                off_z=float(step.get("off_z", 0.0)),
                track=str(step.get("track", "aim")),
                focus=str(step.get("focus", "auto")),
                focus_dist=float(step.get("focus_dist", 0.0)),
                dof=step.get("dof"),
                near_clip=float(step.get("near_clip", 0.04)),
                avoid_wall=bool(step.get("avoid_wall", True)),
            )
        elif act == "cam_set":
            res = cam_set(
                x=float(step["x"]),
                y=float(step["y"]),
                z=float(step["z"]),
                tx=step.get("tx"),
                ty=step.get("ty"),
                tz=step.get("tz"),
                yaw=float(step.get("yaw", 0.0)),
                pitch=float(step.get("pitch", 0.0)),
                roll=float(step.get("roll", 0.0)),
                fov=float(step.get("fov", 40.0)),
                focus=str(step.get("focus", "auto")),
                focus_dist=float(step.get("focus_dist", 0.0)),
                dof=step.get("dof"),
                near_clip=float(step.get("near_clip", 0.04)),
            )
        elif act == "cam_sweep":
            res = cam_sweep(
                mode=str(step.get("mode", "yaw")),
                amp=float(step.get("amp", 9.0)),
                freq=float(step.get("freq", 1.15)),
                duration_s=float(step.get("duration_s", 3.0)),
                hz=float(step.get("hz", 30.0)),
                x=step.get("x"),
                y=step.get("y"),
                z=step.get("z"),
                yaw=step.get("yaw"),
                pitch=step.get("pitch"),
                roll=float(step.get("roll", 0.0)),
                fov=step.get("fov"),
                focus=str(step.get("focus", "sharp")),
                focus_dist=float(step.get("focus_dist", 0.0)),
                near_clip=float(step.get("near_clip", 0.04)),
            )
        elif act == "cam_focus":
            res = cam_focus(
                mode=str(step.get("mode", step.get("focus", "auto"))),
                ped1=step.get("ped1"),
                ped2=step.get("ped2"),
                part=step.get("part"),
                part2=step.get("part2"),
                focus_dist=step.get("focus_dist"),
                dof=step.get("dof"),
            )
        elif act == "cam_release":
            res = cam_release()
        elif act == "probe_point":
            res = probe_point(
                x=step.get("x"), y=step.get("y"), z=step.get("z"),
                radius=float(step.get("radius", 4.5)),
            )
        elif act == "scan_area":
            res = scan_area(
                x=step.get("x"), y=step.get("y"),
                radius=float(step.get("radius", 15.0)),
                step=float(step.get("step", 3.0)),
                min_clear=float(step.get("min_clear", 2.2)),
                prefer_sun=bool(step.get("prefer_sun", True)),
            )
        elif act == "find_spot":
            res = find_spot(
                radius=float(step.get("radius", 18.0)),
                step=float(step.get("step", 2.5)),
                min_clear=float(step.get("min_clear", 2.2)),
                prefer_sun=bool(step.get("prefer_sun", True)),
                tp=bool(step.get("tp", True)),
                face_sun=bool(step.get("face_sun", True)),
                x=step.get("x"), y=step.get("y"),
            )
        elif act == "tp":
            hdg = f" {step['heading']}" if "heading" in step and step["heading"] is not None else ""
            res = pipe_command(f"TP {step['x']} {step['y']} {step['z']}{hdg}")
        elif act == "tp_rel":
            res = pipe_command(f"TP_REL {step.get('dx', 0)} {step.get('dy', 0)} {step.get('dz', 0)}")
        elif act == "bring_npc":
            res = pipe_command(f"BRING_NPC {step.get('radius', 45)} {step.get('dist', 1.5)}")
        elif act == "spawn_ped":
            res = pipe_command(f"SPAWN_PED {step['model']} {step.get('dist', 1.8)}")
        elif act == "spawn_veh":
            res = pipe_command(f"SPAWN_VEH {step['model']} {step.get('dist', 4.5)}")
        elif act == "notify":
            res = pipe_command(f"NOTIFY {step.get('text', '')}")
        elif act == "invincible":
            res = pipe_command(f"SET_INVINCIBLE {1 if step.get('on', True) else 0}")
        elif act == "freeze":
            res = pipe_command(f"FREEZE {1 if step.get('on', True) else 0}")
        elif act == "set_time":
            res = set_time(int(step.get("hour", 13)), int(step.get("minute", 0)), int(step.get("second", 0)), bool(step.get("lock", False)))
        elif act == "set_weather":
            res = set_weather(str(step.get("weather", "EXTRASUNNY")))
        elif act == "key":
            res = send_key(
                str(step["key"]),
                hold_ms=int(step.get("hold_ms", 60)),
                repeat=int(step.get("repeat", 1)),
                gap_ms=int(step.get("gap_ms", 80)),
                focus=bool(step.get("focus", False)),
            )
        elif act == "key_hold":
            res = hold_key_async(
                str(step["key"]),
                duration_ms=int(step.get("duration_ms", step.get("ms", 400))),
                wait=bool(step.get("wait", False)),
            )
        elif act == "click":
            res = send_click(
                float(step["x"]),
                float(step["y"]),
                button=str(step.get("button", "left")),
                normalized=bool(step.get("normalized", False)),
            )
        elif act == "mouse_hold":
            res = mouse_hold(
                button=str(step.get("button", "right")),
                duration_ms=int(step.get("duration_ms", step.get("ms", 1200))),
                during=step.get("during"),
            )
        elif act == "sleep":
            sec = float(step.get("seconds", step.get("s", 1.0)))
            time.sleep(max(0.0, sec))
            res = {"ok": True, "slept_s": sec}
        elif act == "shot":
            res = take_screenshot(
                name=step.get("name"),
                max_width=int(step.get("max_width", step.get("width", 1280))),
                quality=int(step.get("quality", 85)),
                overlay=bool(step.get("overlay", True)),
            )
        elif act == "record_clip":
            res = record_clip(
                name=step.get("name"),
                duration_s=float(step.get("duration", step.get("duration_s", 4.5))),
                fps=int(step.get("fps", 16)),
                width=int(step.get("width", 800)),
                keep_mp4=bool(step.get("keep_mp4", False)),
                during_steps=step.get("during"),
            )
        elif act == "logs":
            res = read_logs(
                which=str(step.get("which", "vicehook")),
                lines=int(step.get("lines", 30)),
                grep=str(step.get("grep", "")),
            )
        elif act == "measure_fps":
            dur_ms = int(step.get("duration_ms", int(float(step.get("seconds", 2.5)) * 1000)))
            res = pipe_command(f"MEASURE_FPS {dur_ms}", timeout_ms=max(8000, dur_ms + 5000))
        elif act == "reload":
            res = reload_plugins()
        else:
            res = {"ok": False, "error": f"unknown scenario action: {act}"}

        results.append({"step": idx, "action": act, **res})
        if not res.get("ok") and step.get("stop_on_error", True):
            return {"ok": False, "failed_step": idx, "results": results}

    return {"ok": True, "results": results}


# =============================================================================
#  CLI Entrypoint
# =============================================================================

def main() -> int:
    ap = argparse.ArgumentParser(description="GTA VI automation controller")
    ap.add_argument("--owner", default=os.environ.get("GAME_LOCK_OWNER"), help="Exclusive session lock owner ID (or set GAME_LOCK_OWNER)")
    ap.add_argument("--wait-lock", type=float, default=float(os.environ.get("GAME_LOCK_WAIT", "0")), help="Seconds to wait in queue if another QA session holds the game lock")
    ap.add_argument("--reason", default="", help="Optional human-readable reason recorded in the session lock")
    sub = ap.add_subparsers(dest="cmd", required=True)

    sub.add_parser("lock-status", help="Inspect current global game exclusive session lock")
    p_la = sub.add_parser("lock-acquire", help="Acquire (or wait for) the global game exclusive session lock")
    p_la.add_argument("--owner", dest="la_owner", required=True, help="Unique owner ID (e.g. task/subagent ID)")
    p_la.add_argument("--wait", type=float, default=300.0, help="Max seconds to wait in queue (default 300)")
    p_la.add_argument("--ttl", type=float, default=DEFAULT_LOCK_TTL_S, help="Lease TTL in seconds (auto-refreshed on every command)")
    p_la.add_argument("--reason", dest="la_reason", default="", help="Description of what this QA session is testing")
    p_la.add_argument("--force", action="store_true", help="Force-steal an existing lock (only if previous owner was killed)")
    p_lr = sub.add_parser("lock-release", help="Release the global game exclusive session lock")
    p_lr.add_argument("--owner", dest="lr_owner", default=None, help="Owner ID that holds the lock")
    p_lr.add_argument("--force", action="store_true", help="Force-release regardless of owner")

    p_start = sub.add_parser("start", help="Launch the game process, pass menu, wait until in-game")
    p_start.add_argument("--timeout", type=int, default=180)
    p_start.add_argument("--no-enter", action="store_true")
    p_start.add_argument("--no-wait-ingame", action="store_true")

    sub.add_parser("stop", help="Close the game process cleanly")
    sub.add_parser("status", help="Query in-game status via GameMCPBridge")
    sub.add_parser("peds", help="List player and nearby peds with unique 128-bit IDs and live head/pelvis coords")
    sub.add_parser("reload", help="Hot-reload ViceHook .asi plugins")

    p_cf = sub.add_parser("cam-frame", help="Aim drift-free MCP camera at 1 or 2 characters with native DoF autofocus")
    p_cf.add_argument("--ped1", default="player")
    p_cf.add_argument("--ped2", default=None)
    p_cf.add_argument("--part", default="auto")
    p_cf.add_argument("--part2", default=None)
    p_cf.add_argument("--bias", type=float, default=0.5)
    p_cf.add_argument("--dist", type=float, default=0.0)
    p_cf.add_argument("--azimuth", type=float, default=0.0)
    p_cf.add_argument("--elev", type=float, default=12.0)
    p_cf.add_argument("--fov", type=float, default=40.0)
    p_cf.add_argument("--roll", type=float, default=0.0)
    p_cf.add_argument("--world-az", action="store_true")
    p_cf.add_argument("--off-x", type=float, default=0.0)
    p_cf.add_argument("--off-y", type=float, default=0.0)
    p_cf.add_argument("--off-z", type=float, default=0.0)
    p_cf.add_argument("--track", choices=["static", "aim", "full"], default="aim")
    p_cf.add_argument("--focus", choices=["auto", "sharp", "bokeh", "manual"], default="auto")
    p_cf.add_argument("--focus-dist", type=float, default=0.0)
    p_cf.add_argument("--dof", type=float, default=None)
    p_cf.add_argument("--near-clip", type=float, default=0.04)
    p_cf.add_argument("--no-avoid-wall", action="store_true")

    p_cs = sub.add_parser("cam-set", help="Place drift-free MCP camera at exact world coords + DoF")
    p_cs.add_argument("x", type=float)
    p_cs.add_argument("y", type=float)
    p_cs.add_argument("z", type=float)
    p_cs.add_argument("--tx", type=float, default=None)
    p_cs.add_argument("--ty", type=float, default=None)
    p_cs.add_argument("--tz", type=float, default=None)
    p_cs.add_argument("--yaw", type=float, default=0.0)
    p_cs.add_argument("--pitch", type=float, default=0.0)
    p_cs.add_argument("--roll", type=float, default=0.0)
    p_cs.add_argument("--fov", type=float, default=40.0)
    p_cs.add_argument("--focus", choices=["auto", "sharp", "bokeh", "manual"], default="auto")
    p_cs.add_argument("--focus-dist", type=float, default=0.0)
    p_cs.add_argument("--dof", type=float, default=None)

    p_cfoc = sub.add_parser("cam-focus", help="Update DoF autofocus target/distance/strength on active MCP camera")
    p_cfoc.add_argument("--mode", choices=["auto", "sharp", "bokeh", "manual"], default="auto")
    p_cfoc.add_argument("--ped1", default=None)
    p_cfoc.add_argument("--ped2", default=None)
    p_cfoc.add_argument("--part", default=None)
    p_cfoc.add_argument("--part2", default=None)
    p_cfoc.add_argument("--focus-dist", type=float, default=None)
    p_cfoc.add_argument("--dof", type=float, default=None)

    sub.add_parser("cam-release", help="Release MCP camera and restore normal game camera")

    p_pp = sub.add_parser("probe-point", help="Inspect terrain, 8-ray obstacles/vehicles, open sky, direct sun & lighting at a point")
    p_pp.add_argument("--x", type=float, default=None)
    p_pp.add_argument("--y", type=float, default=None)
    p_pp.add_argument("--z", type=float, default=None)
    p_pp.add_argument("--radius", type=float, default=4.5)

    p_sa = sub.add_parser("scan-area", help="Scan terrain, vehicles, obstacles, sunlight, best flat spots & ASCII map around player")
    p_sa.add_argument("--x", type=float, default=None)
    p_sa.add_argument("--y", type=float, default=None)
    p_sa.add_argument("--radius", type=float, default=15.0)
    p_sa.add_argument("--step", type=float, default=3.0)
    p_sa.add_argument("--min-clear", type=float, default=2.2)
    p_sa.add_argument("--no-prefer-sun", action="store_true")

    p_fs = sub.add_parser("find-spot", help="Find best flat, vehicle-free sunlit spot and teleport there facing the sun")
    p_fs.add_argument("--x", type=float, default=None)
    p_fs.add_argument("--y", type=float, default=None)
    p_fs.add_argument("--radius", type=float, default=18.0)
    p_fs.add_argument("--step", type=float, default=2.5)
    p_fs.add_argument("--min-clear", type=float, default=2.2)
    p_fs.add_argument("--no-prefer-sun", action="store_true")
    p_fs.add_argument("--no-tp", action="store_true")
    p_fs.add_argument("--no-face-sun", action="store_true")

    p_dep = sub.add_parser("deploy", help="Deploy an .asi mod (hot-reload or restart)")
    p_dep.add_argument("asi_path")
    p_dep.add_argument("--mode", choices=["hot", "restart"], default="hot")
    p_dep.add_argument("--no-start", action="store_true")

    p_tp = sub.add_parser("tp", help="Teleport player to x y z [heading]")
    p_tp.add_argument("x", type=float)
    p_tp.add_argument("y", type=float)
    p_tp.add_argument("z", type=float)
    p_tp.add_argument("heading", type=float, nargs="?", default=None)

    p_tpr = sub.add_parser("tp-rel", help="Relative teleport dx dy dz")
    p_tpr.add_argument("dx", type=float)
    p_tpr.add_argument("dy", type=float)
    p_tpr.add_argument("dz", type=float)

    p_npc = sub.add_parser("bring-npc", help="Teleport nearest living NPC in front of player")
    p_npc.add_argument("--radius", type=float, default=45.0)
    p_npc.add_argument("--dist", type=float, default=1.5)

    p_sp = sub.add_parser("spawn-ped", help="Spawn ped by model name or 64-bit hex key")
    p_sp.add_argument("model")
    p_sp.add_argument("--dist", type=float, default=1.8)

    p_sv = sub.add_parser("spawn-veh", help="Spawn vehicle by model name or 64-bit hex key")
    p_sv.add_argument("model")
    p_sv.add_argument("--dist", type=float, default=4.5)

    p_nt = sub.add_parser("notify", help="Show ViceHook notification in-game")
    p_nt.add_argument("text")

    p_key = sub.add_parser("key", help="Send key press to the game process (background by default)")
    p_key.add_argument("combo")
    p_key.add_argument("--hold-ms", type=int, default=60)
    p_key.add_argument("--repeat", type=int, default=1)
    p_key.add_argument("--gap-ms", type=int, default=80)
    p_key.add_argument("--focus", action="store_true", help="Focus window and use SendInput instead of background PostMessage")

    p_kh = sub.add_parser("key-hold", help="Hold a key asynchronously via NtUserGetAsyncKeyState hook (zero focus steal; FreeCam WASD/Arrows)")
    p_kh.add_argument("key", help="Key name (w, a, s, d, q, e, left, right, up, down, shift, alt, or 'clear')")
    p_kh.add_argument("--ms", type=int, default=400)
    p_kh.add_argument("--wait", action="store_true")

    p_clk = sub.add_parser("click", help="Click inside game window")
    p_clk.add_argument("x", type=float)
    p_clk.add_argument("y", type=float)
    p_clk.add_argument("--button", choices=["left", "right"], default="left")
    p_clk.add_argument("--normalized", action="store_true")

    p_shot = sub.add_parser("shot", help="Capture game window screenshot (zero-focus background capture by default)")
    p_shot.add_argument("name", nargs="?", default=None)
    p_shot.add_argument("--width", type=int, default=1280)
    p_shot.add_argument("--quality", type=int, default=85)
    p_shot.add_argument("--focus", action="store_true")
    p_shot.add_argument("--no-overlay", action="store_true", help="Skip ViceHookOverlay compositing for clean 3D-only captures")

    p_clip = sub.add_parser("record-clip", help="Record GIF/MP4 clip of game window via ffmpeg gdigrab (zero focus steal)")
    p_clip.add_argument("name", nargs="?", default=None)
    p_clip.add_argument("--duration", type=float, default=4.5)
    p_clip.add_argument("--fps", type=int, default=16)
    p_clip.add_argument("--width", type=int, default=800)
    p_clip.add_argument("--keep-mp4", action="store_true")

    p_log = sub.add_parser("logs", help="Tail ViceHook.log or game_last.log")
    p_log.add_argument("--which", choices=["vicehook", "runner", "launcher"], default="vicehook")
    p_log.add_argument("--lines", type=int, default=40)
    p_log.add_argument("--grep", default="")

    p_run = sub.add_parser("run", help="Run a JSON scenario file")
    p_run.add_argument("scenario_json")

    p_st = sub.add_parser("set-time", help="Set in-game clock (optionally lock it without PAUSE_CLOCK crash)")
    p_st.add_argument("hour", type=int)
    p_st.add_argument("minute", type=int, nargs="?", default=0)
    p_st.add_argument("--second", type=int, default=0)
    p_st.add_argument("--lock", action="store_true")

    p_sw = sub.add_parser("set-weather", help="Set in-game weather (e.g. EXTRASUNNY, CLEAR, RAIN)")
    p_sw.add_argument("weather", default="EXTRASUNNY")

    ns = ap.parse_args()
    set_lock_context(owner=ns.owner, wait_lock_s=ns.wait_lock, reason=ns.reason)

    READ_ONLY_CMDS = {"status", "peds", "logs", "probe-point", "scan-area", "lock-status", "lock-acquire", "lock-release"}
    if ns.cmd not in READ_ONLY_CMDS and ns.cmd not in {"start", "stop", "deploy", "run"}:
        err, _lo, _ = ensure_lock_access(auto_acquire=False)
        if err:
            print(json.dumps(err, ensure_ascii=False))
            return 1

    if ns.cmd == "lock-status":
        res = lock_status()
    elif ns.cmd == "lock-acquire":
        res = lock_acquire(
            owner=ns.la_owner,
            reason=ns.la_reason or ns.reason,
            ttl_s=ns.ttl,
            wait_s=ns.wait,
            pid_bound=False,
            force=ns.force,
        )
    elif ns.cmd == "lock-release":
        res = lock_release(owner=ns.lr_owner or ns.owner, force=ns.force)
    elif ns.cmd == "start":
        res = start_game(ns.timeout, auto_enter=not ns.no_enter, wait_ingame=not ns.no_wait_ingame)
    elif ns.cmd == "stop":
        res = stop_game()
    elif ns.cmd == "status":
        res = pipe_command("STATUS")
    elif ns.cmd == "peds":
        res = list_peds()
    elif ns.cmd == "cam-frame":
        res = cam_frame(
            ped1=ns.ped1, ped2=ns.ped2, part=ns.part, part2=ns.part2,
            bias=ns.bias, dist=ns.dist, azimuth=ns.azimuth, elev=ns.elev,
            fov=ns.fov, roll=ns.roll, world_az=ns.world_az,
            off_x=ns.off_x, off_y=ns.off_y, off_z=ns.off_z,
            track=ns.track, focus=ns.focus, focus_dist=ns.focus_dist,
            dof=ns.dof, near_clip=ns.near_clip, avoid_wall=not ns.no_avoid_wall,
        )
    elif ns.cmd == "cam-set":
        res = cam_set(
            ns.x, ns.y, ns.z, tx=ns.tx, ty=ns.ty, tz=ns.tz,
            yaw=ns.yaw, pitch=ns.pitch, roll=ns.roll, fov=ns.fov,
            focus=ns.focus, focus_dist=ns.focus_dist, dof=ns.dof,
        )
    elif ns.cmd == "cam-focus":
        res = cam_focus(
            mode=ns.mode, ped1=ns.ped1, ped2=ns.ped2, part=ns.part, part2=ns.part2,
            focus_dist=ns.focus_dist, dof=ns.dof,
        )
    elif ns.cmd == "cam-release":
        res = cam_release()
    elif ns.cmd == "probe-point":
        res = probe_point(x=ns.x, y=ns.y, z=ns.z, radius=ns.radius)
    elif ns.cmd == "scan-area":
        res = scan_area(
            x=ns.x, y=ns.y, radius=ns.radius, step=ns.step,
            min_clear=ns.min_clear, prefer_sun=not ns.no_prefer_sun,
        )
    elif ns.cmd == "find-spot":
        res = find_spot(
            radius=ns.radius, step=ns.step, min_clear=ns.min_clear,
            prefer_sun=not ns.no_prefer_sun, tp=not ns.no_tp, face_sun=not ns.no_face_sun,
            x=ns.x, y=ns.y,
        )
    elif ns.cmd == "reload":
        res = reload_plugins()
    elif ns.cmd == "deploy":
        res = deploy_mod(ns.asi_path, mode=ns.mode, start_after=not ns.no_start)
    elif ns.cmd == "tp":
        hdg = f" {ns.heading}" if ns.heading is not None else ""
        res = pipe_command(f"TP {ns.x} {ns.y} {ns.z}{hdg}")
    elif ns.cmd == "tp-rel":
        res = pipe_command(f"TP_REL {ns.dx} {ns.dy} {ns.dz}")
    elif ns.cmd == "bring-npc":
        res = pipe_command(f"BRING_NPC {ns.radius} {ns.dist}")
    elif ns.cmd == "spawn-ped":
        res = pipe_command(f"SPAWN_PED {ns.model} {ns.dist}")
    elif ns.cmd == "spawn-veh":
        res = pipe_command(f"SPAWN_VEH {ns.model} {ns.dist}")
    elif ns.cmd == "notify":
        res = pipe_command(f"NOTIFY {ns.text}")
    elif ns.cmd == "key":
        res = send_key(ns.combo, hold_ms=ns.hold_ms, repeat=ns.repeat, gap_ms=ns.gap_ms, focus=ns.focus)
    elif ns.cmd == "key-hold":
        res = hold_key_async(ns.key, duration_ms=ns.ms, wait=ns.wait)
    elif ns.cmd == "click":
        res = send_click(ns.x, ns.y, button=ns.button, normalized=ns.normalized)
    elif ns.cmd == "shot":
        res = take_screenshot(ns.name, max_width=ns.width, quality=ns.quality, focus=ns.focus, overlay=not ns.no_overlay)
    elif ns.cmd == "record-clip":
        res = record_clip(ns.name, duration_s=ns.duration, fps=ns.fps, width=ns.width, keep_mp4=ns.keep_mp4)
    elif ns.cmd == "logs":
        res = read_logs(ns.which, lines=ns.lines, grep=ns.grep)
    elif ns.cmd == "run":
        steps = json.loads(Path(ns.scenario_json).read_text(encoding="utf-8-sig"))
        res = run_scenario(steps)
    elif ns.cmd == "set-time":
        res = set_time(ns.hour, ns.minute, ns.second, lock=ns.lock)
    elif ns.cmd == "set-weather":
        res = set_weather(ns.weather)
    else:
        res = {"ok": False, "error": "unknown command"}

    print(json.dumps(res, ensure_ascii=False))
    return 0 if res.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
