#!/usr/bin/env python3

# WARNING:
# Use at ur own risk. The author takes no responsibility for
# data loss, corrupted disk images, or any damage caused by using
# these scripts. Always keep backups of ur original images.

from pathlib import Path
import sys

# ============================================================
# Penetrizzel - FAT TOFU Generator
#
# Input:  ROM.bin_TOFU
# Output: ROM.bin_FAT_TOFU
#
# Keeps original TOFU bytes and pads the remainder with 0xFF.
# Target size: exactly 6 MiB
#
# HACK: Pad TOFU to the full 6 MiB ROM capacity with 0xFF.
# This ensures ROM replacements remain compatible with the
# kernel's compile-time ROM_FILE_SIZE_BYTES configuration, avoiding
# ROM corruption or hangs when replacing ROMs of different sizes.
# ============================================================

SOURCE = Path("ROM.bin_TOFU")
OUTPUT = Path("ROM.bin_FAT_TOFU")

CAPACITY = 6 * 1024 * 1024
PADDING_BYTE = b"\xFF"


def main():

    if not SOURCE.is_file():
        sys.exit(f"[ERROR] Source ROM not found: {SOURCE}")

    rom = SOURCE.read_bytes()

    if not rom:
        sys.exit("[ERROR] Source ROM is empty.")

    if len(rom) > CAPACITY:
        sys.exit("[ERROR] TOFU exceeds 6 MiB!")

    padding_size = CAPACITY - len(rom)

    fat_rom = rom + PADDING_BYTE * padding_size

    OUTPUT.write_bytes(fat_rom)

    # Verify output
    result = OUTPUT.read_bytes()

    if len(result) != CAPACITY:
        sys.exit("[ERROR] Output size verification failed!")

    if result[:len(rom)] != rom:
        sys.exit("[ERROR] Original ROM verification failed!")

    if result[len(rom):] != PADDING_BYTE * padding_size:
        sys.exit("[ERROR] Padding verification failed!")

    print()
    print("========================================")
    print(" Penetrizzel - FAT TOFU Generator")
    print("========================================")
    print(f"[INPUT]   {SOURCE}")
    print(f"[OUTPUT]  {OUTPUT}")
    print(f"[ORIGINAL] {len(rom):,} bytes")
    print(f"[PADDING]  {padding_size:,} bytes (0xFF)")
    print(f"[TOTAL]    {CAPACITY:,} bytes (6 MiB)")
    print()
    print("[OK] FAT TOFU successfully created!")
    print("========================================")


if __name__ == "__main__":
    main()
