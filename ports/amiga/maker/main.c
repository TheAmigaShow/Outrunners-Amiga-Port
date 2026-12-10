/**
 *    Name:        main.c
 *    Description: OutRunners Amiga Maker: the Amiga port's sound banks (pcm22.bin and music.ima), made on the
 *                 player's computer from the player's own ROM set
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 *    Usage: OutRunners Amiga Maker [orunners.zip [OUTPUT]]
 *
 *    The ROM set is orunners.zip beside the tool unless another is given (or dropped on it); OUTPUT is the
 *    folder 'assets' beside it unless given. Into OUTPUT it writes the game's assets as the game's first run
 *    does (runtime/src/extract.c), then sound/pcm22.bin (ports/amiga/prepare_pcm22.py's bank) and
 *    sound/music.ima (ports/amiga/prepare_music.py's), the same bytes those scripts make, without Python or
 *    FFmpeg: the radio's songs are rendered by the sound board one at a time, each by the tool run again
 *    (its board's state is a process's), and packed in 1,024-byte stereo IMA ADPCM blocks as FFmpeg's
 *    adpcm_ima_wav encoder packs them. Copy OUTPUT/sound/music.ima and OUTPUT/sound/pcm22.bin into the Amiga's
 *    assets/sound (or the whole folder in place of assets). Nothing it writes may be shared: it is the
 *    player's ROM set's.
 */
#include "game/data.h"
#include "game/extract.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#define PCM22_MAGIC   "ORPCM22\1"
#define MUSIC_MAGIC   "ORMUSIC\1"
#define BLOCK         1024u        /* bytes of an IMA block */
#define FRAMES        1017u        /* stereo samples a block holds */
#define PATH_SIZE     1200

int amiga_render_music(const char *assets, int command, const char *output, unsigned long long *length,
	long long *loop);

/* pcm_samples.txt (the samples' places and names only), from the build */
extern const char amiga_pcm_samples[];

static int waits;

static int finish(int code)
{
	if (waits)
	{
		printf("\nPress Enter to close.\n");
		(void)getchar();
	}
	return code;
}

/* The folder of 'path' (with its separator), or "" */
static void folder_of(const char *path, char *out, size_t size)
{
	const char *slash = strrchr(path, '/'), *back = strrchr(path, '\\');

	if (back > slash)
		slash = back;
	snprintf(out, size, "%.*s", slash ? (int)(slash - path + 1) : 0, path);
}

/* ---- pcm22.bin: the MultiPCM's samples at half the rate, signed (prepare_pcm22.py) ---- */

/* The 31-tap Blackman-windowed low-pass, cutoff 10 kHz at 44.1 kHz, normalised: the doubles
   prepare_pcm22.py's coefficients() makes, here so that every machine's libm gives the same bank */
static const double taps[31] = {
	-0x1.93ed581060d86p-63, 0x1.544dfba38de26p-14, -0x1.14fb6e35fb31fp-13, -0x1.130aee2ab9077p-10,
	0x1.4d25f4bfa6332p-14, 0x1.0d8eda2129f76p-8, 0x1.d831dab84c4e9p-10, -0x1.5b4ad3d12d579p-7,
	-0x1.32282a8bfe99ep-7, 0x1.5479e7b5d7cap-6, 0x1.e99e13dfc6a7cp-6, -0x1.0c4aba7deeed2p-5,
	-0x1.4e3dc265ea534p-4, 0x1.5d46b69d94622p-5, 0x1.3cbfc0a0e7d59p-2, 0x1.d06edd0fb7b42p-2,
	0x1.3cbfc0a0e7d59p-2, 0x1.5d46b69d94621p-5, -0x1.4e3dc265ea534p-4, -0x1.0c4aba7deeed5p-5,
	0x1.e99e13dfc6a81p-6, 0x1.5479e7b5d7ca1p-6, -0x1.32282a8bfe9a5p-7, -0x1.5b4ad3d12d57ep-7,
	0x1.d831dab84c4edp-10, 0x1.0d8eda2129f76p-8, 0x1.4d25f4bfa632dp-14, -0x1.130aee2ab907ap-10,
	-0x1.14fb6e35fb311p-13, 0x1.544dfba38de4fp-14, -0x1.93ed581060d86p-63
};
static const double off_road_gain = 0x1.0137987dd704cp-2;    /* (10 ** (-12 / 20): -12 dB) */

