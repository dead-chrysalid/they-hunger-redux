/*
gl_weather.c - the storm of a sky preset (rt/data/skies.json): where rain falls, and the
weather the renderer reports back for the game (thunder, rain sounds)

The renderer draws the rain and the lightning. It needs to know where the rain stops: for each
32-unit column of the map, the height of the first solid (or water) surface under the open sky.
That comes from the world BSP once per map. A cell's height is even; odd marks water (rain
ripples there). Afterwards the weather it reports is published in rt_weather_* cvars for the
client, with how the rain is heard here: sound rays from the view through the map's BSP, straight
or off one wall, to air under the open sky (rain through a door fades down a corridor and is gone
deep inside), and how close a rained-on roof is overhead.
*/
#include "gl_local.h"

#if XASH_RAYTRACING
#include "gl_weather.h"

#define RC_CELL     32.0f // in worlds that fit into RC_MAX_SIDE of them
#define RC_MAX_SIDE 768

static int16_t *rc_grid;
static int      rc_w, rc_h;
static float    rc_ox, rc_oy;
static float    rc_cell = RC_CELL;
static void    *rc_model; // the world the grid was built for
static qboolean rc_strike;

static cvar_t *rt_weather_rain;
static cvar_t *rt_shelter;
static cvar_t *rt_weather_wind;
static cvar_t *rt_weather_flash;
static cvar_t *rt_weather_strikes;
static cvar_t *rt_weather_strike_dist;
static cvar_t *rt_weather_strike_age;
static cvar_t *rt_weather_outdoor;
static cvar_t *rt_weather_exposed;
static cvar_t *rt_weather_muffle;
static cvar_t *rt_weather_roof;
static cvar_t *rt_weather_preview;
static cvar_t *rt_weather_zone;
static cvar_t *rt_weather_rain_kind;

// The player sits in something that moves. Its roof is put into the grid for this frame, so that no rain falls
// inside, and splashes on it
#define RC_MAX_ROOF 64
static struct
{
	int16_t *at, was;
} rc_roof[RC_MAX_ROOF];
static int      rc_roofs;
static qboolean rc_inside; // ... and sky would be above it

static void     RC_Shelter( const vec3_t eye );

// a vertical walk down the BSP: leaves from the top down
typedef struct
{
	qboolean seenSky;
	qboolean open;   // under the sky, in the air
	float    result; // where the rain lands
	qboolean water;  // ... on water
	qboolean done;
} rc_walk_t;

static void RC_Leaf( rc_walk_t *w, int contents, float ztop )
{
	if( w->done )
		return;
	switch( contents )
	{
	case CONTENTS_SKY:
		w->seenSky = true;
		break;
	case CONTENTS_EMPTY:
		if( w->seenSky )
			w->open = true;
		break;
	case CONTENTS_WATER:
	case CONTENTS_SLIME:
	case CONTENTS_LAVA:
		// rain lands on the water's surface
		if( w->seenSky && w->open )
		{
			w->result = ztop;
			w->water  = true;
			w->done   = true;
		}
		break;
	default: // solid
		if( w->seenSky && w->open )
		{
			w->result = ztop;
			w->done   = true;
		}
		else if( w->seenSky )
		{
			// sky straight onto solid: this column has no open air under the sky
			w->seenSky = false;
		}
		break;
	}
}

static void RC_Walk( rc_walk_t *w, mnode_t *node, float x, float y, float z0, float z1 )
{
	while( !w->done )
	{
		if( node->contents < 0 )
		{
			RC_Leaf( w, node->contents, z0 );
			return;
		}
		{
			const mplane_t *p  = node->plane;
			const float     d0 = p->normal[0] * x + p->normal[1] * y + p->normal[2] * z0 - p->dist;
			const float     d1 = p->normal[0] * x + p->normal[1] * y + p->normal[2] * z1 - p->dist;
			const int       s0 = d0 < 0.0f;
			if( ( d0 >= 0.0f ) == ( d1 >= 0.0f ))
			{
				node = node->children[s0];
				continue;
			}
			{
				// split: the upper part first
				const float zm = z0 + ( z1 - z0 ) * ( d0 / ( d0 - d1 ));
				RC_Walk( w, node->children[s0], x, y, z0, zm );
				if( w->done )
					return;
				node = node->children[!s0];
				z0   = zm;
			}
		}
	}
}

