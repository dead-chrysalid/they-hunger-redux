/*
s_room.c - what the map does to sounds

Lines from the ears in all directions say how large the place is, what its walls are made of, how much sky there is, and where
single echoes come from. A few of them are drawn in every frame, so that the answer changes slowly while one walks through
a door. For each sound: is there something in between, how thick is it, and is there a way around one corner? The ends
of the lines are places one can see from here, so when one of them sees the sound, it comes from there.
Works the same with maps of triangles and with .bsp, and doors and crates count as walls.
*/
#include "common.h"
#include "sound.h"
#include "client.h"
#include "pm_local.h"
#include "s_room.h"

#define ROOM_RAYS		128
#define ROOM_FAR		5000.0f	// units: an echo from there comes after three quarters of a second
#define METER		39.37f
#define ROOM_AGAIN		0.1f	// seconds until the next look at the same sound
#define ROOM_LINES		160	// in a frame, more or less: half a microsecond each
#define ROOM_CORNERS	20	// places that are tried for a way around a corner

typedef struct
{
	vec3_t	direction;
	vec3_t	end;
	float	distance;		// in units
	float	facing;		// 1: looks straight at the wall
	float	mid, high;	// how much of the sound it swallows
	qboolean	sky;
	qboolean	valid;
} room_ray_t;

static struct
{
	qboolean		ready;		// there is a map and we are in it
	room_ray_t	rays[ROOM_RAYS];
	int		next;
	int		since;		// rays since the last sum
	float		owed;
	vec3_t		origin;		// of the last ray
	const void	*world;
	space_room_t	now, want;
	float		radius, open, mid;	// for the console
	int		lines;		// drawn in this frame
	qboolean		underwater;
	int		water;		// contents at the ears
} room;

room_type_t	room_types[ROOM_TYPES];
extern convar_t	*room_type;
extern convar_t	*roomwater_type;

// ------------------------------------------------------------------------------ lines

static struct
{
	vec3_t	mins, maxs;
	int	ignore;
} seg;

// is it something for a line that a sound follows? Not bodies, and nothing that is far from the line
static int Room_Ignore( physent_t *pe )
{
	float	radius;
	int	i;

	if( pe == clgame.pmove->physents ) return false;	// the map
	if( !pe->model || pe->info == seg.ignore ) return true;
	if( pe->solid == SOLID_NOT ) return true;
	if( VectorIsNull( pe->angles ))
	{
		for( i = 0; i < 3; i++ )
			if( pe->origin[i] + pe->model->mins[i] > seg.maxs[i] || pe->origin[i] + pe->model->maxs[i] < seg.mins[i] ) return true;
		return false;
	}
	radius = RadiusFromBounds( pe->model->mins, pe->model->maxs );
	for( i = 0; i < 3; i++ )
		if( pe->origin[i] - radius > seg.maxs[i] || pe->origin[i] + radius < seg.mins[i] ) return true;
	return false;
}

static pmtrace_t Room_LineOnce( const vec3_t start, const vec3_t end )
{
	const int	usehull = clgame.pmove->usehull;
	vec3_t	a, b;
	pmtrace_t	tr;

	VectorCopy( start, a );
	VectorCopy( end, b );
	ClearBounds( seg.mins, seg.maxs );
	AddPointToBounds( a, seg.mins, seg.maxs );
	AddPointToBounds( b, seg.mins, seg.maxs );
	clgame.pmove->usehull = 2;	// a point
	tr = PM_PlayerTraceExt( clgame.pmove, a, b, PM_STUDIO_IGNORE, clgame.pmove->numphysent, clgame.pmove->physents, -1, Room_Ignore );
	clgame.pmove->usehull = usehull;
	room.lines++;
	return tr;
}

static msurface_t *Room_Surface( const pmtrace_t *tr, const vec3_t start, const vec3_t end )
{
	vec3_t	a, b, along;

	if( tr->ent < 0 || tr->ent >= clgame.pmove->numphysent ) return NULL;
	// only the last bit: in a .bsp the way there is longer
	VectorSubtract( end, start, along );
	VectorNormalize( along );
	VectorMA( tr->endpos, -4.0f, along, a );
	VectorMA( tr->endpos, 4.0f, along, b );
	return PM_TraceSurface( &clgame.pmove->physents[tr->ent], a, b );
}

