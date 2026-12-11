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
 *  Misc system stuff needed by Doom.
 *  Vespyr Android build (from the doom_s3 badge port's i_system.c): the monotonic clock without the paused time,
 *  and the IWAD as one read-only mmap of the file DoomEngine copied to app storage instead of the flash partition.
 *
 *-----------------------------------------------------------------------------
 */

#include <ctype.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include "config.h"
#include "m_argv.h"
#include "lprintf.h"
#include "doomtype.h"
#include "doomdef.h"
#include "m_fixed.h"
#include "r_fps.h"
#include "i_system.h"
#include "i_joy.h"
#include "android_doom.h"

int realtime=0;

int64_t doom_now_us(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int64_t gameUs(void)
{
  return doom_now_us() - doom_clock_offset_us;
}

void I_uSleep(unsigned long usecs)
{
  // As the badge (at least one 1 ms tick): TryRunTics passes 0 while it waits for the next tic, which would spin.
  usleep(usecs ? usecs : 1000);
}

static unsigned long getMsTicks() {
  return (unsigned long)(gameUs() / 1000);
}

int I_GetTime_RealTime (void)
{
  // Every wait in the engine (TryRunTics, the wipe, the menus) polls the clock: the place to notice a stop.
  doom_check_quit();
  return (int)((gameUs() * TICRATE) / 1000000);
}

const int displaytime=0;

fixed_t I_GetTimeFrac (void)
{
  unsigned long now;
  fixed_t frac;


  now = getMsTicks();

  if (tic_vars.step == 0)
    return FRACUNIT;
  else
  {
    frac = (fixed_t)((now - tic_vars.start + displaytime) * FRACUNIT / tic_vars.step);
    if (frac < 0)
      frac = 0;
    if (frac > FRACUNIT)
      frac = FRACUNIT;
    return frac;
  }
}


void I_GetTime_SaveMS(void)
{
  if (!movement_smooth)
    return;

  tic_vars.start = getMsTicks();
  tic_vars.next = (unsigned int) ((tic_vars.start * tic_vars.msec + 1.0f) / tic_vars.msec);
  tic_vars.step = tic_vars.next - tic_vars.start;
}

unsigned long I_GetRandomTimeSeed(void)
{
	return 4; //per https://xkcd.com/221/
}

const char* I_GetVersionString(char* buf, size_t sz)
{
  sprintf(buf,"%s v%s (http://prboom.sourceforge.net/)",PACKAGE,VERSION);
  return buf;
}

const char* I_SigString(char* buf, size_t sz, int signum)
{
  return buf;
}

/* The IWAD: one read-only mapping of the whole file, made by doom_engine_run before the engine starts. Files are
 * offsets into it (d_main.c always opens "DOOM1.WAD"); nothing is ever written. */
static const unsigned char *wadBase;
static size_t wadSize;

int doom_wad_map(const char *path, char *err, size_t errlen)
{
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0 || fstat(fd, &st) != 0 || st.st_size < 12) {
		snprintf(err, errlen, "cannot read the WAD %s", path);
		if (fd >= 0) close(fd);
		return -1;
	}
	void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (p == MAP_FAILED) {
		snprintf(err, errlen, "cannot map the WAD %s", path);
		return -1;
	}
	wadBase = p;
	wadSize = (size_t)st.st_size;
	// As the badge checks it (app_main.c): an IWAD whose lump directory lies inside the file.
	uint32_t numlumps, infotableofs;
	memcpy(&numlumps, wadBase + 4, 4);
	memcpy(&infotableofs, wadBase + 8, 4);
	if (memcmp(wadBase, "IWAD", 4) != 0 || infotableofs > wadSize || numlumps > (wadSize - infotableofs) / 16) {
		snprintf(err, errlen, "not an IWAD, or its directory lies outside the file: %s", path);
		doom_wad_unmap();
		return -1;
	}
	lprintf(LO_INFO, "WAD %s mapped, %u lumps\n", path, (unsigned)numlumps);
	return 0;
}

void doom_wad_unmap(void)
{
	if (wadBase)
		munmap((void *)wadBase, wadSize);
	wadBase = NULL;
	wadSize = 0;
}

typedef struct {
	int used;
	int offset;
} FileDesc;

static FileDesc fds[32];

int I_Open(const char *wad, int flags) {
	int x=3;
	while (x<32 && fds[x].used) x++;
	if (x<32 && strcmp(wad, "DOOM1.WAD")==0 && wadBase) {
		fds[x].used=1;
		fds[x].offset=0;
	} else {
		lprintf(LO_INFO, "I_Open: open %s failed\n", wad);
		return -1;
	}
	return x;
}

int I_Lseek(int ifd, off_t offset, int whence) {
	if (whence==SEEK_SET) {
		fds[ifd].offset=offset;
	} else if (whence==SEEK_CUR) {
		fds[ifd].offset+=offset;
	} else if (whence==SEEK_END) {
		lprintf(LO_INFO, "I_Lseek: SEEK_END unimplemented\n");
	}
	return fds[ifd].offset;
}

int I_Filelength(int ifd)
{
	return (int)wadSize;
}

void I_Close(int fd) {
	fds[fd].used=0;
}

void *I_Mmap(void *addr, size_t length, int prot, int flags, int ifd, off_t offset) {
	if (offset<0 || (size_t)offset>wadSize || length>wadSize-(size_t)offset) {
		lprintf(LO_ERROR, "I_Mmap: offset %d len %d outside the WAD\n", (int)offset, (int)length);
		return NULL;
	}
	return (void*)(wadBase+offset);
}

int I_Munmap(void *addr, size_t length) {
	return 0;
}

void I_Read(int ifd, void* vbuf, size_t sz)
{
	const uint8_t *d=I_Mmap(NULL, sz, 0, 0, ifd, fds[ifd].offset);
	if (!d) I_Error("I_Read: outside the WAD");
	memcpy(vbuf, d, sz);
}

const char *I_DoomExeDir(void)
{
  return "";
}

char* I_FindFile(const char* wfname, const char* ext)
{
  return NULL; // d_main.c names the IWAD itself (FindIWADFile); there is nothing else to look for
}

void I_SetAffinityMask(void)
{
}

/* config.h says HAVE_STRLWR (newlib has it, on the badge); bionic does not. d_deh.c lowercases DEHACKED lines with it. */
char *strlwr(char *str)
{
  for (char *p = str; *p; p++)
    *p = tolower((unsigned char)*p);
  return str;
}
