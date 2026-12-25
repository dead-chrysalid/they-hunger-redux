// Ways of monsters over the ground that the engine has found (shared/nav_file.h, engine/engine/common/nav_build.c)
//
// The search runs over rectangles in which a monster can walk everywhere, from side to side, and the way is then pulled tight like a string.
// What moves is asked while searching: a door opens for who can open doors, a crate blocks where it is now, a train or a lift is only ground
// while it stands where it stood when the file was made.
//
// Console: nav_use 0/1, nav_info, nav_show (navdraw.cpp)

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "schedule.h"
#include "doors.h"
#include "navmesh.h"
#include "navmesh_data.h"

#include <algorithm>
#include <unordered_map>
#include <vector>
#include <windows.h>
#undef min
#undef max

NavStats g_navStats;
bool g_navTell;
Nav g_nav;
static cvar_t nav_use = { "nav_use", "1" };
static cvar_t nav_drops = { "nav_drops", "1" };
static cvar_t nav_tell = { "nav_tell", "0" };	// writes down every way that was not found
static cvar_t *nav_ready;

static double Seconds()
{
	static LARGE_INTEGER rate;
	LARGE_INTEGER now;
	if( !rate.QuadPart ) QueryPerformanceFrequency( &rate );
	QueryPerformanceCounter( &now );
	return (double)now.QuadPart / rate.QuadPart;
}

// --- the file ----------------------------------------------------------------------------------------------------------

static void Nav_Clear()
{
	g_nav = Nav();
}

static bool Nav_Load( const char *map )
{
	char path[128];
	int length = 0;
	snprintf( path, sizeof( path ), "maps/%s/world.nav", map );
	byte *file = LOAD_FILE_FOR_ME( path, &length );
	Nav_Clear();
	if( !file ) return false;
	nav_header_t head;
	bool good = length >= (int)sizeof( head );
	if( good )
	{
		memcpy( &head, file, sizeof( head ));
		size_t need = sizeof( head ) + head.numobjects * sizeof( nav_object_t );
		for( int s = 0; s < NAV_SIZES; s++ ) need += head.numareas[s] * sizeof( nav_area_t ) + head.numlinks[s] * sizeof( nav_link_t );
		good = head.magic == NAV_MAGIC && head.version == NAV_VERSION && need == (size_t)length;
	}
	if( good )
	{
		const byte *p = file + sizeof( head );
		g_nav.objects.resize( head.numobjects );
		for( NavObject &o : g_nav.objects )
		{
			memcpy( static_cast<nav_object_t *>( &o ), p, sizeof( nav_object_t ));
			p += sizeof( nav_object_t );
		}
		for( int s = 0; s < NAV_SIZES; s++ )
		{
			NavSize &n = g_nav.sizes[s];
			n.areas.resize( head.numareas[s] );
			n.links.resize( head.numlinks[s] );
			if( head.numareas[s] ) memcpy( n.areas.data(), p, head.numareas[s] * sizeof( nav_area_t ));
			p += head.numareas[s] * sizeof( nav_area_t );
			if( head.numlinks[s] ) memcpy( n.links.data(), p, head.numlinks[s] * sizeof( nav_link_t ));
			p += head.numlinks[s] * sizeof( nav_link_t );
			n.Prepare();
		}
	}
	FREE_FILE( file );
	if( !good )
	{
		Nav_Clear();
		return false;
	}

	std::vector<int> bymodel;
	for( int i = 0; i < (int)g_nav.objects.size(); i++ )
	{
		const int model = g_nav.objects[i].model;
		if( model >= (int)bymodel.size() ) bymodel.resize( model + 1, -1 );
		if( model > 0 ) bymodel[model] = i;
	}
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; i++ )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !e->v.model || *STRING( e->v.model ) != '*' ) continue;
		const int model = atoi( STRING( e->v.model ) + 1 );
		if( model >= (int)bymodel.size() || bymodel[model] < 0 ) continue;
		NavObject &o = g_nav.objects[bymodel[model]];
		o.ent = CBaseEntity::Instance( e );
		o.door = FClassnameIs( &e->v, "func_door" ) || FClassnameIs( &e->v, "func_door_rotating" );
	}
	g_nav.loaded = true;
	return true;
}

void NavSize::Prepare()
{
	low[0] = low[1] = 1 << 30;
	int high[2] = { -( 1 << 30 ), -( 1 << 30 ) };
	for( const nav_area_t &a : areas )
	{
		low[0] = std::min( low[0], ( a.x - 1 ) >> NAV_BUCKET_SHIFT );
		low[1] = std::min( low[1], ( a.y - 1 ) >> NAV_BUCKET_SHIFT );
		high[0] = std::max( high[0], ( a.x + a.w ) >> NAV_BUCKET_SHIFT );
		high[1] = std::max( high[1], ( a.y + a.h ) >> NAV_BUCKET_SHIFT );
	}
	if( areas.empty() ) return;
	count[0] = high[0] - low[0] + 1;
	count[1] = high[1] - low[1] + 1;
	first.assign( count[0] * count[1] + 1, 0 );
	for( int pass = 0; pass < 2; pass++ )
	{
		std::vector<int> fill = first;
		for( int i = 0; i < (int)areas.size(); i++ )
		{
			const nav_area_t &a = areas[i];
			for( int y = (( a.y - 1 ) >> NAV_BUCKET_SHIFT ) - low[1]; y <= (( a.y + a.h ) >> NAV_BUCKET_SHIFT ) - low[1]; y++ )
				for( int x = (( a.x - 1 ) >> NAV_BUCKET_SHIFT ) - low[0]; x <= (( a.x + a.w ) >> NAV_BUCKET_SHIFT ) - low[0]; x++ )
				{
					if( pass ) list[fill[y * count[0] + x]++] = i;
					else first[y * count[0] + x + 1]++;
				}
		}
		if( pass ) break;
		for( size_t i = 1; i < first.size(); i++ ) first[i] += first[i - 1];
		list.resize( first.back() );
	}
	nodes.resize( areas.size() );
	touched.assign( areas.size(), 0 );
}

template<class F> void NavSize::Around( float x, float y, float reach, F f ) const
{
	if( areas.empty() ) return;
	const float size = NAV_GRID * ( 1 << NAV_BUCKET_SHIFT );
	const int x0 = std::max( (int)floorf(( x - reach ) / size ) - low[0], 0 ), x1 = std::min( (int)floorf(( x + reach ) / size ) - low[0], count[0] - 1 );
	const int y0 = std::max( (int)floorf(( y - reach ) / size ) - low[1], 0 ), y1 = std::min( (int)floorf(( y + reach ) / size ) - low[1], count[1] - 1 );
	for( int by = y0; by <= y1; by++ )
		for( int bx = x0; bx <= x1; bx++ )
			for( int i = first[by * count[0] + bx]; i < first[by * count[0] + bx + 1]; i++ )
			{
				// it is in several of them: only the first one counts
				const nav_area_t &a = areas[list[i]];
				if( std::max((( a.x - 1 ) >> NAV_BUCKET_SHIFT ) - low[0], x0 ) != bx || std::max((( a.y - 1 ) >> NAV_BUCKET_SHIFT ) - low[1], y0 ) != by ) continue;
				f( list[i] );
			}
}

NavBox NavSize::Box( const nav_area_t &a ) const
{
	NavBox b = { a.x * NAV_GRID, a.y * NAV_GRID, ( a.x + a.w - 1 ) * NAV_GRID, ( a.y + a.h - 1 ) * NAV_GRID };
	if( a.pad )
	{
		// a narrow passage beside the grid
		const float ox = ( a.pad >> 8 ) - 64, oy = ( a.pad & 255 ) - 64;
		b.x0 += ox, b.x1 += ox, b.y0 += oy, b.y1 += oy;
	}
	return b;
}

float NavSize::Height( const nav_area_t &a, float x, float y ) const
{
	const NavBox b = Box( a );
	const float fx = b.x1 > b.x0 ? std::min( std::max(( x - b.x0 ) / ( b.x1 - b.x0 ), 0.0f ), 1.0f ) : 0;
	const float fy = b.y1 > b.y0 ? std::min( std::max(( y - b.y0 ) / ( b.y1 - b.y0 ), 0.0f ), 1.0f ) : 0;
	return ( a.z[0] + ( a.z[1] - a.z[0] ) * fx ) * ( 1 - fy ) + ( a.z[2] + ( a.z[3] - a.z[2] ) * fx ) * fy;
}

