/*
gl_fire.c - fire: from what the game says burns to flames, light and burnt surfaces

The client DLL calls Fire_Frame with all cells and burning entities in every frame (shared/fire_fx.h).
Cells become flames directly. A burning model gets its flames from its hitboxes, so they stick to the
limbs and trail behind them. Flames next to each other share a light. RayTracedGL1 draws all of it as
one volume (FirePass.cpp there).
*/
#include "gl_local.h"

#if XASH_RAYTRACING
#include "pm_local.h"
#include "studio.h"
#include "gl_fire.h"
#include "gl_distance.h"
#include "../../../shared/fire_fx.h"

#define FIRE_MAX_FLAMES	512	// what the renderer takes
#define FIRE_MAX_MODELS	32
#define FIRE_MODEL_BOXES	12
#define FIRE_MAX_LIGHTS	12
#define FIRE_LIGHT_ID	131072	// after RT_IDBASE_MODELLIGHT and all it can have
#define FIRE_TRACES_PER_FRAME 6	// cells whose surroundings are looked at

typedef struct
{
	RgFireCell	cell;
	float		light;	// 1: like other flames of its size
} flame_t;

typedef struct
{
	int	id;
	vec3_t	origin;
	float	clearance[8];
	float	ceiling;
	qboolean	known;
} surrounding_t;

typedef struct
{
	int	entity;
	double	time;
	vec3_t	center[FIRE_MODEL_BOXES];
	vec3_t	lean[FIRE_MODEL_BOXES];
} trail_t;

typedef struct
{
	qboolean	used, fed;
	vec3_t	origin;
	float	power, target;
	float	seed;
} firelight_t;

static fire_fx_cell_t	fire_cells[FIRE_FX_MAX_CELLS];
static int		fire_numcells;
static fire_fx_entity_t	fire_entities[FIRE_FX_MAX_ENTITIES];
static int		fire_numentities;
static double		fire_time;	// when the game told us last

static flame_t		flames[FIRE_MAX_FLAMES];
static int		numflames;
static surrounding_t	surroundings[FIRE_FX_MAX_CELLS];
static trail_t		trails[FIRE_MAX_MODELS];
static firelight_t	firelights[FIRE_MAX_LIGHTS];
static int		fire_scorchtex, fire_fueltex;
static double		fire_lighttime;

static cvar_t *rt_fire, *rt_fire_bright, *rt_fire_smoke, *rt_fire_steps, *rt_fire_detail, *rt_fire_haze;
static cvar_t *rt_fire_embers, *rt_fire_ember_size, *rt_fire_ember_bright;
static cvar_t *rt_fire_light, *rt_fire_lights, *rt_fire_flicker, *rt_fire_size;
static cvar_t *rt_fire_hot, *rt_fire_mid, *rt_fire_cool;

void R_FireInit( void )
{
#define FIRE_CVAR( name, value, text ) name = gEngfuncs.Cvar_Get( #name, value, FCVAR_ARCHIVE, text )
	FIRE_CVAR( rt_fire, "1", "volumetric fire. 0: none, burning things still give light" );
	FIRE_CVAR( rt_fire_bright, "1.6", "brightness of the flames" );
	FIRE_CVAR( rt_fire_size, "1", "size of all flames" );
	FIRE_CVAR( rt_fire_smoke, "1", "how thick the smoke is, 0: none" );
	FIRE_CVAR( rt_fire_steps, "56", "steps through a fire, 8 to 128: more are smoother and slower" );
	FIRE_CVAR( rt_fire_detail, "1", "fine detail in the flames, 0 to 1" );
	FIRE_CVAR( rt_fire_haze, "1", "how much hot air bends what is behind it" );
	FIRE_CVAR( rt_fire_embers, "1", "how many glowing bits fly up" );
	FIRE_CVAR( rt_fire_ember_size, "0.7", "their size in units" );
	FIRE_CVAR( rt_fire_ember_bright, "6", "their brightness" );
	FIRE_CVAR( rt_fire_light, "1", "how much light fire gives" );
	FIRE_CVAR( rt_fire_lights, "6", "light sources for all fires together, at most 12" );
	FIRE_CVAR( rt_fire_flicker, "1", "how much its light flickers" );
	FIRE_CVAR( rt_fire_hot, "1 0.55 0.14", "color of the hottest flames" );
	FIRE_CVAR( rt_fire_mid, "1 0.27 0.03", "color of flames" );
	FIRE_CVAR( rt_fire_cool, "0.7 0.07 0.008", "color of their edges" );
#undef FIRE_CVAR
}

