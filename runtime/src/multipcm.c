/**
 *    Name:        multipcm.c
 *    Description: Yamaha YMW-258-F (Sega 315-5560) "MultiPCM": the Multi 32's sample player
 *    Version:     0.1.0
 *    Created:     21-10-2026
 *    Modified:    21-10-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    Behavior follows MAME's sound/multipcm.cpp and sound/gew.cpp (Miguel Angel Horna) sample for sample:
 *    the tables are worked out with the same float arithmetic, and every sample the same way.
 *    tools/core/system32/reference/sound/chipcheck.cpp compares the two. MAME's terms are in
 *    tools/core/system32/reference/mame/LICENSE.
 *
 *    Voice registers: 0 pan (high nibble) and effect send (low); 1 the sample (bit 0 of register 2 is its
 *    ninth bit); 2-3 the pitch (ooooppppppppppxx: a 4-bit signed octave and 10 bits); 4 key on (bit 7); 5
 *    the level to reach (bits 1-7, 0 the loudest) and whether to glide to it (bit 0 clear); 6 the LFO
 *    frequency and pitch depth; 7-9 the envelope (attack, decay 1, decay level, decay 2, key rate scale,
 *    release); 10 the amplitude depth. A sample's header in the ROM, 12 bytes at 12 x its number, loads
 *    6-10 when register 1 is written.
 */
#include "s32/multipcm.h"

#include <math.h>
#include <string.h>

#define TL_SHIFT   12
#define EG_SHIFT   16
#define LFO_SHIFT  8
#define CLOCK_DIVIDER 224

enum
{
	ATTACK,
	DECAY1,
	DECAY2,
	RELEASE
};

/* Times are based on a 44100 Hz timebase */
static const double base_times[64] = {
	0,          0,          0,          0,
	6222.95,    4978.37,    4148.66,    3556.01,
	3111.47,    2489.21,    2074.33,    1778.00,
	1555.74,    1244.63,    1037.19,    889.02,
	777.87,     622.31,     518.59,     444.54,
	388.93,     311.16,     259.32,     222.27,
	194.47,     155.60,     129.66,     111.16,
	97.23,      77.82,      64.85,      55.60,
	48.62,      38.91,      32.43,      27.80,
	24.31,      19.46,      16.24,      13.92,
	12.15,      9.75,       8.12,       6.98,
	6.08,       4.90,       4.08,       3.49,
	3.04,       2.49,       2.13,       1.90,
	1.72,       1.41,       1.18,       1.04,
	0.91,       0.73,       0.59,       0.50,
	0.45,       0.45,       0.45,       0.45
};

static const float lfo_frequencies[8] = { 0.168f, 2.019f, 3.196f, 4.206f, 5.215f, 5.888f, 6.224f, 7.066f };    /* Hz */
static const float phase_scale_limits[8] = { 0.0f, 3.378f, 5.065f, 6.750f, 10.114f, 20.170f, 40.180f, 79.307f };    /* cents */
static const float amplitude_scale_limits[8] = { 0.0f, 0.4f, 0.8f, 1.5f, 3.0f, 6.0f, 12.0f, 24.0f };    /* dB */

/* register 1's value -> voice: every eighth number picks none */
static const int value_to_voice[32] = {
	0, 1, 2, 3, 4, 5, 6, -1,
	7, 8, 9, 10, 11, 12, 13, -1,
	14, 15, 16, 17, 18, 19, 20, -1,
	21, 22, 23, 24, 25, 26, 27, -1
};

/* The tables, the same for every chip on the same clock (MAME works them out in device_start) */
static struct
{
	float rate;
	uint32_t attack_step[0x40];
	uint32_t decay_release_step[0x40];
	uint32_t freq_step[0x400];
	int32_t left_pan[0x800];
	int32_t right_pan[0x800];
	int32_t linear_to_exp_volume[0x400];
	int32_t total_level_steps[2];
	int32_t pitch_table[256];
	int32_t pitch_scale_tables[8][256];
	int32_t amplitude_table[256];
	int32_t amplitude_scale_tables[8][256];
} tables;

static uint32_t value_to_fixed(uint32_t bits, float value)
{
	const float float_shift = (float)(1 << bits);
	return (uint32_t)(float_shift * value);
}

