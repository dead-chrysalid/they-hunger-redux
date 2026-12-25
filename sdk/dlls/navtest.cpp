// Tests for the ways of monsters, see docs/navmesh-progress.md. All need sv_cheats 1 and work without graphics.
//
// test_slopes [places] [seed]
//   Puts a box of each monster size on the ground at random places near things of the map and lets it take a step to eight sides. A step is
//   possible where there is ground that is not too steep and nothing in the way. Prints how many of those the engine refused, by the slope.
//
// test_ways [pairs] [seed] [at once] [distance]
//   Test monsters of all three sizes walk from one random place near things of the map to another, first with the nodes, then with the navmesh.
// test_way <size> <from x y z> <to x y z>
//   One of them, telling every step.
// test_hunt [places] [seed] [distance] [class]
//   Real monsters after a player who does not move, one after the other, with the nodes and with the navmesh. Without graphics it makes the player.
//   Who arrives, how long does it take, how often do they stand still? Lines "TEST way" say what became of those that did not arrive.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "schedule.h"
#include "navmesh.h"
#include "navtest.h"
#include "animation.h"
#include "player.h"

#include <string>
#include <vector>
#include <stdio.h>

extern cvar_t *g_enable_cheats;

namespace
{
const Vector NAV_MINS[3] = { Vector( -12, -12, 0 ), Vector( -16, -16, 0 ), Vector( -32, -32, 0 ) };
const Vector NAV_MAXS[3] = { Vector( 12, 12, 24 ), Vector( 16, 16, 72 ), Vector( 32, 32, 64 ) };
const char *const NAV_SIZES[3] = { "small", "human", "large" };

unsigned int random_state = 1;
float Random( float low, float high )
{
	random_state = random_state * 1664525u + 1013904223u;
	return low + ( high - low ) * (float)( random_state >> 8 ) / 16777216.0f;
}

bool Cheats() { return g_enable_cheats && g_enable_cheats->value != 0; }

void Say( const char *format, ... )
{
	char line[1024];
	va_list args;
	va_start( args, format );
	vsnprintf( line, sizeof( line ), format, args );
	va_end( args );
	g_engfuncs.pfnServerPrint( line );
}

// somewhere near things of the map
bool GroundNear( const std::vector<Vector> &things, float reach, edict_t *ignore, TraceResult &tr )
{
	Vector p = things[(int)Random( 0, things.size() - 0.01f )] + Vector( 0, 0, 16 );
	UTIL_TraceLine( p, p + Vector( Random( -reach, reach ), Random( -reach, reach ), Random( -20, 100 )), ignore_monsters, ignore, &tr );
	if( tr.fStartSolid ) return false;
	p = p + ( tr.vecEndPos - p ) * 0.9f;
	UTIL_TraceLine( p, p - Vector( 0, 0, 600 ), ignore_monsters, ignore, &tr );
	return !tr.fStartSolid && tr.flFraction < 1;
}

// test_region <x0> <y0> <x1> <y1>: the next tests only there
float region[4];
bool has_region;

std::vector<Vector> Things()
{
	std::vector<Vector> at;
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !e->pvPrivateData || !e->v.modelindex ) continue;
		const Vector middle = ( e->v.absmin + e->v.absmax ) * 0.5f;
		if( !has_region || ( middle.x > region[0] && middle.x < region[2] && middle.y > region[1] && middle.y < region[3] )) at.push_back( middle );
	}
	return at;
}

void Test_Slopes_f( void )
{
	if( !Cheats() ) return;
	const int wanted = CMD_ARGC() > 1 ? atoi( CMD_ARGV( 1 )) : 20000;
	random_state = CMD_ARGC() > 2 ? atoi( CMD_ARGV( 2 )) : 1;
	const std::vector<Vector> things = Things();
	CBaseEntity *box = CBaseEntity::Create( "info_target", things[0], g_vecZero );
	box->pev->solid = SOLID_SLIDEBOX;
	box->pev->movetype = MOVETYPE_STEP;
	int tried[3][10] = {}, refused[3][10] = {}, left = 0;
	for( int n = 0; n < wanted; n++ )
	{
		const int size = n % 3;
		TraceResult ground, tr;
		if( !GroundNear( things, 500, box->edict(), ground ) || ground.vecPlaneNormal.z < 0.71f ) continue;
		const int slope = (int)( acos( Q_min( 1.0f, ground.vecPlaneNormal.z )) * 180 / M_PI / 5 );
		UTIL_SetSize( box->pev, NAV_MINS[size], NAV_MAXS[size] );
		const Vector at = ground.vecEndPos + Vector( 0, 0, 18 );
		TRACE_MONSTER_HULL( box->edict(), at, at - Vector( 0, 0, 40 ), dont_ignore_monsters, box->edict(), &tr );
		if( tr.fStartSolid || tr.fAllSolid || tr.flFraction == 1 ) continue;
		for( int yaw = 0; yaw < 360; yaw += 45 )
		{
			TraceResult there, stand;
			const Vector o = tr.vecEndPos, to = o + Vector( cos( yaw * M_PI / 180 ), sin( yaw * M_PI / 180 ), 0 ) * 16;
			UTIL_TraceLine( to + Vector( 0, 0, 20 ), to - Vector( 0, 0, 20 ), ignore_monsters, box->edict(), &there );
			if( there.fStartSolid || there.flFraction == 1 || there.vecPlaneNormal.z < 0.71f || fabs( there.vecEndPos.z - o.z ) > 16.5f ) continue;
			TRACE_MONSTER_HULL( box->edict(), to + Vector( 0, 0, 18 ), to - Vector( 0, 0, 18 ), dont_ignore_monsters, box->edict(), &stand );
			if( stand.fStartSolid || stand.fAllSolid || stand.flFraction == 1 ) continue;
			UTIL_SetOrigin( box->pev, o );
			box->pev->flags |= FL_ONGROUND;
			box->pev->flags &= ~FL_PARTIALGROUND;
			tried[size][Q_min( slope, 9 )]++;
			if( !WALK_MOVE( box->edict(), yaw, 16, WALKMOVE_CHECKONLY ))
			{
				refused[size][Q_min( slope, 9 )]++;
				if( slope > 4 && left++ < 20 )
					Say( "TEST refused %s on %d degrees at %.0f %.0f %.0f to %d\n", NAV_SIZES[size], slope * 5, o.x, o.y, o.z, yaw );
			}
		}
	}
	for( int size = 0; size < 3; size++ )
	{
		char line[512] = "";
		for( int s = 0; s < 10; s++ )
			snprintf( line + strlen( line ), sizeof( line ) - strlen( line ), "  %d+: %.1f%% of %d", s * 5, tried[size][s] ? 100.0f * refused[size][s] / tried[size][s] : 0.0f, tried[size][s] );
		Say( "TEST slopes %s refused by degrees%s\n", NAV_SIZES[size], line );
	}
	Say( "TEST slopes: done\n" );
	UTIL_Remove( box );
}

