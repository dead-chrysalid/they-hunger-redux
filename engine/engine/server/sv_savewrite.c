/*
sv_savewrite.c - files of saved games are written by a thread of their own

A saved game of a big map is some megabytes in several files, then all of them once more in the .sav. Mostly that takes some milliseconds, but now
and then the disk lets one wait for a tenth of a second, and the game stood still. Here the content is collected in memory, and a thread
does everything else in the order in which it was asked for. It uses nothing of the engine: the file system and the memory pools are not made for two threads.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#include <stdio.h>
#undef GetObject
#include "common.h"
#include "server.h"
#include "sv_savewrite.h"

#define MAX_LEVEL_FILES	256

struct savefile_s
{
	struct savefile_s	*next;
	enum { SAVE_WRITE, SAVE_RENAME, SAVE_DELETE } what;
	char		name[MAX_SYSPATH], newname[MAX_SYSPATH];
	byte		*data;
	size_t		size, most;
	qboolean		failed;
	int		numlevels;
	char		( *levels )[MAX_OSPATH];	// to be added at the end
	char		folder[MAX_SYSPATH];	// where they are
};

static struct
{
	CRITICAL_SECTION	lock;
	CONDITION_VARIABLE	more, done;
	savefile_t	*first, *last;
	qboolean		started, busy;
	volatile LONG	failed;
	// files of levels that will be there when all is written
	char		levels[MAX_LEVEL_FILES][MAX_OSPATH];
	int		numlevels;
} sw;

static void SaveFile_Path( const char *name, char *path )
{
	char	relative[MAX_SYSPATH];

	Q_snprintf( relative, sizeof( relative ), "%s/%s", GI->gamefolder, name );
	if( !_fullpath( path, relative, MAX_SYSPATH )) Q_strncpy( path, relative, MAX_SYSPATH );
}

static void SaveFile_Append( FILE *out, const savefile_t *job, qboolean *good )
{
	static byte	buffer[1 << 16];
	int		i;

	for( i = 0; i < job->numlevels; i++ )
	{
		char	path[MAX_SYSPATH + MAX_OSPATH];
		FILE	*in;
		int	size = 0, left;

		_snprintf( path, sizeof( path ), "%s/%s", job->folder, job->levels[i] );
		in = fopen( path, "rb" );
		if( in )
		{
			fseek( in, 0, SEEK_END );
			size = ftell( in );
			fseek( in, 0, SEEK_SET );
		}
		else *good = false;
		*good &= fwrite( job->levels[i], MAX_OSPATH, 1, out ) == 1 && fwrite( &size, sizeof( size ), 1, out ) == 1;
		for( left = size; left > 0; )
		{
			const size_t	part = fread( buffer, 1, min( left, (int)sizeof( buffer )), in );

			if( !part )
			{
				*good = false;
				break;
			}
			*good &= fwrite( buffer, 1, part, out ) == part;
			left -= (int)part;
		}
		if( in ) fclose( in );
	}
}

static void SaveFile_Do( const savefile_t *job )
{
	char	path[MAX_SYSPATH + 8];
	qboolean	good = !job->failed;
	FILE	*out;

	if( job->what == SAVE_DELETE ) DeleteFileA( job->name );
	else if( job->what == SAVE_RENAME ) MoveFileExA( job->name, job->newname, MOVEFILE_REPLACE_EXISTING );
	else
	{
		// under another name first: if the game or the computer stops now, there is no half of a file
		_snprintf( path, sizeof( path ), "%s.new", job->name );
		out = good ? fopen( path, "wb" ) : NULL;
		if( good && !out )
		{
			// the first saved game of all
			char	*slash = strrchr( path, '\\' ), *other = strrchr( path, '/' );

			if( !slash || other > slash ) slash = other;
			if( slash )
			{
				const char	was = *slash;

				*slash = 0;
				CreateDirectoryA( path, NULL );
				*slash = was;
				out = fopen( path, "wb" );
			}
		}
		if( out )
		{
			good = fwrite( job->data, 1, job->size, out ) == job->size;
			SaveFile_Append( out, job, &good );
			if( fclose( out )) good = false;
			if( good ) good = MoveFileExA( path, job->name, MOVEFILE_REPLACE_EXISTING ) != 0;
			if( !good ) DeleteFileA( path );
		}
		else good = false;
		if( !good ) InterlockedExchange( &sw.failed, 1 );
	}
}

static void SaveFile_Free( savefile_t *f )
{
	free( f->data );
	free( f->levels );
	free( f );
}

static unsigned __stdcall SaveFile_Thread( void *unused )
{
	EnterCriticalSection( &sw.lock );
	while( 1 )
	{
		savefile_t	*job = sw.first;

		if( !job )
		{
			sw.busy = false;
			WakeAllConditionVariable( &sw.done );
			SleepConditionVariableCS( &sw.more, &sw.lock, INFINITE );
			continue;
		}
		sw.busy = true;
		sw.first = job->next;
		if( !sw.first ) sw.last = NULL;
		LeaveCriticalSection( &sw.lock );
		SaveFile_Do( job );
		SaveFile_Free( job );
		EnterCriticalSection( &sw.lock );
	}
	return 0;
}

static void SaveFile_Queue( savefile_t *f )
{
	if( !sw.started )
	{
		HANDLE	thread;

		InitializeCriticalSection( &sw.lock );
		InitializeConditionVariable( &sw.more );
		InitializeConditionVariable( &sw.done );
		thread = (HANDLE)_beginthreadex( NULL, 0, SaveFile_Thread, NULL, 0, NULL );
		if( !thread )
		{
			SaveFile_Do( f );
			SaveFile_Free( f );
			return;
		}
		CloseHandle( thread );
		sw.started = true;
	}
	EnterCriticalSection( &sw.lock );
	if( sw.last ) sw.last->next = f;
	else sw.first = f;
	sw.last = f;
	sw.busy = true;
	LeaveCriticalSection( &sw.lock );
	WakeConditionVariable( &sw.more );
}

static savefile_t *SaveFile_New( const char *name )
{
	savefile_t	*f = calloc( 1, sizeof( *f ));

	if( f ) SaveFile_Path( name, f->name );
	return f;
}

static void SaveFile_AddLevel( const char *name )
{
	int	i;

	name = COM_FileWithoutPath( name );
	for( i = 0; i < sw.numlevels && Q_stricmp( sw.levels[i], name ); i++ );
	if( i < sw.numlevels || i == MAX_LEVEL_FILES ) return;
	memset( sw.levels[i], 0, sizeof( sw.levels[i] ));	// goes into the file as it is
	Q_strncpy( sw.levels[i], name, sizeof( sw.levels[i] ));
	sw.numlevels++;
}

savefile_t *SaveFile_Open( const char *name )
{
	savefile_t	*f = SaveFile_New( name );

	if( !f ) return NULL;
	if( Q_stristr( COM_FileExtension( name ), "HL" )) SaveFile_AddLevel( name );
	return f;
}

void SaveFile_Write( savefile_t *f, const void *data, int size )
{
	if( size <= 0 || f->failed ) return;
	if( f->size + size > f->most )
	{
		const size_t	most = ( f->size + size ) * 3 / 2 + 4096;
		byte		*bigger = realloc( f->data, most );

		if( !bigger )
		{
			f->failed = true;
			return;
		}
		f->data = bigger;
		f->most = most;
	}
	memcpy( f->data + f->size, data, size );
	f->size += size;
}

void SaveFile_Close( savefile_t *f )
{
	if( f ) SaveFile_Queue( f );
}

void SaveFile_Rename( const char *oldname, const char *newname )
{
	savefile_t	*f = SaveFile_New( oldname );

	if( !f ) return;
	f->what = SAVE_RENAME;
	SaveFile_Path( newname, f->newname );
	SaveFile_Queue( f );
}

void SaveFile_Delete( const char *name )
{
	savefile_t	*f = SaveFile_New( name );

	if( !f ) return;
	f->what = SAVE_DELETE;
	SaveFile_Queue( f );
}

int SaveFile_CountLevels( const char *pattern )
{
	search_t	*t = FS_Search( pattern, true, true );
	int	i;

	for( i = 0; t && i < t->numfilenames; i++ ) SaveFile_AddLevel( t->filenames[i] );
	if( t ) Mem_Free( t );
	return sw.numlevels;
}

void SaveFile_AddLevels( savefile_t *f )
{
	char	*slash;

	f->numlevels = sw.numlevels;
	f->levels = malloc( Q_max( sw.numlevels, 1 ) * sizeof( *f->levels ));
	if( !f->levels )
	{
		f->failed = true;
		f->numlevels = 0;
		return;
	}
	memcpy( f->levels, sw.levels, sw.numlevels * sizeof( *f->levels ));
	Q_strncpy( f->folder, f->name, sizeof( f->folder ));
	for( slash = f->folder + Q_strlen( f->folder ); slash > f->folder && *slash != '/' && *slash != '\\'; slash-- );
	*slash = 0;
}

void SaveFile_Finish( void )
{
	if( sw.started )
	{
		EnterCriticalSection( &sw.lock );
		while( sw.first || sw.busy ) SleepConditionVariableCS( &sw.done, &sw.lock, INFINITE );
		LeaveCriticalSection( &sw.lock );
	}
	sw.numlevels = 0;	// they are on the disk now
	if( InterlockedExchange( &sw.failed, 0 )) Con_Printf( S_ERROR "a saved game could not be written. Is the disk full?\n" );
}
