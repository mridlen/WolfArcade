/*
** g_arcade.cpp
**
** [WolfArcade] Cabinet lockdown.  See g_arcade.h.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include "wl_def.h"
#include "g_arcade.h"
#include "config.h"
#include "c_cvars.h"
#include "g_autowolf.h"
#include "g_playersetup.h"
#include "id_sd.h"
#include "id_us.h"
#include "id_vl.h"
#include "r_splitscreen.h"
#include "v_font.h"
#include "v_video.h"
#include "wl_play.h"

namespace Arcade
{

bool DevMode = false;
int DevModeKey = SDLx_SCANCODE(KP_MINUS);

static bool menuRefresh = false;

void ReadConfig()
{
	config.CreateSetting("DevModeKey", DevModeKey);
	DevModeKey = config.GetSetting("DevModeKey")->GetInteger();
}

void WriteConfig()
{
	config.GetSetting("DevModeKey")->SetValue(DevModeKey);
}

bool CheckDevModeKey(ScanCode scan)
{
	if(DevModeKey <= 0 || scan != DevModeKey)
		return false;

	// Never in the middle of somebody's game.  Demos and AutoWolf are
	// attract mode, so they count as outside one.
	if(ingame && !demoplayback && !AutoWolf::Active)
		return false;

	DevMode = !DevMode;
	menuRefresh = true;
	Printf(DevMode ? "Devmode on\n" : "Devmode off\n");
	SD_PlaySound(DevMode ? "menu/activate" : "menu/escape");
	return true;
}

bool ConsumeMenuRefresh()
{
	const bool refresh = menuRefresh;
	menuRefresh = false;
	return refresh;
}

void ReadPanels(MenuInput &input)
{
	static const int STICK_THRESHOLD = 25;
	static const int HAT_THRESHOLD = 64;

	memset(&input, 0, sizeof(input));

	const unsigned int panels = MIN<unsigned int>(NumControlPanels(), MAXLOCALPLAYERS);
	for(unsigned int p = 0;p < panels;++p)
	{
		TicCmd_t c;
		memset(&c, 0, sizeof(c));
		PollPanelInput(p, c);

		int hatX = 0, hatY = 0;
		if(joystickenabled && playerSetup[p].gamepad >= 0)
			IN_GetJoyDeviceDelta(playerSetup[p].gamepad, &hatX, &hatY);

		const int x = c.controlx + c.controlstrafe;
		input.fire |= c.buttonstate[bt_attack] != 0;
		input.use |= c.buttonstate[bt_use] != 0;
		input.up |= c.buttonstate[bt_moveforward] || c.controly < -STICK_THRESHOLD || hatY < -HAT_THRESHOLD;
		input.down |= c.buttonstate[bt_movebackward] || c.controly > STICK_THRESHOLD || hatY > HAT_THRESHOLD;
		input.left |= c.buttonstate[bt_turnleft] || c.buttonstate[bt_strafeleft] || x < -STICK_THRESHOLD || hatX < -HAT_THRESHOLD;
		input.right |= c.buttonstate[bt_turnright] || c.buttonstate[bt_straferight] || x > STICK_THRESHOLD || hatX > HAT_THRESHOLD;
	}
}

bool PanelsHaveGamepads()
{
	if(!joystickenabled)
		return false;

	const unsigned int panels = MIN<unsigned int>(NumControlPanels(), MAXLOCALPLAYERS);
	for(unsigned int p = 0;p < panels;++p)
	{
		if(playerSetup[p].gamepad >= 0)
			return true;
	}
	return false;
}

void DrawDevModeTag()
{
	if(!DevMode)
		return;

	const int s = MAX<int>(1, MIN<int>(screenWidth/320, screenHeight/200));
	SplitScreen::View view = { 0, 0, (int)screenWidth, (int)screenHeight, -1 };
	screen->Lock(false);
	SplitScreen::DrawString(view, SmallFont, CR_RED, 4*s,
		view.h - 4*s - SmallFont->GetHeight()*s, s, "DEVMODE");
	screen->Unlock();
}

}