// --- things that move --------------------------------------------------------------------------------------------------

enum { OBJECT_GONE, OBJECT_HOME, OBJECT_MOVED };

static int Nav_ObjectState( NavObject &o )
{
	if( o.asked == gpGlobals->time ) return o.state;
	o.asked = gpGlobals->time;
	CBaseEntity *e = o.ent;
	if( !e || e->pev->solid != SOLID_BSP || ( e->pev->flags & FL_KILLME )) return o.state = OBJECT_GONE;
	const Vector away = e->pev->origin - Vector( o.origin[0], o.origin[1], o.origin[2] );
	float turned = 0;
	for( int k = 0; k < 3; k++ ) turned += fabs( UTIL_AngleDiff( e->pev->angles[k], o.angles[k] ));
	if( away.Length() < 3 && turned < 3 )
		return o.state = OBJECT_HOME;
	return o.state = OBJECT_MOVED;
}

// as CGraph::HandleLinkEnt
static bool Nav_CanOpen( CBaseEntity *door, int caps )
{
	const int flags = door->pev->spawnflags;
	if( !( caps & bits_CAP_OPEN_DOORS )) return false;
	// not virtual: asked as CBaseEntity it says that nothing is ever locked
	CBaseToggle *toggle = dynamic_cast<CBaseToggle *>( door );
	if( toggle && toggle->IsLockedByMaster() ) return false;
	return ( flags & SF_DOOR_USE_ONLY ) || !( flags & SF_DOOR_NOMONSTERS );
}

// Where it is now. absmin and absmax of a turned thing are as wide as its farthest corner from the origin
static void Nav_Bounds( const entvars_t *v, Vector &low, Vector &high )
{
	low = v->absmin + Vector( 1, 1, 1 );
	high = v->absmax - Vector( 1, 1, 1 );
	if( v->angles == g_vecZero ) return;
	Vector forward, right, up;
	g_engfuncs.pfnAngleVectors( v->angles, forward, right, up );
	for( int k = 0; k < 8; k++ )
	{
		const Vector at = v->origin + forward * ( k & 1 ? v->maxs.x : v->mins.x ) - right * ( k & 2 ? v->maxs.y : v->mins.y ) + up * ( k & 4 ? v->maxs.z : v->mins.z );
		for( int i = 0; i < 3; i++ )
		{
			low[i] = k ? std::min( low[i], at[i] ) : at[i];
			high[i] = k ? std::max( high[i], at[i] ) : at[i];
		}
	}
}

// Marks the areas where something stands now that was not there when the file was made
static void Nav_Refresh( int size )
{
	NavSize &n = g_nav.sizes[size];
	if( gpGlobals->time >= n.refreshed && gpGlobals->time < n.refreshed + 0.25f ) return;
	n.refreshed = gpGlobals->time;
	for( int i : n.marked ) n.touched[i] = 0;
	n.marked.clear();
	n.moved.clear();
	const float wide = g_navHalf[size], tall = g_navTall[size];
	for( NavObject &o : g_nav.objects )
	{
		if( Nav_ObjectState( o ) != OBJECT_MOVED ) continue;
		Vector mins, maxs;
		Nav_Bounds( o.ent->pev, mins, maxs );
		NavMoved m;
		m.box = { mins.x - wide, mins.y - wide, maxs.x + wide, maxs.y + wide };
		m.low = mins.z - tall;
		m.high = maxs.z - 18;		// a step is no obstacle
		if( m.high <= m.low ) continue;
		n.moved.push_back( m );
		const float x = ( m.box.x0 + m.box.x1 ) / 2, y = ( m.box.y0 + m.box.y1 ) / 2, reach = std::max( m.box.x1 - x, m.box.y1 - y );
		n.Around( x, y, reach, [&]( int i )
		{
			const NavBox b = n.Box( n.areas[i] );
			const float *z = n.areas[i].z;
			if( b.x0 > m.box.x1 || b.x1 < m.box.x0 || b.y0 > m.box.y1 || b.y1 < m.box.y0 ) return;
			if( std::min( std::min( z[0], z[1] ), std::min( z[2], z[3] )) > m.high || std::max( std::max( z[0], z[1] ), std::max( z[2], z[3] )) < m.low ) return;
			if( !n.touched[i] ) n.marked.push_back( i );
			n.touched[i] = 1;
		} );
	}
}

enum { PASS_NO, PASS_YES, PASS_DOOR };

static bool ignoreobjects;	// to find out what is in the way

static int Nav_CanPass( const NavSize &n, int index, int caps )
{
	const nav_area_t &a = n.areas[index];
	if( ignoreobjects ) return PASS_YES;
	int pass = PASS_YES;
	if( a.on >= 0 && Nav_ObjectState( g_nav.objects[a.on] ) != OBJECT_HOME ) return PASS_NO;
	for( short in : a.in )
	{
		if( in < 0 ) continue;
		NavObject &o = g_nav.objects[in];
		const int state = Nav_ObjectState( o );
		if( state == OBJECT_GONE || state == OBJECT_MOVED ) continue;	// where it is now: see Trim
		if( !o.door || !Nav_CanOpen( o.ent, caps )) return PASS_NO;
		pass = PASS_DOOR;
	}
	return pass;
}

// --- where something is ------------------------------------------------------------------------------------------------

// the area at this place, with the feet at most so far above or below. -1: none
int NavSize::At( float x, float y, float z, float above, float below ) const
{
	int best = -1;
	float bestaway = 1e30f;
	Around( x, y, 0, [&]( int i )
	{
		const nav_area_t &a = areas[i];
		const NavBox b = Box( a );
		if( x < b.x0 - 8.1f || x > b.x1 + 8.1f || y < b.y0 - 8.1f || y > b.y1 + 8.1f ) return;
		const float dz = z - Height( a, x, y );
		if( dz > above || dz < -below ) return;
		if( fabsf( dz ) < bestaway ) bestaway = fabsf( dz ), best = i;
	} );
	return best;
}

static Vector2D Nearest( const NavBox &b, float x, float y )
{
	return Vector2D( std::min( std::max( x, b.x0 ), b.x1 ), std::min( std::max( y, b.y0 ), b.y1 ));
}

struct NavSpot
{
	int area = -1;
	Vector at;
	bool exact = false;	// it is on the ground there
};

// where a monster that goes to this place ends: there, or as near as possible
static NavSpot Nav_FindGoal( const NavSize &n, const Vector &goal, edict_t *ignore )
{
	NavSpot s;
	s.area = n.At( goal.x, goal.y, goal.z, 72, 24 );
	if( s.area >= 0 )
	{
		// between two places of the grid nobody has tried to stand
		const Vector2D p = Nearest( n.Box( n.areas[s.area] ), goal.x, goal.y );
		s.at = Vector( p.x, p.y, goal.z );
		s.exact = true;
		return s;
	}
	struct Candidate { float cost; int area; Vector at; };
	std::vector<Candidate> found;
	n.Around( goal.x, goal.y, 256, [&]( int i )
	{
		const nav_area_t &a = n.areas[i];
		const Vector2D p = Nearest( n.Box( a ), goal.x, goal.y );
		const Vector at( p.x, p.y, n.Height( a, p.x, p.y ));
		const float flat = ( p - Vector2D( goal.x, goal.y )).Length(), dz = at.z - goal.z;
		if( flat > 256 || dz > 64 || dz < -400 ) return;
		found.push_back( { flat + fabsf( dz + 36 ) * 0.5f, i, at } );
	} );
	const size_t most = std::min<size_t>( found.size(), 6 );
	std::partial_sort( found.begin(), found.begin() + most, found.end(), []( const Candidate &a, const Candidate &b ) { return a.cost < b.cost; } );
	for( size_t i = 0; i < most; i++ )
	{
		TraceResult tr;
		UTIL_TraceLine( goal + Vector( 0, 0, 8 ), found[i].at + Vector( 0, 0, 24 ), ignore_monsters, ignore, &tr );
		if( tr.flFraction < 1 && !tr.fStartSolid ) continue;
		s.area = found[i].area;
		s.at = found[i].at;
		return s;
	}
	return s;
}

