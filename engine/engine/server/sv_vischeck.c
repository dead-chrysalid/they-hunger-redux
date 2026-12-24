/*
sv_vischeck.c - is something hidden that can be seen? Compares what the map says (mesh_vis.c) with the truth

	vis_check [places] [file]

Goes to places where a player can stand: from every object some steps in random directions, on the ground. From the eyes there, lines go to
many points of each object of the map, to its corners and its surface. If one arrives and the object would not be sent to the client, it is
missing. Walls count, doors and other objects do not: they can move.
*/
#include <stdio.h>
#include "common.h"
#include "server.h"
#include "mod_local.h"
#include "mesh_trace.h"
#include "mesh_vis.h"

#define CHECK_POINTS	96	// of an object

typedef struct
{
	int	count;
	vec3_t	at[CHECK_POINTS];
} check_thing_t;

static uint	check_seed;

static float Check_Random( float low, float high )
{
	check_seed ^= check_seed << 13;
	check_seed ^= check_seed >> 17;
	check_seed ^= check_seed << 5;
	return low + ( high - low ) * ( check_seed % 65536 ) / 65535.0f;
}

static void Check_Add( check_thing_t *t, const mesh_t *mesh, const vec3_t at )
{
	if( t->count < CHECK_POINTS && Mesh_IsOpen( mesh, at ))
	{
		VectorCopy( at, t->at[t->count] );
		t->count++;
	}
}

static void Check_Points( check_thing_t *t, const mesh_t *mesh, const edict_t *ent )
{
	const model_t	*mod = SV_ModelHandle( ent->v.modelindex );
	vec3_t		p, middle;
	int		i, j, tries;

	t->count = 0;
	if( mod && mod->type == mod_brush && VectorIsNull( ent->v.angles ))
	{
		// its surface, just in front of it
		for( tries = 0; tries < CHECK_POINTS && mod->nummodelsurfaces; tries++ )
		{
			const msurface_t	*surf = &mod->surfaces[mod->firstmodelsurface + (int)Check_Random( 0, mod->nummodelsurfaces - 0.01f )];
			float		sum = 0.0f;

			if( surf->numedges < 3 || FBitSet( surf->flags, SURF_NODRAW )) continue;
			VectorClear( p );
			for( i = 0; i < surf->numedges; i++ )
			{
				const int		e = mod->surfedges[surf->firstedge + i];
				const float	*v = mod->vertexes[e >= 0 ? mod->edges[e].v[0] : mod->edges[-e].v[1]].position;
				const float	w = Check_Random( 0.02f, 1.0f );

				VectorMA( p, w, v, p );
				sum += w;
			}
			VectorScale( p, 1.0f / sum, p );
			VectorMA( p, FBitSet( surf->flags, SURF_PLANEBACK ) ? -1.0f : 1.0f, surf->plane->normal, p );
			VectorAdd( p, ent->v.origin, p );
			Check_Add( t, mesh, p );
		}
		return;
	}
	VectorAverage( ent->v.absmin, ent->v.absmax, middle );
	Check_Add( t, mesh, middle );
	for( tries = 0; tries < 24; tries++ )
	{
		for( j = 0; j < 3; j++ ) p[j] = Check_Random( ent->v.absmin[j] + 2.0f, ent->v.absmax[j] - 2.0f );
		// a part of it that is on the same side of the wall
		if( Mesh_Line( mesh, middle, p ) >= 1.0f ) Check_Add( t, mesh, p );
	}
}

// some steps away from something, on the ground
static qboolean Check_Place( const mesh_t *mesh, vec3_t eye )
{
	const edict_t	*from = EDICT_NUM( 1 + (int)Check_Random( 0, svgame.numEntities - 2 ));
	vec3_t		p, to;
	int		steps;
	trace_t		tr;

	if( !SV_IsValidEdict( from )) return false;
	if( from->v.modelindex ) VectorAverage( from->v.absmin, from->v.absmax, p );
	else VectorCopy( from->v.origin, p );
	if( VectorIsNull( p )) return false;
	p[2] += 16.0f;
	if( !Mesh_IsOpen( mesh, p )) return false;
	for( steps = (int)Check_Random( 1, 4.99f ); steps > 0; steps-- )
	{
		const float	yaw = Check_Random( 0, M_PI2 ), far_ = Check_Random( 32.0f, 700.0f );

		VectorSet( to, p[0] + cos( yaw ) * far_, p[1] + sin( yaw ) * far_, p[2] );
		tr = SV_Move( p, svgame.pmove->player_mins[1], svgame.pmove->player_maxs[1], to, MOVE_NOMONSTERS, NULL, false );
		if( tr.allsolid || tr.startsolid ) return false;
		VectorCopy( tr.endpos, p );
		VectorSet( to, p[0], p[1], p[2] - 2000.0f );
		tr = SV_Move( p, svgame.pmove->player_mins[1], svgame.pmove->player_maxs[1], to, MOVE_NOMONSTERS, NULL, false );
		if( tr.fraction == 1.0f || tr.allsolid ) return false;
		VectorCopy( tr.endpos, p );
	}
	// ducking, standing or in the middle of a jump
	VectorCopy( p, eye );
	eye[2] += Check_Random( 12.0f, 110.0f );
	return Mesh_Line( mesh, p, eye ) >= 1.0f && Mesh_IsOpen( mesh, eye );
}

