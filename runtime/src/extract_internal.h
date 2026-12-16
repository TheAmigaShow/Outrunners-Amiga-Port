/**
 *    Name:        extract_internal.h
 *    Description: the writers of the first run's files, a region at a time (extract.c): for the first run
 *                 that has the whole ROM set in memory (extract_set.c), and for one that reads the set's .zip
 *                 a region at a time, as a machine of little memory must (extract_zip.c)
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 *    Each writer takes its region laid out as the board has it (game/data.h) and returns false with
 *    extract_problem() set when a file cannot be written. extract_begin makes the folders and takes the
 *    folder's data/layout.json away; extract_finish writes version.txt. The data's layout.json is written
 *    with the program's region, the last: a folder without it is not whole.
 */
#ifndef GAME_EXTRACT_INTERNAL_H
#define GAME_EXTRACT_INTERNAL_H

#include "game/extract.h"

void extract_begin(const char *folder);
int extract_tilesets(const char *folder, const uint8_t *tiles);
/* 'sprites': the banks of 4 MB from 'first_bank' on, 'bank_count' of them (sheets.txt begun at bank 0) */
int extract_sprites(const char *folder, const uint8_t *sprites, uint32_t first_bank, uint32_t bank_count);
int extract_samples(const char *folder, const uint8_t *pcm);
int extract_region(const char *folder, const char *subfolder, const uint8_t *region, uint32_t region_size,
	const extract_piece *pieces, size_t count);
int extract_finish(const char *folder);
const char *extract_problem(void);

#endif
