/* The settings window shown before the game starts (PROF26): the detail preset, the screen mode (the
   standard ASL screen-mode requester), the pixels, the sound and the pacing, saved as text in
   ENV:OutRunners060.prefs and ENVARC:OutRunners060.prefs. Plain Intuition and GadTools only, for
   Workbench 3.1 with its standard fonts. */
#include "backend.h"

static struct IntuitionBase *settings_intuition;
static struct GfxBase *settings_graphics;
static struct Library *settings_gadtools, *settings_asl;
static struct Device *settings_input;
#define INTUITION_BASE_NAME settings_intuition
#define GRAPHICS_BASE_NAME settings_graphics
#define GADTOOLS_BASE_NAME settings_gadtools
#define ASL_BASE_NAME settings_asl
#define INPUT_BASE_NAME settings_input
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <proto/input.h>
#include <devices/input.h>
#include <dos/dostags.h>
#include <devices/inputevent.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <intuition/intuitionbase.h>
#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PREFS_NAME "OutRunners060.prefs"

/* The picture the game draws, for the scale a mode gives it (amiga_display_scale's rule) */
enum { PICTURE_WIDTH = 320, PICTURE_HEIGHT = 224 };

void amiga_settings_defaults(amiga_settings *s)
{
	s->detail = AMIGA_DETAIL_HIGH;
	s->pixels_double = false;
	s->sound_skip = true;
	s->half_fx = true;
	s->exact_sound = false;
	s->adaptive = true;
	s->live_music = false;
	s->mode = INVALID_ID;
}

static bool read_prefs(const char *name, amiga_settings *s)
{
	BPTR file = Open((STRPTR)name, MODE_OLDFILE);
	if (!file) return false;
	char line[80];
	while (FGets(file, (STRPTR)line, sizeof line))
	{
		char *value = strchr(line, '=');
		if (!value) continue;
		*value++ = 0;
		value[strcspn(value, "\r\n ")] = 0;
		const bool on = !strcmp(value, "1") || !strcmp(value, "ON");
		if (!strcmp(line, "DETAIL"))
			s->detail = !strcmp(value, "LOW") ? AMIGA_DETAIL_LOW : !strcmp(value, "MEDIUM") ? AMIGA_DETAIL_MEDIUM : AMIGA_DETAIL_HIGH;
		else if (!strcmp(line, "PIXELS")) s->pixels_double = !strcmp(value, "2x2");
		else if (!strcmp(line, "SOUNDSKIP")) s->sound_skip = on;
		else if (!strcmp(line, "HALFFX")) s->half_fx = on;
		else if (!strcmp(line, "EXACTSOUND")) s->exact_sound = on;
		else if (!strcmp(line, "LIVEMUSIC")) s->live_music = on;
		else if (!strcmp(line, "PACING")) s->adaptive = strcmp(value, "FIXED") != 0;
		else if (!strcmp(line, "MODE")) s->mode = !strcmp(value, "AUTO") ? INVALID_ID : strtoul(value, NULL, 16);
	}
	Close(file);
	return true;
}

bool amiga_settings_load(amiga_settings *s)
{
	amiga_settings_defaults(s);
	return read_prefs("ENV:" PREFS_NAME, s) || read_prefs("ENVARC:" PREFS_NAME, s);
}

static bool write_prefs(const char *name, const amiga_settings *s)
{
	BPTR file = Open((STRPTR)name, MODE_NEWFILE);
	if (!file) return false;
	char text[256];
	char mode[16];    /* (the mode as hex, or AUTO) */
	if (s->mode == INVALID_ID) strcpy(mode, "AUTO");
	else snprintf(mode, sizeof mode, "%08lx", (unsigned long)s->mode);
	const int length = snprintf(text, sizeof text,
		"DETAIL=%s\nPIXELS=%s\nSOUNDSKIP=%d\nHALFFX=%d\nEXACTSOUND=%d\nPACING=%s\nMODE=%s\nLIVEMUSIC=%d\n",
		s->detail == AMIGA_DETAIL_LOW ? "LOW" : s->detail == AMIGA_DETAIL_MEDIUM ? "MEDIUM" : "HIGH",
		s->pixels_double ? "2x2" : "1x1", s->sound_skip, s->half_fx, s->exact_sound,
		s->adaptive ? "ADAPTIVE" : "FIXED", mode, s->live_music);
	const bool done = Write(file, text, length) == length;
	Close(file);
	return done;
}

