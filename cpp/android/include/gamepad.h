#ifndef GAMEPAD_H
#define GAMEPAD_H

void gamepadInit(void);
void gamepadPoll(void);

// doom_s3: the phone's analog sticks (BLE INPUT, ble_ctl.c), -127..127, set by gamepadPoll and added to the
// ticcmd in G_BuildTiccmd. move > 0 forward, turn > 0 right, strafe > 0 right. 0 when no phone.
extern int gamepad_move, gamepad_turn, gamepad_strafe;

#endif
