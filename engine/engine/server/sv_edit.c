/*
sv_edit.c - the map editor and the entities of the running game. See mesh_edit.c
*/
#include "common.h"
#include "server.h"
#include "library.h"
#include "mesh_edit.h"

// which area of the map an entity was made for. The number tells when its place in the list went to another one
static struct
{
	char	zone[32];
	int	serial;
	string	map;
} sv_zones[MAX_EDICTS];

static struct
{
	edict_t	*ent;
	int	serial;
} sv_waters[MAX_MODELS];

typedef void (*MAPEDIT_SHIFT)( edict_t *ent, const float *delta );

void SV_EditSetZone( edict_t *ent, const char *zone )
{
	const int	i = NUM_FOR_EDICT( ent );

	Q_strncpy( sv_zones[i].zone, zone, sizeof( sv_zones[i].zone ));
	Q_strncpy( sv_zones[i].map, sv.name, sizeof( sv_zones[i].map ));
	sv_zones[i].serial = ent->serialnumber;
}

static qboolean SV_EditIsRunning( void )
{
	return sv.state == ss_active && svgame.edicts;
}

// Everything that belongs to the zone, or came later and is in it, goes along
void SV_EditMoveZone( const char *zone, const vec3_t mins, const vec3_t maxs, const vec3_t delta )
{
	MAPEDIT_SHIFT	shift;
	int		i, count = 0;

	if( !SV_EditIsRunning( )) return;
	shift = (MAPEDIT_SHIFT)COM_GetProcAddress( svgame.hInstance, "MapEdit_ShiftEntity" );
	for( i = svs.maxclients + 1; i < svgame.numEntities; i++ )
	{
		edict_t		*ent = EDICT_NUM( i );
		const qboolean	known = !Q_strcmp( sv_zones[i].map, sv.name ) && sv_zones[i].serial == ent->serialnumber;

		if( !SV_IsValidEdict( ent )) continue;
		if( known ? Q_strcmp( sv_zones[i].zone, zone ) != 0 : !BoundsIntersect( ent->v.origin, ent->v.origin, mins, maxs ) || VectorIsNull( ent->v.origin )) continue;
		if( ent->v.aiment && ent->v.movetype == MOVETYPE_FOLLOW ) continue;
		if( ent->v.owner && NUM_FOR_EDICT( ent->v.owner ) <= svs.maxclients && NUM_FOR_EDICT( ent->v.owner ) > 0 && !known ) continue;	// carried by the player
		if( shift ) shift( ent, delta );
		else VectorAdd( ent->v.origin, delta, ent->v.origin );
		SetBits( ent->v.effects, EF_NOINTERP );
		SV_LinkEdict( ent, false );
		count++;
	}
	if( !shift ) Con_Printf( S_WARN "the game library is older than the map editor: doors and lifts don't know their new places\n" );
}

void SV_EditWater( int model, const char *entity )
{
	const int	index = model + 1;	// see SV_SpawnServer
	edict_t	*ent;
	char	*text = (char *)entity, token[MAX_TOKEN];
	int	i;

	if( !SV_EditIsRunning() || index >= MAX_MODELS ) return;
	ent = sv_waters[index].ent;
	if( ent && ( !SV_IsValidEdict( ent ) || sv_waters[index].serial != ent->serialnumber || ent->v.modelindex != index )) ent = NULL;
	for( i = svs.maxclients + 1; !ent && i < svgame.numEntities; i++ )
	{
		edict_t	*other = EDICT_NUM( i );

		if( SV_IsValidEdict( other ) && other->v.modelindex == index ) ent = other;
	}
	if( ent && !entity )
	{
		SV_FreeEdict( ent );
		sv_waters[index].ent = NULL;
		return;
	}
	if( !entity ) return;
	if( !ent )
	{
		ent = SV_AllocEdict();
		text = COM_ParseFile( text, token, sizeof( token ));
		if( !SV_ParseEdict( &text, ent )) return;
		if( svgame.dllFuncs.pfnSpawn( ent ) == -1 )
		{
			if( !FBitSet( ent->v.flags, FL_KILLME )) SV_FreeEdict( ent );
			return;
		}
	}
	sv_waters[index].ent = ent;
	sv_waters[index].serial = ent->serialnumber;
	pfnSetModel( ent, va( "*%i", model ));	// its size
	SV_LinkEdict( ent, false );
}

void SV_EditGo( const vec3_t origin, const float *lookat )
{
	edict_t	*ent = SV_EditIsRunning() ? EDICT_NUM( 1 ) : NULL;

	if( !ent || !SV_IsValidEdict( ent )) return;
	VectorSubtract( origin, ent->v.view_ofs, ent->v.origin );
	VectorClear( ent->v.velocity );
	if( lookat )
	{
		vec3_t	direction;

		VectorSubtract( lookat, origin, direction );
		VectorAngles( direction, ent->v.angles );
		ent->v.angles[0] = -ent->v.angles[0];	// up is positive there
		if( ent->v.angles[0] < -180.0f ) ent->v.angles[0] += 360.0f;
		if( ent->v.angles[0] > 180.0f ) ent->v.angles[0] -= 360.0f;
		ent->v.fixangle = 1;
	}
	SetBits( ent->v.effects, EF_NOINTERP );
	SV_LinkEdict( ent, false );
}
