/*
s_mixer.c - the new mixer: every sound goes to two ears through the room it is in

What plays, how long and how fast is decided by the old code (s_main.c, s_mix.c, s_vox.c), and so are loops, sentences and the
lips. This takes the samples of each channel and gives them to s_space.c. "s_mixer 0" goes back to the old mixer.
*/
#include "common.h"
#include "sound.h"
#include "client.h"
#include "s_room.h"

CVAR_DEFINE_AUTO( s_mixer, "1", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "1: sounds have a direction, walls muffle them, rooms echo. 0: the mixer of Half-Life" );
CVAR_DEFINE_AUTO( s_headphones, "1", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "1: direction for headphones, 0: for loudspeakers" );
CVAR_DEFINE_AUTO( s_room, "1", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "walls muffle sounds, and rooms echo" );
CVAR_DEFINE_AUTO( s_roomvolume, "1", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "loudness of the echo of rooms" );
CVAR_DEFINE_AUTO( s_reverse_channels, "0", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "swap left and right, for headphones that are worn the wrong way around" );
CVAR_DEFINE_AUTO( s_smooth, "0", FCVAR_ARCHIVE|FCVAR_FILTERABLE, "1: smooth out sounds with a low sample rate. They lose some of their edge" );

static space_voice_t	voices[MAX_CHANNELS];
static room_path_t		paths[MAX_CHANNELS];
static float		fetched[2][SPACE_BLOCK], mixed[2][SPACE_BLOCK];
static float		mastervolume, musicvolume;
static qboolean		running;
static qboolean		late;		// the time of this block is over already: only the clocks go on

static struct
{
	double	mix, mixmax;	// seconds
	double	room;		// part of mix: asking the map
	int	frames, voices, voicesmax, slow;
} timing;

static struct
{
	double	last;		// time of the last call
	float	gap;		// the longest between two, it is forgotten slowly
	int	cleared;		// sample until which the buffer is silent
	int	device;		// where the device is, and since when
	double	moved;
} ahead;

static struct
{
	file_t	*file;
	int	samples;
	string	name;
} record;

/*
------------------------------------------------------------------------------
	samples of a channel
------------------------------------------------------------------------------
*/
// Called by S_MixChannel instead of adding it to a paint buffer
void SND_Fetch( wavdata_t *source, const void *data, double position, double rate, int offset, int count, qboolean loop )
{
	const int	size = source->width * source->channels;
	const int	left = source->samples - (int)(((const byte *)data - source->buffer ) / size );	// samples until the end
	const int	channels = source->channels == 2 ? 2 : 1;
	int	i, c;

	count = Q_min( count, SPACE_BLOCK - offset );
	for( c = 0; c < channels; c++ )
	{
		float	*out = fetched[c] + offset;
		double	pos = position;

		for( i = 0; i < count; i++, pos += rate )
		{
			const int		at = Q_min((int)pos, left - 1 );
			float		value;

			if( source->width == 1 ) value = ((const signed char *)data)[at * source->channels + c] * ( 1.0f / 128.0f );
			else value = ((const short *)data)[at * source->channels + c] * ( 1.0f / 32768.0f );
			if( s_smooth.value )
			{
				float	next = value;

				if( at + 1 < left )
				{
					if( source->width == 1 ) next = ((const signed char *)data)[( at + 1 ) * source->channels + c] * ( 1.0f / 128.0f );
					else next = ((const short *)data)[( at + 1 ) * source->channels + c] * ( 1.0f / 32768.0f );
				}
				else if( loop && source->loopStart >= 0 && source->loopStart < source->samples )
				{
					if( source->width == 1 ) next = ((const signed char *)source->buffer)[source->loopStart * source->channels + c] * ( 1.0f / 128.0f );
					else next = ((const short *)source->buffer)[source->loopStart * source->channels + c] * ( 1.0f / 32768.0f );
				}
				value += ( next - value ) * (float)( pos - (int)pos );
			}
			out[i] = value;
		}
	}
}

/*
------------------------------------------------------------------------------
	channels
------------------------------------------------------------------------------
*/
static float SND_WordVolume( const channel_t *ch )
{
	if( !ch->isSentence || !ch->currentWord ) return 1.0f;
	return ch->words[ch->wordIndex].volume * 0.01f;
}

