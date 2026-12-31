#!/usr/bin/env python3
"""Virt-A-Mate (.var / Timeline .json / .vap / .bvh) -> OStimGTA Converter.

Clean-room Python converter supporting the three main Virt-A-Mate animation formats:
  1. VaM `.var` / Scene `.json` with embedded AcidBubbles `VamTimeline.AtomPlugin`
     (single-actor 1P and multi-actor 2P+ synchronized scenes, e.g. `MissionaryLoop`,
     preserving inter-actor placement and `NextAnimationName` transitions).
  2. Standalone `VamTimeline` `.json` / `.vap` animation libraries (including sparse
     8-controller VR/mocap rigs like `hip/head/hands/feet/knees` solved via exact
     analytical 2-bone limb IK).
  3. Standard `.bvh` motion-capture files (standalone or bundled inside `.var`/`.zip`),
     supporting arbitrary Euler channel orders, auto cm/m scaling, and DAZ Genesis 2 /
     VaM / Mixamo / CMU bone name conventions.

Coordinate conversion:
  - VaM / Unity Left-Handed (+X Right, +Y Up, +Z Forward) -> OStimGTA Right-Handed
    (+X Right, +Y Forward, +Z Up):
      pos_ostim  = (x, z, y)
      quat_ostim = (-qx, -qz, -qy, qw)   (conjugation by Y<->Z reflection -> proper SO(3))
  - Joint orientations are reconstructed directly from 3D joint-chain geometry + active
    end-effector controller rotations (`head`, `hands`, `feet`) so inactive/physics-driven
    VaM controllers (`ControlRotation=0` / `rotState=Off`) never corrupt the skeleton.

Usage:
    python tools/convert_vam.py path/to/Pack.var --out-dir dist/OStimGTA
    python tools/convert_vam.py path/to/folder_of_vars_or_bvh --out-dir dist/OStimGTA --bake-contacts
"""

from __future__ import annotations

import argparse
import glob
import json
import math
import os
import re
import struct
import sys
import zipfile
from dataclasses import dataclass, field
from typing import Any, Callable, Dict, Iterable, List, Optional, Sequence, Tuple

import numpy as np

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import oanim_writer as ow  # noqa: E402
import ostim_retarget as rt  # noqa: E402

# VaM DAZ Genesis 2 standing hip height (meters)
VAM_STANDING_HIP_HEIGHT_M = 0.985


# ---------------------------------------------------------------------------
# Unity Left-Handed <-> OStimGTA Right-Handed Math
# ---------------------------------------------------------------------------

def unity_euler_to_quat_lh(rx_deg: float, ry_deg: float, rz_deg: float) -> np.ndarray:
    """Unity Transform.eulerAngles (intrinsic Y * X * Z in LH) -> xyzw quaternion."""
    def axis_q(ax: Tuple[float, float, float], deg: float) -> np.ndarray:
        a = math.radians(deg) * 0.5
        s, c = math.sin(a), math.cos(a)
        return np.array([ax[0] * s, ax[1] * s, ax[2] * s, c], dtype=np.float64)

    qx = axis_q((1.0, 0.0, 0.0), rx_deg)
    qy = axis_q((0.0, 1.0, 0.0), ry_deg)
    qz = axis_q((0.0, 0.0, 1.0), rz_deg)
    return ow.normalize_quats(rt.qmul(rt.qmul(qy, qx), qz))


def unity_pos_to_ostim(pos_u: np.ndarray) -> np.ndarray:
    """Unity (+X right, +Y up, +Z forward) -> OStim (+X right, +Y forward, +Z up)."""
    arr = np.asarray(pos_u, dtype=np.float64)
    return np.stack([arr[..., 0], arr[..., 2], arr[..., 1]], axis=-1)


def unity_quat_to_ostim(q_u: np.ndarray) -> np.ndarray:
    """Unity LH xyzw quaternion -> OStim RH xyzw quaternion via Y<->Z reflection conjugation."""
    arr = np.asarray(q_u, dtype=np.float64)
    out = np.stack([-arr[..., 0], -arr[..., 2], -arr[..., 1], arr[..., 3]], axis=-1)
    return ow.normalize_quats(out)


# ---------------------------------------------------------------------------
# AcidBubbles VamTimeline Bezier Curve Evaluator (exact ComputeValue math)
# ---------------------------------------------------------------------------

_CURVE_CONSTANT = 8
_CURVE_LINEAR = 2
_CURVE_FLAT_LINEAR = 6


def _parse_f(val: Any, default: float = 0.0) -> float:
    try:
        v = float(val)
        return v if math.isfinite(v) else default
    except (TypeError, ValueError):
        return default


def _decode_compact_timeline_kf(kf_str: str, last_v: float, last_c: int) -> Optional[Tuple[float, float, int, float, float]]:
    """Decode AcidBubbles Timeline SerializeMode=2 compact hex keyframe string.

    Format: <flagChar 'A'..'D'><8-hex LE float32 t>[<8-hex LE float32 v> if flags&1][<2-hex curveType> if flags&2]
    """
    if len(kf_str) < 9:
        return None
    flags = ord(kf_str[0]) - ord("A")
    if flags < 0 or flags > 3:
        return None
    try:
        t = float(struct.unpack("<f", bytes.fromhex(kf_str[1:9]))[0])
        if not math.isfinite(t):
            return None
        pos = 9
        if flags & 1:
            if len(kf_str) < pos + 8:
                return None
            v = float(struct.unpack("<f", bytes.fromhex(kf_str[pos:pos + 8]))[0])
            if not math.isfinite(v):
                v = last_v
            pos += 8
        else:
            v = last_v
        if flags & 2:
            if len(kf_str) < pos + 2:
                return None
            c = int(kf_str[pos:pos + 2], 16)
        else:
            c = last_c
        return (t, v, c, v, v)
    except (ValueError, struct.error):
        return None


def eval_timeline_curve(keyframes: Sequence[Any], sample_times: np.ndarray, default_val: float = 0.0) -> np.ndarray:
    """Evaluate a VamTimeline Bezier curve (`[{t, v, c, i, o}, ...]` or SerializeMode=2 hex strings) at `sample_times`."""
    F = len(sample_times)
    if not keyframes:
        return np.full(F, default_val, dtype=np.float64)

    # Parse keyframes; fill omitted 'v'/'c' from previous keyframe per AtomAnimationSerializer
    parsed: List[Tuple[float, float, int, float, float]] = []
    last_v = default_val
    last_c = 3  # SmoothLocal
    for kf in keyframes:
        if isinstance(kf, str):
            dec = _decode_compact_timeline_kf(kf.strip(), last_v, last_c)
            if dec is None:
                continue
            _, v, c, _, _ = dec
            last_v, last_c = v, c
            parsed.append(dec)
            continue
        if not isinstance(kf, dict):
            continue
        t = _parse_f(kf.get("t"), 0.0)
        v = _parse_f(kf.get("v"), last_v) if "v" in kf else last_v
        try:
            c = int(kf["c"]) if "c" in kf else last_c
        except (TypeError, ValueError):
            c = last_c
        ci = _parse_f(kf.get("i"), v) if "i" in kf else v
        co = _parse_f(kf.get("o"), v) if "o" in kf else v
        last_v, last_c = v, c
        parsed.append((t, v, c, ci, co))

    if not parsed:
        return np.full(F, default_val, dtype=np.float64)
    parsed.sort(key=lambda x: x[0])

    # Deduplicate identical timestamps (keep last)
    dedup: List[Tuple[float, float, int, float, float]] = []
    for item in parsed:
        if dedup and abs(item[0] - dedup[-1][0]) < 1e-6:
            dedup[-1] = item
        else:
            dedup.append(item)

    if len(dedup) == 1:
        return np.full(F, dedup[0][1], dtype=np.float64)

    kt = np.array([x[0] for x in dedup], dtype=np.float64)
    kv = np.array([x[1] for x in dedup], dtype=np.float64)
    kc = np.array([x[2] for x in dedup], dtype=np.int32)
    ki = np.array([x[3] for x in dedup], dtype=np.float64)
    ko = np.array([x[4] for x in dedup], dtype=np.float64)

    # If control points were not stored (older files or sparse keyframes), use smooth Catmull-Rom tangents
    has_explicit_cp = any("i" in kf or "o" in kf for kf in keyframes if isinstance(kf, dict))
    if not has_explicit_cp and len(dedup) >= 3:
        for idx in range(len(dedup)):
            if kc[idx] in (_CURVE_CONSTANT, _CURVE_LINEAR, _CURVE_FLAT_LINEAR):
                continue
            prev_i = max(0, idx - 1)
            next_i = min(len(dedup) - 1, idx + 1)
            dt_total = max(kt[next_i] - kt[prev_i], 1e-5)
            slope = (kv[next_i] - kv[prev_i]) / dt_total
            if idx > 0:
                ki[idx] = kv[idx] - slope * (kt[idx] - kt[idx - 1]) / 3.0
            if idx < len(dedup) - 1:
                ko[idx] = kv[idx] + slope * (kt[idx + 1] - kt[idx]) / 3.0

    out = np.empty(F, dtype=np.float64)
    seg_idx = np.searchsorted(kt, sample_times, side="right") - 1
    seg_idx = np.clip(seg_idx, 0, len(dedup) - 2)

    t0 = kt[seg_idx]
    t1 = kt[seg_idx + 1]
    u = np.clip((sample_times - t0) / np.maximum(t1 - t0, 1e-8), 0.0, 1.0)

    w0 = kv[seg_idx]
    w1 = ko[seg_idx]
    w2 = ki[seg_idx + 1]
    w3 = kv[seg_idx + 1]
    c_cur = kc[seg_idx]

    mt = 1.0 - u
    bez = w0 * (mt ** 3) + 3.0 * w1 * (mt ** 2) * u + 3.0 * w2 * mt * (u ** 2) + w3 * (u ** 3)
    lin = w0 + (w3 - w0) * u

    out = np.where(c_cur == _CURVE_CONSTANT, w0, np.where((c_cur == _CURVE_LINEAR) | (c_cur == _CURVE_FLAT_LINEAR), lin, bez))
    # Clamp outside key range cleanly
    out = np.where(sample_times <= kt[0], kv[0], out)
    out = np.where(sample_times >= kt[-1], kv[-1], out)
    return out


def _is_enabled_flag(val: Any, default: bool = True) -> bool:
    if val is None:
        return default
    if isinstance(val, bool):
        return val
    s = str(val).strip().lower()
    if s in ("0", "false", "off", "no"):
        return False
    if s in ("1", "true", "on", "yes"):
        return True
    return default


def _parse_vec3_dict(d: Any) -> Optional[np.ndarray]:
    if not isinstance(d, dict):
        return None
    if not any(k in d for k in ("x", "y", "z")):
        return None
    return np.array([_parse_f(d.get("x")), _parse_f(d.get("y")), _parse_f(d.get("z"))], dtype=np.float64)


def _pos_motion(arr: np.ndarray) -> float:
    if arr is None or len(arr) < 2:
        return 0.0
    if not np.all(np.isfinite(arr)):
        return 0.0
    return float(np.linalg.norm(np.ptp(arr, axis=0)))


def _sanitize_vec3(arr: np.ndarray, fallback: Optional[np.ndarray] = None) -> np.ndarray:
    if np.all(np.isfinite(arr)):
        return arr
    out = np.array(arr, dtype=np.float64, copy=True)
    fb = fallback if fallback is not None else np.zeros(3, dtype=np.float64)
    bad = ~np.isfinite(out)
    if np.ndim(fb) == 1:
        out = np.where(bad, fb[None, :], out)
    else:
        out = np.where(bad, fb, out)
    return out


def _sanitize_quat(q: np.ndarray) -> np.ndarray:
    if np.all(np.isfinite(q)):
        return ow.normalize_quats(q)
    out = np.array(q, dtype=np.float64, copy=True)
    bad = ~np.all(np.isfinite(out), axis=-1)
    out[bad] = np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)
    return ow.normalize_quats(out)


