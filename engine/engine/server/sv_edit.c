/*
sv_edit.c - the map editor and the entities of the running game. See mesh_edit.c
*/
#include "common.h"
#include "server.h"
#include "library.h"
#include "mod_local.h"
#include "mesh_edit.h"
#include "mesh_map.h"
#include "sv_savewrite.h"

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

static struct
{
	edict_t	*ent;
	int	serial;
	string	map;
} sv_props[MAP_MAX_SLOTS];

#define EDIT_MAX_OBJECTS	16384

static struct
{
	edict_t	*ent;
	int	serial;
	string	map;
	qboolean	gone;
	int	effects, solid;		// before it was gone
} sv_objects[EDIT_MAX_OBJECTS];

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

void SV_EditSetProp( edict_t *ent, int slot )
{
	if( slot < 0 || slot >= MAP_MAX_SLOTS ) return;
	sv_props[slot].ent = ent;
	sv_props[slot].serial = ent->serialnumber;
	Q_strncpy( sv_props[slot].map, sv.name, sizeof( sv_props[slot].map ));
}

void SV_EditProp( int slot, int model, const char *entity )
{
	const int	index = model + 1;	// see SV_SpawnServer
	edict_t	*ent;
	char	*text = (char *)entity, token[MAX_TOKEN];
	int	i;

	if( !SV_EditIsRunning() || index <= 1 || index >= MAX_MODELS ) return;
	for( i = svs.maxclients + 1; i < svgame.numEntities; i++ )
	{
		qboolean	known;

		// after a saved game only the model tells which one it is
		ent = EDICT_NUM( i );
		known = sv_props[slot].ent == ent && sv_props[slot].serial == ent->serialnumber && !Q_strcmp( sv_props[slot].map, sv.name );
		if( SV_IsValidEdict( ent ) && ( known || ent->v.modelindex == index )) SV_FreeEdict( ent );
	}
	sv_props[slot].ent = NULL;
	if( !entity ) return;

	ent = SV_AllocEdict();
	text = COM_ParseFile( text, token, sizeof( token ));
	if( !SV_ParseEdict( &text, ent )) return;
	if( svgame.dllFuncs.pfnSpawn( ent ) == -1 )
	{
		if( !FBitSet( ent->v.flags, FL_KILLME )) SV_FreeEdict( ent );
		return;
	}
	SetBits( ent->v.effects, EF_NOINTERP );
	SV_LinkEdict( ent, false );
}

void SV_EditSetObject( edict_t *ent, int object )
{
	if( object < 0 || object >= EDIT_MAX_OBJECTS ) return;
	memset( &sv_objects[object], 0, sizeof( sv_objects[object] ));
	sv_objects[object].ent = ent;
	sv_objects[object].serial = ent->serialnumber;
	Q_strncpy( sv_objects[object].map, sv.name, sizeof( sv_objects[object].map ));
}

// the entity of an object, if it is still there
static edict_t *SV_EditObjectEntity( int object )
{
	if( !SV_EditIsRunning() || object < 0 || object >= EDIT_MAX_OBJECTS || !sv_objects[object].ent ) return NULL;
	if( Q_strcmp( sv_objects[object].map, sv.name ) || sv_objects[object].serial != sv_objects[object].ent->serialnumber ) return NULL;
	return SV_IsValidEdict( sv_objects[object].ent ) ? sv_objects[object].ent : NULL;
}

static void SV_EditPutObject( int object, edict_t *ent, const vec3_t delta, const float *angles, qboolean gone );

void SV_EditObject( int object, const vec3_t delta, const float *angles, qboolean gone )
{
	edict_t		*ent = SV_EditObjectEntity( object );

	if( ent ) SV_EditPutObject( object, ent, delta, angles, gone );
}

static void SV_EditPutObject( int object, edict_t *ent, const vec3_t delta, const float *angles, qboolean gone )
{
	MAPEDIT_SHIFT	shift;

	if( gone != sv_objects[object].gone )
	{
		sv_objects[object].gone = gone;
		if( gone )
		{
			sv_objects[object].effects = ent->v.effects;
			sv_objects[object].solid = ent->v.solid;
			ent->v.effects |= EF_NODRAW;
			ent->v.solid = SOLID_NOT;
		}
		else
		{
			ent->v.effects = sv_objects[object].effects;
			ent->v.solid = sv_objects[object].solid;
		}
	}
	shift = (MAPEDIT_SHIFT)COM_GetProcAddress( svgame.hInstance, "MapEdit_ShiftEntity" );
	if( shift ) shift( ent, delta );
	else VectorAdd( ent->v.origin, delta, ent->v.origin );
	if( angles ) VectorCopy( angles, ent->v.angles );
	SetBits( ent->v.effects, EF_NOINTERP );
	SV_LinkEdict( ent, false );
}

