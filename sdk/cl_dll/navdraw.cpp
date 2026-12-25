// Shows maps/<map>/world.nav around the player, and the way of the monster that is looked at, which the server sends (dlls/navshow.cpp).
//
// nav_show 1 small, 2 people, 3 large: green can come to you and go back, blue can only come (down a ledge), orange can only be reached from where you
// are, red neither. A yellow rim: a door, a crate or a train stands there

// before the macros of the SDK
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "triangleapi.h"
#include "parsemsg.h"
#include "navdraw.h"
#include "../../shared/nav_file.h"

#undef min
#undef max

extern vec3_t v_origin;

namespace
{
cvar_t *nav_show, *nav_show_range, *nav_show_brightness;

struct Size
{
	std::vector<nav_area_t> areas;
	std::vector<nav_link_t> links;
	std::vector<int> first, back;		// who has a link to this area
	std::vector<unsigned char> reach;	// 1 the player gets there, 2 one gets to the player from there
	int from = -1;
};
Size g_sizes[NAV_SIZES];
std::string g_level;
float g_ready = -1;

struct Way { float at[3]; int kind; };
std::vector<Way> g_way;
std::string g_text;
float g_wayTime = -1;

struct Color { float r, g, b, a; };
struct Quad { Color c; float p[4][3]; };
std::vector<Quad> g_quads;

bool Load( const char *level )
{
	for( Size &s : g_sizes ) s = Size();
	std::string path = level;
	const size_t dot = path.rfind( '.' );
	if( dot == std::string::npos ) return false;
	path = path.substr( 0, dot ) + "/world.nav";
	int length = 0;
	byte *file = gEngfuncs.COM_LoadFile( path.c_str(), 5, &length );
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
	const byte *p = file + sizeof( head ) + ( good ? head.numobjects * sizeof( nav_object_t ) : 0 );
	for( int i = 0; good && i < NAV_SIZES; i++ )
	{
		Size &s = g_sizes[i];
		s.areas.resize( head.numareas[i] );
		s.links.resize( head.numlinks[i] );
		if( !s.areas.empty() ) memcpy( s.areas.data(), p, s.areas.size() * sizeof( nav_area_t ));
		p += s.areas.size() * sizeof( nav_area_t );
		if( !s.links.empty() ) memcpy( s.links.data(), p, s.links.size() * sizeof( nav_link_t ));
		p += s.links.size() * sizeof( nav_link_t );
		s.first.assign( s.areas.size() + 1, 0 );
		s.back.resize( s.links.size() );
		for( const nav_link_t &l : s.links ) s.first[l.to + 1]++;
		for( size_t k = 1; k < s.first.size(); k++ ) s.first[k] += s.first[k - 1];
		std::vector<int> fill = s.first;
		for( int k = 0; k < (int)s.areas.size(); k++ )
			for( int l = s.areas[k].firstlink; l < s.areas[k].firstlink + s.areas[k].numlinks; l++ ) s.back[fill[s.links[l].to]++] = k;
	}
	gEngfuncs.COM_FreeFile( file );
	return good;
}

void Box( const nav_area_t &a, float *b )
{
	const float ox = a.pad ? ( a.pad >> 8 ) - 64.0f : 0, oy = a.pad ? ( a.pad & 255 ) - 64.0f : 0;
	b[0] = a.x * NAV_GRID + ox;
	b[1] = a.y * NAV_GRID + oy;
	b[2] = ( a.x + a.w - 1 ) * NAV_GRID + ox;
	b[3] = ( a.y + a.h - 1 ) * NAV_GRID + oy;
}

float Height( const nav_area_t &a, const float *b, float x, float y )
{
	const float fx = b[2] > b[0] ? ( x - b[0] ) / ( b[2] - b[0] ) : 0, fy = b[3] > b[1] ? ( y - b[1] ) / ( b[3] - b[1] ) : 0;
	return ( a.z[0] + ( a.z[1] - a.z[0] ) * fx ) * ( 1 - fy ) + ( a.z[2] + ( a.z[3] - a.z[2] ) * fx ) * fy;
}

// from the ground below the player to everywhere, and back
void Reach( Size &s, const float *feet )
{
	int here = -1;
	float best = 1e30f;
	for( int i = 0; i < (int)s.areas.size(); i++ )
	{
		float b[4];
		Box( s.areas[i], b );
		if( feet[0] < b[0] - 40 || feet[0] > b[2] + 40 || feet[1] < b[1] - 40 || feet[1] > b[3] + 40 ) continue;
		const float x = std::min( std::max( feet[0], b[0] ), b[2] ), y = std::min( std::max( feet[1], b[1] ), b[3] );
		const float dz = fabsf( feet[2] - Height( s.areas[i], b, x, y )), away = dz + fabsf( feet[0] - x ) + fabsf( feet[1] - y );
		if( dz < 72 && away < best ) best = away, here = i;
	}
	if( here < 0 || here == s.from ) return;		// in the air: as before
	s.from = here;
	s.reach.assign( s.areas.size(), 0 );
	std::vector<int> open;
	for( int way = 1; way <= 2; way++ )
	{
		open.assign( 1, here );
		s.reach[here] |= way;
		while( !open.empty() )
		{
			const int i = open.back();
			open.pop_back();
			const int count = way == 1 ? s.areas[i].numlinks : s.first[i + 1] - s.first[i];
			for( int k = 0; k < count; k++ )
			{
				const int to = way == 1 ? s.links[s.areas[i].firstlink + k].to : s.back[s.first[i] + k];
				if( s.reach[to] & way ) continue;
				s.reach[to] |= way;
				open.push_back( to );
			}
		}
	}
}

// a strip that lies on its side of the ground, or stands when it is steep
void Strip( const float *a, const float *b, float wide, const Color &c )
{
	const float x = b[0] - a[0], y = b[1] - a[1], length = sqrtf( x * x + y * y );
	float side[2] = { wide, 0 };
	if( length > 0.1f ) side[0] = -y / length * wide, side[1] = x / length * wide;
	Quad q;
	q.c = c;
	for( int k = 0; k < 4; k++ )
	{
		const float *p = k == 0 || k == 3 ? a : b, turn = k < 2 ? 1.0f : -1.0f;
		q.p[k][0] = p[0] + side[0] * turn;
		q.p[k][1] = p[1] + side[1] * turn;
		q.p[k][2] = p[2];
	}
	g_quads.push_back( q );
}

void DrawAreas( const Size &s, float range, float bright )
{
	for( int i = 0; i < (int)s.areas.size(); i++ )
	{
		const nav_area_t &a = s.areas[i];
		float b[4];
		Box( a, b );
		const float x = std::min( std::max( v_origin[0], b[0] ), b[2] ) - v_origin[0], y = std::min( std::max( v_origin[1], b[1] ), b[3] ) - v_origin[1];
		if( x * x + y * y > range * range || fabsf( a.z[0] - v_origin[2] ) > range ) continue;
		static const Color colors[4] = { { 1, 0.1f, 0.05f, 1 }, { 1, 0.45f, 0, 1 }, { 0.1f, 0.35f, 1, 1 }, { 0.1f, 1, 0.2f, 1 } };
		Color c = colors[s.reach.empty() ? 0 : s.reach[i]];
		const float more = a.pad ? 3.0f : 7.0f;
		float p[4][3];
		for( int k = 0; k < 4; k++ )
		{
			// round the area
			const bool hx = k == 1 || k == 2, hy = k >= 2;
			p[k][0] = hx ? b[2] + more : b[0] - more;
			p[k][1] = hy ? b[3] + more : b[1] - more;
			p[k][2] = a.z[hx + hy * 2] + 1.5f;
		}
		Quad q;
		q.c = c;
		q.c.a = 0.10f * bright;
		memcpy( q.p, p, sizeof( p ));
		g_quads.push_back( q );
		if( a.on >= 0 || a.in[0] >= 0 ) c = { 1, 0.9f, 0.1f, 1 };
		c.a = 0.5f * bright;
		for( int k = 0; k < 4; k++ ) Strip( p[k], p[( k + 1 ) & 3], 0.6f, c );
		for( int l = a.firstlink; l < a.firstlink + a.numlinks; l++ )
		{
			// down a ledge
			const nav_link_t &link = s.links[l];
			if( link.kind != NAV_DROP ) continue;
			const float along = ( link.low + link.high ) * 0.5f * NAV_GRID, forward = ( link.side < 2 ? 1.0f : -1.0f ) * NAV_GRID * link.far_;
			float to[4], from[3], end[3];
			from[0] = link.side == 0 ? b[2] : link.side == 2 ? b[0] : b[0] + along;
			from[1] = link.side == 1 ? b[3] : link.side == 3 ? b[1] : b[1] + along;
			from[2] = Height( a, b, from[0], from[1] ) + 3;
			end[0] = from[0] + ( link.side & 1 ? 0 : forward );
			end[1] = from[1] + ( link.side & 1 ? forward : 0 );
			Box( s.areas[link.to], to );
			end[2] = Height( s.areas[link.to], to, std::min( std::max( end[0], to[0] ), to[2] ), std::min( std::max( end[1], to[1] ), to[3] )) + 3;
			Strip( from, end, 1.0f, { 0.2f, 0.6f, 1, 0.6f * bright } );
		}
	}
}

void DrawWay( float bright )
{
	for( size_t i = 0; i < g_way.size(); i++ )
	{
		const Way &w = g_way[i];
		Color c = { 1, 1, 1, bright };
		if( w.kind == 1 ) c = { 1, 0.9f, 0.1f, bright };	// a door
		if( w.kind == 2 ) c = { 0.2f, 0.6f, 1, bright };	// a ledge
		float a[3] = { w.at[0], w.at[1], w.at[2] + 6 }, b[3] = { w.at[0], w.at[1], w.at[2] + 30 };
		if( i ) Strip( a, b, 1.5f, c );
		if( i + 1 == g_way.size() ) break;
		const float next[3] = { g_way[i + 1].at[0], g_way[i + 1].at[1], g_way[i + 1].at[2] + 6 };
		Strip( a, next, 1.5f, { 1, 1, 1, bright } );
	}
}

int MsgFunc_NavWay( const char *, int size, void *buffer )
{
	BEGIN_READ( buffer, size );
	const int count = READ_BYTE();
	g_way.clear();
	for( int i = 0; i < count; i++ )
	{
		Way w;
		for( float &v : w.at ) v = READ_COORD();
		w.kind = READ_BYTE();
		g_way.push_back( w );
	}
	g_text = READ_STRING();
	g_wayTime = gEngfuncs.GetClientTime();
	return 1;
}
}

