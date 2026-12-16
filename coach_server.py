"""Live watcher and thread-safe HTTP API server for osu! Live Coach."""

from __future__ import annotations

import argparse
import base64
import binascii
from collections import Counter
from datetime import datetime, timezone
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import lzma
import os
from pathlib import Path
import re
import sys
import threading
import time
from typing import Any
from urllib.parse import parse_qs, unquote, urlparse
import uuid

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import coach_engine as ce
import osu_analyzer as oa
import osu_collections as oc

DEFAULT_OSU_DIR = os.environ.get("OSU_DIR", r"D:\Games\Osu!")

FALLBACK_HTML = """<!doctype html>
<html lang="en">
<head><meta charset="utf-8"><title>osu! Live Coach</title></head>
<body style="font-family:sans-serif;background:#111;color:#eee;padding:2rem;">
  <h1>osu! Live Coach Backend</h1>
  <p>API is running. Endpoints: <code>/api/state</code>, <code>/api/training</code>, <code>/api/maps/search</code>, <code>/api/practice/list</code>.</p>
</body>
</html>
"""


def _utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _summarize_replay_for_state(r: dict[str, Any]) -> dict[str, Any]:
    out = {k: v for k, v in r.items() if k != "misses"}
    out["miss_count"] = len(r.get("misses") or [])
    return out


def _list_sorted_osr(folder: Path) -> list[Path]:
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


def _sanitize_osr_filename(filename: str | None) -> str:
    base = Path(str(filename or "uploaded.osr")).name
    cleaned = re.sub(r"[^A-Za-z0-9._ -]+", "_", base).strip(" .")
    if not cleaned:
        cleaned = "uploaded.osr"
    if not cleaned.lower().endswith(".osr"):
        cleaned += ".osr"
    return cleaned


