#!/usr/bin/env python3
"""Package the native SMTS Navigator clients on a Simon SRAM PC Card."""

from __future__ import annotations

import argparse
import math
import pathlib
import struct


DEFAULT_CARD_SIZE_BYTES = 0x1C0000
VOLUME_OFFSET = 0x2000


def set_fat12(fat: bytearray, cluster: int, value: int) -> None:
    offset = cluster + cluster // 2
    if cluster & 1:
        fat[offset] = (fat[offset] & 0x0F) | ((value << 4) & 0xF0)
        fat[offset + 1] = (value >> 4) & 0xFF
    else:
        fat[offset] = value & 0xFF
        fat[offset + 1] = (fat[offset + 1] & 0xF0) | ((value >> 8) & 0x0F)


def dos_name(value: str) -> bytes:
    stem, dot, suffix = value.upper().partition(".")
    if len(stem) > 8 or len(suffix) > 3 or (not dot and suffix):
        raise ValueError(f"not an 8.3 name: {value}")
    return stem.ljust(8).encode("ascii") + suffix.ljust(3).encode("ascii")


def make_entry(name: str, data: bytes, first_cluster: int, attribute: int = 0x20) -> bytes:
    entry = bytearray(32)
    entry[0:11] = dos_name(name)
    entry[11] = attribute
    struct.pack_into("<H", entry, 22, 12 << 11)
    struct.pack_into("<H", entry, 24, ((2026 - 1980) << 9) | (9 << 5) | 12)
    struct.pack_into("<H", entry, 26, first_cluster)
    struct.pack_into("<I", entry, 28, len(data))
    return bytes(entry)


def build_cardtrick_cis(card_size: int) -> bytes:
    """Build the common-memory CIS emitted by Simon's CARDFMT.EXE."""
    version = (
        bytes((0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01))
        + b"Datalight\x00CardTrick\x00"
    )
    formatted_bytes = card_size - VOLUME_OFFSET
    block_size = 512
    format_data = struct.pack(
        "<BBIIHII",
        0,
        0,
        VOLUME_OFFSET,
        formatted_bytes,
        block_size,
        formatted_bytes // block_size,
        0,
    )
    return (
        bytes((0x13, 0x03)) + b"CIS"
        + bytes((0x40, len(version))) + version
        + bytes((0x41, len(format_data))) + format_data
        + bytes((0xD6, 0x00, 0xDC, 0x00))
        + bytes((0x46, 0x05, 0x00)) + b"DOS\x00"
        + bytes((0xFF,))
    )


def build_fat12(path: pathlib.Path, files: list[tuple[str, bytes]], card_size: int) -> None:
    sector_size = 512
    total_sectors = (card_size - VOLUME_OFFSET) // sector_size
    if card_size <= 2 * 1024 * 1024:
        sectors_per_cluster = 2
    elif card_size <= 8 * 1024 * 1024:
        sectors_per_cluster = 4
    else:
        # Keep the experimental 16 MiB image below FAT12's 4084-cluster
        # ceiling.  ROM-DOS and CardTrick accept the resulting 8 KiB clusters.
        sectors_per_cluster = 16
    reserved = 1
    fat_count = 2
    sectors_per_fat = 3 if card_size <= 1024 * 1024 else 6
    root_entries = 224
    root_sectors = root_entries * 32 // sector_size
    data_start = reserved + fat_count * sectors_per_fat + root_sectors
    data_clusters = (
        total_sectors - reserved - fat_count * sectors_per_fat - root_sectors
    ) // sectors_per_cluster
    if data_clusters > 4084:
        raise ValueError(f"card is too large for FAT12: {data_clusters} clusters")

    image = bytearray(card_size)
    cis = build_cardtrick_cis(card_size)
    image[0:len(cis)] = cis

    boot = memoryview(image)[VOLUME_OFFSET:VOLUME_OFFSET + sector_size]
    boot[0:3] = b"\xEB\x3C\x90"
    boot[3:11] = b"IBM  3.3"
    struct.pack_into(
        "<HBHBHHBHHHII",
        boot,
        11,
        sector_size,
        sectors_per_cluster,
        reserved,
        fat_count,
        root_entries,
        total_sectors,
        0xF8,
        sectors_per_fat,
        32,
        2,
        0,
        0,
    )
    boot[36] = 0
    boot[38] = 0x29
    struct.pack_into("<I", boot, 39, 0x534D5453)
    boot[43:54] = b"SIMON SMTS "
    boot[54:62] = b"FAT12   "
    boot[510:512] = b"\x55\xAA"

    fat = bytearray(sectors_per_fat * sector_size)
    fat[0:3] = b"\xF8\xFF\xFF"
    root = bytearray(root_sectors * sector_size)
    root[0:11] = b"SIMON SMTS "
    root[11] = 0x08
    cluster_size = sector_size * sectors_per_cluster
    next_cluster = 2
    for root_index, (name, data) in enumerate(files, start=1):
        cluster_count = max(1, math.ceil(len(data) / cluster_size))
        if root_index >= root_entries or next_cluster + cluster_count > data_clusters + 2:
            raise ValueError("SMTS files do not fit this FAT12 card")
        first_cluster = next_cluster
        for index in range(cluster_count):
            cluster = next_cluster + index
            set_fat12(fat, cluster, 0xFFF if index == cluster_count - 1 else cluster + 1)
            destination = VOLUME_OFFSET + data_start * sector_size + (cluster - 2) * cluster_size
            chunk = data[index * cluster_size:(index + 1) * cluster_size]
            image[destination:destination + len(chunk)] = chunk
        root[root_index * 32:(root_index + 1) * 32] = make_entry(
            name, data, first_cluster
        )
        next_cluster += cluster_count

    for index in range(fat_count):
        start = VOLUME_OFFSET + (reserved + index * sectors_per_fat) * sector_size
        image[start:start + len(fat)] = fat
    root_start = VOLUME_OFFSET + (reserved + fat_count * sectors_per_fat) * sector_size
    image[root_start:root_start + len(root)] = root
    path.write_bytes(image)