// Who got stuck although there is a way goes from place to place of the grid for a while, along the axes: exactly those steps have been tried.
// Straight across a rectangle a corner may catch on something small
static float carefuluntil[8192];

bool Nav_IsCareful( CBaseMonster *pMonster )
{
	const float until = carefuluntil[ENTINDEX( pMonster->edict() ) & 8191];
	return until > gpGlobals->time && until < gpGlobals->time + 10;
}

static void Nav_BeCareful( CBaseMonster *pMonster )
{
	carefuluntil[ENTINDEX( pMonster->edict() ) & 8191] = gpGlobals->time + 5;
}

void Nav_Blocked( CBaseMonster *pMonster, CBaseEntity *pBlocker )
{
	if( nav_tell.value )
	{
		const WayPoint_t &w = pMonster->m_Route[pMonster->m_iRouteIndex];
		ALERT( at_console, "nav: %s %d stops at %.1f %.1f %.1f, on the way to %.1f %.1f %.1f (%x), because of %s %s\n", STRING( pMonster->pev->classname ), pMonster->entindex(),
			pMonster->pev->origin.x, pMonster->pev->origin.y, pMonster->pev->origin.z, w.vecLocation.x, w.vecLocation.y, w.vecLocation.z, w.iType,
			pBlocker ? STRING( pBlocker->pev->classname ) : "nothing", pBlocker ? STRING( pBlocker->pev->model ) : "" );
	}
	Nav_BeCareful( pMonster );
}

static float OnGrid( float v, float low, float high )
{
	return std::min( low + roundf(( std::max( v, low ) - low ) / NAV_GRID ) * NAV_GRID, high );
}

static NavSpot Nav_FindStart( const NavSize &n, CBaseMonster *pMonster )
{
	const Vector o = pMonster->pev->origin;
	NavSpot s;
	s.at = o;
	if( Nav_IsCareful( pMonster ))
	{
		// the nearest place of the grid that can really be reached
		struct Candidate { float away; int area; Vector at; };
		std::vector<Candidate> found;
		n.Around( o.x, o.y, 32, [&]( int i )
		{
			const NavBox b = n.Box( n.areas[i] );
			for( int k = 0; k < 4; k++ )
			{
				const float x = OnGrid( floorf( o.x / NAV_GRID + ( k & 1 )) * NAV_GRID, b.x0, b.x1 ), y = OnGrid( floorf( o.y / NAV_GRID + ( k >> 1 )) * NAV_GRID, b.y0, b.y1 );
				const float z = n.Height( n.areas[i], x, y ), away = Vector2D( x - o.x, y - o.y ).Length();
				if( away < 32 && fabsf( z - o.z ) < 24 ) found.push_back( { away, i, Vector( x, y, z ) } );
			}
		} );
		std::sort( found.begin(), found.end(), []( const Candidate &a, const Candidate &b ) { return a.away < b.away; } );
		for( size_t i = 0; i < found.size() && i < 12; i++ )
		{
			if( found[i].away > 1 && pMonster->CheckLocalMove( o, found[i].at, NULL, NULL ) != LOCALMOVE_VALID ) continue;
			s.area = found[i].area;
			s.at = found[i].at;
			return s;
		}
	}
	s.area = n.At( o.x, o.y, o.z, 16, 16 );
	if( s.area >= 0 )
	{
		s.exact = true;
		return s;
	}
	// a few steps beside it: on a crate, or pushed against something
	float best = 48;
	n.Around( o.x, o.y, 48, [&]( int i )
	{
		const Vector2D p = Nearest( n.Box( n.areas[i] ), o.x, o.y );
		const float z = n.Height( n.areas[i], p.x, p.y ), away = ( p - Vector2D( o.x, o.y )).Length();
		if( away >= best || fabsf( z - o.z ) > 40 ) return;
		best = away;
		s.area = i;
		s.at = Vector( p.x, p.y, z );
	} );
	return s;
}

// --- the search --------------------------------------------------------------------------------------------------------

// the part of a side that leads to the other area. False when something stands before all of it
static bool Nav_Side( const NavSize &n, const nav_area_t &a, const nav_link_t &l, int from, NavSide &out )
{
	const bool wide = !( l.side & 1 );	// to +x or -x, the side runs along y
	const NavBox b = n.Box( a ), to = n.Box( n.areas[l.to] );
	const float start = wide ? b.y0 : b.x0;
	out.low = start + l.low * NAV_GRID;
	out.high = start + l.high * NAV_GRID;
	out.at = l.side == 0 ? b.x1 : l.side == 1 ? b.y1 : l.side == 2 ? b.x0 : b.y0;
	out.wide = wide;
	const float forward = l.side < 2 ? 1.0f : -1.0f;
	out.other = out.at + forward * NAV_GRID * l.far_;
	out.otherlow = std::max( out.low, wide ? to.y0 : to.x0 );
	out.otherhigh = std::min( out.high, wide ? to.y1 : to.x1 );
	if( a.pad ) out.low = out.high = wide ? b.y0 : b.x0;
	if( a.pad || n.areas[l.to].pad )
	{
		// one of them lies beside the grid
		out.other = l.side == 0 ? to.x0 : l.side == 1 ? to.y0 : l.side == 2 ? to.x1 : to.y1;
		if( n.areas[l.to].pad ) out.otherlow = wide ? to.y0 : to.x0, out.otherhigh = wide ? to.y1 : to.x1;
		else
		{
			const float c = roundf( out.low / NAV_GRID ) * NAV_GRID;
			out.otherlow = out.otherhigh = std::min( std::max( c, wide ? to.y0 : to.x0 ), wide ? to.y1 : to.x1 );
		}
		return true;
	}
	if( n.touched[from] || n.touched[l.to] )
	{
		const float z = n.Height( a, wide ? out.at : ( out.low + out.high ) / 2, wide ? ( out.low + out.high ) / 2 : out.at );
		for( const NavMoved &m : n.moved )
		{
			if( z > m.high || z < m.low ) continue;
			const float side0 = wide ? m.box.x0 : m.box.y0, side1 = wide ? m.box.x1 : m.box.y1;
			if( std::max( out.at, out.other ) <= side0 || std::min( out.at, out.other ) >= side1 ) continue;
			const float cut0 = wide ? m.box.y0 : m.box.x0, cut1 = wide ? m.box.y1 : m.box.x1;
			if( cut1 <= out.low || cut0 >= out.high ) continue;
			if( cut0 - out.low >= out.high - cut1 ) out.high = cut0;
			else out.low = cut1;
			if( out.high < out.low ) return false;
		}
		out.otherlow = std::max( out.low, out.otherlow );
		out.otherhigh = std::min( out.high, out.otherhigh );
	}
	return true;
}

// where the straight line to the goal crosses the side
static float Nav_Cross( const NavSide &s, const Vector2D &from, const Vector2D &goal )
{
	const float fa = s.wide ? from.x : from.y, ga = s.wide ? goal.x : goal.y;
	const float fb = s.wide ? from.y : from.x, gb = s.wide ? goal.y : goal.x;
	const float way = ga - fa, t = fabsf( way ) > 0.01f ? ( s.other - fa ) / way : 0;
	const float at = t > 0 && t < 1 ? fb + ( gb - fb ) * t : fb;
	const float less = std::min( 8.0f, ( s.otherhigh - s.otherlow ) / 2 );
	return std::min( std::max( at, s.otherlow + less ), s.otherhigh - less );
}

// Searches that found nothing have been everywhere where one gets to, that is the expensive case. Whoever stands in one of those places does not
// get to that goal either: twenty monsters below a player on a roof need one search
struct Failed { int size = 0, to = -1, caps = 0; float until = 0; std::vector<unsigned char> been; };
static Failed failed[16];
static int failednext;

// milliseconds for ways in this frame of the game
static double spent;
static float spentat = -1;
static void Nav_Spend( double seconds )
{
	if( spentat != gpGlobals->time ) spentat = gpGlobals->time, spent = 0;
	spent += seconds;
	g_navStats.mostinframe = std::max( g_navStats.mostinframe, spent );
}

