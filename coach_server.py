"""Live watcher and thread-safe HTTP API server for osu! Live Coach."""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import lzma
import os
from pathlib import Path
import sys
import threading
import time
from typing import Any
from urllib.parse import parse_qs, unquote, urlparse

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import coach_engine as ce
import osu_analyzer as oa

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


class CoachService:
    """Thread-safe state manager and background .osr file watcher."""

    def __init__(
        self,
        osu_dir: str | Path = DEFAULT_OSU_DIR,
        preload: int = 25,
        poll_interval: float = 1.5,
        watch: bool = True,
        manifest_path: str | Path = "coach_created_files.json",
        cache_path: str | Path = "coach_cache.json",
        ui_path: str | Path | None = None,
    ) -> None:
        self.osu_dir = Path(osu_dir)
        self.preload = max(0, int(preload))
        self.poll_interval = max(0.05, float(poll_interval))
        self.watch_enabled = bool(watch)
        self.manifest_path = Path(manifest_path)
        self.cache_path = Path(cache_path)
        self.ui_path = Path(ui_path) if ui_path else (_THIS_DIR / "coach_ui.html")

        self._lock = threading.RLock()
        self.index: dict[str, Any] = {
            "osu_dir": str(self.osu_dir),
            "db_header": {},
            "beatmaps": [],
            "all_beatmaps_count": 0,
            "beatmaps_by_md5": {},
            "scores": [],
            "collections": [],
            "collection_md5s": set(),
            "pattern_cache": {},
        }
        self.replays: list[dict[str, Any]] = []
        self._replays_by_id: dict[str, dict[str, Any]] = {}
        self._osu_map_cache: dict[Path, oa.OsuBeatmap | None] = {}

        self._ingested_paths: set[str] = set()
        self._startup_sigs: dict[str, tuple[int, float]] = {}
        self._pending_sigs: dict[str, tuple[int, float]] = {}
        self._fail_counts: dict[str, int] = {}

        self.rolling_drunkdeer: dict[str, Any] = ce.aggregate_rolling_drunkdeer([])
        self.fatigue: dict[str, Any] = ce.compute_session_fatigue([])
        self.training_plan: dict[str, Any] = ce.build_training_plan(self.index, [])
        self.last_scan_utc: str | None = None

        self._stop_event = threading.Event()
        self._watcher_thread: threading.Thread | None = None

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
        self.rolling_drunkdeer = ce.aggregate_rolling_drunkdeer(self.replays)
        self.fatigue = ce.compute_session_fatigue(self.replays)
        self.training_plan = ce.build_training_plan(self.index, self.replays)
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
        """Full rescan of osu! DBs and preload up to self.preload replays."""
        new_index = ce.build_library_index(
            self.osu_dir,
            cache_path=self.cache_path,
            max_inspect=120,
        )
        candidate_paths = oa._collect_replay_paths(self.osu_dir)

        with self._lock:
            self.index = new_index
            self._osu_map_cache.clear()
            self.replays = []
            self._replays_by_id = {}
            self._ingested_paths.clear()
            self._startup_sigs.clear()
            self._pending_sigs.clear()
            self._fail_counts.clear()

            for p in candidate_paths:
                try:
                    resolved = str(p.resolve())
                    st = p.stat()
                    sig = (st.st_size, st.st_mtime)
                except OSError:
                    continue

                if len(self.replays) >= self.preload:
                    self._startup_sigs[resolved] = sig
                    continue

                try:
                    replay = oa.parse_osr(p)
                except Exception:
                    self._startup_sigs[resolved] = sig
                    continue

                if replay.mode != 0:
                    self._startup_sigs[resolved] = sig
                    continue

                autopsy = self._analyze_replay_obj(replay)
                if autopsy["total_taps"] < 1:
                    self._startup_sigs[resolved] = sig
                    continue

                rid = self._unique_replay_id(autopsy)
                autopsy["id"] = rid
                self.replays.append(autopsy)
                self._replays_by_id[rid] = autopsy
                self._ingested_paths.add(resolved)

            self._recompute_aggregates_locked()
            return {
                "status": "ok",
                "replays_count": len(self.replays),
                "total_maps": len(self.index.get("beatmaps", [])),
                "last_scan_utc": self.last_scan_utc,
            }

    def poll_once(self) -> list[dict[str, Any]]:
        """Check Data/r and Replays for newly created/stabilized .osr files."""
        ingested_now: list[dict[str, Any]] = []
        watch_dirs = [self.osu_dir / "Data" / "r", self.osu_dir / "Replays"]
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
                self.replays.insert(0, autopsy)
                self._replays_by_id[rid] = autopsy
                self._ingested_paths.add(resolved)
                self._pending_sigs.pop(resolved, None)
                self._startup_sigs.pop(resolved, None)
                self._recompute_aggregates_locked()
                ingested_now.append(autopsy)

        return ingested_now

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
            return {
                "status": "ok",
                "osu_dir": str(self.osu_dir),
                "watching": bool(self._watcher_thread and self._watcher_thread.is_alive()),
                "last_scan_utc": self.last_scan_utc,
                "library_stats": {
                    "total_maps": self.index.get("all_beatmaps_count", 0),
                    "std_maps": len(self.index.get("beatmaps", [])),
                    "total_scores": len(self.index.get("scores", [])),
                    "collections_count": len(self.index.get("collections", [])),
                },
                "replays": [_summarize_replay_for_state(r) for r in self.replays],
                "rolling_drunkdeer": self.rolling_drunkdeer,
                "fatigue": self.fatigue,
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

    def get_replay_miss(self, replay_id: str, miss_idx: int) -> dict[str, Any] | None:
        with self._lock:
            r = self._replays_by_id.get(replay_id)
            if not r:
                return None
            misses = r.get("misses") or []
            if miss_idx < 0 or miss_idx >= len(misses):
                return None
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
                "miss": misses[miss_idx],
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
                    data = svc.get_replay_miss(parts[2], miss_idx)
                    if data is None:
                        self._send_json(404, {"error": "Replay or miss index not found"})
                    else:
                        self._send_json(200, data)
                    return

            self._send_json(404, {"error": f"Unknown endpoint: {path}"})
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

            if path == "/api/rescan":
                res = svc.rescan()
                self._send_json(200, res)
                return

            self._send_json(404, {"error": f"Unknown endpoint: {path}"})
        except FileNotFoundError as exc:
            self._send_json(404, {"error": str(exc)})
        except (ValueError, json.JSONDecodeError) as exc:
            self._send_json(400, {"error": str(exc)})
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
    parser.add_argument("--poll-interval", type=float, default=1.5)
    parser.add_argument("--no-watch", action="store_true")
    parser.add_argument("--manifest-path", type=Path, default=Path("coach_created_files.json"))
    parser.add_argument("--cache-path", type=Path, default=Path("coach_cache.json"))
    parser.add_argument(
        "--ui-path", type=Path, default=_THIS_DIR / "coach_ui.html"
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
