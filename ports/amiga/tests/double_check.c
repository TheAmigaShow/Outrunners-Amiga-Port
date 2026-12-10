/* Host check of the Amiga renderer's 2x2 (frame_double) against its 1x1: the game runs a control script
   with the player's assets, and every frame is drawn twice, at 1x1 and at 2x2, into the packed output
   (RGB565 as RTG's, or the 8-bit pens of AGA). Where the direct path drew a frame, its 2x2 has to be the
   1x1's even pixels of the even rows, doubled (16-bit) or packed 160 to a row (8-bit), exactly. It also
   writes a hash of each frame's 1x1 and 2x2, so that two builds of the renderer compare frame by frame.
   Build from the repository root with the game's sources (see the commit that added it), then:
     double_check ASSETS SCRIPT 565|332 HASHES-FILE */
#ifndef VIDEO_SOURCE
#define VIDEO_SOURCE "../video.c"
#endif
#include VIDEO_SOURCE
#include "../scenery.h"
#include "game/assets.h"
#include "s32/program.h"
#include "s32/script.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static s32_script *script;
static uint64_t wanted;
static bool rgb565;
static uint8_t output[320 * 224 * 2 + 64], single[320 * 224 * 2], doubled[320 * 224 * 2], expected[320 * 224 * 2];
static FILE *hashes;
#ifdef HAVE_DIRECT_COUNT
static unsigned long long single_paths[32];
#endif
static unsigned long frames, compared, mismatched, first_mismatch = ~0ul;

static uint64_t hash_of(const uint8_t *bytes, size_t size)
{
	uint64_t hash = 0xcbf29ce484222325ull;
	for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * 0x100000001b3ull;
	return hash;
}

static void controls(void)
{
	s32_script_apply(script, s32_board.frame);
}

static void shown(void)
{
	const size_t bytes = rgb565 ? 320 * 224 * 2 : 320 * 224;
	const size_t doubled_bytes = rgb565 ? bytes : 160 * 112;

#ifdef HAVE_DIRECT_COUNT
	unsigned long before[32];
	memcpy(before, video_check_paths, sizeof before);
	const unsigned long faded_before = video_check_faded;
#endif
	/* DOUBLE_ONLY=1 or 2: draw each frame at 1x1 only, or at 2x2 only (the other's hash is of zeros), so
	   that what the renderer keeps from one frame to the next is used as in the game */
	const char *only = getenv("DOUBLE_ONLY");
	memset(single, 0, bytes);
	memset(doubled, 0, doubled_bytes);
	if (!only || *only != '2')
	{
		requested_double = false;
		s32_video_draw_frame();
		memcpy(single, output, bytes);
	}
#ifdef HAVE_DIRECT_COUNT
	for (int i = 0; i < 32; i++) single_paths[i] += video_check_paths[i] - before[i];
	const unsigned long direct_before = video_check_direct;
#endif
	if (!only || *only != '1')
	{
		requested_double = true;
		s32_video_draw_frame();
		memcpy(doubled, output, doubled_bytes);
	}
	fprintf(hashes, "%lu %016" PRIx64 " %016" PRIx64, frames, hash_of(single, bytes), hash_of(doubled, doubled_bytes));
#ifdef HAVE_DIRECT_COUNT
	if (video_check_faded != faded_before) fputs(" faded", hashes);    /* (the direct path drew a fade) */
#endif
	fputc('\n', hashes);
	/* DOUBLE_FRAMES: the 1x1 frames of a list of frame numbers, one after another, to DOUBLE_FRAMES_OUT */
	static unsigned char *listed;
	static FILE *listed_out;
	if (!listed && getenv("DOUBLE_FRAMES") && (listed = calloc(1 << 20, 1)))
	{
		FILE *list = fopen(getenv("DOUBLE_FRAMES"), "r");
		unsigned long number;
		while (list && fscanf(list, "%lu", &number) == 1)
			if (number < (1 << 20)) listed[number] = 1;
		if (list) fclose(list);
		listed_out = fopen(getenv("DOUBLE_FRAMES_OUT"), "wb");
	}
	if (listed && listed_out && frames < (1 << 20) && listed[frames])
		fwrite(single, 1, bytes, listed_out);
	if (getenv("DOUBLE_DUMP") && frames % 500 == 0)
	{
		char name[512];
		snprintf(name, sizeof name, "%s/%06lu.raw", getenv("DOUBLE_DUMP"), frames);
		FILE *dump = fopen(name, "wb");
		if (dump) { fwrite(doubled, 1, doubled_bytes, dump); fclose(dump); }
	}
#ifdef HAVE_DIRECT_COUNT
	if (video_check_direct != direct_before && frame_double && !only)
	{
		for (int y = 0; y < 224; y += 2)
			for (int x = 0; x < 320; x += 2)
				if (rgb565)
				{
					const uint16_t pen = ((const uint16_t *)single)[320 * y + x];
					uint16_t *e = (uint16_t *)expected;
					e[320 * y + x] = e[320 * y + x + 1] = e[320 * (y + 1) + x] = e[320 * (y + 1) + x + 1] = pen;
				}
				else
					expected[160 * (y >> 1) + (x >> 1)] = single[320 * y + x];
		compared++;
		if (memcmp(expected, doubled, doubled_bytes))
		{
			if (first_mismatch == ~0ul) first_mismatch = frames;
			mismatched++;
		}
	}
#endif
	frames++;
	if (program_frames() + 1 >= wanted)
		program_stop();
}

