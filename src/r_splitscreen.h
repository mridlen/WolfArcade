/*
** r_splitscreen.h
**
** [WolfArcade] Split-screen views for local multiplayer: how the screen is
** divided, and what's drawn over each view (HUD, damage tint, stats pane).
** The 3D view itself is drawn per view by ThreeDRefresh (wl_draw.cpp).
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __R_SPLITSCREEN_H__
#define __R_SPLITSCREEN_H__

#include "wl_def.h"

class AActor;
class FFont;
class FString;

// The player whose eyes the renderer is looking through right now.  Equal to
// ConsolePlayer except while ThreeDRefresh draws split-screen views.
extern unsigned int ViewPlayer;

namespace SplitScreen
{
	enum ETwoPlayerLayout
	{
		SPLIT2_TopBottom,
		SPLIT2_SideBySide,
		NUM_SPLIT2
	};

	enum EFourPlayerLayout
	{
		SPLIT4_Grid,		// 2x2.  With three players the fourth pane shows stats.
		SPLIT4_Columns,		// One column per player, for very wide screens.
		NUM_SPLIT4
	};

	enum EScreenOrder
	{
		ORDER_Columns,		// 1 3 / 2 4: players 1 and 2 on the left
		ORDER_Rows,			// 1 2 / 3 4
		NUM_ORDERS
	};

	extern int TwoPlayerLayout;
	extern int FourPlayerLayout;
	extern int ScreenOrder;

	struct View
	{
		int x, y, w, h;
		int player; // -1 for the stats pane
	};

	// More than one local player sharing this screen.
	bool IsActive();

	// Fills in the views for the current screen size and player count and
	// returns how many there are (including a stats pane, if any).
	unsigned int GetViews(View (&views)[MAXLOCALPLAYERS]);
	// The same for a given number of players (the join screen lays out the
	// control panels before anyone has joined).
	unsigned int GetViewsFor(unsigned int numPlayers, View (&views)[MAXLOCALPLAYERS]);

	// Drawing helpers shared with the join screen.  Scale is in screen
	// pixels per 320x200 pixel; strings are clipped to the view.
	int ViewScale(const View &view);
	int DrawString(const View &view, FFont *font, int color, int x, int y, int scale, const char *str);
	int StringWidth(const View &view, FFont *font, int scale, const char *str);
	// The same with every digit in a cell as wide as the widest digit, for
	// numbers that change while they're on screen (timers, countdowns).
	int DrawMonoString(const View &view, FFont *font, int color, int x, int y, int scale, const char *str);
	int MonoStringWidth(const View &view, FFont *font, int scale, const char *str);
	int PlayerColorIndex(int color); // Palette entry for a PCOLOR_*
	void DrawCrosshair(int style, int x, int y, int scale, int palcolor);

	// A crosshair on the single full-screen view, when this is an arcade
	// setup (more than one control panel).
	void DrawSingleViewCrosshair();

	// A line shown at the top of every view for a few seconds ("P1 FRAGGED
	// P2").
	void AddMessage(const FString &text);

	// The text colour (CR_*) closest to a PCOLOR_* player colour.
	int PlayerTextColor(int color);

	// Everything drawn on top of the 3D views: tints, HUDs, stats pane.
	void DrawOverlays(const View *views, unsigned int numViews);

	// The local player's camera nearest a point, for positional sound.
	AActor *NearestListener(fixed x, fixed y);

	void ReadConfig();
	void WriteConfig();
}

#endif