void R_FireNewMap( void )
{
	fire_numcells = fire_numentities = numflames = 0;
	fire_time = -1.0;
	memset( surroundings, 0, sizeof( surroundings ));
	memset( trails, 0, sizeof( trails ));
	memset( firelights, 0, sizeof( firelights ));
	fire_scorchtex = GL_LoadTexture( "sprites/fx/scorch.png", NULL, 0, 0 );
	fire_fueltex = GL_LoadTexture( "sprites/fx/fuel.png", NULL, 0, 0 );
}

void EXPORT Fire_Frame( const fire_fx_cell_t *cells, int numcells, const fire_fx_entity_t *entities, int numentities );
void EXPORT Fire_Frame( const fire_fx_cell_t *cells, int numcells, const fire_fx_entity_t *entities, int numentities )
{
	fire_numcells = bound( 0, numcells, FIRE_FX_MAX_CELLS );
	fire_numentities = bound( 0, numentities, FIRE_FX_MAX_ENTITIES );
	if( fire_numcells ) memcpy( fire_cells, cells, sizeof( *cells ) * fire_numcells );
	if( fire_numentities ) memcpy( fire_entities, entities, sizeof( *entities ) * fire_numentities );
	fire_time = gpGlobals->time;
}

static flame_t *R_FireAdd( const vec3_t origin, float radius, float height, float burn, float smoke, float seed )
{
	flame_t	*f;
	int	i;

	if( numflames >= FIRE_MAX_FLAMES || burn <= 0.01f || R_PointTooFar( origin, height + radius * 2.0f ))
		return NULL;
	f = &flames[numflames++];
	memset( f, 0, sizeof( *f ));
	VectorCopy( origin, f->cell.position.data );
	f->cell.radius = radius * rt_fire_size->value;
	f->cell.height = height * rt_fire_size->value;
	f->cell.intensity = burn;
	f->cell.smoke = smoke;
	f->cell.seed = seed;
	f->cell.ceiling = 4096.0f;
	for( i = 0; i < 8; i++ )
		f->cell.clearance[i] = 4096.0f;
	f->light = 1.0f;
	return f;
}

void EXPORT Fire_Flame( const float *origin, float radius, float height, float burn, float light );
void EXPORT Fire_Flame( const float *origin, float radius, float height, float burn, float light )
{
	flame_t *f = R_FireAdd( origin, radius, height, burn, 0.0f, 3.7f );
	if( f ) f->light = light;
}

static const fire_fx_entity_t *R_FireEntity( const cl_entity_t *e )
{
	int	i;

	if( !e || e->index <= 0 || fire_time < 0.0 || e == gEngfuncs.GetViewModel( ))
		return NULL;
	for( i = 0; i < fire_numentities; i++ )
		if( fire_entities[i].entity == e->index )
			return &fire_entities[i];
	return NULL;
}

void R_FireScorch( const cl_entity_t *e, float *scorch, float *glow )
{
	const fire_fx_entity_t *f = fire_numentities ? R_FireEntity( e ) : NULL;

	*scorch = f ? f->scorch : 0.0f;
	*glow = f ? f->burn : 0.0f;
}

static trail_t *R_FireTrail( int entity )
{
	trail_t	*oldest = &trails[0];
	int	i;

	for( i = 0; i < FIRE_MAX_MODELS; i++ )
	{
		if( trails[i].entity == entity )
			return &trails[i];
		if( trails[i].time < oldest->time )
			oldest = &trails[i];
	}
	memset( oldest, 0, sizeof( *oldest ));
	oldest->entity = entity;
	oldest->time = -1.0;
	return oldest;
}