static void make_tables(float rate)
{
	if (tables.rate == rate)
		return;
	tables.rate = rate;

	/* volume and pan */
	for (int32_t level = 0; level < 0x80; ++level)
	{
		const float vol_db = (float)level * (-24.0f) / 64.0f;
		const float total_level = powf(10.0f, vol_db / 20.0f) / 4.0f;

		for (int32_t pan = 0; pan < 0x10; ++pan)
		{
			float pan_left;
			float pan_right;

			if (pan == 0x8)
			{
				pan_left = 0.0f;
				pan_right = 0.0f;
			}
			else if (pan == 0x0)
			{
				pan_left = 1.0f;
				pan_right = 1.0f;
			}
			else if (pan & 0x8)
			{
				const int32_t inverted_pan = 0x10 - pan;
				const float pan_vol_db = (float)inverted_pan * (-12.0f) / 4.0f;

				pan_left = 1.0f;
				pan_right = powf(10.0f, pan_vol_db / 20.0f);
				if ((inverted_pan & 0x7) == 7)
					pan_right = 0.0f;
			}
			else
			{
				const float pan_vol_db = (float)pan * (-12.0f) / 4.0f;

				pan_right = 1.0f;
				pan_left = powf(10.0f, pan_vol_db / 20.0f);
				if ((pan & 0x7) == 7)
					pan_left = 0.0f;
			}
			tables.left_pan[(pan << 7) | level] = (int32_t)value_to_fixed(TL_SHIFT, pan_left * total_level);
			tables.right_pan[(pan << 7) | level] = (int32_t)value_to_fixed(TL_SHIFT, pan_right * total_level);
		}
	}

	/* pitch steps */
	for (int32_t i = 0; i < 0x400; ++i)
	{
		const float fcent = rate * (1024.0f + (float)i) / 1024.0f;
		tables.freq_step[i] = value_to_fixed(TL_SHIFT, fcent);
	}

	/* envelope steps: the times are for 44100 Hz, decays 14.32833 times the attacks */
	for (int32_t i = 4; i < 0x40; ++i)
	{
		tables.attack_step[i] = (uint32_t)((float)(0x400 << EG_SHIFT) / (float)(base_times[i] * 44100.0 / 1000.0));
		tables.decay_release_step[i] = (uint32_t)((float)(0x400 << EG_SHIFT) / (float)(base_times[i] * 14.32833 * 44100.0 / 1000.0));
	}
	tables.attack_step[0] = tables.attack_step[1] = tables.attack_step[2] = tables.attack_step[3] = 0;
	tables.attack_step[0x3f] = 0x400 << EG_SHIFT;
	tables.decay_release_step[0] = tables.decay_release_step[1] = tables.decay_release_step[2] = tables.decay_release_step[3] = 0;

	/* level glides */
	tables.total_level_steps[0] = (int32_t)(-(float)(0x80 << TL_SHIFT) / (78.2f * 44100.0f / 1000.0f));    /* down */
	tables.total_level_steps[1] = (int32_t)((float)(0x80 << TL_SHIFT) / (78.2f * 2 * 44100.0f / 1000.0f));  /* up */

	/* linear to exponential volume */
	for (int32_t i = 0; i < 0x400; ++i)
	{
		const float db = -(96.0f - (96.0f * (float)i / (float)0x400));
		const float exp_volume = powf(10.0f, db / 20.0f);
		tables.linear_to_exp_volume[i] = (int32_t)value_to_fixed(TL_SHIFT, exp_volume);
	}

	/* the LFOs' waves and depths */
	for (int32_t i = 0; i < 256; ++i)
	{
		if (i < 64)
			tables.pitch_table[i] = i * 2 + 128;
		else if (i < 128)
			tables.pitch_table[i] = 383 - i * 2;
		else if (i < 192)
			tables.pitch_table[i] = 384 - i * 2;
		else
			tables.pitch_table[i] = i * 2 - 383;
		tables.amplitude_table[i] = i < 128 ? 255 - (i * 2) : (i * 2) - 256;
	}
	for (int32_t table = 0; table < 8; ++table)
	{
		float limit = phase_scale_limits[table];

		for (int32_t i = -128; i < 128; ++i)
		{
			const float value = (limit * (float)i) / 128.0f;
			const float converted = powf(2.0f, value / 1200.0f);
			tables.pitch_scale_tables[table][i + 128] = (int32_t)value_to_fixed(LFO_SHIFT, converted);
		}
		limit = -amplitude_scale_limits[table];
		for (int32_t i = 0; i < 256; ++i)
		{
			const float value = (limit * (float)i) / 256.0f;
			const float converted = powf(10.0f, value / 20.0f);
			tables.amplitude_scale_tables[table][i] = (int32_t)value_to_fixed(LFO_SHIFT, converted);
		}
	}
}

/* ---- the envelope ---- */

static uint32_t get_rate(const uint32_t *steps, int32_t rate, uint32_t value)
{
	int r;

	if (value == 0)
		return steps[0];
	if (value == 0xf)
		return steps[0x3f];
	r = 4 * (int)value + rate;
	r = r < 0 ? 0 : (r > 0x3f ? 0x3f : r);
	return steps[r];
}

static void envelope_calc(multipcm_voice *voice)
{
	int32_t octave = voice->octave;
	int32_t rate;

	if (octave & 8)
		octave = octave - 16;
	if (voice->key_rate_scale != 0xf)
		rate = (octave + voice->key_rate_scale) * 2 + ((voice->pitch >> 9) & 1);
	else
		rate = 0;
	voice->attack_rate = (int32_t)get_rate(tables.attack_step, rate, voice->attack_reg);
	voice->decay1_rate = (int32_t)get_rate(tables.decay_release_step, rate, voice->decay1_reg);
	voice->decay2_rate = (int32_t)get_rate(tables.decay_release_step, rate, voice->decay2_reg);
	voice->release_rate = (int32_t)get_rate(tables.decay_release_step, rate, voice->release_reg);
	voice->decay_level = 0xf - voice->decay_level_reg;
	voice->reverb = false;
}

/* Keep playing voices in chip order. On removal, leave the slot's successor
   intact so that a release ending inside generate() can finish this tick. */
static void set_playing(multipcm *chip, int index, bool playing)
{
	uint8_t *link = &chip->next_active[MULTIPCM_VOICES];
	while (*link < index)
		link = &chip->next_active[*link];
	if (playing)
	{
		chip->next_active[index] = *link;
		*link = (uint8_t)index;
	}
	else
		*link = chip->next_active[index];
	chip->voices[index].playing = playing;
}

