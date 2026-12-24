// They Hunger Redux regression checks, driven by tools/regress.py. See docs/regression-tests.md.
//
// test_run <list file> <folder> <seconds>
//   Visits every map in the list and writes <folder>/<map>.txt:
//     ent    what the map spawned
//     point  what is at a position (empty, solid, water, ...)
//     trace  the world's answer to a collision query
//     brush  the same for each door, wall and other brush entity
//     after  what is left when the map has run for a while
//   Quits when the list is done. Works without graphics.
//
// test_scenes <list file> <report> <seconds of game time for each>
//   What happens after a trigger was touched or a button was pressed? Each line of the list is one try on a fresh map:
//     <id> <map> <touch|use|start> <class> <x> <y> <z>      the middle of the object
//   A player without a window stands there, cannot be hurt and is not seen by monsters. The report has for each try
//     try <id> <found|missing>
//     <seconds> <fire|play|played|break|dead|made> <name> <more>
//     moved <name> <class> <x> <y> <z>                      how far things with a name went
//     player <x> <y> <z>
//   "start" touches nothing and tells what the map does by itself. Works without graphics; for maxplayers 1.
//
// test_state <label>
//   Prints the player and a summary of the map, for scripts that play the game.
// test_place <x> <y> <z> [yaw] [pitch]
//   Puts the player there.
// test_look <pitch> <yaw>
// test_route [speed] [seconds]
//   Takes the player past the node points of the map, always the nearest one that was not visited yet, on ways that are clear.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "regress.h"
#include "nodes.h"

#include <map>
#include <string>
#include <vector>
#include <stdio.h>

extern cvar_t *g_enable_cheats;
void ClientPutInServer( edict_t *pEntity );

namespace
{
const int WORLD_TRACES = 160;	// for each of the four hulls
const int BRUSH_TRACES = 2;	// for each hull and brush entity

struct Run
{
	bool active = false;
	std::vector<std::string> maps;
	size_t current = 0;
	std::string folder;
	float seconds = 0;
	int frames = 0;
	bool requested = false;	// the map command has been sent
} run;

struct SceneTry
{
	std::string id, map, how, type;
	Vector at;
};

struct Scenes
{
	bool active = false, requested = false, begun = false;
	std::vector<SceneTry> tries;
	size_t current = 0;
	std::string report;
	float seconds = 0;
	FILE *f = nullptr;
	edict_t *player = nullptr;
	std::map<int, Vector> places;	// of things with a name, when it began
} scenes;
const float SCENE_BEGINS = 2.0f;	// monsters have dropped to the floor

// The same numbers on every computer, whatever the game does with its own generator
struct Random
{
	unsigned int state;
	explicit Random( const char *seed ) : state( 2166136261u )
	{
		for( ; *seed; ++seed ) state = ( state ^ (unsigned char)*seed ) * 16777619u;
	}
	float Next()	// 0 to 1
	{
		state = state * 1664525u + 1013904223u;
		return (float)( state >> 8 ) / 16777216.0f;
	}
	float Range( float low, float high ) { return low + ( high - low ) * Next(); }
};

// eighths, so that positions survive being written down
float Snap( float v ) { return floorf( v * 8.0f + 0.5f ) / 8.0f; }

bool IsBrush( const edict_t *e )
{
	return e->v.modelindex != 0 && *( STRING( e->v.model )) == '*';
}

void WriteTrace( FILE *f, const char *kind, const char *name, int hull, const Vector &start, const Vector &end, edict_t *target )
{
	TraceResult tr;
	memset( &tr, 0, sizeof( tr ));
	g_engfuncs.pfnTraceModel( start, end, hull, target, &tr );
	fprintf( f, "%s %s %d  %.3f %.3f %.3f  %.3f %.3f %.3f  %.5f %d%d%d  %.4f %.4f %.4f\n", kind, name, hull,
		start.x, start.y, start.z, end.x, end.y, end.z, tr.flFraction, tr.fAllSolid ? 1 : 0, tr.fStartSolid ? 1 : 0,
		tr.fInWater ? 1 : 0, tr.vecPlaneNormal.x, tr.vecPlaneNormal.y, tr.vecPlaneNormal.z );
}

void WriteEntities( FILE *f )
{
	for( int i = 0; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !e->pvPrivateData || ( i > 0 && i <= gpGlobals->maxClients )) continue;
		const entvars_t &v = e->v;
		fprintf( f, "ent %s name=%s target=%s model=%s at=%.0f,%.0f,%.0f solid=%d move=%d flags=%d health=%.0f\n",
			STRING( v.classname ), STRING( v.targetname ), STRING( v.target ), STRING( v.model ),
			v.origin.x, v.origin.y, v.origin.z, v.solid, v.movetype, v.spawnflags, v.health );
	}
}

