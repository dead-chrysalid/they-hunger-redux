// Ways of monsters over maps/<map>/world.nav, see docs/navmesh.md
#pragma once
#include "extdll.h"
#include "util.h"
#include "cbase.h"

class CBaseMonster;

enum NavResult
{
	NAV_UNKNOWN,	// cannot say: no file for this map, a monster that flies, or a place that is not on the ground. The nodes are asked
	NAV_FOUND,
	NAV_NO_WAY,
	NAV_CLOSED		// only a door, a crate or the like is in the way: perhaps there is a gap beside it, narrower than the grid
};

void Nav_RegisterCommands( void );
void Nav_MapStarted( void );
void Nav_Frame( void );
void NavShow_LinkMessages( void );
void NavShow_Frame( void );

// does it know the ground below this monster?
bool Nav_Ready( CBaseMonster *pMonster );
// Fills the route of the monster. For moves with several points, bits_MF_NAV_DOOR and bits_MF_NAV_DROP say what happens there
NavResult Nav_BuildRoute( CBaseMonster *pMonster, const Vector &goal, int iMoveFlag );
// The monster passes the point before a door, or stands at an edge. Returns when it can go on
float Nav_AtPoint( CBaseMonster *pMonster, const WayPoint_t &here, const WayPoint_t &next );
// it got stuck on its way
void Nav_Blocked( CBaseMonster *pMonster, CBaseEntity *pBlocker );
bool Nav_IsCareful( CBaseMonster *pMonster );
// one exact step of the grid. False when that is not possible either
bool Nav_Hop( CBaseMonster *pMonster );
// at a point of its way: exactly there
void Nav_StepOnGrid( CBaseMonster *pMonster );
// while it waits and falls
void Nav_InAir( CBaseMonster *pMonster );
// A place where the threat does not see the monster, that is nearer to the monster than to the threat. try_: the place is good, go there
bool Nav_FindCover( CBaseMonster *pMonster, const Vector &threat, const Vector &eyes, float nearest, float farthest );
// A place from where the threat can be seen, as near to it as possible
bool Nav_FindNear( CBaseMonster *pMonster, const Vector &threat, const Vector &eyes, float nearest, float farthest );

const char *Nav_Why( CBaseMonster *pMonster, const Vector &goal );

// for tests
struct NavStats
{
	int searches, found, nothing, unknown, areas, mostareas, around;
	double seconds, longest, mostinframe;
};
extern NavStats g_navStats;
extern bool g_navTell;
bool Nav_RandomPlace( int size, const Vector &nearto, float reach, unsigned int random, Vector &out );
int Nav_NumAreas( int size );