static int32_t envelope_update(multipcm *chip, int index, multipcm_voice *voice)
{
	switch (voice->state)
	{
		case ATTACK:
			voice->volume += (int32_t)(((int64_t)((0x817 << (EG_SHIFT - 1)) - voice->volume) * voice->attack_rate) >> 24);
			if (voice->volume >= (0x3ff << EG_SHIFT))
			{
				voice->state = DECAY1;
				if (voice->decay1_rate >= (0x400 << EG_SHIFT))    /* skip decay 1 */
					voice->state = DECAY2;
				voice->volume = 0x3ff << EG_SHIFT;
			}
			break;
		case DECAY1:
			voice->volume -= voice->decay1_rate;
			if (voice->volume <= 0)
				voice->volume = 0;
			if (voice->volume >> (EG_SHIFT + 6) <= voice->decay_level)
				voice->state = DECAY2;
			break;
		case DECAY2:
			voice->volume -= voice->decay2_rate;
			if (voice->volume <= 0)
				voice->volume = 0;
			break;
		case RELEASE:
			voice->volume -= voice->release_rate;
			if (voice->volume <= 0)
			{
				voice->volume = 0;
				set_playing(chip, index, false);
			}
			break;
		default:
			return 1 << TL_SHIFT;
	}
	/* (MAME's GEW7 reverb: never set on the MultiPCM) */
	if (voice->reverb && voice->state != ATTACK && (voice->volume >> EG_SHIFT) <= 0x300)
	{
		voice->decay1_rate = (int32_t)tables.decay_release_step[17];
		voice->decay2_rate = (int32_t)tables.decay_release_step[17];
		voice->release_rate = (int32_t)tables.decay_release_step[17];
	}
	return tables.linear_to_exp_volume[voice->volume >> EG_SHIFT];
}

/* ---- the LFOs ---- */

static int32_t lfo_step(multipcm_lfo *lfo)
{
	int32_t p;

	lfo->phase = (uint16_t)(lfo->phase + lfo->phase_step);
	p = lfo->table[(lfo->phase >> LFO_SHIFT) & 0xff];
	p = lfo->scale[p];
	return p << (TL_SHIFT - LFO_SHIFT);
}

static void lfo_compute_step(const multipcm *chip, multipcm_lfo *lfo, uint32_t frequency, uint32_t scale, bool amplitude)
{
	const float step = (float)lfo_frequencies[frequency] * 256.0f / (float)chip->rate;

	lfo->phase_step = (uint32_t)((float)(1 << LFO_SHIFT) * step);
	if (amplitude)
	{
		lfo->table = tables.amplitude_table;
		lfo->scale = tables.amplitude_scale_tables[scale];
	}
	else
	{
		lfo->table = tables.pitch_table;
		lfo->scale = tables.pitch_scale_tables[scale];
	}
}

/* ---- the voices ---- */

static void retrigger(multipcm_voice *voice)
{
	voice->offset = 0;
	voice->prev_sample = 0;
	voice->total_level = voice->dest_total_level << TL_SHIFT;
	envelope_calc(voice);
	voice->state = ATTACK;
	voice->volume = (0x3ff - 0x2a0) << EG_SHIFT;
}

static void update_step(const multipcm *chip, multipcm_voice *voice)
{
	const uint8_t octave = (uint8_t)((voice->octave - 1) & 0xf);
	uint32_t pitch = tables.freq_step[voice->pitch];

	if (octave & 0x8)
		pitch >>= (16 - octave);
	else
		pitch <<= octave;
	voice->step = (uint32_t)((float)pitch / chip->rate);
}

static void init_sample(multipcm *chip, multipcm_voice *voice, uint32_t index)
{
	const uint32_t address = index * 12;
	uint8_t header[12];

	for (int byte = 0; byte < 12; byte++)
		header[byte] = chip->read((address + (uint32_t)byte) & 0x3fffff);
	voice->start = (uint32_t)header[0] << 16 | (uint32_t)header[1] << 8 | header[2];
	voice->format = (uint8_t)((voice->start >> 20) & 0xfe);
	voice->start &= 0x3fffff;
	voice->category = chip->category_of ? (uint8_t)(chip->category_of(voice->start) % MULTIPCM_CATEGORIES) : 0;
	voice->loop = (uint32_t)header[3] << 8 | header[4];
	voice->end = 0x10000 - ((uint32_t)header[5] << 8 | header[6]);
	voice->attack_reg = (header[8] >> 4) & 0xf;
	voice->decay1_reg = header[8] & 0xf;
	voice->decay2_reg = header[9] & 0xf;
	voice->decay_level_reg = (header[9] >> 4) & 0xf;
	voice->release_reg = header[10] & 0xf;
	voice->key_rate_scale = (header[10] >> 4) & 0xf;
	voice->lfo_vibrato_reg = header[7];
	voice->lfo_amplitude_reg = header[11] & 0xf;
}

