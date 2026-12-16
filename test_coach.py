"""Unit and integration tests for osu! Live Coach (coach_engine.py & coach_server.py)."""

from __future__ import annotations

import base64
import json
import lzma
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import coach_engine as ce
import coach_server as cs
import osu_analyzer as oa


def _encode_uleb128(value: int) -> bytes:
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


def _encode_osu_str(text: str) -> bytes:
    if not text:
        return b"\x00"
    raw = text.encode("utf-8")
    return b"\x0b" + _encode_uleb128(len(raw)) + raw


def _iso_to_windows_ticks(year: int, month: int, day: int, hour: int = 12, minute: int = 0) -> int:
    from datetime import datetime, timezone

    dt = datetime(year, month, day, hour, minute, 0, tzinfo=timezone.utc)
    delta = dt - datetime(1, 1, 1, tzinfo=timezone.utc)
    return (delta.days * 86400 + delta.seconds) * 10_000_000


def _build_osu_db(version: int, beatmaps: list[dict], player_name: str = "CoachTester") -> bytes:
    buf = bytearray()
    buf += struct.pack("<ii?q", version, 1, True, _iso_to_windows_ticks(2025, 1, 1))
    buf += _encode_osu_str(player_name)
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
            entry += _encode_osu_str(bm.get(key, ""))
        entry += struct.pack(
            "<BHHHq",
            bm.get("ranked_status", 4),
            bm.get("n_circles", 100),
            bm.get("n_sliders", 50),
            bm.get("n_spinners", 1),
            bm.get("last_mod_time", _iso_to_windows_ticks(2025, 1, 1)),
        )
        entry += struct.pack(
            "<ffff",
            bm.get("ar", 9.0),
            bm.get("cs", 4.0),
            bm.get("hp", 6.0),
            bm.get("od", 8.0),
        )
        entry += struct.pack("<d", bm.get("slider_velocity", 1.4))
        std_sr: dict[int, float] = bm.get("std_sr", {0: 6.5})
        for mode_idx in range(4):
            pairs = list(std_sr.items()) if mode_idx == 0 else []
            entry += struct.pack("<i", len(pairs))
            for mod_mask, sr_val in pairs:
                entry += struct.pack("<BiBf", 0x08, mod_mask, 0x0C, float(sr_val))
        entry += struct.pack(
            "<iii",
            bm.get("drain_time", 120),
            bm.get("total_time", 140000),
            bm.get("preview_time", 30000),
        )
        tps = bm.get("timing_points", [(60000.0 / 200.0, 0.0, True)])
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
        entry += _encode_osu_str(bm.get("song_source", ""))
        entry += _encode_osu_str(bm.get("song_tags", ""))
        entry += struct.pack("<h", 0)
        entry += _encode_osu_str("")
        entry += struct.pack("<?q?", False, 0, False)
        entry += _encode_osu_str(bm.get("folder_name", "TestSong"))
        entry += struct.pack("<q5?", 0, False, False, False, False, False)
        entry += struct.pack("<iB", 0, 0)
        buf += entry
    return bytes(buf)


def _encode_score_block(score: dict, compressed_replay: bytes = b"") -> bytes:
    mods = score.get("mods", 0)
    buf = bytearray()
    buf += struct.pack("<Bi", score.get("mode", 0), score.get("version", 20261118))
    buf += _encode_osu_str(score.get("beatmap_md5", "deadbeef"))
    buf += _encode_osu_str(score.get("player", "CoachTester"))
    buf += _encode_osu_str(score.get("replay_md5", "cafebabe"))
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
    buf += _encode_osu_str(score.get("hp_graph", ""))
    buf += struct.pack("<q", score.get("timestamp_ticks", _iso_to_windows_ticks(2026, 2, 1)))
    buf += struct.pack("<i", len(compressed_replay))
    if compressed_replay:
        buf += compressed_replay
    buf += struct.pack("<q", score.get("online_score_id", 123456789))
    if mods & oa.MOD_TARGET:
        buf += struct.pack("<d", score.get("target_practice_acc", 97.5))
    return bytes(buf)


def _build_scores_db(version: int, map_scores: dict[str, list[dict]]) -> bytes:
    buf = bytearray()
    buf += struct.pack("<ii", version, len(map_scores))
    for md5, scores in map_scores.items():
        buf += _encode_osu_str(md5)
        buf += struct.pack("<i", len(scores))
        for sc in scores:
            sc_copy = dict(sc)
            sc_copy.setdefault("beatmap_md5", md5)
            buf += _encode_score_block(sc_copy, compressed_replay=b"")
    return bytes(buf)


def _build_collection_db(version: int, collections: list[tuple[str, list[str]]]) -> bytes:
    buf = bytearray()
    buf += struct.pack("<ii", version, len(collections))
    for name, md5s in collections:
        buf += _encode_osu_str(name)
        buf += struct.pack("<i", len(md5s))
        for md5 in md5s:
            buf += _encode_osu_str(md5)
    return bytes(buf)


def _build_osr(score: dict, abs_frames: list[tuple[int, float, float, int]]) -> bytes:
    """Build .osr bytes from absolute-timestamp frames [(t_bm_ms, x, y, keys), ...]."""
    rel_frames: list[tuple[int, float, float, int]] = []
    prev_t = 0
    for t_bm, x, y, keys in abs_frames:
        rel_frames.append((int(round(t_bm - prev_t)), x, y, keys))
        prev_t = int(round(t_bm))
    rel_frames.append((-12345, 0.0, 0.0, 0))
    frame_text = ",".join(f"{w}|{x:.2f}|{y:.2f}|{z}" for w, x, y, z in rel_frames) + ","
    compressed = lzma.compress(frame_text.encode("ascii"), format=lzma.FORMAT_ALONE)
    return _encode_score_block(score, compressed_replay=compressed)


def _build_osu_text(
    *,
    audio_filename: str = "audio.mp3",
    version_name: str = "Extra",
    cs: float = 4.0,
    od: float = 8.0,
    ar: float = 9.0,
    hp: float = 6.0,
    timing_points: list[tuple[float, float, int]] | None = None,
    hit_objects: list[str] | None = None,
    events: list[str] | None = None,
) -> str:
    tps = timing_points or [(0.0, 300.0, 1)]
    objs = hit_objects or []
    ev = events or ['0,0,"bg.jpg",0,0']
    lines = [
        "osu file format v14",
        "",
        "[General]",
        f"AudioFilename: {audio_filename}",
        "AudioLeadIn: 600",
        "PreviewTime: 15000",
        "Mode: 0",
        "",
        "[Metadata]",
        "Title:Test Song",
        "Artist:Test Artist",
        "Creator:Mapper",
        f"Version:{version_name}",
        "BeatmapID:987654",
        "BeatmapSetID:123456",
        "",
        "[Difficulty]",
        f"HPDrainRate:{hp}",
        f"CircleSize:{cs}",
        f"OverallDifficulty:{od}",
        f"ApproachRate:{ar}",
        "SliderMultiplier:1.6",
        "SliderTickRate:1",
        "",
        "[Events]",
        *ev,
        "",
        "[TimingPoints]",
    ]
    for offset, beat_len, uninh in tps:
        lines.append(f"{offset},{beat_len},4,1,0,100,{uninh},0")
    lines.append("")
    lines.append("[HitObjects]")
    lines.extend(objs)
    return "\n".join(lines) + "\n"


def _ffprobe_duration(path: Path) -> float:
    proc = subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-show_entries",
            "format=duration",
            "-of",
            "default=noprint_wrappers=1:nokey=1",
            str(path),
        ],
        capture_output=True,
        text=True,
        timeout=10,
        check=True,
    )
    return float(proc.stdout.strip())


def _http_json(url: str, method: str = "GET", body: dict | None = None) -> tuple[int, dict]:
    data = json.dumps(body).encode("utf-8") if body is not None else None
    headers = {"Content-Type": "application/json"} if data is not None else {}
    req = urllib.request.Request(url, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=10) as resp:
            return resp.status, json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as err:
        return err.code, json.loads(err.read().decode("utf-8"))


