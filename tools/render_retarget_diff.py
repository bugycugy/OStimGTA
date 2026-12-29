#!/usr/bin/env python3
"""
tools/render_retarget_diff.py — Fast 4-Panel 3D Visual Diff Renderer for ostim_sim.exe JSON dumps.

Renders crisp orthographic/perspective 4-panel comparison sheets (PNG) without launching GTA VI:
  Panel 1 (Top-Left):  3/4 Side-by-Side — Source Rig (Cyan/Gold) vs GTA VI Posed (Blue/Coral) + Live Penis Spline
  Panel 2 (Top-Right): 3/4 Direct Overlay — Source dashed vs GTA VI solid + End-effector error vectors
  Panel 3 (Bot-Left):  Profile YZ View (Sagittal) — Shows spine pitch, breast/belly clearance, oral depth & chin floor
  Panel 4 (Bot-Right): Close-Up Zoom (Hands / Penis Shaft / Mouth) — Shows all 15 finger joints per hand + shaft radius!

Usage:
  python tools/render_retarget_diff.py --dump scratch/scene.json --out scratch/scene.png [--frame 0] [--focus auto|bj|hands|head]
"""

import argparse
import json
import math
import os
import sys
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image, ImageDraw, ImageFont

# GTA VI skeleton bone edges (lowercase bone names from ostim_sim.exe dump)
GTA_EDGES = [
    ("skel_pelvis", "skel_spine0"),
    ("skel_spine0", "skel_spine2"),
    ("skel_spine2", "skel_spine4"),
    ("skel_spine4", "skel_neck0"),
    ("skel_neck0", "skel_head"),
    ("skel_spine4", "skel_l_clavicle"),
    ("skel_l_clavicle", "skel_l_upperarm"),
    ("skel_l_upperarm", "skel_l_forearm"),
    ("skel_l_forearm", "skel_l_hand"),
    ("skel_spine4", "skel_r_clavicle"),
    ("skel_r_clavicle", "skel_r_upperarm"),
    ("skel_r_upperarm", "skel_r_forearm"),
    ("skel_r_forearm", "skel_r_hand"),
    ("skel_pelvis", "skel_l_thigh"),
    ("skel_l_thigh", "skel_l_calf"),
    ("skel_l_calf", "skel_l_foot"),
    ("skel_l_foot", "skel_l_toe0"),
    ("skel_pelvis", "skel_r_thigh"),
    ("skel_r_thigh", "skel_r_calf"),
    ("skel_r_calf", "skel_r_foot"),
    ("skel_r_foot", "skel_r_toe0"),
]

GTA_FINGER_CHAINS = []
for _s in ("l", "r"):
    GTA_FINGER_CHAINS.append((f"skel_{_s}_hand", f"skel_{_s}_finger00", f"skel_{_s}_finger01", f"skel_{_s}_finger02"))
    for _f in (1, 2, 3, 4):
        GTA_FINGER_CHAINS.append((f"skel_{_s}_hand", f"skel_{_s}_finger{_f}1", f"skel_{_s}_finger{_f}2", f"skel_{_s}_finger{_f}3"))

PENIS_CHAIN = [
    "mh_c_penisbase", "mh_c_penis01", "mh_c_penis02",
    "mh_c_penis03", "mh_c_penishead", "mh_c_penistip",
]

# Source joint edges matching kContactJointCount indices (0..21 = SLOT_*, 22=L_PALM, 23=R_PALM, 24=HEAD_TOP)
SRC_EDGES = [
    (0, 1), (1, 2), (2, 3), (3, 4), (4, 5),
    (3, 6), (6, 7), (7, 8), (8, 9), (9, 22),
    (3, 10), (10, 11), (11, 12), (12, 13), (13, 23),
    (0, 14), (14, 15), (15, 16), (16, 17),
    (0, 18), (18, 19), (19, 20), (20, 21),
    (5, 24),
]

