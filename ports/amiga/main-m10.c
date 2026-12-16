#include "backend.h"
#include "chime_trace.h"
#include "opening_trace.h"
#include "scenery.h"

#include "game/assets.h"
#include "ram.h"
#include "s32/machine.h"
#include "s32/program.h"
#include "s32/profile.h"
#include "s32/script.h"
#include "s32/video.h"
extern bool road_row_thinning;    /* (src/engine/sprites.c: SIMPLESPRITES thins long rows of objects) */
#include "sound/chips.h"
#include "sound/support.h"

#include <devices/timer.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/lowlevel.h>
#include <libraries/lowlevel.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *LowLevelBase;

#include "mapping.h"
static bool keys[128];
static bool audio_failed;
static int streaming;
static s32_script *benchmark_script;
enum { BENCH_COUNT = 10 };
static unsigned bench_first = 2401;
static uint64_t bench_ticks[BENCH_COUNT + 1];
static unsigned bench_presented;
static uint32_t bench_drained;
/* BENCH (PROF23): the same race every run, PROGDIR:Bench-Race.txt from frame 3001 for 6000 frames, unpaced,
   with the profile's windows over just those frames: a timing that repeats, for comparing builds */
static bool bench_long;
enum { BENCH_LONG_FIRST = 3001, BENCH_LONG_COUNT = 6000 };
static uint64_t bench_long_end;

enum audio_scene { OTHER, CAR_SELECT, START_GRID, DRIVING, ROUTE_MAP, AUDIO_SCENES };
static const char *const scene_names[] = {"other", "car_select", "start_grid", "driving", "route_map"};
static struct amiga_audio_stats audio_rows[AUDIO_SCENES];
static bool audio_stats, menu30, auto_gain, trace_chime, trace_opening;
static uint32_t clock_hz, clock_remainder, block_ticks;
static unsigned recovery_frames = FX_RECOVERY_NORMAL;
static bool frame_skipped, menu_frame, fade_frame, audio_behind, fixed_menu;
static unsigned consecutive_skips;
static bool adaptive_pacing, late_draw;
static unsigned catchup_skips, timing_skips;
static unsigned play_ticks, play_presented;
static uint64_t play_start, play_end;
static bool fx_guard, last_guard_skip;
static unsigned fade_ticks, fade_skipped, consecutive_fade_skips;
static struct { unsigned ticks, skipped; } guard_stats[AUDIO_SCENES];
static uint64_t menu_tick_start;
struct menu_timing {
	uint32_t count;
	uint64_t work, elapsed;
};
static struct menu_timing menu_times[2];

static bool sync_menu(void)
{
	return menu30 && streaming > 0 && !fixed_menu && !benchmark_script && menu_frame;
}
static uint32_t menu_draws, menu_skips;
#ifdef ORUNNERS_PROFILE
static bool profile_half;
static const char *profile_display;
static void (*sound_program_time)(uint64_t);

/* The sound program runs as the board's time moves on: its time, less the chips' samples it asks for */
static void profiled_sound_time(uint64_t until)
{
	S32_PROFILE_ENTER(S32_PROFILE_SOUND_PROGRAM);
	sound_program_time(until);
	S32_PROFILE_LEAVE();
}
#endif

static enum audio_scene current_audio_scene(void)
{
	const struct screen *left = &game->screen_1;
	if (left->game_mode != 6) return OTHER;
	if (left->game_step >= 12 && left->game_step <= 15) return ROUTE_MAP;
	if (!left->in_game) return OTHER;
	if (left->game_step == 3) return CAR_SELECT;
	if (left->game_step == 7) return left->race_started ? DRIVING : START_GRID;
	return OTHER;
}

/* The real-time sound clock (the default with streamed music; TICKSOUND keeps the old one). The sound
   program and chips run as far as AHI needs, one emulated frame of sound at a time, the same frames and
   the same code as in step with the game, from wherever the game is: its sound commands take effect
   when it gives them. The board's s32_wait no longer moves the sound on; this does, between the game's
   ticks and while a frame is being drawn, so drawing waits for sound and never the other way round. */
static bool tick_sound, rt_sound, rt_pumping, rt_failed;
static void (*rt_time_passes)(uint64_t);
static uint64_t rt_frame;
enum { RT_LEAD = 1280 };    /* effects frames kept ready: 58 ms at 22050 Hz, more than two AHI blocks */
extern void (*s32_video_pump)(void);    /* (video.c) */

/* The game sends one sound request a vertical blank to each screen's command byte, which the sound program
   clears as it takes it. It never checks: in step with the game the sound program has always run by then.
   Here a pending request gets the sound moved on, past the target lead if need be, so none is overwritten. */
static bool sound_request_pending(void)
{
	return s32_z80_read(0xe700) != 0 || s32_z80_read(0xe800) != 0;
}

static void sound_pump_until(bool requests_taken)
{
	if (!rt_sound || rt_pumping || rt_failed) return;
	rt_pumping = true;
	unsigned extra = 0;
	while (amiga_music_effects_lead() < RT_LEAD || (requests_taken && sound_request_pending() && extra++ < 4))
	{
		const uint64_t until = s32_frame_start(++rt_frame);
		AMIGA_PROFILE_COUNT(AMIGA_PROFILE_SOUND_FRAMES, 1);
		if (amiga_music_effects_lead() >= RT_LEAD) AMIGA_PROFILE_COUNT(AMIGA_PROFILE_EXTRA_FRAMES, 1);
		if (rt_time_passes) rt_time_passes(until);
		sound_chips_end_frame(until);
		size_t count;
		bool queued;
		{
		S32_PROFILE_ENTER(S32_PROFILE_EFFECTS);
		const int32_t *mix = sound_chips_wide_mix(&count);
		queued = amiga_music_effects(mix, count);
		AMIGA_PROFILE_COUNT(AMIGA_PROFILE_EFFECTS_SAMPLES, (uint32_t)count);
		S32_PROFILE_LEAVE();
		}
		if (!queued)
		{
			rt_failed = true;
			break;
		}
	}
	rt_pumping = false;
}

static void sound_pump(void)
{
	sound_pump_until(false);
}

static bool effects_need_time(enum audio_scene scene)
{
	if (scene == START_GRID || scene == ROUTE_MAP)
		return amiga_music_effects_below(2);
	return amiga_music_effects_below(1);
}