def _merge_timeline_clips(clips: Sequence[Dict[str, Any]]) -> List[Dict[str, Any]]:
    """Merge multi-layer VamTimeline clips sharing the same AnimationName (case-insensitive)."""
    merged_order: List[str] = []
    merged_map: Dict[str, Dict[str, Any]] = {}
    for cl in clips:
        if not isinstance(cl, dict):
            continue
        ctrls = cl.get("Controllers") or []
        if not isinstance(ctrls, list) or not ctrls:
            continue
        cname = str(cl.get("AnimationName") or "Clip").strip() or "Clip"
        ck = cname.lower()
        dur = _parse_f(cl.get("AnimationLength"), 0.0)
        is_loop = _is_enabled_flag(cl.get("Loop"), True)
        nxt_name = str(cl.get("NextAnimationName") or "").strip()
        if ck not in merged_map:
            merged_order.append(ck)
            merged_map[ck] = {
                "AnimationName": cname,
                "AnimationLength": dur if dur > 0.0 else 2.0,
                "Loop": "1" if is_loop else "0",
                "NextAnimationName": nxt_name,
                "Controllers": list(ctrls),
                "_seen_ctrls": {str(c.get("Controller") or "") for c in ctrls if isinstance(c, dict)},
            }
        else:
            dst = merged_map[ck]
            if dur > _parse_f(dst.get("AnimationLength"), 0.0):
                dst["AnimationLength"] = dur
            if is_loop:
                dst["Loop"] = "1"
            if nxt_name and not dst.get("NextAnimationName"):
                dst["NextAnimationName"] = nxt_name
            seen = dst["_seen_ctrls"]
            for c in ctrls:
                if not isinstance(c, dict):
                    continue
                cn = str(c.get("Controller") or "")
                if cn and cn not in seen:
                    dst["Controllers"].append(c)
                    seen.add(cn)
                elif cn in seen:
                    # Merge curves into existing controller entry if existing lacks them
                    for ex in dst["Controllers"]:
                        if isinstance(ex, dict) and str(ex.get("Controller") or "") == cn:
                            for key in ("X", "Y", "Z", "RotX", "RotY", "RotZ", "RotW"):
                                if not ex.get(key) and c.get(key):
                                    ex[key] = c[key]
                            if not ex.get("Parent") and c.get("Parent"):
                                ex["Parent"] = c["Parent"]
                            if c.get("ControlPosition") is not None and not _is_enabled_flag(ex.get("ControlPosition"), True) and _is_enabled_flag(c.get("ControlPosition"), True):
                                ex["ControlPosition"] = c["ControlPosition"]
                            if c.get("ControlRotation") is not None and not _is_enabled_flag(ex.get("ControlRotation"), True) and _is_enabled_flag(c.get("ControlRotation"), True):
                                ex["ControlRotation"] = c["ControlRotation"]
                            break
    out: List[Dict[str, Any]] = []
    for ck in merged_order:
        item = merged_map[ck]
        item.pop("_seen_ctrls", None)
        out.append(item)
    return out


def eval_timeline_controller_world(
    ctrl_map: Dict[str, Dict[str, Any]],
    root_pos_default: np.ndarray,
    root_rot_default: np.ndarray,
    sample_times: np.ndarray,
    *,
    storable_rest: Optional[Dict[str, Dict[str, Any]]] = None,
    external_atoms: Optional[Dict[str, Tuple[np.ndarray, np.ndarray]]] = None,
    external_person_ctrls: Optional[Dict[str, Tuple[Dict[str, np.ndarray], Dict[str, np.ndarray]]]] = None,
    return_unity: bool = False,
) -> Tuple[Dict[str, np.ndarray], Dict[str, np.ndarray]]:
    """Evaluate all controllers in a VamTimeline clip into OStimGTA world-space (pos, quat).

    Never fabricates `(0, 0, 0)` for rotation-only or missing-curve controllers: falls back
    to the Person atom's world-space storable rest pose when available, or omits from `wpos_o`
    so the downstream IK solver reconstructs the joint cleanly.
    """
    F = len(sample_times)
    rest_map = storable_rest or {}
    ext_atoms = external_atoms or {}
    ext_persons = external_person_ctrls or {}

    def _has_curve(ct: Dict[str, Any], keys: Sequence[str]) -> bool:
        return any(bool(ct.get(k)) for k in keys)

    def _eval_local_flags(ct: Dict[str, Any]) -> Tuple[Optional[np.ndarray], Optional[np.ndarray]]:
        ctrl_pos = _is_enabled_flag(ct.get("ControlPosition"), True)
        ctrl_rot = _is_enabled_flag(ct.get("ControlRotation"), True)
        has_pos_curve = _has_curve(ct, ("X", "Y", "Z"))
        has_rot_curve = _has_curve(ct, ("RotX", "RotY", "RotZ", "RotW"))

        pos_u: Optional[np.ndarray] = None
        if ctrl_pos and has_pos_curve:
            px = eval_timeline_curve(ct.get("X") or [], sample_times, 0.0)
            py = eval_timeline_curve(ct.get("Y") or [], sample_times, 0.0)
            pz = eval_timeline_curve(ct.get("Z") or [], sample_times, 0.0)
            pos_u = np.stack([px, py, pz], axis=-1)

        q_u: Optional[np.ndarray] = None
        if ctrl_rot and has_rot_curve:
            rx = eval_timeline_curve(ct.get("RotX") or [], sample_times, 0.0)
            ry = eval_timeline_curve(ct.get("RotY") or [], sample_times, 0.0)
            rz = eval_timeline_curve(ct.get("RotZ") or [], sample_times, 0.0)
            rw = eval_timeline_curve(ct.get("RotW") or [], sample_times, 1.0)
            q_u = _sanitize_quat(np.stack([rx, ry, rz, rw], axis=-1))
        return pos_u, q_u

    # Root atom `control` transform in Unity world space
    if "control" in ctrl_map:
        rp_loc, rq_loc = _eval_local_flags(ctrl_map["control"])
        root_p_u = rp_loc if rp_loc is not None else np.broadcast_to(root_pos_default, (F, 3)).copy()
        root_q_u = rq_loc if rq_loc is not None else np.broadcast_to(root_rot_default, (F, 4)).copy()
    else:
        root_p_u = np.broadcast_to(root_pos_default, (F, 3)).copy()
        root_q_u = np.broadcast_to(root_rot_default, (F, 4)).copy()

    wpos_u: Dict[str, np.ndarray] = {"control": root_p_u}
    wrot_u: Dict[str, np.ndarray] = {"control": root_q_u}

    # Seed un-animated `*Control` storables that carry explicit Unity world-space rest poses.
    # VaM storable positions/rotations are already in world space (do NOT transform by root_p/root_q).
    for sname, sinfo in rest_map.items():
        if sname == "control" or sname in ctrl_map:
            continue
        if sinfo.get("pos_active", True) and sinfo.get("pos") is not None:
            wpos_u[sname] = np.broadcast_to(sinfo["pos"], (F, 3)).copy()
        if sinfo.get("rot_active", True) and sinfo.get("rot") is not None:
            wrot_u[sname] = np.broadcast_to(sinfo["rot"], (F, 4)).copy()

    def _apply_rest_fallback(cname: str, has_pos: bool, has_rot: bool) -> None:
        sinfo = rest_map.get(cname)
        if not sinfo:
            return
        if not has_pos and cname not in wpos_u and sinfo.get("pos_active", True) and sinfo.get("pos") is not None:
            wpos_u[cname] = np.broadcast_to(sinfo["pos"], (F, 3)).copy()
        if not has_rot and cname not in wrot_u and sinfo.get("rot_active", True) and sinfo.get("rot") is not None:
            wrot_u[cname] = np.broadcast_to(sinfo["rot"], (F, 4)).copy()

    def _lookup_parent(par_obj: Dict[str, Any]) -> Tuple[Optional[np.ndarray], Optional[np.ndarray]]:
        patom = str(par_obj.get("Atom") or "").strip()
        rb = str(par_obj.get("Rigidbody") or "").strip()
        cand_names = [rb, f"{rb}Control"] if rb else ["control"]
        if patom:
            # Cross-atom parent: check other evaluated Person atoms first, then static scene atoms
            if patom in ext_persons:
                ep_pos, ep_rot = ext_persons[patom]
                for cn in cand_names:
                    if cn in ep_pos and cn in ep_rot:
                        return ep_pos[cn], ep_rot[cn]
                if "control" in ep_pos and "control" in ep_rot:
                    return ep_pos["control"], ep_rot["control"]
            if patom in ext_atoms:
                ap, aq = ext_atoms[patom]
                return np.broadcast_to(ap, (F, 3)).copy(), np.broadcast_to(aq, (F, 4)).copy()
            # Parent atom may refer to self
            if patom == "self":
                for cn in cand_names:
                    if cn in wpos_u and cn in wrot_u:
                        return wpos_u[cn], wrot_u[cn]
            return None, None
        # Same-atom parent rigidbody
        for cn in cand_names:
            if cn in wpos_u and cn in wrot_u:
                return wpos_u[cn], wrot_u[cn]
        return None, None

    # Pass 1: controllers without Parent (parented to atom root `control`)
    deferred: List[Tuple[str, Dict[str, Any]]] = []
    for cname, ct in ctrl_map.items():
        if cname == "control":
            continue
        par_obj = ct.get("Parent")
        if isinstance(par_obj, dict) and (par_obj.get("Rigidbody") or par_obj.get("Atom")):
            deferred.append((cname, ct))
            continue
        lp, lq = _eval_local_flags(ct)
        if lp is not None:
            wpos_u[cname] = root_p_u + rt.qrot(root_q_u, lp)
        if lq is not None:
            wrot_u[cname] = _sanitize_quat(rt.qmul(root_q_u, lq))
        _apply_rest_fallback(cname, lp is not None, lq is not None)

    # Pass 2: iterative parent resolution (up to depth 8) for same-atom and cross-atom hierarchies
    pending = deferred
    for _depth in range(8):
        if not pending:
            break
        still_pending: List[Tuple[str, Dict[str, Any]]] = []
        progressed = False
        for cname, ct in pending:
            pp, pq = _lookup_parent(ct["Parent"])
            if pp is None or pq is None:
                still_pending.append((cname, ct))
                continue
            lp, lq = _eval_local_flags(ct)
            if lp is not None:
                wpos_u[cname] = pp + rt.qrot(pq, lp)
            if lq is not None:
                wrot_u[cname] = _sanitize_quat(rt.qmul(pq, lq))
            _apply_rest_fallback(cname, lp is not None, lq is not None)
            progressed = True
        pending = still_pending
        if not progressed:
            break

    # Final fallback for any unresolved parented controllers: fall back to rest pose if available,
    # otherwise root transform ONLY if Timeline curve actually carries non-zero local data.
    for cname, ct in pending:
        lp, lq = _eval_local_flags(ct)
        patom = str((ct.get("Parent") or {}).get("Atom") or "").strip()
        if lp is not None and not patom:
            wpos_u[cname] = root_p_u + rt.qrot(root_q_u, lp)
        if lq is not None:
            wrot_u[cname] = _sanitize_quat(rt.qmul(root_q_u, lq))
        _apply_rest_fallback(cname, cname in wpos_u, cname in wrot_u)

    if return_unity:
        return wpos_u, wrot_u

    # Convert Unity LH -> OStimGTA RH (+X Right, +Y Forward, +Z Up)
    wpos_o = {k: _sanitize_vec3(unity_pos_to_ostim(v)) for k, v in wpos_u.items()}
    wrot_o = {k: _sanitize_quat(unity_quat_to_ostim(v)) for k, v in wrot_u.items()}
    return wpos_o, wrot_o


# ---------------------------------------------------------------------------
# Unified VaM Joint-Chain & Sparse-IK Solver -> Canonical 52-Slot OStimGTA
# ---------------------------------------------------------------------------