// How far a sound gets, in units. Fences and grates don't stop it
static float Room_Line( const vec3_t start, const vec3_t end, pmtrace_t *out, msurface_t **surface )
{
	const float	length = VectorDistance( start, end );
	vec3_t		from, along;
	float		gone = 0.0f;
	pmtrace_t		tr;
	msurface_t	*surf = NULL;
	int		i;

	if( length < 1.0f ) return length;
	VectorSubtract( end, start, along );
	VectorScale( along, 1.0f / length, along );
	VectorCopy( start, from );
	for( i = 0; i < 4; i++ )
	{
		tr = Room_LineOnce( from, end );
		if( tr.fraction >= 1.0f )
		{
			gone = length;
			surf = NULL;
			break;
		}
		gone = Q_min( length, gone + tr.fraction * ( length - gone ));
		if( length - gone < 4.0f ) break;
		surf = Room_Surface( &tr, from, end );
		if( !surf || !surf->texinfo || !surf->texinfo->texture || surf->texinfo->texture->name[0] != '{' ) break;
		gone += 2.0f;
		VectorMA( start, gone, along, from );
	}
	if( out ) *out = tr;
	if( surface ) *surface = surf;
	return gone;
}

// ------------------------------------------------------------------------------ the place

static void Room_Material( const msurface_t *surf, room_ray_t *ray )
{
	const char	*name = surf && surf->texinfo && surf->texinfo->texture ? surf->texinfo->texture->name : NULL;
	char		type = 'C', clean[16];

	if( name && clgame.dllFuncs.pfnPlayerMoveTexture )
	{
		if( *name == '-' || *name == '+' ) name += 2;
		if( *name == '{' || *name == '!' || *name == '~' || *name == ' ' ) name++;
		Q_strncpy( clean, name, 13 );
		type = clgame.dllFuncs.pfnPlayerMoveTexture( clean );
	}
	switch( type )
	{
	case 'M': ray->mid = 0.10f; ray->high = 0.12f; break;	// metal
	case 'V': ray->mid = 0.08f; ray->high = 0.10f; break;	// duct
	case 'G': ray->mid = 0.25f; ray->high = 0.30f; break;	// grate
	case 'T': ray->mid = 0.08f; ray->high = 0.11f; break;	// tiles
	case 'S': ray->mid = 0.07f; ray->high = 0.10f; break;	// water
	case 'Y': ray->mid = 0.10f; ray->high = 0.10f; break;	// glass
	case 'W': ray->mid = 0.22f; ray->high = 0.30f; break;	// wood
	case 'P': ray->mid = 0.25f; ray->high = 0.35f; break;	// machines
	case 'D': ray->mid = 0.55f; ray->high = 0.80f; break;	// earth, grass
	case 'F': ray->mid = 0.60f; ray->high = 0.80f; break;	// flesh
	default:  ray->mid = 0.13f; ray->high = 0.22f; break;	// stone
	}
}

static void Room_Ray( int number )
{
	room_ray_t	*ray = &room.rays[number];
	const vec3_t	origin = { s_listener.origin[0], s_listener.origin[1], s_listener.origin[2] };
	msurface_t	*surf;
	pmtrace_t		tr;
	vec3_t		end;

	VectorMA( origin, ROOM_FAR, ray->direction, end );
	memset( &tr, 0, sizeof( tr ));
	seg.ignore = -1;
	ray->distance = Room_Line( origin, end, &tr, &surf );
	ray->sky = ray->distance >= ROOM_FAR || ( surf && FBitSet( surf->flags, SURF_DRAWSKY ))
		|| ( surf && surf->texinfo && surf->texinfo->texture && !Q_strnicmp( surf->texinfo->texture->name, "sky", 3 ));
	ray->facing = fabsf( DotProduct( tr.plane.normal, ray->direction ));
	// a bit in front of the wall, so that lines can start there
	VectorMA( origin, Q_max( 0.0f, ray->distance * 0.96f - 4.0f ), ray->direction, ray->end );
	if( ray->sky ) ray->mid = ray->high = 1.0f;
	else Room_Material( surf, ray );
	ray->valid = true;
	VectorCopy( origin, room.origin );
	room.since++;
}

