/* The sprite-only stretch of a row in the direct renderer (video.c), in C and in 68k assembly: the
   assembly is used on the Amiga unless ORUNNERS_C_MIXER is defined, and tests/sprite_run_check.c checks
   that the two agree on a 68k. */
#ifndef ORUNNERS_SPRITE_RUN_H
#define ORUNNERS_SPRITE_RUN_H

#include <stdbool.h>
#include <stdint.h>

/* A fully visible sprite pen above both tilemaps has a single packed result
   for the frame, including the shadow flag. An impossible tag marks a miss. */
typedef struct sprite_color { unsigned tag, color; } sprite_color;

/* From x (even), the pairs of sprite pixels that are both in the colour cache and shown: their colours
   are written, and where it stopped is returned (320 at the end of the row). A pair with a pixel not yet
   in the cache stops it, for visible_sprite to look that up. The 68k version keeps the last pair and its
   colours in registers, so a run of the same two pixels is one compare and one store. */
static int sprite_run_c(const uint16_t *sprites, void *out, bool wide, const sprite_color *cache, int x)
{
	for (; x < 320; x += 2)
	{
		const unsigned left = sprites[x], right = sprites[x + 1];
		const sprite_color *a = cache + ((left ^ (left >> 7)) & 255), *b = cache + ((right ^ (right >> 7)) & 255);
		if (a->tag != left + 1 || a->color > 0xffff || b->tag != right + 1 || b->color > 0xffff)
			break;
		if (wide)
		{
			((uint16_t *)out)[x] = (uint16_t)a->color;
			((uint16_t *)out)[x + 1] = (uint16_t)b->color;
		}
		else
		{
			((uint8_t *)out)[x] = (uint8_t)a->color;
			((uint8_t *)out)[x + 1] = (uint8_t)b->color;
		}
	}
	return x;
}

#if defined(ORUNNERS_AMIGA) && defined(__mc68000__) && !defined(ORUNNERS_C_MIXER)
#define SPRITE_RUN_ASM 1
int s32_sprite_run16(const uint16_t *sprites, uint16_t *out, const sprite_color *cache, int x);
int s32_sprite_run8(const uint16_t *sprites, uint8_t *out, const sprite_color *cache, int x);
__asm__(
"	.text\n"
"	.even\n"
"| (the one pixel of the pair in d1, zero-extended: its colour to REG, or out when not cached or not shown)\n"
"	.macro sprite_colour reg, out\n"
"	move.l d1,d2\n"
"	lsr.l #7,d2\n"
"	eor.l d1,d2\n"
"	and.l d7,d2\n"
"	addq.l #1,d1\n"
"	cmp.l (a2,d2.l*8),d1\n"
"	jne \\out\n"
"	move.l 4(a2,d2.l*8),\\reg\n"
"	cmp.l d6,\\reg\n"
"	jcc \\out\n"
"	.endm\n"
"| (sprites, out, cache, x on the stack; x in d0 back)\n"
"	.macro sprite_run name, bytes\n"
"	.globl _\\name\n"
"_\\name:\n"
"	movem.l d2-d7/a2,-(sp)\n"
"	move.l 32(sp),a0\n"
"	move.l 36(sp),a1\n"
"	move.l 40(sp),a2\n"
"	move.l 44(sp),d4\n"
"	lea (a0,d4.l*2),a0\n"
"	.if \\bytes == 2\n"
"	lea (a1,d4.l*2),a1\n"
"	.else\n"
"	add.l d4,a1\n"
"	.endif\n"
"	move.l #0x10000,d6\n"
"	move.l #255,d7\n"
"	cmp.l #320,d4\n"
"	jge 3f\n"
"	move.l (a0),d0\n"
"	jra 4f\n"
"| (d5: the last pair written, d3 its colours; the first pair has none to match)\n"
"1:	move.l (a0),d0\n"
"	cmp.l d5,d0\n"
"	jeq 2f\n"
"4:	move.l d0,d1\n"
"	clr.w d1\n"
"	swap d1\n"
"	sprite_colour d3, 3f\n"
"	moveq #0,d1\n"
"	move.w d0,d1\n"
"	sprite_colour d1, 3f\n"
"	.if \\bytes == 2\n"
"	swap d3\n"
"	move.w d1,d3\n"
"	.else\n"
"	lsl.w #8,d3\n"
"	move.b d1,d3\n"
"	.endif\n"
"	move.l d0,d5\n"
"	.if \\bytes == 2\n"
"2:	move.l d3,(a1)+\n"
"	.else\n"
"2:	move.w d3,(a1)+\n"
"	.endif\n"
"	addq.l #4,a0\n"
"	addq.l #2,d4\n"
"	cmp.l #320,d4\n"
"	jlt 1b\n"
"3:	move.l d4,d0\n"
"	movem.l (sp)+,d2-d7/a2\n"
"	rts\n"
"	.endm\n"
"	sprite_run s32_sprite_run16, 2\n"
"	sprite_run s32_sprite_run8, 1\n"
);
#endif

#endif