class TestOsuLiveCoach(unittest.TestCase):
    def test_deep_autopsy_metrics_and_miss_xray(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            # HR + DT:
            # Base CS=4 -> HR CS=5.2 -> radius = 54.4 - 4.48*5.2 = 31.104 px
            # Base OD=8 -> HR OD=10 -> hit50_bm = 200 - 10*10 = 100 ms bm (= 66.67 ms real)
            # Base timing: 400ms (150 BPM -> 225 BPM DT; quarter_bm = 100ms, quarter_real = 66.67ms)
            # HR flips hit object y -> 384 - y!
            # We place raw y=100 -> HR y=284 for jumps/misses, raw y=200 -> HR y=184 for stream.
            hit_objects: list[str] = []
            frames: list[tuple[int, float, float, int]] = [(0, 100.0, 284.0, 0)]

            # 1) 10 Jump hits (alternating K1/K2) at t_bm = 2000 + i*450
            # Make K1 land at -9ms real (-13.5ms -> use -15ms bm = -10ms real)
            # and K2 land at +9ms real (+13.5ms -> +15ms bm = +10ms real)
            # Wait: 450ms bm = 300ms real.
            # K1->K2 real interval: 300 + 10 - (-10) = 320ms; K2->K1 real interval: 300 - 10 - 10 = 280ms -> jump_gallop_ms = 40ms!
            # Jump UR: errors are -10ms, +10ms -> pstdev = 10 -> ur_jump = 100.0!
            for i in range(10):
                t_obj = 2000 + i * 450
                x_obj = 100 if i % 2 == 0 else 300
                hit_objects.append(f"{x_obj},100,{t_obj},1,0,0:0:0:0:")
                key = 4 if i % 2 == 0 else 8
                err_bm = -15 if i % 2 == 0 else 15
                t_tap = t_obj + err_bm
                frames.append((t_tap - 30, float(x_obj), 284.0, 0))
                frames.append((t_tap, float(x_obj), 284.0, key))
                frames.append((t_tap + 45, float(x_obj), 284.0, 0))  # 30ms real hold

            # Add 2 switch bounces (<25ms real = <37.5ms bm) on K1 in idle space around t_bm=7000
            frames.append((7000, 250.0, 184.0, 4))
            frames.append((7030, 250.0, 184.0, 0))  # up at 7030
            frames.append((7054, 250.0, 184.0, 4))  # down 24ms bm = 16ms real (<25ms!) -> bounce #1
            frames.append((7084, 250.0, 184.0, 0))
            frames.append((7108, 250.0, 184.0, 4))  # bounce #2
            frames.append((7138, 250.0, 184.0, 0))

            # 2) 8-note stream at t_bm = 10000 + i*120 (quarter_bm = 100, within 0.6..1.4x; 80ms real = 187.5 BPM)
            # Errors alternate -30ms real (-45ms bm) and +30ms real (+45ms bm) -> ur_stream = 300.0 (clearly distinct from ur_jump=100.0!)
            # Also add stream gallop: K1 at -45ms bm (-30ms real), K2 at +45ms bm (+30ms real) -> K1->K2 = 80+60=140ms? Wait: >150ms wouldn't burst!
            # Use -15ms real (-22ms bm) and +15ms real (+22ms bm) -> K1->K2 = 80+30 = 110ms, K2->K1 = 80-30 = 50ms -> stream_gallop_ms = 60ms, actual_burst_bpm = 15000/80 = 187.5, ur_stream = 150.0!
            for i in range(8):
                t_obj = 10000 + i * 120
                x_obj = 180 + i * 15
                hit_objects.append(f"{x_obj},200,{t_obj},1,0,0:0:0:0:")
                key = 4 if i % 2 == 0 else 8
                err_bm = -22 if i % 2 == 0 else 22
                t_tap = t_obj + err_bm
                frames.append((t_tap, float(x_obj), 184.0, key))
                frames.append((t_tap + 21, float(x_obj), 184.0, 0))  # 14ms real hold

            # Add 1 double-tap mash pair (<=25ms alternating) + key overlap around t_bm = 12000
            frames.append((12000, 200.0, 284.0, 4))
            frames.append((12018, 200.0, 284.0, 4 | 8))  # 12ms real after K1 while K1 held -> mash & overlap!
            frames.append((12060, 200.0, 284.0, 0))

            # 3) All 6 miss classes in a choke cluster around t_bm = 15000..21000 (HR y = 284.0):
            # Miss 0: NO_TAP at t_bm=15000, (150, 284) — no tap within +-375ms bm
            hit_objects.append("150,100,15000,1,0,0:0:0:0:")
            frames.append((15000, 400.0, 284.0, 0))

            # Miss 1: BEFORE_ARRIVAL at t_bm=16000, (200, 284)
            # Tap at 15910 (-60ms real) at x=120 (outside circle), cursor arrives at (200, 284) at 15980 (-13.3ms real, inside +-100ms bm)
            hit_objects.append("200,100,16000,1,0,0:0:0:0:")
            frames.append((15910, 120.0, 284.0, 4))
            frames.append((15940, 120.0, 284.0, 0))
            frames.append((15980, 200.0, 284.0, 0))
            frames.append((16060, 200.0, 284.0, 0))

            # Miss 2: AFTER_LEAVING at t_bm=17000, (250, 284)
            # Cursor is on circle at 16960..17030, exits to x=350 by 17090, tap at 17090 (+60ms real) outside circle
            hit_objects.append("250,100,17000,1,0,0:0:0:0:")
            frames.append((16960, 250.0, 284.0, 0))
            frames.append((17030, 250.0, 284.0, 0))
            frames.append((17090, 350.0, 284.0, 8))
            frames.append((17120, 350.0, 284.0, 0))

            # Miss 3: EARLY_ON_CIRCLE at t_bm=18000, (300, 284)
            # Cursor already on (300, 284) at 17820 (-120ms real = -180ms bm < -100ms hit50), taps at 17820!
            hit_objects.append("300,100,18000,1,0,0:0:0:0:")
            frames.append((17820, 300.0, 284.0, 4))
            frames.append((17850, 300.0, 284.0, 0))

            # Miss 4: TRUE_AIM_CLOSE at t_bm=19000, (350, 284)
            # Cursor stays at x = 350 + 42 = 392 (dist=42 <= 1.6*31.104 = 49.77, > 31.104) throughout +-100ms bm
            hit_objects.append("350,100,19000,1,0,0:0:0:0:")
            frames.append((18850, 392.0, 284.0, 0))
            frames.append((19000, 392.0, 284.0, 8))
            frames.append((19030, 392.0, 284.0, 0))
            frames.append((19150, 392.0, 284.0, 0))

            # Miss 5: TRUE_AIM_FAR at t_bm=20000, (100, 284)
            # Cursor is at (100, 284) 300ms earlier (19700 -> outside +-100ms hit50 window!),
            # then stays at (220, 284) (dist=120 > 1.6*31.1) throughout [19900, 20100] and taps at 20000.
            hit_objects.append("100,100,20000,1,0,0:0:0:0:")
            frames.append((19700, 100.0, 284.0, 0))
            frames.append((19880, 220.0, 284.0, 0))
            frames.append((20000, 220.0, 284.0, 4))
            frames.append((20030, 220.0, 284.0, 0))
            frames.append((20150, 220.0, 284.0, 0))

            # Spinner must be ignored
            hit_objects.append("256,192,22000,8,0,23000")

            osu_path = tmp_path / "hrdt.osu"
            osu_path.write_text(
                _build_osu_text(
                    cs=4.0,
                    od=8.0,
                    ar=9.0,
                    timing_points=[(0.0, 400.0, 1)],
                    hit_objects=hit_objects,
                ),
                encoding="utf-8",
            )
            osu_map = oa.parse_osu_file(osu_path)
            bmap_entry = oa.BeatmapEntry(
                artist="ArtistX",
                artist_unicode="ArtistX",
                title="SongY",
                title_unicode="SongY",
                creator="MapperZ",
                difficulty="HRDT Test",
                audio_filename="audio.mp3",
                md5_hash="md5_hrdt_01",
                osu_filename="hrdt.osu",
                ranked_status=4,
                n_circles=24,
                n_sliders=0,
                n_spinners=1,
                last_mod_time=0,
                ar=9.0,
                cs=4.0,
                hp=6.0,
                od=8.0,
                slider_velocity=1.6,
                std_sr={0: 5.5, oa.MOD_HR | oa.MOD_DT: 8.1},
                drain_time=30,
                total_time=25000,
                preview_time=0,
                timing_points=[],
                beatmap_id=101,
                beatmapset_id=202,
                thread_id=0,
                gameplay_mode=0,
                song_source="",
                song_tags="",
                folder_name="TestFolder",
                primary_bpm=150.0,
            )

            osr_path = tmp_path / "play_hrdt.osr"
            osr_path.write_bytes(
                _build_osr(
                    {
                        "beatmap_md5": "md5_hrdt_01",
                        "replay_md5": "rep_hrdt_01",
                        "mods": oa.MOD_HR | oa.MOD_DT,
                        "n300": 18,
                        "n100": 0,
                        "n50": 0,
                        "nmiss": 6,
                    },
                    frames,
                )
            )
            replay = oa.parse_osr(osr_path)
            res = ce.analyze_replay_deep(replay, bmap_entry, osu_map, osu_path=osu_path)

            # Metadata checks
            self.assertEqual(res["beatmap_md5"], "md5_hrdt_01")
            self.assertEqual(res["osu_path"], str(osu_path))
            self.assertEqual(res["folder_name"], "TestFolder")
            self.assertEqual(res["osu_filename"], "hrdt.osu")
            self.assertEqual(res["mods"], oa.MOD_HR | oa.MOD_DT)
            self.assertEqual(res["mods_str"], "HRDT")
            self.assertAlmostEqual(res["sr"], 8.1, places=2)
            self.assertAlmostEqual(res["eff_bpm"], 225.0, places=1)
            self.assertEqual(res["cs"], 4.0)
            self.assertEqual(res["od"], 8.0)
            self.assertEqual(res["ar"], 9.0)

            # All 6 miss classes detected accurately
            mb = res["miss_breakdown"]
            self.assertEqual(mb["total"], 6)
            for cls in ce.MISS_CLASSES:
                self.assertEqual(mb[cls], 1, f"Expected 1 {cls}, got {mb}")

            # Verify neighbor 300ms away didn't cause false cursor_entered on TRUE_AIM_FAR
            far_miss = [m for m in res["misses"] if m["miss_class"] == "TRUE_AIM_FAR"][0]
            self.assertFalse(far_miss["cursor_entered"])
            self.assertGreater(len(far_miss["frames"]), 0)
            for fr in far_miss["frames"]:
                self.assertGreaterEqual(fr["dt_ms"], -250.0)
                self.assertLessEqual(fr["dt_ms"], 250.0)
                self.assertIn("k1", fr)
                self.assertIn("k2", fr)

            # Exact UR split & K1/K2 bias
            self.assertAlmostEqual(res["ur_jump"], 100.0, delta=2.0)
            self.assertAlmostEqual(res["ur_stream"], 146.7, delta=3.0)
            self.assertIsNotNone(res["ur_overall"])
            self.assertLess(res["k1_mean_err_ms"], 0.0)
            self.assertGreater(res["k2_mean_err_ms"], 0.0)
            self.assertLess(res["k1_k2_err_delta_ms"], -15.0)

            # Tapping / bounce / mash / gallop
            self.assertGreaterEqual(res["switch_bounce_count"], 2)
            self.assertGreater(res["switch_bounce_pct"], 0.0)
            self.assertGreater(res["double_tap_mash_pct"], 0.0)
            self.assertGreater(res["key_overlap_pct"], 0.0)
            self.assertAlmostEqual(res["jump_gallop_ms"], 40.0, delta=2.0)
            self.assertAlmostEqual(res["stream_gallop_ms"], 58.7, delta=3.0)
            self.assertAlmostEqual(res["actual_burst_bpm"], 137.2, delta=1.5)
            # 3 out of 6 misses had cursor on circle (BEFORE_ARRIVAL, AFTER_LEAVING, EARLY_ON_CIRCLE)
            self.assertAlmostEqual(res["cursor_on_circle_miss_pct"], 50.0, places=1)

            # Choke clusters, timeline, DrunkDeer, 3-bullet verdict
            self.assertGreaterEqual(len(res["timeline_bins"]), 2)
            self.assertGreaterEqual(len(res["choke_clusters"]), 1)
            c0 = res["choke_clusters"][0]
            self.assertGreaterEqual(c0["end_ms"] - c0["start_ms"], 10000)
            self.assertLessEqual(c0["end_ms"] - c0["start_ms"], 25000)
            self.assertEqual(c0["suggested_slice"]["osu_path"], str(osu_path))
            self.assertEqual(res["drunkdeer_advice"]["status"], "TUNE")
            self.assertEqual(len(res["verdict"]), 3)

    def test_session_fatigue_index(self) -> None:
        base_ticks = _iso_to_windows_ticks(2026, 4, 1, 18, 0)
        replays = [
            {
                "timestamp_ticks": base_ticks + i * 600_000_000,
                "hold_ms_k1_median": hold,
                "hold_ms_k2_median": hold + 2.0,
                "key_overlap_pct": overlap,
                "ur_overall": ur,
                "total_taps": taps,
            }
            for i, (hold, overlap, ur, taps) in enumerate(
                [
                    (38.0, 6.0, 105.0, 900),
                    (39.0, 7.0, 107.0, 950),
                    (49.0, 14.0, 125.0, 1400),
                    (58.0, 20.0, 145.0, 1800),
                    (68.0, 27.0, 168.0, 2200),
                    (76.0, 34.0, 188.0, 2500),
                ]
            )
        ]

        f2 = ce.compute_session_fatigue(replays[:2])
        f4 = ce.compute_session_fatigue(replays[:4])
        f6 = ce.compute_session_fatigue(replays)

        self.assertEqual(f2["level"], "FRESH")
        self.assertLess(f2["score"], f4["score"])
        self.assertLess(f4["score"], f6["score"])
        self.assertIn(f4["level"], ("WARMING", "FATIGUING"))
        self.assertEqual(f6["level"], "REST_NOW")
        self.assertGreater(f6["deltas"]["hold_ms_delta"], 25.0)
        self.assertGreater(f6["deltas"]["overlap_pct_delta"], 20.0)
        self.assertGreater(f6["deltas"]["ur_delta"], 60.0)
        self.assertTrue(len(f6["warning"]) > 10)

    def test_practice_diff_and_rate_ladder_with_ffmpeg(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            song_dir = tmp_path / "Songs" / "999 Practice Song"
            song_dir.mkdir(parents=True)
            manifest_path = tmp_path / "coach_created_files.json"

            src_mp3 = song_dir / "audio.mp3"
            subprocess.run(
                [
                    "ffmpeg",
                    "-y",
                    "-hide_banner",
                    "-loglevel",
                    "error",
                    "-f",
                    "lavfi",
                    "-i",
                    "sine=frequency=440:duration=12",
                    "-c:a",
                    "libmp3lame",
                    "-q:a",
                    "4",
                    str(src_mp3),
                ],
                check=True,
                timeout=30,
            )

            # Timing points: red at 0 (400ms), green SV -50 at 1000, red at 5000 (300ms)
            # Hit objects: circle at 2000 (outside slice), circle at 4500, slider at 6000, spinner at 8000..9000, circle at 10500 (outside slice)
            orig_osu_text = _build_osu_text(
                audio_filename="audio.mp3",
                version_name="Insane",
                cs=4.0,
                od=8.0,
                ar=9.0,
                events=['0,0,"bg.jpg",0,0', "2,3500,4100", "2,10800,11500"],
                timing_points=[
                    (0.0, 400.0, 1),
                    (1000.0, -50.0, 0),
                    (5000.0, 300.0, 1),
                ],
                hit_objects=[
                    "100,100,2000,1,0,0:0:0:0:",
                    "200,200,4500,1,0,0:0:0:0:",
                    "300,200,6000,2,0,B|350:200,1,50",
                    "256,192,8000,8,0,9000",
                    "400,250,10500,1,0,0:0:0:0:",
                ],
            )
            src_osu = song_dir / "Artist - Song (Mapper) [Insane].osu"
            src_osu.write_text(orig_osu_text, encoding="utf-8")

            # 1) Sliced diff at 0.8x with preserve_pitch=True and AR/OD/CS overrides
            # Slice 4000..9000 -> pad_start = 2000, pad_end = 10500 -> audio clip 8.5s -> at 0.8x = 10.625s
            diff_slice = ce.generate_practice_diff(
                osu_path=src_osu,
                rate=0.8,
                start_ms=4000,
                end_ms=9000,
                ar=9.5,
                od=8.5,
                cs=4.5,
                preserve_pitch=True,
                manifest_path=manifest_path,
            )
            out_osu = Path(diff_slice["osu_path"])
            out_mp3 = Path(diff_slice["audio_path"])
            self.assertTrue(out_osu.is_file())
            self.assertTrue(out_mp3.is_file())
            self.assertTrue(out_mp3.name.startswith("__coach_"))
            self.assertIn("[Coach ", out_osu.name)

            dur_slice = _ffprobe_duration(out_mp3)
            self.assertAlmostEqual(dur_slice, 8.5 / 0.8, delta=0.35)

            parsed = oa.parse_osu_file(out_osu)
            self.assertAlmostEqual(parsed.ar, 9.5, places=2)
            self.assertAlmostEqual(parsed.od, 8.5, places=2)
            self.assertAlmostEqual(parsed.cs, 4.5, places=2)
            # Only objects in [4000, 9000] kept -> 4500 (circle), 6000 (slider); spinner 8000..9000 skipped by parse_osu_file
            self.assertEqual(len(parsed.hit_objects), 2)
            self.assertAlmostEqual(parsed.hit_objects[0].time, (4500 - 2000) / 0.8, delta=2.0)
            self.assertAlmostEqual(parsed.hit_objects[1].time, (6000 - 2000) / 0.8, delta=2.0)

            # Check spinner endTime scaled at col 5 & Metadata/TimingPoints
            raw_out = out_osu.read_text(encoding="utf-8")
            self.assertIn("BeatmapID:0", raw_out)
            self.assertIn("[Coach ", raw_out)
            self.assertIn("8,0,8750", raw_out)  # (9000 - 2000) / 0.8 = 8750
            # Active red (400 / 0.8 = 500) + active green (-50 unchanged!) at offset 0, plus red at (5000-2000)/0.8 = 3750 (300/0.8=375)
            tp_offsets_and_bls = [(tp.offset, tp.bpm_ms, tp.uninherited) for tp in parsed.timing_points]
            self.assertIn((0.0, 500.0, True), tp_offsets_and_bls)
            self.assertIn((0.0, -50.0, False), tp_offsets_and_bls)
            self.assertIn((3750.0, 375.0, True), tp_offsets_and_bls)

            # 2) Unsliced diff with preserve_pitch=False at 1.25x
            diff_fast = ce.generate_practice_diff(
                osu_path=src_osu,
                rate=1.25,
                preserve_pitch=False,
                manifest_path=manifest_path,
            )
            dur_fast = _ffprobe_duration(Path(diff_fast["audio_path"]))
            self.assertAlmostEqual(dur_fast, 12.0 / 1.25, delta=0.35)

            # 3) Ladder generation
            ladder = ce.generate_practice_ladder(
                osu_path=src_osu,
                rates=[0.75, 0.9, 1.1],
                start_ms=4000,
                end_ms=9000,
                manifest_path=manifest_path,
            )
            self.assertEqual(len(ladder), 3)

            # Originals untouched
            self.assertEqual(src_osu.read_text(encoding="utf-8"), orig_osu_text)
            self.assertTrue(src_mp3.is_file())

            # Inject a non-coach file into manifest -> cleanup MUST NOT delete it!
            innocent = song_dir / "innocent_original.osu"
            innocent.write_text("keep me", encoding="utf-8")
            entries = ce._load_manifest(manifest_path)
            entries.append({"osu_path": str(innocent), "audio_path": str(src_mp3)})
            ce._save_manifest(manifest_path, entries)

            cleanup_res = ce.cleanup_practice_files(manifest_path=manifest_path)
            self.assertFalse(out_osu.exists())
            self.assertFalse(out_mp3.exists())
            self.assertTrue(innocent.is_file())
            self.assertTrue(src_mp3.is_file())
            self.assertIn(str(innocent), cleanup_res["skipped"])
            self.assertIn(str(src_mp3), cleanup_res["skipped"])

    def test_training_plan_and_library_search(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osu_dir = Path(tmp) / "osu"
            songs = osu_dir / "Songs"
            (songs / "P1").mkdir(parents=True)
            (songs / "P2").mkdir(parents=True)
            (songs / "P3").mkdir(parents=True)
            (songs / "P4").mkdir(parents=True)
            (songs / "BadSR").mkdir(parents=True)

            # Phase 3 burst .osu with 1/4 bursts at 240 BPM (250ms beat -> 62.5ms quarter)
            burst_objs = []
            t = 1000
            for b in range(4):
                for k in range(6):
                    burst_objs.append(f"{150 + k * 25},192,{t + k * 62},1,0,0:0:0:0:")
                t += 1000
            (songs / "P3" / "p3.osu").write_text(
                _build_osu_text(timing_points=[(0.0, 250.0, 1)], hit_objects=burst_objs),
                encoding="utf-8",
            )
            for folder, fname, bp in [("P1", "p1.osu", 300.0), ("P2", "p2.osu", 230.77), ("P4", "p4.osu", 250.0), ("BadSR", "bad.osu", 300.0)]:
                (songs / folder / fname).write_text(
                    _build_osu_text(timing_points=[(0.0, bp, 1)], hit_objects=["100,100,1000,1,0,0:0:0:0:"]),
                    encoding="utf-8",
                )

            db_bytes = _build_osu_db(
                20261118,
                [
                    {
                        "artist": "SyncMaster",
                        "title": "Warmup Song",
                        "difficulty": "Phase1",
                        "md5_hash": "md5_p1",
                        "folder_name": "P1",
                        "osu_filename": "p1.osu",
                        "std_sr": {0: 6.4},
                        "timing_points": [(300.0, 0.0, True)],  # 200 BPM
                        "drain_time": 120,
                    },
                    {
                        "artist": "JumpGod",
                        "title": "Aim Lock",
                        "difficulty": "Phase2",
                        "md5_hash": "md5_p2",
                        "folder_name": "P2",
                        "osu_filename": "p2.osu",
                        "std_sr": {0: 5.5, oa.MOD_DT: 7.9},
                        "timing_points": [(60000.0 / 180.0, 0.0, True)],  # 180 NM -> 270 DT
                        "drain_time": 120,
                    },
                    {
                        "artist": "BurstKing",
                        "title": "Clean Bursts",
                        "difficulty": "Phase3",
                        "md5_hash": "md5_p3",
                        "folder_name": "P3",
                        "osu_filename": "p3.osu",
                        "std_sr": {0: 7.1},
                        "timing_points": [(250.0, 0.0, True)],  # 240 BPM
                        "drain_time": 120,
                    },
                    {
                        "artist": "BossArtist",
                        "title": "Final Boss",
                        "difficulty": "Phase4",
                        "md5_hash": "md5_p4",
                        "folder_name": "P4",
                        "osu_filename": "p4.osu",
                        "std_sr": {0: 9.2},
                        "timing_points": [(250.0, 0.0, True)],  # 240 BPM
                        "drain_time": 150,
                    },
                    {
                        "artist": "Corrupt",
                        "title": "Negative Star",
                        "difficulty": "Broken",
                        "md5_hash": "md5_bad",
                        "folder_name": "BadSR",
                        "osu_filename": "bad.osu",
                        "std_sr": {0: -1.5, oa.MOD_DT: 42.0},
                        "timing_points": [(300.0, 0.0, True)],
                        "drain_time": 120,
                    },
                ],
            )
            (osu_dir / "osu!.db").write_bytes(db_bytes)
            (osu_dir / "scores.db").write_bytes(_build_scores_db(20261118, {}))
            (osu_dir / "collection.db").write_bytes(
                _build_collection_db(20261118, [("Bosses", ["md5_p4"])])
            )

            cache_path = Path(tmp) / "coach_cache.json"
            index = ce.build_library_index(osu_dir, cache_path=cache_path, max_inspect=120)
            self.assertTrue(cache_path.is_file())
            self.assertIn("md5_p3", index["pattern_cache"])

            # Search filters & invalid SR exclusion
            all_nm = ce.search_library_maps(index, mod="NM")
            md5s_nm = {m["beatmap_md5"] for m in all_nm}
            self.assertNotIn("md5_bad", md5s_nm)
            self.assertIn("md5_p1", md5s_nm)
            for m in all_nm:
                for k in ("beatmap_md5", "artist", "title", "difficulty", "creator", "osu_path", "sr", "eff_bpm", "ar", "cs", "od", "drain_time_s"):
                    self.assertIn(k, m)

            dt_hits = ce.search_library_maps(index, sr_min=7.5, sr_max=8.2, bpm_min=260, bpm_max=280, mod="DT")
            self.assertEqual([m["beatmap_md5"] for m in dt_hits], ["md5_p2"])

            # Phase 2 must reject NF even with 98% acc / 1 miss
            nf_attempt = {
                "id": "r_nf",
                "beatmap_md5": "md5_p2",
                "mods": oa.MOD_DT | oa.MOD_NF,
                "mods_str": "DTNF",
                "sr": 7.9,
                "eff_bpm": 270.0,
                "acc": 98.2,
                "nmiss": 1,
                "ur_overall": 110.0,
                "timestamp_ticks": 100,
            }
            plan_nf = ce.build_training_plan(index, [nf_attempt])
            self.assertFalse(plan_nf["phases"][1]["passed"])
            self.assertIn("NF enabled", plan_nf["phases"][1]["best_attempt"]["fail_reasons"])

            # Clean plays pass all 4 phases
            clean_replays = [
                {
                    "id": "r1",
                    "beatmap_md5": "md5_p1",
                    "mods": 0,
                    "mods_str": "NM",
                    "sr": 6.4,
                    "eff_bpm": 200.0,
                    "acc": 97.5,
                    "nmiss": 0,
                    "ur_overall": 105.0,
                    "jump_gallop_ms": 5.0,
                    "timestamp_ticks": 200,
                },
                {
                    "id": "r2",
                    "beatmap_md5": "md5_p2",
                    "mods": oa.MOD_DT,
                    "mods_str": "DT",
                    "sr": 7.9,
                    "eff_bpm": 270.0,
                    "acc": 97.1,
                    "nmiss": 2,
                    "ur_overall": 122.0,
                    "timestamp_ticks": 300,
                },
                {
                    "id": "r3",
                    "beatmap_md5": "md5_p3",
                    "mods": 0,
                    "mods_str": "NM",
                    "sr": 7.1,
                    "eff_bpm": 240.0,
                    "acc": 96.8,
                    "nmiss": 1,
                    "double_tap_mash_pct": 1.2,
                    "ur_stream": 148.0,
                    "stream_gallop_ms": 6.5,
                    "timestamp_ticks": 400,
                },
                {
                    "id": "r4a",
                    "beatmap_md5": "md5_p4",
                    "mods": oa.MOD_NF,
                    "mods_str": "NF",
                    "sr": 9.2,
                    "eff_bpm": 240.0,
                    "acc": 91.0,
                    "nmiss": 18,
                    "timestamp_ticks": 500,
                },
                {
                    "id": "r4b",
                    "beatmap_md5": "md5_p4",
                    "mods": oa.MOD_NF,
                    "mods_str": "NF",
                    "sr": 9.2,
                    "eff_bpm": 240.0,
                    "acc": 93.4,
                    "nmiss": 11,
                    "timestamp_ticks": 600,
                },
            ]
            plan_ok = ce.build_training_plan(index, clean_replays)
            self.assertEqual(plan_ok["completed_phases"], 4)
            for p in plan_ok["phases"]:
                self.assertTrue(p["passed"], f"Phase {p['phase']} did not pass")

    def test_http_server_api_and_live_watcher(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            osu_dir = tmp_path / "osu"
            song_dir = osu_dir / "Songs" / "101 Live Song"
            song_dir.mkdir(parents=True)
            (osu_dir / "Replays").mkdir(parents=True)
            (osu_dir / "Data" / "r").mkdir(parents=True)

            # Generate small 4s mp3 for practice endpoint test
            src_mp3 = song_dir / "audio.mp3"
            subprocess.run(
                [
                    "ffmpeg",
                    "-y",
                    "-hide_banner",
                    "-loglevel",
                    "error",
                    "-f",
                    "lavfi",
                    "-i",
                    "sine=frequency=520:duration=4",
                    "-c:a",
                    "libmp3lame",
                    "-q:a",
                    "4",
                    str(src_mp3),
                ],
                check=True,
                timeout=30,
            )

            osu_file = song_dir / "Live - Song [Extra].osu"
            osu_file.write_text(
                _build_osu_text(
                    audio_filename="audio.mp3",
                    version_name="Extra",
                    cs=4.0,
                    od=8.0,
                    ar=9.0,
                    timing_points=[(0.0, 300.0, 1)],
                    hit_objects=[
                        "100,100,1000,1,0,0:0:0:0:",
                        "300,200,1500,1,0,0:0:0:0:",
                        "250,250,2000,1,0,0:0:0:0:",
                    ],
                ),
                encoding="utf-8",
            )

            (osu_dir / "osu!.db").write_bytes(
                _build_osu_db(
                    20261118,
                    [
                        {
                            "artist": "LiveArtist",
                            "title": "LiveSong",
                            "difficulty": "Extra",
                            "md5_hash": "md5_live_01",
                            "folder_name": "101 Live Song",
                            "osu_filename": "Live - Song [Extra].osu",
                            "std_sr": {0: 6.5},
                            "timing_points": [(300.0, 0.0, True)],
                            "drain_time": 90,
                        }
                    ],
                )
            )
            (osu_dir / "scores.db").write_bytes(_build_scores_db(20261118, {}))
            (osu_dir / "collection.db").write_bytes(_build_collection_db(20261118, []))

            # Initial replay in Replays/ (hit #1, hit #2, miss #3 via NO_TAP)
            init_frames = [
                (0, 100.0, 100.0, 0),
                (1000, 100.0, 100.0, 4),
                (1030, 100.0, 100.0, 0),
                (1500, 300.0, 200.0, 8),
                (1530, 300.0, 200.0, 0),
                (2000, 450.0, 300.0, 0),
            ]
            (osu_dir / "Replays" / "initial.osr").write_bytes(
                _build_osr(
                    {
                        "beatmap_md5": "md5_live_01",
                        "replay_md5": "rep_init_01",
                        "n300": 2,
                        "n100": 0,
                        "n50": 0,
                        "nmiss": 1,
                    },
                    init_frames,
                )
            )

            manifest_path = tmp_path / "manifest.json"
            cache_path = tmp_path / "cache.json"
            service = cs.CoachService(
                osu_dir=osu_dir,
                preload=10,
                poll_interval=0.1,
                watch=True,
                manifest_path=manifest_path,
                cache_path=cache_path,
            )
            server = cs.CoachHTTPServer(service, host="127.0.0.1", port=0)
            server.start(initialize=True)
            base = f"http://127.0.0.1:{server.port}"

            try:
                # 1. GET /
                with urllib.request.urlopen(f"{base}/", timeout=5) as resp:
                    self.assertEqual(resp.status, 200)
                    self.assertIn("text/html", resp.headers.get("Content-Type", ""))

                # 2. GET /api/state
                st_code, state = _http_json(f"{base}/api/state")
                self.assertEqual(st_code, 200)
                self.assertEqual(len(state["replays"]), 1)
                self.assertEqual(state["replays"][0]["id"], "rep_init_01")
                self.assertTrue(state["watching"])
                self.assertIn("next_action", state)
                self.assertIn(state["next_action"]["priority"], {"rest", "drop_nf", "slice_choke", "finish_circles", "clean_bursts", "push_fc"})

                # 3. GET /api/replay/<id> & /api/replay/<id>/miss/<idx>
                rc, rep = _http_json(f"{base}/api/replay/rep_init_01")
                self.assertEqual(rc, 200)
                self.assertEqual(rep["miss_breakdown"]["NO_TAP"], 1)

                mc, miss = _http_json(f"{base}/api/replay/rep_init_01/miss/0")
                self.assertEqual(mc, 200)
                self.assertEqual(miss["miss"]["miss_class"], "NO_TAP")

                # 404 JSON check
                nc, _ = _http_json(f"{base}/api/replay/nope")
                self.assertEqual(nc, 404)

                # 4. GET /api/training
                tc, tr = _http_json(f"{base}/api/training")
                self.assertEqual(tc, 200)
                self.assertEqual(len(tr["phases"]), 4)

                # 5. GET /api/maps/search
                sc, sr_res = _http_json(f"{base}/api/maps/search?q=LiveSong&sr_min=6.0&sr_max=7.0")
                self.assertEqual(sc, 200)
                self.assertEqual(sr_res["count"], 1)

                # 6. POST /api/practice/generate, GET /api/practice/list, POST /api/practice/cleanup
                gc, gen = _http_json(
                    f"{base}/api/practice/generate",
                    method="POST",
                    body={"osu_path": str(osu_file), "rate": 0.85},
                )
                self.assertEqual(gc, 200)
                self.assertEqual(gen["count"], 1)
                self.assertTrue(Path(gen["diff"]["osu_path"]).is_file())

                lc, lst = _http_json(f"{base}/api/practice/list")
                self.assertEqual(lc, 200)
                self.assertEqual(lst["count"], 1)

                cc, cln = _http_json(f"{base}/api/practice/cleanup", method="POST", body={})
                self.assertEqual(cc, 200)
                self.assertGreaterEqual(len(cln["deleted"]), 2)

                # 7. Live watcher picks up a newly dropped .osr in Data/r/
                live_frames = [
                    (0, 100.0, 100.0, 0),
                    (1000, 100.0, 100.0, 4),
                    (1025, 100.0, 100.0, 0),
                    (1500, 300.0, 200.0, 8),
                    (1525, 300.0, 200.0, 0),
                    (2000, 450.0, 300.0, 4),  # TRUE_AIM_FAR on obj 3
                    (2025, 450.0, 300.0, 0),
                ]
                (osu_dir / "Data" / "r" / "new_live.osr").write_bytes(
                    _build_osr(
                        {
                            "beatmap_md5": "md5_live_01",
                            "replay_md5": "rep_live_02",
                            "n300": 2,
                            "n100": 0,
                            "n50": 0,
                            "nmiss": 1,
                        },
                        live_frames,
                    )
                )

                deadline = time.monotonic() + 4.0
                detected = False
                while time.monotonic() < deadline:
                    _, st2 = _http_json(f"{base}/api/state")
                    if len(st2["replays"]) >= 2:
                        detected = True
                        break
                    time.sleep(0.1)
                self.assertTrue(detected, "Live watcher did not ingest new .osr within 4s")

                _, miss_live = _http_json(f"{base}/api/replay/rep_live_02/miss/0")
                self.assertEqual(miss_live["miss"]["miss_class"], "TRUE_AIM_FAR")

                # 8. POST /api/rescan
                rsc, rsr = _http_json(f"{base}/api/rescan", method="POST", body={})
                self.assertEqual(rsc, 200)
                self.assertEqual(rsr["replays_count"], 2)
            finally:
                server.stop()

    def test_pro_ghost_compare_dwell_overlay_and_upload(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            osu_dir = tmp_path / "osu"
            song_dir = osu_dir / "Songs" / "202 Ghost Song"
            song_dir.mkdir(parents=True)
            (osu_dir / "Replays").mkdir(parents=True)
            (osu_dir / "Data" / "r").mkdir(parents=True)
            upload_dir = tmp_path / "uploaded_replays"

            osu_file = song_dir / "Ghost - Song [Extra].osu"
            osu_file.write_text(
                _build_osu_text(
                    version_name="Extra",
                    cs=4.0,
                    od=8.0,
                    ar=9.0,
                    timing_points=[(0.0, 300.0, 1)],
                    hit_objects=[
                        "100,100,1000,1,0,0:0:0:0:",
                        "300,100,1500,1,0,0:0:0:0:",
                        "250,80,2000,1,0,0:0:0:0:",
                    ],
                ),
                encoding="utf-8",
            )
            osu_map = oa.parse_osu_file(osu_file)

            # 1) Direct dwell & hold asymmetry accuracy test (NM: radius=36.48, entry=-54.59ms, exit=+54.59ms -> dwell=109.18ms)
            dwell_frames_50 = [
                (920, 0.0, 100.0, 0),
                (960, 100.0, 100.0, 0),
                (1000, 100.0, 100.0, 4),
                (1040, 100.0, 100.0, 0),  # 40ms K1 hold
                (1080, 200.0, 100.0, 0),
                (1420, 200.0, 100.0, 0),
                (1460, 300.0, 100.0, 0),
                (1500, 300.0, 100.0, 8),
                (1520, 300.0, 100.0, 0),  # 20ms K2 hold
                (1540, 300.0, 100.0, 0),
                (1580, 400.0, 100.0, 0),
                (2000, 450.0, 300.0, 4),  # miss obj 2 (TRUE_AIM_FAR)
                (2040, 450.0, 300.0, 0),
            ]
            user_osr_path = osu_dir / "Data" / "r" / "user_main.osr"
            user_osr_path.write_bytes(
                _build_osr(
                    {
                        "beatmap_md5": "md5_ghost_01",
                        "player": "CoachTester",
                        "replay_md5": "rep_user_main",
                        "n300": 2,
                        "n100": 0,
                        "n50": 0,
                        "nmiss": 1,
                        "timestamp_ticks": _iso_to_windows_ticks(2026, 2, 10, 14, 0),
                    },
                    dwell_frames_50,
                )
            )
            autopsy_50 = ce.analyze_replay_deep(oa.parse_osr(user_osr_path), osu_map=osu_map, osu_path=osu_file)
            self.assertAlmostEqual(autopsy_50["cursor_dwell_median_ms"], 109.18, delta=0.5)
            self.assertAlmostEqual(autopsy_50["tap_dwell_position_pct"], 50.0, delta=0.5)
            self.assertAlmostEqual(autopsy_50["hold_asymmetry_ms"], 20.0, delta=0.1)

            # Check non-50% tap dwell position (~25% -> -27ms inside [-54.59, +54.59])
            dwell_frames_25 = [
                (920, 0.0, 100.0, 0),
                (960, 100.0, 100.0, 0),
                (973, 100.0, 100.0, 4),  # (-27 - (-54.592)) / 109.184 = 25.27%
                (1040, 100.0, 100.0, 0),
                (1080, 200.0, 100.0, 0),
            ]
            p_25 = tmp_path / "dwell25.osr"
            p_25.write_bytes(
                _build_osr(
                    {"beatmap_md5": "md5_ghost_01", "player": "CoachTester", "replay_md5": "rep_25"},
                    dwell_frames_25,
                )
            )
            autopsy_25 = ce.analyze_replay_deep(oa.parse_osr(p_25), osu_map=osu_map, osu_path=osu_file)
            self.assertAlmostEqual(autopsy_25["tap_dwell_position_pct"], 25.3, delta=1.5)

            # 2) Build DB & extra Data/r replays so preload=2 would crowd out Replays/ without preload priority
            (osu_dir / "osu!.db").write_bytes(
                _build_osu_db(
                    20261118,
                    [
                        {
                            "artist": "GhostArtist",
                            "title": "GhostSong",
                            "difficulty": "Extra",
                            "md5_hash": "md5_ghost_01",
                            "folder_name": "202 Ghost Song",
                            "osu_filename": "Ghost - Song [Extra].osu",
                            "std_sr": {0: 6.7, oa.MOD_HR | oa.MOD_DT: 9.1},
                            "timing_points": [(300.0, 0.0, True)],
                            "drain_time": 100,
                        }
                    ],
                    player_name="CoachTester",
                )
            )
            (osu_dir / "scores.db").write_bytes(_build_scores_db(20261118, {}))
            (osu_dir / "collection.db").write_bytes(_build_collection_db(20261118, []))

            for idx, hr_delta in enumerate((12, 13)):
                p_extra = osu_dir / "Data" / "r" / f"user_old_{idx}.osr"
                p_extra.write_bytes(
                    _build_osr(
                        {
                            "beatmap_md5": "md5_ghost_01",
                            "player": "CoachTester",
                            "replay_md5": f"rep_user_old_{idx}",
                            "n300": 2,
                            "nmiss": 1,
                            "timestamp_ticks": _iso_to_windows_ticks(2026, 2, 10, hr_delta, 0),
                        },
                        dwell_frames_50,
                    )
                )

            # Make user_main newest in Data/r by mtime too
            os.utime(user_osr_path, (time.time() + 10, time.time() + 10))

            # Pro replay in Replays/ with HR + DT (y flipped: 384 - y!)
            pro_hrdt_frames = [
                (950, 100.0, 284.0, 0),
                (1000, 100.0, 284.0, 4),
                (1030, 100.0, 284.0, 0),  # 20ms real
                (1450, 300.0, 284.0, 0),
                (1500, 300.0, 284.0, 8),
                (1530, 300.0, 284.0, 0),
                # Obj 2 at (250, 80) -> HR (250, 304) at t_bm=2000; tap at +15ms bm (+10ms real)
                (1940, 250.0, 250.0, 0),
                (1970, 250.0, 304.0, 0),
                (2015, 250.0, 304.0, 4),
                (2045, 250.0, 304.0, 0),
                (2075, 250.0, 350.0, 0),
            ]
            (osu_dir / "Replays" / "mrekk_hrdt.osr").write_bytes(
                _build_osr(
                    {
                        "beatmap_md5": "md5_ghost_01",
                        "player": "mrekk",
                        "replay_md5": "rep_pro_hrdt",
                        "mods": oa.MOD_HR | oa.MOD_DT,
                        "n300": 3,
                        "n100": 0,
                        "n50": 0,
                        "nmiss": 0,
                        "max_combo": 3,
                        "timestamp_ticks": _iso_to_windows_ticks(2026, 2, 10, 15, 0),
                    },
                    pro_hrdt_frames,
                )
            )

            service = cs.CoachService(
                osu_dir=osu_dir,
                preload=2,
                watch=False,
                manifest_path=tmp_path / "manifest.json",
                cache_path=tmp_path / "cache.json",
                upload_dir=upload_dir,
            )
            server = cs.CoachHTTPServer(service, host="127.0.0.1", port=0)
            server.start(initialize=True)
            base = f"http://127.0.0.1:{server.port}"

            try:
                sc1, state1 = _http_json(f"{base}/api/state")
                self.assertEqual(sc1, 200)
                self.assertEqual(state1["primary_player"], "CoachTester")
                self.assertEqual(len(state1["replays"]), 2)
                self.assertEqual(len(state1["pro_replays"]), 1)
                self.assertEqual(state1["pro_replays"][0]["id"], "rep_pro_hrdt")
                self.assertTrue(state1["pro_replays"][0]["is_pro_ref"])
                self.assertTrue(
                    any(
                        p["user_replay_id"] == "rep_user_main" and p["pro_replay_id"] == "rep_pro_hrdt"
                        for p in state1["same_map_pairs"]
                    )
                )

                # 3) Ghost X-Ray overlay with cross-HR coordinate alignment & DT time scaling
                mc, miss_res = _http_json(f"{base}/api/replay/rep_user_main/miss/0")
                self.assertEqual(mc, 200)
                self.assertEqual(len(miss_res["available_ghosts"]), 1)
                ghost = miss_res["ghost"]
                self.assertIsNotNone(ghost)
                self.assertEqual(ghost["player"], "mrekk")
                self.assertAlmostEqual(ghost["hit_err_ms"], 10.0, delta=0.1)
                self.assertIsNotNone(ghost["cursor_entry_ms"])
                self.assertIsNotNone(ghost["cursor_exit_ms"])
                self.assertLess(ghost["cursor_entry_ms"], 0.0)
                self.assertGreater(ghost["cursor_exit_ms"], 0.0)
                self.assertTrue(
                    any(abs(fr["dt_ms"] - 10.0) < 0.2 and abs(fr["y"] - 80.0) < 0.1 and fr["k1"] for fr in ghost["frames"])
                )
                self.assertEqual(len(ghost["taps_window"]), 1)
                self.assertAlmostEqual(ghost["taps_window"][0]["dt_ms"], 10.0, delta=0.1)
                self.assertAlmostEqual(ghost["taps_window"][0]["x"], 250.0, delta=0.1)
                self.assertAlmostEqual(ghost["taps_window"][0]["y"], 80.0, delta=0.1)

                mc_none, miss_none = _http_json(f"{base}/api/replay/rep_user_main/miss/0?ghost_id=none")
                self.assertEqual(mc_none, 200)
                self.assertIsNone(miss_none["ghost"])
                self.assertEqual(len(miss_none["available_ghosts"]), 1)

                # 4) GET /api/compare
                cc, cmp_res = _http_json(f"{base}/api/compare?user_id=rep_user_main&pro_id=rep_pro_hrdt")
                self.assertEqual(cc, 200)
                self.assertTrue(cmp_res["same_map"])
                self.assertEqual(len(cmp_res["takeaways"]), 3)
                metric_map = {m["key"]: m for m in cmp_res["metrics"]}
                self.assertEqual(metric_map["nmiss"]["delta"], 1)
                self.assertEqual(metric_map["nmiss"]["better"], "pro")
                self.assertIn("cursor_dwell_median_ms", metric_map)
                self.assertIn("tap_dwell_position_pct", metric_map)
                self.assertIn("hold_asymmetry_ms", metric_map)

                cc_404, _ = _http_json(f"{base}/api/compare?user_id=rep_user_main&pro_id=missing_id")
                self.assertEqual(cc_404, 404)

                # 5) POST /api/replays/upload (invalid + valid pro replay -> isolated from personal stats!)
                bad_c, _ = _http_json(
                    f"{base}/api/replays/upload",
                    method="POST",
                    body={"filename": "bad.osr", "data_b64": base64.b64encode(b"not_osr").decode("ascii")},
                )
                self.assertEqual(bad_c, 400)

                pro_upload_frames = [
                    (960, 100.0, 100.0, 0),
                    (1000, 100.0, 100.0, 4),
                    (1015, 100.0, 100.0, 4 | 8),  # heavy mash/overlap!
                    (1090, 100.0, 100.0, 0),      # 90ms hold creep!
                    (1500, 300.0, 100.0, 4),
                    (1515, 300.0, 100.0, 4 | 8),
                    (1590, 300.0, 100.0, 0),
                    (2000, 250.0, 80.0, 4),
                    (2090, 250.0, 80.0, 0),
                ]
                upload_bytes = _build_osr(
                    {
                        "beatmap_md5": "md5_ghost_01",
                        "player": "whitecat",
                        "replay_md5": "rep_pro_upload",
                        "mods": 0,
                        "n300": 3,
                        "nmiss": 0,
                        "timestamp_ticks": _iso_to_windows_ticks(2026, 2, 10, 16, 0),
                    },
                    pro_upload_frames,
                )
                uc, up_res = _http_json(
                    f"{base}/api/replays/upload",
                    method="POST",
                    body={
                        "filename": "../../whitecat_play.osr",
                        "data_b64": base64.b64encode(upload_bytes).decode("ascii"),
                    },
                )
                self.assertEqual(uc, 200)
                self.assertEqual(up_res["status"], "ok")
                self.assertTrue(up_res["replay"]["is_pro_ref"])
                saved_files = list(upload_dir.glob("*.osr"))
                self.assertEqual(len(saved_files), 1)
                self.assertEqual(saved_files[0].name, "whitecat_play.osr")

                # Pro upload appears in state immediately & does NOT affect personal stats
                sc2, state2 = _http_json(f"{base}/api/state")
                self.assertEqual(sc2, 200)
                self.assertEqual(len(state2["pro_replays"]), 2)
                self.assertEqual(len(state2["replays"]), 2)
                self.assertEqual(state2["fatigue"], state1["fatigue"])
                self.assertEqual(state2["rolling_drunkdeer"], state1["rolling_drunkdeer"])
                self.assertEqual(state2["training"], state1["training"])

                # Rescan preserves upload_dir + Replays/ pro replays alongside preload=2 Data/r
                rsc, _ = _http_json(f"{base}/api/rescan", method="POST", body={})
                self.assertEqual(rsc, 200)
                _, state3 = _http_json(f"{base}/api/state")
                self.assertEqual(len(state3["pro_replays"]), 2)
                self.assertEqual(len(state3["replays"]), 2)
            finally:
                server.stop()

    def test_singletap_gallop_suppression_and_next_action(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            # 240 BPM NM map: beat_ms = 250ms, 1/2 jump = 125ms, 1/4 burst = 62.5ms
            # Mix K1 singletapped 1/2 jumps (including 2-note 1/4 doubles & burst entry/exit K2 taps)
            # plus a brief K1/K2 1/4 burst and 1 stray switch bounce (<0.5% rate).
            hit_objects: list[str] = []
            frames: list[tuple[int, float, float, int]] = [(0, 100.0, 100.0, 0)]
            t_cur = 1000
            n_hits = 0

            # Block 1: 40 singletapped 1/2 jumps (90% K1, occasional K2 exit/double at 62ms+125ms)
            for i in range(40):
                x = 120 if i % 2 == 0 else 360
                hit_objects.append(f"{x},150,{t_cur},1,0,0:0:0:0:")
                n_hits += 1
                key = 8 if i in (10, 22, 34) else 4
                frames.append((t_cur - 15, float(x), 150.0, 0))
                frames.append((t_cur, float(x), 150.0, key))
                frames.append((t_cur + 35, float(x), 150.0, 0))
                if i == 22:
                    # 2-note 1/4 double right before next jump (would cause fake ~60ms gallop in old logic)
                    t_cur += 62
                    hit_objects.append(f"{x + 20},150,{t_cur},1,0,0:0:0:0:")
                    n_hits += 1
                    frames.append((t_cur, float(x + 20), 150.0, 4))
                    frames.append((t_cur + 30, float(x + 20), 150.0, 0))
                t_cur += 125

            # Jump-only portion first check: clone map/frames before burst
            jump_only_osu = tmp_path / "jumponly.osu"
            jump_only_osu.write_text(
                _build_osu_text(
                    cs=4.0, od=8.0, ar=9.0,
                    timing_points=[(0.0, 250.0, 1)],
                    hit_objects=list(hit_objects),
                ),
                encoding="utf-8",
            )
            jump_only_map = oa.parse_osu_file(jump_only_osu)
            bmap_entry = oa.BeatmapEntry(
                artist="Artist", artist_unicode="Artist",
                title="Singletap Test", title_unicode="Singletap Test",
                creator="Mapper", difficulty="240BPM",
                audio_filename="audio.mp3", md5_hash="md5_st_01",
                osu_filename="singletap.osu", ranked_status=4,
                n_circles=n_hits, n_sliders=0, n_spinners=0, last_mod_time=0,
                ar=9.0, cs=4.0, hp=6.0, od=8.0, slider_velocity=1.6,
                std_sr={0: 7.4}, drain_time=30, total_time=30000, preview_time=0,
                timing_points=[], beatmap_id=1, beatmapset_id=1, thread_id=0,
                gameplay_mode=0, song_source="", song_tags="",
                folder_name="ST", primary_bpm=240.0,
            )
            jo_osr = tmp_path / "jumponly.osr"
            jo_osr.write_bytes(
                _build_osr({"beatmap_md5": "md5_st_01", "replay_md5": "rep_jo_01", "n300": n_hits}, frames)
            )
            res_jo = ce.analyze_replay_deep(oa.parse_osr(jo_osr), bmap_entry, jump_only_map, osu_path=jump_only_osu)
            self.assertIsNone(res_jo["jump_gallop_ms"])
            self.assertIsNone(res_jo["actual_burst_bpm"])

            # Add 200 more clean K1 jumps so total represses > 240, plus 1 single switch bounce (<0.5% rate)
            # and a 6-note 240 BPM (62.5ms) alternating burst
            t_cur += 250
            for i in range(6):
                x = 200 + i * 20
                hit_objects.append(f"{x},220,{t_cur},1,0,0:0:0:0:")
                n_hits += 1
                key = 4 if i % 2 == 0 else 8
                frames.append((t_cur, float(x), 220.0, key))
                frames.append((t_cur + 25, float(x), 220.0, 0))
                t_cur += 62 if i % 2 == 0 else 63
            t_cur += 125

            for i in range(200):
                x = 120 if i % 2 == 0 else 360
                hit_objects.append(f"{x},150,{t_cur},1,0,0:0:0:0:")
                n_hits += 1
                frames.append((t_cur - 15, float(x), 150.0, 0))
                frames.append((t_cur, float(x), 150.0, 4))
                frames.append((t_cur + 35, float(x), 150.0, 0))
                if i == 50:
                    # 1 incidental switch bounce (<0.5% across ~250 represses)
                    frames.append((t_cur + 50, float(x), 150.0, 4))
                    frames.append((t_cur + 75, float(x), 150.0, 0))
                t_cur += 125

            st_osu = tmp_path / "singletap.osu"
            st_osu.write_text(
                _build_osu_text(
                    cs=4.0, od=8.0, ar=9.0,
                    timing_points=[(0.0, 250.0, 1)],
                    hit_objects=hit_objects,
                ),
                encoding="utf-8",
            )
            st_osr = tmp_path / "singletap.osr"
            st_osr.write_bytes(
                _build_osr({"beatmap_md5": "md5_st_01", "replay_md5": "rep_st_01", "n300": n_hits}, frames)
            )
            res_st = ce.analyze_replay_deep(
                oa.parse_osr(st_osr), bmap_entry, oa.parse_osu_file(st_osu), osu_path=st_osu
            )
            self.assertIsNone(res_st["jump_gallop_ms"])
            self.assertIsNotNone(res_st["actual_burst_bpm"])
            self.assertAlmostEqual(res_st["actual_burst_bpm"], 240.0, delta=10.0)
            self.assertLess(res_st["switch_bounce_pct"], 0.5)
            self.assertEqual(res_st["drunkdeer_advice"]["status"], "GOOD")

            # Verify tiny (<0.5%) bounce rate never triggers TUNE even if count >= 5 across long session
            dd_clean = ce._compute_drunkdeer_advice(
                hold_ms_k1_median=35.0, hold_ms_k2_median=35.2,
                key_overlap_pct=5.0, double_tap_mash_pct=0.0,
                switch_bounce_count=5, switch_bounce_pct=0.2,
                k1_k2_err_delta_ms=0.3, jump_gallop_ms=None, stream_gallop_ms=None,
            )
            self.assertEqual(dd_clean["status"], "GOOD")

            # Verify all 6 compute_next_action priorities
            plan = {
                "phases": [
                    {"phase": 2, "passed": False, "recommended_maps": [{"title": "Target P2", "difficulty": "Insane", "sr": 7.6, "mod": "DT"}]},
                    {"phase": 3, "passed": False, "recommended_maps": [{"title": "Burst P3", "difficulty": "Extra", "sr": 7.1, "mod": "NM"}]},
                    {"phase": 4, "passed": False, "recommended_maps": [{"title": "Boss P4", "difficulty": "Final", "sr": 8.8, "mod": "DT"}]},
                ]
            }
            fresh_fat = {"level": "FRESH", "score": 10, "total_session_taps": 800, "deltas": {"hold_ms_delta": 0.0}}

            # 1. rest
            act_rest = ce.compute_next_action(
                {"id": "r1", "mods": 0, "nmiss": 2},
                {"level": "REST_NOW", "score": 82, "total_session_taps": 9500, "deltas": {"hold_ms_delta": 15.0}},
                plan, [],
            )
            self.assertEqual(act_rest["priority"], "rest")
            self.assertEqual(act_rest["tone"], "red")
            self.assertEqual(act_rest["cta_type"], "rest")

            # 2. drop_nf
            act_nf = ce.compute_next_action(
                {"id": "r2", "mods": oa.MOD_NF | oa.MOD_DT, "nmiss": 30, "acc": 91.0},
                fresh_fat, plan, [],
            )
            self.assertEqual(act_nf["priority"], "drop_nf")
            self.assertEqual(act_nf["tone"], "yellow")
            self.assertEqual(act_nf["cta_type"], "copy_map")
            self.assertEqual(act_nf["cta_payload"]["title"], "Target P2")

            # 3. slice_choke
            act_slice = ce.compute_next_action(
                {
                    "id": "r3", "mods": 0, "nmiss": 10, "acc": 97.2, "osu_path": str(st_osu),
                    "choke_clusters": [{"start_ms": 158000, "end_ms": 180000, "miss_count": 6}],
                    "miss_breakdown": {"AFTER_LEAVING": 2, "total": 10},
                },
                fresh_fat, plan, [],
            )
            self.assertEqual(act_slice["priority"], "slice_choke")
            self.assertEqual(act_slice["tone"], "yellow")
            self.assertEqual(act_slice["cta_type"], "slice")
            self.assertEqual(act_slice["cta_payload"]["rates"], [0.88, 0.94, 1.0])

            # 4. finish_circles
            act_fc_circ = ce.compute_next_action(
                {
                    "id": "r4", "mods": 0, "nmiss": 10, "acc": 96.5, "osu_path": None,
                    "choke_clusters": [],
                    "miss_breakdown": {"AFTER_LEAVING": 6, "TRUE_AIM_CLOSE": 4, "total": 10},
                    "misses": [
                        {"index": 0, "miss_class": "TRUE_AIM_CLOSE"},
                        {"index": 1, "miss_class": "AFTER_LEAVING"},
                    ],
                },
                fresh_fat, plan, [],
            )
            self.assertEqual(act_fc_circ["priority"], "finish_circles")
            self.assertEqual(act_fc_circ["tone"], "yellow")
            self.assertEqual(act_fc_circ["cta_type"], "watch_miss")
            self.assertEqual(act_fc_circ["cta_payload"]["miss_index"], 1)

            # 5. clean_bursts
            act_burst = ce.compute_next_action(
                {
                    "id": "r5", "mods": 0, "nmiss": 3, "acc": 97.5,
                    "miss_breakdown": {"AFTER_LEAVING": 1, "total": 3},
                    "ur_stream": 182.0, "double_tap_mash_pct": 4.2,
                },
                fresh_fat, plan, [],
            )
            self.assertEqual(act_burst["priority"], "clean_bursts")
            self.assertEqual(act_burst["tone"], "yellow")
            self.assertEqual(act_burst["cta_type"], "copy_map")
            self.assertEqual(act_burst["cta_payload"]["title"], "Burst P3")

            # 6. push_fc
            act_push = ce.compute_next_action(
                {
                    "id": "r6", "mods": 0, "nmiss": 1, "acc": 99.1,
                    "miss_breakdown": {"TRUE_AIM_CLOSE": 1, "total": 1},
                    "ur_overall": 92.0, "ur_stream": 120.0, "double_tap_mash_pct": 0.4,
                },
                fresh_fat, plan, [],
            )
            self.assertEqual(act_push["priority"], "push_fc")
            self.assertEqual(act_push["tone"], "green")
            self.assertEqual(act_push["cta_type"], "copy_map")
            self.assertEqual(act_push["cta_payload"]["title"], "Target P2")


if __name__ == "__main__":
    unittest.main()
