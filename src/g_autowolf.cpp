/*
** g_autowolf.cpp
**
** [WolfArcade] AutoWolf in attract mode.  Between the record demos, a bot
** plays a level by itself with "AutoWolf - MAPxx" across the top of the
** screen, until somebody presses something, it finishes or dies, or its
** time is up.
**
** The bot is a port of AutoWolf (Automatic Wolfenstein) by Ioan Chera,
** https://sourceforge.net/projects/autowolf/ , from the Wolf4SDL based
** sources ioan_bot.cpp, PathArray.cpp and ioan_bas.cpp.  The decision making
** is AutoWolf's: an A* search to the nearest thing worth having (unexplored
** floor, wanted items, known enemies, secrets, then the exits), the combat
** AI with its crossfire avoidance and retreats, and its strafing walk.  What
** changed is everything it looks at: ECWolf has map spots, triggers and
** DECORATE actors where Wolf4SDL had tilemap, actorat and object numbers.
**
** Left out: the pushwall puzzle solver (ioan_secret.cpp; simple pushwalls
** are still found), heard sounds, and the per-map memory AutoWolf keeps
** between sessions, so every run explores its map afresh.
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
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*/

#include <climits>
#include <cmath>
#include <ctime>
#include <map>
#include <set>
#include <vector>

#include "wl_def.h"
#include "g_autowolf.h"
#include "actor.h"
#include "config.h"
#include "g_demo.h"
#include "g_mapinfo.h"
#include "g_playersetup.h"
#include "g_rules.h"
#include "gamemap.h"
#include "g_shared/a_inventory.h"
#include "g_shared/a_keys.h"
#include "g_shared/a_playerpawn.h"
#include "id_ca.h"
#include "id_in.h"
#include "id_us.h"
#include "id_sd.h"
#include "id_vl.h"
#include "lnspec.h"
#include "thingdef/thingdef.h"
#include "weaponslots.h"
#include "wl_agent.h"
#include "wl_draw.h"
#include "wl_game.h"
#include "wl_main.h"
#include "wl_net.h"
#include "wl_play.h"
#include "wl_state.h"

void FinishTravel();

namespace AutoWolf
{

bool AttractEnabled = true;
bool Active = false;
unsigned int TimeLimit = 3;

void ReadConfig()
{
	config.CreateSetting("AutoWolfAttract", 1);
	AttractEnabled = config.GetSetting("AutoWolfAttract")->GetInteger() != 0;
	config.CreateSetting("AutoWolfTimeLimit", 3);
	TimeLimit = (unsigned int)clamp<int>(config.GetSetting("AutoWolfTimeLimit")->GetInteger(), 0, MAX_TIME_LIMIT);
}

void WriteConfig()
{
	config.GetSetting("AutoWolfAttract")->SetValue(AttractEnabled);
	config.GetSetting("AutoWolfTimeLimit")->SetValue((int)TimeLimit);
}

namespace
{

const unsigned int STUCK_TIME_LIMIT = TICRATE*20;	// Same tile this long ends the run
const unsigned int GOAL_GIVE_UP = TICRATE*3;		// Standing on an item it can't take

//------------------------------------------------------------------------------
// Small helpers (AutoWolf's Basic namespace)

// AutoWolf keeps its own random numbers so the game's are left alone.
class Random
{
public:
	Random() : state(1) {}
	void Seed(unsigned int s) { state = s ? s : 1; }
	unsigned int operator()()
	{
		state = state*1103515245u + 12345u;
		return (state >> 8) & 0xffffff;
	}
private:
	unsigned int state;
};

inline int CentreAngle(int whatangle, int centangle)
{
	int dangle = whatangle - centangle;
	while(dangle > 180)
		dangle -= 360;
	while(dangle <= -180)
		dangle += 360;
	return dangle;
}

inline int Degrees(angle_t angle)
{
	return (int)(((uint64_t)angle*360) >> 32) % 360;
}

// Angle in degrees from one point to another: 0 east, 90 north.
inline int DirAngle(fixed fx, fixed fy, fixed tx, fixed ty)
{
	const double ang = atan2(-(double)(ty - fy), (double)(tx - fx));
	int rang = (int)(180.0/M_PI*ang);
	while(rang < 0)
		rang += 360;
	while(rang >= 360)
		rang -= 360;
	return rang;
}

inline int ApproxDist(int dx, int dy)
{
	dx = abs(dx);
	dy = abs(dy);
	if(dx < dy)
		return dx + dy - (dx >> 1);
	return dx + dy - (dy >> 1);
}

inline fixed Major(int t)
{
	return (t << TILESHIFT) + (1 << (TILESHIFT - 1));
}

inline int TileDist(const AActor *a, int tx, int ty)
{
	return MAX(abs((int)a->tilex - tx), abs((int)a->tiley - ty));
}

//------------------------------------------------------------------------------
// The map as the bot sees it

unsigned int mapW = 0, mapH = 0;

std::vector<char> doorTile;			// Has a Door_Open trigger
std::vector<int> doorLock;			// The door's lock number, 0 for none
std::vector<unsigned int> doorSlide;	// Last tic's slide, to tell opening from closing
std::vector<int> doorList;
std::vector<char> blocker;			// A solid decoration stands here
std::vector<std::vector<AInventory *> > items;	// Items lying on each tile

std::vector<AActor *> enemies;		// Living monsters
std::set<AActor *> enemySet;
std::vector<AActor *> missiles;
// [WolfArcade] Things that hurt by touch and can't be shot, like the Pac-Man
// ghosts: keep away from them.
std::vector<AActor *> hazards;
std::vector<char> hazardNear;		// A hazard stands on or next to this tile

const ClassDef *scoreItemClass, *keyGiverClass, *weaponGiverClass, *spearClass;

inline bool InMap(int x, int y)
{
	return x >= 0 && y >= 0 && (unsigned)x < mapW && (unsigned)y < mapH;
}

inline int Index(int x, int y)
{
	return y*mapW + x;
}

inline MapSpot Spot(int x, int y)
{
	return map->GetSpot(x, y, 0);
}

inline bool IsExitAction(unsigned int action)
{
	return action == Specials::Exit_Normal || action == Specials::Exit_Secret ||
		action == Specials::Exit_Victory || action == Specials::Exit_VictorySpin ||
		action == Specials::Teleport_NewMap;
}

inline bool IsPushwallAction(unsigned int action)
{
	return action == Specials::Pushwall_Move || action == Specials::Pushwall_MoveNoStop;
}

inline bool IsDoor(int x, int y)
{
	return InMap(x, y) && doorTile[Index(x, y)];
}

inline unsigned int DoorSlide(MapSpot spot)
{
	return MAX(MAX(spot->slideAmount[0], spot->slideAmount[1]), MAX(spot->slideAmount[2], spot->slideAmount[3]));
}

inline bool DoorOpen(int x, int y)
{
	return DoorSlide(Spot(x, y)) >= 0xffff;
}

// Closed, or closing: worth pressing use on.  Pressing on an opening door
// would shut it again.
inline bool DoorWantsUse(int x, int y)
{
	const unsigned int slide = DoorSlide(Spot(x, y));
	return slide == 0 || slide < doorSlide[Index(x, y)];
}

// A wall, a closed door or a solid decoration: actorat's "not a pointer".
bool SolidNow(int x, int y)
{
	if(!InMap(x, y))
		return true;
	const int i = Index(x, y);
	if(blocker[i])
		return true;
	MapSpot spot = Spot(x, y);
	if(!spot->tile)
		return false;
	return !doorTile[i] || !DoorOpen(x, y);
}

// Never passable: walls (moving pushwalls included) and decorations.
bool Impassable(int x, int y)
{
	if(!InMap(x, y))
		return true;
	const int i = Index(x, y);
	if(blocker[i])
		return true;
	MapSpot spot = Spot(x, y);
	return spot->tile && (!doorTile[i] || spot->pushAmount != 0);
}

bool BlocksSight(int x, int y)
{
	if(!InMap(x, y))
		return true;
	if(!Spot(x, y)->tile)
		return false;
	return !doorTile[Index(x, y)] || !DoorOpen(x, y);
}

// Basic::GenericCheckLine: nothing solid between two points.
bool LineClear(fixed x1, fixed y1, fixed x2, fixed y2)
{
	const int tx1 = x1 >> TILESHIFT, ty1 = y1 >> TILESHIFT;
	const int tx2 = x2 >> TILESHIFT, ty2 = y2 >> TILESHIFT;
	const int64_t dx = (int64_t)x2 - x1, dy = (int64_t)y2 - y1;
	const int steps = (int)(MAX(dx < 0 ? -dx : dx, dy < 0 ? -dy : dy) / (FRACUNIT/8)) + 1;
	for(int i = 1;i < steps;++i)
	{
		const int tx = (int)((x1 + dx*i/steps) >> TILESHIFT);
		const int ty = (int)((y1 + dy*i/steps) >> TILESHIFT);
		if((tx == tx1 && ty == ty1) || (tx == tx2 && ty == ty2))
			continue;
		if(BlocksSight(tx, ty))
			return false;
	}
	return true;
}

// [WolfArcade] Whether the centre line only crosses the given tiles, or
// open ones with nothing the route planner might be steering round.
bool OpenGround(int tx, int ty)
{
	if(!InMap(tx, ty) || SolidNow(tx, ty) || doorTile[Index(tx, ty)] || hazardNear[Index(tx, ty)])
		return false;
	for(unsigned int n = 0;n < enemies.size();++n)
		if(enemies[n]->tilex == tx && enemies[n]->tiley == ty)
			return false;
	return true;
}

bool InCorridor(const std::set<int> &tiles, fixed x1, fixed y1, fixed x2, fixed y2)
{
	const int steps = MAX(abs(x2 - x1), abs(y2 - y1))/(FRACUNIT/8) + 1;
	for(int i = 0;i <= steps;++i)
	{
		const fixed x = x1 + (fixed)((int64_t)(x2 - x1)*i/steps);
		const fixed y = y1 + (fixed)((int64_t)(y2 - y1)*i/steps);
		const int tx = x >> TILESHIFT, ty = y >> TILESHIFT;
		if(!tiles.count(Index(tx, ty)) && !OpenGround(tx, ty))
			return false;
	}
	return true;
}

// [WolfArcade] Room for the player's body along the line, not just its centre.
bool WideClear(fixed x1, fixed y1, fixed x2, fixed y2)
{
	const double dx = FIXED2FLOAT(x2 - x1), dy = FIXED2FLOAT(y2 - y1);
	const double len = sqrt(dx*dx + dy*dy);
	if(len < 0.01)
		return true;
	const fixed ox = (fixed)(-dy/len*FRACUNIT*3/8), oy = (fixed)(dx/len*FRACUNIT*3/8);
	return LineClear(x1, y1, x2, y2) &&
		LineClear(x1 + ox, y1 + oy, x2 + ox, y2 + oy) &&
		LineClear(x1 - ox, y1 - oy, x2 - ox, y2 - oy);
}

APlayerPawn *Pawn()
{
	return players[0].mo;
}

bool IsInFront(int angle, fixed cx, fixed cy, fixed tx, fixed ty)
{
	return abs(CentreAngle(DirAngle(cx, cy, tx, ty), angle)) < 75;
}

// Silent version of the key check doors do.
bool CanOpenLock(int lock)
{
	return lock == 0 || P_HasKeys(Pawn(), lock);
}

// Monsters: a "boss" shrugs off the pistol, so the bot treats it with care.
bool IsBoss(const AActor *enemy)
{
	return enemy->SpawnHealth() >= 300;
}

int ThreatRange(const AActor *enemy)
{
	if(!enemy->MissileState)
		return -1;
	return IsBoss(enemy) ? 24 : 16;
}

// Basic::IsDamaging: firing, or a biter right next to us.
bool IsDamaging(const AActor *enemy, int dist)
{
	if(dist <= 2 && !enemy->MissileState && enemy->MeleeState && (enemy->flags & FL_ATTACKMODE))
		return true;
	if(dist <= ThreatRange(enemy) && enemy->MissileState && enemy->InStateSequence(enemy->MissileState))
		return true;
	return false;
}

bool InPlayersZone(const AActor *enemy)
{
	return map->CheckLink(enemy->GetZone(), Pawn()->GetZone(), true);
}

//------------------------------------------------------------------------------
// Weapons and ammo

// Rank of a weapon: 0 for melee, otherwise its slot.
int WeaponRank(const AWeapon *weapon)
{
	if(!weapon)
		return 0;
	// [WolfArcade] Melee weapons can still name an ammo type (Wolf3D's
	// Knife inherits Clip from WolfWeapon), so go by what it uses.
	if(!weapon->ammotype[0] || weapon->ammouse[0] == 0)
		return 0;
	int slot = 0, index = 0;
	if(players[0].weapons.LocateWeapon(weapon->GetClass(), &slot, &index))
		return MAX(slot, 1);
	return 1;
}

int AmmoOf(AWeapon *weapon)
{
	if(!weapon || !weapon->ammo[0])
		return 0;
	return weapon->ammo[0]->amount;
}

// Ammo as a percentage of what the pouch holds, for the best gun.
int AmmoPercent()
{
	int best = 0;
	for(AInventory *inv = Pawn()->inventory;inv;inv = inv->inventory)
	{
		if(!inv->IsKindOf(NATIVE_CLASS(Weapon)))
			continue;
		AWeapon *weapon = static_cast<AWeapon *>(inv);
		if(weapon->ammo[0] && weapon->ammo[0]->maxamount > 0)
			best = MAX<int>(best, weapon->ammo[0]->amount*100/weapon->ammo[0]->maxamount);
	}
	return best;
}

// Best weapon owned, by rank.
int BestRank()
{
	int best = 0;
	for(AInventory *inv = Pawn()->inventory;inv;inv = inv->inventory)
	{
		if(inv->IsKindOf(NATIVE_CLASS(Weapon)))
			best = MAX(best, WeaponRank(static_cast<AWeapon *>(inv)));
	}
	return best;
}

bool CurrentIsMelee()
{
	return WeaponRank(players[0].ReadyWeapon) == 0;
}

int HealthPercent()
{
	const int max = Pawn()->maxhealth > 0 ? Pawn()->maxhealth : 100;
	return players[0].health*100/max;
}

//------------------------------------------------------------------------------
// PathArray: A* search over the tile grid.

class PathArray
{
	struct Node
	{
		int tilex, tiley;
		int f_score, g_score, h_score;
		int prev, next;
		int diagonal;
		bool open;
	};
	std::vector<Node> nodes;
	std::vector<int> lookup;
	int numOpenNodes;
	bool pathexists;