class CoachService:
    """Thread-safe state manager and background .osr file watcher."""

    def __init__(
        self,
        osu_dir: str | Path = DEFAULT_OSU_DIR,
        preload: int = 25,
        poll_interval: float = 0.5,
        watch: bool = True,
        manifest_path: str | Path = "coach_created_files.json",
        cache_path: str | Path = "coach_cache.json",
        ui_path: str | Path | None = None,
        upload_dir: str | Path | None = None,
    ) -> None:
        self.osu_dir = Path(osu_dir)
        self.preload = max(0, int(preload))
        self.poll_interval = max(0.05, float(poll_interval))
        self.watch_enabled = bool(watch)
        self.manifest_path = Path(manifest_path)
        self.cache_path = Path(cache_path)
        self.ui_path = Path(ui_path) if ui_path else (_THIS_DIR / "coach_ui.html")
        self.upload_dir = Path(upload_dir) if upload_dir else (_THIS_DIR / "coach_uploaded_replays")

        self._lock = threading.RLock()
        self._collections_lock = threading.Lock()
        self.index: dict[str, Any] = {
            "osu_dir": str(self.osu_dir),
            "db_header": {},
            "beatmaps": [],
            "all_beatmaps_count": 0,
            "all_beatmaps_by_md5": {},
            "beatmaps_by_md5": {},
            "scores": [],
            "collections": [],
            "collection_md5s": set(),
            "pattern_cache": {},
        }
        self.primary_player: str = ""
        self.replays: list[dict[str, Any]] = []
        self._replays_by_id: dict[str, dict[str, Any]] = {}
        self._replay_data_by_id: dict[str, oa.ReplayData] = {}
        self._osu_map_cache: dict[Path, oa.OsuBeatmap | None] = {}

        self._ingested_paths: set[str] = set()
        self._startup_sigs: dict[str, tuple[int, float]] = {}
        self._pending_sigs: dict[str, tuple[int, float]] = {}
        self._fail_counts: dict[str, int] = {}

        self.rolling_drunkdeer: dict[str, Any] = ce.aggregate_rolling_drunkdeer([])
        self.fatigue: dict[str, Any] = ce.compute_session_fatigue([])
        self.training_plan: dict[str, Any] = ce.build_training_plan(self.index, [])
        self.next_action: dict[str, Any] = ce.compute_next_action(None, self.fatigue, self.training_plan, [])
        self.last_scan_utc: str | None = None

        self._stop_event = threading.Event()
        self._watcher_thread: threading.Thread | None = None

    def _is_pro_ref(self, player: str | None) -> bool:
        p_name = str(player or "").strip()
        return bool(
            self.primary_player
            and p_name
            and p_name.lower() != self.primary_player.lower()
        )

    def _resolve_beatmap_from_songs_md5(self, beatmap_md5: str) -> tuple[oa.BeatmapEntry | None, oa.OsuBeatmap | None, Path | None]:
        """Fallback lookup for newly edited/created .osu diffs not yet flushed to osu!.db."""
        songs_dir = self.osu_dir / "Songs"
        if not beatmap_md5 or not songs_dir.is_dir():
            return None, None, None
        target = beatmap_md5.lower()
        try:
            folders = sorted(
                (p for p in songs_dir.iterdir() if p.is_dir()),
                key=lambda p: p.stat().st_mtime,
                reverse=True,
            )[:60]
        except OSError:
            return None, None, None

        for folder in folders:
            try:
                osu_files = list(folder.glob("*.osu"))
            except OSError:
                continue
            for f in osu_files:
                try:
                    raw = f.read_bytes()
                    if hashlib.md5(raw).hexdigest().lower() != target:
                        continue
                    osu_map = oa.parse_osu_file(f)
                    meta: dict[str, str] = {}
                    in_meta = False
                    for line in raw.decode("utf-8", errors="replace").splitlines():
                        s = line.strip()
                        if s.startswith("["):
                            in_meta = (s == "[Metadata]")
                            continue
                        if in_meta and ":" in s:
                            k, v = s.split(":", 1)
                            meta[k.strip()] = v.strip()
                    primary_bpm = oa.compute_primary_bpm(osu_map.timing_points, 0)
                    entry = oa.BeatmapEntry(
                        artist=meta.get("Artist", ""),
                        artist_unicode=meta.get("ArtistUnicode", meta.get("Artist", "")),
                        title=meta.get("Title", f.stem),
                        title_unicode=meta.get("TitleUnicode", meta.get("Title", f.stem)),
                        creator=meta.get("Creator", ""),
                        difficulty=meta.get("Version", ""),
                        audio_filename="",
                        md5_hash=target,
                        osu_filename=f.name,
                        ranked_status=0,
                        n_circles=sum(1 for o in osu_map.hit_objects if o.is_circle),
                        n_sliders=sum(1 for o in osu_map.hit_objects if o.is_slider),
                        n_spinners=0,
                        last_mod_time=0,
                        ar=osu_map.ar,
                        cs=osu_map.cs,
                        hp=osu_map.hp,
                        od=osu_map.od,
                        slider_velocity=1.4,
                        std_sr={},
                        drain_time=0,
                        total_time=int(osu_map.hit_objects[-1].time) if osu_map.hit_objects else 0,
                        preview_time=0,
                        timing_points=osu_map.timing_points,
                        beatmap_id=0,
                        beatmapset_id=0,
                        thread_id=0,
                        gameplay_mode=0,
                        song_source="",
                        song_tags="",
                        folder_name=folder.name,
                        primary_bpm=primary_bpm,
                    )
                    self.index.setdefault("beatmaps_by_md5", {})[target] = entry
                    self.index.setdefault("all_beatmaps_by_md5", {})[target] = entry
                    self._osu_map_cache[f] = osu_map
                    return entry, osu_map, f
                except Exception:
                    continue
        return None, None, None

    def _resolve_beatmap(self, beatmap_md5: str) -> tuple[oa.BeatmapEntry | None, oa.OsuBeatmap | None, Path | None]:
        bmap_entry = self.index.get("beatmaps_by_md5", {}).get(beatmap_md5)
        osu_map: oa.OsuBeatmap | None = None
        osu_path: Path | None = None
        if bmap_entry and bmap_entry.folder_name and bmap_entry.osu_filename:
            candidate = self.osu_dir / "Songs" / bmap_entry.folder_name / bmap_entry.osu_filename
            if candidate.is_file():
                osu_path = candidate
                if candidate not in self._osu_map_cache:
                    try:
                        self._osu_map_cache[candidate] = oa.parse_osu_file(candidate)
                    except Exception:
                        self._osu_map_cache[candidate] = None
                osu_map = self._osu_map_cache[candidate]
        if osu_map is None and beatmap_md5:
            return self._resolve_beatmap_from_songs_md5(beatmap_md5)
        return bmap_entry, osu_map, osu_path

    def _analyze_replay_obj(self, replay: oa.ReplayData) -> dict[str, Any]:
        bmap_entry, osu_map, osu_path = self._resolve_beatmap(replay.beatmap_md5)
        return ce.analyze_replay_deep(
            replay=replay,
            bmap_entry=bmap_entry,
            osu_map=osu_map,
            osu_path=osu_path,
        )

    def _recompute_aggregates_locked(self) -> None:
        self.replays.sort(key=lambda r: int(r.get("timestamp_ticks") or 0), reverse=True)
        user_replays = [r for r in self.replays if not r.get("is_pro_ref")]
        # Scope rolling DrunkDeer and session fatigue to the active session (within 12h of newest user play)
        session_replays = user_replays
        if user_replays:
            newest_ticks = int(user_replays[0].get("timestamp_ticks") or 0)
            if newest_ticks > 0:
                cutoff = newest_ticks - (12 * 3600 * 10_000_000)
                recent = [r for r in user_replays if int(r.get("timestamp_ticks") or 0) >= cutoff]
                session_replays = recent if recent else user_replays[:6]
        self.rolling_drunkdeer = ce.aggregate_rolling_drunkdeer(session_replays)
        self.fatigue = ce.compute_session_fatigue(session_replays)
        self.training_plan = ce.build_training_plan(self.index, user_replays)
        latest_user_replay = user_replays[0] if user_replays else None
        self.next_action = ce.compute_next_action(
            latest_user_replay,
            self.fatigue,
            self.training_plan,
            session_replays,
        )
        self.last_scan_utc = _utc_now_iso()

    def _unique_replay_id(self, autopsy: dict[str, Any]) -> str:
        base_id = str(autopsy["id"])
        if base_id not in self._replays_by_id:
            return base_id
        # Disambiguate if two files share replay_md5
        idx = 2
        while f"{base_id}_{idx}" in self._replays_by_id:
            idx += 1
        return f"{base_id}_{idx}"

    def initialize(self) -> None:
        """Load DBs, build library index, and preload newest replays."""
        self.rescan()

    def rescan(self) -> dict[str, Any]:
        """Full rescan of osu! DBs, all Replays/upload_dir replays, and up to self.preload Data/r replays."""
        with self._collections_lock:
            new_index = ce.build_library_index(
                self.osu_dir,
                cache_path=self.cache_path,
                max_inspect=120,
            )
            with self._lock:
                self.index = new_index
        priority_paths = _list_sorted_osr(self.upload_dir) + _list_sorted_osr(self.osu_dir / "Replays")
        data_r_paths = _list_sorted_osr(self.osu_dir / "Data" / "r")

        with self._lock:
            self._osu_map_cache.clear()
            self.replays = []
            self._replays_by_id = {}
            self._replay_data_by_id = {}
            self._ingested_paths.clear()
            self._startup_sigs.clear()
            self._pending_sigs.clear()
            self._fail_counts.clear()

            def _try_load(p: Path) -> bool:
                try:
                    resolved = str(p.resolve())
                    st = p.stat()
                    sig = (st.st_size, st.st_mtime)
                except OSError:
                    return False

                if resolved in self._ingested_paths or resolved in self._startup_sigs:
                    return False

                try:
                    replay = oa.parse_osr(p)
                except Exception:
                    self._startup_sigs[resolved] = sig
                    return False

                if replay.mode != 0:
                    self._startup_sigs[resolved] = sig
                    return False

                autopsy = self._analyze_replay_obj(replay)
                if autopsy["total_taps"] < 1:
                    self._startup_sigs[resolved] = sig
                    return False

                rid = self._unique_replay_id(autopsy)
                autopsy["id"] = rid
                self.replays.append(autopsy)
                self._replays_by_id[rid] = autopsy
                self._replay_data_by_id[rid] = replay
                self._ingested_paths.add(resolved)
                return True

            for p in priority_paths:
                _try_load(p)

            data_r_loaded = 0
            for p in data_r_paths:
                try:
                    resolved = str(p.resolve())
                    st = p.stat()
                    sig = (st.st_size, st.st_mtime)
                except OSError:
                    continue
                if resolved in self._ingested_paths or resolved in self._startup_sigs:
                    continue
                if data_r_loaded >= self.preload:
                    self._startup_sigs[resolved] = sig
                    continue
                if _try_load(p):
                    data_r_loaded += 1

            db_player = str((self.index.get("db_header") or {}).get("player_name") or "").strip()
            if db_player:
                self.primary_player = db_player
            else:
                player_counts = Counter(
                    str(r.get("player") or "").strip()
                    for r in self.replays
                    if str(r.get("player") or "").strip()
                )
                self.primary_player = player_counts.most_common(1)[0][0] if player_counts else ""

            for autopsy in self.replays:
                autopsy["is_pro_ref"] = self._is_pro_ref(autopsy.get("player"))

            self.replays.sort(key=lambda r: int(r.get("timestamp_ticks") or 0), reverse=True)
            self._recompute_aggregates_locked()
            return {
                "status": "ok",
                "replays_count": len(self.replays),
                "total_maps": len(self.index.get("beatmaps", [])),
                "last_scan_utc": self.last_scan_utc,
            }

    def poll_once(self) -> list[dict[str, Any]]:
        """Check upload_dir, Data/r, and Replays for newly created/stabilized .osr files."""
        ingested_now: list[dict[str, Any]] = []
        watch_dirs = [self.upload_dir, self.osu_dir / "Data" / "r", self.osu_dir / "Replays"]
        candidates: list[Path] = []
        for folder in watch_dirs:
            if not folder.is_dir():
                continue
            try:
                with os.scandir(folder) as it:
                    for entry in it:
                        if entry.is_file() and entry.name.lower().endswith(".osr"):
                            candidates.append(Path(entry.path))
            except OSError:
                continue

        for p in candidates:
            try:
                resolved = str(p.resolve())
                st = p.stat()
            except OSError:
                continue

            if st.st_size <= 0:
                continue

            sig = (st.st_size, st.st_mtime)
            with self._lock:
                if resolved in self._ingested_paths:
                    continue
                if resolved in self._startup_sigs and self._startup_sigs[resolved] == sig:
                    continue
                if self._fail_counts.get(resolved, 0) >= 5:
                    continue

                prev_sig = self._pending_sigs.get(resolved)
                if prev_sig != sig:
                    self._pending_sigs[resolved] = sig
                    continue

            # File size & mtime stable across two polls -> parse outside lock, then commit
            try:
                replay = oa.parse_osr(p)
            except (PermissionError, OSError, EOFError, lzma.LZMAError, ValueError):
                with self._lock:
                    self._fail_counts[resolved] = self._fail_counts.get(resolved, 0) + 1
                continue
            except Exception:
                with self._lock:
                    self._fail_counts[resolved] = 5
                continue

            if replay.mode != 0:
                with self._lock:
                    self._ingested_paths.add(resolved)
                    self._pending_sigs.pop(resolved, None)
                continue

            with self._lock:
                if resolved in self._ingested_paths:
                    continue
                autopsy = self._analyze_replay_obj(replay)
                if autopsy["total_taps"] < 1:
                    self._ingested_paths.add(resolved)
                    self._pending_sigs.pop(resolved, None)
                    continue

                rid = self._unique_replay_id(autopsy)
                autopsy["id"] = rid
                autopsy["is_pro_ref"] = self._is_pro_ref(autopsy.get("player"))
                self.replays.insert(0, autopsy)
                self._replays_by_id[rid] = autopsy
                self._replay_data_by_id[rid] = replay
                self._ingested_paths.add(resolved)
                self._pending_sigs.pop(resolved, None)
                self._startup_sigs.pop(resolved, None)
                self._recompute_aggregates_locked()
                ingested_now.append(autopsy)

        return ingested_now

    def ingest_uploaded_replay(self, filename: str | None, data_b64: str) -> dict[str, Any]:
        """Validate, save safely inside upload_dir, and ingest a base64-encoded .osr replay."""
        if not data_b64 or not isinstance(data_b64, str):
            raise ValueError("Missing required field: data_b64")
        b64_payload = data_b64.strip()
        if b64_payload.startswith("data:") and "," in b64_payload:
            b64_payload = b64_payload.split(",", 1)[1].strip()
        try:
            raw_bytes = base64.b64decode(b64_payload, validate=True)
        except (binascii.Error, ValueError) as exc:
            raise ValueError("Invalid base64 replay data") from exc
        if not raw_bytes:
            raise ValueError("Uploaded replay data is empty")

        safe_name = _sanitize_osr_filename(filename)
        self.upload_dir.mkdir(parents=True, exist_ok=True)
        upload_root = self.upload_dir.resolve()

        tmp_path = upload_root / f".tmp_{uuid.uuid4().hex}.osr"
        tmp_path.write_bytes(raw_bytes)
        try:
            replay = oa.parse_osr(tmp_path)
            if replay.mode != 0:
                raise ValueError("Only osu!standard (mode 0) replays are supported")

            stem = Path(safe_name).stem
            suffix = Path(safe_name).suffix or ".osr"
            dest_path = upload_root / safe_name
            counter = 2
            while dest_path.exists():
                dest_path = upload_root / f"{stem}_{counter}{suffix}"
                counter += 1
            if dest_path.resolve().parent != upload_root:
                raise ValueError("Invalid upload filename")

            tmp_path.replace(dest_path)
            replay.path = str(dest_path)
        except Exception as exc:
            tmp_path.unlink(missing_ok=True)
            if isinstance(exc, ValueError):
                raise
            raise ValueError(f"Invalid .osr replay file: {exc}") from exc

        with self._lock:
            autopsy = self._analyze_replay_obj(replay)
            if autopsy["total_taps"] < 1:
                dest_path.unlink(missing_ok=True)
                raise ValueError("Uploaded replay contains no key taps")
            rid = self._unique_replay_id(autopsy)
            autopsy["id"] = rid
            autopsy["file"] = dest_path.name
            autopsy["path"] = str(dest_path)
            autopsy["is_pro_ref"] = self._is_pro_ref(autopsy.get("player"))
            self.replays.insert(0, autopsy)
            self._replays_by_id[rid] = autopsy
            self._replay_data_by_id[rid] = replay
            self._ingested_paths.add(str(dest_path.resolve()))
            self._recompute_aggregates_locked()
            return {"status": "ok", "replay": _summarize_replay_for_state(autopsy)}

    def start_watcher(self) -> None:
        if not self.watch_enabled:
            return
        if self._watcher_thread and self._watcher_thread.is_alive():
            return
        self._stop_event.clear()

        def _loop() -> None:
            while not self._stop_event.is_set():
                try:
                    self.poll_once()
                except Exception:
                    pass
                self._stop_event.wait(self.poll_interval)

        self._watcher_thread = threading.Thread(
            target=_loop, name="osu-coach-watcher", daemon=True
        )
        self._watcher_thread.start()

    def stop_watcher(self) -> None:
        self._stop_event.set()
        if self._watcher_thread and self._watcher_thread.is_alive():
            self._watcher_thread.join(timeout=3.0)
        self._watcher_thread = None

    def get_state_payload(self) -> dict[str, Any]:
        with self._lock:
            user_replays = [r for r in self.replays if not r.get("is_pro_ref")]
            pro_replays = [r for r in self.replays if r.get("is_pro_ref")]
            user_replays.sort(key=lambda r: int(r.get("timestamp_ticks") or 0), reverse=True)
            pro_replays.sort(key=lambda r: int(r.get("timestamp_ticks") or 0), reverse=True)

            same_map_pairs: list[dict[str, Any]] = []
            for u in user_replays:
                u_md5 = u.get("beatmap_md5")
                if not u_md5:
                    continue
                for p in pro_replays:
                    if p.get("beatmap_md5") == u_md5:
                        same_map_pairs.append(
                            {
                                "beatmap_md5": u_md5,
                                "title": u.get("title") or p.get("title"),
                                "difficulty": u.get("difficulty") or p.get("difficulty"),
                                "user_replay_id": u["id"],
                                "pro_replay_id": p["id"],
                                "pro_player": p.get("player"),
                            }
                        )

            return {
                "status": "ok",
                "osu_dir": str(self.osu_dir),
                "primary_player": self.primary_player,
                "watching": bool(self._watcher_thread and self._watcher_thread.is_alive()),
                "last_scan_utc": self.last_scan_utc,
                "library_stats": {
                    "total_maps": self.index.get("all_beatmaps_count", 0),
                    "std_maps": len(self.index.get("beatmaps", [])),
                    "total_scores": len(self.index.get("scores", [])),
                    "collections_count": len(self.index.get("collections", [])),
                },
                "replays": [_summarize_replay_for_state(r) for r in user_replays],
                "pro_replays": [_summarize_replay_for_state(r) for r in pro_replays],
                "same_map_pairs": same_map_pairs,
                "rolling_drunkdeer": self.rolling_drunkdeer,
                "fatigue": self.fatigue,
                "next_action": self.next_action,
                "training": {
                    "completed_phases": self.training_plan.get("completed_phases", 0),
                    "phases": [
                        {
                            "phase": p["phase"],
                            "name": p["name"],
                            "passed": p["passed"],
                            "attempt_count": p["attempt_count"],
                            "best_attempt": p["best_attempt"],
                        }
                        for p in self.training_plan.get("phases", [])
                    ],
                },
            }

    def get_replay(self, replay_id: str) -> dict[str, Any] | None:
        with self._lock:
            return self._replays_by_id.get(replay_id)

    def compare_replays_by_id(self, user_id: str, pro_id: str) -> dict[str, Any] | None:
        with self._lock:
            if not user_id or not pro_id:
                return None
            user = self._replays_by_id.get(user_id)
            pro = self._replays_by_id.get(pro_id)
            if user is None or pro is None:
                return None
            return ce.compare_replays(user, pro)

    def get_replay_miss(
        self, replay_id: str, miss_idx: int, ghost_id: str | None = None
    ) -> dict[str, Any] | None:
        with self._lock:
            r = self._replays_by_id.get(replay_id)
            if not r:
                return None
            misses = r.get("misses") or []
            if miss_idx < 0 or miss_idx >= len(misses):
                return None

            md5 = r.get("beatmap_md5")
            same_map_pros = [
                p
                for p in self.replays
                if p.get("is_pro_ref")
                and p["id"] != replay_id
                and md5
                and p.get("beatmap_md5") == md5
            ]
            available_ghosts = [
                {
                    "id": p["id"],
                    "player": p.get("player"),
                    "mods_str": p.get("mods_str"),
                    "acc": p.get("acc"),
                    "nmiss": p.get("nmiss"),
                }
                for p in same_map_pros
            ]

            chosen_pro: dict[str, Any] | None = None
            if ghost_id is not None and ghost_id.strip().lower() == "none":
                chosen_pro = None
            elif ghost_id:
                cand = self._replays_by_id.get(ghost_id)
                if cand is not None and cand["id"] != replay_id and md5 and cand.get("beatmap_md5") == md5:
                    chosen_pro = cand
            elif same_map_pros:
                chosen_pro = same_map_pros[0]

            miss = misses[miss_idx]
            ghost: dict[str, Any] | None = None
            if chosen_pro is not None:
                pro_source = self._replay_data_by_id.get(chosen_pro["id"]) or chosen_pro["path"]
                bmap_entry, osu_map, _ = self._resolve_beatmap(md5 or "")
                ghost = ce.extract_ghost_window(
                    pro_replay_path=pro_source,
                    bmap_entry=bmap_entry,
                    osu_map=osu_map,
                    target_obj_index=int(miss["obj_index"]),
                    target_obj_time_bm=float(miss["time_ms"]),
                    target_mods=int(r.get("mods") or 0),
                    radius=float(r.get("radius") or 36.48),
                )
                if ghost is not None:
                    ghost["id"] = chosen_pro["id"]

            return {
                "replay_id": replay_id,
                "title": r.get("title"),
                "difficulty": r.get("difficulty"),
                "mods_str": r.get("mods_str"),
                "clock_rate": r.get("clock_rate"),
                "cs": r.get("cs"),
                "od": r.get("od"),
                "ar": r.get("ar"),
                "eff_cs": r.get("eff_cs"),
                "eff_od": r.get("eff_od"),
                "eff_ar": r.get("eff_ar"),
                "miss": miss,
                "ghost": ghost,
                "available_ghosts": available_ghosts,
            }

    def get_training_payload(self) -> dict[str, Any]:
        with self._lock:
            return self.training_plan

    def search_maps(
        self,
        query: str = "",
        sr_min: float | None = None,
        sr_max: float | None = None,
        bpm_min: float | None = None,
        bpm_max: float | None = None,
        mod: str = "NM",
        limit: int = 50,
    ) -> dict[str, Any]:
        with self._lock:
            maps = ce.search_library_maps(
                self.index,
                query=query,
                sr_min=sr_min,
                sr_max=sr_max,
                bpm_min=bpm_min,
                bpm_max=bpm_max,
                mod=mod,
                limit=limit,
            )
            return {"maps": maps, "count": len(maps)}

    def get_local_collections(self) -> dict[str, Any]:
        """Read the current collection.db so UI state never depends on a stale scan."""
        path = self.osu_dir / "collection.db"
        with self._collections_lock:
            exists = path.is_file()
            if exists:
                document = oc.parse_collection_bytes(path.read_bytes())
                records = document.records
                version = document.version
            else:
                records = []
                version = None
        collections = [
            {"index": i, "name": record.name, "beatmap_count": len(record.md5s)}
            for i, record in enumerate(records)
        ]
        return {
            "exists": exists,
            "version": version,
            "collections": collections,
            "count": len(collections),
        }

    def import_community_collection(
        self,
        collection_id: str,
        target_index: int | None = None,
        expected_target_name: str | None = None,
    ) -> dict[str, Any]:
        detail = oc.OsuCollectorClient().get_collection(collection_id)
        collection_name = detail.get("name")
        if not isinstance(collection_name, str) or not collection_name.strip():
            raise oc.CollectionRequestError("osu!Collector returned a collection without a name")
        checksums = oc.extract_collection_checksums(detail)

        with self._lock:
            local_index = self.index.get("all_beatmaps_by_md5") or self.index.get("beatmaps_by_md5", {})
            owned_md5s = {
                str(md5).lower()
                for md5 in local_index.keys()
                if md5
            }
            db_version = self.index.get("db_header", {}).get("version")
        with self._collections_lock:
            result = oc.merge_collection_db(
                self.osu_dir / "collection.db",
                collection_name,
                checksums,
                owned_md5s=owned_md5s,
                target_index=target_index,
                expected_target_name=expected_target_name,
                missing_version=int(db_version) if db_version is not None else None,
            )

        with self._lock:
            records = result["collections"]
            self.index["collections"] = [oa.CollectionEntry(name=r.name, md5s=list(r.md5s)) for r in records]
            self.index["collection_md5s"] = {
                md5.lower() for record in records for md5 in record.md5s
            }
            # Rebuild collection-dependent recommendations immediately after the write.
            self._recompute_aggregates_locked()

        result.pop("collections", None)
        result.pop("backup_path", None)
        result["collection_count"] = len(records)
        return result