// The same for a map from a .glb. Rain falls through sky and cards, and lands on what shows its face to it. The back
// of a ceiling means a room without a roof on top: dry
static void RC_WalkMesh( rc_walk_t *w, model_t *world, float x, float y )
{
	vec3_t from = { x, y, world->maxs[2] + 16.0f }, to = { x, y, world->mins[2] - 16.0f };
	int    i;

	for( i = 0; i < 32 && from[2] > to[2]; i++ )
	{
		float       fraction;
		msurface_t *surf = gEngfuncs.Mod_LineSurface( world, from, to, &fraction );
		if( !surf )
			return;
		from[2] += fraction * ( to[2] - from[2] ) - 0.5f;
		if( FBitSet( surf->flags, SURF_DRAWSKY|SURF_TRANSPARENT ))
			continue;
		if( ( FBitSet( surf->flags, SURF_PLANEBACK ) ? -surf->plane->normal[2] : surf->plane->normal[2] ) > 0.0f )
		{
			w->result = from[2] + 0.5f;
			w->done   = true;
		}
		return;
	}
}

static void RC_Build( void )
{
	model_t *world = WORLDMODEL;
	int      x, y;
	float    sizeX, sizeY, cell;

	if( rc_grid )
	{
		Mem_Free( rc_grid );
		rc_grid = NULL;
	}
	rc_w = rc_h = 0;
	rc_model    = world;
	if( !world || !world->nodes )
		return;

	sizeX = world->maxs[0] - world->mins[0];
	sizeY = world->maxs[1] - world->mins[1];
	cell  = rc_cell = Q_max( RC_CELL, ceilf( Q_max( sizeX, sizeY ) / ( RC_MAX_SIDE - 1 )));
	rc_w  = bound( 1, (int)ceilf( sizeX / cell ) + 1, RC_MAX_SIDE );
	rc_h  = bound( 1, (int)ceilf( sizeY / cell ) + 1, RC_MAX_SIDE );
	rc_ox = world->mins[0];
	rc_oy = world->mins[1];
	rc_grid = Mem_Malloc( r_temppool, rc_w * rc_h * sizeof( int16_t ));

	for( y = 0; y < rc_h; y++ )
	{
		for( x = 0; x < rc_w; x++ )
		{
			// the highest landing point of a few samples in the cell: a cell partly under a roof
			// stays dry rather than letting rain through the roof's edge
			float    lowest = 32767.0f;
			qboolean water  = false;
			int      s, v;
			for( s = 0; s < 4; s++ )
			{
				const float px = rc_ox + ( x + 0.25f + 0.5f * ( s & 1 )) * cell;
				const float py = rc_oy + ( y + 0.25f + 0.5f * ( s >> 1 )) * cell;
				rc_walk_t   w  = { 0 };
				w.result = 32767.0f;
				if( FBitSet( world->flags, MODEL_MESH ))
					RC_WalkMesh( &w, world, px, py );
				else
				RC_Walk( &w, world->nodes, px, py, world->maxs[2] + 16.0f, world->mins[2] - 16.0f );
				if( !w.done && w.seenSky && w.open )
					w.result = world->mins[2];
				if( s == 0 || w.result > lowest )
				{
					lowest = w.result;
					water  = w.water && w.done;
				}
			}
			if( lowest >= 32767.0f )
				v = 32767;
			else
			{
				// even: ground, odd: water (the height rounds up to even)
				v = (int)bound( -32768.0f, ceilf( lowest ), 32764.0f );
				v = ( v + ( v & 1 )) | ( water ? 1 : 0 );
			}
			rc_grid[y * rc_w + x] = (int16_t)v;
		}
	}
	{
		int open = 0, i;
		for( i = 0; i < rc_w * rc_h; i++ )
			if( rc_grid[i] < 32767 )
				open++;
		gEngfuncs.Con_Reportf( "weather: rain grid %dx%d, %d%% under the sky\n", rc_w, rc_h, open * 100 / Q_max( 1, rc_w * rc_h ));
	}
}

