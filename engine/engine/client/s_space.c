/*
s_space.c - sounds in a room: two ears, walls in between, echo

Each voice: loudness, two low-pass filters (walls, distance, water), then a filter and a delay for each ear. A part of it
goes into the room: single echoes from the walls that are there, and a network of delays for the rest. Every number moves
within a block from its old to its new value, so nothing clicks.
*/
#include <math.h>
#include <string.h>
#include <immintrin.h>
#include <intrin.h>
#include "s_space.h"
#include "s_hrtf.h"

#define PI		3.14159265f
#define FADE		128	// samples from one direction to the next
#define ECHO_LINE		65536	// has to be a power of two
#define TANK_LINES		8
#define TANK_LENGTH		4096	// has to be a power of two
#define MIN( a, b )		(( a ) < ( b ) ? ( a ) : ( b ))
#define MAX( a, b )		(( a ) > ( b ) ? ( a ) : ( b ))

typedef char history_is_long_enough[SPACE_HISTORY >= HRTF_TAPS + HRTF_MAXDELAY + 2 ? 1 : -1];
typedef char filter_fits[HRTF_TAPS == 48 ? 1 : -1];

typedef struct
{
	int	delay[2];
	float	gain[2];
} echo_t;

// a feedback delay network
typedef struct
{
	const int		*lengths;
	__declspec( align( 16 )) float	low[TANK_LINES];
	__declspec( align( 16 )) float	keep[TANK_LINES], damp[TANK_LINES];
	float		line[TANK_LINES][TANK_LENGTH];
	float		weight, scale;
	int		asleep;
} tank_t;

static const int	tank_small[TANK_LINES] = { 263, 331, 397, 463, 541, 617, 701, 809 };
static const int	tank_large[TANK_LINES] = { 1187, 1373, 1571, 1777, 2011, 2269, 2557, 2887 };

static struct
{
	int	speakers;
	float	left[SPACE_BLOCK], right[SPACE_BLOCK], send[SPACE_BLOCK];
	float	pop[3];			// what is left of sounds that were cut off

	// room
	space_room_t	room;
	float	line[ECHO_LINE];
	unsigned int	pos;
	float	echolow;
	echo_t	echoes[2][SPACE_ECHOES];
	int	numechoes[2], echoset;
	float	echofade;			// 1: only the current set
	float	diffuse[2][1024];
	tank_t	tanks[2];
	int	quiet;			// samples since something went in

	float	under, underlow[4];
	float	limit;
	unsigned int	csr;
} sp;

static float Space_Coef( float cutoff )
{
	return cutoff >= SPACE_OPEN * 0.9f ? 1.0f : 1.0f - expf( -2.0f * PI * MAX( cutoff, 20.0f ) / SPACE_RATE );
}

void Space_Reset( void )
{
	const int speakers = sp.speakers;

	memset( &sp, 0, sizeof( sp ));
	sp.speakers = speakers;
	sp.tanks[0].lengths = tank_small;
	sp.tanks[1].lengths = tank_large;
	sp.tanks[0].asleep = sp.tanks[1].asleep = 1;
	sp.echofade = 1.0f;
	sp.limit = 1.0f;
	sp.quiet = 1 << 28;
}

void Space_SetSpeakers( int speakers )
{
	sp.speakers = speakers;
}

