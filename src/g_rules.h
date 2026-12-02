/*
** g_rules.h
**
** [WolfArcade] Game rules for local (and networked) multiplayer: which kind
** of game is being played and who may hurt whom.  Replaces the hard-wired
** Net::FriendlyFire()/NoMonsters()/RespawnItems() helpers from ECWolf.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_RULES_H__
#define __G_RULES_H__

class player_t;

enum EGameType
{
	GT_Campaign,		// Single player or co-op through the episode, respawning
	GT_Survival,		// Co-op through the episode with shared lives (rules: phase 6)
	GT_Deathmatch,		// Every player for themselves, no monsters
	GT_TeamDeathmatch,	// Deathmatch with teams, no damage within a team
	GT_Plunder,		// Deathmatch scored by treasure points instead of frags
	GT_TeamPlunder		// Plunder with teams, no damage within a team
};

enum ETeam
{
	TEAM_None = -1,
	TEAM_Red,
	TEAM_Blue,
	TEAM_Green,
	TEAM_Yellow,

	NUM_TEAMS
};

namespace GameRules
{
	extern EGameType Type;

	// New Game -> Single Level: one map, single player, then the game ends.
	extern bool SingleLevel;

	// Plunder is a deathmatch (no monsters, items respawn, everyone's a
	// target) where the treasure you pick up scores, not your frags.
	inline bool IsPlunder() { return Type == GT_Plunder || Type == GT_TeamPlunder; }
	inline bool IsDeathmatch() { return Type == GT_Deathmatch || Type == GT_TeamDeathmatch || IsPlunder(); }
	inline bool IsTeamGame() { return Type == GT_TeamDeathmatch || Type == GT_TeamPlunder; }
	inline bool IsCoop() { return Type == GT_Campaign || Type == GT_Survival; }

	// Deathmatch modes remove monsters and respawn items.
	inline bool NoMonsters() { return IsDeathmatch(); }
	inline bool RespawnItems() { return IsDeathmatch(); }

	// Can a player-controlled attacker damage (or auto-aim at) a player?
	// Campaign: never.  Deathmatch: always.  Team deathmatch: only the
	// other teams.  Either side being NULL means it isn't player vs player.
	bool CanHurt(const player_t *attacker, const player_t *victim);

	// Parses "campaign", "survival", "deathmatch"/"dm", "teamdm"/"tdm",
	// "plunder" or "teamplunder"/"tplunder".  Returns false
	// and leaves Type unchanged if the name isn't recognised.
	bool SetTypeFromName(const char *name);
	const char *TypeName();

	// Gives every player in the game their team: the team colour they
	// picked (their player colour, when it's one of the four team colours),
	// otherwise Red/Blue alternately.
	void AssignDefaultTeams();
}

#endif