// The engine does not tell the game how large the world is, the map file does
bool WorldBounds( const char *map, Vector &low, Vector &high )
{
	const int MODELS = 14;	// lump number
	char path[128];
	snprintf( path, sizeof( path ), "maps/%s.bsp", map );
	int length = 0;
	byte *file = LOAD_FILE_FOR_ME( path, &length );
	bool found = false;
	if( file && length > 4 + 8 * ( MODELS + 1 ))
	{
		int offset;
		memcpy( &offset, file + 4 + 8 * MODELS, sizeof( offset ));
		if( offset > 0 && offset + 24 <= length )
		{
			memcpy( &low.x, file + offset, 12 );
			memcpy( &high.x, file + offset + 12, 12 );
			found = true;
		}
	}
	if( file ) FREE_FILE( file );
	return found;
}

// The places above are chosen by what is solid. To compare another way to collide, the questions have to be the
// recorded ones: <folder>/<map>.ask has lines of an earlier report, and is answered instead.
bool AnswerRecorded( FILE *f, const char *map )
{
	FILE *ask = fopen(( run.folder + "/" + map + ".ask" ).c_str(), "r" );
	if( !ask ) return false;
	char line[256], kind[16], model[16];
	while( fgets( line, sizeof( line ), ask ))
	{
		Vector a, b;
		int hull;
		if( sscanf( line, "point %f %f %f", &a.x, &a.y, &a.z ) == 3 )
		{
			fprintf( f, "point %.3f %.3f %.3f  %d\n", a.x, a.y, a.z, (int)POINT_CONTENTS( a ));
			continue;
		}
		if( sscanf( line, "%15s %15s %d %f %f %f %f %f %f", kind, model, &hull, &a.x, &a.y, &a.z, &b.x, &b.y, &b.z ) != 9 ) continue;
		edict_t *target = INDEXENT( 0 );
		for( int i = 1; model[0] == '*' && i < gpGlobals->maxEntities; ++i )
		{
			edict_t *e = INDEXENT( i );
			if( e && !e->free && FStrEq( STRING( e->v.model ), model )) { target = e; break; }
		}
		WriteTrace( f, kind, model, hull, a, b, target );
	}
	fclose( ask );
	return true;
}

void WriteCollision( FILE *f, const char *map )
{
	if( AnswerRecorded( f, map )) return;
	edict_t *world = INDEXENT( 0 );
	Random random( map );
	Vector low, high;
	if( !WorldBounds( map, low, high ))
	{
		fprintf( f, "no world bounds\n" );
		return;
	}

	for( int hull = 0; hull < 4; ++hull )
	{
		for( int i = 0; i < WORLD_TRACES; ++i )
		{
			// most of a map's box is solid rock: look for a place where something could be
			Vector start;
			int contents = CONTENTS_SOLID;
			for( int tries = 0; tries < 200 && contents == CONTENTS_SOLID; ++tries )
			{
				start = Vector( Snap( random.Range( low.x, high.x )), Snap( random.Range( low.y, high.y )), Snap( random.Range( low.z, high.z )));
				TraceResult tr;
				memset( &tr, 0, sizeof( tr ));
				g_engfuncs.pfnTraceModel( start, start, hull, world, &tr );
				if( !tr.fStartSolid && !tr.fAllSolid ) contents = POINT_CONTENTS( start );
			}
			if( hull == 0 ) fprintf( f, "point %.3f %.3f %.3f  %d\n", start.x, start.y, start.z, contents );

			// a fall, a step, or a shot
			Vector end = start;
			if( i % 4 == 0 ) end.z -= 1024;
			else
			{
				const float reach = i % 4 == 1 ? 32.0f : 1024.0f;
				end.x += Snap( random.Range( -reach, reach ));
				end.y += Snap( random.Range( -reach, reach ));
				end.z += Snap( random.Range( -reach, reach ) * 0.5f );
			}
			WriteTrace( f, "trace", "world", hull, start, end, world );
		}
	}

	for( int i = 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !IsBrush( e ) || ( e->v.solid != SOLID_BSP && e->v.solid != SOLID_TRIGGER )) continue;
		const Vector centre = ( e->v.absmin + e->v.absmax ) * 0.5f, half = ( e->v.absmax - e->v.absmin ) * 0.5f;
		for( int hull = 0; hull < 4; ++hull ) for( int n = 0; n < BRUSH_TRACES; ++n )
		{
			// through the middle, from outside
			Vector dir( random.Range( -1, 1 ), random.Range( -1, 1 ), random.Range( -1, 1 ));
			dir = dir.Normalize() * ( half.Length() + 96.0f );
			const Vector start( Snap( centre.x + dir.x ), Snap( centre.y + dir.y ), Snap( centre.z + dir.z ));
			const Vector end( Snap( centre.x - dir.x ), Snap( centre.y - dir.y ), Snap( centre.z - dir.z ));
			WriteTrace( f, "brush", STRING( e->v.model ), hull, start, end, e );
		}
	}
}

