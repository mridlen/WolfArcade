////////////////////////////////////////////////////////////////////
//
// WL_MENU.C
// by John Romero (C) 1992 Id Software, Inc.
//
////////////////////////////////////////////////////////////////////

#include "m_classes.h"
#include "m_random.h"
#include "wl_def.h"
#include "wl_menu.h"
#include "wl_iwad.h"
#include "id_ca.h"
#include "id_sd.h"
#include "id_in.h"
#include "id_vl.h"
#include "id_vh.h"
#include "id_us.h"
#include "language.h"
#include "w_wad.h"
#include "c_cvars.h"
#include "g_mapinfo.h"
#include "v_video.h"
#include "wl_agent.h"
#include "wl_inter.h"
#include "wl_draw.h"
#include "wl_game.h"
#include "wl_net.h"
#include "wl_play.h"
#include "wl_text.h"
#include "v_palette.h"
#include "colormatcher.h"
#include "v_font.h"
#include "templates.h"
#include "thingdef/thingdef.h"
#include "wl_loadsave.h"
#include "am_map.h"
#include "g_playersetup.h"
#include "r_splitscreen.h"
#include "g_joinscreen.h"
#include "g_deathmatch.h"
#include "g_autowolf.h"
#include "g_demo.h"
#include "g_arcade.h"

#include <climits>

static int	lastgamemusicoffset;
static FName playerClass = NAME_None;
EpisodeInfo	*episode = 0;
int BORDCOLOR, BORD2COLOR, BORD3COLOR, BKGDCOLOR, STRIPE, STRIPEBG,
	MENUWIN_BACKGROUND, MENUWIN_TOPBORDER, MENUWIN_BOTBORDER,
	MENUWINHGLT_BACKGROUND, MENUWINHGLT_TOPBORDER, MENUWINHGLT_BOTBORDER;
static MenuItem	*readThis;
// [WolfArcade] Main menu rows that only devmode shows.
static MenuItem	*optionsItem, *loadItem, *saveItem, *demoItem, *quitItem;
// Change Game, when there's more than one game to change to.
static MenuItem	*changeGameItem;
// View Scores, or End Game in a game.  Held by pointer: a menu's [] counts
// only the visible rows, so indices move as rows are hidden.
static MenuItem	*scoresItem;
// New Game's modes, in gameModeTypes order, for the same reason.
static MenuItem	*gameModeItems[7];
// Android version reads this elsewhere so non-static.
bool menusAreFaded = true;

EMenuStyle MenuStyle = MENUSTYLE_Wolf;

MENU_LISTENER(EnterControlBase);
MENU_LISTENER(JoinNetGame);

Menu mainMenu(MENU_X, MENU_Y, MENU_W, 24);
Menu optionsMenu(80, 80, 190, 28);
Menu soundBase(24, 45, 284, 24);
Menu controlBase(CTL_X, CTL_Y, CTL_W, 56, EnterControlBase);
Menu displayMenu(20, 75, 285, 56);
Menu automapMenu(40, 55, 260, 56);
Menu mouseSensitivity(20, 50, 300, 24);
Menu joySensitivity(20, 30, 300, 24);
Menu playerClasses(NM_X, NM_Y, NM_W, 24);
Menu episodes(NE_X+4, NE_Y-1, NE_W+7, 83);
Menu skills(NM_X, NM_Y, NM_W, 24);
Menu controls(15, 70, 310, 24);
Menu controlPlayers(CTL_X, CTL_Y, CTL_W, 56); // [WolfArcade] Customize Controls -> Player 1-4
Menu gameModes(NM_X, NM_Y, NM_W, 24); // [WolfArcade] New Game -> Campaign / Survival / DM / TDM / Plunder / Team Plunder
Menu deathmatchMaps(40, 30, 250, 24); // [WolfArcade] Deathmatch -> map
Menu gameOptions(20, 80, 285, 56); // [WolfArcade] Options -> Game Options
Menu resolutionMenu(90, 25, 150, 24);
Menu changeGameMenu(8, 70, 304, 24); // [WolfArcade] Main menu -> Change Game

MENU_LISTENER(PlayDemosOrReturnToGame)
{
	Menu::closeMenus();
	if (!ingame)
		StartCPMusic(gameinfo.TitleMusic);
	return true;
}

// [WolfArcade] Change Game: the program restarts into the game picked (see
// Restart in wl_main.cpp).  Picking the game already in play just goes back
// to the attract screen.
MENU_LISTENER(ChangeGameTo)
{
	if((unsigned int)which == IWad::GetCurrentGameIndex())
		return PlayDemosOrReturnToGame(which);

	SD_MusicOff();
	SD_StopSound();
	MenuFadeOut();
	IWad::ChangeGame(which);
	return true; // Not reached
}

// [WolfArcade] View Scores: the score table, then each map's best times.
// Left/right (or up/down) flips the pages, fire or use goes back.
static void DrawScoresPage(unsigned int page, const TArray<FString> &maps)
{
	if(page > 0)
	{
		Demo::DrawRecordsPage(maps[page-1], page, maps.Size());
		return;
	}

	DrawHighScores();
	if(maps.Size() > 0)
	{
		// Say where the best times are.
		static const char *const hint = "<  BEST TIMES  >";
		word w, h;
		VW_MeasurePropString(SmallFont, hint, w, h);
		WindowX = 0;
		WindowW = 320;
		PrintX = 160 - w/2;
		PrintY = 189;
		US_Print(SmallFont, hint, gameinfo.FontColors[GameInfo::MENU_TITLE]);
		VW_UpdateScreen();
	}
}

static void BrowseScores()
{
	const TArray<FString> maps = Demo::MapsWithRecords();
	const unsigned int pages = maps.Size() + 1;
	unsigned int page = 0;

	DrawScoresPage(page, maps);
	MenuFadeIn();
	WaitKeyUp();
	IN_ClearKeysDown();

	ControlInfo ci;
	for(;;)
	{
		ReadAnyControl(&ci);
		if(ci.button0 || ci.button1 || Keyboard[sc_Escape] || Keyboard[sc_Enter] || Keyboard[sc_Space])
			break;
		if(Arcade::IdleExpired())
			break;

		int step = 0;
		if(ci.dir == dir_East || ci.dir == dir_South)
			step = 1;
		else if(ci.dir == dir_West || ci.dir == dir_North)
			step = -1;

		if(step == 0 || pages < 2)
		{
			SDL_Delay(5);
			continue;
		}

		page = (page + pages + step) % pages;
		DrawScoresPage(page, maps);
		SD_PlaySound("menu/move2");
		TicDelay(20);
	}

	SD_PlaySound("menu/escape");
	WaitKeyUp();
	IN_ClearKeysDown();
}

MENU_LISTENER(ViewScoresOrEndGame)
{
	if (ingame)
	{
		if(CP_EndGame(0))
			Menu::closeMenus();
	}
	else
	{
		if (gameinfo.TrackHighScores == true && !Net::IsMultiplayer())
		{
			MenuFadeOut();

			StartCPMusic(gameinfo.ScoresMusic);

			BrowseScores();

			StartCPMusic(gameinfo.MenuMusic);
			MenuFadeOut();
			mainMenu.draw();
			MenuFadeIn ();
		}
	}
	return true;
}
MENU_LISTENER(QuitGame)
{
	FString endString = gameinfo.QuitMessages[M_Random()%gameinfo.QuitMessages.Size()];
	if(endString[0] == '$')
		endString = language[endString.Mid(1)];

	if(Confirm(endString))
	{
		VW_UpdateScreen();
		SD_MusicOff();
		SD_StopSound();
		if(!menusAreFaded)
			MenuFadeOut();
		else
			VW_FadeOut();
		Quit();
	}

	// special case
	if(which != -1)
		mainMenu.draw();
	return false;
}
MENU_LISTENER(SetSoundEffects)
{
	SDMode modes[3] = { sdm_Off, sdm_PC, sdm_AdLib };
	if(SoundMode != modes[which])
	{
		SD_WaitSoundDone();
		SD_SetSoundMode(modes[which]);
	}
	return true;
}
MENU_LISTENER(SetDigitalSound)
{
	if(DigiMode != (which == 0 ? sds_Off : sds_SoundBlaster))
		SD_SetDigiDevice(which == 0 ? sds_Off : sds_SoundBlaster);
	return true;
}
MENU_LISTENER(SetMusic)
{
	if(MusicMode != (SMMode)which)
	{
		SD_SetMusicMode((SMMode)which);
		if(which != smm_Off)
			StartCPMusic(gameinfo.MenuMusic);
	}
	return true;
}
// [WolfArcade] Customize Controls -> Player N.  The controls menu is rebuilt
// for whichever player was picked.
static unsigned int controlsPlayer = 0;

MENU_LISTENER(SetPlayerControlStyle)
{
	// The operator's choice: this session and every one after.
	playerSetup[controlsPlayer].controlStyle = static_cast<EControlStyle>(which);
	playerSetup[controlsPlayer].defaultControlStyle = static_cast<EControlStyle>(which);
	return true;
}

MENU_LISTENER(SetPlayerTurnStyle)
{
	playerSetup[controlsPlayer].turnStyle = static_cast<ETurnStyle>(which);
	return true;
}

MENU_LISTENER(SetPlayerTurnSpeed)
{
	playerSetup[controlsPlayer].turnSpeed = which;
	return true;
}

MENU_LISTENER(SetPlayerStrafeStyle)
{
	playerSetup[controlsPlayer].strafeStyle = static_cast<EStrafeStyle>(which);
	return true;
}

MENU_LISTENER(SetPlayerStrafeSpeed)
{
	playerSetup[controlsPlayer].strafeSpeed = which;
	return true;
}

MENU_LISTENER(SetPlayerGamepad)
{
	PlayerSetup_SetGamepad(controlsPlayer, which-1); // Option 0 is "None"
	return true;
}

