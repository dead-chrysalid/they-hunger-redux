#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "map_fixes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
const int MAX_REMOVALS = 32;
struct Removal
{
	BOOL byClass;
	char name[64];
};
Removal g_removals[MAX_REMOVALS];
int g_removalCount;
BOOL g_fixLoading;
int g_removed;
BOOL g_inMap;

void SpawnFix( char **tokens, int count )
{
	edict_t *edict = CREATE_NAMED_ENTITY( ALLOC_STRING( tokens[1] ));
	if( FNullEnt( edict ))
	{
		ALERT( at_warning, "mapfixes: can't create %s\n", tokens[1] );
		return;
	}
	for( int i = 2; i < count; ++i )
	{
		char *eq = strchr( tokens[i], '=' );
		if( !eq )
			continue;
		*eq = '\0';
		for( char *c = eq + 1; *c; ++c )
		{
			if( *c == ',' )
				*c = ' ';
		}
		KeyValueData kvd;
		kvd.szClassName = tokens[1];
		kvd.szKeyName = tokens[i];
		kvd.szValue = eq + 1;
		kvd.fHandled = FALSE;
		DispatchKeyValue( edict, &kvd );
	}
	if( DispatchSpawn( edict ) < 0 )
		REMOVE_ENTITY( edict );
}
}

void MapFix_Converted( const char *original )
{
	g_inMap = !stricmp( original, STRING( gpGlobals->mapname ));
}

BOOL MapFix_IsInMap( void )
{
	return g_inMap;
}

void MapFix_BeginMap( void )
{
	if( g_inMap )
		return;
	g_removalCount = 0;
	g_removed = 0;
	g_fixLoading = FALSE;

	char path[128];
	snprintf( path, sizeof( path ), "mapfixes/%s.txt", STRING( gpGlobals->mapname ));
	int length = 0;
	char *file = (char *)LOAD_FILE_FOR_ME( path, &length );
	if( !file )
		return;
	char *text = (char *)malloc( length + 1 );
	memcpy( text, file, length );
	text[length] = '\0';
	FREE_FILE( file );

	g_fixLoading = TRUE;
	int spawned = 0;
	for( char *line = text; line && *line; )
	{
		char *next = strpbrk( line, "\r\n" );
		if( next )
			*next++ = '\0';
		char *comment = strstr( line, "//" );
		if( comment )
			*comment = '\0';

		char *tokens[24];
		int count = 0;
		for( char *token = strtok( line, " \t" ); token && count < 24; token = strtok( NULL, " \t" ))
			tokens[count++] = token;

		if( count >= 3 && !stricmp( tokens[0], "remove" ) && g_removalCount < MAX_REMOVALS )
		{
			Removal &r = g_removals[g_removalCount++];
			r.byClass = !stricmp( tokens[1], "classname" );
			strncpy( r.name, tokens[2], sizeof( r.name ) - 1 );
			r.name[sizeof( r.name ) - 1] = '\0';
		}
		else if( count >= 2 && !stricmp( tokens[0], "spawn" ))
		{
			SpawnFix( tokens, count );
			spawned++;
		}
		else if( count > 0 )
			ALERT( at_warning, "mapfixes: bad line in %s: %s\n", path, tokens[0] );
		line = next;
	}
	free( text );
	ALERT( at_console, "mapfixes: %s spawned %d, %d removal rules\n", path, spawned, g_removalCount );
}

void MapFix_EndMap( void )
{
	if( g_fixLoading && g_removed )
		ALERT( at_console, "mapfixes: removed %d map entities\n", g_removed );
	g_fixLoading = FALSE;
	g_removalCount = 0;
	g_inMap = FALSE;	// the next map may not have the key
}

BOOL MapFix_RemovesMapEntity( CBaseEntity *entity )
{
	if( !g_fixLoading || !entity )
		return FALSE;
	for( int i = 0; i < g_removalCount; ++i )
	{
		const Removal &r = g_removals[i];
		const string_t s = r.byClass ? entity->pev->classname : entity->pev->targetname;
		if( s && !stricmp( STRING( s ), r.name ))
		{
			g_removed++;
			return TRUE;
		}
	}
	return FALSE;
}