static bool skip_race_draw(enum audio_scene scene, bool can_skip)
{
	if (scene != START_GRID && scene != DRIVING && scene != ROUTE_MAP)
	{
		last_guard_skip = false;
		return false;
	}

	++guard_stats[scene].ticks;
	last_guard_skip = can_skip && !last_guard_skip && effects_need_time(scene);
	if (last_guard_skip) ++guard_stats[scene].skipped;
	return last_guard_skip;
}

/* At VBlank, before controls and simulation advance. Sprite updates keep their
   normal cadence because the emulated board swaps and erases its own buffers. */
/* MIXBENCH (the profiling build): at the 200th, 400th and 600th frame drawn while driving, the frame is
   drawn four times as it is, four times as if no sprite were shown, and the output cleared four times,
   with the sound not moved on meanwhile (a short gap may be heard), each timed; the frame is then drawn
   once more as usual to be shown. Where the mixer's time goes, sprites or road and scenery, and the
   memory's speed; and (PROF12, without sprites) the rows' setup alone, the rows with no road, and those
   with road. */
static bool mix_bench;
static bool sampling;    /* (SAMPLE: sampler.c, written to P26-SAMPLES.bin) */
#ifdef ORUNNERS_PROFILE
static void run_mix_bench(void)
{
	void (*pump)(void) = s32_video_pump;
	const double ms = 1000.0 / amiga_profile_clock_hz();
	double spent[6];
	s32_video_pump = NULL;
	s32_video_bench_rows(S32_BENCH_CLASSIFY);
	s32_video_draw_frame();    /* (which rows show the road; untimed) */
	const int road_rows = s32_video_bench_road_rows();
	s32_video_bench_rows(S32_BENCH_ALL);
	s32_video_bench_count(true);
	s32_video_draw_frame();    /* (the pixels each path draws; untimed) */
	s32_video_bench_count(false);
	const unsigned long *paths = s32_video_bench_paths();
	for (int part = 0; part < 6; part++)
	{
		static const int modes[6] = { S32_BENCH_ALL, S32_BENCH_ALL, S32_BENCH_SETUP, S32_BENCH_SCENERY, S32_BENCH_ROAD, -1 };
		s32_video_bench_no_sprites(part > 0);
		if (modes[part] >= 0) s32_video_bench_rows(modes[part]);
		const uint32_t start = amiga_profile_clock();
		for (int i = 0; i < 4; i++)
			if (modes[part] >= 0) s32_video_draw_frame();
			else s32_video_bench_clear();
		spent[part] = (amiga_profile_clock() - start) * ms / 4;
	}
	s32_video_bench_rows(S32_BENCH_ALL);
	s32_video_bench_no_sprites(false);
	s32_video_pump = pump;
	printf("MIXBENCH: a frame drawn %.2f ms, without its sprites %.2f ms, the output cleared %.2f ms\n",
		spent[0], spent[1], spent[5]);
	if (road_rows >= 0)
		printf("MIXBENCH rows (no sprites): setup only %.2f ms, the %d scenery rows %.2f ms, the %d road rows %.2f ms\n",
			spent[2], 224 - road_rows, spent[3], road_rows, spent[4]);
	else
		printf("MIXBENCH rows: the frame was not drawn by the dense road path\n");
	printf("MIXBENCH paths (pixels): road tiles %lu, of them scenery spans %lu in %lu calls; road strips opaque %lu,"
		" clear %lu, over scenery %lu; pairs road %lu, sky shade %lu, sky %lu, per pixel %lu; sprite runs %lu;"
		" rows shaded %lu, native scale %lu; scenery from its kept lines %lu, cells made again %lu\n", paths[9],
		paths[25], paths[24], paths[4], paths[5], paths[8], paths[0], paths[1], paths[2], paths[3], paths[6],
		paths[26], paths[27], paths[28], paths[29]);
}
#endif

static void draw_game_frame(void)
{
	const bool was_menu = menu_frame;
	const bool was_fade = fade_frame;
	const enum audio_scene scene = current_audio_scene();
	if (trace_chime)
		chime_trace_tick();
	menu_frame = scene == CAR_SELECT;
	frame_skipped = false;
	/* The game's mixer clears flag 0 when the last fade step is reached.
	   Fully serviced car selection already has its own catch-up policy. */
	fade_frame = fx_guard && (game->screen_1.flags & 1u) && !(menu_frame && menu30);
	const bool adapt_draw = adaptive_pacing && !benchmark_script && !fade_frame && !(menu_frame && menu30);
	if (!adapt_draw) catchup_skips = 0;
	if (fade_frame)
	{
		++fade_ticks;
		last_guard_skip = false;
		if (was_fade && consecutive_fade_skips < 5 && (audio_behind || effects_need_time(scene)))
		{
			++fade_skipped;
			++consecutive_fade_skips;
			if (menu_frame) ++menu_skips;
			frame_skipped = true;
			return;
		}
	}
	else
	{
		/* Four catch-up draws may be omitted. Under sustained overload the
		   next tick still draws a fresh picture and the clock debt is bounded. */
		const bool can_skip = !adapt_draw || catchup_skips < 4;
		const bool audio_skip = fx_guard && skip_race_draw(scene, can_skip);
		if (audio_skip || (adapt_draw && late_draw && can_skip))
		{
			if (adapt_draw) ++catchup_skips;
			if (!audio_skip) ++timing_skips;
			if (menu_frame) ++menu_skips;
			frame_skipped = true;
			return;
		}
		catchup_skips = 0;
	}
	consecutive_fade_skips = 0;
	if (menu_frame && menu30)
	{
		/* At most 30 draws/s. A late streamed menu can use further ticks to
		   feed effects. Keep selection feedback visible even under overload. */
		frame_skipped = was_menu && (consecutive_skips == 0 ||
			(sync_menu() && audio_behind && consecutive_skips < 5));
	}
	if (frame_skipped)
	{
		++menu_skips;
		++consecutive_skips;
		return;
	}
	consecutive_skips = 0;
	if (menu_frame) ++menu_draws;
#ifdef ORUNNERS_PROFILE
	static unsigned bench_draws;
	if (mix_bench && scene == DRIVING && (++bench_draws == 200 || bench_draws == 400 || bench_draws == 600))
		run_mix_bench();
#endif
	s32_video_draw_frame();
}

static void opening_draw(void)
{
	if (!opening_active) { draw_game_frame(); return; }
	const struct screen *left = &game->screen_1;
	opening_frame(s32_board.frame, left->game_mode, left->mode_step, left->game_step);
	const unsigned start = opening_clock();
	draw_game_frame();
	opening_work_done(OPEN_DRAW, start);
	opening_draw_result((left->flags & 1u) != 0, frame_skipped);
}

