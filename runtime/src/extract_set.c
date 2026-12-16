/**
 *    Name:        extract_set.c
 *    Description: the game's first run with the whole ROM set in memory (game/extract.h): the set's regions
 *                 (rom_set.c) into the files the game loads (extract.c)
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 */
#include "extract_internal.h"

#include "game/data.h"

const char *game_assets_extract(const char *source, const char *folder)
{
	const char *wrong = game_rom_set_load(source);

	if (wrong)
		return wrong;
	extract_begin(folder);
	if (!extract_tilesets(folder, game_tiles) || !extract_sprites(folder, game_sprites, 0, 4) || !extract_samples(folder, game_pcm)
		|| !extract_region(folder, "sound/data", game_sound, GAME_SOUND_SIZE, extract_sound_pieces, extract_sound_piece_count)
		|| !extract_region(folder, "data", game_program, GAME_PROGRAM_SIZE, extract_program_pieces, extract_program_piece_count)
		|| !extract_finish(folder))
		return extract_problem();
	return NULL;
}
