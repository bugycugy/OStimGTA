#!/usr/bin/env python3
"""Unit tests for tools/convert_vam.py and tools/convert_ostim.py VaM detection."""

from __future__ import annotations

import json
import os
import struct
import sys
import tempfile
import unittest

import numpy as np

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS_DIR = os.path.join(REPO_ROOT, "tools")
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import convert_ostim as co  # noqa: E402
import convert_vam as cv  # noqa: E402
import oanim_writer as ow  # noqa: E402

REAL_VAM_DIR = r"Z:\PycharmProjects\GTA-mods\mod_OStim_GTA\_ref\test_packs\vam"


def _read_oanim_frames(path: str):
    with open(path, "rb") as fh:
        data = fh.read()
    magic, ver, flags, dur, fps, nframes, nbones, nanns, sky_h = struct.unpack_from("<4sIIffIHHf", data, 0)
    assert magic == b"OANM" and ver == 2
    dt = ow._FRAME_DTYPES[nbones]
    arr = np.frombuffer(data, dtype=dt, count=nframes, offset=48 + nbones * 4)
    return arr, dur, flags


def _const_kf(val: float):
    return [{"t": "0", "v": str(val), "c": "2"}, {"t": "1", "v": str(val), "c": "2"}]


def _lin_kf(v0: float, v1: float):
    return [{"t": "0", "v": str(v0), "c": "2"}, {"t": "1", "v": str(v1), "c": "2"}]