static qboolean SND_Loops( const channel_t *ch )
{
	return ch->use_loop && ch->sfx->cache && ch->sfx->cache->loopStart != -1;
}

// How it shall sound: loudness, treble, direction
static void SND_Aim( int index, channel_t *ch, space_aim_t *aim )
{
	const float	volume = ch->master_vol / 255.0f * ( ch->mix_gain > 0.0f ? ch->mix_gain : 1.0f ) * SND_WordVolume( ch );
	const qboolean	ambient = index < NUM_AMBIENTS;
	room_path_t	*path = &paths[index];
	vec3_t		to, corner;
	float		distance, beside;

	memset( aim, 0, sizeof( *aim ));
	aim->cutoff = SPACE_OPEN;
	aim->flat = true;
	aim->gain = volume;
	if( ambient || ch->localsound ) return;
	if( S_IsClient( ch->entnum ))
	{
		// Our own steps and shots are the ones a room answers to. Rain and wind play here, too, they are all around
		if( ch->entchannel != CHAN_STATIC || !SND_Loops( ch )) aim->send = volume;
		return;
	}
	if( !ch->leftvol && !ch->rightvol )
	{
		// too far away, or nobody knows where it is
		aim->gain = 0.0f;
		return;
	}
	if( ch->dist_mult <= 0.0f ) return;	// heard everywhere

	VectorSubtract( ch->origin, s_listener.origin, to );
	distance = VectorNormalizeLength( to );
	Room_Path( path, ch->origin, ch->entnum, ch->entchannel == CHAN_STATIC && SND_Loops( ch ));

	aim->gain = volume * bound( 0.0f, 1.0f - distance * ch->dist_mult, 1.0f );
	// the echo of a distant sound is nearly as loud as that of a near one
	aim->send = sqrtf( aim->gain * volume ) * path->gain;
	aim->gain *= path->gain;
	aim->cutoff = path->cutoff;
	aim->flat = false;
	if( path->around > 0.01f )
	{
		VectorSubtract( path->corner, s_listener.origin, corner );
		VectorNormalize( corner );
		VectorLerp( to, path->around, corner, to );
		VectorNormalize( to );
	}
	// what is right here is on both sides
	beside = bound( 0.0f, ( distance - 8.0f ) / 56.0f, 1.0f );
	aim->direction[0] = DotProduct( to, s_listener.forward ) * beside;
	aim->direction[1] = DotProduct( to, s_listener.right ) * beside;
	aim->direction[2] = DotProduct( to, s_listener.up ) * beside;
}

static void SND_PaintChannel( int index, channel_t *ch, int count )
{
	space_voice_t	*v = &voices[index];
	space_aim_t	aim;
	wavdata_t		*source;
	int		channels;

	if( !ch->sfx || !ch->mixstarted )
	{
		if( v->active ) Space_Cut( v );	// stopped, or another sound took its place
		paths[index].known = false;
	}
	if( !ch->sfx ) return;
	if( !MIX_ChannelPlays( ch ))		// the menu is open
	{
		if( v->active ) Space_Cut( v );
		return;
	}
	source = S_LoadSound( ch->sfx );
	if( !source )
	{
		S_FreeChannel( ch );
		return;
	}
	SND_Aim( index, ch, &aim );
	if( aim.gain < 0.004f && aim.send < 0.004f )
	{
		// as before: a loop waits where it is, everything else goes on
		aim.gain = aim.send = 0.0f;
		if( source->loopStart != -1 && ( !v->active || v->gain == 0.0f ))
		{
			memset( v, 0, sizeof( *v ));
			ch->mixstarted = true;
			return;
		}
	}
	if( !v->active ) Space_Start( v, ch->pMixer.sample > 0.0 || ch->wordIndex > 0 );
	ch->mixstarted = true;

	channels = source->channels == 2 ? 2 : 1;
	memset( fetched[0], 0, sizeof( float ) * count );
	if( channels == 2 ) memset( fetched[1], 0, sizeof( float ) * count );
	MIX_FetchChannel( ch, count );		// may free the channel at its end

	if( late || ( aim.gain == 0.0f && aim.send == 0.0f && v->gain == 0.0f && v->send == 0.0f ))
	{
		v->gain = v->send = 0.0f;
		memset( v->past, 0, sizeof( v->past ));
		return;
	}
	timing.voices++;
	if( aim.flat ) Space_Flat( v, &aim, fetched[0], fetched[channels - 1], count );
	else
	{
		if( channels == 2 )
		{
			int	i;

			for( i = 0; i < count; i++ )
				fetched[0][i] = ( fetched[0][i] + fetched[1][i] ) * 0.5f;
		}
		Space_Voice( v, &aim, fetched[0], count );
	}
	if( !ch->sfx ) Space_Cut( v );
}