std::map<std::string, int> CountClasses()
{
	std::map<std::string, int> count;
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( e && !e->free && e->pvPrivateData ) ++count[*( STRING( e->v.classname )) ? STRING( e->v.classname ) : "(unnamed)"];
	}
	return count;
}

FILE *OpenReport( const char *mode )
{
	FILE *f = fopen(( run.folder + "/" + run.maps[run.current] + ".txt" ).c_str(), mode );
	if( !f ) ALERT( at_console, "test_run: cannot write to %s\n", run.folder.c_str() );
	return f;
}

void Test_Run_f( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 || CMD_ARGC() < 4 )
	{
		g_engfuncs.pfnServerPrint( "test_run <list file> <folder> <seconds>, needs sv_cheats 1\n" );
		return;
	}
	run = Run();
	if( FILE *f = fopen( CMD_ARGV( 1 ), "r" ))
	{
		char name[64];
		while( fscanf( f, "%63s", name ) == 1 ) run.maps.push_back( name );
		fclose( f );
	}
	run.folder = CMD_ARGV( 2 );
	run.seconds = (float)atof( CMD_ARGV( 3 ));
	run.active = !run.maps.empty();
	if( run.active )
	{
		run.requested = true;
		SERVER_COMMAND( UTIL_VarArgs( "map %s\n", run.maps[0].c_str() ));
	}
}

void Test_Scenes_f( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 || CMD_ARGC() < 4 )
	{
		g_engfuncs.pfnServerPrint( "test_scenes <list file> <report> <seconds>, needs sv_cheats 1\n" );
		return;
	}
	scenes = Scenes();
	if( FILE *f = fopen( CMD_ARGV( 1 ), "r" ))
	{
		char id[128], map[64], how[16], type[64];
		Vector at;
		while( fscanf( f, "%127s %63s %15s %63s %f %f %f", id, map, how, type, &at.x, &at.y, &at.z ) == 7 )
			scenes.tries.push_back( { id, map, how, type, at } );
		fclose( f );
	}
	scenes.f = fopen( CMD_ARGV( 2 ), "a" );
	scenes.seconds = (float)atof( CMD_ARGV( 3 ));
	scenes.active = scenes.f && !scenes.tries.empty();
	if( scenes.active )
	{
		scenes.requested = true;
		SERVER_COMMAND( UTIL_VarArgs( "map %s\n", scenes.tries[0].map.c_str() ));
	}
}

bool HasPlace( edict_t *e )
{
	return e && !e->free && e->pvPrivateData && *( STRING( e->v.targetname ));
}

void Scenes_Begin( const SceneTry &t )
{
	CBaseEntity *player = CBaseEntity::Instance( scenes.player );
	CBaseEntity *found = nullptr;
	float nearest = 6.0f;
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( HasPlace( e )) scenes.places[i] = e->v.origin;
		if( !e || e->free || !e->pvPrivateData || strcmp( STRING( e->v.classname ), t.type.c_str() )) continue;
		const float away = (( e->v.absmin + e->v.absmax ) * 0.5f - t.at ).Length();
		if( away < nearest ) { nearest = away; found = CBaseEntity::Instance( e ); }
	}
	fprintf( scenes.f, "try %s %s\n", t.id.c_str(), found || t.how == "start" ? "found" : "missing" );
	scenes.begun = true;
	g_engfuncs.pfnServerPrint( UTIL_VarArgs( "TEST scene %s\n", t.id.c_str() ));
	if( !found ) return;
	UTIL_SetOrigin( player->pev, t.at );
	// locked: what opens it is another try
	if( CBaseToggle *toggle = dynamic_cast<CBaseToggle *>( found )) toggle->m_sMaster = 0;
	if( t.how == "touch" ) found->Touch( player );
	else found->Use( player, player, USE_TOGGLE, 0 );
}

