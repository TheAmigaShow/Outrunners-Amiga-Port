/* SAMPLE (profiling builds): where the game's task is, about a thousand times a second. A process of
   higher priority wakes each millisecond (timer.device, UNIT_MICROHZ); when the game's task is ready to
   run, it was stopped part way, and exec keeps its registers on its stack, at tc_SPReg: the status
   register (a word) and the program counter (a long) lie there, under the FPU's state on a machine that
   has one. The sampler looks for that pair from tc_SPReg on (a status register of user mode, then an
   address in the program's code) and keeps every such pair it finds (PROF17 kept the first only, and
   that was a saved register, not the PC), each as its place in the frame and an offset in the code hunk;
   the reader takes the place whose addresses vary the most. Each sample starts with a word of the part
   of the tick the profile is charging (s32/profile.h), the scene and how many pairs follow. A task that waits (for the
   display, the audio) counts as waiting. At the end the samples go to a file; tools on the PC name the
   functions from the executable's symbols. Nothing of the game changes. */
#include "backend.h"

#include <devices/timer.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#define SAMPLER_CAPACITY 1500000u    /* (words) */
#define SAMPLER_PAIRS 12u
#define SAMPLER_SCAN 256u    /* (bytes of the saved frame searched for the pair) */

static struct Task *target, *parent;
static volatile bool stopping, stopped;
static int notify_bit = -1;
static uint32_t code_start, code_end;
static uint32_t *samples;
static volatile uint32_t count, sampled, waiting, missed, running_seen;

int amiga_profile_part(void);
unsigned amiga_profile_scene(void);

static void sample(void)
{
	if (target->tc_State != TS_READY)
	{
		if (target->tc_State == TS_WAIT) waiting++;
		else running_seen++;
		return;
	}
	const uint8_t *frame = (const uint8_t *)target->tc_SPReg;
	if (count + 1 + SAMPLER_PAIRS > SAMPLER_CAPACITY) return;
	const uint32_t head = count++;
	uint32_t pairs = 0;
	for (uint32_t at = 0; at + 6 <= SAMPLER_SCAN && pairs < SAMPLER_PAIRS; at += 2)
	{
		const uint16_t sr = (uint16_t)(frame[at] << 8 | frame[at + 1]);
		const uint32_t pc = (uint32_t)frame[at + 2] << 24 | (uint32_t)frame[at + 3] << 16
			| (uint32_t)frame[at + 4] << 8 | frame[at + 5];
		if ((sr & 0xe700u) == 0 && pc >= code_start && pc < code_end && !(pc & 1))
		{
			samples[count++] = (pc - code_start) | at / 2 << 24;
			pairs++;
		}
	}
	samples[head] = 0x80000000u | (uint32_t)(amiga_profile_part() & 15) << 24
		| (uint32_t)(amiga_profile_scene() & 15) << 20 | pairs;
	sampled++;
	if (!pairs) missed++;
}

static LONG sampler_process(void)
{
	struct MsgPort *port = CreateMsgPort();
	struct timerequest *timer = port ? (struct timerequest *)CreateIORequest(port, sizeof(struct timerequest)) : NULL;
	const bool open = timer && OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timer, 0) == 0;
	while (open && !stopping)
	{
		timer->tr_node.io_Command = TR_ADDREQUEST;
		timer->tr_time.tv_secs = 0;
		timer->tr_time.tv_micro = 1000;
		DoIO((struct IORequest *)timer);
		Disable();
		sample();
		Enable();
	}
	if (open) CloseDevice((struct IORequest *)timer);
	if (timer) DeleteIORequest((struct IORequest *)timer);
	if (port) DeleteMsgPort(port);
	Forbid();    /* (back into DOS before the parent can unload the code) */
	stopped = true;
	Signal(parent, 1UL << notify_bit);
	return 0;
}

bool amiga_sampler_start(void)
{
	struct CommandLineInterface *cli = Cli();
	const BPTR segment = cli ? cli->cli_Module : 0;
	if (!segment) return false;
	const uint32_t *hunk = (const uint32_t *)BADDR(segment);
	code_start = (uint32_t)(hunk + 1);
	code_end = (uint32_t)hunk - 4 + hunk[-1];    /* (the hunk's size counts its length and link longs) */
	samples = AllocVec(SAMPLER_CAPACITY * 4, MEMF_ANY);
	if (!samples || (notify_bit = AllocSignal(-1)) < 0) return false;
	parent = target = FindTask(NULL);
	LONG priority = target->tc_Node.ln_Pri + 10;
	if (priority > 127) priority = 127;
	if (!CreateNewProcTags(NP_Entry, (ULONG)sampler_process, NP_Name, (ULONG)"OutRunners sampler",
		NP_StackSize, 8192, NP_Priority, priority, TAG_DONE))
		return false;
	return true;
}

/* Stops the sampler and writes what it found to 'path': "ORSAMPL2", the code's start and size, the counts
   (words, samples, waiting, none found, running), then the words: for each sample 0x80000000 | part << 24
   | scene << 20 | pairs, then its pairs (place in the frame / 2 << 24 | offset), big-endian as the Amiga
   keeps them */
void amiga_sampler_stop(const char *path)
{
	if (!parent) return;
	stopping = true;
	while (!stopped) Wait(1UL << notify_bit);
	FreeSignal(notify_bit);
	FILE *out = fopen(path, "wb");
	if (out)
	{
		const uint32_t head[7] = { code_start, code_end - code_start, count, sampled, waiting, missed, running_seen };
		fwrite("ORSAMPL2", 1, 8, out);
		fwrite(head, 4, 7, out);
		fwrite(samples, 4, count, out);
		fclose(out);
	}
	printf("SAMPLER: %lu samples, %lu waiting, %lu not found, %lu running; written to %s\n",
		(unsigned long)sampled, (unsigned long)waiting, (unsigned long)missed, (unsigned long)running_seen,
		out ? path : "(could not write)");
	FreeVec(samples);
	parent = NULL;
}