static void SND_Out( int count )
{
	portable_samplepair_t	*out = paintbuffer;
	int			i;

	for( i = 0; i < count; i++ )
	{
		out[i].left = (int)( mixed[0][i] * 32760.0f );
		out[i].right = (int)( mixed[1][i] * 32760.0f );
	}
}

void SND_PaintNew( int endtime )
{
	const double	start = Sys_DoubleTime();
	space_room_t	now;
	double		spent;
	int		i, k, blocks = 0;

	if( !running )
	{
		SND_ResetNew();
		mastervolume = S_GetMasterVolume();
		musicvolume = S_GetMusicVolume();
		running = true;
	}
	timing.voices = 0;
	Space_SetSpeakers( !s_headphones.value );
	Room_Frame( s_listener.frametime );
	timing.room += Sys_DoubleTime() - start;
	now = *Room_Now();
	now.wet *= s_roomvolume.value;
	for( i = 0; i < now.numechoes; i++ ) now.echoes[i].gain *= s_roomvolume.value;
	Space_SetRoom( &now );

	while( paintedtime < endtime )
	{
		const int		count = Q_min( endtime - paintedtime, SPACE_BLOCK ), end = paintedtime + count;
		const float	master = S_GetMasterVolume(), music = S_GetMusicVolume();
		const float	dmaster = ( master - mastervolume ) / count, dmusic = ( music - musicvolume ) / count;

		late = end <= soundtime && !record.file;
		blocks++;
		Space_Begin( count );
		for( i = 0; i < total_channels; i++ )
			SND_PaintChannel( i, &channels[i], count );
		for( ; i < MAX_CHANNELS; i++ )
			if( voices[i].active ) Space_Cut( &voices[i] );
		Space_End( mixed[0], mixed[1], count );

		// voices of others, films: as before
		MIX_ClearAllPaintBuffers( count, false );
		MIX_FetchRaw( end );
		for( k = 0; k < count; k++ )
		{
			mastervolume += dmaster;
			musicvolume += dmusic;
			mixed[0][k] = ( mixed[0][k] + roombuffer[k].left * ( 1.0f / 32768.0f )) * mastervolume + streambuffer[k].left * ( 1.0f / 32768.0f ) * musicvolume;
			mixed[1][k] = ( mixed[1][k] + roombuffer[k].right * ( 1.0f / 32768.0f )) * mastervolume + streambuffer[k].right * ( 1.0f / 32768.0f ) * musicvolume;
		}
		mastervolume = master;
		musicvolume = music;
		Space_Limit( mixed[0], mixed[1], count );
		SND_Out( count );
		S_TransferPaintBuffer( end );
		paintedtime = end;
	}

	spent = Sys_DoubleTime() - start;
	timing.mix += spent;
	timing.mixmax = Q_max( timing.mixmax, spent );
	timing.voicesmax = Q_max( timing.voicesmax, timing.voices );
	timing.frames++;
	if( spent > 0.001 )
	{
		timing.slow++;
		if( s_mixer.value > 1.0f ) Con_Printf( "SLOW SOUND %.2f ms: %i blocks, %i voices\n", spent * 1000.0, blocks, timing.voices );
	}
}

// the old mixer runs, or everything was stopped
void SND_ResetNew( void )
{
	memset( voices, 0, sizeof( voices ));
	memset( paths, 0, sizeof( paths ));
	Space_Reset();
	Room_Reset();
	running = false;
}