static void opening_sprites(bool erase, bool draw)
{
	if (!opening_active) { s32_video_sprites(erase, draw); return; }
	const unsigned start = opening_clock();
	s32_video_sprites(erase, draw);
	opening_work_done(OPEN_SPRITES, start);
}

static void print_audio_stats(void)
{
	const char *const *names = scene_names;
	printf("Audio source: %s\n", streaming ? "streamed music and live effects" : "live mix");
	printf("Car select: %s, %lu frames drawn, %lu skipped\n",
		menu30 ? "up to half-rate" : "normal", (unsigned long)menu_draws, (unsigned long)menu_skips);
	if (play_end > play_start && play_ticks)
	{
		const double scale = (double)clock_hz / (play_end - play_start);
		printf("Play pacing %s | %.2f game ticks/s | %.2f presented frames/s | %lu deadline skips\n",
			adaptive_pacing ? "adaptive" : "M8", play_ticks * scale, play_presented * scale, (unsigned long)timing_skips);
	}
	if (menu30 && streaming && !benchmark_script)
		printf("Menu pacing: %s\n", fixed_menu ? "fixed half-rate" : "audio catch-up");
	for (unsigned i = 0; i < 2; ++i)
	{
		const struct menu_timing *t = &menu_times[i];
		if (t->count)
			printf("Menu %s: %lu ticks, mean work %.2f ms, including pacing %.2f ms\n",
				i ? "skipped" : "drawn", (unsigned long)t->count,
				1000.0 * t->work / clock_hz / t->count,
				1000.0 * t->elapsed / clock_hz / t->count);
	}
	if (fx_guard)
	{
		printf("FXGUARD fades: %u of %u eligible draws skipped\n", fade_skipped, fade_ticks);
		for (unsigned i = START_GRID; i < AUDIO_SCENES; ++i)
			printf("FXGUARD %s: %u of %u eligible draws skipped\n", names[i],
				guard_stats[i].skipped, guard_stats[i].ticks);
	}
	if (rt_sound)
	{
		printf("Sound clock: real time (sound program and chips run as AHI needs them; TICKSOUND for game ticks), %u effects frames kept ready\n",
			(unsigned)RT_LEAD);
	}
	else if (streaming)
	{
		printf("Sound clock: game ticks\n");
		printf("Effects recovery threshold: %u frames\n", recovery_frames);
	}
	if (streaming)
	{
		/* underruns: AHI blocks that found fewer effects frames ready than a block (512) */
		puts("scene,effects_blocks,underruns,lead_min_frames,lead_avg_frames");
		for (unsigned i = 0; i < AUDIO_SCENES; ++i)
		{
			const struct amiga_audio_stats *row = &audio_rows[i];
			printf("%s,%lu,%lu,%lu,%lu\n", names[i], (unsigned long)row->lead_blocks, (unsigned long)row->underruns,
				(unsigned long)row->lead_min, row->lead_blocks ? (unsigned long)(row->lead_sum / row->lead_blocks) : 0ul);
		}
	}
	printf("Automatic gain: %s\n", auto_gain && streaming ? "on" : "off");
	puts("scene,ahi_writes,output_frames,ahi_drains,fx_short_blocks,fx_missing_frames,fx_held_frames,peak_dBFS,rms_dBFS,fx_intervals,fx_mean_ms,fx_max_ms,fx_over_block");
	for (unsigned i = 0; i < AUDIO_SCENES; ++i)
	{
		const struct amiga_audio_stats *row = &audio_rows[i];
		printf("%s,%lu,%lu,%lu,", names[i], (unsigned long)row->writes,
			(unsigned long)row->output_frames, (unsigned long)row->drains);
		if (streaming)
			printf("%lu,%lu,%lu,", (unsigned long)row->short_blocks,
				(unsigned long)row->missing_fx, (unsigned long)row->held_fx);
		else fputs("n/a,n/a,n/a,", stdout);
		if (!row->output_frames)
			fputs("n/a,n/a", stdout);
		else if (!row->peak)
			fputs("-inf,-inf", stdout);
		else
		{
			const double full_scale = 32768.0;
			const double power = (double)row->sum_squares / (2.0 * row->output_frames);
			printf("%.1f,%.1f", 20.0 * log10(row->peak / full_scale),
				10.0 * log10(power / (full_scale * full_scale)));
		}
		if (row->delivery_intervals)
			printf(",%lu,%.2f,%.2f,%lu\n", (unsigned long)row->delivery_intervals,
				1000.0 * row->delivery_ticks / clock_hz / row->delivery_intervals,
				1000.0 * row->longest_delivery_ticks / clock_hz, (unsigned long)row->late_deliveries);
		else puts(streaming ? ",0,n/a,n/a,0" : ",n/a,n/a,n/a,n/a");
	}
}

static void benchmark_controls(void)
{
	s32_script_apply(benchmark_script, s32_board.frame);
}
static struct MsgPort *timer_port;
static struct timerequest *timer_io;
static bool timer_open;
struct Device *TimerBase;
static uint64_t deadline;

static uint64_t ticks(void)
{
	struct EClockVal clock;
	clock_hz = ReadEClock(&clock);
	return (uint64_t)clock.ev_hi << 32 | clock.ev_lo;
}

/* Called by the producer when a nonempty block is published. Exclude the
   first interval of each scene, which would straddle the transition. */
void amiga_audio_delivery(struct amiga_audio_stats *row)
{
	static struct amiga_audio_stats *previous;
	static uint64_t last;
	const uint64_t now = ticks();
	if (row == previous)
	{
		const uint64_t interval = now - last;
		row->delivery_intervals++;
		row->delivery_ticks += interval;
		if (interval > row->longest_delivery_ticks) row->longest_delivery_ticks = interval;
		if (interval > block_ticks) row->late_deliveries++;
	}
	previous = row;
	last = now;
}

static bool open_timer(void)
{
	timer_port = CreateMsgPort();
	if (!timer_port)
		return false;
	timer_io = (struct timerequest *)CreateIORequest(timer_port, sizeof(*timer_io));
	if (!timer_io || OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timer_io, 0))
		return false;
	timer_open = true;
	TimerBase = timer_io->tr_node.io_Device;
	deadline = ticks();
	block_ticks = (uint64_t)clock_hz * 512 / 22050;
	return clock_hz != 0;
}