MENU_LISTENER(EnterPlayerControls)
{
	controlsPlayer = which; // Position in controlPlayers
	const PlayerSetup &setup = playerSetup[controlsPlayer];

	controls.clear();

	FString title;
	title.Format("Player %u", controlsPlayer+1);
	controls.setControlHeaderTitle(title);

	const char* styleOptions[NUM_CONTROLSTYLES] = { "Controls: Tank", "Controls: WASD" };
	controls.addItem(new MultipleChoiceMenuItem(SetPlayerControlStyle, styleOptions, NUM_CONTROLSTYLES, setup.defaultControlStyle));

	const char* turnStyleOptions[NUM_TURNSTYLES] = { "Turn Start: Doom", "Turn Start: Wolf3D" };
	controls.addItem(new MultipleChoiceMenuItem(SetPlayerTurnStyle, turnStyleOptions, NUM_TURNSTYLES, setup.turnStyle));

	FString turnSpeedNames[NUM_SPEEDS], strafeSpeedNames[NUM_SPEEDS];
	const char* turnSpeedOptions[NUM_SPEEDS];
	const char* strafeSpeedOptions[NUM_SPEEDS];
	for(int i = 0;i < NUM_SPEEDS;++i)
	{
		turnSpeedNames[i].Format("Turn Speed: %d%%", SpeedChoices[i]);
		turnSpeedOptions[i] = turnSpeedNames[i];
		strafeSpeedNames[i].Format("Strafe Speed: %d%%", SpeedChoices[i]);
		strafeSpeedOptions[i] = strafeSpeedNames[i];
	}
	controls.addItem(new MultipleChoiceMenuItem(SetPlayerTurnSpeed, turnSpeedOptions, NUM_SPEEDS, setup.turnSpeed));

	const char* strafeStyleOptions[NUM_STRAFESTYLES] = { "Strafe: Doom", "Strafe: Wolf3D" };
	controls.addItem(new MultipleChoiceMenuItem(SetPlayerStrafeStyle, strafeStyleOptions, NUM_STRAFESTYLES, setup.strafeStyle));
	controls.addItem(new MultipleChoiceMenuItem(SetPlayerStrafeSpeed, strafeSpeedOptions, NUM_SPEEDS, setup.strafeSpeed));

	FString gamepadNames[MAX_JOYDEVICES+1];
	const char* gamepadOptions[MAX_JOYDEVICES+1];
	const int numGamepads = IN_NumJoyDevices();
	gamepadNames[0] = "Gamepad: None";
	for(int i = 0;i < numGamepads;++i)
	{
		FString name = IN_JoyDeviceName(i);
		if(name.Len() > 13)
			name.Truncate(13);
		gamepadNames[i+1].Format("Gamepad %d: %s", i+1, name.GetChars());
	}
	for(int i = 0;i <= numGamepads;++i)
		gamepadOptions[i] = gamepadNames[i];
	controls.addItem(new MultipleChoiceMenuItem(SetPlayerGamepad, gamepadOptions, numGamepads+1, setup.gamepad+1));

	ControlScheme *scheme = playerControlScheme[controlsPlayer];
	for(int i = 0;scheme[i].button != bt_nobutton;i++)
		controls.addItem(new ControlMenuItem(scheme[i], controlsPlayer));

	controls.setCurrentPosition(0);
	return true;
}

MENU_LISTENER(EnterControlBase)
{
	controlBase[2]->setEnabled(mouseenabled);
	controlBase[3]->setEnabled(mouseenabled);
	controlBase[4]->setEnabled(mouseenabled);
	controlBase[5]->setEnabled(IN_JoyPresent());
	controlBase[6]->setEnabled(IN_JoyPresent() && joystickenabled);
	controlBase.draw();

	IN_AdjustMouse();

	return true;
}

MENU_LISTENER(SetPlayerClassAndSwitch)
{
	playerClass = gameinfo.PlayerClasses[which];

	return true;
}
MENU_LISTENER(SetPlayerClassAndJoin)
{
	SetPlayerClassAndSwitch(which);
	return JoinNetGame(which);
}
MENU_LISTENER(SetEpisodeAndSwitchToSkill)
{
	EpisodeInfo &ep = EpisodeInfo::GetEpisode(which);

	if(!GameMap::CheckMapExists(ep.StartMap))
	{
		SD_PlaySound("player/usefail");
		// [WolfArcade] Read This! is the operator's, in devmode.
		if(Arcade::DevMode)
			Message("Please select \"Read This!\"\n"
					"from the Options menu to\n"
					"find out how to order this\n" "episode from Apogee.");
		else
			Message("This episode is not\n" "available.");
		IN_ClearKeysDown();
		IN_Ack(ACK_Local);
		episodes.draw();
		return false;
	}

	if(ingame)
	{
		if(!Confirm(language["CURGAME"]))
		{
			episodes.draw();
			return false;
		}
	}

	episode = &ep;
	return true;
}
// [WolfArcade] Who's playing.  With more than one control panel the join
// screen decides; with one it's the classic single-player game.  Returns
// false if the join screen was cancelled (the screen is faded out then).
static bool ChooseLocalPlayers()
{
	if(Net::IsNetGame())
		return true;

	if(NumControlPanels() > 1)
		return JoinScreen::Run();

	Net::InitVars.numPlayers = 1;
	PlayerSetup_ResetPanels();
	return true;
}

MENU_LISTENER(StartNewGame)
{
	const SkillInfo &si = SkillInfo::GetSkill(which);
	if(si.MustConfirm.IsNotEmpty())
	{
		if(!Confirm(si.MustConfirm))
			return false;
	}

	if(episode == NULL)
		episode = &EpisodeInfo::GetEpisode(0);

	if(!ChooseLocalPlayers())
	{
		skills.draw();
		MenuFadeIn();
		return false;
	}

	Menu::closeMenus();
	NewGame(which, episode->StartMap, true, playerClass);

	//
	// CHANGE "READ THIS!" TO NORMAL COLOR
	//
	readThis->setHighlighted(false);

	return true;
}
/*
=============================================================================

	[WolfArcade] New Game -> Campaign | Campaign Survival | Deathmatch |
	Team Deathmatch | Plunder | Team Plunder.  Campaigns go on to the usual
	episode and skill menus; the deathmatch modes (Plunder included) ask
	only for the map.

=============================================================================
*/

// The menu a campaign continues to: player class, episode or skill.
static Menu *campaignMenu = NULL;
static const EGameType gameModeTypes[] = { GT_Campaign, GT_Survival, GT_Deathmatch, GT_TeamDeathmatch, GT_Plunder, GT_TeamPlunder };
static TArray<FString> deathmatchMapNames;

MENU_LISTENER(SetGameMode)
{
	GameRules::Type = gameModeTypes[which];
	return true;
}

MENU_LISTENER(StartDeathmatchGame)
{
	if(ingame && !Confirm(language["CURGAME"]))
	{
		deathmatchMaps.draw();
		return false;
	}

	// Skill only scales damage here (there are no monsters): use the
	// middle one, the classic default.
	const int skill = MIN<int>(2, SkillInfo::GetNumSkills()-1);

	if(!ChooseLocalPlayers())
	{
		deathmatchMaps.draw();
		MenuFadeIn();
		return false;
	}

	Menu::closeMenus();
	NewGame(skill, deathmatchMapNames[which], false, playerClass);
	readThis->setHighlighted(false);
	return true;
}

MENU_LISTENER(EnterDeathmatchMaps)
{
	SetGameMode(which);

	deathmatchMaps.clear();
	deathmatchMapNames.Clear();
	for(unsigned int i = 0;i < LevelInfo::GetNumLevels();++i)
	{
		const LevelInfo &level = LevelInfo::GetLevel(i);
		if(!GameMap::CheckMapExists(level.MapName))
			continue;

		FString label = level.MapName;
		const FString name = level.GetMapInfoName();
		if(name.IsNotEmpty())
			label.AppendFormat(" - %s", name.GetChars());
		if(label.Len() > 30)
			label.Truncate(30);

		deathmatchMapNames.Push(level.MapName);
		deathmatchMaps.addItem(new MenuItem(label, StartDeathmatchGame));
	}

	if(deathmatchMaps.countItems() == 0)
	{
		SD_PlaySound("player/usefail");
		Message("No maps found.");
		IN_ClearKeysDown();
		IN_Ack(ACK_Local);
		gameModes.draw();
		return false;
	}

	deathmatchMaps.setCurrentPosition(0);
	return true;
}

/*
=============================================================================

	[WolfArcade] New Game -> Single Level: pick a map and a skill, then play
	just that map, single player.  The page shows the map's records for the
	skill and can play their demos.  After the tally (or a death) the game
	comes back here.

=============================================================================
*/

enum
{
	SL_Map,
	SL_Skill,
	SL_Start,
	SL_Watch	// One per record category from here
};

static TArray<FString> singleLevelMapNames;
static unsigned int singleLevelMap = 0;
static unsigned int singleLevelSkill = 2;
static bool returnToSingleLevel = false;

class SingleLevelMenu : public Menu
{
public:
	SingleLevelMenu() : Menu(40, 42, 248, 24) {}