// What the device has played becomes silent. When a frame takes too long, there is a gap, and not a piece of what was heard before
static void SND_ClearPlayed( void )
{
	const int	mask = ( dma.samples >> 1 ) - 1;
	int	i;

	if( ahead.cleared > soundtime || soundtime - ahead.cleared > mask ) ahead.cleared = soundtime;
	for( i = ahead.cleared; i < soundtime; i++ )
		((int *)dma.buffer )[i & mask] = 0;
	ahead.cleared = soundtime;
}

// Until which sample to mix. Not much more than is needed, so that shots come at once and the direction follows the mouse,
// but enough for the longest frame of the last seconds
uint SND_MixUntil( float most )
{
	const double	now = Sys_DoubleTime();
	const float	gap = ahead.last > 0.0 ? (float)( now - ahead.last ) : 0.0f;
	float		since;

	ahead.last = now;
	if( !s_mixer.value ) return soundtime + most * SOUND_DMA_SPEED;
	ahead.gap = Q_max( Q_min( gap, 0.1f ), ahead.gap * expf( -gap / 3.0f ));
	SND_ClearPlayed();

	// The device takes 1024 samples at once. Every frame does its part, not one of them everything
	if( soundtime != ahead.device )
	{
		ahead.device = soundtime;
		ahead.moved = now;
	}
	since = Q_min((float)( now - ahead.moved ) * SOUND_DMA_SPEED, 1024.0f );
	return soundtime + bound( Q_min( 0.065f, most ), 0.05f + 1.5f * ahead.gap, most ) * SOUND_DMA_SPEED - 1024.0f + since;
}

/*
------------------------------------------------------------------------------
	for tests
------------------------------------------------------------------------------
*/
static void SND_RecordStop( void )
{
	const int	bytes = record.samples * 4;
	int	header[11] = { 0x46464952, bytes + 36, 0x45564157, 0x20746d66, 16, 0x00020001, SOUND_DMA_SPEED, SOUND_DMA_SPEED * 4, 0x00100004, 0x61746164, bytes };

	if( !record.file ) return;
	FS_Seek( record.file, 0, SEEK_SET );
	FS_Write( record.file, header, sizeof( header ));
	FS_Close( record.file );
	Con_Printf( "RECORDED %s: %.2f s\n", record.name, (float)record.samples / SOUND_DMA_SPEED );
	memset( &record, 0, sizeof( record ));
}

void SND_Record( const portable_samplepair_t *in, int count )
{
	short	out[2048];
	int	i;

	if( !record.file ) return;
	for( ; count > 0; count -= 1024, in += 1024 )
	{
		const int	part = Q_min( count, 1024 );

		for( i = 0; i < part; i++ )
		{
			out[i * 2] = bound( -32768, in[i].left, 32767 );
			out[i * 2 + 1] = bound( -32768, in[i].right, 32767 );
		}
		FS_Write( record.file, out, part * 4 );
		record.samples += part;
	}
}

static void SND_Record_f( void )
{
	const char	header[44] = { 0 };

	SND_RecordStop();
	if( Cmd_Argc() < 2 ) return;
	Q_strncpy( record.name, Cmd_Argv( 1 ), sizeof( record.name ));
	COM_DefaultExtension( record.name, ".wav" );
	record.file = FS_Open( record.name, "wb", true );
	if( !record.file )
	{
		Con_Printf( S_ERROR "can't write %s\n", record.name );
		return;
	}
	FS_Write( record.file, header, sizeof( header ));
}

