/*
cl_report.c - bug reports of a player: one key, a few words, everything that is needed to find the place again

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "common.h"
#include "client.h"
#include "../server/sv_savewrite.h"
#include "server.h"
#include <time.h>

/*
bug_report               a picture and a saved game, then the game waits for a few words
bug_report_begin         the same without a text box, for a window that has its own (F10)
bug_report_end [words]   writes the report
bug_report_cancel
bug_goto <name>          to the place of a report, on any map

Reports are folders in <game>/reports, read with tools/reports.py:
report.txt, picture.png, settings.txt, console.txt, game.sav
*/

#define REPORT_SAVE		"bugreport"

static struct
{
	int	frame;		// 0: nothing goes on. Counts the frames since the key
	qboolean	box;		// the text box of the game is used
	qboolean	paused;		// by us
	string	folder;		// reports/they5_20261224_021500
	vec3_t	org, ang;		// where it was seen from
	float	fps;
	string	go;		// waits for a map
	vec3_t	goorg, goang;
	int	gowait;
} report;

static void CL_ReportPause( qboolean on )
{
	if( on == report.paused )
		return;
	if( on && ( cl.paused || !SV_Active( )))
		return;
	Cbuf_AddText( "pause\n" );
	report.paused = on;
}

static void CL_ReportDone( void )
{
	CL_ReportPause( false );
	report.frame = 0;
}

static void CL_ReportStart( qboolean box )
{
	file_t	*f;
	time_t	now = time( NULL );
	char	stamp[32];

	if( report.frame )
		return;
	if( cls.state != ca_active || cl.background || !SV_Active( ))
	{
		Con_Printf( "A report needs a running game\n" );
		return;
	}
	strftime( stamp, sizeof( stamp ), "%Y%m%d_%H%M%S", localtime( &now ));
	Q_snprintf( report.folder, sizeof( report.folder ), "reports/%s_%s", clgame.mapname, stamp );
	// also makes the folder, which the renderer needs for the picture
	f = FS_Open( va( "%s/report.txt", report.folder ), "w", true );
	if( !f )
	{
		Con_Printf( S_ERROR "can't write %s/report.txt\n", report.folder );
		return;
	}
	FS_Printf( f, "text (not finished)\nstate unfinished\nmap %s\n", clgame.mapname );
	FS_Close( f );
	VectorCopy( refState.vieworg, report.org );
	VectorCopy( refState.viewangles, report.ang );
	report.fps = host.realframetime > 0.0 ? 1.0 / host.realframetime : 0.0;
	report.box = box;
	report.frame = 1;
	Cbuf_AddText( va( "rt_bench_capture \"%s/%s/picture.png\"\n", GI->gamefolder, report.folder ));
}

/*
every frame: the picture first, then the saved game, then the words
*/
void CL_ReportFrame( void )
{
	if( report.gowait && cls.state == ca_active && !cl.background && !Q_stricmp( clgame.mapname, report.go ) && --report.gowait == 0 )
	{
		Cbuf_AddText( va( "test_place %g %g %g %g\ntest_look %g %g\n", report.goorg[0], report.goorg[1], report.goorg[2], report.goang[1], report.goang[0], report.goang[1] ));
	}
	if( !report.frame )
		return;
	if( cls.state != ca_active )
	{
		report.frame = 0;
		report.paused = false;
		return;
	}
	report.frame++;
	if( report.frame == 4 )
	{
		FS_Delete( DEFAULT_SAVE_DIRECTORY REPORT_SAVE ".sav" );
		Cbuf_AddText( "save " REPORT_SAVE "\n" );
	}
	else if( report.frame == 6 )
	{
		CL_ReportPause( true );
		if( report.box )
			Con_ReportMode();
	}
}

qboolean CL_ReportActive( void )
{
	return report.frame != 0 && report.box;
}

void CL_ReportCancel( void )
{
	if( !report.frame )
		return;
	FS_Delete( va( "%s/picture.png", report.folder ));
	FS_Delete( va( "%s/report.txt", report.folder ));
	SaveFile_Finish();
	FS_Delete( DEFAULT_SAVE_DIRECTORY REPORT_SAVE ".sav" );
	Con_Printf( "No report\n" );
	CL_ReportDone();
}