/*
------------------------------------------------------------------------------
	ears
------------------------------------------------------------------------------
*/
// the filter of one ear. side: 1 - right, -1 - left
static void Space_Ear( const float *dir, float side, float *filter, int *delay )
{
	const float	length = MIN( sqrtf( dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2] ), 1.0f );
	const float	up = length > 0.001f ? MAX( -1.0f, MIN( dir[2] / length, 1.0f )) : 0.0f;
	float		el = asinf( up ) * ( 180.0f / PI ), az = atan2f( dir[1] * side, dir[0] ) * ( 180.0f / PI ), wait = 0.0f, sum = 0.0f;
	int		e, a, i, k;

	if( az < 0.0f ) az += 360.0f;
	el = MAX( 0.0f, MIN(( el - HRTF_LOWEST ) / HRTF_STEP, HRTF_ELEVATIONS - 1.001f ));
	az = MIN( az / HRTF_STEP, HRTF_AZIMUTHS - 0.001f );
	e = (int)el;
	a = (int)az;
	el -= e;
	az -= a;

	memset( filter, 0, sizeof( float ) * HRTF_TAPS );
	for( i = 0; i < 4; i++ )
	{
		const int		ei = e + ( i >> 1 ), ai = ( a + ( i & 1 )) % HRTF_AZIMUTHS;
		const float	part = (( i >> 1 ) ? el : 1.0f - el ) * (( i & 1 ) ? az : 1.0f - az ) * length;

		for( k = 0; k < HRTF_TAPS; k++ )
			filter[k] += hrtf_filter[ei][ai][k] * part * ( 1.0f / 8192.0f );
		wait += hrtf_delay[ei][ai] * part;
		sum += part;
	}
	// the rest comes from everywhere
	filter[0] += 1.0f - sum;
	wait += ( 1.0f - sum ) * hrtf_delay[-(int)HRTF_LOWEST / (int)HRTF_STEP][0];
	*delay = (int)( wait + 0.5f );
}

// AVX and FMA, by the processor and by Windows
static int Space_IsWide( void )
{
	static int	known = -1;
	int		r[4];

	if( known < 0 )
	{
		__cpuid( r, 1 );
		known = ( r[2] & ( 1 << 27 )) && ( r[2] & ( 1 << 28 )) && ( r[2] & ( 1 << 12 )) && ( _xgetbv( 0 ) & 6 ) == 6;
	}
	return known;
}

static int Space_ConvolveWide( float *out, const float *in, const float *filter, int count )
{
	int	i, k;

	for( i = 0; i + 32 <= count; i += 32 )
	{
		__m256	a = _mm256_setzero_ps(), b = a, c = a, d = a;

		for( k = 0; k < HRTF_TAPS; k++ )
		{
			const __m256	h = _mm256_broadcast_ss( filter + k );
			const float	*x = in + i - k;

			a = _mm256_fmadd_ps( h, _mm256_loadu_ps( x ), a );
			b = _mm256_fmadd_ps( h, _mm256_loadu_ps( x + 8 ), b );
			c = _mm256_fmadd_ps( h, _mm256_loadu_ps( x + 16 ), c );
			d = _mm256_fmadd_ps( h, _mm256_loadu_ps( x + 24 ), d );
		}
		_mm256_storeu_ps( out + i, a );
		_mm256_storeu_ps( out + i + 8, b );
		_mm256_storeu_ps( out + i + 16, c );
		_mm256_storeu_ps( out + i + 24, d );
	}
	_mm256_zeroupper();
	return i;
}

static void Space_Convolve( float *out, const float *in, const float *filter, int count )
{
	int	i, k;

	for( i = Space_IsWide() ? Space_ConvolveWide( out, in, filter, count ) : 0; i + 8 <= count; i += 8 )
	{
		__m128	a = _mm_setzero_ps(), b = _mm_setzero_ps();

		for( k = 0; k < HRTF_TAPS; k++ )
		{
			const __m128	h = _mm_set1_ps( filter[k] );

			a = _mm_add_ps( a, _mm_mul_ps( h, _mm_loadu_ps( in + i - k )));
			b = _mm_add_ps( b, _mm_mul_ps( h, _mm_loadu_ps( in + i - k + 4 )));
		}
		_mm_storeu_ps( out + i, a );
		_mm_storeu_ps( out + i + 4, b );
	}
	for( ; i < count; i++ )
	{
		float	sum = 0.0f;

		for( k = 0; k < HRTF_TAPS; k++ ) sum += filter[k] * in[i - k];
		out[i] = sum;
	}
}

static void Space_Add( float *out, const float *in, int count )
{
	int	i;

	for( i = 0; i + 4 <= count; i += 4 )
		_mm_storeu_ps( out + i, _mm_add_ps( _mm_loadu_ps( out + i ), _mm_loadu_ps( in + i )));
	for( ; i < count; i++ ) out[i] += in[i];
}

void Space_Start( space_voice_t *v, int middle )
{
	memset( v, 0, sizeof( *v ));
	v->active = middle ? 2 : 1;
}

