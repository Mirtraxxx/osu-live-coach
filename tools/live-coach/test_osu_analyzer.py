"""Unit and end-to-end tests for osu_analyzer.py using synthetic fixtures."""

from __future__ import annotations

import json
import lzma
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import osu_analyzer as oa


def encode_uleb128(value: int) -> bytes:
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            break
    return bytes(out)


def encode_osu_str(text: str) -> bytes:
    if not text:
        return b"\x00"
    raw = text.encode("utf-8")
    return b"\x0b" + encode_uleb128(len(raw)) + raw


def iso_to_windows_ticks(year: int, month: int, day: int, hour: int = 12, minute: int = 0) -> int:
    from datetime import datetime, timezone

    dt = datetime(year, month, day, hour, minute, 0, tzinfo=timezone.utc)
    delta = dt - datetime(1, 1, 1, tzinfo=timezone.utc)
    return (delta.days * 86400 + delta.seconds) * 10_000_000


def build_osu_db(
    version: int,
    beatmaps: list[dict],
    player_name: str = "TestPlayer",
    sr_val_type: int = 0x0C,
) -> bytes:
    buf = bytearray()
    buf += struct.pack("<ii?q", version, 1, True, iso_to_windows_ticks(2025, 1, 1))
    buf += encode_osu_str(player_name)
    buf += struct.pack("<i", len(beatmaps))

    for bm in beatmaps:
        entry = bytearray()
        for key in (
            "artist",
            "artist_unicode",
            "title",
            "title_unicode",
            "creator",
            "difficulty",
            "audio_filename",
            "md5_hash",
            "osu_filename",
        ):
            entry += encode_osu_str(bm.get(key, ""))

        entry += struct.pack(
            "<BHHHq",
            bm.get("ranked_status", 4),
            bm.get("n_circles", 100),
            bm.get("n_sliders", 50),
            bm.get("n_spinners", 1),
            bm.get("last_mod_time", iso_to_windows_ticks(2025, 1, 1)),
        )

        ar = bm.get("ar", 9.0)
        cs = bm.get("cs", 4.0)
        hp = bm.get("hp", 6.0)
        od = bm.get("od", 8.0)
        if version >= 20140609:
            entry += struct.pack("<ffff", ar, cs, hp, od)
        else:
            entry += struct.pack("<BBBB", int(ar), int(cs), int(hp), int(od))

        entry += struct.pack("<d", bm.get("slider_velocity", 1.4))

        if version >= 20140609:
            std_sr: dict[int, float] = bm.get("std_sr", {0: 5.0})
            # 4 dicts: std, taiko, ctb, mania
            for mode_idx in range(4):
                pairs = list(std_sr.items()) if mode_idx == 0 else []
                entry += struct.pack("<i", len(pairs))
                for mod_mask, sr_val in pairs:
                    entry += struct.pack("<BiB", 0x08, mod_mask, sr_val_type)
                    if sr_val_type == 0x0C:
                        entry += struct.pack("<f", sr_val)
                    else:
                        entry += struct.pack("<d", sr_val)

        entry += struct.pack(
            "<iii",
            bm.get("drain_time", 120),
            bm.get("total_time", 140000),
            bm.get("preview_time", 30000),
        )

        tps = bm.get("timing_points", [(60000.0 / 180.0, 0.0, True)])
        entry += struct.pack("<i", len(tps))
        for bpm_ms, offset, uninherited in tps:
            entry += struct.pack("<dd?", bpm_ms, offset, uninherited)

        entry += struct.pack(
            "<iii4BhfB",
            bm.get("beatmap_id", 1001),
            bm.get("beatmapset_id", 2002),
            bm.get("thread_id", 0),
            0,
            0,
            0,
            0,
            0,
            1.0,
            bm.get("gameplay_mode", 0),
        )
        entry += encode_osu_str(bm.get("song_source", ""))
        entry += encode_osu_str(bm.get("song_tags", ""))
        entry += struct.pack("<h", 0)
        entry += encode_osu_str("")
        entry += struct.pack("<?q?", False, 0, False)
        entry += encode_osu_str(bm.get("folder_name", "TestSong"))
        entry += struct.pack("<q5?", 0, False, False, False, False, False)
        if version < 20140609:
            entry += struct.pack("<h", 0)
        entry += struct.pack("<iB", 0, 0)

        if version < 20191106:
            buf += struct.pack("<i", len(entry))
        buf += entry

    return bytes(buf)


