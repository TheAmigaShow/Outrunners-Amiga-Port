/* Wraps a flat 68k binary loaded at 0x10000 in a minimal big-endian ELF, which QEMU's
   -kernel loads (for tests/sprite_run_check.c):  sprite_run_elf FLAT.bin OUT.elf [ENTRY-OFFSET, hex] */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void be16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void be32(uint8_t *p, uint32_t v) { be16(p, v >> 16); be16(p + 2, v & 0xffff); }

int main(int argc, char **argv)
{
	if (argc != 3 && argc != 4) return 2;
	FILE *in = fopen(argv[1], "rb");
	if (!in) return 2;
	static uint8_t image[4 << 20];
	const size_t size = fread(image, 1, sizeof image, in);
	fclose(in);
	const uint32_t base = 0x10000, offset = 0x1000;
	uint8_t header[offset];
	memset(header, 0, sizeof header);
	memcpy(header, "\x7f" "ELF\x01\x02\x01", 7);
	be16(header + 16, 2);           /* executable */
	be16(header + 18, 4);           /* 68k */
	be32(header + 20, 1);
	be32(header + 24, base + (argc == 4 ? (uint32_t)strtoul(argv[3], NULL, 16) : 0));    /* entry */
	be32(header + 28, 52);          /* program headers */
	be16(header + 40, 52);
	be16(header + 42, 32);
	be16(header + 44, 1);
	be16(header + 46, 40);
	uint8_t *load = header + 52;
	be32(load, 1);                  /* PT_LOAD */
	be32(load + 4, offset);
	be32(load + 8, base);
	be32(load + 12, base);
	be32(load + 16, (uint32_t)size);
	be32(load + 20, (uint32_t)size + 0x10000);  /* (and room for the bss after it) */
	be32(load + 24, 7);
	be32(load + 28, 4);
	FILE *out = fopen(argv[2], "wb");
	if (!out) return 2;
	fwrite(header, 1, sizeof header, out);
	fwrite(image, 1, size, out);
	return fclose(out) != 0;
}