static bool Nav_Search( int size, const NavSpot &from, const NavSpot &to, int caps, float most, std::vector<int> &way )
{
	NavSize &n = g_nav.sizes[size];
	const Vector2D goal( to.at.x, to.at.y );
	const bool drops = nav_drops.value != 0;
	const int stamp = ++n.stamp;
	auto &heap = n.heap;
	heap.clear();
	const auto later = []( const std::pair<float, int> &a, const std::pair<float, int> &b ) { return a.first > b.first; };

	NavNode &s = n.nodes[from.area];
	s = NavNode();
	s.stamp = stamp;
	s.at = Vector2D( from.at.x, from.at.y );
	heap.push_back( { ( goal - s.at ).Length(), from.area } );
	int looked = 0;
	while( !heap.empty() )
	{
		std::pop_heap( heap.begin(), heap.end(), later );
		const int here = heap.back().second;
		heap.pop_back();
		NavNode &h = n.nodes[here];
		if( h.closed == stamp ) continue;
		h.closed = stamp;
		looked++;
		if( here == to.area ) break;
		const nav_area_t &a = n.areas[here];
		for( int i = a.firstlink; i < a.firstlink + a.numlinks; i++ )
		{
			const nav_link_t &l = n.links[i];
			NavNode &t = n.nodes[l.to];
			if( t.closed == stamp || ( l.kind == NAV_DROP && !drops )) continue;
			const int pass = Nav_CanPass( n, l.to, caps );
			if( pass == PASS_NO ) continue;
			NavSide side;
			if( !Nav_Side( n, a, l, here, side )) continue;
			const float across = Nav_Cross( side, h.at, goal );
			const Vector2D at = side.wide ? Vector2D( side.other, across ) : Vector2D( across, side.other );
			float cost = h.cost + ( at - h.at ).Length();
			if( pass == PASS_DOOR ) cost += 40;
			if( l.kind == NAV_DROP ) cost += 150;
			if( cost > most || ( t.stamp == stamp && t.cost <= cost )) continue;
			t.stamp = stamp;
			t.closed = 0;
			t.cost = cost;
			t.at = at;
			t.from = here;
			t.link = i;
			heap.push_back( { cost + ( goal - at ).Length(), l.to } );
			std::push_heap( heap.begin(), heap.end(), later );
		}
	}
	g_navStats.areas += looked;
	g_navStats.mostareas = std::max( g_navStats.mostareas, looked );
	way.clear();
	if( n.nodes[to.area].closed != stamp ) return false;
	for( int i = to.area; i != from.area; i = n.nodes[i].from ) way.push_back( n.nodes[i].link );
	std::reverse( way.begin(), way.end() );
	return true;
}

// --- from areas to points ----------------------------------------------------------------------------------------------

struct NavPoint { Vector2D at; int kind; int area; };

static float Turn( const Vector2D &a, const Vector2D &b, const Vector2D &c )
{
	return ( b.x - a.x ) * ( c.y - a.y ) - ( b.y - a.y ) * ( c.x - a.x );
}

static bool Same( const Vector2D &a, const Vector2D &b ) { return a.x == b.x && a.y == b.y; }

struct Gate { Vector2D left, right; int area; };

// the shortest way through the gates
static void Nav_Pull( const Vector2D &from, const Vector2D &to, const std::vector<Gate> &gates, std::vector<NavPoint> &out )
{
	Vector2D apex = from, left = from, right = from;
	int ileft = -1, iright = -1;
	const int count = (int)gates.size();
	for( int i = 0; i <= count; i++ )
	{
		const Vector2D l = i < count ? gates[i].left : to, r = i < count ? gates[i].right : to;
		if( Turn( apex, right, r ) >= 0 )
		{
			if( Same( apex, right ) || Turn( apex, left, r ) < 0 ) right = r, iright = i;
			else
			{
				out.push_back( { left, 0, gates[ileft].area } );
				apex = left;
				i = iright = ileft;
				right = left = apex;
				continue;
			}
		}
		if( Turn( apex, left, l ) <= 0 )
		{
			if( Same( apex, left ) || Turn( apex, right, l ) > 0 ) left = l, ileft = i;
			else
			{
				out.push_back( { right, 0, gates[iright].area } );
				apex = right;
				i = ileft = iright;
				right = left = apex;
				continue;
			}
		}
	}
}

static void Nav_AddGates( const nav_link_t &l, int from, NavSide s, std::vector<Gate> &gates )
{
	// not along the very edge, where the monster cuts the corner
	for( int k = 0; k < 2; k++ )
	{
		float low = k ? s.otherlow : s.low, high = k ? s.otherhigh : s.high;
		const float less = std::min( 8.0f, ( high - low ) / 2 ), at = k ? s.other : s.at;
		low += less;
		high -= less;
		const Vector2D a = s.wide ? Vector2D( at, low ) : Vector2D( low, at ), b = s.wide ? Vector2D( at, high ) : Vector2D( high, at );
		const bool highleft = l.side == 0 || l.side == 3;
		gates.push_back( { highleft ? b : a, highleft ? a : b, k ? l.to : from } );
	}
}

static int Nav_SizeOf( CBaseMonster *pMonster )
{
	const Vector size = pMonster->pev->size;
	if( size.x > 40 ) return 2;
	return size.x <= 28 && size.z <= 24 ? 0 : 1;
}

bool Nav_Ready( CBaseMonster *pMonster )
{
	return g_nav.loaded && nav_use.value != 0 && pMonster->pev->movetype == MOVETYPE_STEP && !( pMonster->pev->flags & ( FL_FLY | FL_SWIM ));
}

// inside of one area, around one corner
static void Nav_Corner( const NavBox &b, int area, Vector2D &at, const Vector2D &to, std::vector<NavPoint> &points )
{
	const Vector2D p( OnGrid( at.x, b.x0, b.x1 ), OnGrid( at.y, b.y0, b.y1 )), q( OnGrid( to.x, b.x0, b.x1 ), OnGrid( to.y, b.y0, b.y1 ));
	points.push_back( { p, 0, area } );
	if( p.x != q.x && p.y != q.y ) points.push_back( { Vector2D( q.x, p.y ), 0, area } );
	points.push_back( { q, 0, area } );
	at = q;
}

// --- around what stands in the way -------------------------------------------------------------------------------------

struct NavStep { int area, x, y, from; float cost; char side; char kind; bool closed; };	// one place of the grid

