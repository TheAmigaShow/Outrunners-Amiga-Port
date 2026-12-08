/* The Amiga's first run: when the assets folder holds no game yet (or holds one an earlier build took out
   of the ROM set, for another layout), the game takes its assets out of the player's own orunners.zip,
   beside the executable, a region at a time (runtime/src/extract_zip.c). Nothing of the ROM ships with
   the game: the player supplies the .zip, and the folder it makes stays on the player's disk. */
#include "backend.h"

#include "game/extract.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define SET_ZIP "PROGDIR:orunners.zip"

static bool exists(const char *path)
{
	FILE *file = fopen(path, "rb");

	if (file)
		fclose(file);
	return file != NULL;
}

/* Whether 'assets' was written by a first run for another layout of the game's data (version.txt; a folder
   extract_assets.py wrote has none and is kept as it is) */
static bool other_version(const char *assets)
{
	char path[512], line[16] = { 0 };
	FILE *file;

	snprintf(path, sizeof(path), "%s/" GAME_ASSETS_VERSION_FILE, assets);
	if (!(file = fopen(path, "rb")))
		return false;
	if (!fgets(line, sizeof(line), file))
		line[0] = 0;
	fclose(file);
	return strtoul(line, NULL, 16) != game_assets_version();
}

const char *amiga_first_run(const char *assets, void (*progress)(const char *))
{
	static char message[96];
	char path[512];
	const char *error;
	time_t started;

	snprintf(path, sizeof(path), "%s/data/layout.json", assets);
	if (exists(path) && !other_version(assets))
		return NULL;
	if (!exists(SET_ZIP))
		return exists(path) ? NULL
			: "No game assets yet. Put your own orunners.zip (MAME's OutRunners World set) beside OutRunners and start it again.";
	progress("First start: taking the game out of orunners.zip");
	progress("This happens once and takes a few minutes.");
	started = time(NULL);
	if ((error = game_assets_extract_zip(SET_ZIP, assets, progress)) != NULL)
		return error;
	snprintf(message, sizeof(message), "Extraction finished in %ld seconds", (long)(time(NULL) - started));
	progress(message);
	return NULL;
}