static void frame_done(void)
{
	if (program_frames() >= wanted)
		program_stop();
}

#ifdef HAVE_DIRECT_COUNT
static void no_pump(void) {}    /* (DOUBLE_PUMP: draw as with the real-time sound clock, in bands) */
#endif

int main(int argc, char **argv)
{
#ifdef HAVE_DIRECT_COUNT
	if (getenv("DOUBLE_PUMP")) s32_video_pump = no_pump;
	if (getenv("EXACT_FADES")) s32_video_exact_fades(true);    /* (a fade by the general mixer, as before) */
#endif
#ifdef HAVE_SWAPPED
	if (getenv("MENU_MIXER")) s32_video_menu_direct(false);    /* (menus by the general mixer, as before) */
	if (getenv("SIMPLE_SPRITES")) s32_video_simple_sprites(true);    /* (every frame, not only racing) */
#endif
#ifdef HAVE_FRAME_STATE
	if (getenv("NO_FRAME_STATE")) program_frame_state = 0;    /* (as the Amiga runs: no copy of the variables each frame) */
#endif
#ifdef HAVE_OLD_ROWS
	if (getenv("OLD_ROWS")) old_rows = true;    /* (OLDROWS: the rows as PROF12 drew them) */
	if (getenv("OLD_DRAW")) old_draw = true;    /* (OLDDRAW: sprite rows and road runs as in PROF20) */
	if (getenv("OLD_SKY")) old_sky = true;    /* (OLDSKY: the scenery from its tiles every time) */
	if (getenv("OLD_GAME")) program_old_game = 1;    /* (OLDGAME: PROF15's ROM copies and string moves) */
#endif
	if (argc != 5)
	{
		fputs("Usage: double_check ASSETS SCRIPT 565|332 HASHES-FILE\n", stderr);
		return 2;
	}
	const char *problem = assets_load(argv[1]);
	if (problem)
	{
		fprintf(stderr, "%s\n", problem);
		return 2;
	}
	char message[256];
	if (!(script = s32_script_load(argv[2], message, sizeof message)))
	{
		fprintf(stderr, "%s\n", message);
		return 2;
	}
	wanted = s32_script_frames(script);
	rgb565 = strcmp(argv[3], "332") != 0;
	if (!(hashes = fopen(argv[4], "w")))
		return 2;

	s32_board.program_at = data_byte_at;
	s32_board.irq_changed = program_irq_line;
	s32_board.controls_update = controls;
	s32_board.frame_timing = true;
	s32_init(NULL);
	s32_video_init_graphics(assets_graphics());
	s32_video_set_scenery_filter(roadside_frame);
	s32_video_pair_scenery_rows(true);
	s32_video_defer_sprites(true);
	s32_video_show_screens(1);
	s32_video_set_output(output, rgb565 ? S32_RGB565 : S32_RGB332, false);
	s32_board.frame_shown = shown;
	program_reset();
	program_frame_done = frame_done;
	program_run();
	fclose(hashes);
	printf("%lu frames drawn at 1x1 and 2x2 (%s)", frames, rgb565 ? "RGB565" : "8-bit");
#ifdef HAVE_DIRECT_COUNT
	printf("; %lu 2x2 frames by the direct path (%lu in a fade), %lu of them not the 1x1's pixels", compared,
		video_check_faded / 2, mismatched);
	if (mismatched) printf(" (the first at frame %lu)", first_mismatch);
#endif
#ifdef HAVE_SWAPPED
	printf("; %lu draws with the scenery above the road", video_check_swapped);
#endif
#ifdef HAVE_DIRECT_COUNT
	if (getenv("DOUBLE_PATHS"))
		for (int i = 0; i < 32; i++) if (single_paths[i]) printf("\npath %d: %llu pixels, %.1f a frame", i, single_paths[i], (double)single_paths[i] / frames);
#endif
	putchar('\n');
	return mismatched != 0;
}
