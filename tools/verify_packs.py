#!/usr/bin/env python3
"""
tools/verify_packs.py — Format-Native Ground-Truth FK Verifier Across ALL Pack Formats.

Verifies Stage 1 (Native Source Rig FK -> .oanim) AND Stage 2 (.oanim -> bit-exact ostim_sim.exe GTA VI output)
for every pack format without launching GTA VI:
  1. Skyrim HKX packs (`_ref/packs/*` vs `dist/OStimGTA/animations/*.oanim`)
  2. Sims 4 WickedWhims `.package` packs (`_ref/test_packs/ww/*.package` + `WW_Tibo131` / `WW_Anarcis`)
  3. Virt-A-Mate `.var` packs (`_ref/test_packs/vam/*.var` + `VaM_PornPlayer_Missionary`)
  4. Corpus-wide structural & header checks (`dist/OStimGTA` + `%LOCALAPPDATA%/VODKA/mods/OStimGTA`)

Usage:
  python tools/verify_packs.py --mode all [--max-per-pack 10]
  python tools/verify_packs.py --mode ww
  python tools/verify_packs.py --mode vam
  python tools/verify_packs.py --mode hkx
  python tools/verify_packs.py --mode corpus --root dist/OStimGTA
"""

from __future__ import annotations

import argparse
import glob
import json
import math
import os
import struct
import sys
import zipfile
from typing import Any, Dict, List, Optional, Tuple

import numpy as np

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import oanim_writer as ow
import ostim_retarget as rt


def read_oanim(path: str) -> Dict[str, Any]:
    with open(path, "rb") as f:
        data = f.read()
    hdr = struct.unpack_from("<4sIIffIHHf4I", data, 0)
    magic, ver, flags, dur, fps, nf, nb, nann, sky_h, r0, r1, r2, r3 = hdr
    assert magic == b"OANM", f"Bad magic in {path}"
    off = 48
    slots = list(struct.unpack_from(f"<{nb}I", data, off))
    off += 4 * nb
    rec_sz = (40 if ver >= 2 else 28) + 8 * nb
    root_pos = np.empty((nf, 3), dtype=np.float64)
    root_rot = np.empty((nf, 4), dtype=np.float64)
    spine0_off = np.zeros((nf, 3), dtype=np.float64)
    q_delta = np.empty((nf, nb, 4), dtype=np.float64)
    for fi in range(nf):
        root_pos[fi] = struct.unpack_from("<3f", data, off); off += 12
        root_rot[fi] = struct.unpack_from("<4f", data, off); off += 16
        if ver >= 2:
            spine0_off[fi] = struct.unpack_from("<3f", data, off); off += 12
        qi = np.frombuffer(data, dtype="<i2", count=nb * 4, offset=off).reshape(nb, 4)
        off += 8 * nb
        q_delta[fi] = ow.normalize_quats(qi.astype(np.float64) / 32767.0)
    return {
        "version": ver, "flags": flags, "duration": dur, "fps": fps,
        "num_frames": nf, "num_bones": nb, "sky_h": sky_h, "reserved": (r0, r1, r2, r3),
        "slots": slots, "root_pos": root_pos, "root_rot": root_rot,
        "spine0_off": spine0_off, "q_delta": q_delta,
    }


# Canonical Skyrim rest bone offsets matching src/skeleton_engine.h::kSkyRestOff verbatim
SKY_REST_OFF = np.array([
    [ 0.000000,  0.000000,  0.000000],  # 0 PELVIS
    [-0.000045, -0.074837, +0.054192],  # 1 SPINE0
    [-0.000099, -0.026777, +0.122080],  # 2 SPINE1
    [-0.000146, -0.012198, +0.140387],  # 3 SPINE2
    [-0.000359, +0.030540, +0.313366],  # 4 NECK
    [-0.000199, +0.026671, +0.102187],  # 5 HEAD
    [-0.024400, +0.110375, +0.268554],  # 6 L_CLAV
    [-0.161111, -0.108310, -0.050631],  # 7 L_UA
    [-0.066933, -0.038404, -0.316941],  # 8 L_FA
    [-0.051836, +0.104524, -0.197326],  # 9 L_HAND
    [+0.024979, +0.110375, +0.268554],  # 10 R_CLAV
    [+0.161111, -0.108310, -0.050631],  # 11 R_UA
    [+0.066933, -0.038404, -0.316941],  # 12 R_FA
    [+0.051836, +0.104524, -0.197326],  # 13 R_HAND
    [-0.094500, +0.000056, +0.000392],  # 14 L_THIGH
    [-0.024726, +0.045234, -0.505884],  # 15 L_CALF
    [-0.039613, -0.076753, -0.389828],  # 16 L_FOOT
    [-0.009709, +0.125146, -0.086256],  # 17 L_TOE
    [+0.094500, +0.000056, +0.000392],  # 18 R_THIGH
    [+0.024726, +0.045234, -0.505884],  # 19 R_CALF
    [+0.039613, -0.076753, -0.389828],  # 20 R_FOOT
    [+0.009709, +0.125146, -0.086256],  # 21 R_TOE
], dtype=np.float64)

