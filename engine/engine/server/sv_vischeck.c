/*
sv_vischeck.c - is something hidden that can be seen? Compares what the map says (mesh_vis.c) with the truth

	vis_check [places] [file] [seed]
	vis_learn [places] [seed]		the same, but adds what is missing to world.vis. Many places in short time, on all processors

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

#define CHECK_POINTS	VIS_TARGET_POINTS	// of an object

typedef vis_target_t	check_thing_t;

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

// Fallen out of the world. It is never seen, but it is missing where it should be
static qboolean Check_Lost( const mesh_t *mesh, const edict_t *ent )
{
	vec3_t	mins, maxs;

	Mesh_Bounds( mesh, mins, maxs );
	if( ent->v.absmax[2] > mins[2] - 1024.0f ) return false;
	Con_Printf( "LOST: %s \"%s\" has fallen out of the world at %.0f %.0f\n", SV_ClassName( ent ), STRING( ent->v.targetname ), ent->v.origin[0], ent->v.origin[1] );
	return true;
}

// How many pieces of geometry the renderer gets for it, about: gl_budget.c counts them
static int Check_Pieces( const edict_t *ent )
{
	model_t		*mod = SV_ModelHandle( ent->v.modelindex );
	const studiohdr_t	*head;
	int		i, k, count = 0;

	if( !mod ) return 0;
	if( mod->type == mod_brush )
	{
		for( i = 0; i < mod->nummodelsurfaces; i++ )
		{
			const mtexinfo_t	*info = mod->surfaces[mod->firstmodelsurface + i].texinfo;

			for( k = 0; k < i && mod->surfaces[mod->firstmodelsurface + k].texinfo->texture != info->texture; k++ );
			count += k == i;
		}
		return count;
	}
	if( mod->type != mod_studio || !( head = Mod_StudioExtradata( mod ))) return 0;
	for( i = 0; i < head->numbodyparts; i++ )
	{
		const mstudiobodyparts_t	*part = (const mstudiobodyparts_t *)((const byte *)head + head->bodypartindex ) + i;
		const int			which = ( ent->v.body / Q_max( part->base, 1 )) % Q_max( part->nummodels, 1 );

		if( part->nummodels > 0 ) count += ((const mstudiomodel_t *)((const byte *)head + part->modelindex ))[which].nummesh;
	}
	return count;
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
	return Mesh_Line( mesh, p, eye ) >= 1.0f && Mesh_IsOpen( mesh, eye ) && Mesh_FrontsAround( mesh, eye ) > 3;	// not outside of the map
}

static void SV_VisCheck_f( void )
{
	const int		wanted = Cmd_Argc() > 1 ? Q_atoi( Cmd_Argv( 1 )) : 400;
	FILE		*out = Cmd_Argc() > 2 ? fopen( Cmd_Argv( 2 ), "w" ) : NULL;
	const mesh_t	*mesh = SV_Active() ? Mesh_ForHull( &sv.worldmodel->hulls[0] ) : NULL;
	check_thing_t	*things;
	int		i, k, places = 0, tries, visible = 0, missing = 0, sent = 0, number = 0, lines = 0, badplaces = 0;
	double		started = Sys_DoubleTime();
	int		*pieces, pieces_all = 0, most = 0, blind = 0;
	vec3_t		most_at = { 0.0f };

	if( !mesh || !MeshVis_Ready( ))
	{
		Con_Printf( "vis_check: %s\n", mesh ? "not ready yet" : "not a map from Blender" );
		if( out ) fclose( out );
		return;
	}
	check_seed = Cmd_Argc() > 3 ? Q_atoi( Cmd_Argv( 3 )) : 4711;
	things = Mem_Calloc( host.mempool, svgame.numEntities * sizeof( *things ));
	pieces = Mem_Calloc( host.mempool, svgame.numEntities * sizeof( *pieces ));
	for( i = 1; i < svgame.numEntities; i++ )
	{
		const edict_t	*ent = EDICT_NUM( i );

		if( !SV_IsValidEdict( ent ) || i <= svs.maxclients || !ent->v.modelindex || FBitSet( ent->v.effects, EF_NODRAW ) || Check_Lost( mesh, ent )) continue;
		Check_Points( &things[i], mesh, ent );
		number += things[i].count > 0;
		pieces_all += pieces[i] = Check_Pieces( ent );
	}
	MeshVis_Strict( true );
	for( tries = 0; places < wanted && tries < wanted * 50; tries++ )
	{
		vec3_t	eye;
		byte	*set;
		int	bad = 0, here = 0;

		if( !Check_Place( mesh, eye )) continue;
		places++;
		set = MeshVis_Seen( eye, false );
		if( !set )
		{
			if( ++blind <= 8 ) Con_Printf( "BLIND: everything is sent to eyes at %.0f %.0f %.0f, %i lines end at a front\n", eye[0], eye[1], eye[2], Mesh_FrontsAround( mesh, eye ));
		}
		for( i = 1; i < svgame.numEntities; i++ )
		{
			const edict_t	*ent = EDICT_NUM( i );
			qboolean		seen;

			if( !things[i].count ) continue;
			seen = !set || MeshVis_BoxSeen( set, i, ent->v.absmin, ent->v.absmax );
			sent += seen;
			if( seen ) here += pieces[i];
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
		if( set && here > most )
		{
			most = here;
			VectorCopy( eye, most_at );
		}
	}
	MeshVis_Strict( false );
	Con_Printf( "MOST: %i pieces of geometry at %.0f %.0f %.0f, %i in the whole map. Everything is sent at %i places\n", most, most_at[0], most_at[1], most_at[2], pieces_all, blind );
	Con_Printf( "vis_check: %i places, %i objects, %.0f sent at each, %.0f really visible, %i missing (%.4f%% of the visible) at %i places, %.1f s\n", places, number,
		(float)sent / Q_max( places, 1 ), out ? (float)visible / Q_max( places, 1 ) : 0.0f, missing, out ? 100.0f * missing / Q_max( visible, 1 ) : 0.0f, badplaces, Sys_DoubleTime() - started );
	Mem_Free( pieces );
	Mem_Free( things );
	if( out ) fclose( out );
}

static void SV_VisLearn_f( void )
{
	const int		wanted = bound( 1, Cmd_Argc() > 1 ? Q_atoi( Cmd_Argv( 1 )) : 20000, 200000 );
	const mesh_t	*mesh = SV_Active() ? Mesh_ForHull( &sv.worldmodel->hulls[0] ) : NULL;
	check_thing_t	*things;
	vec3_t		*eyes, probe;
	byte		*set;
	int		i, places = 0, tries, number = 0, found;
	double		started = Sys_DoubleTime(), walked;

	if( !mesh || !MeshVis_Ready( ))
	{
		Con_Printf( "vis_learn: %s\n", mesh ? "not ready yet" : "not a map from Blender" );
		return;
	}
	check_seed = Cmd_Argc() > 2 ? Q_atoi( Cmd_Argv( 2 )) : 815;
	things = Mem_Calloc( host.mempool, svgame.numEntities * sizeof( *things ));
	eyes = Mem_Calloc( host.mempool, wanted * sizeof( *eyes ));
	for( tries = 0; places < wanted && tries < wanted * 50; tries++ )
		if( Check_Place( mesh, eyes[places] )) places++;
	walked = Sys_DoubleTime();
	// far away from everything: where the objects are is found out only if they are not near
	VectorSet( probe, 1e6f, 1e6f, 1e6f );
	MeshVis_Strict( true );
	MeshVis_Seen( probe, false );
	set = Mem_Calloc( host.mempool, VIS_SET_BYTES );
	for( i = 1; i < svgame.numEntities; i++ )
	{
		const edict_t	*ent = EDICT_NUM( i );

		if( !SV_IsValidEdict( ent ) || i <= svs.maxclients || !ent->v.modelindex || FBitSet( ent->v.effects, EF_NODRAW ) || Check_Lost( mesh, ent )) continue;
		things[number].number = i;
		Check_Points( &things[number], mesh, ent );
		MeshVis_BoxSeen( set, i, ent->v.absmin, ent->v.absmax );
		number += things[number].count > 0;
	}
	found = places ? MeshVis_Learn( eyes, places, things, number, check_seed ) : 0;
	MeshVis_Strict( false );
	Con_Printf( "vis_learn: %i places, %i objects, %i times something was hidden, %.1f s (%.1f to walk there)\n", places, number, found,
		Sys_DoubleTime() - started, walked - started );
	Mem_Free( set );
	Mem_Free( things );
	Mem_Free( eyes );
}

/*
vis_why: which objects are sent to the player here, and why. `vis_why all` with a line for each, `vis_why x y z` for eyes in another place
*/
static void SV_VisWhy_f( void )
{
	const edict_t	*player = SV_Active() ? EDICT_NUM( 1 ) : NULL;
	const char	*reasons[5] = { "near", "seen", "outside of the map", "huge", "in a wall or in too many rooms" };
	int		counts[5] = { 0 }, monsters[5] = { 0 }, i, k;
	const byte	*set;
	vec3_t		eye;

	if( !player || !MeshVis_Ready( )) return;
	if( Cmd_Argc() == 4 ) VectorSet( eye, Q_atof( Cmd_Argv( 1 )), Q_atof( Cmd_Argv( 2 )), Q_atof( Cmd_Argv( 3 )));
	else if( SV_IsValidEdict( player )) VectorAdd( player->v.origin, player->v.view_ofs, eye );
	else return;
	set = MeshVis_Seen( eye, false );
	if( !set )
	{
		Con_Printf( "vis_why: the player is outside, everything is sent\n" );
		return;
	}
	for( i = 2; i < svgame.numEntities; i++ )
	{
		const edict_t	*ent = EDICT_NUM( i );
		const char	*why;

		if( !SV_IsValidEdict( ent ) || !ent->v.modelindex || FBitSet( ent->v.effects, EF_NODRAW )) continue;
		why = MeshVis_Why( set, i, ent->v.absmin, ent->v.absmax );
		for( k = 0; k < 5 && Q_strcmp( why, reasons[k] ); k++ );
		if( k == 5 ) continue;
		counts[k]++;
		monsters[k] += FBitSet( ent->v.flags, FL_MONSTER ) != 0;
		if( Cmd_Argc() == 2 )
			Con_Printf( "SENT %i %s at %.0f %.0f %.0f: %s\n", i, SV_ClassName( ent ), ent->v.origin[0], ent->v.origin[1], ent->v.origin[2], why );
	}
	MeshVis_Explain( eye );
	for( k = 0; k < 5; k++ ) Con_Printf( "vis_why: %i objects, %i of them monsters: %s\n", counts[k], monsters[k], reasons[k] );
}

