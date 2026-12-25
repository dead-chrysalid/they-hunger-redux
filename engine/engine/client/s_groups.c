/*
s_groups.c - sound/sound.json: variations of a sound, and how rooms sound. And files that change while the game runs

{
	"sounds": {
		"weapons/357_shot1.wav": { "files": ["weapons/357_a.wav", "weapons/357_b.wav"], "pitch": [96, 104], "loudness": [0.9, 1], "range": 3000 }
	},
	"rooms": { "25": { "seconds": 3.5, "loudness": 0.3, "treble": 0.4 } }
}

The name on the left is what the game or a map asks for. It can be a file, or just a name. Everything on the right may be left
out. pitch: percent of what was asked for, one number or from - to, the same for loudness (1 is unchanged). range: from how many units on
nobody hears it. rooms: numbers of env_sound. Without an entry the map itself decides how a place sounds.
*/
#include "common.h"
#include "sound.h"
#include "client.h"
#include "gltf.h"
#include "s_room.h"

#define SOUND_JSON		"sound/sound.json"
#define GROUP_FILES		16

typedef struct
{
	char	name[MAX_QPATH];
	char	files[GROUP_FILES][MAX_QPATH];
	int	numfiles;
	int	last;		// not twice in a row
	float	pitch[2], loudness[2], range;
} group_t;

static group_t	*groups;
static int	numgroups;
static int	json_time;
static double	json_next;

static CVAR_DEFINE_AUTO( s_reload, "1", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "sounds that change on the disk are loaded again. 2: also without -dev" );

static group_t *SND_FindGroup( const char *name )
{
	int	i;

	for( i = 0; i < numgroups; i++ )
		if( !Q_stricmp( groups[i].name, name )) return &groups[i];
	return NULL;
}

// which sound is played when this one is asked for, and how. False: as it is
qboolean SND_Choose( sfx_t *asked, sfx_t **sfx, float *loudness, float *pitch, float *range )
{
	group_t	*g = numgroups && asked->name[0] != '!' ? SND_FindGroup( asked->name ) : NULL;

	*sfx = asked;
	*loudness = *pitch = 1.0f;
	*range = 0.0f;
	if( !g ) return false;
	if( g->numfiles )
	{
		int	n = COM_RandomLong( 0, g->numfiles - 1 );
		sfx_t	*found;

		if( n == g->last && g->numfiles > 1 ) n = ( n + COM_RandomLong( 1, g->numfiles - 1 )) % g->numfiles;
		g->last = n;
		found = S_FindName( g->files[n], NULL );
		if( found ) *sfx = found;
	}
	*loudness = COM_RandomFloat( g->loudness[0], g->loudness[1] );
	*pitch = COM_RandomFloat( g->pitch[0], g->pitch[1] ) * 0.01f;
	*range = g->range;
	return true;
}

// a saved game knows only the file that played. What had been asked for?
sfx_t *SND_AskedFor( sfx_t *sfx )
{
	int	i, k;

	for( i = 0; i < numgroups; i++ )
		for( k = 0; k < groups[i].numfiles; k++ )
			if( !Q_stricmp( groups[i].files[k], sfx->name )) return S_FindName( groups[i].name, NULL );
	return sfx;
}

// the files behind a name are loaded together with it
void SND_RegisterGroup( const char *name, int sequence, qboolean load )
{
	const group_t	*g = numgroups ? SND_FindGroup( name ) : NULL;
	int		i;

	for( i = 0; g && i < g->numfiles; i++ )
	{
		sfx_t	*sfx = S_FindName( g->files[i], NULL );

		if( !sfx ) continue;
		sfx->servercount = sequence;
		if( load ) S_LoadSound( sfx );
	}
}

static void SND_Pair( const json_t *json, int object, const char *key, float def, float *out )
{
	const int	token = Json_Get( json, object, key );

	out[0] = out[1] = def;
	if( token < 0 ) return;
	if( Json_Count( json, token ) == 2 )
	{
		out[0] = Json_Number( json, Json_Item( json, token, 0 ), def );
		out[1] = Json_Number( json, Json_Item( json, token, 1 ), def );
	}
	else out[0] = out[1] = Json_Number( json, token, def );
}

