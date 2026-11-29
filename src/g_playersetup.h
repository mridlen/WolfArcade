/*
** g_playersetup.h
**
** [WolfArcade] Per-player settings for local multiplayer: control style
** (Tank or WASD) and which gamepad each player uses.  Key bindings live in
** playerControlScheme (wl_def.h).
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_PLAYERSETUP_H__
#define __G_PLAYERSETUP_H__

#include "wl_def.h"
#include "zstring.h"

enum EControlStyle
{
	// The bindings as configured: on the default bindings the stick (and
	// the arrow keys) turn and the strafe controls strafe.
	CTRL_Tank,
	// Swaps turning and strafing on the same wiring, so the stick strafes
	// and the strafe controls turn.
	CTRL_WASD,

	NUM_CONTROLSTYLES
};

struct PlayerSetup
{
	EControlStyle	controlStyle;

	// What the config asks for: a gamepad's position in SDL's list at the
	// time it was chosen, plus its GUID so it can be found again if the
	// order changes.  -1 / empty for none.
	int				gamepadIndex;
	FString			gamepadGUID;

	// The device actually read this session (IN_JoyDevice*), -1 for none.
	int				gamepad;
};

extern PlayerSetup playerSetup[MAXLOCALPLAYERS];

// Config hooks, called from ReadConfig/FinalReadConfig/WriteConfig.
void PlayerSetup_ReadConfig();
void PlayerSetup_WriteConfig();

// Matches each player's configured gamepad to a connected device.  Needs the
// input system started.
void PlayerSetup_ResolveGamepads();

// Menu: give a player a connected device (-1 for none) and remember it.
void PlayerSetup_SetGamepad(unsigned int player, int device);

// How many control panels the machine has (1-4): the most players a local
// game can have.  With one, New Game is the classic single-player menu.
// Saved as ControlPanels; --players overrides it for the session.
unsigned int NumControlPanels();
void PlayerSetup_SetControlPanels(unsigned int panels);
void PlayerSetup_OverrideControlPanels(unsigned int panels);

#endif
