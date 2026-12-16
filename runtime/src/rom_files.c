/**
 *    Name:        rom_files.c
 *    Description: the files of MAME's 'orunners' ROM set (rom_files.h), after ROM_START( orunners ) in
 *                 MAME's src/mame/sega/segas32.cpp (BSD-3-Clause)
 *    Version:     0.1.0
 *    Created:     08-12-2026
 *
 *    license:BSD-3-Clause
 */
#include "rom_files.h"

const rom_file game_rom_files[GAME_ROM_FILES] = {
	{ "epr-15620.ic37", 0x84f5ad92u, 0x020000u },
	{ "epr-15621.ic40", 0xd98b765au, 0x020000u },
	{ "mpr-15538.ic36", 0x93958820u, 0x080000u },
	{ "mpr-15539.ic39", 0x219760fau, 0x080000u },
	{ "epr-15550.ic31", 0x0205d2edu, 0x080000u },
	{ "mpr-15548.ic3", 0xb6470a66u, 0x200000u },
	{ "mpr-15549.ic11", 0x81d12520u, 0x200000u },
	{ "mpr-15540.ic14", 0xa10d72b4u, 0x200000u },
	{ "mpr-15542.ic15", 0x40952374u, 0x200000u },
	{ "mpr-15544.ic10", 0x39e3df45u, 0x200000u },
	{ "mpr-15546.ic38", 0xe3fcc12cu, 0x200000u },
	{ "mpr-15541.ic22", 0xa2003c2du, 0x200000u },
	{ "mpr-15543.ic23", 0x933e8e7bu, 0x200000u },
	{ "mpr-15545.ic18", 0x53dd0235u, 0x200000u },
	{ "mpr-15547.ic41", 0xedcb2a43u, 0x200000u },
	{ "mpr-15551.ic1", 0x4894bc73u, 0x200000u },
	{ "mpr-15552.ic2", 0x1c4b5e73u, 0x200000u },
};
