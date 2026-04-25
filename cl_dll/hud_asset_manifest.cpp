#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif

#include "hud_asset_manifest.h"

#include "hud.h"
#include "cl_util.h"

#include <ctype.h>
#include <string.h>

namespace
{
struct JsonCursor
{
	const char *ptr;
	const char *end;
};

void SkipWhitespace( JsonCursor& cursor )
{
	while( cursor.ptr < cursor.end && isspace( (unsigned char)*cursor.ptr ) )
	{
		cursor.ptr++;
	}
}

bool Consume( JsonCursor& cursor, char expected )
{
	SkipWhitespace( cursor );

	if( cursor.ptr >= cursor.end || *cursor.ptr != expected )
	{
		return false;
	}

	cursor.ptr++;
	return true;
}

bool ParseString( JsonCursor& cursor, char *out, size_t outSize )
{
	SkipWhitespace( cursor );

	if( !out || outSize == 0 || cursor.ptr >= cursor.end || *cursor.ptr != '"' )
	{
		return false;
	}

	cursor.ptr++;
	size_t outIndex = 0;
	out[0] = '\0';

	while( cursor.ptr < cursor.end )
	{
		const char ch = *cursor.ptr++;

		if( ch == '"' )
		{
			out[outIndex] = '\0';
			return true;
		}

		char value = ch;
		if( ch == '\\' )
		{
			if( cursor.ptr >= cursor.end )
			{
				return false;
			}

			const char escaped = *cursor.ptr++;
			switch( escaped )
			{
			case '"':
			case '\\':
			case '/':
				value = escaped;
				break;
			case 'b':
				value = '\b';
				break;
			case 'f':
				value = '\f';
				break;
			case 'n':
				value = '\n';
				break;
			case 'r':
				value = '\r';
				break;
			case 't':
				value = '\t';
				break;
			default:
				return false;
			}
		}

		if( outIndex + 1 >= outSize )
		{
			return false;
		}

		out[outIndex++] = value;
	}

	return false;
}

bool SkipValue( JsonCursor& cursor );
bool ParseInt( JsonCursor& cursor, int& out );
bool ParseDrawMode( JsonCursor& cursor, int& out );
bool ParseBool( JsonCursor& cursor, int& out );

bool SkipObject( JsonCursor& cursor )
{
	if( !Consume( cursor, '{' ) )
	{
		return false;
	}

	SkipWhitespace( cursor );
	if( Consume( cursor, '}' ) )
	{
		return true;
	}

	for( ;; )
	{
		char key[64];

		if( !ParseString( cursor, key, sizeof( key ) ) || !Consume( cursor, ':' ) || !SkipValue( cursor ) )
		{
			return false;
		}

		SkipWhitespace( cursor );
		if( Consume( cursor, '}' ) )
		{
			return true;
		}

		if( !Consume( cursor, ',' ) )
		{
			return false;
		}
	}
}

bool SkipArray( JsonCursor& cursor )
{
	if( !Consume( cursor, '[' ) )
	{
		return false;
	}

	SkipWhitespace( cursor );
	if( Consume( cursor, ']' ) )
	{
		return true;
	}

	for( ;; )
	{
		if( !SkipValue( cursor ) )
		{
			return false;
		}

		SkipWhitespace( cursor );
		if( Consume( cursor, ']' ) )
		{
			return true;
		}

		if( !Consume( cursor, ',' ) )
		{
			return false;
		}
	}
}

bool SkipLiteral( JsonCursor& cursor )
{
	SkipWhitespace( cursor );

	if( cursor.ptr >= cursor.end )
	{
		return false;
	}

	while( cursor.ptr < cursor.end )
	{
		const char ch = *cursor.ptr;
		if( isspace( (unsigned char)ch ) || ch == ',' || ch == ']' || ch == '}' )
		{
			break;
		}

		cursor.ptr++;
	}

	return true;
}

bool ParseInt( JsonCursor& cursor, int& out )
{
	SkipWhitespace( cursor );

	if( cursor.ptr >= cursor.end )
	{
		return false;
	}

	char number[32];
	size_t count = 0;

	if( *cursor.ptr == '-' )
	{
		number[count++] = *cursor.ptr++;
	}

	while( cursor.ptr < cursor.end && isdigit( (unsigned char)*cursor.ptr ) )
	{
		if( count + 1 >= sizeof( number ) )
		{
			return false;
		}

		number[count++] = *cursor.ptr++;
	}

	if( count == 0 || ( count == 1 && number[0] == '-' ) )
	{
		return false;
	}

	number[count] = '\0';
	out = atoi( number );
	return true;
}

bool ParseDrawMode( JsonCursor& cursor, int& out )
{
	char mode[32];

	if( !ParseString( cursor, mode, sizeof( mode ) ) )
	{
		return false;
	}

	if( !stricmp( mode, "normal" ) )
	{
		out = HUD_SPRITE_DRAW_NORMAL;
		return true;
	}

	if( !stricmp( mode, "holes" ) )
	{
		out = HUD_SPRITE_DRAW_HOLES;
		return true;
	}

	if( !stricmp( mode, "additive" ) )
	{
		out = HUD_SPRITE_DRAW_ADDITIVE;
		return true;
	}

	return false;
}

bool ParseBool( JsonCursor& cursor, int& out )
{
	SkipWhitespace( cursor );

	if( cursor.end - cursor.ptr >= 4 && !strncmp( cursor.ptr, "true", 4 ) )
	{
		cursor.ptr += 4;
		out = 1;
		return true;
	}

	if( cursor.end - cursor.ptr >= 5 && !strncmp( cursor.ptr, "false", 5 ) )
	{
		cursor.ptr += 5;
		out = 0;
		return true;
	}

	return false;
}

bool SkipValue( JsonCursor& cursor )
{
	SkipWhitespace( cursor );

	if( cursor.ptr >= cursor.end )
	{
		return false;
	}

	switch( *cursor.ptr )
	{
	case '"':
	{
		char ignored[2];
		return ParseString( cursor, ignored, sizeof( ignored ) );
	}
	case '{':
		return SkipObject( cursor );
	case '[':
		return SkipArray( cursor );
	default:
		return SkipLiteral( cursor );
	}
}

bool ParseEntryObject( JsonCursor& cursor, HudAssetEntry& entry )
{
	char id[sizeof( entry.id )];
	char path[sizeof( entry.path )];
	id[0] = '\0';
	path[0] = '\0';
	entry.logicalWidth = 0;
	entry.logicalHeight = 0;
	entry.drawMode = HUD_SPRITE_DRAW_ADDITIVE;
	entry.preserveColor = 0;

	if( !Consume( cursor, '{' ) )
	{
		return false;
	}

	SkipWhitespace( cursor );
	if( Consume( cursor, '}' ) )
	{
		return false;
	}

	for( ;; )
	{
		char key[64];

		if( !ParseString( cursor, key, sizeof( key ) ) || !Consume( cursor, ':' ) )
		{
			return false;
		}

		if( !strcmp( key, "id" ) )
		{
			if( !ParseString( cursor, id, sizeof( id ) ) )
			{
				return false;
			}
		}
		else if( !strcmp( key, "path" ) )
		{
			if( !ParseString( cursor, path, sizeof( path ) ) )
			{
				return false;
			}
		}
		else if( !strcmp( key, "logical_width" ) )
		{
			if( !ParseInt( cursor, entry.logicalWidth ) )
			{
				return false;
			}
		}
		else if( !strcmp( key, "logical_height" ) )
		{
			if( !ParseInt( cursor, entry.logicalHeight ) )
			{
				return false;
			}
		}
		else if( !strcmp( key, "draw_mode" ) )
		{
			if( !ParseDrawMode( cursor, entry.drawMode ) )
			{
				return false;
			}
		}
		else if( !strcmp( key, "preserve_color" ) )
		{
			if( !ParseBool( cursor, entry.preserveColor ) )
			{
				return false;
			}
		}
		else if( !SkipValue( cursor ) )
		{
			return false;
		}

		SkipWhitespace( cursor );
		if( Consume( cursor, '}' ) )
		{
			break;
		}

		if( !Consume( cursor, ',' ) )
		{
			return false;
		}
	}

	if( !id[0] || !path[0] )
	{
		return false;
	}

	const int logicalWidth = entry.logicalWidth;
	const int logicalHeight = entry.logicalHeight;
	const int drawMode = entry.drawMode;
	const int preserveColor = entry.preserveColor;
	memset( &entry, 0, sizeof( entry ) );
	strlcpy( entry.id, id, sizeof( entry.id ) );
	strlcpy( entry.path, path, sizeof( entry.path ) );
	entry.logicalWidth = logicalWidth;
	entry.logicalHeight = logicalHeight;
	entry.drawMode = drawMode;
	entry.preserveColor = preserveColor;
	return true;
}

HudAssetEntry *GrowEntries( HudAssetEntry *entries, int oldCapacity, int newCapacity )
{
	HudAssetEntry *grown = new HudAssetEntry[newCapacity];

	for( int i = 0; i < oldCapacity; ++i )
	{
		grown[i] = entries[i];
	}

	delete[] entries;
	return grown;
}

bool ParseManifestArray( JsonCursor& cursor, HudAssetEntry **outEntries, int *outCount )
{
	if( !outEntries || !outCount || !Consume( cursor, '[' ) )
	{
		return false;
	}

	*outEntries = NULL;
	*outCount = 0;

	int capacity = 0;
	HudAssetEntry *entries = NULL;

	SkipWhitespace( cursor );
	if( Consume( cursor, ']' ) )
	{
		*outEntries = NULL;
		*outCount = 0;
		return true;
	}

	for( ;; )
	{
		HudAssetEntry entry;
		if( !ParseEntryObject( cursor, entry ) )
		{
			delete[] entries;
			return false;
		}

		if( *outCount >= capacity )
		{
			const int newCapacity = capacity > 0 ? capacity * 2 : 8;
			entries = GrowEntries( entries, capacity, newCapacity );
			capacity = newCapacity;
		}

		entries[*outCount] = entry;
		( *outCount )++;

		SkipWhitespace( cursor );
		if( Consume( cursor, ']' ) )
		{
			*outEntries = entries;
			return true;
		}

		if( !Consume( cursor, ',' ) )
		{
			delete[] entries;
			return false;
		}
	}
}

bool LoadSpriteFromPath( const char *path, HSPRITE *outSprite, wrect_t *outRect )
{
	if( !path || !path[0] || !outSprite || !outRect )
	{
		return false;
	}

	HSPRITE sprite = SPR_Load( path );
	if( !sprite )
	{
		return false;
	}

	outRect->left = 0;
	outRect->top = 0;
	outRect->right = SPR_Width( sprite, 0 );
	outRect->bottom = SPR_Height( sprite, 0 );
	*outSprite = sprite;
	return true;
}
}

