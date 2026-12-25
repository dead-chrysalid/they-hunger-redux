/*
frame_log.c - where the time of each single frame goes, to find hitches and what gets slower while one plays

	frame_log <file.csv>	writes a line for every frame, until "frame_log off"
	frame_log mark <text>	a note in the next line

A line has the time in the game, the milliseconds of the frame and of its parts, the number of objects sent to the client, the slowest
kind of object, and the pieces of geometry that were drawn, and what took longer than a millisecond: files,
models and sounds that were loaded.
*/

#include <stdio.h>
#include "common.h"
#include "server.h"
#include "frame_log.h"

#define FRAMELOG_KINDS	64

qboolean	framelog_on;

static struct
{
	FILE	*file;
	int	part;
	double	since;		// the current part goes on
	double	began;		// of the frame
	double	parts[PART_SECTIONS];
	char	notes[768];
	double	noted;
	struct
	{
		char	name[32];
		double	seconds;
	} kinds[FRAMELOG_KINDS];
	int	numkinds;
} fl;

static const char *fl_names[PART_SECTIONS] = { "other", "server", "send", "client", "wait", "draw", "hud", "submit", "sound" };

int FrameLog_Enter( framepart_t part )
{
	const int	before = fl.part;
	double	now;

	if( !framelog_on ) return before;
	now = Sys_DoubleTime();
	fl.parts[fl.part] += now - fl.since;
	fl.since = now;
	fl.part = part;
	return before;
}

void FrameLog_Leave( int before )
{
	FrameLog_Enter( before );
}

void FrameLog_Note( double seconds, const char *what, const char *name )
{
	if( !framelog_on || seconds < 0.001 ) return;
	fl.noted += seconds;
	Q_strncat( fl.notes, va( "%s %s %.1f; ", what, name, seconds * 1000.0 ), sizeof( fl.notes ));
}

void FrameLog_Think( double seconds, const char *classname )
{
	int	i;

	for( i = 0; i < fl.numkinds && Q_strcmp( fl.kinds[i].name, classname ); i++ );
	if( i == fl.numkinds )
	{
		if( i == FRAMELOG_KINDS ) return;
		Q_strncpy( fl.kinds[i].name, classname, sizeof( fl.kinds[i].name ));
		fl.kinds[i].seconds = 0.0;
		fl.numkinds++;
	}
	fl.kinds[i].seconds += seconds;
}

void FrameLog_Frame( void )
{
	double	now;
	int	i, k, best;
	convar_t	*pieces;

	if( !framelog_on ) return;
	now = Sys_DoubleTime();
	fl.parts[fl.part] += now - fl.since;
	fl.since = now;
	if( fl.began > 0.0 )
	{
		fprintf( fl.file, "%.3f,%.3f", sv.time, ( now - fl.began ) * 1000.0 );
		for( i = 0; i < PART_SECTIONS; i++ ) fprintf( fl.file, ",%.3f", fl.parts[i] * 1000.0 );
		fprintf( fl.file, ",%i,", svgame.numEntities );
		for( k = 0; k < 3; k++ )	// the slowest kinds
		{
			for( i = 0, best = -1; i < fl.numkinds; i++ )
				if( best < 0 || fl.kinds[i].seconds > fl.kinds[best].seconds ) best = i;
			if( best < 0 || fl.kinds[best].seconds < 0.0001 ) break;
			fprintf( fl.file, "%s %.1f; ", fl.kinds[best].name, fl.kinds[best].seconds * 1000.0 );
			fl.kinds[best].seconds = 0.0;
		}
		pieces = Cvar_FindVar( "r_pieces_count" );	// see gl_budget.c. Its text stays 0
		fprintf( fl.file, ",pieces %i; %s\n", pieces ? (int)pieces->value : 0, fl.notes );
	}
	fl.began = now;
	fl.part = PART_OTHER;
	fl.numkinds = 0;
	fl.notes[0] = 0;
	memset( fl.parts, 0, sizeof( fl.parts ));
}

static void FrameLog_f( void )
{
	const char	*to = Cmd_Argc() > 1 ? Cmd_Argv( 1 ) : "";
	int		i;

	if( Cmd_Argc() > 2 && !Q_strcmp( to, "mark" ))
	{
		Q_strncat( fl.notes, va( "MARK %s; ", Cmd_Argv( 2 )), sizeof( fl.notes ));
		return;
	}
	if( fl.file ) fclose( fl.file );
	fl.file = NULL;
	framelog_on = false;
	if( !Q_strcmp( to, "off" )) return;
	if( !*to )
	{
		Con_Printf( S_USAGE "frame_log <file.csv> | off | mark <text>\n" );
		return;
	}
	fl.file = fopen( to, "w" );
	if( !fl.file ) return;
	fprintf( fl.file, "time,frame" );
	for( i = 0; i < PART_SECTIONS; i++ ) fprintf( fl.file, ",%s", fl_names[i] );
	fprintf( fl.file, ",objects,slowest,notes\n" );
	fl.began = 0.0;
	fl.since = Sys_DoubleTime();
	framelog_on = true;
}

void FrameLog_Init( void )
{
	Cmd_AddCommand( "frame_log", FrameLog_f, "write where the time of each frame goes: <file.csv> | off | mark <text>" );
}
