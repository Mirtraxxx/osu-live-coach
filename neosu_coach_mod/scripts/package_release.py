#!/usr/bin/env python3
"""Build the portable GitHub Release assets used by the neomod auto-updater."""

from __future__ import annotations

import argparse
import hashlib
import math
import re
import shutil
import tempfile
import zipfile
from pathlib import Path


PORTABLE_UNDERRIDE = """# Portable release defaults. User-specific settings belong in osu!.cfg.
auto_update 1
mp_server desgracadaoosu.games
coach_panel_enable 1
coach_sync_replays_to_osu_folder 1
"""
U64_MAX = (1 << 64) - 1
OS_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9-]*$")
PACKAGE_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*$")
ZIP_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*\.zip$")


def default_zip_asset_name(os_name: str) -> str:
    """Return the release asset name; win-x64 keeps the established win64 name."""
    if os_name == "win-x64":
        return "DesgracadaoOsu-win64.zip"
    return f"DesgracadaoOsu-{os_name}.zip"


def package_release(
    dist: Path,
    output_dir: Path,
    version: str,
    build_timestamp: str,
    package_name: str = "neomod",
    os_name: str = "win-x64",
    zip_asset_name: str | None = None,
    include_pdb: bool = False,
) -> tuple[Path, Path, str]:
    """Create a package-rooted zip and matching four-line updater metadata."""
    dist = Path(dist).resolve()
    output_dir = Path(output_dir).resolve()

    if not dist.is_dir():
        raise ValueError(f"dist folder does not exist: {dist}")
    try:
        output_dir.relative_to(dist)
    except ValueError:
        pass
    else:
        raise ValueError("output_dir must be outside dist so release assets are not packaged")
    if not PACKAGE_NAME_RE.fullmatch(package_name) or package_name in {".", ".."}:
        raise ValueError(f"invalid package name: {package_name!r}")
    if not OS_NAME_RE.fullmatch(os_name):
        raise ValueError(f"invalid OS_NAME: {os_name!r}")
    try:
        parsed_version = float(version)
    except ValueError as exc:
        raise ValueError("version must parse as a C++ float") from exc
    if not math.isfinite(parsed_version) or parsed_version <= 0:
        raise ValueError("version must be a finite positive number")
    if not build_timestamp.isascii() or not build_timestamp.isdecimal():
        raise ValueError("build_timestamp must be an unsigned decimal integer")
    if int(build_timestamp) > U64_MAX:
        raise ValueError("build_timestamp does not fit in uint64")

    zip_asset_name = zip_asset_name or default_zip_asset_name(os_name)
    if not ZIP_NAME_RE.fullmatch(zip_asset_name):
        raise ValueError(f"invalid zip asset name: {zip_asset_name!r}")

    output_dir.mkdir(parents=True, exist_ok=True)
    zip_path = output_dir / zip_asset_name
    version_path = output_dir / f"latest-version-{os_name}.txt"

    with tempfile.TemporaryDirectory(prefix="osu-live-coach-release-") as temp_dir:
        package_root = Path(temp_dir) / package_name
        ignore_fn = None if include_pdb else shutil.ignore_patterns("*.pdb")
        shutil.copytree(dist, package_root, ignore=ignore_fn)
        underride = package_root / "cfg" / "underride.cfg"
        underride.parent.mkdir(parents=True, exist_ok=True)
        underride.write_text(PORTABLE_UNDERRIDE, encoding="utf-8", newline="\n")

        with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as archive:
            for file_path in sorted(package_root.rglob("*")):
                if file_path.is_file():
                    archive.write(file_path, file_path.relative_to(package_root.parent).as_posix())

    digest = hashlib.sha256(zip_path.read_bytes()).hexdigest()
    # The updater reads version, timestamp, zip hash, then an intentionally empty manifest hash.
    version_path.write_text(
        f"{version}\n{build_timestamp}\n{digest}\n\n", encoding="ascii", newline="\n"
    )
    return zip_path, version_path, digest


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dist", type=Path, required=True, help="built install tree to package")
    parser.add_argument("--output-dir", type=Path, required=True, help="directory for Release assets")
    parser.add_argument("--version", required=True, help="version embedded in the build")
    parser.add_argument("--build-timestamp", required=True, help="timestamp embedded in the build")
    parser.add_argument("--package-name", default="neomod", help="PACKAGE_NAME archive prefix")
    parser.add_argument("--os-name", default="win-x64", help="OS_NAME used by the updater")
    parser.add_argument("--zip-asset-name", help="override the default zip Release asset name")
    parser.add_argument("--include-pdb", action="store_true", help="include large .pdb symbol files in the zip")
    args = parser.parse_args()

    zip_path, version_path, digest = package_release(
        args.dist,
        args.output_dir,
        args.version,
        args.build_timestamp,
        args.package_name,
        args.os_name,
        args.zip_asset_name,
        include_pdb=args.include_pdb,
    )
    print(f"Created {zip_path}")
    print(f"Created {version_path}")
    print(f"SHA-256 {digest}")


if __name__ == "__main__":
    main()
