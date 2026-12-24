/*
gl_liquid.c - liquid that tilts and sloshes in a bottle (the molotov in the hand)

A model brings the inside of the bottle as a closed mesh with a texture named "*liquid*", full to the
brim. It is cut off here by a plane, the surface of the liquid, and closed with a lid. How high the
plane stands follows from how much there is in it, so the amount stays the same however the bottle is
held. Which way it leans follows from gravity and from how the bottle is moved: a damped spring that
goes over the mark and comes back.
*/
#include "gl_local.h"

#if XASH_RAYTRACING
#include "gl_liquid.h"

#define LIQUID_MAX_VERTS 1024
#define LIQUID_MAX_RIM 256

typedef struct
{
	vec3_t pos, normal;
	float s, t;
} liquidvert_t;

typedef struct
{
	double	time;
	vec3_t	place, velocity, pull;	// of the bottle; pull is its smoothed acceleration
	float	lean[2], speed[2];	// of the surface: how far its normal leans to x and y of the world
	float	ripple, phase;
} slosh_t;

static liquidvert_t liquid_in[LIQUID_MAX_VERTS];	// triangles
static int liquid_num;
static vec3_t rim[LIQUID_MAX_RIM];
static slosh_t slosh;	// of the view model, the only one that is watched closely enough

static cvar_t *r_liquid_fill, *r_liquid_speed, *r_liquid_damping, *r_liquid_strength;

void R_LiquidInit( void )
{
	r_liquid_fill = gEngfuncs.Cvar_Get( "r_liquid_fill", "0.76", 0, "how full bottles are (0..1)" );
	r_liquid_speed = gEngfuncs.Cvar_Get( "r_liquid_speed", "13", 0, "how fast liquid in a bottle swings" );
	r_liquid_damping = gEngfuncs.Cvar_Get( "r_liquid_damping", "0.16", 0, "how soon it comes to rest (0..1)" );
	r_liquid_strength = gEngfuncs.Cvar_Get( "r_liquid_strength", "1", 0, "how much it answers to movement" );
}

qboolean R_IsLiquidTexture( const char *name )
{
	return Q_stristr( name, "liquid" ) != NULL;
}

qboolean R_IsBottleGlass( const char *name )
{
	return Q_stristr( name, "mol_glass" ) != NULL;
}

static void Liquid_Gather( const short *cmd, float s, float t, vec3_t *verts, vec3_t *norms )
{
	int i, k;

	liquid_num = 0;
	while(( i = *( cmd++ )))
	{
		const qboolean fan = i < 0;
		if( fan ) i = -i;
		for( k = 0; k + 2 < i && liquid_num + 3 <= LIQUID_MAX_VERTS; k++ )
		{
			// the winding of the strip and fan conversion in gl_studio.c
			const int order[3] = { fan ? 0 : k + ( 2 - k % 2 ), fan ? k + 2 : k + ( 1 + k % 2 ), fan ? k + 1 : k };
			int n;
			for( n = 0; n < 3; n++ )
			{
				const short *c = cmd + order[n] * 4;
				liquidvert_t *v = &liquid_in[liquid_num++];
				VectorCopy( verts[c[0]], v->pos );
				VectorCopy( norms[c[0]], v->normal );
				v->s = c[2] * s;
				v->t = c[3] * t;
			}
		}
		cmd += i * 4;
	}
}

// Signed volume of a triangle over a point.
static float Liquid_Tetra( const vec3_t o, const vec3_t a, const vec3_t b, const vec3_t c )
{
	vec3_t x, y, z, n;
	VectorSubtract( a, o, x );
	VectorSubtract( b, o, y );
	VectorSubtract( c, o, z );
	CrossProduct( x, y, n );
	return DotProduct( n, z ) / 6.0f;
}

static void Liquid_Between( const liquidvert_t *a, const liquidvert_t *b, float da, float db, liquidvert_t *out )
{
	const float f = da / ( da - db );
	int k;
	for( k = 0; k < 3; k++ )
	{
		out->pos[k] = a->pos[k] + ( b->pos[k] - a->pos[k] ) * f;
		out->normal[k] = a->normal[k] + ( b->normal[k] - a->normal[k] ) * f;
	}
	out->s = a->s + ( b->s - a->s ) * f;
	out->t = a->t + ( b->t - a->t ) * f;
}

