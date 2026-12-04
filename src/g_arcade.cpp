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
#include "colormatcher.h"
#include "templates.h"
#include "v_palette.h"
#include "g_autowolf.h"
#include "g_playersetup.h"
#include "id_sd.h"
#include "id_us.h"
#include "id_vl.h"
#include "r_splitscreen.h"
#include "v_font.h"
#include "v_video.h"
#include "wl_net.h"
#include "wl_play.h"
#include "g_demo.h"

namespace Arcade
{

bool DevMode = false;
int DevModeKey = SDLx_SCANCODE(KP_MINUS);

int IdleTimeout = 60;
int IdleWarning = 15;
static bool InAttract = true;

static bool menuRefresh = false;

void ReadConfig()
{
	config.CreateSetting("DevModeKey", DevModeKey);
	config.CreateSetting("IdleTimeout", IdleTimeout);
	config.CreateSetting("IdleWarning", IdleWarning);
	DevModeKey = config.GetSetting("DevModeKey")->GetInteger();
	IdleTimeout = clamp<int>(config.GetSetting("IdleTimeout")->GetInteger(), 0, 3600);
	IdleWarning = clamp<int>(config.GetSetting("IdleWarning")->GetInteger(), 0, 3600);
}

void WriteConfig()
{
	config.GetSetting("DevModeKey")->SetValue(DevModeKey);
	config.GetSetting("IdleTimeout")->SetValue(IdleTimeout);
	config.GetSetting("IdleWarning")->SetValue(IdleWarning);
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

//------------------------------------------------------------------------------
// Idle timeout

static uint32_t lastActivity = 0;
// Panels polled outside a game, and the players' tic commands in one, are
// boiled down differently, so each is compared with its own last value.
static uint32_t lastPanelSignature = 0;
static uint32_t lastGameSignature = 0;
static bool timedOut = false;
static int warningSeconds = -1;

// Whether the idle timeout applies right now.
static bool IdleArmed()
{
	return IdleTimeout > 0 && !DevMode && !InAttract && !Net::IsNetGame() &&
		!demoplayback && !AutoWolf::Active;
}

void SetAttract(bool on)
{
	InAttract = on;
	NoteActivity();
}

void NoteActivity()
{
	lastActivity = SDL_GetTicks();
	warningSeconds = -1;
}

// What the controls are doing, boiled down to a number.  Activity is the
// number changing, so a button that's stuck down (or a stick resting off
// centre) doesn't keep the cabinet awake forever.
static uint32_t Mix(uint32_t hash, uint32_t value)
{
	return (hash ^ value) * 16777619u;
}

static uint32_t Direction(int value)
{
	static const int THRESHOLD = 25;
	return value < -THRESHOLD ? 1 : value > THRESHOLD ? 2 : 0;
}

static uint32_t CmdSignature(uint32_t hash, const TicCmd_t &c)
{
	for(unsigned int i = 0;i < NUMBUTTONS;++i)
	{
		if(c.buttonstate[i])
			hash = Mix(hash, i + 1);
	}
	hash = Mix(hash, Direction(c.controlx) | (Direction(c.controly) << 2) | (Direction(c.controlstrafe) << 4));
	return hash;
}

static uint32_t PanelSignature()
{
	uint32_t hash = 2166136261u;

	const unsigned int panels = MIN<unsigned int>(NumControlPanels(), MAXLOCALPLAYERS);
	for(unsigned int p = 0;p < panels;++p)
	{
		TicCmd_t c;
		memset(&c, 0, sizeof(c));
		PollPanelInput(p, c);
		hash = CmdSignature(hash, c);
	}

	// Every gamepad, whether or not a panel has it.
	if(joystickenabled)
	{
		for(int dev = 0;dev < IN_NumJoyDevices();++dev)
		{
			int hatX = 0, hatY = 0;
			IN_GetJoyDeviceDelta(dev, &hatX, &hatY);
			hash = Mix(hash, IN_JoyDeviceButtons(dev));
			hash = Mix(hash, Direction(hatX/2) | (Direction(hatY/2) << 2));
		}
	}
	return hash;
}

static void CheckSignature(uint32_t &last, uint32_t signature)
{
	if(signature != last)
	{
		last = signature;
		NoteActivity();
	}
}

static bool Expired()
{
	const uint32_t idle = SDL_GetTicks() - lastActivity;
	if(idle < (uint32_t)IdleTimeout*1000)
		return false;

	if(!timedOut)
		Printf("Idle for %d seconds: back to attract mode\n", IdleTimeout);
	timedOut = true;
	return true;
}

bool IdleExpired()
{
	if(!IdleArmed())
	{
		NoteActivity();
		return false;
	}

	CheckSignature(lastPanelSignature, PanelSignature());
	return Expired();
}

int CheckIdleInGame()
{
	warningSeconds = -1;
	if(!IdleArmed())
	{
		NoteActivity();
		return -1;
	}

	uint32_t hash = 2166136261u;
	const unsigned int players = MIN<unsigned int>(Net::InitVars.numPlayers, MAXLOCALPLAYERS);
	for(unsigned int p = 0;p < players;++p)
		hash = CmdSignature(hash, control[p]);
	CheckSignature(lastGameSignature, hash);

	if(Expired())
		return 0;

	const uint32_t idle = SDL_GetTicks() - lastActivity;
	const int secondsLeft = (int)(((uint32_t)IdleTimeout*1000 - idle + 999)/1000);
	if(secondsLeft <= IdleWarning)
		warningSeconds = secondsLeft;
	return warningSeconds;
}

void DrawIdleWarning()
{
	if(warningSeconds <= 0 || !IdleArmed())
		return;

	const int s = MAX<int>(1, MIN<int>(screenWidth/320, screenHeight/200));
	SplitScreen::View view = { 0, 0, (int)screenWidth, (int)screenHeight, -1 };

	static const char *const title = "RETURNING TO DEMO IN";
	static const char *const hint = "PRESS ANY BUTTON TO KEEP PLAYING";
	FString count;
	count.Format("%d", warningSeconds);

	FFont *titleFont = BigFont;
	if(SplitScreen::StringWidth(view, titleFont, s, title) > view.w - 16*s)
		titleFont = SmallFont;
	const int titleW = SplitScreen::StringWidth(view, titleFont, s, title);
	const int hintW = SplitScreen::StringWidth(view, SmallFont, s, hint);
	const int countW = SplitScreen::MonoStringWidth(view, BigFont, s*2, count);

	const int gap = 4*s;
	const int boxW = MIN<int>(view.w, MAX<int>(titleW, hintW) + 16*s);
	const int boxH = titleFont->GetHeight()*s + gap + BigFont->GetHeight()*s*2 + gap + SmallFont->GetHeight()*s + 12*s;
	const int boxX = (view.w - boxW)/2;
	const int boxY = (view.h - boxH)/2;

	const int border = ColorMatcher.Pick(252, 200, 0);
	const int background = ColorMatcher.Pick(20, 20, 40);

	screen->Lock(false);
	screen->Clear(boxX - s, boxY - s, boxX + boxW + s, boxY + boxH + s, border, GPalette.BaseColors[border]);
	screen->Clear(boxX, boxY, boxX + boxW, boxY + boxH, background, GPalette.BaseColors[background]);

	int y = boxY + 6*s;
	SplitScreen::DrawString(view, titleFont, CR_GOLD, (view.w - titleW)/2, y, s, title);
	y += titleFont->GetHeight()*s + gap;
	SplitScreen::DrawMonoString(view, BigFont, warningSeconds <= 5 ? CR_RED : CR_WHITE, (view.w - countW)/2, y, s*2, count);
	y += BigFont->GetHeight()*s*2 + gap;
	SplitScreen::DrawString(view, SmallFont, CR_GRAY, (view.w - hintW)/2, y, s, hint);
	screen->Unlock();
}

bool ConsumeTimedOut()
{
	const bool was = timedOut;
	timedOut = false;
	return was;
}

bool TimedOut()
{
	return timedOut;
}

void ResetSession()
{
	Demo::ResetInitials();
	PlayerSetup_ResetSession();
	timedOut = false;
	NoteActivity();
}

}
