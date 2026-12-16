"""osu!Collector API access and safe collection.db read/merge helpers."""

from __future__ import annotations

from dataclasses import dataclass
from datetime import date
import json
import os
from pathlib import Path
import re
import struct
import tempfile
from typing import Any, Callable
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen


OSUCOLLECTOR_API = "https://osucollector.com/api/collections"
REQUEST_TIMEOUT_SECONDS = 12
MAX_PAGE_SIZE = 100
_MD5_RE = re.compile(r"^[0-9a-fA-F]{32}$")
_COLLECTION_ID_RE = re.compile(r"^[A-Za-z0-9_-]{1,128}$")


class CollectionRequestError(RuntimeError):
    """A community collection request failed or returned invalid JSON."""

    def __init__(self, message: str, status_code: int = 502) -> None:
        super().__init__(message)
        self.status_code = status_code


class CollectionDbError(ValueError):
    """The local collection database is malformed or could not be safely updated."""


@dataclass(slots=True)
class CollectionRecord:
    name: str
    md5s: list[str]
    raw: bytes


@dataclass(slots=True)
class CollectionDocument:
    version: int
    records: list[CollectionRecord]


def _encode_uleb128(value: int) -> bytes:
    if value < 0:
        raise ValueError("ULEB128 values must be non-negative")
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            return bytes(out)


class _CollectionReader:
    def __init__(self, data: bytes) -> None:
        self.data = data
        self.pos = 0

    def remaining(self) -> int:
        return len(self.data) - self.pos

    def read(self, size: int) -> bytes:
        if size < 0 or self.pos + size > len(self.data):
            raise CollectionDbError(
                f"Truncated collection.db at byte {self.pos} (needed {size} bytes)"
            )
        result = self.data[self.pos : self.pos + size]
        self.pos += size
        return result

    def read_i32(self) -> int:
        return struct.unpack("<i", self.read(4))[0]

    def read_uleb128(self) -> int:
        value = 0
        shift = 0
        for _ in range(10):
            byte = self.read(1)[0]
            value |= (byte & 0x7F) << shift
            if not byte & 0x80:
                if value > 0x7FFFFFFF:
                    raise CollectionDbError("collection.db string length is too large")
                return value
            shift += 7
        raise CollectionDbError("Invalid ULEB128 value in collection.db")

    def read_osu_string(self) -> str:
        marker = self.read(1)[0]
        if marker == 0:
            return ""
        if marker != 0x0B:
            raise CollectionDbError(f"Invalid osu! string marker 0x{marker:02x}")
        try:
            return self.read(self.read_uleb128()).decode("utf-8", errors="strict")
        except UnicodeDecodeError as exc:
            raise CollectionDbError("Invalid UTF-8 string in collection.db") from exc


def parse_collection_bytes(data: bytes) -> CollectionDocument:
    """Parse the known collection.db structure and fail closed on malformed bytes."""
    reader = _CollectionReader(data)
    version = reader.read_i32()
    if version <= 0:
        raise CollectionDbError("Invalid version in collection.db")
    count = reader.read_i32()
    if count < 0 or count > reader.remaining() // 5:
        raise CollectionDbError("Invalid collection count in collection.db")

    records: list[CollectionRecord] = []
    for _ in range(count):
        start = reader.pos
        name = reader.read_osu_string()
        md5_count = reader.read_i32()
        if md5_count < 0 or md5_count > reader.remaining():
            raise CollectionDbError(f"Invalid beatmap count for collection {name!r}")
        md5s = [reader.read_osu_string().lower() for _ in range(md5_count)]
        records.append(CollectionRecord(name=name, md5s=md5s, raw=data[start : reader.pos]))

    if reader.remaining() != 0:
        raise CollectionDbError("Unexpected trailing bytes in collection.db")
    return CollectionDocument(version=version, records=records)


def _encode_osu_string(value: str) -> bytes:
    if not value:
        return b"\x00"
    encoded = value.encode("utf-8")
    return b"\x0b" + _encode_uleb128(len(encoded)) + encoded


def _encode_record(name: str, md5s: list[str]) -> bytes:
    if len(md5s) > 0x7FFFFFFF:
        raise CollectionDbError("Collection is too large to write")
    return _encode_osu_string(name) + struct.pack("<i", len(md5s)) + b"".join(
        _encode_osu_string(md5) for md5 in md5s
    )