static void R_WeatherStrike_f( void )
{
	rc_strike = true;
}

void R_WeatherInit( void )
{
	gEngfuncs.Cmd_AddCommand( "rt_weather_strike", R_WeatherStrike_f, "a lightning strike now (sky presets with weather)" );
	rt_shelter             = gEngfuncs.Cvar_Get( "rt_shelter", "", 0, "set by the client: entity the player sits in, x and y from, to, height of its roof" );
	rt_weather_rain        = gEngfuncs.Cvar_Get( "rt_weather_rain", "0", 0, "rain of the sky preset (0..1)" );
	rt_weather_wind        = gEngfuncs.Cvar_Get( "rt_weather_wind", "0", 0, "storm wind of the sky preset (0..1)" );
	rt_weather_flash       = gEngfuncs.Cvar_Get( "rt_weather_flash", "0", 0, "current lightning flash (0..1)" );
	rt_weather_strikes     = gEngfuncs.Cvar_Get( "rt_weather_strikes", "0", 0, "lightning strikes so far" );
	rt_weather_strike_dist = gEngfuncs.Cvar_Get( "rt_weather_strike_dist", "1", 0, "last strike: 0 overhead .. 1 far" );
	rt_weather_strike_age  = gEngfuncs.Cvar_Get( "rt_weather_strike_age", "100", 0, "seconds since the last strike" );
	rt_weather_outdoor     = gEngfuncs.Cvar_Get( "rt_weather_outdoor", "0", 0, "how open to the sky the view is (0..1)" );
	rt_weather_exposed     = gEngfuncs.Cvar_Get( "rt_weather_exposed", "0", 0, "the view is under the open sky" );
	rt_weather_muffle      = gEngfuncs.Cvar_Get( "rt_weather_muffle", "0", 0, "how much of the rain is heard only off walls (0..1)" );
	rt_weather_roof        = gEngfuncs.Cvar_Get( "rt_weather_roof", "0", 0, "a rained-on roof close overhead (0..1)" );
	rt_weather_rain_kind   = gEngfuncs.Cvar_Get( "rt_weather_rain_kind", "0", 0, "the kind of rain: 0 downpour, 1 soft rain, 2 drizzle" );
	rt_weather_zone        = gEngfuncs.Cvar_Get( "rt_weather_zone", "", 0, "set by trigger_weather: seconds|weather|sky name" );
	rt_weather_preview     = gEngfuncs.Cvar_Get( "rt_weather_preview", "", 0, "show this weather (rt/data/weather.json name) instead of the map's" );
}

void R_WeatherNewMap( void )
{
	rc_model = NULL; // rebuilt on the next frame
	rc_roofs = 0;
}

void R_WeatherFillSky( RgDrawFrameSkyParams *sky )
{
	sky->forceLightningStrike = rc_strike;
	sky->pWeatherPreview      = rt_weather_preview->string;
	{
		// "seconds|weather|sky name", from trigger_weather
		static char zone[128];
		char *name, *sk;

		Q_strncpy( zone, rt_weather_zone->string, sizeof( zone ));
		if(( name = Q_strchr( zone, '|' )) != NULL )
		{
			*name++ = '\0';
			if(( sk = Q_strchr( name, '|' )) != NULL )
				*sk++ = '\0';
			sky->pWeatherZone    = name;
			sky->pWeatherZoneSky = sk;
			sky->weatherZoneFade = Q_atof( zone );
		}
	}
	rc_strike = false;
	if( WORLDMODEL != rc_model )
		RC_Build();
	if( !rc_grid )
		return;
	RC_Shelter( RI.vieworg );
	sky->pRainCeiling       = rc_grid;
	sky->rainCeilingWidth   = rc_w;
	sky->rainCeilingHeight  = rc_h;
	sky->rainCeilingOriginX = rc_ox;
	sky->rainCeilingOriginY = rc_oy;
	sky->rainCeilingCell    = rc_cell;
}