void CL_ReportEnd( const char *words )
{
	file_t	*f;
	vec3_t	forward, end;
	cl_entity_t *player = CL_GetLocalPlayer();
	string	name;

	if( !report.frame )
		return;
	f = FS_Open( va( "%s/report.txt", report.folder ), "w", true );
	if( !f )
	{
		Con_Printf( S_ERROR "can't write %s/report.txt\n", report.folder );
		CL_ReportDone();
		return;
	}
	FS_Printf( f, "text %s\n", words );
	FS_Printf( f, "state new\n" );
	FS_Printf( f, "map %s\n", clgame.mapname );
	FS_Printf( f, "camera %.1f %.1f %.1f %.1f %.1f %.1f\n", report.org[0], report.org[1], report.org[2], report.ang[0], report.ang[1], report.ang[2] );
	if( player )
		FS_Printf( f, "player %.1f %.1f %.1f\n", player->origin[0], player->origin[1], player->origin[2] );
	FS_Printf( f, "velocity %.0f %.0f %.0f\n", cl.simvel[0], cl.simvel[1], cl.simvel[2] );
	FS_Printf( f, "game time %.1f, %.0f frames per second, %dx%d\n", cl.time, report.fps, refState.width, refState.height );
	AngleVectors( report.ang, forward, NULL, NULL );
	VectorMA( report.org, 8192.0f, forward, end );
	SV_ReportAim( f, report.org, end );
	Q_snprintf( name, sizeof( name ), "maps/%s/world.glb", clgame.mapname );
	if( FS_FileExists( name, false ))
		FS_Printf( f, "world %d bytes, %d\n", (int)FS_FileSize( name, false ), (int)FS_FileTime( name, false ));
	FS_Printf( f, "engine built %s %s\n", __DATE__, __TIME__ );
	FS_Close( f );

	f = FS_Open( va( "%s/console.txt", report.folder ), "w", true );
	if( f )
	{
		Con_WriteLines( f, 80 );
		FS_Close( f );
	}
	Cbuf_AddText( va( "rt_snapshot_facts \"%s/%s/settings.txt\"\n", GI->gamefolder, report.folder ));
	SaveFile_Finish();
	if( FS_FileExists( DEFAULT_SAVE_DIRECTORY REPORT_SAVE ".sav", true ))
		FS_Rename( DEFAULT_SAVE_DIRECTORY REPORT_SAVE ".sav", va( "%s/game.sav", report.folder ));
	Con_Printf( "Report saved: %s\n", report.folder );
	CL_ReportDone();
}

static void CL_BugReport_f( void )
{
	CL_ReportStart( true );
}

static void CL_BugReportBegin_f( void )
{
	CL_ReportStart( false );
}

static void CL_BugReportEnd_f( void )
{
	CL_ReportEnd( Cmd_Argc() > 1 ? Cmd_Argv( 1 ) : "" );
}

static void CL_BugGoto_f( void )
{
	byte	*text;
	char	*line;
	string	map = "";

	if( Cmd_Argc() != 2 )
	{
		Con_Printf( S_USAGE "bug_goto <name of a folder in reports>\n" );
		return;
	}
	text = FS_LoadFile( va( "reports/%s/report.txt", Cmd_Argv( 1 )), NULL, true );
	if( !text )
	{
		Con_Printf( "There is no report %s\n", Cmd_Argv( 1 ));
		return;
	}
	if(( line = Q_strstr( (char *)text, "\nmap " )))
		sscanf( line, "\nmap %63s", map );
	if(( line = Q_strstr( (char *)text, "\ncamera " )))
		sscanf( line, "\ncamera %f %f %f %f %f", &report.goorg[0], &report.goorg[1], &report.goorg[2], &report.goang[0], &report.goang[1] );
	if(( line = Q_strstr( (char *)text, "\nplayer " )))
		sscanf( line, "\nplayer %f %f %f", &report.goorg[0], &report.goorg[1], &report.goorg[2] );
	Mem_Free( text );
	Q_strncpy( report.go, map, sizeof( report.go ));
	report.gowait = 2;
	if( Q_stricmp( map, clgame.mapname ) || cls.state != ca_active )
	{
		report.gowait = 40;
		Cbuf_AddText( va( "map %s\n", map ));
	}
}

void CL_InitReport( void )
{
	Cmd_AddCommand( "bug_report", CL_BugReport_f, "report what you see: picture, place and a few words" );
	Cmd_AddCommand( "bug_report_begin", CL_BugReportBegin_f, "the same, the words come with bug_report_end" );
	Cmd_AddCommand( "bug_report_end", CL_BugReportEnd_f, "finish a report with these words" );
	Cmd_AddCommand( "bug_report_cancel", CL_ReportCancel, "no report after all" );
	Cmd_AddCommand( "bug_goto", CL_BugGoto_f, "go to the place of a report" );
}