static void write_voice(multipcm *chip, multipcm_voice *voice, int reg, uint8_t data)
{
	voice->regs[reg] = data;
	switch (reg)
	{
		case 0:    /* pan */
			voice->pan = (data >> 4) & 0xf;
			voice->dsp_send = data & 0xf;
			break;
		case 1:    /* the sample: its header loads the envelope and the LFOs */
			init_sample(chip, voice, voice->regs[1] | ((voice->regs[2] & 1) << 8));
			voice->regs[7] = (uint8_t)(voice->attack_reg << 4 | voice->decay1_reg);
			voice->regs[8] = (uint8_t)(voice->decay_level_reg << 4 | voice->decay2_reg);
			voice->regs[9] = (uint8_t)(voice->key_rate_scale << 4 | voice->release_reg);
			write_voice(chip, voice, 6, voice->lfo_vibrato_reg);
			write_voice(chip, voice, 10, voice->lfo_amplitude_reg);
			if (voice->playing)
				retrigger(voice);
			break;
		case 2:    /* pitch */
		case 3:
			voice->octave = voice->regs[3] >> 4;
			voice->pitch = (uint16_t)((voice->regs[3] & 0xf) << 6 | voice->regs[2] >> 2);
			update_step(chip, voice);
			break;
		case 4:    /* key on and off */
			if (data & 0x80)
			{
				if (!voice->playing)
					set_playing(chip, chip->current_voice, true);
				retrigger(voice);
			}
			else if (voice->playing)
			{
				if (voice->release_reg != 0xf)
					voice->state = RELEASE;
				else
					set_playing(chip, chip->current_voice, false);
			}
			break;
		case 5:    /* level, glided to or set */
			voice->dest_total_level = (data >> 1) & 0x7f;
			if (!(data & 1))
				voice->total_level_step = tables.total_level_steps[(voice->total_level >> TL_SHIFT) > voice->dest_total_level ? 0 : 1];
			else
				voice->total_level = voice->dest_total_level << TL_SHIFT;
			break;
		case 6:    /* LFO frequency and pitch depth */
		case 10:   /* amplitude depth */
			voice->lfo_frequency = (voice->regs[6] >> 3) & 7;
			voice->vibrato = voice->regs[6] & 7;
			voice->tremolo = voice->regs[10] & 7;
			if (data)
			{
				lfo_compute_step(chip, &voice->pitch_lfo, voice->lfo_frequency, voice->vibrato, false);
				lfo_compute_step(chip, &voice->amplitude_lfo, voice->lfo_frequency, voice->tremolo, true);
			}
			break;
		case 7:    /* the envelope */
		case 8:
		case 9:
			voice->attack_reg = voice->regs[7] >> 4;
			voice->decay1_reg = voice->regs[7] & 0xf;
			voice->decay_level_reg = voice->regs[8] >> 4;
			voice->decay2_reg = voice->regs[8] & 0xf;
			voice->key_rate_scale = voice->regs[9] >> 4;
			voice->release_reg = voice->regs[9] & 0xf;
			envelope_calc(voice);
			break;
	}
}

/* ---- the chip ---- */

void multipcm_init(multipcm *chip, uint32_t clock, uint8_t (*read)(uint32_t address))
{
	memset(chip, 0, sizeof(*chip));
	chip->next_active[MULTIPCM_VOICES] = MULTIPCM_VOICES;
	chip->read = read;
	for (int category = 0; category < MULTIPCM_CATEGORIES; category++)
		chip->category_gain[category] = 256;
	chip->rate = (float)clock / CLOCK_DIVIDER;
	make_tables(chip->rate);
}

void multipcm_reset(multipcm *chip)
{
	chip->next_active[MULTIPCM_VOICES] = MULTIPCM_VOICES;
	for (int voice = 0; voice < MULTIPCM_VOICES; voice++)
		chip->voices[voice].playing = false;
}

void multipcm_write(multipcm *chip, int offset, uint8_t data)
{
	switch (offset)
	{
		case 0:
			if (chip->address < 11 && chip->current_voice >= 0)
				write_voice(chip, &chip->voices[chip->current_voice], chip->address, data);
			break;
		case 1:
			chip->current_voice = value_to_voice[data & 0x1f];
			break;
		case 2:
			chip->address = data;
			break;
		default:
			/* 0xD: the effect DSP's control data, which the Multi 32 has no DSP for */
			break;
	}
}

uint8_t multipcm_read(multipcm *chip)
{
	(void)chip;
	return 0;
}

static int32_t clamp(int32_t value)
{
	return value < -32768 ? -32768 : (value > 32767 ? 32767 : value);
}

static int compact_byte(const multipcm_compact *compact, uint32_t address)
{
	return compact->page[(address >> 19) & 3][(address & 0x7ffff) >> 1];
}

/* The bank stores the even ROM addresses. Interpolate in original address
   units, with the second tap wrapping to the instrument loop at its end. */
static inline int compact_sample_at(const multipcm *chip, const multipcm_compact *compact,
	uint32_t start, uint32_t loop, uint32_t end, bool reverse, uint32_t pos, int fraction)
{
	if (end <= 2 || pos >= end)
		return (int8_t)chip->read((start + pos) & 0x3fffff) * 256;
	if (reverse && fraction)
	{
		if (pos) { pos--; fraction = (1 << TL_SHIFT) - fraction; }
		else fraction = 0;
	}
	const uint32_t address = start + pos;
	uint32_t first = address & ~1u;
	if (first < start)
		return compact_byte(compact, first + 2) * 256;
	uint32_t second = first + 2;
	if (second >= start + end)
	{
		second = (start + loop + 1) & ~1u;
		if (second >= start + end)
			second = first;
	}
	const int lo = compact_byte(compact, first);
	const int hi = compact_byte(compact, second);
	const int phase = (int)(address & 1) * (1 << TL_SHIFT) + fraction;
	return lo * 256 + (((hi - lo) * phase) >> (TL_SHIFT + 1 - 8));
}

static int compact_sample(const multipcm *chip, const multipcm_compact *compact,
	const multipcm_voice *voice, uint32_t pos, int fraction)
{
	return compact_sample_at(chip, compact, voice->start, voice->loop, voice->end, voice->reverse, pos, fraction);
}

/* The offline stereo arrangement's pan for each instrument (voice_ticks) */
static const uint8_t pans[8] = { 0, 2, 14, 1, 15, 3, 13, 0 };

bool multipcm_old_loop;    /* (port: every voice through voice_ticks, as before voice_ticks_compact) */