void R_FireModel( const cl_entity_t *e, const studiohdr_t *hdr, const matrix3x4 *bones )
{
	const fire_fx_entity_t	*f = fire_numentities ? R_FireEntity( e ) : NULL;
	const mstudiobbox_t		*boxes;
	int			order[MAXSTUDIOBONES], count = 0, i, j;
	float			size[MAXSTUDIOBONES], elapsed;
	trail_t			*trail;

	if( !f || f->burn <= 0.01f || !hdr || hdr->numhitboxes <= 0 )
		return;

	// the biggest ones carry the flames
	boxes = (const mstudiobbox_t *)((const byte *)hdr + hdr->hitboxindex );
	for( i = 0; i < hdr->numhitboxes && count < MAXSTUDIOBONES; i++ )
	{
		vec3_t	d;

		VectorSubtract( boxes[i].bbmax, boxes[i].bbmin, d );
		size[i] = d[0] * d[1] * d[2];
		if( boxes[i].bone < 0 || boxes[i].bone >= hdr->numbones || size[i] < 1.0f )
			continue;
		for( j = count++; j > 0 && size[order[j - 1]] < size[i]; j-- )
			order[j] = order[j - 1];
		order[j] = i;
	}
	count = Q_min( count, FIRE_MODEL_BOXES );
	trail = R_FireTrail( e->index );
	elapsed = (float)( gpGlobals->time - trail->time );

	for( i = 0; i < count; i++ )
	{
		const mstudiobbox_t	*b = &boxes[order[i]];
		const float		seed = e->index * 1.37f + i * 2.11f;
		vec3_t			local, center, d, move;
		float			radius, height, lively;
		flame_t			*flame;

		VectorAverage( b->bbmin, b->bbmax, local );
		Matrix3x4_VectorTransform( bones[b->bone], local, center );
		VectorSubtract( b->bbmax, b->bbmin, d );
		// the longest side is the direction of the limb
		radius = 0.5f * ( d[0] + d[1] + d[2] - Q_max( d[0], Q_max( d[1], d[2] ))) * 0.5f;
		radius = bound( 5.0f, radius * 1.4f, 16.0f );

		// flames lag behind what they burn on
		if( elapsed > 0.0f )
		{
			if( trail->time < 0.0 || elapsed > 0.5f )
				VectorClear( trail->lean[i] );
			else
			{
				const float	k = 1.0f - expf( -elapsed * 9.0f );

				VectorSubtract( trail->center[i], center, move );
				VectorScale( move, 0.13f / elapsed, move );
				move[2] = 0.0f;
				if( VectorLength( move ) > 34.0f )
					VectorScale( move, 34.0f / VectorLength( move ), move );
				for( j = 0; j < 3; j++ )
					trail->lean[i][j] += ( move[j] - trail->lean[i][j] ) * k;
			}
			VectorCopy( center, trail->center[i] );
		}

		// each part flares up and calms down by itself
		lively = 0.62f + 0.38f * sinf( gpGlobals->time * ( 1.7f + 0.13f * i ) + seed * 5.0f );
		height = ( 17.0f + radius * 3.0f ) * ( 0.75f + 0.25f * lively );
		center[2] -= radius * 0.7f;
		flame = R_FireAdd( center, radius, height, f->burn * lively, 0.42f, seed );
		if( flame )
		{
			VectorCopy( trail->lean[i], flame->cell.lean.data );
			flame->light = 0.6f;
		}
	}
	if( elapsed > 0.0f )
		trail->time = gpGlobals->time;
}

// how far the flames of a cell can reach in each direction
static void R_FireLookAround( surrounding_t *s, const fire_fx_cell_t *c )
{
	vec3_t		from, to;
	const float	reach = c->radius * 3.5f + 24.0f;
	pmtrace_t	tr;
	int		i;

	s->id = c->id;
	s->known = true;
	VectorCopy( c->origin, s->origin );
	VectorMA( c->origin, 3.0f, c->normal, from );
	from[2] += 4.0f;
	for( i = 0; i < 8; i++ )
	{
		const float a = i * ( M_PI_F / 4.0f );

		to[0] = from[0] + cosf( a ) * reach;
		to[1] = from[1] + sinf( a ) * reach;
		to[2] = from[2];
		tr = gEngfuncs.CL_TraceLine( from, to, PM_STUDIO_IGNORE );
		// into solid: rather a flame in the wall than none
		s->clearance[i] = tr.startsolid ? reach : tr.fraction >= 1.0f ? 4096.0f : tr.fraction * reach;
	}
	VectorCopy( from, to );
	to[2] += 1024.0f;
	tr = gEngfuncs.CL_TraceLine( from, to, PM_STUDIO_IGNORE );
	s->ceiling = tr.startsolid ? 4096.0f : tr.fraction >= 1.0f ? 4096.0f : tr.fraction * 1024.0f + 4.0f;
}