	int addNode(const Node &node)
	{
		nodes.push_back(node);
		numOpenNodes += node.open ? 1 : 0;
		lookup[Index(node.tilex, node.tiley)] = (int)nodes.size() - 1;
		return (int)nodes.size() - 1;
	}

	static int Diagonal(int cx, int cy, int px, int py)
	{
		if(cx > px && cy < py)
			return 1;
		if(cx < px && cy < py)
			return 2;
		if(cx < px && cy > py)
			return 3;
		if(cx > px && cy > py)
			return 4;
		return 0;
	}

public:
	PathArray() : numOpenNodes(0), pathexists(false) {}

	void resize()
	{
		lookup.assign(mapW*mapH, -1);
		nodes.clear();
		numOpenNodes = 0;
		pathexists = false;
	}

	void makeEmpty()
	{
		nodes.clear();
		numOpenNodes = 0;
		lookup.assign(mapW*mapH, -1);
	}

	int addStartNode(int tx, int ty, int destx, int desty, bool negate = false)
	{
		const int dist = ApproxDist((destx - tx) << 8, (desty - ty) << 8);
		Node node;
		node.g_score = 0;
		node.h_score = negate ? -dist : dist;
		node.f_score = node.g_score + node.h_score;
		node.open = true;
		node.tilex = tx;
		node.tiley = ty;
		node.prev = node.next = -1;
		node.diagonal = 0;
		return addNode(node);
	}
	int addStartNode(int tx, int ty) { return addStartNode(tx, ty, tx, ty); }

	int bestScoreIndex() const
	{
		int fmin = INT_MAX, imin = -1, j = numOpenNodes;
		for(int i = (int)nodes.size() - 1;i >= 0 && j > 0;--i)
		{
			if(nodes[i].open)
			{
				--j;
				if(nodes[i].f_score < fmin)
				{
					fmin = nodes[i].f_score;
					imin = i;
				}
			}
		}
		return imin;
	}

	void finish(int index)
	{
		nodes[index].next = -1;
		int index2 = index;
		for(index = nodes[index].prev;index != -1;index2 = index, index = nodes[index].prev)
			nodes[index].next = index2;
		pathexists = true;
	}

	// Index of an open node at these coordinates, -2 if closed, -1 if none.
	int openCoordsIndex(int cx, int cy) const
	{
		const int i = lookup[Index(cx, cy)];
		if(i >= 0 && !nodes[i].open)
			return -2;
		return i;
	}

	// Index on the finished path, counting the corners a diagonal cuts.
	int pathCoordsIndex(int cx, int cy) const
	{
		if(nodes.empty())
			return -1;
		int prev = 0;
		for(int i = 0;i != -1;i = nodes[i].next)
		{
			if(nodes[i].tilex == cx && nodes[i].tiley == cy)
				return i;

			const Node &p = nodes[prev];
			switch(nodes[i].diagonal)
			{
				case 1:
					if((cx == p.tilex && cy == p.tiley - 1) || (cx == p.tilex + 1 && cy == p.tiley))
						return prev;
					break;
				case 2:
					if((cx == p.tilex && cy == p.tiley - 1) || (cx == p.tilex - 1 && cy == p.tiley))
						return prev;
					break;
				case 3:
					if((cx == p.tilex && cy == p.tiley + 1) || (cx == p.tilex - 1 && cy == p.tiley))
						return prev;
					break;
				case 4:
					if((cx == p.tilex && cy == p.tiley + 1) || (cx == p.tilex + 1 && cy == p.tiley))
						return prev;
					break;
			}
			prev = i;
		}
		return -1;
	}

	void updateNode(int ichange, int index, int cx, int cy, int dist, int destx, int desty, bool negate = false)
	{
		dist += nodes[index].g_score;
		if(ichange == -1)
		{
			const int apdist = ApproxDist((destx - cx) << 8, (desty - cy) << 8);
			Node node;
			node.g_score = dist;
			node.h_score = negate ? -apdist : apdist;
			node.f_score = node.g_score + node.h_score;
			node.open = true;
			node.tilex = cx;
			node.tiley = cy;
			node.prev = index;
			node.next = -1;
			node.diagonal = Diagonal(cx, cy, nodes[index].tilex, nodes[index].tiley);
			addNode(node);
		}
		else if(dist < nodes[ichange].g_score)
		{
			Node &node = nodes[ichange];
			node.g_score = dist;
			node.f_score = dist + node.h_score;
			node.prev = index;
			node.diagonal = Diagonal(node.tilex, node.tiley, nodes[index].tilex, nodes[index].tiley);
		}
	}
	void updateNode(int ichange, int index, int cx, int cy, int dist)
	{
		updateNode(ichange, index, cx, cy, dist, cx, cy);
	}

