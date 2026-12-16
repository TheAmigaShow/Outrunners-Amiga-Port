/**
 *    Name:        extract_zip.c
 *    Description: the game's first run from the ROM set's .zip a region at a time (game/extract.h), for a
 *                 machine of little memory: the Amiga's
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 *    The files it writes are extract.c's, as game_assets_extract writes them, in the same order; but rather
 *    than the whole set in memory (the .zip, its 17 files and the board's 26 MB of regions: about 75 MB),
 *    it reads a file of the .zip when a region needs it and keeps one region at a time: the most it holds
 *    is half the sprite chips (8 MB), a file of the set (2 MB) packed and unpacked, and the sheet extract.c
 *    writes (4 MB). The regions are laid out as rom_set.c lays them.
 */
#include "extract_internal.h"

#include "game/data.h"
#include "inflate.h"
#include "rom_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZIP_END             0x06054B50u    /* the end of the central directory */
#define ZIP_ENTRY           0x02014B50u    /* a central directory entry */
#define ZIP_LOCAL           0x04034B50u    /* a local header */
#define ZIP_STORED          0
#define ZIP_DEFLATED        8
#define ZIP_TAIL_MOST       (22u + 0xFFFFu)    /* the end record and the longest comment */
#define CHIP_MOST           0x200000u          /* the largest file of the set */
#define SPRITE_HALF         0x800000u          /* the sprite chips' bytes four files fill */

typedef struct
{
	FILE *file;
	uint32_t method[GAME_ROM_FILES], packed[GAME_ROM_FILES], local[GAME_ROM_FILES];
	uint8_t *packed_bytes;    /* (room for the largest packed file) */
	uint32_t packed_room;
	uint8_t *chip;            /* (a file of the set, CHIP_MOST bytes) */
} zip_reader;

static char problem[160];

static uint32_t little16(const uint8_t *bytes)
{
	return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8;
}

static uint32_t little32(const uint8_t *bytes)
{
	return little16(bytes) | little16(bytes + 2) << 16;
}

static uint32_t crc32_of(const uint8_t *data, uint32_t size)
{
	static uint32_t table[256];
	uint32_t crc = 0xFFFFFFFFu;

	if (table[1] == 0u)
		for (uint32_t index = 0; index < 256u; index++)
		{
			table[index] = index;
			for (int bit = 0; bit < 8; bit++)
				table[index] = (table[index] >> 1) ^ (0xEDB88320u & (0u - (table[index] & 1u)));
		}
	for (uint32_t index = 0; index < size; index++)
		crc = (crc >> 8) ^ table[(crc ^ data[index]) & 0xFFu];
	return ~crc;
}

/* The .zip's central directory: where each file of the set is, known by its CRC32 and size. NULL, or what
   is wrong */
static const char *open_zip(zip_reader *zip, const char *path)
{
	uint8_t *tail = NULL, *directory = NULL;
	long size;
	uint32_t tail_size, end, entries, directory_size, directory_at, at;
	int found = 0;

	memset(zip, 0, sizeof(*zip));
	if (!(zip->file = fopen(path, "rb")))
		return "cannot be read";
	if (fseek(zip->file, 0, SEEK_END) != 0 || (size = ftell(zip->file)) < 22)
		return "is not a .zip";
	tail_size = (uint32_t)size < ZIP_TAIL_MOST ? (uint32_t)size : ZIP_TAIL_MOST;
	if (!(tail = malloc(tail_size)) || fseek(zip->file, size - (long)tail_size, SEEK_SET) != 0
		|| fread(tail, 1, tail_size, zip->file) != tail_size)
	{
		free(tail);
		return "cannot be read";
	}
	for (end = tail_size - 22;; end--)
	{
		if (little32(tail + end) == ZIP_END)
			break;
		if (end == 0)
		{
			free(tail);
			return "is not a .zip";
		}
	}
	entries = little16(tail + end + 10);
	directory_size = little32(tail + end + 12);
	directory_at = little32(tail + end + 16);
	free(tail);
	if (directory_size > 0x100000u || (long)directory_at > size || !(directory = malloc(directory_size ? directory_size : 1))
		|| fseek(zip->file, (long)directory_at, SEEK_SET) != 0
		|| fread(directory, 1, directory_size, zip->file) != directory_size)
	{
		free(directory);
		return "is not a .zip";
	}
	for (at = 0; entries-- && directory_size - at >= 46 && little32(directory + at) == ZIP_ENTRY;)
	{
		const uint32_t method = little16(directory + at + 10), crc = little32(directory + at + 16);
		const uint32_t packed = little32(directory + at + 20), unpacked = little32(directory + at + 24);

		for (int file = 0; file < GAME_ROM_FILES; file++)
			if (!(found >> file & 1) && game_rom_files[file].crc == crc && game_rom_files[file].size == unpacked
				&& (method == ZIP_DEFLATED || (method == ZIP_STORED && packed == unpacked)))
			{
				zip->method[file] = method;
				zip->packed[file] = packed;
				zip->local[file] = little32(directory + at + 42);
				if (packed > zip->packed_room)
					zip->packed_room = packed;
				found |= 1 << file;
				break;
			}
		at += 46 + little16(directory + at + 28) + little16(directory + at + 30) + little16(directory + at + 32);
		if (at > directory_size)
			break;
	}
	free(directory);
	for (int file = 0; file < GAME_ROM_FILES; file++)
		if (!(found >> file & 1))
		{
			snprintf(problem, sizeof(problem), "has no %s (or not this version of it)", game_rom_files[file].name);
			return problem;
		}
	if (!(zip->packed_bytes = malloc(zip->packed_room ? zip->packed_room : 1)) || !(zip->chip = malloc(CHIP_MOST)))
		return "needs more memory: about 16 MB of free Fast RAM";
	return NULL;
}

