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
}

#endif
