/*
** r_splitscreen.cpp
**
** [WolfArcade] Split-screen views for local multiplayer.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include <climits>

#include "wl_def.h"
#include "r_splitscreen.h"
#include "actor.h"
#include "config.h"
#include "id_vl.h"
#include "templates.h"
#include "textures/textures.h"
#include "v_font.h"
#include "v_palette.h"
#include "v_video.h"
#include "wl_agent.h"
#include "wl_game.h"
#include "wl_net.h"
#include "wl_play.h"
#include "a_inventory.h"
#include "a_keys.h"
#include "g_shared/a_playerpawn.h"
#include "g_playersetup.h"
#include "g_coop.h"
#include "g_deathmatch.h"
#include "colormatcher.h"
#include "wl_main.h"
#include "thingdef/thingdef.h"

unsigned int ViewPlayer = 0;

namespace SplitScreen
{

int TwoPlayerLayout = SPLIT2_TopBottom;
int FourPlayerLayout = SPLIT4_Grid;
int ScreenOrder = ORDER_Columns;

static void DrawTopCenter(const View &view, int s, const player_t *player);
static void ExpireMessages();

bool IsActive()
{
	return !Net::IsNetGame() && Net::InitVars.numPlayers > 1;
}

//------------------------------------------------------------------------------
// Layout

// Thickness of the lines between views.
static int DividerWidth()
{
	return MAX<int>(1, screenHeight/240);
}

// Turns the cell [x0,x1) x [y0,y1) into a view, leaving a divider on edges
// shared with another cell.  The renderer wants even sizes.
static void SetCell(View &view, int x0, int y0, int x1, int y1, int player)
{
	const int gap = DividerWidth();
	view.x = x0;
	view.y = y0;
	view.w = ((x1 - x0) - (x1 < (int)screenWidth ? gap : 0)) & ~1;
	view.h = ((y1 - y0) - (y1 < (int)screenHeight ? gap : 0)) & ~1;
	view.player = player;
}

unsigned int GetViews(View (&views)[MAXLOCALPLAYERS])
{
	return GetViewsFor(Net::InitVars.numPlayers, views);
}

unsigned int GetViewsFor(unsigned int requested, View (&views)[MAXLOCALPLAYERS])
{
	const int W = screenWidth;
	const int H = screenHeight;
	const unsigned int numPlayers = clamp<unsigned int>(requested, 1, MAXLOCALPLAYERS);

	if(numPlayers <= 1)
	{
		SetCell(views[0], 0, 0, W, H, 0);
		return 1;
	}

	if(numPlayers == 2)
	{
		if(TwoPlayerLayout == SPLIT2_SideBySide)
		{
			SetCell(views[0], 0, 0, W/2, H, 0);
			SetCell(views[1], W/2, 0, W, H, 1);
		}
		else
		{
			SetCell(views[0], 0, 0, W, H/2, 0);
			SetCell(views[1], 0, H/2, W, H, 1);
		}
		return 2;
	}

	if(FourPlayerLayout == SPLIT4_Columns)
	{
		for(unsigned int i = 0;i < numPlayers;++i)
			SetCell(views[i], W*i/numPlayers, 0, W*(i+1)/numPlayers, H, i);
		return numPlayers;
	}

	// 2x2 grid.  With three players the last pane is the stats pane.
	for(unsigned int slot = 0;slot < 4;++slot)
	{
		const unsigned int col = ScreenOrder == ORDER_Rows ? slot%2 : slot/2;
		const unsigned int row = ScreenOrder == ORDER_Rows ? slot/2 : slot%2;
		SetCell(views[slot], W*col/2, H*row/2, W*(col+1)/2, H*(row+1)/2, slot < numPlayers ? (int)slot : -1);
	}
	return 4;
}

//------------------------------------------------------------------------------
// Drawing helpers

// HUD scale for a view: one 320x200 "pixel" per this many screen pixels.
// Rounded to the nearest so the views either side of a divider (a few
// pixels apart in size) get the same scale.
int ViewScale(const View &view)
{
	return MAX<int>(1, MIN<int>((view.w + 160)/320, (view.h + 100)/200));
}

// The widest digit in a font, so numbers can be drawn with every digit in
// a cell of the same width and a ticking clock doesn't shuffle sideways.
static int DigitCellWidth(FFont *font)
{
	int cell = 0;
	for(char d = '0';d <= '9';++d)
	{
		int width = font->GetSpaceWidth();
		font->GetChar((unsigned char)d, &width);
		cell = MAX(cell, width);
	}
	return cell;
}

// Draws (or just measures) a string at an integer scale, clipped to the view.
// With monoDigits, digits are centred in cells of the widest digit's width.
static int DrawHudString(const View &view, FFont *font, EColorRange color, int x, int y, int scale, const char *str, bool draw=true, bool monoDigits=false)
{
	const FRemapTable *range = font->GetColorTranslation(color);
	const int digitCell = monoDigits ? DigitCellWidth(font) : 0;
	int cx = x;
	for(const char *c = str;*c;++c)
	{
		int width = font->GetSpaceWidth();
		FTexture *pic = font->GetChar((unsigned char)*c, &width);
		int offset = 0;
		if(monoDigits && *c >= '0' && *c <= '9')
		{
			offset = (digitCell - width)/2;
			width = digitCell;
		}
		if(pic && draw)
		{
			screen->DrawTexture(pic, cx + offset*scale, y,
				DTA_Translation, range,
				DTA_DestWidth, pic->GetScaledWidth()*scale,
				DTA_DestHeight, pic->GetScaledHeight()*scale,
				DTA_ClipLeft, view.x, DTA_ClipRight, view.x+view.w,
				DTA_ClipTop, view.y, DTA_ClipBottom, view.y+view.h,
				TAG_DONE);
		}
		cx += width*scale;
	}
	return cx - x;
}

static int HudStringWidth(const View &view, FFont *font, int scale, const char *str)
{
	return DrawHudString(view, font, CR_UNTRANSLATED, 0, 0, scale, str, false);
}

int DrawString(const View &view, FFont *font, int color, int x, int y, int scale, const char *str)
{
	return DrawHudString(view, font, (EColorRange)color, x, y, scale, str);
}

int StringWidth(const View &view, FFont *font, int scale, const char *str)
{
	return HudStringWidth(view, font, scale, str);
}

int DrawMonoString(const View &view, FFont *font, int color, int x, int y, int scale, const char *str)
{
	return DrawHudString(view, font, (EColorRange)color, x, y, scale, str, true, true);
}

int MonoStringWidth(const View &view, FFont *font, int scale, const char *str)
{
	return DrawHudString(view, font, CR_UNTRANSLATED, 0, 0, scale, str, false, true);
}

int PlayerColorIndex(int color)
{
	const PlayerColorInfo &pc = PlayerColors[clamp<int>(color, 0, NUM_PLAYERCOLORS-1)];
	return ColorMatcher.Pick(pc.r, pc.g, pc.b);
}

static void FillRect(int x, int y, int w, int h, int palcolor)
{
	screen->Clear(x, y, x+w, y+h, palcolor, GPalette.BaseColors[palcolor]);
}

void DrawCrosshair(int style, int cx, int cy, int s, int palcolor)
{
	switch(style)
	{
		default:
		case CROSSHAIR_Off:
			break;
		case CROSSHAIR_Cross:
			FillRect(cx - 5*s, cy - s/2, 4*s, s, palcolor);
			FillRect(cx + s, cy - s/2, 4*s, s, palcolor);
			FillRect(cx - s/2, cy - 5*s, s, 4*s, palcolor);
			FillRect(cx - s/2, cy + s, s, 4*s, palcolor);
			break;
		case CROSSHAIR_Dot:
			FillRect(cx - 3*s/2, cy - 3*s/2, 3*s, 3*s, palcolor);
			break;
		case CROSSHAIR_Circle:
		{
			static const int ring[16][2] = {
				{4,0},{4,1},{3,3},{1,4},{0,4},{-1,4},{-3,3},{-4,1},
				{-4,0},{-4,-1},{-3,-3},{-1,-4},{0,-4},{1,-4},{3,-3},{4,-1}
			};
			for(unsigned int i = 0;i < 16;++i)
				FillRect(cx + ring[i][0]*s - s/2, cy + ring[i][1]*s - s/2, s, s, palcolor);
			break;
		}
		case CROSSHAIR_Angle:
			for(int i = 0;i < 4;++i)
			{
				FillRect(cx - i*s - s/2, cy + i*s, s, s, palcolor);
				FillRect(cx + i*s - s/2, cy + i*s, s, s, palcolor);
			}
			break;
	}
}

static void DrawHudPic(const View &view, FTexture *pic, int x, int y, int scale)
{
	if(!pic)
		return;
	screen->DrawTexture(pic, x, y,
		DTA_DestWidth, pic->GetScaledWidth()*scale,
		DTA_DestHeight, pic->GetScaledHeight()*scale,
		DTA_TopOffset, 0, DTA_LeftOffset, 0,
		DTA_ClipLeft, view.x, DTA_ClipRight, view.x+view.w,
		DTA_ClipTop, view.y, DTA_ClipBottom, view.y+view.h,
		TAG_DONE);
}

//------------------------------------------------------------------------------
// Per-view overlays

static void DrawTint(const View &view, const player_t &player)
{
	if(Coop::IsSpectating(player))
		return;

	if(player.state == player_t::PST_DEAD || !player.mo || player.mo->health <= 0)
	{
		const int c = player.mo ? player.mo->damagecolor : 0xFF0000;
		screen->Dim(PalEntry(RPART(c), GPART(c), BPART(c)), 0.45f, view.x, view.y, view.w, view.h);
		return;
	}

	PalEntry color;
	int amount;
	if(GetPlayerFlash(player, color, amount))
		screen->Dim(color, amount/256.f, view.x, view.y, view.w, view.h);
}

// Which of the four standard keys (gold, silver, and the two extended ones)
// a player holds, as bits 0-3.
static unsigned int PresentKeys(const player_t &player)
{
	unsigned int keys = 0;
	if(!player.mo)
		return 0;
	for(AInventory *item = player.mo->inventory;item != NULL;item = item->inventory)
	{
		if(item->IsKindOf(NATIVE_CLASS(Key)))
		{
			const unsigned int slot = static_cast<AKey *>(item)->KeyNumber;
			if(slot >= 1 && slot <= 4)
				keys |= 1<<(slot-1);
		}
	}
	return keys;
}

static void DrawHud(const View &view, const player_t &player, unsigned int playerNum)
{
	const int s = ViewScale(view);
	const int margin = 3*s;
	const int bigHeight = BigFont->GetHeight()*s;
	const int bottom = view.y + view.h - margin;
	FString str;

	// Panel number with the player's colour, top right.
	str.Format("P%u", PlayerPanel[playerNum]+1);
	const int labelWidth = HudStringWidth(view, SmallFont, s, str);
	const int labelX = view.x + view.w - margin - labelWidth;
	DrawHudString(view, SmallFont, CR_GRAY, labelX, view.y + margin, s, str);
	const int swatch = SmallFont->GetHeight()*s;
	FillRect(labelX - swatch - s*2, view.y + margin, swatch, swatch, PlayerColorIndex(PlayerSetupFor(playerNum).color));

	DrawTopCenter(view, s, &player);

	// Top left: frags in deathmatch (score in Plunder), the shared lives in
	// Campaign Survival.
	if(GameRules::IsDeathmatch())
	{
		const char *what = GameRules::IsPlunder() ? "SCORE" : "FRAGS";
		if(Deathmatch::Limit() > 0)
			str.Format("%s %d/%d", what, Deathmatch::PointsOf(playerNum), Deathmatch::Limit());
		else
			str.Format("%s %d", what, Deathmatch::PointsOf(playerNum));
		DrawHudString(view, SmallFont, CR_GOLD, view.x + margin, view.y + margin, s, str);

		// The team's total under your own, in the team colour.
		if(GameRules::IsTeamGame() && player.team >= 0 && player.team < NUM_TEAMCOLORS)
		{
			str.Format("TEAM %d", Deathmatch::TeamScore(player.team));
			DrawHudString(view, SmallFont, (EColorRange)PlayerTextColor(player.team), view.x + margin, view.y + margin + SmallFont->GetHeight()*s*3/2, s, str);
		}
	}
	else if(Coop::IsSurvival())
	{
		str.Format("LIVES %d", Coop::SharedLives());
		DrawHudString(view, SmallFont, Coop::SharedLives() > 0 ? CR_GOLD : CR_RED, view.x + margin, view.y + margin, s, str);
	}

	if(!player.mo)
		return;

	if(Coop::IsSpectating(player))
	{
		DrawHudString(view, SmallFont, CR_RED, view.x + (view.w - HudStringWidth(view, SmallFont, s, "OUT OF LIVES"))/2, view.y + view.h/2, s, "OUT OF LIVES");
		AActor *camera = const_cast<player_t &>(player).camera; // TObjPtr isn't const-readable
		if(camera->player)
		{
			str.Format("WATCHING P%u", PlayerPanel[camera->player->GetPlayerNum()]+1);
			DrawHudString(view, SmallFont, CR_GRAY, view.x + (view.w - HudStringWidth(view, SmallFont, s, str))/2, view.y + view.h/2 + SmallFont->GetHeight()*s*3/2, s, str);
		}
		return;
	}

	if(player.state == player_t::PST_DEAD || player.mo->health <= 0)
	{
		const char *msg = Coop::IsSurvival() && Coop::SharedLives() <= 0 ? "OUT OF LIVES" :
			player.RespawnEligible <= gamestate.TimeCount ? "PRESS USE TO RESPAWN" : "YOU DIED";
		DrawHudString(view, SmallFont, CR_WHITE, view.x + (view.w - HudStringWidth(view, SmallFont, s, msg))/2, view.y + view.h/2, s, msg);
		return;
	}

	// Crosshair.
	const PlayerSetup &setup = PlayerSetupFor(playerNum);
	if(setup.crosshair != CROSSHAIR_Off)
		DrawCrosshair(setup.crosshair, view.x + view.w/2, view.y + view.h/2, s, PlayerColorIndex(setup.color));

	// Health, bottom left.
	const int health = player.mo->health;
	str.Format("%d%%", health);
	int x = view.x + margin;
	x += DrawHudString(view, BigFont, health <= 25 ? CR_RED : CR_WHITE, x, bottom - bigHeight, s, str) + margin;

	// Keys, after the health.
	static FTexture *goldKey = TexMan("STKEYS1");
	static FTexture *silverKey = TexMan("STKEYS2");
	const unsigned int keys = PresentKeys(player);
	if((keys & 1) && goldKey)
	{
		DrawHudPic(view, goldKey, x, bottom - goldKey->GetScaledHeight()*s, s);
		x += goldKey->GetScaledWidth()*s + s;
	}
	if((keys & 2) && silverKey)
		DrawHudPic(view, silverKey, x, bottom - silverKey->GetScaledHeight()*s, s);

	// Ammo and weapon, bottom right.
	AWeapon *weapon = player.ReadyWeapon;
	if(weapon)
	{
		int right = view.x + view.w - margin;
		if(!weapon->icon.isNull())
		{
			FTexture *icon = TexMan(weapon->icon);
			if(icon)
			{
				right -= icon->GetScaledWidth()*s;
				DrawHudPic(view, icon, right, bottom - icon->GetScaledHeight()*s, s);
				right -= margin;
			}
		}
		if(weapon->ammo[AWeapon::PrimaryFire])
		{
			str.Format("%d", weapon->ammo[AWeapon::PrimaryFire]->amount);
			DrawHudString(view, BigFont, CR_GOLD, right - HudStringWidth(view, BigFont, s, str), bottom - bigHeight, s, str);
		}
	}
}

static void DrawStatsPane(const View &view)
{
	const int s = ViewScale(view);
	const int lineHeight = SmallFont->GetHeight()*s*3/2;
	FString str;

	int y = view.y + view.h/8;
	const char *title = "STATS";
	DrawHudString(view, BigFont, CR_GOLD, view.x + (view.w - HudStringWidth(view, BigFont, s, title))/2, y, s, title);
	y += BigFont->GetHeight()*s*2;

	// Columns: player, kills, items, secrets (deathmatch: frags or Plunder
	// score, deaths).
	const bool deathmatch = GameRules::IsDeathmatch();
	const int colX[4] = { view.x + view.w*6/100, view.x + view.w*28/100, view.x + view.w*52/100, view.x + view.w*76/100 };
	const char *headers[4] = { "", deathmatch ? (GameRules::IsPlunder() ? "SCORE" : "FRAGS") : "KILLS", deathmatch ? "DEATHS" : "ITEMS", deathmatch ? "" : "SECRETS" };
	for(unsigned int c = 1;c < 4;++c)
		DrawHudString(view, SmallFont, CR_GRAY, colX[c], y, s, headers[c]);
	y += lineHeight;

	for(unsigned int i = 0;i < Net::InitVars.numPlayers && i < MAXLOCALPLAYERS;++i)
	{
		const player_t &p = players[i];
		str.Format("P%u", PlayerPanel[i]+1);
		DrawHudString(view, SmallFont, CR_WHITE, colX[0], y, s, str);
		if(deathmatch)
		{
			str.Format("%d", Deathmatch::PointsOf(i));
			DrawHudString(view, SmallFont, CR_WHITE, colX[1], y, s, str);
			str.Format("%d", p.deaths);
			DrawHudString(view, SmallFont, CR_WHITE, colX[2], y, s, str);
			y += lineHeight;
			continue;
		}
		str.Format("%d/%d", p.killcount, gamestate.killtotal);
		DrawHudString(view, SmallFont, CR_WHITE, colX[1], y, s, str);
		str.Format("%d/%d", p.treasurecount, gamestate.treasuretotal);
		DrawHudString(view, SmallFont, CR_WHITE, colX[2], y, s, str);
		str.Format("%d/%d", p.secretcount, gamestate.secrettotal);
		DrawHudString(view, SmallFont, CR_WHITE, colX[3], y, s, str);
		y += lineHeight;
	}

	// Level time.
	const unsigned int seconds = gamestate.TimeCount/TICRATE;
	str.Format("TIME %u:%02u", seconds/60, seconds%60);
	DrawHudString(view, SmallFont, CR_GRAY, view.x + (view.w - HudStringWidth(view, SmallFont, s, str))/2, view.y + view.h - view.h/8, s, str);
}

void DrawOverlays(const View *views, unsigned int numViews)
{
	ExpireMessages();
	screen->Lock(false);
	for(unsigned int i = 0;i < numViews;++i)
	{
		const View &view = views[i];
		if(view.player < 0)
		{
			DrawStatsPane(view);
			continue;
		}

		const player_t &player = players[view.player];
		DrawTint(view, player);
		DrawHud(view, player, view.player);
	}
	screen->Unlock();
}

//------------------------------------------------------------------------------
// Messages

static const unsigned int MAX_MESSAGES = 4;
static const int MESSAGE_TICS = 3*TICRATE;
static FString messageText[MAX_MESSAGES];
static int32_t messageExpire[MAX_MESSAGES];
static unsigned int numMessages = 0;

void AddMessage(const FString &text)
{
	if(numMessages == MAX_MESSAGES)
	{
		for(unsigned int i = 1;i < MAX_MESSAGES;++i)
		{
			messageText[i-1] = messageText[i];
			messageExpire[i-1] = messageExpire[i];
		}
		--numMessages;
	}
	messageText[numMessages] = text;
	messageExpire[numMessages] = gamestate.TimeCount + MESSAGE_TICS;
	++numMessages;
}

static void ExpireMessages()
{
	unsigned int kept = 0;
	for(unsigned int i = 0;i < numMessages;++i)
	{
		// Also drop anything from before the clock was reset (a new level).
		const int32_t left = messageExpire[i] - gamestate.TimeCount;
		if(left <= 0 || left > MESSAGE_TICS)
			continue;
		messageText[kept] = messageText[i];
		messageExpire[kept] = messageExpire[i];
		++kept;
	}
	numMessages = kept;
}

int PlayerTextColor(int color)
{
	static const int colors[NUM_PLAYERCOLORS] = { CR_RED, CR_BLUE, CR_GREEN, CR_YELLOW, CR_PURPLE, CR_CYAN, CR_WHITE, CR_GRAY };
	return colors[clamp<int>(color, 0, NUM_PLAYERCOLORS-1)];
}

// Top middle of a view: the deathmatch clock, then any messages.
static void DrawTopCenter(const View &view, int s, const player_t *player)
{
	int y = view.y + 3*s;
	FString str;

	if(GameRules::IsDeathmatch())
	{
		const int left = Deathmatch::SecondsLeft();
		if(left >= 0)
		{
			str.Format("%d:%02d", left/60, left%60);
			DrawHudString(view, SmallFont, left <= 30 ? CR_RED : CR_WHITE, view.x + (view.w - HudStringWidth(view, SmallFont, s, str))/2, y, s, str);
			y += SmallFont->GetHeight()*s*3/2;
		}
	}

	// Team deathmatch: the leading team's players see "BLUE TEAM WINNING"
	// in their colour.  Nobody sees it during a tie.
	int leader;
	if(GameRules::IsTeamGame() && player && Deathmatch::GetWinner(leader) && player->team == leader)
	{
		str.Format("%s TEAM WINNING", PlayerColors[leader].name);
		DrawHudString(view, SmallFont, (EColorRange)PlayerTextColor(leader), view.x + (view.w - HudStringWidth(view, SmallFont, s, str))/2, y, s, str);
		y += SmallFont->GetHeight()*s*3/2;
	}

	for(unsigned int i = 0;i < numMessages;++i, y += SmallFont->GetHeight()*s*3/2)
		DrawHudString(view, SmallFont, CR_GOLD, view.x + (view.w - HudStringWidth(view, SmallFont, s, messageText[i]))/2, y, s, messageText[i]);
}

void DrawSingleViewCrosshair()
{
	if(NumControlPanels() <= 1 || IsActive())
		return;

	const player_t &player = players[ConsolePlayer];
	if(!player.mo || player.mo->health <= 0)
		return;

	const PlayerSetup &setup = PlayerSetupFor(ConsolePlayer);
	if(setup.crosshair == CROSSHAIR_Off)
		return;

	View view = { viewscreenx, viewscreeny, viewwidth, viewheight, (int)ConsolePlayer };
	screen->Lock(false);
	DrawCrosshair(setup.crosshair, view.x + view.w/2, view.y + view.h/2, ViewScale(view), PlayerColorIndex(setup.color));
	screen->Unlock();
}

//------------------------------------------------------------------------------

AActor *NearestListener(fixed x, fixed y)
{
	AActor *best = NULL;
	int64_t bestDist = 0;
	for(unsigned int i = 0;i < Net::InitVars.numPlayers && i < MAXLOCALPLAYERS;++i)
	{
		AActor *cam = players[i].camera ? (AActor*)players[i].camera : (AActor*)players[i].mo;
		if(!cam)
			continue;
		const int64_t dx = cam->x - x, dy = cam->y - y;
		const int64_t dist = dx*dx + dy*dy;
		if(!best || dist < bestDist)
		{
			bestDist = dist;
			best = cam;
		}
	}
	return best;
}

void ReadConfig()
{
	config.CreateSetting("SplitTwoPlayer", SPLIT2_TopBottom);
	config.CreateSetting("SplitFourPlayer", SPLIT4_Grid);
	config.CreateSetting("SplitScreenOrder", ORDER_Columns);
	TwoPlayerLayout = clamp<int>(config.GetSetting("SplitTwoPlayer")->GetInteger(), 0, NUM_SPLIT2-1);
	FourPlayerLayout = clamp<int>(config.GetSetting("SplitFourPlayer")->GetInteger(), 0, NUM_SPLIT4-1);
	ScreenOrder = clamp<int>(config.GetSetting("SplitScreenOrder")->GetInteger(), 0, NUM_ORDERS-1);
}

void WriteConfig()
{
	config.GetSetting("SplitTwoPlayer")->SetValue(TwoPlayerLayout);
	config.GetSetting("SplitFourPlayer")->SetValue(FourPlayerLayout);
	config.GetSetting("SplitScreenOrder")->SetValue(ScreenOrder);
}

}