static void Room_Sum( void )
{
	space_room_t	*want = &room.want;
	const int		type = bound( 0, room_type ? (int)room_type->value : 0, ROOM_TYPES - 1 );
	float		mean = 0.0f, mid = 0.0f, high = 0.0f, open = 0.0f, radius, area, wetness, value[ROOM_RAYS];
	int		i, k, count = 0;

	for( i = 0; i < ROOM_RAYS; i++ )
	{
		const room_ray_t	*ray = &room.rays[i];

		if( !ray->valid ) continue;
		count++;
		mean += Q_min( ray->distance, 2500.0f );
		mid += ray->mid;
		high += ray->high;
		open += ray->sky;
	}
	room.since = 0;
	if( !count ) return;
	mean /= count;
	// one open door doesn't make a hall
	for( i = 0, radius = 0.0f; i < ROOM_RAYS; i++ )
		if( room.rays[i].valid ) radius += Q_min( room.rays[i].distance, mean * 2.5f );
	radius = Q_max( radius / count / METER, 0.4f );
	mid /= count;
	high /= count;
	open /= count;
	area = 6.0f * M_PI_F * radius * radius;

	want->decay = bound( 0.15f, 0.0358f * radius / mid * 0.8f * ( 1.0f - 0.6f * open ), 5.0f );
	wetness = area * mid / Q_max( 1.0f - mid, 0.02f );
	want->wet = bound( 0.05f, 0.32f * sqrtf( 50.0f / wetness ), 0.32f );
	want->wet *= Q_max( 0.0f, 1.0f - 2.2f * open );
	want->bright = bound( 0.15f, mid / high / ( 1.0f + radius / 25.0f ), 1.0f );
	want->size = bound( 0.0f, ( radius - 1.5f ) / 7.0f, 1.0f );

	// what the map says about this place
	if( room_types[type].force )
	{
		want->decay = room_types[type].decay;
		want->wet = room_types[type].wet;
		want->bright = room_types[type].bright;
	}
	else
	{
		// The last env_sound stays in force until the next one: outside it means nothing
		const float	inside = Q_max( 0.0f, 1.0f - 4.0f * open );

		want->decay = Q_min( want->decay * ( 1.0f + ( room_types[type].decay - 1.0f ) * inside ), 6.0f );
		want->wet = Q_min( want->wet * ( 1.0f + ( room_types[type].wet - 1.0f ) * inside ), 0.55f );
		want->bright = bound( 0.1f, want->bright * ( 1.0f + ( room_types[type].bright - 1.0f ) * inside ), 1.0f );
	}

	// The strongest single echoes, from different directions
	for( i = 0; i < ROOM_RAYS; i++ )
	{
		const room_ray_t	*ray = &room.rays[i];
		const float	meters = Q_max( ray->distance / METER, 0.3f );

		value[i] = ray->valid && !ray->sky ? 0.28f * ( 1.0f - ray->high ) * ray->facing * ray->facing * powf( 3.0f / ( 3.0f + 2.0f * meters ), 0.65f ) : 0.0f;
	}
	for( want->numechoes = 0; want->numechoes < 12; want->numechoes++ )
	{
		space_echo_t	*echo = &want->echoes[want->numechoes];
		const room_ray_t	*best;

		for( i = 1, k = 0; i < ROOM_RAYS; i++ )
			if( value[i] > value[k] ) k = i;
		if( value[k] < 0.01f ) break;
		best = &room.rays[k];
		echo->gain = value[k];
		echo->seconds = 2.0f * best->distance / METER / 343.0f;
		echo->direction[0] = DotProduct( best->direction, s_listener.forward );
		echo->direction[1] = DotProduct( best->direction, s_listener.right );
		echo->direction[2] = DotProduct( best->direction, s_listener.up );
		for( i = 0; i < ROOM_RAYS; i++ )
			if( DotProduct( room.rays[i].direction, best->direction ) > 0.8f ) value[i] = 0.0f;
	}
	room.radius = radius;
	room.open = open;
	room.mid = mid;
}