	void closeNode(int index) { nodes[index].open = false; --numOpenNodes; }
	bool exists() const { return pathexists; }
	void getCoords(int index, int *tx, int *ty) const { *tx = nodes[index].tilex; *ty = nodes[index].tiley; }
	int getPrevIndex(int index) const { return index >= 0 ? nodes[index].prev : -1; }
	int getNextIndex(int index) const { return index >= 0 ? nodes[index].next : -1; }
	int length() const { return (int)nodes.size(); }
	void reset() { pathexists = false; }
};

//------------------------------------------------------------------------------
// BotMan

class BotMan
{
public:
	enum Mood
	{
		MOOD_TAKEFIRSTEXIT = 0x1,
		MOOD_DONTBACKFORSECRETS = 0x2,
		MOOD_DONTHUNTTREASURE = 0x4,
		MOOD_DONTHUNTNAZIS = 0x8,
		MOOD_DONTHUNTSECRETS = 0x10,
		MOOD_JUSTGOTOEXIT = 0x20
	};

	enum SearchStage
	{
		SSGeneral,		// search normal things
		SSOnePushWalls,	// only now look for one-push-walls
		SSSecretLift,	// only now look for secret exit
		SSNormalLift,	// only now look for normal exit
		SSMax
	};

	void MapInit();
	void DoCommand(TicCmd_t &cmd);
	void SetMood();

	// Run bookkeeping
	unsigned int runTics;
	unsigned int stillTics;		// Since it last got anywhere
	std::vector<char> visited;
	int progress;				// Kills, treasure and secrets
	bool endedByLimit;

private:
	unsigned int mood;
	int searchstage;
	PathArray path;
	bool panic;
	unsigned int pressuse;
	int retreatwaitdelay, retreatwaitcount, retreat;
	int exitx, exity;
	int knownExitX, knownExitY;
	bool waitpwall;
	int pwallWait;
	int lastSecretCount;
	int lastHealth;

	AActor *threater, *damagetaken, *oldTarget;
	bool turning;
	int stallTics, lookaheadOff;
	fixed lastX, lastY;

	std::vector<char> explored;
	std::map<AActor *, int> enemyRecord;	// Where each enemy was last seen
	std::vector<int> recordCount;

	// Items it stood on and couldn't take
	std::set<AActor *> ignoredItems;
	int goalTile;
	unsigned int goalTics;

	Random rnd;
	TicCmd_t *cmd;

	void Prune();
	void RecordEnemyPosition(AActor *enemy);
	void ForgetEnemiesAt(int tile);

	void ExploreFill(int tx, int ty, fixed ox, fixed oy);
	bool WantItem(AInventory *item, bool knifeinsight);
	bool SecretVerify(int tx, int ty, int txofs, int tyofs);
	bool ObjectOfInterest(int tx, int ty, bool knifeinsight = false);
	bool FindShortestPath(bool ignoreproj = false, bool mindnazis = false, int retreating = 0, bool knifeinsight = false);

	AActor *EnemyOnTarget() const;
	AActor *EnemyVisible(int *angle, int *distance);
	AActor *EnemyEager() const;
	AActor *DamageThreat(const AActor *targ) const;
	AActor *Crossfire(fixed x, fixed y, const AActor *objignore = NULL, bool justexists = false) const;
	AActor *IsProjectile(int tx, int ty, int dist = 1, int *angle = NULL, int *distance = NULL) const;
	AActor *IsEnemyBlocking(int tx, int ty) const;
	AActor *IsEnemyNearby(int tx, int ty) const;
	bool EnemyAt(int tx, int ty) const;

	void DoRetreat(bool forth = false);
	void ExecuteStrafe(int mx, int my, int nx, int ny, bool tryuse);
	void MoveByStrafe();
	void ChooseWeapon();
	void PressSlotFor(int rank);
	void DoCombatAI(int eangle, int edist);
	void DoNonCombatAI();
	void DoMeleeAI(int eangle, int edist);
	bool EvadeHazards();
	void TurnToAngle(int dangle);
	void GetFacing(int &checkx, int &checky) const;
	void CheckGoalProgress();