bool amiga_settings_save(const amiga_settings *s)
{
	const bool archived = write_prefs("ENVARC:" PREFS_NAME, s);
	const bool used = write_prefs("ENV:" PREFS_NAME, s);
	return archived && used;
}

/* Shift held down now (either one), from input.device */
bool amiga_settings_shift_held(void)
{
	struct MsgPort *port = CreateMsgPort();
	struct IORequest *request = port ? CreateIORequest(port, sizeof(struct IOStdReq)) : NULL;
	bool held = false;
	if (request && !OpenDevice((STRPTR)"input.device", 0, request, 0))
	{
		settings_input = request->io_Device;
		held = (PeekQualifier() & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
		settings_input = NULL;
		CloseDevice(request);
	}
	if (request) DeleteIORequest(request);
	if (port) DeleteMsgPort(port);
	return held;
}

/* The scale the game's picture gets in a mode: the largest whole number that fits, 1 at least */
static unsigned scale_of(ULONG mode, unsigned *width, unsigned *height)
{
	struct DimensionInfo dims;
	*width = *height = 0;
	if (mode == INVALID_ID || !GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof dims, DTAG_DIMS, mode))
		return 1;
	*width = dims.Nominal.MaxX - dims.Nominal.MinX + 1;
	*height = dims.Nominal.MaxY - dims.Nominal.MinY + 1;
	unsigned scale = *width / PICTURE_WIDTH;
	if (*height / PICTURE_HEIGHT < scale) scale = *height / PICTURE_HEIGHT;
	return scale ? scale : 1;
}

static void describe_mode(ULONG mode, char *text, size_t size)
{
	unsigned width, height;
	const unsigned scale = scale_of(mode, &width, &height);
	struct NameInfo name;
	if (mode == INVALID_ID || !width)
	{
		snprintf(text, size, "Automatic (320x256), picture 1x");
		return;
	}
	if (GetDisplayInfoData(NULL, (UBYTE *)&name, sizeof name, DTAG_NAME, mode))
		snprintf(text, size, "%.24s, picture %ux", (const char *)name.Name, scale);
	else
		snprintf(text, size, "%ux%u, picture %ux", width, height, scale);
}

enum
{
	GAD_DETAIL = 1, GAD_MODE_TEXT, GAD_PICTURE, GAD_CHOOSE, GAD_PIXELS, GAD_SKIP, GAD_HALF, GAD_EXACT, GAD_LIVE,
	GAD_PACING, GAD_AHI, GAD_PLAY, GAD_SAVE, GAD_DEFAULTS, GAD_QUIT, GAD_COUNT
};

static STRPTR detail_labels[] = { (STRPTR)"High (exact)", (STRPTR)"Medium", (STRPTR)"Low", NULL };
static STRPTR pixel_labels[] = { (STRPTR)"1x1", (STRPTR)"2x2", NULL };
static STRPTR pacing_labels[] = { (STRPTR)"Adaptive", (STRPTR)"Fixed", NULL };

static int detail_index(int detail)
{
	return detail == AMIGA_DETAIL_LOW ? 2 : detail == AMIGA_DETAIL_MEDIUM ? 1 : 0;
}

static void choose_mode(struct Window *window, amiga_settings *s)
{
	struct ScreenModeRequester *request = AllocAslRequestTags(ASL_ScreenModeRequest,
		ASLSM_Window, (ULONG)window, ASLSM_SleepWindow, TRUE,
		ASLSM_TitleText, (ULONG)"OutRunners: screen mode (16-bit RTG)",
		s->mode == INVALID_ID ? TAG_IGNORE : ASLSM_InitialDisplayID, s->mode,
		ASLSM_MinWidth, PICTURE_WIDTH, ASLSM_MinHeight, PICTURE_HEIGHT,
		ASLSM_MinDepth, 16, ASLSM_MaxDepth, 16,
		TAG_DONE);
	if (!request) return;
	if (AslRequestTags(request, TAG_DONE))
		s->mode = request->sm_DisplayID;
	FreeAslRequest(request);
}