void NavDraw_Init( void )
{
	nav_show = CVAR_CREATE( "nav_show", "0", 0 );
	nav_show_range = CVAR_CREATE( "nav_show_range", "500", 0 );
	nav_show_brightness = CVAR_CREATE( "nav_show_brightness", "1", 0 );
	gEngfuncs.pfnHookUserMsg( "NavWay", MsgFunc_NavWay );
}

void NavDraw_Draw( void )
{
	if( !nav_show || !nav_show->value ) return;
	const char *level = gEngfuncs.pfnGetLevelName();
	const float ready = CVAR_GET_FLOAT( "nav_ready" );
	if( !level || !level[0] ) return;
	if( g_level != level || g_ready != ready )
	{
		g_level = level;
		g_ready = ready;
		g_wayTime = -1;
		if( !Load( level )) gEngfuncs.Con_Printf( "nav_show: there is no world.nav for this map yet\n" );
	}
	const float bright = nav_show_brightness->value;
	const int which = (int)nav_show->value;
	g_quads.clear();
	cl_entity_t *player = gEngfuncs.GetLocalPlayer();
	if( which >= 1 && which <= NAV_SIZES && player )
	{
		Size &s = g_sizes[which - 1];
		const float feet[3] = { v_origin[0], v_origin[1], v_origin[2] - 56 };
		Reach( s, feet );
		DrawAreas( s, nav_show_range->value, bright );
	}
	const float now = gEngfuncs.GetClientTime();
	if( now < g_wayTime + 1 && now >= g_wayTime ) DrawWay( bright );
	if( g_quads.empty() ) return;

	struct model_s *model = (struct model_s *)gEngfuncs.GetSpritePointer( SPR_Load( "sprites/fx/glow.png" ));
	triangleapi_t *tri = gEngfuncs.pTriAPI;
	if( !model ) return;
	tri->CullFace( TRI_NONE );
	tri->RenderMode( kRenderTransAdd );
	tri->SpriteTexture( model, 0 );
	for( size_t i = 0; i < g_quads.size(); i++ )
	{
		const Quad &q = g_quads[i];
		if( i % 256 == 0 ) tri->Begin( TRI_QUADS );
		tri->Color4fRendermode( q.c.r, q.c.g, q.c.b, std::min( q.c.a, 1.0f ), kRenderTransAdd );
		for( const float *p : q.p )
		{
			tri->TexCoord2f( 0.5f, 0.5f );	// the bright middle of it
			tri->Vertex3f( p[0], p[1], p[2] );
		}
		if( i % 256 == 255 || i + 1 == g_quads.size() ) tri->End();
	}
	tri->RenderMode( kRenderNormal );
}

void NavDraw_Text( void )
{
	if( !nav_show || !nav_show->value ) return;
	const float now = gEngfuncs.GetClientTime();
	if( now > g_wayTime + 1 || now < g_wayTime ) return;
	gEngfuncs.pfnDrawSetTextColor( 1, 0.9f, 0.6f );
	int y = ScreenHeight / 2 + 40;
	size_t at = 0;
	while( at < g_text.size() )
	{
		const size_t end = std::min( g_text.find( '|', at ), g_text.size() );
		gEngfuncs.pfnDrawConsoleString( ScreenWidth / 2 + 20, y, (char *)g_text.substr( at, end - at ).c_str() );
		y += 18;
		at = end + 1;
	}
}
