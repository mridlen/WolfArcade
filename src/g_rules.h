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
	GT_TeamDeathmatch	// Deathmatch with teams, no damage within a team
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

	inline bool IsDeathmatch() { return Type == GT_Deathmatch || Type == GT_TeamDeathmatch; }
	inline bool IsTeamGame() { return Type == GT_TeamDeathmatch; }
	inline bool IsCoop() { return Type == GT_Campaign || Type == GT_Survival; }

	// Deathmatch modes remove monsters and respawn items.
	inline bool NoMonsters() { return IsDeathmatch(); }
	inline bool RespawnItems() { return IsDeathmatch(); }

	// Can a player-controlled attacker damage (or auto-aim at) a player?
	// Campaign: never.  Deathmatch: always.  Team deathmatch: only the
	// other teams.  Either side being NULL means it isn't player vs player.
	bool CanHurt(const player_t *attacker, const player_t *victim);

	// Parses "campaign", "survival", "deathmatch"/"dm" or "teamdm"/"tdm".  Returns false
	// and leaves Type unchanged if the name isn't recognised.
	bool SetTypeFromName(const char *name);
	const char *TypeName();

	// Gives every player in the game their team: the team colour they
	// picked (their player colour, when it's one of the four team colours),
	// otherwise Red/Blue alternately.
	void AssignDefaultTeams();
}

#endif