// For a monster that got stuck: the next 500 units from place to place of the grid, around everything that stands there now. Exactly those steps have
// been tried when the file was made. False when it does not get through
static bool Nav_Around( const NavSize &n, int size, CBaseMonster *pMonster, const NavSpot &from, const NavSpot &to, const std::vector<int> &way, std::vector<NavPoint> &points )
{
	const float REACH = 500;
	const int MOST = 4000;
	const int caps = pMonster->m_afCapability;
	const Vector o = pMonster->pev->origin;

	// where to: the goal, or the first area of the way that is far enough
	int last = to.area;
	Vector2D end( to.at.x, to.at.y );
	for( int link : way )
	{
		const int a = n.links[link].to;
		if( a == to.area || ( n.nodes[a].at - Vector2D( o.x, o.y )).Length() < REACH * 0.8f ) continue;
		last = a;
		end = n.nodes[a].at;
		break;
	}

	static std::vector<NavBox> boxes;
	boxes.clear();
	CBaseEntity *things[128];
	const float half = g_navHalf[size] - 0.5f;
	const int count = UTIL_EntitiesInBox( things, 128, o - Vector( REACH, REACH, 200 ), o + Vector( REACH, REACH, 200 ), 0 );
	CBaseEntity *pGoal = pMonster->m_movementGoal == MOVEGOAL_ENEMY ? (CBaseEntity *)pMonster->m_hEnemy : pMonster->m_movementGoal == MOVEGOAL_TARGETENT ? (CBaseEntity *)pMonster->m_hTargetEnt : NULL;
	for( int i = 0; i < count; i++ )
	{
		const entvars_t *v = things[i]->pev;
		if( things[i] == pMonster || things[i] == pGoal || ( v->solid != SOLID_SLIDEBOX && v->solid != SOLID_BBOX )) continue;
		// on this floor
		if( v->absmin.z > o.z + 100 || v->absmax.z < o.z - 60 ) continue;
		boxes.push_back( { v->absmin.x + 1 - half, v->absmin.y + 1 - half, v->absmax.x - 1 + half, v->absmax.y - 1 + half } );
	}
	for( const NavMoved &m : n.moved )
		if( o.z + 40 > m.low && o.z - 40 < m.high ) boxes.push_back( { m.box.x0 + 0.5f, m.box.y0 + 0.5f, m.box.x1 - 0.5f, m.box.y1 - 0.5f } );

	static std::vector<NavStep> steps;
	static std::unordered_map<long long, int> known;
	static std::vector<std::pair<float, int>> heap;
	steps.clear();
	known.clear();
	heap.clear();
	const auto later = []( const std::pair<float, int> &a, const std::pair<float, int> &b ) { return a.first > b.first; };
	const auto place = [&]( const NavStep &s ) { const NavBox b = n.Box( n.areas[s.area] ); return Vector2D( b.x0 + s.x * NAV_GRID, b.y0 + s.y * NAV_GRID ); };
	const auto left = [&]( const Vector2D &p ) { return fabsf( p.x - end.x ) + fabsf( p.y - end.y ); };
	const auto add = [&]( int area, int x, int y, int before, float cost, int side, int kind )
	{
		const long long key = (long long)area << 12 | y << 6 | x;
		const auto was = known.find( key );
		if( was != known.end() && ( steps[was->second].closed || steps[was->second].cost <= cost )) return;
		const NavStep s = { area, x, y, before, cost, (char)side, (char)kind, false };
		const Vector2D p = place( s );
		if( was == known.end() && before >= 0 )
		{
			if( fabsf( p.x - o.x ) > REACH || fabsf( p.y - o.y ) > REACH ) return;
			for( const NavBox &b : boxes )
				if( p.x > b.x0 && p.x < b.x1 && p.y > b.y0 && p.y < b.y1 ) return;
		}
		int at;
		if( was != known.end() ) steps[at = was->second] = s;
		else
		{
			at = (int)steps.size();
			known[key] = at;
			steps.push_back( s );
		}
		heap.push_back( { cost + left( p ), at } );
		std::push_heap( heap.begin(), heap.end(), later );
	};

	const NavBox first = n.Box( n.areas[from.area] );
	const float fx = ( from.at.x - first.x0 ) / NAV_GRID, fy = ( from.at.y - first.y0 ) / NAV_GRID;
	for( int k = 0; k < 4; k++ )
	{
		// from between the places to one of the next ones
		const int x = std::min( std::max( (int)floorf( fx ) + ( k & 1 ), 0 ), n.areas[from.area].w - 1 ), y = std::min( std::max( (int)floorf( fy ) + ( k >> 1 ), 0 ), n.areas[from.area].h - 1 );
		const Vector2D p( first.x0 + x * NAV_GRID, first.y0 + y * NAV_GRID );
		const float away = ( p - Vector2D( o.x, o.y )).Length();
		if( away > 1 && !WALK_MOVE( pMonster->edict(), UTIL_VecToYaw( Vector( p.x - o.x, p.y - o.y, 0 )), away, WALKMOVE_CHECKONLY )) continue;	// as Nav_Hop
		add( from.area, x, y, -1, away, -1, 0 );
	}

	int arrived = -1, looked = 0;
	while( !heap.empty() && looked < MOST )
	{
		std::pop_heap( heap.begin(), heap.end(), later );
		const int here = heap.back().second;
		heap.pop_back();
		if( steps[here].closed ) continue;
		steps[here].closed = true;
		looked++;
		const NavStep s = steps[here];
		if( s.area == last && ( last != to.area || left( place( s )) <= NAV_GRID * 1.01f )) { arrived = here; break; }
		const nav_area_t &a = n.areas[s.area];
		const bool indoor = Nav_CanPass( n, s.area, caps ) == PASS_DOOR;
		for( int side = 0; side < 4; side++ )
		{
			const int dx = side == 0 ? 1 : side == 2 ? -1 : 0, dy = side == 1 ? 1 : side == 3 ? -1 : 0, x = s.x + dx, y = s.y + dy;
			const float cost = s.cost + NAV_GRID + ( s.side >= 0 && s.side != side ? 4 : 0 );
			if( x >= 0 && y >= 0 && x < a.w && y < a.h ) { add( s.area, x, y, here, cost, side, 0 ); continue; }
			for( int i = a.firstlink; i < a.firstlink + a.numlinks; i++ )
			{
				const nav_link_t &l = n.links[i];
				const int along = side & 1 ? s.x : s.y;
				if( l.side != side || along < l.low || along > l.high || ( l.kind == NAV_DROP && !nav_drops.value )) continue;
				const int pass = Nav_CanPass( n, l.to, caps );
				if( pass == PASS_NO ) continue;
				const nav_area_t &t = n.areas[l.to];
				const int tx = std::min( std::max( a.x + s.x + dx * l.far_ - t.x, 0 ), t.w - 1 ), ty = std::min( std::max( a.y + s.y + dy * l.far_ - t.y, 0 ), t.h - 1 );
				add( l.to, tx, ty, here, cost + ( l.kind == NAV_DROP ? 150 : 0 ), side, l.kind == NAV_DROP ? 2 : pass == PASS_DOOR && !indoor ? 1 : 0 );
			}
		}
	}
	g_navStats.around++;
	if( arrived < 0 ) return false;
	points.clear();
	for( int i = arrived; i >= 0; i = steps[i].from )
	{
		const Vector2D p = place( steps[i] );
		points.push_back( { p, 0, steps[i].area } );
		if( steps[i].from < 0 || !steps[i].kind ) continue;
		// something happens where it comes from
		const NavStep &before = steps[steps[i].from];
		points.push_back( { place( before ), steps[i].kind == 2 ? bits_MF_NAV_DROP : bits_MF_NAV_DOOR, before.area } );
	}
	std::reverse( points.begin(), points.end() );
	if( last == to.area ) points.push_back( { Vector2D( to.at.x, to.at.y ), 0, to.area } );
	return true;
}