// test_steps <size> <x> <y> <z> <yaw> [steps]: what the engine says to each step
void Test_Steps_f( void )
{
	if( !Cheats() || CMD_ARGC() < 6 ) return;
	const int size = atoi( CMD_ARGV( 1 ));
	const Vector from( atof( CMD_ARGV( 2 )), atof( CMD_ARGV( 3 )), atof( CMD_ARGV( 4 )));
	const float yaw = atof( CMD_ARGV( 5 ));
	const Vector dir( cos( yaw * M_PI / 180 ), sin( yaw * M_PI / 180 ), 0 );
	CBaseEntity *box = CBaseEntity::Create( "info_target", from, g_vecZero );
	box->pev->solid = SOLID_SLIDEBOX;
	box->pev->movetype = MOVETYPE_STEP;
	UTIL_SetSize( box->pev, NAV_MINS[size], NAV_MAXS[size] );
	UTIL_SetOrigin( box->pev, from );
	const int floor = DROP_TO_FLOOR( box->edict() );
	Say( "TEST step: floor %d at %.3f %.3f %.3f\n", floor, box->pev->origin.x, box->pev->origin.y, box->pev->origin.z );
	for( int i = 0; i < ( CMD_ARGC() > 6 ? atoi( CMD_ARGV( 6 )) : 8 ); i++ )
	{
		const Vector o = box->pev->origin, to = o + dir * 16;
		TraceResult down, line;
		TRACE_MONSTER_HULL( box->edict(), to + Vector( 0, 0, 18 ), to - Vector( 0, 0, 18 ), dont_ignore_monsters, box->edict(), &down );
		UTIL_TraceLine( to + Vector( 0, 0, 18 ), to - Vector( 0, 0, 18 ), dont_ignore_monsters, box->edict(), &line );
		box->pev->flags |= FL_ONGROUND;
		const int walked = WALK_MOVE( box->edict(), yaw, 16, WALKMOVE_CHECKONLY );
		Say( "TEST step %d: %d, now %.2f %.2f %.2f; box from above: solid %d fraction %.3f normal %.2f %.2f %.2f %s %s; line fraction %.3f normal %.2f %s\n", i, walked,
			box->pev->origin.x, box->pev->origin.y, box->pev->origin.z, down.fStartSolid, down.flFraction, down.vecPlaneNormal.x, down.vecPlaneNormal.y, down.vecPlaneNormal.z,
			down.pHit ? STRING( down.pHit->v.classname ) : "-", down.pHit ? STRING( down.pHit->v.model ) : "-", line.flFraction, line.vecPlaneNormal.z, line.pHit ? STRING( line.pHit->v.model ) : "-" );
		if( walked ) continue;
		const Vector at = to + Vector( 0, 0, down.vecEndPos.z - to.z );
		for( int k = 0; k < 4; k++ )
		{
			const Vector corner = at + Vector( k & 1 ? NAV_MAXS[size].x : NAV_MINS[size].x, k & 2 ? NAV_MAXS[size].y : NAV_MINS[size].y, 0 );
			TraceResult tr, side;
			UTIL_TraceLine( corner + Vector( 0, 0, 40 ), corner - Vector( 0, 0, 41 ), ignore_monsters, box->edict(), &tr );
			UTIL_TraceLine( at + Vector( 0, 0, 40 ), corner + Vector( 0, 0, 40 ), ignore_monsters, box->edict(), &side );
			Say( "TEST step corner %.0f %.0f: solid %d fraction %.3f z %.2f normal %.2f %s; to the side %.3f %s; contents %d\n", corner.x, corner.y, tr.fStartSolid, tr.flFraction, tr.vecEndPos.z - at.z,
				tr.vecPlaneNormal.z, tr.pHit ? STRING( tr.pHit->v.model ) : "-", side.flFraction, side.pHit ? STRING( side.pHit->v.model ) : "-", (int)POINT_CONTENTS( corner - Vector( 0, 0, 1 )));
		}
		break;
	}
	UTIL_Remove( box );
}