static void SV_VisCheck_f( void )
{
	const int		wanted = Cmd_Argc() > 1 ? Q_atoi( Cmd_Argv( 1 )) : 400;
	FILE		*out = Cmd_Argc() > 2 ? fopen( Cmd_Argv( 2 ), "w" ) : NULL;
	const mesh_t	*mesh = SV_Active() ? Mesh_ForHull( &sv.worldmodel->hulls[0] ) : NULL;
	check_thing_t	*things;
	int		i, k, places = 0, tries, visible = 0, missing = 0, sent = 0, number = 0, lines = 0, badplaces = 0;
	double		started = Sys_DoubleTime();

	if( !mesh || !MeshVis_Ready( ))
	{
		Con_Printf( "vis_check: %s\n", mesh ? "not ready yet" : "not a map from Blender" );
		if( out ) fclose( out );
		return;
	}
	check_seed = Cmd_Argc() > 3 ? Q_atoi( Cmd_Argv( 3 )) : 4711;
	things = Mem_Calloc( host.mempool, svgame.numEntities * sizeof( *things ));
	for( i = 1; i < svgame.numEntities; i++ )
	{
		const edict_t	*ent = EDICT_NUM( i );

		if( !SV_IsValidEdict( ent ) || i <= svs.maxclients || !ent->v.modelindex || FBitSet( ent->v.effects, EF_NODRAW )) continue;
		Check_Points( &things[i], mesh, ent );
		number += things[i].count > 0;
	}
	for( tries = 0; places < wanted && tries < wanted * 50; tries++ )
	{
		vec3_t	eye;
		byte	*set;
		int	bad = 0;

		if( !Check_Place( mesh, eye )) continue;
		places++;
		set = MeshVis_Seen( eye, false );
		for( i = 1; i < svgame.numEntities; i++ )
		{
			const edict_t	*ent = EDICT_NUM( i );
			qboolean		seen;

			if( !things[i].count ) continue;
			seen = !set || MeshVis_BoxSeen( set, i, ent->v.absmin, ent->v.absmax );
			sent += seen;
			if( seen && !out ) continue;	// nothing can be wrong with it
			for( k = 0; k < things[i].count; k++, lines++ )
				if( Mesh_Line( mesh, eye, things[i].at[k] ) >= 1.0f ) break;
			if( k == things[i].count ) continue;
			visible++;
			if( seen ) continue;
			missing++;
			bad++;
			if( out ) fprintf( out, "%.0f %.0f %.0f misses %i %s %s at %.0f %.0f %.0f, %.0f away\n", eye[0], eye[1], eye[2], i, SV_ClassName( ent ),
				STRING( ent->v.model ), things[i].at[k][0], things[i].at[k][1], things[i].at[k][2], VectorDistance( eye, things[i].at[k] ));
		}
		badplaces += bad > 0;
	}
	Con_Printf( "vis_check: %i places, %i objects, %.0f sent at each, %.0f really visible, %i missing (%.4f%% of the visible) at %i places, %.1f s\n", places, number,
		(float)sent / Q_max( places, 1 ), out ? (float)visible / Q_max( places, 1 ) : 0.0f, missing, out ? 100.0f * missing / Q_max( visible, 1 ) : 0.0f, badplaces, Sys_DoubleTime() - started );
	Mem_Free( things );
	if( out ) fclose( out );
}

static char	check_wait[MAX_SYSPATH];

// runs a command as soon as it is known what can be seen, and the objects of the map have come to rest
static void SV_VisWait_f( void )
{
	Q_strncpy( check_wait, Cmd_Args(), sizeof( check_wait ));
}

void SV_VisCheckFrame( void )
{
	char	command[MAX_SYSPATH];

	if( !check_wait[0] || sv.state != ss_active || sv.time < 3.0 || !MeshVis_Ready( )) return;
	Q_strncpy( command, check_wait, sizeof( command ));
	check_wait[0] = 0;
	Cmd_ExecuteString( command );
}

void SV_VisCheckInit( void )
{
	Cmd_AddCommand( "vis_check", SV_VisCheck_f, "is something hidden that can be seen? [places] [file] [seed]" );
	Cmd_AddCommand( "vis_wait", SV_VisWait_f, "run a command when it is known what can be seen: <command>" );
}