	// The records board under the menu.
	void drawExtras() const
	{
		if(singleLevelMapNames.Size() == 0)
			return;

		const FString &map = singleLevelMapNames[singleLevelMap];
		const int x = getX() - 8;
		const int y = getY() + getHeight() + 6;
		const int w = getWidth();
		const int h = 48;
		DrawWindow(x, y, w, h, BKGDCOLOR);

		FString line;
		line.Format("BEST ON %s - %s", map.GetChars(), Demo::SkillAbbreviation(singleLevelSkill).GetChars());
		PrintX = x + 6;
		PrintY = y + 3;
		US_Print(SmallFont, line, gameinfo.FontColors[GameInfo::MENU_TITLE]);

		for(int cat = 0;cat < Demo::NUM_CATEGORIES;++cat)
		{
			Demo::BoardEntry best[Demo::BOARD_DEPTH];
			const bool have = Demo::GetBoard(map, cat, singleLevelSkill, best) > 0;
			const int ly = y + 14 + cat*10;
			PrintX = x + 6; PrintY = ly;
			US_Print(SmallFont, Demo::CategoryName(cat), gameinfo.FontColors[GameInfo::MENU_SELECTION]);
			PrintX = x + 110; PrintY = ly;
			US_Print(SmallFont, have ? best[0].initials.GetChars() : "---", gameinfo.FontColors[GameInfo::MENU_HIGHLIGHTSELECTION]);
			PrintX = x + 145; PrintY = ly;
			US_Print(SmallFont, have ? best[0].time.GetChars() : "--:--.--", gameinfo.FontColors[GameInfo::MENU_HIGHLIGHTSELECTION]);
		}

		// The skill's face from the "How tough are you?" menu.
		const FString &picture = SkillInfo::GetSkill(singleLevelSkill).SkillPicture;
		if(picture.IsNotEmpty())
		{
			FTexture *face = TexMan(picture);
			if(face)
				VWB_DrawGraphic(face, x + w - face->GetScaledWidth() - 6, y + (h - face->GetScaledHeight())/2, MENU_CENTER);
		}
	}
};
static SingleLevelMenu singleLevelMenu;

// Watch rows only where there's a demo (and no game to throw away).
static void RefreshSingleLevel()
{
	for(int cat = 0;cat < Demo::NUM_CATEGORIES;++cat)
	{
		Demo::Record record;
		const bool have = singleLevelMapNames.Size() > 0 &&
			Demo::FindRecord(singleLevelMapNames[singleLevelMap], cat, singleLevelSkill, record);
		singleLevelMenu[SL_Watch + cat]->setEnabled(have && !ingame);
	}
}

MENU_LISTENER(SetSingleLevelMap)
{
	singleLevelMap = which;
	RefreshSingleLevel();
	singleLevelMenu.draw();
	return true;
}

MENU_LISTENER(SetSingleLevelSkill)
{
	singleLevelSkill = which;
	RefreshSingleLevel();
	singleLevelMenu.draw();
	return true;
}

MENU_LISTENER(StartSingleLevel)
{
	if(singleLevelMapNames.Size() == 0)
		return false;

	const SkillInfo &si = SkillInfo::GetSkill(singleLevelSkill);
	if((si.MustConfirm.IsNotEmpty() && !Confirm(si.MustConfirm)) ||
		(ingame && !Confirm(language["CURGAME"])))
	{
		singleLevelMenu.draw();
		return false;
	}

	// Always single player: no join screen.
	GameRules::Type = GT_Campaign;
	GameRules::SingleLevel = true;
	Net::InitVars.numPlayers = 1;
	PlayerSetup_ResetPanels();

	Menu::closeMenus();
	NewGame(singleLevelSkill, singleLevelMapNames[singleLevelMap], false, playerClass);
	readThis->setHighlighted(false);
	return true;
}

MENU_LISTENER(WatchSingleLevel)
{
	Demo::Record record;
	if(singleLevelMapNames.Size() == 0 ||
		!Demo::FindRecord(singleLevelMapNames[singleLevelMap], which - SL_Watch, singleLevelSkill, record))
		return false;

	MenuFadeOut();
	Demo::PlayFile(record.path);
	StartCPMusic(gameinfo.MenuMusic);
	singleLevelMenu.draw();
	MenuFadeIn();
	return false;
}

MENU_LISTENER(EnterSingleLevel)
{
	GameRules::Type = GT_Campaign;

	singleLevelMenu.clear();
	singleLevelMapNames.Clear();

	TArray<FString> labels;
	for(unsigned int i = 0;i < LevelInfo::GetNumLevels();++i)
	{
		const LevelInfo &level = LevelInfo::GetLevel(i);
		if(!GameMap::CheckMapExists(level.MapName))
			continue;

		FString label = Demo::LevelLabel(i);
		if(label.Len() > 22)
			label.Truncate(22);

		singleLevelMapNames.Push(level.MapName);
		labels.Push(label);
	}

	if(singleLevelMapNames.Size() == 0)
	{
		SD_PlaySound("player/usefail");
		Message("No maps found.");
		IN_ClearKeysDown();
		IN_Ack(ACK_Local);
		gameModes.draw();
		return false;
	}

	if(singleLevelMap >= singleLevelMapNames.Size())
		singleLevelMap = 0;
	if(singleLevelSkill >= SkillInfo::GetNumSkills())
		singleLevelSkill = MIN<unsigned int>(2, SkillInfo::GetNumSkills()-1);

	TArray<const char *> mapOptions;
	for(unsigned int i = 0;i < labels.Size();++i)
		mapOptions.Push(labels[i].GetChars());
	singleLevelMenu.addItem(new MultipleChoiceMenuItem(SetSingleLevelMap, &mapOptions[0], mapOptions.Size(), singleLevelMap));

	TArray<FString> skillNames;
	TArray<const char *> skillOptions;
	for(unsigned int i = 0;i < SkillInfo::GetNumSkills();++i)
	{
		const FString &name = SkillInfo::GetSkill(i).Name;
		skillNames.Push(name[0] == '$' ? FString(language[name.Mid(1)]) : name);
	}
	for(unsigned int i = 0;i < skillNames.Size();++i)
		skillOptions.Push(skillNames[i].GetChars());
	singleLevelMenu.addItem(new MultipleChoiceMenuItem(SetSingleLevelSkill, &skillOptions[0], skillOptions.Size(), singleLevelSkill));

	singleLevelMenu.addItem(new MenuItem("Start", StartSingleLevel));
	singleLevelMenu.addItem(new MenuItem("Watch Speed Run", WatchSingleLevel));
	singleLevelMenu.addItem(new MenuItem("Watch Max Run", WatchSingleLevel));
	singleLevelMenu.addItem(new MenuItem("Watch Archaeologist", WatchSingleLevel));

	RefreshSingleLevel();
	singleLevelMenu.setCurrentPosition(SL_Start);
	return true;
}

void Menu_ReturnToSingleLevel()
{
	returnToSingleLevel = true;
}

MENU_LISTENER(EnterNewGame)
{
	// [WolfArcade] Single Level is single player, so the game modes are
	// always offered; the multiplayer ones only with more than one panel.
	Menu *next = &gameModes;
	for(unsigned int i = 1;i < countof(gameModeTypes);++i)
		gameModeItems[i]->setVisible(NumControlPanels() > 1);
	if(NumControlPanels() <= 1)
		GameRules::Type = GT_Campaign;
	gameModes.validateCurPos();

	MenuFadeOut();
	next->show();
	if(!Menu::areMenusClosed())
	{
		mainMenu.draw();
		MenuFadeIn();
	}
	return true;
}

static const int timeLimitChoices[] = { 0, 3, 5, 10, 15, 20, 30 };
static const int fragLimitChoices[] = { 0, 5, 10, 15, 20, 25, 30, 50 };
static const int scoreLimitChoices[] = { 0, 5000, 10000, 25000, 50000, 100000 };
MENU_LISTENER(SetTimeLimit)
{
	Deathmatch::TimeLimit = timeLimitChoices[which];
	return true;
}
#ifdef USE_GPL
MENU_LISTENER(SetAutoWolfTimeLimit)
{
	AutoWolf::TimeLimit = which;
	return true;
}
#endif
MENU_LISTENER(SetFragLimit)
{
	Deathmatch::FragLimit = fragLimitChoices[which];
	return true;
}
MENU_LISTENER(SetScoreLimit)
{
	Deathmatch::ScoreLimit = scoreLimitChoices[which];
	return true;
}

// The choice whose value is the largest not above the current one.
static int ChoiceIndex(const int *choices, unsigned int count, int value)
{
	int index = 0;
	for(unsigned int i = 0;i < count;++i)
	{
		if(choices[i] <= value)
			index = i;
	}
	return index;
}

MENU_LISTENER(SetControlPanels)
{
	PlayerSetup_SetControlPanels(which+1);
	return true;
}

static const int joinTimeoutChoices[] = { 0, 10, 20, 30, 45, 60, 90, 120 };
// [WolfArcade] Idle timeout back to attract mode, and its warning.
static const int idleTimeoutChoices[] = { 0, 30, 45, 60, 90, 120, 180, 300 };
static const int idleWarningChoices[] = { 0, 5, 10, 15, 20, 30 };
MENU_LISTENER(SetIdleTimeout)
{
	Arcade::IdleTimeout = idleTimeoutChoices[which];
	return true;
}
MENU_LISTENER(SetIdleWarning)
{
	Arcade::IdleWarning = idleWarningChoices[which];
	return true;
}
MENU_LISTENER(SetJoinTimeout)
{
	JoinTimeout = joinTimeoutChoices[which];
	return true;
}

MENU_LISTENER(JoinNetGame)
{
	Menu::closeMenus();
	NewGame(0, "", true);

	//
	// CHANGE "READ THIS!" TO NORMAL COLOR
	//
	readThis->setHighlighted(false);

	return true;
}
MENU_LISTENER(ReadThis)
{
	MenuFadeOut();
	StartCPMusic(gameinfo.FinaleMusic);
	HelpScreens();
	StartCPMusic(gameinfo.MenuMusic);
	mainMenu.draw();
	MenuFadeIn();
	return true;
}
MENU_LISTENER(ToggleFullscreen)
{
	VL_SetFullscreen(vid_fullscreen);
	displayMenu.draw();

	IN_AdjustMouse();

	return true;
}
MENU_LISTENER(ToggleVsync)
{
	screen->SetVSync(vid_vsync);
	return true;
}
// [WolfArcade] Split-screen layouts.
MENU_LISTENER(SetSplitTwoPlayer)
{
	SplitScreen::TwoPlayerLayout = which;
	return true;
}
MENU_LISTENER(SetSplitFourPlayer)
{
	SplitScreen::FourPlayerLayout = which;
	return true;
}
MENU_LISTENER(SetSplitScreenOrder)
{
	SplitScreen::ScreenOrder = which;
	return true;
}