struct Pair { int size; Vector from, to; };

struct Run
{
	std::vector<Pair> pairs;
	int mode = -1;		// 0 nodes, 1 navmesh
	size_t next = 0;
	int walking = 0, most = 40, told = 0;
	bool one = false;	// tells everything
	struct Sum { int arrived = 0, tried = 0, stood = 0; float time = 0, way = 0; } sums[2][3];
	std::vector<char> arrived[2];
} ways;
const float WALK_SPEED = 160;
}

// goes to one place and tells how it went
class CNavWalker : public CBaseMonster
{
public:
	void Spawn( void );
	void Precache( void ) { PRECACHE_MODEL( "models/headcrab.mdl" ); }
	int Classify( void ) { return CLASS_NONE; }
	void SetYawSpeed( void ) { pev->yaw_speed = 180; }
	int ObjectCaps( void ) { return FCAP_DONT_SAVE; }
	void MonsterThink( void );
	void Tell( void );
	void End( bool arrived, const char *why );

	int m_pair, m_mode, m_tries;
	float m_began, m_moved, m_again;
	Vector m_last;
};
LINK_ENTITY_TO_CLASS( test_walker, CNavWalker )

void CNavWalker::Spawn( void )
{
	Precache();
	SET_MODEL( edict(), "models/headcrab.mdl" );
	pev->solid = SOLID_NOT;		// they are not in the way of each other
	pev->movetype = MOVETYPE_STEP;
	pev->health = 100;
	pev->takedamage = DAMAGE_NO;
	pev->flags |= FL_MONSTER;
	m_MonsterState = MONSTERSTATE_IDLE;
}

void CNavWalker::Tell( void )
{
	std::string line;
	for( int i = m_iRouteIndex; i < ROUTE_SIZE && m_Route[i].iType; i++ )
		line += UTIL_VarArgs( " (%.0f %.0f %.0f %x)", m_Route[i].vecLocation.x, m_Route[i].vecLocation.y, m_Route[i].vecLocation.z, m_Route[i].iType );
	Say( "TEST at %.2f: %.1f %.1f %.1f ground %d wait %.1f careful %d goal %d route%s\n", gpGlobals->time - m_began, pev->origin.x, pev->origin.y, pev->origin.z, ( pev->flags & FL_ONGROUND ) ? 1 : 0,
		Q_max( m_flMoveWaitFinished - gpGlobals->time, 0.0f ), Nav_IsCareful( this ), m_movementGoal, line.c_str() );
}

void CNavWalker::MonsterThink( void )
{
	pev->nextthink = gpGlobals->time + 0.1f;
	if( ways.one ) Tell();
	const Pair &p = ways.pairs[m_pair];
	const Vector away = p.to - pev->origin;
	if( away.Length2D() < 40 && fabs( away.z ) < 40 ) { End( true, "" ); return; }
	if( gpGlobals->time > m_began + 12 + ( p.to - p.from ).Length() / WALK_SPEED * 5 ) { End( false, "time is over" ); return; }
	if(( pev->origin - m_last ).Length() > 12 ) m_last = pev->origin, m_moved = gpGlobals->time;
	else if( FRouteClear() ) m_moved = gpGlobals->time;
	else if( gpGlobals->time > m_moved + 1.5f && m_flMoveWaitFinished < gpGlobals->time )
	{
		ways.sums[m_mode][p.size].stood++;
		if( m_mode && ways.told++ < 40 )
		{
			const WayPoint_t &w = m_Route[m_iRouteIndex];
			float reached = 0;
			const Vector dir = w.vecLocation - pev->origin;
			gpGlobals->trace_ent = NULL;
			const int move = CheckLocalMove( pev->origin, w.vecLocation, NULL, &reached );
			Say( "TEST stands %d %s at %.0f %.0f %.0f, goes to %.0f %.0f %.0f type %x point %d, move %d after %.0f of %.0f, %s %s\n", m_pair, NAV_SIZES[p.size], pev->origin.x, pev->origin.y, pev->origin.z,
				w.vecLocation.x, w.vecLocation.y, w.vecLocation.z, w.iType, m_iRouteIndex, move, reached, dir.Length2D(),
				gpGlobals->trace_ent ? STRING( gpGlobals->trace_ent->v.classname ) : "-", gpGlobals->trace_ent ? STRING( gpGlobals->trace_ent->v.model ) : "-" );
		}
		m_moved = gpGlobals->time;
	}
	m_flGroundSpeed = WALK_SPEED;
	pev->framerate = 1;
	if( !FBitSet( pev->flags, FL_ONGROUND )) { Nav_InAir( this ); return; }	// falls
	if( MovementIsComplete() || FRouteClear() || HasConditions( bits_COND_TASK_FAILED ))
	{
		if( gpGlobals->time < m_again ) return;
		ClearConditions( bits_COND_TASK_FAILED );
		Forget( bits_MEMORY_MOVE_FAILED );
		m_again = gpGlobals->time + 1;
		if( ++m_tries > 8 ) { End( false, "gave up" ); return; }
		if( !MoveToLocation( ACT_WALK, 2, p.to )) { RouteClear(); if( m_tries > 3 ) End( false, "no way" ); }
		return;
	}
	Move( 0.1f );
	m_flGroundSpeed = WALK_SPEED;
}

