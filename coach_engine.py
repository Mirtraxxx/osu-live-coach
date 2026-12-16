"""osu! Live Coach engine: deep replay autopsy, fatigue, practice diff generator, and training plan."""

from __future__ import annotations

from bisect import bisect_left, bisect_right
from collections import Counter, defaultdict
from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
from typing import Any

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import osu_analyzer as oa

MISS_CLASSES = (
    "NO_TAP",
    "BEFORE_ARRIVAL",
    "AFTER_LEAVING",
    "EARLY_ON_CIRCLE",
    "TRUE_AIM_CLOSE",
    "TRUE_AIM_FAR",
)

MIN_VALID_SR = 0.0
MAX_VALID_SR = 15.0


def _valid_sr(sr: float | None) -> float | None:
    if sr is None or not math.isfinite(sr):
        return None
    if sr <= MIN_VALID_SR or sr > MAX_VALID_SR:
        return None
    return float(sr)


def _round_opt(val: float | None, digits: int = 2) -> float | None:
    if val is None or not math.isfinite(val):
        return None
    return round(float(val), digits)


def _mean_opt(values: list[float]) -> float | None:
    if not values:
        return None
    return float(statistics.fmean(values))


def _median_opt(values: list[float]) -> float | None:
    if not values:
        return None
    return float(statistics.median(values))


def _ur_from_errors(errors: list[float]) -> float | None:
    if len(errors) < 2:
        return None
    return float(10.0 * statistics.pstdev(errors))


def parse_mods_str(mod_str: str | int | None) -> int:
    """Convert a mod string like 'DT', 'HDDT', 'HR', 'NM' or int bitmask into an osu! bitmask."""
    if mod_str is None:
        return 0
    if isinstance(mod_str, int):
        return mod_str
    s = str(mod_str).strip().upper()
    if not s or s == "NM":
        return 0
    mapping = {
        "NF": oa.MOD_NF,
        "EZ": oa.MOD_EZ,
        "TD": oa.MOD_TD,
        "HD": oa.MOD_HD,
        "HR": oa.MOD_HR,
        "SD": oa.MOD_SD,
        "DT": oa.MOD_DT,
        "RX": oa.MOD_RX,
        "HT": oa.MOD_HT,
        "NC": oa.MOD_NC | oa.MOD_DT,
        "FL": oa.MOD_FL,
        "AT": oa.MOD_AT,
        "SO": oa.MOD_SO,
        "AP": oa.MOD_AP,
        "PF": oa.MOD_PF | oa.MOD_SD,
    }
    mask = 0
    idx = 0
    while idx + 2 <= len(s):
        tok = s[idx : idx + 2]
        if tok in mapping:
            mask |= mapping[tok]
            idx += 2
        else:
            idx += 1
    return mask


@dataclass(slots=True)
class _Tap:
    t_real: float
    t_bm: float
    key: int  # 1 or 2
    x: float
    y: float
    other_still_held: bool
    double_tap_mash: bool


def _extract_frames_and_taps(
    replay_frames: list[oa.ReplayFrame], clock_rate: float
) -> dict[str, Any]:
    """Extract full cursor frames (t_bm, x, y, k1, k2) and detailed key metrics."""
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
    switch_bounce_count = 0
    taps: list[_Tap] = []
    frames_full: list[tuple[float, float, float, bool, bool]] = []

    for fr in replay_frames:
        if fr.delta_ms == -12345:
            continue
        t_bm += fr.delta_ms
        t_real = t_bm / clock_rate
        k1_now = bool(fr.keys & (1 | 4))
        k2_now = bool(fr.keys & (2 | 8))
        frames_full.append((t_bm, float(fr.x), float(fr.y), k1_now, k2_now))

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
                gap = t_real - k1_last_up_t
                repress_gaps.append(gap)
                if gap < 25.0:
                    switch_bounce_count += 1
            prev_other = last_press_t[2]
            mash = prev_other is not None and (t_real - prev_other) <= 25.0
            taps.append(
                _Tap(
                    t_real=t_real,
                    t_bm=t_bm,
                    key=1,
                    x=float(fr.x),
                    y=float(fr.y),
                    other_still_held=(prev_k2 and k2_now),
                    double_tap_mash=mash,
                )
            )
            last_press_t[1] = t_real

        if not prev_k2 and k2_now:
            k2_taps += 1
            k2_down_t = t_real
            if k2_last_up_t is not None and t_real >= k2_last_up_t:
                gap = t_real - k2_last_up_t
                repress_gaps.append(gap)
                if gap < 25.0:
                    switch_bounce_count += 1
            prev_other = last_press_t[1]
            mash = prev_other is not None and (t_real - prev_other) <= 25.0
            taps.append(
                _Tap(
                    t_real=t_real,
                    t_bm=t_bm,
                    key=2,
                    x=float(fr.x),
                    y=float(fr.y),
                    other_still_held=(prev_k1 and k1_now),
                    double_tap_mash=mash,
                )
            )
            last_press_t[2] = t_real

        prev_k1 = k1_now
        prev_k2 = k2_now

    return {
        "frames_full": frames_full,
        "taps": taps,
        "k1_taps": k1_taps,
        "k2_taps": k2_taps,
        "holds_k1": holds_k1,
        "holds_k2": holds_k2,
        "repress_gaps": repress_gaps,
        "switch_bounce_count": switch_bounce_count,
    }


def _segment_tap_bursts(
    taps: list[_Tap], max_interval_ms: float = 150.0, min_taps: int = 4
) -> list[list[_Tap]]:
    if len(taps) < min_taps:
        return []
    bursts: list[list[_Tap]] = []
    cur: list[_Tap] = [taps[0]]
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


def _classify_hit_objects_jump_vs_stream(
    objects: list[oa.HitObject],
    timing_points: list[oa.TimingPoint],
    clock_rate: float,
) -> list[str]:
    """Label each non-spinner HitObject as 'stream' or 'jump'."""
    n = len(objects)
    if n == 0:
        return []
    if n == 1:
        return ["jump"]

    uninherited = sorted(
        [tp for tp in timing_points if tp.uninherited and tp.bpm_ms > 0.0],
        key=lambda tp: tp.offset,
    )
    tp_idx = 0
    is_stream_edge = [False] * (n - 1)

    for i in range(1, n):
        prev_o = objects[i - 1]
        cur_o = objects[i]
        dt_real = (cur_o.time - prev_o.time) / clock_rate
        if dt_real <= 0.0:
            continue
        dist = math.hypot(cur_o.x - prev_o.x, cur_o.y - prev_o.y)
        if uninherited:
            while tp_idx + 1 < len(uninherited) and uninherited[tp_idx + 1].offset <= prev_o.time + 1.0:
                tp_idx += 1
            quarter_real = (uninherited[tp_idx].bpm_ms / 4.0) / clock_rate
            if (0.6 * quarter_real <= dt_real <= 1.4 * quarter_real and dt_real <= 165.0) or (
                dt_real <= 125.0 and dist <= 100.0
            ):
                is_stream_edge[i - 1] = True
        else:
            if dt_real <= 115.0 or (dt_real <= 150.0 and dist <= 110.0):
                is_stream_edge[i - 1] = True

    labels = ["jump"] * n
    run_start: int | None = None
    for i, flag in enumerate(is_stream_edge):
        if flag:
            if run_start is None:
                run_start = i
        else:
            if run_start is not None:
                # run covers objects [run_start .. i] -> length i - run_start + 1
                if (i - run_start + 1) >= 3:
                    for k in range(run_start, i + 1):
                        labels[k] = "stream"
                run_start = None
    if run_start is not None and (n - run_start) >= 3:
        for k in range(run_start, n):
            labels[k] = "stream"
    return labels


def _cursor_window_intersection(
    frames_full: list[tuple[float, float, float, bool, bool]],
    t_bms: list[float],
    obj_x: float,
    obj_y: float,
    obj_time: float,
    radius: float,
    hit50_bm: float,
    clock_rate: float,
) -> tuple[bool, float | None, float | None, float]:
    """Check cursor entry/exit strictly within [obj_time - hit50_bm, obj_time + hit50_bm].

    Returns (cursor_entered, cursor_entry_ms_real, cursor_exit_ms_real, min_dist_px).
    """
    if not frames_full:
        return False, None, None, float("inf")

    win_lo = obj_time - hit50_bm
    win_hi = obj_time + hit50_bm
    r_eff = radius + 1e-6

    start_idx = max(0, bisect_left(t_bms, win_lo) - 1)
    end_idx = min(len(frames_full) - 1, bisect_right(t_bms, win_hi))

    min_dist_px = float("inf")
    earliest_entry_bm: float | None = None
    latest_exit_bm: float | None = None

    def _record_interval(t_in: float, t_out: float) -> None:
        nonlocal earliest_entry_bm, latest_exit_bm
        if earliest_entry_bm is None or t_in < earliest_entry_bm:
            earliest_entry_bm = t_in
        if latest_exit_bm is None or t_out > latest_exit_bm:
            latest_exit_bm = t_out

    for idx in range(start_idx, end_idx + 1):
        t0, x0, y0, _, _ = frames_full[idx]
        if win_lo <= t0 <= win_hi:
            d0 = math.hypot(x0 - obj_x, y0 - obj_y)
            if d0 < min_dist_px:
                min_dist_px = d0
            if d0 <= r_eff:
                _record_interval(t0, t0)

        if idx >= end_idx:
            continue
        t1, x1, y1, _, _ = frames_full[idx + 1]
        if t1 <= t0:
            continue
        if t1 < win_lo or t0 > win_hi:
            continue

        span = t1 - t0
        u_lo = max(0.0, (win_lo - t0) / span)
        u_hi = min(1.0, (win_hi - t0) / span)
        if u_hi < u_lo:
            continue

        ts = t0 + u_lo * span
        te = t0 + u_hi * span
        sx = x0 + u_lo * (x1 - x0)
        sy = y0 + u_lo * (y1 - y0)
        ex = x0 + u_hi * (x1 - x0)
        ey = y0 + u_hi * (y1 - y0)

        dx = ex - sx
        dy = ey - sy
        fx = sx - obj_x
        fy = sy - obj_y
        a = dx * dx + dy * dy
        b = 2.0 * (fx * dx + fy * dy)
        c = fx * fx + fy * fy

        if a <= 1e-12:
            d_seg = math.sqrt(max(0.0, c))
            if d_seg < min_dist_px:
                min_dist_px = d_seg
            if c <= r_eff * r_eff:
                _record_interval(ts, te)
        else:
            v_min = min(1.0, max(0.0, -b / (2.0 * a)))
            d_seg = math.sqrt(max(0.0, a * v_min * v_min + b * v_min + c))
            if d_seg < min_dist_px:
                min_dist_px = d_seg

            disc = b * b - 4.0 * a * (c - r_eff * r_eff)
            if disc >= 0.0:
                sqrt_d = math.sqrt(disc)
                v0 = (-b - sqrt_d) / (2.0 * a)
                v1 = (-b + sqrt_d) / (2.0 * a)
                v_in = max(0.0, v0)
                v_out = min(1.0, v1)
                if v_in <= v_out:
                    _record_interval(ts + v_in * (te - ts), ts + v_out * (te - ts))

    if earliest_entry_bm is None or latest_exit_bm is None:
        return False, None, None, min_dist_px

    return (
        True,
        (earliest_entry_bm - obj_time) / clock_rate,
        (latest_exit_bm - obj_time) / clock_rate,
        min_dist_px,
    )


def _compute_drunkdeer_advice(
    *,
    hold_ms_k1_median: float | None,
    hold_ms_k2_median: float | None,
    key_overlap_pct: float,
    double_tap_mash_pct: float,
    switch_bounce_count: int,
    switch_bounce_pct: float,
    k1_k2_err_delta_ms: float | None,
    jump_gallop_ms: float | None,
    stream_gallop_ms: float | None,
) -> dict[str, Any]:
    findings: list[str] = []
    tweaks: list[str] = []

    if switch_bounce_pct >= 0.8 or (switch_bounce_count >= 5 and switch_bounce_pct >= 0.5):
        findings.append(
            f"Switch bounce detected ({switch_bounce_count} rapid same-key re-presses, {switch_bounce_pct:.1f}%)."
        )
        tweaks.append("Raise Release Rapid Trigger by +0.1mm to +0.2mm (or bump release deadzone).")

    if key_overlap_pct >= 25.0 or double_tap_mash_pct >= 3.0:
        findings.append(
            f"High key overlap ({key_overlap_pct:.1f}%) / double-tap mash ({double_tap_mash_pct:.1f}%)."
        )
        tweaks.append("Lower Release RT travel (0.2mm-0.3mm) or raise Actuation +0.1mm to reduce key overlap.")

    if k1_k2_err_delta_ms is not None and abs(k1_k2_err_delta_ms) >= 8.0:
        late_key = "K1" if k1_k2_err_delta_ms > 0 else "K2"
        findings.append(f"{late_key} lands {abs(k1_k2_err_delta_ms):.1f}ms later on average than the other finger.")
        tweaks.append(f"Try lowering Actuation by -0.1mm on {late_key} or run Phase 1 hand-sync warmup.")

    if (stream_gallop_ms is not None and stream_gallop_ms >= 10.0) or (
        jump_gallop_ms is not None and jump_gallop_ms >= 12.0
    ):
        gallop_parts: list[str] = []
        if stream_gallop_ms is not None:
            gallop_parts.append(f"stream {stream_gallop_ms:.1f}ms")
        if jump_gallop_ms is not None:
            gallop_parts.append(f"jump {jump_gallop_ms:.1f}ms")
        findings.append(
            "Alternating gallop detected"
            + (f" ({', '.join(gallop_parts)})" if gallop_parts else "")
            + "."
        )
        tweaks.append("Practice 180-220 BPM even alternation at low RT so K1->K2 and K2->K1 intervals stay symmetrical.")

    if hold_ms_k1_median is not None and hold_ms_k2_median is not None:
        hold_diff = abs(hold_ms_k1_median - hold_ms_k2_median)
        if hold_diff >= 12.0:
            heavier = "K1" if hold_ms_k1_median > hold_ms_k2_median else "K2"
            findings.append(f"{heavier} is held {hold_diff:.1f}ms longer per tap than the other key.")
            tweaks.append(f"Check {heavier} switch feel or match Release RT symmetrically.")

    if not findings:
        findings.append("Tapping clean: low bounce, controlled overlap, and balanced finger timing.")
        tweaks.append("Keep current DrunkDeer actuation & Rapid Trigger settings.")

    return {
        "status": "TUNE" if len(findings) > 0 and "Tapping clean" not in findings[0] else "GOOD",
        "findings": findings,
        "recommended_tweaks": tweaks,
        "metrics_snapshot": {
            "hold_ms_k1_median": _round_opt(hold_ms_k1_median, 2),
            "hold_ms_k2_median": _round_opt(hold_ms_k2_median, 2),
            "key_overlap_pct": round(key_overlap_pct, 2),
            "double_tap_mash_pct": round(double_tap_mash_pct, 2),
            "switch_bounce_count": switch_bounce_count,
            "switch_bounce_pct": round(switch_bounce_pct, 2),
            "k1_k2_err_delta_ms": _round_opt(k1_k2_err_delta_ms, 2),
        },
    }