MENU_LISTENER(SetAspectRatio)
{
	vid_aspect = static_cast<Aspect>(which);
	r_ratio = static_cast<Aspect>(CheckRatio(screenWidth, screenHeight));
	NewViewSize(viewsize);
	displayMenu.draw();
	return true;
}

// Dummy screen sizes to pass when windowed
MENU_LISTENER(EnterResolutionSelection);
MENU_LISTENER(SetResolution)
{
	MenuFadeOut();

	{
		int width, height;
		bool lb;
		Video->StartModeIterator(DisplayBits, vid_fullscreen);
		for(int i = 0;i <= which;++i)
			Video->NextMode(&width, &height, &lb);
		screenWidth = width;
		screenHeight = height;

		if(vid_fullscreen)
		{
			fullScreenWidth = screenWidth;
			fullScreenHeight = screenHeight;
		}
		else
		{
			windowedScreenWidth = screenWidth;
			windowedScreenHeight = screenHeight;
		}
	}

	r_ratio = static_cast<Aspect>(CheckRatio(screenWidth, screenHeight));
	VH_Startup(); // Recalculate fizzlefade stuff.
	VL_SetVGAPlaneMode();
	EnterResolutionSelection(which);
	resolutionMenu.draw();
	MenuFadeIn();
	return true;
}
MENU_LISTENER(EnterResolutionSelection)
{
	int selected = 0;
	resolutionMenu.clear();
	FString resolution;

	{
		int width, height;
		bool lb;
		Video->StartModeIterator(DisplayBits, vid_fullscreen);
		while(Video->NextMode(&width, &height, &lb))
		{
			resolution.Format("%dx%d", width, height);
			MenuItem *item = new MenuItem(resolution, SetResolution);
			resolutionMenu.addItem(item);

			if(width == SCREENWIDTH && height == SCREENHEIGHT)
			{
				selected = resolutionMenu.countItems()-1;
				item->setHighlighted(true);
			}
		}
	}

	resolutionMenu.setCurrentPosition(selected);
	return true;
}

MENU_LISTENER(ChangeAutomapFlag)
{
	AM_UpdateFlags();
	return true;
}
MENU_LISTENER(ChangeAMOverlay)
{
	am_overlay = which;
	AM_UpdateFlags();
	return true;
}
MENU_LISTENER(ChangeAMRotate)
{
	am_rotate = which;
	AM_UpdateFlags();
	return true;
}
MENU_LISTENER(AdjustViewSize)
{
	NewViewSize(viewsize);
	return true;
}

/*
=============================================================================

	[WolfArcade] A locked cabinet's main menu is New Game, View Scores (End
	Game in a game) and Back to Game.  Options, Load, Save, Read This!,
	Back to Demo and Quit are the operator's, in devmode.  Backing out of
	the main menu goes back to the attract screen.

=============================================================================
*/

static void UpdateMainMenuForMode()
{
	const bool dev = Arcade::DevMode;
	optionsItem->setVisible(dev);
	loadItem->setVisible(dev);
	saveItem->setVisible(dev);
	readThis->setVisible(dev && gameinfo.DrawReadThis);
	// Back to Game stays: it's how a player gets back from the menu.
	demoItem->setVisible(dev || ingame);
	quitItem->setVisible(dev);
	// Changing game restarts the program, so not from inside a game.
	changeGameItem->setVisible(IWad::GetNumGames() > 1 && !ingame && !Net::IsNetGame());

	// The cursor counts visible rows, so when the rows change it would
	// land on whatever row now has its old number.  Start at the top.
	static int lastRows = -1;
	const int rows = (dev ? 2 : 0) | (ingame ? 1 : 0);
	if(rows != lastRows)
	{
		lastRows = rows;
		mainMenu.setCurrentPosition(0);
	}
}

static void DevModeChanged(Menu *current)
{
	// Only reachable outside a game (Arcade::CheckDevModeKey).  On the main
	// menu just show or hide the operator's rows; anywhere deeper, go back
	// to the attract screen rather than leave a player in an operator page.
	if(current == &mainMenu)
		UpdateMainMenuForMode();
	else
		PlayDemosOrReturnToGame(0);
}

