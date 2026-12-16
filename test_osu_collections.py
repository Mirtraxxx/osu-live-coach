from __future__ import annotations

from datetime import date
import io
import json
from pathlib import Path
import struct
import tempfile
import threading
import unittest
from urllib.error import HTTPError, URLError
from urllib.parse import parse_qs, urlparse
import urllib.request
from unittest.mock import patch

import coach_server as cs
import osu_collections as oc


def _uleb(value: int, *, noncanonical: bool = False) -> bytes:
    if noncanonical and value < 128:
        return bytes((value | 0x80, 0))
    result = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            result.append(byte | 0x80)
        else:
            result.append(byte)
            return bytes(result)


def _osu_string(value: str, *, noncanonical: bool = False) -> bytes:
    if value == "":
        return b"\0"
    encoded = value.encode("utf-8")
    return b"\x0b" + _uleb(len(encoded), noncanonical=noncanonical) + encoded


def _record(name: str, md5s: list[str], *, noncanonical_name: bool = False) -> bytes:
    return _osu_string(name, noncanonical=noncanonical_name) + struct.pack("<i", len(md5s)) + b"".join(
        _osu_string(md5) for md5 in md5s
    )


def _database(records: list[bytes], version: int = 20261216) -> bytes:
    return struct.pack("<ii", version, len(records)) + b"".join(records)