const space_room_t *Room_Now( void )
{
	return &room.now;
}

void Room_Frame( float frametime )
{
	const float	follow = 1.0f - expf( -Q_max( frametime, 0.0f ) / 0.25f );
	model_t		*world = cl.worldmodel;
	qboolean		all;

	room.lines = 0;
	room.ready = world && s_listener.active && clgame.pmove && clgame.pmove->numphysent > 0 && clgame.pmove->physents[0].model == world;
	if( !room.ready )
	{
		memset( &room.want, 0, sizeof( room.want ));
		room.want.decay = room.want.bright = 0.5f;
		room.now = room.want;
		room.underwater = false;
		return;
	}
	if( s_listener.paused || s_listener.inmenu ) return;

	room.water = CL_PointContents( s_listener.origin );
	room.underwater = s_listener.waterlevel > 2 || room.water == CONTENTS_WATER || room.water == CONTENTS_SLIME || room.water == CONTENTS_LAVA;
	room.want.under = room.underwater ? 1.0f : 0.0f;

	if( s_room.value )
	{
		// far from the last place: everything new
		all = room.world != world || VectorDistance( room.origin, s_listener.origin ) > 300.0f;
		if( all ) room.owed = ROOM_RAYS;
		else room.owed = Q_min( room.owed + frametime * ( ROOM_RAYS / 0.25f ), 32.0f );
		for( ; room.owed >= 1.0f; room.owed -= 1.0f )
		{
			Room_Ray( room.next );
			room.next = ( room.next + 1 ) % ROOM_RAYS;
		}
		if( all || room.since >= 16 ) Room_Sum();
		room.world = world;
		if( all ) room.now = room.want;
	}
	else
	{
		room.want.wet = 0.0f;
		room.want.numechoes = 0;
	}

	room.now.decay += follow * ( room.want.decay - room.now.decay );
	room.now.wet += follow * ( room.want.wet - room.now.wet );
	room.now.bright += follow * ( room.want.bright - room.now.bright );
	room.now.size += follow * ( room.want.size - room.now.size );
	room.now.under = room.want.under;
	room.now.numechoes = room.want.numechoes;
	memcpy( room.now.echoes, room.want.echoes, sizeof( room.now.echoes ));
}

// ------------------------------------------------------------------------------ one sound

// how much gets around a corner. The bend comes back: 0 - straight on, 1 - all the way back
static float Room_Bend( const vec3_t from, const vec3_t corner, const vec3_t to )
{
	vec3_t	there, on;

	VectorSubtract( corner, from, there );
	VectorSubtract( to, corner, on );
	VectorNormalize( there );
	VectorNormalize( on );
	return ( 1.0f - DotProduct( there, on )) * 0.5f;
}

static void Room_AroundCorner( float bend, float *gain, float *cutoff )
{
	*gain *= 0.92f - 0.45f * bend;
	*cutoff *= powf( 2.0f, -3.4f * bend );
}

