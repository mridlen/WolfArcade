/*
** g_demo.h
**
** [WolfArcade] Demo recording and playback.  Every local level run is
** recorded in memory; a run that beats the stored time for its map is saved
** (with the player's initials) and played back during attract mode.
**
** A demo is a snapshot of the world taken just before the level's first tic
** (the same snapshot a savegame holds), the RNG seed, and every player's
** input for every tic that ran, grouped into the frames they ran in.
**
** Copyright 2026 Mark Ridlen.  Licensed under the same terms as ECWolf
** (see docs/copyright).
*/

#ifndef __G_DEMO_H__
#define __G_DEMO_H__

#include "wl_def.h"

#include "zstring.h"

namespace Demo
{
	extern bool AutoRecord;		// Save record runs (config: DemoAutoRecord)
	extern bool AttractPlayback;	// Play demos in attract mode (config: DemoAttract)

	void ReadConfig();
	void WriteConfig();
	// The next initials entry starts at AAA (boot, idle timeout).  Within a
	// session it starts at whatever was entered last.
	void ResetInitials();

	// Recording, driven by GameLoop/PlayLoop.
	void StartRecording(bool fromSaveGame);
	void InvalidateRecording(const char *reason);
	void BeginFrame();
	void RecordTic();
	void AfterTic();
	void FinishRecording(exit_t how);

	// Playback, driven by PlayLoop/PollControls/ProcessEvents.
	unsigned int PlaybackFrameTics();
	void ReadTic();
	void DrawOverlay();
	// The banner over attract mode play: a line of text, the skill's face,
	// the level timer and "PRESS ANY BUTTON".  Shared with AutoWolf.
	void DrawAttractOverlay(const FString &line, unsigned int skill);

	// Each map keeps a record (and its demo) per category and skill.
	enum ECategory
	{
		CAT_Speed,			// Fastest finish
		CAT_Max,			// Fastest finish with every kill and secret
		CAT_Archaeologist,	// Fastest finish with every treasure

		NUM_CATEGORIES
	};

	struct Record
	{
		FString path;
		FString initials;
		FString time;
	};

	const char *CategoryName(int category);
	FString SkillAbbreviation(unsigned int skill);	// CIPD, DHM, BEO, IADE...
	// The record's demo, if there is one.
	bool FindRecord(const FString &mapname, int category, unsigned int skill, Record &record);

	// The records board: the best BOARD_DEPTH times on each map, for each
	// category and skill, with initials (demos/records.txt).  Only the best
	// of each keeps its demo.
	enum { BOARD_DEPTH = 3 };
	struct BoardEntry
	{
		FString initials;
		FString time;
		DWORD tics;
	};
	// The loaded game's board for one map, category and skill, best first.
	// Returns how many entries there are (up to BOARD_DEPTH).
	unsigned int GetBoard(const FString &mapname, int category, unsigned int skill, BoardEntry (&entries)[BOARD_DEPTH]);
	// The loaded game's maps that have any times, in level order.
	TArray<FString> MapsWithRecords();
	// "MAP01 - E1 Floor 1" and the like, for a level in MAPINFO order.
	FString LevelLabel(unsigned int levelIndex);
	// A full screen page of one map's board, every skill and category.  With
	// pages, a "< 2 OF 9 >" footer for browsing.
	void DrawRecordsPage(const FString &mapname, unsigned int page = 0, unsigned int pages = 0);
	// Attract mode: the next map's board for a few seconds.  Returns false
	// if the viewer pressed something.
	bool ShowAttractRecords();

	// Arcade style initials entry over whatever is on screen, by the first
	// numPanels players' control panels (or the keyboard).  Times out.
	FString EnterInitials(const char *title, const FString &line1, const FString &line2, unsigned int numPanels);

	// Plays a demo file. Returns false if the viewer pressed something.
	bool PlayFile(const FString &path);
	// Plays the next stored record demo for the loaded game, if any.
	// Returns false if the viewer pressed something.
	bool PlayNextAttract();
	// Whether attract mode has any record demos to show.
	bool HasAttractDemos();
}

#endif
