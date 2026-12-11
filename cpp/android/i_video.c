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
 *  DOOM graphics stuff.
 *  Vespyr Android build (from the doom_s3 badge port's i_video.c): each finished 411x133 8-bit frame, the current
 *  palette (RGB) and the status-bar values go to the Java side (doom_host, jni.c) instead of the badge's panel.
 *
 *-----------------------------------------------------------------------------
 */

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "m_argv.h"
#include "doomstat.h"
#include "doomdef.h"
#include "doomtype.h"
#include "d_items.h"
#include "v_video.h"
#include "r_draw.h"
#include "d_main.h"
#include "d_event.h"
#include "gamepad.h"
#include "i_video.h"
#include "z_zone.h"
#include "w_wad.h"
#include "st_stuff.h"
#include "am_map.h"
#include "lprintf.h"
#include "android_doom.h"

_Static_assert(SCREENWIDTH == DOOM_W * DOOM_SCALE && SCREENHEIGHT == DOOM_H * DOOM_SCALE && SCREENPITCH == SCREENWIDTH &&
               DOOM_SCALE >= 1 && DOOM_SCALE <= DOOM_SCALE_MAX,
               "the engine draws the badge's 411x133 times DOOM_SCALE, one byte per pixel, no padding");

extern int st_faceindex; /* st_stuff.c (doom_s3: no longer static) */

int use_fullscreen=0;
int use_doublebuffer=0;

// Vespyr: the phone's text while the pad streams (android_doom.h); built in I_FinishUpdate, sent only when it changed.
int doom_text_off;
static char text[DOOM_TEXT_BYTES], sent[DOOM_TEXT_BYTES];
static size_t text_len;

void doom_text(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(text + text_len, sizeof text - text_len, fmt, ap);
	va_end(ap);
	if (n < 0 || text_len + n + 2 > sizeof text) { // full: this record is dropped whole
		text[text_len] = 0;
		return;
	}
	text_len += n;
	text[text_len++] = '\x1e'; // the record's end
	text[text_len] = 0;
}


void I_StartTic (void)
{
	gamepadPoll();
}

void I_ShutdownGraphics(void)
{
}

//
// I_UpdateNoBlit
//
void I_UpdateNoBlit (void)
{
}


void I_StartFrame (void)
{
	// The pad screen is not showing (DoomEngine.pause): wait here, and keep the paused time out of the game clock.
	doom_host_t *h = doom_host;
	pthread_mutex_lock(&h->lock);
	if (h->paused && !h->quit) {
		int64_t t = doom_now_us();
		while (h->paused && !h->quit)
			pthread_cond_wait(&h->wake, &h->lock);
		doom_clock_offset_us += doom_now_us() - t;
	}
	doom_text_off = h->map_wanted; // one value for the whole frame (the drawers and I_FinishUpdate agree)
	pthread_mutex_unlock(&h->lock);
	doom_check_quit();
}


int I_StartDisplay(void)
{
  return true;
}

void I_EndDisplay(void)
{
}

static unsigned char palette[768]; // the PLAYPAL page in use, RGB
static int palette_page;          // which page (0..13)

#if DOOM_SCALE > 1
/* Vespyr upscale: the badge's 411x133 frame from the engine's S-times frame. A block of one colour keeps that colour
 * exactly; any other badge pixel is its S x S block's mean in linear light, then the palette colour nearest to that mean
 * (sRGB distance) through a 6-bit-per-channel table, one per PLAYPAL page, built the first time the page is used. */
static float pal_lin[256][3];             // the page in use, linear light
static unsigned char lin_srgb6[16385];   // linear (x 16384) -> sRGB, 6 bits
static unsigned char *page_lut[14];      // per page: 2^18 entries, (r6 << 12 | g6 << 6 | b6) -> palette index

static const unsigned char *badge_lut(void)
{
	unsigned char *lut = page_lut[palette_page];
	if (lut)
		return lut;
	lut = malloc(1 << 18);
	if (!lut)
		I_Error("badge_lut: no memory");
	for (int c = 0; c < (1 << 18); c++) {
		int r = ((c >> 12) & 63) * 255 / 63, g = ((c >> 6) & 63) * 255 / 63, b = (c & 63) * 255 / 63;
		int best = 0, bestd = 1 << 30;
		for (int i = 0; i < 256; i++) {
			int dr = r - palette[3 * i], dg = g - palette[3 * i + 1], db = b - palette[3 * i + 2];
			int d = dr * dr + dg * dg + db * db;
			if (d < bestd) { bestd = d; best = i; }
		}
		lut[c] = (unsigned char)best;
	}
	return page_lut[palette_page] = lut;
}

static void badge_frame(unsigned char *out)
{
	enum { S = DOOM_SCALE, N = DOOM_SCALE * DOOM_SCALE };
	if (!lin_srgb6[16384])
		for (int i = 0; i <= 16384; i++)
			lin_srgb6[i] = (unsigned char)(pow(i / 16384.0, 1 / 2.2) * 63 + 0.5);
	const unsigned char *lut = badge_lut(), *src = screens[0].data;
	for (int y = 0; y < DOOM_H; y++)
		for (int x = 0; x < DOOM_W; x++) {
			const unsigned char *b = src + y * S * SCREENPITCH + x * S;
			int same = 1;
			float r = 0, g = 0, bl = 0;
			for (int dy = 0; dy < S; dy++)
				for (int dx = 0; dx < S; dx++) {
					int i = b[dy * SCREENPITCH + dx];
					same &= i == b[0];
					r += pal_lin[i][0]; g += pal_lin[i][1]; bl += pal_lin[i][2];
				}
			out[y * DOOM_W + x] = same ? b[0] : lut[lin_srgb6[(int)(r * (16384.f / N) + 0.5f)] << 12 |
			                                         lin_srgb6[(int)(g * (16384.f / N) + 0.5f)] << 6 |
			                                         lin_srgb6[(int)(bl * (16384.f / N) + 0.5f)]];
		}
}
#endif

static int clampU16(int v)
{
	return v < 0 ? 0 : v > 0xFFFF ? 0xFFFF : v;
}

//
// I_FinishUpdate
//

void I_FinishUpdate (void)
{
	// The status values as the badge's BLE STATUS packet has them (ble_ctl.c ble_ctl_status_update).
	const player_t *p = &players[displayplayer];
	int s[DS_COUNT] = {0};
	s[DS_GAMESTATE] = menuactive ? 4 : gamestate == GS_LEVEL ? (demoplayback ? 5 : 0)
	                : gamestate == GS_INTERMISSION ? 1 : gamestate == GS_FINALE ? 2 : 3;
	s[DS_HEALTH] = p->health < -32768 ? -32768 : p->health > 32767 ? 32767 : p->health;
	s[DS_ARMOR] = clampU16(p->armorpoints);
	s[DS_ARMORTYPE] = p->armortype;
	s[DS_READYWEAPON] = p->readyweapon;
	for (int i = 0; i < 8 && i < NUMWEAPONS; i++) // as the badge: SSG (8) has no bit
		s[DS_WEAPONS] |= (p->weaponowned[i] ? 1 : 0) << i;
	for (int i = 0; i < 4 && i < NUMAMMO; i++) {
		s[DS_AMMO + i] = clampU16(p->ammo[i]);
		s[DS_MAXAMMO + i] = clampU16(p->maxammo[i]);
	}
	for (int i = 0; i < NUMCARDS; i++)
		s[DS_CARDS] |= (p->cards[i] ? 1 : 0) << i;
	s[DS_FACE] = st_faceindex;
	s[DS_EPISODE] = gameepisode;
	s[DS_MAP] = gamemap;
	s[DS_KILLS] = clampU16(p->killcount);
	s[DS_TOTALKILLS] = clampU16(totalkills);
	s[DS_ITEMS] = clampU16(p->itemcount);
	s[DS_SECRETS] = clampU16(p->secretcount);
	s[DS_LEVELTIME] = leveltime;

	// Vespyr: while the pad streams, the phone's map, drawn aside: the badge's frame (screens[0]) never has it.
	static unsigned char map[DOOM_W * DOOM_H];
	int mapped = __atomic_load_n(&doom_host->map_wanted, __ATOMIC_ACQUIRE) && AM_DrawPhone(map);

	// Vespyr: the text this frame left out (doom_text_off), as records for the phone.
	int texted = 0;
	if (doom_text_off) {
		text_len = 0;
		text[0] = 0;
		M_PhoneText();
		HU_PhoneText();
		if (gamestate == GS_INTERMISSION)
			WI_PhoneText();
		if (gamestate == GS_FINALE)
			F_PhoneText();
		texted = strcmp(text, sent) != 0;
		if (texted)
			memcpy(sent, text, text_len + 1);
	}

	// One copy under the lock; the engine keeps drawing into screens[0] while Java reads this one (jni.c).
#if DOOM_SCALE > 1
	static unsigned char badge[DOOM_W * DOOM_H];
	badge_frame(badge); // outside the lock: only this thread touches it
	const unsigned char *small = badge;
#else
	const unsigned char *small = screens[0].data;
#endif
	pthread_mutex_lock(&doom_host->lock);
	memcpy(doom_host->frame, small, DOOM_W * DOOM_H);
	memcpy(doom_host->frame + DOOM_W * DOOM_H, palette, sizeof palette);
	memcpy(doom_host->status, s, sizeof s);
	doom_host->frame_no++;
	if (doom_host->hires) { // Vespyr upscale: the phone's picture at the engine's own size
		memcpy(doom_host->hires, screens[0].data, SCREENWIDTH * SCREENHEIGHT);
		memcpy(doom_host->hires + SCREENWIDTH * SCREENHEIGHT, palette, sizeof palette);
		doom_host->hires_w = SCREENWIDTH;
		doom_host->hires_h = SCREENHEIGHT;
		doom_host->hires_no = doom_host->frame_no;
	}
	mapped = mapped && doom_host->map_wanted; // switched off while it was drawn: not published
	if (mapped)
		memcpy(doom_host->map, map, sizeof map);
	doom_host->map_no = mapped ? doom_host->frame_no : 0;
	if (doom_text_off && (texted || !doom_host->text_no)) { // text_no 0: a new stream (jni.c nativeSetMap) wants it again
		memcpy(doom_host->text, sent, text_len + 1);
		doom_host->text_no++;
	}
	pthread_mutex_unlock(&doom_host->lock);
}

void I_SetPalette (int pal)
{
	int pplump = W_GetNumForName("PLAYPAL");
	const byte * src = W_CacheLumpNum(pplump);
	memcpy(palette, src + pal*(3*256), sizeof palette);
	W_UnlockLumpNum(pplump);
	palette_page = pal >= 0 && pal < 14 ? pal : 0;
#if DOOM_SCALE > 1
	for (int i = 0; i < 256; i++)
		for (int c = 0; c < 3; c++)
			pal_lin[i][c] = powf(palette[3 * i + c] / 255.f, 2.2f);
#endif
}


unsigned char *screenbuf;

void I_PreInitGraphics(void)
{
	lprintf(LO_INFO, "preinitgfx\n");
	screenbuf=malloc(SCREENWIDTH*SCREENHEIGHT);
	if (!screenbuf)
		I_Error("I_PreInitGraphics: no memory for the frame");
}


// CPhipps -
// I_SetRes
// Sets the screen resolution
void I_SetRes(void)
{
  int i;

  // set first three to standard values
  for (i=0; i<3; i++) {
    screens[i].width = SCREENWIDTH;
    screens[i].height = SCREENHEIGHT;
    screens[i].byte_pitch = SCREENPITCH;
    screens[i].short_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE16);
    screens[i].int_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE32);
  }

  // statusbar
  screens[4].width = SCREENWIDTH;
  screens[4].height = (ST_SCALED_HEIGHT+1);
  screens[4].byte_pitch = SCREENPITCH;
  screens[4].short_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE16);
  screens[4].int_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE32);

  screens[0].not_on_heap=true;
  screens[0].data=screenbuf;

  lprintf(LO_INFO,"I_SetRes: Using resolution %dx%d\n", SCREENWIDTH, SCREENHEIGHT);
}

void I_InitGraphics(void)
{
  static int    firsttime=1;

  if (firsttime)
  {
    firsttime = 0;

    lprintf(LO_INFO, "I_InitGraphics: %dx%d\n", SCREENWIDTH, SCREENHEIGHT);

    /* Set the video mode */
    I_UpdateVideoMode();

	gamepadInit();
  }
}


void I_UpdateVideoMode(void)
{
  video_mode_t mode;

  lprintf(LO_INFO, "I_UpdateVideoMode: %dx%d\n", SCREENWIDTH, SCREENHEIGHT);

  mode = VID_MODE8;

  V_InitMode(mode);
  V_DestroyUnusedTrueColorPalettes();
  V_FreeScreens();

  I_SetRes();

  V_AllocScreens();

  R_InitBuffer(SCREENWIDTH, SCREENHEIGHT);

}