// Around two corners: from places that see the sound to places that see the ears
static void Room_TwoCorners( room_path_t *path, const vec3_t ears, const vec3_t source, float distance, float *gain, float *cutoff )
{
	static const float	rise[2] = { 0.05f, 0.45f };
	int		i, k, n;

	for( i = 0; i < 12; i++ )
	{
		const float	angle = i * ( M_PI2_F / 8.0f ) + ( i >= 8 ? 0.3f : 0.0f );
		float		length[3] = { 1e9f, 1e9f, 1e9f }, way;
		int		best[3] = { -1, -1, -1 };
		vec3_t		direction, end, at;

		VectorSet( direction, cosf( angle ), sinf( angle ), rise[i >= 8] );
		VectorNormalize( direction );
		VectorMA( source, 1000.0f, direction, end );
		way = Room_Line( source, end, NULL, NULL ) * 0.9f - 4.0f;
		if( way < 40.0f ) continue;
		VectorMA( source, way, direction, at );

		for( k = 0; k < ROOM_RAYS; k++ )
		{
			const room_ray_t	*ray = &room.rays[k];
			float		all;

			if( !ray->valid || ray->distance < 40.0f ) continue;
			all = VectorDistance( ears, ray->end ) + VectorDistance( ray->end, at ) + way;
			for( n = 0; n < 3 && all >= length[n]; n++ );
			if( n == 3 ) continue;
			if( n < 2 )
			{
				memmove( &length[n + 1], &length[n], sizeof( float ) * ( 2 - n ));
				memmove( &best[n + 1], &best[n], sizeof( int ) * ( 2 - n ));
			}
			length[n] = all;
			best[n] = k;
		}
		for( n = 0; n < 3 && best[n] >= 0; n++ )
		{
			const float	*corner = room.rays[best[n]].end;
			float		g = sqrtf( distance / Q_max( length[n], 1.0f )), c = 11000.0f;

			Room_AroundCorner( Room_Bend( ears, corner, at ), &g, &c );
			Room_AroundCorner( Room_Bend( corner, at, source ), &g, &c );
			if( length[n] > distance * 2.5f + 600.0f || g <= *gain ) continue;
			if( Room_Line( corner, at, NULL, NULL ) < VectorDistance( corner, at ) - 1.0f ) continue;
			*gain = g;
			*cutoff = Q_max( *cutoff, c );
			path->wantaround = 0.85f;
			VectorCopy( corner, path->wantcorner );
			break;
		}
	}
}

static void Room_Look( room_path_t *path, const vec3_t source, int entity, qboolean gentle )
{
	const vec3_t	ears = { s_listener.origin[0], s_listener.origin[1], s_listener.origin[2] };
	const float	distance = VectorDistance( ears, source );
	const qboolean	first = !path->known;
	float		gone, back, solid, thick, gain, cutoff;
	int		i, k, contents;

	seg.ignore = entity > 0 ? entity : -1;
	path->wantgain = 1.0f;
	path->wantcutoff = SPACE_OPEN * expf( -distance / 5000.0f );	// air
	path->wantaround = 0.0f;

	gone = Room_Line( ears, source, NULL, NULL );
	if( distance - gone > 28.0f )
	{
		vec3_t	along, side;
		qboolean	partly = false;

		VectorSubtract( source, ears, along );
		VectorNormalize( along );
		VectorSet( side, -along[1], along[0], 0.0f );
		for( i = 0; i < 2 && VectorNormalizeLength( side ) > 0.0f && !partly; i++ )
		{
			// a bit to the side of it: does it stand at the edge of a door?
			const float	width = Q_min( 28.0f, distance * 0.25f );
			vec3_t		at;

			VectorMA( source, i ? width : -width, side, at );
			if( Room_Line( source, at, NULL, NULL ) < width ) continue;
			partly = Room_Line( ears, at, NULL, NULL ) >= VectorDistance( ears, at ) - 1.0f;
		}

		// through the wall
		back = Room_Line( source, ears, NULL, NULL );
		solid = Q_max( distance - gone - back, 0.0f );
		if( back < 1.0f ) solid = Q_min( solid, 64.0f );	// it is in the wall: nobody knows how thick that is
		thick = bound( 0.0f, solid / 96.0f, 1.0f );
		gain = 0.62f - 0.32f * thick;
		cutoff = 1800.0f * powf( 2.0f, -2.2f * thick );

		if( partly )
		{
			gain = Q_max( gain, 0.82f );
			cutoff = Q_max( cutoff, 5500.0f );
		}
		else
		{
			// Around a corner. The best place that sees the ears comes first
			float	length[ROOM_RAYS];

			for( i = 0; i < ROOM_RAYS; i++ )
			{
				const room_ray_t	*ray = &room.rays[i];

				length[i] = ray->valid && ray->distance > 40.0f ? VectorDistance( ears, ray->end ) + VectorDistance( ray->end, source ) : 1e9f;
			}
			for( k = 0; k <= ( room.lines < ROOM_LINES * 3 ? ROOM_CORNERS : 0 ); k++ )
			{
				vec3_t	at;
				float	g, c;

				if( !k )
				{
					// where it came from until now
					if( first || path->wantcorner[0] == 0.0f ) continue;
					VectorCopy( path->wantcorner, at );
					if( Room_Line( ears, at, NULL, NULL ) < VectorDistance( ears, at ) - 1.0f ) continue;
				}
				else
				{
					int	best = 0;

					for( i = 1; i < ROOM_RAYS; i++ )
						if( length[i] < length[best] ) best = i;
					if( length[best] > distance * 2.0f + 600.0f ) break;
					length[best] = 1e9f;
					VectorCopy( room.rays[best].end, at );
				}
				g = sqrtf( distance / Q_max( VectorDistance( ears, at ) + VectorDistance( at, source ), 1.0f ));
				c = 11000.0f;
				Room_AroundCorner( Room_Bend( ears, at, source ), &g, &c );
				if( g <= gain && c <= cutoff ) continue;
				if( Room_Line( at, source, NULL, NULL ) < VectorDistance( at, source ) - 28.0f ) continue;
				gain = Q_max( g, gain );
				cutoff = Q_max( c, cutoff );
				path->wantaround = 0.85f;
				VectorCopy( at, path->wantcorner );
				if( k >= 1 ) break;		// they are sorted
			}
			if( path->wantaround == 0.0f && room.lines < ( first ? ROOM_LINES * 2 : ROOM_LINES / 2 ))
				Room_TwoCorners( path, ears, source, distance, &gain, &cutoff );
		}
		if( gentle )
		{
			// ambience was placed so that it sounds right without walls
			gain = Q_max( gain, 0.65f );
			cutoff = Q_max( cutoff, 1300.0f );
		}
		path->wantgain = gain;
		path->wantcutoff = Q_min( path->wantcutoff, cutoff );
	}

	contents = CL_PointContents( source );
	if(( contents == CONTENTS_WATER || contents == CONTENTS_SLIME || contents == CONTENTS_LAVA ) != room.underwater )
	{
		// the surface of the water throws most of it back
		path->wantgain *= 0.6f;
		path->wantcutoff = Q_min( path->wantcutoff, 900.0f );
	}
}