// Loudness and low-pass filters, and what goes into the room. memory: of the two filters
static void Space_Shape( space_voice_t *v, const space_aim_t *aim, const float *in, float *out, float *memory, int first, int count )
{
	const float	coef = Space_Coef( aim->cutoff );
	float		gain = v->gain, a = v->coef, send = v->send, one = memory[0], two = memory[1];
	const float	dgain = ( aim->gain - gain ) / count, da = ( coef - a ) / count, dsend = ( aim->send - send ) / count;
	int		i;

	if( a == 1.0f && coef == 1.0f )
	{
		for( i = 0; i < count; i++ )
		{
			gain += dgain;
			send += dsend;
			out[i] = in[i] * gain;
			sp.send[i] += in[i] * send;
		}
		one = two = in[count - 1];
	}
	else
	{
		for( i = 0; i < count; i++ )
		{
			gain += dgain;
			send += dsend;
			a += da;
			one += a * ( in[i] - one );
			two += a * ( one - two );
			out[i] = two * gain;
			sp.send[i] += two * send;
		}
	}
	memory[0] = one;
	memory[1] = two;
	if( first ) v->last[2] = 0.0f;
	v->last[2] += two * aim->send;
}

static void Space_First( space_voice_t *v, const space_aim_t *aim )
{
	if( v->filtered || v->active > 2 ) return;
	v->coef = Space_Coef( aim->cutoff );
	v->gain = v->active == 1 ? aim->gain : 0.0f;
	v->send = v->active == 1 ? aim->send : 0.0f;
}

void Space_Voice( space_voice_t *v, const space_aim_t *aim, const float *in, int count )
{
	float	buffer[SPACE_HISTORY + SPACE_BLOCK + 8], ear[SPACE_BLOCK], *x = buffer + SPACE_HISTORY;
	float	*const out[2] = { sp.left, sp.right };
	float	moved = 0.0f;
	int	i, side;

	if( count <= 0 ) return;
	Space_First( v, aim );
	memcpy( buffer, v->past, sizeof( v->past ));
	Space_Shape( v, aim, in, x, v->low, 1, count );
	for( i = 0; i < 3; i++ )
		moved += fabsf( aim->direction[i] - v->direction[i] );

	if( sp.speakers )
	{
		const float	most = aim->gain > 1.0f ? 1.0f : 1.0f / MAX( aim->gain, 0.001f );	// as before: louder than all isn't possible

		for( side = 0; side < 2; side++ )
		{
			const float	want = MIN( 1.0f + ( side ? aim->direction[1] : -aim->direction[1] ), most );
			float		pan = v->filtered && v->speakers ? v->pan[side] : want;
			const float	dpan = ( want - pan ) / count;

			for( i = 0; i < count; i++ )
			{
				pan += dpan;
				out[side][i] += x[i] * pan;
			}
			v->pan[side] = want;
			v->last[side] = x[count - 1] * want;
		}
	}
	else
	{
		const int	fresh = !v->filtered || v->speakers;

		for( side = 0; side < 2; side++ )
		{
			if( fresh || moved > 0.008f )
			{
				float	filter[HRTF_TAPS], before[FADE];
				const int	fade = fresh ? 0 : MIN( FADE, count );
				int	delay;

				Space_Ear( aim->direction, side ? 1.0f : -1.0f, filter, &delay );
				if( fade ) Space_Convolve( before, x - v->delay[side], v->filter[side], fade );
				memcpy( v->filter[side], filter, sizeof( filter ));
				v->delay[side] = delay;
				Space_Convolve( ear, x - delay, filter, count );
				for( i = 0; i < fade; i++ )
					ear[i] = before[i] + ( ear[i] - before[i] ) * ( i + 1 ) / fade;
			}
			else Space_Convolve( ear, x - v->delay[side], v->filter[side], count );
			Space_Add( out[side], ear, count );
			v->last[side] = ear[count - 1];
		}
	}

	if( !v->filtered || moved > 0.008f || sp.speakers )
		memcpy( v->direction, aim->direction, sizeof( v->direction ));
	v->speakers = sp.speakers;
	v->filtered = 1;
	v->gain = aim->gain;
	v->send = aim->send;
	v->coef = Space_Coef( aim->cutoff );
	memcpy( v->past, buffer + count, sizeof( v->past ));
}