/* A sample of the chip's 4 MB (its signed bytes as the WAV's unsigned, + 128) into the bank: every other
   byte from its first even place, low-passed, as prepare_pcm22.py's convert() makes them */
static void half_rate(uint8_t *bank, const uint8_t *pcm, uint32_t address, uint32_t size, double gain)
{
	uint32_t at = (address + 1) / 2;

	for (uint32_t index = address & 1; index < size; index += 2, at++)
	{
		double filtered = 0, value;

		for (int tap = 0; tap < 31; tap++)
		{
			const int64_t from = (int64_t)index + tap - 15;
			const uint32_t place = from < 0 ? 0 : from >= (int64_t)size ? size - 1 : (uint32_t)from;

			filtered += taps[tap] * (double)(pcm[address + place] ^ 0x80);
		}
		value = rint((filtered - 128) * gain);    /* (half to even, as Python's round) */
		bank[at] = (uint8_t)(value < -128 ? -128 : value > 127 ? 127 : (int)value);
	}
}

static const char *write_pcm22(const char *assets)
{
	static uint8_t bank[GAME_PCM_SIZE / 2];
	char path[PATH_SIZE], line[512];
	const char *cursor = amiga_pcm_samples;
	FILE *file;
	int written;

	/* (each sample filtered on its own: the named samples of pcm_samples.txt, not the extraction's two runs) */
	memset(bank, 0xFF, sizeof(bank));
	while (*cursor)
	{
		const size_t length = strcspn(cursor, "\n");
		char first[64], second[64], name[400];
		uint32_t address, size;

		snprintf(line, sizeof(line), "%.*s", (int)length, cursor);
		cursor += length + (cursor[length] != 0);
		if (strchr(line, '#'))
			*strchr(line, '#') = 0;
		if (sscanf(line, "%63s %63s %399s", first, second, name) != 3 || !strcmp(first, "page") || !strcmp(first, "uses"))
			continue;
		address = (uint32_t)strtoul(first, NULL, 16);
		size = (uint32_t)strtoul(second, NULL, 16);
		if (!size || address >= GAME_PCM_SIZE || size > GAME_PCM_SIZE - address)
			return "pcm_samples.txt names a sample outside the chip";
		half_rate(bank, game_pcm, address, size, strcmp(name, "tyres/off_road") ? 1.0 : off_road_gain);
	}
	snprintf(path, sizeof(path), "%s/sound/pcm22.bin", assets);
	if (!(file = fopen(path, "wb")))
		return "sound/pcm22.bin cannot be written";
	written = fwrite(PCM22_MAGIC, 1, 8, file) == 8 && fwrite(bank, 1, sizeof(bank), file) == sizeof(bank);
	if (fclose(file) != 0 || !written)
		return "sound/pcm22.bin cannot be written";
	return NULL;
}

/* ---- music.ima: the radio's songs in stereo IMA ADPCM (prepare_music.py) ---- */