def _apply_vam_finger_float_params(
    q_deltas: np.ndarray,
    M_pose: Dict[int, np.ndarray],
    float_params: Sequence[Dict[str, Any]],
    sample_times: np.ndarray,
) -> None:
    """Apply VaM LeftHandFingerControl / RightHandFingerControl FloatParams onto finger slots 22..51."""
    if not float_params:
        return
    F = q_deltas.shape[0]
    # Collect bend/spread degrees per (side, finger_idx 0..4, joint_idx 0..2)
    # VaM finger bend values are in degrees (positive = curl inward toward palm).
    finger_map = {"thumb": 0, "index": 1, "middle": 2, "ring": 3, "pinky": 4}
    joint_map = {"proximal": 0, "middle": 1, "distal": 2}
    bend = np.zeros((2, 5, 3, F), dtype=np.float64)
    spread = np.zeros((2, 5, F), dtype=np.float64)
    any_found = False

    for fp in float_params:
        if not isinstance(fp, dict):
            continue
        st = str(fp.get("Storable") or "").lower()
        nm = str(fp.get("Name") or "").lower()
        if "lefthandfingercontrol" in st or "lhand" in st:
            side = 0
        elif "righthandfingercontrol" in st or "rhand" in st:
            side = 1
        else:
            continue
        kfs = fp.get("Value")
        if not isinstance(kfs, list) or not kfs:
            continue
        vals = eval_timeline_curve(kfs, sample_times, 0.0)
        if "fist" in nm or "grasp" in nm:
            # Global curl morph (0..1 or degrees)
            deg = vals * 75.0 if np.max(np.abs(vals)) <= 1.5 else vals
            for fi in range(1, 5):
                bend[side, fi, 0] += deg * 0.85
                bend[side, fi, 1] += deg * 1.00
                bend[side, fi, 2] += deg * 0.70
            bend[side, 0, 0] += deg * 0.35
            bend[side, 0, 1] += deg * 0.55
            any_found = True
            continue
        for fname, fi in finger_map.items():
            if not nm.startswith(fname):
                continue
            rest = nm[len(fname):]
            if "spread" in rest:
                spread[side, fi] += vals
                any_found = True
                break
            if "bend" in rest:
                for jname, ji in joint_map.items():
                    if jname in rest:
                        bend[side, fi, ji] += vals
                        any_found = True
                        break
                break

    if not any_found:
        return

    # Compose cumulative flexion around palm spread axis (col2 of M_pose[hand]) and splay around palm normal (col1)
    for side in range(2):
        h_slot = rt.SLOT_L_HAND if side == 0 else rt.SLOT_R_HAND
        base_slot = 22 if side == 0 else 37
        Mh = M_pose[h_slot]  # (F, 3, 3): col0=fingers, col1=palm_in, col2=cross(fingers, palm_in)
        flex_ax = Mh[:, :, 2] * (1.0 if side == 0 else -1.0)
        splay_ax = Mh[:, :, 1]
        for fi in range(5):
            # Clamp extreme morph values safely
            cum_rad = np.zeros(F, dtype=np.float64)
            sp_rad = np.radians(np.clip(spread[side, fi], -30.0, 30.0))
            for ji in range(3):
                b_deg = np.clip(bend[side, fi, ji], -25.0, 100.0)
                cum_rad = cum_rad + np.radians(b_deg)
                # Build axis-angle quaternion in OStim char space: q_flex * q_splay * q_hand
                half_f = 0.5 * cum_rad
                sf = np.sin(half_f)[:, None]
                qf = np.concatenate([flex_ax * sf, np.cos(half_f)[:, None]], axis=-1)
                if ji == 0 and np.max(np.abs(sp_rad)) > 1e-4:
                    half_s = 0.5 * sp_rad
                    ss = np.sin(half_s)[:, None]
                    qs = np.concatenate([splay_ax * ss, np.cos(half_s)[:, None]], axis=-1)
                    q_loc = rt.qmul(qf, qs)
                else:
                    q_loc = qf
                sid = base_slot + fi * 3 + ji
                q_deltas[:, sid, :] = ow.enforce_hemisphere_continuity(
                    ow.normalize_quats(rt.qmul(q_loc, q_deltas[:, h_slot, :]))
                )