void CNavWalker::End( bool arrived, const char *why )
{
	const Pair &p = ways.pairs[m_pair];
	Run::Sum &s = ways.sums[m_mode][p.size];
	if( arrived ) s.arrived++, s.time += gpGlobals->time - m_began, s.way += ( p.to - p.from ).Length();
	else Say( "TEST way %d %s %s: %.0f %.0f %.0f to %.0f %.0f %.0f, ends %.0f %.0f %.0f, %s: %s\n", m_pair, m_mode ? "navmesh" : "nodes", NAV_SIZES[p.size],
		p.from.x, p.from.y, p.from.z, p.to.x, p.to.y, p.to.z, pev->origin.x, pev->origin.y, pev->origin.z, why, m_mode ? Nav_Why( this, p.to ) : "-" );
	ways.arrived[m_mode][m_pair] = arrived;
	ways.walking--;
	UTIL_Remove( this );
}

namespace
{
// a body of this size stands there
bool StandNear( const std::vector<Vector> &things, float reach, int size, edict_t *box, Vector &out )
{
	TraceResult tr;
	if( !GroundNear( things, reach, box, tr ) || tr.vecPlaneNormal.z < 0.71f ) return false;
	UTIL_SetSize( &box->v, NAV_MINS[size], NAV_MAXS[size] );
	const Vector p = tr.vecEndPos + Vector( 0, 0, 18 );
	TRACE_MONSTER_HULL( box, p, p - Vector( 0, 0, 40 ), dont_ignore_monsters, box, &tr );
	if( tr.fStartSolid || tr.fAllSolid || tr.flFraction == 1 ) return false;
	UTIL_SetOrigin( &box->v, tr.vecEndPos );
	box->v.flags |= FL_ONGROUND;
	if( !WALK_MOVE( box, 0, 0, WALKMOVE_CHECKONLY )) return false;
	out = tr.vecEndPos;
	return true;
}

// two places each. size -1: all of them
void FindPairs( size_t wanted, float distance, int size )
{
	const std::vector<Vector> things = Things();
	CBaseEntity *box = CBaseEntity::Create( "info_target", things[0], g_vecZero );
	box->pev->solid = SOLID_SLIDEBOX;
	box->pev->movetype = MOVETYPE_STEP;
	for( int tries = 0; ways.pairs.size() < wanted && tries < (int)wanted * 400; tries++ )
	{
		Pair p;
		p.size = size >= 0 ? size : ways.pairs.size() % 5 == 3 ? 0 : ways.pairs.size() % 5 == 4 ? 2 : 1;	// most are people
		if( !StandNear( things, 400, p.size, box->edict(), p.from )) continue;
		const std::vector<Vector> here( 1, p.from );
		bool found = false;
		for( int k = 0; k < 30 && !found; k++ )
			found = StandNear( things, 400, p.size, box->edict(), p.to ) && ( p.to - p.from ).Length() < distance && ( p.to - p.from ).Length() > 150;
		if( !found ) for( int k = 0; k < 30 && !found; k++ )
			found = StandNear( here, distance, p.size, box->edict(), p.to ) && ( p.to - p.from ).Length() > 150;
		for( const Pair &q : ways.pairs ) found = found && ( p.from - q.from ).Length() > 90 && ( p.to - q.to ).Length() > 90;
		if( found ) ways.pairs.push_back( p );
	}
	UTIL_Remove( box );
}

std::string ways_wait;
bool ways_done;

void Test_Ways_f( void )
{
	if( !Cheats() ) return;
	if( !Nav_NumAreas( 1 ))
	{
		// not made yet: later
		ways_wait = "test_ways";
		for( int i = 1; i < CMD_ARGC(); i++ ) ways_wait += std::string( " " ) + CMD_ARGV( i );
		return;
	}
	const size_t wanted = CMD_ARGC() > 1 ? atoi( CMD_ARGV( 1 )) : 200;
	random_state = CMD_ARGC() > 2 ? atoi( CMD_ARGV( 2 )) : 1;
	ways = Run();
	if( CMD_ARGC() > 3 ) ways.most = atoi( CMD_ARGV( 3 ));
	FindPairs( wanted, CMD_ARGC() > 4 ? atof( CMD_ARGV( 4 )) : 1200, -1 );
	for( auto &a : ways.arrived ) a.assign( ways.pairs.size(), 0 );
	ways.mode = 0;
	CVAR_SET_FLOAT( "nav_use", 0 );
	Say( "TEST ways: %d pairs\n", (int)ways.pairs.size() );
}
}

// --- real monsters -----------------------------------------------------------------------------------------------------

extern void ClientPutInServer( edict_t *pEntity );

extern std::vector<EHANDLE> g_navInTheWay;		// after Nav_Why

