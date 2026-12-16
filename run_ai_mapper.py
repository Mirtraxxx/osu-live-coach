#!/usr/bin/env python3
"""Headless wrapper around Mapperatorinator v32 inference with atomic status JSON reporting."""

from __future__ import annotations

import argparse
import os
import re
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

    write_status_atomic(status_path, "done", 1.0, "Beatmap generated.", output_osu)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