int Hud_LoadAssetManifestFile( const char *path, HudAssetEntry **outEntries )
{
	if( outEntries )
	{
		*outEntries = NULL;
	}

	if( !path || !path[0] || !outEntries )
	{
		return 0;
	}

	int fileLength = 0;
	char *fileData = (char *)gEngfuncs.COM_LoadFile( path, 5, &fileLength );
	if( !fileData )
	{
		return 0;
	}

	JsonCursor cursor;
	cursor.ptr = fileData;
	cursor.end = fileData + fileLength;

	HudAssetEntry *entries = NULL;
	int parsedCount = 0;
	const bool ok = ParseManifestArray( cursor, &entries, &parsedCount );

	gEngfuncs.COM_FreeFile( fileData );

	if( !ok )
	{
		gEngfuncs.Con_Printf( "HUD asset manifest parse error: %s\n", path );
		return 0;
	}

	if( parsedCount <= 0 )
	{
		delete[] entries;
		return 0;
	}

	*outEntries = entries;
	return parsedCount;
}

void Hud_FreeAssetManifestEntries( HudAssetEntry *entries )
{
	delete[] entries;
}

bool Hud_LoadManifestSpriteById( const HudAssetEntry *entries, int count, const char *id, HSPRITE *outSprite, wrect_t *outRect )
{
	if( outSprite )
	{
		*outSprite = 0;
	}

	if( outRect )
	{
		memset( outRect, 0, sizeof( *outRect ) );
	}

	if( !entries || count <= 0 || !id || !id[0] || !outSprite || !outRect )
	{
		return false;
	}

	for( int i = 0; i < count; ++i )
	{
		if( !stricmp( entries[i].id, id ) )
		{
			if( LoadSpriteFromPath( entries[i].path, outSprite, outRect ) )
			{
				return true;
			}

			gEngfuncs.Con_Printf( "HUD asset fallback: failed to load %s from %s\n", id, entries[i].path );
			return false;
		}
	}

	return false;
}
