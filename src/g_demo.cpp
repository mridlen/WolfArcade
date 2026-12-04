/*
** g_demo.cpp
**
** [WolfArcade] Demo recording and playback.  See g_demo.h.
**
** File format (.wdm), all of it written through an FArchive into one
** zlib-compressed FCompressedFile:
**
**   DWORD    magic 'WADM'
**   DWORD    format version (DEMO_VERSION)
**   header   see SerializeHeader()
**   snapshot the world at the level's first tic, as an embedded
**            FCompressedMemFile (GameSave::SerializeSnapshot)
**   DWORD    length of the tic stream, then the tic stream
**
** The tic stream has one record per tic that ran (paused tics don't run):
**
**   BYTE     flags: TIC_NewFrame (first tic of a frame), TIC_Sync
**   per player, numPlayers times:
**     DWORD  buttons, bit n = buttonstate[n]
**     SWORD  controlx, controly, controlstrafe
**   DWORD    sync value after the tic ran, if TIC_Sync
**
** All multi-byte values in the stream are little endian.  Frames are kept
** because a few things (madenoise) are reset once per frame rather than per
** tic, so playback has to group tics the same way.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#include <ctime>

#include "wl_def.h"
#include "g_demo.h"
#include "actor.h"
#include "c_cvars.h"
#include "colormatcher.h"
#include "config.h"
#include "doomerrors.h"
#include "farchive.h"
#include "filesys.h"
#include "g_arcade.h"
#include "g_coop.h"
#include "g_deathmatch.h"
#include "g_mapinfo.h"
#include "g_playersetup.h"
#include "g_rules.h"
#include "gamemap.h"
#include "g_shared/a_playerpawn.h"
#include "id_ca.h"
#include "id_in.h"
#include "id_sd.h"
#include "id_us.h"
#include "id_vh.h"
#include "id_vl.h"
#include "language.h"
#include "textures/textures.h"
#include "m_random.h"
#include "r_splitscreen.h"
#include "templates.h"
#include "v_font.h"
#include "v_palette.h"
#include "v_video.h"
#include "version.h"
#include "w_wad.h"
#include "wl_agent.h"
#include "wl_draw.h"
#include "wl_game.h"
#include "wl_iwad.h"
#include "wl_loadsave.h"
#include "wl_main.h"
#include "wl_menu.h"
#include "wl_net.h"
#include "wl_play.h"
#include "zstring.h"

unsigned int I_MakeRNGSeed();

namespace Demo
{

bool AutoRecord = true;
bool AttractPlayback = true;

static const DWORD DEMO_MAGIC = MAKE_ID('W','A','D','M');
static const DWORD DEMO_VERSION = 1;

enum
{
	TIC_NewFrame = 1,
	TIC_Sync = 2
};

static const unsigned int CMD_SIZE = 4 + 3*2;
static const unsigned int SYNC_INTERVAL = 35;			// Half a second
static const unsigned int MAX_RECORD_TICS = 70*60*60;	// An hour
static const unsigned int MAX_TIC_BYTES = 64*1024*1024;
static const unsigned int INITIALS_LENGTH = 3;
static const unsigned int INITIALS_TIMEOUT = 60;		// Seconds

static const char InitialsLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
static const int NUM_INITIALS_LETTERS = sizeof(InitialsLetters) - 1;

static FString LastInitials = "AAA";

// One run can set records in several categories (ECategory, g_demo.h).
static const char *const CategoryNames[NUM_CATEGORIES] = { "SPEED", "MAX", "ARCHAEOLOGIST" };
static const char *const CategoryFiles[NUM_CATEGORIES] = { "speed", "max", "archaeologist" };

struct DemoHeader
{
	FString game;		// IWad Autoname, so a WL6 demo isn't played on SOD
	FString mapWad;		// File the map came from
	FString map;		// Map lump, e.g. MAP01
	FString mapTitle;	// What the intermission calls it
	FString initials;	// Whoever set the record
	FString date;
	BYTE category;		// ECategory
	DWORD timeTics;		// gamestate.TimeCount when the level ended (70Hz)
	DWORD numTics;
	unsigned long long saveVersion;
	WORD skill;
	BYTE numPlayers;
	BYTE gameType;
	BYTE panels[MAXLOCALPLAYERS];
	DWORD rngseed;

	DemoHeader() : category(CAT_Speed), timeTics(0), numTics(0), saveVersion(0), skill(0), numPlayers(1),
		gameType(GT_Campaign), rngseed(0)
	{
		for(unsigned int i = 0;i < MAXLOCALPLAYERS;++i)
			panels[i] = i;
	}
};

//------------------------------------------------------------------------------
// Config

void ReadConfig()
{
	config.CreateSetting("DemoAutoRecord", 1);
	config.CreateSetting("DemoAttract", 1);
	AutoRecord = config.GetSetting("DemoAutoRecord")->GetInteger() != 0;
	AttractPlayback = config.GetSetting("DemoAttract")->GetInteger() != 0;
	// Initials aren't kept between boots: a fresh cabinet starts at AAA.
	LastInitials = "AAA";
}

void WriteConfig()
{
	config.GetSetting("DemoAutoRecord")->SetValue(AutoRecord);
	config.GetSetting("DemoAttract")->SetValue(AttractPlayback);
}

void ResetInitials()
{
	LastInitials = "AAA";
}

//------------------------------------------------------------------------------
// Helpers

static FString FormatTime(DWORD tics)
{
	const DWORD minutes = tics/(70*60);
	const DWORD seconds = (tics/70)%60;
	const DWORD hundredths = (tics%70)*100/70;
	FString str;
	str.Format("%u:%02u.%02u", minutes, seconds, hundredths);
	return str;
}

static FString SafeFileName(const FString &in)
{
	FString out = in;
	for(unsigned int i = 0;i < out.Len();++i)
	{
		const char c = out[i];
		if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
			out.LockBuffer()[i] = '_', out.UnlockBuffer();
	}
	return out;
}

static FString CurrentGame()
{
	const FString &autoname = IWad::GetGame().Autoname;
	return autoname.IsNotEmpty() ? autoname : IWad::GetGame().Name;
}

static FString CurrentMapWad()
{
	return Wads.GetWadName(Wads.GetLumpFile(map->GetMarketLumpNum()));
}

static FString DemoDirectory()
{
	FString dir = FileSys::GetDirectoryPath(FileSys::DIR_Saves) + PATH_SEPARATOR "demos";
	FileSys::CreateDirectoryIfNeeded(dir);
	return dir;
}

// A short name for a skill, for file names and the overlay: CIPD, DHM, BEO
// and IADE for the classic four, otherwise the initials of the skill's name.
FString SkillAbbreviation(unsigned int skill)
{
	static const struct { const char *name; const char *abbrev; } known[] =
	{
		{ "$STR_DADDY", "CIPD" },
		{ "$STR_HURTME", "DHM" },
		{ "$STR_BRINGEM", "BEO" },
		{ "$STR_DEATH", "IADE" }
	};

	if(skill >= SkillInfo::GetNumSkills())
	{
		FString str;
		str.Format("SKILL%u", skill);
		return str;
	}

	const FString &name = SkillInfo::GetSkill(skill).Name;
	for(unsigned int i = 0;i < countof(known);++i)
	{
		if(name.CompareNoCase(known[i].name) == 0)
			return known[i].abbrev;
	}

	// First letter of each word.
	const char *text = name[0] == '$' ? language[name.Mid(1)] : name.GetChars();
	FString abbrev;
	bool wordStart = true;
	for(const char *c = text;*c && abbrev.Len() < 6;++c)
	{
		const bool letter = isalnum((unsigned char)*c) != 0;
		if(letter && wordStart)
			abbrev += (char)toupper((unsigned char)*c);
		if(*c == ' ')
			wordStart = true;
		else if(letter)
			wordStart = false;
	}
	if(abbrev.IsEmpty())
		abbrev.Format("SKILL%u", skill);
	return abbrev;
}

// One record per game, map, category and skill.
static FString DemoPath(const FString &mapname, int category, unsigned int skill)
{
	FString lump = mapname;
	lump.ToUpper();
	return DemoDirectory() + PATH_SEPARATOR + SafeFileName(CurrentGame()) + "_" + SafeFileName(lump) +
		"_" + CategoryFiles[category] + "_" + SafeFileName(SkillAbbreviation(skill)) + ".wdm";
}

// Which categories the level just finished qualifies for.  A category that
// would be the same as Speed on this map (nothing to kill or find) is left
// out.
static bool QualifiesFor(int category)
{
	switch(category)
	{
		case CAT_Speed:
			return true;
		case CAT_Max:
			return (gamestate.killtotal > 0 || gamestate.secrettotal > 0) &&
				gamestate.killcount >= gamestate.killtotal &&
				gamestate.secretcount >= gamestate.secrettotal;
		case CAT_Archaeologist:
			return gamestate.treasuretotal > 0 &&
				gamestate.treasurecount >= gamestate.treasuretotal;
	}
	return false;
}

static void PushByte(TArray<BYTE> &out, BYTE b) { out.Push(b); }
static void PushWord(TArray<BYTE> &out, WORD w) { out.Push(w&0xFF); out.Push(w>>8); }
static void PushLong(TArray<BYTE> &out, DWORD l) { PushWord(out, l&0xFFFF); PushWord(out, l>>16); }
static WORD ReadWord(const BYTE *in) { return in[0] | (in[1]<<8); }
static DWORD ReadLong(const BYTE *in) { return ReadWord(in) | ((DWORD)ReadWord(in+2)<<16); }

static int ClampShort(int v) { return clamp<int>(v, -32768, 32767); }

// A digest of the state most likely to drift if playback goes wrong.
static DWORD SyncValue()
{
	DWORD v = FRandom::StaticSumSeeds();
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		const AActor *mo = players[i].mo;
		v = v*31 + players[i].health;
		if(mo)
		{
			v = v*31 + (DWORD)mo->x;
			v = v*31 + (DWORD)mo->y;
			v = v*31 + (DWORD)mo->angle;
		}
	}
	v = v*31 + gamestate.killcount;
	return v;
}

static void SerializeHeader(FArchive &arc, DemoHeader &h)
{
	arc << h.game << h.mapWad << h.map << h.mapTitle << h.initials << h.date
		<< h.category << h.timeTics << h.numTics << h.saveVersion << h.skill << h.numPlayers
		<< h.gameType;
	for(unsigned int i = 0;i < MAXLOCALPLAYERS;++i)
		arc << h.panels[i];
	arc << h.rngseed;
}

static bool WriteDemo(const FString &path, DemoHeader &header, FCompressedMemFile &snapshot, TArray<BYTE> &tics)
{
	FILE *f = File(path).open("wb");
	if(!f)
	{
		Printf("Demo: could not write %s\n", path.GetChars());
		return false;
	}

	FCompressedFile file(f, FFile::EWriting);
	{
		FArchive arc(file);
		DWORD magic = DEMO_MAGIC, version = DEMO_VERSION;
		arc << magic << version;
		SerializeHeader(arc, header);
		snapshot.Serialize(arc);
		DWORD length = tics.Size();
		arc << length;
		if(length)
			arc.Write(&tics[0], length);
	} // Closing the archive writes and closes the file
	return true;
}

// Reads just the header if snapshot is NULL.
static bool ReadDemo(const FString &path, DemoHeader &header, FCompressedMemFile *snapshot, TArray<BYTE> *tics)
{
	FILE *f = File(path).open("rb");
	if(!f)
		return false;

	try
	{
		FCompressedFile file(f, FFile::EReading);
		if(!file.IsOpen())
			return false;

		FArchive arc(file);
		DWORD magic = 0, version = 0;
		arc << magic << version;
		if(magic != DEMO_MAGIC || version != DEMO_VERSION)
			return false;

		SerializeHeader(arc, header);
		if(header.numPlayers < 1 || header.numPlayers > MAXLOCALPLAYERS || header.category >= NUM_CATEGORIES)
			return false;

		if(snapshot)
		{
			snapshot->Serialize(arc);
			DWORD length = 0;
			arc << length;
			if(length > MAX_TIC_BYTES)
				return false;
			tics->Resize(length);
			if(length)
				arc.Read(&(*tics)[0], length);
		}
	}
	catch(CRecoverableError &err)
	{
		Printf("Demo: %s is damaged: %s\n", path.GetChars(), err.GetMessage());
		return false;
	}
	return true;
}

// Is this demo for the game and map data we have loaded?
static bool MatchesLoadedGame(const DemoHeader &header)
{
	if(header.game.CompareNoCase(CurrentGame()) != 0)
		return false;
	if(Wads.CheckNumForName(header.map) == -1)
		return false;
	return header.saveVersion <= GetSaveVersion();
}

static void EncodeCmd(TArray<BYTE> &out, TicCmd_t &cmd)
{
	DWORD buttons = 0;
	for(unsigned int i = 0;i < NUMBUTTONS;++i)
	{
		if(cmd.buttonstate[i])
			buttons |= 1u<<i;
	}

	// Play on with exactly what playback will see.
	cmd.controlx = ClampShort(cmd.controlx);
	cmd.controly = ClampShort(cmd.controly);
	cmd.controlstrafe = ClampShort(cmd.controlstrafe);

	PushLong(out, buttons);
	PushWord(out, (WORD)cmd.controlx);
	PushWord(out, (WORD)cmd.controly);
	PushWord(out, (WORD)cmd.controlstrafe);
}

static void DecodeCmd(const BYTE *in, TicCmd_t &cmd)
{
	const DWORD buttons = ReadLong(in);
	for(unsigned int i = 0;i < NUMBUTTONS;++i)
		cmd.buttonstate[i] = (buttons>>i)&1;

	cmd.controlx = (SWORD)ReadWord(in+4);
	cmd.controly = (SWORD)ReadWord(in+6);
	cmd.controlstrafe = (SWORD)ReadWord(in+8);
}

//------------------------------------------------------------------------------
// Initials entry

namespace Initials
{
	enum { IN_Up, IN_Down, IN_Left, IN_Right, IN_Fire, IN_Use, NUM_INPUTS };
	static const int STICK_THRESHOLD = 25;
	static const int HAT_THRESHOLD = 64;
	static const uint32_t REPEAT_DELAY = 400;
	static const uint32_t REPEAT_RATE = 110;

	struct PanelState
	{
		bool held[NUM_INPUTS];
		uint32_t repeatAt[NUM_INPUTS];
	};

	static void Read(unsigned int panel, PanelState &state, bool (&pressed)[NUM_INPUTS])
	{
		TicCmd_t c;
		memset(&c, 0, sizeof(c));
		PollPanelInput(panel, c);

		int hatX = 0, hatY = 0;
		if(joystickenabled && playerSetup[panel].gamepad >= 0)
			IN_GetJoyDeviceDelta(playerSetup[panel].gamepad, &hatX, &hatY);

		const int x = c.controlx + c.controlstrafe;
		bool now[NUM_INPUTS];
		now[IN_Fire] = c.buttonstate[bt_attack] != 0;
		now[IN_Use] = c.buttonstate[bt_use] != 0;
		now[IN_Up] = c.buttonstate[bt_moveforward] || c.controly < -STICK_THRESHOLD || hatY < -HAT_THRESHOLD;
		now[IN_Down] = c.buttonstate[bt_movebackward] || c.controly > STICK_THRESHOLD || hatY > HAT_THRESHOLD;
		now[IN_Left] = c.buttonstate[bt_turnleft] || c.buttonstate[bt_strafeleft] || x < -STICK_THRESHOLD || hatX < -HAT_THRESHOLD;
		now[IN_Right] = c.buttonstate[bt_turnright] || c.buttonstate[bt_straferight] || x > STICK_THRESHOLD || hatX > HAT_THRESHOLD;

		const uint32_t time = SDL_GetTicks();
		for(unsigned int i = 0;i < NUM_INPUTS;++i)
		{
			pressed[i] = now[i] && !state.held[i];
			if(pressed[i])
				state.repeatAt[i] = time + REPEAT_DELAY;
			else if(now[i] && (i == IN_Up || i == IN_Down) && time >= state.repeatAt[i])
			{
				// Holding up or down scrolls through the letters.
				pressed[i] = true;
				state.repeatAt[i] = time + REPEAT_RATE;
			}
			state.held[i] = now[i];
		}
	}

	static void DrawCentered(const SplitScreen::View &view, FFont *font, int color, int y, int s, const char *str)
	{
		SplitScreen::DrawString(view, font, color, view.x + (view.w - SplitScreen::StringWidth(view, font, s, str))/2, y, s, str);
	}

	static void Draw(const char *title, const FString &line1, const FString &line2, const int (&letters)[INITIALS_LENGTH], unsigned int cursor, int secondsLeft)
	{
		const int s = MAX<int>(1, MIN<int>(screenWidth/320, screenHeight/200));
		SplitScreen::View box;
		box.w = 224*s;
		box.h = 134*s;
		box.x = (screenWidth - box.w)/2;
		box.y = (screenHeight - box.h)/2;
		box.player = -1;

		const int border = ColorMatcher.Pick(252, 200, 0);
		const int background = ColorMatcher.Pick(20, 20, 40);

		screen->Lock(false);
		screen->Clear(box.x - s, box.y - s, box.x + box.w + s, box.y + box.h + s, border, GPalette.BaseColors[border]);
		screen->Clear(box.x, box.y, box.x + box.w, box.y + box.h, background, GPalette.BaseColors[background]);

		int y = box.y + 6*s;
		DrawCentered(box, BigFont, CR_GOLD, y, s, title);
		y += BigFont->GetHeight()*s + 4*s;

		FString line;
		DrawCentered(box, SmallFont, CR_WHITE, y, s, line1);
		y += SmallFont->GetHeight()*s + 2*s;
		DrawCentered(box, SmallFont, CR_GOLD, y, s, line2);
		y += SmallFont->GetHeight()*s + 6*s;

		DrawCentered(box, SmallFont, CR_GRAY, y, s, "ENTER YOUR INITIALS");
		y += SmallFont->GetHeight()*s + 6*s;

		// The letters, spaced evenly, the one being changed blinking and
		// underlined.
		const bool blinkOn = (SDL_GetTicks()/250) & 1;
		const int cell = 20*s;
		const int x0 = box.x + (box.w - cell*INITIALS_LENGTH)/2;
		for(unsigned int i = 0;i < INITIALS_LENGTH;++i)
		{
			char str[2] = { InitialsLetters[letters[i]], 0 };
			const int w = SplitScreen::StringWidth(box, BigFont, s, str);
			const int x = x0 + cell*i + (cell - w)/2;
			SplitScreen::DrawString(box, BigFont, i == cursor && blinkOn ? CR_GOLD : CR_WHITE, x, y, s, str);
			if(i == cursor)
			{
				const int uy = y + BigFont->GetHeight()*s + s;
				screen->Clear(x0 + cell*i + 3*s, uy, x0 + cell*(i+1) - 3*s, uy + s, border, GPalette.BaseColors[border]);
			}
		}
		y += BigFont->GetHeight()*s + 8*s;

		DrawCentered(box, SmallFont, CR_GRAY, y, s, "UP/DOWN LETTER  LEFT/RIGHT MOVE");
		y += SmallFont->GetHeight()*s + 2*s;
		line.Format("FIRE NEXT/ACCEPT  (%d)", secondsLeft);
		DrawCentered(box, SmallFont, CR_GRAY, y, s, line);

		screen->Unlock();
		VH_UpdateScreen();
	}

	// Asks the players who just set the record for their initials.  Any
	// joined panel can enter them; the keyboard can type them.  Times out so
	// an unattended cabinet doesn't hang here.
	static FString Enter(const char *title, const FString &line1, const FString &line2, unsigned int players)
	{
		int letters[INITIALS_LENGTH];
		for(unsigned int i = 0;i < INITIALS_LENGTH;++i)
		{
			const char c = i < LastInitials.Len() ? toupper(LastInitials[i]) : 'A';
			const char *found = strchr(InitialsLetters, c);
			letters[i] = found && c ? (int)(found - InitialsLetters) : 0;
		}

		const unsigned int numPanels = clamp<unsigned int>(players, 1, MAXLOCALPLAYERS);
		PanelState panels[MAXLOCALPLAYERS];
		memset(panels, 0, sizeof(panels));

		// Whatever was held as the level ended doesn't count.
		IN_ProcessEvents();
		for(unsigned int i = 0;i < numPanels;++i)
		{
			bool pressed[NUM_INPUTS];
			Read(PlayerPanel[i], panels[i], pressed);
		}
		IN_ClearKeysDown();

		const uint32_t start = SDL_GetTicks();
		unsigned int cursor = 0;
		bool done = false;
		while(!done)
		{
			IN_ProcessEvents();

			const int secondsLeft = INITIALS_TIMEOUT - (int)((SDL_GetTicks() - start)/1000);
			if(secondsLeft <= 0 || Arcade::IdleExpired())
				break;

			// Every joined panel, through its own bindings...
			bool pressed[NUM_INPUTS] = { false };
			for(unsigned int i = 0;i < numPanels;++i)
			{
				bool panelPressed[NUM_INPUTS];
				Read(PlayerPanel[i], panels[i], panelPressed);
				for(unsigned int in = 0;in < NUM_INPUTS;++in)
					pressed[in] |= panelPressed[in];
			}

			// ...and the keyboard's arrows, enter, escape and backspace,
			// whatever the panels are bound to.  A key that's also a panel
			// binding counts once.
			const ScanCode scan = LastScan;
			LastScan = 0;
			LastASCII = 0;
			switch(scan)
			{
				case sc_UpArrow: pressed[IN_Up] = true; break;
				case sc_DownArrow: pressed[IN_Down] = true; break;
				case sc_LeftArrow: case sc_BackSpace: pressed[IN_Left] = true; break;
				case sc_RightArrow: pressed[IN_Right] = true; break;
				case sc_Enter: case sc_Escape: pressed[IN_Use] = true; break;
				default: break;
			}

			// Arcade style, as DoomLegacyArcade: up/down change the letter,
			// left backs up a letter, right moves on, fire moves on and
			// accepts off the last letter.
			if(pressed[IN_Up])
				letters[cursor] = (letters[cursor] + 1) % NUM_INITIALS_LETTERS;
			if(pressed[IN_Down])
				letters[cursor] = (letters[cursor] + NUM_INITIALS_LETTERS - 1) % NUM_INITIALS_LETTERS;
			if(pressed[IN_Left] && cursor > 0)
				--cursor;
			if(pressed[IN_Right] && cursor + 1 < INITIALS_LENGTH)
				++cursor;
			if(pressed[IN_Fire])
			{
				if(cursor + 1 < INITIALS_LENGTH)
					++cursor;
				else
					done = true;
			}
			// Use accepts what's showing; the record is already won, so
			// backing out would only lose the name.
			if(pressed[IN_Use])
				done = true;
			if(done)
				break;

			Draw(title, line1, line2, letters, cursor, secondsLeft);
			SDL_Delay(10);
		}

		IN_ClearKeysDown();

		FString initials;
		for(unsigned int i = 0;i < INITIALS_LENGTH;++i)
			initials += InitialsLetters[letters[i]];
		LastInitials = initials;
		return initials;
	}
}

// Replaces the world with a snapshot, the way loading a savegame does.
static void LoadSnapshot(FCompressedMemFile &snapshot, unsigned long long saveVersion)
{
	loadedgame = true;
	SetupGameLevel();
	{
		GameSave::SaveVersion = saveVersion;
		snapshot.Reopen();
		FArchive arc(snapshot);
		GameSave::SerializeSnapshot(arc);
		GameSave::SaveVersion = GetSaveVersion();
	}
	loadedgame = false;

	// The snapshot is taken just after SetupGameLevel reset these.
	Coop::NewLevel();
	Deathmatch::NewMatch();
}

//------------------------------------------------------------------------------
// Records board
//
// demos/records.txt, one entry per line, every game's together:
//
//   <game> <map> <category> <skill> <tics> <initials> <date...>
//
// The category is its file name word (speed, max, archaeologist), the skill
// its index and the time in 70Hz tics.  At most BOARD_DEPTH entries are kept
// per game, map, category and skill.  When the file doesn't exist it's made
// from the record demos, so records set before the board existed carry over.

struct StoredEntry
{
	FString game;
	FString map;
	int category;
	unsigned int skill;
	DWORD tics;
	FString initials;
	FString date;
};

static TArray<StoredEntry> Board;
static bool BoardLoaded = false;

static FString BoardPath()
{
	return DemoDirectory() + PATH_SEPARATOR "records.txt";
}

static bool SameBoard(const StoredEntry &e, const FString &game, const FString &map, int category, unsigned int skill)
{
	return e.category == category && e.skill == skill &&
		e.map.CompareNoCase(map) == 0 && e.game.CompareNoCase(SafeFileName(game)) == 0;
}

// One board's entries, best first.  Ties keep the order they were set in,
// so whoever got the time first keeps the higher place.
static void CollectBoard(const FString &game, const FString &map, int category, unsigned int skill, TArray<unsigned int> &out)
{
	out.Clear();
	for(unsigned int i = 0;i < Board.Size();++i)
	{
		if(!SameBoard(Board[i], game, map, category, skill))
			continue;

		unsigned int at = out.Size();
		while(at > 0 && Board[out[at-1]].tics > Board[i].tics)
			--at;
		out.Insert(at, i);
	}
}

static void SaveBoard()
{
	FILE *f = File(BoardPath()).open("w");
	if(!f)
	{
		Printf("Demo: could not write %s\n", BoardPath().GetChars());
		return;
	}
	for(unsigned int i = 0;i < Board.Size();++i)
	{
		const StoredEntry &e = Board[i];
		fprintf(f, "%s %s %s %u %u %s %s\n", SafeFileName(e.game).GetChars(), SafeFileName(e.map).GetChars(),
			CategoryFiles[e.category], e.skill, (unsigned int)e.tics,
			e.initials.IsEmpty() ? "---" : SafeFileName(e.initials).GetChars(), e.date.GetChars());
	}
	fclose(f);
}

static void BoardInsert(const FString &game, const FString &map, int category, unsigned int skill, DWORD tics, const FString &initials, const FString &date)
{
	StoredEntry e;
	e.game = SafeFileName(game);  // As it is in the file
	e.map = map;
	e.map.ToUpper();
	e.category = category;
	e.skill = skill;
	e.tics = tics;
	e.initials = initials;
	e.date = date;
	Board.Push(e);

	// Drop whoever fell off the bottom, highest index first so the indices
	// still to go stay put.
	TArray<unsigned int> entries;
	CollectBoard(game, e.map, category, skill, entries);
	while(entries.Size() > BOARD_DEPTH)
	{
		unsigned int worst = BOARD_DEPTH;
		for(unsigned int i = BOARD_DEPTH;i < entries.Size();++i)
		{
			if(entries[i] > entries[worst])
				worst = i;
		}
		Board.Delete(entries[worst]);
		CollectBoard(game, e.map, category, skill, entries);
	}
}

static void SeedBoardFromDemos()
{
	const File dir(DemoDirectory());
	for(unsigned int i = 0;i < dir.getFileList().Size();++i)
	{
		const FString &name = dir.getFileList()[i];
		if(name.Len() <= 4 || name.Right(4).CompareNoCase(".wdm") != 0)
			continue;

		DemoHeader h;
		if(!ReadDemo(dir.getPath() + PATH_SEPARATOR + name, h, NULL, NULL))
			continue;
		BoardInsert(h.game, h.map, h.category, h.skill, h.timeTics, h.initials, h.date);
	}
	if(Board.Size() > 0)
		Printf("Demo: started the records board from %u record demos\n", Board.Size());
}

static void LoadBoard()
{
	if(BoardLoaded)
		return;
	BoardLoaded = true;
	Board.Clear();

	FILE *f = File(BoardPath()).open("r");
	if(!f)
	{
		SeedBoardFromDemos();
		if(Board.Size() > 0)
			SaveBoard();
		return;
	}

	char line[512];
	while(fgets(line, sizeof(line), f))
	{
		char game[128], map[64], category[64], initials[16];
		unsigned int skill, tics;
		int dateStart = 0;
		if(sscanf(line, "%127s %63s %63s %u %u %15s %n", game, map, category, &skill, &tics, initials, &dateStart) < 6)
			continue;

		int cat = -1;
		for(int c = 0;c < NUM_CATEGORIES;++c)
		{
			if(stricmp(category, CategoryFiles[c]) == 0)
				cat = c;
		}
		if(cat < 0)
			continue;

		FString date = dateStart > 0 ? FString(line + dateStart) : FString();
		date.StripRight();
		BoardInsert(game, map, cat, skill, tics, strcmp(initials, "---") == 0 ? "" : initials, date);
	}
	fclose(f);
}

// Where a time would place on the loaded game's board: 0 is a new best,
// BOARD_DEPTH or more is off the board.
static unsigned int BoardRank(const FString &map, int category, unsigned int skill, DWORD tics)
{
	LoadBoard();
	TArray<unsigned int> entries;
	CollectBoard(CurrentGame(), map, category, skill, entries);
	unsigned int rank = 0;
	while(rank < entries.Size() && Board[entries[rank]].tics <= tics)
		++rank;
	return rank;
}

unsigned int GetBoard(const FString &mapname, int category, unsigned int skill, BoardEntry (&entries)[BOARD_DEPTH])
{
	if(category < 0 || category >= NUM_CATEGORIES)
		return 0;

	LoadBoard();
	FString map = mapname;
	map.ToUpper();
	TArray<unsigned int> found;
	CollectBoard(CurrentGame(), map, category, skill, found);

	const unsigned int count = MIN<unsigned int>(found.Size(), BOARD_DEPTH);
	for(unsigned int i = 0;i < count;++i)
	{
		const StoredEntry &e = Board[found[i]];
		entries[i].initials = e.initials.IsEmpty() ? FString("---") : e.initials;
		entries[i].time = FormatTime(e.tics);
		entries[i].tics = e.tics;
	}
	return count;
}

TArray<FString> MapsWithRecords()
{
	LoadBoard();
	const FString game = SafeFileName(CurrentGame());
	TArray<FString> maps;
	for(unsigned int i = 0;i < LevelInfo::GetNumLevels();++i)
	{
		FString map = LevelInfo::GetLevel(i).MapName;
		map.ToUpper();
		bool have = false;
		for(unsigned int j = 0;j < Board.Size() && !have;++j)
			have = Board[j].map.CompareNoCase(map) == 0 && Board[j].game.CompareNoCase(game) == 0;
		for(unsigned int j = 0;j < maps.Size() && have;++j)
			have = maps[j].CompareNoCase(map) != 0;
		if(have && GameMap::CheckMapExists(map))
			maps.Push(map);
	}
	return maps;
}

FString LevelLabel(unsigned int levelIndex)
{
	const LevelInfo &level = LevelInfo::GetLevel(levelIndex);
	FString label = level.MapName;
	const FString name = level.GetMapInfoName();
	if(name.IsNotEmpty())
		label.AppendFormat(" - %s", name.GetChars());
	else if(level.FloorNumber.IsNotEmpty())
	{
		// Which episode the level is in, for maps that have no title of
		// their own ("MAP11 - E2 Floor 1"): the one starting latest at or
		// before it.
		int episode = -1, episodeStart = -1;
		for(unsigned int e = 0;e < EpisodeInfo::GetNumEpisodes();++e)
		{
			for(unsigned int i = 0;i <= levelIndex;++i)
			{
				if((int)i > episodeStart &&
					EpisodeInfo::GetEpisode(e).StartMap.CompareNoCase(LevelInfo::GetLevel(i).MapName) == 0)
				{
					episode = e;
					episodeStart = i;
				}
			}
		}
		if(episode >= 0 && EpisodeInfo::GetNumEpisodes() > 1)
			label.AppendFormat(" - E%d Floor %s", episode+1, level.FloorNumber.GetChars());
		else
			label.AppendFormat(" - Floor %s", level.FloorNumber.GetChars());
	}
	return label;
}

static FString MapLabel(const FString &map)
{
	for(unsigned int i = 0;i < LevelInfo::GetNumLevels();++i)
	{
		if(stricmp(LevelInfo::GetLevel(i).MapName, map) == 0)
			return LevelLabel(i);
	}
	return map;
}

static void PrintCentered(FFont *font, const char *str, int y, EColorRange color)
{
	word w, h;
	VW_MeasurePropString(font, str, w, h);
	PrintX = 160 - w/2;
	PrintY = y;
	US_Print(font, str, color);
}

void DrawRecordsPage(const FString &mapname, unsigned int page, unsigned int pages)
{
	FString map = mapname;
	map.ToUpper();

	ClearMScreen();
	DrawStripes(10);
	WindowX = 0;
	WindowW = 320;
	PrintCentered(BigFont, "BEST TIMES", 15, gameinfo.FontColors[GameInfo::MENU_TITLE]);

	const int lineH = SmallFont->GetHeight();
	PrintCentered(SmallFont, MapLabel(map), 36, gameinfo.FontColors[GameInfo::MENU_TITLE]);

	// A column for the skill, then one per category.
	static const int COL_X = 56, COL_W = 88;
	int y = 36 + lineH + 1;
	for(int cat = 0;cat < NUM_CATEGORIES;++cat)
	{
		const char *name = CategoryNames[cat];
		word w, h;
		VW_MeasurePropString(SmallFont, name, w, h);
		if(w > COL_W - 4)
			name = "ARCHAEOL.";
		PrintX = COL_X + cat*COL_W;
		PrintY = y;
		US_Print(SmallFont, name, gameinfo.FontColors[GameInfo::HIGHSCORES]);
	}
	y += lineH + 2;

	// A box per skill, with as many places as fit above the footer.
	const unsigned int numSkills = MAX<unsigned int>(1, SkillInfo::GetNumSkills());
	const int bottom = pages > 0 ? 186 : 196;
	const int groupGap = 2;
	const int perGroup = (bottom - y)/(int)numSkills;
	// The font's line height has a little air in it, so squeeze the rows
	// up to 2 pixels before giving up a place.
	int rowH = lineH;
	while(rowH > lineH - 2 && (perGroup - groupGap - 2)/rowH < BOARD_DEPTH)
		--rowH;
	const unsigned int rows = clamp<int>((perGroup - groupGap - 2)/rowH, 1, BOARD_DEPTH);
	const int groupH = rows*rowH + 2;

	for(unsigned int skill = 0;skill < numSkills;++skill)
	{
		const int gy = y + skill*(groupH + groupGap);
		DrawWindow(4, gy, 312, groupH, BKGDCOLOR);

		PrintX = 10;
		PrintY = gy + 1;
		US_Print(SmallFont, SkillAbbreviation(skill), gameinfo.FontColors[GameInfo::MENU_TITLE]);

		for(int cat = 0;cat < NUM_CATEGORIES;++cat)
		{
			BoardEntry entries[BOARD_DEPTH];
			const unsigned int count = GetBoard(map, cat, skill, entries);
			for(unsigned int r = 0;r < rows;++r)
			{
				PrintX = COL_X + cat*COL_W;
				PrintY = gy + 1 + r*rowH;
				if(r < count)
				{
					FString cell;
					cell.Format("%s %s", entries[r].initials.GetChars(), entries[r].time.GetChars());
					US_Print(SmallFont, cell, gameinfo.FontColors[r == 0 ? GameInfo::MENU_HIGHLIGHTSELECTION : GameInfo::MENU_SELECTION]);
				}
				else
					US_Print(SmallFont, "---", gameinfo.FontColors[GameInfo::MENU_DISABLED]);
			}
		}
	}

	if(pages > 0)
	{
		FString footer;
		footer.Format("<  %u OF %u  >", page, pages);
		PrintCentered(SmallFont, footer, 189, gameinfo.FontColors[GameInfo::MENU_TITLE]);
	}
	Arcade::DrawDevModeTag();
	VW_UpdateScreen();
}

bool ShowAttractRecords()
{
	const TArray<FString> maps = MapsWithRecords();
	if(maps.Size() == 0)
		return true;

	static unsigned int next = 0;
	VW_FadeOut();
	DrawRecordsPage(maps[next++ % maps.Size()]);
	VW_FadeIn();
	const bool pressed = IN_UserInput(TICRATE*8, ACK_Any);
	VW_FadeOut();
	return !pressed;
}

FString EnterInitials(const char *title, const FString &line1, const FString &line2, unsigned int numPanels)
{
	return Initials::Enter(title, line1, line2, numPanels);
}

//------------------------------------------------------------------------------
// Recording

static struct
{
	bool active;
	bool valid;
	bool newFrame;
	unsigned int ticCount;
	unsigned int lastTicPos;
	DemoHeader header;
	FCompressedMemFile *snapshot;
	TArray<BYTE> tics;
} rec = { false, false, false, 0, 0, DemoHeader(), NULL, TArray<BYTE>() };

static void DiscardRecording()
{
	delete rec.snapshot;
	rec.snapshot = NULL;
	rec.tics.Clear();
	rec.active = rec.valid = false;
	demorecord = false;
}

void StartRecording(bool fromSaveGame)
{
	DiscardRecording();

	// A loaded game didn't start the level, and deathmatch has no fast times.
	if(!AutoRecord || fromSaveGame || Net::IsNetGame() || GameRules::IsDeathmatch())
		return;

	DemoHeader &h = rec.header;
	h = DemoHeader();
	h.game = CurrentGame();
	h.mapWad = CurrentMapWad();
	h.map = gamestate.mapname;
	h.map.ToUpper();
	h.mapTitle = levelInfo->GetName(map);
	h.saveVersion = GetSaveVersion();
	h.skill = SkillInfo::GetSkillIndex(*gamestate.difficulty);
	h.numPlayers = Net::InitVars.numPlayers;
	h.gameType = GameRules::Type;
	for(unsigned int i = 0;i < MAXLOCALPLAYERS;++i)
		h.panels[i] = PlayerPanel[i];

	// The world as it is before the first tic, in savegame form.
	GameSave::SaveVersion = GetSaveVersion();
	rec.snapshot = new FCompressedMemFile;
	rec.snapshot->Open();
	{
		FArchive arc(*rec.snapshot);
		GameSave::SerializeSnapshot(arc);
	}

	// Then play on from the snapshot itself rather than the freshly spawned
	// level.  A loaded world isn't quite the same as a spawned one (thinker
	// order, some state timers), and playback can only ever start from a
	// loaded one.
	LoadSnapshot(*rec.snapshot, GetSaveVersion());

	// Fresh RNGs and inputs, so playback can start from exactly here.
	h.rngseed = rngseed = I_MakeRNGSeed();
	FRandom::StaticClearRandom();
	memset(control, 0, sizeof(control));

	rec.active = rec.valid = true;
	rec.newFrame = true;
	rec.ticCount = 0;
	demorecord = true;
}

void InvalidateRecording(const char *reason)
{
	if(rec.active && rec.valid)
	{
		Printf("Demo: not recording this run (%s)\n", reason);
		rec.valid = false;
	}
}

void BeginFrame()
{
	rec.newFrame = true;
}

void RecordTic()
{
	if(!rec.active || !rec.valid)
		return;

	if(rec.ticCount >= MAX_RECORD_TICS)
	{
		InvalidateRecording("too long");
		return;
	}

	rec.lastTicPos = rec.tics.Size();
	PushByte(rec.tics, rec.newFrame ? TIC_NewFrame : 0);
	rec.newFrame = false;

	for(unsigned int i = 0;i < rec.header.numPlayers;++i)
		EncodeCmd(rec.tics, control[i]);
}

void FinishRecording(exit_t how)
{
	if(!rec.active)
		return;

	const bool completed = how == ex_completed || how == ex_secretlevel ||
		how == ex_victorious || how == ex_newmap;
	if(completed && (godmode || noclip || notargetmode || ammocheat))
		InvalidateRecording("cheats on");

	if(completed && rec.valid && rec.ticCount > 0)
	{
		DemoHeader &h = rec.header;
		h.timeTics = gamestate.TimeCount;
		h.numTics = rec.ticCount;

		// Every category this run makes the board in.  A new best also
		// replaces the category's demo.
		int place[NUM_CATEGORIES];
		bool anyBest = false;
		FString categories;
		for(int cat = 0;cat < NUM_CATEGORIES;++cat)
		{
			place[cat] = -1;
			if(!QualifiesFor(cat))
				continue;

			const unsigned int rank = BoardRank(h.map, cat, h.skill, h.timeTics);
			if(rank >= BOARD_DEPTH)
				continue;

			place[cat] = rank;
			anyBest |= rank == 0;
			if(categories.IsNotEmpty())
				categories += "  ";
			categories.AppendFormat("%s #%u", CategoryNames[cat], rank+1);
			Printf("Demo: %s %s #%u on %s, %s\n", SkillAbbreviation(h.skill).GetChars(),
				CategoryNames[cat], rank+1, h.map.GetChars(), FormatTime(h.timeTics).GetChars());
		}

		if(categories.IsNotEmpty())
		{
			FString line;
			line.Format("%s  %s  %s", h.mapTitle.GetChars(), SkillAbbreviation(h.skill).GetChars(),
				FormatTime(h.timeTics).GetChars());
			h.initials = Initials::Enter(anyBest ? "NEW RECORD!" : "TOP TIME!", line, categories, h.numPlayers);

			time_t now = time(NULL);
			char date[32];
			strftime(date, sizeof(date), "%Y-%m-%d %H:%M", localtime(&now));
			h.date = date;

			for(int cat = 0;cat < NUM_CATEGORIES;++cat)
			{
				if(place[cat] < 0)
					continue;
				BoardInsert(h.game, h.map, cat, h.skill, h.timeTics, h.initials, h.date);
				if(place[cat] != 0)
					continue;

				h.category = cat;
				const FString path = DemoPath(h.map, cat, h.skill);
				if(WriteDemo(path, h, *rec.snapshot, rec.tics))
					Printf("Demo: saved %s\n", path.GetChars());
			}
			SaveBoard();
		}
	}

	DiscardRecording();
}

const char *CategoryName(int category)
{
	return category >= 0 && category < NUM_CATEGORIES ? CategoryNames[category] : "";
}

bool FindRecord(const FString &mapname, int category, unsigned int skill, Record &record)
{
	if(category < 0 || category >= NUM_CATEGORIES)
		return false;

	DemoHeader h;
	const FString path = DemoPath(mapname, category, skill);
	if(!ReadDemo(path, h, NULL, NULL) || !MatchesLoadedGame(h) || h.skill != skill)
		return false;

	record.path = path;
	record.initials = h.initials;
	record.time = FormatTime(h.timeTics);
	return true;
}

//------------------------------------------------------------------------------
// Playback

static struct
{
	DemoHeader header;
	TArray<BYTE> tics;
	unsigned int pos;
	unsigned int ticCount;
	bool pendingSync;
	DWORD expectedSync;
	bool desynced;
} play = { DemoHeader(), TArray<BYTE>(), 0, 0, false, 0, false };

static unsigned int TicSize(BYTE flags)
{
	return 1 + play.header.numPlayers*CMD_SIZE + ((flags & TIC_Sync) ? 4 : 0);
}

unsigned int PlaybackFrameTics()
{
	unsigned int pos = play.pos, n = 0;
	while(pos < play.tics.Size())
	{
		const BYTE flags = play.tics[pos];
		if(n > 0 && (flags & TIC_NewFrame))
			break;
		pos += TicSize(flags);
		++n;
	}
	return n;
}

static void Desync(const char *why)
{
	if(!play.desynced)
	{
		Printf("Demo: out of sync at tic %u of %u (%s)\n", play.ticCount, play.header.numTics, why);
		play.desynced = true;
	}
	playstate = ex_abort;
}

void ReadTic()
{
	if(play.pos >= play.tics.Size() || play.pos + TicSize(play.tics[play.pos]) > play.tics.Size())
	{
		// The level should have ended on the last tic.
		if(playstate == ex_stillplaying)
			Desync("level didn't end");
		return;
	}

	const BYTE *in = &play.tics[play.pos];
	const BYTE flags = *in++;
	for(unsigned int i = 0;i < play.header.numPlayers;++i, in += CMD_SIZE)
		DecodeCmd(in, control[i]);

	if(flags & TIC_Sync)
	{
		play.expectedSync = ReadLong(in);
		play.pendingSync = true;
	}
	play.pos += TicSize(flags);
}

void AfterTic()
{
	if(demoplayback)
	{
		++play.ticCount;
		if(play.pendingSync)
		{
			play.pendingSync = false;
			if(SyncValue() != play.expectedSync)
				Desync("state differs");
		}
	}
	else if(rec.active && rec.valid)
	{
		++rec.ticCount;
		if(rec.ticCount % SYNC_INTERVAL == 0)
		{
			rec.tics[rec.lastTicPos] |= TIC_Sync;
			PushLong(rec.tics, SyncValue());
		}
	}
}

void DrawOverlay()
{
	if(!demoplayback)
		return;

	FString line;
	line.Format("%s  %s %s  %s", play.header.mapTitle.GetChars(), CategoryNames[play.header.category],
		FormatTime(play.header.timeTics).GetChars(), SkillAbbreviation(play.header.skill).GetChars());
	if(play.header.initials.IsNotEmpty())
		line.AppendFormat("  %s", play.header.initials.GetChars());

	DrawAttractOverlay(line, play.header.skill);
}

void DrawAttractOverlay(const FString &line, unsigned int skill)
{
	const int s = MAX<int>(1, MIN<int>(screenWidth/320, screenHeight/200));
	SplitScreen::View view = { 0, 0, (int)screenWidth, (int)screenHeight, -1 };

	const int pad = 4*s;
	const FString now = FormatTime(gamestate.TimeCount);

	screen->Lock(false);
	SplitScreen::DrawString(view, SmallFont, CR_GOLD, pad, pad, s, line);

	// The skill's face from the "How tough are you?" menu in the corner,
	// the live timer beside it.
	int timerRight = view.w - 2*pad;
	if(skill < SkillInfo::GetNumSkills())
	{
		const FString &picture = SkillInfo::GetSkill(skill).SkillPicture;
		FTexture *face = picture.IsNotEmpty() ? TexMan(picture) : NULL;
		if(face)
		{
			const int w = face->GetScaledWidth()*s;
			const int h = face->GetScaledHeight()*s;
			const int x = view.w - pad - w;
			screen->DrawTexture(face, x, pad,
				DTA_DestWidth, w,
				DTA_DestHeight, h,
				TAG_DONE);
			timerRight = x - pad;
		}
	}
	// Digits in fixed width cells, so the timer doesn't jitter as it runs.
	SplitScreen::DrawMonoString(view, SmallFont, CR_WHITE,
		timerRight - SplitScreen::MonoStringWidth(view, SmallFont, s, now), pad, s, now);

	// Blink an invitation to play.
	if((SDL_GetTicks()/600) & 1)
	{
		static const char *const press = "PRESS ANY BUTTON";
		SplitScreen::DrawString(view, SmallFont, CR_WHITE,
			(view.w - SplitScreen::StringWidth(view, SmallFont, s, press))/2,
			pad + SmallFont->GetHeight()*s*3/2, s, press);
	}
	Arcade::DrawDevModeTag();
	screen->Unlock();
}

bool PlayFile(const FString &path)
{
	FCompressedMemFile snapshot;
	play.header = DemoHeader();
	if(!ReadDemo(path, play.header, &snapshot, &play.tics))
	{
		Printf("Demo: could not read %s\n", path.GetChars());
		return true;
	}
	if(!MatchesLoadedGame(play.header))
	{
		Printf("Demo: %s is for different game data\n", path.GetChars());
		return true;
	}

	Printf("Demo: playing %s (%s %s %s, %s by %s)\n", path.GetChars(), play.header.mapTitle.GetChars(),
		SkillAbbreviation(play.header.skill).GetChars(), CategoryNames[play.header.category], FormatTime(play.header.timeTics).GetChars(), play.header.initials.GetChars());

	// Who played, under which rules.
	const unsigned int oldNumPlayers = Net::InitVars.numPlayers;
	const EGameType oldType = GameRules::Type;
	unsigned int oldPanels[MAXLOCALPLAYERS];
	memcpy(oldPanels, PlayerPanel, sizeof(oldPanels));

	Net::InitVars.numPlayers = play.header.numPlayers;
	GameRules::Type = (EGameType)play.header.gameType;
	for(unsigned int i = 0;i < MAXLOCALPLAYERS;++i)
		PlayerPanel[i] = play.header.panels[i] % MAXLOCALPLAYERS;

	VW_FadeOut();

	strncpy(gamestate.mapname, play.header.map, 8);
	gamestate.mapname[8] = 0;
	// The level's spawn points are filtered by skill before the snapshot
	// restores it, and nothing has set one yet if this is the first thing
	// played since the game started.
	if(play.header.skill < SkillInfo::GetNumSkills())
		gamestate.difficulty = &SkillInfo::GetSkill(play.header.skill);
	LoadSnapshot(snapshot, play.header.saveVersion);

	rngseed = play.header.rngseed;
	FRandom::StaticClearRandom();
	memset(control, 0, sizeof(control));
	Paused = 0;

	play.pos = 0;
	play.ticCount = 0;
	play.pendingSync = false;
	play.desynced = false;

	StartMusic();
	DrawPlayScreen();

	ingame = true;
	demoplayback = true;
	PlayLoop();
	demoplayback = false;
	ingame = false;

	const bool viewerPressed = playstate == ex_abort && !play.desynced;
	if(!play.desynced && !viewerPressed)
		Printf("Demo: finished in sync after %u tics\n", play.ticCount);

	StopMusic();
	VW_FadeOut();
	VL_ReadPalette(gameinfo.GamePalette);

	Net::InitVars.numPlayers = oldNumPlayers;
	GameRules::Type = oldType;
	memcpy(PlayerPanel, oldPanels, sizeof(oldPanels));
	play.tics.Clear();

	IN_ClearKeysDown();
	return !viewerPressed;
}

// The record demos for the loaded game, in name order.
static TArray<FString> AttractDemos()
{
	const FString prefix = SafeFileName(CurrentGame()) + "_";
	const File dir(DemoDirectory());
	TArray<FString> demos;
	for(unsigned int i = 0;i < dir.getFileList().Size();++i)
	{
		const FString &name = dir.getFileList()[i];
		if(name.Len() > 4 && name.IndexOf(prefix) == 0 && name.Right(4).CompareNoCase(".wdm") == 0)
			demos.Push(dir.getPath() + PATH_SEPARATOR + name);
	}
	for(unsigned int i = 1;i < demos.Size();++i)
	{
		for(unsigned int j = i;j > 0 && demos[j].CompareNoCase(demos[j-1]) < 0;--j)
		{
			const FString tmp = demos[j];
			demos[j] = demos[j-1];
			demos[j-1] = tmp;
		}
	}
	return demos;
}

bool HasAttractDemos()
{
	return AttractPlayback && AttractDemos().Size() > 0;
}

bool PlayNextAttract()
{
	if(!AttractPlayback)
		return true;

	TArray<FString> demos = AttractDemos();
	if(demos.Size() == 0)
		return true;

	static unsigned int next = 0;
	return PlayFile(demos[next++ % demos.Size()]);
}

}
