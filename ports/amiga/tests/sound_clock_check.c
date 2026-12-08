/* The real-time sound clock (main-m10.c's sound_pump) moves the sound board on one emulated frame at a
   time, at the frames' starts, wherever the game is; in step with the game the board also moves on at the
   game's own events inside each frame. This runs the sound board alone, on the Amiga's setup (the PCM22
   bank, mono effects, joined sides), with the same sound commands at the same sound times, both ways, and
   compares every sample: the samples depend on the commands and when they arrive, not on how the time
   between is cut up.
   Usage: sound_clock_check ASSETS */
#include "game/assets.h"
#include "sound/chips.h"
#include "s32/machine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FRAMES = 60 * 60 * 3 };

/* commands for the sound program's mailbox, and the frame each goes in at */
static const struct { unsigned frame; uint16_t address; uint8_t value; } commands[] = {
	{ 30, 0xe700, 1 }, { 400, 0xe700, 5 }, { 900, 0xe700, 0xe3 }, { 1500, 0xe700, 12 },
	{ 2200, 0xe700, 0x13 }, { 2900, 0xe700, 7 }, { 3600, 0xe700, 0xf0 }, { 4300, 0xe700, 3 },
	{ 5000, 0xe700, 0 }, { 5600, 0xe700, 9 }, { 6400, 0xe700, 0xe8 }, { 7200, 0xe700, 18 },
	{ 8000, 0xe700, 2 }, { 9000, 0xe700, 0x1d }, { 10000, 0xe700, 11 },
};

static unsigned long sounding;

static uint64_t run(int8_t *bank, int way, unsigned long *samples)
{
	s32_init(NULL);
	s32_board.sound_at = assets_sound_data;
	s32_board.sound_byte_at = assets_sound_byte;
	s32_board.pcm_at = assets_pcm_byte;
	sound_chips_attach_pcm22(bank);
	sound_chips_mono_effects();
	sound_cpu_attach();
	sound_chips_join_sides(true);
	s32_board.sound_reset_changed(false);
	void (*time_passes)(uint64_t) = s32_board.time_passes;
	uint64_t hash = 0xcbf29ce484222325ull;
	size_t next = 0;
	*samples = 0;
	unsigned seed = 1;
	for (unsigned frame = 0; frame < FRAMES; frame++)
	{
		while (next < sizeof commands / sizeof commands[0] && commands[next].frame == frame)
		{
			s32_z80_write(commands[next].address, commands[next].value);
			next++;
		}
		const uint64_t start = s32_frame_start(frame), end = s32_frame_start(frame + 1);
		if (way == 1)
		{
			/* in step with a game: the board's events inside the frame move the sound program on too */
			time_passes(s32_line_start(frame, S32_VISIBLE_LINES));
			seed = seed * 1103515245u + 12345u;
			time_passes(start + (end - start) * (seed >> 16 & 1023) / 1024);
		}
		time_passes(end);
		sound_chips_end_frame(end);
		size_t count;
		const int32_t *mix = sound_chips_wide_mix(&count);
		for (size_t i = 0; i < count; i++)
		{
			hash = (hash ^ (uint32_t)mix[i]) * 0x100000001b3ull;
			++*samples;
			if (mix[i]) ++sounding;
		}
	}
	return hash;
}

int main(int argc, char **argv)
{
	if (argc != 2) { fputs("Usage: sound_clock_check ASSETS\n", stderr); return 2; }
	const char *error = assets_load(argv[1]);
	if (error) { fprintf(stderr, "%s\n", error); return 2; }
	int8_t *bank = assets_load_pcm22(argv[1]);
	if (!bank) { fputs("No PCM22 bank\n", stderr); return 2; }
	unsigned long a, b;
	const uint64_t frames_only = run(bank, 0, &a);
	const uint64_t with_events = run(bank, 1, &b);
	printf("sound clock: %u frames, %lu and %lu effects samples (%lu not silent, both runs), %s\n", FRAMES, a, b, sounding / 2,
		frames_only == with_events && a == b ? "identical" : "DIFFERENT");
	return frames_only != with_events || a != b;
}