void Scenes_End()
{
	for( const auto &p : scenes.places )
	{
		edict_t *e = INDEXENT( p.first );
		if( !HasPlace( e )) continue;
		const Vector went = e->v.origin - p.second;
		if( went.Length() > 8.0f )
			fprintf( scenes.f, "moved %s %s %.0f %.0f %.0f\n", STRING( e->v.targetname ), STRING( e->v.classname ), went.x, went.y, went.z );
	}
	const Vector at = scenes.player->v.origin;
	fprintf( scenes.f, "player %.0f %.0f %.0f\ndone %s\n", at.x, at.y, at.z, scenes.tries[scenes.current].id.c_str() );
	fflush( scenes.f );
	scenes.requested = true;
	SERVER_COMMAND( UTIL_VarArgs( "kick #%d\n", GETPLAYERUSERID( scenes.player )));	// else it keeps its place
	if( ++scenes.current < scenes.tries.size() )
		SERVER_COMMAND( UTIL_VarArgs( "map %s\n", scenes.tries[scenes.current].map.c_str() ));
	else
	{
		scenes.active = false;
		fclose( scenes.f );
		scenes.f = nullptr;
		SERVER_COMMAND( "quit\n" );
	}
}

void Scenes_Frame()
{
	if( !scenes.active || scenes.requested ) return;
	const SceneTry &t = scenes.tries[scenes.current];
	if( !scenes.player )
	{
		scenes.player = g_engfuncs.pfnCreateFakeClient( "tester" );
		if( !scenes.player )
		{
			g_engfuncs.pfnServerPrint( "test_scenes: no place for a player\n" );
			scenes.active = false;
			return;
		}
		ClientPutInServer( scenes.player );
		scenes.player->v.flags |= FL_FAKECLIENT;
	}
	entvars_t &v = scenes.player->v;
	v.flags |= FL_GODMODE | FL_NOTARGET;
	v.movetype = MOVETYPE_NOCLIP;
	v.velocity = g_vecZero;
	g_engfuncs.pfnRunPlayerMove( scenes.player, v.v_angle, 0, 0, 0, 0, 0, (byte)( gpGlobals->frametime * 1000 ));
	// whoever breaks something stands in the middle of it: must not be between a blast and what it reaches
	if( t.how == "use" ) v.solid = SOLID_NOT;
	if( !scenes.begun && gpGlobals->time >= SCENE_BEGINS ) Scenes_Begin( t );
	else if( scenes.begun && gpGlobals->time >= SCENE_BEGINS + scenes.seconds ) Scenes_End();
}

// where to look, without moving: in a seat it is relative to that
void Test_Look_f( void )
{
	CBasePlayer *player = (CBasePlayer *)UTIL_PlayerByIndex( 1 );
	if( !player || CMD_ARGC() < 3 ) return;
	player->pev->v_angle = player->pev->angles = Vector( atof( CMD_ARGV( 1 )), atof( CMD_ARGV( 2 )), 0 );
	player->pev->fixangle = TRUE;
}

void Test_Place_f( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 || CMD_ARGC() < 4 ) return;
	if( CBaseEntity *p = UTIL_PlayerByIndex( 1 ))
	{
		UTIL_SetOrigin( p->pev, Vector( atof( CMD_ARGV( 1 )), atof( CMD_ARGV( 2 )), atof( CMD_ARGV( 3 ))));
		p->pev->velocity = g_vecZero;
		p->pev->angles = p->pev->v_angle = Vector( CMD_ARGC() > 5 ? atof( CMD_ARGV( 5 )) : 0, CMD_ARGC() > 4 ? atof( CMD_ARGV( 4 )) : 0, 0 );
		p->pev->fixangle = TRUE;
	}
}

struct Route
{
	std::vector<Vector> way;	// where to go, one after the other
	std::vector<bool> jump;
	size_t next = 0;
	float speed = 0, until = 0;
} route;