void Space_Flat( space_voice_t *v, const space_aim_t *aim, const float *left, const float *right, int count )
{
	float	x[SPACE_BLOCK];
	int	side;

	if( count <= 0 ) return;
	Space_First( v, aim );
	for( side = 0; side < 2; side++ )
	{
		Space_Shape( v, aim, side ? right : left, x, v->low + side * 2, !side, count );
		Space_Add( side ? sp.right : sp.left, x, count );
		v->last[side] = x[count - 1];
	}
	v->active = 3;
	v->gain = aim->gain;
	v->send = aim->send;
	v->coef = Space_Coef( aim->cutoff );
}

void Space_Cut( space_voice_t *v )
{
	int	i;

	for( i = 0; i < 3; i++ ) sp.pop[i] += v->last[i];
	memset( v, 0, sizeof( *v ));
}

/*
------------------------------------------------------------------------------
	the room
------------------------------------------------------------------------------
*/
static void Space_SetTank( tank_t *t, const space_room_t *room )
{
	float	energy = 0.0f;
	int	i;

	for( i = 0; i < TANK_LINES; i++ )
	{
		const float	seconds = (float)t->lengths[i] / SPACE_RATE;
		const float	keep = powf( 10.0f, -3.0f * seconds / MAX( room->decay, 0.05f ));
		const float	treble = powf( 10.0f, -3.0f * seconds / MAX( room->decay * room->bright, 0.03f )) / keep;

		t->keep[i] = keep;
		t->damp[i] = 2.0f * treble / ( 1.0f + treble );
		energy += keep * keep / TANK_LINES;
	}
	// a long echo is not louder than a short one
	t->scale = sqrtf( 1.0f - energy ) * 0.5f;
}

void Space_SetRoom( const space_room_t *room )
{
	int	i, k;

	Space_SetTank( &sp.tanks[0], room );
	Space_SetTank( &sp.tanks[1], room );

	if( sp.echofade >= 1.0f )
	{
		const int	next = !sp.echoset;

		for( i = 0; i < room->numechoes && i < SPACE_ECHOES; i++ )
		{
			const space_echo_t	*from = &room->echoes[i];
			echo_t		*to = &sp.echoes[next][i];

			for( k = 0; k < 2; k++ )
			{
				const float	toward = k ? from->direction[1] : -from->direction[1];

				to->gain[k] = from->gain * ( 0.75f + 0.35f * toward );
				to->delay[k] = (int)( MIN( from->seconds, SPACE_ECHO_TIME ) * SPACE_RATE + 14.0f * ( 1.0f - toward ));
			}
		}
		sp.numechoes[next] = i;
		sp.echoset = next;
		sp.echofade = 0.0f;
	}
	sp.room = *room;
}