static void R_FireCells( void )
{
	const float	wind = gEngfuncs.pfnGetCvarFloat( "rt_weather_wind" );
	int		i, j, looked = 0;

	for( i = 0; i < fire_numcells; i++ )
	{
		const fire_fx_cell_t	*c = &fire_cells[i];
		surrounding_t		*s = &surroundings[(uint)c->id % FIRE_FX_MAX_CELLS];
		const float		seed = ( c->id % 97 ) * 0.73f;
		const float		steep = 1.0f - fabsf( c->normal[2] );
		vec3_t			origin;
		flame_t			*f;

		if( c->burn <= 0.01f || R_PointTooFar( c->origin, c->height + c->radius * 2.0f ))
			continue;
		if( !c->moving && ( !s->known || s->id != c->id || !VectorCompareEpsilon( s->origin, c->origin, 0.5f )) &&
			looked < FIRE_TRACES_PER_FRAME )
		{
			R_FireLookAround( s, c );
			looked++;
		}

		VectorMA( c->origin, 1.0f + steep * c->radius * 0.55f, c->normal, origin );
		f = R_FireAdd( origin, c->radius, c->height * ( c->normal[2] < -0.5f ? 0.4f : 1.0f ), c->burn, c->smoke, seed );
		if( !f ) continue;
		if( !c->moving && s->known && s->id == c->id )
		{
			for( j = 0; j < 8; j++ )
				f->cell.clearance[j] = s->clearance[j];
			f->cell.ceiling = s->ceiling;
		}
		if( f->cell.ceiling > 700.0f )
		{
			// outside
			const float gust = 0.6f + 0.4f * sinf( gpGlobals->time * 0.9f + c->origin[0] * 0.004f );
			f->cell.lean.data[0] += c->height * ( 0.10f + 0.55f * wind ) * gust;
			f->cell.lean.data[1] += c->height * ( 0.04f + 0.25f * wind ) * gust;
		}
	}
}

static void R_FireDecal( const fire_fx_cell_t *c, int texture, float size, float wetness )
{
	const gl_texture_t	*tex = texture > 0 ? R_GetTexture( texture ) : NULL;
	vec3_t			n, side, up;
	const float		a = ( c->id % 61 ) * 0.411f;
	float			sa = sinf( a ), ca = cosf( a );
	RgDecalUploadInfo		info = { 0 };
	RgResult			r;
	int			i;

	if( !tex || !tex->name[0] || size < 1.0f )
		return;
	VectorCopy( c->normal, n );
	if( fabsf( n[2] ) > 0.7f ) VectorSet( side, 1.0f, 0.0f, 0.0f );
	else VectorSet( side, 0.0f, 0.0f, 1.0f );
	CrossProduct( n, side, up );
	VectorNormalize( up );
	CrossProduct( up, n, side );
	for( i = 0; i < 3; i++ )
	{
		info.transform.matrix[i][0] = ( side[i] * ca + up[i] * sa ) * size;
		info.transform.matrix[i][1] = ( up[i] * ca - side[i] * sa ) * size;
		info.transform.matrix[i][2] = n[i] * 6.0f;
		info.transform.matrix[i][3] = c->origin[i];
	}
	info.pTextureName = tex->name;
	info.wetness = wetness;
	r = rgUploadDecal( rg_instance, &info );
	RG_CHECK( r );
}