void Test_Route_f( void )
{
	CBaseEntity *p = UTIL_PlayerByIndex( 1 );
	if( !g_enable_cheats || g_enable_cheats->value == 0 || !p ) return;
	route = Route();
	std::vector<Vector> at;
	// one that has caught the player would not let go of them at the end
	for( edict_t *e = nullptr; !FNullEnt( e = FIND_ENTITY_BY_CLASSNAME( e, "monster_barnacle" )); ) e->v.flags |= FL_KILLME;
	for( int i = 1; i < gpGlobals->maxEntities; i++ )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !FStrEq( STRING( e->v.classname ), "info_node" )) continue;
		TraceResult tr;
		UTIL_TraceLine( e->v.origin + Vector( 0, 0, 8 ), e->v.origin - Vector( 0, 0, 400 ), ignore_monsters, p->edict(), &tr );
		if( !tr.fStartSolid ) at.push_back( tr.vecEndPos + Vector( 0, 0, 40 ));
	}
	// node points remove themselves once the graph is there
	if( (int)at.size() < WorldGraph.m_cNodes ) at.clear();
	for( int i = 0, all = at.empty() ? WorldGraph.m_cNodes : 0; i < all; i++ ) at.push_back( WorldGraph.m_pNodes[i].m_vecOrigin + Vector( 0, 0, 32 ));
	const int n = (int)at.size();
	std::vector<std::vector<std::pair<int, float>>> to( n );
	for( int i = 0; i < n; i++ )
		for( int j = 0; j < i; j++ )
		{
			const float d = ( at[i] - at[j] ).Length();
			if( d > 700 ) continue;
			TraceResult tr;
			UTIL_TraceLine( at[i], at[j], ignore_monsters, p->edict(), &tr );
			if( tr.flFraction < 1 || tr.fStartSolid ) continue;
			to[i].push_back( { j, d } );
			to[j].push_back( { i, d } );
		}
	std::vector<bool> seen( n );
	int here = -1;
	for( int i = 0; i < n; i++ )
		if( here < 0 || ( at[i] - p->pev->origin ).Length() < ( at[here] - p->pev->origin ).Length() ) here = i;
	float length = 0;
	int jumps = 0;
	if( here >= 0 ) route.way.push_back( at[here] ), route.jump.push_back( true ), seen[here] = true;
	while( here >= 0 )
	{
		// the nearest one along the ways
		std::vector<float> dist( n, 1e30f );
		std::vector<int> from( n, -1 );
		std::vector<bool> done( n );
		int goal = -1;
		dist[here] = 0;
		while( 1 )
		{
			int k = -1;
			for( int i = 0; i < n; i++ ) if( !done[i] && dist[i] < 1e29f && ( k < 0 || dist[i] < dist[k] )) k = i;
			if( k < 0 ) break;
			if( !seen[k] ) { goal = k; break; }
			done[k] = true;
			for( auto &l : to[k] ) if( dist[k] + l.second < dist[l.first] ) dist[l.first] = dist[k] + l.second, from[l.first] = k;
		}
		if( goal < 0 )
		{
			for( int i = 0; i < n; i++ )
				if( !seen[i] && to[i].size() && ( goal < 0 || ( at[i] - at[here] ).Length() < ( at[goal] - at[here] ).Length() )) goal = i;
			if( goal < 0 ) break;
			route.way.push_back( at[goal] ), route.jump.push_back( true );
			jumps++;
		}
		else
		{
			std::vector<int> steps;
			for( int i = goal; i != here; i = from[i] ) steps.push_back( i );
			for( size_t i = steps.size(); i--; ) route.way.push_back( at[steps[i]] ), route.jump.push_back( false );
			length += dist[goal];
		}
		seen[goal] = true;
		here = goal;
	}
	route.speed = CMD_ARGC() > 1 ? atof( CMD_ARGV( 1 )) : 320;
	route.until = gpGlobals->time + ( CMD_ARGC() > 2 ? atof( CMD_ARGV( 2 )) : 1e6f );
	char line[200];
	snprintf( line, sizeof( line ), "TEST route: %d points, %.0f units, %d jumps, %.0f seconds\n", n, length, jumps, length / route.speed );
	g_engfuncs.pfnServerPrint( line );
}