// where the rain lands at (x, y), 32767: never
static float RC_At( float x, float y )
{
	const int cx = (int)floorf(( x - rc_ox ) / rc_cell );
	const int cy = (int)floorf(( y - rc_oy ) / rc_cell );
	int       v;
	if( !rc_grid || cx < 0 || cy < 0 || cx >= rc_w || cy >= rc_h )
		return 32767.0f;
	v = rc_grid[cy * rc_w + cx];
	return v >= 32767 ? 32767.0f : (float)( v & ~1 );
}

static qboolean RC_Open( const vec3_t p )
{
	return RC_At( p[0], p[1] ) <= p[2] + 4.0f;
}

static void RC_Shelter( const vec3_t eye )
{
	int          entity, x, y, x0, x1, y0, y1;
	float        box[4], height, reach, s, c;
	cl_entity_t *e;

	while( rc_roofs > 0 )
	{
		rc_roofs--;
		*rc_roof[rc_roofs].at = rc_roof[rc_roofs].was;
	}
	rc_inside = false;
	if( !rc_grid || !rt_shelter->string[0] ||
		sscanf( rt_shelter->string, "%d %f %f %f %f %f", &entity, &box[0], &box[1], &box[2], &box[3], &height ) != 6 )
		return;
	e = gEngfuncs.GetEntityByIndex( entity );
	if( !e )
		return;

	rc_inside = RC_Open( eye );
	SinCos( DEG2RAD( e->curstate.angles[1] ), &s, &c );
	reach = sqrtf( Q_max( box[0] * box[0], box[2] * box[2] ) + Q_max( box[1] * box[1], box[3] * box[3] )) + rc_cell;
	x0 = (int)floorf(( e->curstate.origin[0] - reach - rc_ox ) / rc_cell );
	x1 = (int)floorf(( e->curstate.origin[0] + reach - rc_ox ) / rc_cell );
	y0 = (int)floorf(( e->curstate.origin[1] - reach - rc_oy ) / rc_cell );
	y1 = (int)floorf(( e->curstate.origin[1] + reach - rc_oy ) / rc_cell );
	for( y = Q_max( y0, 0 ); y <= Q_min( y1, rc_h - 1 ); y++ )
	{
		for( x = Q_max( x0, 0 ); x <= Q_min( x1, rc_w - 1 ); x++ )
		{
			const float dx = rc_ox + ( x + 0.5f ) * rc_cell - e->curstate.origin[0];
			const float dy = rc_oy + ( y + 0.5f ) * rc_cell - e->curstate.origin[1];
			const float f = dx * c + dy * s, l = dy * c - dx * s, half = rc_cell * 0.5f;
			int16_t    *at = &rc_grid[y * rc_w + x];
			const int   roof = (int)( e->curstate.origin[2] + height ) & ~1;

			if( f < box[0] - half || f > box[2] + half || l < box[1] - half || l > box[3] + half ) continue;
			if( *at >= roof || rc_roofs == RC_MAX_ROOF ) continue;
			rc_roof[rc_roofs].at = at;
			rc_roof[rc_roofs++].was = *at;
			*at = (int16_t)roof;
		}
	}
}