static void Space_Tank( tank_t *t, const float *in, float *left, float *right, float to, int count )
{
	const float	step = ( to - t->weight ) / count;
	const __m128	fourth = _mm_set1_ps( 2.0f / TANK_LINES );
	__m128		lowa = _mm_load_ps( t->low ), lowb = _mm_load_ps( t->low + 4 );
	const __m128	keepa = _mm_load_ps( t->keep ), keepb = _mm_load_ps( t->keep + 4 );
	const __m128	dampa = _mm_load_ps( t->damp ), dampb = _mm_load_ps( t->damp + 4 );
	float		weight = t->weight;
	int		i, k;

	for( i = 0; i < count; i++ )
	{
		const unsigned int	pos = sp.pos + i;
		__declspec( align( 16 )) float	v[TANK_LINES];
		__m128		a, b, sum;

		for( k = 0; k < TANK_LINES; k++ )
			v[k] = t->line[k][( pos - t->lengths[k] ) & ( TANK_LENGTH - 1 )];
		weight += step;
		left[i] += ( v[0] - v[2] + v[4] - v[6] ) * weight * t->scale;
		right[i] += ( v[1] - v[3] + v[5] - v[7] ) * weight * t->scale;

		a = _mm_load_ps( v );
		b = _mm_load_ps( v + 4 );
		lowa = _mm_add_ps( lowa, _mm_mul_ps( dampa, _mm_sub_ps( a, lowa )));
		lowb = _mm_add_ps( lowb, _mm_mul_ps( dampb, _mm_sub_ps( b, lowb )));
		a = _mm_mul_ps( lowa, keepa );
		b = _mm_mul_ps( lowb, keepb );
		sum = _mm_add_ps( a, b );
		sum = _mm_add_ps( sum, _mm_movehl_ps( sum, sum ));
		sum = _mm_add_ss( sum, _mm_shuffle_ps( sum, sum, 1 ));
		sum = _mm_sub_ps( _mm_set1_ps( in[i] ), _mm_mul_ps( _mm_shuffle_ps( sum, sum, 0 ), fourth ));
		_mm_store_ps( v, _mm_add_ps( a, sum ));
		_mm_store_ps( v + 4, _mm_add_ps( b, sum ));
		for( k = 0; k < TANK_LINES; k++ )
			t->line[k][pos & ( TANK_LENGTH - 1 )] = v[k];
	}
	_mm_store_ps( t->low, lowa );
	_mm_store_ps( t->low + 4, lowb );
	t->weight = to;
}

// makes many small echoes out of one
static float Space_Diffuse( float *line, int length, float x, unsigned int pos )
{
	const float	old = line[( pos - length ) & 1023], y = old - 0.6f * x;

	line[pos & 1023] = x + 0.6f * y;
	return y;
}

static void Space_Echo( int count )
{
	const float	fade = 1.0f / ( 0.12f * SPACE_RATE );
	const float	large = MAX( 0.0f, MIN( sp.room.size, 1.0f )), wet = sp.room.wet;
	float		late[SPACE_BLOCK], loudest = 0.0f;
	int		i, k, set;

	for( i = 0; i < count; i++ )
		loudest = MAX( loudest, fabsf( sp.send[i] ));
	sp.quiet = loudest > 1e-6f ? 0 : MIN( sp.quiet + count, 1 << 28 );
	if( sp.quiet > ( sp.room.decay + 1.5f ) * SPACE_RATE )
	{
		// Nothing has been heard for a long time. The lines are cleared once, the next sound finds them empty
		if( !sp.tanks[0].asleep )
		{
			for( i = 0; i < 2; i++ )
			{
				memset( sp.tanks[i].line, 0, sizeof( sp.tanks[i].line ));
				memset( sp.tanks[i].low, 0, sizeof( sp.tanks[i].low ));
				sp.tanks[i].asleep = 1;
			}
			memset( sp.line, 0, sizeof( sp.line ));
			memset( sp.diffuse, 0, sizeof( sp.diffuse ));
		}
		sp.tanks[0].weight = ( 1.0f - large ) * wet;
		sp.tanks[1].weight = large * wet;
		sp.echofade = 1.0f;
		sp.pos += count;
		return;
	}
	if( sp.tanks[0].asleep )
	{
		sp.tanks[0].weight = ( 1.0f - large ) * wet;
		sp.tanks[1].weight = large * wet;
	}
	sp.tanks[0].asleep = sp.tanks[1].asleep = 0;

	for( i = 0; i < count; i++ )
	{
		const unsigned int	pos = sp.pos + i;

		// walls swallow the highest treble
		sp.echolow += 0.55f * ( sp.send[i] - sp.echolow );
		sp.line[pos & ( ECHO_LINE - 1 )] = sp.echolow;
		late[i] = Space_Diffuse( sp.diffuse[1], 389, Space_Diffuse( sp.diffuse[0], 142, sp.echolow, pos ), pos );
	}

	for( set = 0; set < 2; set++ )
	{
		const int	current = set == sp.echoset;
		float	from = current ? sp.echofade : 1.0f - sp.echofade, step = current ? fade : -fade;

		if( !current && from <= 0.0f ) continue;
		for( k = 0; k < sp.numechoes[set]; k++ )
		{
			const echo_t	*e = &sp.echoes[set][k];
			float		w = from;

			for( i = 0; i < count; i++ )
			{
				const unsigned int	pos = sp.pos + i;

				w = MAX( 0.0f, MIN( w + step, 1.0f ));
				sp.left[i] += sp.line[( pos - e->delay[0] ) & ( ECHO_LINE - 1 )] * e->gain[0] * w;
				sp.right[i] += sp.line[( pos - e->delay[1] ) & ( ECHO_LINE - 1 )] * e->gain[1] * w;
			}
		}
	}
	sp.echofade = MIN( 1.0f, sp.echofade + fade * count );

	Space_Tank( &sp.tanks[0], late, sp.left, sp.right, ( 1.0f - large ) * wet, count );
	Space_Tank( &sp.tanks[1], late, sp.left, sp.right, large * wet, count );
	sp.pos += count;
}