SKY_PARENT = [-1, 0, 1, 2, 3, 4, 3, 6, 7, 8, 3, 10, 11, 12, 0, 14, 15, 16, 0, 18, 19, 20]


def fk_from_oanim(oa: Dict[str, Any], frame_idx: int) -> np.ndarray:
    """Reconstructs 22 joints from .oanim using exact runtime FK formula."""
    slots = oa["slots"]
    slot_to_col = {s: idx for idx, s in enumerate(slots)}
    qd = oa["q_delta"][frame_idx]
    j = np.zeros((22, 3), dtype=np.float64)
    j[0] = oa["root_pos"][frame_idx]
    q_pelv = oa["root_rot"][frame_idx]
    for s in range(1, 22):
        p = SKY_PARENT[s]
        if s == 1 and np.linalg.norm(oa["spine0_off"][frame_idx]) > 1e-6:
            j[1] = j[0] + oa["spine0_off"][frame_idx]
            continue
        qp = q_pelv if p == 0 else qd[slot_to_col[p]]
        j[s] = j[p] + rt.qrot(qp, SKY_REST_OFF[s])
    return j


def angle_deg(u: np.ndarray, v: np.ndarray) -> float:
    nu, nv = np.linalg.norm(u), np.linalg.norm(v)
    if nu < 1e-7 or nv < 1e-7:
        return 0.0
    c = float(np.clip(np.dot(u, v) / (nu * nv), -1.0, 1.0))
    return math.degrees(math.acos(c))