void Room_Path( room_path_t *path, const vec3_t source, int entity, qboolean gentle )
{
	const float	follow = 1.0f - expf( -Q_max( s_listener.frametime, 0.0f ) / 0.14f );

	if( !room.ready || !s_room.value )
	{
		path->known = false;
		path->gain = 1.0f;
		path->cutoff = SPACE_OPEN;
		path->around = 0.0f;
		return;
	}
	if( !path->known || ( host.realtime >= path->next && room.lines < ROOM_LINES ))
	{
		Room_Look( path, source, entity, gentle );
		// not all in the same frame
		path->next = host.realtime + ROOM_AGAIN * COM_RandomFloat( 0.8f, 1.2f );
	}
	if( !path->known )
	{
		path->gain = path->wantgain;
		path->cutoff = path->wantcutoff;
		path->around = path->wantaround;
		VectorCopy( path->wantcorner, path->corner );
		path->known = true;
		return;
	}
	path->gain += follow * ( path->wantgain - path->gain );
	path->cutoff *= powf( path->wantcutoff / path->cutoff, follow );
	path->around += follow * ( path->wantaround - path->around );
	if( path->wantaround > 0.0f )
	{
		if( path->around < 0.05f ) VectorCopy( path->wantcorner, path->corner );
		VectorLerp( path->corner, follow, path->wantcorner, path->corner );
	}
}

// ------------------------------------------------------------------------------ console

static void Room_Info_f( void )
{
	const space_room_t	*r = &room.now;
	int		i;

	if( !room.ready )
	{
		Con_Printf( "ROOM none\n" );
		return;
	}
	Con_Printf( "ROOM radius %.1f m, sky %.0f%%, walls take %.2f, type %i: echo %.2f s, loudness %.2f, treble %.2f, size %.2f, under water %.0f, %i single echoes\n",
		room.radius, room.open * 100.0f, room.mid, room_type ? (int)room_type->value : 0, r->decay, r->wet, r->bright, r->size, r->under, r->numechoes );
	Con_Printf( "EARS at %.0f %.0f %.0f\n", s_listener.origin[0], s_listener.origin[1], s_listener.origin[2] );
	if( Cmd_Argc() > 1 )
		for( i = 0; i < r->numechoes; i++ )
			Con_Printf( "ECHO %.0f ms, %.1f dB, forward %.2f right %.2f up %.2f\n", r->echoes[i].seconds * 1000.0f, 20.0f * log10f( r->echoes[i].gain ),
				r->echoes[i].direction[0], r->echoes[i].direction[1], r->echoes[i].direction[2] );
}