def add_mz_header(payload: bytes) -> bytes:
    """Wrap a flat 8086 load image in the minimal MZ form accepted by ROM-DOS."""
    header_size = 32
    file_size = header_size + len(payload)
    image_paragraphs = math.ceil(len(payload) / 16)
    words = (
        0x5A4D,
        file_size % 512,
        math.ceil(file_size / 512),
        0,
        header_size // 16,
        0x0100,
        0x0100,
        image_paragraphs,
        0x1000,
        0,
        0,
        0,
        0x001C,
        0,
    )
    return struct.pack("<14H", *words) + bytes(4) + payload


def build_message_resource(records: list[bytes]) -> bytes:
    """Encode Navigator's header/offset-table message resource format."""
    header_size = 4 + 4 * (len(records) + 1)
    offsets: list[int] = []
    data = bytearray()
    for record in records:
        offsets.append(len(data))
        data += record
    offsets.append(len(data))
    return (
        struct.pack("<I", header_size)
        + b"".join(struct.pack("<I", offset) for offset in offsets)
        + data
    )


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--payload", type=pathlib.Path, required=True)
    parser.add_argument("--dos-payload", type=pathlib.Path, required=True)
    parser.add_argument("--dump-payload", type=pathlib.Path, required=True)
    parser.add_argument("--copy-payload", type=pathlib.Path, required=True)
    parser.add_argument("--exe", type=pathlib.Path, required=True)
    parser.add_argument("--card", type=pathlib.Path, required=True)
    parser.add_argument("--size-bytes", type=int, default=DEFAULT_CARD_SIZE_BYTES)
    args = parser.parse_args()

    executable = add_mz_header(args.payload.read_bytes())
    dos_executable = add_mz_header(args.dos_payload.read_bytes())
    dump_executable = add_mz_header(args.dump_payload.read_bytes())
    copy_executable = add_mz_header(args.copy_payload.read_bytes())
    args.exe.write_bytes(executable)
    args.exe.with_name("SMTSDUMP.EXE").write_bytes(dump_executable)
    args.exe.with_name("SMTSCOPY.EXE").write_bytes(copy_executable)

    # Record 1 supplies labels for the registered native object table.  The
    # four -1 entries are Navigator's standard Dock objects, followed by the
    # native title, panel, and three button strings.
    main_message = build_message_resource([
        (
            "9\r\n-1\r\n-1\r\n-1\r\n-1\r\n0 Simon Tools\r\n-1\r\n"
            "0 Exit NAV\r\n0 About\r\n0 Dump\r\n"
        ).encode("ascii")
    ])
    about_message = build_message_resource([
        b"1\r\nSimon Tools Ver1.0\r\n2026 By INTERINIT\r\nONEW PRESENT\r\n"
    ])
    help_message = build_message_resource([
        b"1\r\nExit NAV opens DOS.\r\nDump saves BIOS, Flash,\r\n"
        b"or a copy of drive A-C.\r\nFiles go to D:\\DUMP.\r\n"
    ])
    dump_message = build_message_resource([
        b"9\r\n-1\r\n-1\r\n-1\r\n-1\r\n0 Simon Tools\r\n-1\r\n"
        b"0 Dump BIOS\r\n0 Dump FlashROM\r\n0 Copy Disk\r\n"
    ])
    copy_message = build_message_resource([
        b"9\r\n-1\r\n-1\r\n-1\r\n-1\r\n0 Simon Tools\r\n-1\r\n"
        b"0 Copy Drive A:\r\n0 Copy Drive B:\r\n0 Copy Drive C:\r\n"
    ])
    result_message = build_message_resource([
        b"1\r\nOperation complete.\r\nSaved under D:\\DUMP.\r\n"
        b"Existing files were preserved.\r\n"
    ])
    error_message = build_message_resource([
        b"1\r\nOperation failed.\r\nCheck the card and source.\r\n"
        b"An incomplete new file may remain.\r\nExisting files were preserved.\r\n"
    ])
    full_message = build_message_resource([
        b"1\r\nNot enough free card space.\r\n"
        b"Use a card with more free space.\r\nExisting files were preserved.\r\n"
    ])
    exists_message = build_message_resource([
        b"1\r\nOutput already exists.\r\nUse another card or remove\r\n"
        b"the previous dump first.\r\nNo files were overwritten.\r\n"
    ])
    card_readme = (
        b"SMTS - Simon Tools 1.0\r\n"
        b"Native IBM Simon Navigator client.\r\n"
        b"Open Mobile Office, then Card Apps.\r\n"
    )

    build_fat12(
        args.card,
        [
            ("CARDTOOL.EXE", executable),
            ("SMTSDOS.EXE", dos_executable),
            ("SMTSDUMP.EXE", dump_executable),
            ("SMTSCOPY.EXE", copy_executable),
            ("SMTSMSG.@US", main_message),
            ("SMTSAMSG.@US", about_message),
            ("SMTSHMSG.@US", help_message),
            ("SMTSDMSG.@US", dump_message),
            ("SMTSLMSG.@US", copy_message),
            ("SMTSRMSG.@US", result_message),
            ("SMTSXMSG.@US", error_message),
            ("SMTSFMSG.@US", full_message),
            ("SMTSEMSG.@US", exists_message),
            ("SMTS.TXT", card_readme),
        ],
        args.size_bytes,
    )
    print(f"Built {args.card} ({args.card.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
