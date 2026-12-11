// Copyright 2016-2017 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at

//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// doom_s3 (2026): the PSX controller is replaced by the phone over BLE (ble_ctl.c). Runs in the game task
// (I_StartTic): button changes become key down/up events, the sticks go to G_BuildTiccmd.
// Vespyr Android build: the same mapping (the badge's gamepad.c), fed by DoomEngine.setPad (doom_host) instead of
// the BLE INPUT packet.

#include <stdlib.h>
#include <stdint.h>

#include "doomdef.h"
#include "doomtype.h"
#include "doomstat.h"
#include "d_items.h"
#include "m_argv.h"
#include "d_event.h"
#include "g_game.h"
#include "d_main.h"
#include "gamepad.h"
#include "lprintf.h"
#include "android_doom.h"

// Button bits, as the badge's INPUT packet (ble_ctl.h) and DoomProtocol.java.
enum {
	BTN_FORWARD, BTN_BACK, BTN_TURN_LEFT, BTN_TURN_RIGHT, BTN_STRAFE_LEFT,
	BTN_STRAFE_RIGHT, BTN_FIRE, BTN_USE, BTN_RUN, BTN_NEXT_WEAPON, BTN_PREV_WEAPON,
	BTN_MENU, BTN_ENTER, BTN_AUTOMAP, BTN_COUNT
};

//The gamepad uses keyboard emulation, but for compilation, these variables need to be placed
//somewhere. THis is as good a place as any.
int usejoystick=0;
int joyleft, joyright, joyup, joydown;

int gamepad_move, gamepad_turn, gamepad_strafe;

// Button bit -> key. NULL: next/prev weapon, handled below.
static int *const keymap[BTN_COUNT]={
	&key_up, &key_down, &key_left, &key_right, &key_strafeleft, &key_straferight,
	&key_fire, &key_use, &key_speed, NULL, NULL, &key_escape, &key_menu_enter, &key_map,
};

// The number key of the next (dir 1) or previous (dir -1) owned weapon that has ammo, or -1.
static int weaponKey(int dir)
{
	static int *const wkey[NUMWEAPONS]={&key_weapon1, &key_weapon2, &key_weapon3, &key_weapon4, &key_weapon5,
		&key_weapon6, &key_weapon7, &key_weapon8, &key_weapon9}; // weapontype_t order
	if (gamestate!=GS_LEVEL || demoplayback)
		return -1;
	const player_t *p=&players[consoleplayer];
	int w=p->pendingweapon!=wp_nochange ? p->pendingweapon : p->readyweapon;
	for (int i=1; i<NUMWEAPONS; i++) {
		int c=(w+dir*i+NUMWEAPONS)%NUMWEAPONS;
		if (p->weaponowned[c] && (weaponinfo[c].ammo==am_noammo || p->ammo[weaponinfo[c].ammo]>0))
			return *wkey[c];
	}
	return -1;
}

static int stick(int v)
{
	return v < -127 ? -127 : v > 127 ? 127 : v;
}

void gamepadPoll(void)
{
	static uint16_t old;
	static int heldKey=-1; // a weapon key pressed last poll, released now (it must be down for one ticcmd)
	uint16_t b;
	int m, t, s;
	event_t ev={0};

	pthread_mutex_lock(&doom_host->lock);
	b=(uint16_t)doom_host->buttons;
	m=doom_host->move;
	t=doom_host->turn;
	s=doom_host->strafe;
	pthread_mutex_unlock(&doom_host->lock);
	if (heldKey>=0) {
		ev.type=ev_keyup;
		ev.data1=heldKey;
		D_PostEvent(&ev);
		heldKey=-1;
	}
	for (int i=0; i<BTN_COUNT; i++) {
		uint16_t bit=1u<<i;
		if (!((old^b)&bit))
			continue;
		if (keymap[i]) {
			ev.type=(b&bit) ? ev_keydown : ev_keyup;
			ev.data1=*keymap[i];
			D_PostEvent(&ev);
		} else if ((b&bit) && heldKey<0 && (heldKey=weaponKey(i==BTN_NEXT_WEAPON ? 1 : -1))>=0) {
			ev.type=ev_keydown;
			ev.data1=heldKey;
			D_PostEvent(&ev);
		}
	}
	old=b;
	gamepad_move=stick(m);
	gamepad_turn=stick(t);
	gamepad_strafe=stick(s);
}

void gamepadInit(void)
{
	lprintf(LO_INFO, "gamepadInit: the DOOM Pad on this phone.\n");
}
