/*
 * Trunk colliders for the renderer's placed trees.
 *
 * The live editor's Trees tab writes rt/scenes/<map>/<map>.trees.json: one tree per line, with
 * the collider box it needs ("r": half width, "h": height). If the map has that file, the BSP's
 * tree entities (cycler_tree, cycler_tree_large; not the killable bleeding tree) lose their
 * collision, and a tree_collider is spawned per entry instead. "trees_reload" (sent by the editor
 * on every save) respawns them.
 */

#include "extdll.h"
#include "util.h"
#include "cbase.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#define TREE_COLLIDER_MODEL "models/props/vegetation/trees_large.mdl"

class CTreeCollider : public CBaseEntity
{
public:
	void Spawn( void )
	{
		Precache();
		// a model, so the entity is sent to the client and player movement prediction sees the
		// box (its textures are hidden by the renderer, which draws the tree itself)
		SET_MODEL( ENT( pev ), TREE_COLLIDER_MODEL );
		pev->solid = SOLID_BBOX;
		pev->movetype = MOVETYPE_NONE;
		pev->takedamage = DAMAGE_NO;
		UTIL_SetSize( pev, pev->mins, pev->maxs );
		UTIL_SetOrigin( pev, pev->origin );
	}
	void Precache( void ) { PRECACHE_MODEL( TREE_COLLIDER_MODEL ); }
	// respawned from the file on every map activation, including a restored save
	int ObjectCaps( void ) { return FCAP_DONT_SAVE; }
};

LINK_ENTITY_TO_CLASS( tree_collider, CTreeCollider )

// The trees and forest edges of another map (key "map") grow here, moved and turned like this entity.
class CInfoPlants : public CPointEntity
{
public:
	void KeyValue( KeyValueData *pkvd )
	{
		if( FStrEq( pkvd->szKeyName, "map" ))
		{
			pev->message = ALLOC_STRING( pkvd->szValue );
			pkvd->fHandled = TRUE;
		}
		else
			CPointEntity::KeyValue( pkvd );
	}
};

LINK_ENTITY_TO_CLASS( info_plants, CInfoPlants )

struct TreeColliderEntry
{
	float p[3];
	float r, h;
};

static bool TreeColliders_ReadFile( const char *map, std::vector<TreeColliderEntry> &out, bool &exists )
{
	exists = false;
	char gamedir[256] = "";
	GET_GAME_DIR( gamedir );
	const std::string rel = std::string( "rt/scenes/" ) + map + "/" + map + ".trees.json";
	const std::string candidates[] = { rel, "../" + rel, std::string( gamedir ) + "/../" + rel };

	FILE *f = NULL;
	for( const auto &c : candidates )
	{
		f = fopen( c.c_str(), "rb" );
		if( f )
			break;
	}
	if( !f )
		return false;
	exists = true;

	std::string text;
	char buf[4096];
	size_t n;
	while( ( n = fread( buf, 1, sizeof( buf ), f ) ) > 0 )
		text.append( buf, n );
	fclose( f );

	// objects of the "trees" array: { ..., "p": [ x, y, z ], ..., "r": R, "h": H }
	size_t pos = text.find( "\"trees\"" );
	while( pos != std::string::npos )
	{
		const size_t open = text.find( '{', pos );
		if( open == std::string::npos )
			break;
		const size_t close = text.find( '}', open );
		if( close == std::string::npos )
			break;
		const std::string obj = text.substr( open, close - open );
		pos = close + 1;

		TreeColliderEntry e = {};
		const size_t pk = obj.find( "\"p\"" );
		const size_t rk = obj.find( "\"r\"" );
		const size_t hk = obj.find( "\"h\"" );
		if( pk == std::string::npos )
			continue;
		const size_t br = obj.find( '[', pk );
		if( br == std::string::npos || sscanf( obj.c_str() + br + 1, " %f , %f , %f", &e.p[0], &e.p[1], &e.p[2] ) != 3 )
			continue;
		e.r = 12.0f;
		e.h = 128.0f;
		if( rk != std::string::npos )
			sscanf( obj.c_str() + obj.find( ':', rk ) + 1, " %f", &e.r );
		if( hk != std::string::npos )
			sscanf( obj.c_str() + obj.find( ':', hk ) + 1, " %f", &e.h );
		if( e.r <= 0.0f || e.h <= 0.0f )
			continue;
		out.push_back( e );
	}
	return true;
}

static void TreeColliders_SetCyclersSolid( bool solid )
{
	const char *classes[] = { "cycler_tree", "cycler_tree_large" };
	for( const char *cls : classes )
	{
		CBaseEntity *pEnt = NULL;
		while( ( pEnt = UTIL_FindEntityByClassname( pEnt, cls ) ) != NULL )
		{
			if( pEnt->pev->deadflag != DEAD_NO )
				continue;
			pEnt->pev->solid = solid ? SOLID_BBOX : SOLID_NOT;
			UTIL_SetOrigin( pEnt->pev, pEnt->pev->origin );
		}
	}
}

void TreeColliders_Rebuild( void )
{
	if( !gpGlobals->mapname || !STRING( gpGlobals->mapname )[0] )
		return;

	CBaseEntity *pEnt = NULL;
	while( ( pEnt = UTIL_FindEntityByClassname( pEnt, "tree_collider" ) ) != NULL )
		UTIL_Remove( pEnt );

	std::vector<TreeColliderEntry> trees;
	bool exists = false;
	TreeColliders_ReadFile( STRING( gpGlobals->mapname ), trees, exists );
	// a map from Blender: the trees of the maps it was made from, unless they were edited here
	CBaseEntity *pPlants = NULL;
	const bool edited = exists;
	while( !edited && ( pPlants = UTIL_FindEntityByClassname( pPlants, "info_plants" ) ) != NULL )
	{
		const float yaw = pPlants->pev->angles.y * ( M_PI / 180.0 );
		std::vector<TreeColliderEntry> some;
		bool there = false;
		TreeColliders_ReadFile( STRING( pPlants->pev->message ), some, there );
		exists |= there;
		for( TreeColliderEntry &t : some )
		{
			const float x = t.p[0], y = t.p[1];
			t.p[0] = x * cos( yaw ) - y * sin( yaw ) + pPlants->pev->origin.x;
			t.p[1] = x * sin( yaw ) + y * cos( yaw ) + pPlants->pev->origin.y;
			t.p[2] += pPlants->pev->origin.z;
			trees.push_back( t );
		}
	}
	TreeColliders_SetCyclersSolid( !exists );
	if( !exists )
		return;

	for( const TreeColliderEntry &t : trees )
	{
		CBaseEntity *c = CBaseEntity::Create( "tree_collider", Vector( t.p[0], t.p[1], t.p[2] ), g_vecZero, NULL );
		if( !c )
			continue;
		UTIL_SetSize( c->pev, Vector( -t.r, -t.r, 0 ), Vector( t.r, t.r, t.h ) );
		UTIL_SetOrigin( c->pev, c->pev->origin );
	}
	char msg[128];
	snprintf( msg, sizeof( msg ), "Trees: %d trunk colliders from the trees file\n", (int)trees.size() );
	g_engfuncs.pfnServerPrint( msg );
}

static void TreeColliders_Reload_f( void )
{
	TreeColliders_Rebuild();
}

void TreeColliders_Init( void )
{
	g_engfuncs.pfnAddServerCommand( "trees_reload", TreeColliders_Reload_f );
}