static void run_ahi_prefs(void)
{
	BPTR none = Open((STRPTR)"NIL:", MODE_NEWFILE);
	if (!none) return;
	if (SystemTags((STRPTR)"SYS:Prefs/AHI", SYS_Input, none, SYS_Output, 0, SYS_Asynch, FALSE, TAG_DONE) == -1)
		Close(none);
}

/* The window: true to play with *s, false to quit */
bool amiga_settings_window(amiga_settings *s)
{
	bool play = false;
	settings_intuition = (void *)OpenLibrary((STRPTR)"intuition.library", 39);
	settings_graphics = (void *)OpenLibrary((STRPTR)"graphics.library", 39);
	settings_gadtools = OpenLibrary((STRPTR)"gadtools.library", 39);
	settings_asl = OpenLibrary((STRPTR)"asl.library", 39);
	struct Screen *screen = settings_intuition ? LockPubScreen(NULL) : NULL;
	APTR visual = screen && settings_gadtools ? GetVisualInfo(screen, TAG_DONE) : NULL;
	struct Gadget *list = NULL, *gadget, *gadgets[GAD_COUNT] = {0};
	struct Window *window = NULL;
	if (!visual || !settings_graphics)
	{
		play = true;    /* (no window possible: play with the settings as they are) */
		goto done;
	}

	struct TextAttr *font = screen->Font;
	const int line = font->ta_YSize + 6, border_top = screen->WBorTop + font->ta_YSize + 1;
	struct RastPort measure;
	InitRastPort(&measure);
	struct TextFont *opened = OpenFont(font);
	if (opened) SetFont(&measure, opened);
	const int label = TextLength(&measure, (STRPTR)"Display ", 8) + 12;
	const int char_width = opened ? opened->tf_XSize : 8;
	if (opened) CloseFont(opened);
	const int left = screen->WBorLeft + 8 + label, field = char_width * 30;
	const int width = left + field + char_width * 12 + 16;
	int y = border_top + 6;

	gadget = CreateContext(&list);
	struct NewGadget ng = { .ng_TextAttr = font, .ng_VisualInfo = visual };
	char mode_text[64];
	describe_mode(s->mode, mode_text, sizeof mode_text);

#define AT(x, w, text, id, flags) (ng.ng_LeftEdge = (x), ng.ng_TopEdge = y, ng.ng_Width = (w), \
	ng.ng_Height = line - 2, ng.ng_GadgetText = (STRPTR)(text), ng.ng_GadgetID = (id), ng.ng_Flags = (flags))
	AT(left, field, "Detail", GAD_DETAIL, PLACETEXT_LEFT);
	gadget = gadgets[GAD_DETAIL] = CreateGadget(CYCLE_KIND, gadget, &ng, GTCY_Labels, (ULONG)detail_labels,
		GTCY_Active, detail_index(s->detail), TAG_DONE);
	y += line;
	AT(left, field, "Screen", GAD_MODE_TEXT, PLACETEXT_LEFT);
	gadget = gadgets[GAD_MODE_TEXT] = CreateGadget(TEXT_KIND, gadget, &ng, GTTX_Text, (ULONG)mode_text,
		GTTX_Border, TRUE, GTTX_CopyText, TRUE, TAG_DONE);
	AT(left + field + 8, char_width * 12, "Choose...", GAD_CHOOSE, PLACETEXT_IN);
	gadget = gadgets[GAD_CHOOSE] = CreateGadget(BUTTON_KIND, gadget, &ng, GA_Disabled, !settings_asl, TAG_DONE);
	y += line;
	AT(left, field, NULL, GAD_PICTURE, 0);    /* (Anthony, 2026-12-16: say the screen choice is not in use yet) */
	gadget = CreateGadget(TEXT_KIND, gadget, &ng, GTTX_Text,
		(ULONG)"(future use: does nothing yet)", TAG_DONE);
	y += line;
	AT(left, field, "Pixels", GAD_PIXELS, PLACETEXT_LEFT);
	gadget = gadgets[GAD_PIXELS] = CreateGadget(CYCLE_KIND, gadget, &ng, GTCY_Labels, (ULONG)pixel_labels,
		GTCY_Active, s->pixels_double, TAG_DONE);
	y += line;
	AT(left, 26, "Sound", GAD_SKIP, PLACETEXT_LEFT);
	gadget = gadgets[GAD_SKIP] = CreateGadget(CHECKBOX_KIND, gadget, &ng, GTCB_Checked, s->sound_skip,
		GTCB_Scaled, TRUE, GA_Disabled, s->exact_sound, TAG_DONE);
	AT(left + 34, field, NULL, GAD_SKIP + 100, 0);
	gadget = CreateGadget(TEXT_KIND, gadget, &ng, GTTX_Text, (ULONG)"Skip idle sound passes", TAG_DONE);
	y += line;
	AT(left, 26, NULL, GAD_HALF, 0);
	gadget = gadgets[GAD_HALF] = CreateGadget(CHECKBOX_KIND, gadget, &ng, GTCB_Checked, s->half_fx,
		GTCB_Scaled, TRUE, GA_Disabled, s->exact_sound, TAG_DONE);
	AT(left + 34, field, NULL, GAD_HALF + 100, 0);
	gadget = CreateGadget(TEXT_KIND, gadget, &ng, GTTX_Text, (ULONG)"Half-rate effects (car, speech full)", TAG_DONE);
	y += line;
	AT(left, 26, NULL, GAD_EXACT, 0);
	gadget = gadgets[GAD_EXACT] = CreateGadget(CHECKBOX_KIND, gadget, &ng, GTCB_Checked, s->exact_sound,
		GTCB_Scaled, TRUE, TAG_DONE);
	AT(left + 34, field, NULL, GAD_EXACT + 100, 0);
	gadget = CreateGadget(TEXT_KIND, gadget, &ng, GTTX_Text, (ULONG)"Exact arcade sound (slower)", TAG_DONE);
	y += line;
	AT(left, 26, NULL, GAD_LIVE, 0);
	gadget = gadgets[GAD_LIVE] = CreateGadget(CHECKBOX_KIND, gadget, &ng, GTCB_Checked, s->live_music,
		GTCB_Scaled, TRUE, TAG_DONE);
	AT(left + 34, field, NULL, GAD_LIVE + 100, 0);
	gadget = CreateGadget(TEXT_KIND, gadget, &ng, GTTX_Text, (ULONG)"Live music (needs a fast CPU)", TAG_DONE);
	y += line;
	AT(left, field, "Pacing", GAD_PACING, PLACETEXT_LEFT);
	gadget = gadgets[GAD_PACING] = CreateGadget(CYCLE_KIND, gadget, &ng, GTCY_Labels, (ULONG)pacing_labels,
		GTCY_Active, !s->adaptive, TAG_DONE);
	y += line;
	AT(left, char_width * 16, "Audio mode...", GAD_AHI, PLACETEXT_IN);
	gadget = gadgets[GAD_AHI] = CreateGadget(BUTTON_KIND, gadget, &ng, TAG_DONE);
	y += line + 6;
	const int button = (width - screen->WBorLeft - screen->WBorRight - 16 - 3 * 8) / 4;
	static const char *const names[] = { "Play", "Save", "Defaults", "Quit" };
	for (int b = 0; b < 4; b++)
	{
		AT(screen->WBorLeft + 8 + b * (button + 8), button, names[b], GAD_PLAY + b, PLACETEXT_IN);
		gadget = gadgets[GAD_PLAY + b] = CreateGadget(BUTTON_KIND, gadget, &ng, TAG_DONE);
	}
	y += line + 6;
