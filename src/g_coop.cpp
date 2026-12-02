/*
** g_coop.cpp
**
** [WolfArcade] Co-op campaign rules for local (and networked) multiplayer.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include "wl_def.h"
#include "g_coop.h"
#include "g_deathmatch.h"
#include <algorithm>
#include "id_ca.h"
#include "actor.h"
#include "c_cvars.h"
#include "g_mapinfo.h"
#include "g_playersetup.h"
#include "g_rules.h"
#include "id_in.h"
#include "id_sd.h"
#include "id_vh.h"
#include "id_vl.h"
#include "r_splitscreen.h"
#include "tarray.h"
#include "templates.h"
#include "v_font.h"
#include "v_palette.h"
#include "v_video.h"
#include "wl_agent.h"
#include "wl_game.h"
#include "wl_inter.h"
#include "wl_menu.h"
#include "wl_net.h"
#include "wl_play.h"
#include "a_inventory.h"
#include "a_keys.h"
#include "g_shared/a_playerpawn.h"
#include "thingdef/thingdef.h"

namespace Coop
{

static TArray<const ClassDef *> foundKeys;
static int exitPlayer = -1;
static bool givingKeys = false; // Handing out copies, don't share those again

void NewLevel()
{
	foundKeys.Clear();
	exitPlayer = -1;
}

//------------------------------------------------------------------------------
// Shared keys

static bool GiveKey(const ClassDef *keyClass, AActor *pawn)
{
	AInventory *item = static_cast<AInventory *>(AActor::Spawn(keyClass, 0, 0, 0, 0));
	item->RemoveFromWorld();
	if(!item->CallTryPickup(pawn))
	{
		item->Destroy();
		return false;
	}
	return true;
}

void KeyPickedUp(const ClassDef *keyClass, AActor *toucher)
{
	if(givingKeys || !GameRules::IsCoop() || !Net::IsMultiplayer() || !toucher->player)
		return;

	for(unsigned int i = 0;i < foundKeys.Size();++i)
	{
		if(foundKeys[i] == keyClass)
			return; // Already shared
	}
	foundKeys.Push(keyClass);

	givingKeys = true;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		player_t &p = players[i];
		if(&p != toucher->player && p.mo && p.mo->health > 0)
			GiveKey(keyClass, p.mo);
	}
	givingKeys = false;
}

void GiveFoundKeys(player_t &player)
{
	if(!player.mo || !GameRules::IsCoop())
		return;

	givingKeys = true;
	for(unsigned int i = 0;i < foundKeys.Size();++i)
		GiveKey(foundKeys[i], player.mo);
	givingKeys = false;
}

void SetExitPlayer(AActor *activator)
{
	if(activator && activator->player)
		exitPlayer = activator->player->GetPlayerNum();
}

//------------------------------------------------------------------------------
// Campaign Survival

bool IsSurvival()
{
	return GameRules::Type == GT_Survival && Net::IsMultiplayer() && gamestate.difficulty->LivesCount >= 0;
}

int SharedLives()
{
	return players[0].lives;
}

void GiveSharedLives(int amount)
{
	players[0].lives = clamp(players[0].lives + amount, 0, 9);
}

bool TryRespawn(player_t &player)
{
	if(!IsSurvival())
		return true;
	if(players[0].lives <= 0)
		return false;
	--players[0].lives;
	return true;
}

bool IsSpectating(const player_t &player)
{
	// TObjPtr can't be read through a const reference.
	AActor *camera = const_cast<player_t &>(player).camera;
	return player.state == player_t::PST_DEAD && camera && camera != player.mo;
}

static bool IsAlive(const player_t &p)
{
	return p.state == player_t::PST_LIVE && p.mo && p.mo->health > 0;
}

void Tick()
{
	if(!IsSurvival() || playstate != ex_stillplaying)
		return;

	// Anyone still alive?  (Players waiting to respawn count while there
	// are lives to spend.)
	int firstAlive = -1;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		if(IsAlive(players[i]))
		{
			firstAlive = i;
			break;
		}
	}

	if(firstAlive < 0)
	{
		if(players[0].lives > 0)
			return; // Someone will respawn

		// Everyone's dead and the lives are gone: game over.  Died() in
		// wl_game.cpp takes the last life and shows the game over screen.
		for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
			players[i].camera = players[i].mo;
		players[0].lives = 0;
		playstate = ex_died;
		return;
	}

	if(players[0].lives > 0)
		return; // Nobody needs to spectate yet

	// Out of lives: dead players watch a living teammate once they've been
	// down long enough to respawn.
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		player_t &p = players[i];
		if(p.state != player_t::PST_DEAD || p.RespawnEligible == -1 || p.RespawnEligible > gamestate.TimeCount)
			continue;

		const bool watchingLiving = p.camera && p.camera != p.mo && p.camera->player && IsAlive(*p.camera->player);
		if(!watchingLiving)
			p.camera = players[firstAlive].mo;
	}
}

//------------------------------------------------------------------------------
// Tally

// Fire, use, Enter, Space or Escape from anyone playing.
static bool AnyonePressed(TicCmd_t (&cmds)[MAXLOCALPLAYERS], bool (&held)[MAXLOCALPLAYERS+1])
{
	bool pressed = false;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers && i < MAXLOCALPLAYERS;++i)
	{
		PollPanelInput(PlayerPanel[i], cmds[i]);
		const bool now = cmds[i].buttonstate[bt_attack] || cmds[i].buttonstate[bt_use];
		pressed |= now && !held[i];
		held[i] = now;
	}

	const bool keys = Keyboard[sc_Enter] || Keyboard[sc_Space] || Keyboard[sc_Escape];
	pressed |= keys && !held[MAXLOCALPLAYERS];
	held[MAXLOCALPLAYERS] = keys;
	return pressed;
}

static void FillRect(int x, int y, int w, int h, int palcolor)
{
	screen->Clear(x, y, x+w, y+h, palcolor, GPalette.BaseColors[palcolor]);
}

static int Percent(int count, int total)
{
	return total ? count*100/total : 100;
}

// The end of a deathmatch: players by frags (Plunder: score), and who won.
static void DrawScoreboard(bool canContinue)
{
	SplitScreen::View view = { 0, 0, (int)screenWidth, (int)screenHeight, -1 };
	const int s = SplitScreen::ViewScale(view);
	const int rowHeight = BigFont->GetHeight()*s*3/2;
	FString str;

	screen->Lock(false);
	FillRect(0, 0, screenWidth, screenHeight, GPalette.BlackIndex);

	int y = view.h*6/100;
	SplitScreen::DrawString(view, BigFont, CR_GOLD, (view.w - SplitScreen::StringWidth(view, BigFont, s, "MATCH OVER"))/2, y, s, "MATCH OVER");
	y += rowHeight;

	const char *reason = Deathmatch::EndReason() == Deathmatch::END_FragLimit ? "FRAG LIMIT" :
		Deathmatch::EndReason() == Deathmatch::END_ScoreLimit ? "SCORE LIMIT" : "TIME LIMIT";
	SplitScreen::DrawString(view, SmallFont, CR_GRAY, (view.w - SplitScreen::StringWidth(view, SmallFont, s, reason))/2, y, s, reason);
	y += rowHeight;

	// Winner banner, in the winner's colour.
	int winner;
	if(Deathmatch::GetWinner(winner))
	{
		int color;
		if(GameRules::IsTeamGame())
		{
			str.Format("%s TEAM WINS!", PlayerColors[winner].name);
			color = winner;
		}
		else
		{
			str.Format("P%u WINS!", PlayerPanel[winner]+1);
			color = PlayerSetupFor(winner).color;
		}
		SplitScreen::DrawString(view, BigFont, SplitScreen::PlayerTextColor(color), (view.w - SplitScreen::StringWidth(view, BigFont, s, str))/2, y, s, str);
	}
	else
		SplitScreen::DrawString(view, BigFont, CR_WHITE, (view.w - SplitScreen::StringWidth(view, BigFont, s, "DRAW"))/2, y, s, "DRAW");
	y += rowHeight*3/2;

	// Players, most frags (Plunder: score) first; fewest deaths breaks a tie.
	unsigned int order[MAXLOCALPLAYERS];
	const unsigned int numPlayers = MIN<unsigned int>(Net::InitVars.numPlayers, MAXLOCALPLAYERS);
	for(unsigned int i = 0;i < numPlayers;++i)
		order[i] = i;
	for(unsigned int i = 1;i < numPlayers;++i)
	{
		for(unsigned int j = i;j > 0;--j)
		{
			const int a = Deathmatch::PointsOf(order[j]), b = Deathmatch::PointsOf(order[j-1]);
			if(a > b || (a == b && players[order[j]].deaths < players[order[j-1]].deaths))
				std::swap(order[j], order[j-1]);
		}
	}

	// Rows to show.  Team deathmatch: each team (best first) with its
	// players under it; otherwise just the players.
	struct Row { int team; int player; }; // player -1: a team's heading
	Row rows[NUM_TEAMCOLORS + MAXLOCALPLAYERS];
	unsigned int numRows = 0;
	if(GameRules::IsTeamGame())
	{
		int teams[NUM_TEAMCOLORS];
		unsigned int numTeams = 0;
		for(int t = 0;t < NUM_TEAMCOLORS;++t)
		{
			bool playing = false;
			for(unsigned int i = 0;i < numPlayers;++i)
				playing |= players[i].team == t;
			if(playing)
				teams[numTeams++] = t;
		}
		for(unsigned int i = 1;i < numTeams;++i)
		{
			for(unsigned int j = i;j > 0 && Deathmatch::TeamScore(teams[j]) > Deathmatch::TeamScore(teams[j-1]);--j)
				std::swap(teams[j], teams[j-1]);
		}
		for(unsigned int t = 0;t < numTeams;++t)
		{
			Row heading = { teams[t], -1 };
			rows[numRows++] = heading;
			for(unsigned int n = 0;n < numPlayers;++n)
			{
				if(players[order[n]].team == teams[t])
				{
					Row row = { teams[t], (int)order[n] };
					rows[numRows++] = row;
				}
			}
		}
	}
	else
	{
		for(unsigned int n = 0;n < numPlayers;++n)
		{
			Row row = { -1, (int)order[n] };
			rows[numRows++] = row;
		}
	}

	// As big as fits above the hint (up to 3/4 of the title's size): close
	// up the spacing first, and only shrink the text if it still won't fit.
	const int bottom = view.h - SmallFont->GetHeight()*s*3;
	const int rowsHere = numRows + 1; // Plus the column headings
	int ts = MAX(1, s*3/4);
	while(ts > 1 && BigFont->GetHeight()*ts*rowsHere > bottom - y)
		--ts;
	const int tableRow = MIN<int>(BigFont->GetHeight()*ts*3/2, (bottom - y)/rowsHere);

	const int colX[3] = { view.w*24/100, view.w*52/100, view.w*72/100 };
	SplitScreen::DrawString(view, SmallFont, CR_GRAY, colX[1], y, ts, GameRules::IsPlunder() ? "SCORE" : "FRAGS");
	SplitScreen::DrawString(view, SmallFont, CR_GRAY, colX[2], y, ts, "DEATHS");
	y += tableRow;

	const int swatch = BigFont->GetHeight()*ts;
	for(unsigned int r = 0;r < numRows;++r, y += tableRow)
	{
		if(rows[r].player < 0)
		{
			// Team heading, to the left of its players.
			const int team = rows[r].team;
			const int color = SplitScreen::PlayerTextColor(team);
			str.Format("%s TEAM", PlayerColors[team].name);
			SplitScreen::DrawString(view, BigFont, color, view.w*6/100, y, ts, str);
			str.Format("%d", Deathmatch::TeamScore(team));
			SplitScreen::DrawString(view, BigFont, color, colX[1], y, ts, str);
			continue;
		}

		const unsigned int i = rows[r].player;
		FillRect(colX[0] - swatch - ts*3, y, swatch, swatch, SplitScreen::PlayerColorIndex(PlayerSetupFor(i).color));
		str.Format("P%u", PlayerPanel[i]+1);
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[0], y, ts, str);
		str.Format("%d", Deathmatch::PointsOf(i));
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[1], y, ts, str);
		str.Format("%d", players[i].deaths);
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[2], y, ts, str);
	}

	if(canContinue)
	{
		const char *hint = "PRESS FIRE TO CONTINUE";
		SplitScreen::DrawString(view, SmallFont, CR_GRAY, (view.w - SplitScreen::StringWidth(view, SmallFont, s, hint))/2, view.h - SmallFont->GetHeight()*s*2, s, hint);
	}

	screen->Unlock();
	VH_UpdateScreen();
}

static void DrawTally(bool canContinue)
{
	if(GameRules::IsDeathmatch())
	{
		DrawScoreboard(canContinue);
		return;
	}

	SplitScreen::View view = { 0, 0, (int)screenWidth, (int)screenHeight, -1 };
	const int s = SplitScreen::ViewScale(view);
	const int rowHeight = BigFont->GetHeight()*s*3/2;
	FString str;

	screen->Lock(false);
	FillRect(0, 0, screenWidth, screenHeight, GPalette.BlackIndex);

	// Title and time.
	if(levelInfo->FloorNumber.IsNotEmpty())
		str.Format("FLOOR %s COMPLETED", levelInfo->FloorNumber.GetChars());
	else
		str = "LEVEL COMPLETED";
	int y = view.h*6/100;
	SplitScreen::DrawString(view, BigFont, CR_GOLD, (view.w - SplitScreen::StringWidth(view, BigFont, s, str))/2, y, s, str);
	y += rowHeight;

	const unsigned int seconds = gamestate.TimeCount/TICRATE;
	if(levelInfo->Par)
		str.Format("TIME %u:%02u   PAR %u:%02u", seconds/60, seconds%60, levelInfo->Par/60, levelInfo->Par%60);
	else
		str.Format("TIME %u:%02u", seconds/60, seconds%60);
	SplitScreen::DrawString(view, SmallFont, CR_GRAY, (view.w - SplitScreen::StringWidth(view, SmallFont, s, str))/2, y, s, str);
	y += rowHeight*3/2;

	// Table: player, kills (frags in deathmatch), items, secrets, exit.
	// Drawn a little smaller than the title so four players and the team
	// totals fit above the hint.
	const int ts = MAX(1, s*3/4);
	const int tableRow = BigFont->GetHeight()*ts*3/2;
	const bool deathmatch = GameRules::IsDeathmatch();
	const int colX[5] = { view.w*8/100, view.w*28/100, view.w*48/100, view.w*68/100, view.w*86/100 };
	const char *headers[4] = { deathmatch ? "FRAGS" : "KILLS", "ITEMS", "SECRETS", "" };
	for(unsigned int c = 0;c < 3;++c)
		SplitScreen::DrawString(view, SmallFont, CR_GRAY, colX[c+1], y, ts, headers[c]);
	y += tableRow;

	const int swatch = BigFont->GetHeight()*ts;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers && i < MAXLOCALPLAYERS;++i, y += tableRow)
	{
		const player_t &p = players[i];
		FillRect(colX[0] - swatch - ts*3, y, swatch, swatch, SplitScreen::PlayerColorIndex(PlayerSetupFor(i).color));
		str.Format("P%u", PlayerPanel[i]+1);
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[0], y, ts, str);

		if(deathmatch)
			str.Format("%d", p.frags);
		else
			str.Format("%d/%d", p.killcount, gamestate.killtotal);
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[1], y, ts, str);
		str.Format("%d/%d", p.treasurecount, gamestate.treasuretotal);
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[2], y, ts, str);
		str.Format("%d/%d", p.secretcount, gamestate.secrettotal);
		SplitScreen::DrawString(view, BigFont, CR_WHITE, colX[3], y, ts, str);

		if((int)i == exitPlayer)
			SplitScreen::DrawString(view, BigFont, CR_GOLD, colX[4], y, ts, "EXIT");
	}

	// Team totals.
	if(!deathmatch)
	{
		y += tableRow/2;
		SplitScreen::DrawString(view, BigFont, CR_GOLD, colX[0], y, ts, "TEAM");
		str.Format("%d%%", Percent(gamestate.killcount, gamestate.killtotal));
		SplitScreen::DrawString(view, BigFont, CR_GOLD, colX[1], y, ts, str);
		str.Format("%d%%", Percent(gamestate.treasurecount, gamestate.treasuretotal));
		SplitScreen::DrawString(view, BigFont, CR_GOLD, colX[2], y, ts, str);
		str.Format("%d%%", Percent(gamestate.secretcount, gamestate.secrettotal));
		SplitScreen::DrawString(view, BigFont, CR_GOLD, colX[3], y, ts, str);
	}

	if(canContinue)
	{
		const char *hint = "PRESS FIRE TO CONTINUE";
		SplitScreen::DrawString(view, SmallFont, CR_GRAY, (view.w - SplitScreen::StringWidth(view, SmallFont, s, hint))/2, view.h - SmallFont->GetHeight()*s*2, s, hint);
	}

	screen->Unlock();
	VH_UpdateScreen();
}

void LevelCompleted()
{
	if(Net::IsNetGame() || Net::InitVars.numPlayers <= 1)
	{
		::LevelCompleted();
		return;
	}

	// Keep the end-of-episode stats (Victory) as the classic tally would,
	// from the team's combined counts.
	if(levelInfo->LevelBonus == -1 || levelInfo->ForceTally)
	{
		LevelRatios.killratio += Percent(gamestate.killcount, gamestate.killtotal);
		LevelRatios.secretsratio += Percent(gamestate.secretcount, gamestate.secrettotal);
		LevelRatios.treasureratio += Percent(gamestate.treasurecount, gamestate.treasuretotal);
		LevelRatios.time += gamestate.TimeCount/TICRATE;
		LevelRatios.par += levelInfo->Par;
		++LevelRatios.numLevels;
	}

	StartCPMusic(gameinfo.IntermissionMusic);
	IN_ClearKeysDown();

	// Shown for at least two seconds so a held button doesn't skip it, and
	// moves on by itself after twenty in case nobody's watching.
	static const uint32_t MIN_MS = 2000, MAX_MS = 20000;
	TicCmd_t cmds[MAXLOCALPLAYERS];
	bool held[MAXLOCALPLAYERS+1];
	memset(cmds, 0, sizeof(cmds));
	for(unsigned int i = 0;i <= MAXLOCALPLAYERS;++i)
		held[i] = true; // Nothing counts until it's been let go

	const uint32_t start = SDL_GetTicks();
	bool faded = true;
	while(true)
	{
		IN_ProcessEvents();
		const uint32_t elapsed = SDL_GetTicks() - start;
		const bool pressed = AnyonePressed(cmds, held);
		if((pressed && elapsed >= MIN_MS) || elapsed >= MAX_MS)
			break;

		DrawTally(elapsed >= MIN_MS);
		if(faded)
		{
			VW_FadeIn();
			faded = false;
		}
		SDL_Delay(10);
	}
	IN_ClearKeysDown();
}

}
