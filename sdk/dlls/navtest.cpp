// Tests for the ways of monsters, see docs/navmesh-progress.md. All need sv_cheats 1 and work without graphics.
//
// test_slopes [places] [seed]
//   Puts a box of each monster size on the ground at random places near things of the map and lets it take a step to eight sides. A step is
//   possible where there is ground that is not too steep and nothing in the way. Prints how many of those the engine refused, by the slope.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "navtest.h"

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
}

void NavTest_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "test_slopes", Test_Slopes_f );
}