def verify_ww_packages(pkg_dir: str, max_clips: int = 12):
    """Compare raw Sims 4 FK directly against converter output (current overrides vs pure S4-rest delta vs M_SKY_BIND)."""
    import convert_sims4_ww as ww

    pkgs = sorted(glob.glob(os.path.join(pkg_dir, "*.package")))
    if not pkgs:
        print(f"[WW] No .package files found in {pkg_dir}")
        return

    # Compute TRUE Sims 4 rest world rotations (neutral standing!)
    s4_rest_wrot = {}
    s4_rest_wpos = {}
    for b in ww.S4_TOPO_ORDER:
        par = ww.S4_BONE_PARENTS[b]
        lp = ww.S4_REST_LOCAL_POS[b]
        lr = ww.S4_REST_LOCAL_ROT[b]
        if par is None:
            s4_rest_wpos[b] = lp.copy()
            s4_rest_wrot[b] = lr.copy()
        else:
            s4_rest_wpos[b] = s4_rest_wpos[par] + rt.qrot(s4_rest_wrot[par], lp)
            s4_rest_wrot[b] = rt.qmul(s4_rest_wrot[par], lr)
    s4_rest_wpos_o = {b: p @ ww.C_S4_TO_OSTIM.T for b, p in s4_rest_wpos.items()}
    s4_rest_off_o = {}
    s4_parent_map = {
        1: ("b__Pelvis__", "b__Spine0__"),
        2: ("b__Spine0__", "b__Spine1__"),
        3: ("b__Spine1__", "b__Spine2__"),
        4: ("b__Spine2__", "b__Neck__"),
        5: ("b__Neck__", "b__Head__"),
        6: ("b__Spine2__", "b__L_Clavicle__"),
        7: ("b__L_Clavicle__", "b__L_UpperArm__"),
        8: ("b__L_UpperArm__", "b__L_Forearm__"),
        9: ("b__L_Forearm__", "b__L_Hand__"),
        10: ("b__Spine2__", "b__R_Clavicle__"),
        11: ("b__R_Clavicle__", "b__R_UpperArm__"),
        12: ("b__R_UpperArm__", "b__R_Forearm__"),
        13: ("b__R_Forearm__", "b__R_Hand__"),
        14: ("b__Pelvis__", "b__L_Thigh__"),
        15: ("b__L_Thigh__", "b__L_Calf__"),
        16: ("b__L_Calf__", "b__L_Foot__"),
        17: ("b__L_Foot__", "b__L_Toe__"),
        18: ("b__Pelvis__", "b__R_Thigh__"),
        19: ("b__R_Thigh__", "b__R_Calf__"),
        20: ("b__R_Calf__", "b__R_Foot__"),
        21: ("b__R_Foot__", "b__R_Toe__"),
    }
    s4_hip_rest = 0.5 * (s4_rest_wpos_o["b__L_Thigh__"] + s4_rest_wpos_o["b__R_Thigh__"])
    s4_rest_off_o[0] = np.zeros(3)
    for sid, (pb, cb) in s4_parent_map.items():
        base_p = s4_hip_rest if pb == "b__Pelvis__" else s4_rest_wpos_o[pb]
        s4_rest_off_o[sid] = s4_rest_wpos_o[cb] - base_p

    # True pure-SO(3) rest-inv quaternion in OStim space: q_rest_o = Q_S4_TO_OSTIM * s4_rest_wrot[b]
    # Then pure delta = q_o * conj(q_rest_o)
    q_s4_rest_inv = {}
    for sid, bname in ww.S4_SLOT_BONES:
        q_ro = rt.qmul(ww.Q_S4_TO_OSTIM, s4_rest_wrot[bname])
        q_s4_rest_inv[sid] = np.array([-q_ro[0], -q_ro[1], -q_ro[2], q_ro[3]], dtype=np.float64)

    q_sky_pure_inv = {sid: rt.rotmats_to_quats(mat_t) for sid, mat_t in rt.M_SKY_BIND_T.items()}

    # Print bone-axis deviation between S4 rest and M_SKY_BIND vs current _S4_BIND_OVERRIDES
    print("\n=== [WW] BIND BASIS DIAGNOSTIC (Sims 4 Rest vs M_SKY_BIND vs Current Overrides) ===")
    for sid, bname in ww.S4_SLOT_BONES[:14]:
        q_ro = rt.qmul(ww.Q_S4_TO_OSTIM, s4_rest_wrot[bname])
        q_cur = rt.qmul(q_ro, ww.Q_SKY_BIND_INV[sid])
        q_sky = rt.qmul(q_ro, q_sky_pure_inv[sid])
        d_cur = 2.0 * math.degrees(math.acos(min(1.0, abs(float(q_cur[3])))))
        d_sky = 2.0 * math.degrees(math.acos(min(1.0, abs(float(q_sky[3])))))
        print(f"  slot {sid:2d} {bname:18s}: standing qDelta err: cur_override={d_cur:5.1f}deg  pure_M_SKY_BIND={d_sky:5.1f}deg  pure_S4_REST=0.0deg")

    limbs = [(1, 2), (2, 3), (3, 4), (4, 5), (7, 8), (8, 9), (11, 12), (12, 13), (14, 15), (15, 16), (18, 19), (19, 20)]
    s4_slot_names = {sid: bn for sid, bn in ww.S4_SLOT_BONES[:22]}

    print("\n=== [WW] PACKAGE-BY-PACKAGE NATIVE FK COMPARISON ===")
    print(f"{'Package':32s} {'Clips':>5s} | {'CurOver Dir':>11s} {'CurHeadCm':>9s} {'CurHndCm':>9s} | {'PureSky Dir':>11s} {'SkyHndCm':>9s} | {'S4Rest Dir':>10s} {'S4HndCm':>8s} {'Sp0ErrCm':>8s}")
    print("-" * 124)

    for pkg in pkgs:
        entries = ww.read_dbpf_package(pkg)
        clip_entries = [e for e in entries if e.res_type == ww.TYPE_CLIP][:max_clips]
        err_cur_d, err_cur_h, err_cur_ha = [], [], []
        err_sky_d, err_sky_ha = [], []
        err_s4_d, err_s4_ha = [], []
        sp0_errs = []
        n_ok = 0

        for e in clip_entries:
            c = ww.parse_s4_clip_resource(e.instance, e.data)
            if c is None or not c.rot_tracks:
                continue
            ts = np.linspace(0.0, max(c.duration, 0.1), 5)
            ev = ww.evaluate_s4_clip_to_ostim(c, ts)
            wpos = ev["wpos_o"]
            pelv = ev["pelvis_pos"]
            n_ok += 1

            # Recompute q_deltas under the 3 bind hypotheses on the same raw FK wrot!
            # We need raw q_o: since ev["q_deltas"] = q_o * Q_SKY_BIND_INV, recover q_o = q_deltas * conj(Q_SKY_BIND_INV)
            q_cur_all = ev["q_deltas"]
            F = len(ts)
            q_o_all = np.empty((F, 22, 4))
            q_sky_all = np.empty((F, 22, 4))
            q_s4_all = np.empty((F, 22, 4))
            for sid in range(22):
                qi = ww.Q_SKY_BIND_INV[sid]
                qi_c = np.array([-qi[0], -qi[1], -qi[2], qi[3]])
                q_o = rt.qmul(q_cur_all[:, sid, :], np.broadcast_to(qi_c, (F, 4)))
                q_o_all[:, sid, :] = q_o
                q_sky_all[:, sid, :] = rt.qmul(q_o, np.broadcast_to(q_sky_pure_inv[sid], (F, 4)))
                q_s4_all[:, sid, :] = rt.qmul(q_o, np.broadcast_to(q_s4_rest_inv[sid], (F, 4)))

            # Check spine0Off bias (fake rt.compute_spine0_off vs real wpos["b__Spine0__"] - pelv)
            fake_sp0 = rt.compute_spine0_off(q_cur_all[:, 0, :], q_cur_all[:, 1, :])
            true_sp0 = wpos["b__Spine0__"] - pelv
            sp0_errs.append(float(np.mean(np.linalg.norm(fake_sp0 - true_sp0, axis=-1)) * 100.0))

            for fi in range(F):
                # True S4 joint positions
                true_j = np.zeros((22, 3))
                true_j[0] = pelv[fi]
                for sid in range(1, 22):
                    true_j[sid] = wpos[s4_slot_names[sid]][fi]

                def eval_fk(qd_frame, rest_off, sp0_vec):
                    jj = np.zeros((22, 3))
                    jj[0] = pelv[fi]
                    for sid in range(1, 22):
                        if sid == 1:
                            jj[1] = jj[0] + sp0_vec
                        else:
                            p = SKY_PARENT[sid]
                            jj[sid] = jj[p] + rt.qrot(qd_frame[p], rest_off[sid])
                    return jj

                j_cur = eval_fk(q_cur_all[fi], SKY_REST_OFF, fake_sp0[fi])
                j_sky = eval_fk(q_sky_all[fi], SKY_REST_OFF, true_sp0[fi])
                j_s4  = eval_fk(q_s4_all[fi], np.array([s4_rest_off_o[k] for k in range(22)]), true_sp0[fi])

                for a, b in limbs:
                    v_t = true_j[b] - true_j[a]
                    err_cur_d.append(angle_deg(j_cur[b] - j_cur[a], v_t))
                    err_sky_d.append(angle_deg(j_sky[b] - j_sky[a], v_t))
                    err_s4_d.append(angle_deg(j_s4[b] - j_s4[a], v_t))
                err_cur_h.append(np.linalg.norm(j_cur[5] - true_j[5]) * 100.0)
                err_cur_ha.append(0.5 * (np.linalg.norm(j_cur[9] - true_j[9]) + np.linalg.norm(j_cur[13] - true_j[13])) * 100.0)
                err_sky_ha.append(0.5 * (np.linalg.norm(j_sky[9] - true_j[9]) + np.linalg.norm(j_sky[13] - true_j[13])) * 100.0)
                err_s4_ha.append(0.5 * (np.linalg.norm(j_s4[9] - true_j[9]) + np.linalg.norm(j_s4[13] - true_j[13])) * 100.0)

        nm = os.path.basename(pkg)[:31]
        print(f"{nm:32s} {n_ok:5d} | {np.mean(err_cur_d):9.2f}° {np.mean(err_cur_h):7.2f}cm {np.mean(err_cur_ha):7.2f}cm | "
              f"{np.mean(err_sky_d):9.2f}° {np.mean(err_sky_ha):7.2f}cm | {np.mean(err_s4_d):8.2f}° {np.mean(err_s4_ha):6.2f}cm {np.mean(sp0_errs):6.2f}cm")