// the first solid or sky leaf on p1 -> p2 (fractions f1 .. f2 of the whole ray)
static qboolean RC_Trace_r( mnode_t *node, float f1, float f2, const vec3_t p1, const vec3_t p2, float *hitFrac, int *hitContents )
{
	float  d1, d2, frac, fm;
	vec3_t mid;
	int    side;

	if( node->contents < 0 )
	{
		if( node->contents == CONTENTS_SOLID || node->contents == CONTENTS_SKY )
		{
			*hitFrac     = f1;
			*hitContents = node->contents;
			return true;
		}
		return false;
	}
	d1 = DotProduct( node->plane->normal, p1 ) - node->plane->dist;
	d2 = DotProduct( node->plane->normal, p2 ) - node->plane->dist;
	if( d1 >= 0.0f && d2 >= 0.0f )
		return RC_Trace_r( node->children[0], f1, f2, p1, p2, hitFrac, hitContents );
	if( d1 < 0.0f && d2 < 0.0f )
		return RC_Trace_r( node->children[1], f1, f2, p1, p2, hitFrac, hitContents );
	side = d1 < 0.0f;
	frac = d1 / ( d1 - d2 );
	VectorLerp( p1, frac, p2, mid );
	fm = f1 + ( f2 - f1 ) * frac;
	if( RC_Trace_r( node->children[side], f1, fm, p1, mid, hitFrac, hitContents ))
		return true;
	return RC_Trace_r( node->children[!side], fm, f2, mid, p2, hitFrac, hitContents );
}

// how far a ray goes before a wall (len if nothing), and what stopped it
static float RC_Trace( const vec3_t from, const vec3_t dir, float len, int *contents )
{
	vec3_t to;
	float  frac = 1.0f;
	*contents = CONTENTS_EMPTY;
	if( !WORLDMODEL || !WORLDMODEL->nodes )
		return len;
	VectorMA( from, len, dir, to );
	if( FBitSet( WORLDMODEL->flags, MODEL_MESH ))
	{
		msurface_t *surf = gEngfuncs.Mod_LineSurface( WORLDMODEL, from, to, &frac );
		if( surf )
			*contents = FBitSet( surf->flags, SURF_DRAWSKY ) ? CONTENTS_SKY : CONTENTS_SOLID;
		return frac * len;
	}
	RC_Trace_r( WORLDMODEL->nodes, 0.0f, 1.0f, from, to, &frac, contents );
	return frac * len;
}

// the first point under the open sky on the free part of a ray; -1: none
static float RC_OpenOnRay( const vec3_t from, const vec3_t dir, float freeLen, int stopContents )
{
	float  t;
	vec3_t p;
	for( t = 0.0f; t <= freeLen; t += 24.0f )
	{
		VectorMA( from, t, dir, p );
		if( RC_Open( p ))
			return t;
	}
	// straight into the sky
	return stopContents == CONTENTS_SKY ? freeLen : -1.0f;
}

static float RC_Rand( uint32_t *s )
{
	*s = *s * 1664525u + 1013904223u;
	return (float)( *s >> 8 ) * ( 1.0f / 16777216.0f );
}

#define AR_RAYS    40
#define AR_BOUNCES 2
#define AR_FALLOFF 520.0f // units: rain heard down a path this long is at a third

