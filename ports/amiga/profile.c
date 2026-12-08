/*
 * The profiling build (OR060-PROF): where each game tick's time goes, in the parts of s32/profile.h, timed with
 * the EClock. Each part is charged the time from one switch to the next. The audio task (music.c) runs above the
 * game task's priority, so its time would land in whichever part it interrupted: it adds up its own, and each
 * switch takes what it added since the last one out of the part it was charged to. The windows and totals stay
 * in RAM while the game runs (no file writes during play) and are printed when it ends.
 */
#include "backend.h"
#include "s32/machine.h"
#include "s32/profile.h"

#include <devices/timer.h>
#include <proto/timer.h>
#include <stdio.h>
#include <string.h>

extern struct Device *TimerBase;

enum { WINDOW_TICKS = 300, WINDOWS = 512, SCENES = 5, PARTS = S32_PROFILE_PARTS };

static const char *const part_names[PARTS] = {
	"game", "sound program", "sound chips", "effects mix", "tiles", "mixer", "sprite erase", "sprite draw",
	"present", "wait"
};
static const char *const part_keys[PARTS] = {
	"game", "z80", "chips", "effects", "tiles", "mixer", "spr_erase", "spr_draw", "present", "wait"
};

typedef struct
{
	uint32_t ticks, drawn, presented, doubled, half, elapsed, audio, switches;
	uint32_t undrawn, undrawn_work;
	uint32_t part[PARTS];
	uint32_t scene_ticks[SCENES];
} window;

typedef struct
{
	uint64_t ticks, drawn, presented, doubled, elapsed, audio, undrawn, undrawn_work;
	uint64_t part[PARTS];
} totals;

static bool running;
static int current = S32_PROFILE_GAME;
static uint32_t last, last_audio, tick_start, clock_hz;
static uint32_t tick_part[PARTS], tick_audio, tick_switches;
static volatile uint32_t audio_spent;
static window windows[WINDOWS], open_window;
static unsigned window_count;
static uint64_t lost_windows;
static totals scene_totals[SCENES], all;
static double read_cost_us;
static uint64_t all_switches;

static uint32_t clock_now(void)
{
	struct EClockVal value;
	ReadEClock(&value);
	return value.ev_lo;
}

static void charge(void)
{
	const uint32_t now = clock_now(), audio = audio_spent;
	uint32_t spent = now - last, taken = audio - last_audio;
	if (taken > spent) taken = spent;
	tick_part[current] += spent - taken;
	tick_audio += taken;
	tick_switches++;
	last = now;
	last_audio = audio;
}

int s32_profile_enter(int part)
{
	const int previous = current;
	if (running) charge();
	current = part;
	return previous;
}

void s32_profile_leave(int previous)
{
	if (running) charge();
	current = previous;
}

uint32_t amiga_profile_audio_start(void)
{
	return running ? clock_now() : 0;
}

void amiga_profile_audio_end(uint32_t start)
{
	if (running) audio_spent += clock_now() - start;
}

void amiga_profile_start(void)
{
	struct EClockVal value;
	clock_hz = ReadEClock(&value);
	/* what one timing read costs, for the overhead line */
	const uint32_t before = value.ev_lo;
	uint32_t after = before;
	for (int i = 0; i < 1000; i++) after = clock_now();
	read_cost_us = (double)(after - before) * 1000.0 / clock_hz;
	current = S32_PROFILE_GAME;
	memset(tick_part, 0, sizeof tick_part);
	tick_audio = tick_switches = 0;
	last = tick_start = clock_now();
	last_audio = audio_spent;
	running = true;
}

static void add_totals(totals *to, uint32_t elapsed, bool drawn, bool presented, bool doubled, uint32_t work)
{
	to->ticks++;
	to->drawn += drawn;
	to->presented += presented;
	to->doubled += doubled;
	to->elapsed += elapsed;
	to->audio += tick_audio;
	if (!drawn)
	{
		to->undrawn++;
		to->undrawn_work += work;
	}
	for (int p = 0; p < PARTS; p++) to->part[p] += tick_part[p];
}

/* At the end of each game tick, after its pacing: 'drawn' when the frame was drawn, 'presented' when it reached
   the screen, 'doubled' when it was drawn at 2x2 */
void amiga_profile_tick(bool drawn, bool presented, bool doubled, bool half, unsigned scene)
{
	if (!running) return;
	charge();
	tick_switches--;    /* (this read is the tick's end, not a switch) */
	const uint32_t elapsed = last - tick_start;
	uint32_t work = 0;
	for (int p = 0; p < PARTS; p++)
		if (p != S32_PROFILE_WAIT) work += tick_part[p];
	if (scene >= SCENES) scene = 0;

	window *w = &open_window;
	w->ticks++;
	w->drawn += drawn;
	w->presented += presented;
	w->doubled += drawn && doubled;
	w->half += half;
	w->elapsed += elapsed;
	w->audio += tick_audio;
	w->switches += tick_switches;
	all_switches += tick_switches;
	if (!drawn)
	{
		w->undrawn++;
		w->undrawn_work += work;
	}
	for (int p = 0; p < PARTS; p++) w->part[p] += tick_part[p];
	w->scene_ticks[scene]++;
	add_totals(&scene_totals[scene], elapsed, drawn, presented, drawn && doubled, work);
	add_totals(&all, elapsed, drawn, presented, drawn && doubled, work);
	if (w->ticks == WINDOW_TICKS)
	{
		if (window_count < WINDOWS) windows[window_count++] = *w;
		else lost_windows++;
		memset(w, 0, sizeof *w);
	}
	memset(tick_part, 0, sizeof tick_part);
	tick_audio = tick_switches = 0;
	tick_start = last;
}