void CreateMenus()
{
	// HACK: Determine menu style by IWAD
	if(IWad::CheckGameFilter("Blake"))
		MenuStyle = MENUSTYLE_Blake;

	// Extract the palette
	BORDCOLOR = ColorMatcher.Pick(RPART(gameinfo.MenuColors[0]), GPART(gameinfo.MenuColors[0]), BPART(gameinfo.MenuColors[0]));
	BORD2COLOR = ColorMatcher.Pick(RPART(gameinfo.MenuColors[1]), GPART(gameinfo.MenuColors[1]), BPART(gameinfo.MenuColors[1]));
	BORD3COLOR = ColorMatcher.Pick(RPART(gameinfo.MenuColors[2]), GPART(gameinfo.MenuColors[2]), BPART(gameinfo.MenuColors[2]));
	BKGDCOLOR = ColorMatcher.Pick(RPART(gameinfo.MenuColors[3]), GPART(gameinfo.MenuColors[3]), BPART(gameinfo.MenuColors[3]));
	STRIPE = ColorMatcher.Pick(RPART(gameinfo.MenuColors[4]), GPART(gameinfo.MenuColors[4]), BPART(gameinfo.MenuColors[4]));
	STRIPEBG = ColorMatcher.Pick(RPART(gameinfo.MenuColors[5]), GPART(gameinfo.MenuColors[5]), BPART(gameinfo.MenuColors[5]));
	MENUWIN_BACKGROUND = ColorMatcher.Pick(RPART(gameinfo.MenuWindowColors[0]), GPART(gameinfo.MenuWindowColors[0]), BPART(gameinfo.MenuWindowColors[0])),
	MENUWIN_TOPBORDER = ColorMatcher.Pick(RPART(gameinfo.MenuWindowColors[1]), GPART(gameinfo.MenuWindowColors[1]), BPART(gameinfo.MenuWindowColors[1])),
	MENUWIN_BOTBORDER = ColorMatcher.Pick(RPART(gameinfo.MenuWindowColors[2]), GPART(gameinfo.MenuWindowColors[2]), BPART(gameinfo.MenuWindowColors[2])),
	MENUWINHGLT_BACKGROUND = ColorMatcher.Pick(RPART(gameinfo.MenuWindowColors[3]), GPART(gameinfo.MenuWindowColors[3]), BPART(gameinfo.MenuWindowColors[3])),
	MENUWINHGLT_TOPBORDER = ColorMatcher.Pick(RPART(gameinfo.MenuWindowColors[4]), GPART(gameinfo.MenuWindowColors[4]), BPART(gameinfo.MenuWindowColors[4])),
	MENUWINHGLT_BOTBORDER = ColorMatcher.Pick(RPART(gameinfo.MenuWindowColors[5]), GPART(gameinfo.MenuWindowColors[5]), BPART(gameinfo.MenuWindowColors[5]));

	// Actually initialize the menus
	GameSave::InitMenus();

	mainMenu.setHeadPicture("M_OPTION");

	const bool useEpisodeMenu = EpisodeInfo::GetNumEpisodes() > 1;
	if(gameinfo.PlayerClasses.Size() > 1)
		campaignMenu = &playerClasses;
	else if(useEpisodeMenu)
		campaignMenu = &episodes;
	else
		campaignMenu = &skills;

	// [WolfArcade] Network clients just join; everyone else gets the game
	// modes when there's more than one control panel (EnterNewGame).
	if(!Net::IsArbiter() && gameinfo.PlayerClasses.Size() <= 1)
		mainMenu.addItem(new MenuItem(language["STR_NG"], JoinNetGame));
	else if(Net::IsNetGame())
		mainMenu.addItem(new MenuSwitcherMenuItem(language["STR_NG"], *campaignMenu));
	else
		mainMenu.addItem(new MenuItem(language["STR_NG"], EnterNewGame));

	gameModes.setHeadText("Game Mode");
	gameModes.addItem(gameModeItems[0] = new MenuSwitcherMenuItem("Campaign", *campaignMenu, SetGameMode));
	gameModes.addItem(gameModeItems[1] = new MenuSwitcherMenuItem("Campaign Survival", *campaignMenu, SetGameMode));
	gameModes.addItem(gameModeItems[2] = new MenuSwitcherMenuItem("Deathmatch", deathmatchMaps, EnterDeathmatchMaps));
	gameModes.addItem(gameModeItems[3] = new MenuSwitcherMenuItem("Team Deathmatch", deathmatchMaps, EnterDeathmatchMaps));
	gameModes.addItem(gameModeItems[4] = new MenuSwitcherMenuItem("Plunder", deathmatchMaps, EnterDeathmatchMaps));
	gameModes.addItem(gameModeItems[5] = new MenuSwitcherMenuItem("Team Plunder", deathmatchMaps, EnterDeathmatchMaps));
	gameModes.addItem(gameModeItems[6] = new MenuSwitcherMenuItem("Single Level", singleLevelMenu, EnterSingleLevel));

	singleLevelMenu.setHeadText("Single Level");

	deathmatchMaps.setHeadText("Which Map?");

	changeGameMenu.setHeadText("Which Game?");
	for(unsigned int i = 0;i < IWad::GetNumGames();++i)
	{
		MenuItem *item = new MenuItem(IWad::GetGameName(i), ChangeGameTo);
		item->setHighlighted(i == IWad::GetCurrentGameIndex());
		changeGameMenu.addItem(item);
	}
	changeGameMenu.setCurrentPosition(IWad::GetCurrentGameIndex());
	mainMenu.addItem(changeGameItem = new MenuSwitcherMenuItem("Change Game", changeGameMenu));

	mainMenu.addItem(optionsItem = new MenuSwitcherMenuItem(language["STR_OPTIONS"], optionsMenu));
	mainMenu.addItem(loadItem = GameSave::GetLoadMenuItem());
	mainMenu.addItem(saveItem = GameSave::GetSaveMenuItem());
	readThis = new MenuItem(language["STR_RT"], ReadThis);
	readThis->setVisible(gameinfo.DrawReadThis);
	readThis->setHighlighted(true);
	mainMenu.addItem(readThis);
	mainMenu.addItem(scoresItem = new MenuItem(language["STR_VS"], ViewScoresOrEndGame));
	mainMenu.addItem(demoItem = new MenuItem(language["STR_BD"], PlayDemosOrReturnToGame));
	mainMenu.addItem(quitItem = new MenuItem(language["STR_QT"], QuitGame));
	Menu::devModeListener = DevModeChanged;

	playerClasses.setHeadText(language["STR_PLAYERCLASS"]);
	for(unsigned int i = 0;i < gameinfo.PlayerClasses.Size();++i)
	{
		const ClassDef *cls = ClassDef::FindClass(gameinfo.PlayerClasses[i]);
		const char* displayName = cls->Meta.GetMetaString(APMETA_DisplayName);
		if(!displayName)
			I_FatalError("Player class %s has no display name.", cls->GetName().GetChars());
		if(Net::IsArbiter())
			playerClasses.addItem(new MenuSwitcherMenuItem(displayName, useEpisodeMenu ? episodes : skills, SetPlayerClassAndSwitch));
		else
			playerClasses.addItem(new MenuItem(displayName, SetPlayerClassAndJoin));
	}

	episodes.setHeadText(language["STR_WHICHEPISODE"]);
	for(unsigned int i = 0;i < EpisodeInfo::GetNumEpisodes();++i)
	{
		EpisodeInfo &episode = EpisodeInfo::GetEpisode(i);
		MenuItem *tmp = new MenuSwitcherMenuItem(episode.EpisodeName, skills, SetEpisodeAndSwitchToSkill);
		if(!episode.EpisodePicture.IsEmpty())
			tmp->setPicture(episode.EpisodePicture);
		if(!GameMap::CheckMapExists(episode.StartMap))
			tmp->setHighlighted(2);
		episodes.addItem(tmp);
	}

	skills.setHeadText(language["STR_HOWTOUGH"]);
	skills.setHeadPicture("M_HOWTGH", true);
	for(unsigned int i = 0;i < SkillInfo::GetNumSkills();++i)
	{
		SkillInfo &skill = SkillInfo::GetSkill(i);
		MenuItem *tmp = new MenuItem(skill.Name, StartNewGame);
		if(!skill.SkillPicture.IsEmpty())
			tmp->setPicture(skill.SkillPicture, NM_X + 185, NM_Y + 7);
		skills.addItem(tmp);
	}
	skills.setCurrentPosition(2);

	optionsMenu.setHeadPicture("M_OPTION");
	optionsMenu.addItem(new MenuSwitcherMenuItem(language["STR_CL"], controlBase));
	optionsMenu.addItem(new MenuSwitcherMenuItem(language["STR_SD"], soundBase));
	optionsMenu.addItem(new MenuSwitcherMenuItem(language["STR_DISPLAY"], displayMenu));
	optionsMenu.addItem(new MenuSwitcherMenuItem(language["STR_AMOPTIONS"], automapMenu));
	optionsMenu.addItem(new MenuSwitcherMenuItem("Game Options", gameOptions));

	gameOptions.setHeadText("Game Options");
	const char* timeLimitOptions[countof(timeLimitChoices)] = { "DM Time Limit: Off", "DM Time Limit: 3 min", "DM Time Limit: 5 min",
		"DM Time Limit: 10 min", "DM Time Limit: 15 min", "DM Time Limit: 20 min", "DM Time Limit: 30 min" };
	gameOptions.addItem(new MultipleChoiceMenuItem(SetTimeLimit, timeLimitOptions, countof(timeLimitChoices),
		ChoiceIndex(timeLimitChoices, countof(timeLimitChoices), Deathmatch::TimeLimit)));
	const char* fragLimitOptions[countof(fragLimitChoices)] = { "DM Frag Limit: Off", "DM Frag Limit: 5", "DM Frag Limit: 10",
		"DM Frag Limit: 15", "DM Frag Limit: 20", "DM Frag Limit: 25", "DM Frag Limit: 30", "DM Frag Limit: 50" };
	gameOptions.addItem(new MultipleChoiceMenuItem(SetFragLimit, fragLimitOptions, countof(fragLimitChoices),
		ChoiceIndex(fragLimitChoices, countof(fragLimitChoices), Deathmatch::FragLimit)));
	const char* scoreLimitOptions[countof(scoreLimitChoices)] = { "Plunder Limit: Off", "Plunder Limit: 5000", "Plunder Limit: 10000",
		"Plunder Limit: 25000", "Plunder Limit: 50000", "Plunder Limit: 100000" };
	gameOptions.addItem(new MultipleChoiceMenuItem(SetScoreLimit, scoreLimitOptions, countof(scoreLimitChoices),
		ChoiceIndex(scoreLimitChoices, countof(scoreLimitChoices), Deathmatch::ScoreLimit)));
	const char* idleTimeoutOptions[countof(idleTimeoutChoices)] = { "Idle Timeout: Off", "Idle Timeout: 30s", "Idle Timeout: 45s",
		"Idle Timeout: 60s", "Idle Timeout: 90s", "Idle Timeout: 2 min", "Idle Timeout: 3 min", "Idle Timeout: 5 min" };
	gameOptions.addItem(new MultipleChoiceMenuItem(SetIdleTimeout, idleTimeoutOptions, countof(idleTimeoutChoices),
		ChoiceIndex(idleTimeoutChoices, countof(idleTimeoutChoices), Arcade::IdleTimeout)));
	const char* idleWarningOptions[countof(idleWarningChoices)] = { "Idle Warning: Off", "Idle Warning: 5s", "Idle Warning: 10s",
		"Idle Warning: 15s", "Idle Warning: 20s", "Idle Warning: 30s" };
	gameOptions.addItem(new MultipleChoiceMenuItem(SetIdleWarning, idleWarningOptions, countof(idleWarningChoices),
		ChoiceIndex(idleWarningChoices, countof(idleWarningChoices), Arcade::IdleWarning)));
	gameOptions.addItem(new BooleanMenuItem("Record Demos", Demo::AutoRecord));
	gameOptions.addItem(new BooleanMenuItem("Attract Demos", Demo::AttractPlayback));
#ifdef USE_GPL
	gameOptions.addItem(new BooleanMenuItem("Attract AutoWolf", AutoWolf::AttractEnabled));
	{
		// Off, then 1 to 15 minutes.
		FString names[AutoWolf::MAX_TIME_LIMIT+1];
		const char* options[AutoWolf::MAX_TIME_LIMIT+1];
		for(int i = 0;i <= AutoWolf::MAX_TIME_LIMIT;++i)
		{
			if(i == 0)
				names[i] = "AutoWolf Time: Off";
			else
				names[i].Format("AutoWolf Time: %d min", i);
			options[i] = names[i];
		}
		gameOptions.addItem(new MultipleChoiceMenuItem(SetAutoWolfTimeLimit, options, AutoWolf::MAX_TIME_LIMIT+1,
			MIN<unsigned int>(AutoWolf::TimeLimit, AutoWolf::MAX_TIME_LIMIT)));
	}
#endif

	// Collect options and defaults
	const char* soundEffectsOptions[] = {language["STR_NONE"], language["STR_PC"], language["STR_ALSB"] };
	const char* digitizedOptions[] = {language["STR_NONE"], language["STR_SB"] };
	const char* musicOptions[] = { language["STR_NONE"], language["STR_ALSB"], language["STR_MIDI"] };
	if(!AdLibPresent && !SoundBlasterPresent)
	{
		soundEffectsOptions[2] = NULL;
		musicOptions[1] = NULL;
	}
	if(!SoundBlasterPresent)
		digitizedOptions[1] = NULL;
	int soundEffectsMode = 0;
	int digitizedMode = 0;
	int musicMode = 0;
	switch(SoundMode)
	{
		default: soundEffectsMode = 0; break;
		case sdm_PC: soundEffectsMode = 1; break;
		case sdm_AdLib: soundEffectsMode = 2; break;
	}
	switch(DigiMode)
	{
		default: digitizedMode = 0; break;
		case sds_SoundBlaster: digitizedMode = 1; break;
	}
	switch(MusicMode)
	{
		default: musicMode = 0; break;
		case smm_AdLib: musicMode = 1; break;
		case smm_Midi: musicMode = 2; break;
	}
	soundBase.setHeadText(language["STR_SOUNDCONFIG"]);
	soundBase.addItem(new LabelMenuItem(language["STR_DIGITALDEVICE"]));
	soundBase.addItem(new MultipleChoiceMenuItem(SetDigitalSound, digitizedOptions, 2, digitizedMode));
	soundBase.addItem(new SliderMenuItem(SoundVolume, 150, MAX_VOLUME, language["STR_SOFT"], language["STR_LOUD"]));
	soundBase.addItem(new LabelMenuItem(language["STR_ADLIBDEVICE"]));
	soundBase.addItem(new MultipleChoiceMenuItem(SetSoundEffects, soundEffectsOptions, 3, soundEffectsMode));
	soundBase.addItem(new SliderMenuItem(AdlibVolume, 150, MAX_VOLUME, language["STR_SOFT"], language["STR_LOUD"], SD_UpdatePCSpeakerVolume));
	soundBase.addItem(new LabelMenuItem(language["STR_MUSICDEVICE"]));
	soundBase.addItem(new MultipleChoiceMenuItem(SetMusic, musicOptions, 3, musicMode));
	soundBase.addItem(new SliderMenuItem(MusicVolume, 150, MAX_VOLUME, language["STR_SOFT"], language["STR_LOUD"], SD_UpdateMusicVolume));

	controlBase.setHeadPicture("M_CONTRL");
	controlBase.addItem(new BooleanMenuItem(language["STR_ALWAYSRUN"], alwaysrun, EnterControlBase));
	controlBase.addItem(new BooleanMenuItem(language["STR_MOUSEEN"], mouseenabled, EnterControlBase));
	controlBase.addItem(new BooleanMenuItem(language["STR_WINDOWEDMOUSE"], forcegrabmouse, EnterControlBase));
	controlBase.addItem(new BooleanMenuItem(language["STR_DISABLEYAXIS"], mouseyaxisdisabled, EnterControlBase));
	controlBase.addItem(new MenuSwitcherMenuItem(language["STR_SENS"], mouseSensitivity));
	controlBase.addItem(new BooleanMenuItem(language["STR_JOYEN"], joystickenabled, EnterControlBase));
	controlBase.addItem(new MenuSwitcherMenuItem(language["STR_JOYSENS"], joySensitivity));
	controlBase.addItem(new MenuSwitcherMenuItem(language["STR_CUSTOM"], controlPlayers));
	controlBase.addItem(new BooleanMenuItem(language["STR_ESCQUIT"], quitonescape));
	const char* panelOptions[MAXLOCALPLAYERS] = { "Control Panels: 1", "Control Panels: 2", "Control Panels: 3", "Control Panels: 4" };
	controlBase.addItem(new MultipleChoiceMenuItem(SetControlPanels, panelOptions, MAXLOCALPLAYERS, NumControlPanels()-1));
	const char* joinTimeoutOptions[countof(joinTimeoutChoices)] = { "Join Timeout: Off", "Join Timeout: 10s", "Join Timeout: 20s",
		"Join Timeout: 30s", "Join Timeout: 45s", "Join Timeout: 60s", "Join Timeout: 90s", "Join Timeout: 120s" };
	int joinTimeoutIndex = 0;
	for(unsigned int i = 0;i < countof(joinTimeoutChoices);++i)
	{
		if(joinTimeoutChoices[i] <= JoinTimeout)
			joinTimeoutIndex = i;
	}
	controlBase.addItem(new MultipleChoiceMenuItem(SetJoinTimeout, joinTimeoutOptions, countof(joinTimeoutChoices), joinTimeoutIndex));

	joySensitivity.setHeadText(language["STR_JOYSENS"]);
	for(int i = 0;i < JoyNumAxes;++i)
	{
		FString label;
		if(i < 4)
		{
			static const char AxisNames[4] = { 'X', 'Y', 'Z', 'R' };
			label.Format("%c Axis", AxisNames[i]);
		}
		else
			label.Format("Axis %d", i+1);

		joySensitivity.addItem(new LabelMenuItem(label));
		joySensitivity.addItem(new SliderMenuItem(JoySensitivity[i].sensitivity, 164, 30, language["STR_SLOW"], language["STR_FAST"]));
		joySensitivity.addItem(new SliderMenuItem(JoySensitivity[i].deadzone, 150, 20, language["STR_SMALL"], language["STR_LARGE"]));
	}

	const char* aspectOptions[] = {"Aspect: Auto", "Aspect: 16:9", "Aspect: 16:10", "Aspect: 17:10", "Aspect: 4:3", "Aspect: 5:4", "Aspect: 21:9", "Aspect: 32:9"};
	displayMenu.setHeadText(language["STR_DISPLAY"]);
#ifndef __ANDROID__
	displayMenu.addItem(new BooleanMenuItem(language["STR_FULLSCREEN"], vid_fullscreen, ToggleFullscreen));
#endif
#if SDL_VERSION_ATLEAST(2,0,0)
	displayMenu.addItem(new BooleanMenuItem(language["STR_VSYNC"], vid_vsync, ToggleVsync));
#endif
	displayMenu.addItem(new MultipleChoiceMenuItem(SetAspectRatio, aspectOptions, 8, vid_aspect));
	const char* split2Options[SplitScreen::NUM_SPLIT2] = { "2P Split: Top/Bottom", "2P Split: Side by Side" };
	displayMenu.addItem(new MultipleChoiceMenuItem(SetSplitTwoPlayer, split2Options, SplitScreen::NUM_SPLIT2, SplitScreen::TwoPlayerLayout));
	const char* split4Options[SplitScreen::NUM_SPLIT4] = { "3-4P Split: Grid", "3-4P Split: Columns" };
	displayMenu.addItem(new MultipleChoiceMenuItem(SetSplitFourPlayer, split4Options, SplitScreen::NUM_SPLIT4, SplitScreen::FourPlayerLayout));
	const char* orderOptions[SplitScreen::NUM_ORDERS] = { "Grid Order: 1 3 / 2 4", "Grid Order: 1 2 / 3 4" };
	displayMenu.addItem(new MultipleChoiceMenuItem(SetSplitScreenOrder, orderOptions, SplitScreen::NUM_ORDERS, SplitScreen::ScreenOrder));
	displayMenu.addItem(new MenuSwitcherMenuItem(language["STR_SELECTRES"], resolutionMenu, EnterResolutionSelection));
	displayMenu.addItem(new LabelMenuItem(language["STR_SCREENSIZE"]));
	displayMenu.addItem(new SliderMenuItem(viewsize, 110, 21, language["STR_SMALL"], language["STR_LARGE"], AdjustViewSize));

	resolutionMenu.setHeadText(language["STR_SELECTRES"]);

	mouseSensitivity.setHeadText(language["STR_MOUSEADJ"]);
	mouseSensitivity.addItem(new LabelMenuItem(language["STR_MOUSEXADJ"]));
	mouseSensitivity.addItem(new SliderMenuItem(mousexadjustment, 173, 20, language["STR_SLOW"], language["STR_FAST"]));
	mouseSensitivity.addItem(new LabelMenuItem(language["STR_MOUSEYADJ"]));
	mouseSensitivity.addItem(new SliderMenuItem(mouseyadjustment, 173, 20, language["STR_SLOW"], language["STR_FAST"]));

	mouseSensitivity.addItem(new LabelMenuItem(language["STR_PANXADJ"]));
	mouseSensitivity.addItem(new SliderMenuItem(panxadjustment, 173, 20, language["STR_SLOW"], language["STR_FAST"]));
	mouseSensitivity.addItem(new LabelMenuItem(language["STR_PANYADJ"]));
	mouseSensitivity.addItem(new SliderMenuItem(panyadjustment, 173, 20, language["STR_SLOW"], language["STR_FAST"]));


	controlPlayers.setHeadPicture("M_CUSTOM");
	for(unsigned int p = 0;p < MAXLOCALPLAYERS;++p)
	{
		FString label;
		label.Format("Player %u", p+1);
		controlPlayers.addItem(new MenuSwitcherMenuItem(label, controls, EnterPlayerControls));
	}

	// Filled in by EnterPlayerControls
	controls.setHeadPicture("M_CUSTOM");
	controls.showControlHeaders(true);

	const char* rotateOptions[] = { language["STR_AMROTATEOFF"], language["STR_AMROTATEON"], language["STR_AMROTATEOVERLAY"] };
	const char* overlayOptions[] = { language["STR_AMOVERLAYOFF"], language["STR_AMOVERLAYON"], language["STR_AMOVERLAYBOTH"] };
	automapMenu.setHeadText(language["STR_AMOPTIONS"]);
	automapMenu.addItem(new MultipleChoiceMenuItem(ChangeAMOverlay, overlayOptions, 3, am_overlay));
	automapMenu.addItem(new MultipleChoiceMenuItem(ChangeAMRotate, rotateOptions, 3, am_rotate));
	automapMenu.addItem(new BooleanMenuItem(language["STR_AMTEXTURES"], am_drawtexturedwalls, ChangeAutomapFlag));
	automapMenu.addItem(new BooleanMenuItem(language["STR_AMFLOORS"], am_drawfloors, ChangeAutomapFlag));
	automapMenu.addItem(new BooleanMenuItem(language["STR_AMTEXTUREDOVERLAY"], am_overlaytextured, ChangeAutomapFlag));
	automapMenu.addItem(new BooleanMenuItem(language["STR_AMRATIOS"], am_showratios, ChangeAutomapFlag));
	automapMenu.addItem(new BooleanMenuItem(language["STR_AMPAUSE"], am_pause, ChangeAutomapFlag));
}

