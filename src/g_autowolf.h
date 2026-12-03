/*
** g_autowolf.h
**
** [WolfArcade] AutoWolf in attract mode.  Between the record demos, a bot
** plays a level by itself with "AutoWolf - MAPxx" across the top of the
** screen, until somebody presses something.
**
** The bot is a port of AutoWolf (Automatic Wolfenstein) by Ioan Chera,
** https://sourceforge.net/projects/autowolf/
**
** Copyright (C) 2013 Ioan Chera
** Copyright 2026 Mark Ridlen
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
*/

#ifndef __G_AUTOWOLF_H__
#define __G_AUTOWOLF_H__

#include "wl_def.h"

struct TicCmd_t;

namespace AutoWolf
{
#ifdef USE_GPL
	extern bool AttractEnabled;	// Bot runs in attract mode (config: AutoWolfAttract)
	extern bool Active;			// The bot is playing right now
	extern unsigned int TimeLimit;	// Minutes a run may last, 0 for no limit (config: AutoWolfTimeLimit)
	enum { MAX_TIME_LIMIT = 15 };

	void ReadConfig();
	void WriteConfig();

	// Plays the next map with the bot, or the one given.  Returns false if
	// the viewer pressed something.
	bool PlayAttract(const char *mapname = NULL);

	// Driven by PollControls/PlayFrame while Active.
	void Think(TicCmd_t &cmd);
	void DrawOverlay();
#else
	// AutoWolf is GPL code, left out of non-GPL builds.
	const bool AttractEnabled = false;
	const bool Active = false;

	inline void ReadConfig() {}
	inline void WriteConfig() {}
	inline bool PlayAttract(const char * = NULL) { return true; }
	inline void Think(TicCmd_t &) {}
	inline void DrawOverlay() {}
#endif
}

#endif
