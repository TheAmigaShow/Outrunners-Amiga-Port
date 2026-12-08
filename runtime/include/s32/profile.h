/*
 * The profiling build's frame parts (ORUNNERS_PROFILE, the Amiga's OR060-PROF): where the time of each game tick
 * goes. A part entered inside another is charged its own time, and the one it interrupted resumes when it leaves.
 * Without ORUNNERS_PROFILE the macros are nothing, and the build is the normal one.
 */
#ifndef S32_PROFILE_H
#define S32_PROFILE_H

enum s32_profile_part
{
	S32_PROFILE_GAME,           /* the game's own program, its controls and the rest of the tick */
	S32_PROFILE_SOUND_PROGRAM,  /* the sound program (the Z80's), run as the board's time moves on */
	S32_PROFILE_SOUND_CHIPS,    /* the YM3438 and MultiPCM making their samples */
	S32_PROFILE_EFFECTS,        /* the effects mixed at the end of a tick and handed to the audio task */
	S32_PROFILE_TILES,          /* the text, bitmap, tilemap and backdrop layers */
	S32_PROFILE_MIXER,          /* the layers and sprites mixed into the output picture */
	S32_PROFILE_SPRITE_ERASE,   /* the sprite buffer cleared */
	S32_PROFILE_SPRITE_DRAW,    /* the sprite lists drawn into the sprite buffer */
	S32_PROFILE_PRESENT,        /* the picture onto the screen: AGA chunky-to-planar or the RTG copy */
	S32_PROFILE_WAIT,           /* waiting: the tick's deadline, or room in the effects ring */
	S32_PROFILE_PARTS
};

#ifdef ORUNNERS_PROFILE
int s32_profile_enter(int part);
void s32_profile_leave(int previous);
#define S32_PROFILE_ENTER(part) const int s32_profile_previous_ = s32_profile_enter(part)
#define S32_PROFILE_LEAVE() s32_profile_leave(s32_profile_previous_)
#else
#define S32_PROFILE_ENTER(part) ((void)0)
#define S32_PROFILE_LEAVE() ((void)0)
#endif

#endif