// The part of a triangle under the plane: 0, 3 or 4 corners. The cut, if there is one, in two points.
static int Liquid_Clip( const liquidvert_t *tri, const vec3_t n, float height, liquidvert_t *out, vec3_t *cut, int *numcut )
{
	float d[3];
	int k, count = 0;

	*numcut = 0;
	for( k = 0; k < 3; k++ )
		d[k] = DotProduct( tri[k].pos, n ) - height;
	for( k = 0; k < 3; k++ )
	{
		const int next = ( k + 1 ) % 3;
		if( d[k] <= 0.0f )
			out[count++] = tri[k];
		if(( d[k] <= 0.0f ) != ( d[next] <= 0.0f ))
		{
			Liquid_Between( &tri[k], &tri[next], d[k], d[next], &out[count] );
			if( *numcut < 2 )
				VectorCopy( out[count].pos, cut[( *numcut )++] );
			count++;
		}
	}
	return count;
}

static float Liquid_Volume( const vec3_t n, float height, const vec3_t middle )
{
	// from a point on the plane the lid has no volume
	vec3_t o, cut[2];
	liquidvert_t part[4];
	float volume = 0.0f;
	int i, k, count, numcut;

	VectorMA( middle, height - DotProduct( middle, n ), n, o );
	for( i = 0; i + 2 < liquid_num; i += 3 )
	{
		count = Liquid_Clip( &liquid_in[i], n, height, part, cut, &numcut );
		for( k = 1; k + 1 < count; k++ )
			volume += Liquid_Tetra( o, part[0].pos, part[k].pos, part[k + 1].pos );
	}
	return fabs( volume );
}

static void Liquid_Slosh( const vec3_t middle, vec3_t n )
{
	const double now = gpGlobals->time;
	float dt = (float)( now - slosh.time );
	const float swing = r_liquid_speed->value, damping = bound( 0.02f, r_liquid_damping->value, 1.0f );
	int k, step;

	if( dt < 0.0f || dt > 0.35f )
	{
		// it was away: at rest
		memset( &slosh, 0, sizeof( slosh ));
		slosh.time = now;
		VectorCopy( middle, slosh.place );
	}
	else if( dt > 0.0001f )
	{
		vec3_t velocity, force;
		for( k = 0; k < 3; k++ )
		{
			velocity[k] = ( middle[k] - slosh.place[k] ) / dt;
			if( fabs( velocity[k] ) > 2000.0f )
				velocity[k] = slosh.velocity[k]; // a teleport
			force[k] = bound( -1600.0f, ( velocity[k] - slosh.velocity[k] ) / dt, 1600.0f );
			slosh.pull[k] += ( force[k] - slosh.pull[k] ) * Q_min( 1.0f, dt * 18.0f );
		}
		VectorCopy( velocity, slosh.velocity );
		VectorCopy( middle, slosh.place );
		slosh.time = now;
		// in equal little steps, so that it does not depend on the frame rate
		for( step = (int)( dt / 0.004f ) + 1, dt /= step; step > 0; step-- )
		{
			for( k = 0; k < 2; k++ )
			{
				// what drives the liquid to one side also tilts its surface; up and down makes it lighter and heavier
				const float weight = bound( 300.0f, 800.0f + slosh.pull[2], 2000.0f );
				const float goal = bound( -1.1f, -slosh.pull[k] * 0.55f * r_liquid_strength->value / weight, 1.1f );
				slosh.speed[k] += ( swing * swing * ( goal - slosh.lean[k] ) - 2.0f * damping * swing * slosh.speed[k] ) * dt;
				slosh.lean[k] = bound( -1.3f, slosh.lean[k] + slosh.speed[k] * dt, 1.3f );
			}
			slosh.phase += dt * swing * 2.1f;
		}
		{
			const float moving = Q_min( 1.0f, sqrt( slosh.speed[0] * slosh.speed[0] + slosh.speed[1] * slosh.speed[1] ) * 0.16f );
			slosh.ripple += ( moving - slosh.ripple ) * Q_min( 1.0f, (float)( moving > slosh.ripple ? 0.2f : 0.03f ));
		}
	}
	VectorSet( n, -slosh.lean[0], -slosh.lean[1], 1.0f );
	VectorNormalize( n );
}

static void Liquid_Vertex( const liquidvert_t *v )
{
	pglNormal3f( v->normal[0], v->normal[1], v->normal[2] );
	pglTexCoord2f( v->s, v->t );
	pglVertex3f( v->pos[0], v->pos[1], v->pos[2] );
}

