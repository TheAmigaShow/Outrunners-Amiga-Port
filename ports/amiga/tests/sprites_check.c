/* Host check of the Amiga renderer's deferred sprite lists: random lists, swaps, settings and overlays run
   twice, lists drawn at the swap (EAGER) and drawn when a frame shows them, and the sprite buffer the mixer
   reads compared at every frame. Build and run from the repository root:
     cc -O2 -std=gnu11 -Iruntime/include -DORUNNERS_AMIGA ports/amiga/tests/sprites_check.c \
        ports/amiga/workers.c -o sprites_check && ./sprites_check */
#include "../video.c"
#include <stdio.h>

s32_machine s32_board;
bool s32_display_enabled(int screen) { (void)screen; return false; }

static uint64_t rng = 88172645463325252ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 11); }
static uint32_t rom_word(uint32_t place)
{
	uint64_t x = place * 0x9E3779B97F4A7C15ull; x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 32;
	uint32_t w = (uint32_t)x;
	if ((place & 7) == 5) w |= 0xf;          /* terminators now and then */
	if ((place & 3) == 1) w &= 0x0ff00ff0;   /* transparent pens */
	return w;
}
static void put(uint32_t index, uint16_t value) { memcpy(&s32_board.sprite_ram[(index & 0xffff) * 2], &value, 2); }
static bool scenery(uint32_t address) { return (address >> 4) & 1; }

static void make_list(int with_ram)
{
	int number = 0, count = (int)(rnd() % 80);
	for (int i = 0; i < count; i++)
	{
		uint32_t e = 8u * (uint32_t)number;
		unsigned kind = rnd() % 20;
		if (kind == 0)    /* clip */
		{
			put(e, (uint16_t)(0x4000 | (rnd() & 0x3000) | (rnd() % 240)));
			for (int k = 1; k < 8; k++) put(e + k, (uint16_t)(rnd() % 400));
			number++;
		}
		else if (kind == 1)    /* jump on */
		{
			int to = number + 1 + (int)(rnd() % 50);
			put(e, (uint16_t)(0x8000 | (rnd() & 0x2000) | to));
			put(e + 1, (uint16_t)(rnd() % 64)); put(e + 2, (uint16_t)(rnd() % 64));
			number = to;
		}
		else
		{
			uint16_t flags = (uint16_t)(rnd() & 0x33ff);
			if (with_ram && rnd() % 30 == 0) flags |= 0x0400;
			if (rnd() % 8 == 0) flags |= 0x0800;
			bool bits8 = flags & 0x200;
			unsigned sw = 1 + rnd() % 8, sh = 1 + rnd() % 60;
			put(e, flags);
			put(e + 1, (uint16_t)(sh << 8 | (bits8 ? sw : sw << 1)));
			unsigned zoomh = (rnd() % 3 == 0) ? sh * (1 + rnd() % 4) : 1 + rnd() % 120;
			put(e + 2, (uint16_t)((rnd() & 0xf000) | zoomh));
			unsigned w = (rnd() % 3 == 0) ? sw * (bits8 ? 4 : 8) * (1 + rnd() % 3) : 1 + rnd() % 200;
			put(e + 3, (uint16_t)((rnd() & 0xa800) | w));
			put(e + 4, (uint16_t)(rnd() % 300 - 40));
			put(e + 5, (uint16_t)(rnd() % 460 - 60));
			put(e + 6, (uint16_t)rnd());
			put(e + 7, (uint16_t)rnd());
			int taken = ((flags & 0x2000) && (flags & 0x1000)) ? 2 : 0;
			for (int k = 0; k < 8 * taken; k++) put(e + 8 + k, (uint16_t)rnd());
			number += 1 + taken;
		}
	}
	put(8u * (uint32_t)number, 0xc000);
}

static uint64_t hash_shown(void)
{
	uint64_t h = 0xcbf29ce484222325ull;
	for (int s = 0; s < S32_SCREENS; s++)
	{
		const uint8_t *p = (const uint8_t *)video.sprites[s][video.shown_sprites];
		for (size_t i = 0; i < sizeof(video.sprites[s][0]); i++) h = (h ^ p[i]) * 0x100000001b3ull;
	}
	return h;
}

static uint64_t *run(bool defer, int steps, int with_ram, unsigned *count)
{
	static uint64_t results[2][40000];
	uint64_t *out = results[defer];
	rng = 88172645463325252ull + (uint64_t)with_ram;
	memset(&s32_board, 0, sizeof(s32_board));
	static const uint8_t blank[256];
	const uint8_t *tiles[1] = { blank };
	s32_graphics g = { tiles, 1, rom_word, 4, NULL };
	static uint8_t packed[320 * 224 * 2];
	s32_video_init_graphics(&g);
	s32_video_defer_sprites(defer);
	s32_video_set_output(packed, S32_RGB565, false);
	s32_video_set_scenery_filter(scenery);
	s32_video_pair_scenery_rows(true);
	s32_video_show_screens(1);
	unsigned reads = 0;
	for (int step = 0; step < steps; step++)
	{
		make_list(with_ram);
		for (int k = 0; k < 8; k++) s32_board.sprite_control_latched[k] = (uint8_t)rnd();
		if (rnd() % 4) s32_board.sprite_control_latched[6] &= ~1;
		const unsigned r = rnd() % 100;
		s32_video_sprites(r < 90 || r >= 97, r < 95);
		/* the game writes the next list before the frame: the kept list must not see it */
		if (rnd() % 2) make_list(with_ram);
		const unsigned event = rnd() % 200;
		if (event == 0) s32_video_pair_scenery_rows(rnd() & 1);
		if (event == 1) s32_video_set_scenery_filter(rnd() & 1 ? scenery : NULL);
		if (event == 2) s32_video_show_screens(rnd() & 1 ? 1 : 3);
		if (event == 3) s32_video_set_wide_side(rnd() & 1 ? 48 : 0);
		if (event == 4) s32_video_set_output(rnd() & 1 ? packed : NULL, S32_RGB565, rnd() & 1);
		if (event == 5)
		{
			uint8_t list[64] = {0};
			list[1] = 0xc0;    /* (an empty overlay: an end command, as the bytes of sprite RAM) */
			s32_video_overlay_sprites(list, sizeof(list));
			if (reads < 40000) out[reads++] = hash_shown();
			s32_video_overlay_end();
		}
		if (rnd() % 100 < 60)
		{
			s32_video_draw_frame();
			if (reads < 40000) out[reads++] = hash_shown();
		}
	}
	*count = reads;
	return out;
}

int main(void)
{
	for (int with_ram = 0; with_ram < 2; with_ram++)
	{
		unsigned eager_count, deferred_count;
		const uint64_t *eager = run(false, 20000, with_ram, &eager_count);
		const uint64_t *deferred = run(true, 20000, with_ram, &deferred_count);
		if (eager_count != deferred_count || memcmp(eager, deferred, eager_count * sizeof(*eager)))
		{
			printf("sprite buffers differ (lists from sprite RAM %s)\n", with_ram ? "on" : "off");
			return 1;
		}
		printf("%u frames the same (lists from sprite RAM %s)\n", eager_count, with_ram ? "on" : "off");
	}
	return 0;
}