static void close_timer(void)
{
	if (timer_open)
		CloseDevice((struct IORequest *)timer_io);
	if (timer_io)
		DeleteIORequest(timer_io);
	if (timer_port)
		DeleteMsgPort(timer_port);
}

static void pace(uint64_t now)
{
	deadline += clock_hz / S32_FRAME_RATE;
	clock_remainder += clock_hz % S32_FRAME_RATE;
	if (clock_remainder >= S32_FRAME_RATE)
	{
		++deadline;
		clock_remainder -= S32_FRAME_RATE;
	}
	const uint32_t period = clock_hz / S32_FRAME_RATE;
	const uint64_t late = now > deadline ? now - deadline : 0;
	/* Retain a bounded timing debt. Each inexpensive catch-up tick advances
	   the real game and sound program once, producing its own PCM samples. */
	const bool catch_up = adaptive_pacing || sync_menu() || fade_frame;
	/* Ignore sub-field jitter. Revisit the decision after every real tick. */
	late_draw = adaptive_pacing && late >= period / 2;
	audio_behind = catch_up && late > period / 4;
	sound_pump();
	if (now < deadline)
	{
		timer_io->tr_node.io_Command = TR_ADDREQUEST;
		timer_io->tr_time.tv_secs = 0;
		timer_io->tr_time.tv_micro = (deadline - now) * 1000000 / clock_hz;
		S32_PROFILE_ENTER(S32_PROFILE_WAIT);
		DoIO((struct IORequest *)timer_io);
		S32_PROFILE_LEAVE();
	}
	else if (catch_up && late > 4 * period)
		deadline = now - 4 * period;
	else if (!catch_up && late > period)
		deadline = now;
}

/* Retain transitions in RAM so input tracing never writes during play. */
struct pad_sample {
	unsigned tick;
	ULONG raw;
	unsigned char wheel, gas, brake, a, b, e;
	unsigned short buttons;
};
static struct pad_sample pad_samples[512];
static unsigned pad_count, pad_ticks;
static ULONG last_raw;
static unsigned short last_buttons;

static void record_pad(ULONG raw, const s32_inputs *input)
{
	unsigned tick = ++pad_ticks;
	unsigned short buttons = game->screen_1.buttons;
	if (pad_count < 512 && (!pad_count || raw != last_raw || buttons != last_buttons)) {
		pad_samples[pad_count++] = (struct pad_sample){tick,raw,input->analog[0],input->analog[1],
			input->analog[2],input->port_a[0],input->port_b[0],input->port_e[0],buttons};
	}
	last_raw = raw;
	last_buttons = buttons;
}

static void save_pad_report(void)
{
	BPTR f = Open("PROGDIR:Pad-Game.txt", MODE_NEWFILE);
	if (!f) return;
	char row[160];
	snprintf(row,sizeof row,"Pad 3, port 2, automatic detection, library %s, %u input polls\n",LowLevelBase?"open":"missing",pad_ticks);
	FPuts(f,row);
	FPuts(f,"tick,raw,wheel,gas,brake,portA,portB,portE,gameButtonsAtPoll\n");
	for (unsigned i=0;i<pad_count;i++) {
		const struct pad_sample *p=&pad_samples[i];
		snprintf(row,sizeof row,"%u,%08lx,%u,%u,%u,%02x,%02x,%02x,%04x\n",p->tick,
			(unsigned long)p->raw,p->wheel,p->gas,p->brake,p->a,p->b,p->e,p->buttons);
		FPuts(f,row);
	}
	Close(f);
}

static int approach(int value, int target, int step)
{
	if (value < target)
		return value + step < target ? value + step : target;
	return value - step > target ? value - step : target;
}

static void controls(void)
{
	s32_inputs *input = &s32_board.input;
	ULONG pad = LowLevelBase ? ReadJoyPort(1) : 0;
	const ULONG raw = pad;
	if ((pad & JP_TYPE_MASK) == JP_TYPE_JOYSTK)
		pad &= JP_DIRECTION_MASK | JPF_BUTTON_RED | JPF_BUTTON_BLUE;
	else if ((pad & JP_TYPE_MASK) != JP_TYPE_GAMECTLR)
		pad = 0;
	const int right = keys[0x4e] || (pad & JPF_JOY_RIGHT);
	const int left = keys[0x4f] || (pad & JPF_JOY_LEFT);
	const int steer = right - left;
	input->analog[0] = approach(input->analog[0], 0x80 + steer * 0x70, steer ? 6 : 8);
	input->analog[1] = approach(input->analog[1], (keys[0x4c] || (pad & binding[GAS])) ? 255 : 0, 32);
	input->analog[2] = approach(input->analog[2], (keys[0x4d] || (pad & binding[BRAKE])) ? 255 : 0, 32);
	input->port_a[0] = 0xff & ~((keys[0x21] || (pad & binding[UP_SHIFT])) ? 1 : 0) & ~((keys[0x22] || (pad & binding[DOWN_SHIFT])) ? 2 : 0);
	input->port_b[0] = 0xff & ~((keys[0x37] || (pad & binding[RADIO])) ? 1 : 0) & ~((keys[0x38] || (pad & JPF_JOY_UP)) ? 2 : 0) & ~((keys[0x39] || (pad & JPF_JOY_DOWN)) ? 4 : 0);
	input->port_e[0] = 0xff & ~((keys[0x05] || (pad & binding[COIN])) ? 4 : 0) & ~((keys[0x44] || (pad & binding[START_PAD])) ? 16 : 0);
	record_pad(raw,input);
}

/* Only the scripted benchmark installs these callbacks. */
struct frame_cost { unsigned draw, sprites, audio, present; };
static struct frame_cost cost, measured[BENCH_COUNT + 1];

static void bench_draw(void)
{
	const unsigned start = opening_clock();
	if (menu30 || audio_stats) draw_game_frame();
	else s32_video_draw_frame();
	cost.draw += opening_clock() - start;
}

static void bench_sprites(bool erase, bool draw)
{
	const unsigned start = opening_clock();
	s32_video_sprites(erase, draw);
	cost.sprites += opening_clock() - start;
}