static double ms(uint64_t clocks, uint64_t ticks)
{
	return ticks ? 1000.0 * (double)clocks / clock_hz / (double)ticks : 0.0;
}

static const char *pixels_of(uint32_t doubled, uint32_t drawn)
{
	if (!drawn) return "none drawn";
	if (!doubled) return "1x1";
	if (doubled == drawn) return "2x2";
	return "mixed 1x1/2x2";
}

static void print_window(unsigned number, const window *w, const char *const *scene_names)
{
	unsigned scene = 0;
	for (unsigned s = 1; s < SCENES; s++)
		if (w->scene_ticks[s] > w->scene_ticks[scene]) scene = s;
	const double seconds = (double)w->elapsed / clock_hz;
	printf("%u,%s,%s,%lu,%.2f,%.2f,%.2f", number, scene_names[scene], pixels_of(w->doubled, w->drawn),
		(unsigned long)w->ticks, seconds > 0 ? w->ticks / seconds : 0.0, seconds > 0 ? w->presented / seconds : 0.0,
		ms(w->elapsed, w->ticks));
	for (int p = 0; p < PARTS; p++) printf(",%.2f", ms(w->part[p], w->ticks));
	uint64_t logic = 0;
	for (int p = S32_PROFILE_GAME; p <= S32_PROFILE_EFFECTS; p++) logic += w->part[p];
	printf(",%.2f,%.2f,%.2f,%.1f\n", ms(w->audio, w->ticks), ms(logic, w->ticks),
		ms(w->undrawn_work, w->undrawn), (double)w->switches / w->ticks);
}

static void print_totals(const char *name, const totals *t)
{
	if (!t->ticks) return;
	const double seconds = (double)t->elapsed / clock_hz;
	uint64_t logic = 0, render = 0;
	for (int p = S32_PROFILE_GAME; p <= S32_PROFILE_EFFECTS; p++) logic += t->part[p];
	for (int p = S32_PROFILE_TILES; p <= S32_PROFILE_SPRITE_DRAW; p++) render += t->part[p];
	printf("\n%s: %llu ticks over %.1f s, %.2f ticks/s, %.2f frames/s on screen, %llu of %llu drawn at 2x2\n",
		name, (unsigned long long)t->ticks, seconds, t->ticks / seconds, t->presented / seconds,
		(unsigned long long)t->doubled, (unsigned long long)t->drawn);
	printf("  average tick %.2f ms (real speed needs %.2f ms)\n", ms(t->elapsed, t->ticks), 1000.0 / S32_FRAME_RATE);
	for (int p = 0; p < PARTS; p++)
		printf("  %-14s %7.2f ms  %5.1f%%\n", part_names[p], ms(t->part[p], t->ticks),
			t->elapsed ? 100.0 * (double)t->part[p] / (double)t->elapsed : 0.0);
	printf("  %-14s %7.2f ms  %5.1f%%  (the music task: decode and mix, taken out of the parts above)\n", "audio task",
		ms(t->audio, t->ticks), t->elapsed ? 100.0 * (double)t->audio / (double)t->elapsed : 0.0);
	printf("  game + sound without drawing: %.2f ms a tick, %.2f ms with the audio task (real speed: %.2f ms)\n",
		ms(logic, t->ticks), ms(logic + t->audio, t->ticks), 1000.0 / S32_FRAME_RATE);
	if (t->drawn)
		printf("  drawing a frame: %.2f ms rendering + %.2f ms present, per drawn frame\n",
			ms(render, t->drawn), ms(t->part[S32_PROFILE_PRESENT], t->drawn));
	if (t->undrawn)
		printf("  ticks not drawn: %llu, their work %.2f ms each\n", (unsigned long long)t->undrawn,
			ms(t->undrawn_work, t->undrawn));
}

void amiga_profile_report(const char *const *scene_names, const char *display)
{
	if (!running) return;
	running = false;
	printf("\nProfile: %s; mixer loops in %s\n", display, amiga_video_c_mixer() ? "C" : "68k assembly");
	const double reads = all.ticks ? (double)(all_switches + all.ticks) / (double)all.ticks : 0.0;
	printf("Profile: EClock %lu Hz; one timing read %.2f us; %.1f reads a tick, about %.2f ms a tick of profiling overhead\n",
		(unsigned long)clock_hz, read_cost_us, reads, reads * read_cost_us / 1000.0);
	printf("Profile windows of %u ticks, ms per tick:\n", WINDOW_TICKS);
	printf("window,scene,pixels,ticks,ticks_per_s,frames_per_s,tick_ms");
	for (int p = 0; p < PARTS; p++) printf(",%s", part_keys[p]);
	puts(",audio_task,game_and_sound,undrawn_tick_work,timing_reads");
	for (unsigned i = 0; i < window_count; i++) print_window(i + 1, &windows[i], scene_names);
	if (open_window.ticks) print_window(window_count + 1, &open_window, scene_names);
	if (lost_windows) printf("(%llu more windows not kept; the totals have them)\n", (unsigned long long)lost_windows);
	print_totals("Whole run", &all);
	for (unsigned s = 0; s < SCENES; s++)
	{
		char name[64];
		snprintf(name, sizeof name, "Scene %s", scene_names[s]);
		print_totals(name, &scene_totals[s]);
	}
}
