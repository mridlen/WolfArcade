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

class FString;

namespace Demo
{
	extern bool AutoRecord;		// Save record runs (config: DemoAutoRecord)
	extern bool AttractPlayback;	// Play demos in attract mode (config: DemoAttract)

	void ReadConfig();
	void WriteConfig();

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

	// Plays a demo file. Returns false if the viewer pressed something.
	bool PlayFile(const FString &path);
	// Plays the next stored record demo for the loaded game, if any.
	// Returns false if the viewer pressed something.
	bool PlayNextAttract();
}

#endif
