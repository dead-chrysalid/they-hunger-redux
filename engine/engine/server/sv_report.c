/*
sv_report.c - what a player looks at, for bug reports (client/cl_report.c)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "common.h"
#include "server.h"

void SV_ReportAim( file_t *f, vec3_t start, vec3_t end )
{
	trace_t	tr;
	const char *texture;
	edict_t	*ent;
	int	i, used = 0;

	if( !SV_Active( ))
		return;
	tr = SV_Move( start, vec3_origin, vec3_origin, end, MOVE_NORMAL, SV_EdictNum( 1 ), false );
	for( i = 0; i < svgame.numEntities; i++ )
		used += SV_IsValidEdict( SV_EdictNum( i ));
	FS_Printf( f, "objects %d of %d\n", used, GI->max_edicts );
	if( tr.fraction == 1.0f )
	{
		FS_Printf( f, "aim nothing\n" );
		return;
	}
	FS_Printf( f, "aim %.1f %.1f %.1f, distance %.0f, normal %.2f %.2f %.2f%s\n", tr.endpos[0], tr.endpos[1], tr.endpos[2],
		VectorDistance( start, tr.endpos ), tr.plane.normal[0], tr.plane.normal[1], tr.plane.normal[2], tr.startsolid ? ", the camera is inside of something" : "" );
	ent = tr.ent;
	if( !SV_IsValidEdict( ent ))
		return;
	FS_Printf( f, "object %d %s name \"%s\" target \"%s\" model %s at %.1f %.1f %.1f\n", NUM_FOR_EDICT( ent ), SV_GetString( ent->v.classname ),
		SV_GetString( ent->v.targetname ), SV_GetString( ent->v.target ), SV_GetString( ent->v.model ), ent->v.origin[0], ent->v.origin[1], ent->v.origin[2] );
	texture = SV_TraceTexture( ent, start, end );
	if( texture )
		FS_Printf( f, "texture %s\n", texture );
}