static char	check_wait[16][MAX_SYSPATH];
static int	check_waiting;

// runs commands as soon as it is known what can be seen, and the objects of the map have come to rest
static void SV_VisWait_f( void )
{
	if( check_waiting < ARRAYSIZE( check_wait )) Q_strncpy( check_wait[check_waiting++], Cmd_Args(), sizeof( check_wait[0] ));
}

void SV_VisCheckFrame( void )
{
	int	i, count = check_waiting;

	if( !count || sv.state != ss_active || sv.time < 3.0 || !MeshVis_Ready( )) return;
	check_waiting = 0;
	for( i = 0; i < count; i++ ) Cmd_ExecuteString( check_wait[i] );
}

void SV_VisCheckInit( void )
{
	Cmd_AddCommand( "vis_check", SV_VisCheck_f, "is something hidden that can be seen? [places] [file] [seed]" );
	Cmd_AddCommand( "vis_learn", SV_VisLearn_f, "look from places of the player at all objects, and add what was hidden to world.vis: [places] [seed]" );
	Cmd_AddCommand( "vis_why", SV_VisWhy_f, "which objects are sent to the player, and why: [all]" );
	Cmd_AddCommand( "vis_wait", SV_VisWait_f, "run a command when it is known what can be seen: <command>" );
}
