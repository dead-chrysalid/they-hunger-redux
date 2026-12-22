/*
skel_pose.c - pose sampling and blending for modern skeletal models
*/
#include <string.h>
#include "port.h"
#include "xash3d_types.h"
#include "const.h"
#include "com_model.h"
#include "xash3d_mathlib.h"
#include "skel_pose.h"

void Skel_QuatSlerp( const vec4_t a, const vec4_t b, float s, vec4_t out )
{
	float	d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
	float	sign = 1.0f, sa, sb, len;
	int	i;

	if( d < 0.0f )
	{
		d = -d;
		sign = -1.0f;
	}

	if( d < 0.9995f )
	{
		const float angle = acosf( d );
		const float inv = 1.0f / sinf( angle );

		sa = sinf(( 1.0f - s ) * angle ) * inv;
		sb = sinf( s * angle ) * inv * sign;
	}
	else
	{
		sa = 1.0f - s;
		sb = s * sign;
	}

	for( i = 0; i < 4; i++ )
		out[i] = a[i] * sa + b[i] * sb;

	len = sqrtf( out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3] );
	if( len > 0.0f )
	{
		len = 1.0f / len;
		for( i = 0; i < 4; i++ )
			out[i] *= len;
	}
}

void Skel_QuatMul( const vec4_t a, const vec4_t b, vec4_t out )
{
	vec4_t	r;

	r[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
	r[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
	r[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
	r[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
	memcpy( out, r, sizeof( r ));
}

void Skel_QuatInverse( const vec4_t q, vec4_t out )
{
	out[0] = -q[0];
	out[1] = -q[1];
	out[2] = -q[2];
	out[3] = q[3];
}

void Skel_QuatFromAxis( const vec3_t axis, float angle, vec4_t out )
{
	const float s = sinf( angle * 0.5f );

	out[0] = axis[0] * s;
	out[1] = axis[1] * s;
	out[2] = axis[2] * s;
	out[3] = cosf( angle * 0.5f );
}

// last key at or before the time
static int Skel_FindKey( const float *times, int numkeys, float time )
{
	int	lo = 0, hi = numkeys - 1;

	while( lo < hi )
	{
		const int mid = ( lo + hi + 1 ) / 2;

		if( times[mid] <= time ) lo = mid;
		else hi = mid - 1;
	}
	return lo;
}

// false when the joint has no keys and keeps its rest value
static qboolean Skel_SampleTrack( const studiohdr_t *hdr, const skel_track_t *track, float time, int size, float *out )
{
	const float	*times, *values, *a, *b;
	const int		stride = track->interp == SKEL_CUBIC ? size * 3 : size;
	const int		center = track->interp == SKEL_CUBIC ? size : 0;
	float		span, s;
	int		key, i;

	if( track->numkeys <= 0 )
		return false;

	times = SKEL_DATA( hdr, float, track->timeindex );
	values = SKEL_DATA( hdr, float, track->valueindex );
	key = Skel_FindKey( times, track->numkeys, time );
	a = values + key * stride + center;

	if( track->interp == SKEL_STEP || key == track->numkeys - 1 || time <= times[key] )
	{
		memcpy( out, a, size * sizeof( float ));
		return true;
	}

	b = a + stride;
	span = times[key + 1] - times[key];
	s = ( time - times[key] ) / span;

	if( track->interp == SKEL_CUBIC )
	{
		const float s2 = s * s, s3 = s2 * s;
		const float *outTangent = a + size, *inTangent = b - size;
		float len = 0.0f;

		for( i = 0; i < size; i++ )
		{
			out[i] = ( 2.0f * s3 - 3.0f * s2 + 1.0f ) * a[i] + ( s3 - 2.0f * s2 + s ) * span * outTangent[i]
				+ ( 3.0f * s2 - 2.0f * s3 ) * b[i] + ( s3 - s2 ) * span * inTangent[i];
			len += out[i] * out[i];
		}

		if( size == 4 && len > 0.0f )
		{
			len = 1.0f / sqrtf( len );
			for( i = 0; i < 4; i++ )
				out[i] *= len;
		}
	}
	else if( size == 4 )
	{
		Skel_QuatSlerp( a, b, s, out );
	}
	else
	{
		for( i = 0; i < size; i++ )
			out[i] = a[i] + ( b[i] - a[i] ) * s;
	}
	return true;
}

void Skel_SampleClip( const studiohdr_t *hdr, int clip, float time, float pos[][3], vec4_t *q )
{
	const skel_header_t	*skel = Skel_FromStudio( hdr );
	const skel_clip_t	*desc = SKEL_DATA( hdr, skel_clip_t, skel->clipindex ) + clip;
	const skel_track_t	*track = SKEL_DATA( hdr, skel_track_t, desc->trackindex );
	const float	*rest = SKEL_DATA( hdr, float, skel->restindex );
	int		i;

	for( i = 0; i < hdr->numbones; i++, track += 2, rest += 7 )
	{
		if( !Skel_SampleTrack( hdr, &track[0], time, 3, pos[i] ))
			memcpy( pos[i], rest, sizeof( vec3_t ));
		if( !Skel_SampleTrack( hdr, &track[1], time, 4, q[i] ))
			memcpy( q[i], rest + 3, sizeof( vec4_t ));
	}
}

void Skel_BlendPose( int numbones, float pos1[][3], vec4_t *q1, float pos2[][3], vec4_t *q2, float s, const byte *mask )
{
	int	i, j;

	s = bound( 0.0f, s, 1.0f );

	for( i = 0; i < numbones; i++ )
	{
		const float w = mask ? s * mask[i] * ( 1.0f / 255.0f ) : s;

		if( w <= 0.0f )
			continue;
		for( j = 0; j < 3; j++ )
			pos1[i][j] += ( pos2[i][j] - pos1[i][j] ) * w;
		Skel_QuatSlerp( q1[i], q2[i], w, q1[i] );
	}
}

void Skel_AddPose( const studiohdr_t *hdr, float pos1[][3], vec4_t *q1, float pos2[][3], vec4_t *q2, float s, const byte *mask )
{
	static const vec4_t	identity = { 0.0f, 0.0f, 0.0f, 1.0f };
	const skel_header_t	*skel = Skel_FromStudio( hdr );
	const float	*rest = SKEL_DATA( hdr, float, skel->restindex );
	int		i, j;

	s = bound( 0.0f, s, 1.0f );

	for( i = 0; i < hdr->numbones; i++, rest += 7 )
	{
		const float w = mask ? s * mask[i] * ( 1.0f / 255.0f ) : s;
		vec4_t	delta;

		if( w <= 0.0f )
			continue;
		for( j = 0; j < 3; j++ )
			pos1[i][j] += ( pos2[i][j] - rest[j] ) * w;
		Skel_QuatInverse( rest + 3, delta );
		Skel_QuatMul( delta, q2[i], delta );
		Skel_QuatSlerp( identity, delta, w, delta );
		Skel_QuatMul( q1[i], delta, q1[i] );
	}
}

void Skel_SampleSequence( const studiohdr_t *hdr, int sequence, float frame, const float blend[2], float pos[][3], vec4_t *q )
{
	const skel_header_t		*skel = Skel_FromStudio( hdr );
	const skel_sequence_t	*seq = SKEL_DATA( hdr, skel_sequence_t, skel->sequenceindex ) + sequence;
	const mstudioseqdesc_t	*desc = SKEL_DATA( hdr, mstudioseqdesc_t, hdr->seqindex ) + sequence;
	const skel_clip_t		*clips = SKEL_DATA( hdr, skel_clip_t, skel->clipindex );
	const int32_t		*grid = SKEL_DATA( hdr, int32_t, seq->clipindex );
	float	phase = desc->numframes > 1 ? frame / ( desc->numframes - 1 ) : 0.0f;
	float	x = bound( 0.0f, blend[0], 1.0f ) * ( seq->columns - 1 );
	float	y = bound( 0.0f, blend[1], 1.0f ) * ( seq->rows - 1 );
	int	column = Q_min( (int)x, Q_max( seq->columns - 2, 0 ));
	int	row = Q_min( (int)y, Q_max( seq->rows - 2, 0 ));
	int	r;
	float	pos2[MAXSTUDIOBONES][3], pos3[MAXSTUDIOBONES][3];
	vec4_t	q2[MAXSTUDIOBONES], q3[MAXSTUDIOBONES];

	x -= column;
	y -= row;
	phase = bound( 0.0f, phase, 1.0f );

	// clips of one grid share the phase, so their steps stay together
	for( r = 0; r < 2; r++ )
	{
		const int32_t *line = grid + ( row + r ) * seq->columns + column;
		float (*outPos)[3] = r ? pos3 : pos;
		vec4_t *outQ = r ? q3 : q;

		if( r && y <= 0.0f )
			break;
		Skel_SampleClip( hdr, line[0], phase * clips[line[0]].duration, outPos, outQ );
		if( x > 0.0f )
		{
			Skel_SampleClip( hdr, line[1], phase * clips[line[1]].duration, pos2, q2 );
			Skel_BlendPose( hdr->numbones, outPos, outQ, pos2, q2, x, NULL );
		}
		if( r ) Skel_BlendPose( hdr->numbones, pos, q, pos3, q3, y, NULL );
	}
}

void Skel_AdjustPose( const studiohdr_t *hdr, const float *adj, float pos[][3], vec4_t *q )
{
	const skel_header_t		*skel = Skel_FromStudio( hdr );
	const skel_controller_t	*extra = SKEL_DATA( hdr, skel_controller_t, skel->controllerindex );
	const mstudiobonecontroller_t	*control = SKEL_DATA( hdr, mstudiobonecontroller_t, hdr->bonecontrollerindex );
	int	i, j;

	for( i = 0; i < hdr->numbonecontrollers; i++ )
	{
		const int bone = control[i].bone;

		if( adj[i] == 0.0f )
			continue;

		if( control[i].type & ( STUDIO_X|STUDIO_Y|STUDIO_Z ))
		{
			for( j = 0; j < 3; j++ )
				pos[bone][j] += extra[i].axis[j] * adj[i];
		}
		else
		{
			vec4_t	turn;

			Skel_QuatFromAxis( extra[i].axis, adj[i], turn );
			Skel_QuatMul( turn, q[bone], q[bone] );
		}
	}
}
