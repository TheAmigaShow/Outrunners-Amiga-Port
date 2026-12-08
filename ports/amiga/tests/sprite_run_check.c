/* The 68k assembly sprite run (sprite_run.h) against its C, on a 68k: a bare program for QEMU's m68k
   "virt" machine (no AmigaOS), which runs both on many made-up rows and colour caches and compares what
   they write and where they stop. Build with the Amiga compiler as a flat binary at 0x10000, wrap it in an
   ELF (sprite_run_elf.c), then:
     qemu-system-m68k -M virt -cpu m68040 -nographic -kernel sprite_run_check.elf
   It prints a summary on the console and powers the machine off. */
#define ORUNNERS_AMIGA 1
#include "../sprite_run.h"
#include <stddef.h>

#define TTY  ((volatile uint32_t *)0xff008000)    /* goldfish TTY: PUT_CHAR */
#define CTRL ((volatile uint32_t *)0xff009000)    /* virt controller: CMD at +4, 2 = halt */

__asm__(
"	.text\n"
"	.globl _check_entry\n"
"_check_entry:\n"
"	lea 0x200000,sp\n"
"	jsr _main\n"
"	moveq #2,d0\n"
"	move.l d0,0xff009004\n"
"1:	bra 1b\n"
);

void *memset(void *to, int value, unsigned long size)
{
	uint8_t *p = to;
	while (size--) *p++ = (uint8_t)value;
	return to;
}

static void put(const char *text)
{
	while (*text) TTY[0] = (uint8_t)*text++;
}

static void put_number(unsigned long n)
{
	char digits[12];
	int i = 0;
	do digits[i++] = (char)('0' + n % 10); while (n /= 10);
	while (i) TTY[0] = (uint8_t)digits[--i];
}

/* (all state at a fixed address: the flat binary has no relocations) */
static struct state
{
	uint32_t seed;
	uint16_t sprites[322];
	sprite_color cache[256];
	uint16_t wide_c[322], wide_asm[322];
	uint8_t narrow_c[322], narrow_asm[322];
	uint32_t words[80];
	uint16_t word_of[420], lookup[256], row_c[1300], row_asm[1300];
	uint8_t shift_of[420], skip_of[420];
	uint8_t tile_pens[64];
	uint16_t tile_colors[16];
} *const state = (struct state *)0x100000;
#define seed (state->seed)
#define sprites (state->sprites)
#define cache (state->cache)
#define wide_c (state->wide_c)
#define wide_asm (state->wide_asm)
#define narrow_c (state->narrow_c)
#define narrow_asm (state->narrow_asm)

static unsigned random(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed;
}

/* A row of sprite pixels from a few values, in runs, with transparent stretches; the cache holds most
   of them, some hidden (colour 0x10000), and stale entries */
static void make_case(void)
{
	unsigned values[8];
	for (int i = 0; i < 8; i++)
		values[i] = random() & 7 ? random() & 0xffff : 0xffff;
	for (int i = 0; i < 256; i++)
	{
		cache[i].tag = random() & 1 ? 0 : random() & 0xffff;    /* (as in the game: never 0x10000, the tag of the transparent 0xffff) */
		cache[i].color = random() & 0xffff;
	}
	for (int i = 0; i < 8; i++)
		if (values[i] != 0xffff && (random() & 7))
		{
			sprite_color *entry = cache + ((values[i] ^ (values[i] >> 7)) & 255);
			entry->tag = values[i] + 1;
			entry->color = random() & 15 ? random() & 0xffff : 0x10000 + (random() & 1);
		}
	for (int x = 0; x < 322; )
	{
		const unsigned value = values[random() & 7];
		int run = 1 + (random() & 31);
		while (run-- && x < 322) sprites[x++] = (uint16_t)value;
	}
}

/* A row of a scaled sprite: random source words (some ending the row), columns stepping through them
   at a random zoom, 4 or 8 bits a pen, flipped or not, through a pen table or not */
static unsigned long column_check(unsigned long *written)
{
	unsigned long wrong = 0;
	for (int round = 0; round < 20000; round++)
	{
		const int bits = random() & 1 ? 8 : 4;
		const unsigned mask = (1u << bits) - 1;
		const unsigned end_pen = random() & 3 ? mask : 0;
		for (int i = 0; i < 80; i++)
		{
			state->words[i] = random();
			if ((random() & 7) == 0) state->words[i] |= mask;
			if ((random() & 3) == 0) state->words[i] &= 0x0ff00ff0;
		}
		for (int i = 0; i < 256; i++)
			state->lookup[i] = random() & 3 ? (uint16_t)(random() | 1) : 0xffff;
		const unsigned step = 0x2000 + (random() & 0x3ffff);
		const int count = (int)(random() % 420);
		unsigned phase = random() & 0xffff;
		int used = 0;
		for (int i = 0; i < count; i++, phase += step)
		{
			unsigned col = phase >> 16;
			if ((bits == 4 ? col >> 3 : col >> 2) >= 80) break;
			state->word_of[i] = (uint16_t)(bits == 4 ? col >> 3 : col >> 2);
			state->shift_of[i] = (uint8_t)(32 - bits - ((col * bits) & 31));
			state->skip_of[i] = (uint8_t)(state->shift_of[i] == 0 || state->shift_of[i] == 32 - bits ? end_pen : 0);
			used++;
		}
		const int dx = random() & 1 ? 1 : -1;
		const uint16_t *lookup = random() & 1 ? state->lookup : NULL;
		const unsigned color = 0x8000 | (random() & 0x7ff0);
		for (int i = 0; i < 1300; i++) state->row_c[i] = state->row_asm[i] = 0x1234;
		sprite_columns_c(state->row_c + 650, state->words, state->word_of, state->shift_of, state->skip_of, used, dx, lookup, color, mask);
		s32_sprite_columns(state->row_asm + 650, state->words, state->word_of, state->shift_of, state->skip_of, used, dx, lookup, color, mask);
		int same = 1;
		for (int i = 0; i < 1300; i++)
		{
			if (state->row_c[i] != state->row_asm[i]) same = 0;
			if (state->row_c[i] != 0x1234) (*written)++;
		}
		if (!same) wrong++;
	}
	return wrong;
}