static NavResult Nav_FindWay( CBaseMonster *pMonster, const Vector &goal, std::vector<NavPoint> &points, NavSpot &to )
{
	const int size = Nav_SizeOf( pMonster );
	NavSize &n = g_nav.sizes[size];
	if( n.areas.empty() ) return NAV_UNKNOWN;
	const NavSpot from = Nav_FindStart( n, pMonster );
	if( from.area < 0 ) return NAV_UNKNOWN;
	to = Nav_FindGoal( n, goal, pMonster->edict() );
	if( to.area < 0 ) return NAV_UNKNOWN;
	if( n.areas[from.area].part != n.areas[to.area].part ) return NAV_NO_WAY;
	const int caps = pMonster->m_afCapability;
	for( const Failed &f : failed )
		if( f.until > gpGlobals->time && f.until < gpGlobals->time + 3 && f.size == size && f.to == to.area && f.caps == caps && f.been[from.area] ) return NAV_NO_WAY;
	Nav_Refresh( size );

	static std::vector<int> way;
	if( !Nav_Search( size, from, to, caps, 1e30f, way ))
	{
		Failed &f = failed[failednext++ & 15];
		f.size = size;
		f.to = to.area;
		f.caps = caps;
		f.until = gpGlobals->time + 2;
		f.been.resize( n.areas.size() );
		for( size_t i = 0; i < f.been.size(); i++ ) f.been[i] = n.nodes[i].closed == n.stamp;
		return NAV_NO_WAY;
	}

	const bool careful = Nav_IsCareful( pMonster );
	if( careful && Nav_Around( n, size, pMonster, from, to, way, points )) return NAV_FOUND;

	static std::vector<Gate> gates;
	gates.clear();
	points.clear();
	Vector2D begin( from.at.x, from.at.y );
	if( !from.exact ) points.push_back( { begin, 0, from.area } );
	int here = from.area;
	for( int link : way )
	{
		const nav_link_t &l = n.links[link];
		NavSide s;
		Nav_Side( n, n.areas[here], l, here, s );
		const bool door = l.kind == NAV_WALK && Nav_CanPass( n, l.to, caps ) == PASS_DOOR && Nav_CanPass( n, here, caps ) != PASS_DOOR;
		if( l.kind == NAV_DROP || door )
		{
			// a point that has to be passed: something happens there
			const float across = s.wide ? n.nodes[l.to].at.y : n.nodes[l.to].at.x;
			const NavBox b = n.Box( n.areas[here] );
			const float depth = s.wide ? b.x1 - b.x0 : b.y1 - b.y0;
			const float at = s.at - ( s.other > s.at ? 1 : -1 ) * ( door ? std::min( depth, 24.0f ) : 0.0f );
			const Vector2D p = s.wide ? Vector2D( at, across ) : Vector2D( across, at );
			if( careful ) Nav_Corner( b, here, begin, p, points );
			else Nav_Pull( begin, p, gates, points );
			points.push_back( { p, door ? bits_MF_NAV_DOOR : bits_MF_NAV_DROP, here } );
			gates.clear();
			begin = p;
			if( !door )
			{
				begin = s.wide ? Vector2D( s.other, across ) : Vector2D( across, s.other );
				points.push_back( { begin, 0, l.to } );
			}
		}
		const bool leaves = n.areas[here].pad && !n.areas[l.to].pad;
		if( l.kind != NAV_DROP && ( leaves || ( !n.areas[here].pad && n.areas[l.to].pad )))
		{
			// into a narrow passage or out of it: around the corner, not across
			const float edge = leaves ? s.other : s.at, beside = leaves ? ( s.low + s.high ) / 2 : s.otherlow;
			const float on = leaves ? s.otherlow : OnGrid( beside, s.low, s.high );
			const Vector2D p = s.wide ? Vector2D( edge, beside ) : Vector2D( beside, edge ), q = s.wide ? Vector2D( edge, on ) : Vector2D( on, edge );
			const Vector2D &one = leaves ? p : q, &two = leaves ? q : p;
			if( careful && !leaves ) Nav_Corner( n.Box( n.areas[here] ), here, begin, one, points );
			else Nav_Pull( begin, one, gates, points );
			points.push_back( { one, bits_MF_DONT_SIMPLIFY, here } );
			points.push_back( { two, bits_MF_DONT_SIMPLIFY, here } );
			gates.clear();
			begin = two;
			if( !leaves )
			{
				begin = s.wide ? Vector2D( s.other, s.otherlow ) : Vector2D( s.otherlow, s.other );
				points.push_back( { begin, 0, l.to } );
			}
		}
		else if( l.kind != NAV_DROP && careful )
		{
			const float low = s.wide ? begin.y : begin.x, across = OnGrid( low, s.low, s.high );
			Nav_Corner( n.Box( n.areas[here] ), here, begin, s.wide ? Vector2D( s.at, across ) : Vector2D( across, s.at ), points );
			const float beyond = std::min( std::max( across, s.otherlow ), s.otherhigh );
			begin = s.wide ? Vector2D( s.other, beyond ) : Vector2D( beyond, s.other );
			points.push_back( { begin, 0, l.to } );
		}
		else if( l.kind != NAV_DROP ) Nav_AddGates( l, here, s, gates );
		here = l.to;
	}
	if( careful ) Nav_Corner( n.Box( n.areas[to.area] ), to.area, begin, Vector2D( to.at.x, to.at.y ), points );
	else Nav_Pull( begin, Vector2D( to.at.x, to.at.y ), gates, points );
	points.push_back( { Vector2D( to.at.x, to.at.y ), 0, to.area } );
	return NAV_FOUND;
}

NavResult Nav_BuildRoute( CBaseMonster *pMonster, const Vector &goal, int iMoveFlag )
{
	if( !Nav_Ready( pMonster )) return NAV_UNKNOWN;
	static std::vector<NavPoint> points;
	NavSpot to;
	const double started = Seconds();
	const NavResult result = Nav_FindWay( pMonster, goal, points, to );
	const double took = Seconds() - started;
	g_navStats.searches++;
	g_navStats.seconds += took;
	g_navStats.longest = std::max( g_navStats.longest, took );
	Nav_Spend( took );
	( result == NAV_FOUND ? g_navStats.found : result == NAV_NO_WAY ? g_navStats.nothing : g_navStats.unknown )++;
	if( result != NAV_FOUND )
	{
		if( nav_tell.value )
			ALERT( at_console, "nav: %s %d at %.0f %.0f %.0f, to %.0f %.0f %.0f (%x): %s\n", STRING( pMonster->pev->classname ), pMonster->entindex(), pMonster->pev->origin.x, pMonster->pev->origin.y,
				pMonster->pev->origin.z, goal.x, goal.y, goal.z, iMoveFlag, Nav_Why( pMonster, goal ));
		return result;
	}

	const NavSize &n = g_nav.sizes[Nav_SizeOf( pMonster )];
	WayPoint_t *route = pMonster->m_Route;
	pMonster->m_iRouteIndex = 0;
	int count = 0;
	const bool careful = Nav_IsCareful( pMonster ), whole = Same( points.back().at, Vector2D( to.at.x, to.at.y ));	// or only a part of the way
	for( size_t i = 0; i < points.size() && count < ROUTE_SIZE; i++ )
	{
		const NavPoint &p = points[i];
		const bool last = i + 1 == points.size();
		// two at the same place, or the monster is there already
		if( !last && !p.kind && ( p.at - Vector2D( points[i + 1].at.x, points[i + 1].at.y )).Length() < ( careful ? 0.5f : 4 )) continue;
		if( !last && !p.kind && count == 0 && ( p.at - Vector2D( pMonster->pev->origin.x, pMonster->pev->origin.y )).Length() < ( careful ? 1 : 8 )) continue;
		// straight on
		if( !last && !p.kind )
		{
			const Vector2D before = count ? Vector2D( route[count - 1].vecLocation.x, route[count - 1].vecLocation.y ) : Vector2D( pMonster->pev->origin.x, pMonster->pev->origin.y );
			const Vector2D in = p.at - before, on = points[i + 1].at - p.at;
			if( fabsf( Turn( before, p.at, points[i + 1].at )) < 0.02f * in.Length() * on.Length() && in.x * on.x + in.y * on.y > 0
				&& !( count && ( route[count - 1].iType & bits_MF_NAV_DROP ))) continue;
		}
		// an edge and the ground below belong together
		if( p.kind == bits_MF_NAV_DROP && count == ROUTE_SIZE - 1 ) break;
		route[count].vecLocation = last && whole ? to.at : Vector( p.at.x, p.at.y, n.Height( n.areas[p.area], p.at.x, p.at.y ));
		route[count].iType = last && whole ? iMoveFlag | bits_MF_NAV | bits_MF_IS_GOAL : iMoveFlag | bits_MF_NAV | bits_MF_TO_DETOUR | ( p.kind ? p.kind | bits_MF_DONT_SIMPLIFY : 0 );
		count++;
	}
	if( count < ROUTE_SIZE ) route[count].iType = 0;
	return NAV_FOUND;
}

// why there is no way: for tests and for the drawing
std::vector<EHANDLE> g_navInTheWay;

const char *Nav_Why( CBaseMonster *pMonster, const Vector &goal )
{
	g_navInTheWay.clear();
	static char text[256];
	NavSize &n = g_nav.sizes[Nav_SizeOf( pMonster )];
	const NavSpot from = Nav_FindStart( n, pMonster ), to = Nav_FindGoal( n, goal, pMonster->edict() );
	if( from.area < 0 ) return "the monster is not on known ground";
	if( to.area < 0 ) return "the goal is not on known ground";
	std::vector<int> way;
	if( n.areas[from.area].part != n.areas[to.area].part ) return "no connection at all";
	Nav_Refresh( Nav_SizeOf( pMonster ));
	if( Nav_Search( Nav_SizeOf( pMonster ), from, to, pMonster->m_afCapability, 1e30f, way )) return "there is one";
	ignoreobjects = true;
	const bool found = Nav_Search( Nav_SizeOf( pMonster ), from, to, pMonster->m_afCapability, 1e30f, way );
	ignoreobjects = false;
	if( !found ) return "only the other way round";
	snprintf( text, sizeof( text ), "in the way:" );
	int last = -1;
	for( int l : way )
	{
		const int area = n.links[l].to;
		if( Nav_CanPass( n, area, pMonster->m_afCapability ) != PASS_NO ) continue;
		const nav_area_t &a = n.areas[area];
		for( int o : { (int)a.on, (int)a.in[0], (int)a.in[1] } )
		{
			if( o < 0 || o == last ) continue;
			CBaseEntity *e = g_nav.objects[o].ent;
			last = o;
			if( e ) g_navInTheWay.push_back( g_nav.objects[o].ent );
			snprintf( text + strlen( text ), sizeof( text ) - strlen( text ), " %s *%d%s", e ? STRING( e->pev->classname ) : "gone", g_nav.objects[o].model, o == a.on ? " (floor)" : "" );
		}
	}
	return text;
}