/*
------------------------------------------------------------------------------
	a block
------------------------------------------------------------------------------
*/
void Space_Begin( int count )
{
	// numbers next to zero, which every echo ends in, are very slow to calculate with. Only until Space_End
	sp.csr = _mm_getcsr();
	_mm_setcsr( sp.csr | 0x8040 );
	memset( sp.left, 0, sizeof( float ) * count );
	memset( sp.right, 0, sizeof( float ) * count );
	memset( sp.send, 0, sizeof( float ) * count );
}

void Space_End( float *left, float *right, int count )
{
	int	i, k;

	for( i = 0; i < count && fabsf( sp.pop[0] ) + fabsf( sp.pop[1] ) + fabsf( sp.pop[2] ) > 1e-6f; i++ )
	{
		for( k = 0; k < 3; k++ ) sp.pop[k] *= 0.985f;
		sp.left[i] += sp.pop[0];
		sp.right[i] += sp.pop[1];
		sp.send[i] += sp.pop[2];
	}
	if( i < count ) sp.pop[0] = sp.pop[1] = sp.pop[2] = 0.0f;

	Space_Echo( count );

	if( sp.under > 0.001f || sp.room.under > 0.001f )
	{
		const float	step = ( sp.room.under - sp.under ) / count;
		float		*const out[2] = { sp.left, sp.right };

		for( k = 0; k < 2; k++ )
		{
			float	one = sp.underlow[k * 2], two = sp.underlow[k * 2 + 1], under = sp.under;

			for( i = 0; i < count; i++ )
			{
				float	a;

				under += step;
				a = 1.0f - under * 0.91f;		// 650 Hz
				one += a * ( out[k][i] - one );
				two += a * ( one - two );
				out[k][i] = two * ( 1.0f + 0.4f * under );
			}
			sp.underlow[k * 2] = one;
			sp.underlow[k * 2 + 1] = two;
		}
		sp.under = sp.room.under;
	}
	else
	{
		sp.under = 0.0f;
		sp.underlow[0] = sp.underlow[1] = sp.left[count - 1];
		sp.underlow[2] = sp.underlow[3] = sp.right[count - 1];
	}

	memcpy( left, sp.left, sizeof( float ) * count );
	memcpy( right, sp.right, sizeof( float ) * count );
	_mm_setcsr( sp.csr );
}

void Space_Limit( float *left, float *right, int count )
{
	float	loudest = 0.0f, want, gain = sp.limit, reach;
	int	i;

	for( i = 0; i < count; i++ )
		loudest = MAX( loudest, MAX( fabsf( left[i] ), fabsf( right[i] )));
	want = loudest > 0.97f ? 0.97f / loudest : 1.0f;
	if( want >= gain )
	{
		// back within a third of a second
		const float	back = 1.0f - expf( -count / ( 0.1f * SPACE_RATE ));

		want = gain + ( want - gain ) * back;
		if( want > 0.9995f ) want = 1.0f;
	}
	if( gain == 1.0f && want == 1.0f ) return;
	reach = ( want - gain ) / MIN( count, 64 );
	for( i = 0; i < count; i++ )
	{
		gain = want < sp.limit ? MAX( gain + reach, want ) : MIN( gain + reach, want );
		left[i] = MAX( -1.0f, MIN( left[i] * gain, 1.0f ));
		right[i] = MAX( -1.0f, MIN( right[i] * gain, 1.0f ));
	}
	sp.limit = want;
}
