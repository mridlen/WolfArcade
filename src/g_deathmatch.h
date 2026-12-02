/*
** g_deathmatch.h
**
** [WolfArcade] Deathmatch rules: time and frag limits, frag messages, and
** working out who won.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_DEATHMATCH_H__
#define __G_DEATHMATCH_H__

class AActor;
class FString;
class player_t;

namespace Deathmatch
{
	// Match limits, saved in the config (DMTimeLimit in minutes,
	// DMFragLimit, PlunderScoreLimit in points).  0 turns a limit off.
	extern int TimeLimit;
	extern int FragLimit;
	extern int ScoreLimit;

	enum EEndReason
	{
		END_None,
		END_TimeLimit,
		END_FragLimit,
		END_ScoreLimit
	};

	// The limit for this kind of match: ScoreLimit in Plunder, FragLimit
	// otherwise.
	int Limit();

	// What a player has scored this match: treasure points in Plunder,
	// frags otherwise.
	int PointsOf(unsigned int player);

	// A match is starting.
	void NewMatch();

	// Once per tic: ends the match when a limit is reached.
	void Tick();
	EEndReason EndReason();

	// Seconds left on the clock, or -1 with no time limit.
	int SecondsLeft();

	// A player died: count it and tell everyone ("P1 FRAGGED P2").
	void PlayerDied(player_t &victim, AActor *attacker);

	// A player's (team game: their team's) points, for the limit and winner.
	int ScoreOf(unsigned int player);

	// The winner, for the scoreboard.  Returns false on a draw.  In team
	// deathmatch the winner is a team (PCOLOR_* of the team), otherwise a
	// player number.
	bool GetWinner(int &winner);

	// Team games: a team's points.
	int TeamScore(int team);

	void ReadConfig();
	void WriteConfig();
}

#endif