def encode_score_block(score: dict, compressed_replay: bytes = b"") -> bytes:
    mods = score.get("mods", 0)
    buf = bytearray()
    buf += struct.pack("<Bi", score.get("mode", 0), score.get("version", 20261118))
    buf += encode_osu_str(score.get("beatmap_md5", "deadbeef"))
    buf += encode_osu_str(score.get("player", "TestPlayer"))
    buf += encode_osu_str(score.get("replay_md5", "cafebabe"))
    buf += struct.pack(
        "<HHHHHHiH?i",
        score.get("n300", 100),
        score.get("n100", 5),
        score.get("n50", 0),
        score.get("ngeki", 20),
        score.get("nkatu", 2),
        score.get("nmiss", 0),
        score.get("total_score", 1_000_000),
        score.get("max_combo", 150),
        score.get("perfect", True),
        mods,
    )
    buf += encode_osu_str(score.get("hp_graph", ""))
    buf += struct.pack("<q", score.get("timestamp_ticks", iso_to_windows_ticks(2026, 2, 1)))
    buf += struct.pack("<i", len(compressed_replay))
    if compressed_replay:
        buf += compressed_replay
    buf += struct.pack("<q", score.get("online_score_id", 123456789))
    if mods & oa.MOD_TARGET:
        buf += struct.pack("<d", score.get("target_practice_acc", 97.5))
    return bytes(buf)


def build_scores_db(version: int, map_scores: dict[str, list[dict]]) -> bytes:
    buf = bytearray()
    buf += struct.pack("<ii", version, len(map_scores))
    for md5, scores in map_scores.items():
        buf += encode_osu_str(md5)
        buf += struct.pack("<i", len(scores))
        for sc in scores:
            sc_copy = dict(sc)
            sc_copy.setdefault("beatmap_md5", md5)
            buf += encode_score_block(sc_copy, compressed_replay=b"")
    return bytes(buf)


def build_collection_db(version: int, collections: list[tuple[str, list[str]]]) -> bytes:
    buf = bytearray()
    buf += struct.pack("<ii", version, len(collections))
    for name, md5s in collections:
        buf += encode_osu_str(name)
        buf += struct.pack("<i", len(md5s))
        for md5 in md5s:
            buf += encode_osu_str(md5)
    return bytes(buf)


def build_osr(score: dict, frames: list[tuple[int, float, float, int]]) -> bytes:
    frame_text = ",".join(f"{w}|{x:.2f}|{y:.2f}|{z}" for w, x, y, z in frames) + ","
    compressed = lzma.compress(frame_text.encode("ascii"), format=lzma.FORMAT_ALONE)
    return encode_score_block(score, compressed_replay=compressed)


def build_osu_file(
    cs: float,
    od: float,
    ar: float,
    hp: float,
    timing_points: list[tuple[float, float, int]],
    hit_objects: list[tuple[float, float, float, int]],
) -> str:
    lines = [
        "osu file format v14",
        "",
        "[General]",
        "Mode: 0",
        "",
        "[Difficulty]",
        f"HPDrainRate:{hp}",
        f"CircleSize:{cs}",
        f"OverallDifficulty:{od}",
        f"ApproachRate:{ar}",
        "",
        "[TimingPoints]",
    ]
    for offset, beat_len, uninherited in timing_points:
        lines.append(f"{offset},{beat_len},4,1,0,100,{uninherited},0")
    lines.append("")
    lines.append("[HitObjects]")
    for x, y, t, obj_type in hit_objects:
        if obj_type & 2:
            lines.append(f"{int(x)},{int(y)},{int(t)},{obj_type},0,B|{int(x)+30}:{int(y)},1,30")
        elif obj_type & 8:
            lines.append(f"{int(x)},{int(y)},{int(t)},{obj_type},0,{int(t)+500}")
        else:
            lines.append(f"{int(x)},{int(y)},{int(t)},{obj_type},0,0:0:0:0:")
    return "\n".join(lines) + "\n"