qboolean SV_EditObjectBox( int object, vec3_t mins, vec3_t maxs )
{
	const edict_t	*ent = SV_EditObjectEntity( object );
	int		i;

	if( !ent ) return false;
	VectorCopy( ent->v.absmin, mins );
	VectorCopy( ent->v.absmax, maxs );
	for( i = 0; i < 3; i++ )
	{
		// something without a size of its own, a decoration for example
		if( maxs[i] - mins[i] >= 8.0f ) continue;
		mins[i] = ent->v.origin[i] - ( i == 2 ? 2.0f : 12.0f );
		maxs[i] = ent->v.origin[i] + ( i == 2 ? 24.0f : 12.0f );
	}
	return true;
}

/*
A saved game has the entities, but not which object of the map each of them is: that is in <map>.HL5, for the editor. By name, because the
map may have been built or changed since then. And where the object was put when the game was saved: if it was moved later, or taken away,
its entity is brought up to date
*/
typedef struct
{
	int	index;		// in the table of the saved game
	uint	object, zone;	// hashes of names, 0: none
	int	prop;		// or -1
	int	gone, effects, solid;
	vec3_t	origin, angles;
} edit_saved_t;

#define EDIT_SAVED	0x31544445	// "EDT1"

static uint SV_EditHash( const char *a, const char *b )
{
	uint	hash = 2166136261u;

	for( ; *a; a++ ) hash = ( hash ^ (byte)*a ) * 16777619u;
	hash = ( hash ^ '/' ) * 16777619u;
	for( ; *b; b++ ) hash = ( hash ^ (byte)*b ) * 16777619u;
	return hash ? hash : 1;
}

void SV_EditSave( const SAVERESTOREDATA *table, savefile_t *file )
{
	const int		id = EDIT_SAVED;
	int		i, count = 0, *objects = Z_Malloc( svgame.numEntities * sizeof( int )), *props = Z_Malloc( svgame.numEntities * sizeof( int ));
	edit_saved_t	*all = Z_Calloc( table->tableCount * sizeof( *all ) + 1 );

	for( i = 0; i < svgame.numEntities; i++ ) objects[i] = props[i] = -1;
	for( i = 0; i < MAP_MAX_SLOTS; i++ )
	{
		const edict_t	*ent = sv_props[i].ent;

		if( ent && !Q_strcmp( sv_props[i].map, sv.name ) && SV_IsValidEdict( ent ) && sv_props[i].serial == ent->serialnumber ) props[NUM_FOR_EDICT( ent )] = i;
	}
	for( i = 0; i < EDIT_MAX_OBJECTS; i++ )
	{
		const edict_t	*ent = SV_EditObjectEntity( i );

		if( ent ) objects[NUM_FOR_EDICT( ent )] = i;
	}
	for( i = 0; i < table->tableCount; i++ )
	{
		const int		n = table->pTable[i].id;
		const edict_t	*ent;
		edit_saved_t	*s = &all[count];

		if( n <= svs.maxclients || n >= svgame.numEntities || !table->pTable[i].size ) continue;
		ent = EDICT_NUM( n );
		s->index = i;
		s->object = s->zone = 0;
		if( objects[n] >= 0 )
		{
			const char	*name, *zone;

			if( MapEdit_ObjectName( objects[n], &name, &zone, s->origin, s->angles )) s->object = SV_EditHash( zone, name );
			s->gone = sv_objects[objects[n]].gone;
			s->effects = sv_objects[objects[n]].effects;
			s->solid = sv_objects[objects[n]].solid;
		}
		if( !Q_strcmp( sv_zones[n].map, sv.name ) && sv_zones[n].serial == ent->serialnumber ) s->zone = SV_EditHash( "", sv_zones[n].zone );
		s->prop = props[n];
		if( s->object || s->zone || s->prop >= 0 ) count++;
	}
	SaveFile_Write( file, &id, sizeof( id ));
	SaveFile_Write( file, &count, sizeof( count ));
	SaveFile_Write( file, all, count * sizeof( *all ));
	Z_Free( objects );
	Z_Free( props );
	Z_Free( all );
}

