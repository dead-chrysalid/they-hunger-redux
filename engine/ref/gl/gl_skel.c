/*
gl_skel.c - client playback of modern skeletal models

The server still says which sequence and frame an entity is in. On top of that
sampled pose this file adds what only the client needs to know about:

cross-fades - when a sequence starts, the difference to the pose shown last is
	kept and decays over the sequence's own fade time, while the new sequence
	already runs at full speed.
layers - a second sequence over some of the joints (a flinch while walking).
	The game sends it in entity_state_t: gaitsequence is the sequence + 1,
	fuser2 the start time modulo SKEL_LAYER_WRAP.
springs - joints that lag behind the animation (tails, belly, apron).
*/
#include "gl_local.h"
#include "studio.h"
#include "gl_skel.h"

#define SKEL_MAX_STATES	128
#define SKEL_LAYER_WRAP	1024.0	// seconds, paired with SetLayer in the game's animating.cpp
#define SKEL_STALE		0.5	// an entity not drawn for this long starts afresh
#define SKEL_SPRING_STEP	( 1.0f / 120.0f )
#define SKEL_TELEPORT	64.0f

typedef struct
{
	const cl_entity_t	*entity;
	const model_t	*model;
	const studiohdr_t	*header;		// changes when the model is reloaded
	double		time;
	int		sequence;
	float		frame;

	// pose shown last
	float		pos[MAXSTUDIOBONES][3];
	vec4_t		q[MAXSTUDIOBONES];

	// what the fade still has to make up for
	float		deltapos[MAXSTUDIOBONES][3];
	vec4_t		deltaq[MAXSTUDIOBONES];
	double		fadestart;
	float		fadetime;

	float		springdelta;
	uint		springsready;	// one bit for each spring
	vec3_t		tip[SKEL_MAX_SPRINGS];
	vec3_t		velocity[SKEL_MAX_SPRINGS];
	vec3_t		target[SKEL_MAX_SPRINGS];
} skel_state_t;

static skel_state_t	skel_states[SKEL_MAX_STATES];

void R_SkelNewMap( void )
{
	memset( skel_states, 0, sizeof( skel_states ));
}

static skel_state_t *R_SkelState( const cl_entity_t *e )
{
	int	i, oldest = 0;

	for( i = 0; i < SKEL_MAX_STATES; i++ )
	{
		if( skel_states[i].entity == e )
			return &skel_states[i];
		if( skel_states[i].time < skel_states[oldest].time )
			oldest = i;
	}
	memset( &skel_states[oldest], 0, sizeof( skel_states[oldest] ));
	skel_states[oldest].entity = e;
	return &skel_states[oldest];
}

static float R_SkelEase( float x )
{
	x = bound( 0.0f, x, 1.0f );
	return x * x * ( 3.0f - 2.0f * x );
}

static void R_SkelApplyLayer( const cl_entity_t *e, const studiohdr_t *hdr, double time, float pos[][3], vec4_t *q )
{
	static const float	blend[2] = { 0.5f, 0.5f };
	static float	layerpos[MAXSTUDIOBONES][3];
	static vec4_t	layerq[MAXSTUDIOBONES];
	const skel_header_t	*skel = Skel_FromStudio( hdr );
	const skel_sequence_t	*seq;
	const mstudioseqdesc_t	*desc;
	const byte	*mask = NULL;
	const int		sequence = e->curstate.gaitsequence - 1;
	float		age, duration, weight = 1.0f;

	if( e->player || sequence < 0 || sequence >= hdr->numseq )
		return;

	seq = SKEL_DATA( hdr, skel_sequence_t, skel->sequenceindex ) + sequence;
	desc = SKEL_DATA( hdr, mstudioseqdesc_t, hdr->seqindex ) + sequence;
	duration = ( desc->numframes - 1 ) / desc->fps;

	age = (float)fmod( time - e->curstate.fuser2, SKEL_LAYER_WRAP );
	if( age < 0.0f ) age += (float)SKEL_LAYER_WRAP;
	if( age >= duration ) return;

	if( seq->fadein > 0.0f ) weight = R_SkelEase( age / Q_min( seq->fadein, duration * 0.5f ));
	if( seq->fadeout > 0.0f ) weight = Q_min( weight, R_SkelEase(( duration - age ) / Q_min( seq->fadeout, duration * 0.5f )));
	if( seq->mask >= 0 ) mask = SKEL_DATA( hdr, skel_mask_t, skel->maskindex )[seq->mask].weight;

	Skel_SampleSequence( hdr, sequence, age * desc->fps, blend, layerpos, layerq );
	if( FBitSet( seq->flags, SKEL_ADDITIVE ))
		Skel_AddPose( hdr, pos, q, layerpos, layerq, weight, mask );
	else Skel_BlendPose( hdr->numbones, pos, q, layerpos, layerq, weight, mask );
}

