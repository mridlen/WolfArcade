/*
** g_joinscreen.h
**
** [WolfArcade] The join screen shown before a local multiplayer game: each
** control panel presses fire to join, picks a colour (team), crosshair and
** control style, and locks in.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_JOINSCREEN_H__
#define __G_JOINSCREEN_H__

namespace JoinScreen
{
	// Runs the join screen.  Returns true when the game should start, with
	// Net::InitVars.numPlayers and PlayerPanel set to the players who
	// joined.  Returns false (screen faded out) if it was cancelled or the
	// countdown ran out with nobody joined.
	bool Run();
}

#endif
