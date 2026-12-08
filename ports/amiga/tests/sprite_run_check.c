/* The 68k assembly sprite run (sprite_run.h) against its C, on a 68k: a bare program for QEMU's m68k
   "virt" machine (no AmigaOS), which runs both on many made-up rows and colour caches and compares what
   they write and where they stop. Build with the Amiga compiler as a flat binary at 0x10000, wrap it in an
   ELF (sprite_run_elf.c), then:
     qemu-system-m68k -M virt -cpu m68040 -nographic -kernel sprite_run_check.elf
   It prints a summary on the console and powers the machine off. */
#define ORUNNERS_AMIGA 1
#include "../sprite_run.h"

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

int main(void)
{
	unsigned long cases = 0, runs = 0, written = 0, wrong = 0;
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
	put("sprite run, 68k assembly against C: ");
	put_number(cases);
	put(" rows, ");
	put_number(runs);
	put(" runs, ");
	put_number(written);
	put(" pixels written, ");
	put_number(wrong);
	put(wrong ? " DIFFERENT\n" : " different\n");
	return wrong != 0;
}