def solve_vam_controllers_to_ostim(
    wpos_o: Dict[str, np.ndarray],
    wrot_o: Dict[str, np.ndarray],
    num_frames: int,
    *,
    float_params: Sequence[Dict[str, Any]] = (),
    sample_times: Optional[np.ndarray] = None,
) -> Dict[str, Any]:
    """Convert VaM OStim-space controller poses into canonical 52-slot OStimGTA deltas.

    Works seamlessly for BOTH:
      - Full-controller scenes (20-31 controllers: pelvis, abdomen, chest, neck, head,
        shoulders, arms, elbows, hands, thighs, knees, feet, toes).
      - Sparse-IK Timeline clips (8 controllers: hip, head, l/rHand, l/rFoot, l/rKnee).
    """
    F = num_frames

    def _has(k: str) -> bool:
        return k in wpos_o

    def _has_rot(k: str) -> bool:
        return k in wrot_o

    def _q_axis(cname: str, axis: Tuple[float, float, float]) -> np.ndarray:
        v = np.broadcast_to(np.asarray(axis, dtype=np.float64), (F, 3))
        if cname not in wrot_o:
            return v.copy()
        return rt.qrot(wrot_o[cname], v)

    # 1. Core pelvis & head anchor positions
    # Prefer `thigh_mid` whenever both thighs are present and moving. When thighs stay static
    # while `pelvisControl` or `hipControl` moves, ONLY carry `pelvis` from that anchor if its
    # motion stays anatomically coupled to `thigh_mid` (<= 0.22m excursion). In real VaM scenes,
    # authors often keyframe `hipControl` as an aggressive soft-spring thrust target (e.g. 0.75m
    # downward in `PornPlayer.PPIntimateMissionary.6.var`) while pinning `pelvisControl` and
    # `l/rThighControl` (`positionState=On`); blindly following that spring target tears the FK
    # skeleton apart and slams the upper body underground through the partner.
    has_thighs = _has("lThighControl") and _has("rThighControl")
    thigh_mid = 0.5 * (wpos_o["lThighControl"] + wpos_o["rThighControl"]) if has_thighs else None
    thigh_motion = _pos_motion(thigh_mid) if thigh_mid is not None else 0.0
    hip_motion = _pos_motion(wpos_o["hipControl"]) if _has("hipControl") else 0.0
    pelvis_motion = _pos_motion(wpos_o["pelvisControl"]) if _has("pelvisControl") else 0.0
    used_hip_carry = False

    def _is_anatomical_carry(anchor_arr: np.ndarray) -> bool:
        if anchor_arr is None or len(anchor_arr) < 2 or not np.all(np.isfinite(anchor_arr)):
            return False
        if float(np.max(np.linalg.norm(anchor_arr - anchor_arr[0:1], axis=-1))) > 0.22:
            return False
        if has_thighs and thigh_mid is not None:
            if float(np.max(np.linalg.norm(anchor_arr - thigh_mid, axis=-1))) > 0.28:
                return False
        if _has("pelvisControl") and anchor_arr is not wpos_o["pelvisControl"]:
            if pelvis_motion < 1e-3 and float(np.max(np.linalg.norm(anchor_arr - wpos_o["pelvisControl"], axis=-1))) > 0.25:
                return False
        return True

    if (
        has_thighs
        and thigh_motion < 1e-3
        and _has("pelvisControl")
        and pelvis_motion > 5e-3
        and _is_anatomical_carry(wpos_o["pelvisControl"])
    ):
        rest_off = thigh_mid[0] - wpos_o["pelvisControl"][0]
        p_pelvis = wpos_o["pelvisControl"] + rest_off[None, :]
        used_hip_carry = True
    elif (
        has_thighs
        and thigh_motion < 1e-3
        and _has("hipControl")
        and hip_motion > 5e-3
        and _is_anatomical_carry(wpos_o["hipControl"])
    ):
        rest_off = thigh_mid[0] - wpos_o["hipControl"][0]
        p_pelvis = wpos_o["hipControl"] + rest_off[None, :]
        used_hip_carry = True
    elif has_thighs:
        p_pelvis = thigh_mid.copy()
    elif _has("pelvisControl"):
        p_pelvis = wpos_o["pelvisControl"].copy()
    elif _has("hipControl"):
        p_pelvis = wpos_o["hipControl"].copy()
    else:
        p_pelvis = np.zeros((F, 3), dtype=np.float64)
        p_pelvis[:, 2] = VAM_STANDING_HIP_HEIGHT_M

    p_pelvis = _sanitize_vec3(p_pelvis, np.array([0.0, 0.0, VAM_STANDING_HIP_HEIGHT_M]))
    pelvis_delta = p_pelvis - p_pelvis[0:1]
    pelvis_moved = _pos_motion(p_pelvis) > 5e-3

    if _has("headControl"):
        p_head = wpos_o["headControl"].copy()
        head_up = _q_axis("headControl", (0.0, 0.0, 1.0))
        head_fwd = _q_axis("headControl", (0.0, 1.0, 0.0))
    else:
        p_head = p_pelvis + np.array([0.0, 0.0, 0.62])[None, :]
        head_up = np.broadcast_to(np.array([0.0, 0.0, 1.0]), (F, 3)).copy()
        head_fwd = np.broadcast_to(np.array([0.0, 1.0, 0.0]), (F, 3)).copy()
    if _has_rot("headControl") and not _has("headControl"):
        head_up = _q_axis("headControl", (0.0, 0.0, 1.0))
        head_fwd = _q_axis("headControl", (0.0, 1.0, 0.0))

    # 2. Spine chain positions (pelvis -> spine0 -> spine1 -> spine2 -> neck -> head)
    if _has("abdomenControl") and _has("chestControl") and _has("neckControl"):
        p_sp2 = wpos_o["chestControl"].copy()
        p_neck = wpos_o["neckControl"].copy()
        sp2_moved = _pos_motion(p_sp2) > 5e-3
        ab_raw = wpos_o["abdomenControl"]
        if (pelvis_moved or sp2_moved) and _pos_motion(ab_raw) < 1e-3:
            lin0 = p_pelvis[0] + (p_sp2[0] - p_pelvis[0]) * 0.35
            off_ab = ab_raw[0] - lin0
            p_sp0 = p_pelvis + (p_sp2 - p_pelvis) * 0.35 + off_ab[None, :]
        else:
            p_sp0 = ab_raw.copy()
        if _has("abdomen2Control"):
            ab2_raw = wpos_o["abdomen2Control"]
            if (pelvis_moved or sp2_moved) and _pos_motion(ab2_raw) < 1e-3:
                lin0 = p_sp0[0] + (p_sp2[0] - p_sp0[0]) * 0.5
                off_ab2 = ab2_raw[0] - lin0
                p_sp1 = p_sp0 + (p_sp2 - p_sp0) * 0.5 + off_ab2[None, :]
            else:
                p_sp1 = ab2_raw.copy()
        else:
            p_sp1 = 0.5 * (p_sp0 + p_sp2)
    else:
        # Sparse-IK mode: interpolate smooth spine from pelvis to head
        hip_q = wrot_o["hipControl"] if _has_rot("hipControl") else (wrot_o["pelvisControl"] if _has_rot("pelvisControl") else None)
        p_neck = p_head - head_up * 0.105
        p_sp0 = p_pelvis + (p_neck - p_pelvis) * 0.14
        p_sp1 = p_pelvis + (p_neck - p_pelvis) * 0.38
        p_sp2 = p_pelvis + (p_neck - p_pelvis) * 0.64
        if hip_q is not None:
            # Small natural back/front arch continuity
            hip_up = rt.qrot(hip_q, np.broadcast_to(np.array([0.0, 0.0, 1.0]), (F, 3)))
            p_sp0 = p_pelvis + hip_up * 0.10

    chest_delta = p_sp2 - p_sp2[0:1]
    chest_moved = _pos_motion(p_sp2) > 5e-3

    # 3. Torso Right & Forward vectors (geometrically immune to off/stale VaM rotations!)
    torso_up = rt.unit_vec(p_sp2 - p_pelvis, (0.0, 0.0, 1.0))
    if has_thighs:
        hip_right = rt.unit_vec(wpos_o["rThighControl"] - wpos_o["lThighControl"], (1.0, 0.0, 0.0))
        pelvis_fwd = rt.unit_vec(np.cross(torso_up, hip_right), (0.0, 1.0, 0.0))
    elif _has_rot("pelvisControl"):
        hip_right = _q_axis("pelvisControl", (1.0, 0.0, 0.0))
        pelvis_fwd = _q_axis("pelvisControl", (0.0, 1.0, 0.0))
    elif _has_rot("hipControl"):
        hip_right = _q_axis("hipControl", (1.0, 0.0, 0.0))
        pelvis_fwd = _q_axis("hipControl", (0.0, 1.0, 0.0))
    else:
        hip_right = np.broadcast_to(np.array([1.0, 0.0, 0.0]), (F, 3)).copy()
        pelvis_fwd = np.broadcast_to(np.array([0.0, 1.0, 0.0]), (F, 3)).copy()

    if _has("lArmControl") and _has("rArmControl"):
        chest_right = rt.unit_vec(wpos_o["rArmControl"] - wpos_o["lArmControl"], (1.0, 0.0, 0.0))
        chest_fwd = rt.unit_vec(np.cross(rt.unit_vec(p_neck - p_sp2, torso_up), chest_right), pelvis_fwd)
    else:
        # Sparse-IK: blend hip forward & head forward for upper chest
        chest_fwd = rt.unit_vec(0.6 * pelvis_fwd + 0.4 * head_fwd, pelvis_fwd)
        chest_right = rt.unit_vec(np.cross(chest_fwd, torso_up), hip_right)

    # 4. Legs (L & R): full controllers or analytical 2-bone IK with knee pole
    def _solve_leg(side: str) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        sign = -1.0 if side == "l" else 1.0
        k_th, k_kn, k_ft, k_to = f"{side}ThighControl", f"{side}KneeControl", f"{side}FootControl", f"{side}ToeControl"
        if _has(k_th):
            th_raw = wpos_o[k_th]
            p_th = (th_raw + pelvis_delta) if (used_hip_carry and _pos_motion(th_raw) < 1e-3) else th_raw.copy()
        else:
            p_th = p_pelvis + hip_right * (sign * 0.095)
        if _has(k_ft):
            p_ft = wpos_o[k_ft].copy()
            ft_fwd = _q_axis(k_ft, (0.0, 1.0, 0.0)) if _has_rot(k_ft) else pelvis_fwd.copy()
            ft_up = _q_axis(k_ft, (0.0, 0.0, 1.0)) if _has_rot(k_ft) else np.broadcast_to(np.array([0.0, 0.0, 1.0]), (F, 3)).copy()
        else:
            p_ft = p_th - np.array([0.0, 0.0, 0.88])[None, :]
            ft_fwd = pelvis_fwd.copy()
            ft_up = np.broadcast_to(np.array([0.0, 0.0, 1.0]), (F, 3)).copy()

        kn_static = _has(k_kn) and _pos_motion(wpos_o[k_kn]) < 1e-3
        if _has(k_kn) and _has(k_th) and not (pelvis_moved and kn_static):
            p_kn = wpos_o[k_kn].copy()
        else:
            # Analytical 2-bone IK using kneeControl as pole target if present!
            if _has(k_kn):
                pole = wpos_o[k_kn] - 0.5 * (p_th + p_ft)
            else:
                pole = pelvis_fwd + hip_right * (sign * 0.15)
            p_kn = rt.analytical_two_bone_ik(p_th, p_ft, 0.44, 0.42, pole)

        if _has(k_to):
            p_to = wpos_o[k_to].copy()
        else:
            # In VaM, l/rFootControl's local +Y already aligns with ankle->toe (~0.135m)
            p_to = p_ft + ft_fwd * 0.135
        return p_th, p_kn, p_ft, p_to, ft_fwd, ft_up

    p_l_th, p_l_kn, p_l_ft, p_l_to, l_ft_fwd, l_ft_up = _solve_leg("l")
    p_r_th, p_r_kn, p_r_ft, p_r_to, r_ft_fwd, r_ft_up = _solve_leg("r")

    # 5. Arms (L & R): full controllers or analytical 2-bone IK from chest shoulder to hand
    def _solve_arm(side: str) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        sign = -1.0 if side == "l" else 1.0
        k_sh, k_ar, k_el, k_ha = f"{side}ShoulderControl", f"{side}ArmControl", f"{side}ElbowControl", f"{side}HandControl"
        if _has(k_sh):
            sh_raw = wpos_o[k_sh]
            p_sh = (sh_raw + chest_delta) if (chest_moved and _pos_motion(sh_raw) < 1e-3) else sh_raw.copy()
        else:
            p_sh = p_neck - torso_up * 0.06 + chest_right * (sign * 0.04)
        if _has(k_ar):
            ar_raw = wpos_o[k_ar]
            p_ar = (ar_raw + chest_delta) if (chest_moved and _pos_motion(ar_raw) < 1e-3) else ar_raw.copy()
        else:
            p_ar = p_neck - torso_up * 0.07 + chest_right * (sign * 0.165)
        if _has(k_ha):
            p_ha = wpos_o[k_ha].copy()
            # In VaM Unity->OStim: L hand points along -X, R hand points along +X;
            # +Y is palm spread (Pinky->Index), -Z is inward palm normal!
            ha_dir = _q_axis(k_ha, (-1.0 if side == "l" else 1.0, 0.0, 0.0)) if _has_rot(k_ha) else (-torso_up)
            ha_palm_in = _q_axis(k_ha, (0.0, 0.0, -1.0)) if _has_rot(k_ha) else (-sign * chest_right)
        else:
            p_ha = p_ar - torso_up * 0.54 + chest_right * (sign * 0.08)
            ha_dir = -torso_up
            ha_palm_in = -sign * chest_right

        el_static = _has(k_el) and _pos_motion(wpos_o[k_el]) < 1e-3
        if _has(k_el) and _has(k_ar) and not (chest_moved and el_static):
            p_el = wpos_o[k_el].copy()
        else:
            pole = (-chest_fwd * 0.75) + (chest_right * (sign * 0.55)) - (torso_up * 0.30)
            p_el = rt.analytical_two_bone_ik(p_ar, p_ha, 0.29, 0.25, pole)
        return p_sh, p_ar, p_el, p_ha, ha_dir, ha_palm_in

    p_l_sh, p_l_ar, p_l_el, p_l_ha, l_ha_dir, l_ha_in = _solve_arm("l")
    p_r_sh, p_r_ar, p_r_el, p_r_ha, r_ha_dir, r_ha_in = _solve_arm("r")

    # 6. Build exact anatomical OStim frame M_pose (F, 3, 3) for every slot 0..51
    M_pose: Dict[int, np.ndarray] = {}

    # Torso & Head
    M_pose[rt.SLOT_PELVIS] = rt.two_vec_frame(-torso_up, pelvis_fwd)
    M_pose[rt.SLOT_SPINE0] = rt.two_vec_frame(p_sp1 - p_sp0, pelvis_fwd)
    M_pose[rt.SLOT_SPINE1] = rt.two_vec_frame(p_sp2 - p_sp1, 0.5 * (pelvis_fwd + chest_fwd))
    M_pose[rt.SLOT_SPINE2] = rt.two_vec_frame(p_neck - p_sp2, chest_fwd)
    M_pose[rt.SLOT_NECK] = rt.two_vec_frame(p_head - p_neck, 0.5 * (chest_fwd + head_fwd))
    M_pose[rt.SLOT_HEAD] = rt.two_vec_frame(head_up, head_fwd)

    # Arms (matching M_SKY_BIND exact two-vec conventions!)
    def _arm_frames(
        s_cl: int, s_ua: int, s_fa: int, s_ha: int,
        p_sh: np.ndarray, p_ar: np.ndarray, p_el: np.ndarray, p_ha: np.ndarray,
        ha_dir: np.ndarray, ha_in: np.ndarray, side: str,
    ) -> None:
        v_ua = rt.unit_vec(p_el - p_ar, -torso_up)
        v_fa = rt.unit_vec(p_ha - p_el, v_ua)
        # Elbow bends forward -> +v_fa perp to v_ua is ALWAYS anterior upperarm for all 0 < bend < 180 deg!
        # Smooth blend into chest_fwd when arm is nearly straight (< ~14 deg) to prevent snapping.
        bend_ua = v_fa - np.sum(v_fa * v_ua, axis=-1, keepdims=True) * v_ua
        bend_sin = np.linalg.norm(bend_ua, axis=-1, keepdims=True)
        w_bend = np.clip((bend_sin - 0.08) / 0.16, 0.0, 1.0)
        ua_fb = rt.unit_vec(chest_fwd - np.sum(chest_fwd * v_ua, axis=-1, keepdims=True) * v_ua, chest_fwd)
        ua_dir = rt.unit_vec(bend_ua, ua_fb)
        ua_sec = rt.unit_vec(w_bend * ua_dir + (1.0 - w_bend) * ua_fb, ua_dir)

        # Forearm zero-twist hinge plane is (-v_ua) perp to v_fa; use palm_spread (Pinky -> Index)
        # when well-conditioned, falling back smoothly to the elbow hinge plane if collinear with v_fa.
        hinge_fa = rt.unit_vec((-v_ua) - np.sum((-v_ua) * v_fa, axis=-1, keepdims=True) * v_fa, chest_fwd)
        if side == "l":
            palm_spread = rt.unit_vec(np.cross(ha_in, ha_dir), hinge_fa)
        else:
            palm_spread = rt.unit_vec(np.cross(ha_dir, ha_in), hinge_fa)
        ps_perp = palm_spread - np.sum(palm_spread * v_fa, axis=-1, keepdims=True) * v_fa
        ps_ok = np.linalg.norm(ps_perp, axis=-1, keepdims=True) > 0.20
        fa_sec = np.where(ps_ok, rt.unit_vec(ps_perp, hinge_fa), hinge_fa)

        M_pose[s_cl] = rt.two_vec_frame(p_ar - p_sh, chest_fwd)
        M_pose[s_ua] = rt.two_vec_frame(v_ua, ua_sec)
        M_pose[s_fa] = rt.two_vec_frame(v_fa, fa_sec)
        M_pose[s_ha] = rt.two_vec_frame(ha_dir, ha_in)

    _arm_frames(rt.SLOT_L_CLAVICLE, rt.SLOT_L_UPPERARM, rt.SLOT_L_FOREARM, rt.SLOT_L_HAND,
                p_l_sh, p_l_ar, p_l_el, p_l_ha, l_ha_dir, l_ha_in, "l")
    _arm_frames(rt.SLOT_R_CLAVICLE, rt.SLOT_R_UPPERARM, rt.SLOT_R_FOREARM, rt.SLOT_R_HAND,
                p_r_sh, p_r_ar, p_r_el, p_r_ha, r_ha_dir, r_ha_in, "r")

    # Legs
    def _leg_frames(
        s_th: int, s_ca: int, s_ft: int, s_to: int,
        p_th: np.ndarray, p_kn: np.ndarray, p_ft: np.ndarray, p_to: np.ndarray,
        ft_fwd: np.ndarray, ft_up: np.ndarray,
    ) -> None:
        v_th = rt.unit_vec(p_kn - p_th, -torso_up)
        v_ca = rt.unit_vec(p_ft - p_kn, v_th)
        # Knee bends backward -> exact zero-twist hinge plane for ALL bend angles 0 < theta < 180 deg:
        #   - Anterior thigh (perp to v_th) = (-v_ca) projected perp to v_th
        #   - Anterior shin  (perp to v_ca) = (+v_th) projected perp to v_ca
        # (Using knee_fwd for calf flips 180 deg whenever knee bend > 90 deg!)
        knee_bend_th = (-v_ca) - np.sum((-v_ca) * v_th, axis=-1, keepdims=True) * v_th
        knee_bend_ca = (+v_th) - np.sum((+v_th) * v_ca, axis=-1, keepdims=True) * v_ca
        bend_sin = np.linalg.norm(knee_bend_th, axis=-1, keepdims=True)
        w_bend = np.clip((bend_sin - 0.08) / 0.16, 0.0, 1.0)

        th_fb = rt.unit_vec(pelvis_fwd - np.sum(pelvis_fwd * v_th, axis=-1, keepdims=True) * v_th, pelvis_fwd)
        ca_fb = rt.unit_vec(ft_fwd - np.sum(ft_fwd * v_ca, axis=-1, keepdims=True) * v_ca, pelvis_fwd)
        th_dir = rt.unit_vec(knee_bend_th, th_fb)
        ca_dir = rt.unit_vec(knee_bend_ca, ca_fb)
        thigh_fwd = rt.unit_vec(w_bend * th_dir + (1.0 - w_bend) * th_fb, th_dir)
        calf_fwd = rt.unit_vec(w_bend * ca_dir + (1.0 - w_bend) * ca_fb, ca_dir)

        M_pose[s_th] = rt.two_vec_frame(v_th, thigh_fwd)
        M_pose[s_ca] = rt.two_vec_frame(v_ca, calf_fwd)
        M_pose[s_ft] = rt.two_vec_frame(p_to - p_ft, ft_up)
        M_pose[s_to] = rt.two_vec_frame(ft_fwd, ft_up)

    _leg_frames(rt.SLOT_L_THIGH, rt.SLOT_L_CALF, rt.SLOT_L_FOOT, rt.SLOT_L_TOE0,
                p_l_th, p_l_kn, p_l_ft, p_l_to, l_ft_fwd, l_ft_up)
    _leg_frames(rt.SLOT_R_THIGH, rt.SLOT_R_CALF, rt.SLOT_R_FOOT, rt.SLOT_R_TOE0,
                p_r_th, p_r_kn, p_r_ft, p_r_to, r_ft_fwd, r_ft_up)

    # 7. Compute exact world delta quaternions R_delta = M_pose @ M_SKY_BIND^T
    slot_ids = list(range(52))
    q_deltas = np.empty((F, 52, 4), dtype=np.float64)
    for sid in range(22):
        R_d = np.einsum("fij,jk->fik", M_pose[sid], rt.M_SKY_BIND_T[sid])
        q_deltas[:, sid, :] = ow.enforce_hemisphere_continuity(_sanitize_quat(rt.rotmats_to_quats(R_d)))

    # Fingers (22..36 follow L_HAND naturally; 37..51 follow R_HAND naturally;
    # then apply VaM LeftHandFingerControl/RightHandFingerControl FloatParams if present!)
    for sid in range(22, 37):
        q_deltas[:, sid, :] = q_deltas[:, rt.SLOT_L_HAND, :]
    for sid in range(37, 52):
        q_deltas[:, sid, :] = q_deltas[:, rt.SLOT_R_HAND, :]
    if float_params and sample_times is not None:
        _apply_vam_finger_float_params(q_deltas, M_pose, float_params, sample_times)
    # Enforce hemisphere continuity across ALL 52 slots to prevent 180-deg flip artifacts
    for sid in range(52):
        q_deltas[:, sid, :] = ow.enforce_hemisphere_continuity(q_deltas[:, sid, :])

    support_list = [
        _sanitize_vec3(p) for p in (p_l_ft, p_r_ft, p_l_kn, p_r_kn, p_l_ha, p_r_ha, p_pelvis)
    ]
    if _has("lToeControl"):
        support_list.append(_sanitize_vec3(p_l_to))
    if _has("rToeControl"):
        support_list.append(_sanitize_vec3(p_r_to))
    support_pts = np.stack(support_list, axis=1)

    return {
        "pelvis_pos": _sanitize_vec3(p_pelvis),
        "support_pts": support_pts,
        "q_deltas": q_deltas,
        "slot_ids": slot_ids,
        "joints": {
            "pelvis": p_pelvis, "spine0": p_sp0, "spine1": p_sp1, "spine2": p_sp2,
            "neck": p_neck, "head": p_head,
            "l_arm": p_l_ar, "l_elbow": p_l_el, "l_hand": p_l_ha,
            "r_arm": p_r_ar, "r_elbow": p_r_el, "r_hand": p_r_ha,
            "l_thigh": p_l_th, "l_knee": p_l_kn, "l_foot": p_l_ft, "l_toe": p_l_to,
            "r_thigh": p_r_th, "r_knee": p_r_kn, "r_foot": p_r_ft, "r_toe": p_r_to,
        },
    }