static struct
{
	int cleared = 0, tries = 0, opened = 0;		// what was in the way is broken or opened, and then it arrives
	bool crate = false, dropped = false;
	int crates = 0, past[2] = {};
	EHANDLE thing;
	Vector home;
	bool active = false, one = false;
	std::string kind;
	size_t next = 0;
	int mode = 0, arrived[2] = {}, both = 0, onlynodes = 0;
	float seconds[2] = {}, began = 0, moved = 0;
	Vector last;
	std::vector<char> there;	// with the nodes
	EHANDLE monster;
} hunt;

static void Test_Hunt_f( void )
{
	if( !Cheats() ) return;
	if( !Nav_NumAreas( 1 ))
	{
		ways_wait = std::string( "test_hunt " ) + ( CMD_ARGC() > 1 ? CMD_ARGS() : "" );
		return;
	}
	random_state = CMD_ARGC() > 2 ? atoi( CMD_ARGV( 2 )) : 1;
	hunt = {};
	hunt.kind = CMD_ARGC() > 4 ? CMD_ARGV( 4 ) : "monster_zombie";
	hunt.crate = CMD_ARGC() > 5 && !strcmp( CMD_ARGV( 5 ), "crate" );	// one falls on the way when it has begun to walk
	ways = Run();
	FindPairs( CMD_ARGC() > 1 ? atoi( CMD_ARGV( 1 )) : 40, CMD_ARGC() > 3 ? atof( CMD_ARGV( 3 )) : 900, 1 );
	hunt.active = true;
	hunt.there.assign( ways.pairs.size(), 0 );
}

// test_hunt_one <nav_use> <from x y z> <to x y z> [class] [crate]: tells what it does
static void Test_Hunt_One_f( void )
{
	if( !Cheats() || CMD_ARGC() < 8 ) return;
	Pair p;
	p.size = 1;
	p.from = Vector( atof( CMD_ARGV( 2 )), atof( CMD_ARGV( 3 )), atof( CMD_ARGV( 4 )));
	p.to = Vector( atof( CMD_ARGV( 5 )), atof( CMD_ARGV( 6 )), atof( CMD_ARGV( 7 )));
	hunt = {};
	hunt.kind = CMD_ARGC() > 8 ? CMD_ARGV( 8 ) : "monster_zombie";
	hunt.mode = atoi( CMD_ARGV( 1 ));
	ways = Run();
	ways.pairs.push_back( p );
	hunt.there.assign( 1, 0 );
	hunt.crate = CMD_ARGC() > 9 && !strcmp( CMD_ARGV( 9 ), "crate" );
	hunt.active = hunt.one = true;
}

static void Hunt_Tell( CBaseMonster *m, float time )
{
	std::string line;
	for( int i = m->m_iRouteIndex; i < ROUTE_SIZE && m->m_Route[i].iType; i++ )
		line += UTIL_VarArgs( " (%.0f %.0f %.0f %x)", m->m_Route[i].vecLocation.x, m->m_Route[i].vecLocation.y, m->m_Route[i].vecLocation.z, m->m_Route[i].iType );
	Say( "TEST at %.2f: %.1f %.1f %.1f yaw %.0f to %.0f ground %d careful %d %s %d, activity %d of %d, speed %.0f, conditions %x, waits %.1f, route%s\n", time, m->pev->origin.x, m->pev->origin.y, m->pev->origin.z,
		m->pev->angles.y, m->pev->ideal_yaw, ( m->pev->flags & FL_ONGROUND ) ? 1 : 0, Nav_IsCareful( m ), m->m_pSchedule ? m->m_pSchedule->pName : "-", m->m_iScheduleIndex, m->m_Activity, m->m_movementActivity,
		m->m_flGroundSpeed, m->HasConditions( bits_COND_TASK_FAILED ), Q_max( m->m_flMoveWaitFinished - gpGlobals->time, 0.0f ), line.c_str() );
}

static void Test_Region_f( void )
{
	has_region = CMD_ARGC() > 4;
	for( int i = 0; has_region && i < 4; i++ ) region[i] = atof( CMD_ARGV( i + 1 ));
}

// test_cover [places] [seed]: finds somebody a place to hide from another, and one from where that other can be seen?
static void Test_Cover_f( void )
{
	if( !Cheats() || !Nav_NumAreas( 1 )) return;
	random_state = CMD_ARGC() > 2 ? atoi( CMD_ARGV( 2 )) : 1;
	ways = Run();
	FindPairs( CMD_ARGC() > 1 ? atoi( CMD_ARGV( 1 )) : 60, 900, 1 );
	int cover[2] = {}, near_[2] = {}, hidden[2] = {};
	double most = 0;
	for( const Pair &p : ways.pairs )
		for( int mode = 0; mode < 2; mode++ )
		{
			CVAR_SET_FLOAT( "nav_use", mode );
			CNavWalker *w = (CNavWalker *)CBaseEntity::Create( "test_walker", p.from, g_vecZero );
			UTIL_SetSize( w->pev, NAV_MINS[1], NAV_MAXS[1] );
			UTIL_SetOrigin( w->pev, p.from );
			w->pev->flags |= FL_ONGROUND;
			w->pev->view_ofs = Vector( 0, 0, 60 );
			const float began = g_engfuncs.pfnTime();
			w->m_flGroundSpeed = 160;
			if( w->FindCover( p.to, Vector( 0, 0, 60 ), 0, 784 ))
			{
				cover[mode]++;
				int last = w->m_iRouteIndex;
				while( last < ROUTE_SIZE - 1 && w->m_Route[last + 1].iType && !( w->m_Route[last].iType & bits_MF_IS_GOAL )) last++;
				TraceResult tr;
				UTIL_TraceLine( p.to + Vector( 0, 0, 60 ), w->m_Route[last].vecLocation + Vector( 0, 0, 60 ), ignore_monsters, w->edict(), &tr );
				hidden[mode] += tr.flFraction < 1;
			}
			w->RouteClear();
			near_[mode] += w->BuildNearestRoute( p.to, Vector( 0, 0, 60 ), 0, 1000 ) != 0;
			if( mode ) most = Q_max( most, g_engfuncs.pfnTime() - began );
			UTIL_Remove( w );
		}
	Say( "TEST cover: of %d, with nodes %d (%d really hidden), with the navmesh %d (%d really hidden); a place to see him from %d and %d; %.2f ms at most\n", (int)ways.pairs.size(),
		cover[0], hidden[0], cover[1], hidden[1], near_[0], near_[1], most * 1000 );
	ways = Run();
}