class TestConvertVaM(unittest.TestCase):
    def test_1_rotation_only_controller_no_floor_collapse(self):
        sample_times = np.linspace(0.0, 1.0, 11)
        ctrl_map = {
            "hipControl": {
                "Controller": "hipControl",
                "ControlPosition": "1",
                "ControlRotation": "1",
                "X": _const_kf(0.0),
                "Y": _const_kf(1.0),
                "Z": _const_kf(0.0),
                "RotX": _const_kf(0.0),
                "RotY": _const_kf(0.0),
                "RotZ": _const_kf(0.0),
                "RotW": _const_kf(1.0),
            },
            # Rotation-only: ControlPosition="0" and no X/Y/Z curves
            "headControl": {
                "Controller": "headControl",
                "ControlPosition": "0",
                "ControlRotation": "1",
                "X": [],
                "Y": [],
                "Z": [],
                "RotX": _lin_kf(0.0, 0.2),
                "RotY": _const_kf(0.0),
                "RotZ": _const_kf(0.0),
                "RotW": _const_kf(1.0),
            },
            "lHandControl": {
                "Controller": "lHandControl",
                "ControlPosition": "0",
                "ControlRotation": "1",
                "RotX": _const_kf(0.0),
                "RotY": _const_kf(0.0),
                "RotZ": _const_kf(0.0),
                "RotW": _const_kf(1.0),
            },
        }
        wpos_o, wrot_o = cv.eval_timeline_controller_world(
            ctrl_map,
            np.zeros(3, dtype=np.float64),
            np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64),
            sample_times,
        )
        self.assertNotIn("headControl", wpos_o)
        self.assertIn("headControl", wrot_o)
        self.assertNotIn("lHandControl", wpos_o)
        ev = cv.solve_vam_controllers_to_ostim(wpos_o, wrot_o, len(sample_times))
        self.assertTrue(np.all(np.isfinite(ev["pelvis_pos"])))
        self.assertTrue(np.all(np.isfinite(ev["joints"]["head"])))
        # Head should be ~0.62m above pelvis (Z=1.0 -> Z~1.62), NOT collapsed at floor Z=0!
        self.assertGreater(float(ev["joints"]["head"][:, 2].min()), 1.4)
        self.assertGreater(float(ev["joints"]["l_hand"][:, 2].min()), 0.5)

    def test_2_scene_storables_rest_pose_and_sparse_hip(self):
        scene = {
            "atoms": [
                {
                    "id": "Person",
                    "type": "Person",
                    "storables": [
                        {"id": "geometry", "character": "Female"},
                        {"id": "control", "position": {"x": "0", "y": "0", "z": "0"}, "rotation": {"x": "0", "y": "0", "z": "0"}},
                        {"id": "headControl", "position": {"x": "0", "y": "1.65", "z": "0"}, "positionState": "On"},
                        {"id": "lFootControl", "position": {"x": "-0.1", "y": "0.08", "z": "0"}, "positionState": "On"},
                        {"id": "rFootControl", "position": {"x": "0.1", "y": "0.08", "z": "0"}, "positionState": "On"},
                        {
                            "id": "plugin#0_VamTimeline.AtomPlugin",
                            "Animation": {
                                "Clips": [
                                    {
                                        "AnimationName": "SparseHip",
                                        "AnimationLength": "1.0",
                                        "Loop": "1",
                                        "Controllers": [
                                            {
                                                "Controller": "hipControl",
                                                "ControlPosition": "1",
                                                "ControlRotation": "1",
                                                "X": _const_kf(0.0),
                                                "Y": _lin_kf(0.95, 1.15),
                                                "Z": _lin_kf(0.0, 0.25),
                                                "RotX": _const_kf(0.0),
                                                "RotY": _const_kf(0.0),
                                                "RotZ": _const_kf(0.0),
                                                "RotW": _const_kf(1.0),
                                            }
                                        ],
                                    }
                                ]
                            },
                        },
                    ],
                }
            ]
        }
        with tempfile.TemporaryDirectory() as td:
            in_path = os.path.join(td, "scene.json")
            out_dir = os.path.join(td, "out")
            with open(in_path, "w", encoding="utf-8") as fh:
                json.dump(scene, fh)
            res = cv.convert_vam_inputs([in_path], out_dir, pack_name="TestRest", link_to_hubs=False)
            self.assertEqual(res["scenes_written"], 1)
            arr, dur, _ = _read_oanim_frames(os.path.join(out_dir, "animations", "testrest_sparsehip_0.oanim"))
            self.assertAlmostEqual(dur, 1.0, places=3)
            self.assertGreater(float(np.linalg.norm(np.ptp(arr["rootPos"], axis=0))), 0.25)
            self.assertGreater(float(arr["rootPos"][:, 2].min()), 0.8)

    def test_3_real_pornplayer_missionary_loop_stays_anatomically_valid(self):
        var_path = os.path.join(REAL_VAM_DIR, "PornPlayer.PPIntimateMissionary.6.var")
        if not os.path.isfile(var_path):
            self.skipTest("Real PornPlayer .var fixture not present")
        with tempfile.TemporaryDirectory() as td:
            res = cv.convert_vam_inputs([var_path], td, pack_name="TestPP", link_to_hubs=False)
            self.assertEqual(res["scenes_written"], 5)
            self.assertEqual(res["clips_written"], 10)
            anim_dir = os.path.join(td, "animations")
            for fn in sorted(os.listdir(anim_dir)):
                if fn.endswith(".oanim"):
                    arr, _, _ = _read_oanim_frames(os.path.join(anim_dir, fn))
                    self.assertTrue(np.all(np.isfinite(arr["rootPos"])))
                    self.assertTrue(np.all(np.isfinite(arr["rootRotDelta"])))
            # Male actor (slot 0) in MissionaryLoop has an extreme 0.75m soft-spring `hipControl`
            # keyframe fighting pinned `pelvisControl`/`lThighControl`/`rThighControl`. It MUST NOT
            # rip the pelvis underground or snap bones (> 35 deg/frame).
            ml_path = os.path.join(anim_dir, "testpp_missionaryloop_0.oanim")
            arr_m, _, _ = _read_oanim_frames(ml_path)
            ptp_m = float(np.linalg.norm(np.ptp(arr_m["rootPos"], axis=0)))
            self.assertLessEqual(ptp_m, 0.25, f"Unsafe pelvis excursion leaked into FK rootPos: {ptp_m:.4f}m")
            q = arr_m["qDelta"].astype(np.float64) / 32767.0
            for sid in range(22):
                qn = q[:, sid, :]
                qn /= np.maximum(np.linalg.norm(qn, axis=-1, keepdims=True), 1e-8)
                dots = np.abs(np.sum(qn[:-1] * qn[1:], axis=-1))
                max_deg = float(np.degrees(2.0 * np.arccos(np.clip(dots.min(), 0.0, 1.0))))
                self.assertLess(max_deg, 35.0, f"Bone slot {sid} snapped {max_deg:.1f} deg in one frame")
            # Verify moderate anatomical hip thrust (0.12m) with static thighs IS still carried cleanly
            ts = np.linspace(0.0, 1.0, 11)
            wp = {
                "lThighControl": np.broadcast_to([-0.1, 0.0, 0.9], (11, 3)).copy(),
                "rThighControl": np.broadcast_to([0.1, 0.0, 0.9], (11, 3)).copy(),
                "hipControl": np.stack([np.zeros(11), 0.12 * np.sin(np.pi * ts), np.full(11, 0.95)], axis=-1),
                "chestControl": np.broadcast_to([0.0, 0.0, 1.3], (11, 3)).copy(),
                "neckControl": np.broadcast_to([0.0, 0.0, 1.48], (11, 3)).copy(),
                "headControl": np.broadcast_to([0.0, 0.0, 1.65], (11, 3)).copy(),
            }
            ev_mod = cv.solve_vam_controllers_to_ostim(wp, {}, 11)
            self.assertGreater(float(np.linalg.norm(np.ptp(ev_mod["pelvis_pos"], axis=0))), 0.10)

    def test_4_cross_atom_parent_resolution(self):
        sample_times = np.linspace(0.0, 1.0, 5)
        external_atoms = {
            "Bed": (np.array([2.0, 0.5, 3.0], dtype=np.float64), np.array([0.0, 0.0, 0.0, 1.0], dtype=np.float64)),
        }
        other_person = {
            "Person#1": (
                {"hipControl": np.broadcast_to(np.array([1.0, 1.0, -0.5]), (5, 3)).copy()},
                {"hipControl": np.broadcast_to(np.array([0.0, 0.0, 0.0, 1.0]), (5, 4)).copy()},
            )
        }
        ctrl_map = {
            "hipControl": {
                "Controller": "hipControl",
                "ControlPosition": "1",
                "Parent": {"Atom": "Bed", "Rigidbody": "object"},
                "X": _const_kf(0.1),
                "Y": _const_kf(0.2),
                "Z": _const_kf(0.3),
            },
            "lHandControl": {
                "Controller": "lHandControl",
                "ControlPosition": "1",
                "Parent": {"Atom": "Person#1", "Rigidbody": "hip"},
                "X": _const_kf(0.0),
                "Y": _const_kf(0.25),
                "Z": _const_kf(0.1),
            },
        }
        wp_u, _ = cv.eval_timeline_controller_world(
            ctrl_map,
            np.zeros(3),
            np.array([0.0, 0.0, 0.0, 1.0]),
            sample_times,
            external_atoms=external_atoms,
            external_person_ctrls=other_person,
            return_unity=True,
        )
        np.testing.assert_allclose(wp_u["hipControl"][0], [2.1, 0.7, 3.3], atol=1e-6)
        np.testing.assert_allclose(wp_u["lHandControl"][0], [1.0, 1.25, -0.4], atol=1e-6)

    def test_5_multilayer_merge_and_real_saint66(self):
        layers = [
            {
                "AnimationName": "Dual",
                "AnimationLength": "1.0",
                "Loop": "0",
                "Controllers": [
                    {"Controller": "hipControl", "ControlPosition": "1", "X": _const_kf(0.0), "Y": _const_kf(1.0), "Z": _const_kf(0.0)},
                ],
            },
            {
                "AnimationName": "Dual",
                "AnimationLength": "2.5",
                "Loop": "1",
                "NextAnimationName": "AfterDual",
                "Controllers": [
                    {"Controller": "headControl", "ControlPosition": "1", "X": _const_kf(0.0), "Y": _const_kf(1.6), "Z": _const_kf(0.0)},
                ],
            },
        ]
        merged = cv._merge_timeline_clips(layers)
        self.assertEqual(len(merged), 1)
        self.assertAlmostEqual(float(merged[0]["AnimationLength"]), 2.5)
        self.assertEqual(merged[0]["Loop"], "1")
        self.assertEqual(merged[0]["NextAnimationName"], "AfterDual")
        self.assertEqual({c["Controller"] for c in merged[0]["Controllers"]}, {"hipControl", "headControl"})

        var_path = os.path.join(REAL_VAM_DIR, "Saint66.9_Senseless_Mocaps.1.var")
        if os.path.isfile(var_path):
            with tempfile.TemporaryDirectory() as td:
                res = cv.convert_vam_inputs([var_path], td, pack_name="TestSaint", link_to_hubs=False)
                self.assertGreaterEqual(res["scenes_written"], 9)
                for fn in sorted(os.listdir(os.path.join(td, "animations"))):
                    if fn.endswith(".oanim"):
                        arr, _, _ = _read_oanim_frames(os.path.join(td, "animations", fn))
                        self.assertTrue(np.all(np.isfinite(arr["rootPos"])))
                        self.assertTrue(np.all(np.isfinite(arr["rootRotDelta"])))

    def test_6_vap_preset_top_animation_and_motion_animation_control(self):
        with tempfile.TemporaryDirectory() as td:
            out_dir = os.path.join(td, "out")
            # A. .vap Timeline preset
            vap_path = os.path.join(td, "preset.vap")
            vap_data = {
                "setUnlistedParamsToDefault": "true",
                "storables": [
                    {
                        "id": "plugin#0_VamTimeline.AtomPlugin",
                        "Animation": {
                            "Clips": [
                                {
                                    "AnimationName": "VapClip",
                                    "AnimationLength": "1.0",
                                    "Loop": "1",
                                    "Controllers": [
                                        {"Controller": "hipControl", "ControlPosition": "1", "X": _const_kf(0.0), "Y": _lin_kf(0.9, 1.1), "Z": _const_kf(0.0)}
                                    ],
                                }
                            ]
                        },
                    }
                ],
            }
            with open(vap_path, "w", encoding="utf-8") as fh:
                json.dump(vap_data, fh)

            # B. Top-level {"Animation": {"Clips": [...]}}
            top_path = os.path.join(td, "top_anim.json")
            with open(top_path, "w", encoding="utf-8") as fh:
                json.dump(
                    {
                        "Animation": {
                            "Clips": [
                                {
                                    "AnimationName": "TopClip",
                                    "AnimationLength": "1.0",
                                    "Controllers": [
                                        {"Controller": "hipControl", "ControlPosition": "1", "X": _const_kf(0.0), "Y": _lin_kf(1.0, 1.2), "Z": _const_kf(0.0)}
                                    ],
                                }
                            ]
                        }
                    },
                    fh,
                )

            # C. Native MotionAnimationControl steps[]
            mac_path = os.path.join(td, "motion_ctrl.json")
            with open(mac_path, "w", encoding="utf-8") as fh:
                json.dump(
                    {
                        "atoms": [
                            {
                                "id": "Person",
                                "type": "Person",
                                "storables": [
                                    {"id": "geometry", "character": "Female"},
                                    {
                                        "id": "hipAnimation",
                                        "steps": [
                                            {"timeStep": "0", "position": {"x": "0", "y": "0.9", "z": "0"}},
                                            {"timeStep": "1.5", "position": {"x": "0", "y": "1.15", "z": "0.1"}},
                                        ],
                                    },
                                ],
                            }
                        ]
                    },
                    fh,
                )

            _, vam_files = co.scan_external_pack_files(td)
            self.assertEqual(len(vam_files), 3)

            res = cv.convert_vam_inputs([vap_path, top_path, mac_path], out_dir, pack_name="TestFormats", link_to_hubs=False)
            self.assertEqual(res["scenes_written"], 3)
            self.assertEqual(res["clips_written"], 3)
            for fn in sorted(os.listdir(os.path.join(out_dir, "animations"))):
                if fn.endswith(".oanim"):
                    arr, _, _ = _read_oanim_frames(os.path.join(out_dir, "animations", fn))
                    self.assertTrue(np.all(np.isfinite(arr["rootPos"])))
                    self.assertGreater(float(np.linalg.norm(np.ptp(arr["rootPos"], axis=0))), 0.1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