# ---------------------------------------------------------------------------
# Standard BVH Parser (DAZ Genesis 2 / VaM / Mixamo / CMU) -> OStimGTA 52-Slot
# ---------------------------------------------------------------------------

@dataclass
class BVHJoint:
    name: str
    parent: int
    offset: np.ndarray
    channels: List[str]
    chan_start: int
    end_site: Optional[np.ndarray] = None


def parse_bvh(text: str) -> Tuple[List[BVHJoint], float, np.ndarray]:
    """Parse a standard Biovision Hierarchy (.bvh) file."""
    # Split hierarchy & motion; normalize inline '{' / '}' in hierarchy onto separate lines
    m_motion = re.search(r"(?im)^\s*MOTION\b", text)
    if not m_motion:
        raise ValueError("BVH file missing MOTION section")
    hier_txt = text[:m_motion.start()].replace("{", "\n{\n").replace("}", "\n}\n")
    mot_txt = text[m_motion.start():]
    lines = [ln.strip() for ln in (hier_txt + "\n" + mot_txt).splitlines() if ln.strip()]
    joints: List[BVHJoint] = []
    stack: List[int] = []
    in_end_site = False
    chan_cursor = 0
    i = 0
    n = len(lines)

    while i < n:
        toks = lines[i].split()
        kw = toks[0].upper()
        if kw in ("ROOT", "JOINT"):
            jname = " ".join(toks[1:])
            par = stack[-1] if stack else -1
            joints.append(BVHJoint(jname, par, np.zeros(3), [], chan_cursor))
            stack.append(len(joints) - 1)
        elif kw == "END":
            in_end_site = True
            stack.append(-2)
        elif kw == "OFFSET" and stack:
            vec = np.array([float(toks[1]), float(toks[2]), float(toks[3])], dtype=np.float64)
            if in_end_site and len(stack) >= 2 and stack[-2] >= 0:
                joints[stack[-2]].end_site = vec
            elif stack[-1] >= 0:
                joints[stack[-1]].offset = vec
        elif kw == "CHANNELS" and stack and stack[-1] >= 0:
            cnt = int(toks[1])
            chans = toks[2:2 + cnt]
            joints[stack[-1]].channels = chans
            joints[stack[-1]].chan_start = chan_cursor
            chan_cursor += cnt
        elif kw == "}":
            if stack:
                popped = stack.pop()
                if popped == -2:
                    in_end_site = False
        elif kw == "MOTION":
            i += 1
            break
        i += 1

    num_frames = 0
    frame_time = 1.0 / 30.0
    frame_rows: List[List[float]] = []
    while i < n:
        ln = lines[i]
        low = ln.lower()
        if low.startswith("frames:"):
            num_frames = int(ln.split(":")[1].strip())
        elif low.startswith("frame time:"):
            frame_time = float(ln.split(":")[1].strip())
        else:
            vals = [float(x) for x in ln.split()]
            if len(vals) >= chan_cursor and chan_cursor > 0:
                frame_rows.append(vals[:chan_cursor])
        i += 1

    if not frame_rows:
        raise ValueError("BVH file contains no motion frames")
    frames = np.asarray(frame_rows[:num_frames] if num_frames > 0 else frame_rows, dtype=np.float64)
    return joints, frame_time, frames


_BVH_NAME_PATTERNS: Dict[str, Tuple[str, ...]] = {
    "pelvis": ("hip", "hips", "pelvis", "mixamorig:hips"),
    "spine0": ("abdomen", "spine", "spine0", "spine1", "lowerback", "mixamorig:spine"),
    "spine1": ("abdomen2", "abdomenupper", "spine1", "spine2", "mixamorig:spine1"),
    "spine2": ("chest", "chestupper", "spine2", "spine3", "thorax", "mixamorig:spine2"),
    "neck": ("neck", "necklower", "neck1", "mixamorig:neck"),
    "head": ("head", "mixamorig:head"),
    "l_clav": ("lcollar", "l_clavicle", "leftshoulder", "leftcollar", "mixamorig:leftshoulder"),
    "l_arm": ("lshldr", "lshldrbend", "l_upperarm", "leftarm", "leftupperarm", "mixamorig:leftarm"),
    "l_elbow": ("lforearm", "lforearmbend", "l_forearm", "leftforearm", "leftlowerarm", "mixamorig:leftforearm"),
    "l_hand": ("lhand", "l_hand", "lefthand", "mixamorig:lefthand"),
    "r_clav": ("rcollar", "r_clavicle", "rightshoulder", "rightcollar", "mixamorig:rightshoulder"),
    "r_arm": ("rshldr", "rshldrbend", "r_upperarm", "rightarm", "rightupperarm", "mixamorig:rightarm"),
    "r_elbow": ("rforearm", "rforearmbend", "r_forearm", "rightforearm", "rightlowerarm", "mixamorig:rightforearm"),
    "r_hand": ("rhand", "r_hand", "righthand", "mixamorig:righthand"),
    "l_thigh": ("lthigh", "lthighbend", "l_thigh", "leftupleg", "leftthigh", "mixamorig:leftupleg"),
    "l_knee": ("lshin", "l_calf", "leftleg", "leftcalf", "leftshin", "mixamorig:leftleg"),
    "l_foot": ("lfoot", "l_foot", "leftfoot", "mixamorig:leftfoot"),
    "l_toe": ("ltoe", "l_toe", "lefttoebase", "lefttoe", "mixamorig:lefttoebase"),
    "r_thigh": ("rthigh", "rthighbend", "r_thigh", "rightupleg", "rightthigh", "mixamorig:rightupleg"),
    "r_knee": ("rshin", "r_calf", "rightleg", "rightcalf", "rightshin", "mixamorig:rightleg"),
    "r_foot": ("rfoot", "r_foot", "rightfoot", "mixamorig:rightfoot"),
    "r_toe": ("rtoe", "r_toe", "righttoebase", "righttoe", "mixamorig:righttoebase"),
}


def _match_bvh_joints(joints: List[BVHJoint]) -> Dict[str, int]:
    norm_to_idx: Dict[str, int] = {}
    for idx, j in enumerate(joints):
        k = re.sub(r"[^a-z0-9:]+", "", j.name.lower())
        norm_to_idx.setdefault(k, idx)
        if ":" in k:
            norm_to_idx.setdefault(k.split(":")[-1], idx)
    found: Dict[str, int] = {}
    used_indices: set[int] = set()
    for role, cands in _BVH_NAME_PATTERNS.items():
        for c in cands:
            c_norm = re.sub(r"[^a-z0-9:]+", "", c.lower())
            if c_norm in norm_to_idx and norm_to_idx[c_norm] not in used_indices:
                found[role] = norm_to_idx[c_norm]
                used_indices.add(norm_to_idx[c_norm])
                break
    return found