// nav_who: monsters after somebody, and their ways
static void Nav_Who_f( void )
{
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; i++ )
	{
		edict_t *e = INDEXENT( i );
		CBaseEntity *p = e && !e->free && e->pvPrivateData ? CBaseEntity::Instance( e ) : NULL;
		CBaseMonster *m = p ? p->MyMonsterPointer() : NULL;
		if( !m || !m->IsAlive() || m->m_hEnemy == NULL ) continue;
		Say( "TEST who: %s %d\n", STRING( m->pev->classname ), i );
		Hunt_Tell( m, gpGlobals->time );
	}
}

static void Hunt_Frame( void )
{
	edict_t *e = INDEXENT( 1 );
	if( !e->pvPrivateData )
	{
		e = g_engfuncs.pfnCreateFakeClient( "hunted" );
		if( !e ) { hunt.active = false; return; }
		ClientPutInServer( e );
		e->v.flags |= FL_FAKECLIENT;
	}
	e->v.flags |= FL_GODMODE | FL_NOTARGET;		// the others are to stay where they are
	if( e->v.flags & FL_FAKECLIENT ) g_engfuncs.pfnRunPlayerMove( e, e->v.v_angle, 0, 0, 0, 0, 0, (byte)( gpGlobals->frametime * 1000 ));
	CBaseEntity *pPlayer = CBaseEntity::Instance( e );
	const Pair &p = ways.pairs[hunt.next];
	CBaseMonster *pMonster = hunt.monster ? ((CBaseEntity *)hunt.monster)->MyMonsterPointer() : NULL;
	if( !hunt.began )
	{
		CVAR_SET_FLOAT( "nav_use", hunt.mode );
		UTIL_SetOrigin( &e->v, p.to + Vector( 0, 0, 37 ));
		e->v.velocity = g_vecZero;
		CBaseEntity *pNew = CBaseEntity::Create( (char *)hunt.kind.c_str(), p.from + Vector( 0, 0, 1 ), g_vecZero );
		if( !pNew ) { hunt.active = false; return; }
		hunt.monster = pNew;
		hunt.began = hunt.moved = gpGlobals->time;
		hunt.last = p.from;
		return;
	}
	const float time = gpGlobals->time - hunt.began;
	bool arrived = false;
	if( hunt.crate && !hunt.dropped && pMonster && !pMonster->FRouteClear() )
	{
		// 90 units before it
		const Vector way = pMonster->m_Route[pMonster->m_iRouteIndex].vecLocation - pMonster->pev->origin;
		CBaseEntity *pCrate = NULL;
		while(( pCrate = UTIL_FindEntityByClassname( pCrate, "func_pushable" )) && ( pCrate->pev->size.x > 80 || pCrate->pev->size.y > 80 || pCrate->pev->size.z < 24 )) {}
		if( pCrate && way.Length2D() > 150 && ( pPlayer->pev->origin - pMonster->pev->origin ).Length2D() > 180 )
		{
			const Vector at = pMonster->pev->origin + Vector( way.x, way.y, 0 ).Normalize() * 90;
			hunt.thing = pCrate;
			hunt.home = pCrate->pev->origin;
			UTIL_SetOrigin( pCrate->pev, pCrate->pev->origin + at + Vector( 0, 0, 2 ) - Vector( pCrate->Center().x, pCrate->Center().y, pCrate->pev->absmin.z ));
			hunt.dropped = true;
			if( hunt.mode ) hunt.crates++;
		}
	}
	if( pMonster && pMonster->IsAlive() )
	{
		if( hunt.one && pMonster->pev->nextthink <= gpGlobals->time + gpGlobals->frametime ) Hunt_Tell( pMonster, time );
		if( time > 1 && pMonster->m_hEnemy == NULL )
		{
			pMonster->m_hEnemy = pPlayer;
			pMonster->SetConditions( bits_COND_NEW_ENEMY );
		}
		pMonster->m_vecEnemyLKP = pPlayer->pev->origin;
		const Vector away = pPlayer->pev->origin - pMonster->pev->origin;
		arrived = away.Length2D() < 80 && fabs( away.z ) < 90;
		if(( pMonster->pev->origin - hunt.last ).Length() > 24 ) hunt.last = pMonster->pev->origin, hunt.moved = gpGlobals->time;
		if( !arrived && gpGlobals->time < hunt.moved + 12 && time < 20 + ( p.to - p.from ).Length() / 15 ) return;
	}
	if( hunt.tries && ( arrived || hunt.tries > 3 ))
	{
		hunt.opened += arrived;
		if( !arrived ) Say( "TEST hunt %d: does not arrive after everything in the way was opened, stands at %.0f %.0f %.0f: %s\n", (int)hunt.next, pMonster ? pMonster->pev->origin.x : 0, pMonster ? pMonster->pev->origin.y : 0,
			pMonster ? pMonster->pev->origin.z : 0, pMonster ? Nav_Why( pMonster, pPlayer->pev->origin + pPlayer->pev->mins ) : "gone" );
	}
	else if( arrived )
	{
		hunt.arrived[hunt.mode]++;
		hunt.seconds[hunt.mode] += time;
		if( hunt.mode && hunt.there[hunt.next] ) hunt.both++;
		if( !hunt.mode ) hunt.there[hunt.next] = 1;
	}
	else if( hunt.mode )
	{
		const Vector at = pMonster ? pMonster->pev->origin : g_vecZero;
		if( pMonster && !strncmp( Nav_Why( pMonster, pPlayer->pev->origin + pPlayer->pev->mins ), "in the way", 10 ))
		{
			// again, without that
			if( !hunt.tries++ ) hunt.cleared++;
			const std::vector<EHANDLE> things = g_navInTheWay;
			for( EHANDLE h : things )
			{
				CBaseEntity *pThing = h;
				if( !pThing ) continue;
				if( FClassnameIs( pThing->pev, "func_breakable" ) && !( pThing->pev->spawnflags & 1 ))
				{
					pThing->pev->takedamage = DAMAGE_YES;
					pThing->TakeDamage( pPlayer->pev, pPlayer->pev, 100000, DMG_BLAST );
				}
				else if( FClassnameIs( pThing->pev, "func_pushable" )) UTIL_SetOrigin( pThing->pev, pThing->pev->origin + Vector( 0, 0, 200 ));
				else if( !strncmp( STRING( pThing->pev->classname ), "func_door", 9 ) && hunt.tries == 1 && !pThing->IsLockedByMaster() ) pThing->Use( pPlayer, pPlayer, USE_ON, 1 );
				else UTIL_Remove( pThing );
			}
			hunt.moved = hunt.began = gpGlobals->time;
			return;
		}
		if( hunt.there[hunt.next] ) hunt.onlynodes++;
		Say( "TEST hunt %d%s: %.0f %.0f %.0f to %.0f %.0f %.0f, ends %.0f %.0f %.0f %s, %s: %s\n", (int)hunt.next, hunt.there[hunt.next] ? " ONLY WITH NODES" : "", p.from.x, p.from.y, p.from.z,
			p.to.x, p.to.y, p.to.z, at.x, at.y, at.z, pMonster && pMonster->m_pSchedule ? pMonster->m_pSchedule->pName : "gone",
			pMonster && ( pMonster->pev->flags & FL_ONGROUND ) ? "stands" : "in the air", pMonster ? Nav_Why( pMonster, pPlayer->pev->origin + pPlayer->pev->mins ) : "" );
		CBaseEntity *pOther = pMonster ? (CBaseEntity *)pMonster->m_hEnemy : NULL;
		if( pOther && pOther != pPlayer ) Say( "TEST hunt %d is after %s at %.0f %.0f %.0f instead\n", (int)hunt.next, STRING( pOther->pev->classname ), pOther->pev->origin.x, pOther->pev->origin.y, pOther->pev->origin.z );
	}
	if( hunt.monster ) UTIL_Remove( hunt.monster );
	hunt.monster = NULL;
	hunt.began = 0;
	hunt.tries = 0;
	if( hunt.dropped )
	{
		hunt.past[hunt.mode] += arrived;
		if( !arrived && hunt.thing ) Say( "TEST hunt %d does not get past the crate at %.0f %.0f %.0f, %.0f wide\n", (int)hunt.next, ((CBaseEntity *)hunt.thing )->Center().x, ((CBaseEntity *)hunt.thing )->Center().y,
			((CBaseEntity *)hunt.thing )->Center().z, ((CBaseEntity *)hunt.thing )->pev->size.x );
		if( hunt.thing ) UTIL_SetOrigin( ((CBaseEntity *)hunt.thing )->pev, hunt.home );
	}
	hunt.dropped = false;
	if( ++hunt.next < ways.pairs.size() ) return;
	hunt.next = 0;
	if( hunt.one ) hunt.mode = 1;
	if( hunt.mode++ == 0 ) return;
	hunt.active = false;
	CVAR_SET_FLOAT( "nav_use", 1 );
	Say( "TEST hunt %s: of %d, %d arrive with nodes in %.1f s, %d with the navmesh in %.1f s; %d with both, only with nodes %d; %d of %d more after breaking and opening what was in the way\n", hunt.kind.c_str(), (int)ways.pairs.size(),
		hunt.arrived[0], hunt.seconds[0] / Q_max( hunt.arrived[0], 1 ), hunt.arrived[1], hunt.seconds[1] / Q_max( hunt.arrived[1], 1 ), hunt.both, hunt.onlynodes, hunt.opened, hunt.cleared );
	if( hunt.crate ) Say( "TEST hunt: past a crate that fell on the way %d with nodes, %d with the navmesh, of %d\n", hunt.past[0], hunt.past[1], hunt.crates );
	Say( "TEST hunt: done\n" );
}