// rain heard at the listener: open air reached straight (direct) or off a wall
static void RC_Listen( const vec3_t L, float *outAudible, float *outDirect, float *outRoof )
{
	static uint32_t seed = 0x9e3779b9u;
	float           energy = 0.0f, direct = 0.0f;
	int             i, j, c;
	const float     spin = RC_Rand( &seed ) * 6.2831853f;

	*outRoof = 0.0f;
	if( RC_Open( L ))
	{
		*outAudible = *outDirect = 1.0f;
		return;
	}
	for( i = 0; i < AR_RAYS; i++ )
	{
		// a spiral over the sphere, turned a little each frame
		const float z   = 1.0f - 2.0f * ( i + 0.5f ) / AR_RAYS;
		const float r   = sqrtf( Q_max( 0.0f, 1.0f - z * z ));
		const float a   = i * 2.39996323f + spin;
		vec3_t      dir = { r * cosf( a ), r * sinf( a ), z };
		const float len = RC_Trace( L, dir, 1600.0f, &c );
		float       d   = RC_OpenOnRay( L, dir, len, c );
		if( d >= 0.0f )
		{
			const float g = expf( -d / AR_FALLOFF );
			energy += g;
			direct += g;
			continue;
		}
		if( c != CONTENTS_SOLID )
			continue;
		{
			// off the wall it hit, back into the room or along a corridor
			vec3_t hp;
			VectorMA( L, Q_max( 0.0f, len - 4.0f ), dir, hp );
			for( j = 0; j < AR_BOUNCES; j++ )
			{
				vec3_t d2;
				int    c2;
				float  l2, o2;
				do
				{
					d2[0] = RC_Rand( &seed ) * 2.0f - 1.0f;
					d2[1] = RC_Rand( &seed ) * 2.0f - 1.0f;
					d2[2] = RC_Rand( &seed ) * 2.0f - 1.0f;
				} while( DotProduct( d2, d2 ) > 1.0f || DotProduct( d2, d2 ) < 0.01f );
				VectorNormalize( d2 );
				if( DotProduct( d2, dir ) > 0.0f )
					VectorScale( d2, -1.0f, d2 );
				l2 = RC_Trace( hp, d2, 1200.0f, &c2 );
				o2 = RC_OpenOnRay( hp, d2, l2, c2 );
				if( o2 >= 0.0f )
					energy += 0.5f / AR_BOUNCES * expf( -( len + o2 ) / AR_FALLOFF );
			}
		}
	}
	*outAudible = energy / AR_RAYS;
	*outDirect  = direct / AR_RAYS;

	// rain drumming on a roof just overhead
	{
		const vec3_t up   = { 0.0f, 0.0f, 1.0f };
		const float  u    = RC_Trace( L, up, 900.0f, &c );
		const float  land = RC_At( L[0], L[1] );
		if( c == CONTENTS_SOLID && land < 32767.0f && land - ( L[2] + u ) < 72.0f )
			*outRoof = expf( -u / 260.0f );
	}
}

void R_WeatherAfterFrame( RgInstance instance, const float *vieworg )
{
	static float   audible, direct, roof, lastTime;
	RgWeatherState state = { 0 };
	float          a, d, r, k, dt;

	if( rgUtilGetWeather( instance, &state ) != RG_RESULT_SUCCESS )
		return;

	// heard rain changes smoothly (a few tenths of a second), not with each ray set
	dt       = bound( 0.0f, (float)gpGlobals->realtime - lastTime, 0.5f );
	lastTime = (float)gpGlobals->realtime;
	if( state.rain > 0.0f || state.flash > 0.0f || state.strikeCount > 0 )
	{
		RC_Listen( vieworg, &a, &d, &r );
		if( rc_inside )
		{
			// drumming on the roof, and the rest through closed windows
			r = 1.0f;
			d = a * 0.25f;
		}
		k = 1.0f - expf( -dt / 0.35f );
		audible += ( a - audible ) * k;
		direct += ( d - direct ) * k;
		roof += ( r - roof ) * k;
	}

	gEngfuncs.Cvar_SetValue( rt_weather_rain->name, state.rain );
	gEngfuncs.Cvar_SetValue( rt_weather_rain_kind->name, (float)state.rainKind );
	gEngfuncs.Cvar_SetValue( rt_weather_wind->name, state.stormWind );
	gEngfuncs.Cvar_SetValue( rt_weather_flash->name, state.flash );
	gEngfuncs.Cvar_SetValue( rt_weather_strikes->name, (float)state.strikeCount );
	gEngfuncs.Cvar_SetValue( rt_weather_strike_dist->name, state.strikeDistance );
	gEngfuncs.Cvar_SetValue( rt_weather_strike_age->name, Q_min( state.strikeAge, 100.0f ));
	gEngfuncs.Cvar_SetValue( rt_weather_outdoor->name, bound( 0.0f, audible, 1.0f ));
	gEngfuncs.Cvar_SetValue( rt_weather_muffle->name, audible > 0.001f ? bound( 0.0f, 1.0f - direct / audible, 1.0f ) : 1.0f );
	gEngfuncs.Cvar_SetValue( rt_weather_roof->name, bound( 0.0f, roof, 1.0f ));
	gEngfuncs.Cvar_SetValue( rt_weather_exposed->name, RC_Open( vieworg ) && !rc_inside ? 1.0f : 0.0f );
}

#endif // XASH_RAYTRACING