static void SND_LoadGroups( void )
{
	static const char *const	known[] = { "sounds", "rooms", NULL };
	static const char *const	known_sound[] = { "files", "pitch", "loudness", "range", NULL };
	static const char *const	known_room[] = { "seconds", "loudness", "treble", NULL };
	char		*text = (char *)FS_LoadFile( SOUND_JSON, NULL, false );
	const char	*at = text, *wrong;
	json_t		json;
	int		i, k, sounds, rooms, token, count = 0;

	if( !text )
	{
		if( groups ) Mem_Free( groups );
		groups = NULL;
		numgroups = 0;
		Room_ResetTypes();
		return;
	}
	wrong = Json_CheckValue( &at, 0 );
	if( wrong || !Json_Parse( &json, text ))
	{
		Con_Printf( S_ERROR "%s: something is wrong in line %d. Nothing changed\n", SOUND_JSON, wrong ? Json_Line( text, wrong - text ) : 1 );
		Mem_Free( text );
		return;
	}
	if( groups ) Mem_Free( groups );
	groups = NULL;
	numgroups = 0;
	Room_ResetTypes();
	Json_CheckKeys( SOUND_JSON, &json, 0, known, "" );

	sounds = Json_Get( &json, 0, "sounds" );
	if( sounds >= 0 && Json_IsObject( &json, sounds )) count = json.tokens[sounds].size;
	if( count ) groups = Mem_Calloc( sndpool, sizeof( *groups ) * count );
	for( i = 0, token = sounds + 1; i < count; i++, token = Json_Skip( &json, token + 1 ))
	{
		group_t	*g = &groups[numgroups];
		const int	files = Json_Get( &json, token + 1, "files" );

		if( !Json_Text( &json, token, g->name, sizeof( g->name )) || !g->name[0] ) continue;
		Json_CheckKeys( SOUND_JSON, &json, token + 1, known_sound, g->name );
		for( k = 0; k < Json_Count( &json, files ) && g->numfiles < GROUP_FILES; k++ )
		{
			char	*file = g->files[g->numfiles];

			if( !Json_Text( &json, Json_Item( &json, files, k ), file, MAX_QPATH )) continue;
			if( !FS_FileExists( va( DEFAULT_SOUNDPATH "%s", file ), false ))
				Con_Printf( S_WARN "%s: %s: there is no file %s\n", SOUND_JSON, g->name, file );
			else g->numfiles++;
		}
		SND_Pair( &json, token + 1, "pitch", 100.0f, g->pitch );
		SND_Pair( &json, token + 1, "loudness", 1.0f, g->loudness );
		g->range = Json_Float( &json, token + 1, "range", 0.0f );
		g->last = -1;
		numgroups++;
	}

	rooms = Json_Get( &json, 0, "rooms" );
	for( i = 0; i < ROOM_TYPES && rooms >= 0; i++ )
	{
		const int	room = Json_Get( &json, rooms, va( "%d", i ));

		if( room < 0 ) continue;
		Json_CheckKeys( SOUND_JSON, &json, room, known_room, va( "room %d", i ));
		room_types[i].force = true;
		room_types[i].decay = bound( 0.1f, Json_Float( &json, room, "seconds", 1.0f ), 10.0f );
		room_types[i].wet = bound( 0.0f, Json_Float( &json, room, "loudness", 0.2f ), 1.0f );
		room_types[i].bright = bound( 0.05f, Json_Float( &json, room, "treble", 0.5f ), 1.0f );
	}
	Json_Free( &json );
	Mem_Free( text );
	Con_Printf( "%s: %d sounds\n", SOUND_JSON, numgroups );
}

void SND_InitGroups( void )
{
	Cvar_RegisterVariable( &s_reload );
	SND_LoadGroups();
	json_time = FS_FileTime( SOUND_JSON, false );
}

void SND_ShutdownGroups( void )
{
	// the memory goes with its pool
	groups = NULL;
	numgroups = 0;
}

// ------------------------------------------------------------------------------ files that change

static void SND_Reload( sfx_t *sfx )
{
	wavdata_t	*old = sfx->cache, *data;
	int	i;

	sfx->cache = NULL;
	data = S_LoadSoundFile( sfx );
	if( !data )
	{
		// half written, or not a sound. The next look tries again
		sfx->cache = old;
		sfx->filetime = -1;
		return;
	}
	sfx->cache = data;
	for( i = 0; i < MAX_CHANNELS; i++ )
	{
		channel_t	*ch = &channels[i];

		if( ch->sfx != sfx ) continue;
		if( ch->pMixer.sample >= data->samples ) ch->pMixer.sample = 0.0;
		if( ch->pMixer.pData ) ch->pMixer.pData = data;
		ch->mixstarted = false;
	}
	FS_FreeSound( old );
	Con_Printf( "Hot-reloaded sound/%s\n", sfx->name );
}

// one file in a frame
void SND_CheckFiles( void )
{
	static int	next;
	sfx_t		*sfx;
	int		time;

	if( !s_reload.value || ( s_reload.value < 2.0f && !host_developer.value ) || !cls.initialized ) return;
	if( host.realtime >= json_next || json_next > host.realtime + 10.0 )
	{
		json_next = host.realtime + 0.5;
		time = FS_FileTime( SOUND_JSON, false );
		if( time != json_time )
		{
			json_time = time;
			SND_LoadGroups();
		}
		return;
	}
	sfx = S_NextLoaded( &next );
	if( !sfx || sfx->name[0] == '!' ) return;
	time = FS_FileTime( va( DEFAULT_SOUNDPATH "%s", sfx->name[0] == '*' ? sfx->name + 1 : sfx->name ), false );
	if( time <= 0 ) return;
	if( !sfx->filetime ) sfx->filetime = time;
	if( time == sfx->filetime ) return;
	sfx->filetime = time;
	SND_Reload( sfx );
}