def convert_bvh_to_ostim_eval(text: str, target_fps: float = ow.OANIM_TARGET_FPS) -> Tuple[Dict[str, Any], float]:
    """Evaluate a BVH motion clip into OStimGTA 52-slot deltas + duration."""
    joints, frame_time, frames = parse_bvh(text)
    F_src = frames.shape[0]
    dur = max(0.033333, (F_src - 1) * frame_time) if F_src > 1 else 1.0
    num_intervals = max(1, int(round(dur * target_fps)))
    F = num_intervals + 1
    src_t = np.arange(F_src, dtype=np.float64) * frame_time
    dst_t = np.linspace(0.0, dur, F, dtype=np.float64)

    # Resample raw channels linearly to target FPS (or SLERP rotations via FK below)
    J = len(joints)
    wpos_bvh = np.zeros((F_src, J, 3), dtype=np.float64)
    wrot_bvh = np.zeros((F_src, J, 3, 3), dtype=np.float64)

    for ji, jt in enumerate(joints):
        cs = jt.chan_start
        lpos = np.broadcast_to(jt.offset, (F_src, 3)).copy()
        rot_order = ""
        rot_angles = []
        for ci, ch in enumerate(jt.channels):
            chl = ch.lower()
            col = frames[:, cs + ci]
            if chl == "xposition":
                lpos[:, 0] = col
            elif chl == "yposition":
                lpos[:, 1] = col
            elif chl == "zposition":
                lpos[:, 2] = col
            elif chl == "xrotation":
                rot_order += "X"; rot_angles.append(col)
            elif chl == "yrotation":
                rot_order += "Y"; rot_angles.append(col)
            elif chl == "zrotation":
                rot_order += "Z"; rot_angles.append(col)

        if rot_order:
            ang_arr = np.stack(rot_angles, axis=-1)
            lrot = rt.euler_to_rotmats(rot_order, ang_arr, degrees=True)
        else:
            lrot = np.broadcast_to(np.eye(3, dtype=np.float64), (F_src, 3, 3)).copy()

        if jt.parent < 0:
            wpos_bvh[:, ji, :] = lpos
            wrot_bvh[:, ji, :, :] = lrot
        else:
            p = jt.parent
            wpos_bvh[:, ji, :] = wpos_bvh[:, p, :] + np.einsum("fij,fj->fi", wrot_bvh[:, p], lpos)
            wrot_bvh[:, ji, :, :] = np.einsum("fij,fjk->fik", wrot_bvh[:, p], lrot)

    jmap = _match_bvh_joints(joints)
    if "pelvis" not in jmap:
        jmap["pelvis"] = 0

    # Compute bind-pose (zero-rotation) positions first so BVH handedness is immune to 180-deg turned frame-0 poses!
    bind_pos_bvh = np.zeros((J, 3), dtype=np.float64)
    children_of: Dict[int, List[int]] = {}
    for ji, jt in enumerate(joints):
        if jt.parent < 0:
            bind_pos_bvh[ji] = jt.offset
        else:
            bind_pos_bvh[ji] = bind_pos_bvh[jt.parent] + jt.offset
            children_of.setdefault(jt.parent, []).append(ji)

    # Auto-detect scale (cm vs inches vs meters) from bind-pose height
    z_span = float(np.max(bind_pos_bvh[:, 1]) - np.min(bind_pos_bvh[:, 1]))
    if z_span < 1e-3:
        z_span = float(np.max(wpos_bvh[0, :, 1]) - np.min(wpos_bvh[0, :, 1]))
    if z_span > 50.0:
        scale = 0.01  # centimeters -> meters
    elif z_span > 15.0:
        scale = 0.0254  # inches -> meters (CMU BVH)
    else:
        scale = 1.0  # already meters

    # BVH RH (+X left or right, +Y up, +Z forward) -> OStim RH (+X right, +Y forward, +Z up)
    # Detect handedness from BIND POSE (not frame 0!) so actors facing backward at frame 0 aren't mirrored!
    c_bvh = np.array([[-1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, 1.0, 0.0]], dtype=np.float64)
    if "l_thigh" in jmap and "r_thigh" in jmap:
        dx = float(bind_pos_bvh[jmap["r_thigh"], 0] - bind_pos_bvh[jmap["l_thigh"], 0])
        if dx > 0:
            c_bvh = np.array([[1.0, 0.0, 0.0], [0.0, 0.0, -1.0], [0.0, 1.0, 0.0]], dtype=np.float64)

    # Map BVH roles to VaM-style controller positions/rotations in OStim space and resample
    role_to_ctrl = {
        "pelvis": "pelvisControl",
        "spine0": "abdomenControl",
        "spine1": "abdomen2Control",
        "spine2": "chestControl",
        "neck": "neckControl",
        "head": "headControl",
        "l_clav": "lShoulderControl",
        "l_arm": "lArmControl",
        "l_elbow": "lElbowControl",
        "l_hand": "lHandControl",
        "r_clav": "rShoulderControl",
        "r_arm": "rArmControl",
        "r_elbow": "rElbowControl",
        "r_hand": "rHandControl",
        "l_thigh": "lThighControl",
        "l_knee": "lKneeControl",
        "l_foot": "lFootControl",
        "l_toe": "lToeControl",
        "r_thigh": "rThighControl",
        "r_knee": "rKneeControl",
        "r_foot": "rFootControl",
        "r_toe": "rToeControl",
    }

    bind_pos_o = (bind_pos_bvh * scale) @ c_bvh.T

    def _bvh_end_bind_mat(role: str, ji: int) -> np.ndarray:
        """Return 3x3 right-multiply alignment R_align so R_o @ R_align matches VaM controller axes."""
        if role in ("l_hand", "r_hand"):
            # Bind finger direction from end_site, child joint, or parent forearm vector
            jt = joints[ji]
            d_bvh = None
            if jt.end_site is not None and np.linalg.norm(jt.end_site) > 1e-5:
                d_bvh = jt.end_site
            elif children_of.get(ji):
                d_bvh = np.mean([joints[ch].offset for ch in children_of[ji]], axis=0)
            if d_bvh is not None and np.linalg.norm(d_bvh) > 1e-5:
                d_o = rt.unit_vec((d_bvh * scale) @ c_bvh.T)
            else:
                elb_role = "l_elbow" if role == "l_hand" else "r_elbow"
                if elb_role in jmap:
                    d_o = rt.unit_vec(bind_pos_o[ji] - bind_pos_o[jmap[elb_role]], (0.0, 0.0, -1.0))
                else:
                    d_o = np.array([-1.0 if role == "l_hand" else 1.0, 0.0, 0.0], dtype=np.float64)
            # Inward palm normal in bind pose: toward centerline (+X for L, -X for R) if arms hang down,
            # else -Z (palms down) for T-pose arms pointing sideways along +-X.
            if abs(float(d_o[2])) > 0.65:
                n_in = np.array([1.0 if role == "l_hand" else -1.0, 0.0, 0.0], dtype=np.float64)
            else:
                n_in = np.array([0.0, 0.0, -1.0], dtype=np.float64)
            # Orthonormalize: VaM lHand has (-X = fingers, -Z = palm_in, +Y = palm_spread)
            #                 VaM rHand has (+X = fingers, -Z = palm_in, +Y = palm_spread)
            if role == "l_hand":
                x_ax = -d_o
                y_ax = rt.unit_vec(np.cross(n_in, d_o), (0.0, 1.0, 0.0))
                z_ax = rt.unit_vec(np.cross(x_ax, y_ax), -n_in)
            else:
                x_ax = d_o
                y_ax = rt.unit_vec(np.cross(d_o, n_in), (0.0, 1.0, 0.0))
                z_ax = rt.unit_vec(np.cross(x_ax, y_ax), -n_in)
            return np.stack([x_ax, y_ax, z_ax], axis=-1)
        if role in ("l_foot", "r_foot"):
            toe_role = "l_toe" if role == "l_foot" else "r_toe"
            if toe_role in jmap:
                f_fwd = rt.unit_vec(bind_pos_o[jmap[toe_role]] - bind_pos_o[ji], (0.0, 1.0, 0.0))
            else:
                f_fwd = np.array([0.0, 1.0, 0.0], dtype=np.float64)
            f_up_hint = np.array([0.0, 0.0, 1.0], dtype=np.float64)
            x_ax = rt.unit_vec(np.cross(f_fwd, f_up_hint), (1.0, 0.0, 0.0))
            z_ax = rt.unit_vec(np.cross(x_ax, f_fwd), (0.0, 0.0, 1.0))
            return np.stack([x_ax, f_fwd, z_ax], axis=-1)
        return np.eye(3, dtype=np.float64)

    wpos_o: Dict[str, np.ndarray] = {}
    wrot_o: Dict[str, np.ndarray] = {}
    for role, cname in role_to_ctrl.items():
        if role not in jmap:
            continue
        ji = jmap[role]
        p_o = (wpos_bvh[:, ji, :] * scale) @ c_bvh.T
        R_o = np.einsum("ij,fjk,lk->fil", c_bvh, wrot_bvh[:, ji], c_bvh)
        R_align = _bvh_end_bind_mat(role, ji)
        R_o = np.einsum("fij,jk->fik", R_o, R_align)
        q_o = rt.rotmats_to_quats(R_o)
        wpos_o[cname] = rt.resample_vec3_track(src_t, p_o, dst_t)
        wrot_o[cname] = rt.resample_quat_track(src_t, q_o, dst_t)

    ev = solve_vam_controllers_to_ostim(wpos_o, wrot_o, F)
    return ev, dur


# ---------------------------------------------------------------------------
# VaM Scene / .var / Timeline Extraction & OStimGTA Packaging
# ---------------------------------------------------------------------------

def _infer_vam_sex(person_atom: Dict[str, Any], default_idx: int) -> str:
    # 1. Explicit VaM geometry.character preset name
    geom_st: Optional[Dict[str, Any]] = None
    for st in person_atom.get("storables") or []:
        if isinstance(st, dict) and st.get("id") == "geometry":
            geom_st = st
            ch = str(st.get("character") or "").lower()
            if any(k in ch for k in ("male", "gianni", "michael", "futa", "man", "guy", "boy")) and "female" not in ch:
                return "male"
            if any(k in ch for k in ("female", "woman", "girl", "maria", "victoria", "eva", "julie")):
                return "female"

    # 2. Person atom id (e.g. "FEMALE", "Male", "Girl1", "Guy")
    aid = str(person_atom.get("id") or "").lower()
    if aid:
        tokens = [t for t in re.split(r"[^a-z]+", aid) if t]
        if any(t in ("female", "woman", "girl", "lady", "she", "her", "wife", "gf") or t.startswith("female") for t in tokens):
            return "female"
        if any(t in ("male", "man", "guy", "boy", "he", "him", "bf", "futa") or (t.startswith("male") and not t.startswith("female")) for t in tokens):
            return "male"

    # 3. Clothing / hair / morph gender paths inside geometry storable (e.g. /Custom/Clothing/Female/...)
    if geom_st is not None:
        f_votes = 0
        m_votes = 0
        for key in ("clothing", "hair"):
            for item in geom_st.get(key) or []:
                if not isinstance(item, dict):
                    continue
                if item.get("enabled") in ("false", False, "0", 0):
                    continue
                blob = f"{item.get('id', '')} {item.get('internalId', '')}".lower().replace("\\", "/")
                if "/female/" in blob or "female" in blob or "genesis2female" in blob:
                    f_votes += 2
                elif "/male/" in blob or "genesis2male" in blob or re.search(r"(^|[^a-z])male([^a-z]|$)", blob):
                    m_votes += 2
        if f_votes != m_votes:
            return "female" if f_votes > m_votes else "male"

    return "male" if default_idx == 0 else "female"


def _infer_vam_actions(clip_name: str, scene_title: str, actor_sexes: List[str], valid_actions: set[str]) -> List[Dict[str, Any]]:
    text = f"{scene_title} {clip_name}".lower()
    n = len(actor_sexes)
    out: List[Dict[str, Any]] = []

    def add(atype: str, a: int, t: int) -> None:
        if valid_actions and atype not in valid_actions:
            return
        if 0 <= a < n and 0 <= t < n:
            out.append({"type": atype, "actor": a, "target": t})

    if n == 1:
        if any(k in text for k in ("masturb", "dildo", "touch", "play", "jerk")):
            add("malemasturbation" if actor_sexes[0] == "male" else "femalemasturbation", 0, 0)
        elif any(k in text for k in ("dance", "twerk")):
            add("dancing", 0, 0)
        return out

    m_idx = next((i for i, sx in enumerate(actor_sexes) if sx == "male"), 0)
    f_idx = next((i for i, sx in enumerate(actor_sexes) if sx == "female"), 1 if m_idx == 0 else 0)

    if any(k in text for k in ("cum", "climax", "creampie", "finish")):
        if "face" in text or "facial" in text:
            add("ejaculation_on_face", m_idx, f_idx)
        elif "chest" in text or "tit" in text:
            add("ejaculation_on_chest", m_idx, f_idx)
        else:
            add("internalclimax", m_idx, f_idx)
    has_bj = any(k in text for k in ("blowjob", "bj", "oral", "suck", "deepthroat"))
    has_hj = any(k in text for k in ("handjob", "hj", "twohand", "2h", "jerk", "stroke"))
    if any(k in text for k in ("anal",)):
        add("analsex", m_idx, f_idx)
    elif has_bj or has_hj:
        if has_bj:
            add("blowjob", f_idx, m_idx)
        if has_hj:
            add("handjob", f_idx, m_idx)
    elif any(k in text for k in ("footjob", "fj")):
        add("footjob", f_idx, m_idx)
    elif any(k in text for k in ("boobjob", "titjob", "paizuri")):
        add("boobjob", f_idx, m_idx)
    elif any(k in text for k in ("missionary", "doggy", "cowgirl", "sex", "vaginal", "ride", "fuck")):
        add("vaginalsex", m_idx, f_idx)
    elif any(k in text for k in ("kiss",)):
        add("kissing", m_idx, f_idx)
    else:
        add("cuddling", m_idx, f_idx)
    return out


_UNSUPPORTED_ANIM_HINTS = (
    "autothruster",
    "poseme",
    "vmdplay",
    "animationpattern",
    "timeline_unused",
)


def _extract_scene_atom_transforms(scene_json: Dict[str, Any]) -> Dict[str, Tuple[np.ndarray, np.ndarray]]:
    """Record Unity world-space `(pos, quat)` for every atom's `control` storable in a scene."""
    out: Dict[str, Tuple[np.ndarray, np.ndarray]] = {}
    for atom in scene_json.get("atoms") or []:
        if not isinstance(atom, dict):
            continue
        aid = str(atom.get("id") or "").strip()
        if not aid:
            continue
        pos = np.zeros(3, dtype=np.float64)
        rot = np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)
        for st in atom.get("storables") or []:
            if not isinstance(st, dict):
                continue
            if str(st.get("id") or "") == "control":
                p = _parse_vec3_dict(st.get("position"))
                if p is not None:
                    pos = p
                rr = st.get("rotation") or {}
                if isinstance(rr, dict) and any(k in rr for k in ("x", "y", "z")):
                    rot = unity_euler_to_quat_lh(_parse_f(rr.get("x")), _parse_f(rr.get("y")), _parse_f(rr.get("z")))
                break
        out[aid] = (pos, rot)
    return out


