/*
** g_playersetup.cpp
**
** [WolfArcade] Per-player settings for local multiplayer.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include "g_playersetup.h"
#include "config.h"
#include "id_in.h"
#include "templates.h"

PlayerSetup playerSetup[MAXLOCALPLAYERS];

const PlayerColorInfo PlayerColors[NUM_PLAYERCOLORS] =
{
	{ "RED",    220,  40,  40 },
	{ "BLUE",    70, 100, 255 },
	{ "GREEN",   50, 200,  50 },
	{ "YELLOW", 255, 220,  40 },
	{ "PURPLE", 170,  70, 230 },
	{ "CYAN",    40, 210, 220 },
	{ "WHITE",  235, 235, 235 },
	{ "GRAY",   130, 130, 130 }
};

const char *const PlayerSkinNames[NUM_PLAYERSKINS] =
{
	"GUARD", "SS", "OFFICER", "MUTANT"
};

const char *const CrosshairNames[NUM_CROSSHAIRS] =
{
	"OFF", "CROSS", "DOT", "CIRCLE", "ANGLE"
};

unsigned int PlayerPanel[MAXLOCALPLAYERS] = { 0, 1, 2, 3 };
int JoinTimeout = 30;

void PlayerSetup_ResetPanels()
{
	for(unsigned int i = 0;i < MAXLOCALPLAYERS;++i)
		PlayerPanel[i] = i;
}

static unsigned int ControlPanels = 1;
static unsigned int ControlPanelsOverride = 0;

unsigned int NumControlPanels()
{
	return ControlPanelsOverride ? ControlPanelsOverride : ControlPanels;
}

void PlayerSetup_SetControlPanels(unsigned int panels)
{
	ControlPanels = clamp<unsigned int>(panels, 1, MAXLOCALPLAYERS);
	ControlPanelsOverride = 0;
}

void PlayerSetup_OverrideControlPanels(unsigned int panels)
{
	ControlPanelsOverride = clamp<unsigned int>(panels, 1, MAXLOCALPLAYERS);
}

static FString SettingName(unsigned int player, const char *name)
{
	FString out;
	out.Format("P%u_%s", player+1, name);
	return out;
}

// Speeds are saved as a percentage; snap to the nearest choice at or below.
static int SpeedIndex(int percent)
{
	int index = 0;
	for(int i = 0;i < NUM_SPEEDS;++i)
	{
		if(SpeedChoices[i] <= percent)
			index = i;
	}
	return index;
}

void PlayerSetup_ReadConfig()
{
	config.CreateSetting("ControlPanels", 1);
	ControlPanels = clamp<int>(config.GetSetting("ControlPanels")->GetInteger(), 1, MAXLOCALPLAYERS);
	config.CreateSetting("JoinTimeout", 30);
	JoinTimeout = clamp<int>(config.GetSetting("JoinTimeout")->GetInteger(), 0, 300);

	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		PlayerSetup &setup = playerSetup[p];

		// By default player N uses the Nth gamepad found.
		config.CreateSetting(SettingName(p, "ControlStyle"), CTRL_Tank);
		config.CreateSetting(SettingName(p, "Gamepad"), (int)p);
		config.CreateSetting(SettingName(p, "GamepadGUID"), FString());
		// Red, blue, green and yellow by default: the four teams.
		config.CreateSetting(SettingName(p, "Color"), (int)p);
		config.CreateSetting(SettingName(p, "Skin"), PSKIN_Guard);
		config.CreateSetting(SettingName(p, "Crosshair"), CROSSHAIR_Cross);
		config.CreateSetting(SettingName(p, "TurnStyle"), TURN_Doom);
		config.CreateSetting(SettingName(p, "TurnSpeed"), SpeedChoices[DEFAULT_SPEED_INDEX]);
		config.CreateSetting(SettingName(p, "StrafeStyle"), STRAFE_Doom);
		config.CreateSetting(SettingName(p, "StrafeSpeed"), SpeedChoices[DEFAULT_SPEED_INDEX]);

		int style = config.GetSetting(SettingName(p, "ControlStyle"))->GetInteger();
		setup.controlStyle = (style >= 0 && style < NUM_CONTROLSTYLES) ? (EControlStyle)style : CTRL_Tank;
		setup.gamepadIndex = config.GetSetting(SettingName(p, "Gamepad"))->GetInteger();
		setup.gamepadGUID = config.GetSetting(SettingName(p, "GamepadGUID"))->GetString();
		setup.gamepad = -1;
		setup.color = clamp<int>(config.GetSetting(SettingName(p, "Color"))->GetInteger(), 0, NUM_PLAYERCOLORS-1);
		setup.skin = clamp<int>(config.GetSetting(SettingName(p, "Skin"))->GetInteger(), 0, NUM_PLAYERSKINS-1);
		setup.crosshair = clamp<int>(config.GetSetting(SettingName(p, "Crosshair"))->GetInteger(), 0, NUM_CROSSHAIRS-1);
		setup.turnStyle = (ETurnStyle)clamp<int>(config.GetSetting(SettingName(p, "TurnStyle"))->GetInteger(), 0, NUM_TURNSTYLES-1);
		setup.turnSpeed = SpeedIndex(config.GetSetting(SettingName(p, "TurnSpeed"))->GetInteger());
		setup.strafeStyle = (EStrafeStyle)clamp<int>(config.GetSetting(SettingName(p, "StrafeStyle"))->GetInteger(), 0, NUM_STRAFESTYLES-1);
		setup.strafeSpeed = SpeedIndex(config.GetSetting(SettingName(p, "StrafeSpeed"))->GetInteger());
	}
}

void PlayerSetup_WriteConfig()
{
	config.GetSetting("ControlPanels")->SetValue((int)ControlPanels);
	config.GetSetting("JoinTimeout")->SetValue(JoinTimeout);

	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		const PlayerSetup &setup = playerSetup[p];
		config.GetSetting(SettingName(p, "ControlStyle"))->SetValue((int)setup.controlStyle);
		config.GetSetting(SettingName(p, "Gamepad"))->SetValue(setup.gamepadIndex);
		config.GetSetting(SettingName(p, "GamepadGUID"))->SetValue(setup.gamepadGUID);
		config.GetSetting(SettingName(p, "Color"))->SetValue(setup.color);
		config.GetSetting(SettingName(p, "Skin"))->SetValue(setup.skin);
		config.GetSetting(SettingName(p, "Crosshair"))->SetValue(setup.crosshair);
		config.GetSetting(SettingName(p, "TurnStyle"))->SetValue((int)setup.turnStyle);
		config.GetSetting(SettingName(p, "StrafeStyle"))->SetValue((int)setup.strafeStyle);
		config.GetSetting(SettingName(p, "StrafeSpeed"))->SetValue(SpeedChoices[setup.strafeSpeed]);
		config.GetSetting(SettingName(p, "TurnSpeed"))->SetValue(SpeedChoices[setup.turnSpeed]);
	}
}

void PlayerSetup_ResolveGamepads()
{
	const int numDevices = IN_NumJoyDevices();
	bool taken[MAX_JOYDEVICES] = { false };

	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
		playerSetup[p].gamepad = -1;

	// First find gamepads by GUID.  Identical models share a GUID, so when
	// the saved position also matches, prefer it.
	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		PlayerSetup &setup = playerSetup[p];
		if(setup.gamepadGUID.IsEmpty())
			continue;

		const int saved = setup.gamepadIndex;
		if(saved >= 0 && saved < numDevices && !taken[saved] && IN_JoyDeviceGUID(saved).Compare(setup.gamepadGUID) == 0)
			setup.gamepad = saved;
		else
		{
			for(int d = 0;d < numDevices;++d)
			{
				if(!taken[d] && IN_JoyDeviceGUID(d).Compare(setup.gamepadGUID) == 0)
				{
					setup.gamepad = d;
					break;
				}
			}
		}

		if(setup.gamepad != -1)
			taken[setup.gamepad] = true;
	}

	// Then fall back to the saved position for anyone still without one.
	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		PlayerSetup &setup = playerSetup[p];
		const int saved = setup.gamepadIndex;
		if(setup.gamepad == -1 && saved >= 0 && saved < numDevices && !taken[saved])
		{
			setup.gamepad = saved;
			taken[saved] = true;
		}
	}

	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		if(playerSetup[p].gamepad != -1)
			Printf("Player %u: gamepad %d (%s)\n", p+1, playerSetup[p].gamepad+1, IN_JoyDeviceName(playerSetup[p].gamepad));
	}
}

void PlayerSetup_SetGamepad(unsigned int player, int device)
{
	if(player >= MAXLOCALPLAYERS)
		return;

	PlayerSetup &setup = playerSetup[player];
	if(device < 0 || device >= IN_NumJoyDevices())
	{
		setup.gamepad = setup.gamepadIndex = -1;
		setup.gamepadGUID = "";
		return;
	}

	setup.gamepad = setup.gamepadIndex = device;
	setup.gamepadGUID = IN_JoyDeviceGUID(device);
}
