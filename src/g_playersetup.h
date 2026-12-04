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

// [WolfArcade] Player colours.  The first four are also the team colours
// (same order as ETeam in g_rules.h).
enum
{
	PCOLOR_Red,
	PCOLOR_Blue,
	PCOLOR_Green,
	PCOLOR_Yellow,
	PCOLOR_Purple,
	PCOLOR_Cyan,
	PCOLOR_White,
	PCOLOR_Gray,

	NUM_PLAYERCOLORS,
	NUM_TEAMCOLORS = 4
};

struct PlayerColorInfo
{
	const char *name;
	BYTE r, g, b;
};
extern const PlayerColorInfo PlayerColors[NUM_PLAYERCOLORS];

// [WolfArcade] Player skins: which enemy's body a player wears in
// multiplayer (see r_sprites.cpp).  Purely cosmetic: every skin plays as
// BJPlayer.
enum EPlayerSkin
{
	PSKIN_Guard,
	PSKIN_SS,
	PSKIN_Officer,
	PSKIN_Mutant,

	NUM_PLAYERSKINS
};
extern const char *const PlayerSkinNames[NUM_PLAYERSKINS];

enum ECrosshair
{
	CROSSHAIR_Off,
	CROSSHAIR_Cross,
	CROSSHAIR_Dot,
	CROSSHAIR_Circle,
	CROSSHAIR_Angle,

	NUM_CROSSHAIRS
};
extern const char *const CrosshairNames[NUM_CROSSHAIRS];

// How the digital turn controls (keys, gamepad buttons) turn.  Applied when
// input is polled, so demos and netplay carry the result and need nothing
// extra.  The analog stick and the mouse have their own sensitivity.
enum ETurnStyle
{
	// Doom's slow start: the first TURN_SLOWTICS tics of a press turn at
	// half walking speed, walking or running, so a tap can line up a shot.
	TURN_Doom,
	// Wolf3D's: full speed from the first tic.
	TURN_Classic,

	NUM_TURNSTYLES
};

// How fast strafing is next to moving forward.  Applied when input is
// polled, like turning, to the keys and the stick (not the mouse).
enum EStrafeStyle
{
	// Doom's sidemove/forwardmove: 24/25 walking, 40/50 running.
	STRAFE_Doom,
	// Wolf3D's: as fast as moving forward.
	STRAFE_Classic,

	NUM_STRAFESTYLES
};

// Turn and strafe speed choices, in percent of the style's speed.
static const int SpeedChoices[] = { 50, 60, 70, 80, 90, 100, 110, 125, 150 };
static const int NUM_SPEEDS = sizeof(SpeedChoices)/sizeof(SpeedChoices[0]);
static const int DEFAULT_SPEED_INDEX = 5; // 100%

struct PlayerSetup
{
	// [WolfArcade] The join screen's choices (control style, colour, skin,
	// crosshair) last for the session: PlayerSetup_ResetSession puts them
	// back at boot and when the cabinet times out.  Only the control style
	// has an operator's default (devmode's Customize Controls), saved as
	// P<n>_ControlStyle.
	EControlStyle	controlStyle;
	EControlStyle	defaultControlStyle;
	int				color;		// PCOLOR_*
	int				skin;		// EPlayerSkin
	int				crosshair;	// ECrosshair
	ETurnStyle		turnStyle;
	int				turnSpeed;	// Index into SpeedChoices
	EStrafeStyle	strafeStyle;
	int				strafeSpeed;	// Index into SpeedChoices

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

// Puts every panel's join screen choices back to their defaults: player N
// in colour N, the guard skin, the cross crosshair and the operator's
// control style.  Bindings, gamepads, turn and strafe are left alone.
void PlayerSetup_ResetSession();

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

// Which control panel each player in the game is sitting at.  The join
// screen packs the players who joined into slots 0..n-1, so a lone player
// at panel 3 is player 1 but uses panel 3's controls and settings.
extern unsigned int PlayerPanel[MAXLOCALPLAYERS];
void PlayerSetup_ResetPanels(); // Player N at panel N
inline PlayerSetup &PlayerSetupFor(unsigned int player) { return playerSetup[PlayerPanel[player % MAXLOCALPLAYERS]]; }

// Seconds the join screen waits for everyone to lock in (0 = no limit).
// Saved as JoinTimeout.
extern int JoinTimeout;

#endif