// --- on the way --------------------------------------------------------------------------------------------------------

void Nav_StepOnGrid( CBaseMonster *pMonster )
{
	entvars_t *v = pMonster->pev;
	const Vector &to = pMonster->m_Route[pMonster->m_iRouteIndex].vecLocation;
	const Vector at( to.x, to.y, v->origin.z );
	TraceResult tr;
	if(( at - v->origin ).Length() > 1.5f ) return;
	TRACE_MONSTER_HULL( v->pContainingEntity, at, at, dont_ignore_monsters, v->pContainingEntity, &tr );
	if( !tr.fStartSolid && !tr.fAllSolid ) UTIL_SetOrigin( v, at );
}

// The steps of the file lead from place to place of the grid. Between two of them, where a monster stands after a step of 7 units, it may not fit
bool Nav_Hop( CBaseMonster *pMonster )
{
	entvars_t *v = pMonster->pev;
	const WayPoint_t &w = pMonster->m_Route[pMonster->m_iRouteIndex];
	if( !( w.iType & bits_MF_NAV ) || !Nav_IsCareful( pMonster ) || !( v->flags & FL_ONGROUND ) || pMonster->m_flGroundSpeed < 1 ) return false;
	const Vector way = w.vecLocation - v->origin;
	const bool alongx = fabsf( way.x ) > fabsf( way.y );
	const bool near_ = way.Length2D() < 23;		// onto the grid, in any direction
	if( fabsf( alongx ? way.y : way.x ) > 1.5f && !near_ ) return false;
	// the next place, counted from the point where it goes to: in a narrow passage they lie beside the grid
	const float left = fabsf( alongx ? way.x : way.y );
	if( left < 1 ) return false;
	float step = left - NAV_GRID * ceilf(( left - 1 ) / NAV_GRID - 1 );
	step = near_ && step >= left ? way.Length2D() : std::min( step, left );
	if( !WALK_MOVE( v->pContainingEntity, UTIL_VecToYaw( way ), step, WALKMOVE_NORMAL )) return false;
	Nav_BeCareful( pMonster );
	pMonster->m_IdealActivity = pMonster->m_movementActivity;
	pMonster->m_flMoveWaitFinished = gpGlobals->time + step / pMonster->m_flGroundSpeed - 0.05f;	// not faster than walking
	return true;
}

const float DROP_SPEED = 110;

void Nav_InAir( CBaseMonster *pMonster )
{
	entvars_t *v = pMonster->pev;
	const int i = pMonster->m_iRouteIndex;
	if(( v->flags & FL_ONGROUND ) || i < 1 || !( pMonster->m_Route[i - 1].iType & bits_MF_NAV_DROP )) return;
	const Vector way = pMonster->m_Route[i].vecLocation - v->origin;
	if( way.x * v->velocity.x + way.y * v->velocity.y >= 6 * DROP_SPEED ) return;
	v->velocity.x = v->velocity.y = 0;
	// exactly above the place below, some units beside it the body catches the edge
	const Vector at( pMonster->m_Route[i].vecLocation.x, pMonster->m_Route[i].vecLocation.y, v->origin.z );
	TraceResult tr;
	if( way.Length2D() > 16 ) return;
	TRACE_MONSTER_HULL( v->pContainingEntity, v->origin, at, dont_ignore_monsters, v->pContainingEntity, &tr );
	if( !tr.fStartSolid && !tr.fAllSolid && tr.flFraction == 1 ) UTIL_SetOrigin( v, at );
}

float Nav_AtPoint( CBaseMonster *pMonster, const WayPoint_t &here, const WayPoint_t &next )
{
	entvars_t *v = pMonster->pev;
	if( here.iType & bits_MF_NAV_DROP )
	{
		const Vector way = next.vecLocation - v->origin;
		// a small hop, so that the whole body is over the edge before it falls. Nav_InAir ends it above the place below
		const float gravity = std::max( CVAR_GET_FLOAT( "sv_gravity" ) * ( v->gravity ? v->gravity : 1.0f ), 1.0f );
		const float over = way.Length2D() / DROP_SPEED, up = gravity * over / 2;
		UTIL_SetOrigin( v, v->origin + Vector( 0, 0, 1 ));
		v->flags &= ~FL_ONGROUND;
		v->groundentity = NULL;
		v->velocity = Vector( way.x, way.y, 0 ).Normalize() * DROP_SPEED + Vector( 0, 0, up );
		return gpGlobals->time + over + sqrtf( 2 * std::max( -way.z, 8.0f ) / gravity ) + 0.15f;
	}

	// the doors on the next 128 units of the way
	const Vector mins = v->mins, maxs = v->maxs;
	Vector from = here.vecLocation;
	float until = 0, left = 128;
	for( const WayPoint_t *w = &next; w < pMonster->m_Route + ROUTE_SIZE && w->iType && left > 0; w++ )
	{
		const Vector way = w->vecLocation - from;
		const float length = way.Length();
		const Vector end = length > left ? from + way * ( left / length ) : w->vecLocation;
		for( NavObject &o : g_nav.objects )
		{
			if( !o.door || Nav_ObjectState( o ) != OBJECT_HOME || !Nav_CanOpen( o.ent, pMonster->m_afCapability )) continue;
			const entvars_t *d = o.ent->pev;
			bool cut = true;
			for( int i = 0; i < 3 && cut; i++ )
				cut = std::min( from[i], end[i] ) + mins[i] < d->absmax[i] && std::max( from[i], end[i] ) + maxs[i] > d->absmin[i];
			if( !cut ) continue;
			until = std::max( until, pMonster->OpenDoorAndWait( o.ent->pev ));
			if( g_navTell )
				g_engfuncs.pfnServerPrint( UTIL_VarArgs( "TEST door *%d %s flags %d state %d, waits %.2f, nextthink %.2f ltime %.2f\n", o.model, STRING( o.ent->pev->targetname ), o.ent->pev->spawnflags,
					o.ent->GetToggleState(), until - gpGlobals->time, o.ent->pev->nextthink, o.ent->pev->ltime ));
			o.asked = -1;
		}
		left -= length;
		from = w->vecLocation;
	}
	return until;
}

// --- places to hide and to see from ------------------------------------------------------------------------------------

// how far it is to everywhere within so many steps
static void Nav_Flood( int size, const NavSpot &from, int caps, float most, std::vector<std::pair<int, float>> &out )
{
	static std::vector<int> way;
	NavSpot nowhere;
	NavSize &n = g_nav.sizes[size];
	nowhere.area = n.areas.size();	// an extra node that is never reached
	nowhere.at = from.at;
	n.nodes.resize( n.areas.size() + 1 );
	Nav_Search( size, from, nowhere, caps, most, way );
	out.clear();
	for( int i = 0; i < (int)n.areas.size(); i++ )
		if( n.nodes[i].closed == n.stamp ) out.push_back( { i, n.nodes[i].cost } );
}

struct Spending
{
	const double began, before;
	Spending( double b ) : began( b ), before( spent ) {}
	~Spending() { const double routes = spent - before; Nav_Spend( Seconds() - began - routes ); }		// ways have been counted already
};