def _encode_document(document: CollectionDocument, changed_index: int | None) -> bytes:
    if len(document.records) > 0x7FFFFFFF:
        raise CollectionDbError("Too many collections to write")
    output = bytearray(struct.pack("<ii", document.version, len(document.records)))
    for index, record in enumerate(document.records):
        if index == changed_index or not record.raw:
            output += _encode_record(record.name, record.md5s)
        else:
            output += record.raw
    return bytes(output)


def _file_signature(path: Path) -> tuple[int, int, int] | None:
    try:
        stat = path.stat()
    except FileNotFoundError:
        return None
    return (stat.st_size, stat.st_mtime_ns, getattr(stat, "st_ino", 0))


def _atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary_name = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=path.parent)
    temporary = Path(temporary_name)
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temporary, path)
    finally:
        try:
            temporary.unlink()
        except FileNotFoundError:
            pass


def _backup_existing(path: Path, data: bytes) -> Path:
    backup = path.with_name(path.name + ".bak")
    _atomic_write(backup, data)
    return backup


def _valid_checksum(value: Any) -> str:
    if not isinstance(value, str) or not _MD5_RE.fullmatch(value.strip()):
        raise ValueError("Community collection contains an invalid beatmap checksum")
    return value.strip().lower()


def extract_collection_checksums(detail: dict[str, Any]) -> list[str]:
    checksums: list[str] = []
    for beatmapset in detail.get("beatmapsets") or []:
        if not isinstance(beatmapset, dict):
            continue
        for beatmap in beatmapset.get("beatmaps") or []:
            if isinstance(beatmap, dict) and beatmap.get("checksum"):
                checksums.append(_valid_checksum(beatmap["checksum"]))
    for checksum in detail.get("unknownChecksums") or []:
        checksums.append(_valid_checksum(checksum))
    # Keep source ordering stable; deduplication is case-insensitive.
    return list(dict.fromkeys(checksums))


def merge_collection_db(
    path: str | Path,
    collection_name: str,
    checksums: list[str],
    *,
    owned_md5s: set[str] | None = None,
    target_index: int | None = None,
    expected_target_name: str | None = None,
    missing_version: int | None = None,
) -> dict[str, Any]:
    """Merge checksums into one collection and atomically replace collection.db.

    Callers must serialize this function with their service-level collection lock.
    Untouched records are copied byte-for-byte from the source database.
    """
    collection_path = Path(path)
    try:
        initial_signature = _file_signature(collection_path)
        if initial_signature is None:
            version = missing_version or int(date.today().strftime("%Y%m%d"))
            document = CollectionDocument(version=version, records=[])
            original = None
        else:
            original = collection_path.read_bytes()
            if _file_signature(collection_path) != initial_signature:
                raise CollectionDbError("collection.db changed while it was being read; retry the import")
            document = parse_collection_bytes(original)
    except OSError as exc:
        raise CollectionDbError(f"Could not read collection.db: {exc}") from exc

    if not collection_name or not collection_name.strip():
        raise ValueError("Community collection has no name")
    incoming = list(dict.fromkeys(_valid_checksum(value) for value in checksums))
    if not incoming:
        raise ValueError("Community collection has no valid beatmap checksums")

    if target_index is not None:
        if isinstance(target_index, bool) or not isinstance(target_index, int):
            raise ValueError("Selected collection index must be an integer")
        if target_index < 0 or target_index >= len(document.records):
            raise ValueError("Selected local collection no longer exists; refresh the collection list")
        if expected_target_name is not None and document.records[target_index].name != expected_target_name:
            raise ValueError("Local collections changed; refresh the collection list and choose again")
        destination_index = target_index
    else:
        normalized_name = collection_name.strip().casefold()
        destination_index = next(
            (i for i, record in enumerate(document.records) if record.name.casefold() == normalized_name),
            None,
        )

    if destination_index is None:
        destination_index = len(document.records)
        destination = CollectionRecord(name=collection_name.strip(), md5s=[], raw=b"")
        document.records.append(destination)
    else:
        destination = document.records[destination_index]

    existing = {md5.lower() for md5 in destination.md5s}
    added = [md5 for md5 in incoming if md5 not in existing]
    skipped_duplicates = len(incoming) - len(added)
    destination.md5s = [*destination.md5s, *added]
    destination.raw = b""
    owned = {str(md5).lower() for md5 in (owned_md5s or set())}
    owned_count = sum(1 for md5 in incoming if md5 in owned)

    if not added and original is not None:
        return {
            "collection_name": destination.name,
            "collection_index": destination_index,
            "added": 0,
            "skipped_duplicates": skipped_duplicates,
            "owned_locally": owned_count,
            "changed": False,
            "backup_path": None,
            "collections": document.records,
        }

    output = _encode_document(document, destination_index)
    # Ensure generated bytes are parseable before creating a backup or replacing anything.
    parsed_output = parse_collection_bytes(output)

    try:
        current_signature = _file_signature(collection_path)
        if current_signature != initial_signature:
            raise CollectionDbError("collection.db changed during import; no changes were written")
        backup_path = _backup_existing(collection_path, original) if original is not None else None
        # Detect an external writer that changed the file while the backup was being made.
        if _file_signature(collection_path) != initial_signature:
            raise CollectionDbError("collection.db changed during import; no changes were written")
        _atomic_write(collection_path, output)
    except OSError as exc:
        raise CollectionDbError(f"Could not safely write collection.db: {exc}") from exc

    return {
        "collection_name": parsed_output.records[destination_index].name,
        "collection_index": destination_index,
        "added": len(added),
        "skipped_duplicates": skipped_duplicates,
        "owned_locally": owned_count,
        "changed": True,
        "backup_path": str(backup_path) if backup_path else None,
        "collections": parsed_output.records,
    }