////////////////////////////////////////////////////////////////////
//
// Wolfenstein Control Panel!  Ta Da!
//
////////////////////////////////////////////////////////////////////
void US_ControlPanel (ScanCode scancode)
{
	int which;
	bool idEasterEgg = Arcade::DevMode && Wads.CheckNumForName("IDGUYPAL") != -1;

	if (!Net::IsArbiter())
	{
		// Disable functions that should only be available to arbiter
		switch(scancode)
		{
			case sc_F2:
			case sc_F3:
			case sc_F7:
			case sc_F8:
			case sc_F9:
				return;
			default:
				break;
		}
	}

	if (Net::IsMultiplayer())
	{
		// At this time we don't support saves in multiplayer
		switch(scancode)
		{
			case sc_F2:
			case sc_F3:
			case sc_F8:
			case sc_F9:
				return;
			default:
				break;
		}
	}

	if (ingame)
	{
		if (CP_CheckQuick (scancode))
			return;
		lastgamemusicoffset = StartCPMusic (gameinfo.MenuMusic);

		Net::BlockPlaysim();

		VW_FadeOut();
	}
	else
		StartCPMusic (gameinfo.MenuMusic);
	SetupControlPanel ();

	//
	// F-KEYS FROM WITHIN GAME
	//
	Menu::closeMenus(false);

	// [WolfArcade] Back to the Single Level page after a Single Level game.
	if(returnToSingleLevel && !ingame && scancode == 0)
	{
		returnToSingleLevel = false;
		if(EnterSingleLevel(0))
		{
			singleLevelMenu.show();
			if(Menu::areMenusClosed())
			{
				CleanupControlPanel();
				return;
			}
			Menu::closeMenus(false);
		}
	}
	switch (scancode)
	{
		case sc_F1:
			HelpScreens ();
			goto finishup;

		case sc_F2:
			GameSave::GetSaveMenu().show();
			goto finishup;

		case sc_F3:
			GameSave::GetLoadMenu().show();
			goto finishup;

		case sc_F4:
			soundBase.show();
			goto finishup;

		case sc_F5:
			displayMenu.show();
			goto finishup;

		case sc_F6:
			controlBase.show ();
			goto finishup;

		finishup:
			CleanupControlPanel ();
			return;

		default:
			break;
	}

	if(ingame)
	{
		mainMenu[0]->setEnabled(!Net::IsNetGame()); // Require explicit end game for net games
		scoresItem->setText(language["STR_EG"]);
		scoresItem->setEnabled(Net::IsArbiter());
		demoItem->setText(language["STR_BG"]);
		demoItem->setEnabled(true);
		demoItem->setHighlighted(true);
		saveItem->setEnabled(!Net::IsMultiplayer() && players[ConsolePlayer].state != player_t::PST_DEAD);
	}
	else
	{
		mainMenu[0]->setEnabled(true);
		if (gameinfo.TrackHighScores == true && !Net::IsMultiplayer())
		{
			scoresItem->setText(language["STR_VS"]);
			scoresItem->setEnabled(true);
		}
		else
		{
			scoresItem->setText(language["STR_EG"]);
			scoresItem->setEnabled(false);
		}
		demoItem->setText(language["STR_BD"]);
		demoItem->setEnabled(!Net::IsMultiplayer());
		demoItem->setHighlighted(false);
		saveItem->setEnabled(false);
	}
	UpdateMainMenuForMode();
	mainMenu.validateCurPos();
	mainMenu.draw();
	MenuFadeIn ();
	Menu::closeMenus(false);

	//
	// MAIN MENU LOOP
	//
	do
	{
		which = mainMenu.handle();

		if(idEasterEgg)
		{
			IN_ProcessEvents();

			//
			// EASTER EGG FOR SPEAR OF DESTINY!
			//
			if (Keyboard[sc_I] && Keyboard[sc_D])
			{
				MenuFadeOut ();
				StartCPMusic ("XJAZNAZI");
				VL_ReadPalette("IDGUYPAL");

				CA_CacheScreen(TexMan("IDGUYS"));

				VW_UpdateScreen ();

				VW_FadeIn();

				while (Keyboard[sc_I] || Keyboard[sc_D])
					IN_WaitAndProcessEvents();
				IN_ClearKeysDown ();
				IN_Ack (ACK_Local);

				VW_FadeOut ();
				VL_ReadPalette(gameinfo.GamePalette);

				mainMenu.draw();
				StartCPMusic (gameinfo.MenuMusic);
				MenuFadeIn ();
			}
		}

		switch (which)
		{
			case -1:
				// [WolfArcade] Backing out goes to the attract screen (or
				// back to the game).  A cabinet can't be quit from its
				// panels; the operator uses Quit in devmode.
				if(Arcade::DevMode && quitonescape)
					QuitGame(0);
				else
					PlayDemosOrReturnToGame(0);
				break;
			default:
				break;
		}

		//
		// "EXIT OPTIONS" OR "NEW GAME" EXITS
		//
	}
	while (!Menu::areMenusClosed());

	//
	// DEALLOCATE EVERYTHING
	//
	CleanupControlPanel ();

	// RETURN/START GAME EXECUTION
}

