/**
 *    Name:        sound_cpu.c
 *    Description: runs the decompiled sound program on the board's time: the Z80's timing model
 *    Version:     0.1.0
 *    Created:     13-10-2026
 *    Modified:    13-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The sound program is C (src/sound/, tools/decompile_sound.py) and keeps the Z80's time itself: every
 *    basic block of the original starts with z80_block(cycles). The rules, the same tools/core/system32/reference/sound
 *    keeps for MAME's Z80 so that the two compare sample for sample:
 *      - the Z80's time counts in its own cycles and moves on by each block's cycles (tools/z80/timing.py),
 *        the extra cycles of a condition's longer way, and 21 for every round of a block move but its
 *        last; the board's time is 2.5 board cycles a Z80 cycle (20 MHz against 8), rounded down;
 *      - when a block starts, the YM3438 timers due by then run out, and an interrupt is taken if the
 *        line is up and the Z80 lets interrupts in (not right after an EI that ended the block before):
 *        13 cycles and one count of the refresh register, then sound_irq(); after it returns the same is
 *        looked at again;
 *      - the refresh register counts the opcode fetches: every block's (tools/z80/timing.py fetches), two
 *        for every round of a block move but its last, and one for an interrupt; it starts at 0;
 *      - everything a block reads and writes happens at the time it starts;
 *      - the board runs the program whenever its time moves on (s32_board.time_passes): from its reset
 *        once the I/O chip lets the Z80 run, then the main loop again and again until the Z80's time is
 *        past the board's (the loop's top is where it waits, sound_symbols.txt's "loop" line); while the
 *        Z80 is held in reset, only the timers run.
 */
#include "sound/support.h"
#include "sound/chips.h"
#include "s32/byte_order.h"

#include <stdio.h>

#define INTERRUPT_CYCLES 13

/* the board's time when the Z80 has run 'cycles' */
static uint64_t board_time(uint64_t cycles)
{
	_Static_assert(2 * S32_CPU_CLOCK == 5 * S32_SOUND_CLOCK, "Multi 32 board to Z80 clock ratio");
	return cycles * 2 + cycles / 2;
}

/* the first Z80 cycle at or after the board's 'time' */
static uint64_t z80_time(uint64_t time)
{
	return time / 5 * 2 + ((unsigned)(time % 5) * 2 + 4) / 5;
}

/* the sound program's ways in (sound_symbols.txt) */
void sound_reset(void);
void sound_irq(void);
void sound_main_loop(void);

static struct
{
	bool interrupts;        /* IFF1 */
	bool after_ei;          /* EI ended the block before */
	bool line;              /* the board's interrupt line to the Z80 */
	bool held;              /* in reset */
	bool running;           /* past the reset code: the main loop runs */
} z80 = { false, false, false, true, false };

/* The Z80's time. A block only moves it on, unless the block has more to see to: a YM3438 timer due by
   its start (from sound_next_timer_z80 on), an interrupt it may take, or the EI that ended the block
   before; then z80_block_events does it all, by the rules at the top */
struct sound_z80_clock sound_z80;    /* (sound/support.h: z80_block's usual case reads it where it is called) */
bool sound_z80_call;    /* sound_z80_calls */
/* SOUNDSKIP (a trial, not the original's timing): a pass of the main loop that changed nothing outside its
   interrupts (no byte of memory, no chip register given another value: a voice, register or address
   chosen again is no change) is taken to be idle, and up to sound_skip_passes of the passes after it only
   move the clock on by its cycles, in steps, the interrupts and timers coming as they fall due; then a
   pass runs again. 0: every pass runs (the original's timing, bit-identical) */
static uint32_t sound_writes;    /* (the changes counted) */
static uint8_t pcm_voice, pcm_register, pcm_shadow[32][8], fm_address[2], fm_shadow[2][256];

void sound_skip_note(uint16_t address, uint8_t value)
{
	if (address == 0xc001u) { pcm_voice = value; return; }
	if (address == 0xc002u) { pcm_register = value; return; }
	if (address == 0xc000u)
	{
		uint8_t *const shadow = &pcm_shadow[pcm_voice & 31][pcm_register & 7];
		if (*shadow != value || !(pcm_register < 8)) sound_writes++;
		*shadow = value;
		return;
	}
	if (s32_z80_read(address) != value) sound_writes++;
}
int sound_skip_passes;
uint32_t sound_skip_counts[3];    /* (SOUNDSKIP: passes run, passes skipped, runs found idle) */
static uint32_t irq_writes;
static uint64_t irq_cycles;

/* whether the next block has more to see to than its time (z80_block) */
static bool events_due(void)
{
	return (z80.interrupts && z80.line) || z80.after_ei;
}