static void R_FireDecals( void )
{
	int	i;

	for( i = 0; i < fire_numcells; i++ )
	{
		const fire_fx_cell_t	*c = &fire_cells[i];
		vec3_t			d;

		if( c->moving ) continue;
		VectorSubtract( c->origin, RI.vieworg, d );
		if( DotProduct( d, d ) > 4000.0f * 4000.0f ) continue;
		if( c->scorch > 0.02f )
			R_FireDecal( c, fire_scorchtex, c->radius * ( 1.4f + 2.6f * sqrtf( c->scorch )), 0.0f );
		if( c->fuel > 0.02f )
			R_FireDecal( c, fire_fueltex, c->radius * ( 1.6f + 1.6f * sqrtf( c->fuel )), 0.7f );
	}
}

// Flames next to each other are one light. The lights go on from frame to frame, so they neither jump nor pop
static void R_FireLights( void )
{
	typedef struct { vec3_t sum; float weight; } group_t;
	static group_t	groups[64];
	const float	elapsed = bound( 0.0f, (float)( gpGlobals->time - fire_lighttime ), 0.1f );
	const int		most = bound( 0, (int)rt_fire_lights->value, FIRE_MAX_LIGHTS );
	int		numgroups = 0, i, j, k;

	fire_lighttime = gpGlobals->time;
	for( i = 0; i < numflames; i++ )
	{
		const RgFireCell	*c = &flames[i].cell;
		const float	w = c->intensity * c->radius * sqrtf( c->radius * c->height ) * flames[i].light;
		vec3_t		p, d;

		VectorCopy( c->position.data, p );
		p[2] += Q_min( c->height * 0.6f, c->ceiling * 0.5f );
		for( j = 0; j < numgroups; j++ )
		{
			VectorScale( groups[j].sum, 1.0f / groups[j].weight, d );
			if( VectorDistance( d, p ) < 90.0f ) break;
		}
		if( j == numgroups )
		{
			if( numgroups == (int)ARRAYSIZE( groups )) continue;
			memset( &groups[numgroups++], 0, sizeof( groups[0] ));
		}
		VectorMA( groups[j].sum, w, p, groups[j].sum );
		groups[j].weight += w;
	}

	for( i = 0; i < FIRE_MAX_LIGHTS; i++ )
		firelights[i].fed = false;
	for( k = 0; k < most && numgroups; k++ )
	{
		firelight_t	*light = NULL;
		float		best = 0.0f, nearest = 110.0f;
		int		g = -1;
		vec3_t		at;

		// what matters most where the player is
		for( i = 0; i < numgroups; i++ )
		{
			float	value;

			if( groups[i].weight <= 0.0f ) continue;
			VectorScale( groups[i].sum, 1.0f / groups[i].weight, at );
			value = groups[i].weight / ( 200.0f * 200.0f + VectorDistance2( at, RI.vieworg ));
			if( value > best ) best = value, g = i;
		}
		if( g < 0 ) break;
		VectorScale( groups[g].sum, 1.0f / groups[g].weight, at );
		for( i = 0; i < FIRE_MAX_LIGHTS; i++ )
		{
			if( firelights[i].used && !firelights[i].fed && VectorDistance( firelights[i].origin, at ) < nearest )
			{
				nearest = VectorDistance( firelights[i].origin, at );
				light = &firelights[i];
			}
		}
		for( i = 0; i < FIRE_MAX_LIGHTS && !light; i++ )
		{
			if( firelights[i].used ) continue;
			light = &firelights[i];
			memset( light, 0, sizeof( *light ));
			VectorCopy( at, light->origin );
			light->seed = i * 2.7f;
		}
		if( light )
		{
			const float	follow = 1.0f - expf( -elapsed * 14.0f );

			light->used = light->fed = true;
			light->target = groups[g].weight;
			for( j = 0; j < 3; j++ )
				light->origin[j] += ( at[j] - light->origin[j] ) * follow;
		}
		groups[g].weight = 0.0f;
	}

	for( i = 0; i < FIRE_MAX_LIGHTS; i++ )
	{
		firelight_t	*l = &firelights[i];
		const float	t = gpGlobals->time + l->seed * 10.0f;
		const float	flicker = bound( 0.0f, rt_fire_flicker->value, 2.0f );
		float		f;
		RgSphericalLightUploadInfo info = { 0 };
		RgResult		r;

		if( !l->used ) continue;
		if( !l->fed ) l->target = 0.0f;
		l->power += ( l->target - l->power ) * ( 1.0f - expf( -elapsed * ( l->fed ? 7.0f : 12.0f )));
		if( l->power < 0.5f && !l->fed )
		{
			l->used = false;
			continue;
		}
		// slow breathing and a quick tremble. A big fire is steadier than a small one
		f = 0.13f * sinf( t * 7.3f ) + 0.10f * sinf( t * 12.7f + 1.3f ) + 0.08f * sinf( t * 21.1f + 0.4f ) + 0.10f * sinf( t * 3.1f );
		f *= flicker / ( 1.0f + l->power / 4000.0f );

		info.uniqueID = FIRE_LIGHT_ID + i;
		info.extra.exists = true;
		info.extra.lightstyle = -1;
		info.extra.ambient = -1;
		info.extra.noScattering = true;	// or it glows in the haze as a ball in the middle of the flames
		info.color = rgUtilPackColorByte4D( 255, 122, 44, 255 );
		// a puddle of 20 flames weighs about 10000
		info.intensity = rt_fire_light->value * 2.6f * powf( l->power, 0.62f ) * ( 1.0f + f );
		info.position.data[0] = l->origin[0] + 2.2f * flicker * sinf( t * 5.1f );
		info.position.data[1] = l->origin[1] + 2.2f * flicker * sinf( t * 6.3f + 2.0f );
		info.position.data[2] = l->origin[2] + 2.5f * flicker * sinf( t * 8.2f + 1.0f );
		info.radius = bound( 1.0f, sqrtf( l->power ) * 0.12f, 9.0f );
		r = rgUploadSphericalLight( rg_instance, &info );
		RG_CHECK( r );
	}
}