	int PlayerAngle() const { return Degrees(Pawn()->angle); }
	int& controlx() { return cmd->controlx; }
	int& controly() { return cmd->controly; }
	BYTE& button(int b) { return cmd->buttonstate[b]; }
} bot;

//
// BotMan::SetMood
//
// Same mood all day: on one day in four the bot picks a strategy.
//
void BotMan::SetMood()
{
	Random dayRnd;
	dayRnd.Seed((unsigned int)(time(NULL)/(60*60*24)));
	mood = 0;
	if(dayRnd() % 4 == 0)
	{
		mood = dayRnd() & 0x3f;
		if(mood & MOOD_JUSTGOTOEXIT)
			mood |= MOOD_TAKEFIRSTEXIT;
	}
}

void BotMan::MapInit()
{
	searchstage = SSGeneral;
	path.resize();
	panic = false;
	pressuse = 0;
	retreatwaitdelay = retreatwaitcount = retreat = 0;
	exitx = exity = -1;
	knownExitX = knownExitY = -1;
	waitpwall = false;
	pwallWait = 0;
	lastSecretCount = gamestate.secretcount;
	lastHealth = players[0].health;
	threater = damagetaken = oldTarget = NULL;
	turning = false;
	stallTics = lookaheadOff = 0;
	lastX = lastY = 0;
	explored.assign(mapW*mapH, 0);
	enemyRecord.clear();
	recordCount.assign(mapW*mapH, 0);
	ignoredItems.clear();
	goalTile = -1;
	goalTics = 0;
	rnd.Seed((unsigned int)time(NULL));

	runTics = 0;
	stillTics = 0;
	visited.assign(mapW*mapH, 0);
	progress = 0;
	endedByLimit = false;
}

// Drop anything that died or left since the last tic.
void BotMan::Prune()
{
	if(threater && !enemySet.count(threater))
		threater = NULL;
	if(damagetaken && !enemySet.count(damagetaken))
		damagetaken = NULL;
	if(oldTarget && !enemySet.count(oldTarget))
		oldTarget = NULL;

	for(std::map<AActor *, int>::iterator it = enemyRecord.begin();it != enemyRecord.end();)
	{
		if(!enemySet.count(it->first))
		{
			--recordCount[it->second];
			enemyRecord.erase(it++);
		}
		else
			++it;
	}
}

void BotMan::RecordEnemyPosition(AActor *enemy)
{
	const int tile = Index(enemy->tilex, enemy->tiley);
	std::map<AActor *, int>::iterator it = enemyRecord.find(enemy);
	if(it != enemyRecord.end())
	{
		if(it->second == tile)
			return;
		--recordCount[it->second];
		it->second = tile;
	}
	else
		enemyRecord[enemy] = tile;
	++recordCount[tile];
}

void BotMan::ForgetEnemiesAt(int tile)
{
	if(!recordCount[tile])
		return;
	for(std::map<AActor *, int>::iterator it = enemyRecord.begin();it != enemyRecord.end();)
	{
		if(it->second == tile)
		{
			--recordCount[tile];
			enemyRecord.erase(it++);
		}
		else
			++it;
	}
}

//
// BotMan::ExploreFill
//
// Marks what can be seen from here as explored.
//
void BotMan::ExploreFill(int tx, int ty, fixed ox, fixed oy)
{
	std::vector<char> visited(mapW*mapH, 0);
	std::vector<int> stack;
	stack.push_back(Index(tx, ty));
	visited[Index(tx, ty)] = 1;
	const int angle = PlayerAngle();
	bool first = true;

	while(!stack.empty())
	{
		const int i = stack.back();
		stack.pop_back();
		const int x = i % mapW, y = i / mapW;

		if(!first && Impassable(x, y) && !IsDoor(x, y))
			continue;

		if(first || (LineClear(ox, oy, Major(x), Major(y)) && IsInFront(angle, ox, oy, Major(x), Major(y))))
		{
			explored[i] = 1;
			static const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
			for(int d = 0;d < 4;++d)
			{
				const int nx = x + dx[d], ny = y + dy[d];
				if(InMap(nx, ny) && !visited[Index(nx, ny)])
				{
					visited[Index(nx, ny)] = 1;
					stack.push_back(Index(nx, ny));
				}
			}
		}
		first = false;
	}
}

//
// BotMan::WantItem
//
// AutoWolf's item list, by DECORATE class rather than object number.
//
bool BotMan::WantItem(AInventory *item, bool knifeinsight)
{
	if(ignoredItems.count(item))
		return false;

	if(spearClass && item->IsKindOf(spearClass))
		return searchstage >= SSSecretLift || (mood & MOOD_TAKEFIRSTEXIT);

	if(item->IsKindOf(NATIVE_CLASS(Health)))
	{
		// First aid at 75 or less, food at 90, dog food at 96, gibs at 10.
		const int max = item->maxamount ? (int)item->maxamount : Pawn()->maxhealth;
		return players[0].health <= max - (int)item->amount;
	}
	if(item->IsKindOf(NATIVE_CLASS(Key)))
		return !knifeinsight && !Pawn()->FindInventory(item->GetClass());
	if(keyGiverClass && item->IsKindOf(keyGiverClass))
		return !knifeinsight;
	if(scoreItemClass && item->IsKindOf(scoreItemClass))
		return !knifeinsight && !(mood & MOOD_DONTHUNTTREASURE);
	if(item->IsKindOf(NATIVE_CLASS(Weapon)))
	{
		if(weaponGiverClass && item->IsKindOf(weaponGiverClass))
			return AmmoPercent() <= 80 || BestRank() < 4;
		return !Pawn()->FindInventory(item->GetClass()) || AmmoPercent() <= 80;
	}
	if(item->IsKindOf(NATIVE_CLASS(Ammo)))
	{
		const AAmmo *ammo = static_cast<AAmmo *>(item);
		const AInventory *have = Pawn()->FindInventory(ammo->GetAmmoType());
		if(!have)
			return true;
		return have->maxamount == 0 || have->amount*100/have->maxamount < 80;
	}
	// 1UPs and anything else a mod hands out.
	return !knifeinsight;
}

//
// BotMan::SecretVerify
//
// A pushwall next to (tx, ty) that has room to move.
//
bool BotMan::SecretVerify(int tx, int ty, int txofs, int tyofs)
{
	const int px = tx + txofs, py = ty + tyofs;
	if(!InMap(px, py))
		return false;
	MapSpot spot = Spot(px, py);
	if(!spot->tile || spot->thinker)
		return false;

	// The side of the wall that faces the bot, as Cmd_Use sees it.
	const MapTrigger::Side side = txofs > 0 ? MapTrigger::West :
		txofs < 0 ? MapTrigger::East :
		tyofs < 0 ? MapTrigger::South : MapTrigger::North;
	bool found = false;
	for(unsigned int i = 0;i < spot->triggers.Size();++i)
	{
		const MapTrigger &trig = spot->triggers[i];
		if(IsPushwallAction(trig.action) && trig.active && trig.playerUse && trig.activate[side])
		{
			found = true;
			break;
		}
	}
	if(!found)
		return false;

	// Room behind it: two tiles at first, one later on.
	const int x2 = tx + 2*txofs, y2 = ty + 2*tyofs;
	const int x3 = tx + 3*txofs, y3 = ty + 3*tyofs;
	if(!InMap(x2, y2) || SolidNow(x2, y2))
		return false;
	if(searchstage < SSOnePushWalls && (!InMap(x3, y3) || SolidNow(x3, y3)))
		return false;

	exitx = px;
	exity = py;
	return true;
}

//
// BotMan::ObjectOfInterest
//
// Pickable item, secret door, exit switch, exit pad.
//
bool BotMan::ObjectOfInterest(int tx, int ty, bool knifeinsight)
{
	if(!InMap(tx, ty))
		return true;

	exitx = -1;
	exity = -1;

	const int i = Index(tx, ty);

	// unexplored tile that's unoccupied by a solid block
	if(!explored[i] && !SolidNow(tx, ty))
		return true;

	// items
	for(unsigned int n = 0;n < items[i].size();++n)
	{
		if(WantItem(items[i][n], knifeinsight))
			return true;
	}

	// remembered enemies
	if(HealthPercent() > 75 && AmmoPercent() > 50 && explored[i] && recordCount[i] > 0 &&
		!(mood & MOOD_DONTHUNTNAZIS))
	{
		searchstage = SSGeneral;	// reset counter if enemies here
		return true;
	}

	// secret door
	if(!knifeinsight && (!(mood & MOOD_DONTHUNTSECRETS) || searchstage >= SSMax))
	{
		if(SecretVerify(tx, ty, 0, 1) || SecretVerify(tx, ty, 0, -1) ||
			SecretVerify(tx, ty, 1, 0) || SecretVerify(tx, ty, -1, 0))
			return true;
	}

	// exit switch
	if(searchstage >= SSSecretLift || (mood & MOOD_TAKEFIRSTEXIT))
	{
		static const int ox[4] = { 1, -1, 0, 0 }, oy[4] = { 0, 0, 1, -1 };
		static const MapTrigger::Side sides[4] = { MapTrigger::West, MapTrigger::East, MapTrigger::North, MapTrigger::South };
		for(int d = 0;d < 4;++d)
		{
			const int sx = tx + ox[d], sy = ty + oy[d];
			if(!InMap(sx, sy))
				continue;
			MapSpot spot = Spot(sx, sy);
			for(unsigned int t = 0;t < spot->triggers.Size();++t)
			{
				const MapTrigger &trig = spot->triggers[t];
				if(!IsExitAction(trig.action) || !trig.playerUse || !trig.activate[sides[d]] ||
					!(trig.active || trig.repeatable))
					continue;

				knownExitX = exitx = sx;
				knownExitY = exity = sy;
				if(trig.action == Specials::Exit_Secret || searchstage >= SSNormalLift || (mood & MOOD_TAKEFIRSTEXIT))
					return true;
			}
		}
		exitx = exity = -1;

		// exit pad
		if(searchstage >= SSNormalLift || (mood & MOOD_TAKEFIRSTEXIT))
		{
			MapSpot spot = Spot(tx, ty);
			for(unsigned int t = 0;t < spot->triggers.Size();++t)
			{
				if(IsExitAction(spot->triggers[t].action) && spot->triggers[t].playerCross)
					return true;
			}
		}
	}
	return false;
}

//
// BotMan::FindShortestPath
//
// Finds the path to the nearest destination
//
bool BotMan::FindShortestPath(bool ignoreproj, bool mindnazis, int retreating, bool knifeinsight)
{
	APlayerPawn *player = Pawn();
	const int ptx = player->tilex, pty = player->tiley;

	// if stepped and reached on a former enemy position, remove it
	ForgetEnemiesAt(Index(ptx, pty));

	// if stepped on unexplored terrain, do a scan
	if(!explored[Index(ptx, pty)])
		ExploreFill(ptx, pty, player->x, player->y);

	path.makeEmpty();

	if(retreating && threater)
		path.addStartNode(ptx, pty, threater->tilex, threater->tiley, true);
	else if((mood & MOOD_JUSTGOTOEXIT) && knownExitX > -1 && knownExitY > -1)
		path.addStartNode(ptx, pty, knownExitX, knownExitY);
	else
		path.addStartNode(ptx, pty);

	static const int dirx[8] = { 1, 0, -1, 0, 1, -1, -1, 1 };
	static const int diry[8] = { 0, 1, 0, -1, -1, -1, 1, 1 };

	while(1)
	{
		const int imin = path.bestScoreIndex();
		if(imin < 0)
			break;

		path.closeNode(imin);

		int tx, ty;
		path.getCoords(imin, &tx, &ty);

		if(!retreating)
		{
			if(ObjectOfInterest(tx, ty, knifeinsight))
			{
				path.finish(imin);
				return true;
			}
		}
		else
		{
			const int iminprev = path.getPrevIndex(imin);
			if(iminprev >= 0)
			{
				int prx, pry;
				path.getCoords(iminprev, &prx, &pry);
				if(!Crossfire(Major(tx), Major(ty)) && !Crossfire(Major(prx), Major(pry)))
				{
					path.finish(imin);
					return true;
				}
			}
		}

		for(int j = 0;j < 8;++j)
		{
			const int cx = tx + dirx[j], cy = ty + diry[j];
			if(!InMap(cx, cy))
				continue;

			if(j >= 4)
			{
				if(retreating)
					continue;	// Don't go diagonally if looking for retreat
				if(SolidNow(cx, ty) || SolidNow(tx, cy))
					continue;
			}

			const bool door = IsDoor(cx, cy);

			// This checks for any blocking device
			if(Impassable(cx, cy) || hazardNear[Index(cx, cy)] ||
				((abs(cx - ptx) > 1 || abs(cy - pty) > 1) && !ignoreproj && IsProjectile(cx, cy, 1)) ||
				(mindnazis && (tx != ptx || ty != pty) && IsEnemyBlocking(cx, cy)))
			{
				continue;
			}
			else if(door)
			{
				// Don't attempt to retreat (backpedal) through closed or blocked doors
				if(retreating == 1 && (!DoorOpen(cx, cy) || EnemyAt(cx, cy)))
					continue;

				// Don't attempt to pass through locked doors without having the key
				if(!DoorOpen(cx, cy) && !CanOpenLock(doorLock[Index(cx, cy)]))
					continue;
			}

			const int ifound = path.openCoordsIndex(cx, cy);
			if(ifound == -2)
				continue;

			int tentative_g_add = j < 4 ? 0x100 : 0x16a;

			// Increase the effective (time) distance if a closed door is in the way
			if((door && !DoorOpen(cx, cy)) || Crossfire(Major(cx), Major(cy), NULL, true))
				tentative_g_add <<= 2;

			if(retreating && threater)
				path.updateNode(ifound, imin, cx, cy, tentative_g_add, threater->tilex, threater->tiley, true);
			else if((mood & MOOD_JUSTGOTOEXIT) && knownExitX > -1 && knownExitY > -1)
				path.updateNode(ifound, imin, cx, cy, tentative_g_add, knownExitX, knownExitY);
			else
				path.updateNode(ifound, imin, cx, cy, tentative_g_add);
		}
	}

	// Found nothing with this search, so try to search for more on next attempt
	if(!pwallWait && searchstage < SSMax)
		++searchstage;

	return false;
}

//
// BotMan::EnemyOnTarget
//
// What the gun would hit right now.
//
AActor *BotMan::EnemyOnTarget() const
{
	AActor *target = players[0].FindTarget();
	if(target && enemySet.count(target))
		return target;
	return NULL;
}

//
// BotMan::EnemyVisible
//
// The enemy to fight: in sight, and the closest unless the current one is
// still a threat.
//
AActor *BotMan::EnemyVisible(int *angle, int *distance)
{
	APlayerPawn *player = Pawn();
	const int tx = player->tilex, ty = player->tiley;
	int distmin = INT_MAX, angmin = 0;
	AActor *retmin = NULL;

	for(unsigned int n = 0;n < enemies.size();++n)
	{
		AActor *ret = enemies[n];
		const int i = TileDist(ret, tx, ty);
		if(i > 15)
			continue;
		if(!player->CheckVisibility(ret, ANGLE_60))
			continue;

		RecordEnemyPosition(ret);

		// don't change target if distance difference is too little
		if((abs(*distance - i) >= 2 && ret != oldTarget) || ret == oldTarget || !oldTarget)
		{
			if(i <= distmin)
			{
				distmin = i;
				angmin = DirAngle(player->x, player->y, ret->x, ret->y);
				retmin = ret;
			}
		}
	}

	if(retmin)
	{
		oldTarget = retmin;
		*angle = angmin;
		*distance = distmin;
	}
	return retmin;
}

//
// BotMan::EnemyEager
//
// An enemy that would come if it heard a shot.
//
AActor *BotMan::EnemyEager() const
{
	for(std::map<AActor *, int>::const_iterator it = enemyRecord.begin();it != enemyRecord.end();++it)
	{
		AActor *ret = it->first;
		if(explored[it->second] && !(ret->flags & (FL_AMBUSH|FL_ATTACKMODE)) && InPlayersZone(ret))
			return ret;
	}
	return NULL;
}

AActor *BotMan::DamageThreat(const AActor *targ) const
{
	const AActor *objignore = targ;
	if(targ && IsBoss(targ))
		objignore = NULL;
	return Crossfire(Pawn()->x, Pawn()->y, objignore);
}

//
// BotMan::Crossfire
//
// An enemy that is shooting (or able to shoot) at this spot.
//
AActor *BotMan::Crossfire(fixed x, fixed y, const AActor *objignore, bool justexists) const
{
	for(unsigned int n = 0;n < enemies.size();++n)
	{
		AActor *ret = enemies[n];
		if(ret == objignore || !InPlayersZone(ret))
			continue;
		const int k = (ret->x - x) >> TILESHIFT;
		const int j = (ret->y - y) >> TILESHIFT;
		const int dist = MAX(abs(j), abs(k));
		if(dist > ThreatRange(ret) && !(dist <= 2 && ret->MeleeState))
			continue;
		if(!LineClear(ret->x, ret->y, x, y))
			continue;

		if(IsDamaging(ret, dist) || justexists)
			return ret;
	}
	return NULL;
}

AActor *BotMan::IsProjectile(int tx, int ty, int dist, int *angle, int *distance) const
{
	for(unsigned int n = 0;n < missiles.size();++n)
	{
		AActor *ret = missiles[n];
		if(abs((int)ret->tilex - tx) <= dist && abs((int)ret->tiley - ty) <= dist)
		{
			if(angle && distance)
			{
				*angle = DirAngle(Pawn()->x, Pawn()->y, ret->x, ret->y);
				*distance = dist;
			}
			return ret;
		}
	}
	return NULL;
}

AActor *BotMan::IsEnemyBlocking(int tx, int ty) const
{
	const fixed x = Major(tx), y = Major(ty);
	for(unsigned int n = 0;n < enemies.size();++n)
	{
		if(abs(enemies[n]->x - x) < FRACUNIT && abs(enemies[n]->y - y) < FRACUNIT)
			return enemies[n];
	}
	return NULL;
}

AActor *BotMan::IsEnemyNearby(int tx, int ty) const
{
	for(unsigned int n = 0;n < enemies.size();++n)
	{
		if(TileDist(enemies[n], tx, ty) <= 1)
			return enemies[n];
	}
	return NULL;
}

bool BotMan::EnemyAt(int tx, int ty) const
{
	for(unsigned int n = 0;n < enemies.size();++n)
	{
		if(enemies[n]->tilex == tx && enemies[n]->tiley == ty)
			return true;
	}
	return false;
}

//
// BotMan::DoRetreat
//
// Backs off (or pushes forth), sliding along walls.
//
void BotMan::DoRetreat(bool forth)
{
	const int neg = forth ? -1 : 1;
	controly() = neg*RUNMOVE;
	int backx = 0, backy = 0, sidex = 0, sidey = 0, dir = 0;
	const int tx = Pawn()->tilex, ty = Pawn()->tiley;

	static const int backx_[] = {-1, 0, 0, 1, 1, 0, 0, -1};
	static const int backy_[] = {0, 1, 1, 0, 0, -1, -1, 0};
	static const int sidex_[] = {0, -1, 1, 0, 0, 1, -1, 0};
	static const int sidey_[] = {1, 0, 0, 1, -1, 0, 0, -1};

	const int angle = PlayerAngle();
	for(int factor = 0;factor < 8;++factor)
	{
		if(angle >= 45*factor && angle <= 45*factor + 45)
		{
			backx = backx_[factor]*neg;
			backy = backy_[factor]*neg;
			sidex = sidex_[factor]*neg;
			sidey = sidey_[factor]*neg;
			dir = (factor % 2 ? -RUNMOVE : RUNMOVE)*neg;
			break;
		}
	}

	if(tx <= 0 || (unsigned)tx >= mapW - 1 || ty <= 0 || (unsigned)ty >= mapH - 1)
		return;

	#define OCCUPIED(x, y) (SolidNow(x, y) || EnemyAt(x, y))
	if(OCCUPIED(tx + backx, ty + backy))
	{
		bool solved = false;
		// Look for way backwards
		if(sidex)
		{
			for(int j = tx + sidex;InMap(j, ty);j += sidex)
			{
				if(OCCUPIED(j, ty))
					break;
				if(!OCCUPIED(j, ty + backy))
				{
					solved = true;
					break;
				}
			}
			if(!solved)
			{
				for(int j = tx - sidex;InMap(j, ty);j -= sidex)
				{
					if(OCCUPIED(j, ty))
						break;
					if(!OCCUPIED(j, ty + backy))
					{
						dir = -dir;
						sidex = -sidex;
						sidey = -sidey;
						controly() = 0;
						break;
					}
				}
			}
		}
		else if(sidey)
		{
			for(int j = ty + sidey;InMap(tx, j);j += sidey)
			{
				if(OCCUPIED(tx, j))
					break;
				if(!OCCUPIED(tx + backx, j))
				{
					solved = true;
					break;
				}
			}
			if(!solved)
			{
				for(int j = ty - sidey;InMap(tx, j);j -= sidey)
				{
					if(OCCUPIED(tx, j))
						break;
					if(!OCCUPIED(tx + backx, j))
					{
						dir = -dir;
						sidex = -sidex;
						sidey = -sidey;
						controly() = 0;
						break;
					}
				}
			}
		}
		if(OCCUPIED(tx + sidex, ty + sidey))
			return;
		button(bt_strafe) = true;
		controlx() = dir;
	}
	else
		button(bt_strafe) = false;
	#undef OCCUPIED
}

void BotMan::GetFacing(int &checkx, int &checky) const
{
	const angle_t angle = Pawn()->angle;
	checkx = Pawn()->tilex;
	checky = Pawn()->tiley;
	if(angle < ANGLE_45 || angle > 7*ANGLE_45)
		++checkx;
	else if(angle < 3*ANGLE_45)
		--checky;
	else if(angle < 5*ANGLE_45)
		--checkx;
	else
		++checky;
}

//
// BotMan::ExecuteStrafe
//
// Walks to the next tile, strafing so it needn't turn all the way.
//
void BotMan::ExecuteStrafe(int mx, int my, int nx, int ny, bool tryuse)
{
	if(nx == mx && ny == my)
		return;

	int movedir = 0;
	int tangle = 0;
	if(nx > mx)
		tangle = 0;
	else if(ny > my)
		tangle = 270;
	else if(nx < mx)
		tangle = 180;
	else if(ny < my)
		tangle = 90;
	int dangle = CentreAngle(tangle, PlayerAngle());

	// if it's a door (or wall), face it
	if(SolidNow(nx, ny))
		movedir = 0;
	else if(dangle >= -45 && dangle < 45)
		movedir = 1;
	else if(dangle >= 45 && dangle < 135)
	{
		dangle -= 90;
		movedir = 2;	// left
	}
	else if(dangle >= 135 || dangle < -135)
	{
		dangle -= 180;
		if(dangle <= -180)
			dangle += 360;
		movedir = 3;	// back
	}
	else
	{
		dangle += 90;
		movedir = 4;	// right
	}

	if(dangle > -45 && dangle < 45)
	{
		button(bt_strafe) = true;
		switch(movedir)
		{
			case 0:
			case 1:
				controly() = -RUNMOVE;
				button(bt_strafe) = false;
				break;
			case 2:
				controly() = 0;
				controlx() = -RUNMOVE;
				break;
			case 3:
				controly() = RUNMOVE;
				button(bt_strafe) = false;
				break;
			case 4:
				controly() = 0;
				controlx() = RUNMOVE;
				break;
		}
		// Press if there's an obstacle ahead
		button(bt_use) = tryuse && SolidNow(nx, ny) && pressuse % 4 == 0;
	}

	if(dangle > 15)
	{
		controlx() = -RUNMOVE;
		button(bt_strafe) = false;
	}
	else if(dangle < -15)
	{
		controlx() = RUNMOVE;
		button(bt_strafe) = false;
	}
	else
	{
		button(bt_strafe) = true;
		// straight line: keep to the middle of the corridor
		const fixed px = Pawn()->x, py = Pawn()->y;
		const fixed centx = (Pawn()->tilex << TILESHIFT), centy = (Pawn()->tiley << TILESHIFT);
		fixed cento = 0, plro = 0;
		switch(tangle)
		{
			case 0:
				cento = -centy;
				plro = -py + (1<<(TILESHIFT - 1));
				break;
			case 90:
				cento = -centx;
				plro = -px + (1<<(TILESHIFT - 1));
				break;
			case 180:
				cento = centy;
				plro = py - (1<<(TILESHIFT - 1));
				break;
			case 270:
				cento = centx;
				plro = px - (1<<(TILESHIFT - 1));
				break;
		}
		if(plro - cento > 4096)	// too left, move right
		{
			switch(movedir)
			{
				case 0: case 1: controlx() = BASEMOVE; break;
				case 2: controly() = -BASEMOVE; break;
				case 3: controlx() = -BASEMOVE; break;
				case 4: controly() = BASEMOVE; break;
			}
		}
		else if(plro - cento < -4096)	// too right, move left
		{
			switch(movedir)
			{
				case 0: case 1: controlx() = -BASEMOVE; break;
				case 2: controly() = BASEMOVE; break;
				case 3: controlx() = BASEMOVE; break;
				case 4: controly() = -BASEMOVE; break;
			}
		}
	}
}

void BotMan::MoveByStrafe()
{
	if(!path.length())
	{
		DoRetreat();
		return;
	}

	const int mx = Pawn()->tilex, my = Pawn()->tiley;
	int nx, ny;
	bool tryuse = false;

	const int nexton = path.getNextIndex(0);
	if(nexton == -1)
	{
		path.reset();
		if(exitx >= 0 && exity >= 0)
		{
			nx = exitx;
			ny = exity;
			tryuse = true;
		}
		else
			return;
	}
	else
	{
		path.getCoords(nexton, &nx, &ny);
		tryuse = IsDoor(nx, ny) && DoorWantsUse(nx, ny);
	}
	ExecuteStrafe(mx, my, nx, ny, tryuse);
}

// Presses the slot key for the weapon of this rank, if it isn't up.
void BotMan::PressSlotFor(int rank)
{
	if(WeaponRank(players[0].ReadyWeapon) == rank && rank != 0)
		return;
	for(AInventory *inv = Pawn()->inventory;inv;inv = inv->inventory)
	{
		if(!inv->IsKindOf(NATIVE_CLASS(Weapon)))
			continue;
		AWeapon *weapon = static_cast<AWeapon *>(inv);
		if(WeaponRank(weapon) != rank || (rank != 0 && AmmoOf(weapon) <= 0))
			continue;
		if(weapon == players[0].ReadyWeapon)
			return;
		int slot = 0, index = 0;
		if(players[0].weapons.LocateWeapon(weapon->GetClass(), &slot, &index) && slot >= 0 && slot <= 9)
			button(bt_slot0 + slot) = pressuse % 8 == 0;
		return;
	}
}

//
// BotMan::ChooseWeapon
//
// The best gun, but the machine gun instead of the chain gun when ammo is
// short (and the chain gun when in a panic).
//
void BotMan::ChooseWeapon()
{
	int best = 0, second = 0;
	for(AInventory *inv = Pawn()->inventory;inv;inv = inv->inventory)
	{
		if(!inv->IsKindOf(NATIVE_CLASS(Weapon)))
			continue;
		AWeapon *weapon = static_cast<AWeapon *>(inv);
		const int rank = WeaponRank(weapon);
		if(rank == 0 || AmmoOf(weapon) <= 0)
			continue;
		if(rank > best)
		{
			second = best;
			best = rank;
		}
		else if(rank > second && rank != best)
			second = rank;
	}
	if(best == 0)
		return;

	const int ammo = AmmoPercent();
	const int current = WeaponRank(players[0].ReadyWeapon);
	if(current == 0)
		PressSlotFor(best);
	else if(best >= 4 && second >= 3)
	{
		if(!panic && current == best && ammo < 30)
			PressSlotFor(second);
		else if(current != best && (panic || ammo >= 50))
			PressSlotFor(best);
	}
	else if(current < best)
		PressSlotFor(best);
}

void BotMan::TurnToAngle(int dangle)
{
	button(bt_strafe) = false;

	// [WolfArcade] A tic of turning is controlx/20 degrees (ANGLESCALE in
	// wl_agent.cpp), so the fixed BASEMOVE step (1.75 degrees) overshot
	// small corrections and the view twitched left and right. Turn just as
	// far as needed, and let the last degree go.
	const int TURN_PER_DEGREE = 20;
	// Hysteresis: start once 3 degrees off, then settle to within 1, so
	// sliding along a wall can't trade small corrections back and forth.
	// (The gun hits anything within 10 degrees.)
	const int error = abs(dangle);
	turning = turning ? error > 1 : error >= 3;
	// Close two thirds of the gap a tic: the turn lands a tic late, and the
	// target moves as we walk, so a full correction overshoots.
	if(turning)
		controlx() = -clamp(dangle*TURN_PER_DEGREE*2/3, -RUNMOVE, RUNMOVE);
}

//
// BotMan::DoMeleeAI
//
// Use the knife if the gun won't work
//
void BotMan::DoMeleeAI(int eangle, int edist)
{
	const int dangle = CentreAngle(eangle, PlayerAngle());
	TurnToAngle(dangle);
	AActor *check = EnemyOnTarget();
	AActor *check2 = DamageThreat(check);

	if(check2 && (check2 != check || IsBoss(check)))
	{
		if(FindShortestPath(false, true, 0, true))
		{
			MoveByStrafe();
			return;
		}

		threater = check2;
		if(FindShortestPath(false, true, 1))
		{
			panic = false;
			MoveByStrafe();
		}
		else
		{
			panic = true;
			if(FindShortestPath(false, true, 2))	// try to pass by opening doors now
				MoveByStrafe();
			else
				controly() = RUNMOVE;
		}
		retreat = 10;
		return;
	}
	retreat = 0;

	button(bt_strafe) = false;

	// [WolfArcade] The knife reaches half a tile past the next one
	// (A_CustomPunch), and lands three frames after the swing starts, so
	// only swing when close and keep closing in.  AutoWolf swung from three
	// tiles away.
	AActor *target = check ? check : oldTarget;
	if(!target)
		return;
	const fixed reach = MAX(abs(target->x - Pawn()->x), abs(target->y - Pawn()->y));

	if(check && pressuse % 4 == 0 && reach <= FRACUNIT*5/4)
		button(bt_attack) = true;
	if(dangle > -45 && dangle < 45 && reach > FRACUNIT*3/4)
		controly() = -RUNMOVE;
}

//
// BotMan::EvadeHazards
//
// [WolfArcade] Run from untouchable things (the Pac-Man ghosts) once one
// is close: head for the reachable tile, a few steps away and never past
// a hazard, that is farthest from all of them.
//
bool BotMan::EvadeHazards()
{
	if(hazards.empty())
		return false;

	const fixed px = Pawn()->x, py = Pawn()->y;
	bool close = false;
	for(unsigned int n = 0;n < hazards.size() && !close;++n)
	{
		const fixed d = MAX(abs(hazards[n]->x - px), abs(hazards[n]->y - py));
		close = d <= FRACUNIT*3/2 || (d <= FRACUNIT*3 && LineClear(px, py, hazards[n]->x, hazards[n]->y));
	}
	if(!close)
		return false;

	// How farthest a tile is from the nearest hazard.
	struct Clearance
	{
		static fixed Of(int tx, int ty)
		{
			fixed best = INT_MAX;
			for(unsigned int n = 0;n < hazards.size();++n)
				best = MIN(best, MAX(abs(hazards[n]->x - Major(tx)), abs(hazards[n]->y - Major(ty))));
			return best;
		}
	};

	static const int dirx[4] = { 1, 0, -1, 0 };
	static const int diry[4] = { 0, 1, 0, -1 };
	const int mx = Pawn()->tilex, my = Pawn()->tiley;
	const int MAX_STEPS = 8;

	// Breadth first, remembering the first step taken to reach each tile.
	std::map<int, int> firstStep;
	std::vector<int> frontier, next;
	firstStep[Index(mx, my)] = -1;
	frontier.push_back(Index(mx, my));
	int bestTile = -1;
	fixed bestClear = Clearance::Of(mx, my);
	for(int step = 0;step < MAX_STEPS && !frontier.empty();++step)
	{
		next.clear();
		for(unsigned int f = 0;f < frontier.size();++f)
		{
			const int tx = frontier[f] % mapW, ty = frontier[f] / mapW;
			for(int j = 0;j < 4;++j)
			{
				const int cx = tx + dirx[j], cy = ty + diry[j];
				if(!InMap(cx, cy) || firstStep.count(Index(cx, cy)))
					continue;
				if(SolidNow(cx, cy) || hazardNear[Index(cx, cy)])
					continue;
				const int first = firstStep[frontier[f]] < 0 ? Index(cx, cy) : firstStep[frontier[f]];
				firstStep[Index(cx, cy)] = first;
				next.push_back(Index(cx, cy));
				const fixed clear = Clearance::Of(cx, cy);
				if(clear > bestClear)
				{
					bestClear = clear;
					bestTile = Index(cx, cy);
				}
			}
		}
		frontier.swap(next);
	}

	path.reset();
	if(bestTile >= 0)
	{
		const int first = firstStep[bestTile];
		ExecuteStrafe(mx, my, first % mapW, first / mapW, false);
		return true;
	}

	// Cornered: step to whichever open neighbour is farthest away.
	int nx = mx, ny = my;
	fixed farthest = Clearance::Of(mx, my);
	for(int j = 0;j < 4;++j)
	{
		const int cx = mx + dirx[j], cy = my + diry[j];
		if(!SolidNow(cx, cy) && Clearance::Of(cx, cy) > farthest)
		{
			farthest = Clearance::Of(cx, cy);
			nx = cx;
			ny = cy;
		}
	}
	ExecuteStrafe(mx, my, nx, ny, false);
	return true;
}

//
// BotMan::DoCombatAI
//
void BotMan::DoCombatAI(int eangle, int edist)
{
	ChooseWeapon();

	searchstage = SSGeneral;	// reset elevator counter if distracted

	path.reset();
	if(CurrentIsMelee())
	{
		DoMeleeAI(eangle, edist);
		return;
	}

	const int dangle = CentreAngle(eangle, PlayerAngle());
	TurnToAngle(dangle);

	AActor *check = EnemyOnTarget();
	AActor *check2 = DamageThreat(check);
	int pangle = 0, proj = 0;

	if(!check2)
	{
		int pdist = 0;
		check2 = IsProjectile(Pawn()->tilex, Pawn()->tiley, 2, &pangle, &pdist);
		proj = 1;
	}

	if(check2 && (check2 != check || IsBoss(check)))
	{
		threater = enemySet.count(check2) ? check2 : NULL;
		if(FindShortestPath(false, true, 1))
		{
			panic = false;
			MoveByStrafe();
		}
		else
		{
			panic = true;
			if(FindShortestPath(false, true, 2))	// try to pass by opening doors now
				MoveByStrafe();
			else
				controly() = RUNMOVE;
		}

		if(proj)
		{
			// Sidestep the missile
			const int epangle = CentreAngle(pangle, PlayerAngle());
			button(bt_strafe) = true;
			controlx() = epangle >= 0 ? RUNMOVE : -RUNMOVE;
		}
		retreat = 10;
	}
	else
		retreat = 0;

	const double ca = finecosine[Pawn()->angle>>ANGLETOFINESHIFT];
	const double sa = finesine[Pawn()->angle>>ANGLETOFINESHIFT];
	const fixed aheadx = Pawn()->x + (fixed)(3*ca/2), aheady = Pawn()->y - (fixed)(3*sa/2);

	if(!check && dangle >= -5 && dangle <= 5 && retreat <= 0 && !IsEnemyNearby(Pawn()->tilex, Pawn()->tiley))
	{
		// Do NOT charge if there's a risk ahead!
		if(!Crossfire(aheadx, aheady))
			controly() = -BASEMOVE;	// something's wrong, so move a bit
	}

	if(check)
	{
		// shoot according to how the weapon works
		const int rank = WeaponRank(players[0].ReadyWeapon);
		if(((rank <= 2 && pressuse % 3 == 0) || rank > 2) && edist <= 10)
			button(bt_attack) = true;

		if(retreat <= 0 && (!check2 || check2 == check) && edist > 6)
		{
			// Do NOT charge if there's a risk ahead!
			if(!Crossfire(aheadx, aheady, check))
				DoRetreat(true);
		}
	}
}

//
// BotMan::DoNonCombatAI
//
void BotMan::DoNonCombatAI()
{
	panic = false;
	threater = NULL;
	if(!path.exists())
	{
		if(!FindShortestPath(false, CurrentIsMelee()))
		{
			if(!FindShortestPath(true, CurrentIsMelee()))
				return;
		}
	}

	if(pwallWait)
		waitpwall = true;

	const int mx = Pawn()->tilex, my = Pawn()->tiley;
	const int nowon = path.pathCoordsIndex(mx, my);

	if(nowon < 0 || (!pwallWait && waitpwall && !(mood & MOOD_DONTBACKFORSECRETS)))
	{
		// Reset if out of the path, or if a pushwall stopped moving
		searchstage = SSGeneral;
		waitpwall = false;
		path.reset();
		return;
	}

	int nx, ny;
	bool tryuse = false;

	const int nexton = path.getNextIndex(nowon);
	const int nexton2 = path.getNextIndex(nexton);
	int nx2 = 0, ny2 = 0;
	if(nexton2 >= 0)
		path.getCoords(nexton2, &nx2, &ny2);

	if(nexton == -1)
	{
		const int prevon = path.getPrevIndex(nowon);
		path.reset();
		if(exitx >= 0 && exity >= 0)
		{
			// elevator switch or pushwall: press it now
			nx = exitx;
			ny = exity;
			tryuse = true;
		}
		else
		{
			// [WolfArcade] ECWolf picks things up by touching them, not by
			// entering their tile, so walk up to the item (or to the middle
			// of the tile) where Wolf4SDL would have gone on east.
			fixed gx = Major(mx), gy = Major(my);
			const std::vector<AInventory *> &here = items[Index(mx, my)];
			for(unsigned int n = 0;n < here.size();++n)
			{
				if(WantItem(here[n], CurrentIsMelee()))
				{
					gx = here[n]->x;
					gy = here[n]->y;
					break;
				}
			}
			if(prevon >= 0 && gx == Major(mx) && gy == Major(my))
			{
				int ptx, pty;
				path.getCoords(prevon, &ptx, &pty);
				ExecuteStrafe(mx, my, 2*mx - ptx, 2*my - pty, false);
				return;
			}
			// Sidle over without turning: aiming at a point this close
			// swings the view back and forth.
			const fixed dx = gx - Pawn()->x, dy = gy - Pawn()->y;
			if(abs(dx) <= FRACUNIT/8 && abs(dy) <= FRACUNIT/8)
				return;
			const fixed ca = finecosine[Pawn()->angle>>ANGLETOFINESHIFT];
			const fixed sa = finesine[Pawn()->angle>>ANGLETOFINESHIFT];
			// Map y grows southwards; strafing with positive controlx goes right.
			const double ahead = FIXED2FLOAT(FixedMul(dx, ca) - FixedMul(dy, sa));
			const double right = FIXED2FLOAT(FixedMul(dx, sa) + FixedMul(dy, ca));
			const double most = MAX(fabs(ahead), fabs(right));
			button(bt_strafe) = true;
			controly() = -(int)(BASEMOVE*ahead/most);
			controlx() = (int)(BASEMOVE*right/most);
			return;
		}
	}
	else
	{
		path.getCoords(nexton, &nx, &ny);
		if(IsDoor(nx, ny))
		{
			tryuse = DoorWantsUse(nx, ny);
			if(!DoorOpen(nx, ny) && !CanOpenLock(doorLock[Index(nx, ny)]))
			{
				searchstage = SSGeneral;
				path.reset();
				return;
			}
		}
	}

	if(!tryuse && nexton >= 0 && nexton2 == -1 && InMap(nx, ny) && explored[Index(nx, ny)])
	{
		ExecuteStrafe(mx, my, nx, ny, tryuse);
		return;
	}

	// [WolfArcade] No rounding to 5 degrees: drifting across a boundary flipped
	// the target back and forth and the view twitched with it.
	// Aim past the next tile at the farthest waypoint that can be walked to
	// in a straight line, so diagonal routes don't zig-zag between centres.
	// Only through tiles the route itself uses (the planner may be steering
	// round something that isn't a wall), and not while stalled.
	fixed aimx = Major(nx), aimy = Major(ny);
	if(stallTics >= 10)
	{
		lookaheadOff = TICRATE;
		stallTics = 0;
	}
	if(lookaheadOff > 0)
		--lookaheadOff;
	else if(!tryuse && !SolidNow(nx, ny))
	{
		std::set<int> corridor;
		corridor.insert(Index(mx, my));
		corridor.insert(Index(nx, ny));
		int ahead = path.getNextIndex(nexton);
		for(int n = 0;n < 4 && ahead >= 0;++n, ahead = path.getNextIndex(ahead))
		{
			int ax, ay;
			path.getCoords(ahead, &ax, &ay);
			if(IsDoor(ax, ay) || SolidNow(ax, ay))
				break;
			corridor.insert(Index(ax, ay));
			if(!InCorridor(corridor, Pawn()->x, Pawn()->y, Major(ax), Major(ay)) ||
				!WideClear(Pawn()->x, Pawn()->y, Major(ax), Major(ay)))
				break;
			aimx = Major(ax);
			aimy = Major(ay);
		}
	}
	const int tangle = DirAngle(Pawn()->x, Pawn()->y, aimx, aimy);
	const int dangle = CentreAngle(tangle, PlayerAngle());

	// Shoot something to alert nazis
	button(bt_attack) = !CurrentIsMelee() && AmmoPercent() >= 20 && pressuse % 64 == 0 && EnemyEager();

	// Move forward only if it's safe: if there is danger ahead, back off
	// for a while, but not over and over.
	if(retreatwaitcount >= 10 || Crossfire(Pawn()->x, Pawn()->y) ||
		(!(nexton >= 0 && Crossfire(Major(nx), Major(ny))) &&
		!(nexton2 >= 0 && Crossfire(Major(nx2), Major(ny2)))))
	{
		if(retreatwaitcount < 10 && retreatwaitdelay > 0)
			--retreatwaitdelay;
		else if(dangle > -60 && dangle < 60)
		{
			if(retreatwaitdelay > -100)
				--retreatwaitdelay;
			else
				retreatwaitcount = 0;
			// [WolfArcade] Ease off while turning, rather than flicking
			// between full speed and a standstill at 45 degrees.
			const int off = abs(dangle);
			const int speed = off <= 20 ? RUNMOVE : RUNMOVE*(60 - off)/40;
			// [WolfArcade] Already up against a closed door: wait for it
			// rather than shoving, which slides along its face.
			const bool atDoor = SolidNow(nx, ny) &&
				MAX(abs(Pawn()->x - Major(nx)), abs(Pawn()->y - Major(ny))) < FRACUNIT*5/4;
			if(!atDoor)
			{
				controly() = -speed;
				// Shoving but not getting anywhere?
				const fixed moved = MAX(abs(Pawn()->x - lastX), abs(Pawn()->y - lastY));
				stallTics = moved < FRACUNIT/64 ? stallTics + 1 : 0;
			}
			lastX = Pawn()->x;
			lastY = Pawn()->y;

			// Press if there's an obstacle ahead
			int checkx, checky;
			GetFacing(checkx, checky);
			button(bt_use) = checkx == nx && checky == ny && tryuse && SolidNow(nx, ny) && pressuse % 4 == 0;
		}
	}
	else if(dangle > -45 && dangle < 45)
	{
		if(retreatwaitdelay > -20 && retreatwaitdelay <= 0)	// re-retreating too soon
			++retreatwaitcount;
		controly() += BASEMOVE;	// back off a little after retreating
		retreatwaitdelay = 35;
	}
	TurnToAngle(dangle);
}

// Gives up on an item it stands on but can't take (a full pouch, say).
void BotMan::CheckGoalProgress()
{
	const int here = Index(Pawn()->tilex, Pawn()->tiley);
	if(items[here].empty())
	{
		goalTile = -1;
		return;
	}
	if(goalTile != here)
	{
		goalTile = here;
		goalTics = 0;
		return;
	}
	if(++goalTics >= GOAL_GIVE_UP)
	{
		for(unsigned int n = 0;n < items[here].size();++n)
			ignoredItems.insert(items[here][n]);
		goalTics = 0;
		path.reset();
	}
}

//
// BotMan::DoCommand
//
// Bot execution entry, once a tic.
//
void BotMan::DoCommand(TicCmd_t &c)
{
	cmd = &c;
	++pressuse;

	Prune();

	if(pwallWait > 0)
		--pwallWait;
	if(gamestate.secretcount != lastSecretCount)
	{
		// A pushwall started moving: wait for it, then look again.
		lastSecretCount = gamestate.secretcount;
		pwallWait = TICRATE*2;
		path.reset();
	}

	// Hurt by something it can't see: back off from the nearest enemy.
	if(players[0].health < lastHealth && !damagetaken)
	{
		int best = INT_MAX;
		for(unsigned int n = 0;n < enemies.size();++n)
		{
			const int d = TileDist(enemies[n], Pawn()->tilex, Pawn()->tiley);
			if(d < best && InPlayersZone(enemies[n]))
			{
				best = d;
				damagetaken = enemies[n];
			}
		}
	}
	lastHealth = players[0].health;

	CheckGoalProgress();

	if(EvadeHazards())
		return;

	int eangle = -1, edist = -2;
	if(EnemyVisible(&eangle, &edist))
	{
		damagetaken = NULL;
		DoCombatAI(eangle, edist);
	}
	else if(retreat > 0)	// standard retreat, still moving
	{
		damagetaken = NULL;
		--retreat;
		MoveByStrafe();
	}
	else if(damagetaken)	// someone hurt me but I couldn't see him
	{
		threater = damagetaken;
		if(FindShortestPath(false, true, 1))
			MoveByStrafe();
		else
			controly() = RUNMOVE;
		retreat = 5;
		damagetaken = NULL;
	}
	else
		DoNonCombatAI();
}

//------------------------------------------------------------------------------

void SetupMapModel()
{
	mapW = map->GetHeader().width;
	mapH = map->GetHeader().height;
	const unsigned int size = mapW*mapH;

	doorTile.assign(size, 0);
	doorLock.assign(size, 0);
	doorSlide.assign(size, 0);
	doorList.clear();
	blocker.assign(size, 0);
	hazardNear.assign(size, 0);
	items.assign(size, std::vector<AInventory *>());

	for(unsigned int y = 0;y < mapH;++y)
	{
		for(unsigned int x = 0;x < mapW;++x)
		{
			MapSpot spot = Spot(x, y);
			if(!spot->tile)
				continue;
			for(unsigned int i = 0;i < spot->triggers.Size();++i)
			{
				const MapTrigger &trig = spot->triggers[i];
				if(trig.action == Specials::Door_Open && trig.playerUse)
				{
					doorTile[Index(x, y)] = 1;
					doorLock[Index(x, y)] = trig.arg[3];
					doorList.push_back(Index(x, y));
					break;
				}
			}
		}
	}

	scoreItemClass = ClassDef::FindClass("ScoreItem");
	keyGiverClass = ClassDef::FindClass("KeyGiver");
	weaponGiverClass = ClassDef::FindClass("WeaponGiver");
	spearClass = ClassDef::FindClass("SpearOfDestiny");
}

// What is where, this tic.
void ScanActors()
{
	for(unsigned int i = 0;i < items.size();++i)
		items[i].clear();
	std::fill(blocker.begin(), blocker.end(), 0);
	enemies.clear();
	enemySet.clear();
	missiles.clear();
	hazards.clear();
	std::fill(hazardNear.begin(), hazardNear.end(), 0);

	for(AActor::Iterator iter = AActor::GetIterator();iter.Next();)
	{
		AActor *actor = iter;
		if(actor->player || !InMap(actor->tilex, actor->tiley))
			continue;
		const int i = Index(actor->tilex, actor->tiley);

		if(actor->flags & FL_MISSILE)
		{
			if(actor->velx || actor->vely)
				missiles.push_back(actor);
		}
		else if(actor->flags & FL_ISMONSTER)
		{
			if((actor->flags & FL_SHOOTABLE) && actor->health > 0)
			{
				enemies.push_back(actor);
				enemySet.insert(actor);
			}
		}
		else if(!(actor->flags & FL_SHOOTABLE) &&
			actor->GetClass()->Meta.GetMetaInt(AMETA_Damage, -1) >= 0)
		{
			// Hurts by touch but can't be killed (see MoveObj).
			hazards.push_back(actor);
			for(int dy = -1;dy <= 1;++dy)
				for(int dx = -1;dx <= 1;++dx)
					if(InMap(actor->tilex + dx, actor->tiley + dy))
						hazardNear[Index(actor->tilex + dx, actor->tiley + dy)] = 1;
		}
		else if(actor->IsKindOf(NATIVE_CLASS(Inventory)))
		{
			// Picked up items can stay on the map, hidden and inactive.
			AInventory *item = static_cast<AInventory *>(actor);
			if(!item->owner && !(item->itemFlags & IF_INACTIVE))
				items[i].push_back(item);
		}
		else if(actor->flags & FL_SOLID)
			blocker[i] = 1;
	}
}

void RememberDoors()
{
	for(unsigned int n = 0;n < doorList.size();++n)
		doorSlide[doorList[n]] = DoorSlide(map->GetSpot(doorList[n] % mapW, doorList[n] / mapW, 0));
}

// The maps a bot run can use: every level of the loaded game.
TArray<FString> AttractMaps()
{
	TArray<FString> maps;
	for(unsigned int i = 0;i < LevelInfo::GetNumLevels();++i)
	{
		const LevelInfo &level = LevelInfo::GetLevel(i);
		if(level.MapName[0] && GameMap::CheckMapExists(level.MapName))
			maps.Push(level.MapName);
	}
	return maps;
}

FString CurrentMap;
unsigned int CurrentSkill;

} // anonymous namespace

//------------------------------------------------------------------------------

void Think(TicCmd_t &cmd)
{
	if(!Active || !players[0].mo || players[0].state != player_t::PST_LIVE ||
		players[0].mo->health <= 0 || gamestate.victoryflag)
		return;

	ScanActors();
	bot.DoCommand(cmd);
	RememberDoors();

	// Keep attract mode moving: a time limit, and give up when it stops
	// getting anywhere (new ground, kills, treasure, secrets).
	const int tile = Index(players[0].mo->tilex, players[0].mo->tiley);
	const int progress = gamestate.killcount + gamestate.treasurecount + gamestate.secretcount;
	if(!bot.visited[tile] || progress != bot.progress)
	{
		bot.visited[tile] = 1;
		bot.progress = progress;
		bot.stillTics = 0;
	}
	++bot.runTics;
	if((TimeLimit && bot.runTics >= TimeLimit*60*TICRATE) || ++bot.stillTics >= STUCK_TIME_LIMIT)
	{
		bot.endedByLimit = true;
		playstate = ex_abort;
	}
}

void DrawOverlay()
{
	if(!Active)
		return;

	FString line;
	line.Format("AutoWolf - %s", CurrentMap.GetChars());
	Demo::DrawAttractOverlay(line, CurrentSkill);
}

bool PlayAttract(const char *mapname)
{
	if(Net::IsNetGame())
		return true;

	if(mapname)
	{
		CurrentMap = mapname;
		CurrentMap.ToUpper();
		if(!GameMap::CheckMapExists(CurrentMap))
		{
			Printf("AutoWolf: there is no map %s\n", CurrentMap.GetChars());
			return true;
		}
	}
	else
	{
		if(!AttractEnabled)
			return true;

		TArray<FString> maps = AttractMaps();
		if(maps.Size() == 0)
			return true;

		// Start somewhere different each time the cabinet is switched on,
		// then take the maps in order.
		static unsigned int next = (unsigned int)time(NULL);
		CurrentMap = maps[next++ % maps.Size()];
	}

	// "Bring 'em on" where the game has one.
	const unsigned int numSkills = SkillInfo::GetNumSkills();
	if(numSkills == 0)
		return true;
	CurrentSkill = MIN<unsigned int>(2, numSkills - 1);

	Printf("AutoWolf: playing %s\n", CurrentMap.GetChars());

	const unsigned int oldNumPlayers = Net::InitVars.numPlayers;
	const EGameType oldType = GameRules::Type;
	const bool oldSingleLevel = GameRules::SingleLevel;
	unsigned int oldPanels[MAXLOCALPLAYERS];
	memcpy(oldPanels, PlayerPanel, sizeof(oldPanels));

	Net::InitVars.numPlayers = 1;
	GameRules::Type = GT_Campaign;
	GameRules::SingleLevel = false;

	VW_FadeOut();

	NewGame(CurrentSkill, CurrentMap, false);
	startgame = false;
	SetupGameLevel();
	FinishTravel();

	SetupMapModel();
	bot.MapInit();
	bot.SetMood();

	memset(control, 0, sizeof(control));
	Paused = 0;

	DrawPlayScreen();

	ingame = true;
	Active = true;
	PlayLoop();
	Active = false;
	ingame = false;

	const bool viewerPressed = playstate == ex_abort && !bot.endedByLimit;
	switch(playstate)
	{
		case ex_died: Printf("AutoWolf: died after %u tics\n", bot.runTics); break;
		case ex_abort: Printf("AutoWolf: %s after %u tics\n", viewerPressed ? "interrupted" : "time up", bot.runTics); break;
		default: Printf("AutoWolf: finished the level in %u tics\n", bot.runTics); break;
	}

	StopMusic();
	VW_FadeOut();
	VL_ReadPalette(gameinfo.GamePalette);

	Net::InitVars.numPlayers = oldNumPlayers;
	GameRules::Type = oldType;
	GameRules::SingleLevel = oldSingleLevel;
	memcpy(PlayerPanel, oldPanels, sizeof(oldPanels));

	// Nothing of the bot's game carries on.
	startgame = false;
	IN_ClearKeysDown();
	return !viewerPressed;
}

}