#undef AT
	if (!gadget)
	{
		play = true;
		goto done;
	}

	window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)screen, WA_Title, (ULONG)"OutRunners 060 - settings",
		WA_Left, 20, WA_Top, screen->BarHeight + 4, WA_Width, width, WA_Height, y + screen->WBorBottom,
		WA_Gadgets, (ULONG)list, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
		WA_Activate, TRUE, WA_SimpleRefresh, TRUE, WA_AutoAdjust, TRUE,
		WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY | BUTTONIDCMP | CYCLEIDCMP | CHECKBOXIDCMP,
		TAG_DONE);
	if (!window)
	{
		play = true;
		goto done;
	}
	GT_RefreshWindow(window, NULL);

	for (bool waiting = true; waiting;)
	{
		WaitPort(window->UserPort);
		struct IntuiMessage *message;
		while (waiting && (message = GT_GetIMsg(window->UserPort)))
		{
			const ULONG class = message->Class;
			const UWORD code = message->Code;
			const struct Gadget *hit = (const struct Gadget *)message->IAddress;
			GT_ReplyIMsg(message);
			if (class == IDCMP_REFRESHWINDOW)
			{
				GT_BeginRefresh(window);
				GT_EndRefresh(window, TRUE);
			}
			else if (class == IDCMP_CLOSEWINDOW || (class == IDCMP_VANILLAKEY && code == 27))
				waiting = false;
			else if (class == IDCMP_VANILLAKEY && code == 13)
				play = true, waiting = false;
			else if (class == IDCMP_GADGETUP)
				switch (hit->GadgetID)
				{
				case GAD_DETAIL:
					s->detail = code == 2 ? AMIGA_DETAIL_LOW : code == 1 ? AMIGA_DETAIL_MEDIUM : AMIGA_DETAIL_HIGH;
					s->pixels_double = code == 2;    /* (Low draws 2x2; the pixels can be changed after) */
					GT_SetGadgetAttrs(gadgets[GAD_PIXELS], window, NULL, GTCY_Active, s->pixels_double, TAG_DONE);
					break;
				case GAD_PIXELS: s->pixels_double = code != 0; break;
				case GAD_SKIP: s->sound_skip = !s->sound_skip; break;
				case GAD_HALF: s->half_fx = !s->half_fx; break;
				case GAD_EXACT:
					s->exact_sound = !s->exact_sound;
					GT_SetGadgetAttrs(gadgets[GAD_SKIP], window, NULL, GA_Disabled, s->exact_sound, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_HALF], window, NULL, GA_Disabled, s->exact_sound, TAG_DONE);
					break;
				case GAD_LIVE: s->live_music = !s->live_music; break;
				case GAD_PACING: s->adaptive = code == 0; break;
				case GAD_CHOOSE:
					choose_mode(window, s);
					describe_mode(s->mode, mode_text, sizeof mode_text);
					GT_SetGadgetAttrs(gadgets[GAD_MODE_TEXT], window, NULL, GTTX_Text, (ULONG)mode_text, TAG_DONE);
					break;
				case GAD_AHI: run_ahi_prefs(); break;
				case GAD_PLAY: play = true; waiting = false; break;
				case GAD_SAVE:
					if (!amiga_settings_save(s))
						SetWindowTitles(window, (UBYTE *)"OutRunners 060 - could not save", (UBYTE *)-1);
					else
						SetWindowTitles(window, (UBYTE *)"OutRunners 060 - settings saved", (UBYTE *)-1);
					break;
				case GAD_DEFAULTS:
					amiga_settings_defaults(s);
					GT_SetGadgetAttrs(gadgets[GAD_DETAIL], window, NULL, GTCY_Active, 0, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_PIXELS], window, NULL, GTCY_Active, 0, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_SKIP], window, NULL, GTCB_Checked, TRUE, GA_Disabled, FALSE, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_HALF], window, NULL, GTCB_Checked, TRUE, GA_Disabled, FALSE, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_EXACT], window, NULL, GTCB_Checked, FALSE, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_LIVE], window, NULL, GTCB_Checked, FALSE, TAG_DONE);
					GT_SetGadgetAttrs(gadgets[GAD_PACING], window, NULL, GTCY_Active, 0, TAG_DONE);
					describe_mode(s->mode, mode_text, sizeof mode_text);
					GT_SetGadgetAttrs(gadgets[GAD_MODE_TEXT], window, NULL, GTTX_Text, (ULONG)mode_text, TAG_DONE);
					break;
				case GAD_QUIT: waiting = false; break;
				}
		}
	}

done:
	if (window) CloseWindow(window);
	if (list) FreeGadgets(list);
	if (visual) FreeVisualInfo(visual);
	if (screen) UnlockPubScreen(NULL, screen);
	if (settings_asl) CloseLibrary(settings_asl);
	if (settings_gadtools) CloseLibrary(settings_gadtools);
	if (settings_graphics) CloseLibrary((struct Library *)settings_graphics);
	if (settings_intuition) CloseLibrary((struct Library *)settings_intuition);
	settings_asl = settings_gadtools = NULL;
	settings_graphics = NULL;
	settings_intuition = NULL;
	return play;
}
