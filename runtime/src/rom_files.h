/**
 *    Name:        rom_files.h
 *    Description: the files of MAME's 'orunners' ROM set, for the readers of the set (rom_set.c, which loads
 *                 it whole, and extract_zip.c, a region at a time)
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 */
#ifndef GAME_ROM_FILES_H
#define GAME_ROM_FILES_H

#include <stdint.h>

typedef struct
{
	const char *name;
	uint32_t crc, size;
} rom_file;

enum
{
	ROM_IC37, ROM_IC40, ROM_IC36, ROM_IC39, ROM_IC31, ROM_IC3, ROM_IC11, ROM_IC14, ROM_IC15, ROM_IC10, ROM_IC38,
	ROM_IC22, ROM_IC23, ROM_IC18, ROM_IC41, ROM_IC1, ROM_IC2, GAME_ROM_FILES
};

/* each file by its MAME name, its CRC32 and its size */
extern const rom_file game_rom_files[GAME_ROM_FILES];

#endif