void Route_Frame( void )
{
	CBaseEntity *p = UTIL_PlayerByIndex( 1 );
	if( route.way.empty() || !p || gpGlobals->frametime <= 0 ) return;
	float left = route.speed * gpGlobals->frametime;
	Vector o = p->pev->origin, way( 0, 0, 0 );
	while( route.next < route.way.size() )
	{
		const Vector goal = route.way[route.next];
		way = goal - o;
		if( route.jump[route.next] ) o = goal, route.next++;
		else if( way.Length() <= left ) left -= way.Length(), o = goal, route.next++;
		else { o = o + way.Normalize() * left; break; }
	}
	if( route.next >= route.way.size() || gpGlobals->time > route.until )
	{
		g_engfuncs.pfnServerPrint( "TEST route: done\n" );
		route.way.clear();
		p->pev->movetype = MOVETYPE_WALK;
		return;
	}
	p->pev->movetype = MOVETYPE_NOCLIP;
	p->pev->velocity = g_vecZero;
	UTIL_SetOrigin( p->pev, o );
	if( way.Length2D() > 1 )
	{
		// turns like somebody who walks there
		const float turn = UTIL_AngleDiff( UTIL_VecToAngles( way ).y, p->pev->v_angle.y ), most = 270 * gpGlobals->frametime;
		p->pev->angles = p->pev->v_angle = Vector( 0, p->pev->v_angle.y + ( turn > most ? most : turn < -most ? -most : turn ), 0 );
		p->pev->fixangle = TRUE;
	}
}

void Test_State_f( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 ) return;
	const char *label = CMD_ARGC() > 1 ? CMD_ARGV( 1 ) : "-";
	char line[512];
	if( CBaseEntity *p = UTIL_PlayerByIndex( 1 ))
	{
		const entvars_t *v = p->pev;
		snprintf( line, sizeof( line ), "TEST %s %s player at %.3f %.3f %.3f speed %.3f %.3f %.3f ground %d water %d duck %d health %.0f\n",
			label, STRING( gpGlobals->mapname ), v->origin.x, v->origin.y, v->origin.z, v->velocity.x, v->velocity.y, v->velocity.z,
			( v->flags & FL_ONGROUND ) ? 1 : 0, v->waterlevel, ( v->flags & FL_DUCKING ) ? 1 : 0, v->health );
		g_engfuncs.pfnServerPrint( line );
	}
	for( const auto &c : CountClasses() )
	{
		snprintf( line, sizeof( line ), "TEST %s %s count %s %d\n", label, STRING( gpGlobals->mapname ), c.first.c_str(), c.second );
		g_engfuncs.pfnServerPrint( line );
	}
}
}

void Regress_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "test_run", Test_Run_f );
	g_engfuncs.pfnAddServerCommand( "test_scenes", Test_Scenes_f );
	g_engfuncs.pfnAddServerCommand( "test_state", Test_State_f );
	g_engfuncs.pfnAddServerCommand( "test_place", Test_Place_f );
	g_engfuncs.pfnAddServerCommand( "test_look", Test_Look_f );
	g_engfuncs.pfnAddServerCommand( "test_route", Test_Route_f );
}

void Regress_MapStarted( void )
{
	run.frames = 0;
	run.requested = false;
	route = Route();
	scenes.requested = scenes.begun = false;
	scenes.player = nullptr;
	scenes.places.clear();
}

void Regress_Event( const char *kind, const char *name, const char *more )
{
	if( !scenes.active || !scenes.begun || !scenes.f ) return;
	fprintf( scenes.f, "%.2f %s %s %s\n", gpGlobals->time - SCENE_BEGINS, kind, name && *name ? name : "-", more && *more ? more : "-" );
}

void Regress_Frame( void )
{
	Scenes_Frame();
	Route_Frame();
	if( !run.active || run.requested ) return;
	const std::string &map = run.maps[run.current];
	if( stricmp( STRING( gpGlobals->mapname ), map.c_str() )) return;

	if( ++run.frames == 1 )
	{
		// before anything has moved
		if( FILE *f = OpenReport( "w" ))
		{
			WriteEntities( f );
			WriteCollision( f, map.c_str() );
			fclose( f );
		}
	}
	if( gpGlobals->time < run.seconds ) return;

	if( FILE *f = OpenReport( "a" ))
	{
		for( const auto &c : CountClasses() ) fprintf( f, "after %s %d\n", c.first.c_str(), c.second );
		fprintf( f, "done\n" );
		fclose( f );
	}
	run.requested = true;
	if( ++run.current < run.maps.size() )
		SERVER_COMMAND( UTIL_VarArgs( "map %s\n", run.maps[run.current].c_str() ));
	else
	{
		run.active = false;
		SERVER_COMMAND( "quit\n" );
	}
}