void SV_EditLoad( const SAVERESTOREDATA *table, file_t *file )
{
	int		i, j, id = 0, count = 0, numobjects = 0;
	const char	*name, *zone;
	uint		*names;
	vec3_t		origin, angles, delta;

	if( FS_Read( file, &id, sizeof( id )) != sizeof( id ) || id != EDIT_SAVED || FS_Read( file, &count, sizeof( count )) != sizeof( count )) return;
	while( numobjects < EDIT_MAX_OBJECTS && MapEdit_ObjectName( numobjects, &name, &zone, origin, angles )) numobjects++;
	names = Z_Malloc( numobjects * sizeof( uint ) + 1 );
	for( i = 0; i < numobjects; i++ )
	{
		MapEdit_ObjectName( i, &name, &zone, origin, angles );
		names[i] = SV_EditHash( zone, name );
	}
	for( i = 0; i < count; i++ )
	{
		edit_saved_t	s;
		edict_t		*ent;

		if( FS_Read( file, &s, sizeof( s )) != sizeof( s )) break;
		if( s.index < 0 || s.index >= table->tableCount || !( ent = table->pTable[s.index].pent ) || !SV_IsValidEdict( ent )) continue;
		for( j = 0; s.zone && MapEdit_ZoneName( j, &zone ); j++ )
		{
			if( SV_EditHash( "", zone ) != s.zone ) continue;
			SV_EditSetZone( ent, zone );
			break;
		}
		if( s.prop >= 0 ) SV_EditSetProp( ent, s.prop );
		for( j = 0; s.object && j < numobjects && names[j] != s.object; j++ );
		if( !s.object || j == numobjects ) continue;
		SV_EditSetObject( ent, j );
		sv_objects[j].gone = s.gone;
		sv_objects[j].effects = s.effects;
		sv_objects[j].solid = s.solid;
		MapEdit_ObjectName( j, &name, &zone, origin, angles );
		VectorSubtract( origin, s.origin, delta );
		if( !VectorIsNull( delta ) || !VectorCompare( angles, s.angles ) || MapEdit_ObjectGone( j ) != ( s.gone != 0 ))
			SV_EditPutObject( j, ent, delta, VectorCompare( angles, s.angles ) || SV_ModelHandle( ent->v.modelindex )->type == mod_brush ? NULL : angles, MapEdit_ObjectGone( j ));
	}
	Z_Free( names );
}

int SV_EditPick( const vec3_t start, const vec3_t end, float *fraction )
{
	int	i, j, found = -1;

	if( !SV_EditIsRunning( )) return -1;
	for( i = 0; i < EDIT_MAX_OBJECTS; i++ )
	{
		const edict_t	*ent = SV_EditObjectEntity( i );
		const model_t	*mod;
		vec3_t		mins, maxs;
		float		enter = 0.0f, leave = *fraction;

		if( !ent || sv_objects[i].gone || FBitSet( ent->v.effects, EF_NODRAW ) || ent->v.modelindex <= 1 ) continue;
		mod = SV_ModelHandle( ent->v.modelindex );
		if( !mod || mod->type == mod_brush || !SV_EditObjectBox( i, mins, maxs )) continue;
		for( j = 0; j < 3; j++ )
		{
			const float	d = fabsf( end[j] - start[j] ) < 0.0001f ? 0.0001f : end[j] - start[j];
			const float	t0 = ( mins[j] - start[j] ) / d, t1 = ( maxs[j] - start[j] ) / d;

			enter = Q_max( enter, Q_min( t0, t1 ));
			leave = Q_min( leave, Q_max( t0, t1 ));
		}
		if( enter > leave || enter <= 0.0f ) continue;
		*fraction = enter;
		found = i;
	}
	return found;
}

int SV_EditTrace( const vec3_t start, const vec3_t end, float *fraction, vec3_t normal, vec3_t origin, char *zone, size_t size )
{
	int	i, found = 0;

	if( !SV_EditIsRunning( )) return 0;
	for( i = svs.maxclients + 1; i < svgame.numEntities; i++ )
	{
		edict_t		*ent = EDICT_NUM( i );
		model_t		*mod;
		msurface_t	*surf;
		vec3_t		from, to;
		float		at = *fraction;

		if( !SV_IsValidEdict( ent ) || FBitSet( ent->v.effects, EF_NODRAW ) || ent->v.modelindex <= 1 ) continue;
		mod = SV_ModelHandle( ent->v.modelindex );
		if( !mod || mod->type != mod_brush || mod->name[0] != '*' || FBitSet( mod->flags, MODEL_LIQUID )) continue;
		if( !Q_strncmp( STRING( ent->v.classname ), "trigger", 7 ) || ( ent->v.rendermode != kRenderNormal && ent->v.renderamt < 1.0f )) continue;
		VectorSubtract( start, ent->v.origin, from );
		VectorSubtract( end, ent->v.origin, to );
		surf = Mod_LineSurface( mod, from, to, &at );
		if( !surf || at >= *fraction || FBitSet( surf->flags, SURF_NODRAW )) continue;
		*fraction = at;
		found = Q_atoi( mod->name + 1 );
		VectorCopy( surf->plane->normal, normal );
		if( FBitSet( surf->flags, SURF_PLANEBACK )) VectorNegate( normal, normal );
		VectorCopy( ent->v.origin, origin );
		zone[0] = 0;
		if( !Q_strcmp( sv_zones[i].map, sv.name ) && sv_zones[i].serial == ent->serialnumber ) Q_strncpy( zone, sv_zones[i].zone, size );
	}
	return found;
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