class OsuCollectorClient:
    """Small allowlisted client for the public osu!Collector collections API."""

    def __init__(
        self,
        timeout: float = REQUEST_TIMEOUT_SECONDS,
        opener: Callable[..., Any] | None = None,
    ) -> None:
        self.timeout = timeout
        self._opener = opener or urlopen

    def _get_json(self, url: str) -> dict[str, Any]:
        request = Request(url, headers={"Accept": "application/json", "User-Agent": "osu-live-coach/1.0"})
        try:
            with self._opener(request, timeout=self.timeout) as response:
                payload = json.loads(response.read().decode("utf-8"))
        except HTTPError as exc:
            raise CollectionRequestError(
                f"osu!Collector returned HTTP {exc.code}", 502
            ) from exc
        except (URLError, TimeoutError, OSError) as exc:
            raise CollectionRequestError("Could not reach osu!Collector; please try again", 504) from exc
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise CollectionRequestError("osu!Collector returned an invalid response", 502) from exc
        if not isinstance(payload, dict):
            raise CollectionRequestError("osu!Collector returned an invalid response", 502)
        return payload

    @staticmethod
    def _page_params(per_page: int, cursor: str | None) -> dict[str, str]:
        per_page = max(1, min(MAX_PAGE_SIZE, int(per_page)))
        params = {"perPage": str(per_page)}
        if cursor:
            params["cursor"] = str(cursor)[:512]
        return params

    def list_collections(
        self,
        kind: str,
        *,
        query: str = "",
        cursor: str | None = None,
        per_page: int = 20,
    ) -> dict[str, Any]:
        if kind not in {"popular", "recent", "search"}:
            raise ValueError("Unsupported collection list type")
        params = self._page_params(per_page, cursor)
        if kind == "search":
            query = query.strip()
            if not query:
                raise ValueError("Enter a search term")
            params["search"] = query[:200]
            endpoint = "search"
        else:
            endpoint = "popularv2" if kind == "popular" else "recent"
        return self._get_json(f"{OSUCOLLECTOR_API}/{endpoint}?{urlencode(params)}")

    def get_collection(self, collection_id: str) -> dict[str, Any]:
        self._validate_id(collection_id)
        return self._get_json(f"{OSUCOLLECTOR_API}/{quote(collection_id, safe='')}")

    def get_beatmaps(
        self, collection_id: str, *, cursor: str | None = None, per_page: int = 20
    ) -> dict[str, Any]:
        self._validate_id(collection_id)
        params = self._page_params(per_page, cursor)
        return self._get_json(
            f"{OSUCOLLECTOR_API}/{quote(collection_id, safe='')}/beatmapsv2?{urlencode(params)}"
        )

    @staticmethod
    def _validate_id(collection_id: str) -> None:
        if not isinstance(collection_id, str) or not _COLLECTION_ID_RE.fullmatch(collection_id):
            raise ValueError("Invalid community collection ID")
