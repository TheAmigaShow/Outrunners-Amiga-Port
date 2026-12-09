/* SAMPLE (profiling builds): where the game's task is, about a thousand times a second. A process of
   higher priority wakes each millisecond (timer.device, UNIT_MICROHZ); when the game's task is ready to
   run, it was stopped part way, and exec keeps its registers on its stack, at tc_SPReg: the status
   register (a word) and the program counter (a long) lie there, under the FPU's state on a machine that
   has one. The sampler looks for that pair from tc_SPReg on (a status register of user mode, then an
   address in the program's code) and keeps the address, as an offset in the code hunk, with the part of
   the tick the profile is charging (s32/profile.h) and the scene. Where in the saved frame the pair was
   found is kept too, so a reader can keep to the place most samples share. A task that waits (for the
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

#define SAMPLER_CAPACITY 400000u
#define SAMPLER_SCAN 256u    /* (bytes of the saved frame searched for the pair) */

static struct Task *target, *parent;
static volatile bool stopping, stopped;
static int notify_bit = -1;
static uint32_t code_start, code_end;
static uint32_t *samples;
static uint8_t *places;
static volatile uint32_t count, waiting, missed, running_seen;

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
	for (uint32_t at = 0; at + 6 <= SAMPLER_SCAN; at += 2)
	{
		const uint16_t sr = (uint16_t)(frame[at] << 8 | frame[at + 1]);
		const uint32_t pc = (uint32_t)frame[at + 2] << 24 | (uint32_t)frame[at + 3] << 16
			| (uint32_t)frame[at + 4] << 8 | frame[at + 5];
		if ((sr & 0xe700u) == 0 && pc >= code_start && pc < code_end && !(pc & 1))
		{
			if (count < SAMPLER_CAPACITY)
			{
				samples[count] = (pc - code_start) | (uint32_t)(amiga_profile_part() & 15) << 24
					| (uint32_t)(amiga_profile_scene() & 15) << 28;
				places[count] = (uint8_t)(at / 2);
				count++;
			}
			return;
		}
	}
	missed++;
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
	places = AllocVec(SAMPLER_CAPACITY, MEMF_ANY);
	if (!samples || !places || (notify_bit = AllocSignal(-1)) < 0) return false;
	parent = target = FindTask(NULL);
	LONG priority = target->tc_Node.ln_Pri + 10;
	if (priority > 127) priority = 127;
	if (!CreateNewProcTags(NP_Entry, (ULONG)sampler_process, NP_Name, (ULONG)"OutRunners sampler",
		NP_StackSize, 8192, NP_Priority, priority, TAG_DONE))
		return false;
	return true;
}

/* Stops the sampler and writes what it found to 'path': "ORSAMPL1", the code's start and size, the counts
   (samples, waiting, not found, running), each sample (offset | part << 24 | scene << 28) and each one's
   place in the frame, big-endian as the Amiga keeps them */
void amiga_sampler_stop(const char *path)
{
	if (!parent) return;
	stopping = true;
	while (!stopped) Wait(1UL << notify_bit);
	FreeSignal(notify_bit);
	FILE *out = fopen(path, "wb");
	if (out)
	{
		const uint32_t head[6] = { code_start, code_end - code_start, count, waiting, missed, running_seen };
		fwrite("ORSAMPL1", 1, 8, out);
		fwrite(head, 4, 6, out);
		fwrite(samples, 4, count, out);
		fwrite(places, 1, count, out);
		fclose(out);
	}
	printf("SAMPLER: %lu samples, %lu waiting, %lu not found, %lu running; written to %s\n",
		(unsigned long)count, (unsigned long)waiting, (unsigned long)missed, (unsigned long)running_seen,
		out ? path : "(could not write)");
	FreeVec(samples);
	FreeVec(places);
	parent = NULL;
}
