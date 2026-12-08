/* Host check and timing of the sound board while the game runs a control script, on the Amiga's setup
   (the PCM22 bank, mono effects, joined sides): every frame's effects samples and the sound program's
   RAM go into a hash, so that two builds of the sound side compare sample for sample, and the host time
   the sound side takes is printed. Windows hosts (QueryPerformanceCounter).
   Usage: sound_cost_check ASSETS SCRIPT HASHES-FILE */
#include "game/assets.h"
#include "sound/chips.h"
#include "s32/machine.h"
#include "s32/program.h"
#include "s32/script.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>


static s32_script *script;
static uint64_t wanted, all_hash = 0xcbf29ce484222325ull;
static FILE *hashes;
static unsigned long frames, sounding;
static void (*sound_time)(uint64_t);
static LONGLONG sound_ticks, frame_ticks;

static LONGLONG now(void)
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

static void timed_sound(uint64_t until)
{
	const LONGLONG start = now();
	sound_time(until);
	sound_ticks += now() - start;
}

static void controls(void)
{
	s32_script_apply(script, s32_board.frame);
}

static void frame_done(void)
{
	const LONGLONG start = now();
	sound_chips_end_frame(s32_board.cycles);
	frame_ticks += now() - start;
	size_t count;
	const int32_t *mix = sound_chips_wide_mix(&count);
	uint64_t hash = 0xcbf29ce484222325ull;
	for (size_t i = 0; i < count; i++)
	{
		hash = (hash ^ (uint32_t)mix[i]) * 0x100000001b3ull;
		all_hash = (all_hash ^ (uint32_t)mix[i]) * 0x100000001b3ull;
		if (mix[i]) sounding++;
	}
	/* (then the host microseconds of this frame: sound program and chips, frame end, everything) */
	static LONGLONG last_sound, last_frame, last_now;
	const LONGLONG at = now();
	LARGE_INTEGER f;
	QueryPerformanceFrequency(&f);
	const double us = 1e6 / (double)f.QuadPart;
	fprintf(hashes, "%lu %zu %016" PRIx64 " %016" PRIx64 " %.0f %.0f %.0f\n", frames, count, hash, sound_board_state_hash(),
		(double)(sound_ticks - last_sound) * us, (double)(frame_ticks - last_frame) * us, last_now ? (double)(at - last_now) * us : 0.0);
	last_sound = sound_ticks;
	last_frame = frame_ticks;
	last_now = at;
	frames++;
	if (program_frames() >= wanted)
		program_stop();
}

int main(int argc, char **argv)
{
	if (argc != 4)
	{
		fputs("Usage: sound_cost_check ASSETS SCRIPT HASHES-FILE\n", stderr);
		return 2;
	}
	const char *problem = assets_load(argv[1]);
	if (problem) { fprintf(stderr, "%s\n", problem); return 2; }
	int8_t *bank = assets_load_pcm22(argv[1]);
	if (!bank) { fputs("No PCM22 bank\n", stderr); return 2; }
	char message[256];
	if (!(script = s32_script_load(argv[2], message, sizeof message))) { fprintf(stderr, "%s\n", message); return 2; }
	wanted = s32_script_frames(script);
	if (!(hashes = fopen(argv[3], "w"))) return 2;

	s32_board.program_at = data_byte_at;
	s32_board.irq_changed = program_irq_line;
	s32_board.controls_update = controls;
	s32_board.frame_timing = true;
	s32_init(NULL);
	s32_board.sound_at = assets_sound_data;
	s32_board.sound_byte_at = assets_sound_byte;
	s32_board.pcm_at = assets_pcm_byte;
	sound_chips_attach_pcm22(bank);
	sound_chips_mono_effects();
	sound_cpu_attach();
	sound_chips_join_sides(true);
	sound_time = s32_board.time_passes;
	s32_board.time_passes = timed_sound;
	program_reset();
	program_frame_done = frame_done;
	const LONGLONG start = now();
	program_run();
	const LONGLONG total = now() - start;
	fclose(hashes);
	LARGE_INTEGER f;
	QueryPerformanceFrequency(&f);
	const double ms = 1000.0 / (double)f.QuadPart;
	const double n = frames ? frames : 1;
	printf("%lu frames, effects hash %016" PRIx64 ", %lu samples not silent\n", frames, all_hash, sounding);
	printf("host ms a frame: all %.3f, sound program and chips %.3f, frame end (chips and mix) %.3f\n",
		total * ms / n, sound_ticks * ms / n, frame_ticks * ms / n);
	return 0;
}