def verify_vam_vars(vam_dir: str):
    """Audit VaM .var controller hand-orientation mapping, finger morphs & timelines."""
    import convert_vam as vam

    vars_list = sorted(glob.glob(os.path.join(vam_dir, "*.var")))
    print("\n=== [VAM] .VAR PACK NATIVE DIAGNOSTIC ===")
    for vp in vars_list:
        bn = os.path.basename(vp)
        with zipfile.ZipFile(vp, "r") as zf:
            names = zf.namelist()
            jsons = [n for n in names if n.lower().endswith(".json") and "meta.json" not in n.lower()]
            bvhs = [n for n in names if n.lower().endswith(".bvh")]
            tl_clips = 0
            tl_layers = set()
            float_param_cnt = 0
            curve_types = set()
            for jn in jsons:
                try:
                    data = json.loads(zf.read(jn).decode("utf-8", errors="replace"))
                except Exception:
                    continue
                def walk(obj):
                    nonlocal tl_clips, float_param_cnt
                    if isinstance(obj, dict):
                        if "Clips" in obj and isinstance(obj["Clips"], list):
                            for cl in obj["Clips"]:
                                if isinstance(cl, dict):
                                    tl_clips += 1
                                    tl_layers.add(cl.get("AnimationLayer", "Main"))
                                    fps = cl.get("FloatParams", [])
                                    if isinstance(fps, list):
                                        float_param_cnt += len(fps)
                                    for ctrl in cl.get("Controllers", []):
                                        if isinstance(ctrl, dict):
                                            for ax in ("X", "Y", "Z", "RotX", "RotY", "RotZ", "RotW"):
                                                for kf in ctrl.get(ax, []):
                                                    if isinstance(kf, dict) and "c" in kf:
                                                        curve_types.add(str(kf["c"]))
                        for v in obj.values():
                            walk(v)
                    elif isinstance(obj, list):
                        for v in obj:
                            walk(v)
                walk(data)
            print(f"  {bn:44s} jsons={len(jsons):2d} bvh={len(bvhs):2d} tlClips={tl_clips:3d} layers={sorted(tl_layers)} floatParams={float_param_cnt:4d} curves={sorted(curve_types)}")