static void close_zip(zip_reader *zip)
{
	if (zip->file)
		fclose(zip->file);
	free(zip->packed_bytes);
	free(zip->chip);
	memset(zip, 0, sizeof(*zip));
}

/* A file of the set into 'out' (its size): false when it cannot be read or is not the file its CRC says */
static int read_chip(zip_reader *zip, int file, uint8_t *out)
{
	uint8_t head[30];
	const uint32_t size = game_rom_files[file].size, packed = zip->packed[file];

	if (fseek(zip->file, (long)zip->local[file], SEEK_SET) != 0 || fread(head, 1, 30, zip->file) != 30
		|| little32(head) != ZIP_LOCAL
		|| fseek(zip->file, (long)(little16(head + 26) + little16(head + 28)), SEEK_CUR) != 0)
		return 0;
	if (zip->method[file] == ZIP_STORED)
	{
		if (fread(out, 1, size, zip->file) != size)
			return 0;
	}
	else if (fread(zip->packed_bytes, 1, packed, zip->file) != packed || !inflate_raw(zip->packed_bytes, packed, out, size))
		return 0;
	return crc32_of(out, size) == game_rom_files[file].crc;
}

/* The chips' bytes 'step' apart from 'out', 'width' bytes at a time: a file of the set spread over its
   region as the board's decoding spreads it */
static void spread(uint8_t *out, const uint8_t *chip, uint32_t size, uint32_t width, uint32_t step)
{
	if (width == 1)
		for (uint32_t at = 0; at < size; at++)
			out[at * step] = chip[at];
	else
		for (uint32_t at = 0; at < size; at += 2, out += step)
		{
			out[0] = chip[at];
			out[1] = chip[at + 1];
		}
}

/* A file of the set into its region, said wrong when it cannot be read */
static int chip_into(zip_reader *zip, int file, uint8_t *out, uint32_t width, uint32_t step)
{
	if (!read_chip(zip, file, zip->chip))
	{
		snprintf(problem, sizeof(problem), "orunners.zip: %s cannot be read", game_rom_files[file].name);
		return 0;
	}
	spread(out, zip->chip, game_rom_files[file].size, width, step);
	return 1;
}

static void say(void (*progress)(const char *), const char *message)
{
	if (progress)
		progress(message);
}

const char *game_assets_extract_zip(const char *source, const char *folder, void (*progress)(const char *))
{
	static const int sprite_chips[2][4] = { { ROM_IC14, ROM_IC15, ROM_IC10, ROM_IC38 }, { ROM_IC22, ROM_IC23, ROM_IC18, ROM_IC41 } };
	zip_reader zip;
	const char *wrong = open_zip(&zip, source);
	uint8_t *region = NULL;
	int done = 0;

	if (wrong)
	{
		static char message[sizeof(problem) + 1024];

		snprintf(message, sizeof(message), "%s %s", source, wrong);
		close_zip(&zip);
		return message;
	}
	problem[0] = 0;
	extract_begin(folder);
	if (!(region = malloc(SPRITE_HALF)))
		snprintf(problem, sizeof(problem), "the first run needs more memory: about 16 MB of free Fast RAM");
	else
	{
		/* the tiles: each 16-bit word a byte of each chip */
		say(progress, "Extracting tiles");
		done = chip_into(&zip, ROM_IC3, region, 1, 2) && chip_into(&zip, ROM_IC11, region + 1, 1, 2)
			&& extract_tilesets(folder, region);
		/* the sprites, half the banks at a time: each 64-bit group a 16-bit word of each of four chips */
		for (int half = 0; half < 2 && done; half++)
		{
			say(progress, half ? "Extracting sprites (2 of 2)" : "Extracting sprites (1 of 2)");
			for (int lane = 0; lane < 4 && done; lane++)
				done = chip_into(&zip, sprite_chips[half][lane], region + lane * 2, 2, 8);
			done = done && extract_sprites(folder, region, (uint32_t)half * 2u, 2);
		}
		/* the MultiPCM's samples */
		if (done)
		{
			say(progress, "Extracting sound samples");
			done = chip_into(&zip, ROM_IC1, region, 2, 2) && chip_into(&zip, ROM_IC2, region + 0x200000u, 2, 2)
				&& extract_samples(folder, region);
		}
		/* the sound program's data */
		if (done)
		{
			say(progress, "Extracting sound program data");
			done = chip_into(&zip, ROM_IC31, region, 2, 2)
				&& extract_region(folder, "sound/data", region, GAME_SOUND_SIZE, extract_sound_pieces, extract_sound_piece_count);
		}
		/* the program's data, the last (its layout.json makes the folder whole): its code chips' 32-bit words
		   a 16-bit word of each, shown four times, then its data chips' */
		if (done)
		{
			say(progress, "Extracting game data");
			memset(region, 0, GAME_PROGRAM_SIZE);
			done = chip_into(&zip, ROM_IC37, region, 2, 4) && chip_into(&zip, ROM_IC40, region + 2, 2, 4)
				&& chip_into(&zip, ROM_IC36, region + 0x100000u, 2, 4) && chip_into(&zip, ROM_IC39, region + 0x100002u, 2, 4);
			if (done)
				for (uint32_t copy = 1; copy < 4; copy++)
					memcpy(region + copy * 0x40000u, region, 0x40000u);
			done = done && extract_region(folder, "data", region, GAME_PROGRAM_SIZE, extract_program_pieces,
				extract_program_piece_count) && extract_finish(folder);
		}
		if (!done && !problem[0])
			snprintf(problem, sizeof(problem), "%s", extract_problem());
	}
	free(region);
	close_zip(&zip);
	return done ? NULL : problem;
}