static void Room_Path_f( void )
{
	room_path_t	path;
	vec3_t		source;
	double		start;

	if( Cmd_Argc() < 4 )
	{
		Con_Printf( S_USAGE "s_path <x> <y> <z>: how would a sound from there get to the ears\n" );
		return;
	}
	if( !room.ready ) return;
	VectorSet( source, Q_atof( Cmd_Argv( 1 )), Q_atof( Cmd_Argv( 2 )), Q_atof( Cmd_Argv( 3 )));
	memset( &path, 0, sizeof( path ));
	room.lines = 0;
	start = Sys_DoubleTime();
	Room_Look( &path, source, -1, false );
	start = Sys_DoubleTime() - start;
	{
		pmtrace_t		tr;
		msurface_t	*surf;
		const float	gone = Room_Line( s_listener.origin, source, &tr, &surf );

		if( gone < VectorDistance( source, s_listener.origin ) - 1.0f )
			Con_Printf( "PATH meets entity %i after %.0f units, %s\n", tr.ent >= 0 ? clgame.pmove->physents[tr.ent].info : -1, gone,
				surf && surf->texinfo && surf->texinfo->texture ? surf->texinfo->texture->name : "no texture" );
	}
	Con_Printf( "PATH from %.0f %.0f %.0f, %.0f units: gain %.2f, treble up to %.0f Hz, around the corner %.2f at %.0f %.0f %.0f, %i lines in %.0f us\n", source[0], source[1], source[2],
		VectorDistance( source, s_listener.origin ), path.wantgain, path.wantcutoff, path.wantaround, path.wantcorner[0], path.wantcorner[1], path.wantcorner[2], room.lines, start * 1e6 );
}

void Room_ResetTypes( void )
{
	int	i;

	// of 0: what the map says, nothing more
	for( i = 0; i < ROOM_TYPES; i++ )
	{
		room_type_t	*t = &room_types[i];

		t->force = false;
		t->decay = t->wet = t->bright = 1.0f;
		if( i >= 2 && i <= 4 ) { t->wet = 1.25f; t->bright = 1.4f; }		// metal
		if( i >= 5 && i <= 7 ) { t->wet = 1.25f; t->decay = 1.0f + 0.15f * ( i - 4 ); }	// tunnel
		if( i >= 8 && i <= 10 ) t->decay = 1.0f + 0.1f * ( i - 7 );		// chamber
		if( i >= 11 && i <= 13 ) t->bright = 1.4f;				// bright
		if( i >= 17 && i <= 19 ) { t->wet = 1.1f; t->decay = 1.0f + 0.15f * ( i - 17 ); }	// concrete
		if( i >= 23 && i <= 25 ) { t->wet = 1.2f; t->decay = 1.25f + 0.2f * ( i - 23 ); t->bright = 0.8f; }	// cave
	}
}

void Room_Reset( void )
{
	const int	next = room.next;
	int	i;

	memset( &room, 0, sizeof( room ));
	room.next = next;
	room.now.decay = room.now.bright = 0.5f;
	for( i = 0; i < ROOM_RAYS; i++ )
	{
		// even on the whole ball. In mixed order, so that every few of them look around
		const int	n = ( i * 37 ) % ROOM_RAYS;
		const float	up = 1.0f - 2.0f * ( n + 0.5f ) / ROOM_RAYS, around = n * 2.39996323f, flat = sqrtf( 1.0f - up * up );

		VectorSet( room.rays[i].direction, flat * cosf( around ), flat * sinf( around ), up );
	}
}

void Room_Init( void )
{
	Room_ResetTypes();
	Room_Reset();
	Cmd_AddCommand( "s_room_info", Room_Info_f, "how large the place is that sounds are in, and how it echoes. With 1: every single echo" );
	Cmd_AddCommand( "s_path", Room_Path_f, "how a sound from a place would get to the ears" );
}