void R_SkelAnimate( cl_entity_t *e, model_t *mod, const studiohdr_t *hdr, float frame, double time, float pos[][3], vec4_t *q )
{
	static const vec4_t	identity = { 0.0f, 0.0f, 0.0f, 1.0f };
	const skel_header_t	*skel = Skel_FromStudio( hdr );
	const int		sequence = e->curstate.sequence;
	const mstudioseqdesc_t	*desc = SKEL_DATA( hdr, mstudioseqdesc_t, hdr->seqindex ) + sequence;
	const skel_sequence_t	*seq = SKEL_DATA( hdr, skel_sequence_t, skel->sequenceindex ) + sequence;
	skel_state_t	*s = R_SkelState( e );
	const float	elapsed = (float)( time - s->time );
	int		i, j;

	if( s->model != mod || s->header != hdr || elapsed < 0.0f || elapsed > SKEL_STALE )
	{
		s->model = mod;
		s->header = hdr;
		s->fadetime = 0.0f;
		s->springsready = 0;
		s->springdelta = 0.0f;
	}
	else
	{
		// the same sequence starting over is a new start as well
		const qboolean restarted = !FBitSet( desc->flags, STUDIO_LOOPING ) && frame + 1.0f < s->frame;

		if( sequence != s->sequence || restarted )
		{
			s->fadetime = FBitSet( desc->flags, STUDIO_SNAP ) ? 0.0f : seq->fadein;
			s->fadestart = s->time;
			for( i = 0; i < hdr->numbones && s->fadetime > 0.0f; i++ )
			{
				vec4_t	inverse;

				VectorSubtract( s->pos[i], pos[i], s->deltapos[i] );
				Skel_QuatInverse( q[i], inverse );
				Skel_QuatMul( s->q[i], inverse, s->deltaq[i] );
			}
		}
		s->springdelta = elapsed;
	}

	if( s->fadetime > 0.0f )
	{
		const float	left = 1.0f - R_SkelEase( (float)( time - s->fadestart ) / s->fadetime );

		if( left <= 0.0f ) s->fadetime = 0.0f;
		for( i = 0; i < hdr->numbones && left > 0.0f; i++ )
		{
			vec4_t	delta;

			Skel_QuatSlerp( identity, s->deltaq[i], left, delta );
			Skel_QuatMul( delta, q[i], q[i] );
			for( j = 0; j < 3; j++ )
				pos[i][j] += s->deltapos[i][j] * left;
		}
	}

	memcpy( s->pos, pos, hdr->numbones * sizeof( s->pos[0] ));
	memcpy( s->q, q, hdr->numbones * sizeof( s->q[0] ));
	s->time = time;
	s->sequence = sequence;
	s->frame = frame;

	// a layer has its own ramps, it stays out of the fades
	R_SkelApplyLayer( e, hdr, time, pos, q );
}

// turns the axes of a transform about its origin
static void R_SkelTurn( matrix3x4 transform, const vec3_t axis, float angle )
{
	const float	s = sinf( angle ), c = cosf( angle );
	int		i, j;

	for( i = 0; i < 3; i++ )
	{
		vec3_t	v, side;
		float	along;

		for( j = 0; j < 3; j++ )
			v[j] = transform[j][i];
		CrossProduct( axis, v, side );
		along = DotProduct( axis, v ) * ( 1.0f - c );
		for( j = 0; j < 3; j++ )
			transform[j][i] = v[j] * c + side[j] * s + axis[j] * along;
	}
}

void R_SkelSpring( const cl_entity_t *e, const studiohdr_t *hdr, int bone, matrix3x4 transform )
{
	const skel_header_t	*skel = Skel_FromStudio( hdr );
	const skel_spring_t	*spring = SKEL_DATA( hdr, skel_spring_t, skel->springindex );
	skel_state_t	*s;
	vec3_t		origin, target, rest, dir, axis, move;
	float		length, angle;
	int		n, i, k;

	for( n = 0; n < skel->numsprings && spring[n].bone != bone; n++ );
	if( n == skel->numsprings ) return;
	spring += n;
	s = R_SkelState( e );

	Matrix3x4_OriginFromMatrix( transform, origin );
	Matrix3x4_VectorTransform( transform, spring->tip, target );
	VectorSubtract( target, origin, rest );
	length = VectorLength( rest );
	if( length < 0.01f ) return;
	VectorScale( rest, 1.0f / length, rest );

	VectorSubtract( target, s->target[n], move );
	if( !FBitSet( s->springsready, BIT( n )) || VectorLength( move ) > SKEL_TELEPORT )
	{
		VectorCopy( target, s->tip[n] );
		VectorClear( s->velocity[n] );
	}
	else if( s->springdelta > 0.0f )
	{
		const float	delta = Q_min( s->springdelta, 0.1f );
		const int		steps = Q_max( 1, (int)( delta / SKEL_SPRING_STEP + 0.999f ));
		const float	h = delta / steps;

		for( k = 1; k <= steps; k++ )
		{
			for( i = 0; i < 3; i++ )
			{
				const float	goal = s->target[n][i] + move[i] * k / steps;
				float		force = ( goal - s->tip[n][i] ) * spring->stiffness;

				// damped against the animation, so steady motion does not drag
				force += ( move[i] / delta - s->velocity[n][i] ) * spring->damping;
				if( i == 2 ) force -= spring->gravity;
				s->velocity[n][i] += force * h;
				s->tip[n][i] += s->velocity[n][i] * h;
			}
		}
	}
	VectorCopy( target, s->target[n] );
	SetBits( s->springsready, BIT( n ));

	VectorSubtract( s->tip[n], origin, dir );
	if( VectorLength( dir ) < 0.01f ) VectorCopy( rest, dir );
	VectorNormalize( dir );
	CrossProduct( rest, dir, axis );
	angle = atan2f( VectorLength( axis ), DotProduct( rest, dir ));
	if( angle < 0.0005f ) return;
	if( VectorLength( axis ) < 0.0001f ) return;
	VectorNormalize( axis );

	if( angle > spring->limit )
	{
		angle = spring->limit;
		VectorScale( s->velocity[n], 0.5f, s->velocity[n] );
	}
	R_SkelTurn( transform, axis, angle );

	// the tip stays on its sphere around the joint
	Matrix3x4_VectorTransform( transform, spring->tip, s->tip[n] );
}