def _build_choke_clusters(
    misses: list[dict[str, Any]],
    timeline_bins: list[dict[str, Any]],
    osu_path: str | None,
    clock_rate: float,
    map_end_ms: float,
) -> list[dict[str, Any]]:
    """Find top 3-5 worst 10-25s windows with suggested practice slice params."""
    if not misses:
        return []

    sorted_misses = sorted(misses, key=lambda m: m["time_ms"])
    groups: list[list[dict[str, Any]]] = [[sorted_misses[0]]]
    for m in sorted_misses[1:]:
        if m["time_ms"] - groups[-1][-1]["time_ms"] <= 12000.0:
            groups[-1].append(m)
        else:
            groups.append([m])

    # Expand groups into candidate 10s-25s windows
    candidates: list[dict[str, Any]] = []
    upper_bound = max(map_end_ms, sorted_misses[-1]["time_ms"] + 3000.0)
    for grp in groups:
        g_start = grp[0]["time_ms"]
        g_end = grp[-1]["time_ms"]
        span = g_end - g_start
        if span > 25000.0:
            # Slide a 20s window across dense miss group to pick the worst subwindow
            best_sub: list[dict[str, Any]] = grp[:1]
            for i in range(len(grp)):
                w_lo = grp[i]["time_ms"]
                sub = [x for x in grp if w_lo <= x["time_ms"] <= w_lo + 20000.0]
                if len(sub) > len(best_sub):
                    best_sub = sub
            g_start = best_sub[0]["time_ms"]
            g_end = best_sub[-1]["time_ms"]
            grp = best_sub
            span = g_end - g_start

        pad = max(2000.0, (15000.0 - span) / 2.0) if span < 15000.0 else 2000.0
        win_start = max(0.0, g_start - pad)
        win_end = win_start + max(10000.0, min(25000.0, span + 2 * pad))
        if upper_bound > 10000.0 and win_end > upper_bound:
            win_end = upper_bound
            win_start = max(0.0, win_end - max(10000.0, min(25000.0, win_end - win_start)))
        if (win_end - win_start) < 10000.0 and upper_bound >= 10000.0:
            win_end = min(upper_bound, win_start + 10000.0)

        in_win = [m for m in sorted_misses if win_start <= m["time_ms"] <= win_end]
        counts = Counter(m["miss_class"] for m in in_win)
        top_cls, top_cnt = counts.most_common(1)[0]
        bin_urs = [
            b["ur"]
            for b in timeline_bins
            if b["ur"] is not None and b["end_ms"] >= win_start and b["start_ms"] <= win_end
        ]
        avg_ur = _mean_opt(bin_urs)
        practice_rate = 0.85 if clock_rate == 1.0 else round(clock_rate * 0.85, 2)
        reason_parts = [f"{cnt} {cls.lower().replace('_', ' ')}" for cls, cnt in counts.most_common(2)]
        candidates.append(
            {
                "start_ms": int(round(win_start)),
                "end_ms": int(round(win_end)),
                "miss_count": len(in_win),
                "miss_classes": dict(counts),
                "dominant_class": top_cls,
                "ur": _round_opt(avg_ur, 1),
                "reason": f"{len(in_win)} misses ({', '.join(reason_parts)})",
                "suggested_slice": {
                    "osu_path": osu_path,
                    "start_ms": int(round(win_start)),
                    "end_ms": int(round(win_end)),
                    "rate": practice_rate,
                },
            }
        )

    candidates.sort(key=lambda c: (c["miss_count"], c["ur"] or 0.0), reverse=True)
    selected: list[dict[str, Any]] = []
    for cand in candidates:
        overlaps = any(
            not (cand["end_ms"] <= s["start_ms"] or cand["start_ms"] >= s["end_ms"])
            for s in selected
        )
        if not overlaps:
            selected.append(cand)
        if len(selected) >= 5:
            break
    return selected


def _build_verdict_bullets(
    *,
    acc: float,
    nmiss: int,
    ur_overall: float | None,
    ur_jump: float | None,
    ur_stream: float | None,
    mean_err_ms: float | None,
    miss_counts: dict[str, int],
    cursor_on_circle_miss_pct: float,
    choke_clusters: list[dict[str, Any]],
    jump_gallop_ms: float | None,
    stream_gallop_ms: float | None,
    double_tap_mash_pct: float,
    switch_bounce_count: int,
    switch_bounce_pct: float = 0.0,
) -> list[str]:
    # Bullet 1: Timing & UR split
    ur_parts: list[str] = []
    if ur_overall is not None:
        ur_parts.append(f"overall UR {ur_overall:.0f}")
    if ur_jump is not None:
        ur_parts.append(f"jump UR {ur_jump:.0f}")
    if ur_stream is not None:
        ur_parts.append(f"stream UR {ur_stream:.0f}")
    bias_txt = ""
    if mean_err_ms is not None:
        if mean_err_ms <= -5.0:
            bias_txt = f" (tapping {abs(mean_err_ms):.1f}ms early)"
        elif mean_err_ms >= 5.0:
            bias_txt = f" (tapping {mean_err_ms:.1f}ms late)"
        else:
            bias_txt = " (centered timing)"
    b1 = (
        f"Accuracy {acc:.2f}% with {nmiss} misses — "
        + (", ".join(ur_parts) if ur_parts else "unaligned replay")
        + bias_txt
        + "."
    )

    # Bullet 2: Miss diagnosis & choke
    total_m = sum(miss_counts.values())
    if total_m > 0:
        aim_misses = miss_counts.get("TRUE_AIM_CLOSE", 0) + miss_counts.get("TRUE_AIM_FAR", 0)
        sync_misses = (
            miss_counts.get("BEFORE_ARRIVAL", 0)
            + miss_counts.get("AFTER_LEAVING", 0)
            + miss_counts.get("EARLY_ON_CIRCLE", 0)
        )
        if cursor_on_circle_miss_pct >= 50.0 or sync_misses > aim_misses:
            dom = "aim-tap timing sync"
        elif miss_counts.get("TRUE_AIM_CLOSE", 0) >= miss_counts.get("TRUE_AIM_FAR", 0):
            dom = "close edge-aim misses"
        else:
            dom = "wide aim misses"
        choke_txt = ""
        if choke_clusters:
            c0 = choke_clusters[0]
            choke_txt = f" Worst choke at {c0['start_ms']/1000.0:.1f}s-{c0['end_ms']/1000.0:.1f}s ({c0['miss_count']} misses)."
        b2 = (
            f"Main miss cause: {dom} ({cursor_on_circle_miss_pct:.0f}% of misses had your cursor on the circle)."
            + choke_txt
        )
    else:
        b2 = "Zero detected note misses — cursor tracking and note hits stayed locked in."

    # Bullet 3: Finger sync / tapping recommendation
    issues: list[str] = []
    if switch_bounce_pct >= 0.8 or (switch_bounce_count >= 5 and switch_bounce_pct >= 0.5):
        issues.append(f"{switch_bounce_count} switch bounces")
    if double_tap_mash_pct >= 3.0:
        issues.append(f"{double_tap_mash_pct:.1f}% double-tap mash")
    if stream_gallop_ms is not None and stream_gallop_ms >= 10.0:
        issues.append(f"{stream_gallop_ms:.1f}ms stream gallop")
    if jump_gallop_ms is not None and jump_gallop_ms >= 12.0:
        issues.append(f"{jump_gallop_ms:.1f}ms jump gallop")
    if issues:
        b3 = "Finger control focus: fix " + ", ".join(issues) + " using a 0.85x practice slice."
    elif choke_clusters:
        b3 = "Tapping mechanics look clean; grind the worst choke slice at 0.85x-0.95x to lock in the pattern."
    else:
        b3 = "Tapping and finger symmetry look clean — ready to push higher speed or star rating."

    return [b1, b2, b3]


def _compute_jump_gallop_from_runs(
    runs: list[list[tuple[int, int, float, float]]],
    total_jump_pairs: int,
    half_beat_real: float,
    eff_bpm_known: bool,
) -> float | None:
    """Compute jump gallop only from genuine alternating runs (>=3 taps, >=4 pairs each way)."""
    valid_runs = [run for run in runs if len(run) >= 2]
    all_edges = [edge for run in valid_runs for edge in run]
    if not all_edges:
        return None

    max_run_taps = max(len(run) + 1 for run in valid_runs)
    med_ref = statistics.median(e[3] for e in all_edges)
    if eff_bpm_known and med_ref <= half_beat_real * 1.45:
        lo = half_beat_real * 0.68
        hi = half_beat_real * 1.38
    else:
        lo = max(half_beat_real * 0.68, med_ref * 0.68)
        hi = min(600.0, med_ref * 1.38)

    filtered = [e for e in all_edges if lo <= e[2] <= hi and e[3] <= 1.5 * med_ref]
    jk12 = [e[2] for e in filtered if e[0] == 1 and e[1] == 2]
    jk21 = [e[2] for e in filtered if e[0] == 2 and e[1] == 1]
    if len(jk12) < 4 or len(jk21) < 4:
        return None

    jump_alt_ratio = len(filtered) / max(1, total_jump_pairs)
    if jump_alt_ratio < 0.35 and max_run_taps < 6:
        return None

    m12 = _median_opt(jk12)
    m21 = _median_opt(jk21)
    if m12 is None or m21 is None:
        return None
    return abs(m12 - m21)


