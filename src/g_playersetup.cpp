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

PlayerSetup playerSetup[MAXLOCALPLAYERS];

static FString SettingName(unsigned int player, const char *name)
{
	FString out;
	out.Format("P%u_%s", player+1, name);
	return out;
}

void PlayerSetup_ReadConfig()
{
	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		PlayerSetup &setup = playerSetup[p];

		// By default player N uses the Nth gamepad found.
		config.CreateSetting(SettingName(p, "ControlStyle"), CTRL_Tank);
		config.CreateSetting(SettingName(p, "Gamepad"), (int)p);
		config.CreateSetting(SettingName(p, "GamepadGUID"), FString());

		int style = config.GetSetting(SettingName(p, "ControlStyle"))->GetInteger();
		setup.controlStyle = (style >= 0 && style < NUM_CONTROLSTYLES) ? (EControlStyle)style : CTRL_Tank;
		setup.gamepadIndex = config.GetSetting(SettingName(p, "Gamepad"))->GetInteger();
		setup.gamepadGUID = config.GetSetting(SettingName(p, "GamepadGUID"))->GetString();
		setup.gamepad = -1;
	}
}

void PlayerSetup_WriteConfig()
{
	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		const PlayerSetup &setup = playerSetup[p];
		config.GetSetting(SettingName(p, "ControlStyle"))->SetValue((int)setup.controlStyle);
		config.GetSetting(SettingName(p, "Gamepad"))->SetValue(setup.gamepadIndex);
		config.GetSetting(SettingName(p, "GamepadGUID"))->SetValue(setup.gamepadGUID);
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