def _extract_motion_anim_clip(atom: Dict[str, Any]) -> Optional[Dict[str, Any]]:
    """Synthesize a Timeline-compatible clip from native VaM MotionAnimationControl `steps[]`."""
    controllers: List[Dict[str, Any]] = []
    max_t = 0.0
    is_loop = True
    for st in atom.get("storables") or []:
        if not isinstance(st, dict):
            continue
        sid = str(st.get("id") or "")
        if not sid.endswith("Animation") and not sid.endswith("MotionAnimation"):
            continue
        anim = st.get("animation") if isinstance(st.get("animation"), dict) else st
        steps = anim.get("steps")
        if not isinstance(steps, list) or len(steps) < 2:
            continue
        cname = sid[:-len("MotionAnimation")] if sid.endswith("MotionAnimation") else sid[:-len("Animation")]
        if not cname:
            continue
        if not cname.endswith("Control"):
            cname = f"{cname}Control"
        if _is_enabled_flag(anim.get("loop"), True) is False:
            is_loop = False
        xs: List[Dict[str, Any]] = []
        ys: List[Dict[str, Any]] = []
        zs: List[Dict[str, Any]] = []
        rxs: List[Dict[str, Any]] = []
        rys: List[Dict[str, Any]] = []
        rzs: List[Dict[str, Any]] = []
        rws: List[Dict[str, Any]] = []
        for idx, step in enumerate(steps):
            if not isinstance(step, dict):
                continue
            t = _parse_f(step.get("timeStep"), float(idx))
            max_t = max(max_t, t)
            pv = _parse_vec3_dict(step.get("position"))
            if pv is not None:
                xs.append({"t": t, "v": float(pv[0]), "c": _CURVE_LINEAR})
                ys.append({"t": t, "v": float(pv[1]), "c": _CURVE_LINEAR})
                zs.append({"t": t, "v": float(pv[2]), "c": _CURVE_LINEAR})
            rv = step.get("rotation")
            if isinstance(rv, dict) and any(k in rv for k in ("x", "y", "z")):
                q = unity_euler_to_quat_lh(_parse_f(rv.get("x")), _parse_f(rv.get("y")), _parse_f(rv.get("z")))
                rxs.append({"t": t, "v": float(q[0]), "c": _CURVE_LINEAR})
                rys.append({"t": t, "v": float(q[1]), "c": _CURVE_LINEAR})
                rzs.append({"t": t, "v": float(q[2]), "c": _CURVE_LINEAR})
                rws.append({"t": t, "v": float(q[3]), "c": _CURVE_LINEAR})
        if len(xs) >= 2 or len(rxs) >= 2:
            ctrl_entry: Dict[str, Any] = {
                "Controller": cname,
                "ControlPosition": "1" if len(xs) >= 2 else "0",
                "ControlRotation": "1" if len(rxs) >= 2 else "0",
            }
            if len(xs) >= 2:
                ctrl_entry["X"], ctrl_entry["Y"], ctrl_entry["Z"] = xs, ys, zs
            if len(rxs) >= 2:
                ctrl_entry["RotX"], ctrl_entry["RotY"], ctrl_entry["RotZ"], ctrl_entry["RotW"] = rxs, rys, rzs, rws
            controllers.append(ctrl_entry)
    if not controllers:
        return None
    return {
        "AnimationName": "MotionAnimation",
        "AnimationLength": max(0.2, max_t),
        "Loop": "1" if is_loop else "0",
        "NextAnimationName": "",
        "Controllers": controllers,
    }


def _extract_person_timelines(scene_json: Dict[str, Any]) -> Tuple[List[Dict[str, Any]], List[str]]:
    """Extract all Person atoms that have VamTimeline or MotionAnimationControl clips."""
    persons: List[Dict[str, Any]] = []
    unsupported_seen: set[str] = set()
    for atom in scene_json.get("atoms") or []:
        if not isinstance(atom, dict):
            continue
        atype = str(atom.get("type") or "")
        if "animationpattern" in atype.lower():
            unsupported_seen.add("AnimationPattern")
        if atype != "Person":
            continue
        root_p = np.zeros(3, dtype=np.float64)
        root_q = np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)
        storable_rest: Dict[str, Dict[str, Any]] = {}
        raw_clips: List[Dict[str, Any]] = []
        for st in atom.get("storables") or []:
            if not isinstance(st, dict):
                continue
            sid = str(st.get("id") or "")
            sid_low = sid.lower()
            for hint in _UNSUPPORTED_ANIM_HINTS:
                if hint in sid_low and "timeline" not in sid_low:
                    unsupported_seen.add(sid.split("_")[-1] if "_" in sid else sid)
            if sid == "control":
                rp = _parse_vec3_dict(st.get("position"))
                if rp is not None:
                    root_p = rp
                rr = st.get("rotation") or {}
                if isinstance(rr, dict) and any(k in rr for k in ("x", "y", "z")):
                    root_q = unity_euler_to_quat_lh(_parse_f(rr.get("x")), _parse_f(rr.get("y")), _parse_f(rr.get("z")))
            elif sid.endswith("Control"):
                rp = _parse_vec3_dict(st.get("position"))
                rr = st.get("rotation") or {}
                rq = (
                    unity_euler_to_quat_lh(_parse_f(rr.get("x")), _parse_f(rr.get("y")), _parse_f(rr.get("z")))
                    if (isinstance(rr, dict) and any(k in rr for k in ("x", "y", "z")))
                    else None
                )
                pos_state = str(st.get("positionState") or "On").strip().lower()
                rot_state = str(st.get("rotationState") or "On").strip().lower()
                storable_rest[sid] = {
                    "pos": rp,
                    "rot": rq,
                    "pos_active": pos_state != "off",
                    "rot_active": rot_state != "off",
                }
            if "timeline" in sid_low or (isinstance(st.get("Animation"), dict) and "Clips" in st["Animation"]) or isinstance(st.get("Clips"), list):
                anim = st.get("Animation") if isinstance(st.get("Animation"), dict) else st
                for cl in anim.get("Clips") or []:
                    if isinstance(cl, dict) and (cl.get("Controllers") or cl.get("FloatParams")):
                        raw_clips.append(cl)
        clips = _merge_timeline_clips(raw_clips)
        if not clips:
            ma_clip = _extract_motion_anim_clip(atom)
            if ma_clip is not None:
                clips = [ma_clip]
        if clips:
            persons.append({
                "id": str(atom.get("id") or f"Person_{len(persons)}"),
                "sex": _infer_vam_sex(atom, len(persons)),
                "root_p": root_p,
                "root_q": root_q,
                "storable_rest": storable_rest,
                "clips": clips,
            })
    return persons, sorted(unsupported_seen)