/* One voice's next 'count' ticks, its emitted samples added to the sums. The voices do not depend on
   each other, and the sums are of integers, so the voices go one at a time (each keeps its state at hand)
   and the sums come out as they would tick by tick. 'emits' says which ticks make an output sample. */
static void voice_ticks(multipcm *chip, multipcm_compact *compact, int index, const uint8_t *emits, int count,
	int32_t *left, int32_t *right)
{
	multipcm_voice *voice = &chip->voices[index];
	int output = 0;
	for (int i = 0; i < count; ++i)
	{
		const bool emit = emits[i] != 0;
		uint32_t vol;
		uint32_t spos;
		uint32_t step;
		int32_t csample = 0;
		int32_t fpart;
		int32_t sample;

		vol = (voice->total_level >> TL_SHIFT) | (voice->pan << 7);
		spos = voice->offset >> TL_SHIFT;
		step = voice->step;
		fpart = (int32_t)(voice->offset & ((1 << TL_SHIFT) - 1));
		if (voice->reverse)
			spos = voice->end - spos - 1;
		if (compact && !(voice->format & 4))
			sample = emit ? compact_sample(chip, compact, voice, spos, fpart) : 0;
		else
		{
			if (voice->format & 4)    /* 12 bits: three bytes hold two samples */
			{
				const uint32_t address = voice->start + (spos >> 1) * 3;

				if (!(spos & 1))
					csample = (int16_t)(chip->read(address & 0x3fffff) << 8 | (chip->read((address + 1) & 0x3fffff) & 0xf) << 4);
				else
					csample = (int16_t)(chip->read((address + 2) & 0x3fffff) << 8 | (chip->read((address + 1) & 0x3fffff) & 0xf0));
			}
			else
				csample = (int16_t)(chip->read((voice->start + spos) & 0x3fffff) << 8);

			sample = (csample * fpart + voice->prev_sample * ((1 << TL_SHIFT) - fpart)) >> TL_SHIFT;
		}
		if (voice->vibrato)
		{
			step = step * (uint32_t)lfo_step(&voice->pitch_lfo);
			step >>= TL_SHIFT;
		}
		voice->offset += step;
		if (spos ^ (voice->offset >> TL_SHIFT))
			voice->prev_sample = csample;
		if (voice->offset >= (voice->end << TL_SHIFT))
		{
			voice->offset -= (voice->end - voice->loop) << TL_SHIFT;
			voice->reverse = false;
		}
		if ((voice->total_level >> TL_SHIFT) != voice->dest_total_level)
			voice->total_level += (uint32_t)voice->total_level_step;
		if (voice->tremolo)
		{
			sample = sample * lfo_step(&voice->amplitude_lfo);
			sample >>= TL_SHIFT;
		}
		const int32_t envelope = envelope_update(chip, index, voice);
		if (emit)
		{
			sample = (sample * envelope) >> 10;
			/* The cabinet routes a player's music to one speaker. The offline
			   stereo arrangement gives each instrument a stable, modest pan. */
			if (compact && compact->arrange_stereo)
			{
				vol = (vol & 127) | ((unsigned)pans[(voice->start >> 5) & 7] << 7);
			}
			if (chip->category_gain[voice->category] != 256)    /* (a port's mix: its category's gain) */
				sample = (sample * chip->category_gain[voice->category]) >> 8;
			left[output] += (tables.left_pan[vol] * sample) >> TL_SHIFT;
			right[output++] += (tables.right_pan[vol] * sample) >> TL_SHIFT;
		}
		if (!voice->playing)    /* (its release ran out this tick: it plays no more) */
			break;
	}
}

/* voice_ticks for an 8-bit voice of the reduced-rate bank, the same sums and the same state after: the
   voice's state is held in locals for the ticks (the stores to the sums, int32_t as some of its fields
   are, would otherwise have it read again after each), and what the ticks cannot change (its sample,
   rates, LFO depths, pan and gain) is read once. A tick that makes no output sample reads none. */