void NavTest_Frame( void )
{
	if( !ways_wait.empty() && Nav_NumAreas( 1 ))
	{
		SERVER_COMMAND( UTIL_VarArgs( "%s\n", ways_wait.c_str() ));
		ways_wait.clear();
	}
	if( hunt.active ) Hunt_Frame();
	if( ways.mode < 0 )
	{
		if( ways_done ) Say( "TEST ways: done\n" );
		ways_done = g_navTell = false;
		return;
	}
	while( ways.next < ways.pairs.size() && ways.walking < ways.most )
	{
		const Pair &p = ways.pairs[ways.next];
		CNavWalker *w = (CNavWalker *)CBaseEntity::Create( "test_walker", p.from, g_vecZero );
		if( !w ) return;
		UTIL_SetSize( w->pev, NAV_MINS[p.size], NAV_MAXS[p.size] );
		UTIL_SetOrigin( w->pev, p.from );
		w->pev->flags |= FL_ONGROUND;
		w->m_afCapability = p.size == 1 ? bits_CAP_DOORS_GROUP : 0;
		w->m_pair = (int)ways.next++;
		w->m_mode = ways.mode;
		w->m_tries = 0;
		w->m_began = w->m_moved = gpGlobals->time;
		w->m_again = 0;
		w->m_last = p.from;
		w->SetThink( &CBaseMonster::CallMonsterThink );
		w->pev->nextthink = gpGlobals->time + RANDOM_FLOAT( 0, 0.1f );
		ways.walking++;
		ways.sums[ways.mode][p.size].tried++;
	}
	if( ways.walking || ways.next < ways.pairs.size() ) return;
	for( int size = 0; size < 3; size++ )
	{
		const Run::Sum &s = ways.sums[ways.mode][size];
		if( s.tried ) Say( "TEST ways %s %s: %d of %d arrived (%.0f%%), %.2f s for 100 units, stood still %d times\n", ways.mode ? "navmesh" : "nodes", NAV_SIZES[size],
			s.arrived, s.tried, 100.0f * s.arrived / s.tried, s.way ? s.time / s.way * 100 : 0.0f, s.stood );
	}
	if( ways.mode == 0 )
	{
		ways.mode = 1;
		ways.next = 0;
		CVAR_SET_FLOAT( "nav_use", 1 );
		SERVER_COMMAND( "nav_info\n" );
		return;
	}
	int both = 0, onlynodes = 0, onlynav = 0;
	for( size_t i = 0; i < ways.pairs.size(); i++ )
	{
		both += ways.arrived[0][i] && ways.arrived[1][i];
		onlynav += !ways.arrived[0][i] && ways.arrived[1][i];
		if( !ways.arrived[0][i] || ways.arrived[1][i] ) continue;
		onlynodes++;
		Say( "TEST only with nodes: %d\n", (int)i );
	}
	Say( "TEST ways: both %d, only with nodes %d, only with the navmesh %d, none %d\n", both, onlynodes, onlynav, (int)ways.pairs.size() - both - onlynodes - onlynav );
	SERVER_COMMAND( "nav_info\n" );
	ways_done = true;
	ways.mode = -1;
}