static bool Nav_FindPlace( CBaseMonster *pMonster, const Vector &threat, const Vector &eyes, float nearest, float farthest, bool hide )
{
	Nav_Spend( 0 );
	const double began = Seconds();
	if( !Nav_Ready( pMonster )) return false;
	const int size = Nav_SizeOf( pMonster );
	NavSize &n = g_nav.sizes[size];
	if( n.areas.empty() ) return false;
	const NavSpot from = Nav_FindStart( n, pMonster );
	if( from.area < 0 ) return false;
	Nav_Refresh( size );

	struct Place { float order; int area; Vector at; float away; };
	std::vector<Place> places;
	std::vector<std::pair<int, float>> mine, theirs;
	const Vector around = hide ? pMonster->pev->origin : threat;
	const float reach = std::min( farthest, 1536.0f );
	Nav_Flood( size, from, pMonster->m_afCapability, reach * 1.5f + ( hide ? 0 : ( threat - pMonster->pev->origin ).Length() ), mine );
	if( hide )
	{
		NavSpot other = Nav_FindGoal( n, threat, pMonster->edict() );
		if( other.area >= 0 ) Nav_Flood( size, other, ~0, reach * 1.5f + 512, theirs );
	}
	std::vector<float> threatway;
	if( !theirs.empty() )
	{
		threatway.assign( n.areas.size(), 1e30f );
		for( const auto &t : theirs ) threatway[t.first] = t.second;
	}
	for( const auto &m : mine )
	{
		const NavBox b = n.Box( n.areas[m.first] );
		// the middle, and in large ones four more
		const bool large = b.x1 - b.x0 > 150 || b.y1 - b.y0 > 150;
		for( int k = 0; k < ( large ? 5 : 1 ); k++ )
		{
			const float fx = !k ? 0.5f : k & 1 ? 0.1f : 0.9f, fy = !k ? 0.5f : ( k - 1 ) & 2 ? 0.1f : 0.9f;
			const float x = b.x0 + ( b.x1 - b.x0 ) * fx, y = b.y0 + ( b.y1 - b.y0 ) * fy;
			const Vector at( x, y, n.Height( n.areas[m.first], x, y ));
			const float away = ( at - around ).Length();
			if( away < nearest || away >= farthest ) continue;
			if( hide && !threatway.empty() && m.second > threatway[m.first] ) continue;
			// nodes were taken in any order, too; near ones first is good enough for both
			places.push_back( { away + RANDOM_FLOAT( 0, hide ? 200.0f : 60.0f ), m.first, at, away } );
		}
	}
	std::sort( places.begin(), places.end(), []( const Place &a, const Place &b ) { return a.order < b.order; } );
	int lines = 0, tries = 0;
	const Spending spending( began );
	for( const Place &p : places )
	{
		if( ++lines > 40 || tries > 3 || ( lines > 6 && spentat == gpGlobals->time && spent + Seconds() - began > 0.002 )) break;
		TraceResult tr;
		UTIL_TraceLine( p.at + ( hide ? eyes : pMonster->pev->view_ofs ), threat + eyes, ignore_monsters, ignore_glass, pMonster->edict(), &tr );
		if(( tr.flFraction != 1.0f ) != hide ) continue;
		if( hide && !pMonster->FValidateCover( p.at )) continue;
		tries++;
		if( hide )
		{
			if( pMonster->MoveToLocation( ACT_RUN, 0, p.at )) return true;
		}
		else if( pMonster->BuildRoute( p.at, bits_MF_TO_LOCATION, NULL ))
		{
			pMonster->m_vecMoveGoal = p.at;
			return true;
		}
	}
	return false;
}

bool Nav_FindCover( CBaseMonster *pMonster, const Vector &threat, const Vector &eyes, float nearest, float farthest )
{
	return Nav_FindPlace( pMonster, threat, eyes, nearest, farthest, true );
}

bool Nav_FindNear( CBaseMonster *pMonster, const Vector &threat, const Vector &eyes, float nearest, float farthest )
{
	return Nav_FindPlace( pMonster, threat, eyes, nearest, farthest, false );
}

// --- the rest ----------------------------------------------------------------------------------------------------------

int Nav_NumAreas( int size ) { return (int)g_nav.sizes[size].areas.size(); }

// somewhere on the ground, large areas more often. reach 0: anywhere
bool Nav_RandomPlace( int size, const Vector &nearto, float reach, unsigned int random, Vector &out )
{
	const NavSize &n = g_nav.sizes[size];
	if( n.areas.empty() ) return false;
	int chosen = -1;
	if( !reach ) chosen = random % n.areas.size();
	else
	{
		unsigned int sum = 0, r = random;
		n.Around( nearto.x, nearto.y, reach, [&]( int i )
		{
			const nav_area_t &a = n.areas[i];
			const NavBox b = n.Box( a );
			const Vector2D p = Nearest( b, nearto.x, nearto.y );
			if(( p - Vector2D( nearto.x, nearto.y )).Length() > reach ) return;
			r = r * 1664525u + 1013904223u;
			sum += a.w * a.h;
			if(( r >> 8 ) % sum < (unsigned)( a.w * a.h )) chosen = i;
		} );
	}
	if( chosen < 0 ) return false;
	const nav_area_t &a = n.areas[chosen];
	const NavBox b = n.Box( a );
	out.x = b.x0 + ( random / 7 % a.w ) * NAV_GRID;
	out.y = b.y0 + ( random / 1021 % a.h ) * NAV_GRID;
	out.z = n.Height( a, out.x, out.y );
	return true;
}

static void Nav_Info_f( void )
{
	char line[512];
	snprintf( line, sizeof( line ), "nav: %s, %d %d %d areas, %d objects\n", g_nav.loaded ? "ready" : "none for this map", Nav_NumAreas( 0 ), Nav_NumAreas( 1 ), Nav_NumAreas( 2 ), (int)g_nav.objects.size() );
	g_engfuncs.pfnServerPrint( line );
	const NavStats &s = g_navStats;
	snprintf( line, sizeof( line ), "nav: %d ways asked for, %d found, %d do not exist, %d unknown, %d around something; %.3f ms on average, %.3f ms at most, %d areas at most; %.2f ms at most in a frame\n",
		s.searches, s.found, s.nothing, s.unknown, s.around, s.searches ? s.seconds * 1000 / s.searches : 0.0, s.longest * 1000, s.mostareas, s.mostinframe * 1000 );
	g_engfuncs.pfnServerPrint( line );
	g_navStats = NavStats();
}

// nav_at <size 0-2> <x> <y> <z>: what is known about this place
static void Nav_At_f( void )
{
	if( CMD_ARGC() < 5 ) return;
	const NavSize &n = g_nav.sizes[atoi( CMD_ARGV( 1 )) % NAV_SIZES];
	const int i = n.At( atof( CMD_ARGV( 2 )), atof( CMD_ARGV( 3 )), atof( CMD_ARGV( 4 )), 72, 24 );
	char line[512];
	if( i < 0 ) { g_engfuncs.pfnServerPrint( "nav_at: nothing\n" ); return; }
	const nav_area_t &a = n.areas[i];
	const NavBox b = n.Box( a );
	snprintf( line, sizeof( line ), "nav_at: area %d, %.0f %.0f to %.0f %.0f, heights %.1f %.1f %.1f %.1f, on %d in %d %d part %d%s\n", i, b.x0, b.y0, b.x1, b.y1, a.z[0], a.z[1], a.z[2], a.z[3],
		a.on, a.in[0], a.in[1], a.part, a.pad ? ", beside the grid" : "" );
	g_engfuncs.pfnServerPrint( line );
	for( int k = a.firstlink; k < a.firstlink + a.numlinks; k++ )
	{
		const nav_link_t &l = n.links[k];
		snprintf( line, sizeof( line ), "nav_at:   side %d places %d to %d: %s %d to area %d\n", l.side, l.low, l.high, l.kind == NAV_DROP ? "drop" : "step", l.far_, l.to );
		g_engfuncs.pfnServerPrint( line );
	}
}

void Nav_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "nav_at", Nav_At_f );
	CVAR_REGISTER( &nav_use );
	CVAR_REGISTER( &nav_drops );
	CVAR_REGISTER( &nav_tell );
	g_engfuncs.pfnAddServerCommand( "nav_info", Nav_Info_f );
}

void Nav_MapStarted( void )
{
	Nav_Clear();
	for( Failed &f : failed ) f = Failed();
	g_navStats = NavStats();
}

void Nav_Frame( void )
{
	static float known;
	if( !nav_ready ) nav_ready = CVAR_GET_POINTER( "nav_ready" );
	if( !nav_ready || nav_ready->value == known ) return;
	known = nav_ready->value;
	Nav_Load( STRING( gpGlobals->mapname ));
}
