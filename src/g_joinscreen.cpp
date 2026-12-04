/*
** g_joinscreen.cpp
**
** [WolfArcade] The join screen shown before a local multiplayer game.
**
** Each control panel gets a pane laid out like the split screen the game
** will use.  Press fire to join; up/down picks a row, left/right changes it,
** fire steps down and use steps back (or leaves).  The last row, LOCK IN,
** marks the player ready.  The game starts once everyone who joined is
** ready, or when the countdown (JoinTimeout) runs out.  Panels that never
** joined aren't waited for and don't play.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include "wl_def.h"
#include "g_arcade.h"
#include "g_joinscreen.h"
#include "g_playersetup.h"
#include "g_rules.h"
#include "c_cvars.h"
#include "colormatcher.h"
#include "id_sd.h"
#include "id_in.h"
#include "id_vh.h"
#include "id_vl.h"
#include "r_splitscreen.h"
#include "r_sprites.h"
#include "templates.h"
#include "v_font.h"
#include "v_palette.h"
#include "v_video.h"
#include "wl_menu.h"
#include "wl_net.h"
#include "wl_play.h"

namespace JoinScreen
{

enum EPanelState
{
	PANEL_Waiting,
	PANEL_Setup,
	PANEL_Locked
};

enum ERow
{
	ROW_Color,
	ROW_Skin,
	ROW_Crosshair,
	ROW_Controls,
	ROW_LockIn,
	NUM_ROWS
};

enum EInput
{
	IN_Fire,
	IN_Use,
	IN_Up,
	IN_Down,
	IN_Left,
	IN_Right,
	NUM_INPUTS
};

struct Panel
{
	EPanelState state;
	int row;
	TicCmd_t cmd;
	bool held[NUM_INPUTS];
};

static const int STICK_THRESHOLD = 25; // Of PollJoystickMove's +/-50ish
static const int HAT_THRESHOLD = 64; // Of IN_GetJoyDeviceDelta's +/-127

// Reads a panel's controls and reports what was pressed since last time.
static void ReadInputs(unsigned int panelNum, Panel &panel, bool (&pressed)[NUM_INPUTS])
{
	PollPanelInput(panelNum, panel.cmd);
	const TicCmd_t &c = panel.cmd;

	int hatX = 0, hatY = 0;
	if(joystickenabled && playerSetup[panelNum].gamepad >= 0)
		IN_GetJoyDeviceDelta(playerSetup[panelNum].gamepad, &hatX, &hatY);

	const int x = c.controlx + c.controlstrafe;
	bool now[NUM_INPUTS];
	now[IN_Fire] = c.buttonstate[bt_attack] != 0;
	now[IN_Use] = c.buttonstate[bt_use] != 0;
	now[IN_Up] = c.buttonstate[bt_moveforward] || c.controly < -STICK_THRESHOLD || hatY < -HAT_THRESHOLD;
	now[IN_Down] = c.buttonstate[bt_movebackward] || c.controly > STICK_THRESHOLD || hatY > HAT_THRESHOLD;
	now[IN_Left] = c.buttonstate[bt_turnleft] || c.buttonstate[bt_strafeleft] || x < -STICK_THRESHOLD || hatX < -HAT_THRESHOLD;
	now[IN_Right] = c.buttonstate[bt_turnright] || c.buttonstate[bt_straferight] || x > STICK_THRESHOLD || hatX > HAT_THRESHOLD;

	for(unsigned int i = 0;i < NUM_INPUTS;++i)
	{
		pressed[i] = now[i] && !panel.held[i];
		panel.held[i] = now[i];
	}
}

static int NumColorChoices()
{
	return GameRules::IsTeamGame() ? (int)NUM_TEAMCOLORS : (int)NUM_PLAYERCOLORS;
}

static void ChangeRow(PlayerSetup &setup, int row, int dir)
{
	switch(row)
	{
		case ROW_Color:
		{
			const int n = NumColorChoices();
			setup.color = (setup.color + dir + n) % n;
			break;
		}
		case ROW_Skin:
			// Skip skins this game has no sprites for.
			for(int i = 0;i < NUM_PLAYERSKINS;++i)
			{
				setup.skin = (setup.skin + dir + NUM_PLAYERSKINS) % NUM_PLAYERSKINS;
				if(R_SkinAvailable(setup.skin))
					break;
			}
			break;
		case ROW_Crosshair:
			setup.crosshair = (setup.crosshair + dir + NUM_CROSSHAIRS) % NUM_CROSSHAIRS;
			break;
		case ROW_Controls:
			setup.controlStyle = setup.controlStyle == CTRL_Tank ? CTRL_WASD : CTRL_Tank;
			break;
	}
}

static void HandleInput(Panel &panel, PlayerSetup &setup, const bool (&pressed)[NUM_INPUTS])
{
	switch(panel.state)
	{
		case PANEL_Waiting:
			if(pressed[IN_Fire])
			{
				panel.state = PANEL_Setup;
				panel.row = ROW_Color;
				SD_PlaySound("menu/activate");
			}
			break;

		case PANEL_Setup:
			if(pressed[IN_Up] && panel.row > 0)
			{
				--panel.row;
				SD_PlaySound("menu/move1");
			}
			if(pressed[IN_Down] && panel.row < NUM_ROWS-1)
			{
				++panel.row;
				SD_PlaySound("menu/move1");
			}
			if(pressed[IN_Left] || pressed[IN_Right])
			{
				ChangeRow(setup, panel.row, pressed[IN_Left] ? -1 : 1);
				SD_PlaySound("menu/move1");
			}
			if(pressed[IN_Fire])
			{
				if(panel.row == ROW_LockIn)
					panel.state = PANEL_Locked;
				else
					++panel.row;
				SD_PlaySound("menu/activate");
			}
			else if(pressed[IN_Use])
			{
				if(panel.row > 0)
					--panel.row;
				else
					panel.state = PANEL_Waiting; // Leave
				SD_PlaySound("menu/escape");
			}
			break;

		case PANEL_Locked:
			if(pressed[IN_Use])
			{
				panel.state = PANEL_Setup;
				panel.row = ROW_LockIn;
				SD_PlaySound("menu/escape");
			}
			break;
	}
}

// In team deathmatch the colour is the team.  Anyone not on a team colour
// joins whichever team has the fewest panels.
static void FixTeamColors(unsigned int numPanels)
{
	if(!GameRules::IsTeamGame())
		return;

	int teamSize[NUM_TEAMCOLORS] = { 0 };
	for(unsigned int i = 0;i < numPanels;++i)
	{
		if(playerSetup[i].color < NUM_TEAMCOLORS)
			++teamSize[playerSetup[i].color];
	}
	for(unsigned int i = 0;i < numPanels;++i)
	{
		if(playerSetup[i].color < NUM_TEAMCOLORS)
			continue;
		int smallest = 0;
		for(int t = 1;t < NUM_TEAMCOLORS;++t)
		{
			if(teamSize[t] < teamSize[smallest])
				smallest = t;
		}
		playerSetup[i].color = smallest;
		++teamSize[smallest];
	}
}

//------------------------------------------------------------------------------
// Drawing

static void FillRect(int x, int y, int w, int h, int palcolor)
{
	screen->Clear(x, y, x+w, y+h, palcolor, GPalette.BaseColors[palcolor]);
}

static void DrawCentered(const SplitScreen::View &view, FFont *font, int color, int y, int s, const char *str)
{
	SplitScreen::DrawString(view, font, color, view.x + (view.w - SplitScreen::StringWidth(view, font, s, str))/2, y, s, str);
}

static void DrawCountdown(const SplitScreen::View &view, int s, int secondsLeft)
{
	if(secondsLeft < 0)
		return;
	FString str;
	str.Format("STARTING IN %d", secondsLeft);
	DrawCentered(view, SmallFont, secondsLeft <= 5 ? CR_RED : CR_GRAY, view.y + view.h - SmallFont->GetHeight()*s*2, s, str);
}

static void DrawPanel(const SplitScreen::View &view, unsigned int panelNum, const Panel &panel, int secondsLeft, int background)
{
	const PlayerSetup &setup = playerSetup[panelNum];
	const int s = SplitScreen::ViewScale(view);
	const int bigHeight = BigFont->GetHeight()*s;
	FString str;

	FillRect(view.x, view.y, view.w, view.h, background);

	str.Format("PLAYER %u", panelNum+1);
	DrawCentered(view, BigFont, CR_GOLD, view.y + view.h*8/100, s, str);

	if(panel.state == PANEL_Waiting)
	{
		DrawCentered(view, BigFont, CR_WHITE, view.y + view.h/2 - bigHeight, s, "PRESS FIRE");
		DrawCentered(view, BigFont, CR_WHITE, view.y + view.h/2 + bigHeight/4, s, "TO JOIN");
		DrawCountdown(view, s, secondsLeft);
		return;
	}

	const bool locked = panel.state == PANEL_Locked;
	const int labelX = view.x + view.w*10/100;
	const int valueX = view.x + view.w*50/100;
	const int rowStep = bigHeight*3/2;
	int y = view.y + view.h*26/100;

	for(int row = 0;row < NUM_ROWS;++row, y += rowStep)
	{
		const bool selected = !locked && panel.row == row;
		const int labelColor = locked ? CR_GRAY : selected ? CR_GOLD : CR_GRAY;
		if(selected)
			SplitScreen::DrawString(view, BigFont, CR_GOLD, labelX - SplitScreen::StringWidth(view, BigFont, s, "> "), y, s, ">");

		if(row == ROW_LockIn)
		{
			if(locked)
				DrawCentered(view, BigFont, CR_GREEN, y, s, "READY!");
			else
				SplitScreen::DrawString(view, BigFont, labelColor, labelX, y, s, "LOCK IN");
			continue;
		}

		const char *label = row == ROW_Color ? (GameRules::IsTeamGame() ? "TEAM" : "COLOR") :
			row == ROW_Skin ? "SKIN" :
			row == ROW_Crosshair ? "CROSSHAIR" : "CONTROLS";
		SplitScreen::DrawString(view, BigFont, labelColor, labelX, y, s, label);

		const char *value = row == ROW_Color ? PlayerColors[setup.color].name :
			row == ROW_Skin ? PlayerSkinNames[R_SkinAvailable(setup.skin) ? setup.skin : PSKIN_Guard] :
			row == ROW_Crosshair ? CrosshairNames[setup.crosshair] :
			setup.controlStyle == CTRL_WASD ? "WASD" : "TANK";
		str.Format(selected ? "< %s >" : "%s", value);
		const int valueWidth = SplitScreen::DrawString(view, BigFont, locked ? CR_GRAY : CR_WHITE, valueX, y, s, str);

		// A sample of the colour / crosshair after the value.
		const int sampleX = valueX + valueWidth + bigHeight/2;
		if(row == ROW_Color)
			FillRect(sampleX, y, bigHeight, bigHeight, SplitScreen::PlayerColorIndex(setup.color));
		else if(row == ROW_Crosshair && sampleX + bigHeight < view.x + view.w)
			SplitScreen::DrawCrosshair(setup.crosshair, sampleX + bigHeight/2, y + bigHeight/2, s, SplitScreen::PlayerColorIndex(setup.color));
	}

	const char *hint = locked ? "USE: UNLOCK" : "FIRE: NEXT   USE: BACK";
	DrawCentered(view, SmallFont, CR_GRAY, y + rowStep/2, s, hint);
	DrawCountdown(view, s, secondsLeft);
}

// The spare grid pane when three panels are set up.
static void DrawInfoPane(const SplitScreen::View &view, int secondsLeft, int background)
{
	const int s = SplitScreen::ViewScale(view);
	FillRect(view.x, view.y, view.w, view.h, background);

	FString mode = GameRules::TypeName();
	mode.ToUpper();
	DrawCentered(view, BigFont, CR_GOLD, view.y + view.h/4, s, mode);
	if(secondsLeft >= 0)
	{
		FString str;
		str.Format("%d", secondsLeft);
		DrawCentered(view, BigFont, secondsLeft <= 5 ? CR_RED : CR_WHITE, view.y + view.h/2, s*2, str);
	}
	DrawCentered(view, SmallFont, CR_GRAY, view.y + view.h*3/4, s, "ESC: CANCEL");
}

static void Draw(const Panel *panels, unsigned int numPanels, int secondsLeft)
{
	SplitScreen::View views[MAXLOCALPLAYERS];
	const unsigned int numViews = SplitScreen::GetViewsFor(numPanels, views);
	const int background = ColorMatcher.Pick(28, 28, 28);
	const int lockedBackground = ColorMatcher.Pick(16, 48, 16);

	screen->Lock(false);
	FillRect(0, 0, screenWidth, screenHeight, GPalette.BlackIndex);
	for(unsigned int i = 0;i < numViews;++i)
	{
		const SplitScreen::View &view = views[i];
		if(view.player < 0)
			DrawInfoPane(view, secondsLeft, background);
		else
		{
			const Panel &panel = panels[view.player];
			DrawPanel(view, view.player, panel, secondsLeft, panel.state == PANEL_Locked ? lockedBackground : background);
		}
	}
	screen->Unlock();
	VH_UpdateScreen();
}

//------------------------------------------------------------------------------

bool Run()
{
	const unsigned int numPanels = NumControlPanels();
	Panel panels[MAXLOCALPLAYERS];
	memset(panels, 0, sizeof(panels));

	FixTeamColors(numPanels);

	// Whatever is held as the screen opens (say, the button that picked
	// the map) shouldn't count as a press.
	IN_ProcessEvents();
	for(unsigned int i = 0;i < numPanels;++i)
	{
		bool pressed[NUM_INPUTS];
		panels[i].state = PANEL_Waiting;
		ReadInputs(i, panels[i], pressed);
	}

	MenuFadeOut();
	IN_ClearKeysDown();

	const uint32_t start = SDL_GetTicks();
	bool faded = true;
	bool startGame = false;
	while(true)
	{
		IN_ProcessEvents();
		if(Keyboard[sc_Escape] || Arcade::IdleExpired())
			break;

		unsigned int joined = 0, ready = 0;
		for(unsigned int i = 0;i < numPanels;++i)
		{
			bool pressed[NUM_INPUTS];
			ReadInputs(i, panels[i], pressed);
			HandleInput(panels[i], playerSetup[i], pressed);
			if(panels[i].state != PANEL_Waiting)
				++joined;
			if(panels[i].state == PANEL_Locked)
				++ready;
		}

		const int secondsLeft = JoinTimeout > 0 ? JoinTimeout - (int)((SDL_GetTicks() - start)/1000) : -1;
		if(joined > 0 && ready == joined)
		{
			startGame = true;
			break;
		}
		if(JoinTimeout > 0 && secondsLeft <= 0)
		{
			startGame = joined > 0;
			break;
		}

		Draw(panels, numPanels, secondsLeft);
		if(faded)
		{
			MenuFadeIn();
			faded = false;
		}
		SDL_Delay(10);
	}

	IN_ClearKeysDown();

	if(!startGame)
	{
		if(!faded)
			MenuFadeOut();
		return false;
	}

	// Pack the players who joined into the first slots, in panel order.
	unsigned int numPlayers = 0;
	for(unsigned int i = 0;i < numPanels;++i)
	{
		if(panels[i].state != PANEL_Waiting)
			PlayerPanel[numPlayers++] = i;
	}
	for(unsigned int i = numPlayers, panel = 0;i < MAXLOCALPLAYERS;++i)
	{
		// Fill the rest with unused panels so the mapping stays one to one.
		while(panel < MAXLOCALPLAYERS)
		{
			bool used = false;
			for(unsigned int j = 0;j < numPlayers;++j)
				used |= PlayerPanel[j] == panel;
			if(!used)
				break;
			++panel;
		}
		PlayerPanel[i] = panel++;
	}
	Net::InitVars.numPlayers = numPlayers;

	// Leave the screen up; the menu closes (and fades) on the way into the game.
	if(faded)
		MenuFadeIn();
	return true;
}

}
