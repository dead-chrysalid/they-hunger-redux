/*
snd_ogg.c - .ogg (Vorbis) for sounds and music
*/
#include "soundlib.h"
#include "xash3d_mathlib.h"
#define OV_EXCLUDE_STATIC_CALLBACKS
#include "vorbis/vorbisfile.h"

typedef struct
{
	const byte	*data;
	size_t		size, pos;
} ogg_memory_t;

static size_t Ogg_ReadMemory( void *out, size_t size, size_t count, void *source )
{
	ogg_memory_t	*m = source;
	const size_t	bytes = Q_min( size * count, m->size - m->pos );

	memcpy( out, m->data + m->pos, bytes );
	m->pos += bytes;
	return size ? bytes / size : 0;
}

static int Ogg_SeekMemory( void *source, ogg_int64_t offset, int whence )
{
	ogg_memory_t	*m = source;
	const ogg_int64_t	to = offset + ( whence == SEEK_CUR ? m->pos : whence == SEEK_END ? m->size : 0 );

	if( to < 0 || to > (ogg_int64_t)m->size ) return -1;
	m->pos = to;
	return 0;
}

static long Ogg_TellMemory( void *source )
{
	return (long)((ogg_memory_t *)source )->pos;
}

static const ov_callbacks	ogg_memory = { Ogg_ReadMemory, Ogg_SeekMemory, NULL, Ogg_TellMemory };

static size_t Ogg_ReadFile( void *out, size_t size, size_t count, void *source )
{
	const fs_offset_t	bytes = FS_Read( source, out, size * count );

	return bytes > 0 && size ? bytes / size : 0;
}

static int Ogg_SeekFile( void *source, ogg_int64_t offset, int whence )
{
	return FS_Seek( source, offset, whence );
}

static long Ogg_TellFile( void *source )
{
	return FS_Tell( source );
}

static const ov_callbacks	ogg_file = { Ogg_ReadFile, Ogg_SeekFile, NULL, Ogg_TellFile };

// the comment LOOPSTART=<sample>, as many programs write it. Without one: the name of the file decides, or nobody
static int Ogg_LoopStart( OggVorbis_File *ogg )
{
	vorbis_comment	*c = ov_comment( ogg, -1 );
	int		i;

	for( i = 0; c && i < c->comments; i++ )
	{
		if( !Q_strnicmp( c->user_comments[i], "LOOPSTART=", 10 )) return Q_max( 0, Q_atoi( c->user_comments[i] + 10 ));
		if( !Q_strnicmp( c->user_comments[i], "LOOP=1", 6 )) return 0;
	}
	return -1;
}

qboolean Sound_LoadOGG( const char *name, const byte *buffer, fs_offset_t filesize )
{
	OggVorbis_File	ogg;
	ogg_memory_t	memory = { buffer, filesize, 0 };
	vorbis_info	*info;
	ogg_int64_t	samples;
	size_t		done = 0;
	int		section;

	if( ov_open_callbacks( &memory, &ogg, NULL, 0, ogg_memory ) < 0 )
	{
		Con_DPrintf( S_ERROR "%s: no Vorbis sound\n", name );
		return false;
	}
	info = ov_info( &ogg, -1 );
	samples = ov_pcm_total( &ogg, -1 );
	if( !info || info->channels < 1 || info->channels > 2 || samples <= 0 || samples > 1 << 28 )
	{
		Con_DPrintf( S_ERROR "%s: only one or two channels\n", name );
		ov_clear( &ogg );
		return false;
	}
	sound.channels = info->channels;
	sound.rate = info->rate;
	sound.width = 2;
	sound.type = WF_PCMDATA;
	sound.loopstart = Ogg_LoopStart( &ogg );
	if( sound.loopstart >= samples ) sound.loopstart = 0;
	sound.size = samples * sound.channels * 2;
	sound.wav = Mem_Calloc( host.soundpool, sound.size );
	while( done < sound.size )
	{
		const long	r = ov_read( &ogg, (char *)sound.wav + done, Q_min( sound.size - done, 65536 ), 0, 2, 1, &section );

		if( r == OV_HOLE ) continue;
		if( r <= 0 ) break;
		done += r;
	}
	sound.samples = done / ( sound.channels * 2 );
	sound.size = done;
	ov_clear( &ogg );
	return sound.samples > 0;
}

// ------------------------------------------------------------------------------ music

stream_t *Stream_OpenOGG( const char *filename )
{
	OggVorbis_File	*ogg;
	stream_t		*stream;
	vorbis_info	*info;
	file_t		*file = FS_Open( filename, "rb", false );

	if( !file ) return NULL;
	ogg = Mem_Calloc( host.soundpool, sizeof( *ogg ));
	if( ov_open_callbacks( file, ogg, NULL, 0, ogg_file ) < 0 )
	{
		Con_DPrintf( S_ERROR "%s: no Vorbis sound\n", filename );
		Mem_Free( ogg );
		FS_Close( file );
		return NULL;
	}
	info = ov_info( ogg, -1 );
	if( !info || info->channels < 1 || info->channels > 2 )
	{
		ov_clear( ogg );
		Mem_Free( ogg );
		FS_Close( file );
		return NULL;
	}
	stream = Mem_Calloc( host.soundpool, sizeof( *stream ));
	stream->file = file;
	stream->ptr = ogg;
	stream->channels = info->channels;
	stream->rate = info->rate;
	stream->width = 2;
	stream->type = WF_VORBISDATA;
	stream->size = ov_pcm_total( ogg, -1 ) * stream->channels * 2;
	return stream;
}

int Stream_ReadOGG( stream_t *stream, int bytes, void *buffer )
{
	int	done = 0, section;

	while( done < bytes )
	{
		const long	r = ov_read( stream->ptr, (char *)buffer + done, bytes - done, 0, 2, 1, &section );

		if( r == OV_HOLE ) continue;
		if( r <= 0 ) break;
		done += r;
	}
	return done;
}

int Stream_SetPosOGG( stream_t *stream, int newpos )
{
	return ov_pcm_seek( stream->ptr, newpos ) == 0;
}

int Stream_GetPosOGG( stream_t *stream )
{
	return (int)ov_pcm_tell( stream->ptr );
}

void Stream_FreeOGG( stream_t *stream )
{
	ov_clear( stream->ptr );
	Mem_Free( stream->ptr );
	FS_Close( stream->file );
	Mem_Free( stream );
}