static void voice_ticks_compact(multipcm *chip, multipcm_compact *compact, int index, const uint8_t *emits,
	int count, int32_t *left, int32_t *right)
{
	multipcm_voice *const voice = &chip->voices[index];
	uint32_t offset = voice->offset, total_level = voice->total_level;
	int32_t volume = voice->volume, prev_sample = voice->prev_sample;
	uint8_t state = voice->state;
	bool reverse = voice->reverse, playing = true;
	const uint32_t start = voice->start, loop = voice->loop, end = voice->end, base_step = voice->step;
	const uint32_t dest_total_level = voice->dest_total_level, pan = voice->pan << 7;
	const int32_t total_level_step = voice->total_level_step, gain = chip->category_gain[voice->category];
	const int32_t attack_rate = voice->attack_rate, decay1_rate = voice->decay1_rate, decay2_rate = voice->decay2_rate;
	const int32_t release_rate = voice->release_rate, decay_level = voice->decay_level;
	const bool vibrato = voice->vibrato != 0, tremolo = voice->tremolo != 0, arrange = compact->arrange_stereo;
	const uint32_t arranged_pan = (uint32_t)pans[(start >> 5) & 7] << 7;
	int output = 0;

	for (int i = 0; i < count; ++i)
	{
		const bool emit = emits[i] != 0;
		uint32_t vol = (total_level >> TL_SHIFT) | pan;
		uint32_t spos = offset >> TL_SHIFT;
		uint32_t step = base_step;
		const int32_t fpart = (int32_t)(offset & ((1 << TL_SHIFT) - 1));
		int32_t sample, envelope;

		if (reverse)
			spos = end - spos - 1;
		sample = emit ? compact_sample_at(chip, compact, start, loop, end, reverse, spos, fpart) : 0;
		if (vibrato)
		{
			step = step * (uint32_t)lfo_step(&voice->pitch_lfo);
			step >>= TL_SHIFT;
		}
		offset += step;
		if (spos ^ (offset >> TL_SHIFT))
			prev_sample = 0;    /* (voice_ticks' csample: none read in this path) */
		if (offset >= (end << TL_SHIFT))
		{
			offset -= (end - loop) << TL_SHIFT;
			reverse = false;
		}
		if ((total_level >> TL_SHIFT) != dest_total_level)
			total_level += (uint32_t)total_level_step;
		if (tremolo)
		{
			sample = sample * lfo_step(&voice->amplitude_lfo);
			sample >>= TL_SHIFT;
		}
		/* envelope_update, with no reverb (voice_ticks_compact is not used for a voice that has it) */
		switch (state)
		{
			case ATTACK:
				volume += (int32_t)(((int64_t)((0x817 << (EG_SHIFT - 1)) - volume) * attack_rate) >> 24);
				if (volume >= (0x3ff << EG_SHIFT))
				{
					state = DECAY1;
					if (decay1_rate >= (0x400 << EG_SHIFT))    /* skip decay 1 */
						state = DECAY2;
					volume = 0x3ff << EG_SHIFT;
				}
				envelope = tables.linear_to_exp_volume[volume >> EG_SHIFT];
				break;
			case DECAY1:
				volume -= decay1_rate;
				if (volume <= 0)
					volume = 0;
				if (volume >> (EG_SHIFT + 6) <= decay_level)
					state = DECAY2;
				envelope = tables.linear_to_exp_volume[volume >> EG_SHIFT];
				break;
			case DECAY2:
				volume -= decay2_rate;
				if (volume <= 0)
					volume = 0;
				envelope = tables.linear_to_exp_volume[volume >> EG_SHIFT];
				break;
			case RELEASE:
				volume -= release_rate;
				if (volume <= 0)
				{
					volume = 0;
					set_playing(chip, index, false);
					playing = false;
				}
				envelope = tables.linear_to_exp_volume[volume >> EG_SHIFT];
				break;
			default:
				envelope = 1 << TL_SHIFT;
				break;
		}
		if (emit)
		{
			sample = (sample * envelope) >> 10;
			if (arrange)
				vol = (vol & 127) | arranged_pan;
			if (gain != 256)
				sample = (sample * gain) >> 8;
			left[output] += (tables.left_pan[vol] * sample) >> TL_SHIFT;
			right[output++] += (tables.right_pan[vol] * sample) >> TL_SHIFT;
		}
		if (!playing)    /* (its release ran out this tick: it plays no more) */
			break;
	}
	voice->offset = offset;
	voice->total_level = total_level;
	voice->volume = volume;
	voice->prev_sample = prev_sample;
	voice->state = state;
	voice->reverse = reverse;
}

int multipcm_half_ticks;
bool multipcm_old_steady;
#ifdef MULTIPCM_COUNT_PATHS
unsigned long multipcm_path_blocks[5], multipcm_why[16];    /* (host checks: steady, then the others by envelope state) */
#endif    /* (OLDVOICE: steady voices through voice_ticks_compact, as before PROF24) */

/* (PROF24) voice_ticks_compact for a steady voice: playing forwards, its total level at its target and its
   envelope in decay 2. Nothing in the ticks can change those, so the loop keeps only the offset, the volume
   and the LFOs' phases: the pan's two multipliers and the gain are worked out once, and a copy of the loop
   is made for each pair of LFOs on or off (the car's engines have both). The same sums and the same state
   after as voice_ticks_compact (prev_sample, which that path only ever sets to 0, is set to 0 when any
   tick moved to another sample) */
static bool steady(const multipcm_voice *voice)
{
	return !voice->reverse && voice->state == DECAY2 && (voice->total_level >> TL_SHIFT) == voice->dest_total_level;
}

