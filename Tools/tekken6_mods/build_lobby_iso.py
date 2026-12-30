"""Combine the previously built USA lobby, stages and rank meter on the retail ISO."""

import argparse
import hashlib
import json
from pathlib import Path
import struct


SECTOR = 2048
ADDRESS_DELTA = 0x08803000
RETAIL_SHA = "45e9eaa105afda7c44204909e7fa22321236c89158bd7d26b52aba2f2e0794c8"
RANK_SHA = "d0f54a0e5ac78630353d9b40cdfa875205c487a2506532e3030e0599569c9ce7"
PRIVATE_SHA = "326c68ef754c9ba6e0c67513daf21970066e44400596a579785b0cda372a41c8"
PRIVATE_BASE_SHA = "e45003fb9bd81fd5e4c8ad9c479b20745820cc691be7c263b6762a0f4df4e36a"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def checked_bytes(path, expected):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f"Unexpected executable bytes in {path}")
    return data


def combine_executables(earlier_work):
    rank = checked_bytes(earlier_work / "rank-meter-test19-eboot.bin", RANK_SHA)
    lobby = earlier_work / "lobby-system"
    baseline = checked_bytes(lobby / "tekken6-test37-eboot.bin", PRIVATE_BASE_SHA)
    private = checked_bytes(lobby / "private-lobby-eboot.bin", PRIVATE_SHA)
    manifest = json.loads((lobby / "private-lobby-test10-iso-manifest.json").read_text())
    if manifest["candidate_eboot_sha256"] != PRIVATE_SHA:
        raise ValueError("Private lobby patch manifest does not match the executable")

    # Keep the earlier rank build's rooms, stages and meter. Copy only the
    # private controller's declared hooks, SDK imports and allocated tail.
    tail = 0x08C70000 - ADDRESS_DELTA
    if len(rank) > tail or len(baseline) > tail:
        raise ValueError("Private lobby controller overlaps the prior payload")
    result = bytearray(rank.ljust(tail, b"\0") + private[tail:])
    allowed_edits = []
    for hook in manifest["hooks"]:
        offset = int(hook["pointer_address"], 16) - ADDRESS_DELTA
        before = bytes.fromhex(hook["before"])
        end = offset + len(before)
        if hook["kind"] == "call" and rank[end:end + 4] != baseline[end:end + 4]:
            raise ValueError(f"Private lobby hook delay slot differs at {hook['pointer_address']}")
        allowed_edits.append((offset, before, bytes.fromhex(hook["after"])))
    for edit in manifest["import_changes"]["changes"]:
        offset = edit["file_offset"]
        if offset < tail and offset != 68:
            allowed_edits.append((offset, bytes.fromhex(edit["before"]), bytes.fromhex(edit["after"])))
    for offset, before, after in allowed_edits:
        end = offset + len(before)
        if result[offset:end] != before or private[offset:end] != after or len(before) != len(after):
            raise ValueError(f"Conflicting private lobby patch at {offset + ADDRESS_DELTA:08X}")
        result[offset:end] = after

    if rank[:68] != private[:68] or rank[76:84] != private[76:84]:
        raise ValueError("Incompatible PSP load segment")
    if struct.unpack_from("<2I", private, 68) != (len(result) - 4120,) * 2:
        raise ValueError("Private lobby load extent does not cover the combined executable")
    result[68:76] = private[68:76]

    table, count = struct.unpack_from("<2I", result, 0x08B9C7D8 - ADDRESS_DELTA)
    stage_ids = [struct.unpack_from("<I", result, table - ADDRESS_DELTA + i * 8)[0] for i in range(count)]
    if stage_ids != [28, 29, 30, 31, *range(12), *range(16, 21), 40]:
        raise ValueError("Expanded stage list differs from the earlier build")
    return bytes(result), stage_ids, len(manifest["hooks"])


def write_iso(source, output, eboot):
    # Verified directory location in the fingerprinted USA ISO. The old EBOOT
    # and every other file stay in place. Only its directory entry is redirected.
    record_offset = 49304
    source_size = source.stat().st_size
    new_lba = source_size // SECTOR
    volume_sectors = new_lba + (len(eboot) + SECTOR - 1) // SECTOR
    patches = {
        16 * SECTOR + 80: struct.pack("<I", volume_sectors) + struct.pack(">I", volume_sectors),
        record_offset + 2: struct.pack("<I", new_lba) + struct.pack(">I", new_lba),
        record_offset + 10: struct.pack("<I", len(eboot)) + struct.pack(">I", len(eboot)),
    }
    partial = output.with_suffix(".iso.partial")
    if output.exists():
        raise FileExistsError(output)
    with source.open("rb") as original:
        original.seek(16 * SECTOR)
        if original.read(7) != b"\x01CD001\x01" or source_size % SECTOR:
            raise ValueError("Unexpected ISO volume layout")
        original.seek(record_offset)
        record = original.read(44)
        if record[33:42] != b"EBOOT.BIN" or struct.unpack_from("<I4xI", record, 2) != (544, 4158480):
            raise ValueError("Unexpected original EBOOT directory entry")
        with partial.open("xb+") as candidate:
            for offset, patch in patches.items():
                if offset + len(patch) > 65536:
                    raise ValueError("ISO metadata patch falls outside the first block")
            original.seek(0)
            first_block = bytearray(original.read(65536))
            for offset, patch in patches.items():
                first_block[offset:offset + len(patch)] = patch
            candidate.write(first_block)
            while block := original.read(4 * 1024 * 1024):
                candidate.write(block)
            candidate.write(eboot)
            candidate.write(bytes(volume_sectors * SECTOR - candidate.tell()))

            original.seek(len(first_block))
            candidate.seek(0)
            if candidate.read(len(first_block)) != first_block:
                raise ValueError("ISO metadata verification failed")
            while block := original.read(4 * 1024 * 1024):
                if candidate.read(len(block)) != block:
                    raise ValueError("Original ISO file data changed")
            if candidate.read(len(eboot)) != eboot:
                raise ValueError("Appended executable verification failed")
    if digest(source) != RETAIL_SHA:
        raise ValueError("Original ISO changed while building")
    partial.rename(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("earlier_work", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if digest(args.source) != RETAIL_SHA:
        raise ValueError("The source must be the original Tekken 6 USA ISO used by the prior selector")
    executable, stages, hooks = combine_executables(args.earlier_work)
    write_iso(args.source, args.output, executable)
    print(json.dumps({"iso": str(args.output), "sha256": digest(args.output), "stage_ids": stages,
                      "private_lobby_hooks": hooks, "source_preserved": True}, indent=2))


if __name__ == "__main__":
    main()
