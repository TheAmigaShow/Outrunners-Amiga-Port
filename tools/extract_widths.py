"""
Name:        extract_widths.py
Description: writes runtime/src/extract_widths.c, the widths of the values of the programs' data, for the
             pieces the game's first run takes out of the player's ROM set (runtime/src/extract.c) on a
             big-endian host
Version:     0.1.0
Created:     08-12-2026
Modified:    08-12-2026

Usage:
  ORUNNERS_DUMP_UNITS=program.txt ORUNNERS_DUMP_SOUND_UNITS=sound.txt \\
      build/bin/orunners_game_headless --assets ASSETS --frames 1
  py tools/extract_widths.py program.txt sound.txt

ASSETS is the folder extract_assets.py wrote. The first run writes the programs' data as bytes (extract.c),
which is all a little-endian host needs. A big-endian one keeps every value wider than a byte in its own
order (runtime/src/assets.c), so it needs the widths extract_assets.py's typed files give them: this table,
addresses and widths only, as extract_layout.c, no byte of the ROM. The file is written only when its table
changes.
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = ROOT / "runtime" / "src" / "extract_widths.c"

HEADER = """/**
 *    Name:        extract_widths.c
 *    Description: the widths of the values of the programs' data, for the first run's pieces on a big-endian
 *                 host (assets_internal.h)
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 *    Written by tools/extract_widths.py from what the loader makes of extract_assets.py's typed files:
 *    addresses and widths only, as extract_layout.c, no byte of the ROM. {runs} runs of the program's
 *    values and {sound_runs} of the sound program's. A little-endian host keeps no table.
 */
#include "assets_internal.h"

#include "s32/machine.h"

#if S32_HOST_BIG_ENDIAN
"""


def read_units(path):
    """The (address, width) of every value of a dump (ADDRESS WIDTH a line, '#' a comment), in order"""
    units = []
    for line in Path(path).read_text(encoding="ascii").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        address, width = line.split()
        width = int(width)
        if width not in (2, 4):
            raise SystemExit(f"{path}: a value of {width} bytes at {address}")
        units.append((int(address, 16), width))
    units.sort()
    return units


def number(value):
    """A number as 7 bits a byte, the low first, the top bit set on every byte but the last"""
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            return out


def encode(units):
    """The runs of values of one width that follow each other: each its distance from the end of the one
    before, then its length times 2, plus 1 for 32-bit values"""
    runs = []
    for address, width in units:
        if runs and runs[-1][1] == width and runs[-1][0] + runs[-1][1] * runs[-1][2] == address:
            runs[-1][2] += 1
        else:
            runs.append([address, width, 1])
    out, end = bytearray(), 0
    for address, width, count in runs:
        if address < end:
            raise SystemExit(f"values overlap at {address:06X}")
        out += number(address - end) + number(count * 2 + (width == 4))
        end = address + width * count
    return bytes(out), len(runs)


def table(name, data):
    lines = [f"const uint8_t {name}[] = {{"]
    for at in range(0, len(data), 24):
        lines.append("\t" + ", ".join(f"0x{byte:02X}" for byte in data[at:at + 24]) + ",")
    lines.append("};")
    lines.append(f"const size_t {name}_size = sizeof({name});")
    return "\n".join(lines)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    program, program_runs = encode(read_units(sys.argv[1]))
    sound, sound_runs = encode(read_units(sys.argv[2]))
    text = (HEADER.format(runs=program_runs, sound_runs=sound_runs)
            + "/* the V70's program space */\n" + table("extract_program_widths", program) + "\n\n"
            + "/* the sound program's chip */\n" + table("extract_sound_widths", sound) + "\n"
            + "#else\n"
            + "const uint8_t extract_program_widths[1];\nconst size_t extract_program_widths_size = 0;\n"
            + "const uint8_t extract_sound_widths[1];\nconst size_t extract_sound_widths_size = 0;\n"
            + "#endif\n")
    if TARGET.exists() and TARGET.read_text(encoding="ascii") == text:
        print(f"{TARGET.name} is up to date")
        return
    TARGET.write_text(text, encoding="ascii", newline="\n")
    print(f"{TARGET.name}: {program_runs} + {sound_runs} runs, {len(program) + len(sound)} bytes")


if __name__ == "__main__":
    main()