// nav_wait [command]: when world.nav is there
static void Nav_Wait_f( void )
{
	ways_wait = CMD_ARGC() > 1 ? CMD_ARGS() : "nav_wait";
	if( CMD_ARGC() > 1 || !Nav_NumAreas( 1 )) return;
	ways_wait.clear();
	Say( "TEST nav: ready\n" );
}

// test_way <size> <from x y z> <to x y z>: one of them, step by step
static void Test_Way_f( void )
{
	if( !Cheats() || CMD_ARGC() < 8 ) return;
	Pair p;
	p.size = atoi( CMD_ARGV( 1 ));
	p.from = Vector( atof( CMD_ARGV( 2 )), atof( CMD_ARGV( 3 )), atof( CMD_ARGV( 4 )) + 0.5f );
	p.to = Vector( atof( CMD_ARGV( 5 )), atof( CMD_ARGV( 6 )), atof( CMD_ARGV( 7 )) + 0.5f );
	ways = Run();
	ways.pairs.push_back( p );
	ways.one = g_navTell = true;
	ways.mode = 1;
	for( auto &a : ways.arrived ) a.assign( 1, 0 );
}

void NavTest_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "nav_wait", Nav_Wait_f );
	g_engfuncs.pfnAddServerCommand( "test_way", Test_Way_f );
	g_engfuncs.pfnAddServerCommand( "test_hunt", Test_Hunt_f );
	g_engfuncs.pfnAddServerCommand( "test_region", Test_Region_f );
	g_engfuncs.pfnAddServerCommand( "test_cover", Test_Cover_f );
	g_engfuncs.pfnAddServerCommand( "nav_who", Nav_Who_f );
	g_engfuncs.pfnAddServerCommand( "test_hunt_one", Test_Hunt_One_f );
	g_engfuncs.pfnAddServerCommand( "test_steps", Test_Steps_f );
	g_engfuncs.pfnAddServerCommand( "test_ways", Test_Ways_f );
	g_engfuncs.pfnAddServerCommand( "test_slopes", Test_Slopes_f );
}