class TestOsuAnalyzer(unittest.TestCase):
    def test_osu_db_versions_and_bpm(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            # 1) Modern 20261118 with 0x0c float32 SR dict and multi-segment timing points
            bm_modern = {
                "artist": "Camellia",
                "title": "Test Song",
                "difficulty": "Insane",
                "md5_hash": "abcd1234",
                "osu_filename": "test.osu",
                "folder_name": "1 Test Song",
                "ar": 9.3,
                "cs": 4.2,
                "hp": 6.0,
                "od": 8.5,
                "std_sr": {0: 5.42, oa.MOD_DT: 7.81},
                "drain_time": 150,
                "total_time": 180000,
                "timing_points": [
                    (500.0, 0.0, True),     # 120 BPM for 20s
                    (300.0, 20000.0, True), # 200 BPM for 160s -> primary!
                    (-50.0, 40000.0, False),  # inherited SV, ignored
                ],
            }
            p_modern = tmp_path / "osu_2026.db"
            p_modern.write_bytes(build_osu_db(20261118, [bm_modern], sr_val_type=0x0C))
            header, maps = oa.parse_osu_db(p_modern)
            self.assertEqual(header["version"], 20261118)
            self.assertEqual(len(maps), 1)
            self.assertAlmostEqual(maps[0].std_sr[0], 5.42, places=2)
            self.assertAlmostEqual(maps[0].std_sr[oa.MOD_DT], 7.81, places=2)
            self.assertAlmostEqual(maps[0].primary_bpm or 0.0, 200.0, places=2)

            # 2) 20240101 with 0x0d float64 SR dict
            p_2024 = tmp_path / "osu_2024.db"
            p_2024.write_bytes(build_osu_db(20240101, [bm_modern], sr_val_type=0x0D))
            header24, maps24 = oa.parse_osu_db(p_2024)
            self.assertEqual(header24["version"], 20240101)
            self.assertAlmostEqual(maps24[0].std_sr[0], 5.42, places=4)

            # 3) 20180101 with entry_size and 20130101 pre-float stats
            p_2018 = tmp_path / "osu_2018.db"
            p_2018.write_bytes(build_osu_db(20180101, [bm_modern], sr_val_type=0x0D))
            _, maps18 = oa.parse_osu_db(p_2018)
            self.assertEqual(maps18[0].md5_hash, "abcd1234")

            p_2013 = tmp_path / "osu_2013.db"
            p_2013.write_bytes(build_osu_db(20130101, [bm_modern]))
            _, maps13 = oa.parse_osu_db(p_2013)
            self.assertEqual(maps13[0].cs, 4.0)

    def test_scores_and_collections_db(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            ticks = iso_to_windows_ticks(2026, 3, 15, 14, 30)
            scores_bytes = build_scores_db(
                20261118,
                {
                    "md5_a": [
                        {
                            "mods": oa.MOD_HD | oa.MOD_HR,
                            "n300": 200,
                            "n100": 10,
                            "n50": 0,
                            "nmiss": 2,
                            "timestamp_ticks": ticks,
                        },
                        {
                            "mods": oa.MOD_TARGET,
                            "n300": 100,
                            "n100": 0,
                            "n50": 0,
                            "nmiss": 0,
                            "target_practice_acc": 98.25,
                            "timestamp_ticks": ticks,
                        },
                    ]
                },
            )
            sp = tmp_path / "scores.db"
            sp.write_bytes(scores_bytes)
            ver, scores = oa.parse_scores_db(sp)
            self.assertEqual(ver, 20261118)
            self.assertEqual(len(scores), 2)
            self.assertEqual(scores[0].timestamp_utc, "2026-03-15T14:30:00Z")
            self.assertAlmostEqual(scores[1].target_practice_acc or 0.0, 98.25, places=2)

            cp = tmp_path / "collection.db"
            cp.write_bytes(build_collection_db(20261118, [("Streams", ["md5_a", "md5_b"])]))
            cver, colls = oa.parse_collection_db(cp)
            self.assertEqual(cver, 20261118)
            self.assertEqual(colls[0].name, "Streams")
            self.assertEqual(colls[0].md5s, ["md5_a", "md5_b"])

    def test_gallop_detection_and_seed_frame_skip(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osr_path = Path(tmp) / "gallop.osr"
            # Build 88 alternating taps in 8 bursts of 11 (5x 70ms K1->K2 and 5x 110ms K2->K1 per burst)
            frames: list[tuple[int, float, float, int]] = [(0, 256.0, 192.0, 0)]
            for _burst in range(8):
                # Gap between bursts > 150ms
                frames.append((300, 256.0, 192.0, 0))
                for step in range(11):
                    key = 4 if (step % 2 == 0) else 8  # K1=4, K2=8
                    dt = 0 if step == 0 else (70 if step % 2 == 1 else 110)
                    # Press for 20ms then release (so release happens 20ms later; next press is dt - 20 later)
                    press_gap = dt if step == 0 else (dt - 20)
                    frames.append((press_gap, 256.0, 192.0, key))
                    frames.append((20, 256.0, 192.0, 0))
            # Seed frame at end with w = -12345 (must be skipped!)
            frames.append((-12345, 0.0, 0.0, 123456))

            osr_path.write_bytes(build_osr({"mods": 0}, frames))
            replay = oa.parse_osr(osr_path)
            res = oa.analyze_single_replay(replay, None, None).output

            self.assertEqual(res["tapping"]["k1_taps"], 48)
            self.assertEqual(res["tapping"]["k2_taps"], 40)
            self.assertAlmostEqual(res["tapping"]["alternation_rate"], 80.0 / 87.0 * 100.0, places=2)
            self.assertEqual(res["bursts_and_streams"]["burst_count"], 8)
            self.assertAlmostEqual(res["bursts_and_streams"]["gallop_ms_skew"], 40.0, places=2)
            self.assertAlmostEqual(res["bursts_and_streams"]["k1_to_k2_minus_k2_to_k1_ms"], -40.0, places=2)
            self.assertAlmostEqual(res["bursts_and_streams"]["gallop_ratio"], 110.0 / 70.0, places=2)
            self.assertAlmostEqual(res["bursts_and_streams"]["median_stream_bpm"], 15000.0 / 90.0, places=1)

    def test_mash_overlap_chatter_and_same_key_fast_burst(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osr_path = Path(tmp) / "mash.osr"
            frames: list[tuple[int, float, float, int]] = [(0, 200.0, 200.0, 0)]
            # 1) 20 pairs of double-tap mashes (K1 pressed, 10ms later K2 pressed while K1 still held)
            for _ in range(20):
                frames.append((200, 200.0, 200.0, 4))      # K1 down
                frames.append((10, 200.0, 200.0, 4 | 8))   # K2 down while K1 held (<=25ms mash & overlap)
                frames.append((20, 200.0, 200.0, 0))       # both up
            # 2) 20 micro-chatters on K1 (release -> re-press in 25ms < 45ms)
            for _ in range(20):
                frames.append((200, 200.0, 200.0, 4))
                frames.append((20, 200.0, 200.0, 0))
                frames.append((25, 200.0, 200.0, 4))
                frames.append((20, 200.0, 200.0, 0))
            # 3) Fast burst of 8 taps at 100ms intervals all on K1 (same key twice in a row)
            frames.append((300, 200.0, 200.0, 0))
            for idx in range(8):
                frames.append((0 if idx == 0 else 80, 200.0, 200.0, 4))
                frames.append((20, 200.0, 200.0, 0))

            osr_path.write_bytes(build_osr({"mods": 0}, frames))
            replay = oa.parse_osr(osr_path)
            res = oa.analyze_single_replay(replay, None, None).output

            self.assertGreater(res["tapping"]["double_tap_mash_rate"], 15.0)
            self.assertGreater(res["tapping"]["key_overlap_rate"], 15.0)
            self.assertGreater(res["tapping"]["micro_chatter_rate"], 15.0)
            self.assertGreater(res["bursts_and_streams"]["same_key_in_burst_rate"], 50.0)

    def test_dt_clock_rate_scaling_and_aligned_metrics_with_hr_flip(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            # Test 1: DT scaling
            osu_dt = oa.parse_osu_file(
                self._write_temp_osu(
                    tmp_path / "dt.osu",
                    cs=4.0,
                    od=8.0,
                    ar=9.0,
                    hp=6.0,
                    timing_points=[(0.0, 500.0, 1)],  # 120 BPM base -> 180 BPM DT
                    hit_objects=[(200, 200, 1000 + i * 300, 1) for i in range(85)],
                )
            )
            frames_dt: list[tuple[int, float, float, int]] = [(0, 200.0, 200.0, 0)]
            t_cur = 0
            for i in range(85):
                # Alternate -15ms and +15ms in beatmap ms around each object!
                # Also create a 6-tap burst at the start of beatmap t=5000? Keep simple:
                # Hit times: object_t + (-15 if i%2==0 else +15)
                target_t = 1000 + i * 300 + (-15 if i % 2 == 0 else 15)
                frames_dt.append((target_t - t_cur, 200.0, 200.0, 4 if i % 2 == 0 else 8))
                frames_dt.append((30, 200.0, 200.0, 0))
                t_cur = target_t + 30
            dt_osr = tmp_path / "dt.osr"
            dt_osr.write_bytes(build_osr({"mods": oa.MOD_DT}, frames_dt))
            bmap_entry = oa.BeatmapEntry(
                artist="A", artist_unicode="", title="T", title_unicode="",
                creator="C", difficulty="D", audio_filename="a.mp3", md5_hash="dtmd5",
                osu_filename="dt.osu", ranked_status=4, n_circles=85, n_sliders=0, n_spinners=0,
                last_mod_time=0, ar=9.0, cs=4.0, hp=6.0, od=8.0, slider_velocity=1.4,
                std_sr={0: 4.5, oa.MOD_DT: 6.2}, drain_time=100, total_time=100000,
                preview_time=0, timing_points=[], beatmap_id=1, beatmapset_id=1, thread_id=0,
                gameplay_mode=0, song_source="", song_tags="", folder_name="f", primary_bpm=120.0,
            )
            dt_res = oa.analyze_single_replay(oa.parse_osr(dt_osr), bmap_entry, osu_dt).output
            self.assertEqual(dt_res["eff_bpm"], 180.0)
            self.assertAlmostEqual(dt_res["tapping"]["hold_ms_k1_median"], 20.0, places=2)  # 30 / 1.5
            # +/-15ms beatmap time -> +/-10ms real-world time; ur_raw ~ 150, ur_converted ~ 100
            self.assertAlmostEqual(dt_res["aligned"]["ur_raw"], 150.0, delta=2.0)
            self.assertAlmostEqual(dt_res["aligned"]["ur_converted"], 100.0, delta=2.0)

            # Test 2: HR flip + miss classification (overshoot, undershoot, tap_early, tap_late, no_tap) + path efficiency
            # CS=4 -> HR CS=5.2 -> radius = 54.4 - 4.48*5.2 = 31.104
            # OD=8 -> HR OD=10 -> hit50 = 200 - 10*10 = 100ms
            # Objects in .osu have y=100 -> HR flips to y=284!
            hr_objects = [
                (100, 100, 1000, 1),  # 0: hit cleanly at (100, 284)
                (300, 100, 2000, 1),  # 1: aim_miss OVERSHOOT (jump 100->300, tap at x=360, y=284)
                (100, 100, 3000, 1),  # 2: aim_miss UNDERSHOOT (jump 300->100, tap at x=160, y=284)
                (100, 100, 4000, 1),  # 3: tap_early_miss (cursor at (100, 284), tap at t=3800 = -200ms)
                (300, 100, 5000, 1),  # 4: tap_late_miss (cursor at (300, 284), tap at t=5200 = +200ms)
                (200, 100, 6000, 1),  # 5: no_tap_miss
                (200, 100, 7000, 8),  # spinner (must be ignored!)
            ]
            hr_osu = oa.parse_osu_file(
                self._write_temp_osu(
                    tmp_path / "hr.osu",
                    cs=4.0,
                    od=8.0,
                    ar=9.0,
                    hp=6.0,
                    timing_points=[(0.0, 500.0, 1)],
                    hit_objects=hr_objects,
                )
            )
            hr_frames = [
                (0, 100.0, 284.0, 0),
                (1000, 100.0, 284.0, 4),   # hit obj 0 (y flipped 100->284)
                (20, 100.0, 284.0, 0),
                (480, 200.0, 284.0, 0),    # intermediate point on straight line 100->300
                (500, 360.0, 284.0, 4),    # t=2000: overshoot past 300
                (20, 360.0, 284.0, 0),
                (980, 160.0, 284.0, 4),    # t=3000: undershoot before 100
                (20, 160.0, 284.0, 0),
                (780, 100.0, 284.0, 4),    # t=3800: tap_early_miss on obj 3
                (20, 100.0, 284.0, 0),
                (1380, 300.0, 284.0, 4),   # t=5200: tap_late_miss on obj 4
                (20, 300.0, 284.0, 0),
                (800, 200.0, 284.0, 0),    # t=6020: no tap for obj 5
            ]
            hr_osr = tmp_path / "hr.osr"
            hr_osr.write_bytes(build_osr({"mods": oa.MOD_HR}, hr_frames))
            hr_res = oa.analyze_single_replay(oa.parse_osr(hr_osr), None, hr_osu).output
            mb = hr_res["aligned"]["miss_breakdown"]
            self.assertEqual(hr_res["aligned"]["matched_hits"], 1)
            self.assertEqual(mb["aim_miss"], 2)
            self.assertEqual(mb["tap_early_miss"], 1)
            self.assertEqual(mb["tap_late_miss"], 1)
            self.assertEqual(mb["no_tap_miss"], 1)
            self.assertAlmostEqual(mb["overshoot_pct"], 50.0, places=1)
            self.assertAlmostEqual(mb["undershoot_pct"], 50.0, places=1)
            self.assertGreater(hr_res["aligned"]["path_efficiency_ratio"], 1.0)

    def test_end_to_end_cli_json_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osu_dir = Path(tmp) / "osu"
            (osu_dir / "Replays").mkdir(parents=True)
            (osu_dir / "Data" / "r").mkdir(parents=True)
            songs = osu_dir / "Songs"

            # Create 3 distinct beatmaps matching the 3 recommendation categories
            maps_spec = [
                {
                    "md5": "1111aaaa",
                    "folder": "101 FingerControl",
                    "osu": "fc.osu",
                    "title": "Finger Control Map",
                    "bpm": 150.0,  # 1/4 = 100ms
                    "sr": 4.8,
                    "drain": 120,
                    "kind": "fc",
                },
                {
                    "md5": "2222bbbb",
                    "folder": "102 LowBpmStream",
                    "osu": "stream.osu",
                    "title": "Low BPM Stream Map",
                    "bpm": 175.0,  # 1/4 = 85.7ms
                    "sr": 5.3,
                    "drain": 140,
                    "kind": "stream",
                },
                {
                    "md5": "3333cccc",
                    "folder": "103 AimWarmup",
                    "osu": "aim.osu",
                    "title": "Clean Aim Warmup",
                    "bpm": 165.0,  # 1/2 = 181.8ms
                    "sr": 5.0,
                    "drain": 110,
                    "kind": "aim",
                },
            ]

            db_entries = []
            for idx, m in enumerate(maps_spec):
                beat_ms = 60000.0 / m["bpm"]
                q_ms = beat_ms / 4.0
                objs: list[tuple[float, float, float, int]] = []
                t = 1000.0
                if m["kind"] == "fc":
                    # 6 bursts of 5 notes (1/4 spacing)
                    for b in range(6):
                        for k in range(5):
                            objs.append((150 + k * 25, 192, t, 1))
                            t += q_ms
                        t += beat_ms * 2
                elif m["kind"] == "stream":
                    # 3 streams of 16 notes
                    for s in range(3):
                        for k in range(16):
                            objs.append((100 + (k % 8) * 30, 192, t, 1))
                            t += q_ms
                        t += beat_ms * 3
                else:
                    # 20 wide jumps at 1/2 beat spacing
                    for j in range(20):
                        x = 100 if j % 2 == 0 else 400
                        y = 100 if j % 4 < 2 else 300
                        objs.append((x, y, t, 1 if j % 3 else 2))
                        t += beat_ms / 2.0

                folder_path = songs / m["folder"]
                folder_path.mkdir(parents=True)
                (folder_path / m["osu"]).write_text(
                    build_osu_file(4.0, 8.0, 9.0, 6.0, [(0.0, beat_ms, 1)], objs),
                    encoding="utf-8",
                )
                db_entries.append(
                    {
                        "artist": "TestArtist",
                        "title": m["title"],
                        "difficulty": "Extra",
                        "creator": "Mapper",
                        "md5_hash": m["md5"],
                        "osu_filename": m["osu"],
                        "folder_name": m["folder"],
                        "n_circles": len(objs),
                        "n_sliders": 0,
                        "std_sr": {0: m["sr"], oa.MOD_DT: m["sr"] + 1.8},
                        "drain_time": m["drain"],
                        "total_time": (m["drain"] + 10) * 1000,
                        "timing_points": [(beat_ms, 0.0, True)],
                        "beatmap_id": 5000 + idx,
                        "beatmapset_id": 6000 + idx,
                    }
                )

            (osu_dir / "osu!.db").write_bytes(build_osu_db(20261118, db_entries))

            # Scores DB: one clean FC, one choke (96% acc, 3 misses), one DT play
            t1 = iso_to_windows_ticks(2026, 1, 10)
            t2 = iso_to_windows_ticks(2026, 2, 15)
            (osu_dir / "scores.db").write_bytes(
                build_scores_db(
                    20261118,
                    {
                        "1111aaaa": [
                            {
                                "mods": oa.MOD_HD,
                                "n300": 190,
                                "n100": 10,
                                "n50": 0,
                                "nmiss": 0,
                                "timestamp_ticks": t1,
                            }
                        ],
                        "2222bbbb": [
                            {
                                "mods": oa.MOD_DT,
                                "n300": 180,
                                "n100": 10,
                                "n50": 0,
                                "nmiss": 3,
                                "timestamp_ticks": t2,
                            }
                        ],
                    },
                )
            )
            (osu_dir / "collection.db").write_bytes(
                build_collection_db(20261118, [("Warmups", ["3333cccc"])])
            )

            # Replays:
            # - 1 valid std replay in Replays/ (>= 80 taps, aligned to fc.osu)
            # - 1 valid std replay in Data/r/ with DT (>= 80 taps, aligned to stream.osu -> eff_bpm 262.5 in 230+ bucket)
            # - 1 short replay (< 80 taps) -> skipped_filtered
            # - 1 mania replay (mode=3) -> skipped_filtered
            # - 1 corrupt .osr -> skipped_corrupt
            valid_frames = [(0, 150.0, 192.0, 0)]
            for i in range(90):
                valid_frames.append((90, 150.0, 192.0, 4 if i % 2 == 0 else 8))
                valid_frames.append((20, 150.0, 192.0, 0))
            (osu_dir / "Replays" / "valid_fc.osr").write_bytes(
                build_osr({"beatmap_md5": "1111aaaa", "mods": 0}, valid_frames)
            )
            (osu_dir / "Data" / "r" / "valid_dt.osr").write_bytes(
                build_osr({"beatmap_md5": "2222bbbb", "mods": oa.MOD_DT}, valid_frames)
            )
            (osu_dir / "Data" / "r" / "short.osr").write_bytes(
                build_osr({"beatmap_md5": "1111aaaa", "mods": 0}, valid_frames[:20])
            )
            (osu_dir / "Data" / "r" / "mania.osr").write_bytes(
                build_osr({"mode": 3, "beatmap_md5": "1111aaaa", "mods": 0}, valid_frames)
            )
            (osu_dir / "Data" / "r" / "corrupt.osr").write_bytes(b"\x00\xffbadreplaydata")

            out_json = Path(tmp) / "report.json"
            proc = subprocess.run(
                [
                    sys.executable,
                    str(Path(__file__).with_name("osu_analyzer.py")),
                    "--osu-dir",
                    str(osu_dir),
                    "--out",
                    str(out_json),
                    "--max-replays",
                    "10",
                    "--scan-songs-limit",
                    "50",
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stderr)
            report = json.loads(out_json.read_text(encoding="utf-8"))

            self.assertEqual(report["warnings"], [])
            self.assertEqual(report["summary"]["total_maps"], 3)
            self.assertEqual(report["summary"]["std_maps"], 3)
            self.assertEqual(report["summary"]["total_std_scores"], 2)
            self.assertEqual(len(report["summary"]["monthly_timeline"]), 2)
            self.assertEqual(report["summary"]["collections"], [{"name": "Warmups", "count": 1}])

            self.assertEqual(len(report["notable_scores"]["top_sr"]), 2)
            self.assertEqual(len(report["notable_scores"]["biggest_chokes"]), 1)
            self.assertEqual(len(report["notable_scores"]["recent"]), 2)

            ra = report["replay_analysis"]
            self.assertEqual(ra["stats"]["analyzed_count"], 2)
            self.assertEqual(ra["stats"]["aligned_count"], 2)
            self.assertEqual(ra["stats"]["skipped_corrupt"], 1)
            self.assertEqual(ra["stats"]["skipped_filtered"], 2)
            self.assertEqual(ra["by_eff_bpm_bucket"]["<170"]["replay_count"], 1)
            self.assertEqual(ra["by_eff_bpm_bucket"]["230+"]["replay_count"], 1)

            recs = report["library_recommendations"]
            self.assertEqual(recs["scanned_maps"], 3)
            self.assertEqual(len(recs["relaxed_finger_control"]), 1)
            self.assertEqual(recs["relaxed_finger_control"][0]["title"], "Finger Control Map")
            self.assertEqual(len(recs["low_bpm_streams"]), 1)
            self.assertEqual(recs["low_bpm_streams"][0]["title"], "Low BPM Stream Map")
            self.assertEqual(len(recs["clean_aim_warmup"]), 1)
            self.assertEqual(recs["clean_aim_warmup"][0]["title"], "Clean Aim Warmup")

    @staticmethod
    def _write_temp_osu(
        path: Path,
        cs: float,
        od: float,
        ar: float,
        hp: float,
        timing_points: list[tuple[float, float, int]],
        hit_objects: list[tuple[float, float, float, int]],
    ) -> Path:
        path.write_text(build_osu_file(cs, od, ar, hp, timing_points, hit_objects), encoding="utf-8")
        return path


if __name__ == "__main__":
    unittest.main()
