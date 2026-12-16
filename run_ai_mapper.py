#!/usr/bin/env python3
"""Headless wrapper around Mapperatorinator v32 inference with atomic status JSON reporting."""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path
import json

MAPPER_ROOT = Path(r"D:\Documentos\osu\Mapperatorinator")
MAPPER_PYTHON = MAPPER_ROOT / ".venv" / "Scripts" / "python.exe"
MAPPER_INFERENCE = MAPPER_ROOT / "inference.py"

STYLE_LABELS = {
    "jumps": "Jumps",
    "alt": "Alt",
    "streams": "Streams",
    "tech": "Tech",
}

STYLE_DESCRIPTORS = {
    "jumps": "['skillset/jumps','jumps/sharp']",
    "alt": "['skillset/alt','tech/finger control']",
    "streams": "['skillset/streams','streams/bursts']",
    "tech": "['skillset/tech','tech/slider tech']",
}

PROGRESS_RE = re.compile(r"(\d{1,3})%\|")


def write_status_atomic(
    status_path: Path | None,
    state: str,
    progress: float,
    message: str,
    output_osu: str = "",
) -> None:
    if status_path is None:
        return
    status_path.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "state": state,
        "progress": max(0.0, min(1.0, float(progress))),
        "message": message,
        "output_osu": output_osu,
    }
    tmp_path = status_path.with_suffix(status_path.suffix + ".tmp")
    tmp_path.write_text(json.dumps(payload, indent=2), encoding="utf-8")
    os.replace(tmp_path, status_path)


def format_hydra_str(value: str) -> str:
    # Quote string values for Hydra overrides when they contain spaces or special chars.
    escaped = value.replace("\\", "\\\\").replace("'", "\\'")
    return f"'{escaped}'"


def build_command(args: argparse.Namespace) -> list[str]:
    style_label = STYLE_LABELS[args.style]
    version = args.version if args.version else f"AI {style_label} {args.stars:.1f}*"
    in_context = "[TIMING]" if args.use_timing else "[]"
    descriptors = STYLE_DESCRIPTORS[args.style]

    cmd = [
        str(MAPPER_PYTHON),
        str(MAPPER_INFERENCE),
        "-cn",
        "v32",
        f"audio_path={format_hydra_str(args.audio)}",
        f"beatmap_path={format_hydra_str(args.beatmap)}",
        f"output_path={format_hydra_str(args.output_dir)}",
        f"difficulty={args.stars:.2f}",
        f"approach_rate={args.ar:.2f}",
        f"circle_size={args.cs:.2f}",
        f"overall_difficulty={args.od:.2f}",
        f"version={format_hydra_str(version)}",
        "use_server=false",
        f"in_context={in_context}",
        "output_type=[MAP]",
        f"descriptors={descriptors}",
    ]
    return cmd


def find_newest_osu(output_dir: Path, before_mtimes: dict[Path, float]) -> str:
    if not output_dir.exists():
        return ""
    candidates: list[tuple[float, Path]] = []
    for osu_file in output_dir.rglob("*.osu"):
        try:
            mtime = osu_file.stat().st_mtime
        except OSError:
            continue
        prev = before_mtimes.get(osu_file)
        if prev is None or mtime > prev:
            candidates.append((mtime, osu_file))
    if not candidates:
        return ""
    candidates.sort(key=lambda item: item[0], reverse=True)
    return str(candidates[0][1])


def snapshot_osu_mtimes(output_dir: Path) -> dict[Path, float]:
    result: dict[Path, float] = {}
    if not output_dir.exists():
        return result
    for osu_file in output_dir.rglob("*.osu"):
        try:
            result[osu_file] = osu_file.stat().st_mtime
        except OSError:
            continue
    return result


def parse_osu_metadata(text: str) -> dict[str, str]:
    meta: dict[str, str] = {}
    in_meta = False
    for raw_line in text.splitlines():
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            if in_meta:
                break
            in_meta = stripped.lower() == "[metadata]"
            continue
        if not in_meta or not stripped or stripped.startswith("//"):
            continue
        if ":" in raw_line:
            key, val = raw_line.split(":", 1)
            meta[key.strip()] = val.strip()
    return meta