// a sound at a place: near - forward, right and up from here
static void SND_PlayAt_f( void )
{
	const qboolean	beside = !Q_stricmp( Cmd_Argv( 0 ), "s_play_near" );
	vec3_t		at, place;
	int		i;

	if( Cmd_Argc() < 5 )
	{
		Con_Printf( S_USAGE "%s <file> %s [attenuation] [loudness] [pitch]\n", Cmd_Argv( 0 ), beside ? "<forward> <right> <up>" : "<x> <y> <z>" );
		return;
	}
	for( i = 0; i < 3; i++ ) at[i] = Q_atof( Cmd_Argv( 2 + i ));
	if( beside )
	{
		VectorMA( s_listener.origin, at[0], s_listener.forward, place );
		VectorMA( place, at[1], s_listener.right, place );
		VectorMA( place, at[2], s_listener.up, place );
	}
	else VectorCopy( at, place );
	S_StartSound( place, 0, CHAN_STATIC, S_RegisterSound( Cmd_Argv( 1 )), Cmd_Argc() > 6 ? Q_atof( Cmd_Argv( 6 )) : 1.0f,
		Cmd_Argc() > 5 ? Q_atof( Cmd_Argv( 5 )) : ATTN_NORM, Cmd_Argc() > 7 ? Q_atoi( Cmd_Argv( 7 )) : PITCH_NORM, 0 );
}

static void SND_Channels_f( void )
{
	int	i, count = 0;

	for( i = 0; i < total_channels; i++ )
	{
		const channel_t	*ch = &channels[i];
		const cl_entity_t	*e;

		if( !ch->sfx ) continue;
		e = CL_GetEntityByIndex( ch->entnum );
		Con_Printf( "CHANNEL %i %s entity %i channel %i at %.0f %.0f %.0f sample %.0f volume %i pitch %i mouth %i: gain %.3f, room %.3f, treble %.0f Hz\n", i, ch->name[0] ? ch->name : ch->sfx->name,
			ch->entnum, ch->entchannel, ch->origin[0], ch->origin[1], ch->origin[2], ch->pMixer.sample, ch->master_vol, ch->basePitch, e ? e->mouth.mouthopen : 0,
			voices[i].gain, voices[i].send, paths[i].known ? paths[i].cutoff : 0.0f );
		count++;
	}
	Con_Printf( "CHANNELS %i\n", count );
}

static void SND_Times_f( void )
{
	if( timing.frames )
		Con_Printf( "SOUND TIME mixer %s: %.3f ms a frame, at most %.3f ms, %i over 1 ms, up to %i voices, %i frames, room %.3f ms, %.0f ms ahead\n", s_mixer.value ? "new" : "old",
			timing.mix * 1000.0 / timing.frames, timing.mixmax * 1000.0, timing.slow, timing.voicesmax, timing.frames, timing.room * 1000.0 / timing.frames, ( paintedtime - soundtime ) * 1000.0 / SOUND_DMA_SPEED );
	memset( &timing, 0, sizeof( timing ));
}

void SND_TimeOld( double spent )
{
	timing.mix += spent;
	timing.mixmax = Q_max( timing.mixmax, spent );
	timing.frames++;
	running = false;
}

void SND_InitNew( void )
{
	Cvar_RegisterVariable( &s_mixer );
	Cvar_RegisterVariable( &s_headphones );
	Cvar_RegisterVariable( &s_room );
	Cvar_RegisterVariable( &s_roomvolume );
	Cvar_RegisterVariable( &s_smooth );
	Cvar_RegisterVariable( &s_reverse_channels );
	Cmd_AddCommand( "s_record", SND_Record_f, "write everything that is heard to a file, for tests. Without a name: stop" );
	Cmd_AddCommand( "s_times", SND_Times_f, "how long the mixer took since the last time" );
	Cmd_AddCommand( "s_channels", SND_Channels_f, "every sound that plays, and how it is heard" );
	Cmd_AddCommand( "s_play_at", SND_PlayAt_f, "a sound at a place in the map, for tests" );
	Cmd_AddCommand( "s_play_near", SND_PlayAt_f, "a sound next to the ears, for tests" );
	Room_Init();
	SND_ResetNew();
}

void SND_ShutdownNew( void )
{
	SND_RecordStop();
	Cmd_RemoveCommand( "s_record" );
	Cmd_RemoveCommand( "s_times" );
	Cmd_RemoveCommand( "s_channels" );
	Cmd_RemoveCommand( "s_play_at" );
	Cmd_RemoveCommand( "s_play_near" );
	Cmd_RemoveCommand( "s_room_info" );
	Cmd_RemoveCommand( "s_path" );
}
