/* The Android platform layer's own glue (i_main.c, i_system.c, i_video.c, input.c). */
#ifndef ANDROID_DOOM_H
#define ANDROID_DOOM_H
#include <stddef.h>
#include <stdint.h>
#include "doom_host.h"

extern doom_host_t *doom_host;       /* set by doom_engine_run for this run */
extern int64_t doom_clock_offset_us; /* subtracted from the monotonic clock: the run's start plus the time spent paused */

int64_t doom_now_us(void);           /* CLOCK_MONOTONIC, microseconds */
void doom_check_quit(void);          /* the Java side asked the engine to stop: ends the run (longjmp to doom_engine_run) */

/* The IWAD as one read-only mapping of the file (i_system.c). 0, or -1 with the reason in err. */
int doom_wad_map(const char *path, char *err, size_t errlen);
void doom_wad_unmap(void);

/* Vespyr: while the pad streams (doom_host map_wanted, read once per frame in I_StartFrame), the badge's frame carries
 * no text: the drawers skip it, and I_FinishUpdate gathers it as records for the phone (doom_host text[]). */
extern int doom_text_off;
/* Appends one record (fields joined by \x1f, as DoomText.java parses them); a full buffer drops it. */
void doom_text(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void M_PhoneText(void); /* m_menu.c: T, M, I, S, B records */
void HU_PhoneText(void); /* hu_stuff.c: H, A */
void WI_PhoneText(void); /* wi_stuff.c: W */
void F_PhoneText(void); /* f_finale.c: F */

#endif