class _CoachThreadingHTTPServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, server_address: tuple[str, int], service: CoachService) -> None:
        self.service = service
        super().__init__(server_address, CoachRequestHandler)


class CoachRequestHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, format: str, *args: Any) -> None:  # noqa: A002
        return

    def _send_cors_headers(self) -> None:
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")

    def _send_json(self, status: int, payload: Any) -> None:
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self._send_cors_headers()
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _send_html(self, status: int, html: str) -> None:
        body = html.encode("utf-8")
        self.send_response(status)
        self._send_cors_headers()
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _read_json_body(self) -> dict[str, Any]:
        raw_len = self.headers.get("Content-Length")
        if not raw_len:
            return {}
        try:
            length = int(raw_len)
        except ValueError as exc:
            raise ValueError("Invalid Content-Length") from exc
        if length <= 0:
            return {}
        raw = self.rfile.read(length)
        data = json.loads(raw.decode("utf-8"))
        if not isinstance(data, dict):
            raise ValueError("JSON body must be an object")
        return data

    def do_OPTIONS(self) -> None:
        self.send_response(204)
        self._send_cors_headers()
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self) -> None:
        svc: CoachService = self.server.service  # type: ignore[attr-defined]
        parsed = urlparse(self.path)
        path = parsed.path
        qs = parse_qs(parsed.query)

        try:
            if path == "/" or path == "/index.html":
                if svc.ui_path.is_file():
                    self._send_html(200, svc.ui_path.read_text(encoding="utf-8", errors="replace"))
                else:
                    self._send_html(200, FALLBACK_HTML)
                return

            if path == "/api/state":
                self._send_json(200, svc.get_state_payload())
                return

            if path == "/api/training":
                self._send_json(200, svc.get_training_payload())
                return

            if path == "/api/maps/search":
                def _opt_float(key: str) -> float | None:
                    vals = qs.get(key)
                    if not vals or vals[0] == "":
                        return None
                    return float(vals[0])

                query = (qs.get("q") or qs.get("query") or [""])[0]
                mod = (qs.get("mod") or ["NM"])[0]
                limit_vals = qs.get("limit")
                limit = int(limit_vals[0]) if limit_vals and limit_vals[0] else 50
                res = svc.search_maps(
                    query=query,
                    sr_min=_opt_float("sr_min"),
                    sr_max=_opt_float("sr_max"),
                    bpm_min=_opt_float("bpm_min"),
                    bpm_max=_opt_float("bpm_max"),
                    mod=mod,
                    limit=limit,
                )
                self._send_json(200, res)
                return

            if path == "/api/collections/local":
                self._send_json(200, svc.get_local_collections())
                return

            if path in {"/api/collections/popular", "/api/collections/recent", "/api/collections/search"}:
                kind = path.rsplit("/", 1)[-1]
                per_page_vals = qs.get("per_page") or qs.get("perPage")
                per_page = int(per_page_vals[0]) if per_page_vals and per_page_vals[0] else 20
                cursor = (qs.get("cursor") or [None])[0]
                query = (qs.get("q") or qs.get("search") or [""])[0]
                payload = oc.OsuCollectorClient().list_collections(
                    kind, query=query, cursor=cursor, per_page=per_page
                )
                self._send_json(200, payload)
                return

            if path.startswith("/api/collections/"):
                parts = [unquote(part) for part in path.split("/") if part]
                if len(parts) == 4 and parts[3] == "beatmaps":
                    per_page_vals = qs.get("per_page") or qs.get("perPage")
                    per_page = int(per_page_vals[0]) if per_page_vals and per_page_vals[0] else 20
                    cursor = (qs.get("cursor") or [None])[0]
                    payload = oc.OsuCollectorClient().get_beatmaps(
                        parts[2], cursor=cursor, per_page=per_page
                    )
                    self._send_json(200, payload)
                    return
                if len(parts) == 3:
                    payload = oc.OsuCollectorClient().get_collection(parts[2])
                    self._send_json(200, payload)
                    return

            if path == "/api/practice/list":
                entries = ce._load_manifest(svc.manifest_path)
                enriched = []
                for e in entries:
                    item = dict(e)
                    item["osu_exists"] = bool(e.get("osu_path") and Path(e["osu_path"]).is_file())
                    item["audio_exists"] = bool(e.get("audio_path") and Path(e["audio_path"]).is_file())
                    enriched.append(item)
                self._send_json(200, {"files": enriched, "count": len(enriched)})
                return

            if path == "/api/compare":
                user_id = (qs.get("user_id") or [""])[0]
                pro_id = (qs.get("pro_id") or [""])[0]
                res = svc.compare_replays_by_id(user_id, pro_id)
                if res is None:
                    self._send_json(404, {"error": "Replay not found for comparison"})
                else:
                    self._send_json(200, res)
                return

            if path.startswith("/api/replay/"):
                parts = [unquote(p) for p in path.split("/") if p]
                # /api/replay/<id> -> ['api', 'replay', '<id>']
                if len(parts) == 3:
                    data = svc.get_replay(parts[2])
                    if data is None:
                        self._send_json(404, {"error": f"Replay not found: {parts[2]}"})
                    else:
                        self._send_json(200, data)
                    return
                # /api/replay/<id>/miss/<idx> -> ['api', 'replay', '<id>', 'miss', '<idx>']
                if len(parts) == 5 and parts[3] == "miss":
                    try:
                        miss_idx = int(parts[4])
                    except ValueError:
                        self._send_json(400, {"error": f"Invalid miss index: {parts[4]}"})
                        return
                    ghost_vals = qs.get("ghost_id")
                    ghost_id = ghost_vals[0] if ghost_vals else None
                    data = svc.get_replay_miss(parts[2], miss_idx, ghost_id=ghost_id)
                    if data is None:
                        self._send_json(404, {"error": "Replay or miss index not found"})
                    else:
                        self._send_json(200, data)
                    return

            self._send_json(404, {"error": f"Unknown endpoint: {path}"})
        except oc.CollectionRequestError as exc:
            self._send_json(exc.status_code, {"error": str(exc)})
        except ValueError as exc:
            self._send_json(400, {"error": str(exc)})
        except Exception as exc:
            self._send_json(500, {"error": str(exc)})

    def do_POST(self) -> None:
        svc: CoachService = self.server.service  # type: ignore[attr-defined]
        path = urlparse(self.path).path

        try:
            if path == "/api/practice/generate":
                body = self._read_json_body()
                osu_path = body.get("osu_path")
                if not osu_path:
                    self._send_json(400, {"error": "Missing required field: osu_path"})
                    return
                start_ms = body.get("start_ms")
                end_ms = body.get("end_ms")
                ar = float(body["ar"]) if body.get("ar") is not None else None
                od = float(body["od"]) if body.get("od") is not None else None
                cs = float(body["cs"]) if body.get("cs") is not None else None
                preserve_pitch = bool(body.get("preserve_pitch", True))
                rates = body.get("rates")

                if rates is not None:
                    if not isinstance(rates, list) or not rates:
                        self._send_json(400, {"error": "rates must be a non-empty list"})
                        return
                    created = ce.generate_practice_ladder(
                        osu_path=osu_path,
                        rates=[float(r) for r in rates],
                        start_ms=start_ms,
                        end_ms=end_ms,
                        ar=ar,
                        od=od,
                        cs=cs,
                        preserve_pitch=preserve_pitch,
                        manifest_path=svc.manifest_path,
                    )
                else:
                    rate = float(body.get("rate", 1.0))
                    created = [
                        ce.generate_practice_diff(
                            osu_path=osu_path,
                            rate=rate,
                            start_ms=start_ms,
                            end_ms=end_ms,
                            ar=ar,
                            od=od,
                            cs=cs,
                            preserve_pitch=preserve_pitch,
                            manifest_path=svc.manifest_path,
                        )
                    ]
                self._send_json(200, {"created": created, "count": len(created), "diff": created[0]})
                return

            if path == "/api/practice/cleanup":
                body = self._read_json_body()
                osu_paths = body.get("osu_paths")
                res = ce.cleanup_practice_files(
                    manifest_path=svc.manifest_path,
                    osu_paths=osu_paths,
                )
                self._send_json(200, res)
                return

            if path == "/api/replays/upload":
                body = self._read_json_body()
                filename = body.get("filename")
                data_b64 = body.get("data_b64")
                res = svc.ingest_uploaded_replay(filename=filename, data_b64=data_b64)
                self._send_json(200, res)
                return

            if path == "/api/rescan":
                res = svc.rescan()
                self._send_json(200, res)
                return

            if path == "/api/collections/import":
                body = self._read_json_body()
                collection_id = body.get("collection_id")
                if isinstance(collection_id, int) and not isinstance(collection_id, bool):
                    collection_id = str(collection_id)
                if not isinstance(collection_id, str):
                    self._send_json(400, {"error": "Missing required field: collection_id"})
                    return
                target_index = body.get("target_index")
                if target_index is not None and (not isinstance(target_index, int) or isinstance(target_index, bool)):
                    self._send_json(400, {"error": "target_index must be an integer or null"})
                    return
                expected_target_name = body.get("target_name")
                if expected_target_name is not None and not isinstance(expected_target_name, str):
                    self._send_json(400, {"error": "target_name must be a string or null"})
                    return
                result = svc.import_community_collection(
                    collection_id,
                    target_index=target_index,
                    expected_target_name=expected_target_name,
                )
                self._send_json(200, result)
                return

            self._send_json(404, {"error": f"Unknown endpoint: {path}"})
        except FileNotFoundError as exc:
            self._send_json(404, {"error": str(exc)})
        except (ValueError, json.JSONDecodeError) as exc:
            self._send_json(400, {"error": str(exc)})
        except oc.CollectionRequestError as exc:
            self._send_json(exc.status_code, {"error": str(exc)})
        except Exception as exc:
            self._send_json(500, {"error": str(exc)})


