// Tests for the ways of monsters, see docs/navmesh-progress.md. All need sv_cheats 1 and work without graphics.
//
// test_slopes [places] [seed]
//   Puts a box of each monster size on the ground at random places near things of the map and lets it take a step to eight sides. A step is
//   possible where there is ground that is not too steep and nothing in the way. Prints how many of those the engine refused, by the slope.
//
// test_ways [pairs] [seed] [at once] [distance]
//   Test monsters of all three sizes walk from one random place near things of the map to another, first with the nodes, then with the navmesh.
//   Who arrives, how long does it take, how often do they stand still? Lines "TEST way" say what became of those that did not arrive.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "schedule.h"
#include "navmesh.h"
#include "navtest.h"
#include "animation.h"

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

std::vector<Vector> Things()
{
	std::vector<Vector> at;
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !e->pvPrivateData || !e->v.modelindex ) continue;
		at.push_back(( e->v.absmin + e->v.absmax ) * 0.5f );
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

struct Pair { int size; Vector from, to; };

struct Run
{
	std::vector<Pair> pairs;
	int mode = -1;		// 0 nodes, 1 navmesh
	size_t next = 0;
	int walking = 0, most = 40;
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
	pev->solid = SOLID_SLIDEBOX;
	pev->movetype = MOVETYPE_STEP;
	pev->health = 100;
	pev->takedamage = DAMAGE_NO;
	pev->flags |= FL_MONSTER;
	m_MonsterState = MONSTERSTATE_IDLE;
}

void CNavWalker::MonsterThink( void )
{
	pev->nextthink = gpGlobals->time + 0.1f;
	const Pair &p = ways.pairs[m_pair];
	const Vector away = p.to - pev->origin;
	if( away.Length2D() < 40 && fabs( away.z ) < 40 ) { End( true, "" ); return; }
	if( gpGlobals->time > m_began + 12 + ( p.to - p.from ).Length() / WALK_SPEED * 5 ) { End( false, "time is over" ); return; }
	if(( pev->origin - m_last ).Length() > 12 ) m_last = pev->origin, m_moved = gpGlobals->time;
	else if( gpGlobals->time > m_moved + 1.5f && m_flMoveWaitFinished < gpGlobals->time )
	{
		ways.sums[m_mode][p.size].stood++;
		m_moved = gpGlobals->time;
	}
	m_flGroundSpeed = WALK_SPEED;
	pev->framerate = 1;
	if( !FBitSet( pev->flags, FL_ONGROUND )) return;	// falls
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
	else Say( "TEST way %d %s %s: %.0f %.0f %.0f to %.0f %.0f %.0f, ends %.0f %.0f %.0f, %s\n", m_pair, m_mode ? "navmesh" : "nodes", NAV_SIZES[p.size],
		p.from.x, p.from.y, p.from.z, p.to.x, p.to.y, p.to.z, pev->origin.x, pev->origin.y, pev->origin.z, why );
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

std::string ways_wait;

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
	const float distance = CMD_ARGC() > 4 ? atof( CMD_ARGV( 4 )) : 1200;
	ways = Run();
	if( CMD_ARGC() > 3 ) ways.most = atoi( CMD_ARGV( 3 ));
	const std::vector<Vector> things = Things();
	CBaseEntity *box = CBaseEntity::Create( "info_target", things[0], g_vecZero );
	box->pev->solid = SOLID_SLIDEBOX;
	box->pev->movetype = MOVETYPE_STEP;
	for( int tries = 0; ways.pairs.size() < wanted && tries < (int)wanted * 400; tries++ )
	{
		Pair p;
		p.size = ways.pairs.size() % 5 == 3 ? 0 : ways.pairs.size() % 5 == 4 ? 2 : 1;	// most are people
		if( !StandNear( things, 400, p.size, box->edict(), p.from )) continue;
		const std::vector<Vector> here( 1, p.from );
		bool found = false;
		for( int k = 0; k < 30 && !found; k++ )
			found = StandNear( things, 400, p.size, box->edict(), p.to ) && ( p.to - p.from ).Length() < distance && ( p.to - p.from ).Length() > 150;
		if( !found ) for( int k = 0; k < 30 && !found; k++ )
			found = StandNear( here, distance, p.size, box->edict(), p.to ) && ( p.to - p.from ).Length() > 150;
		if( found ) ways.pairs.push_back( p );
	}
	UTIL_Remove( box );
	for( auto &a : ways.arrived ) a.assign( ways.pairs.size(), 0 );
	ways.mode = 0;
	CVAR_SET_FLOAT( "nav_use", 0 );
	Say( "TEST ways: %d pairs\n", (int)ways.pairs.size() );
}
}

void NavTest_Frame( void )
{
	if( !ways_wait.empty() && Nav_NumAreas( 1 ))
	{
		SERVER_COMMAND( UTIL_VarArgs( "%s\n", ways_wait.c_str() ));
		ways_wait.clear();
	}
	if( ways.mode < 0 ) return;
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
	SERVER_COMMAND( "echo TEST ways: done\n" );
	ways.mode = -1;
}

void NavTest_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "test_ways", Test_Ways_f );
	g_engfuncs.pfnAddServerCommand( "test_slopes", Test_Slopes_f );
}