static void attend(void)
{
	sound_z80.attention = events_due() || sound_z80_call;
}

void sound_z80_calls(bool always)
{
	sound_z80_call = always;
	attend();
}

/* sound_next_timer_z80: the first Z80 cycle whose board time is sound_next_timer or later, from the
   block's on (sound_chips.c sets it to 0 when the timer moves, for the next block to see to). The Z80
   cycles to it come from a 32-bit division, then a step or two either way makes them exact. */
static void time_next_timer(void)
{
	const uint64_t base = sound_z80.clock, at = board_time(base), due = sound_next_timer;

	if (due == UINT64_MAX)
	{
		sound_next_timer_z80 = UINT64_MAX;
		return;
	}
	if (due <= at)
	{
		sound_next_timer_z80 = base;
		return;
	}
	const uint64_t span = due - at;
	uint64_t cycle = base + (span < 0x40000000u ? (uint32_t)span * 2u / 5u : span * 2 / 5);
	while (cycle > base && board_time(cycle - 1) >= due)
		cycle--;
	while (board_time(cycle) < due)
		cycle++;
	sound_next_timer_z80 = cycle;
}

#ifdef ORUNNERS_PROFILE
extern uint32_t sound_profile_slow;
#endif
static void z80_block_events(int cycles, int fetches)
{
#ifdef ORUNNERS_PROFILE
	sound_profile_slow++;
#endif
	for (;;)
	{
		const uint64_t time = board_time(sound_z80.clock);
		if (time >= sound_next_timer)
			sound_chips_timers_due(time);
		if (!z80.interrupts || z80.after_ei || !z80.line)
			break;
		z80.interrupts = false;
		const uint64_t irq_start = sound_z80.clock;
		const uint32_t writes_before = sound_writes;
		sound_z80.clock += INTERRUPT_CYCLES;
		sound_z80.refresh++;
		sound_irq();
		irq_writes += sound_writes - writes_before;
		irq_cycles += sound_z80.clock - irq_start;
	}
	z80.after_ei = false;
	attend();
	time_next_timer();
	sound_z80.block_clock = sound_z80.clock;
	sound_z80.clock += (uint64_t)cycles;
	sound_z80.block_refresh = sound_z80.refresh;
	sound_z80.refresh += (uint32_t)fetches;
}

#ifdef ORUNNERS_PROFILE
/* (the profiling build: the Z80's blocks, those that took the slow path, and its clock, per window) */
uint32_t sound_profile_blocks, sound_profile_slow;
uint64_t sound_profile_z80_clock(void)
{
	return sound_z80.clock;
}
#endif

/* (the call z80_block makes when it sees 'attention' or a timer due; with sound_z80_calls every block's,
   as before the usual case moved to the header) */
void z80_block_call(int cycles, int fetches)
{
	if (events_due() || sound_z80.clock >= sound_next_timer_z80)
	{
		z80_block_events(cycles, fetches);
		return;
	}
	sound_z80.block_clock = sound_z80.clock;
	sound_z80.clock += (uint64_t)cycles;
	sound_z80.block_refresh = sound_z80.refresh;
	sound_z80.refresh += (uint32_t)fetches;
}

uint64_t sound_access_time(void)
{
	return board_time(sound_z80.block_clock);
}

uint8_t refresh_read(int fetches)
{
	return (uint8_t)((sound_z80.block_refresh + (uint32_t)fetches) & 0x7f);
}

bool interrupts_enabled(void)
{
	return z80.interrupts;
}

void z80_cycles(int cycles)
{
	sound_z80.clock += (uint64_t)cycles;
}

void interrupts_on(void)
{
	z80.interrupts = true;
	attend();
}

void interrupts_on_after_block(void)
{
	z80.interrupts = true;
	z80.after_ei = true;
	attend();
}

void interrupts_off(void)
{
	z80.interrupts = false;
	attend();
}

uint16_t z80_read16(uint16_t address)
{
	const uint8_t low = s32_z80_read(address);
	return (uint16_t)(low | s32_z80_read((uint16_t)(address + 1)) << 8);
}

void z80_write16(uint16_t address, uint16_t value)
{
	if (sound_skip_passes)
	{
		sound_skip_note(address, (uint8_t)value);
		sound_skip_note((uint16_t)(address + 1), (uint8_t)(value >> 8));
	}
	s32_z80_write(address, (uint8_t)value);
	s32_z80_write((uint16_t)(address + 1), (uint8_t)(value >> 8));
}

uint8_t port_in(uint8_t port)
{
	return s32_z80_in(port);
}

