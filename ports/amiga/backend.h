#ifndef ORUNNERS_AMIGA_BACKEND_H
#define ORUNNERS_AMIGA_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool amiga_loading_open(void);
void amiga_loading_line(const char *text);
void amiga_loading_wait_return(void);
void amiga_loading_close(void);
/* The assets out of PROGDIR:orunners.zip into 'assets' when it holds no game yet: NULL, or what failed */
const char *amiga_first_run(const char *assets, void (*progress)(const char *));

enum amiga_display_mode { AMIGA_AGA, AMIGA_RTG, AMIGA_P96 };
const char *amiga_display_open(enum amiga_display_mode requested);
const char *amiga_display_test(void);
void amiga_display_target(bool half);
void amiga_video_request_double(bool enabled);
void amiga_video_use_c_mixer(bool enabled);
void amiga_video_use_old_rows(bool enabled);
void amiga_video_use_old_sky(bool enabled);
void amiga_video_use_old_draw(bool enabled);    /* (OLDDRAW: the sprite rows and road runs as in PROF20) */
/* (profiling builds, SAMPLE: where the game's task is, a thousand times a second; sampler.c) */
bool amiga_sampler_start(void);
void amiga_sampler_stop(const char *path);
bool amiga_video_c_mixer(void);
bool amiga_video_frame_double(void);
void amiga_display_close(void);
void amiga_display_set_mode(uint32_t mode);    /* (PROF26: the settings' screen mode; 0xffffffff automatic) */

/* PROF26: the settings window (settings.c) and its saved settings, ENV(ARC):OutRunners060.prefs */
enum { AMIGA_DETAIL_HIGH, AMIGA_DETAIL_MEDIUM, AMIGA_DETAIL_LOW };
typedef struct {
	int detail;
	bool pixels_double, sound_skip, half_fx, exact_sound, adaptive, live_music;
	uint32_t mode;
} amiga_settings;
void amiga_settings_defaults(amiga_settings *s);
bool amiga_settings_load(amiga_settings *s);
bool amiga_settings_save(const amiga_settings *s);
bool amiga_settings_shift_held(void);
bool amiga_settings_window(amiga_settings *s);
bool amiga_display_frame(const uint32_t *pixels);
bool amiga_display_events(bool keys[128]);

enum { FX_RECOVERY_NORMAL = 768, FX_RECOVERY_SHORT = 512 };
/* Duration of the detailed race-start chime trace. */
enum { RACE_START_DRIVING_TICKS = 300 };
bool amiga_music_effects_below(unsigned blocks);
bool amiga_music_effects_low(void);
unsigned amiga_music_effects_lead(void);
void amiga_music_plain_gaps(bool plain);
int amiga_music_start(const char *assets, unsigned recovery_frames, bool auto_gain);
bool amiga_music_effects(const int32_t *samples, size_t frames);
void amiga_music_close(void);

struct amiga_audio_stats {
	uint32_t writes, output_frames, drains, short_blocks, missing_fx, held_fx;
	unsigned peak;
	uint64_t sum_squares;
	/* Only the producer updates delivery timing. */
	uint32_t delivery_intervals, late_deliveries;
	uint64_t delivery_ticks, longest_delivery_ticks;
	/* The AHI writer: the effects ready (frames) as each block is mixed, and the blocks that found too few */
	uint32_t lead_min, lead_blocks, underruns;
	uint64_t lead_sum;
};
void amiga_audio_delivery(struct amiga_audio_stats *row);
/* Selected by the game task. The AHI writer owns the output counters. */
extern struct amiga_audio_stats *volatile amiga_audio_stats_row;

bool amiga_audio_open(bool compact);
bool amiga_audio_queue(const int16_t *samples, size_t frames, unsigned missing_fx, unsigned held_fx);
uint32_t amiga_audio_drained(void);
unsigned amiga_audio_last_peak8(void);
void amiga_audio_close(void);

#ifdef ORUNNERS_PROFILE
/* the profiling build (profile.c) */
uint32_t amiga_profile_audio_start(void);
uint32_t amiga_profile_clock(void);    /* (MIXBENCH) */
double amiga_profile_clock_hz(void);
void amiga_profile_audio_end(uint32_t start);
void amiga_profile_start(void);
void amiga_profile_tick(bool drawn, bool presented, bool doubled, bool half, unsigned scene);
void amiga_profile_report(const char *const *scene_names, const char *display);
const char *amiga_display_describe(void);
enum { AMIGA_PROFILE_SOUND_FRAMES, AMIGA_PROFILE_EFFECTS_SAMPLES, AMIGA_PROFILE_EXTRA_FRAMES, AMIGA_PROFILE_RING_WAITS,
	AMIGA_PROFILE_AUDIO_BLOCKS, AMIGA_PROFILE_SHORT_BLOCKS, AMIGA_PROFILE_AHI_DRAINS,
	AMIGA_PROFILE_COUNTS };
void amiga_profile_count(int which, uint32_t n);
#define AMIGA_PROFILE_COUNT(which, n) amiga_profile_count(which, n)
#else
#define AMIGA_PROFILE_COUNT(which, n) ((void)0)
#endif

#endif