class TestCollectionDb(unittest.TestCase):
    def test_merge_preserves_untouched_record_bytes_and_writes_backup(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "collection.db"
            untouched = _record("Keep", ["A" * 32], noncanonical_name=True)
            unicode_record = _record("音楽", ["E" * 32])
            path.write_bytes(_database([untouched, unicode_record, _record("Target", ["b" * 32])]))
            original = path.read_bytes()

            result = oc.merge_collection_db(
                path,
                "target",
                ["C" * 32, "c" * 32, "b" * 32],
                owned_md5s={"C" * 32},
            )

            parsed = oc.parse_collection_bytes(path.read_bytes())
            self.assertEqual(parsed.records[0].name, "Keep")
            self.assertEqual(parsed.records[1].name, "音楽")
            self.assertEqual(parsed.records[2].md5s, ["b" * 32, "c" * 32])
            self.assertTrue(path.read_bytes().endswith(_record("Target", ["b" * 32, "c" * 32])))
            self.assertIn(untouched, path.read_bytes())
            self.assertIn(unicode_record, path.read_bytes())
            self.assertEqual(Path(str(path) + ".bak").read_bytes(), original)
            self.assertEqual(result["added"], 1)
            self.assertEqual(result["skipped_duplicates"], 1)
            self.assertEqual(result["owned_locally"], 1)
            self.assertTrue(result["changed"])
            second_original = path.read_bytes()
            oc.merge_collection_db(path, "Another", ["d" * 32])
            self.assertEqual(Path(str(path) + ".bak").read_bytes(), second_original)

    def test_target_index_merges_without_renaming_and_normalizes_md5(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "collection.db"
            path.write_bytes(_database([_record("First", []), _record("Second", ["A" * 32])]))
            result = oc.merge_collection_db(path, "Community", ["a" * 32, "b" * 32], target_index=1)
            parsed = oc.parse_collection_bytes(path.read_bytes())
            self.assertEqual(parsed.records[0].name, "First")
            self.assertEqual(parsed.records[1].name, "Second")
            self.assertEqual(parsed.records[1].md5s, ["a" * 32, "b" * 32])
            self.assertEqual(result["added"], 1)
            self.assertEqual(result["skipped_duplicates"], 1)

    def test_missing_database_creates_valid_current_date_database(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "collection.db"
            result = oc.merge_collection_db(path, "New collection", ["1" * 32])
            parsed = oc.parse_collection_bytes(path.read_bytes())
            self.assertEqual(parsed.version, int(date.today().strftime("%Y%m%d")))
            self.assertEqual(parsed.records[0].md5s, ["1" * 32])
            self.assertIsNone(result["backup_path"])
            self.assertFalse(Path(str(path) + ".bak").exists())

    def test_corrupt_existing_database_is_rejected_without_modification(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "collection.db"
            corrupted = struct.pack("<ii", 20261216, 1) + b"\x0b\x05x"
            path.write_bytes(corrupted)
            with self.assertRaises(oc.CollectionDbError):
                oc.merge_collection_db(path, "New", ["1" * 32])
            self.assertEqual(path.read_bytes(), corrupted)
            self.assertFalse(Path(str(path) + ".bak").exists())

    def test_parse_rejects_negative_counts_and_trailing_data(self) -> None:
        with self.assertRaises(oc.CollectionDbError):
            oc.parse_collection_bytes(struct.pack("<ii", 20261216, -1))
        with self.assertRaises(oc.CollectionDbError):
            oc.parse_collection_bytes(struct.pack("<ii", 20261216, 0) + b"extra")

    def test_duplicate_only_merge_does_not_rewrite_database(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "collection.db"
            original = _database([_record("Same", ["a" * 32])])
            path.write_bytes(original)
            result = oc.merge_collection_db(path, "same", ["A" * 32])
            self.assertEqual(path.read_bytes(), original)
            self.assertEqual(result["added"], 0)
            self.assertEqual(result["skipped_duplicates"], 1)
            self.assertFalse(result["changed"])

    def test_stale_selected_collection_is_rejected_before_write(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "collection.db"
            original = _database([_record("Renamed", [])])
            path.write_bytes(original)
            with self.assertRaisesRegex(ValueError, "collections changed"):
                oc.merge_collection_db(
                    path,
                    "Community",
                    ["1" * 32],
                    target_index=0,
                    expected_target_name="Old name",
                )
            self.assertEqual(path.read_bytes(), original)
            self.assertFalse(Path(str(path) + ".bak").exists())


class TestOsuCollectorClient(unittest.TestCase):
    def test_list_search_detail_and_preview_use_fixed_api_paths(self) -> None:
        seen: list[tuple[str, float]] = []

        def opener(request, timeout):
            seen.append((request.full_url, timeout))
            return io.BytesIO(b'{"collections": [], "hasMore": false}')

        client = oc.OsuCollectorClient(timeout=3, opener=opener)
        client.list_collections("popular", cursor="next token", per_page=500)
        client.list_collections("search", query="artist & song", per_page=10)
        client.get_collection("12345")
        client.get_beatmaps("12345", cursor="bm next")

        popular = urlparse(seen[0][0])
        self.assertEqual(popular.netloc, "osucollector.com")
        self.assertEqual(popular.path, "/api/collections/popularv2")
        self.assertEqual(parse_qs(popular.query), {"perPage": ["100"], "cursor": ["next token"]})
        self.assertEqual(parse_qs(urlparse(seen[1][0]).query)["search"], ["artist & song"])
        self.assertTrue(seen[2][0].endswith("/api/collections/12345"))
        self.assertTrue(seen[3][0].endswith("/12345/beatmapsv2?perPage=20&cursor=bm+next"))
        self.assertTrue(all(timeout == 3 for _, timeout in seen))

    def test_rejects_invalid_ids_and_empty_search(self) -> None:
        client = oc.OsuCollectorClient(opener=lambda *_args, **_kwargs: None)
        with self.assertRaises(ValueError):
            client.get_collection("../somewhere")
        with self.assertRaises(ValueError):
            client.list_collections("search", query=" ")

    def test_http_errors_are_normalized(self) -> None:
        def opener(*_args, **_kwargs):
            raise HTTPError("https://osucollector.com", 429, "rate limited", {}, None)

        client = oc.OsuCollectorClient(opener=opener)
        with self.assertRaises(oc.CollectionRequestError) as raised:
            client.list_collections("recent")
        self.assertEqual(raised.exception.status_code, 502)
        self.assertIn("429", str(raised.exception))

    def test_timeout_errors_are_reported_as_gateway_timeout(self) -> None:
        def opener(*_args, **_kwargs):
            raise URLError(TimeoutError("timed out"))

        client = oc.OsuCollectorClient(opener=opener)
        with self.assertRaises(oc.CollectionRequestError) as raised:
            client.list_collections("recent")
        self.assertEqual(raised.exception.status_code, 504)

    def test_extract_checksums_deduplicates_case_insensitively(self) -> None:
        result = oc.extract_collection_checksums(
            {
                "beatmapsets": [
                    {"beatmaps": [{"checksum": "A" * 32}, {"checksum": "a" * 32}]}
                ],
                "unknownChecksums": ["B" * 32],
            }
        )
        self.assertEqual(result, ["a" * 32, "b" * 32])
        with self.assertRaises(ValueError):
            oc.extract_collection_checksums({"unknownChecksums": ["not-an-md5"]})


class TestCollectionServiceAndRoutes(unittest.TestCase):
    def test_import_refreshes_service_collection_cache(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osu_dir = Path(tmp) / "osu"
            osu_dir.mkdir()
            (osu_dir / "collection.db").write_bytes(_database([_record("Keep", ["A" * 32])]))
            service = cs.CoachService(osu_dir=osu_dir, watch=False, cache_path=Path(tmp) / "cache.json")
            service.index["all_beatmaps_by_md5"] = {"B" * 32: object()}

            class FakeCollector:
                def get_collection(self, _collection_id):
                    return {
                        "id": "42",
                        "name": "New",
                        "beatmapsets": [{"beatmaps": [{"checksum": "b" * 32}, {"checksum": "C" * 32}]}],
                        "unknownChecksums": [],
                    }

            with patch.object(cs.oc, "OsuCollectorClient", return_value=FakeCollector()):
                result = service.import_community_collection("42")

            self.assertEqual(result["added"], 2)
            self.assertEqual(result["owned_locally"], 1)
            self.assertIn("c" * 32, service.index["collection_md5s"])
            self.assertEqual([c.name for c in service.index["collections"]], ["Keep", "New"])
            self.assertEqual(oc.parse_collection_bytes((osu_dir / "collection.db").read_bytes()).records[1].md5s, ["b" * 32, "c" * 32])

    def test_http_routes_use_mocked_collector_and_create_local_database(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osu_dir = Path(tmp) / "osu"
            osu_dir.mkdir()
            service = cs.CoachService(
                osu_dir=osu_dir,
                watch=False,
                cache_path=Path(tmp) / "cache.json",
                manifest_path=Path(tmp) / "manifest.json",
            )
            server = cs.CoachHTTPServer(service, host="127.0.0.1", port=0)
            server.start(initialize=False)
            base = f"http://127.0.0.1:{server.port}"

            class FakeCollector:
                def list_collections(self, kind, **_kwargs):
                    return {"kind": kind, "collections": [{"id": "42", "name": "New"}], "hasMore": False}

                def get_collection(self, _collection_id):
                    return {
                        "id": "42",
                        "name": "New",
                        "beatmapCount": 1,
                        "uploader": {"username": "Tester"},
                        "beatmapsets": [{"beatmaps": [{"checksum": "D" * 32}]}],
                        "unknownChecksums": [],
                    }

                def get_beatmaps(self, _collection_id, **_kwargs):
                    return {"beatmaps": [{"id": 1}], "hasMore": False}

            def request_json(url: str, method: str = "GET", body: dict | None = None):
                data = json.dumps(body).encode("utf-8") if body is not None else None
                request = urllib.request.Request(url, data=data, headers={"Content-Type": "application/json"}, method=method)
                try:
                    with urllib.request.urlopen(request, timeout=5) as response:
                        return response.status, json.loads(response.read().decode("utf-8"))
                except HTTPError as exc:
                    return exc.code, json.loads(exc.read().decode("utf-8"))

            try:
                with patch.object(cs.oc, "OsuCollectorClient", return_value=FakeCollector()):
                    status, popular = request_json(f"{base}/api/collections/popular")
                    self.assertEqual(status, 200)
                    self.assertEqual(popular["kind"], "popular")

                    status, detail = request_json(f"{base}/api/collections/42")
                    self.assertEqual(status, 200)
                    self.assertEqual(detail["name"], "New")

                    status, preview = request_json(f"{base}/api/collections/42/beatmaps?per_page=20")
                    self.assertEqual(status, 200)
                    self.assertEqual(preview["beatmaps"][0]["id"], 1)

                    status, imported = request_json(
                        f"{base}/api/collections/import", method="POST", body={"collection_id": 42}
                    )
                    self.assertEqual(status, 200)
                    self.assertEqual(imported["added"], 1)

                    status, local = request_json(f"{base}/api/collections/local")
                    self.assertEqual(status, 200)
                    self.assertTrue(local["exists"])
                    self.assertEqual(local["collections"][0]["name"], "New")
            finally:
                server.stop()

    def test_concurrent_imports_do_not_lose_collection_updates(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            osu_dir = Path(tmp) / "osu"
            osu_dir.mkdir()
            (osu_dir / "collection.db").write_bytes(_database([]))
            service = cs.CoachService(osu_dir=osu_dir, watch=False, cache_path=Path(tmp) / "cache.json")
            both_fetched = threading.Barrier(2)

            class FakeCollector:
                def get_collection(self, collection_id):
                    both_fetched.wait(timeout=3)
                    checksum = "1" * 32 if collection_id == "first" else "2" * 32
                    return {
                        "id": collection_id,
                        "name": "Shared",
                        "beatmapsets": [{"beatmaps": [{"checksum": checksum}]}],
                        "unknownChecksums": [],
                    }

            results: list[dict] = []
            failures: list[Exception] = []

            def import_one(collection_id):
                try:
                    results.append(service.import_community_collection(collection_id))
                except Exception as exc:  # surfaced in assertion below
                    failures.append(exc)

            with patch.object(cs.oc, "OsuCollectorClient", return_value=FakeCollector()):
                threads = [threading.Thread(target=import_one, args=(value,)) for value in ("first", "second")]
                for thread in threads:
                    thread.start()
                for thread in threads:
                    thread.join(timeout=5)

            self.assertEqual(failures, [])
            self.assertEqual(len(results), 2)
            parsed = oc.parse_collection_bytes((osu_dir / "collection.db").read_bytes())
            self.assertEqual(len(parsed.records), 1)
            self.assertEqual(set(parsed.records[0].md5s), {"1" * 32, "2" * 32})


if __name__ == "__main__":
    unittest.main()
