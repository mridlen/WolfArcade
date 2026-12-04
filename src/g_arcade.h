/*
** g_arcade.h
**
** [WolfArcade] Cabinet lockdown.  A cabinet normally runs locked: the menus
** offer only what a player needs, the menus are driven by the control
** panels (fire selects, use backs out), and nothing quits the program.
** Devmode, from --devmode on the command line or the devmode key (keypad
** minus by default) at the attract screen, unlocks everything for the
** operator.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_ARCADE_H__
#define __G_ARCADE_H__

#include "id_in.h"

namespace Arcade
{
	extern bool DevMode;		// Operator mode: full menus, quitting, debug keys
	extern int DevModeKey;		// Scancode that toggles DevMode (config: DevModeKey)

	void ReadConfig();
	void WriteConfig();

	// Called for every key press before anything else sees it.  Returns
	// true if the key was the devmode key and was used (so it should be
	// swallowed).  Only works outside a real game: the attract screen, the
	// menus before a game, demos and AutoWolf.
	bool CheckDevModeKey(ScanCode scan);

	// True once after DevMode changed, for a menu to redraw itself.
	bool ConsumeMenuRefresh();

	// What the control panels are doing, for driving menus: the stick
	// (or whatever is bound to moving and turning), fire and use, from
	// every control panel through its own bindings and gamepad.
	struct MenuInput
	{
		bool up, down, left, right;
		bool fire, use;
	};
	void ReadPanels(MenuInput &input);
	// Whether any control panel has a gamepad assigned, so its buttons are
	// read through the panel's bindings rather than by button number.
	bool PanelsHaveGamepads();

	// "DEVMODE" in the corner of the screen while it's on.
	void DrawDevModeTag();

	// Idle timeout.  With nobody touching the controls for IdleTimeout
	// seconds, the cabinet goes back to attract mode: a game is abandoned
	// (no high score, no initials), menus close, and the session resets
	// (ResetSession).  In a game the last IdleWarning seconds count down
	// mid screen.  Off in devmode, in net games and in attract mode itself.
	extern int IdleTimeout;		// Seconds, 0 = off (config: IdleTimeout)
	extern int IdleWarning;		// Seconds (config: IdleWarning)
	// DemoLoop: attract mode starting or ending.  Restarts the idle clock.
	void SetAttract(bool on);

	// Somebody pressed something (key events from id_in).
	void NoteActivity();
	// True once the cabinet has sat idle for IdleTimeout seconds.  Polls the
	// control panels for changes first, so loops waiting on input can just
	// call this.  Marks the session as timed out.
	bool IdleExpired();
	// In a game: checks the local players' tic commands instead of polling
	// the panels, draws nothing.  Seconds until the timeout while within
	// the warning, else -1; 0 once it has expired.
	int CheckIdleInGame();
	// "RETURNING TO DEMO IN: 15" mid screen, from PlayFrame.
	void DrawIdleWarning();
	// True once after the idle timeout fired.
	bool ConsumeTimedOut();
	bool TimedOut();

	// What a fresh cabinet looks like to the next player: initials back to
	// AAA and each panel's join screen choices (colour, skin, crosshair,
	// control style) back to their defaults.  The operator's settings
	// (bindings, gamepads, turn and strafe) are kept.  Called at boot and
	// when the idle timeout fires.
	void ResetSession();
}

#endif
