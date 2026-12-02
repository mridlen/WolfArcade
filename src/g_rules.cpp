/*
** g_rules.cpp
**
** [WolfArcade] Game rules for local (and networked) multiplayer.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include "g_rules.h"
#include "wl_agent.h"
#include "wl_net.h"
#include "zstring.h"
#include "g_playersetup.h"
#include "wl_game.h"

namespace GameRules
{

EGameType Type = GT_Campaign;
bool SingleLevel = false;

bool CanHurt(const player_t *attacker, const player_t *victim)
{
	if(!attacker || !victim)
		return true;

	// Just spawned in deathmatch (your own splash still counts).
	if(attacker != victim && victim->protectedUntil > gamestate.TimeCount)
		return false;

	switch(Type)
	{
		default:
		case GT_Campaign:
		case GT_Survival:
			return false;
		case GT_Deathmatch:
		case GT_Plunder:
			return true;
		case GT_TeamDeathmatch:
		case GT_TeamPlunder:
			// Your own splash damage still hurts you, as in deathmatch.
			return attacker == victim || attacker->team != victim->team;
	}
}

bool SetTypeFromName(const char *name)
{
	FString n(name);
	if(n.CompareNoCase("campaign") == 0 || n.CompareNoCase("coop") == 0)
		Type = GT_Campaign;
	else if(n.CompareNoCase("survival") == 0)
		Type = GT_Survival;
	else if(n.CompareNoCase("deathmatch") == 0 || n.CompareNoCase("dm") == 0)
		Type = GT_Deathmatch;
	else if(n.CompareNoCase("teamdm") == 0 || n.CompareNoCase("tdm") == 0)
		Type = GT_TeamDeathmatch;
	else if(n.CompareNoCase("plunder") == 0)
		Type = GT_Plunder;
	else if(n.CompareNoCase("teamplunder") == 0 || n.CompareNoCase("tplunder") == 0)
		Type = GT_TeamPlunder;
	else
		return false;
	return true;
}

const char *TypeName()
{
	switch(Type)
	{
		default:
		case GT_Campaign: return "Campaign";
		case GT_Survival: return "Campaign Survival";
		case GT_Deathmatch: return "Deathmatch";
		case GT_TeamDeathmatch: return "Team Deathmatch";
		case GT_Plunder: return "Plunder";
		case GT_TeamPlunder: return "Team Plunder";
	}
}

void AssignDefaultTeams()
{
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		if(!IsTeamGame())
			players[i].team = TEAM_None;
		else if(!Net::IsNetGame() && PlayerSetupFor(i).color < NUM_TEAMCOLORS)
			players[i].team = PlayerSetupFor(i).color;
		else
			players[i].team = i % 2 == 0 ? TEAM_Red : TEAM_Blue;
	}
}

}