////////////////////////////////////////////////////////////////////
//
// CHECK QUICK-KEYS & QUIT (WHILE IN A GAME)
//
////////////////////////////////////////////////////////////////////
int CP_CheckQuick (ScanCode scancode)
{
	switch (scancode)
	{
		// Check to see if we have anything to open
		case sc_F1:
			if(Wads.CheckNumForName("HELPART", ns_global) == -1)
				return 1;
			break;

		// Disable save if dead
		case sc_F2:
			if(players[ConsolePlayer].state == player_t::PST_DEAD)
				return 1;
			break;

		//
		// END GAME
		//
		case sc_F7:
			WindowH = 160;
			CP_EndGame(0);

			DrawPlayScreen();
			WindowH = 200;
			return 1;

		//
		// QUICKSAVE
		//
		case sc_F8:
			if(players[ConsolePlayer].state != player_t::PST_DEAD)
				GameSave::QuickLoadOrSave(false);
			return 1;

		//
		// QUICKLOAD
		//
		case sc_F9:
			GameSave::QuickLoadOrSave(true);
			return 1;

		//
		// QUIT
		//
		case sc_F10:
			WindowX = WindowY = 0;
			WindowW = 320;
			WindowH = 160;
			QuitGame(-1);

			DrawPlayScreen ();
			WindowH = 200;
			return 1;
	}

	return 0;
}


////////////////////////////////////////////////////////////////////
//
// END THE CURRENT GAME
//
////////////////////////////////////////////////////////////////////
int CP_EndGame (int)
{
	int res;
	res = Confirm (language["ENDGAMESTR"]);
	if (!ingame)
		mainMenu.draw();
	if(!res) return 0;

	Net::EndGame();
	return 1;
}

////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////
//
// SUPPORT ROUTINES
//
////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////
//
// Clear Menu screens to dark red
//
////////////////////////////////////////////////////////////////////
void ClearMScreen (void)
{
	static FTextureID backdropID = TexMan.CheckForTexture("BACKDROP", FTexture::TEX_Any);
	if(!backdropID.isValid())
		VWB_Clear (BORDCOLOR, 0, 0, screenWidth, screenHeight);
	else
		CA_CacheScreen(TexMan(backdropID), true);
}


////////////////////////////////////////////////////////////////////
//
// Draw a window for a menu
//
////////////////////////////////////////////////////////////////////
void DrawWindow (int x, int y, int w, int h, int wcolor, int color1, int color2)
{
	int wx = x, wy = y, ww = w, wh = h;
	MenuToRealCoords(wx, wy, ww, wh, MENU_CENTER);

	VWB_Clear (wcolor, wx, wy, wx+ww, wy+wh);
	DrawOutline (x, y, w, h, color1, color2);
}

void DrawOutline (int x, int y, int w, int h, int color1, int color2)
{
	MenuToRealCoords(x, y, w, h, MENU_CENTER);

	VWB_Clear(color2, x-scaleFactorX, y, x+w+scaleFactorX, y+scaleFactorY);
	VWB_Clear(color2, x-scaleFactorX, y, x, y+h);
	VWB_Clear(color1, x-scaleFactorX, y+h, x+w+scaleFactorX, y+h+scaleFactorY);
	VWB_Clear(color1, x+w, y, x+w+scaleFactorX, y+h);
}

////////////////////////////////////////////////////////////////////
//
// Setup Control Panel stuff - graphics, etc.
//
////////////////////////////////////////////////////////////////////
void SetupControlPanel (void)
{
	WindowH = 200;
	if(screenHeight % 200 != 0)
		VL_ClearScreen(0);

	//
	// CENTER MOUSE
	//
	if(IN_IsInputGrabbed())
		IN_CenterMouse();
}

////////////////////////////////////////////////////////////////////
//
// Clean up all the Control Panel stuff
//
////////////////////////////////////////////////////////////////////
void CleanupControlPanel (void)
{
	VWB_Clear(ColorMatcher.Pick(RPART(gameinfo.MenuFadeColor), GPART(gameinfo.MenuFadeColor), BPART(gameinfo.MenuFadeColor)),
		0, 0, screenWidth, screenHeight);
}

////////////////////////////////////////////////////////////////////
//
// DELAY FOR AN AMOUNT OF TICS OR UNTIL CONTROLS ARE INACTIVE
//
////////////////////////////////////////////////////////////////////
void TicDelay (int count)
{
	ControlInfo ci;

	int32_t startTime = GetTimeCount ();
	do
	{
		SDL_Delay(5);
		ReadAnyControl (&ci);
	}
	while ((int32_t) GetTimeCount () - startTime < count && ci.dir != dir_None);
}

////////////////////////////////////////////////////////////////////
//
// WAIT FOR CTRLKEY-UP OR BUTTON-UP
//
////////////////////////////////////////////////////////////////////
void WaitKeyUp (void)
{
	ControlInfo ci;
	while (ReadAnyControl (&ci), ci.button0 |
		ci.button1 |
		ci.button2 | ci.button3 | Keyboard[sc_Space] | Keyboard[sc_Enter] | Keyboard[sc_Escape])
	{
		IN_WaitAndProcessEvents();
	}
}


////////////////////////////////////////////////////////////////////
//
// READ KEYBOARD, JOYSTICK AND MOUSE FOR INPUT
//
////////////////////////////////////////////////////////////////////

// Store relative mouse movement until menu changes.
static int menumousex, menumousey;