static inline __attribute__((always_inline)) void steady_ticks(multipcm *chip, multipcm_compact *compact,
	int index, const uint8_t *emits, int count, int32_t *left, int32_t *right, const bool vibrato, const bool tremolo)
{
	multipcm_voice *const voice = &chip->voices[index];
	uint32_t offset = voice->offset;
	int32_t volume = voice->volume;
	const uint32_t start = voice->start, loop = voice->loop, end = voice->end, base_step = voice->step;
	const uint32_t limit = end << TL_SHIFT, back = (end - loop) << TL_SHIFT;
	const int32_t decay2_rate = voice->decay2_rate, gain = chip->category_gain[voice->category];
	uint16_t pitch_phase = voice->pitch_lfo.phase, amplitude_phase = voice->amplitude_lfo.phase;
	const uint16_t pitch_phase_step = (uint16_t)voice->pitch_lfo.phase_step;
	const uint16_t amplitude_phase_step = (uint16_t)voice->amplitude_lfo.phase_step;
	const int32_t *const pitch_table = voice->pitch_lfo.table, *const pitch_scale = voice->pitch_lfo.scale;
	const int32_t *const amplitude_table = voice->amplitude_lfo.table, *const amplitude_scale = voice->amplitude_lfo.scale;
	uint32_t vol = (voice->total_level >> TL_SHIFT) | (voice->pan << 7);
	if (compact->arrange_stereo)
		vol = (vol & 127) | ((uint32_t)pans[(start >> 5) & 7] << 7);
	const int32_t left_pan = tables.left_pan[vol], right_pan = tables.right_pan[vol];
	bool moved = false;
	int output = 0;

	for (int i = 0; i < count; ++i)
	{
		const uint32_t spos = offset >> TL_SHIFT;
		int32_t sample = 0;
		uint32_t step = base_step;
		if (emits[i])
			sample = compact_sample_at(chip, compact, start, loop, end, false, spos,
				(int32_t)(offset & ((1 << TL_SHIFT) - 1)));
		if (vibrato)
		{
			pitch_phase = (uint16_t)(pitch_phase + pitch_phase_step);
			step = (step * (uint32_t)(pitch_scale[pitch_table[(pitch_phase >> LFO_SHIFT) & 0xff]] << (TL_SHIFT - LFO_SHIFT))) >> TL_SHIFT;
		}
		offset += step;
		moved |= spos != (offset >> TL_SHIFT);
		if (offset >= limit)
			offset -= back;
		if (tremolo)
		{
			amplitude_phase = (uint16_t)(amplitude_phase + amplitude_phase_step);
			sample = (sample * (amplitude_scale[amplitude_table[(amplitude_phase >> LFO_SHIFT) & 0xff]] << (TL_SHIFT - LFO_SHIFT))) >> TL_SHIFT;
		}
		volume -= decay2_rate;
		if (volume <= 0)
			volume = 0;
		if (emits[i])
		{
			sample = (sample * tables.linear_to_exp_volume[volume >> EG_SHIFT]) >> 10;
			if (gain != 256)
				sample = (sample * gain) >> 8;
			left[output] += (left_pan * sample) >> TL_SHIFT;
			right[output++] += (right_pan * sample) >> TL_SHIFT;
		}
	}
	voice->offset = offset;
	voice->volume = volume;
	voice->pitch_lfo.phase = pitch_phase;
	voice->amplitude_lfo.phase = amplitude_phase;
	if (moved)
		voice->prev_sample = 0;
}

/* (each its own function: in generate's body the loop's values would not all have registers) */
#define STEADY(name, vibrato, tremolo) static __attribute__((noinline)) void name(multipcm *chip, multipcm_compact *compact, int index, 	const uint8_t *emits, int count, int32_t *left, int32_t *right) { 	steady_ticks(chip, compact, index, emits, count, left, right, vibrato, tremolo); }
STEADY(steady_plain, false, false)
STEADY(steady_vibrato, true, false)
STEADY(steady_tremolo, false, true)
STEADY(steady_both, true, true)

static void voice_ticks_steady(multipcm *chip, multipcm_compact *compact, int index, const uint8_t *emits,
	int count, int32_t *left, int32_t *right)
{
	const multipcm_voice *const voice = &chip->voices[index];
	if (voice->vibrato)
	{
		if (voice->tremolo) steady_both(chip, compact, index, emits, count, left, right);
		else steady_vibrato(chip, compact, index, emits, count, left, right);
	}
	else if (voice->tremolo) steady_tremolo(chip, compact, index, emits, count, left, right);
	else steady_plain(chip, compact, index, emits, count, left, right);
}

/* (HALFFX: voice_ticks_compact two ticks at a time, for a voice with no vibrato or tremolo. A pair has one
   output at most: the outputs are two or three ticks apart) */
static void voice_ticks_half(multipcm *chip, multipcm_compact *compact, int index, const uint8_t *emits,
	int count, int32_t *left, int32_t *right)
{
	multipcm_voice *const voice = &chip->voices[index];
	uint32_t offset = voice->offset, total_level = voice->total_level;
	int32_t volume = voice->volume;
	uint8_t state = voice->state;
	bool reverse = voice->reverse, playing = true;
	const uint32_t start = voice->start, loop = voice->loop, end = voice->end, step = voice->step;
	const uint32_t dest_total_level = voice->dest_total_level, pan = voice->pan << 7;
	const int32_t total_level_step = voice->total_level_step, gain = chip->category_gain[voice->category];
	const int32_t attack_rate = voice->attack_rate, decay1_rate = voice->decay1_rate, decay2_rate = voice->decay2_rate;
	const int32_t release_rate = voice->release_rate, decay_level = voice->decay_level;
	const bool arrange = compact->arrange_stereo;
	const uint32_t arranged_pan = (uint32_t)pans[(start >> 5) & 7] << 7;
	const uint32_t end_offset = end << TL_SHIFT, loop_length = (end - loop) << TL_SHIFT;
	int output = 0;

	for (int i = 0; i < count; i += 2)
	{
		const int ticks = count - i > 1 ? 2 : 1;
		const bool emit = emits[i] || (ticks == 2 && emits[i + 1]);
		uint32_t vol = (total_level >> TL_SHIFT) | pan;
		int32_t sample = 0, envelope;

		if (emit)
		{
			uint32_t spos = offset >> TL_SHIFT;
			if (reverse)
				spos = end - spos - 1;
			sample = compact_sample_at(chip, compact, start, loop, end, reverse, spos,
				(int32_t)(offset & ((1 << TL_SHIFT) - 1)));
		}
		offset += step * (uint32_t)ticks;
		if (offset >= end_offset)
		{
			/* (as the chip's own, once a tick: a voice whose loop is empty stays at its end) */
			offset -= loop_length;
			if (ticks == 2 && loop_length && offset >= end_offset)
				offset -= loop_length;
			reverse = false;
		}
		for (int t = 0; t < ticks; t++)
			if ((total_level >> TL_SHIFT) != dest_total_level)
				total_level += (uint32_t)total_level_step;
		switch (state)
		{
			case ATTACK:
				for (int t = 0; t < ticks && state == ATTACK; t++)
				{
					volume += (int32_t)(((int64_t)((0x817 << (EG_SHIFT - 1)) - volume) * attack_rate) >> 24);
					if (volume >= (0x3ff << EG_SHIFT))
					{
						state = DECAY1;
						if (decay1_rate >= (0x400 << EG_SHIFT))
							state = DECAY2;
						volume = 0x3ff << EG_SHIFT;
					}
				}
				break;
			case DECAY1:
				volume -= decay1_rate * ticks;
				if (volume <= 0)
					volume = 0;
				if (volume >> (EG_SHIFT + 6) <= decay_level)
					state = DECAY2;
				break;
			case DECAY2:
				volume -= decay2_rate * ticks;
				if (volume <= 0)
					volume = 0;
				break;
			case RELEASE:
				volume -= release_rate * ticks;
				if (volume <= 0)
				{
					volume = 0;
					set_playing(chip, index, false);
					playing = false;
				}
				break;
			default:
				break;
		}
		envelope = state <= RELEASE ? tables.linear_to_exp_volume[volume >> EG_SHIFT] : 1 << TL_SHIFT;
		if (emit)
		{
			sample = (sample * envelope) >> 10;
			if (arrange)
				vol = (vol & 127) | arranged_pan;
			if (gain != 256)
				sample = (sample * gain) >> 8;
			left[output] += (tables.left_pan[vol] * sample) >> TL_SHIFT;
			right[output++] += (tables.right_pan[vol] * sample) >> TL_SHIFT;
		}
		if (!playing)
			break;
	}
	voice->offset = offset;
	voice->total_level = total_level;
	voice->volume = volume;
	voice->prev_sample = 0;
	voice->state = state;
	voice->reverse = reverse;
}