static const int step_table[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
	107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
	876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
	4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
	22385, 24623, 27086, 29794, 32767
};
static const int index_table[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
static const int difference[16] = { 1, 3, 5, 7, 9, 11, 13, 15, -1, -3, -5, -7, -9, -11, -13, -15 };

typedef struct
{
	int previous, index;
} ima_channel;

/* A sample's nibble, as FFmpeg's adpcm_ima_compress_sample chooses it */
static unsigned ima_nibble(ima_channel *channel, int sample)
{
	const int delta = sample - channel->previous, step = step_table[channel->index];
	const int magnitude = abs(delta) * 4 / step;
	const unsigned nibble = (unsigned)(magnitude > 7 ? 7 : magnitude) + (delta < 0 ? 8u : 0u);

	channel->previous += step * difference[nibble] / 8;
	channel->previous = channel->previous < -32768 ? -32768 : channel->previous > 32767 ? 32767 : channel->previous;
	channel->index += index_table[nibble];
	channel->index = channel->index < 0 ? 0 : channel->index > 88 ? 88 : channel->index;
	return nibble;
}

/* A block of FRAMES stereo samples: each channel's head (its first sample and its step index), then 4 bytes
   of the left channel's next 8 samples and 4 of the right's, low nibble first (FFmpeg's adpcm_ima_wav) */
static void ima_block(ima_channel *channels, const int16_t *frames, uint8_t *out)
{
	for (int side = 0; side < 2; side++)
	{
		channels[side].previous = frames[side];
		out[side * 4] = (uint8_t)frames[side];
		out[side * 4 + 1] = (uint8_t)((uint16_t)frames[side] >> 8);
		out[side * 4 + 2] = (uint8_t)channels[side].index;
		out[side * 4 + 3] = 0;
	}
	for (unsigned group = 0, at = 8; group < (FRAMES - 1) / 8; group++)
		for (int side = 0; side < 2; side++)
			for (unsigned pair = 0; pair < 4; pair++)
			{
				const int16_t *frame = &frames[(1 + group * 8 + pair * 2) * 2 + side];
				const unsigned low = ima_nibble(&channels[side], frame[0]);

				out[at++] = (uint8_t)(low | ima_nibble(&channels[side], frame[2]) << 4);
			}
}

/* 'raw' (16-bit stereo, 'samples' of them) packed into 'bank': the blocks it fills, the last with silence
   after the song, as FFmpeg pads its last frame */
static int pack_song(FILE *raw, unsigned long long samples, FILE *bank)
{
	ima_channel channels[2] = { { 0, 0 }, { 0, 0 } };
	int16_t frames[FRAMES * 2];
	uint8_t bytes[FRAMES * 4], block[BLOCK];

	for (unsigned long long done = 0; done < samples; done += FRAMES)
	{
		const size_t count = samples - done < FRAMES ? (size_t)(samples - done) : FRAMES;

		if (fread(bytes, 4, count, raw) != count)
			return 0;
		for (size_t index = 0; index < FRAMES * 2; index++)
			frames[index] = index < count * 2 ? (int16_t)(bytes[index * 2] | bytes[index * 2 + 1] << 8) : 0;
		ima_block(channels, frames, block);
		if (fwrite(block, 1, BLOCK, bank) != BLOCK)
			return 0;
	}
	return 1;
}

static void put_big32(uint8_t *out, uint32_t value)
{
	out[0] = (uint8_t)(value >> 24);
	out[1] = (uint8_t)(value >> 16);
	out[2] = (uint8_t)(value >> 8);
	out[3] = (uint8_t)value;
}

/* The tool run again to render one command into 'raw', its length and loop in 'facts' */
static int render(const char *tool, const char *assets, int command, const char *raw, const char *facts)
{
	char number[16];

	snprintf(number, sizeof(number), "%d", command);
#ifdef _WIN32
	{
		/* (the C library joins the arguments with spaces: each one quoted) */
		const char *parts[6] = { tool, "--render", assets, number, raw, facts };
		char quoted[6][PATH_SIZE + 2];
		const char *arguments[7];

		for (int index = 0; index < 6; index++)
		{
			snprintf(quoted[index], sizeof(quoted[index]), "\"%s\"", parts[index]);
			arguments[index] = quoted[index];
		}
		arguments[6] = NULL;
		return _spawnv(_P_WAIT, tool, arguments) == 0;
	}
#else
	{
		const pid_t child = fork();
		int status;

		if (child == 0)
		{
			execl(tool, tool, "--render", assets, number, raw, facts, (char *)NULL);
			_exit(127);
		}
		return child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
	}
#endif
}

static const char *write_music(const char *tool, const char *assets)
{
	static const int commands[] = {
		1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
		0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF,
		0xF0, 0xF1, 0xF2, 0xF3, 0xF4
	};
	enum { COMMANDS = sizeof(commands) / sizeof(commands[0]) };
	uint8_t table[COMMANDS * 12];
	char path[PATH_SIZE], temporary[PATH_SIZE], raw_path[PATH_SIZE], facts_path[PATH_SIZE];
	FILE *bank;

	snprintf(path, sizeof(path), "%s/sound/music.ima", assets);
	snprintf(temporary, sizeof(temporary), "%s/sound/music.tmp", assets);
	snprintf(raw_path, sizeof(raw_path), "%s/sound/track.s16le", assets);
	snprintf(facts_path, sizeof(facts_path), "%s/sound/track.txt", assets);
	memset(table, 0, sizeof(table));
	if (!(bank = fopen(temporary, "wb")) || fwrite(MUSIC_MAGIC, 1, 8, bank) != 8 || fwrite(table, 1, sizeof(table), bank) != sizeof(table))
	{
		if (bank)
			fclose(bank);
		return "sound/music.ima cannot be written";
	}
	for (int index = 0; index < COMMANDS; index++)
	{
		unsigned long long samples = 0;
		long long loop = -1;
		FILE *facts, *raw;
		long at;
		int read;

		if (commands[index] == 17)    /* (another command for Splash Wave: its entry) */
		{
			memcpy(&table[index * 12], &table[2 * 12], 12);
			continue;
		}
		printf("Song %2d of %d (command %02X)...", index + 1, COMMANDS, commands[index]);
		fflush(stdout);
		remove(facts_path);
		if (!render(tool, assets, commands[index], raw_path, facts_path) || !(facts = fopen(facts_path, "r")))
		{
			fclose(bank);
			remove(temporary);
			return "the sound board did not render a song";
		}
		read = fscanf(facts, "%llu %lld", &samples, &loop) == 2;
		fclose(facts);
		if (!read || !samples || loop < -1 || loop >= (long long)samples || !(raw = fopen(raw_path, "rb")))
		{
			fclose(bank);
			remove(temporary);
			return "the sound board rendered a song wrongly";
		}
		at = ftell(bank);
		put_big32(&table[index * 12], (uint32_t)at);
		put_big32(&table[index * 12 + 4], (uint32_t)samples);
		put_big32(&table[index * 12 + 8], (uint32_t)loop);
		read = pack_song(raw, samples, bank);
		fclose(raw);
		if (!read)
		{
			fclose(bank);
			remove(temporary);
			return "sound/music.ima cannot be written";
		}
		printf(" %.1f seconds\n", (double)samples / 22050.0);
	}
	remove(raw_path);
	remove(facts_path);
	if (fseek(bank, 8, SEEK_SET) != 0 || fwrite(table, 1, sizeof(table), bank) != sizeof(table) || fclose(bank) != 0)
	{
		remove(temporary);
		return "sound/music.ima cannot be written";
	}
	remove(path);
	if (rename(temporary, path) != 0)
		return "sound/music.ima cannot be written";
	return NULL;
}

/* ---- the tool ---- */

int main(int argc, char **argv)
{
	char tool[PATH_SIZE], here[PATH_SIZE], zip[PATH_SIZE], assets[PATH_SIZE];
	const char *wrong;

	if (argc == 6 && !strcmp(argv[1], "--render"))
	{
		/* (a song, in a process of its own) */
		unsigned long long length;
		long long loop;
		FILE *facts;

		if (amiga_render_music(argv[2], atoi(argv[3]), argv[4], &length, &loop) != 0 || !(facts = fopen(argv[5], "w")))
			return 1;
		fprintf(facts, "%llu %lld\n", length, loop);
		return fclose(facts) != 0;
	}
	waits = argc < 3;
#ifdef _WIN32
	if (!GetModuleFileNameA(NULL, tool, sizeof(tool)) || GetLastError() == ERROR_INSUFFICIENT_BUFFER)
#endif
		snprintf(tool, sizeof(tool), "%s", argv[0]);
	folder_of(tool, here, sizeof(here));
	snprintf(zip, sizeof(zip), argc > 1 ? "%s" : "%sorunners.zip", argc > 1 ? argv[1] : here);
	snprintf(assets, sizeof(assets), argc > 2 ? "%s" : "%sassets", argc > 2 ? argv[2] : here);
	printf("OutRunners Amiga Maker\nROM set: %s\nInto:    %s\n\n", zip, assets);
	printf("Taking the assets out of the ROM set...\n");
	if ((wrong = game_assets_extract(zip, assets)) != NULL)
	{
		printf("%s: %s\n", zip, wrong);
		return finish(1);
	}
	printf("Making sound/pcm22.bin...\n");
	if ((wrong = write_pcm22(assets)) != NULL)
	{
		printf("%s\n", wrong);
		return finish(1);
	}
	printf("Rendering the radio's songs into sound/music.ima (this takes a while)...\n");
	if ((wrong = write_music(tool, assets)) != NULL)
	{
		printf("%s\n", wrong);
		return finish(1);
	}
	printf("\nDone. Copy %s/sound/music.ima and pcm22.bin into the Amiga's assets/sound.\n", assets);
	return finish(0);
}
