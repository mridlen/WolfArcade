/*
** g_coop.h
**
** [WolfArcade] Co-op campaign rules for local (and networked) multiplayer:
** shared keys, who reached the exit, Campaign Survival's shared lives and
** spectating, and the multiplayer end-of-level tally.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_COOP_H__
#define __G_COOP_H__

class AActor;
class ClassDef;
class player_t;

namespace Coop
{
	// A level is starting: forget the keys found and who exited.
	void NewLevel();

	// Shared keys.  When a player picks up a key in co-op every other living
	// player gets one too, and anyone who respawns later in the level gets
	// the keys found so far.
	void KeyPickedUp(const ClassDef *keyClass, AActor *toucher);
	void GiveFoundKeys(player_t &player);

	// The player who triggered the exit (for the tally), from the exit
	// specials.
	void SetExitPlayer(AActor *activator);

	// Campaign Survival keeps one pool of lives for everyone, in
	// players[0].lives.
	bool IsSurvival();
	int SharedLives();
	void GiveSharedLives(int amount);

	// May this dead player respawn now?  In Survival this spends a life;
	// with none left the player stays dead and watches a teammate.
	bool TryRespawn(player_t &player);

	// Is this dead player out of lives and watching someone else?
	bool IsSpectating(const player_t &player);

	// Once per tic: point spectators at a living teammate, and end the game
	// when nobody is left.
	void Tick();

	// End of level.  Local multiplayer gets a tally of every player;
	// otherwise this is the classic LevelCompleted().
	void LevelCompleted();
}

#endif
