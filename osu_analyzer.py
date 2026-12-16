"""Zero-dependency osu! stable library, score, and replay analyzer."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
import json
import lzma
import math
import os
from pathlib import Path
import statistics
import struct
import sys
from typing import Any


WINDOWS_EPOCH_TICKS = 621355968000000000
TICKS_PER_SECOND = 10_000_000
MAX_WINDOWS_TICKS = 3155378975999999999  # 9999-12-31T23:59:59.9999999Z

MOD_NF = 1 << 0
MOD_EZ = 1 << 1
MOD_TD = 1 << 2
MOD_HD = 1 << 3
MOD_HR = 1 << 4
MOD_SD = 1 << 5
MOD_DT = 1 << 6
MOD_RX = 1 << 7
MOD_HT = 1 << 8
MOD_NC = 1 << 9
MOD_FL = 1 << 10
MOD_AT = 1 << 11
MOD_SO = 1 << 12
MOD_AP = 1 << 13
MOD_PF = 1 << 14
MOD_TARGET = 1 << 23
MOD_V2 = 1 << 29

SR_DIFF_MODS_MASK = MOD_EZ | MOD_HR | MOD_DT | MOD_HT | MOD_FL

MOD_LABELS = [
    (MOD_EZ, "EZ"),
    (MOD_NF, "NF"),
    (MOD_HT, "HT"),
    (MOD_HR, "HR"),
    (MOD_PF, "PF"),
    (MOD_SD, "SD"),
    (MOD_NC, "NC"),
    (MOD_DT, "DT"),
    (MOD_HD, "HD"),
    (MOD_FL, "FL"),
    (MOD_RX, "RX"),
    (MOD_AP, "AP"),
    (MOD_SO, "SO"),
    (MOD_AT, "AT"),
    (MOD_TD, "TD"),
    (MOD_V2, "V2"),
]


class BinaryReader:
    """Sequential little-endian binary reader for osu! file formats."""

    __slots__ = ("_data", "_mv", "_pos", "_len")

    def __init__(self, data: bytes) -> None:
        self._data = data
        self._mv = memoryview(data)
        self._pos = 0
        self._len = len(data)

    def remaining(self) -> int:
        return self._len - self._pos

    def _ensure(self, n: int) -> None:
        if self._pos + n > self._len:
            raise EOFError(
                f"Unexpected EOF at offset {self._pos}: needed {n} bytes, have {self._len - self._pos}"
            )

    def read_bytes(self, n: int) -> bytes:
        if n < 0:
            raise ValueError(f"Negative read length: {n}")
        self._ensure(n)
        out = self._data[self._pos : self._pos + n]
        self._pos += n
        return out

    def skip(self, n: int) -> None:
        if n < 0:
            raise ValueError(f"Negative skip length: {n}")
        self._ensure(n)
        self._pos += n

    def read_byte(self) -> int:
        self._ensure(1)
        val = self._data[self._pos]
        self._pos += 1
        return val

    def read_bool(self) -> bool:
        return self.read_byte() != 0

    def read_i16(self) -> int:
        self._ensure(2)
        val = struct.unpack_from("<h", self._mv, self._pos)[0]
        self._pos += 2
        return val

    def read_u16(self) -> int:
        self._ensure(2)
        val = struct.unpack_from("<H", self._mv, self._pos)[0]
        self._pos += 2
        return val

    def read_i32(self) -> int:
        self._ensure(4)
        val = struct.unpack_from("<i", self._mv, self._pos)[0]
        self._pos += 4
        return val

    def read_i64(self) -> int:
        self._ensure(8)
        val = struct.unpack_from("<q", self._mv, self._pos)[0]
        self._pos += 8
        return val

    def read_f32(self) -> float:
        self._ensure(4)
        val = struct.unpack_from("<f", self._mv, self._pos)[0]
        self._pos += 4
        return val

    def read_f64(self) -> float:
        self._ensure(8)
        val = struct.unpack_from("<d", self._mv, self._pos)[0]
        self._pos += 8
        return val

    def read_uleb128(self) -> int:
        result = 0
        shift = 0
        while True:
            byte = self.read_byte()
            result |= (byte & 0x7F) << shift
            if (byte & 0x80) == 0:
                return result
            shift += 7
            if shift > 63:
                raise ValueError("ULEB128 integer overflow")

    def read_osu_string(self) -> str:
        marker = self.read_byte()
        if marker == 0x00:
            return ""
        if marker != 0x0B:
            raise ValueError(f"Invalid osu! string marker 0x{marker:02x} at offset {self._pos - 1}")
        length = self.read_uleb128()
        raw = self.read_bytes(length)
        return raw.decode("utf-8", errors="replace")


@dataclass(slots=True)
class TimingPoint:
    bpm_ms: float
    offset: float
    uninherited: bool


@dataclass(slots=True)
class BeatmapEntry:
    artist: str
    artist_unicode: str
    title: str
    title_unicode: str
    creator: str
    difficulty: str
    audio_filename: str
    md5_hash: str
    osu_filename: str
    ranked_status: int
    n_circles: int
    n_sliders: int
    n_spinners: int
    last_mod_time: int
    ar: float
    cs: float
    hp: float
    od: float
    slider_velocity: float
    std_sr: dict[int, float]
    drain_time: int
    total_time: int
    preview_time: int
    timing_points: list[TimingPoint]
    beatmap_id: int
    beatmapset_id: int
    thread_id: int
    gameplay_mode: int
    song_source: str
    song_tags: str
    folder_name: str
    primary_bpm: float | None


@dataclass(slots=True)
class ScoreEntry:
    mode: int
    version: int
    beatmap_md5: str
    player: str
    replay_md5: str
    n300: int
    n100: int
    n50: int
    ngeki: int
    nkatu: int
    nmiss: int
    total_score: int
    max_combo: int
    perfect: bool
    mods: int
    timestamp_ticks: int
    timestamp_utc: str | None
    online_score_id: int
    target_practice_acc: float | None = None


@dataclass(slots=True)
class CollectionEntry:
    name: str
    md5s: list[str]


@dataclass(slots=True)
class ReplayFrame:
    delta_ms: int
    x: float
    y: float
    keys: int


@dataclass(slots=True)
class ReplayData:
    path: str
    mode: int
    version: int
    beatmap_md5: str
    player: str
    replay_md5: str
    n300: int
    n100: int
    n50: int
    ngeki: int
    nkatu: int
    nmiss: int
    total_score: int
    max_combo: int
    perfect: bool
    mods: int
    timestamp_ticks: int
    timestamp_utc: str | None
    frames: list[ReplayFrame]
    online_score_id: int | None = None
    target_practice_acc: float | None = None


@dataclass(slots=True)
class HitObject:
    x: float
    y: float
    time: float
    obj_type: int

    @property
    def is_circle(self) -> bool:
        return bool(self.obj_type & 1)

    @property
    def is_slider(self) -> bool:
        return bool(self.obj_type & 2)


@dataclass(slots=True)
class OsuBeatmap:
    cs: float
    od: float
    ar: float
    hp: float
    timing_points: list[TimingPoint]
    hit_objects: list[HitObject]


def ticks_to_iso(ticks: int) -> str | None:
    """Convert Windows ticks (100ns since 0001-01-01) to ISO-8601 UTC string."""
    if ticks <= 0 or ticks > MAX_WINDOWS_TICKS:
        return None
    try:
        dt = datetime(1, 1, 1, tzinfo=timezone.utc) + timedelta(microseconds=ticks // 10)
        return dt.strftime("%Y-%m-%dT%H:%M:%SZ")
    except OverflowError:
        return None


def mods_to_str(mods: int) -> str:
    """Format an osu! standard mod bitmask into canonical short string."""
    if mods == 0:
        return "NM"
    parts: list[str] = []
    for bit, label in MOD_LABELS:
        if not (mods & bit):
            continue
        if bit == MOD_DT and (mods & MOD_NC):
            continue
        if bit == MOD_SD and (mods & MOD_PF):
            continue
        parts.append(label)
    return "".join(parts) if parts else f"0x{mods:x}"


def clock_rate_from_mods(mods: int) -> float:
    """Return playback clock multiplier from mods bitmask."""
    if mods & (MOD_DT | MOD_NC):
        return 1.5
    if mods & MOD_HT:
        return 0.75
    return 1.0


def calc_accuracy(n300: int, n100: int, n50: int, nmiss: int) -> float:
    """Compute osu! standard accuracy percentage."""
    total = n300 + n100 + n50 + nmiss
    if total <= 0:
        return 0.0
    return (300.0 * n300 + 100.0 * n100 + 50.0 * n50) / (300.0 * total) * 100.0


def lookup_sr(std_sr: dict[int, float], mods: int) -> float | None:
    """Look up osu! standard star rating for a mod combination."""
    if not std_sr:
        return None
    diff_mods = mods & SR_DIFF_MODS_MASK
    if mods & MOD_NC:
        diff_mods |= MOD_DT
    if diff_mods in std_sr:
        return std_sr[diff_mods]
    without_fl = diff_mods & ~MOD_FL
    if without_fl in std_sr:
        return std_sr[without_fl]
    if 0 in std_sr:
        return std_sr[0]
    return next(iter(std_sr.values()))


def compute_primary_bpm(timing_points: list[TimingPoint], total_time_ms: int) -> float | None:
    """Compute primary BPM from uninherited timing points by longest active duration."""
    uninherited = [tp for tp in timing_points if tp.uninherited and tp.bpm_ms > 0.0 and math.isfinite(tp.bpm_ms)]
    if not uninherited:
        return None
    if len(uninherited) == 1:
        return 60000.0 / uninherited[0].bpm_ms

    uninherited.sort(key=lambda tp: tp.offset)
    end_time = float(total_time_ms) if total_time_ms > 0 else uninherited[-1].offset + 1000.0
    if end_time < uninherited[-1].offset:
        end_time = uninherited[-1].offset + 1000.0

    durations_by_bpm_ms: dict[float, float] = defaultdict(float)
    for idx, tp in enumerate(uninherited):
        next_offset = uninherited[idx + 1].offset if idx + 1 < len(uninherited) else end_time
        dur = max(0.0, next_offset - tp.offset)
        durations_by_bpm_ms[round(tp.bpm_ms, 6)] += dur

    best_bpm_ms, best_dur = max(durations_by_bpm_ms.items(), key=lambda kv: kv[1])
    if best_dur <= 0.0:
        med_bpm_ms = statistics.median(tp.bpm_ms for tp in uninherited)
        return 60000.0 / med_bpm_ms if med_bpm_ms > 0 else None
    return 60000.0 / best_bpm_ms


def percentile(values: list[float], q: float) -> float | None:
    """Linear-interpolated percentile (q in [0, 100]) safe for 1-element lists."""
    if not values:
        return None
    s = sorted(values)
    if len(s) == 1:
        return float(s[0])
    pos = (len(s) - 1) * (q / 100.0)
    lo = int(math.floor(pos))
    hi = int(math.ceil(pos))
    if lo == hi:
        return float(s[lo])
    frac = pos - lo
    return float(s[lo] + (s[hi] - s[lo]) * frac)


def _round_opt(val: float | None, digits: int = 3) -> float | None:
    if val is None or not math.isfinite(val):
        return None
    return round(val, digits)


def _median_opt(values: list[float]) -> float | None:
    if not values:
        return None
    return float(statistics.median(values))


def _mean_opt(values: list[float]) -> float | None:
    if not values:
        return None
    return float(statistics.fmean(values))


def eff_bpm_bucket(eff_bpm: float | None) -> str | None:
    if eff_bpm is None or not math.isfinite(eff_bpm) or eff_bpm <= 0:
        return None
    if eff_bpm < 170.0:
        return "<170"
    if eff_bpm < 200.0:
        return "170-200"
    if eff_bpm < 230.0:
        return "200-230"
    return "230+"


def parse_osu_db(path: Path) -> tuple[dict[str, Any], list[BeatmapEntry]]:
    """Parse osu!.db supporting versions 2014 through 20261118+."""
    reader = BinaryReader(path.read_bytes())
    version = reader.read_i32()
    folder_count = reader.read_i32()
    account_unlocked = reader.read_bool()
    unlock_date = reader.read_i64()
    player_name = reader.read_osu_string()
    num_beatmaps = reader.read_i32()

    beatmaps: list[BeatmapEntry] = []
    for _ in range(max(0, num_beatmaps)):
        if version < 20191106:
            _entry_size = reader.read_i32()

        artist = reader.read_osu_string()
        artist_unicode = reader.read_osu_string()
        title = reader.read_osu_string()
        title_unicode = reader.read_osu_string()
        creator = reader.read_osu_string()
        difficulty = reader.read_osu_string()
        audio_filename = reader.read_osu_string()
        md5_hash = reader.read_osu_string().lower()
        osu_filename = reader.read_osu_string()

        ranked_status = reader.read_byte()
        n_circles = reader.read_u16()
        n_sliders = reader.read_u16()
        n_spinners = reader.read_u16()
        last_mod_time = reader.read_i64()

        if version >= 20140609:
            ar = reader.read_f32()
            cs = reader.read_f32()
            hp = reader.read_f32()
            od = reader.read_f32()
        else:
            ar = float(reader.read_byte())
            cs = float(reader.read_byte())
            hp = float(reader.read_byte())
            od = float(reader.read_byte())

        slider_velocity = reader.read_f64()

        std_sr: dict[int, float] = {}
        if version >= 20140609:
            for mode_idx in range(4):
                count = reader.read_i32()
                for _pair in range(max(0, count)):
                    key_type = reader.read_byte()
                    if key_type != 0x08:
                        raise ValueError(f"Unexpected SR dict key_type 0x{key_type:02x}")
                    mod_key = reader.read_i32()
                    val_type = reader.read_byte()
                    if val_type == 0x0C:
                        sr_val = reader.read_f32()
                    elif val_type == 0x0D:
                        sr_val = reader.read_f64()
                    else:
                        raise ValueError(f"Unexpected SR dict val_type 0x{val_type:02x}")
                    if mode_idx == 0 and math.isfinite(sr_val):
                        std_sr[mod_key] = float(sr_val)

        drain_time = reader.read_i32()
        total_time = reader.read_i32()
        preview_time = reader.read_i32()

        tp_count = reader.read_i32()
        timing_points: list[TimingPoint] = []
        for _tp in range(max(0, tp_count)):
            bpm_ms = reader.read_f64()
            offset = reader.read_f64()
            uninherited = reader.read_bool()
            timing_points.append(TimingPoint(bpm_ms=bpm_ms, offset=offset, uninherited=uninherited))

        beatmap_id = reader.read_i32()
        beatmapset_id = reader.read_i32()
        thread_id = reader.read_i32()
        _grades = reader.read_bytes(4)
        _local_offset = reader.read_i16()
        _stack_leniency = reader.read_f32()
        gameplay_mode = reader.read_byte()
        song_source = reader.read_osu_string()
        song_tags = reader.read_osu_string()
        _online_offset = reader.read_i16()
        _font = reader.read_osu_string()
        _unplayed = reader.read_bool()
        _last_played = reader.read_i64()
        _is_osz2 = reader.read_bool()
        folder_name = reader.read_osu_string()
        _last_checked = reader.read_i64()
        _ignore_flags = reader.read_bytes(5)
        if version < 20140609:
            _unknown_short = reader.read_i16()
        _last_mod_int = reader.read_i32()
        _mania_scroll = reader.read_byte()

        primary_bpm = compute_primary_bpm(timing_points, total_time)
        beatmaps.append(
            BeatmapEntry(
                artist=artist,
                artist_unicode=artist_unicode,
                title=title,
                title_unicode=title_unicode,
                creator=creator,
                difficulty=difficulty,
                audio_filename=audio_filename,
                md5_hash=md5_hash,
                osu_filename=osu_filename,
                ranked_status=ranked_status,
                n_circles=n_circles,
                n_sliders=n_sliders,
                n_spinners=n_spinners,
                last_mod_time=last_mod_time,
                ar=ar,
                cs=cs,
                hp=hp,
                od=od,
                slider_velocity=slider_velocity,
                std_sr=std_sr,
                drain_time=drain_time,
                total_time=total_time,
                preview_time=preview_time,
                timing_points=timing_points,
                beatmap_id=beatmap_id,
                beatmapset_id=beatmapset_id,
                thread_id=thread_id,
                gameplay_mode=gameplay_mode,
                song_source=song_source,
                song_tags=song_tags,
                folder_name=folder_name,
                primary_bpm=primary_bpm,
            )
        )

    header = {
        "version": version,
        "folder_count": folder_count,
        "account_unlocked": account_unlocked,
        "unlock_date_utc": ticks_to_iso(unlock_date),
        "player_name": player_name,
        "num_beatmaps": num_beatmaps,
    }
    return header, beatmaps


def _read_score_fields(reader: BinaryReader, decompress_replay: bool) -> tuple[ScoreEntry, bytes | None]:
    mode = reader.read_byte()
    version = reader.read_i32()
    beatmap_md5 = reader.read_osu_string().lower()
    player = reader.read_osu_string()
    replay_md5 = reader.read_osu_string().lower()
    n300 = reader.read_u16()
    n100 = reader.read_u16()
    n50 = reader.read_u16()
    ngeki = reader.read_u16()
    nkatu = reader.read_u16()
    nmiss = reader.read_u16()
    total_score = reader.read_i32()
    max_combo = reader.read_u16()
    perfect = reader.read_bool()
    mods = reader.read_i32()
    _hp_graph = reader.read_osu_string()
    timestamp_ticks = reader.read_i64()
    compressed_len = reader.read_i32()

    replay_bytes: bytes | None = None
    if compressed_len > 0:
        if decompress_replay:
            replay_bytes = reader.read_bytes(compressed_len)
        else:
            reader.skip(compressed_len)

    online_score_id = 0
    if reader.remaining() >= 8:
        online_score_id = reader.read_i64()

    target_acc: float | None = None
    if (mods & MOD_TARGET) and reader.remaining() >= 8:
        target_acc = reader.read_f64()

    entry = ScoreEntry(
        mode=mode,
        version=version,
        beatmap_md5=beatmap_md5,
        player=player,
        replay_md5=replay_md5,
        n300=n300,
        n100=n100,
        n50=n50,
        ngeki=ngeki,
        nkatu=nkatu,
        nmiss=nmiss,
        total_score=total_score,
        max_combo=max_combo,
        perfect=perfect,
        mods=mods,
        timestamp_ticks=timestamp_ticks,
        timestamp_utc=ticks_to_iso(timestamp_ticks),
        online_score_id=online_score_id,
        target_practice_acc=target_acc,
    )
    return entry, replay_bytes


def parse_scores_db(path: Path) -> tuple[int, list[ScoreEntry]]:
    """Parse scores.db into a flat list of ScoreEntry objects."""
    reader = BinaryReader(path.read_bytes())
    version = reader.read_i32()
    num_beatmaps = reader.read_i32()

    scores: list[ScoreEntry] = []
    for _ in range(max(0, num_beatmaps)):
        _map_md5 = reader.read_osu_string()
        num_scores = reader.read_i32()
        for _s in range(max(0, num_scores)):
            entry, _ = _read_score_fields(reader, decompress_replay=False)
            scores.append(entry)

    return version, scores


def parse_collection_db(path: Path) -> tuple[int, list[CollectionEntry]]:
    """Parse collection.db."""
    reader = BinaryReader(path.read_bytes())
    version = reader.read_i32()
    num_collections = reader.read_i32()
    collections: list[CollectionEntry] = []
    for _ in range(max(0, num_collections)):
        name = reader.read_osu_string()
        num_md5s = reader.read_i32()
        md5s = [reader.read_osu_string().lower() for _ in range(max(0, num_md5s))]
        collections.append(CollectionEntry(name=name, md5s=md5s))
    return version, collections


def parse_osr(path: Path) -> ReplayData:
    """Parse an .osr replay file including LZMA-compressed cursor/key frames."""
    reader = BinaryReader(path.read_bytes())
    entry, compressed = _read_score_fields(reader, decompress_replay=True)

    frames: list[ReplayFrame] = []
    if compressed:
        decompressed = lzma.decompress(compressed).decode("ascii", errors="replace")
        for chunk in decompressed.split(","):
            chunk = chunk.strip()
            if not chunk:
                continue
            parts = chunk.split("|")
            if len(parts) < 4:
                continue
            w = int(parts[0])
            x = float(parts[1])
            y = float(parts[2])
            z = int(parts[3])
            frames.append(ReplayFrame(delta_ms=w, x=x, y=y, keys=z))

    return ReplayData(
        path=str(path),
        mode=entry.mode,
        version=entry.version,
        beatmap_md5=entry.beatmap_md5,
        player=entry.player,
        replay_md5=entry.replay_md5,
        n300=entry.n300,
        n100=entry.n100,
        n50=entry.n50,
        ngeki=entry.ngeki,
        nkatu=entry.nkatu,
        nmiss=entry.nmiss,
        total_score=entry.total_score,
        max_combo=entry.max_combo,
        perfect=entry.perfect,
        mods=entry.mods,
        timestamp_ticks=entry.timestamp_ticks,
        timestamp_utc=entry.timestamp_utc,
        frames=frames,
        online_score_id=entry.online_score_id,
        target_practice_acc=entry.target_practice_acc,
    )


def parse_osu_file(path: Path) -> OsuBeatmap:
    """Parse an osu! standard .osu beatmap file."""
    text = path.read_text(encoding="utf-8-sig", errors="replace")
    section = ""
    cs = 4.0
    od = 5.0
    ar: float | None = None
    hp = 5.0
    timing_points: list[TimingPoint] = []
    hit_objects: list[HitObject] = []

    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("//"):
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue

        if section == "Difficulty":
            if ":" not in line:
                continue
            key, val = line.split(":", 1)
            key = key.strip()
            try:
                fval = float(val.strip())
            except ValueError:
                continue
            if key == "CircleSize":
                cs = fval
            elif key == "OverallDifficulty":
                od = fval
            elif key == "ApproachRate":
                ar = fval
            elif key == "HPDrainRate":
                hp = fval
        elif section == "TimingPoints":
            parts = line.split(",")
            if len(parts) < 2:
                continue
            try:
                offset = float(parts[0])
                bpm_ms = float(parts[1])
                uninherited = True if len(parts) < 7 else (int(float(parts[6])) == 1)
            except ValueError:
                continue
            timing_points.append(TimingPoint(bpm_ms=bpm_ms, offset=offset, uninherited=uninherited))
        elif section == "HitObjects":
            parts = line.split(",")
            if len(parts) < 4:
                continue
            try:
                x = float(parts[0])
                y = float(parts[1])
                t = float(parts[2])
                obj_type = int(parts[3])
            except ValueError:
                continue
            if obj_type & 8:  # Spinner
                continue
            hit_objects.append(HitObject(x=x, y=y, time=t, obj_type=obj_type))

    hit_objects.sort(key=lambda o: o.time)
    return OsuBeatmap(
        cs=cs,
        od=od,
        ar=od if ar is None else ar,
        hp=hp,
        timing_points=timing_points,
        hit_objects=hit_objects,
    )


def _format_score_record(score: ScoreEntry, bmap: BeatmapEntry | None) -> dict[str, Any]:
    acc = calc_accuracy(score.n300, score.n100, score.n50, score.nmiss)
    sr = lookup_sr(bmap.std_sr, score.mods) if bmap else None
    rate = clock_rate_from_mods(score.mods)
    eff_bpm = (bmap.primary_bpm * rate) if (bmap and bmap.primary_bpm) else None
    return {
        "beatmap_md5": score.beatmap_md5,
        "artist": bmap.artist if bmap else None,
        "title": bmap.title if bmap else None,
        "difficulty": bmap.difficulty if bmap else None,
        "beatmap_id": bmap.beatmap_id if bmap else None,
        "beatmapset_id": bmap.beatmapset_id if bmap else None,
        "player": score.player,
        "mods": score.mods,
        "mods_str": mods_to_str(score.mods),
        "acc": round(acc, 2),
        "n300": score.n300,
        "n100": score.n100,
        "n50": score.n50,
        "nmiss": score.nmiss,
        "max_combo": score.max_combo,
        "total_score": score.total_score,
        "sr": _round_opt(sr, 2),
        "eff_bpm": _round_opt(eff_bpm, 1),
        "timestamp_utc": score.timestamp_utc,
    }


def analyze_summary_and_notable(
    beatmaps_by_md5: dict[str, BeatmapEntry],
    beatmaps: list[BeatmapEntry],
    scores: list[ScoreEntry],
    collections: list[CollectionEntry],
) -> tuple[dict[str, Any], dict[str, Any]]:
    """Build summary statistics and notable scores sections."""
    std_maps = sum(1 for b in beatmaps if b.gameplay_mode == 0)
    std_scores = [s for s in scores if s.mode == 0]

    timestamps = [s.timestamp_utc for s in std_scores if s.timestamp_utc is not None]
    date_range = {
        "first": min(timestamps) if timestamps else None,
        "last": max(timestamps) if timestamps else None,
    }

    mod_counter: Counter[int] = Counter(s.mods for s in std_scores)
    top_mod_combos = [
        {"mods": mods_to_str(m), "mods_bitmask": m, "count": cnt}
        for m, cnt in mod_counter.most_common(15)
    ]

    monthly_buckets: dict[str, list[dict[str, Any]]] = defaultdict(list)
    enriched_scores: list[tuple[ScoreEntry, dict[str, Any], float | None, float | None, float]] = []

    for s in std_scores:
        bmap = beatmaps_by_md5.get(s.beatmap_md5)
        rec = _format_score_record(s, bmap)
        sr = lookup_sr(bmap.std_sr, s.mods) if bmap else None
        rate = clock_rate_from_mods(s.mods)
        eff_bpm = (bmap.primary_bpm * rate) if (bmap and bmap.primary_bpm) else None
        acc = calc_accuracy(s.n300, s.n100, s.n50, s.nmiss)
        enriched_scores.append((s, rec, sr, eff_bpm, acc))

        if s.timestamp_utc:
            month_key = s.timestamp_utc[:7]
            monthly_buckets[month_key].append(
                {
                    "acc": acc,
                    "sr": sr,
                    "eff_bpm": eff_bpm,
                    "misses": float(s.nmiss),
                    "is_dt": bool(s.mods & (MOD_DT | MOD_NC)),
                }
            )

    monthly_timeline: list[dict[str, Any]] = []
    for month_key in sorted(monthly_buckets.keys()):
        items = monthly_buckets[month_key]
        plays = len(items)
        srs = [it["sr"] for it in items if it["sr"] is not None]
        bpms = [it["eff_bpm"] for it in items if it["eff_bpm"] is not None]
        dt_count = sum(1 for it in items if it["is_dt"])
        monthly_timeline.append(
            {
                "month": month_key,
                "plays": plays,
                "avg_acc": _round_opt(_mean_opt([it["acc"] for it in items]), 2),
                "median_sr": _round_opt(_median_opt(srs), 2),
                "p90_sr": _round_opt(percentile(srs, 90), 2),
                "median_eff_bpm": _round_opt(_median_opt(bpms), 1),
                "p90_eff_bpm": _round_opt(percentile(bpms, 90), 1),
                "avg_misses": _round_opt(_mean_opt([it["misses"] for it in items]), 2),
                "dt_share": round(dt_count / plays, 4) if plays > 0 else 0.0,
            }
        )

    collections_summary = [{"name": c.name, "count": len(c.md5s)} for c in collections]

    summary = {
        "total_maps": len(beatmaps),
        "std_maps": std_maps,
        "total_std_scores": len(std_scores),
        "date_range": date_range,
        "collections": collections_summary,
        "top_mod_combos": top_mod_combos,
        "monthly_timeline": monthly_timeline,
    }

    top_sr_candidates = [
        (sr, acc, rec)
        for (_s, rec, sr, _bpm, acc) in enriched_scores
        if sr is not None and acc >= 88.0
    ]
    top_sr_candidates.sort(key=lambda item: (item[0], item[1]), reverse=True)
    top_sr = [item[2] for item in top_sr_candidates[:15]]

    choke_candidates = [
        (sr if sr is not None else -1.0, acc, -s.nmiss, rec)
        for (s, rec, sr, _bpm, acc) in enriched_scores
        if acc >= 93.0 and 1 <= s.nmiss <= 8
    ]
    choke_candidates.sort(key=lambda item: (item[0], item[1], item[2]), reverse=True)
    biggest_chokes = [item[3] for item in choke_candidates[:10]]

    recent_candidates = sorted(
        enriched_scores,
        key=lambda item: item[0].timestamp_ticks,
        reverse=True,
    )
    recent_scores = [item[1] for item in recent_candidates[:25]]

    notable_scores = {
        "top_sr": top_sr,
        "biggest_chokes": biggest_chokes,
        "recent": recent_scores,
    }
    return summary, notable_scores


@dataclass(slots=True)
class _TapEvent:
    t_real: float
    t_bm: float
    key: int  # 1 or 2
    x: float
    y: float
    other_still_held: bool
    double_tap_mash: bool


@dataclass(slots=True)
class _ReplayInternal:
    output: dict[str, Any]
    eff_bpm: float | None
    k1_taps: int
    k2_taps: int
    total_taps: int
    alt_transitions: int
    total_transitions: int
    double_tap_mashes: int
    key_overlaps: int
    micro_chatters: int
    total_represses: int
    holds_k1: list[float]
    holds_k2: list[float]
    burst_count: int
    burst_intervals: list[float]
    k1_to_k2_intervals: list[float]
    k2_to_k1_intervals: list[float]
    fast_burst_taps: int
    fast_burst_same_key: int
    aligned: bool
    hit_errors_real: list[float]
    hit_errors_bm: list[float]
    early_hits: int
    late_hits: int
    aim_misses: int
    tap_early_misses: int
    tap_late_misses: int
    no_tap_misses: int
    miss_dists_radii: list[float]
    overshoots: int
    undershoots: int
    horiz_miss_abs: list[float]
    vert_miss_abs: list[float]
    path_ratios: list[float]


def _extract_taps_and_frames(
    frames: list[ReplayFrame], clock_rate: float
) -> tuple[
    list[tuple[float, float, float]],  # (t_bm, x, y)
    list[_TapEvent],
    list[float],
    list[float],
    list[float],
    int,
    int,
]:
    t_bm = 0.0
    prev_k1 = False
    prev_k2 = False
    k1_down_t: float | None = None
    k2_down_t: float | None = None
    k1_last_up_t: float | None = None
    k2_last_up_t: float | None = None
    last_press_t: dict[int, float | None] = {1: None, 2: None}

    k1_taps = 0
    k2_taps = 0
    holds_k1: list[float] = []
    holds_k2: list[float] = []
    repress_gaps: list[float] = []
    taps: list[_TapEvent] = []
    bm_frames: list[tuple[float, float, float]] = []

    for fr in frames:
        if fr.delta_ms == -12345:
            continue
        t_bm += fr.delta_ms
        t_real = t_bm / clock_rate
        bm_frames.append((t_bm, fr.x, fr.y))

        k1_now = bool(fr.keys & (1 | 4))
        k2_now = bool(fr.keys & (2 | 8))

        if prev_k1 and not k1_now:
            if k1_down_t is not None and t_real >= k1_down_t:
                holds_k1.append(t_real - k1_down_t)
            k1_down_t = None
            k1_last_up_t = t_real

        if prev_k2 and not k2_now:
            if k2_down_t is not None and t_real >= k2_down_t:
                holds_k2.append(t_real - k2_down_t)
            k2_down_t = None
            k2_last_up_t = t_real

        if not prev_k1 and k1_now:
            k1_taps += 1
            k1_down_t = t_real
            if k1_last_up_t is not None and t_real >= k1_last_up_t:
                repress_gaps.append(t_real - k1_last_up_t)
            prev_other = last_press_t[2]
            mash = prev_other is not None and (t_real - prev_other) <= 25.0
            taps.append(
                _TapEvent(
                    t_real=t_real,
                    t_bm=t_bm,
                    key=1,
                    x=fr.x,
                    y=fr.y,
                    other_still_held=(prev_k2 and k2_now),
                    double_tap_mash=mash,
                )
            )
            last_press_t[1] = t_real

        if not prev_k2 and k2_now:
            k2_taps += 1
            k2_down_t = t_real
            if k2_last_up_t is not None and t_real >= k2_last_up_t:
                repress_gaps.append(t_real - k2_last_up_t)
            prev_other = last_press_t[1]
            mash = prev_other is not None and (t_real - prev_other) <= 25.0
            taps.append(
                _TapEvent(
                    t_real=t_real,
                    t_bm=t_bm,
                    key=2,
                    x=fr.x,
                    y=fr.y,
                    other_still_held=(prev_k1 and k1_now),
                    double_tap_mash=mash,
                )
            )
            last_press_t[2] = t_real

        prev_k1 = k1_now
        prev_k2 = k2_now

    return bm_frames, taps, holds_k1, holds_k2, repress_gaps, k1_taps, k2_taps


def _segment_bursts(taps: list[_TapEvent], max_interval_ms: float, min_taps: int = 4) -> list[list[_TapEvent]]:
    if len(taps) < min_taps:
        return []
    bursts: list[list[_TapEvent]] = []
    cur: list[_TapEvent] = [taps[0]]
    for i in range(1, len(taps)):
        if (taps[i].t_real - taps[i - 1].t_real) <= max_interval_ms:
            cur.append(taps[i])
        else:
            if len(cur) >= min_taps:
                bursts.append(cur)
            cur = [taps[i]]
    if len(cur) >= min_taps:
        bursts.append(cur)
    return bursts


def _align_replay_to_beatmap(
    bm_frames: list[tuple[float, float, float]],
    taps: list[_TapEvent],
    osu_map: OsuBeatmap,
    mods: int,
    clock_rate: float,
) -> dict[str, Any]:
    cs = osu_map.cs
    od = osu_map.od
    objects = [HitObject(x=o.x, y=o.y, time=o.time, obj_type=o.obj_type) for o in osu_map.hit_objects]

    if mods & MOD_HR:
        cs = min(10.0, cs * 1.3)
        od = min(10.0, od * 1.4)
        for o in objects:
            o.y = 384.0 - o.y
    elif mods & MOD_EZ:
        cs *= 0.5
        od *= 0.5

    radius = max(1.0, 54.4 - 4.48 * cs)
    hit50 = max(1.0, 200.0 - 10.0 * od)

    obj_matched = [False] * len(objects)
    tap_matched = [False] * len(taps)
    hit_errors_bm: list[float] = []
    hit_errors_real: list[float] = []

    obj_start = 0
    for tap_idx, tap in enumerate(taps):
        while obj_start < len(objects) and objects[obj_start].time < tap.t_bm - hit50:
            obj_start += 1
        j = obj_start
        while j < len(objects) and objects[j].time <= tap.t_bm + hit50:
            if not obj_matched[j]:
                obj = objects[j]
                if math.hypot(tap.x - obj.x, tap.y - obj.y) <= radius:
                    obj_matched[j] = True
                    tap_matched[tap_idx] = True
                    err_bm = tap.t_bm - obj.time
                    hit_errors_bm.append(err_bm)
                    hit_errors_real.append(err_bm / clock_rate)
                    break
            j += 1

    # Miss classification for unmatched hitobjects
    aim_misses = 0
    tap_early_misses = 0
    tap_late_misses = 0
    no_tap_misses = 0
    miss_dists_radii: list[float] = []
    overshoots = 0
    undershoots = 0
    horiz_miss_abs: list[float] = []
    vert_miss_abs: list[float] = []

    consumed_tap = list(tap_matched)
    unmatched_tap_indices = [i for i, m in enumerate(consumed_tap) if not m]

    for obj_idx, obj in enumerate(objects):
        if obj_matched[obj_idx]:
            continue

        # 1. Check aim_miss: unmatched tap within +-hit50 (cursor outside radius)
        best_aim_idx: int | None = None
        best_aim_abs_dt = float("inf")
        for ti in unmatched_tap_indices:
            if consumed_tap[ti]:
                continue
            tap = taps[ti]
            dt_bm = tap.t_bm - obj.time
            if abs(dt_bm) <= hit50 and abs(dt_bm) < best_aim_abs_dt:
                best_aim_abs_dt = abs(dt_bm)
                best_aim_idx = ti

        if best_aim_idx is not None:
            consumed_tap[best_aim_idx] = True
            tap = taps[best_aim_idx]
            aim_misses += 1
            dx = tap.x - obj.x
            dy = tap.y - obj.y
            dist = math.hypot(dx, dy)
            miss_dists_radii.append(dist / radius)
            horiz_miss_abs.append(abs(dx))
            vert_miss_abs.append(abs(dy))

            if obj_idx > 0:
                prev_obj = objects[obj_idx - 1]
                vx = obj.x - prev_obj.x
                vy = obj.y - prev_obj.y
                vlen = math.hypot(vx, vy)
                if vlen > 1e-6:
                    proj = (dx * vx + dy * vy) / vlen
                    if proj > 0.0:
                        overshoots += 1
                    elif proj < 0.0:
                        undershoots += 1
            continue

        # 2. Check tap_early_miss or tap_late_miss: cursor inside radius within [-350, -hit50) or (+hit50, +350]
        best_timing_idx: int | None = None
        best_timing_abs_dt = float("inf")
        best_timing_kind = ""
        for ti in unmatched_tap_indices:
            if consumed_tap[ti]:
                continue
            tap = taps[ti]
            dt_bm = tap.t_bm - obj.time
            if -350.0 <= dt_bm < -hit50:
                kind = "early"
            elif hit50 < dt_bm <= 350.0:
                kind = "late"
            else:
                continue
            if abs(dt_bm) < best_timing_abs_dt and math.hypot(tap.x - obj.x, tap.y - obj.y) <= radius:
                best_timing_abs_dt = abs(dt_bm)
                best_timing_idx = ti
                best_timing_kind = kind

        if best_timing_idx is not None:
            consumed_tap[best_timing_idx] = True
            if best_timing_kind == "early":
                tap_early_misses += 1
            else:
                tap_late_misses += 1
        else:
            no_tap_misses += 1

    # Cursor stability: path_efficiency_ratio on jumps > 120 osu px
    path_ratios: list[float] = []
    if len(bm_frames) >= 2 and len(objects) >= 2:
        frame_idx = 0
        n_frames = len(bm_frames)
        last_frame_t = bm_frames[-1][0]
        for obj_idx in range(1, len(objects)):
            prev_obj = objects[obj_idx - 1]
            cur_obj = objects[obj_idx]
            if cur_obj.time <= prev_obj.time or cur_obj.time > last_frame_t:
                continue
            straight = math.hypot(cur_obj.x - prev_obj.x, cur_obj.y - prev_obj.y)
            if straight <= 120.0:
                continue

            while frame_idx < n_frames and bm_frames[frame_idx][0] < prev_obj.time:
                frame_idx += 1
            k = frame_idx
            path_len = 0.0
            prev_pt: tuple[float, float, float] | None = None
            count_in_seg = 0
            while k < n_frames and bm_frames[k][0] <= cur_obj.time:
                pt = bm_frames[k]
                if prev_pt is not None:
                    path_len += math.hypot(pt[1] - prev_pt[1], pt[2] - prev_pt[2])
                prev_pt = pt
                count_in_seg += 1
                k += 1
            if count_in_seg >= 2:
                path_ratios.append(path_len / straight)

    return {
        "hit_errors_bm": hit_errors_bm,
        "hit_errors_real": hit_errors_real,
        "aim_misses": aim_misses,
        "tap_early_misses": tap_early_misses,
        "tap_late_misses": tap_late_misses,
        "no_tap_misses": no_tap_misses,
        "miss_dists_radii": miss_dists_radii,
        "overshoots": overshoots,
        "undershoots": undershoots,
        "horiz_miss_abs": horiz_miss_abs,
        "vert_miss_abs": vert_miss_abs,
        "path_ratios": path_ratios,
    }


def analyze_single_replay(
    replay: ReplayData,
    bmap_entry: BeatmapEntry | None,
    osu_map: OsuBeatmap | None,
) -> _ReplayInternal:
    """Compute tapping, burst/stream, and optional beatmap-aligned metrics for one replay."""
    clock_rate = clock_rate_from_mods(replay.mods)
    bm_frames, taps, holds_k1, holds_k2, repress_gaps, k1_taps, k2_taps = _extract_taps_and_frames(
        replay.frames, clock_rate
    )
    total_taps = k1_taps + k2_taps
    k1_share = (k1_taps / total_taps) if total_taps > 0 else 0.0

    alt_transitions = 0
    total_transitions = max(0, len(taps) - 1)
    for i in range(1, len(taps)):
        if taps[i].key != taps[i - 1].key:
            alt_transitions += 1
    alternation_rate = (alt_transitions / total_transitions * 100.0) if total_transitions > 0 else 0.0

    double_tap_mashes = sum(1 for t in taps if t.double_tap_mash)
    double_tap_mash_rate = (double_tap_mashes / total_taps * 100.0) if total_taps > 0 else 0.0

    key_overlaps = sum(1 for t in taps if t.other_still_held)
    key_overlap_rate = (key_overlaps / total_taps * 100.0) if total_taps > 0 else 0.0

    micro_chatters = sum(1 for g in repress_gaps if g < 45.0)
    total_represses = len(repress_gaps)
    micro_chatter_rate = (micro_chatters / total_represses * 100.0) if total_represses > 0 else 0.0

    all_holds = holds_k1 + holds_k2
    hold_ms_k1_median = _median_opt(holds_k1)
    hold_ms_k2_median = _median_opt(holds_k2)
    hold_ms_p90 = percentile(all_holds, 90)

    bursts = _segment_bursts(taps, max_interval_ms=150.0, min_taps=4)
    burst_intervals: list[float] = []
    k1_to_k2: list[float] = []
    k2_to_k1: list[float] = []
    for b in bursts:
        for i in range(1, len(b)):
            dt = b[i].t_real - b[i - 1].t_real
            burst_intervals.append(dt)
            if b[i - 1].key == 1 and b[i].key == 2:
                k1_to_k2.append(dt)
            elif b[i - 1].key == 2 and b[i].key == 1:
                k2_to_k1.append(dt)

    pos_burst_bpms = [15000.0 / dt for dt in burst_intervals if dt > 0.0]
    med_interval = _median_opt([dt for dt in burst_intervals if dt > 0.0])
    median_stream_bpm = (15000.0 / med_interval) if (med_interval and med_interval > 0.0) else None
    p90_stream_bpm = percentile(pos_burst_bpms, 90)

    med_12 = _median_opt(k1_to_k2)
    med_21 = _median_opt(k2_to_k1)
    if med_12 is not None and med_21 is not None:
        k1_to_k2_minus_k2_to_k1_ms = med_12 - med_21
        gallop_ms_skew = abs(k1_to_k2_minus_k2_to_k1_ms)
        min_med = min(med_12, med_21)
        gallop_ratio = (max(med_12, med_21) / min_med) if min_med > 0.0 else None
    else:
        k1_to_k2_minus_k2_to_k1_ms = None
        gallop_ms_skew = None
        gallop_ratio = None

    if len(burst_intervals) >= 2:
        mean_bi = statistics.fmean(burst_intervals)
        burst_cv = (statistics.pstdev(burst_intervals) / mean_bi) if mean_bi > 0.0 else None
    else:
        burst_cv = None

    fast_bursts = _segment_bursts(taps, max_interval_ms=125.0, min_taps=4)
    fast_burst_taps = sum(len(b) for b in fast_bursts)
    fast_burst_same_key = 0
    for b in fast_bursts:
        for i in range(1, len(b)):
            if b[i].key == b[i - 1].key:
                fast_burst_same_key += 1
    same_key_in_burst_rate = (
        (fast_burst_same_key / fast_burst_taps * 100.0) if fast_burst_taps > 0 else None
    )

    aligned_data = None
    if osu_map is not None and osu_map.hit_objects:
        aligned_data = _align_replay_to_beatmap(bm_frames, taps, osu_map, replay.mods, clock_rate)

    if aligned_data is not None:
        hit_errors_bm = aligned_data["hit_errors_bm"]
        hit_errors_real = aligned_data["hit_errors_real"]
        n_hits = len(hit_errors_real)
        early_hits = sum(1 for e in hit_errors_real if e < 0.0)
        late_hits = sum(1 for e in hit_errors_real if e > 0.0)
        mean_hit_error_ms = _mean_opt(hit_errors_real)
        ur_raw = (10.0 * statistics.pstdev(hit_errors_bm)) if len(hit_errors_bm) >= 2 else None
        ur_converted = (10.0 * statistics.pstdev(hit_errors_real)) if len(hit_errors_real) >= 2 else None
        early_hit_pct = (early_hits / n_hits * 100.0) if n_hits > 0 else None
        late_hit_pct = (late_hits / n_hits * 100.0) if n_hits > 0 else None

        aim_misses = aligned_data["aim_misses"]
        tap_early_misses = aligned_data["tap_early_misses"]
        tap_late_misses = aligned_data["tap_late_misses"]
        no_tap_misses = aligned_data["no_tap_misses"]
        miss_dists_radii = aligned_data["miss_dists_radii"]
        overshoots = aligned_data["overshoots"]
        undershoots = aligned_data["undershoots"]
        horiz_miss_abs = aligned_data["horiz_miss_abs"]
        vert_miss_abs = aligned_data["vert_miss_abs"]
        path_ratios = aligned_data["path_ratios"]

        shoot_total = overshoots + undershoots
        overshoot_pct = (overshoots / shoot_total * 100.0) if shoot_total > 0 else None
        undershoot_pct = (undershoots / shoot_total * 100.0) if shoot_total > 0 else None
        aligned_section: dict[str, Any] | None = {
            "matched_hits": n_hits,
            "mean_hit_error_ms": _round_opt(mean_hit_error_ms, 2),
            "ur_raw": _round_opt(ur_raw, 2),
            "ur_converted": _round_opt(ur_converted, 2),
            "early_hit_pct": _round_opt(early_hit_pct, 2),
            "late_hit_pct": _round_opt(late_hit_pct, 2),
            "miss_breakdown": {
                "aim_miss": aim_misses,
                "tap_early_miss": tap_early_misses,
                "tap_late_miss": tap_late_misses,
                "no_tap_miss": no_tap_misses,
                "avg_miss_dist_radii": _round_opt(_mean_opt(miss_dists_radii), 3),
                "overshoot_pct": _round_opt(overshoot_pct, 2),
                "undershoot_pct": _round_opt(undershoot_pct, 2),
                "horiz_miss_abs_px": _round_opt(_mean_opt(horiz_miss_abs), 2),
                "vert_miss_abs_px": _round_opt(_mean_opt(vert_miss_abs), 2),
            },
            "path_efficiency_ratio": _round_opt(_median_opt(path_ratios), 4),
        }
    else:
        hit_errors_bm = []
        hit_errors_real = []
        early_hits = 0
        late_hits = 0
        aim_misses = 0
        tap_early_misses = 0
        tap_late_misses = 0
        no_tap_misses = 0
        miss_dists_radii = []
        overshoots = 0
        undershoots = 0
        horiz_miss_abs = []
        vert_miss_abs = []
        path_ratios = []
        aligned_section = None

    eff_bpm = (bmap_entry.primary_bpm * clock_rate) if (bmap_entry and bmap_entry.primary_bpm) else None
    sr = lookup_sr(bmap_entry.std_sr, replay.mods) if bmap_entry else None
    acc = calc_accuracy(replay.n300, replay.n100, replay.n50, replay.nmiss)

    output = {
        "file": os.path.basename(replay.path),
        "beatmap_md5": replay.beatmap_md5,
        "artist": bmap_entry.artist if bmap_entry else None,
        "title": bmap_entry.title if bmap_entry else None,
        "difficulty": bmap_entry.difficulty if bmap_entry else None,
        "player": replay.player,
        "mods": replay.mods,
        "mods_str": mods_to_str(replay.mods),
        "clock_rate": clock_rate,
        "eff_bpm": _round_opt(eff_bpm, 1),
        "eff_bpm_bucket": eff_bpm_bucket(eff_bpm),
        "sr": _round_opt(sr, 2),
        "acc": round(acc, 2),
        "nmiss": replay.nmiss,
        "timestamp_utc": replay.timestamp_utc,
        "tapping": {
            "k1_taps": k1_taps,
            "k2_taps": k2_taps,
            "k1_share": round(k1_share, 4),
            "alternation_rate": round(alternation_rate, 2),
            "hold_ms_k1_median": _round_opt(hold_ms_k1_median, 2),
            "hold_ms_k2_median": _round_opt(hold_ms_k2_median, 2),
            "hold_ms_p90": _round_opt(hold_ms_p90, 2),
            "double_tap_mash_rate": round(double_tap_mash_rate, 2),
            "key_overlap_rate": round(key_overlap_rate, 2),
            "micro_chatter_rate": round(micro_chatter_rate, 2),
        },
        "bursts_and_streams": {
            "burst_count": len(bursts),
            "median_stream_bpm": _round_opt(median_stream_bpm, 1),
            "p90_stream_bpm": _round_opt(p90_stream_bpm, 1),
            "gallop_ms_skew": _round_opt(gallop_ms_skew, 2),
            "k1_to_k2_minus_k2_to_k1_ms": _round_opt(k1_to_k2_minus_k2_to_k1_ms, 2),
            "gallop_ratio": _round_opt(gallop_ratio, 3),
            "burst_cv": _round_opt(burst_cv, 4),
            "same_key_in_burst_rate": _round_opt(same_key_in_burst_rate, 2),
        },
        "aligned": aligned_section,
    }

    return _ReplayInternal(
        output=output,
        eff_bpm=eff_bpm,
        k1_taps=k1_taps,
        k2_taps=k2_taps,
        total_taps=total_taps,
        alt_transitions=alt_transitions,
        total_transitions=total_transitions,
        double_tap_mashes=double_tap_mashes,
        key_overlaps=key_overlaps,
        micro_chatters=micro_chatters,
        total_represses=total_represses,
        holds_k1=holds_k1,
        holds_k2=holds_k2,
        burst_count=len(bursts),
        burst_intervals=burst_intervals,
        k1_to_k2_intervals=k1_to_k2,
        k2_to_k1_intervals=k2_to_k1,
        fast_burst_taps=fast_burst_taps,
        fast_burst_same_key=fast_burst_same_key,
        aligned=aligned_section is not None,
        hit_errors_real=hit_errors_real,
        hit_errors_bm=hit_errors_bm,
        early_hits=early_hits,
        late_hits=late_hits,
        aim_misses=aim_misses,
        tap_early_misses=tap_early_misses,
        tap_late_misses=tap_late_misses,
        no_tap_misses=no_tap_misses,
        miss_dists_radii=miss_dists_radii,
        overshoots=overshoots,
        undershoots=undershoots,
        horiz_miss_abs=horiz_miss_abs,
        vert_miss_abs=vert_miss_abs,
        path_ratios=path_ratios,
    )


def aggregate_replay_metrics(items: list[_ReplayInternal]) -> dict[str, Any]:
    """Aggregate tapping, burst/stream, and aligned metrics across a list of replays."""
    k1_taps = sum(x.k1_taps for x in items)
    k2_taps = sum(x.k2_taps for x in items)
    total_taps = sum(x.total_taps for x in items)
    alt_trans = sum(x.alt_transitions for x in items)
    tot_trans = sum(x.total_transitions for x in items)
    mashes = sum(x.double_tap_mashes for x in items)
    overlaps = sum(x.key_overlaps for x in items)
    chatters = sum(x.micro_chatters for x in items)
    represses = sum(x.total_represses for x in items)

    holds_k1: list[float] = []
    holds_k2: list[float] = []
    burst_intervals: list[float] = []
    k1_to_k2: list[float] = []
    k2_to_k1: list[float] = []
    for x in items:
        holds_k1.extend(x.holds_k1)
        holds_k2.extend(x.holds_k2)
        burst_intervals.extend(x.burst_intervals)
        k1_to_k2.extend(x.k1_to_k2_intervals)
        k2_to_k1.extend(x.k2_to_k1_intervals)

    burst_count = sum(x.burst_count for x in items)
    pos_burst_bpms = [15000.0 / dt for dt in burst_intervals if dt > 0.0]
    med_bi = _median_opt([dt for dt in burst_intervals if dt > 0.0])
    median_stream_bpm = (15000.0 / med_bi) if (med_bi and med_bi > 0.0) else None
    p90_stream_bpm = percentile(pos_burst_bpms, 90)

    med_12 = _median_opt(k1_to_k2)
    med_21 = _median_opt(k2_to_k1)
    if med_12 is not None and med_21 is not None:
        k12_minus_21 = med_12 - med_21
        gallop_skew = abs(k12_minus_21)
        min_m = min(med_12, med_21)
        gallop_ratio = (max(med_12, med_21) / min_m) if min_m > 0.0 else None
    else:
        k12_minus_21 = None
        gallop_skew = None
        gallop_ratio = None

    if len(burst_intervals) >= 2:
        mean_bi = statistics.fmean(burst_intervals)
        burst_cv = (statistics.pstdev(burst_intervals) / mean_bi) if mean_bi > 0.0 else None
    else:
        burst_cv = None

    fast_taps = sum(x.fast_burst_taps for x in items)
    fast_same = sum(x.fast_burst_same_key for x in items)
    same_key_in_burst_rate = (fast_same / fast_taps * 100.0) if fast_taps > 0 else None

    aligned_items = [x for x in items if x.aligned]
    if aligned_items:
        all_err_real: list[float] = []
        per_replay_ur_raw: list[float] = []
        per_replay_ur_conv: list[float] = []
        all_miss_radii: list[float] = []
        all_h_miss: list[float] = []
        all_v_miss: list[float] = []
        all_path_ratios: list[float] = []
        for x in aligned_items:
            all_err_real.extend(x.hit_errors_real)
            if x.output["aligned"]["ur_raw"] is not None:
                per_replay_ur_raw.append(x.output["aligned"]["ur_raw"])
            if x.output["aligned"]["ur_converted"] is not None:
                per_replay_ur_conv.append(x.output["aligned"]["ur_converted"])
            all_miss_radii.extend(x.miss_dists_radii)
            all_h_miss.extend(x.horiz_miss_abs)
            all_v_miss.extend(x.vert_miss_abs)
            all_path_ratios.extend(x.path_ratios)

        n_hits = len(all_err_real)
        early_hits = sum(x.early_hits for x in aligned_items)
        late_hits = sum(x.late_hits for x in aligned_items)
        overshoots = sum(x.overshoots for x in aligned_items)
        undershoots = sum(x.undershoots for x in aligned_items)
        shoot_tot = overshoots + undershoots

        aligned_agg: dict[str, Any] | None = {
            "aligned_replay_count": len(aligned_items),
            "matched_hits": n_hits,
            "mean_hit_error_ms": _round_opt(_mean_opt(all_err_real), 2),
            "ur_raw": _round_opt(_median_opt(per_replay_ur_raw), 2),
            "ur_converted": _round_opt(_median_opt(per_replay_ur_conv), 2),
            "early_hit_pct": _round_opt((early_hits / n_hits * 100.0) if n_hits > 0 else None, 2),
            "late_hit_pct": _round_opt((late_hits / n_hits * 100.0) if n_hits > 0 else None, 2),
            "miss_breakdown": {
                "aim_miss": sum(x.aim_misses for x in aligned_items),
                "tap_early_miss": sum(x.tap_early_misses for x in aligned_items),
                "tap_late_miss": sum(x.tap_late_misses for x in aligned_items),
                "no_tap_miss": sum(x.no_tap_misses for x in aligned_items),
                "avg_miss_dist_radii": _round_opt(_mean_opt(all_miss_radii), 3),
                "overshoot_pct": _round_opt((overshoots / shoot_tot * 100.0) if shoot_tot > 0 else None, 2),
                "undershoot_pct": _round_opt((undershoots / shoot_tot * 100.0) if shoot_tot > 0 else None, 2),
                "horiz_miss_abs_px": _round_opt(_mean_opt(all_h_miss), 2),
                "vert_miss_abs_px": _round_opt(_mean_opt(all_v_miss), 2),
            },
            "path_efficiency_ratio": _round_opt(_median_opt(all_path_ratios), 4),
        }
    else:
        aligned_agg = None

    return {
        "replay_count": len(items),
        "tapping": {
            "k1_taps": k1_taps,
            "k2_taps": k2_taps,
            "k1_share": round((k1_taps / total_taps) if total_taps > 0 else 0.0, 4),
            "alternation_rate": round((alt_trans / tot_trans * 100.0) if tot_trans > 0 else 0.0, 2),
            "hold_ms_k1_median": _round_opt(_median_opt(holds_k1), 2),
            "hold_ms_k2_median": _round_opt(_median_opt(holds_k2), 2),
            "hold_ms_p90": _round_opt(percentile(holds_k1 + holds_k2, 90), 2),
            "double_tap_mash_rate": round((mashes / total_taps * 100.0) if total_taps > 0 else 0.0, 2),
            "key_overlap_rate": round((overlaps / total_taps * 100.0) if total_taps > 0 else 0.0, 2),
            "micro_chatter_rate": round((chatters / represses * 100.0) if represses > 0 else 0.0, 2),
        },
        "bursts_and_streams": {
            "burst_count": burst_count,
            "median_stream_bpm": _round_opt(median_stream_bpm, 1),
            "p90_stream_bpm": _round_opt(p90_stream_bpm, 1),
            "gallop_ms_skew": _round_opt(gallop_skew, 2),
            "k1_to_k2_minus_k2_to_k1_ms": _round_opt(k12_minus_21, 2),
            "gallop_ratio": _round_opt(gallop_ratio, 3),
            "burst_cv": _round_opt(burst_cv, 4),
            "same_key_in_burst_rate": _round_opt(same_key_in_burst_rate, 2),
        },
        "aligned": aligned_agg,
    }


def _collect_replay_paths(osu_dir: Path) -> list[Path]:
    """Prioritize all Replays/*.osr first, then Data/r/*.osr sorted newest first."""
    replays_dir = osu_dir / "Replays"
    data_r_dir = osu_dir / "Data" / "r"

    def list_sorted_osr(folder: Path) -> list[Path]:
        if not folder.is_dir():
            return []
        entries: list[tuple[float, Path]] = []
        try:
            with os.scandir(folder) as it:
                for entry in it:
                    if entry.is_file() and entry.name.lower().endswith(".osr"):
                        try:
                            mtime = entry.stat().st_mtime
                        except OSError:
                            mtime = 0.0
                        entries.append((mtime, Path(entry.path)))
        except OSError:
            return []
        entries.sort(key=lambda item: item[0], reverse=True)
        return [p for _, p in entries]

    return list_sorted_osr(replays_dir) + list_sorted_osr(data_r_dir)


def analyze_replays(
    osu_dir: Path,
    beatmaps_by_md5: dict[str, BeatmapEntry],
    max_replays: int = 150,
) -> dict[str, Any]:
    """Analyze up to max_replays standard-mode replays with >= 80 key presses."""
    candidate_paths = _collect_replay_paths(osu_dir)
    analyzed: list[_ReplayInternal] = []
    skipped_corrupt = 0
    skipped_filtered = 0
    osu_cache: dict[Path, OsuBeatmap | None] = {}

    for path in candidate_paths:
        if len(analyzed) >= max_replays:
            break
        try:
            replay = parse_osr(path)
        except Exception:
            skipped_corrupt += 1
            continue

        if replay.mode != 0:
            skipped_filtered += 1
            continue

        # Quick check of key press count before full alignment
        clock_rate = clock_rate_from_mods(replay.mods)
        _, taps, _, _, _, k1_taps, k2_taps = _extract_taps_and_frames(replay.frames, clock_rate)
        if (k1_taps + k2_taps) < 80:
            skipped_filtered += 1
            continue

        bmap_entry = beatmaps_by_md5.get(replay.beatmap_md5)
        osu_map: OsuBeatmap | None = None
        if bmap_entry and bmap_entry.folder_name and bmap_entry.osu_filename:
            osu_path = osu_dir / "Songs" / bmap_entry.folder_name / bmap_entry.osu_filename
            if osu_path not in osu_cache:
                try:
                    osu_cache[osu_path] = parse_osu_file(osu_path) if osu_path.is_file() else None
                except Exception:
                    osu_cache[osu_path] = None
            osu_map = osu_cache[osu_path]

        analyzed.append(analyze_single_replay(replay, bmap_entry, osu_map))

    buckets: dict[str, list[_ReplayInternal]] = {
        "<170": [],
        "170-200": [],
        "200-230": [],
        "230+": [],
    }
    for item in analyzed:
        bname = item.output["eff_bpm_bucket"]
        if bname in buckets:
            buckets[bname].append(item)

    return {
        "stats": {
            "total_files_found": len(candidate_paths),
            "analyzed_count": len(analyzed),
            "aligned_count": sum(1 for x in analyzed if x.aligned),
            "skipped_corrupt": skipped_corrupt,
            "skipped_filtered": skipped_filtered,
        },
        "overall": aggregate_replay_metrics(analyzed),
        "by_eff_bpm_bucket": {
            bucket: aggregate_replay_metrics(bucket_items)
            for bucket, bucket_items in buckets.items()
        },
        "replays": [x.output for x in analyzed],
    }


def _active_beat_length(timing_points: list[TimingPoint], time_ms: float) -> float | None:
    """Find the active uninherited beatLength (ms per beat) at time_ms."""
    uninherited = [tp for tp in timing_points if tp.uninherited and tp.bpm_ms > 0]
    if not uninherited:
        return None
    chosen = uninherited[0].bpm_ms
    for tp in uninherited:
        if tp.offset <= time_ms + 1.0:
            chosen = tp.bpm_ms
        else:
            break
    return chosen


def _inspect_map_patterns(osu_map: OsuBeatmap, fallback_bpm: float | None) -> dict[str, Any]:
    """Estimate burst/stream counts (consecutive 1/4 notes) and jump spacing."""
    objs = osu_map.hit_objects
    if len(objs) < 2:
        return {
            "burst_count": 0,
            "stream_count": 0,
            "max_stream_len": 0,
            "quarter_notes": 0,
            "quarter_ratio": 0.0,
            "jump_count": 0,
            "median_jump_spacing": 0.0,
        }

    default_beat_ms = (60000.0 / fallback_bpm) if (fallback_bpm and fallback_bpm > 0) else 350.0
    uninherited = sorted(
        [tp for tp in osu_map.timing_points if tp.uninherited and tp.bpm_ms > 0],
        key=lambda tp: tp.offset,
    )

    tp_idx = 0
    quarter_run = 1
    runs: list[int] = []
    quarter_notes = 0
    jump_spacings: list[float] = []

    for i in range(1, len(objs)):
        prev_o = objs[i - 1]
        cur_o = objs[i]
        while tp_idx + 1 < len(uninherited) and uninherited[tp_idx + 1].offset <= prev_o.time + 1.0:
            tp_idx += 1
        beat_ms = uninherited[tp_idx].bpm_ms if uninherited else default_beat_ms
        quarter_ms = beat_ms / 4.0
        dt = cur_o.time - prev_o.time
        dist = math.hypot(cur_o.x - prev_o.x, cur_o.y - prev_o.y)

        # Consecutive 1/4 note (roughly 1/4 beat +/- tolerance)
        if 0.6 * quarter_ms <= dt <= 1.4 * quarter_ms and dt > 0:
            quarter_run += 1
            quarter_notes += 1
        else:
            if quarter_run >= 3:
                runs.append(quarter_run)
            quarter_run = 1
            if dt >= 0.4 * beat_ms and dist >= 60.0:
                jump_spacings.append(dist)

    if quarter_run >= 3:
        runs.append(quarter_run)

    burst_count = sum(1 for r in runs if 3 <= r <= 7)
    stream_count = sum(1 for r in runs if r >= 8)
    max_stream_len = max(runs) if runs else 0

    return {
        "burst_count": burst_count,
        "stream_count": stream_count,
        "max_stream_len": max_stream_len,
        "quarter_notes": quarter_notes,
        "quarter_ratio": quarter_notes / max(1, len(objs)),
        "jump_count": len(jump_spacings),
        "median_jump_spacing": float(statistics.median(jump_spacings)) if jump_spacings else 0.0,
    }


def recommend_library_maps(
    osu_dir: Path,
    beatmaps: list[BeatmapEntry],
    scan_songs_limit: int = 600,
) -> dict[str, Any]:
    """Scan up to scan_songs_limit candidate .osu files and recommend top 10 per category."""
    candidates: list[tuple[int, BeatmapEntry, float]] = []
    songs_dir = osu_dir / "Songs"

    for b in beatmaps:
        if b.gameplay_mode != 0:
            continue
        if not (60 <= b.drain_time <= 300):
            continue
        sr = lookup_sr(b.std_sr, 0)
        if sr is None or not (3.5 <= sr <= 6.2):
            continue
        if not b.folder_name or not b.osu_filename:
            continue
        # Prioritize maps whose BPM sits in the recommendation ranges (135..185)
        bpm = b.primary_bpm or 0.0
        prio = 0 if (135.0 <= bpm <= 185.0) else 1
        candidates.append((prio, b, sr))

    candidates.sort(key=lambda item: (item[0], -item[2]))

    relaxed_finger_control: list[tuple[float, dict[str, Any]]] = []
    low_bpm_streams: list[tuple[float, dict[str, Any]]] = []
    clean_aim_warmup: list[tuple[float, dict[str, Any]]] = []

    scanned = 0
    for _prio, b, sr in candidates:
        if scanned >= scan_songs_limit:
            break
        osu_path = songs_dir / b.folder_name / b.osu_filename
        if not osu_path.is_file():
            continue
        scanned += 1
        try:
            osu_map = parse_osu_file(osu_path)
        except Exception:
            continue

        bpm = b.primary_bpm
        if bpm is None:
            tp_bpm = compute_primary_bpm(osu_map.timing_points, b.total_time)
            bpm = tp_bpm
        if bpm is None:
            continue

        stats = _inspect_map_patterns(osu_map, bpm)
        total_objs = max(1, b.n_circles + b.n_sliders)
        slider_ratio = b.n_sliders / total_objs

        base_entry = {
            "beatmap_md5": b.md5_hash,
            "beatmap_id": b.beatmap_id,
            "beatmapset_id": b.beatmapset_id,
            "artist": b.artist,
            "title": b.title,
            "difficulty": b.difficulty,
            "creator": b.creator,
            "sr": round(sr, 2),
            "bpm": round(bpm, 1),
            "drain_time_s": b.drain_time,
            "burst_count": stats["burst_count"],
            "stream_count": stats["stream_count"],
            "max_stream_len": stats["max_stream_len"],
            "quarter_notes": stats["quarter_notes"],
            "median_jump_spacing": round(stats["median_jump_spacing"], 1),
        }

        if 135.0 <= bpm <= 165.0 and 4.0 <= sr <= 5.5 and (stats["burst_count"] >= 2 or stats["quarter_notes"] >= 8):
            score = stats["burst_count"] * 2.5 + min(stats["stream_count"], 6) * 2.0 + stats["quarter_notes"] * 0.1
            relaxed_finger_control.append((score, dict(base_entry)))

        if 160.0 <= bpm <= 185.0 and 4.5 <= sr <= 5.9 and (
            stats["stream_count"] >= 1 or stats["max_stream_len"] >= 8 or stats["quarter_notes"] >= 16
        ):
            score = stats["stream_count"] * 12.0 + stats["max_stream_len"] * 1.5 + stats["quarter_notes"] * 0.25
            low_bpm_streams.append((score, dict(base_entry)))

        if (
            140.0 <= bpm <= 185.0
            and 4.2 <= sr <= 5.8
            and stats["stream_count"] <= 2
            and stats["quarter_ratio"] <= 0.15
            and (stats["jump_count"] >= 4 or slider_ratio >= 0.25)
        ):
            score = (
                stats["median_jump_spacing"]
                + stats["jump_count"] * 0.5
                + slider_ratio * 40.0
                - stats["quarter_notes"] * 1.0
            )
            clean_aim_warmup.append((score, dict(base_entry)))

    relaxed_finger_control.sort(key=lambda x: x[0], reverse=True)
    low_bpm_streams.sort(key=lambda x: x[0], reverse=True)
    clean_aim_warmup.sort(key=lambda x: x[0], reverse=True)

    return {
        "scanned_maps": scanned,
        "relaxed_finger_control": [item[1] for item in relaxed_finger_control[:10]],
        "low_bpm_streams": [item[1] for item in low_bpm_streams[:10]],
        "clean_aim_warmup": [item[1] for item in clean_aim_warmup[:10]],
    }


def analyze_osu_directory(
    osu_dir: Path,
    max_replays: int = 150,
    scan_songs_limit: int = 600,
) -> dict[str, Any]:
    """Run full osu! stable analysis on osu_dir and return JSON-serializable report."""
    warnings: list[str] = []

    osu_db_path = osu_dir / "osu!.db"
    db_header: dict[str, Any] = {}
    beatmaps: list[BeatmapEntry] = []
    if osu_db_path.is_file():
        db_header, beatmaps = parse_osu_db(osu_db_path)
    else:
        warnings.append(f"Missing osu!.db at {osu_db_path}")

    beatmaps_by_md5: dict[str, BeatmapEntry] = {b.md5_hash: b for b in beatmaps if b.md5_hash}

    scores_db_path = osu_dir / "scores.db"
    scores: list[ScoreEntry] = []
    if scores_db_path.is_file():
        _scores_ver, scores = parse_scores_db(scores_db_path)
    else:
        warnings.append(f"Missing scores.db at {scores_db_path}")

    collection_db_path = osu_dir / "collection.db"
    collections: list[CollectionEntry] = []
    if collection_db_path.is_file():
        _coll_ver, collections = parse_collection_db(collection_db_path)
    else:
        warnings.append(f"Missing collection.db at {collection_db_path}")

    summary, notable_scores = analyze_summary_and_notable(
        beatmaps_by_md5=beatmaps_by_md5,
        beatmaps=beatmaps,
        scores=scores,
        collections=collections,
    )
    replay_analysis = analyze_replays(
        osu_dir=osu_dir,
        beatmaps_by_md5=beatmaps_by_md5,
        max_replays=max_replays,
    )
    library_recommendations = recommend_library_maps(
        osu_dir=osu_dir,
        beatmaps=beatmaps,
        scan_songs_limit=scan_songs_limit,
    )

    return {
        "generated_at_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "osu_dir": str(osu_dir),
        "osu_db_header": db_header,
        "warnings": warnings,
        "summary": summary,
        "notable_scores": notable_scores,
        "replay_analysis": replay_analysis,
        "library_recommendations": library_recommendations,
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Zero-dependency osu! stable database, score, replay, and library analyzer."
    )
    parser.add_argument(
        "--osu-dir",
        required=True,
        type=Path,
        help="Path to the osu! stable installation directory.",
    )
    parser.add_argument(
        "--out",
        required=True,
        type=Path,
        help="Output JSON report file path.",
    )
    parser.add_argument(
        "--max-replays",
        type=int,
        default=150,
        help="Maximum number of standard-mode replays (>= 80 taps) to analyze (default: 150).",
    )
    parser.add_argument(
        "--scan-songs-limit",
        type=int,
        default=600,
        help="Maximum number of candidate .osu files to scan for library recommendations (default: 600).",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    osu_dir = args.osu_dir
    if not osu_dir.exists() or not osu_dir.is_dir():
        print(f"Error: --osu-dir does not exist or is not a directory: {osu_dir}", file=sys.stderr)
        return 2

    report = analyze_osu_directory(
        osu_dir=osu_dir,
        max_replays=max(0, args.max_replays),
        scan_songs_limit=max(0, args.scan_songs_limit),
    )

    out_path: Path = args.out
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