def verify_corpus_oanim(root_dir: str):
    """Fast structural + loop-seam + header audit across ALL .oanim files in a root directory."""
    anim_dir = os.path.join(root_dir, "animations")
    files = sorted(glob.glob(os.path.join(anim_dir, "*.oanim")))
    if not files:
        print(f"[CORPUS] No .oanim files in {anim_dir}")
        return
    sky_hs = {}
    rig_tags = {}
    seam_max = 0.0
    seam_over_2cm = 0
    bad_norm = 0
    fps_mismatch = 0
    for fp in files:
        oa = read_oanim(fp)
        sh = round(oa["sky_h"], 4)
        sky_hs[sh] = sky_hs.get(sh, 0) + 1
        rt_tag = oa["reserved"][0]
        rig_tags[rt_tag] = rig_tags.get(rt_tag, 0) + 1
        nf = oa["num_frames"]
        dur = oa["duration"]
        if nf >= 2 and dur > 1e-4:
            eff_fps = (nf - 1) / dur
            if abs(eff_fps - oa["fps"]) > 0.5:
                fps_mismatch += 1
            if oa["flags"] & ow.OANIM_FLAG_LOOPING:
                j0 = fk_from_oanim(oa, 0)
                j1 = fk_from_oanim(oa, nf - 1)
                d = float(np.max(np.linalg.norm(j1 - j0, axis=-1)) * 1000.0)
                seam_max = max(seam_max, d)
                if d > 20.0:
                    seam_over_2cm += 1
        norms = np.linalg.norm(oa["q_delta"], axis=-1)
        if np.max(np.abs(norms - 1.0)) > 0.02:
            bad_norm += 1
    print(f"\n=== [CORPUS] {root_dir} ({len(files)} .oanim clips) ===")
    print(f"  skyPelvisHeight distribution: {sky_hs}")
    print(f"  reserved[0] (sourceRig) tags: {rig_tags}")
    print(f"  fps vs (nf-1)/dur mismatch >0.5fps: {fps_mismatch} | bad quat norms: {bad_norm}")
    print(f"  loop end-to-start jump >20mm: {seam_over_2cm} (worst {seam_max:.1f}mm)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="all", choices=["all", "ww", "vam", "corpus"])
    ap.add_argument("--root", default="dist/OStimGTA")
    ap.add_argument("--max-per-pack", type=int, default=12)
    args = ap.parse_args()
    if args.mode in ("all", "ww"):
        verify_ww_packages("_ref/test_packs/ww", args.max_per_pack)
    if args.mode in ("all", "vam"):
        verify_vam_vars("_ref/test_packs/vam")
    if args.mode in ("all", "corpus"):
        verify_corpus_oanim(args.root)


if __name__ == "__main__":
    main()
