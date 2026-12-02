/*
** g_deathmatch.cpp
**
** [WolfArcade] Deathmatch rules (Plunder included): time, frag and score
** limits, frag messages, and working out who won.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include "wl_def.h"
#include "g_deathmatch.h"
#include "actor.h"
#include "config.h"
#include "g_playersetup.h"
#include "g_rules.h"
#include "r_splitscreen.h"
#include "templates.h"
#include "wl_agent.h"
#include "wl_game.h"
#include "wl_net.h"
#include "wl_play.h"
#include "zstring.h"

namespace Deathmatch
{

int TimeLimit = 5;
int FragLimit = 0;
int ScoreLimit = 0;
static EEndReason endReason = END_None;

void NewMatch()
{
	endReason = END_None;
}

EEndReason EndReason()
{
	return endReason;
}

int SecondsLeft()
{
	if(TimeLimit <= 0)
		return -1;
	return MAX<int>(0, TimeLimit*60 - gamestate.TimeCount/TICRATE);
}

int Limit()
{
	return GameRules::IsPlunder() ? ScoreLimit : FragLimit;
}

int PointsOf(unsigned int player)
{
	return GameRules::IsPlunder() ? players[player].score : players[player].frags;
}

int ScoreOf(unsigned int player)
{
	if(!GameRules::IsTeamGame())
		return PointsOf(player);
	return TeamScore(players[player].team);
}

void Tick()
{
	if(!GameRules::IsDeathmatch() || playstate != ex_stillplaying || endReason != END_None)
		return;

	if(TimeLimit > 0 && SecondsLeft() == 0)
		endReason = END_TimeLimit;
	else if(Limit() > 0)
	{
		for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
		{
			if(ScoreOf(i) >= Limit())
			{
				endReason = GameRules::IsPlunder() ? END_ScoreLimit : END_FragLimit;
				break;
			}
		}
	}

	if(endReason != END_None)
		playstate = ex_completed;
}

static unsigned int Label(unsigned int player)
{
	return (Net::IsNetGame() ? player : PlayerPanel[player % MAXLOCALPLAYERS]) + 1;
}

void PlayerDied(player_t &victim, AActor *attacker)
{
	++victim.deaths;

	if(!GameRules::IsDeathmatch())
		return;

	FString msg;
	if(attacker && attacker->player && attacker->player != &victim)
		msg.Format("P%u FRAGGED P%u", Label(attacker->player->GetPlayerNum()), Label(victim.GetPlayerNum()));
	else
		msg.Format("P%u DIED", Label(victim.GetPlayerNum()));
	SplitScreen::AddMessage(msg);
}

int TeamScore(int team)
{
	int total = 0;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		if(players[i].team == team)
			total += PointsOf(i);
	}
	return total;
}

bool GetWinner(int &winner)
{
	if(GameRules::IsTeamGame())
	{
		int teamScore[NUM_TEAMCOLORS] = { 0 };
		bool teamPlaying[NUM_TEAMCOLORS] = { false };
		for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
		{
			const int team = players[i].team;
			if(team >= 0 && team < NUM_TEAMCOLORS)
			{
				teamScore[team] += PointsOf(i);
				teamPlaying[team] = true;
			}
		}

		int best = -1;
		bool tie = false;
		for(int t = 0;t < NUM_TEAMCOLORS;++t)
		{
			if(!teamPlaying[t])
				continue;
			if(best < 0 || teamScore[t] > teamScore[best])
			{
				best = t;
				tie = false;
			}
			else if(teamScore[t] == teamScore[best])
				tie = true;
		}
		winner = best;
		return best >= 0 && !tie;
	}

	int best = -1;
	bool tie = false;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		if(best < 0 || PointsOf(i) > PointsOf(best))
		{
			best = i;
			tie = false;
		}
		else if(PointsOf(i) == PointsOf(best))
			tie = true;
	}
	winner = best;
	return best >= 0 && !tie;
}

void ReadConfig()
{
	config.CreateSetting("DMTimeLimit", 5);
	config.CreateSetting("DMFragLimit", 0);
	config.CreateSetting("PlunderScoreLimit", 0);
	TimeLimit = clamp<int>(config.GetSetting("DMTimeLimit")->GetInteger(), 0, 60);
	FragLimit = clamp<int>(config.GetSetting("DMFragLimit")->GetInteger(), 0, 200);
	ScoreLimit = clamp<int>(config.GetSetting("PlunderScoreLimit")->GetInteger(), 0, 1000000);
}

void WriteConfig()
{
	config.GetSetting("DMTimeLimit")->SetValue(TimeLimit);
	config.GetSetting("DMFragLimit")->SetValue(FragLimit);
	config.GetSetting("PlunderScoreLimit")->SetValue(ScoreLimit);
}

}