def extract_event_backgrounds(text: str) -> list[str]:
    backgrounds: list[str] = []
    in_events = False
    for raw_line in text.splitlines():
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            if in_events:
                break
            in_events = stripped.lower() == "[events]"
            continue
        if not in_events or not stripped or stripped.startswith("//"):
            continue
        parts = raw_line.split(",")
        if len(parts) >= 3 and parts[0].strip().lower() in {"0", "background"}:
            rel = parts[2].strip().strip('"').strip("'")
            if rel and rel not in backgrounds:
                backgrounds.append(rel)
    return backgrounds


def update_osu_section_keys(text: str, section_name: str, updates: dict[str, str | None]) -> str:
    lines = text.splitlines(keepends=True)
    default_eol = "\r\n" if "\r\n" in text else "\n"
    lower_map = {k.lower(): k for k in updates}
    seen: set[str] = set()
    out: list[str] = []
    in_section = False
    section_found = False

    def flush_missing(buf: list[str]) -> None:
        trailing_blanks: list[str] = []
        while buf and buf[-1].strip() == "":
            trailing_blanks.append(buf.pop())
        for key, val in updates.items():
            if val is not None and key not in seen:
                buf.append(f"{key}:{val}{default_eol}")
                seen.add(key)
        buf.extend(reversed(trailing_blanks))

    for line in lines:
        stripped = line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            if in_section:
                flush_missing(out)
            in_section = stripped.lower() == f"[{section_name.lower()}]"
            if in_section:
                section_found = True
            out.append(line)
            continue

        if in_section and stripped and not stripped.startswith("//") and ":" in line:
            raw_key = line.split(":", 1)[0].strip()
            matched_key = lower_map.get(raw_key.lower())
            if matched_key is not None:
                seen.add(matched_key)
                target_val = updates[matched_key]
                if target_val is None:
                    continue
                eol = "\r\n" if line.endswith("\r\n") else ("\n" if line.endswith("\n") else default_eol)
                out.append(f"{matched_key}:{target_val}{eol}")
                continue

        out.append(line)

    if in_section:
        flush_missing(out)
    elif not section_found:
        if out and not out[-1].endswith(("\n", "\r")):
            out[-1] += default_eol
        out.append(f"[{section_name}]{default_eol}")
        for key, val in updates.items():
            if val is not None:
                out.append(f"{key}:{val}{default_eol}")

    return "".join(out)


def sanitize_filename(name: str) -> str:
    cleaned = re.sub(r'[\\/:*?"<>|]+', "_", name)
    cleaned = re.sub(r"\s+", " ", cleaned).strip(" .")
    if not cleaned:
        cleaned = "beatmap"
    upper_stem = cleaned.split(".", 1)[0].upper()
    if upper_stem in {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
    }:
        cleaned = f"_{cleaned}"
    if len(cleaned) > 180:
        cleaned = cleaned[:180].rstrip(" .")
    return cleaned or "beatmap"


def unique_osu_path(directory: Path, stem: str, current_path: Path | None = None) -> Path:
    cur_resolved = current_path.resolve() if current_path is not None else None
    candidate = directory / f"{stem}.osu"
    if (cur_resolved is not None and candidate.resolve() == cur_resolved) or not candidate.exists():
        return candidate
    idx = 2
    while True:
        candidate = directory / f"{stem} ({idx}).osu"
        if (cur_resolved is not None and candidate.resolve() == cur_resolved) or not candidate.exists():
            return candidate
        idx += 1