static void R_FireColor( const cvar_t *var, RgFloat3D *out )
{
	float	r = 1.0f, g = 0.4f, b = 0.1f;

	sscanf( var->string, "%f %f %f", &r, &g, &b );
	out->data[0] = r, out->data[1] = g, out->data[2] = b;
}

void R_FireSubmit( void )
{
	static RgFireCell	cells[FIRE_MAX_FLAMES];
	RgFireInfo	info = { 0 };
	float		total = 0.0f;
	RgResult		r;
	int		i;

	// nothing heard from the game for a while: it has ended
	if( !WORLDMODEL || gpGlobals->time < fire_time - 0.1 || gpGlobals->time > fire_time + 1.0 )
		fire_numcells = fire_numentities = 0;

	R_FireCells();
	R_FireDecals();
	R_FireLights();

	for( i = 0; i < numflames; i++ )
	{
		cells[i] = flames[i].cell;
		total += flames[i].cell.intensity * bound( 0.0f, flames[i].cell.radius / 18.0f, 1.5f );
	}
	if( rt_fire->value && numflames )
	{
		info.pCells = cells;
		info.cellCount = numflames;
		info.time = fmod( gpGlobals->time, 4096.0 );
		info.brightness = rt_fire_bright->value;
		info.smoke = rt_fire_smoke->value;
		info.detail = bound( 0.0f, rt_fire_detail->value, 1.0f );
		info.haze = rt_fire_haze->value;
		info.steps = (uint32_t)bound( 8.0f, rt_fire_steps->value, 128.0f );
		info.emberCount = (uint32_t)bound( 0.0f, total * 14.0f * rt_fire_embers->value, 4096.0f );
		info.emberSize = rt_fire_ember_size->value;
		info.emberBrightness = rt_fire_ember_bright->value;
		info.wind.data[0] = 12.0f + 70.0f * gEngfuncs.pfnGetCvarFloat( "rt_weather_wind" );
		info.wind.data[1] = info.wind.data[0] * 0.4f;
		R_FireColor( rt_fire_hot, &info.colorHot );
		R_FireColor( rt_fire_mid, &info.colorMid );
		R_FireColor( rt_fire_cool, &info.colorCool );
		info.colorSmoke.data[0] = 0.30f, info.colorSmoke.data[1] = 0.27f, info.colorSmoke.data[2] = 0.25f;
		info.smokeAmbient = 0.035f;
	}
	r = rgProvideFire( rg_instance, &info );
	RG_CHECK( r );
	numflames = 0;
}
#endif // XASH_RAYTRACING