void port_out(uint8_t port, uint8_t value)
{
	if (sound_skip_passes && port != 0xc1u)    /* (0xC1: the interrupt's acknowledge) */
	{
		if ((port & 0xf1u) == 0x80u) fm_address[(port >> 1) & 1] = value;
		else if ((port & 0xf1u) == 0x81u)
		{
			uint8_t *const shadow = &fm_shadow[(port >> 1) & 1][fm_address[(port >> 1) & 1]];
			if (*shadow != value) sound_writes++;
			*shadow = value;
		}
		else sound_writes++;
	}
	/* the MultiPCM's samples up to now come from the banks as they were */
	if ((port & 0xf0) == 0xb0)
		sound_chips_pcm_banks_changing();
	s32_z80_out(port, value);
}

void move_block(uint16_t source, uint16_t destination, uint16_t count, bool upward)
{
	const uint32_t rounds = count ? count : 0x10000;
	if (sound_skip_passes) sound_writes++;

	for (uint32_t round = 0; round < rounds; round++)
	{
		s32_z80_write(destination, s32_z80_read(source));
		if (source >= 0xe000 && destination >= 0xe000)    /* (a byte of the RAM to another: its place along) */
			s32_order_moved(&s32_board.shared_ram[destination & 0x1fff], &s32_board.shared_ram[source & 0x1fff], 1);
		source = (uint16_t)(upward ? source + 1 : source - 1);
		destination = (uint16_t)(upward ? destination + 1 : destination - 1);
	}
	sound_z80.clock += 21 * (uint64_t)(rounds - 1);
	sound_z80.refresh += 2 * (rounds - 1);
}

void sound_invalid_jump(uint32_t address)
{
	if (s32_board.log)
	{
		char message[64];
		snprintf(message, sizeof(message), "sound program: a jump to %04X, past its table", (unsigned)address);
		s32_board.log(message);
	}
}

/* ---- the board's side ---- */

static void on_time_passes(uint64_t until)
{
	if (z80.held)
	{
		sound_chips_timers_due(until);
		if (sound_z80.clock < z80_time(until))
			sound_z80.clock = z80_time(until);
		return;
	}
	if (!z80.running)
	{
		z80.running = true;
		sound_reset();
	}
	if (!sound_skip_passes)
	{
		while (board_time(sound_z80.clock) < until)
			sound_main_loop();
		return;
	}
	/* (SOUNDSKIP: see sound_skip_passes) */
	static uint64_t idle_cycles;
	static uint32_t idle_fetches;
	static int skipped;
	while (board_time(sound_z80.clock) < until)
	{
		if (idle_cycles && skipped < sound_skip_passes)
		{
			uint64_t left = idle_cycles;
			uint32_t fetches = idle_fetches;
			while (left)
			{
				const int step = left > 200u ? 200 : (int)left;
				const int fetch = fetches > 40u ? 40 : (int)fetches;
				z80_block(step, fetch);
				left -= (uint64_t)step;
				fetches -= (uint32_t)fetch;
			}
			sound_skip_counts[1]++;
			skipped++;
			continue;
		}
		const uint64_t start = sound_z80.clock;
		const uint32_t refresh = sound_z80.refresh, writes = sound_writes;
		irq_writes = 0;
		irq_cycles = 0;
		sound_main_loop();
		skipped = 0;
		const uint64_t spent = sound_z80.clock - start - irq_cycles;
		idle_cycles = sound_writes - writes == irq_writes && spent < 20000u ? spent : 0;
		sound_skip_counts[0]++;
		sound_skip_counts[2] += idle_cycles != 0;
		idle_fetches = sound_z80.refresh - refresh;
	}
}

static void on_sound_irq(bool asserted, uint8_t vector)
{
	(void)vector;    /* interrupt mode 1: always 0038 */
	z80.line = asserted;
	attend();
}

static void on_sound_reset(bool held)
{
	if (held)
	{
		if (sound_music_command) sound_music_command(0, 0x1f);
		z80.running = false;
		z80.interrupts = false;
		z80.after_ei = false;
		sound_z80.refresh = 0;
	}
	z80.held = held;
	attend();
}

/* Hooks the sound program to the board; s32_board.sound_rom and the chips have to be set */
void sound_cpu_attach(void)
{
	/* the tables the program reads by name, where the chip (or the assets) has them */
	for (size_t index = 0; index < sound_table_count; index++)
		*sound_tables[index].data = s32_sound_rom_at(sound_tables[index].address);
	sound_z80.clock = z80_time(s32_board.cycles);
	sound_z80.block_clock = 0;    /* (the accesses' time before the first block, as s32_init leaves the board's) */
	s32_board.time_passes = on_time_passes;
	s32_board.sound_irq_changed = on_sound_irq;
	s32_board.sound_reset_changed = on_sound_reset;
}