PALETTE_GTA = [
    (70, 165, 255),   # Actor 0 (usually Male) - crisp sky blue
    (255, 105, 135),  # Actor 1 (usually Female) - coral rose
    (115, 230, 150),  # Actor 2 - mint
    (255, 200, 90),   # Actor 3 - amber
]
PALETTE_SRC = [
    (60, 230, 220),   # Actor 0 Source - cyan
    (255, 215, 90),   # Actor 1 Source - gold
    (175, 155, 255),  # Actor 2 Source - lavender
    (255, 155, 95),   # Actor 3 Source - peach
]


def make_cam(yaw_deg: float, pitch_deg: float) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Orthonormal right, up, forward vectors for camera looking from (yaw, pitch) in char space (+X right, +Y fwd, +Z up)."""
    yr = math.radians(yaw_deg)
    pr = math.radians(pitch_deg)
    # Camera eye direction from target
    fwd = np.array([
        -math.sin(yr) * math.cos(pr),
        -math.cos(yr) * math.cos(pr),
        -math.sin(pr),
    ], dtype=np.float64)
    fwd /= np.linalg.norm(fwd)
    world_up = np.array([0.0, 0.0, 1.0], dtype=np.float64)
    right = np.cross(fwd, world_up)
    rn = np.linalg.norm(right)
    if rn < 1e-6:
        right = np.array([1.0, 0.0, 0.0])
    else:
        right /= rn
    up = np.cross(right, fwd)
    return right, up, fwd


def project_pt(p: np.ndarray, center: np.ndarray, right: np.ndarray, up: np.ndarray,
               scale: float, ox: float, oy: float) -> Tuple[float, float]:
    d = p - center
    u = float(np.dot(d, right))
    v = float(np.dot(d, up))
    return ox + u * scale, oy - v * scale


def draw_dashed_line(draw: ImageDraw.ImageDraw, p0: Tuple[float, float], p1: Tuple[float, float],
                     color: Tuple[int, int, int], width: int = 2, dash: float = 6.0):
    dx, dy = p1[0] - p0[0], p1[1] - p0[1]
    L = math.hypot(dx, dy)
    if L < 1.0:
        return
    steps = max(1, int(L / (dash * 1.8)))
    for i in range(steps):
        t0 = i / steps
        t1 = min(1.0, (i + 0.55) / steps)
        a = (p0[0] + dx * t0, p0[1] + dy * t0)
        b = (p0[0] + dx * t1, p0[1] + dy * t1)
        draw.line([a, b], fill=color, width=width)


def draw_circle(draw: ImageDraw.ImageDraw, xy: Tuple[float, float], r: float,
                outline: Optional[Tuple[int, int, int]] = None,
                fill: Optional[Tuple[int, int, int]] = None, width: int = 1):
    x, y = xy
    draw.ellipse([x - r, y - r, x + r, y + r], outline=outline, fill=fill, width=width)


def draw_actor_body_hints(draw: ImageDraw.ImageDraw, gta: Dict[str, List[float]], is_male: bool,
                          proj, scale: float, color: Tuple[int, int, int]):
    """Draws approximate GTA VI body cross-section circles (breasts, pelvis, chest, head) for visual contact check."""
    tint = (int(color[0] * 0.45), int(color[1] * 0.45), int(color[2] * 0.45))
    if "skel_head" in gta:
        p = np.array(gta["skel_head"], dtype=np.float64) + np.array([0.0, 0.0, 0.06])
        draw_circle(draw, proj(p), 0.092 * scale, outline=tint, width=1)
    if not is_male:
        for bn in ("sec_l_mid_breast", "sec_r_mid_breast"):
            if bn in gta:
                p = np.array(gta[bn], dtype=np.float64)
                draw_circle(draw, proj(p), 0.066 * scale, outline=(255, 140, 175), width=2)
    for bn in ("mh_l_butt", "mh_r_butt"):
        if bn in gta:
            p = np.array(gta[bn], dtype=np.float64)
            draw_circle(draw, proj(p), 0.075 * scale, outline=tint, width=1)
    if "fb_retargeting_c_lipupper" in gta and "fb_retargeting_c_liplower" in gta:
        m = 0.52 * np.array(gta["fb_retargeting_c_lipupper"]) + 0.48 * np.array(gta["fb_retargeting_c_liplower"])
        draw_circle(draw, proj(m), max(3.0, 0.018 * scale), outline=(255, 255, 120), fill=(255, 220, 60), width=2)
    if "bm_chin" in gta:
        c = np.array(gta["bm_chin"], dtype=np.float64)
        draw_circle(draw, proj(c), max(2.0, 0.012 * scale), outline=(255, 180, 90), width=1)


def draw_gta_actor(draw: ImageDraw.ImageDraw, actor: dict, idx: int, proj, scale: float,
                   draw_fingers: bool = True, draw_body: bool = True, line_w: int = 3):
    gta = actor.get("gta", {})
    col = PALETTE_GTA[idx % len(PALETTE_GTA)]
    if draw_body:
        draw_actor_body_hints(draw, gta, bool(actor.get("isMale", False)), proj, scale, col)
    for a, b in GTA_EDGES:
        if a in gta and b in gta:
            pa = proj(np.array(gta[a], dtype=np.float64))
            pb = proj(np.array(gta[b], dtype=np.float64))
            draw.line([pa, pb], fill=col, width=line_w)
    # Wrist & head markers
    for bn, rad in (("skel_l_hand", 4), ("skel_r_hand", 4), ("skel_head", 4)):
        if bn in gta:
            draw_circle(draw, proj(np.array(gta[bn], dtype=np.float64)), rad, fill=col)

    if draw_fingers:
        fcol = (min(255, col[0] + 45), min(255, col[1] + 45), min(255, col[2] + 45))
        for chain in GTA_FINGER_CHAINS:
            pts = [np.array(gta[bn], dtype=np.float64) for bn in chain if bn in gta]
            if len(pts) >= 2:
                # Extrapolate distal fingertip
                tip = pts[-1] + 0.8 * (pts[-1] - pts[-2])
                pts.append(tip)
                p2 = [proj(p) for p in pts]
                draw.line(p2, fill=fcol, width=max(1, line_w - 1))
                draw_circle(draw, p2[-1], max(1.5, 0.006 * scale), fill=(255, 255, 255))

    # Penis 6-bone live spline (bright gold/orange with anatomical radius band!)
    ppts = [np.array(gta[bn], dtype=np.float64) for bn in PENIS_CHAIN if bn in gta]
    if len(ppts) >= 2:
        p2 = [proj(p) for p in ppts]
        # Draw outer shaft diameter envelope (r ~ 18mm)
        rad_px = max(2, int(round(0.018 * scale * 2.0)))
        draw.line(p2, fill=(255, 165, 30), width=rad_px)
        draw.line(p2, fill=(255, 245, 160), width=max(2, rad_px // 3))
        for pt in p2:
            draw_circle(draw, pt, max(2.0, 0.005 * scale), fill=(255, 90, 20))


def draw_src_actor(draw: ImageDraw.ImageDraw, actor: dict, idx: int, proj, dashed: bool = True, line_w: int = 2):
    src = actor.get("src", [])
    if len(src) < 22:
        return
    col = PALETTE_SRC[idx % len(PALETTE_SRC)]
    pts = [np.array(p, dtype=np.float64) for p in src]
    for a, b in SRC_EDGES:
        if a < len(pts) and b < len(pts):
            pa, pb = proj(pts[a]), proj(pts[b])
            if dashed:
                draw_dashed_line(draw, pa, pb, col, width=line_w)
            else:
                draw.line([pa, pb], fill=col, width=line_w)
    for j in (9, 13, 22, 23):
        if j < len(pts):
            draw_circle(draw, proj(pts[j]), 3, outline=col, width=1)


def compute_focus_center(actors: List[dict], focus: str) -> Tuple[np.ndarray, float]:
    """Returns (center_3d, zoom_radius_m) for Panel 4 close-up."""
    # Auto: prefer penis + mouth midpoint if penis exists and mouth is nearby; else closest hand-body pair
    penis_pts = []
    mouth_pts = []
    hand_pts = []
    for a in actors:
        gta = a.get("gta", {})
        for bn in PENIS_CHAIN:
            if bn in gta:
                penis_pts.append(np.array(gta[bn], dtype=np.float64))
        if "fb_retargeting_c_lipupper" in gta and "fb_retargeting_c_liplower" in gta:
            mouth_pts.append(0.5 * (np.array(gta["fb_retargeting_c_lipupper"]) + np.array(gta["fb_retargeting_c_liplower"])))
        for bn in ("skel_l_hand", "skel_r_hand"):
            if bn in gta:
                hand_pts.append(np.array(gta[bn], dtype=np.float64))

    if focus in ("auto", "bj") and penis_pts:
        p_mid = np.mean(penis_pts, axis=0)
        near_m = [m for m in mouth_pts if np.linalg.norm(m - p_mid) < 0.35]
        near_h = [h for h in hand_pts if np.linalg.norm(h - p_mid) < 0.35]
        pts = penis_pts + near_m + near_h
        if focus == "bj" or near_m or near_h:
            ctr = np.mean(pts, axis=0)
            rad = max(0.18, min(0.32, float(np.max([np.linalg.norm(x - ctr) for x in pts])) + 0.08))
            return ctr, rad

    if focus == "head" and mouth_pts:
        return np.mean(mouth_pts, axis=0), 0.25

    if hand_pts:
        # Center on actor 1's hands (or actor 0 if solo)
        pick = hand_pts[-2:] if len(hand_pts) >= 4 else hand_pts
        ctr = np.mean(pick, axis=0)
        rad = max(0.22, min(0.45, float(np.max([np.linalg.norm(x - ctr) for x in pick])) + 0.12))
        return ctr, rad

    return np.array([0.0, 0.0, 0.9]), 0.35


def render_sheet(dump: dict, frame_idx: int, out_path: str, focus: str = "auto", title_extra: str = ""):
    frames = dump.get("frames", [])
    if not frames:
        raise RuntimeError("No frames in dump JSON")
    fi = max(0, min(frame_idx, len(frames) - 1))
    frame = frames[fi]
    actors = frame.get("actors", [])

    # Bounding box across all actors
    all_pts = []
    for a in actors:
        for p in a.get("gta", {}).values():
            all_pts.append(np.array(p, dtype=np.float64))
        for p in a.get("src", []):
            all_pts.append(np.array(p, dtype=np.float64))
    arr = np.array(all_pts) if all_pts else np.zeros((1, 3))
    ctr = 0.5 * (arr.min(axis=0) + arr.max(axis=0))
    span = float(np.max(arr.max(axis=0) - arr.min(axis=0)))
    span = max(span, 0.8)

    W, H = 1600, 1200
    PW, PH = W // 2, H // 2
    img = Image.new("RGB", (W, H), (16, 18, 24))

    def make_panel(header: str):
        pimg = Image.new("RGB", (PW, PH), (16, 18, 24))
        pdr = ImageDraw.Draw(pimg)
        return pimg, pdr, header

    def finish_panel(pimg: Image.Image, pdr: ImageDraw.ImageDraw, header: str, px: int, py: int):
        pdr.rectangle([6, 6, PW - 6, 32], fill=(26, 30, 42))
        pdr.text((14, 12), header, fill=(230, 236, 245))
        img.paste(pimg, (px, py))

    sc_full = min(PW, PH) * 0.72 / span

    # --- Panel 1 (Top-Left): Side-by-Side Source (left half) vs GTA VI (right half) ---
    p1_img, p1_dr, p1_hdr = make_panel(f"1. Side-by-Side: SOURCE (Left) vs GTA VI (Right)  |  {dump.get('sceneId','')} [{dump.get('pack','')}] f={fi}")
    r1, u1, _ = make_cam(yaw_deg=38.0, pitch_deg=14.0)
    sc1 = sc_full * 0.72
    p1_src = lambda p: project_pt(p, ctr, r1, u1, sc1, PW * 0.27, PH * 0.54)
    p1_gta = lambda p: project_pt(p, ctr, r1, u1, sc1, PW * 0.73, PH * 0.54)
    for i, a in enumerate(actors):
        draw_src_actor(p1_dr, a, i, p1_src, dashed=False, line_w=3)
        draw_gta_actor(p1_dr, a, i, p1_gta, sc1, draw_fingers=False, draw_body=True, line_w=3)
    finish_panel(p1_img, p1_dr, p1_hdr, 0, 0)

    # --- Panel 2 (Top-Right): Direct 3/4 Overlay (Source dashed vs GTA VI solid) ---
    p2_img, p2_dr, p2_hdr = make_panel(f"2. 3/4 Overlay: Source (dashed cyan/gold) vs GTA VI (solid blue/rose) {title_extra}")
    p2 = lambda p: project_pt(p, ctr, r1, u1, sc_full, PW * 0.5, PH * 0.54)
    for i, a in enumerate(actors):
        draw_src_actor(p2_dr, a, i, p2, dashed=True, line_w=2)
        draw_gta_actor(p2_dr, a, i, p2, sc_full, draw_fingers=True, draw_body=True, line_w=3)
    finish_panel(p2_img, p2_dr, p2_hdr, PW, 0)

    # --- Panel 3 (Bot-Left): Sagittal Profile YZ (Yaw=90, Pitch=0) ---
    p3_img, p3_dr, p3_hdr = make_panel("3. Profile View (YZ): Spine Pitch, Breast/Belly Clearance, Oral & Chin Floor")
    r3, u3, _ = make_cam(yaw_deg=90.0, pitch_deg=4.0)
    p3 = lambda p: project_pt(p, ctr, r3, u3, sc_full, PW * 0.5, PH * 0.54)
    for i, a in enumerate(actors):
        draw_src_actor(p3_dr, a, i, p3, dashed=True, line_w=2)
        draw_gta_actor(p3_dr, a, i, p3, sc_full, draw_fingers=True, draw_body=True, line_w=3)
    finish_panel(p3_img, p3_dr, p3_hdr, 0, PH)

    # --- Panel 4 (Bot-Right): Close-Up Zoom (Hands / Shaft / Mouth + All 15 Finger Joints) ---
    p4_img, p4_dr, p4_hdr = make_panel(f"4. Close-Up ({focus}): Hands, 15 Fingers/Hand, Live Shaft (Orange) & Lips (Yellow)")
    f_ctr, f_rad = compute_focus_center(actors, focus)
    sc4 = min(PW, PH) * 0.42 / f_rad
    r4, u4, _ = make_cam(yaw_deg=65.0, pitch_deg=12.0)
    p4 = lambda p: project_pt(p, f_ctr, r4, u4, sc4, PW * 0.5, PH * 0.54)
    for i, a in enumerate(actors):
        draw_src_actor(p4_dr, a, i, p4, dashed=True, line_w=1)
        draw_gta_actor(p4_dr, a, i, p4, sc4, draw_fingers=True, draw_body=True, line_w=3)
    # 5cm scale bar
    sb0 = (24, PH - 24)
    sb1 = (24 + 0.05 * sc4, PH - 24)
    p4_dr.line([sb0, sb1], fill=(220, 230, 240), width=3)
    p4_dr.text((sb1[0] + 6, PH - 30), "5 cm", fill=(220, 230, 240))
    finish_panel(p4_img, p4_dr, p4_hdr, PW, PH)

    draw = ImageDraw.Draw(img)
    draw.line([(PW, 0), (PW, H)], fill=(55, 62, 78), width=2)
    draw.line([(0, PH), (W, PH)], fill=(55, 62, 78), width=2)

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    img.save(out_path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dump", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--frame", type=int, default=0)
    ap.add_argument("--focus", default="auto", choices=["auto", "bj", "hands", "head"])
    ap.add_argument("--title", default="")
    args = ap.parse_args()
    with open(args.dump, "r", encoding="utf-8") as f:
        dump = json.load(f)
    render_sheet(dump, args.frame, args.out, args.focus, args.title)
    print(f"[RENDER] Saved {args.out}")


if __name__ == "__main__":
    main()