/* Tile rows: random pens (some 0) and colours, read forwards or backwards, mapped and laid over */
static unsigned long tile_check(unsigned long *written)
{
	unsigned long wrong = 0;
	for (int round = 0; round < 50000; round++)
	{
		for (int i = 0; i < 64; i++) state->tile_pens[i] = (uint8_t)(random() & 3 ? random() & 15 : 0);
		for (int i = 0; i < 16; i++) state->tile_colors[i] = (uint16_t)random();
		const int delta = random() & 1 ? 1 : -1;
		const int n = (int)(random() % 18);
		const uint8_t *pens = state->tile_pens + 24;
		const int over = random() & 1;
		for (int i = 0; i < 1300; i++) state->row_c[i] = state->row_asm[i] = (uint16_t)(0x1234 + i);
		if (over)
		{
			tile_over_c(state->row_c + 650, pens, delta, n, state->tile_colors);
			s32_tile_over16(state->row_asm + 650, pens, delta, n, state->tile_colors);
		}
		else
		{
			tile_map_c(state->row_c + 650, pens, delta, n, state->tile_colors);
			s32_tile_map16(state->row_asm + 650, pens, delta, n, state->tile_colors);
		}
		int same = 1;
		for (int i = 0; i < 1300; i++)
		{
			if (state->row_c[i] != state->row_asm[i]) same = 0;
			if (state->row_c[i] != (uint16_t)(0x1234 + i)) (*written)++;
		}
		if (!same) wrong++;
	}
	return wrong;
}

int main(void)
{
	unsigned long cases = 0, runs = 0, written = 0, wrong = 0;    /* (runs, written: the sprite run summary) */
	seed = 12345;
	for (int round = 0; round < 3000; round++)
	{
		make_case();
		cases++;
		for (int x = 0; x <= 320; x += 2)
		{
			for (int i = 0; i < 322; i++)
			{
				wide_c[i] = wide_asm[i] = 0x5a5a;
				narrow_c[i] = narrow_asm[i] = 0xa5;
			}
			const int c16 = sprite_run_c(sprites, wide_c, true, cache, x);
			const int a16 = s32_sprite_run16(sprites, wide_asm, cache, x);
			const int c8 = sprite_run_c(sprites, narrow_c, false, cache, x);
			const int a8 = s32_sprite_run8(sprites, narrow_asm, cache, x);
			runs += 2;
			written += (unsigned long)(c16 - x) + (unsigned long)(c8 - x);
			int same = c16 == a16 && c8 == a8;
			for (int i = 0; i < 322 && same; i++)
				same = wide_c[i] == wide_asm[i] && narrow_c[i] == narrow_asm[i];
			if (!same)
			{
				if (!wrong)
				{
					put("first difference: case ");
					put_number(cases);
					put(" x ");
					put_number((unsigned long)x);
					put(" C stops at ");
					put_number((unsigned long)c16);
					put("/");
					put_number((unsigned long)c8);
					put(", asm at ");
					put_number((unsigned long)a16);
					put("/");
					put_number((unsigned long)a8);
					put("\n");
				}
				wrong++;
			}
		}
	}
	unsigned long tile_pixels = 0;
	const unsigned long tile_wrong = tile_check(&tile_pixels);
	put("tile rows, 68k assembly against C: 50000 rows, ");
	put_number(tile_pixels);
	put(" pixels written, ");
	put_number(tile_wrong);
	put(tile_wrong ? " DIFFERENT\n" : " different\n");
	unsigned long column_pixels = 0;
	const unsigned long column_wrong = column_check(&column_pixels);
	put("sprite columns, 68k assembly against C: 20000 rows, ");
	put_number(column_pixels);
	put(" pixels written, ");
	put_number(column_wrong);
	put(column_wrong ? " DIFFERENT\n" : " different\n");
	put("sprite run, 68k assembly against C: ");
	put_number(cases);
	put(" rows, ");
	put_number(runs);
	put(" runs, ");
	put_number(written);
	put(" pixels written, ");
	put_number(wrong);
	put(wrong ? " DIFFERENT\n" : " different\n");
	return wrong != 0 || column_wrong != 0 || tile_wrong != 0;
}