class CoachHTTPServer:
    """Wrapper managing CoachService + ThreadingHTTPServer lifecycle."""

    def __init__(self, service: CoachService, host: str = "127.0.0.1", port: int = 8765) -> None:
        self.service = service
        self.httpd = _CoachThreadingHTTPServer((host, port), service)
        self.host = self.httpd.server_address[0]
        self.port = self.httpd.server_address[1]
        self._server_thread: threading.Thread | None = None

    def start(self, initialize: bool = True) -> None:
        if initialize:
            self.service.initialize()
        self.service.start_watcher()
        self._server_thread = threading.Thread(
            target=self.httpd.serve_forever, name="osu-coach-http", daemon=True
        )
        self._server_thread.start()

    def stop(self) -> None:
        self.service.stop_watcher()
        self.httpd.shutdown()
        self.httpd.server_close()
        if self._server_thread and self._server_thread.is_alive():
            self._server_thread.join(timeout=3.0)
        self._server_thread = None


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="osu! Live Coach watcher and HTTP API server.")
    parser.add_argument("--osu-dir", type=Path, default=Path(DEFAULT_OSU_DIR))
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--preload", type=int, default=25)
    parser.add_argument("--poll-interval", type=float, default=0.5)
    parser.add_argument("--no-watch", action="store_true")
    parser.add_argument("--manifest-path", type=Path, default=Path("coach_created_files.json"))
    parser.add_argument("--cache-path", type=Path, default=Path("coach_cache.json"))
    parser.add_argument(
        "--ui-path", type=Path, default=_THIS_DIR / "coach_ui.html"
    )
    parser.add_argument(
        "--upload-dir", type=Path, default=_THIS_DIR / "coach_uploaded_replays"
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_arg_parser().parse_args(argv)
    service = CoachService(
        osu_dir=args.osu_dir,
        preload=args.preload,
        poll_interval=args.poll_interval,
        watch=not args.no_watch,
        manifest_path=args.manifest_path,
        cache_path=args.cache_path,
        ui_path=args.ui_path,
        upload_dir=args.upload_dir,
    )
    server = CoachHTTPServer(service, host=args.host, port=args.port)
    server.start(initialize=True)
    print(f"osu! Live Coach listening on http://{server.host}:{server.port}", flush=True)
    try:
        while True:
            time.sleep(0.5)
    except KeyboardInterrupt:
        pass
    finally:
        server.stop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