def convert_vam_inputs(
    input_paths: Sequence[str],
    out_dir: str,
    *,
    pack_name: Optional[str] = None,
    fps: float = ow.OANIM_TARGET_FPS,
    max_scenes: Optional[int] = None,
    link_to_hubs: bool = True,
    bake_contacts_after: bool = False,
    log_cb: Optional[Callable[[str], None]] = None,
) -> Dict[str, Any]:
    """Convert VaM `.var`, Timeline `.json`/`.vap`, and/or `.bvh` files into OStimGTA."""
    def log(msg: str) -> None:
        if log_cb:
            log_cb(msg)
        else:
            print(msg, flush=True)

    source_files: List[str] = []
    exts = (".var", ".json", ".vap", ".bvh")
    for inp in input_paths:
        if os.path.isdir(inp):
            for root_d, _, fns in os.walk(inp):
                for fn in sorted(fns):
                    if fn.lower().endswith(exts) and fn.lower() != "meta.json":
                        source_files.append(os.path.join(root_d, fn))
        elif os.path.isfile(inp) and inp.lower().endswith(exts):
            source_files.append(os.path.abspath(inp))

    if not source_files:
        raise FileNotFoundError(f"No VaM (.var/.json/.vap/.bvh) files found in {input_paths}")

    if not pack_name:
        stem = os.path.splitext(os.path.basename(source_files[0]))[0]
        # Strip VaM version suffix like `.6` or creator prefix gracefully
        clean = re.sub(r"\.\d+$", "", stem)
        pack_name = "VaM_" + rt.sanitize_id(clean, "Pack")

    out_dir_abs = os.path.abspath(out_dir)
    anim_dir = os.path.join(out_dir_abs, "animations")
    os.makedirs(anim_dir, exist_ok=True)
    valid_actions = rt.load_valid_ostim_actions(os.path.join(out_dir_abs, "data"))

    # Collect normalized tasks: each item is (scene_title, clip_name, is_looping, next_clip_name, actors_spec)
    # where actors_spec = List[(sex, eval_dict)] + duration
    scene_jobs: List[Dict[str, Any]] = []
    licenses_seen: List[str] = []
    unsupported_plugins_seen: set[str] = set()

    def _enqueue_standalone_clips(jname: str, raw_clips: Sequence[Dict[str, Any]], meta_title: str) -> None:
        merged_clips = _merge_timeline_clips(raw_clips)
        for cl in merged_clips:
            cname = str(cl.get("AnimationName") or "Clip").strip()
            dur = max(0.2, _parse_f(cl.get("AnimationLength"), 2.0))
            is_loop = _is_enabled_flag(cl.get("Loop"), True)
            nxt_name = str(cl.get("NextAnimationName") or "").strip()
            dummy_person = {
                "id": "Person",
                "sex": "female",
                "root_p": np.zeros(3, dtype=np.float64),
                "root_q": np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64),
                "storable_rest": {},
            }
            scene_jobs.append({
                "kind": "timeline",
                "title": meta_title or os.path.splitext(os.path.basename(jname))[0],
                "clip_name": cname,
                "duration": dur,
                "loop": is_loop,
                "next_name": nxt_name,
                "actors": [(dummy_person, cl)],
                "atom_transforms": {},
            })

    def _ingest_json(jname: str, data: Dict[str, Any], meta_title: str) -> None:
        if not isinstance(data, dict):
            return
        # Case A: Full VaM Scene JSON (`atoms[]`)
        if "atoms" in data:
            atom_transforms = _extract_scene_atom_transforms(data)
            persons, unsup = _extract_person_timelines(data)
            unsupported_plugins_seen.update(unsup)
            if not persons:
                return
            # Order male first (slot 0), female second (slot 1) to match OStim MF convention
            if len(persons) == 2 and persons[0]["sex"] == "female" and persons[1]["sex"] == "male":
                persons = [persons[1], persons[0]]

            # Group & MERGE multi-layer clips (e.g. 'Main' + 'Hands' layers!) sharing AnimationName
            def _merge_layer_clips(clip_list: List[Dict[str, Any]]) -> Dict[str, Any]:
                merged = dict(clip_list[0])
                ctrls: Dict[str, Dict[str, Any]] = {}
                fparams: List[Dict[str, Any]] = []
                for cl in clip_list:
                    for ct in cl.get("Controllers") or []:
                        if isinstance(ct, dict) and ct.get("Controller"):
                            ctrls[ct["Controller"]] = ct
                    for fp in cl.get("FloatParams") or []:
                        if isinstance(fp, dict):
                            fparams.append(fp)
                    if not merged.get("NextAnimationName") and cl.get("NextAnimationName"):
                        merged["NextAnimationName"] = cl["NextAnimationName"]
                merged["Controllers"] = list(ctrls.values())
                merged["FloatParams"] = fparams
                return merged

            clip_names_ordered: List[str] = []
            by_person_clip: List[Dict[str, Dict[str, Any]]] = []
            for p in persons:
                grouped: Dict[str, List[Dict[str, Any]]] = {}
                for cl in p["clips"]:
                    cname = str(cl.get("AnimationName") or "Clip").strip()
                    ck = cname.lower()
                    grouped.setdefault(ck, []).append(cl)
                    if ck not in [x.lower() for x in clip_names_ordered]:
                        clip_names_ordered.append(cname)
                pmap = {ck: _merge_layer_clips(lst) for ck, lst in grouped.items() if any(c.get("Controllers") for c in lst)}
                by_person_clip.append(pmap)

            for cname in clip_names_ordered:
                ck = cname.lower()
                active_actors = [(p, pmap[ck]) for p, pmap in zip(persons, by_person_clip) if ck in pmap]
                if not active_actors:
                    continue
                dur = max(0.2, min(_parse_f(cl.get("AnimationLength"), 2.0) for _, cl in active_actors))
                is_loop = any(_is_enabled_flag(cl.get("Loop"), True) for _, cl in active_actors)
                nxt_name = next((str(cl.get("NextAnimationName") or "").strip() for _, cl in active_actors if cl.get("NextAnimationName")), "")
                scene_jobs.append({
                    "kind": "timeline",
                    "title": meta_title or os.path.splitext(os.path.basename(jname))[0],
                    "clip_name": cname,
                    "duration": dur,
                    "loop": is_loop,
                    "next_name": nxt_name,
                    "actors": active_actors,
                    "atom_transforms": atom_transforms,
                })
            return

        # Case B: Standalone VamTimeline JSON (`Clips[]`)
        if "Clips" in data and isinstance(data["Clips"], list):
            _enqueue_standalone_clips(jname, data["Clips"], meta_title)
            return

        # Case C: Top-level `{"Animation": {"Clips": [...]}}` export
        anim_top = data.get("Animation")
        if isinstance(anim_top, dict) and isinstance(anim_top.get("Clips"), list):
            _enqueue_standalone_clips(jname, anim_top["Clips"], meta_title)
            return

        # Case D: `.vap` plugin preset (`storables[]` containing Timeline `Animation.Clips` or `Clips`)
        if isinstance(data.get("storables"), list):
            found_clips: List[Dict[str, Any]] = []
            for st in data["storables"]:
                if not isinstance(st, dict):
                    continue
                if isinstance(st.get("Animation"), dict) and isinstance(st["Animation"].get("Clips"), list):
                    found_clips.extend(st["Animation"]["Clips"])
                elif isinstance(st.get("Clips"), list):
                    found_clips.extend(st["Clips"])
            if found_clips:
                _enqueue_standalone_clips(jname, found_clips, meta_title)

    for sf in source_files:
        low = sf.lower()
        if low.endswith(".var"):
            with zipfile.ZipFile(sf, "r") as zf:
                meta_title = os.path.splitext(os.path.basename(sf))[0]
                if "meta.json" in zf.namelist():
                    try:
                        m = json.loads(zf.read("meta.json").decode("utf-8", "replace"))
                        lic = str(m.get("licenseType") or "")
                        if lic:
                            licenses_seen.append(lic)
                        meta_title = str(m.get("packageName") or meta_title)
                    except Exception:
                        pass
                for name in sorted(zf.namelist()):
                    nl = name.lower()
                    if nl == "meta.json":
                        continue
                    if nl.endswith((".json", ".vap")):
                        try:
                            jobj = json.loads(zf.read(name).decode("utf-8", "replace"))
                            _ingest_json(name, jobj, meta_title)
                        except Exception:
                            continue
                    elif nl.endswith(".bvh"):
                        try:
                            bvh_txt = zf.read(name).decode("utf-8", "replace")
                            scene_jobs.append({
                                "kind": "bvh",
                                "title": meta_title,
                                "clip_name": os.path.splitext(os.path.basename(name))[0],
                                "bvh_text": bvh_txt,
                            })
                        except Exception:
                            continue
        elif low.endswith((".json", ".vap")):
            jobj = json.loads(open(sf, "r", encoding="utf-8", errors="replace").read())
            _ingest_json(sf, jobj, os.path.splitext(os.path.basename(sf))[0])
        elif low.endswith(".bvh"):
            scene_jobs.append({
                "kind": "bvh",
                "title": os.path.splitext(os.path.basename(sf))[0],
                "clip_name": os.path.splitext(os.path.basename(sf))[0],
                "bvh_text": open(sf, "r", encoding="utf-8", errors="replace").read(),
            })

    if max_scenes is not None and max_scenes > 0:
        scene_jobs = scene_jobs[:max_scenes]

    log(
        f"[VaM] Pack '{pack_name}': {len(source_files)} file(s), {len(scene_jobs)} animation clip(s)"
        + (f", license={sorted(set(licenses_seen))}" if licenses_seen else "")
    )
    if not scene_jobs:
        hint = (
            f" (found procedural/unsupported plugins: {', '.join(sorted(unsupported_plugins_seen))})"
            if unsupported_plugins_seen
            else ""
        )
        log(
            f"[VaM] WARNING: No convertible keyframe clips (VamTimeline / MotionAnimationControl / BVH) found in '{pack_name}'{hint}."
        )

    new_manifest_clips: Dict[str, Dict[str, Any]] = {}
    generated_scenes: List[Tuple[str, Dict[str, Any]]] = []
    clipname_to_sceneid: Dict[str, str] = {}
    used_scene_ids: set[str] = set()
    pack_prefix = rt.sanitize_id(pack_name, "vam").lower()

    for idx, job in enumerate(scene_jobs):
        cname = job["clip_name"]
        base_id = rt.sanitize_id(f"{pack_prefix}_{cname}", f"{pack_prefix}_{idx}").lower()
        scene_id = base_id
        dup = 2
        while scene_id in used_scene_ids:
            scene_id = f"{base_id}_{dup}"
            dup += 1
        used_scene_ids.add(scene_id)
        clipname_to_sceneid[cname.lower()] = scene_id

        if job["kind"] == "bvh":
            ev, dur = convert_bvh_to_ostim_eval(job["bvh_text"], target_fps=fps)
            evals = [ev]
            actor_sexes = ["female"]
            is_loop = True
        else:
            dur = float(job["duration"])
            is_loop = bool(job["loop"])
            num_intervals = max(1, int(round(dur * fps)))
            num_frames = num_intervals + 1
            sample_times = np.linspace(0.0, dur, num_frames, dtype=np.float64)

            evals = []
            actor_sexes = []
            atom_transforms = job.get("atom_transforms") or {}
            # Two-pass evaluation so cross-atom `Parent` references between Person atoms resolve cleanly
            unity_by_person: Dict[str, Tuple[Dict[str, np.ndarray], Dict[str, np.ndarray]]] = {}
            actor_cmaps: List[Tuple[Dict[str, Any], Dict[str, Any], Dict[str, Dict[str, Any]]]] = []
            for p_info, cl in job["actors"]:
                cmap = {ct["Controller"]: ct for ct in cl.get("Controllers") or [] if isinstance(ct, dict) and ct.get("Controller")}
                actor_cmaps.append((p_info, cl, cmap))
                wp_u, wr_u = eval_timeline_controller_world(
                    cmap,
                    p_info["root_p"],
                    p_info["root_q"],
                    sample_times,
                    storable_rest=p_info.get("storable_rest"),
                    external_atoms=atom_transforms,
                    return_unity=True,
                )
                unity_by_person[p_info["id"]] = (wp_u, wr_u)

            for p_info, cl, cmap in actor_cmaps:
                other_persons = {pid: tr for pid, tr in unity_by_person.items() if pid != p_info["id"]}
                wpos_o, wrot_o = eval_timeline_controller_world(
                    cmap,
                    p_info["root_p"],
                    p_info["root_q"],
                    sample_times,
                    storable_rest=p_info.get("storable_rest"),
                    external_atoms=atom_transforms,
                    external_person_ctrls=other_persons,
                )
                ev = solve_vam_controllers_to_ostim(
                    wpos_o, wrot_o, num_frames,
                    float_params=cl.get("FloatParams") or (),
                    sample_times=sample_times,
                )
                evals.append(ev)
                actor_sexes.append(p_info["sex"])

        # Shared group alignment (shifts VaM bed-height scenes cleanly onto floor Z = 0.02m!)
        pelvis_list = [ev["pelvis_pos"] for ev in evals]
        support_list = [ev["support_pts"] for ev in evals]
        aligned_pelvis, shift = rt.align_group_stage(
            pelvis_list,
            support_list,
            preserve_near_zero_floor=True,
            target_floor_z=0.02,
        )

        actor_entries: List[Dict[str, Any]] = []
        for slot_idx, (sex, ev, rp) in enumerate(zip(actor_sexes, evals, aligned_pelvis)):
            stem = f"{scene_id}_{slot_idx}"
            out_oanim = os.path.join(anim_dir, f"{stem}.oanim")

            q_deltas = ev["q_deltas"]
            q_pelvis = q_deltas[:, 0, :]
            joints_ev = ev.get("joints") or {}
            if "spine0" in joints_ev:
                spine0_off = joints_ev["spine0"] - ev["pelvis_pos"]
            else:
                spine0_off = rt.compute_spine0_off(q_pelvis, q_deltas[:, 1, :])

            meta = ow.write_oanim_v2(
                out_oanim,
                root_pos=rp,
                root_rot_delta=q_pelvis,
                spine0_off=spine0_off,
                q_deltas=q_deltas,
                slot_ids=ev["slot_ids"],
                duration=dur,
                fps=fps,
                is_looping=is_loop,
                sky_pelvis_height_m=VAM_STANDING_HIP_HEIGHT_M,
                source_rig=ow.OANIM_RIG_VAM,
            )
            ow.verify_oanim_file(out_oanim)
            meta["path"] = f"animations/{stem}.oanim"
            meta["pack"] = pack_name
            meta["sourceFormat"] = f"vam_{job['kind']}"
            new_manifest_clips[stem] = meta

            a_entry: Dict[str, Any] = {
                "animationIndex": slot_idx,
                "scale": 1.0,
                "intendedSex": sex,
            }
            if sex == "male":
                a_entry["sosBend"] = 4
            min_z = float(np.percentile((ev["support_pts"][..., 2] + shift[2]), 5.0))
            if min_z <= 0.12:
                a_entry["feetOnGround"] = True
            actor_entries.append(a_entry)

        actions = _infer_vam_actions(cname, job["title"], actor_sexes, valid_actions)
        tags = sorted(set(["vam", job["kind"], f"{len(actor_entries)}p"]))

        scene_obj: Dict[str, Any] = {
            "name": f"[VaM] {cname}",
            "modpack": pack_name,
            "length": round(dur, 4),
            "defaultSpeed": 1,
            "tags": tags,
            "speeds": [
                {"animation": scene_id, "playbackSpeed": 0.75, "displaySpeed": 0.75},
                {"animation": scene_id, "playbackSpeed": 1.0, "displaySpeed": 1.0},
                {"animation": scene_id, "playbackSpeed": 1.35, "displaySpeed": 1.35},
            ],
            "actors": actor_entries,
            "actions": actions,
            "navigations": [],
            "_vam_next": job.get("next_name", ""),
        }
        generated_scenes.append((scene_id, scene_obj))

    # Materialize VaM NextAnimationName links + sequential pack navigation
    for idx, (sid, sobj) in enumerate(generated_scenes):
        nxt_raw = str(sobj.pop("_vam_next", "")).strip()
        navs = sobj["navigations"]
        if nxt_raw and nxt_raw.lower() in clipname_to_sceneid:
            dest = clipname_to_sceneid[nxt_raw.lower()]
            if dest != sid:
                navs.append({"destination": dest, "description": f"Next: {nxt_raw}", "priority": 20})
        if len(generated_scenes) > 1:
            nxt_sid, nxt_obj = generated_scenes[(idx + 1) % len(generated_scenes)]
            if not any(n["destination"] == nxt_sid for n in navs):
                navs.append({"destination": nxt_sid, "description": f"Next: {nxt_obj['name']}", "priority": 10})

    manifest_path = rt.merge_manifest_animations(out_dir_abs, new_manifest_clips)
    hub_info = rt.write_pack_scenes_and_hubs(
        out_dir_abs,
        pack_name,
        generated_scenes,
        link_to_ostim_hubs=link_to_hubs,
    )

    if bake_contacts_after:
        import bake_contacts as bc
        log("[VaM] Re-baking data/contact_tracks.bin...")
        bc.bake_dist(out_dir_abs, log=log)

    summary = {
        "pack_name": pack_name,
        "files": len(source_files),
        "clips_written": len(new_manifest_clips),
        "scenes_written": len(generated_scenes),
        "hubs_written": hub_info["hubs_written"],
        "licenses": sorted(set(licenses_seen)),
        "manifest_path": manifest_path,
    }
    log(
        f"[VaM] Done: {summary['scenes_written']} scenes, {summary['clips_written']} .oanim clips, "
        f"hubs={summary['hubs_written']}"
    )
    return summary


def main() -> None:
    ap = argparse.ArgumentParser(description="Convert Virt-A-Mate (.var / Timeline .json / .bvh) to OStimGTA.")
    ap.add_argument("inputs", nargs="+", help="One or more .var, .json, .vap, .bvh files or folders")
    ap.add_argument("--out-dir", default=r"z:\PycharmProjects\GTA-mods\mod_OStim_GTA\dist\OStimGTA", help="OStimGTA output directory")
    ap.add_argument("--pack-name", default=None, help="OStim modpack name (default: derived from input filename)")
    ap.add_argument("--fps", type=float, default=ow.OANIM_TARGET_FPS, help="Target bake FPS (default: 30)")
    ap.add_argument("--max-scenes", type=int, default=None, help="Optional cap on scenes converted")
    ap.add_argument("--no-hubs", action="store_true", help="Do not create or link hub JSONs")
    ap.add_argument("--bake-contacts", action="store_true", help="Re-bake data/contact_tracks.bin after conversion")
    args = ap.parse_args()

    convert_vam_inputs(
        args.inputs,
        args.out_dir,
        pack_name=args.pack_name,
        fps=args.fps,
        max_scenes=args.max_scenes,
        link_to_hubs=not args.no_hubs,
        bake_contacts_after=args.bake_contacts,
    )


if __name__ == "__main__":
    main()
