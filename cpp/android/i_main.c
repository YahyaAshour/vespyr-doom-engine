/* Emacs style mode select   -*- C++ -*-
 *-----------------------------------------------------------------------------
 *
 *
 *  PrBoom: a Doom port merged with LxDoom and LSDLDoom
 *  based on BOOM, a modified and improved DOOM engine
 *  Copyright (C) 1999 by
 *  id Software, Chi Hoang, Lee Killough, Jim Flynn, Rand Phares, Ty Halderman
 *  Copyright (C) 1999-2000 by
 *  Jess Haas, Nicolas Kalkhof, Colin Phipps, Florian Schulze
 *  Copyright 2005, 2006 by
 *  Florian Schulze, Colin Phipps, Neil Stevens, Andrey Budko
 *
 *  This program is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License
 *  as published by the Free Software Foundation; either version 2
 *  of the License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
 *  02111-1307, USA.
 *
 * DESCRIPTION:
 *      Startup and quit functions. Handles signals, inits the
 *      memory management, then calls D_DoomMain. Also contains
 *      I_Init which does other system-related startup stuff.
 *
 *      Vespyr Android build (from the doom_s3 badge port's i_main.c): doom_engine_run, the run on the engine
 *      thread (jni.c). exit() is wrapped (-Wl,--wrap=exit) and ends the run, never the app; so does a stop from the
 *      Java side. lprintf's vprintf is wrapped to logcat (tag DOOM).
 *
 *-----------------------------------------------------------------------------
 */

#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
/* not <android/log.h>: its stdbool.h clashes with doomtype.h's boolean (as esp_timer.h did on the badge) */
int __android_log_write(int prio, const char *tag, const char *text);
#define ANDROID_LOG_INFO 4

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif
#include "doomdef.h"
#include "m_argv.h"
#include "d_main.h"
#include "m_fixed.h"
#include "i_system.h"
#include "i_video.h"
#include "z_zone.h"
#include "lprintf.h"
#include "m_random.h"
#include "doomstat.h"
#include "g_game.h"
#include "m_misc.h"
#include "i_sound.h"
#include "i_main.h"
#include "r_fps.h"
#include "lprintf.h"
#include "doom_proof.h"
#include "android_doom.h"


/* Most of the following has been rewritten by Lee Killough
 *
 * I_GetTime
 * killough 4/13/98: Make clock rate adjustable by scale factor
 * cphipps - much made static
 */

int realtic_clock_rate = 100;
static int_64_t I_GetTime_Scale = 1<<24;

static int I_GetTime_Scaled(void)
{
  return (int)( (int_64_t) I_GetTime_RealTime() * I_GetTime_Scale >> 24);
}



static int  I_GetTime_FastDemo(void)
{
  static int fasttic;
  return fasttic++;
}



static int I_GetTime_Error(void)
{
  I_Error("I_GetTime_Error: GetTime() used before initialization");
  return 0;
}



int (*I_GetTime)(void) = I_GetTime_Error;

void I_Init(void)
{
  /* killough 4/14/98: Adjustable speedup based on realtic_clock_rate */
  if (fastdemo)
    I_GetTime = I_GetTime_FastDemo;
  else
    if (realtic_clock_rate != 100)
      {
        I_GetTime_Scale = ((int_64_t) realtic_clock_rate << 24) / 100;
        I_GetTime = I_GetTime_Scaled;
      }
    else
      I_GetTime = I_GetTime_RealTime;

  {
    /* killough 2/21/98: avoid sound initialization if no sound & no music */
    if (!(nomusicparm && nosfxparm))
      I_InitSound();
  }

  R_InitInterpolation();
}

unsigned int endoom_mode; /* m_misc.c's default; no ENDOOM screen here */

static void PrintVer(void)
{
  char vbuf[200];
  lprintf(LO_INFO,"%s\n",I_GetVersionString(vbuf,200));
}


static int has_exited;

/* I_SafeExit
 * This function is called instead of exit() by functions that might be called
 * during the exit process (i.e. after exit() has already been called)
 * Prevent infinitely recursive exits -- killough
 */

void I_SafeExit(int rc)
{
  if (!has_exited)    /* If it hasn't exited yet, exit now -- killough */
    {
      has_exited=rc ? 2 : 1;
      exit(rc);
    }
}

int doom_main(int argc, char const * const *argv)
{
  myargc = argc;
  myargv = argv;

  /* Version info */
  lprintf(LO_INFO,"\n");
  PrintVer();

  /* Android: no atexit() handlers (Z_Close is empty): exit() never runs them, and the library is unloaded after
   * every run. */

  Z_Init();                  /* 1/18/98 killough: start up memory stuff first */

  I_SetAffinityMask();

  /* cphipps - call to video specific startup code */
  I_PreInitGraphics();

  D_DoomMain ();
  return 0;
}