def analyze_replay_deep(
    replay: oa.ReplayData,
    bmap_entry: oa.BeatmapEntry | None = None,
    osu_map: oa.OsuBeatmap | None = None,
    osu_path: str | Path | None = None,
) -> dict[str, Any]:
    """Perform full per-note X-Ray, UR split, gallop, DrunkDeer, choke, and verdict analysis."""
    clock_rate = oa.clock_rate_from_mods(replay.mods)
    extracted = _extract_frames_and_taps(replay.frames, clock_rate)
    frames_full: list[tuple[float, float, float, bool, bool]] = extracted["frames_full"]
    taps: list[_Tap] = extracted["taps"]
    k1_taps: int = extracted["k1_taps"]
    k2_taps: int = extracted["k2_taps"]
    holds_k1: list[float] = extracted["holds_k1"]
    holds_k2: list[float] = extracted["holds_k2"]
    repress_gaps: list[float] = extracted["repress_gaps"]
    switch_bounce_count: int = extracted["switch_bounce_count"]

    total_taps = k1_taps + k2_taps
    total_represses = len(repress_gaps)
    alt_transitions = sum(1 for i in range(1, len(taps)) if taps[i].key != taps[i - 1].key)
    total_transitions = max(0, len(taps) - 1)
    alternation_pct = (alt_transitions / total_transitions * 100.0) if total_transitions > 0 else 0.0
    key_overlap_pct = (
        sum(1 for t in taps if t.other_still_held) / total_taps * 100.0 if total_taps > 0 else 0.0
    )
    double_tap_mash_pct = (
        sum(1 for t in taps if t.double_tap_mash) / total_taps * 100.0 if total_taps > 0 else 0.0
    )
    switch_bounce_pct = (switch_bounce_count / total_represses * 100.0) if total_represses > 0 else 0.0

    hold_ms_k1_median = _median_opt(holds_k1)
    hold_ms_k2_median = _median_opt(holds_k2)
    hold_asymmetry_ms = (
        abs(hold_ms_k1_median - hold_ms_k2_median)
        if (hold_ms_k1_median is not None and hold_ms_k2_median is not None)
        else None
    )

    eff_bpm = (bmap_entry.primary_bpm * clock_rate) if (bmap_entry and bmap_entry.primary_bpm) else None
    eff_bpm_calc = eff_bpm
    if eff_bpm_calc is None and osu_map and osu_map.timing_points:
        uninh = [tp for tp in osu_map.timing_points if tp.uninherited and tp.bpm_ms > 0.0]
        if uninh:
            eff_bpm_calc = (60000.0 / uninh[0].bpm_ms) * clock_rate
    eff_bpm_known = bool(eff_bpm_calc and eff_bpm_calc > 0.0)
    half_beat_real = (30000.0 / eff_bpm_calc) if eff_bpm_known else 120.0
    quarter_real = (15000.0 / eff_bpm_calc) if eff_bpm_known else 62.5

    # Burst / stream metrics from taps (exclude 1/2-beat jumps from burst cadence)
    burst_max_interval = min(150.0, quarter_real * 1.75) if eff_bpm_known else 150.0
    bursts = _segment_tap_bursts(taps, max_interval_ms=burst_max_interval, min_taps=4)
    burst_intervals: list[float] = []
    stream_k1_to_k2: list[float] = []
    stream_k2_to_k1: list[float] = []
    burst_tap_ids: set[int] = set()
    q_lo = quarter_real * 0.55
    q_hi = quarter_real * 1.35
    q_cap = quarter_real * 1.75
    for b in bursts:
        for bt in b:
            burst_tap_ids.add(id(bt))
        pair_dts: list[tuple[int, int, float]] = []
        for i in range(1, len(b)):
            dt = b[i].t_real - b[i - 1].t_real
            if dt > 0.0 and b[i].key != b[i - 1].key:
                pair_dts.append((b[i - 1].key, b[i].key, dt))
        for j, (k_prev, k_cur, dt) in enumerate(pair_dts):
            if eff_bpm_known:
                in_direct = q_lo <= dt <= q_hi
                in_gallop_pair = False
                if not in_direct and dt <= q_cap:
                    if j > 0 and q_lo <= (dt + pair_dts[j - 1][2]) * 0.5 <= q_hi:
                        in_gallop_pair = True
                    elif j + 1 < len(pair_dts) and q_lo <= (dt + pair_dts[j + 1][2]) * 0.5 <= q_hi:
                        in_gallop_pair = True
                if not (in_direct or in_gallop_pair):
                    continue
            elif dt > 140.0:
                continue
            burst_intervals.append(dt)
            if k_prev == 1 and k_cur == 2:
                stream_k1_to_k2.append(dt)
            elif k_prev == 2 and k_cur == 1:
                stream_k2_to_k1.append(dt)

    med_bi = _median_opt(burst_intervals) if len(burst_intervals) >= 3 else None
    actual_burst_bpm = (15000.0 / med_bi) if (med_bi and med_bi > 0.0) else None
    med_s12 = _median_opt(stream_k1_to_k2)
    med_s21 = _median_opt(stream_k2_to_k1)
    stream_gallop_ms = abs(med_s12 - med_s21) if (med_s12 is not None and med_s21 is not None) else None

    # Base stats
    base_cs = osu_map.cs if osu_map else (bmap_entry.cs if bmap_entry else 4.0)
    base_od = osu_map.od if osu_map else (bmap_entry.od if bmap_entry else 8.0)
    base_ar = osu_map.ar if osu_map else (bmap_entry.ar if bmap_entry else 9.0)
    eff_cs, eff_od, eff_ar = base_cs, base_od, base_ar
    if replay.mods & oa.MOD_HR:
        eff_cs = min(10.0, base_cs * 1.3)
        eff_od = min(10.0, base_od * 1.4)
        eff_ar = min(10.0, base_ar * 1.4)
    elif replay.mods & oa.MOD_EZ:
        eff_cs *= 0.5
        eff_od *= 0.5
        eff_ar *= 0.5

    radius = max(1.0, 54.4 - 4.48 * eff_cs)
    hit50_bm = max(1.0, 200.0 - 10.0 * eff_od)
    hit50_real = hit50_bm / clock_rate

    t_bms = [fr[0] for fr in frames_full]

    # Beatmap-aligned X-Ray
    hit_errors_real: list[float] = []
    jump_errors_real: list[float] = []
    stream_errors_real: list[float] = []
    k1_errors_real: list[float] = []
    k2_errors_real: list[float] = []
    misses: list[dict[str, Any]] = []
    miss_counts: dict[str, int] = {cls: 0 for cls in MISS_CLASSES}
    cursor_on_circle_misses = 0
    cursor_dwells_ms: list[float] = []
    tap_dwell_positions_pct: list[float] = []
    timeline_bins: list[dict[str, Any]] = []
    choke_clusters: list[dict[str, Any]] = []
    jump_gallop_ms: float | None = None

    if osu_map is not None and osu_map.hit_objects:
        objects: list[oa.HitObject] = []
        for o in osu_map.hit_objects:
            if o.obj_type & 8:
                continue
            y_coord = (384.0 - o.y) if (replay.mods & oa.MOD_HR) else o.y
            objects.append(oa.HitObject(x=o.x, y=y_coord, time=o.time, obj_type=o.obj_type))
        objects.sort(key=lambda o: o.time)

        obj_labels = _classify_hit_objects_jump_vs_stream(
            objects, osu_map.timing_points, clock_rate
        )

        obj_matched = [False] * len(objects)
        obj_hit_err_real: list[float | None] = [None] * len(objects)
        obj_matched_tap: list[_Tap | None] = [None] * len(objects)
        obj_matched_tap_idx: list[int | None] = [None] * len(objects)
        tap_matched = [False] * len(taps)

        obj_start = 0
        for tap_idx, tap in enumerate(taps):
            while obj_start < len(objects) and objects[obj_start].time < tap.t_bm - hit50_bm:
                obj_start += 1
            j = obj_start
            while j < len(objects) and objects[j].time <= tap.t_bm + hit50_bm:
                if not obj_matched[j]:
                    obj = objects[j]
                    if math.hypot(tap.x - obj.x, tap.y - obj.y) <= radius:
                        obj_matched[j] = True
                        tap_matched[tap_idx] = True
                        err_real = (tap.t_bm - obj.time) / clock_rate
                        obj_hit_err_real[j] = err_real
                        obj_matched_tap[j] = tap
                        obj_matched_tap_idx[j] = tap_idx
                        hit_errors_real.append(err_real)
                        if obj_labels[j] == "stream":
                            stream_errors_real.append(err_real)
                        else:
                            jump_errors_real.append(err_real)
                        if tap.key == 1:
                            k1_errors_real.append(err_real)
                        else:
                            k2_errors_real.append(err_real)
                        break
                j += 1

        # Jump gallop from consecutive alternating jump runs (suppresses singletap false positives)
        jump_runs: list[list[tuple[int, int, float, float]]] = []
        cur_jump_run: list[tuple[int, int, float, float]] = []
        last_jump_obj_idx = -2
        total_jump_pairs = 0
        for idx in range(1, len(objects)):
            if (
                obj_matched[idx]
                and obj_matched[idx - 1]
                and obj_labels[idx] == "jump"
                and obj_labels[idx - 1] == "jump"
            ):
                t_prev = obj_matched_tap[idx - 1]
                t_cur = obj_matched_tap[idx]
                ti_prev = obj_matched_tap_idx[idx - 1]
                ti_cur = obj_matched_tap_idx[idx]
                dt_obj = (objects[idx].time - objects[idx - 1].time) / clock_rate
                if t_prev and t_cur and half_beat_real * 0.68 <= dt_obj <= 600.0:
                    total_jump_pairs += 1
                    dt_tap = t_cur.t_real - t_prev.t_real
                    if (
                        t_prev.key != t_cur.key
                        and ti_prev is not None
                        and ti_cur == ti_prev + 1
                        and half_beat_real * 0.68 <= dt_tap <= 600.0
                    ):
                        edge = (t_prev.key, t_cur.key, dt_tap, dt_obj)
                        if (
                            cur_jump_run
                            and idx == last_jump_obj_idx + 1
                            and abs(dt_tap - cur_jump_run[-1][2]) <= max(60.0, 0.45 * min(dt_tap, cur_jump_run[-1][2]))
                        ):
                            cur_jump_run.append(edge)
                        else:
                            if cur_jump_run:
                                jump_runs.append(cur_jump_run)
                            cur_jump_run = [edge]
                        last_jump_obj_idx = idx
                        continue
            if cur_jump_run:
                jump_runs.append(cur_jump_run)
                cur_jump_run = []
        if cur_jump_run:
            jump_runs.append(cur_jump_run)
        jump_gallop_ms = _compute_jump_gallop_from_runs(
            jump_runs, total_jump_pairs, half_beat_real, eff_bpm_known
        )

        # Unmatched hit object miss classification + X-Ray
        consumed_tap = list(tap_matched)
        unmatched_tap_indices = [i for i, m in enumerate(consumed_tap) if not m]
        tap_times_bm = [t.t_bm for t in taps]
        xray_half_bm = 250.0 * clock_rate

        obj_miss_class: list[str | None] = [None] * len(objects)
        for obj_idx, obj in enumerate(objects):
            if obj_matched[obj_idx]:
                entered, entry_ms, exit_ms, _ = _cursor_window_intersection(
                    frames_full,
                    t_bms,
                    obj.x,
                    obj.y,
                    obj.time,
                    radius,
                    hit50_bm,
                    clock_rate,
                )
                if entered and entry_ms is not None and exit_ms is not None:
                    dwell_ms = exit_ms - entry_ms
                    if dwell_ms > 2.0:
                        cursor_dwells_ms.append(dwell_ms)
                        tap_dt_hit = obj_hit_err_real[obj_idx]
                        if tap_dt_hit is not None:
                            pos_pct = max(0.0, min(100.0, (tap_dt_hit - entry_ms) / dwell_ms * 100.0))
                            tap_dwell_positions_pct.append(pos_pct)
                continue

            cursor_entered, cursor_entry_ms, cursor_exit_ms, min_dist_px = _cursor_window_intersection(
                frames_full,
                t_bms,
                obj.x,
                obj.y,
                obj.time,
                radius,
                hit50_bm,
                clock_rate,
            )

            # Nearest unconsumed tap within +-250ms real (preferring +-hit50_bm first)
            in_hit50_best: tuple[float, int] | None = None
            in_250_best: tuple[float, int] | None = None
            t_lo = bisect_left(tap_times_bm, obj.time - xray_half_bm - 1e-6)
            t_hi = bisect_right(tap_times_bm, obj.time + xray_half_bm + 1e-6)
            for ti in range(t_lo, t_hi):
                if consumed_tap[ti]:
                    continue
                abs_dt = abs(taps[ti].t_bm - obj.time)
                if abs_dt <= hit50_bm + 1e-6:
                    if in_hit50_best is None or abs_dt < in_hit50_best[0]:
                        in_hit50_best = (abs_dt, ti)
                else:
                    if in_250_best is None or abs_dt < in_250_best[0]:
                        in_250_best = (abs_dt, ti)

            chosen_ti = in_hit50_best[1] if in_hit50_best is not None else (
                in_250_best[1] if in_250_best is not None else None
            )

            tap_obj: _Tap | None = None
            tap_dt_real: float | None = None
            tap_dist_px: float | None = None
            cursor_inside_at_tap = False

            if chosen_ti is None:
                miss_class = "NO_TAP"
            else:
                consumed_tap[chosen_ti] = True
                tap_obj = taps[chosen_ti]
                dt_bm = tap_obj.t_bm - obj.time
                tap_dt_real = dt_bm / clock_rate
                tap_dist_px = math.hypot(tap_obj.x - obj.x, tap_obj.y - obj.y)
                cursor_inside_at_tap = tap_dist_px <= (radius + 1.5)

                if cursor_inside_at_tap:
                    miss_class = "EARLY_ON_CIRCLE" if dt_bm < 0.0 else "AFTER_LEAVING"
                elif cursor_entered:
                    assert cursor_entry_ms is not None and cursor_exit_ms is not None
                    if tap_dt_real < cursor_entry_ms:
                        miss_class = "BEFORE_ARRIVAL"
                    elif tap_dt_real > cursor_exit_ms:
                        miss_class = "AFTER_LEAVING"
                    else:
                        miss_class = "EARLY_ON_CIRCLE"
                else:
                    if min_dist_px <= 1.6 * radius:
                        miss_class = "TRUE_AIM_CLOSE"
                    else:
                        miss_class = "TRUE_AIM_FAR"

            miss_counts[miss_class] += 1
            obj_miss_class[obj_idx] = miss_class
            if cursor_entered or cursor_inside_at_tap:
                cursor_on_circle_misses += 1

            # Extract cursor frames within [obj.time - 250*clock_rate, obj.time + 250*clock_rate]
            f_lo = bisect_left(t_bms, obj.time - xray_half_bm - 1e-6)
            f_hi = bisect_right(t_bms, obj.time + xray_half_bm + 1e-6)
            xray_frames = [
                {
                    "dt_ms": round((frames_full[fi][0] - obj.time) / clock_rate, 2),
                    "x": round(frames_full[fi][1], 2),
                    "y": round(frames_full[fi][2], 2),
                    "k1": frames_full[fi][3],
                    "k2": frames_full[fi][4],
                }
                for fi in range(f_lo, f_hi)
            ]

            prev_o = objects[obj_idx - 1] if obj_idx > 0 else None
            misses.append(
                {
                    "index": len(misses),
                    "obj_index": obj_idx,
                    "time_ms": round(obj.time, 2),
                    "time_real_ms": round(obj.time / clock_rate, 2),
                    "obj_x": round(obj.x, 2),
                    "obj_y": round(obj.y, 2),
                    "prev_obj_x": round(prev_o.x, 2) if prev_o else None,
                    "prev_obj_y": round(prev_o.y, 2) if prev_o else None,
                    "pattern": obj_labels[obj_idx],
                    "radius": round(radius, 2),
                    "hit50_ms": round(hit50_real, 2),
                    "hit50_bm": round(hit50_bm, 2),
                    "miss_class": miss_class,
                    "tap_dt_ms": _round_opt(tap_dt_real, 2),
                    "tap_x": round(tap_obj.x, 2) if tap_obj else None,
                    "tap_y": round(tap_obj.y, 2) if tap_obj else None,
                    "tap_key": tap_obj.key if tap_obj else None,
                    "tap_dist_px": _round_opt(tap_dist_px, 2),
                    "cursor_entered": cursor_entered,
                    "cursor_entry_ms": _round_opt(cursor_entry_ms, 2),
                    "cursor_exit_ms": _round_opt(cursor_exit_ms, 2),
                    "min_dist_px": _round_opt(min_dist_px, 2) if math.isfinite(min_dist_px) else None,
                    "frames": xray_frames,
                }
            )

        # Timeline bins (10s beatmap-ms bins)
        bin_width_ms = 10000.0
        first_t = max(0.0, objects[0].time)
        last_t = objects[-1].time
        bin_map: dict[int, dict[str, Any]] = {}
        for idx, obj in enumerate(objects):
            b_idx = max(0, int((obj.time - first_t) // bin_width_ms))
            if b_idx not in bin_map:
                b_start = first_t + b_idx * bin_width_ms
                b_end = b_start + bin_width_ms
                bin_map[b_idx] = {
                    "start_ms": round(b_start, 1),
                    "end_ms": round(b_end, 1),
                    "start_real_ms": round(b_start / clock_rate, 1),
                    "end_real_ms": round(b_end / clock_rate, 1),
                    "hits": 0,
                    "misses": 0,
                    "errors": [],
                    "miss_classes": Counter(),
                }
            entry = bin_map[b_idx]
            if obj_matched[idx]:
                entry["hits"] += 1
                if obj_hit_err_real[idx] is not None:
                    entry["errors"].append(obj_hit_err_real[idx])
            else:
                entry["misses"] += 1
                if obj_miss_class[idx]:
                    entry["miss_classes"][obj_miss_class[idx]] += 1

        for b_idx in sorted(bin_map.keys()):
            b_raw = bin_map[b_idx]
            errs = b_raw["errors"]
            timeline_bins.append(
                {
                    "start_ms": b_raw["start_ms"],
                    "end_ms": b_raw["end_ms"],
                    "start_real_ms": b_raw["start_real_ms"],
                    "end_real_ms": b_raw["end_real_ms"],
                    "hits": b_raw["hits"],
                    "misses": b_raw["misses"],
                    "object_count": b_raw["hits"] + b_raw["misses"],
                    "mean_err_ms": _round_opt(_mean_opt(errs), 2),
                    "ur": _round_opt(_ur_from_errors(errs), 1),
                    "miss_classes": dict(b_raw["miss_classes"]),
                }
            )

        choke_clusters = _build_choke_clusters(
            misses=misses,
            timeline_bins=timeline_bins,
            osu_path=str(osu_path) if osu_path else None,
            clock_rate=clock_rate,
            map_end_ms=last_t,
        )
    else:
        # Unaligned jump gallop fallback from non-burst alternating tap runs
        u_runs: list[list[tuple[int, int, float, float]]] = []
        cur_u_run: list[tuple[int, int, float, float]] = []
        last_u_idx = -2
        total_u_jump_pairs = 0
        for i in range(1, len(taps)):
            if id(taps[i]) in burst_tap_ids and id(taps[i - 1]) in burst_tap_ids:
                if cur_u_run:
                    u_runs.append(cur_u_run)
                    cur_u_run = []
                continue
            dt_real = taps[i].t_real - taps[i - 1].t_real
            if half_beat_real * 0.68 <= dt_real <= 600.0:
                total_u_jump_pairs += 1
                if taps[i].key != taps[i - 1].key:
                    edge = (taps[i - 1].key, taps[i].key, dt_real, dt_real)
                    if (
                        cur_u_run
                        and i == last_u_idx + 1
                        and abs(dt_real - cur_u_run[-1][2]) <= max(60.0, 0.45 * min(dt_real, cur_u_run[-1][2]))
                    ):
                        cur_u_run.append(edge)
                    else:
                        if cur_u_run:
                            u_runs.append(cur_u_run)
                        cur_u_run = [edge]
                    last_u_idx = i
                    continue
            if cur_u_run:
                u_runs.append(cur_u_run)
                cur_u_run = []
        if cur_u_run:
            u_runs.append(cur_u_run)
        jump_gallop_ms = _compute_jump_gallop_from_runs(
            u_runs, total_u_jump_pairs, half_beat_real, eff_bpm_known
        )

    cursor_dwell_median_ms = _median_opt(cursor_dwells_ms)
    tap_dwell_position_pct = _median_opt(tap_dwell_positions_pct)

    ur_overall = _ur_from_errors(hit_errors_real)
    ur_jump = _ur_from_errors(jump_errors_real)
    ur_stream = _ur_from_errors(stream_errors_real)
    mean_err_ms = _mean_opt(hit_errors_real)
    k1_mean_err_ms = _mean_opt(k1_errors_real)
    k2_mean_err_ms = _mean_opt(k2_errors_real)
    k1_k2_err_delta_ms = (
        (k1_mean_err_ms - k2_mean_err_ms)
        if (k1_mean_err_ms is not None and k2_mean_err_ms is not None)
        else None
    )

    total_detected_misses = len(misses)
    cursor_on_circle_miss_pct = (
        (cursor_on_circle_misses / total_detected_misses * 100.0)
        if total_detected_misses > 0
        else 0.0
    )

    drunkdeer_advice = _compute_drunkdeer_advice(
        hold_ms_k1_median=hold_ms_k1_median,
        hold_ms_k2_median=hold_ms_k2_median,
        key_overlap_pct=key_overlap_pct,
        double_tap_mash_pct=double_tap_mash_pct,
        switch_bounce_count=switch_bounce_count,
        switch_bounce_pct=switch_bounce_pct,
        k1_k2_err_delta_ms=k1_k2_err_delta_ms,
        jump_gallop_ms=jump_gallop_ms,
        stream_gallop_ms=stream_gallop_ms,
    )

    acc = oa.calc_accuracy(replay.n300, replay.n100, replay.n50, replay.nmiss)
    verdict = _build_verdict_bullets(
        acc=acc,
        nmiss=replay.nmiss if total_detected_misses == 0 else total_detected_misses,
        ur_overall=ur_overall,
        ur_jump=ur_jump,
        ur_stream=ur_stream,
        mean_err_ms=mean_err_ms,
        miss_counts=miss_counts,
        cursor_on_circle_miss_pct=cursor_on_circle_miss_pct,
        choke_clusters=choke_clusters,
        jump_gallop_ms=jump_gallop_ms,
        stream_gallop_ms=stream_gallop_ms,
        double_tap_mash_pct=double_tap_mash_pct,
        switch_bounce_count=switch_bounce_count,
        switch_bounce_pct=switch_bounce_pct,
    )

    raw_sr = oa.lookup_sr(bmap_entry.std_sr, replay.mods) if bmap_entry else None
    sr = _valid_sr(raw_sr)
    replay_id = replay.replay_md5 or hashlib.sha1(replay.path.encode("utf-8", errors="ignore")).hexdigest()[:16]

    miss_breakdown: dict[str, int] = dict(miss_counts)
    miss_breakdown["total"] = total_detected_misses

    return {
        "id": replay_id,
        "file": os.path.basename(replay.path),
        "path": replay.path,
        "beatmap_md5": replay.beatmap_md5,
        "osu_path": str(osu_path) if osu_path else None,
        "folder_name": bmap_entry.folder_name if bmap_entry else None,
        "osu_filename": bmap_entry.osu_filename if bmap_entry else None,
        "artist": bmap_entry.artist if bmap_entry else None,
        "title": bmap_entry.title if bmap_entry else None,
        "difficulty": bmap_entry.difficulty if bmap_entry else None,
        "player": replay.player,
        "mods": replay.mods,
        "mods_str": oa.mods_to_str(replay.mods),
        "clock_rate": clock_rate,
        "sr": _round_opt(sr, 2),
        "eff_bpm": _round_opt(eff_bpm, 1),
        "cs": _round_opt(base_cs, 2),
        "od": _round_opt(base_od, 2),
        "ar": _round_opt(base_ar, 2),
        "eff_cs": _round_opt(eff_cs, 2),
        "eff_od": _round_opt(eff_od, 2),
        "eff_ar": _round_opt(eff_ar, 2),
        "radius": round(radius, 2),
        "hit50_ms": round(hit50_real, 2),
        "acc": round(acc, 2),
        "n300": replay.n300,
        "n100": replay.n100,
        "n50": replay.n50,
        "nmiss": replay.nmiss,
        "max_combo": replay.max_combo,
        "timestamp_utc": replay.timestamp_utc,
        "timestamp_ticks": replay.timestamp_ticks,
        "aligned": bool(osu_map is not None and osu_map.hit_objects),
        "matched_hits": len(hit_errors_real),
        "ur_overall": _round_opt(ur_overall, 2),
        "ur_jump": _round_opt(ur_jump, 2),
        "ur_stream": _round_opt(ur_stream, 2),
        "mean_err_ms": _round_opt(mean_err_ms, 2),
        "k1_mean_err_ms": _round_opt(k1_mean_err_ms, 2),
        "k2_mean_err_ms": _round_opt(k2_mean_err_ms, 2),
        "k1_k2_err_delta_ms": _round_opt(k1_k2_err_delta_ms, 2),
        "k1_taps": k1_taps,
        "k2_taps": k2_taps,
        "total_taps": total_taps,
        "alternation_pct": round(alternation_pct, 2),
        "hold_ms_k1_median": _round_opt(hold_ms_k1_median, 2),
        "hold_ms_k2_median": _round_opt(hold_ms_k2_median, 2),
        "hold_asymmetry_ms": _round_opt(hold_asymmetry_ms, 2),
        "key_overlap_pct": round(key_overlap_pct, 2),
        "double_tap_mash_pct": round(double_tap_mash_pct, 2),
        "switch_bounce_count": switch_bounce_count,
        "switch_bounce_pct": round(switch_bounce_pct, 2),
        "jump_gallop_ms": _round_opt(jump_gallop_ms, 2),
        "stream_gallop_ms": _round_opt(stream_gallop_ms, 2),
        "actual_burst_bpm": _round_opt(actual_burst_bpm, 1),
        "cursor_dwell_median_ms": _round_opt(cursor_dwell_median_ms, 2),
        "tap_dwell_position_pct": _round_opt(tap_dwell_position_pct, 2),
        "cursor_on_circle_miss_pct": round(cursor_on_circle_miss_pct, 2),
        "miss_breakdown": miss_breakdown,
        "misses": misses,
        "timeline_bins": timeline_bins,
        "choke_clusters": choke_clusters,
        "drunkdeer_advice": drunkdeer_advice,
        "verdict": verdict,
    }


def _compare_summary(r: dict[str, Any]) -> dict[str, Any]:
    return {
        "id": r.get("id"),
        "player": r.get("player"),
        "title": r.get("title"),
        "artist": r.get("artist"),
        "difficulty": r.get("difficulty"),
        "beatmap_md5": r.get("beatmap_md5"),
        "mods": r.get("mods"),
        "mods_str": r.get("mods_str"),
        "clock_rate": r.get("clock_rate"),
        "sr": r.get("sr"),
        "eff_bpm": r.get("eff_bpm"),
        "acc": r.get("acc"),
        "nmiss": r.get("nmiss"),
        "max_combo": r.get("max_combo"),
        "ur_overall": r.get("ur_overall"),
        "is_pro_ref": bool(r.get("is_pro_ref", False)),
    }


def compare_replays(user_autopsy: dict[str, Any], pro_autopsy: dict[str, Any]) -> dict[str, Any]:
    """Compare a user replay against a pro reference replay across aim, timing, and tapping metrics."""
    user_md5 = user_autopsy.get("beatmap_md5")
    pro_md5 = pro_autopsy.get("beatmap_md5")
    same_map = bool(user_md5 and pro_md5 and user_md5 == pro_md5)

    metric_specs: list[tuple[str, str, str, str]] = [
        ("acc", "Accuracy", "%", "higher"),
        ("nmiss", "Misses", "", "lower"),
        ("ur_overall", "Overall UR", "UR", "lower"),
        ("ur_jump", "Jump UR", "UR", "lower"),
        ("ur_stream", "Stream UR", "UR", "lower"),
        ("hold_ms_k1_median", "K1 Hold Time", "ms", "neutral"),
        ("hold_ms_k2_median", "K2 Hold Time", "ms", "neutral"),
        ("hold_asymmetry_ms", "Hold Asymmetry", "ms", "lower"),
        ("key_overlap_pct", "Key Overlap", "%", "lower"),
        ("double_tap_mash_pct", "Double-Tap Mash", "%", "lower"),
        ("k1_mean_err_ms", "K1 Mean Offset", "ms", "abs_lower"),
        ("k2_mean_err_ms", "K2 Mean Offset", "ms", "abs_lower"),
        ("jump_gallop_ms", "Jump Gallop", "ms", "lower"),
        ("stream_gallop_ms", "Stream Gallop", "ms", "lower"),
        ("actual_burst_bpm", "Burst Speed", "BPM", "neutral"),
        ("cursor_dwell_median_ms", "Cursor Dwell", "ms", "neutral"),
        ("tap_dwell_position_pct", "Tap Dwell Position", "%", "neutral"),
        ("cursor_on_circle_miss_pct", "On-Circle Misses", "%", "neutral"),
    ]

    metrics: list[dict[str, Any]] = []
    by_key: dict[str, dict[str, Any]] = {}
    for key, label, unit, direction in metric_specs:
        u_raw = user_autopsy.get(key)
        p_raw = pro_autopsy.get(key)
        u_val = float(u_raw) if u_raw is not None else None
        p_val = float(p_raw) if p_raw is not None else None
        delta = _round_opt(u_val - p_val, 2) if (u_val is not None and p_val is not None) else None

        better: str | None = None
        if u_val is not None and p_val is not None:
            if direction == "higher":
                better = "tie" if abs(u_val - p_val) < 1e-6 else ("user" if u_val > p_val else "pro")
            elif direction == "lower":
                better = "tie" if abs(u_val - p_val) < 1e-6 else ("user" if u_val < p_val else "pro")
            elif direction == "abs_lower":
                au, ap = abs(u_val), abs(p_val)
                better = "tie" if abs(au - ap) < 1e-6 else ("user" if au < ap else "pro")
            else:
                better = "neutral"

        u_out: float | int | None = int(u_raw) if (key == "nmiss" and u_raw is not None) else _round_opt(u_val, 2)
        p_out: float | int | None = int(p_raw) if (key == "nmiss" and p_raw is not None) else _round_opt(p_val, 2)
        d_out: float | int | None = (
            int(u_out - p_out)
            if (key == "nmiss" and isinstance(u_out, int) and isinstance(p_out, int))
            else delta
        )

        row = {
            "key": key,
            "label": label,
            "unit": unit,
            "user": u_out,
            "pro": p_out,
            "delta": d_out,
            "better": better,
        }
        metrics.append(row)
        by_key[key] = row

    pro_name = pro_autopsy.get("player") or "Pro reference"
    u_mods = user_autopsy.get("mods_str") or "NM"
    p_mods = pro_autopsy.get("mods_str") or "NM"

    takeaways: list[str] = []

    u_acc = by_key["acc"]["user"]
    p_acc = by_key["acc"]["pro"]
    u_miss = by_key["nmiss"]["user"]
    p_miss = by_key["nmiss"]["pro"]
    if u_acc is not None and p_acc is not None and u_miss is not None and p_miss is not None:
        scope = "On the same map" if same_map else "Across these runs"
        mod_note = f" ({u_mods} vs {p_mods})" if u_mods != p_mods else f" ({u_mods})"
        if u_miss > p_miss or u_acc < p_acc:
            takeaways.append(
                f"{scope}{mod_note}, {pro_name} reached {p_acc:.2f}% with {p_miss} misses vs your {u_acc:.2f}% and {u_miss} misses."
            )
        elif u_miss < p_miss or u_acc > p_acc:
            takeaways.append(
                f"{scope}{mod_note}, you edged out {pro_name} ({u_acc:.2f}% / {u_miss} misses vs {p_acc:.2f}% / {p_miss} misses)."
            )
        else:
            takeaways.append(
                f"{scope}{mod_note}, both runs matched at {u_acc:.2f}% accuracy and {u_miss} misses."
            )

    scored_gaps: list[tuple[float, str]] = []

    u_ur = by_key["ur_overall"]["user"]
    p_ur = by_key["ur_overall"]["pro"]
    if u_ur is not None and p_ur is not None and abs(u_ur - p_ur) >= 5.0:
        if u_ur > p_ur:
            scored_gaps.append(
                (
                    abs(u_ur - p_ur) / 10.0,
                    f"Timing spread is wider on your run (UR {u_ur:.0f} vs {pro_name}'s {p_ur:.0f}) — tightening hit consistency will cut 100s and early/late misses.",
                )
            )
        else:
            scored_gaps.append(
                (
                    abs(u_ur - p_ur) / 10.0,
                    f"Your timing spread is tighter than {pro_name}'s (UR {u_ur:.0f} vs {p_ur:.0f}).",
                )
            )

    u_dwell = by_key["cursor_dwell_median_ms"]["user"]
    p_dwell = by_key["cursor_dwell_median_ms"]["pro"]
    u_pos = by_key["tap_dwell_position_pct"]["user"]
    p_pos = by_key["tap_dwell_position_pct"]["pro"]
    if u_dwell is not None and p_dwell is not None and (
        abs(u_dwell - p_dwell) >= 5.0
        or (u_pos is not None and p_pos is not None and abs(u_pos - p_pos) >= 8.0)
    ):
        pos_txt = (
            f" and tap at {u_pos:.0f}% through the dwell vs {p_pos:.0f}%"
            if (u_pos is not None and p_pos is not None)
            else ""
        )
        score = max(abs(u_dwell - p_dwell) / 5.0, abs((u_pos or 0.0) - (p_pos or 0.0)) / 8.0)
        scored_gaps.append(
            (
                score,
                f"Your cursor stays on each circle {u_dwell:.1f}ms vs {pro_name}'s {p_dwell:.1f}ms{pos_txt}, showing a clear difference in aim-to-tap margin.",
            )
        )

    u_ov = by_key["key_overlap_pct"]["user"]
    p_ov = by_key["key_overlap_pct"]["pro"]
    u_mash = by_key["double_tap_mash_pct"]["user"]
    p_mash = by_key["double_tap_mash_pct"]["pro"]
    if u_ov is not None and p_ov is not None and abs(u_ov - p_ov) >= 5.0:
        if u_ov > p_ov:
            scored_gaps.append(
                (
                    abs(u_ov - p_ov) / 6.0,
                    f"Your key overlap is higher ({u_ov:.1f}% vs {pro_name}'s {p_ov:.1f}%), meaning cleaner key releases could reduce finger lockups.",
                )
            )
        else:
            scored_gaps.append(
                (
                    abs(u_ov - p_ov) / 6.0,
                    f"Your key releases are cleaner than {pro_name}'s ({u_ov:.1f}% overlap vs {p_ov:.1f}%).",
                )
            )
    elif u_mash is not None and p_mash is not None and abs(u_mash - p_mash) >= 1.5:
        scored_gaps.append(
            (
                abs(u_mash - p_mash) * 2.0,
                f"Double-tap mashing differs noticeably ({u_mash:.1f}% vs {pro_name}'s {p_mash:.1f}%).",
            )
        )

    u_sg = by_key["stream_gallop_ms"]["user"]
    p_sg = by_key["stream_gallop_ms"]["pro"]
    u_jg = by_key["jump_gallop_ms"]["user"]
    p_jg = by_key["jump_gallop_ms"]["pro"]
    if u_sg is not None and p_sg is not None and abs(u_sg - p_sg) >= 4.0:
        scored_gaps.append(
            (
                abs(u_sg - p_sg) / 3.0,
                f"Stream finger spacing has {u_sg:.1f}ms gallop vs {pro_name}'s {p_sg:.1f}ms — even alternation will stabilize bursts.",
            )
        )
    elif u_jg is not None and p_jg is not None and abs(u_jg - p_jg) >= 5.0:
        scored_gaps.append(
            (
                abs(u_jg - p_jg) / 4.0,
                f"Jump alternation shows {u_jg:.1f}ms gallop vs {pro_name}'s {p_jg:.1f}ms.",
            )
        )

    u_asym = by_key["hold_asymmetry_ms"]["user"]
    p_asym = by_key["hold_asymmetry_ms"]["pro"]
    if u_asym is not None and p_asym is not None and abs(u_asym - p_asym) >= 4.0:
        scored_gaps.append(
            (
                abs(u_asym - p_asym) / 4.0,
                f"Hold-time asymmetry between K1 and K2 is {u_asym:.1f}ms vs {pro_name}'s {p_asym:.1f}ms.",
            )
        )

    scored_gaps.sort(key=lambda item: item[0], reverse=True)
    for _, text in scored_gaps:
        if len(takeaways) >= 3:
            break
        takeaways.append(text)

    fallbacks = [
        f"Compare individual misses in the X-Ray viewer to see where {pro_name}'s cursor path and tap timing diverged from yours.",
        "Both runs show comparable tapping balance and key control across the measured mechanics.",
        "Focus on matching cursor entry margin before tapping on high-spacing jumps.",
    ]
    for fb in fallbacks:
        if len(takeaways) >= 3:
            break
        takeaways.append(fb)

    return {
        "same_map": same_map,
        "user": _compare_summary(user_autopsy),
        "pro": _compare_summary(pro_autopsy),
        "metrics": metrics,
        "takeaways": takeaways[:3],
    }


def extract_ghost_window(
    pro_replay_path: str | Path | oa.ReplayData,
    bmap_entry: oa.BeatmapEntry | None,
    osu_map: oa.OsuBeatmap | None,
    target_obj_index: int,
    target_obj_time_bm: float,
    target_mods: int,
    radius: float,
) -> dict[str, Any] | None:
    """Extract a pro replay's cursor frames & taps around a target object, normalized to target orientation."""
    if isinstance(pro_replay_path, oa.ReplayData):
        pro_replay = pro_replay_path
    else:
        p = Path(pro_replay_path)
        if not p.is_file():
            return None
        try:
            pro_replay = oa.parse_osr(p)
        except Exception:
            return None

    pro_clock = oa.clock_rate_from_mods(pro_replay.mods)
    extracted = _extract_frames_and_taps(pro_replay.frames, pro_clock)
    raw_frames: list[tuple[float, float, float, bool, bool]] = extracted["frames_full"]
    raw_taps: list[_Tap] = extracted["taps"]
    if not raw_frames:
        return None

    flip_y = bool(pro_replay.mods & oa.MOD_HR) != bool(target_mods & oa.MOD_HR)
    if flip_y:
        frames_full = [(t_bm, x, 384.0 - y, k1, k2) for (t_bm, x, y, k1, k2) in raw_frames]
        taps = [
            _Tap(
                t_real=tp.t_real,
                t_bm=tp.t_bm,
                key=tp.key,
                x=tp.x,
                y=384.0 - tp.y,
                other_still_held=tp.other_still_held,
                double_tap_mash=tp.double_tap_mash,
            )
            for tp in raw_taps
        ]
    else:
        frames_full = raw_frames
        taps = raw_taps

    t_bms = [fr[0] for fr in frames_full]
    win_half_bm = 250.0 * pro_clock
    win_lo = target_obj_time_bm - win_half_bm
    win_hi = target_obj_time_bm + win_half_bm

    f_lo = bisect_left(t_bms, win_lo - 1e-6)
    f_hi = bisect_right(t_bms, win_hi + 1e-6)
    ghost_frames = [
        {
            "dt_ms": round((frames_full[fi][0] - target_obj_time_bm) / pro_clock, 2),
            "x": round(frames_full[fi][1], 2),
            "y": round(frames_full[fi][2], 2),
            "k1": frames_full[fi][3],
            "k2": frames_full[fi][4],
        }
        for fi in range(f_lo, f_hi)
    ]

    tap_times_bm = [tp.t_bm for tp in taps]
    tp_lo = bisect_left(tap_times_bm, win_lo - 1e-6)
    tp_hi = bisect_right(tap_times_bm, win_hi + 1e-6)
    taps_window = [
        {
            "dt_ms": round((taps[ti].t_bm - target_obj_time_bm) / pro_clock, 2),
            "key": taps[ti].key,
            "x": round(taps[ti].x, 2),
            "y": round(taps[ti].y, 2),
        }
        for ti in range(tp_lo, tp_hi)
    ]

    cursor_entered = False
    cursor_entry_ms: float | None = None
    cursor_exit_ms: float | None = None
    hit_err_ms: float | None = None

    if osu_map is not None and osu_map.hit_objects:
        objects: list[oa.HitObject] = []
        for o in osu_map.hit_objects:
            if o.obj_type & 8:
                continue
            y_coord = (384.0 - o.y) if (target_mods & oa.MOD_HR) else o.y
            objects.append(oa.HitObject(x=o.x, y=y_coord, time=o.time, obj_type=o.obj_type))
        objects.sort(key=lambda o: o.time)

        if 0 <= target_obj_index < len(objects):
            base_cs = osu_map.cs
            base_od = osu_map.od
            pro_cs, pro_od = base_cs, base_od
            if pro_replay.mods & oa.MOD_HR:
                pro_cs = min(10.0, base_cs * 1.3)
                pro_od = min(10.0, base_od * 1.4)
            elif pro_replay.mods & oa.MOD_EZ:
                pro_cs *= 0.5
                pro_od *= 0.5
            pro_radius = max(1.0, 54.4 - 4.48 * pro_cs)
            pro_hit50_bm = max(1.0, 200.0 - 10.0 * pro_od)

            target_obj = objects[target_obj_index]
            cursor_entered, cursor_entry_ms, cursor_exit_ms, _ = _cursor_window_intersection(
                frames_full,
                t_bms,
                target_obj.x,
                target_obj.y,
                target_obj.time,
                radius,
                pro_hit50_bm,
                pro_clock,
            )

            obj_matched = [False] * len(objects)
            obj_start = 0
            for tap in taps:
                while obj_start < len(objects) and objects[obj_start].time < tap.t_bm - pro_hit50_bm:
                    obj_start += 1
                if obj_start > target_obj_index:
                    break
                j = obj_start
                while j < len(objects) and objects[j].time <= tap.t_bm + pro_hit50_bm:
                    if not obj_matched[j]:
                        obj = objects[j]
                        if math.hypot(tap.x - obj.x, tap.y - obj.y) <= pro_radius:
                            obj_matched[j] = True
                            if j == target_obj_index:
                                hit_err_ms = (tap.t_bm - obj.time) / pro_clock
                            break
                    j += 1
                if obj_matched[target_obj_index]:
                    break

    return {
        "player": pro_replay.player,
        "mods": pro_replay.mods,
        "mods_str": oa.mods_to_str(pro_replay.mods),
        "clock_rate": pro_clock,
        "cursor_entered": cursor_entered,
        "cursor_entry_ms": _round_opt(cursor_entry_ms, 2),
        "cursor_exit_ms": _round_opt(cursor_exit_ms, 2),
        "hit_err_ms": _round_opt(hit_err_ms, 2),
        "frames": ghost_frames,
        "taps_window": taps_window,
    }


def compute_session_fatigue(replays: list[dict[str, Any]]) -> dict[str, Any]:
    """Track hold-time creep, overlap spike, UR drift, and tap load -> 0-100 fatigue score."""
    if not replays:
        return {
            "score": 0,
            "level": "FRESH",
            "replay_count": 0,
            "total_session_taps": 0,
            "deltas": {
                "hold_ms_delta": None,
                "overlap_pct_delta": None,
                "ur_delta": None,
            },
            "baseline": {"hold_ms": None, "overlap_pct": None, "ur": None},
            "recent": {"hold_ms": None, "overlap_pct": None, "ur": None},
            "warning": "No plays recorded yet in this session.",
        }

    ordered = sorted(replays, key=lambda r: int(r.get("timestamp_ticks") or 0))
    total_taps = sum(int(r.get("total_taps") or 0) for r in ordered)

    def _avg_hold(r: dict[str, Any]) -> float | None:
        vals = [
            float(v)
            for v in (r.get("hold_ms_k1_median"), r.get("hold_ms_k2_median"))
            if v is not None
        ]
        return _mean_opt(vals)

    def _snapshot(items: list[dict[str, Any]]) -> dict[str, float | None]:
        holds = [h for r in items if (h := _avg_hold(r)) is not None]
        overlaps = [float(r["key_overlap_pct"]) for r in items if r.get("key_overlap_pct") is not None]
        urs = [float(r["ur_overall"]) for r in items if r.get("ur_overall") is not None]
        return {
            "hold_ms": _round_opt(_mean_opt(holds), 2),
            "overlap_pct": _round_opt(_mean_opt(overlaps), 2),
            "ur": _round_opt(_mean_opt(urs), 2),
        }

    if len(ordered) == 1:
        snap = _snapshot(ordered)
        load_pts = min(15.0, (total_taps / 12000.0) * 15.0)
        score = int(round(load_pts))
        level = "FRESH" if score < 20 else "WARMING"
        return {
            "score": score,
            "level": level,
            "replay_count": 1,
            "total_session_taps": total_taps,
            "deltas": {"hold_ms_delta": 0.0, "overlap_pct_delta": 0.0, "ur_delta": 0.0},
            "baseline": snap,
            "recent": snap,
            "warning": "Baseline captured — keep playing to track fatigue drift.",
        }

    base_n = max(1, min(2, len(ordered) // 2))
    rec_n = max(1, min(2, len(ordered) - base_n))
    base_snap = _snapshot(ordered[:base_n])
    rec_snap = _snapshot(ordered[-rec_n:])

    hold_delta = (
        (rec_snap["hold_ms"] - base_snap["hold_ms"])
        if (rec_snap["hold_ms"] is not None and base_snap["hold_ms"] is not None)
        else None
    )
    overlap_delta = (
        (rec_snap["overlap_pct"] - base_snap["overlap_pct"])
        if (rec_snap["overlap_pct"] is not None and base_snap["overlap_pct"] is not None)
        else None
    )
    ur_delta = (
        (rec_snap["ur"] - base_snap["ur"])
        if (rec_snap["ur"] is not None and base_snap["ur"] is not None)
        else None
    )

    hold_pts = min(30.0, max(0.0, hold_delta or 0.0) * 1.0)
    overlap_pts = min(25.0, max(0.0, overlap_delta or 0.0) * 1.25)
    ur_pts = min(30.0, max(0.0, ur_delta or 0.0) * 0.6)
    load_pts = min(15.0, (total_taps / 12000.0) * 15.0)
    score = int(round(min(100.0, max(0.0, hold_pts + overlap_pts + ur_pts + load_pts))))

    if score < 20:
        level = "FRESH"
        warning = "Hands are fresh and crisp — good time for peak skill pushes."
    elif score < 45:
        level = "WARMING"
        warning = "Light session wear showing — stay relaxed on key releases."
    elif score < 70:
        level = "FATIGUING"
        warning = "Fatigue climbing (hold creep / overlap / UR drift) — switch to lighter drills or take a short break."
    else:
        level = "REST_NOW"
        warning = "Heavy tapping fatigue detected — rest your hands 10-15 minutes to avoid building sloppy muscle memory."

    return {
        "score": score,
        "level": level,
        "replay_count": len(ordered),
        "total_session_taps": total_taps,
        "deltas": {
            "hold_ms_delta": _round_opt(hold_delta, 2),
            "overlap_pct_delta": _round_opt(overlap_delta, 2),
            "ur_delta": _round_opt(ur_delta, 2),
        },
        "baseline": base_snap,
        "recent": rec_snap,
        "warning": warning,
    }


def _probe_sample_rate(audio_path: Path) -> int:
    try:
        proc = subprocess.run(
            [
                "ffprobe",
                "-v",
                "error",
                "-select_streams",
                "a:0",
                "-show_entries",
                "stream=sample_rate",
                "-of",
                "default=noprint_wrappers=1:nokey=1",
                str(audio_path),
            ],
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
        )
        if proc.returncode == 0:
            line = proc.stdout.strip().splitlines()[0].strip()
            sr = int(line)
            if 8000 <= sr <= 192000:
                return sr
    except Exception:
        pass
    return 44100


def _build_atempo_chain(rate: float) -> list[str]:
    filters: list[str] = []
    r = float(rate)
    while r < 0.5 - 1e-9:
        filters.append("atempo=0.5")
        r /= 0.5
    while r > 2.0 + 1e-9:
        filters.append("atempo=2.0")
        r /= 2.0
    if abs(r - 1.0) > 1e-6:
        filters.append(f"atempo={r:.6f}")
    return filters


def _load_manifest(manifest_path: Path) -> list[dict[str, Any]]:
    if not manifest_path.is_file():
        return []
    try:
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
        if isinstance(data, list):
            return data
        if isinstance(data, dict) and isinstance(data.get("files"), list):
            return data["files"]
    except Exception:
        pass
    return []


def _save_manifest(manifest_path: Path, entries: list[dict[str, Any]]) -> None:
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps({"files": entries}, indent=2), encoding="utf-8")


def _format_num(val: float) -> str:
    if abs(val - round(val)) < 1e-6:
        return str(int(round(val)))
    return f"{val:.6f}".rstrip("0").rstrip(".")


def generate_practice_diff(
    osu_path: str | Path,
    rate: float = 1.0,
    start_ms: int | float | None = None,
    end_ms: int | float | None = None,
    ar: float | None = None,
    od: float | None = None,
    cs: float | None = None,
    preserve_pitch: bool = True,
    manifest_path: str | Path = "coach_created_files.json",
) -> dict[str, Any]:
    """Generate a time-stretched / sliced practice .osu + .mp3 in the beatmap folder."""
    src_osu = Path(osu_path)
    if not src_osu.is_file():
        raise FileNotFoundError(f".osu file not found: {src_osu}")
    rate = float(rate)
    if not math.isfinite(rate) or rate <= 0.1 or rate > 4.0:
        raise ValueError(f"Invalid practice rate: {rate}")

    raw_text = src_osu.read_text(encoding="utf-8-sig", errors="replace")
    lines = raw_text.splitlines()

    # First pass: inspect header & hit objects bounds
    section = ""
    orig_audio = ""
    orig_version = "Practice"
    max_obj_time = 0.0
    parsed_tps: list[tuple[float, float, bool, list[str]]] = []

    for raw in lines:
        s = raw.strip()
        if not s or s.startswith("//"):
            continue
        if s.startswith("[") and s.endswith("]"):
            section = s[1:-1]
            continue
        if section == "General" and ":" in s:
            k, v = s.split(":", 1)
            if k.strip() == "AudioFilename":
                orig_audio = v.strip()
        elif section == "Metadata" and ":" in s:
            k, v = s.split(":", 1)
            if k.strip() == "Version":
                orig_version = v.strip()
        elif section == "TimingPoints":
            cols = [c.strip() for c in s.split(",")]
            if len(cols) >= 2:
                try:
                    t_tp = float(cols[0])
                    bl = float(cols[1])
                    uninh = (int(float(cols[6])) == 1) if len(cols) >= 7 else (bl > 0)
                    parsed_tps.append((t_tp, bl, uninh, cols))
                except ValueError:
                    pass
        elif section == "HitObjects":
            cols = s.split(",")
            if len(cols) >= 4:
                try:
                    t_obj = float(cols[2])
                    if t_obj > max_obj_time:
                        max_obj_time = t_obj
                except ValueError:
                    pass

    if not orig_audio:
        raise ValueError(f"Missing AudioFilename in {src_osu}")
    src_audio = src_osu.parent / orig_audio
    if not src_audio.is_file():
        raise FileNotFoundError(f"Source audio not found: {src_audio}")

    is_sliced = start_ms is not None or end_ms is not None
    eff_start_ms: int | None = None
    eff_end_ms: int | None = None
    pad_start_ms = 0
    pad_end_ms: int | None = None

    if is_sliced:
        eff_start_ms = max(0, int(round(start_ms))) if start_ms is not None else 0
        eff_end_ms = (
            int(round(end_ms)) if end_ms is not None else int(round(max_obj_time))
        )
        if eff_end_ms < eff_start_ms:
            raise ValueError(f"end_ms ({eff_end_ms}) must be >= start_ms ({eff_start_ms})")
        pad_start_ms = max(0, eff_start_ms - 2000)
        pad_end_ms = eff_end_ms + 1500

    key_payload = json.dumps(
        {
            "src": str(src_osu.resolve()),
            "rate": round(rate, 4),
            "start": eff_start_ms,
            "end": eff_end_ms,
            "ar": ar,
            "od": od,
            "cs": cs,
            "pitch": preserve_pitch,
        },
        sort_keys=True,
    )
    digest = hashlib.sha1(key_payload.encode("utf-8")).hexdigest()[:8]
    rate_tag = f"{rate:.2f}".rstrip("0").rstrip(".")
    slice_suffix = "_slice" if is_sliced else ""
    out_audio_name = f"__coach_{digest}_{rate_tag}x{slice_suffix}.mp3"
    out_audio = src_osu.parent / out_audio_name

    # Build ffmpeg filtergraph
    sample_rate = _probe_sample_rate(src_audio)
    af_parts: list[str] = []
    if is_sliced and pad_end_ms is not None:
        af_parts.append(
            f"atrim=start={pad_start_ms / 1000.0:.6f}:end={pad_end_ms / 1000.0:.6f},asetpts=PTS-STARTPTS"
        )
    if abs(rate - 1.0) > 1e-6:
        if preserve_pitch:
            af_parts.extend(_build_atempo_chain(rate))
        else:
            new_sr = max(1000, int(round(sample_rate * rate)))
            af_parts.append(f"asetrate={new_sr},aresample={sample_rate}")

    cmd = ["ffmpeg", "-y", "-hide_banner", "-loglevel", "error", "-i", str(src_audio)]
    if af_parts:
        cmd.extend(["-af", ",".join(af_parts)])
    cmd.extend(["-vn", "-c:a", "libmp3lame", "-q:a", "4", str(out_audio)])

    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120, check=False)
    if proc.returncode != 0 or not out_audio.is_file():
        raise RuntimeError(f"ffmpeg failed ({proc.returncode}): {proc.stderr.strip()}")

    # Label & output .osu path (guaranteed unique & tagged [Coach ...])
    slice_label = f" {eff_start_ms // 1000}s-{eff_end_ms // 1000}s" if is_sliced else ""
    stat_bits = []
    if ar is not None:
        stat_bits.append(f"AR{ar:g}")
    if od is not None:
        stat_bits.append(f"OD{od:g}")
    if cs is not None:
        stat_bits.append(f"CS{cs:g}")
    stat_label = (" " + " ".join(stat_bits)) if stat_bits else ""
    coach_tag = f"[Coach {rate_tag}x{slice_label}{stat_label} {digest}]"
    new_version = f"{orig_version} {coach_tag}".strip()

    safe_tag = re.sub(r'[<>:"/\\|?*]', "_", coach_tag)
    out_osu_name = f"{src_osu.stem} {safe_tag}.osu"
    out_osu = src_osu.parent / out_osu_name

    # Rewrite .osu preserving sections
    out_lines: list[str] = []
    section = ""
    diff_seen = {"ApproachRate": False, "OverallDifficulty": False, "CircleSize": False}
    tp_written = False
    events_seen = False

    def _emit_difficulty_missing() -> None:
        if ar is not None and not diff_seen["ApproachRate"]:
            out_lines.append(f"ApproachRate:{_format_num(ar)}")
        if od is not None and not diff_seen["OverallDifficulty"]:
            out_lines.append(f"OverallDifficulty:{_format_num(od)}")
        if cs is not None and not diff_seen["CircleSize"]:
            out_lines.append(f"CircleSize:{_format_num(cs)}")

    def _rewrite_timing_points() -> list[str]:
        tp_lines: list[str] = []
        if is_sliced:
            red_candidates = [tp for tp in parsed_tps if tp[2] and tp[1] > 0 and tp[0] <= pad_start_ms + 1e-6]
            if not red_candidates:
                red_candidates = [tp for tp in parsed_tps if tp[2] and tp[1] > 0]
            active_red = red_candidates[-1] if red_candidates else None
            active_red_t = active_red[0] if active_red else float("-inf")

            green_candidates = [
                tp for tp in parsed_tps if (not tp[2]) and tp[0] <= pad_start_ms + 1e-6 and tp[0] >= active_red_t - 1e-6
            ]
            active_green = green_candidates[-1] if green_candidates else None

            if active_red is not None:
                cols = list(active_red[3])
                cols[0] = "0"
                cols[1] = _format_num(active_red[1] / rate)
                tp_lines.append(",".join(cols))
            if active_green is not None:
                cols = list(active_green[3])
                cols[0] = "0"
                # Keep negative inherited SV unchanged!
                tp_lines.append(",".join(cols))

            for t_tp, bl, uninh, cols_orig in parsed_tps:
                if t_tp <= pad_start_ms + 1e-6:
                    continue
                if pad_end_ms is not None and t_tp > pad_end_ms + 1e-6:
                    continue
                cols = list(cols_orig)
                cols[0] = _format_num((t_tp - pad_start_ms) / rate)
                if uninh and bl > 0:
                    cols[1] = _format_num(bl / rate)
                tp_lines.append(",".join(cols))
        else:
            for t_tp, bl, uninh, cols_orig in parsed_tps:
                cols = list(cols_orig)
                cols[0] = _format_num(t_tp / rate)
                if uninh and bl > 0:
                    cols[1] = _format_num(bl / rate)
                tp_lines.append(",".join(cols))
        return tp_lines

    for raw in lines:
        stripped = raw.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            if section == "Difficulty":
                _emit_difficulty_missing()
            elif section == "TimingPoints" and not tp_written:
                out_lines.extend(_rewrite_timing_points())
                tp_written = True
            section = stripped[1:-1]
            out_lines.append(raw)
            if section == "TimingPoints" and not tp_written:
                out_lines.extend(_rewrite_timing_points())
                tp_written = True
            continue

        if section == "TimingPoints":
            continue

        if section == "General" and ":" in stripped:
            k, v = stripped.split(":", 1)
            key = k.strip()
            if key == "AudioFilename":
                out_lines.append(f"AudioFilename: {out_audio_name}")
                continue
            if key == "AudioLeadIn":
                try:
                    lead = int(float(v.strip()))
                    new_lead = 0 if is_sliced else max(0, int(round(lead / rate)))
                    out_lines.append(f"AudioLeadIn: {new_lead}")
                    continue
                except ValueError:
                    pass
            if key == "PreviewTime":
                try:
                    prev = int(float(v.strip()))
                    if is_sliced:
                        new_prev = 0
                    elif prev > 0:
                        new_prev = int(round(prev / rate))
                    else:
                        new_prev = prev
                    out_lines.append(f"PreviewTime: {new_prev}")
                    continue
                except ValueError:
                    pass
            out_lines.append(raw)
            continue

        if section == "Metadata" and ":" in stripped:
            k, _v = stripped.split(":", 1)
            key = k.strip()
            if key == "Version":
                out_lines.append(f"Version:{new_version}")
                continue
            if key == "BeatmapID":
                out_lines.append("BeatmapID:0")
                continue
            out_lines.append(raw)
            continue

        if section == "Difficulty" and ":" in stripped:
            k, _v = stripped.split(":", 1)
            key = k.strip()
            if key == "ApproachRate" and ar is not None:
                diff_seen["ApproachRate"] = True
                out_lines.append(f"ApproachRate:{_format_num(ar)}")
                continue
            if key == "OverallDifficulty" and od is not None:
                diff_seen["OverallDifficulty"] = True
                out_lines.append(f"OverallDifficulty:{_format_num(od)}")
                continue
            if key == "CircleSize" and cs is not None:
                diff_seen["CircleSize"] = True
                out_lines.append(f"CircleSize:{_format_num(cs)}")
                continue
            out_lines.append(raw)
            continue

        if section == "Events":
            events_seen = True
            if stripped and not stripped.startswith("//") and stripped.startswith("2,"):
                cols = stripped.split(",")
                if len(cols) >= 3:
                    try:
                        b_start = float(cols[1])
                        b_end = float(cols[2])
                        new_bs = (b_start - pad_start_ms) / rate
                        new_be = (b_end - pad_start_ms) / rate
                        if is_sliced and pad_end_ms is not None:
                            max_rel = (pad_end_ms - pad_start_ms) / rate
                            if new_be <= 0 or new_bs >= max_rel:
                                continue
                            new_bs = max(0.0, new_bs)
                            new_be = min(max_rel, new_be)
                        if new_be <= new_bs:
                            continue
                        out_lines.append(f"2,{int(round(new_bs))},{int(round(new_be))}")
                        continue
                    except ValueError:
                        pass
            out_lines.append(raw)
            continue

        if section == "HitObjects" and stripped and not stripped.startswith("//"):
            cols = stripped.split(",")
            if len(cols) >= 4:
                try:
                    t_obj = float(cols[2])
                    obj_type = int(cols[3])
                except ValueError:
                    out_lines.append(raw)
                    continue
                if is_sliced:
                    assert eff_start_ms is not None and eff_end_ms is not None
                    if t_obj < eff_start_ms - 1e-6 or t_obj > eff_end_ms + 1e-6:
                        continue
                cols[2] = str(int(round((t_obj - pad_start_ms) / rate)))
                if (obj_type & 8) and len(cols) >= 6:
                    try:
                        end_t = float(cols[5])
                        cols[5] = str(int(round((end_t - pad_start_ms) / rate)))
                    except ValueError:
                        pass
                out_lines.append(",".join(cols))
                continue

        out_lines.append(raw)

    if section == "Difficulty":
        _emit_difficulty_missing()
    if section == "TimingPoints" and not tp_written:
        out_lines.extend(_rewrite_timing_points())
    _ = events_seen

    out_osu.write_text("\n".join(out_lines) + "\n", encoding="utf-8")

    mp = Path(manifest_path)
    entries = _load_manifest(mp)
    record = {
        "osu_path": str(out_osu),
        "audio_path": str(out_audio),
        "source_osu_path": str(src_osu),
        "rate": rate,
        "start_ms": eff_start_ms,
        "end_ms": eff_end_ms,
        "ar": ar,
        "od": od,
        "cs": cs,
        "preserve_pitch": preserve_pitch,
        "version": new_version,
        "created_at_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    # Replace existing record with identical osu_path if regenerated
    entries = [e for e in entries if e.get("osu_path") != record["osu_path"]]
    entries.append(record)
    _save_manifest(mp, entries)
    return record


def generate_practice_ladder(
    osu_path: str | Path,
    rates: list[float] | tuple[float, ...] = (0.75, 0.85, 0.95, 1.0),
    start_ms: int | float | None = None,
    end_ms: int | float | None = None,
    ar: float | None = None,
    od: float | None = None,
    cs: float | None = None,
    preserve_pitch: bool = True,
    manifest_path: str | Path = "coach_created_files.json",
) -> list[dict[str, Any]]:
    """Generate a multi-rate practice ladder of diffs for a beatmap or slice."""
    rate_list = [float(r) for r in rates]
    if not rate_list:
        raise ValueError("rates must not be empty")
    return [
        generate_practice_diff(
            osu_path=osu_path,
            rate=r,
            start_ms=start_ms,
            end_ms=end_ms,
            ar=ar,
            od=od,
            cs=cs,
            preserve_pitch=preserve_pitch,
            manifest_path=manifest_path,
        )
        for r in rate_list
    ]


def _is_safe_coach_filename(path: Path) -> bool:
    name = path.name
    return name.startswith("__coach_") or ("[Coach " in name)


def cleanup_practice_files(
    manifest_path: str | Path = "coach_created_files.json",
    osu_paths: list[str | Path] | None = None,
) -> dict[str, Any]:
    """Delete ONLY manifest-tracked files whose filename starts with __coach_ or contains '[Coach '."""
    mp = Path(manifest_path)
    entries = _load_manifest(mp)
    target_set = {str(Path(p)) for p in osu_paths} if osu_paths is not None else None

    deleted: list[str] = []
    skipped: list[str] = []
    remaining_entries: list[dict[str, Any]] = []

    for entry in entries:
        osu_p = entry.get("osu_path")
        audio_p = entry.get("audio_path")
        if target_set is not None and str(osu_p) not in target_set and str(audio_p) not in target_set:
            remaining_entries.append(entry)
            continue

        entry_deleted = False
        for fp_str in (osu_p, audio_p):
            if not fp_str:
                continue
            fp = Path(fp_str)
            if not _is_safe_coach_filename(fp):
                skipped.append(str(fp))
                continue
            if fp.is_file():
                try:
                    fp.unlink()
                    deleted.append(str(fp))
                    entry_deleted = True
                except OSError:
                    skipped.append(str(fp))
            else:
                entry_deleted = True

        if not entry_deleted:
            remaining_entries.append(entry)

    _save_manifest(mp, remaining_entries)
    return {
        "deleted": deleted,
        "skipped": skipped,
        "remaining": len(remaining_entries),
    }


def _load_pattern_cache(cache_path: Path) -> dict[str, Any]:
    if not cache_path.is_file():
        return {}
    try:
        data = json.loads(cache_path.read_text(encoding="utf-8"))
        if isinstance(data, dict):
            return data
    except Exception:
        pass
    return {}


def _save_pattern_cache(cache_path: Path, cache: dict[str, Any]) -> None:
    try:
        cache_path.parent.mkdir(parents=True, exist_ok=True)
        cache_path.write_text(json.dumps(cache), encoding="utf-8")
    except Exception:
        pass


def build_library_index(
    osu_dir: Path,
    cache_path: str | Path = "coach_cache.json",
    max_inspect: int = 120,
) -> dict[str, Any]:
    """Load osu!.db, scores.db, collection.db and profile up to max_inspect candidate .osu files."""
    osu_db_path = osu_dir / "osu!.db"
    scores_db_path = osu_dir / "scores.db"
    collection_db_path = osu_dir / "collection.db"

    db_header: dict[str, Any] = {}
    beatmaps: list[oa.BeatmapEntry] = []
    if osu_db_path.is_file():
        db_header, beatmaps = oa.parse_osu_db(osu_db_path)

    scores: list[oa.ScoreEntry] = []
    if scores_db_path.is_file():
        _, scores = oa.parse_scores_db(scores_db_path)

    collections: list[oa.CollectionEntry] = []
    if collection_db_path.is_file():
        _, collections = oa.parse_collection_db(collection_db_path)

    std_maps = [b for b in beatmaps if b.gameplay_mode == 0]
    all_beatmaps_by_md5: dict[str, oa.BeatmapEntry] = {
        b.md5_hash.lower(): b for b in beatmaps if b.md5_hash
    }
    beatmaps_by_md5: dict[str, oa.BeatmapEntry] = {
        b.md5_hash.lower(): b for b in std_maps if b.md5_hash
    }
    collection_md5s: set[str] = set()
    for c in collections:
        for md5 in c.md5s:
            collection_md5s.add(md5)

    cp = Path(cache_path)
    pattern_cache = _load_pattern_cache(cp)
    cache_dirty = False

    # Pick up to max_inspect std candidates matching our 4 training phases (NM and DT)
    inspect_candidates: list[tuple[int, oa.BeatmapEntry]] = []
    songs_dir = osu_dir / "Songs"
    for b in std_maps:
        if not b.md5_hash or not b.folder_name or not b.osu_filename:
            continue
        if b.drain_time < 30 or b.drain_time > 420:
            continue
        sr_nm = _valid_sr(oa.lookup_sr(b.std_sr, 0))
        sr_dt = _valid_sr(oa.lookup_sr(b.std_sr, oa.MOD_DT)) if oa.MOD_DT in b.std_sr else None
        bpm = b.primary_bpm or 0.0
        prio = 99
        if (sr_nm and 6.0 <= sr_nm <= 7.0 and 180 <= bpm <= 235) or (
            sr_dt and 6.0 <= sr_dt <= 7.0 and 180 <= bpm * 1.5 <= 235
        ):
            prio = 1
        elif (sr_nm and 7.2 <= sr_nm <= 8.4 and 240 <= bpm <= 295) or (
            sr_dt and 7.2 <= sr_dt <= 8.4 and 240 <= bpm * 1.5 <= 295
        ):
            prio = 2
        elif (210 <= bpm <= 275 and (sr_nm or 0) >= 5.0) or (
            210 <= bpm * 1.5 <= 275 and (sr_dt or 0) >= 5.0
        ):
            prio = 3
        elif b.md5_hash in collection_md5s or (sr_nm and 8.5 <= sr_nm <= 10.5) or (sr_dt and 8.5 <= sr_dt <= 10.5):
            prio = 4
        if prio < 99:
            inspect_candidates.append((prio, b))

    inspect_candidates.sort(key=lambda item: (item[0], -(item[1].n_circles + item[1].n_sliders)))

    inspected = 0
    for _prio, b in inspect_candidates:
        if inspected >= max_inspect:
            break
        cached = pattern_cache.get(b.md5_hash)
        if isinstance(cached, dict) and cached.get("last_mod_time") == b.last_mod_time:
            continue
        osu_file = songs_dir / b.folder_name / b.osu_filename
        if not osu_file.is_file():
            continue
        inspected += 1
        try:
            om = oa.parse_osu_file(osu_file)
            stats = oa._inspect_map_patterns(om, b.primary_bpm)
            stats["last_mod_time"] = b.last_mod_time
            pattern_cache[b.md5_hash] = stats
            cache_dirty = True
        except Exception:
            continue

    if cache_dirty:
        _save_pattern_cache(cp, pattern_cache)

    return {
        "osu_dir": str(osu_dir),
        "db_header": db_header,
        "beatmaps": std_maps,
        "all_beatmaps_count": len(beatmaps),
        "all_beatmaps_by_md5": all_beatmaps_by_md5,
        "beatmaps_by_md5": beatmaps_by_md5,
        "scores": [s for s in scores if s.mode == 0],
        "collections": collections,
        "collection_md5s": collection_md5s,
        "pattern_cache": pattern_cache,
    }


def _map_record(
    b: oa.BeatmapEntry,
    osu_dir: Path,
    mod_str: str = "NM",
    sr: float | None = None,
    eff_bpm: float | None = None,
    patterns: dict[str, Any] | None = None,
) -> dict[str, Any]:
    osu_path = str(osu_dir / "Songs" / b.folder_name / b.osu_filename) if (b.folder_name and b.osu_filename) else None
    rec: dict[str, Any] = {
        "beatmap_md5": b.md5_hash,
        "artist": b.artist,
        "title": b.title,
        "difficulty": b.difficulty,
        "creator": b.creator,
        "osu_path": osu_path,
        "mod": mod_str,
        "sr": _round_opt(sr, 2),
        "eff_bpm": _round_opt(eff_bpm, 1),
        "ar": round(b.ar, 2),
        "cs": round(b.cs, 2),
        "od": round(b.od, 2),
        "drain_time_s": b.drain_time,
    }
    if patterns:
        rec["burst_count"] = patterns.get("burst_count", 0)
        rec["stream_count"] = patterns.get("stream_count", 0)
        rec["median_jump_spacing"] = round(float(patterns.get("median_jump_spacing", 0.0)), 1)
    return rec


def search_library_maps(
    index: dict[str, Any],
    query: str = "",
    sr_min: float | None = None,
    sr_max: float | None = None,
    bpm_min: float | None = None,
    bpm_max: float | None = None,
    mod: str = "NM",
    limit: int = 50,
) -> list[dict[str, Any]]:
    """Fast metadata search over indexed std maps with invalid SR filtering."""
    osu_dir = Path(index["osu_dir"])
    mod_mask = parse_mods_str(mod)
    mod_label = oa.mods_to_str(mod_mask)
    clock_rate = oa.clock_rate_from_mods(mod_mask)
    q = query.strip().lower()
    patterns_cache: dict[str, Any] = index.get("pattern_cache", {})

    results: list[tuple[float, dict[str, Any]]] = []
    for b in index.get("beatmaps", []):
        if b.gameplay_mode != 0:
            continue
        sr = _valid_sr(oa.lookup_sr(b.std_sr, mod_mask))
        if sr is None:
            continue
        eff_bpm = (b.primary_bpm * clock_rate) if (b.primary_bpm and b.primary_bpm > 0) else None

        if sr_min is not None and sr < sr_min:
            continue
        if sr_max is not None and sr > sr_max:
            continue
        if bpm_min is not None and (eff_bpm is None or eff_bpm < bpm_min):
            continue
        if bpm_max is not None and (eff_bpm is None or eff_bpm > bpm_max):
            continue

        if q:
            hay = f"{b.artist} {b.title} {b.difficulty} {b.creator} {b.song_tags} {b.song_source}".lower()
            if q not in hay:
                continue

        rec = _map_record(
            b,
            osu_dir,
            mod_str=mod_label,
            sr=sr,
            eff_bpm=eff_bpm,
            patterns=patterns_cache.get(b.md5_hash),
        )
        results.append((sr, rec))

    results.sort(key=lambda item: (-item[0], item[1]["title"] or "", item[1]["difficulty"] or ""))
    return [r for _, r in results[: max(1, int(limit))]]


def _score_replay_on_phase(r: dict[str, Any], phase_num: int) -> tuple[bool, list[str]]:
    mods = int(r.get("mods") or 0)
    has_nf = bool(mods & oa.MOD_NF)
    acc = float(r.get("acc") or 0.0)
    nmiss = int(r.get("nmiss") or 0)
    ur_overall = r.get("ur_overall")
    ur_stream = r.get("ur_stream")
    jump_gallop = r.get("jump_gallop_ms")
    stream_gallop = r.get("stream_gallop_ms")
    mash_pct = float(r.get("double_tap_mash_pct") or 0.0)
    reasons: list[str] = []

    if phase_num == 1:
        if has_nf:
            reasons.append("NF enabled")
        if ur_overall is None or ur_overall > 115.0:
            reasons.append(f"UR {ur_overall} > 115")
        if jump_gallop is not None and jump_gallop > 8.0:
            reasons.append(f"jump gallop {jump_gallop}ms > 8ms")
        if acc < 96.5:
            reasons.append(f"acc {acc:.2f}% < 96.5%")
        return (len(reasons) == 0), reasons

    if phase_num == 2:
        if has_nf:
            reasons.append("NF enabled")
        if acc < 96.0:
            reasons.append(f"acc {acc:.2f}% < 96.0%")
        if nmiss > 5:
            reasons.append(f"{nmiss} misses > 5")
        return (len(reasons) == 0), reasons

    if phase_num == 3:
        if has_nf:
            reasons.append("NF enabled")
        if mash_pct > 3.0:
            reasons.append(f"mash {mash_pct:.1f}% > 3.0%")
        if ur_stream is None or ur_stream > 165.0:
            reasons.append(f"stream UR {ur_stream} > 165")
        if stream_gallop is not None and stream_gallop > 10.0:
            reasons.append(f"stream gallop {stream_gallop}ms > 10ms")
        return (len(reasons) == 0), reasons

    # Phase 4 handled separately (improvement or non-NF clean pass)
    if not has_nf and acc >= 94.0 and nmiss <= 8:
        return True, []
    if has_nf:
        reasons.append("NF enabled")
    if acc < 94.0:
        reasons.append(f"acc {acc:.2f}% < 94.0%")
    if nmiss > 8:
        reasons.append(f"{nmiss} misses > 8")
    return False, reasons


def build_training_plan(
    index: dict[str, Any],
    replays: list[dict[str, Any]] | None = None,
) -> dict[str, Any]:
    """Build the 4-phase training plan calibrated to #7,619 and evaluate pass status."""
    osu_dir = Path(index["osu_dir"])
    beatmaps: list[oa.BeatmapEntry] = index.get("beatmaps", [])
    pattern_cache: dict[str, Any] = index.get("pattern_cache", {})
    collection_md5s: set[str] = index.get("collection_md5s", set())
    scores: list[oa.ScoreEntry] = index.get("scores", [])
    high_sr_score_md5s = {
        s.beatmap_md5
        for s in scores
        if s.beatmap_md5 in index.get("beatmaps_by_md5", {})
        and (_valid_sr(oa.lookup_sr(index["beatmaps_by_md5"][s.beatmap_md5].std_sr, s.mods)) or 0.0) >= 8.5
    }

    p1_maps: list[tuple[float, dict[str, Any]]] = []
    p2_maps: list[tuple[float, dict[str, Any]]] = []
    p3_maps: list[tuple[float, dict[str, Any]]] = []
    p4_maps: list[tuple[float, dict[str, Any]]] = []

    for b in beatmaps:
        if b.gameplay_mode != 0:
            continue
        pat = pattern_cache.get(b.md5_hash)
        # Check NM and DT variants
        variants: list[tuple[str, int, float]] = [("NM", 0, 1.0)]
        if oa.MOD_DT in b.std_sr:
            variants.append(("DT", oa.MOD_DT, 1.5))

        for mod_label, mod_mask, rate in variants:
            sr = _valid_sr(oa.lookup_sr(b.std_sr, mod_mask))
            if sr is None:
                continue
            eff_bpm = (b.primary_bpm * rate) if (b.primary_bpm and b.primary_bpm > 0) else None
            if eff_bpm is None:
                continue

            rec = _map_record(b, osu_dir, mod_str=mod_label, sr=sr, eff_bpm=eff_bpm, patterns=pat)
            if 6.0 <= sr <= 7.0 and 180.0 <= eff_bpm <= 235.0:
                p1_maps.append((sr, rec))
            if 7.2 <= sr <= 8.4 and 240.0 <= eff_bpm <= 295.0:
                p2_maps.append((sr, rec))
            if 210.0 <= eff_bpm <= 275.0 and 5.8 <= sr <= 8.3:
                burst_sig = (pat.get("burst_count", 0) + pat.get("stream_count", 0) * 2) if pat else 0
                if pat is None or burst_sig >= 2 or pat.get("quarter_ratio", 0.0) >= 0.08:
                    p3_maps.append((float(burst_sig) + (10.0 if pat else 0.0) + sr * 0.1, rec))
            if (8.5 <= sr <= 10.5) or (
                (b.md5_hash in collection_md5s or b.md5_hash in high_sr_score_md5s)
                and 8.0 <= sr <= 10.5
            ):
                prio = (
                    (100.0 if b.md5_hash in collection_md5s else 0.0)
                    + (50.0 if b.md5_hash in high_sr_score_md5s else 0.0)
                    + sr
                )
                p4_maps.append((prio, rec))

    p1_maps.sort(key=lambda x: -x[0])
    p2_maps.sort(key=lambda x: -x[0])
    p3_maps.sort(key=lambda x: -x[0])
    p4_maps.sort(key=lambda x: -x[0])

    p1_md5s = {m["beatmap_md5"] for _, m in p1_maps}
    p2_md5s = {m["beatmap_md5"] for _, m in p2_maps}
    p3_md5s = {m["beatmap_md5"] for _, m in p3_maps}
    p4_md5s = {m["beatmap_md5"] for _, m in p4_maps}

    analyzed = replays or []

    def _eval_phase(phase_num: int, target_md5s: set[str]) -> dict[str, Any]:
        attempts: list[dict[str, Any]] = []
        passed = False
        best_attempt: dict[str, Any] | None = None

        for r in analyzed:
            sr = _valid_sr(r.get("sr"))
            bpm = r.get("eff_bpm")
            md5 = r.get("beatmap_md5")
            matches = False
            if md5 and md5 in target_md5s:
                matches = True
            elif phase_num == 1 and sr is not None and bpm is not None and 6.0 <= sr <= 7.0 and 180.0 <= bpm <= 235.0:
                matches = True
            elif phase_num == 2 and sr is not None and bpm is not None and 7.2 <= sr <= 8.4 and 240.0 <= bpm <= 295.0:
                matches = True
            elif phase_num == 3 and bpm is not None and 210.0 <= bpm <= 275.0 and r.get("ur_stream") is not None:
                matches = True
            elif phase_num == 4 and sr is not None and 8.5 <= sr <= 10.5:
                matches = True

            if not matches:
                continue

            ok, fail_reasons = _score_replay_on_phase(r, phase_num)
            att = {
                "replay_id": r.get("id"),
                "title": r.get("title"),
                "difficulty": r.get("difficulty"),
                "mods_str": r.get("mods_str"),
                "sr": r.get("sr"),
                "eff_bpm": r.get("eff_bpm"),
                "acc": r.get("acc"),
                "nmiss": r.get("nmiss"),
                "ur_overall": r.get("ur_overall"),
                "ur_stream": r.get("ur_stream"),
                "passed": ok,
                "fail_reasons": fail_reasons,
                "timestamp_ticks": r.get("timestamp_ticks") or 0,
                "beatmap_md5": md5,
            }
            attempts.append(att)
            if ok:
                passed = True
            if best_attempt is None or (ok and not best_attempt["passed"]) or (
                ok == best_attempt["passed"] and (att["acc"] or 0) > (best_attempt["acc"] or 0)
            ):
                best_attempt = att

        # Phase 4 also passes on tracked improvement across plays on the same beatmap/mod
        if phase_num == 4 and not passed and len(attempts) >= 2:
            by_key: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
            for a in sorted(attempts, key=lambda x: x["timestamp_ticks"]):
                by_key[(str(a.get("beatmap_md5") or ""), str(a.get("mods_str") or ""))].append(a)
            for seq in by_key.values():
                if len(seq) >= 2:
                    first_a, last_a = seq[0], seq[-1]
                    if (last_a["acc"] or 0) > (first_a["acc"] or 0) or (last_a["nmiss"] or 999) < (first_a["nmiss"] or 999):
                        passed = True
                        break

        return {"passed": passed, "attempts": attempts, "best_attempt": best_attempt}

    ev1 = _eval_phase(1, p1_md5s)
    ev2 = _eval_phase(2, p2_md5s)
    ev3 = _eval_phase(3, p3_md5s)
    ev4 = _eval_phase(4, p4_md5s)

    phases = [
        {
            "phase": 1,
            "name": "Hand Sync Warmup",
            "target_sr": [6.0, 7.0],
            "target_bpm": [180, 235],
            "pass_criteria": "ur_overall <= 115, jump_gallop_ms <= 8ms, acc >= 96.5%, no NF",
            "passed": ev1["passed"],
            "best_attempt": ev1["best_attempt"],
            "attempt_count": len(ev1["attempts"]),
            "recommended_maps": [m for _, m in p1_maps[:15]],
        },
        {
            "phase": 2,
            "name": "Aim-Tap Lock",
            "target_sr": [7.2, 8.4],
            "target_bpm": [240, 295],
            "pass_criteria": "no NF, acc >= 96.0%, nmiss <= 5",
            "passed": ev2["passed"],
            "best_attempt": ev2["best_attempt"],
            "attempt_count": len(ev2["attempts"]),
            "recommended_maps": [m for _, m in p2_maps[:15]],
        },
        {
            "phase": 3,
            "name": "Clean Burst Ladder",
            "target_sr": None,
            "target_bpm": [210, 275],
            "pass_criteria": "double_tap_mash_pct <= 3.0%, ur_stream <= 165, stream_gallop_ms <= 10ms",
            "passed": ev3["passed"],
            "best_attempt": ev3["best_attempt"],
            "attempt_count": len(ev3["attempts"]),
            "recommended_maps": [m for _, m in p3_maps[:15]],
        },
        {
            "phase": 4,
            "name": "Boss Benchmarks",
            "target_sr": [8.5, 10.5],
            "target_bpm": None,
            "pass_criteria": "tracked improvement on map/mod OR non-NF clean pass (acc >= 94%, nmiss <= 8)",
            "passed": ev4["passed"],
            "best_attempt": ev4["best_attempt"],
            "attempt_count": len(ev4["attempts"]),
            "recommended_maps": [m for _, m in p4_maps[:15]],
        },
    ]
    return {
        "player_rank_ref": 7619,
        "phases": phases,
        "completed_phases": sum(1 for p in phases if p["passed"]),
    }


def aggregate_rolling_drunkdeer(replays: list[dict[str, Any]]) -> dict[str, Any]:
    """Aggregate DrunkDeer metrics across recent session replays."""
    if not replays:
        return _compute_drunkdeer_advice(
            hold_ms_k1_median=None,
            hold_ms_k2_median=None,
            key_overlap_pct=0.0,
            double_tap_mash_pct=0.0,
            switch_bounce_count=0,
            switch_bounce_pct=0.0,
            k1_k2_err_delta_ms=None,
            jump_gallop_ms=None,
            stream_gallop_ms=None,
        )

    recent = replays[:10]
    k1_holds = [float(r["hold_ms_k1_median"]) for r in recent if r.get("hold_ms_k1_median") is not None]
    k2_holds = [float(r["hold_ms_k2_median"]) for r in recent if r.get("hold_ms_k2_median") is not None]
    overlaps = [float(r["key_overlap_pct"]) for r in recent if r.get("key_overlap_pct") is not None]
    mashes = [float(r["double_tap_mash_pct"]) for r in recent if r.get("double_tap_mash_pct") is not None]
    bounces = sum(int(r.get("switch_bounce_count") or 0) for r in recent)
    bounce_pcts = [float(r["switch_bounce_pct"]) for r in recent if r.get("switch_bounce_pct") is not None]
    deltas = [float(r["k1_k2_err_delta_ms"]) for r in recent if r.get("k1_k2_err_delta_ms") is not None]
    j_gallops = [float(r["jump_gallop_ms"]) for r in recent if r.get("jump_gallop_ms") is not None]
    s_gallops = [float(r["stream_gallop_ms"]) for r in recent if r.get("stream_gallop_ms") is not None]

    return _compute_drunkdeer_advice(
        hold_ms_k1_median=_median_opt(k1_holds),
        hold_ms_k2_median=_median_opt(k2_holds),
        key_overlap_pct=_mean_opt(overlaps) or 0.0,
        double_tap_mash_pct=_mean_opt(mashes) or 0.0,
        switch_bounce_count=bounces,
        switch_bounce_pct=_mean_opt(bounce_pcts) or 0.0,
        k1_k2_err_delta_ms=_mean_opt(deltas),
        jump_gallop_ms=_median_opt(j_gallops),
        stream_gallop_ms=_median_opt(s_gallops),
    )


def _fmt_mmss(ms: float | int) -> str:
    sec = max(0, int(float(ms) // 1000))
    return f"{sec // 60}:{sec % 60:02d}"


def _pick_recommended_map(
    training_plan: dict[str, Any] | None,
    preferred_phases: list[int],
) -> dict[str, Any] | None:
    phases = (training_plan or {}).get("phases") or []
    by_phase = {p.get("phase"): p for p in phases if isinstance(p, dict)}
    for ph_num in preferred_phases + [2, 1, 3, 4]:
        ph = by_phase.get(ph_num)
        if ph:
            maps = ph.get("recommended_maps") or []
            if maps:
                return maps[0]
    return None


def _copy_map_cta(
    training_plan: dict[str, Any] | None,
    preferred_phases: list[int],
    fallback_label: str,
) -> tuple[str, dict[str, Any]]:
    m = _pick_recommended_map(training_plan, preferred_phases)
    if not m:
        return fallback_label, {"search_text": "", "title": "", "difficulty": "", "sr": None, "mod": "NM"}
    title = str(m.get("title") or "").strip()
    diff = str(m.get("difficulty") or "").strip()
    search_text = f"{title} {diff}".strip()
    return f"Copy '{title}' for osu!", {
        "search_text": search_text,
        "title": title,
        "difficulty": diff,
        "sr": m.get("sr"),
        "mod": m.get("mod") or "NM",
    }


def compute_next_action(
    latest_replay: dict[str, Any] | None,
    fatigue: dict[str, Any] | None,
    training_plan: dict[str, Any] | None,
    session_replays: list[dict[str, Any]] | None,
) -> dict[str, Any]:
    """Compute a single prioritized 'DO THIS NEXT' coach action card."""
    fat = fatigue or {}
    if fat.get("level") == "REST_NOW":
        total_taps = int(fat.get("total_session_taps") or 0)
        hold_delta = (fat.get("deltas") or {}).get("hold_ms_delta")
        score = int(fat.get("score") or 0)
        if hold_delta is not None and hold_delta > 0:
            reason = (
                f"You've hit {total_taps:,} taps this session and your finger hold time crept up "
                f"+{hold_delta:.0f}ms — rest now so you don't irritate your arm."
            )
        else:
            reason = (
                f"Session fatigue reached {score}/100 across {total_taps:,} taps — "
                "rest now so you don't irritate your arm or lock in sloppy timing."
            )
        return {
            "priority": "rest",
            "badge": "BREAK TIME",
            "tone": "red",
            "headline": "Take a 10-minute hand break",
            "reason": reason,
            "cta_label": "Take 10-Minute Break",
            "cta_type": "rest",
            "cta_payload": {"minutes": 10, "score": score, "total_session_taps": total_taps},
        }

    ordered_recent = sorted(
        list(session_replays or []),
        key=lambda r: int(r.get("timestamp_ticks") or 0),
        reverse=True,
    )

    if latest_replay:
        mods = int(latest_replay.get("mods") or 0)
        nmiss = int(latest_replay.get("nmiss") or 0)
        has_nf = bool(mods & oa.MOD_NF)
        nf_recent = [
            r for r in ordered_recent[:4]
            if bool(int(r.get("mods") or 0) & oa.MOD_NF) and int(r.get("nmiss") or 0) >= 25
        ]
        if (has_nf and nmiss >= 25) or len(nf_recent) >= 3:
            nf_misses = nmiss if (has_nf and nmiss >= 25) else int(nf_recent[0].get("nmiss") or 0)
            cta_label, cta_payload = _copy_map_cta(training_plan, [2], "Copy Next 7.2★–8.2★ Map")
            return {
                "priority": "drop_nf",
                "badge": "TOP PRIORITY",
                "tone": "yellow",
                "headline": "Take NoFail off — run 3 clean maps in the 7.2★–8.2★ zone",
                "reason": (
                    f"You had {nf_misses} misses with NoFail on — NF lets you keep rushing through "
                    "patterns and reinforces corner-cutting instead of clean hits."
                ),
                "cta_label": cta_label,
                "cta_type": "copy_map",
                "cta_payload": cta_payload,
            }

        osu_path = latest_replay.get("osu_path")
        clusters = latest_replay.get("choke_clusters") or []
        qualifying_clusters = [c for c in clusters if int(c.get("miss_count") or 0) >= 5]
        if nmiss <= 40 and osu_path and qualifying_clusters:
            worst = max(qualifying_clusters, key=lambda c: int(c.get("miss_count") or 0))
            s_ms = int(worst["start_ms"])
            e_ms = int(worst["end_ms"])
            c_misses = int(worst["miss_count"])
            s_str = _fmt_mmss(s_ms)
            e_str = _fmt_mmss(e_ms)
            acc = float(latest_replay.get("acc") or 0.0)
            total_display = max(nmiss, int((latest_replay.get("miss_breakdown") or {}).get("total") or 0), c_misses)
            other_misses = max(0, total_display - c_misses)
            return {
                "priority": "slice_choke",
                "badge": "QUICK DRILL",
                "tone": "yellow",
                "headline": f"Drill the {s_str}–{e_str} rough spot ({c_misses} misses) at 88% → 100%",
                "reason": (
                    f"{c_misses} of your {total_display} misses packed into this one section "
                    f"(only {other_misses} across the rest of the map at {acc:.1f}% acc)."
                ),
                "cta_label": f"Practice {s_str}–{e_str} (88%→100%)",
                "cta_type": "slice",
                "cta_payload": {
                    "osu_path": str(osu_path),
                    "start_ms": s_ms,
                    "end_ms": e_ms,
                    "rates": [0.88, 0.94, 1.0],
                },
            }

        mb = latest_replay.get("miss_breakdown") or {}
        misses_list = latest_replay.get("misses") or []
        after_cnt = int(mb.get("AFTER_LEAVING") or 0)
        total_m = int(mb.get("total") or len(misses_list) or nmiss)
        if after_cnt >= 5 and total_m > 0 and (after_cnt / total_m) >= 0.45:
            first_after_idx = next(
                (int(m.get("index", i)) for i, m in enumerate(misses_list) if m.get("miss_class") == "AFTER_LEAVING"),
                0,
            )
            return {
                "priority": "finish_circles",
                "badge": "TOP PRIORITY",
                "tone": "yellow",
                "headline": "Finish entering each circle before turning to the next note",
                "reason": f"{after_cnt} of {total_m} misses were leaving the circle early before your finger tapped.",
                "cta_label": "Watch Worst Miss",
                "cta_type": "watch_miss",
                "cta_payload": {
                    "replay_id": latest_replay.get("id"),
                    "miss_index": first_after_idx,
                },
            }

        ur_stream = latest_replay.get("ur_stream")
        mash_pct = float(latest_replay.get("double_tap_mash_pct") or 0.0)
        if (ur_stream is not None and float(ur_stream) > 165.0) or mash_pct > 3.0:
            if ur_stream is not None and float(ur_stream) > 165.0 and mash_pct > 3.0:
                reason = (
                    f"Stream timing hit {float(ur_stream):.0f} UR with {mash_pct:.1f}% double-tap mashing — "
                    "a slower burst map rebuilds crisp single-finger taps."
                )
            elif ur_stream is not None and float(ur_stream) > 165.0:
                reason = (
                    f"Stream timing drifted to {float(ur_stream):.0f} UR (goal under 165) — "
                    "slowing bursts down ~15 BPM locks your rhythm back in."
                )
            else:
                reason = (
                    f"Double-tap mashing reached {mash_pct:.1f}% (goal under 3.0%) — "
                    "dropping burst speed ~15 BPM stops your fingers from locking up."
                )
            cta_label, cta_payload = _copy_map_cta(training_plan, [3], "Copy Clean Burst Map")
            return {
                "priority": "clean_bursts",
                "badge": "QUICK DRILL",
                "tone": "yellow",
                "headline": "Drop burst speed ~15 BPM for clean, crisp lift-off",
                "reason": reason,
                "cta_label": cta_label,
                "cta_type": "copy_map",
                "cta_payload": cta_payload,
            }

    # Priority 6: push_fc (fallback / locked-in state)
    phases = (training_plan or {}).get("phases") or []
    p2_passed = any(p.get("phase") == 2 and p.get("passed") for p in phases if isinstance(p, dict))
    pref_phases = [4, 2] if p2_passed else [2, 4]
    cta_label, cta_payload = _copy_map_cta(training_plan, pref_phases, "Copy Next Challenge Map")
    if latest_replay:
        acc = float(latest_replay.get("acc") or 0.0)
        nmiss = int(latest_replay.get("nmiss") or 0)
        ur_val = latest_replay.get("ur_overall") or latest_replay.get("ur_jump")
        ur_txt = f" and {float(ur_val):.0f} UR" if ur_val is not None else ""
        reason = (
            f"Clean {acc:.1f}% accuracy with {nmiss} miss{'es' if nmiss != 1 else ''}{ur_txt} — "
            "your timing and cursor control are locked in."
        )
    else:
        reason = "Hands are fresh with no errors flagged — pick a target map and push for a clean run."
    return {
        "priority": "push_fc",
        "badge": "KEEP PUSHING",
        "tone": "green",
        "headline": "Hands are locked in — go for a clean FC or step up +0.3★",
        "reason": reason,
        "cta_label": cta_label,
        "cta_type": "copy_map",
        "cta_payload": cta_payload,
    }
