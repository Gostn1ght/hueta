"""Non-destructive two-pass legacy v6 -> v7 WorldEntityId (.scop) save migrator & verifier.

Usage:
    python scripts/migrate-world-save-wid.py <input.scop> <output_v7.scop> [--start-id 2] [--report report.json]

Rules enforced:
- Refuses to overwrite the input file; verifies original SHA-256 is unchanged.
- Pass 1: parses every object in OBJECT_CHUNK_DATA and builds the complete old_u16 -> WorldEntityId (u64) map.
- Pass 2: rewrites inter-object references (ID_Parent, ID_Phantom) into WORLD_ID_CHUNK_DATA (0x000A),
  sets WID_FLAG_DEFER_SUBCLASS_MIGRATE so the engine hydrates subclass & registry links on first load
  while preserving all pre-assigned 64-bit IDs (including > 2^32).
- Serializes all 64-bit WorldEntityId values in JSON strictly as decimal strings (never JSON numbers).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

import lzokay

ALIFE_VERSION_LEGACY = 0x0006
ALIFE_VERSION_V7 = 0x0007
ALIFE_CHUNK_DATA = 0x0000
OBJECT_CHUNK_DATA = 0x0002
WORLD_ID_CHUNK_DATA = 0x000A
WORLD_ID_CHUNK_VERSION = 1
WID_FLAG_DEFER_SUBCLASS_MIGRATE = 1 << 15
STORY_ACTOR_WORLD_ID = 1
INVALID_NET_ID = 0xFFFF
M_SPAWN = 1


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def iter_chunks(buf: bytes):
    pos = 0
    end = len(buf)
    while pos + 8 <= end:
        cid, csize = struct.unpack_from("<II", buf, pos)
        pos += 8
        if pos + csize > end:
            raise ValueError(f"Truncated chunk 0x{cid:x}: need {csize}, have {end - pos}")
        yield cid, buf[pos : pos + csize]
        pos += csize
    if pos != end:
        raise ValueError(f"Trailing {end - pos} bytes after chunks")


def pack_chunk(cid: int, payload: bytes) -> bytes:
    return struct.pack("<II", cid, len(payload)) + payload


def read_cstring(buf: bytes, pos: int) -> tuple[str, int]:
    nul = buf.index(b"\x00", pos)
    return buf[pos:nul].decode("latin1"), nul + 1


def parse_object_chunk(payload: bytes) -> list[dict]:
    count = struct.unpack_from("<I", payload, 0)[0]
    pos = 4
    objects = []
    for idx in range(count):
        spawn_len = struct.unpack_from("<H", payload, pos)[0]
        pos += 2
        spawn_pkt = payload[pos : pos + spawn_len]
        pos += spawn_len

        upd_len = struct.unpack_from("<H", payload, pos)[0]
        pos += 2
        pos += upd_len

        pkt_type = struct.unpack_from("<H", spawn_pkt, 0)[0]
        if pkt_type != M_SPAWN:
            raise ValueError(f"Object {idx}: expected M_SPAWN (1), got {pkt_type}")
        sp = 2
        s_name, sp = read_cstring(spawn_pkt, sp)
        s_name_replace, sp = read_cstring(spawn_pkt, sp)
        # u8(0), u8 s_RP, vec3 o_Position (12B), vec3 o_Angle (12B), u16 RespawnTime
        sp += 1 + 1 + 12 + 12 + 2
        obj_id, parent_id, phantom_id, flags = struct.unpack_from("<HHHH", spawn_pkt, sp)
        objects.append(
            {
                "index": idx,
                "section": s_name,
                "name": s_name_replace,
                "old_id": obj_id,
                "old_parent": parent_id,
                "old_phantom": phantom_id,
                "flags": flags,
            }
        )
    if pos != len(payload):
        raise ValueError(f"OBJECT_CHUNK_DATA had {len(payload) - pos} unparsed trailing bytes")
    return objects


def migrate_scop(input_path: Path, output_path: Path, start_id: int = 2) -> dict:
    in_resolved = input_path.resolve()
    out_resolved = output_path.resolve()
    if in_resolved == out_resolved:
        raise ValueError("Refusing to overwrite original save: output path must differ from input path")
    if start_id < 2:
        raise ValueError("start_id must be >= 2 (1 is reserved for story actor)")

    orig_sha = sha256_file(in_resolved)
    raw = in_resolved.read_bytes()
    if len(raw) < 12:
        raise ValueError("Save file too small (< 12 bytes)")
    magic, version, uncompressed_len = struct.unpack_from("<III", raw, 0)
    if magic != 0xFFFFFFFF:
        raise ValueError(f"Invalid .scop magic: 0x{magic:08x}")
    if version != ALIFE_VERSION_LEGACY:
        raise ValueError(f"Expected legacy ALIFE_VERSION={ALIFE_VERSION_LEGACY}, got {version}")

    decompressed = lzokay.decompress(raw[12:], uncompressed_len)
    if len(decompressed) != uncompressed_len:
        raise ValueError(f"Decompressed size {len(decompressed)} != header {uncompressed_len}")

    chunks = list(iter_chunks(decompressed))
    obj_chunks = [p for cid, p in chunks if cid == OBJECT_CHUNK_DATA]
    if len(obj_chunks) != 1:
        raise ValueError(f"Expected 1 OBJECT_CHUNK_DATA, found {len(obj_chunks)}")

    # Pass 1: Read all objects and build complete old_u16 -> permanent WorldEntityId (u64) map.
    objects = parse_object_chunk(obj_chunks[0])
    old_to_wid: dict[int, int] = {}
    duplicate_old_ids = 0
    next_wid = start_id
    for obj in objects:
        oid = obj["old_id"]
        if oid in old_to_wid:
            duplicate_old_ids += 1
            obj["world_id"] = old_to_wid[oid]
            continue
        if oid == 0:
            wid = STORY_ACTOR_WORLD_ID
        else:
            wid = next_wid
            next_wid += 1
        old_to_wid[oid] = wid
        obj["world_id"] = wid

    # Pass 2: Rewrite all parent & phantom references using the completed map.
    rewritten_parents = 0
    dangling_parents = 0
    rewritten_phantoms = 0
    dangling_phantoms = 0

    wid_chunk = bytearray()
    wid_chunk += struct.pack("<IQI", WORLD_ID_CHUNK_VERSION, next_wid, len(objects))
    for obj in objects:
        op = obj["old_parent"]
        if op == INVALID_NET_ID:
            parent_wid = 0
        elif op in old_to_wid:
            parent_wid = old_to_wid[op]
            rewritten_parents += 1
        else:
            parent_wid = 0
            dangling_parents += 1

        oph = obj["old_phantom"]
        if oph == INVALID_NET_ID:
            phantom_wid = 0
        elif oph in old_to_wid:
            phantom_wid = old_to_wid[oph]
            rewritten_phantoms += 1
        else:
            phantom_wid = 0
            dangling_phantoms += 1

        obj["parent_world_id"] = parent_wid
        obj["phantom_world_id"] = phantom_wid

        # u64 wid, u64 parent_wid, u64 phantom_wid, u64 origin_world, u64 origin_wid, u16 mask
        wid_chunk += struct.pack(
            "<QQQQQH",
            obj["world_id"],
            parent_wid,
            phantom_wid,
            0,
            0,
            WID_FLAG_DEFER_SUBCLASS_MIGRATE,
        )

    # Rebuild inner chunk stream with ALIFE_VERSION = 7 and WORLD_ID_CHUNK_DATA right after OBJECT_CHUNK_DATA.
    out_stream = bytearray()
    for cid, payload in chunks:
        if cid == ALIFE_CHUNK_DATA:
            out_stream += pack_chunk(cid, struct.pack("<I", ALIFE_VERSION_V7))
        elif cid == WORLD_ID_CHUNK_DATA:
            continue
        else:
            out_stream += pack_chunk(cid, payload)
            if cid == OBJECT_CHUNK_DATA:
                out_stream += pack_chunk(WORLD_ID_CHUNK_DATA, bytes(wid_chunk))

    compressed_out = lzokay.compress(bytes(out_stream))
    out_resolved.parent.mkdir(parents=True, exist_ok=True)
    out_bytes = struct.pack("<III", 0xFFFFFFFF, ALIFE_VERSION_V7, len(out_stream)) + compressed_out
    out_resolved.write_bytes(out_bytes)

    # Verify original untouched and output round-trips cleanly.
    post_orig_sha = sha256_file(in_resolved)
    if post_orig_sha != orig_sha:
        raise RuntimeError("Original save SHA-256 changed!")
    verify_v7_scop(out_resolved, expected_objects=len(objects), expected_next_wid=next_wid)

    sample = [
        {
            "index": o["index"],
            "section": o["section"],
            "name": o["name"],
            "old_u16_id": o["old_id"],
            "world_id": str(o["world_id"]),
            "old_u16_parent": o["old_parent"],
            "parent_world_id": str(o["parent_world_id"]) if o["parent_world_id"] else "",
        }
        for o in objects[:10]
    ]
    sample_attached = [
        {
            "index": o["index"],
            "section": o["section"],
            "name": o["name"],
            "old_u16_id": o["old_id"],
            "world_id": str(o["world_id"]),
            "old_u16_parent": o["old_parent"],
            "parent_world_id": str(o["parent_world_id"]),
        }
        for o in objects
        if o["parent_world_id"] != 0
    ][:10]

    return {
        "input_path": str(in_resolved),
        "output_path": str(out_resolved),
        "input_sha256": orig_sha,
        "output_sha256": sha256_file(out_resolved),
        "source_version": version,
        "target_version": ALIFE_VERSION_V7,
        "object_count": len(objects),
        "duplicate_old_ids": duplicate_old_ids,
        "rewritten_parent_links": rewritten_parents,
        "dangling_parent_links": dangling_parents,
        "rewritten_phantom_links": rewritten_phantoms,
        "dangling_phantom_links": dangling_phantoms,
        "start_world_id": str(start_id),
        "max_assigned_world_id": str(max((o["world_id"] for o in objects), default=0)),
        "next_world_entity_id": str(next_wid),
        "compressed_input_bytes": len(raw),
        "compressed_output_bytes": len(out_bytes),
        "uncompressed_input_bytes": len(decompressed),
        "uncompressed_output_bytes": len(out_stream),
        "sample_objects": sample,
        "sample_attached_objects": sample_attached,
    }


def verify_v7_scop(path: Path, expected_objects: int | None = None, expected_next_wid: int | None = None) -> dict:
    raw = path.read_bytes()
    magic, version, uncomp_len = struct.unpack_from("<III", raw, 0)
    if magic != 0xFFFFFFFF or version != ALIFE_VERSION_V7:
        raise ValueError(f"Invalid v7 header: magic=0x{magic:08x}, version={version}")
    data = lzokay.decompress(raw[12:], uncomp_len)
    if len(data) != uncomp_len:
        raise ValueError("v7 decompressed size mismatch")
    chunk_map = dict(iter_chunks(data))
    if struct.unpack_from("<I", chunk_map[ALIFE_CHUNK_DATA], 0)[0] != ALIFE_VERSION_V7:
        raise ValueError("Inner ALIFE_CHUNK_DATA version != 7")
    objects = parse_object_chunk(chunk_map[OBJECT_CHUNK_DATA])
    wid_buf = chunk_map[WORLD_ID_CHUNK_DATA]
    cver, next_wid, count = struct.unpack_from("<IQI", wid_buf, 0)
    if cver != WORLD_ID_CHUNK_VERSION or count != len(objects):
        raise ValueError(f"WORLD_ID_CHUNK_DATA mismatch: ver={cver}, count={count}, objects={len(objects)}")
    if expected_objects is not None and count != expected_objects:
        raise ValueError(f"Expected {expected_objects} objects, found {count}")
    if expected_next_wid is not None and next_wid != expected_next_wid:
        raise ValueError(f"Expected next_wid={expected_next_wid}, found {next_wid}")

    pos = 16
    seen_wids: set[int] = set()
    wids: list[int] = []
    parents: list[int] = []
    for _ in range(count):
        wid, pwid, phwid, owid, oewid, mask = struct.unpack_from("<QQQQQH", wid_buf, pos)
        pos += 42
        if wid == 0 or wid in seen_wids:
            raise ValueError(f"Invalid or duplicate WorldEntityId: {wid}")
        if wid >= next_wid:
            raise ValueError(f"WorldEntityId {wid} >= next_world_entity_id {next_wid}")
        seen_wids.add(wid)
        wids.append(wid)
        parents.append(pwid)
        # Skip optional subclass blocks if present
        if mask & (1 << 0):
            pos += 8
        if mask & (1 << 1):
            n = struct.unpack_from("<I", wid_buf, pos)[0]
            pos += 4 + 8 * n
        if mask & (1 << 2):
            pos += 8
        if mask & (1 << 3):
            pos += 8
        if mask & (1 << 4):
            pos += 8
            n1 = struct.unpack_from("<I", wid_buf, pos)[0]
            pos += 4 + 8 * n1
            n2 = struct.unpack_from("<I", wid_buf, pos)[0]
            pos += 4 + 8 * n2
        if mask & (1 << 5):
            pos += 8
        if mask & (1 << 6):
            pos += 8
        if mask & (1 << 7):
            pos += 8
        if mask & (1 << 8):
            n = struct.unpack_from("<I", wid_buf, pos)[0]
            pos += 4 + 8 * n
    if pos != len(wid_buf):
        raise ValueError(f"WORLD_ID_CHUNK_DATA trailing bytes: {len(wid_buf) - pos}")
    for pwid in parents:
        if pwid != 0 and pwid not in seen_wids:
            raise ValueError(f"Parent WorldEntityId {pwid} not found in object table")
    return {
        "verified": True,
        "object_count": count,
        "next_world_entity_id": str(next_wid),
        "max_world_id": str(max(wids, default=0)),
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Non-destructive v6 -> v7 WorldEntityId .scop migrator")
    ap.add_argument("input_scop", type=Path, help="Legacy v6 .scop save (never modified)")
    ap.add_argument("output_scop", type=Path, help="New v7 .scop output copy")
    ap.add_argument("--start-id", type=int, default=2, help="First dynamic WorldEntityId (e.g. 4294967297 for >2^32 test)")
    ap.add_argument("--report", type=Path, default=None, help="Optional JSON report path (64-bit IDs as strings)")
    args = ap.parse_args(argv)

    result = migrate_scop(args.input_scop, args.output_scop, start_id=args.start_id)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8")
    print(
        f"PASS v6->v7 migration: {result['object_count']} objects, "
        f"{result['rewritten_parent_links']} parent links rewritten "
        f"({result['dangling_parent_links']} dangling), "
        f"max_wid={result['max_assigned_world_id']}, next_wid={result['next_world_entity_id']}, "
        f"original untouched (sha256={result['input_sha256'][:16]}...)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