def safe_copy_if_missing(src: Path, dst: Path) -> None:
    if not src.is_file() or dst.exists():
        return
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def postprocess_generated_osu(src_osu_str: str, output_dir: Path, args: argparse.Namespace) -> str:
    src_osu = Path(src_osu_str)
    with src_osu.open("r", encoding="utf-8", errors="replace", newline="") as f:
        osu_text = f.read()

    osu_text = update_osu_section_keys(
        osu_text,
        "Difficulty",
        {
            "ApproachRate": f"{args.ar:.1f}",
            "CircleSize": f"{args.cs:.1f}",
            "OverallDifficulty": f"{args.od:.1f}",
        },
    )

    meta = parse_osu_metadata(osu_text)
    ref_beatmap = Path(args.beatmap)
    ref_text = ""
    if ref_beatmap.is_file():
        with ref_beatmap.open("r", encoding="utf-8", errors="replace", newline="") as f:
            ref_text = f.read()
        ref_meta = parse_osu_metadata(ref_text)
        for k, v in ref_meta.items():
            meta.setdefault(k, v)

    style_label = STYLE_LABELS[args.style]
    default_version = args.version if args.version else f"AI {style_label} {args.stars:.1f}*"
    artist = meta.get("Artist") or "Unknown"
    title = meta.get("Title") or ref_beatmap.stem or "Beatmap"
    version = meta.get("Version") or default_version

    clean_stem = sanitize_filename(f"{artist} - {title} (AI) [{version}]")
    target_osu = unique_osu_path(output_dir, clean_stem, current_path=src_osu)

    with target_osu.open("w", encoding="utf-8", newline="") as f:
        f.write(osu_text)
    if target_osu.resolve() != src_osu.resolve() and src_osu.exists():
        try:
            src_osu.unlink()
        except OSError:
            pass

    final_osu = target_osu

    if args.neomod_maps_dir:
        neomod_dir = Path(args.neomod_maps_dir)
        neomod_dir.mkdir(parents=True, exist_ok=True)
        neomod_resolved = neomod_dir.resolve()
        ref_dir = ref_beatmap.parent

        audio_src = Path(args.audio)
        if audio_src.is_file():
            try:
                audio_rel = audio_src.resolve().relative_to(ref_dir.resolve())
            except ValueError:
                audio_rel = Path(audio_src.name)
            safe_copy_if_missing(audio_src, neomod_dir / audio_rel)

        bg_rels = extract_event_backgrounds(osu_text)
        if not bg_rels and ref_text:
            bg_rels = extract_event_backgrounds(ref_text)
        for bg_rel in bg_rels:
            rel_path = Path(bg_rel)
            if rel_path.is_absolute():
                continue
            dst_bg = (neomod_dir / rel_path).resolve()
            if neomod_resolved not in dst_bg.parents and dst_bg != neomod_resolved:
                continue
            src_bg = ref_dir / rel_path
            if not src_bg.is_file():
                src_bg = output_dir / rel_path
            safe_copy_if_missing(src_bg, neomod_dir / rel_path)

        if ref_dir.is_dir():
            for entry in ref_dir.iterdir():
                if not entry.is_file():
                    continue
                if entry.suffix.lower() not in {".wav", ".ogg"}:
                    continue
                try:
                    if entry.stat().st_size > 10 * 1024 * 1024:
                        continue
                except OSError:
                    continue
                safe_copy_if_missing(entry, neomod_dir / entry.name)

        neomod_text = update_osu_section_keys(
            osu_text,
            "Metadata",
            {
                "BeatmapID": None,
                "BeatmapSetID": "-1",
            },
        )
        neomod_osu = unique_osu_path(neomod_dir, target_osu.stem, current_path=target_osu if neomod_resolved == output_dir.resolve() else None)
        with neomod_osu.open("w", encoding="utf-8", newline="") as f:
            f.write(neomod_text)
        final_osu = neomod_osu

    return str(final_osu)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run Mapperatorinator v32 AI beatmap generator.")
    parser.add_argument("--audio", required=True, help="Path to audio file")
    parser.add_argument("--beatmap", required=True, help="Path to reference .osu beatmap")
    parser.add_argument("--output-dir", required=True, help="Directory to write generated .osu file")
    parser.add_argument("--stars", required=True, type=float, help="Target star rating")
    parser.add_argument("--style", required=True, choices=sorted(STYLE_DESCRIPTORS.keys()), help="Map style preset")
    parser.add_argument("--ar", required=True, type=float, help="Approach Rate")
    parser.add_argument("--cs", required=True, type=float, help="Circle Size")
    parser.add_argument("--od", required=True, type=float, help="Overall Difficulty")
    parser.add_argument(
        "--use-timing",
        action=argparse.BooleanOptionalAction,
        default=True,
        help="Use timing context from reference beatmap",
    )
    parser.add_argument("--version", default="", help="Optional difficulty version name")
    parser.add_argument("--neomod-maps-dir", default="", help="Optional neomod maps/ folder to copy assets and generated .osu into")
    parser.add_argument("--status-json", default="", help="Path to atomic status JSON output")
    parser.add_argument("--dry-run", action="store_true", help="Print resolved command and write done status without running PyTorch")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    status_path = Path(args.status_json) if args.status_json else None
    cmd = build_command(args)
    cmd_str = subprocess.list2cmdline(cmd)

    if args.dry_run:
        print(cmd_str)
        write_status_atomic(status_path, "done", 1.0, cmd_str, "")
        return 0

    if not MAPPER_PYTHON.exists():
        msg = f"Mapperatorinator Python not found: {MAPPER_PYTHON}"
        print(msg, file=sys.stderr)
        write_status_atomic(status_path, "error", 0.0, msg, "")
        return 1

    if not MAPPER_INFERENCE.exists():
        msg = f"Mapperatorinator inference.py not found: {MAPPER_INFERENCE}"
        print(msg, file=sys.stderr)
        write_status_atomic(status_path, "error", 0.0, msg, "")
        return 1

    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    before_mtimes = snapshot_osu_mtimes(output_dir)

    write_status_atomic(status_path, "running", 0.02, "Starting AI mapper...", "")

    env = os.environ.copy()
    env["PYTHONUNBUFFERED"] = "1"

    proc = subprocess.Popen(
        cmd,
        cwd=str(MAPPER_ROOT),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
        bufsize=1,
        env=env,
    )

    tail_lines: list[str] = []
    last_progress = 0.02
    last_update_time = time.monotonic()

    assert proc.stdout is not None
    for raw_line in proc.stdout:
        line = raw_line.rstrip("\r\n")
        if line:
            print(line, flush=True)
            tail_lines.append(line)
            if len(tail_lines) > 30:
                tail_lines.pop(0)

        match = PROGRESS_RE.search(line)
        if match:
            pct = max(0, min(100, int(match.group(1))))
            prog = 0.05 + 0.90 * (pct / 100.0)
            now = time.monotonic()
            if prog > last_progress or (now - last_update_time) >= 0.5:
                last_progress = max(last_progress, prog)
                last_update_time = now
                write_status_atomic(
                    status_path,
                    "running",
                    last_progress,
                    f"Generating beatmap... {pct}%",
                    "",
                )
        else:
            now = time.monotonic()
            if (now - last_update_time) >= 2.0:
                last_update_time = now
                write_status_atomic(
                    status_path,
                    "running",
                    last_progress,
                    "Generating beatmap...",
                    "",
                )

    rc = proc.wait()
    if rc != 0:
        err_tail = "\n".join(tail_lines[-12:]) if tail_lines else f"Process exited with code {rc}"
        write_status_atomic(status_path, "error", last_progress, err_tail, "")
        return rc

    output_osu = find_newest_osu(output_dir, before_mtimes)
    if not output_osu:
        msg = "Generation finished, but no new .osu file was found in output directory."
        write_status_atomic(status_path, "error", 1.0, msg, "")
        return 1

    output_osu = postprocess_generated_osu(output_osu, output_dir, args)
    write_status_atomic(status_path, "done", 1.0, "Beatmap generated.", output_osu)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
