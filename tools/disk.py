"""Create a sparse 64 MiB FAT32 superfloppy with an initial WASM application."""
from pathlib import Path
from struct import pack_into
import sys

SECTOR = 512
TOTAL = 131072
RESERVED = 32
FAT = 1024
DATA = RESERVED + 2 * FAT


def image(path, wasm):
    count = (len(wasm) + SECTOR - 1) // SECTOR
    if not 1 <= count <= 128:
        raise ValueError("Expected a WASM file of at most 64 KiB")
    boot = bytearray(SECTOR)
    boot[:11] = b"\xeb\x58\x90AETHEROS"
    pack_into("<HBHBHHBHHHII", boot, 11, SECTOR, 1, RESERVED, 2, 0, 0, 0xf8,
              0, 63, 255, 0, TOTAL)
    pack_into("<IHHIHH", boot, 36, FAT, 0, 0, 2, 1, 6)
    pack_into("<BBBI11s8s", boot, 64, 0x80, 0, 0x29, 0xae710001,
              b"AETHEROS   ", b"FAT32   ")
    boot[510:] = b"\x55\xaa"
    info = bytearray(SECTOR)
    pack_into("<I", info, 0, 0x41615252)
    pack_into("<III", info, 484, 0x61417272, 0xffffffff, 0xffffffff)
    info[510:] = b"\x55\xaa"
    fat = bytearray(FAT * SECTOR)
    pack_into("<III", fat, 0, 0x0ffffff8, 0xffffffff, 0x0fffffff)
    for index in range(count):
        pack_into("<I", fat, (index + 3) * 4,
                  index + 4 if index + 1 < count else 0x0fffffff)
    root = bytearray(SECTOR)
    root[:12] = b"AETHEROS   \x08"
    root[32:44] = b"DEMO    WAS\x20"
    pack_into("<HI", root, 32 + 26, 3, len(wasm))
    with path.open("wb") as disk:
        disk.truncate(TOTAL * SECTOR)
        for backup in (0, 6):
            disk.seek(backup * SECTOR)
            disk.write(boot + info)
        disk.seek(RESERVED * SECTOR)
        disk.write(fat)
        disk.write(fat)
        disk.write(root)
        disk.write(wasm)


if __name__ == "__main__":
    image(Path(sys.argv[1]), Path(sys.argv[2]).read_bytes())