static void frame_done(void)
{
	int width;
	size_t count;
	if (!amiga_display_events(keys))
	{
		program_stop();
		return;
	}
	const bool profile = opening_active;
	const unsigned sound_start = profile || benchmark_script ? opening_clock() : 0;
	if (s32_board.time_passes)
		s32_board.time_passes(s32_board.cycles);
	if (!rt_sound) sound_chips_end_frame(s32_board.cycles);
	if (profile) opening_work_done(OPEN_SOUND_END, sound_start);
	const unsigned number = benchmark_script ? (unsigned)(program_frames() - 1) : 0;
	if (benchmark_script && number < bench_first - 7)
	{
		if (number == bench_first - 8)
		{
			s32_board.frame_shown = bench_draw;
			s32_board.sprites_due = bench_sprites;
		}
		return;
	}
	if (audio_stats)
		amiga_audio_stats_row = &audio_rows[current_audio_scene()];
	bool queued;
	if (rt_sound)
	{
		sound_pump_until(true);
		queued = !rt_failed;
	}
	else
	{
	S32_PROFILE_ENTER(S32_PROFILE_EFFECTS);
	if (streaming)
	{
		const int32_t *mix = sound_chips_wide_mix(&count);
		queued = amiga_music_effects(mix, count);
	}
	else
	{
		const int16_t *mix = sound_chips_frame_mix(&count);
		queued = amiga_audio_queue(mix, count, 0, 0);
	}
	S32_PROFILE_LEAVE();
	}
	if (benchmark_script) cost.audio += opening_clock() - sound_start;
	if (!queued)
	{
		audio_failed = true;
		program_stop();
		return;
	}
	bool presented = false;
	if (!frame_skipped)
	{
		const unsigned start = profile || benchmark_script ? opening_clock() : 0;
		S32_PROFILE_ENTER(S32_PROFILE_PRESENT);
		const uint32_t *frame = s32_video_frame(0, &width);
		presented = width == 320 && amiga_display_frame(frame);
		S32_PROFILE_LEAVE();
		if (benchmark_script) cost.present += opening_clock() - start;
		if (profile) opening_work_done(OPEN_PRESENT, start);
	}
	if (!benchmark_script)
	{
		const uint64_t work_end = ticks();
		pace(work_end);
#ifdef ORUNNERS_PROFILE
		amiga_profile_tick(!frame_skipped, presented, amiga_video_frame_double(), profile_half, current_audio_scene());
#endif
		if (audio_stats)
		{
			++play_ticks;
			play_presented += presented;
			const uint64_t end = ticks();
			if (menu_frame && menu_tick_start)
			{
				struct menu_timing *t = &menu_times[frame_skipped];
				t->count++;
				t->work += work_end - menu_tick_start;
				t->elapsed += end - menu_tick_start;
			}
			menu_tick_start = end;
		}
	}
	else if (bench_long && number >= bench_first - 1)
	{
		const unsigned index = number - (bench_first - 1);
		if (!index)
		{
			bench_ticks[0] = ticks();
			bench_drained = amiga_audio_drained();
#ifdef ORUNNERS_PROFILE
			amiga_profile_start();    /* (the profile from here: the lead-in to the race left out) */
#endif
			return;
		}
#ifdef ORUNNERS_PROFILE
		amiga_profile_tick(!frame_skipped, presented, amiga_video_frame_double(), profile_half, current_audio_scene());
#endif
		bench_presented += presented;
		if (index == BENCH_LONG_COUNT)
		{
			bench_long_end = ticks();
			bench_drained = amiga_audio_drained() - bench_drained;
			program_stop();
		}
	}
	else if (number >= bench_first - 1)
	{
		const unsigned index = number - (bench_first - 1);
		bench_ticks[index] = ticks();
		measured[index] = cost;
		cost = (struct frame_cost){0};
		if (!index) bench_drained = amiga_audio_drained();
		if (index && presented)
			bench_presented++;
		if (index == BENCH_COUNT)
		{
			bench_drained = amiga_audio_drained() - bench_drained;
			program_stop();
		}
	}
}

static bool loading_window, workbench_launch, log_loading;

static void startup_message(const char *stage)
{
	amiga_loading_line(stage);
	if (log_loading)
	{
		puts(stage);
		fflush(stdout);
	}
}

/* Without the two sound files the music is made while the game runs and sounds bad on most machines: say
   so on the loading window and wait, so that it is seen (Anthony, 2026-12-16) */
static void warn_missing_sound(const char *assets)
{
	static const char *const files[] = { "sound/music.ima", "sound/pcm22.bin" };
	bool missing = false;
	for (int i = 0; i < 2; i++)
	{
		char name[512];
		snprintf(name, sizeof name, "%s/%s", assets, files[i]);
		FILE *file = fopen(name, "rb");
		if (file) { fclose(file); continue; }
		snprintf(name, sizeof name, "WARNING: assets/%s is missing.", files[i]);
		startup_message(name);
		missing = true;
	}
	if (!missing) return;
	startup_message("The sound will be poor. Make the files with the");
	startup_message("PC-Tool in the download (see ReadMe.txt).");
	if (loading_window)
	{
		amiga_loading_line("Press Return to play anyway.");
		amiga_loading_wait_return();
	}
}

static int startup_error(const char *message)
{
	amiga_loading_line(message);
	if (!workbench_launch || !loading_window)
		fprintf(stderr, "%s\n", message);
	if (!workbench_launch && Output() && !IsInteractive(Output()))
	{
		/* The loading window closes when a Shell launch returns. Keep
		   the reason in the same redirected file as its progress. */
		printf("OutRunners stopped: %s\n", message);
		fflush(stdout);
	}
	if (workbench_launch && loading_window)
	{
		amiga_loading_line("Press Return to close this window.");
		amiga_loading_wait_return();
	}
	amiga_loading_close();
	loading_window = false;
	return 1;
}