void R_LiquidDraw( const short *tricmds, float s, float t, vec3_t *verts, vec3_t *norms )
{
	const qboolean hand = RI.currententity == gEngfuncs.GetViewModel();
	vec3_t n, middle, low, high, side, up, cut[2];
	float bottom = 1e9f, top = -1e9f, full, height;
	int i, k, count, numcut, numrim = 0;
	liquidvert_t part[4];

	Liquid_Gather( tricmds, s, t, verts, norms );
	if( liquid_num < 12 )
		return;
	ClearBounds( low, high );
	for( i = 0; i < liquid_num; i++ )
		AddPointToBounds( liquid_in[i].pos, low, high );
	for( k = 0; k < 3; k++ )
		middle[k] = ( low[k] + high[k] ) * 0.5f;

	if( hand && RI.drawWorld )
		Liquid_Slosh( middle, n );
	else
		VectorSet( n, 0.0f, 0.0f, 1.0f );

	for( i = 0; i < liquid_num; i++ )
	{
		const float d = DotProduct( liquid_in[i].pos, n );
		bottom = Q_min( bottom, d );
		top = Q_max( top, d );
	}
	full = Liquid_Volume( n, top + 1.0f, middle );
	{
		float a = bottom, b = top;
		for( i = 0; i < 12; i++ )
		{
			height = ( a + b ) * 0.5f;
			if( Liquid_Volume( n, height, middle ) < full * bound( 0.02f, r_liquid_fill->value, 0.98f ))
				a = height;
			else
				b = height;
		}
	}

	pglColor4f( 1.0f, 1.0f, 1.0f, 1.0f );
	pglBegin( GL_TRIANGLES );
	VectorClear( middle );
	for( i = 0; i + 2 < liquid_num; i += 3 )
	{
		count = Liquid_Clip( &liquid_in[i], n, height, part, cut, &numcut );
		for( k = 1; k + 1 < count; k++ )
		{
			Liquid_Vertex( &part[0] );
			Liquid_Vertex( &part[k] );
			Liquid_Vertex( &part[k + 1] );
		}
		if( numcut == 2 && numrim + 2 <= LIQUID_MAX_RIM )
		{
			VectorCopy( cut[0], rim[numrim] );
			VectorCopy( cut[1], rim[numrim + 1] );
			VectorAdd( middle, rim[numrim], middle );
			VectorAdd( middle, rim[numrim + 1], middle );
			numrim += 2;
		}
	}
	if( numrim >= 6 )
	{
		// the lid, both ways round: a bottle can be looked at from anywhere
		VectorScale( middle, 1.0f / numrim, middle );
		VectorSet( side, 1.0f, 0.0f, 0.0f );
		CrossProduct( n, side, up );
		VectorNormalize( up );
		CrossProduct( up, n, side );
		VectorMA( middle, hand ? sinf( slosh.phase * 0.7f ) * 0.10f * slosh.ripple : 0.0f, n, middle );
		for( i = 0; i + 1 < numrim; i += 2 )
		{
			liquidvert_t c = { 0 }, a = { 0 }, b = { 0 };
			vec3_t da, db, cross;
			VectorCopy( middle, c.pos );
			VectorCopy( rim[i], a.pos );
			VectorCopy( rim[i + 1], b.pos );
			VectorSubtract( a.pos, c.pos, da );
			VectorSubtract( b.pos, c.pos, db );
			CrossProduct( da, db, cross );
			// ripples lean the normals, the lid itself stays flat enough
			VectorCopy( n, c.normal );
			for( k = 0; k < 3; k++ )
			{
				a.normal[k] = n[k] + side[k] * 0.35f * slosh.ripple * sinf( slosh.phase + DotProduct( da, side ) * 3.0f ) * ( hand ? 1.0f : 0.0f );
				b.normal[k] = n[k] + side[k] * 0.35f * slosh.ripple * sinf( slosh.phase + DotProduct( db, side ) * 3.0f ) * ( hand ? 1.0f : 0.0f );
			}
			VectorNormalize( a.normal );
			VectorNormalize( b.normal );
			c.s = c.t = 0.5f;
			a.s = 0.5f + DotProduct( da, side ) * 0.2f; a.t = 0.5f + DotProduct( da, up ) * 0.2f;
			b.s = 0.5f + DotProduct( db, side ) * 0.2f; b.t = 0.5f + DotProduct( db, up ) * 0.2f;
			Liquid_Vertex( &c );
			if( DotProduct( cross, n ) > 0.0f )
			{
				Liquid_Vertex( &a );
				Liquid_Vertex( &b );
			}
			else
			{
				Liquid_Vertex( &b );
				Liquid_Vertex( &a );
			}
		}
	}
	pglEnd();
}
#endif