/* (HALFFX 2: the car's samples, engines and tyres, lie below 0x026119; the speech from 0x0AAE1E to 0x0E8555
   and 0x0FB53F to 0x0FFF6E, an effect or two among it kept so too) */
static bool kept_whole(uint32_t start)
{
	return start < 0x026119u || (start >= 0x0AAE1Eu && start < 0x0E8555u) || (start >= 0x0FB53Fu && start < 0x0FFF6Eu);
}

void multipcm_count_voices(const multipcm *chip, unsigned counts[3])
{
	counts[0] = counts[1] = counts[2] = 0;
	for (int index = chip->next_active[MULTIPCM_VOICES]; index != MULTIPCM_VOICES; index = chip->next_active[index])
	{
		const uint32_t start = chip->voices[index].start;
		counts[start < 0x026119u ? 0 : kept_whole(start) ? 1 : 2]++;
	}
}

static int generate(multipcm *chip, multipcm_compact *compact, int32_t *left, int32_t *right, int count)
{
	int output = 0;
	while (count > 0)
	{
		uint8_t emits[256];
		const int ticks = count > 256 ? 256 : count;
		int outputs = 0;

		for (int i = 0; i < ticks; ++i)
		{
			bool emit = true;
			if (compact)
			{
				/* In units of the 10 MHz chip clock; one native tick is 224 clocks.
				   Emit the native tick containing the next 22,050 Hz sample time. */
				const uint32_t span = MULTIPCM_COMPACT_RATE * 224u;
				emit = compact->phase < span;
				if (emit) compact->phase += 10000000u;
				compact->phase -= span;
			}
			emits[i] = emit;
			outputs += emit;
		}
		int32_t *const l = left + output, *const r = right + output;
		for (int o = 0; o < outputs; ++o)
			l[o] = r[o] = 0;
		/* (a voice whose release ends takes itself off the list, keeping its own link to the next) */
		for (int index = chip->next_active[MULTIPCM_VOICES]; index != MULTIPCM_VOICES; index = chip->next_active[index])
			if (compact && !(chip->voices[index].format & 4) && !chip->voices[index].reverb && !multipcm_old_loop)
			{
				const multipcm_voice *const v = &chip->voices[index];
				if (multipcm_half_ticks && !v->vibrato && !v->tremolo
					&& (multipcm_half_ticks == 1 || !kept_whole(v->start)))
					voice_ticks_half(chip, compact, index, emits, ticks, l, r);
				else if (!multipcm_old_steady && steady(v))
				{
#ifdef MULTIPCM_COUNT_PATHS
					multipcm_path_blocks[0]++;
#endif
					voice_ticks_steady(chip, compact, index, emits, ticks, l, r);
				}
				else
				{
#ifdef MULTIPCM_COUNT_PATHS
					multipcm_path_blocks[1 + (v->state & 3)]++;
					if (v->state == DECAY2) multipcm_why[(v->vibrato != 0) | (v->tremolo != 0) << 1 | v->reverse << 2 | ((v->total_level >> TL_SHIFT) != v->dest_total_level) << 3]++;
#endif
					voice_ticks_compact(chip, compact, index, emits, ticks, l, r);
				}
			}
			else
				voice_ticks(chip, compact, index, emits, ticks, l, r);
		if (!compact)
			for (int o = 0; o < outputs; ++o)
			{
				l[o] = clamp(l[o]);
				r[o] = clamp(r[o]);
			}
		output += outputs;
		count -= ticks;
	}
	return output;
}

void multipcm_generate(multipcm *chip, int32_t *left, int32_t *right, int count)
{
	generate(chip, 0, left, right, count);
}

int multipcm_generate_compact(multipcm *chip, multipcm_compact *compact, int32_t *left, int32_t *right, int count)
{
	return generate(chip, compact, left, right, count);
}