/* ---------------------------------------------------------------- Android: one run on the engine thread */

doom_host_t *doom_host;
int64_t doom_clock_offset_us;

static jmp_buf runEnd;
static int exitCode, stopped;
static char lastLine[256]; /* the last log line: I_Error prints its message just before exit(-1) */

void doom_check_quit(void)
{
  if (__atomic_load_n(&doom_host->quit, __ATOMIC_ACQUIRE)) {
    stopped = 1;
    longjmp(runEnd, 1);
  }
}

_Noreturn void __wrap_exit(int rc)
{
  exitCode = rc;
  longjmp(runEnd, 1);
}

/* bionic's assert() failure (-Wl,--wrap=__assert2): end the run like any engine error, never the app. */
_Noreturn void __wrap___assert2(const char *file, int line, const char *function, const char *expr)
{
  I_Error("assert %s (%s:%d)", expr, file, line);
  exit(-1); /* not reached (I_Error exits); callers were compiled for a __noreturn __assert2 */
}

int __wrap_vprintf(const char *fmt, va_list ap)
{
  char line[512];
  int n = vsnprintf(line, sizeof line, fmt, ap);
  size_t len = strlen(line);
  while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
    line[--len] = 0;
  if (len) {
    __android_log_write(ANDROID_LOG_INFO, "DOOM", line);
    snprintf(lastLine, sizeof lastLine, "%s", line);
  }
  return n;
}

/* Every heap block of a run, so its end can free them all (-Wl,--wrap=malloc,--wrap=free). z_zone.c is the engine's
 * only caller of malloc/free (checked with llvm-nm: z_zone.h maps every other file's malloc/free/strdup onto the zone).
 * Z_FreeTags cannot do it: it frees in an order that then writes into already freed blocks (r_patch.c user pointers). */
typedef struct block { struct block *prev, *next; } block_t; /* 16 bytes: keeps malloc's 16-byte alignment */
static block_t heap = {&heap, &heap};
void *__real_malloc(size_t size);
void __real_free(void *p);

void *__wrap_malloc(size_t size)
{
  block_t *b = size > SIZE_MAX - sizeof *b ? NULL : __real_malloc(sizeof *b + size);
  if (!b)
    return NULL;
  b->prev = &heap;
  b->next = heap.next;
  heap.next->prev = b;
  heap.next = b;
  return b + 1;
}

void __wrap_free(void *p)
{
  if (!p)
    return;
  block_t *b = (block_t *)p - 1;
  b->prev->next = b->next;
  b->next->prev = b->prev;
  __real_free(b);
}

static int freeAll(void)
{
  int n = 0;
  for (; heap.next != &heap; n++)
    __wrap_free(heap.next + 1);
  return n;
}

void proof_timedemo_done(unsigned gametics, unsigned realtics)
{
  /* PrBoom's own behaviour (the badge goes on with its proof loop instead): report and end. */
  I_Error("Timed %u gametics in %u realtics (%.1f fps)", gametics, realtics,
          realtics ? gametics * (double)TICRATE / realtics : 0.0);
}

void proof_demo_advanced(int demosequence)
{
}

/* The only symbol jni.c looks up. Each run gets a freshly loaded library, so every static above starts clean. */
__attribute__((visibility("default"))) int doom_engine_run(doom_host_t *host)
{
  /* Straight into a game, as the badge does when the phone connects: E1M1, skill 3 (Hurt Me Plenty). */
  static const char *argv[] = {"doom", "-skill", "3", "-warp", "1", "1", NULL};
  doom_host = host;
  doom_clock_offset_us = doom_now_us();
  char err[sizeof host->error] = "";
  if (doom_wad_map(host->wad, err, sizeof err) != 0) {
    exitCode = -1;
  } else {
    if (!setjmp(runEnd)) {
      doom_main(6, argv);
      exitCode = 0; /* D_DoomLoop never returns; if it did, the game simply ended */
    }
    if (!stopped) /* before any more logging replaces lastLine */
      snprintf(err, sizeof err, "%s", exitCode ? (lastLine[0] ? lastLine : "error") : "DOOM ended");
    lprintf(LO_INFO, "run end: %d heap blocks freed\n", freeAll());
    doom_wad_unmap();
  }
  pthread_mutex_lock(&host->lock);
  memcpy(host->error, err, sizeof err);
  pthread_mutex_unlock(&host->lock);
  lprintf(LO_INFO, "run ended: rc=%d %s\n", exitCode, stopped ? "(stopped)" : err);
  return exitCode;
}
