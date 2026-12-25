// Asks s_space.c for numbers, for tools/sound/test.py. Input and output are files of floats.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include "../../engine/engine/client/s_space.c"

static float	in[1 << 21], left[1 << 21], right[1 << 21];

// space_test <in> <out> <samples> <block> <speakers> <gain> <cutoff> <send> <f r u> <f r u at the end> <wet> <decay> <bright> <size> <under> <echo seconds> <echo gain> <cut at sample>
int main( int argc, char **argv )
{
	float		a[32] = { 0 };
	space_voice_t	v;
	space_aim_t	aim = { 0 };
	space_room_t	room = { 0 };
	int		i, k, samples, block;
	FILE		*f;

	if( argc > 1 && !strcmp( argv[1], "speed" ))
	{
		static space_voice_t	voices[60];
		LARGE_INTEGER	t0, t1, hz;
		const int		blocks = 2000, turning = argc > 2;

		for( i = 0; i < SPACE_BLOCK; i++ ) in[i] = rand() / 32768.0f - 0.5f;
		Space_Reset();
		room.wet = 0.3f; room.decay = 1.5f; room.bright = 0.5f; room.size = 0.5f; room.numechoes = 12;
		for( i = 0; i < 12; i++ ) { room.echoes[i].seconds = 0.01f * i; room.echoes[i].gain = 0.1f; }
		for( i = 0; i < 60; i++ ) Space_Start( &voices[i], 0 );
		QueryPerformanceFrequency( &hz );
		QueryPerformanceCounter( &t0 );
		for( k = 0; k < blocks; k++ )
		{
			Space_SetRoom( &room );
			Space_Begin( 306 );
			for( i = 0; i < 60; i++ )
			{
				const float	angle = i + ( turning ? k * 0.02f : 0.0f );

				aim.gain = 0.1f; aim.cutoff = i & 1 ? 2000.0f : SPACE_OPEN; aim.send = 0.1f;
				aim.direction[0] = cosf( angle ); aim.direction[1] = sinf( angle );
				Space_Voice( &voices[i], &aim, in + i, 306 );
			}
			Space_End( left, right, 306 );
			Space_Limit( left, right, 306 );
		}
		QueryPerformanceCounter( &t1 );
		printf( "%f\n", ( t1.QuadPart - t0.QuadPart ) * 1000.0 / hz.QuadPart / blocks );
		return 0;
	}

	for( i = 3; i < argc; i++ ) a[i] = (float)atof( argv[i] );
	samples = (int)a[3];
	block = (int)a[4];
	f = fopen( argv[1], "rb" );
	fread( in, 4, samples, f );
	fclose( f );
	Space_Reset();
	Space_SetSpeakers( (int)a[5] );
	aim.gain = a[6]; aim.cutoff = a[7]; aim.send = a[8];
	room.wet = a[15]; room.decay = a[16]; room.bright = a[17]; room.size = a[18]; room.under = a[19];
	room.numechoes = a[21] > 0.0f; room.echoes[0].seconds = a[20]; room.echoes[0].gain = a[21];
	Space_SetRoom( &room );
	Space_Start( &v, 0 );
	for( i = 0; i < samples; i += block )
	{
		const int		n = MIN( block, samples - i );
		const float	t = (float)i / samples;
		float		length = 0.0f;

		for( k = 0; k < 3; k++ ) aim.direction[k] = a[9 + k] + ( a[12 + k] - a[9 + k] ) * t;
		for( k = 0; k < 3; k++ ) length += aim.direction[k] * aim.direction[k];
		for( k = 0; k < 3; k++ ) aim.direction[k] /= MAX( sqrtf( length ), 0.001f );
		Space_Begin( n );
		if( a[22] <= 0 || i < a[22] ) Space_Voice( &v, &aim, in + i, n );
		else if( v.active ) Space_Cut( &v );
		Space_End( left + i, right + i, n );
	}
	f = fopen( argv[2], "wb" );
	fwrite( left, 4, samples, f );
	fwrite( right, 4, samples, f );
	fclose( f );
	return 0;
}