void ReadAnyControl (ControlInfo * ci)
{
	int mouseactive = 0;

	IN_ReadControl (0, ci);

	if (mouseenabled && IN_IsInputGrabbed())
	{
		int mousex, mousey, buttons;
		buttons = SDL_GetRelativeMouseState(&mousex, &mousey);
		menumousex += mousex;
		menumousey += mousey;

		int middlePressed = buttons & SDL_BUTTON(SDL_BUTTON_MIDDLE);
		int rightPressed = buttons & SDL_BUTTON(SDL_BUTTON_RIGHT);
		buttons &= ~(SDL_BUTTON(SDL_BUTTON_MIDDLE) | SDL_BUTTON(SDL_BUTTON_RIGHT));
		if(middlePressed) buttons |= 1 << 2;
		if(rightPressed) buttons |= 1 << 1;

		if(menumousey < -SENSITIVE)
		{
			ci->dir = dir_North;
			mouseactive = 1;
		}
		else if(menumousey > SENSITIVE)
		{
			ci->dir = dir_South;
			mouseactive = 1;
		}

		if(menumousex < -SENSITIVE)
		{
			ci->dir = dir_West;
			mouseactive = 1;
		}
		else if(menumousex > SENSITIVE)
		{
			ci->dir = dir_East;
			mouseactive = 1;
		}

		if(mouseactive)
			menumousex = menumousey = 0;

		if (buttons)
		{
			ci->button0 = !!(buttons & 1);
			ci->button1 = !!(buttons & 2);
			ci->button2 = !!(buttons & 4);
			ci->button3 = false;
			mouseactive = 1;
		}
	}

	if (joystickenabled && !mouseactive)
	{
		int jx, jy, jb;

		IN_GetJoyDelta (&jx, &jy);
		if (jy < -SENSITIVE)
			ci->dir = dir_North;
		else if (jy > SENSITIVE)
			ci->dir = dir_South;

		if (jx < -SENSITIVE)
			ci->dir = dir_West;
		else if (jx > SENSITIVE)
			ci->dir = dir_East;

		// [WolfArcade] A control panel's gamepad is read through the panel's
		// bindings below, so its fire selects and its use backs out whichever
		// buttons they are.  Button numbers only for a stray gamepad.
		jb = Arcade::PanelsHaveGamepads() ? 0 : IN_JoyButtons ();
		if (jb)
		{
			ci->button0 = !!(jb & 1);
			ci->button1 = !!(jb & 2);
			ci->button2 = !!(jb & 4);
			ci->button3 = !!(jb & 8);
		}
	}

	// [WolfArcade] Every control panel drives the menus through its own
	// bindings: the stick moves, fire selects (button0) and use backs out
	// (button1).
	Arcade::MenuInput panels;
	Arcade::ReadPanels(panels);
	if (panels.fire)
		ci->button0 = true;
	if (panels.use)
		ci->button1 = true;
	if (panels.up || panels.down || panels.left || panels.right)
	{
		if (panels.up)
			ci->dir = dir_North;
		else if (panels.down)
			ci->dir = dir_South;
		else if (panels.left)
			ci->dir = dir_West;
		else
			ci->dir = dir_East;
	}
}

#ifdef __ANDROID__
extern  bool inConfirm;
#endif
////////////////////////////////////////////////////////////////////
//
// DRAW DIALOG AND CONFIRM YES OR NO TO QUESTION
//
////////////////////////////////////////////////////////////////////
bool Confirm (const char *string)
{
	// [WolfArcade] No "press Y" prompts on a locked cabinet: the panels
	// have no Y, and choosing the menu item is answer enough.
	if (!Arcade::DevMode)
		return true;

	bool xit = false;
	int x, y, tick = 0, lastBlinkTime;
	const char* whichsnd[2] = { "menu/escape", "menu/activate" };
	ControlInfo ci;

#ifdef __ANDROID__
	inConfirm = true;
#endif

	Message (string);
	IN_ClearKeysDown ();
	WaitKeyUp ();

	//
	// BLINK CURSOR
	//
	x = PrintX;
	y = PrintY;
	lastBlinkTime = GetTimeCount();

	do
	{
		ReadAnyControl(&ci);

		if (GetTimeCount() - lastBlinkTime >= 10)
		{
			switch (tick)
			{
				case 0:
				{
					double dx = x;
					double dy = y;
					double dw = 8;
					double dh = 13;
					MenuToRealCoords(dx, dy, dw, dh, MENU_CENTER);
					VWB_Clear(MENUWIN_BACKGROUND, (int)dx, (int)dy, (int)(dx+dw), (int)(dy+dh));
					break;
				}
				case 1:
					PrintX = x;
					PrintY = y;
					US_Print (BigFont, "_", gameinfo.FontColors[GameInfo::MESSAGEFONT]);
			}
			VW_UpdateScreen ();
			tick ^= 1;
			lastBlinkTime = GetTimeCount();
		}
		else SDL_Delay(5);

	}
	while (!Keyboard[sc_Y] && !Keyboard[sc_S] && !Keyboard[sc_N] && !Keyboard[sc_Escape] && !Keyboard[sc_Return] && !ci.button0 && !ci.button1);

	if (Keyboard[sc_S] || Keyboard[sc_Y] || Keyboard[sc_Return] || ci.button0)
	{
		xit = true;
		ShootSnd ();
	}

	IN_ClearKeysDown ();
	WaitKeyUp ();

	SD_PlaySound (whichsnd[xit]);

#ifdef __ANDROID__
	inConfirm = false;
#endif

	return xit;
}

////////////////////////////////////////////////////////////////////
//
// PRINT A MESSAGE IN A WINDOW
//
////////////////////////////////////////////////////////////////////
void Message (const char *string)
{
	static const int
		MESSAGE_BG = ColorMatcher.Pick(RPART(gameinfo.MessageColors[0]), GPART(gameinfo.MessageColors[0]), BPART(gameinfo.MessageColors[0])),
		TOPBRDR = ColorMatcher.Pick(RPART(gameinfo.MessageColors[1]), GPART(gameinfo.MessageColors[1]), BPART(gameinfo.MessageColors[1])),
		BOTBRDR = ColorMatcher.Pick(RPART(gameinfo.MessageColors[2]), GPART(gameinfo.MessageColors[2]), BPART(gameinfo.MessageColors[2]));

	word width, height;

	FString measureString;
	measureString.Format("%s_", string);
	VW_MeasurePropString(BigFont, measureString, width, height);
	width = MIN<int>(width, 320 - 10);
	height = MIN<int>(height, 200 - 10);

	PrintY = (WindowH / 2) - height / 2;
	PrintX = WindowX = 160 - width / 2;

	DrawWindow (WindowX - 5, PrintY - 5, width + 10, height + 10, MESSAGE_BG);
	DrawOutline (WindowX - 5, PrintY - 5, width + 10, height + 10, BOTBRDR, TOPBRDR);
	US_Print (BigFont, string, gameinfo.FontColors[GameInfo::MESSAGEFONT]);
	VW_UpdateScreen ();
}

////////////////////////////////////////////////////////////////////
//
// THIS MAY BE FIXED A LITTLE LATER...
//
////////////////////////////////////////////////////////////////////

int StartCPMusic (const char* song)
{
	int lastoffs;

	//lastmusic = song;
	lastoffs = SD_MusicOff ();

	SD_StartMusic(song);
	return lastoffs;
}

///////////////////////////////////////////////////////////////////////////
//
// CHECK FOR PAUSE KEY (FOR MUSIC ONLY)
//
///////////////////////////////////////////////////////////////////////////
void CheckPause (void)
{
	static int SoundStatus = 1;
	static int pauseofs = 0;
	if (LastScan == sc_Pause)
	{
		switch (SoundStatus)
		{
			case 0:
				SD_ContinueMusic(gameinfo.MenuMusic, pauseofs);
				break;
			case 1:
				pauseofs = SD_MusicOff();
				break;
		}

		SoundStatus ^= 1;
		VW_WaitVBL (3);
		IN_ClearKeysDown ();
	}
}

///////////////////////////////////////////////////////////////////////////
//
// DRAW SCREEN TITLE STRIPES
//
///////////////////////////////////////////////////////////////////////////
void DrawStripes (int y)
{
	static unsigned int calcStripes = INT_MAX;
	static unsigned int sy, sh;
	static unsigned int ly, lh;
	if(calcStripes != scaleFactorY)
	{
		unsigned int dummyx = 0, dummyw = 320;
		sy = y;
		sh = 24;
		ly = y+22;
		lh = 1;
		calcStripes = scaleFactorY;

		MenuToRealCoords(dummyx, sy, dummyw, sh, MENU_TOP);
		MenuToRealCoords(dummyx, ly, dummyw, lh, MENU_TOP);
	}

	VWB_Clear(STRIPEBG, 0, sy, screenWidth, sy+sh);
	VWB_Clear(STRIPE, 0, ly, screenWidth, ly+lh);
}

void ShootSnd (void)
{
	SD_PlaySound ("menu/activate");
}

void MenuFadeOut()
{
	assert(!menusAreFaded);
	menusAreFaded = true;

	VL_FadeOut(0, 255,
		RPART(gameinfo.MenuFadeColor), GPART(gameinfo.MenuFadeColor), BPART(gameinfo.MenuFadeColor),
		10);
}

void MenuFadeIn()
{
	assert(menusAreFaded);
	menusAreFaded = false;

	VL_FadeIn(0, 255, 10);
}

void ShowMenu(Menu &menu)
{
	// Clear out any residual mouse movement.
	menumousex = menumousey = 0;

	VW_FadeOut ();
	if(screenHeight % 200 != 0)
		VL_ClearScreen(0);

	lastgamemusicoffset = StartCPMusic (gameinfo.MenuMusic);
	Menu::closeMenus(false);
	menu.show();

	CleanupControlPanel();
	IN_ClearKeysDown ();
	VW_FadeOut();
	if(viewsize != 21)
		DrawPlayScreen ();

	if (!startgame && !loadedgame)
		ContinueMusic (lastgamemusicoffset);

	if (loadedgame)
		playstate = ex_abort;

	ResetTimeCount();

	if (MousePresent && IN_IsInputGrabbed())
		IN_CenterMouse();     // Clear accumulated mouse movement
}