static int run_game(int argc, char **argv)
{
	enum amiga_display_mode display = AMIGA_AGA;
	const bool display_test = argc == 2 && (!strcmp(argv[1], "AGATEST") || !strcmp(argv[1], "P96TEST"));
	if (display_test)
	{
		if (!strcmp(argv[1], "P96TEST")) display = AMIGA_P96;
		argc = 1;
	}
	const char *path = "PROGDIR:assets";
	const char *error;
	char stack_probe;
	static char data_probe;

	bool pair_all = false, pair_scenery = true, eager_sprites = false, exact_fades = false, menu_mixer = false, simple_sprites = false, frame_state = false, old_z80 = false, old_pcm = false, pace_given = false, half = false, live = false, require_pcm22 = false, use_pcm16 = false;
	int sound_skip = 3;    /* (idle sound passes skipped after one: standard since Anthony, 2026-12-10; EXACTSOUND: 0, every pass, bit-identical) */
	int half_fx = 2;    /* (the effects chip but the car's samples and the speech two ticks at a time: standard since Anthony, 2026-12-10, P20; FULLFX: 0) */
	int8_t *bank = NULL;
	/* PROF26: the settings window, then the saved settings as the base the words below override. The window
	   is skipped with NOWINDOW, Shift held at the start, BENCH, a benchmark script, AGA and the display checks;
	   the saved settings still apply then, but not to BENCH and the scripts (their runs as before) */
	bool settings_double = false;
	{
		bool skip_window = display_test || amiga_settings_shift_held(), scripted = false;
		for (int i = 1; i < argc; i++)
		{
			if (!strcmp(argv[i], "NOWINDOW") || !strcmp(argv[i], "AGA")) skip_window = true;
			if (!strcmp(argv[i], "BENCH") || (i == 3 && strpbrk(argv[i], ".:/"))) scripted = true;
		}
		amiga_settings settings;
		if (!scripted && !display_test)
		{
			amiga_settings_load(&settings);
			if (!skip_window && !amiga_settings_window(&settings))
				return 0;
			simple_sprites = settings.detail != AMIGA_DETAIL_HIGH;
			settings_double = settings.pixels_double;
			if (!settings.sound_skip) sound_skip = 0;
			if (!settings.half_fx) half_fx = 0;
			if (settings.exact_sound) sound_skip = half_fx = 0;
			if (settings.live_music) live = true;
			if (!settings.adaptive) { adaptive_pacing = false; pace_given = true; }
			amiga_display_set_mode(settings.mode);
		}
	}
	while (argc > 1)
	{
		const char *option = argv[argc - 1];
		if (!strcmp(option, "HALF")) half = true;
		/* (the detail presets, PROF24: HIGH the exact picture, as with none; MEDIUM the simpler big sprites
		   and thinned rows of objects while racing (SIMPLESPRITES); LOW those and 2x2 pixels (DOUBLE). The sound
		   is the standard in all three: EXACTSOUND, FULLFX still apply with them) */
		else if (!strcmp(option, "HIGH")) simple_sprites = settings_double = false;
		else if (!strcmp(option, "MEDIUM")) { simple_sprites = true; settings_double = false; }
		else if (!strcmp(option, "NOWINDOW")) ;
		else if (!strcmp(option, "LOW")) { simple_sprites = true; amiga_video_request_double(true); }    /* (2x2: DOUBLE; not HALF, PROF24's mistake) */
		else if (!strcmp(option, "ADAPTIVE")) adaptive_pacing = pace_given = true;
		else if (!strcmp(option, "FIXEDPACE")) { adaptive_pacing = false; pace_given = true; }
		else if (!strcmp(option, "FINE")) pair_scenery = false;
		else if (!strcmp(option, "PAIRALL")) pair_all = true;   /* P27: the old rule, half detail for every listed big roadside sprite */
		else if (!strcmp(option, "EAGER")) eager_sprites = true;
		else if (!strcmp(option, "EXACTFADES")) exact_fades = true;
		else if (!strcmp(option, "MENUMIXER")) menu_mixer = true;
		else if (!strcmp(option, "SIMPLESPRITES")) simple_sprites = true;
		else if (!strcmp(option, "FRAMESTATE")) frame_state = true;
		else if (!strcmp(option, "OLDZ80")) old_z80 = true;
		else if (!strcmp(option, "OLDPCM")) old_pcm = true;
		else if (!strcmp(option, "OLDROWS")) amiga_video_use_old_rows(true);
		else if (!strcmp(option, "OLDSKY")) amiga_video_use_old_sky(true);
		else if (!strcmp(option, "OLDDRAW")) amiga_video_use_old_draw(true);
		else if (!strcmp(option, "OLDGAME")) program_old_game = 1;
		else if (!strcmp(option, "OLDVOICE")) multipcm_old_steady = true;    /* (steady effects voices as before PROF24) */
		else if (!strcmp(option, "OLDLOOKUP")) assets_old_lookup = true;    /* (data lookups as before PROF24) */
		else if (!strcmp(option, "SOUNDSKIP")) sound_skip = 3;
		else if (!strcmp(option, "EXACTSOUND")) sound_skip = half_fx = 0;    /* (the sound bit-identical) */
		else if (!strcmp(option, "FULLFX")) half_fx = 0;
		else if (!strcmp(option, "MORESKIP")) sound_skip = 7;    /* (a trial: up to 7 idle passes skipped) */
		else if (!strcmp(option, "HALFFX")) half_fx = 1;    /* (a trial: the effects chip's voices two ticks at a time) */
		else if (!strcmp(option, "HALFFXSAFE")) half_fx = 2;    /* (... all but the car's and the speech) */
		else if (!strcmp(option, "MIXBENCH")) mix_bench = true;
		else if (!strcmp(option, "BENCH")) bench_long = true;
		else if (!strcmp(option, "SAMPLE")) sampling = true;
		else if (!strcmp(option, "OPENINGTRACE")) trace_opening = audio_stats = true;
		else if (!strcmp(option, "CHIMETRACE")) trace_chime = audio_stats = true;
		else if (!strcmp(option, "AUDIOSTATS")) audio_stats = true;
		else if (!strcmp(option, "AGC")) auto_gain = true;
		else if (!strcmp(option, "FXGUARD")) fx_guard = true;
		else if (!strcmp(option, "TICKSOUND")) tick_sound = true;
		else if (!strcmp(option, "FX512")) recovery_frames = FX_RECOVERY_SHORT;
		else if (!strcmp(option, "FIXEDMENU")) fixed_menu = menu30 = true;
		else if (!strcmp(option, "MENU30")) menu30 = true;
#ifdef ORUNNERS_PROFILE
		else if (!strcmp(option, "DOUBLE")) amiga_video_request_double(true);
		else if (!strcmp(option, "CMIXER")) amiga_video_use_c_mixer(true);
#endif
		else if (!strcmp(option, "LIVE")) live = true;
		else if (!strcmp(option, "PCM22")) require_pcm22 = true;
		else if (!strcmp(option, "PCM16")) use_pcm16 = true;
		else break;
		--argc;
	}
	if (settings_double) amiga_video_request_double(true);
	if ((require_pcm22 && use_pcm16) || argc > 5 || (argc > 1 && strcmp(argv[1], "AGA") && strcmp(argv[1], "RTG") && strcmp(argv[1], "P96")))
	{
		fprintf(stderr, "Usage: OutRunners [AGA|RTG|P96] [assets-directory [benchmark-script [first-frame]]] [HIGH|MEDIUM|LOW] [NOWINDOW] [HALF] [FINE] [EAGER] [EXACTFADES] [MENUMIXER] [SIMPLESPRITES] [FRAMESTATE] [OLDZ80] [OLDPCM] [OLDROWS] [OLDSKY] [OLDDRAW] [OLDGAME] [OLDVOICE] [OLDLOOKUP] [SOUNDSKIP] [EXACTSOUND] [MORESKIP] [HALFFX|HALFFXSAFE|FULLFX] [MIXBENCH] [BENCH] [SAMPLE] [ADAPTIVE|FIXEDPACE] [LIVE] [PCM22|PCM16] [AUDIOSTATS] [CHIMETRACE] [OPENINGTRACE] [FXGUARD] [MENU30|FIXEDMENU] [FX512] [AGC] [TICKSOUND]\nDisplay check: OutRunners AGATEST or P96TEST\n");
		return 1;
	}
	if (argc > 1 && !strcmp(argv[1], "RTG")) display = AMIGA_RTG;
	if (argc > 1 && !strcmp(argv[1], "P96")) display = AMIGA_P96;
	if (argc > 2)
		path = argv[2];

	if (argc >= 4 || bench_long) fx_guard = false;
	if (bench_long) bench_first = BENCH_LONG_FIRST;
	if (argc == 5)
	{
		char *end;
		errno = 0;
		const unsigned long first = strtoul(argv[4], &end, 10);
		if (*argv[4] < '0' || *argv[4] > '9' || *end || errno || first < 8 || first > UINT_MAX - BENCH_COUNT)
		{
			fputs("First benchmark frame must be a decimal frame number of 8 or greater.\n", stderr);
			return 1;
		}
		bench_first = (unsigned)first;
	}

	workbench_launch = argc == 0 || !Cli();
	if (!display_test)
		loading_window = amiga_loading_open();
	log_loading = !workbench_launch && (!loading_window || !Output() || !IsInteractive(Output()));

	if (!(TypeOfMem((APTR)run_game) & MEMF_FAST) || !(TypeOfMem(&data_probe) & MEMF_FAST) ||
		!(TypeOfMem(&stack_probe) & MEMF_FAST))
	{
		return startup_error("Requires Fast RAM for code, data and stack.");
	}

	if (display_test)
	{
		error = amiga_display_open(display);
		if (!error) error = amiga_display_test();
		amiga_display_close();
		if (error) fprintf(stderr, "%s\n", error);
		else puts(display == AMIGA_AGA ? "PAL AGA presentation and pixel readback passed."
			: "Picasso96 presentation and RGB565 readback passed.");
		return error != NULL;
	}

	/* Exec stacks grow down. Check the active task stack before starting
	   the asset parsers, AmigaDOS and the game on a small Shell stack. */
	const struct Task *task = FindTask(NULL);
	const uintptr_t lower = (uintptr_t)task->tc_SPLower;
	const uintptr_t here = (uintptr_t)&stack_probe;
	if (here >= lower && here < (uintptr_t)task->tc_SPUpper && here - lower < 16 * 1024u)
		return startup_error("Too little stack for loading. In this Shell run Stack 65536, then start OutRunners again. For Workbench, set the icon Stack to 65536.");
	if (log_loading)
		printf("OutRunners assets: %s\n", path);
	error = amiga_first_run(path, startup_message);
	if (error) return startup_error(error);
	error = assets_load_with_progress(path, startup_message);
	if (error) return startup_error(error);

	if (argc >= 4 || bench_long)
	{
		char message[256];
		benchmark_script = s32_script_load(argc >= 4 ? argv[3] : "PROGDIR:Bench-Race.txt", message, sizeof message);
		if (!benchmark_script)
			return startup_error(message);
	}
	if (!use_pcm16) startup_message("Loading PCM22 effects bank");
	if (!use_pcm16 && !(bank = assets_load_pcm22(path)) && (require_pcm22 || errno != ENOENT))
	{
		s32_script_free(benchmark_script);
		return startup_error("Could not load sound/pcm22.bin (requires 2 MiB free Fast RAM). Run prepare_pcm22.py on the assets first.");
	}
	if (!live && !use_pcm16 && !benchmark_script) warn_missing_sound(path);
	startup_message(display == AMIGA_AGA ? "Opening AGA screen" : "Opening RTG screen");
	error = amiga_display_open(display);
	if (error) goto cleanup;
	if (trace_opening)
	{
		if (live || !bank || benchmark_script)
			error = "OPENINGTRACE requires interactive play with streamed music and PCM22 effects.";
		else if (!open_timer()) error = "Could not open timer.device";
		else if (!opening_trace_open()) error = "Insufficient Fast RAM for the opening audio trace";
		if (error) goto cleanup;
	}
	startup_message("Starting audio on AHI Unit 0");
	if (bank && !live && (streaming = amiga_music_start(path, recovery_frames, auto_gain)) < 0)
		error = "Could not open the music bank or start the AHI streaming process";
	else if (trace_opening && !streaming)
		error = "OPENINGTRACE requires a streamed music bank";
	else if (fx_guard && !streaming)
		error = "FXGUARD requires streamed music and PCM22 effects";
	else if (trace_chime && !streaming)
		error = "CHIMETRACE requires streamed music and PCM22 effects";
	else if (trace_chime && !chime_trace_open())
		error = "Insufficient Fast RAM for the race-start trace";
	else if (auto_gain && !streaming)
		error = "AGC needs streamed music and the PCM22 effects bank";
	else if (!streaming && !amiga_audio_open(bank != NULL))
		error = "Could not open ahi.device unit 0";
	else if (!timer_open && !open_timer())
		error = "Could not open timer.device";
	else
	{
		s32_board.program_at = data_byte_at;
		s32_board.irq_changed = program_irq_line;
		if (!benchmark_script)
			LowLevelBase = OpenLibrary("lowlevel.library", 40);
		if (!benchmark_script)
			startup_message(LowLevelBase ? "Pad v3: Port 2 automatic detection" : "Pad v3: keyboard only (lowlevel.library missing)");
		if (!benchmark_script) load_mapping();
		s32_board.controls_update = benchmark_script ? benchmark_controls : controls;
		s32_board.frame_timing = true;
		s32_init(NULL);
		s32_video_init_graphics(assets_graphics());
		s32_video_set_scenery_filter(roadside_frame);
		s32_video_pair_scenery_rows(pair_scenery);
		s32_video_pair_max_width(pair_all ? 0 : 64);
		s32_video_defer_sprites(!eager_sprites);
		s32_video_exact_fades(exact_fades);
		s32_video_menu_direct(!menu_mixer);
		s32_video_simple_sprites(simple_sprites);    /* (SIMPLESPRITES: with the road above the scenery, as while racing) */
		road_row_thinning = simple_sprites;    /* (and every other object of rows of 3 or more hidden) */
		s32_video_show_screens(1);
		amiga_display_target(half);
		/* ADAPTIVE is the pacing of the real-time sound clock unless FIXEDPACE says otherwise */
		if (!pace_given && streaming > 0 && !tick_sound && !benchmark_script && !trace_opening)
			adaptive_pacing = true;
		if (benchmark_script)
		{
			s32_board.frame_shown = NULL;
			s32_board.sprites_due = NULL;
		}
		else if (trace_opening)
		{
			s32_board.frame_shown = opening_draw;
			s32_board.sprites_due = opening_sprites;
		}
		else if (adaptive_pacing || menu30 || audio_stats || fx_guard)
			s32_board.frame_shown = draw_game_frame;
		s32_board.sound_at = assets_sound_data;
		s32_board.sound_byte_at = assets_sound_byte;
		s32_board.pcm_at = assets_pcm_byte;
		if (bank)
			sound_chips_attach_pcm22(bank);
		else
			sound_chips_attach_pcm_playback();
		if (streaming) sound_chips_mono_effects();
		sound_cpu_attach();
		sound_z80_calls(old_z80);    /* (OLDZ80: every block of the sound program calls for its time, as before PROF11) */
		multipcm_old_loop = old_pcm;    /* (OLDPCM: the MultiPCM's voices through their first loop) */
		sound_skip_passes = sound_skip;    /* (standard: idle passes skipped, not bit-identical; EXACTSOUND: 0) */
		multipcm_half_ticks = half_fx;    /* (standard: 2, HALFFXSAFE; FULLFX, EXACTSOUND: 0) */
#ifdef ORUNNERS_PROFILE
		sound_program_time = s32_board.time_passes;
		s32_board.time_passes = profiled_sound_time;
		profile_half = half;
#endif
		sound_chips_join_sides(true);
		startup_message("Initialising the game");
		program_reset();
		program_frame_done = frame_done;
		program_frame_state = frame_state;    /* (FRAMESTATE: the variables put in the work RAM each frame, as for the tests' hashes) */
		if (streaming > 0 && !tick_sound && !benchmark_script)
		{
			rt_sound = true;
			fx_guard = false;
			amiga_music_plain_gaps(true);
			rt_time_passes = s32_board.time_passes;
			s32_board.time_passes = NULL;
			rt_frame = s32_board.frame;
			s32_video_pump = sound_pump;
		}
		startup_message("Running");
		amiga_loading_close();
		loading_window = false;
		play_start = deadline = ticks();
#ifdef ORUNNERS_PROFILE
		amiga_profile_start();
		if (sampling && !amiga_sampler_start())
			printf("SAMPLER: could not start\n");
#endif
		program_run();
#ifdef ORUNNERS_PROFILE
		if (sampling) amiga_sampler_stop("P26-SAMPLES.bin");
		profile_display = amiga_display_describe();
#endif
		if (audio_stats) play_end = ticks();
		amiga_audio_stats_row = NULL;
		if (audio_failed)
			error = streaming ? "Music read, decode or AHI playback failed" : "AHI stream write failed";
	}

	if (bench_long_end)
	{
		const double seconds = (double)(bench_long_end - bench_ticks[0]) / clock_hz;
		printf("BENCH: frames %u to %u of Bench-Race.txt in %.2f s: %.2f game ticks/s, %.2f frames/s presented, "
			"%lu drained AHI queue events (unpaced, every frame drawn: compare BENCH runs only with each other; "
			"two runs of one build should agree within about 1%%)\n",
			bench_first, bench_first + BENCH_LONG_COUNT - 1, seconds, BENCH_LONG_COUNT / seconds,
			bench_presented / seconds, (unsigned long)bench_drained);
	}
	else if (bench_long)
		puts("BENCH: the race did not reach the end of the timed frames");
	if (!bench_long && bench_ticks[BENCH_COUNT])
	{
		puts("frame,elapsed_us,sprite_us,draw_us,audio_service_us,present_us");
		for (unsigned i = 1; i <= BENCH_COUNT; ++i)
		{
			const struct frame_cost *c = &measured[i];
			printf("%u,%lu,%lu,%lu,%lu,%lu\n", bench_first + i - 1,
				(unsigned long)((bench_ticks[i] - bench_ticks[i-1]) * 1000000 / clock_hz),
				(unsigned long)((uint64_t)c->sprites * 1000000 / clock_hz),
				(unsigned long)((uint64_t)c->draw * 1000000 / clock_hz),
				(unsigned long)((uint64_t)c->audio * 1000000 / clock_hz),
				(unsigned long)((uint64_t)c->present * 1000000 / clock_hz));
		}
		const uint64_t elapsed = bench_ticks[BENCH_COUNT] - bench_ticks[0];
		if (elapsed) printf("%.2f game ticks/s, %.2f presented frames/s\n",
			(double)BENCH_COUNT * clock_hz / elapsed, (double)bench_presented * clock_hz / elapsed);
		printf("%lu drained AHI queue events during timed frames\n", (unsigned long)bench_drained);
		printf("%u of %u frames presented\n", bench_presented, BENCH_COUNT);
	}
cleanup:
	if (!benchmark_script) save_pad_report();
	if (LowLevelBase) { CloseLibrary(LowLevelBase); LowLevelBase = NULL; }
	if (benchmark_script)
		s32_script_free(benchmark_script);
	if (streaming > 0) amiga_music_close();
	if (!streaming) amiga_audio_close();
	close_timer();
	amiga_display_close();
	if (audio_stats && clock_hz) print_audio_stats();
#ifdef ORUNNERS_PROFILE
	if (profile_display) amiga_profile_report(scene_names, profile_display);
#endif
	if (trace_chime) chime_trace_report();
	if (trace_opening) opening_report();
	free(bank);
	if (error) return startup_error(error);
	return 0;
}


int main(int argc, char **argv)
{
	if (!amiga_heap_open())
	{
		fputs("Could not create the game heap in Fast RAM.\n", stderr);
		return 1;
	}
	const int result = run_game(argc, argv);
	amiga_heap_close();
	return result;
}
