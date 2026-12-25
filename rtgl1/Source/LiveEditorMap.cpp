// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

// The window "Map building": moves areas of a map, connects openings, closes holes. The engine has the map and does the
// work (engine/engine/common/mesh_edit.c). Here is what is seen of it, and what the mouse does.

#include "LiveEditor.h"

#include "DrawFrameInfo.h"
#include "Matrix.h"
#include "TextureManager.h"
#include "Utils.h"
#include "map_edit.h"

#include <imgui.h>
#include "ImGuizmo/ImGuizmo.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>

namespace
{
constexpr ImU32 COLOR_AIM    = IM_COL32( 255, 215, 60, 255 );
constexpr ImU32 COLOR_CHOSEN = IM_COL32( 90, 255, 110, 255 );
constexpr ImU32 COLOR_WAY    = IM_COL32( 80, 200, 255, 255 );
constexpr ImU32 COLOR_HOLE   = IM_COL32( 255, 80, 70, 255 );
constexpr ImU32 COLOR_ZONE   = IM_COL32( 200, 160, 255, 200 );
constexpr ImU32 COLOR_SHADE  = IM_COL32( 0, 0, 0, 160 );

struct Screen
{
    float  clip[ 16 ];
    float  view[ 16 ];
    ImVec2 size;

    explicit Screen( const RgDrawFrameInfo& drawInfo )
    {
        size = ImGui::GetIO().DisplaySize;
        std::memcpy( view, drawInfo.view, sizeof( view ) );
        RTGL1::Matrix::MakeProjectionMatrix( clip, size.x / size.y, drawInfo.fovYRadians, 0.01f, 100000.0f );
        clip[ 1 * 4 + 1 ] = -clip[ 1 * 4 + 1 ];
    }

    void ToClip( const float* p, float* out ) const
    {
        float c[ 4 ];
        for( int r = 0; r < 4; r++ )
        {
            c[ r ] = view[ r ] * p[ 0 ] + view[ 4 + r ] * p[ 1 ] + view[ 8 + r ] * p[ 2 ] + view[ 12 + r ];
        }
        for( int r = 0; r < 4; r++ )
        {
            out[ r ] = clip[ r ] * c[ 0 ] + clip[ 4 + r ] * c[ 1 ] + clip[ 8 + r ] * c[ 2 ] + clip[ 12 + r ] * c[ 3 ];
        }
    }

    ImVec2 FromClip( const float* c ) const
    {
        const float x = std::clamp( c[ 0 ] / c[ 3 ], -8.0f, 8.0f ), y = std::clamp( c[ 1 ] / c[ 3 ], -8.0f, 8.0f );
        return { ( x * 0.5f + 0.5f ) * size.x, ( -y * 0.5f + 0.5f ) * size.y };
    }

    bool Point( const float* p, ImVec2& out ) const
    {
        float c[ 4 ];
        ToClip( p, c );
        if( c[ 3 ] < 1.0f || std::abs( c[ 0 ] ) > c[ 3 ] * 1.05f || std::abs( c[ 1 ] ) > c[ 3 ] * 1.05f )
        {
            return false;
        }
        out = FromClip( c );
        return true;
    }

    // cut where it goes behind the eye
    void Line( ImDrawList* draw, const float* from, const float* to, ImU32 color, float width ) const
    {
        float a[ 4 ], b[ 4 ];
        ToClip( from, a );
        ToClip( to, b );
        if( a[ 3 ] < 1.0f && b[ 3 ] < 1.0f )
        {
            return;
        }
        if( a[ 3 ] < 1.0f || b[ 3 ] < 1.0f )
        {
            float*       in = a[ 3 ] < 1.0f ? a : b;
            const float* o  = a[ 3 ] < 1.0f ? b : a;
            const float  k  = ( 1.0f - in[ 3 ] ) / ( o[ 3 ] - in[ 3 ] );
            for( int r = 0; r < 4; r++ )
            {
                in[ r ] += ( o[ r ] - in[ r ] ) * k;
            }
        }
        const ImVec2 p = FromClip( a ), q = FromClip( b );
        draw->AddLine( p, q, COLOR_SHADE, width + 2.0f );
        draw->AddLine( p, q, color, width );
    }

    void Outline( ImDrawList* draw, const map_edit_outline_t& o, ImU32 color, float width ) const
    {
        for( int i = 0; i < o.count; i++ )
        {
            Line( draw, o.points[ i ], o.points[ ( i + 1 ) % o.count ], color, width );
        }
    }
};

float DistanceTo( const float* p, const float* eye )
{
    const float x = p[ 0 ] - eye[ 0 ], y = p[ 1 ] - eye[ 1 ], z = p[ 2 ] - eye[ 2 ];
    return std::sqrt( x * x + y * y + z * z );
}

// the points of a tunnel with its ends: 0 is the first opening
const float* PathPoint( const map_edit_way_t& w, int i )
{
    return i <= 0 ? w.ends[ 0 ].center : i > w.numpath ? w.ends[ 1 ].center : w.path[ i - 1 ];
}

void Tip( const char* text )
{
    if( ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled ) )
    {
        ImGui::SetTooltip( "%s", text );
    }
}

void Box( const Screen& screen, ImDrawList* draw, const float corners[ 8 ][ 3 ], ImU32 color, float width )
{
    for( int i = 0; i < 8; i++ )
    {
        for( int k = 0; k < 3; k++ )
        {
            if( !( i >> k & 1 ) )
            {
                screen.Line( draw, corners[ i ], corners[ i | 1 << k ], color, width );
            }
        }
    }
}

void Box( const Screen& screen, ImDrawList* draw, const float* mins, const float* maxs, ImU32 color, float width )
{
    float corners[ 8 ][ 3 ];
    for( int i = 0; i < 24; i++ )
    {
        corners[ i / 3 ][ i % 3 ] = i / 3 >> i % 3 & 1 ? maxs[ i % 3 ] : mins[ i % 3 ];
    }
    Box( screen, draw, corners, color, width );
}

constexpr const char* CATEGORIES[] = { "lamps", "furniture", "containers", "kitchen_bath", "office", "machines", "doors", "signs", "decoration", "plants", "trees", "other" };
constexpr const char* PLACES[]     = { "floor", "wall", "ceiling" };

// "lamps/desk_lamp" as "desk lamp"
std::string Title( const char* asset )
{
    const char* slash = std::strrchr( asset, '/' );
    std::string title = slash ? slash + 1 : asset;
    std::replace( title.begin(), title.end(), '_', ' ' );
    return title;
}

// "key=value;key=value"
std::vector< std::pair< std::string, std::string > > Keys( const char* text )
{
    std::vector< std::pair< std::string, std::string > > out;
    while( *text )
    {
        const char* is  = std::strchr( text, '=' );
        const char* end = std::strchr( text, ';' );
        if( !is || !end || is > end )
        {
            break;
        }
        out.emplace_back( std::string( text, is ), std::string( is + 1, end ) );
        text = end + 1;
    }
    return out;
}

// several of the same width in one line
bool RowButton( const char* label, int count, int number, const char* tip = nullptr )
{
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    if( number )
    {
        ImGui::SameLine();
    }
    const float wide = number == count - 1 ? ImGui::GetContentRegionAvail().x
                                           : ( ImGui::GetContentRegionAvail().x - gap * float( count - 1 - number ) ) / float( count - number );
    const bool pressed = ImGui::Button( label, ImVec2( wide, 0 ) );
    if( tip )
    {
        Tip( tip );
    }
    return pressed;
}

// what a line is about, in front of its fields
void Label( const char* text )
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled( "%s", text );
    ImGui::SameLine( ImGui::CalcTextSize( "Turned" ).x + ImGui::GetStyle().ItemSpacing.x * 3 );
}

void Headline( const char* text )
{
    ImGui::SetWindowFontScale( 1.25f );
    ImGui::TextWrapped( "%s", text );
    ImGui::SetWindowFontScale( 1.0f );
}

// "kitchen_bath" as "kitchen, bath"
std::string Category( const std::string& name )
{
    std::string title;
    for( char ch : name )
    {
        title += ch == '_' ? std::string( ", " ) : std::string( 1, ch );
    }
    return title;
}

const char* WhatIs( const char* classname )
{
    return !classname[ 0 ] || !std::strcmp( classname, "world" ) ? "" : !std::strcmp( classname, "th_tree" ) ? "tree" : std::strstr( classname, "breakable" ) ? "breaks"
         : std::strstr( classname, "pushable" ) ? "can be pushed" : std::strstr( classname, "door" ) ? "door" : std::strstr( classname, "light" ) ? "light"
         : !std::strncmp( classname, "monster_", 8 ) ? "enemy or person" : !std::strncmp( classname, "trigger_", 8 ) ? "trigger, invisible" : "moves or does something";
}
}

const map_edit_state_s* RTGL1::LiveEditor::MapState() const
{
    const map_edit_state_s* s = cvarHost.pfnGetMapState ? cvarHost.pfnGetMapState( cvarHost.pUserData ) : nullptr;
    return s && s->kind ? s : nullptr;
}

bool RTGL1::LiveEditor::IsMapToolActive() const
{
    return enabled && workspaceOpen && editorMode == RG_EDITOR_MODE_MAP && windows.map && activeTab == WorkspaceTab::Map;
}

void RTGL1::LiveEditor::MapCommand( const char* format, ... )
{
    char    text[ 512 ];
    va_list args;
    va_start( args, format );
    std::vsnprintf( text, sizeof( text ), format, args );
    va_end( args );
    if( cvarHost.pfnCommand )
    {
        cvarHost.pfnCommand( cvarHost.pUserData, ( std::string( "map_edit " ) + text ).c_str() );
    }
}

// before the click is handled: what is under the mouse
void RTGL1::LiveEditor::UpdateMapTool( const RgDrawFrameInfo& drawInfo )
{
    const map_edit_state_t* s = MapState();
    if( !IsMapToolActive() || !s || s->kind != 2 )
    {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    mapTool.handle    = {};
    if( mapTool.mode == MapTool::Things )
    {
        ThingKeys( *s );
    }
    if( io.WantCaptureMouse || ImGuizmo::IsUsing() )
    {
        return;
    }

    float inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    const auto ray = live_editor_logic::MakeCursorRay( inv, drawInfo.fovYRadians, io.DisplaySize.x, io.DisplaySize.y, mouseX, mouseY );
    const bool        openings = mapTool.mode == MapTool::Connect && !mapTool.takeTexture;
    std::array< float, 6 > now{ ray.origin.data[ 0 ],    ray.origin.data[ 1 ],    ray.origin.data[ 2 ],
                                ray.direction.data[ 0 ], ray.direction.data[ 1 ], ray.direction.data[ 2 ] };
    if( now != mapTool.lastRay || s->serial != mapTool.lastSerial )
    {
        mapTool.lastRay    = now;
        mapTool.lastSerial = s->serial;
        const bool things = mapTool.mode == MapTool::Things;
        MapCommand( "%s %.4f %.4f %.4f %.6f %.6f %.6f %d", openings ? "hover" : things ? "at" : "aim", now[ 0 ], now[ 1 ], now[ 2 ], now[ 3 ], now[ 4 ], now[ 5 ],
                    mapTool.snap );
        if( things && !s->ghost && !mapTool.taking )
        {
            MapCommand( "object at %.4f %.4f %.4f %.6f %.6f %.6f", now[ 0 ], now[ 1 ], now[ 2 ], now[ 3 ], now[ 4 ], now[ 5 ] );
        }
    }

    // handles of tunnels: their points, and the middles between them, where a new one can be made
    if( mapTool.mode == MapTool::Connect )
    {
        const Screen screen( drawInfo );
        float        best = 14.0f;
        for( int w = 0; w < s->numways; w++ )
        {
            const map_edit_way_t& way = s->ways[ w ];
            auto test = [ & ]( const float* p, int point, bool add, float radius ) {
                ImVec2 at;
                if( !screen.Point( p, at ) )
                {
                    return;
                }
                const float away = std::hypot( at.x - mouseX, at.y - mouseY );
                if( away < std::min( best, radius ) )
                {
                    best           = away;
                    mapTool.handle = { w, point, add };
                }
            };
            for( int i = 1; i <= way.numpath; i++ )
            {
                test( PathPoint( way, i ), i - 1, false, 14.0f );
            }
            for( int i = 0; i <= way.numpath; i++ )
            {
                const float *a = PathPoint( way, i ), *b = PathPoint( way, i + 1 );
                const float  middle[ 3 ] = { ( a[ 0 ] + b[ 0 ] ) * 0.5f, ( a[ 1 ] + b[ 1 ] ) * 0.5f, ( a[ 2 ] + b[ 2 ] ) * 0.5f };
                test( middle, i, true, 10.0f );
            }
        }
    }
}

void RTGL1::LiveEditor::MapClick()
{
    const map_edit_state_t* s = MapState();
    if( !s || s->kind != 2 )
    {
        return;
    }
    if( mapTool.takeTexture )
    {
        mapTool.takeTexture = false;
        if( s->aimtexture && s->aimtexture[ 0 ] && mapTool.way >= 0 && mapTool.way < s->numways )
        {
            MapCommand( "way %d walls 3 \"%s\"", mapTool.way, s->aimtexture );
        }
        return;
    }
    if( mapTool.mode == MapTool::Things )
    {
        if( mapTool.taking )
        {
            const auto& r = mapTool.lastRay;
            MapCommand( "take %.4f %.4f %.4f %.6f %.6f %.6f%s", r[ 0 ], r[ 1 ], r[ 2 ], r[ 3 ], r[ 4 ], r[ 5 ], ImGui::GetIO().KeyShift ? " more" : "" );
        }
        else if( s->ghost )
        {
            MapCommand( "put" );
        }
        else
        {
            // what stands in the map from the beginning, or what was placed: the nearer one
            const auto& r = mapTool.lastRay;
            mapTool.prop  = s->pointed ? -1 : s->aimprop;
            if( mapTool.prop < 0 )
            {
                MapCommand( "object pick %.4f %.4f %.4f %.6f %.6f %.6f%s", r[ 0 ], r[ 1 ], r[ 2 ], r[ 3 ], r[ 4 ], r[ 5 ], ImGui::GetIO().KeyShift ? " more" : "" );
            }
            else if( s->object )
            {
                MapCommand( "object none" );
            }
        }
    }
    else if( mapTool.mode == MapTool::Move )
    {
        mapTool.zone = s->aimzone;
        for( int k = 0; k < 3 && s->aimzone >= 0; k++ )
        {
            mapTool.grab[ k ] = s->aim[ k ] - s->zones[ s->aimzone ].offset[ k ];
        }
    }
    else if( mapTool.mode == MapTool::Connect )
    {
        if( mapTool.handle.way >= 0 )
        {
            const auto h  = mapTool.handle;
            mapTool.way   = h.way;
            mapTool.point = h.point;
            if( h.add )
            {
                const map_edit_way_t& way = s->ways[ h.way ];
                const float *a = PathPoint( way, h.point ), *b = PathPoint( way, h.point + 1 );
                MapCommand( "way %d add %d %.3f %.3f %.3f", h.way, h.point, ( a[ 0 ] + b[ 0 ] ) * 0.5f, ( a[ 1 ] + b[ 1 ] ) * 0.5f, ( a[ 2 ] + b[ 2 ] ) * 0.5f );
            }
            return;
        }
        mapTool.point = -1;
        if( s->hover )
        {
            mapTool.way = s->chosen ? s->numways : -1; // the new one
            MapCommand( "choose" );
        }
        else
        {
            mapTool.way = -1;
        }
    }
    else if( mapTool.mode == MapTool::Holes )
    {
        mapTool.hole = mapTool.aimHole;
    }
}

bool RTGL1::LiveEditor::MapEscape()
{
    const map_edit_state_t* s = MapState();
    if( !s )
    {
        return false;
    }
    if( mapTool.takeTexture )
    {
        mapTool.takeTexture = false;
    }
    else if( s->chosen || s->ghost || mapTool.taking )
    {
        MapCommand( "cancel" );
        mapTool.taking = false;
    }
    else
    {
        if( s->object )
        {
            MapCommand( "object none" );
        }
        mapTool.prop = -1;
        mapTool.zone = mapTool.way = mapTool.point = mapTool.hole = -1;
    }
    return true;
}

void RTGL1::LiveEditor::MapDelete()
{
    if( mapTool.mode == MapTool::Things && mapTool.prop >= 0 )
    {
        MapCommand( "prop %d delete", mapTool.prop );
        mapTool.prop = -1;
    }
    else if( mapTool.mode == MapTool::Things && MapState() && MapState()->object )
    {
        MapCommand( "object delete" );
    }
    if( mapTool.mode != MapTool::Connect || mapTool.way < 0 )
    {
        return;
    }
    if( mapTool.point >= 0 )
    {
        MapCommand( "way %d remove %d", mapTool.way, mapTool.point );
        mapTool.point = -1;
    }
    else
    {
        MapCommand( "way %d delete", mapTool.way );
        mapTool.way = -1;
    }
}

// Something to pull at this place. True while it is moved, with the new place
bool RTGL1::LiveEditor::MapGizmo( const RgDrawFrameInfo& drawInfo, const float* at, float* out )
{
    const ImGuiIO& io = ImGui::GetIO();
    float          projection[ 16 ];
    float          matrix[ 16 ] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at[ 0 ], at[ 1 ], at[ 2 ], 1 };

    Matrix::MakeProjectionMatrix( projection, io.DisplaySize.x / io.DisplaySize.y, drawInfo.fovYRadians, drawInfo.cameraNear, drawInfo.cameraFar );
    projection[ 1 * 4 + 1 ] = -projection[ 1 * 4 + 1 ];
    ImGuizmo::SetOrthographic( false );
    ImGuizmo::SetDrawlist( ImGui::GetBackgroundDrawList() );
    ImGuizmo::SetRect( 0, 0, io.DisplaySize.x, io.DisplaySize.y );
    ImGuizmo::Manipulate( drawInfo.view, projection, ImGuizmo::TRANSLATE, ImGuizmo::WORLD, matrix );
    if( !ImGuizmo::IsUsing() )
    {
        return false;
    }
    if( !mapTool.dragging )
    {
        std::copy_n( at, 3, mapTool.dragFrom );
    }
    const float snap = std::max( float( mapTool.snap ), 1.0f );
    for( int k = 0; k < 3; k++ )
    {
        out[ k ] = mapTool.dragFrom[ k ] + std::round( ( matrix[ 12 + k ] - mapTool.dragFrom[ k ] ) / snap ) * snap;
    }
    return true;
}

namespace
{
// pitch, yaw, roll as the engine has them, and rows of axes as ImGuizmo has them
void AxesFromTurn( const float* turn, float* m )
{
    const float k  = 3.14159265f / 180.0f;
    const float sp = std::sin( turn[ 0 ] * k ), cp = std::cos( turn[ 0 ] * k );
    const float sy = std::sin( turn[ 1 ] * k ), cy = std::cos( turn[ 1 ] * k );
    const float sr = std::sin( turn[ 2 ] * k ), cr = std::cos( turn[ 2 ] * k );
    const float axes[ 3 ][ 3 ] = { { cp * cy, cp * sy, -sp },
                                   { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp },
                                   { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp } };
    for( int i = 0; i < 3; i++ )
    {
        std::copy_n( axes[ i ], 3, m + i * 4 );
        m[ i * 4 + 3 ] = 0;
    }
}

void TurnFromAxes( const float* m, float* turn )
{
    const float k    = 180.0f / 3.14159265f;
    const float flat = std::hypot( m[ 0 ], m[ 1 ] );
    turn[ 0 ]        = std::atan2( -m[ 2 ], flat ) * k;
    turn[ 1 ]        = flat > 0.001f ? std::atan2( m[ 1 ], m[ 0 ] ) * k : std::atan2( -m[ 4 ], m[ 5 ] ) * k;
    turn[ 2 ]        = flat > 0.001f ? std::atan2( m[ 6 ], m[ 10 ] ) * k : 0.0f;
}

// the turn from one to the other, in steps of so many degrees. Everything turns around one axis at a time
void SnapTurn( const float* from, float* to, float step )
{
    float d[ 3 ][ 3 ]{}; // rows: v' = v * d
    for( int i = 0; i < 3; i++ )
    {
        for( int j = 0; j < 3; j++ )
        {
            for( int a = 0; a < 3; a++ )
            {
                d[ i ][ j ] += from[ a * 4 + i ] * to[ a * 4 + j ];
            }
        }
    }
    float       axis[ 3 ] = { d[ 1 ][ 2 ] - d[ 2 ][ 1 ], d[ 2 ][ 0 ] - d[ 0 ][ 2 ], d[ 0 ][ 1 ] - d[ 1 ][ 0 ] };
    const float length    = std::sqrt( axis[ 0 ] * axis[ 0 ] + axis[ 1 ] * axis[ 1 ] + axis[ 2 ] * axis[ 2 ] );
    const float trace     = d[ 0 ][ 0 ] + d[ 1 ][ 1 ] + d[ 2 ][ 2 ];
    if( length < 0.0001f )
    {
        if( trace > 0 )
        {
            std::copy_n( from, 11, to );
        }
        return; // nothing, or exactly half around
    }
    const float k     = 3.14159265f / 180.0f;
    const float angle = std::round( std::atan2( length, trace - 1.0f ) / k / step ) * step * k;
    const float c = std::cos( angle ), sn = std::sin( angle );
    for( float& a : axis )
    {
        a /= length;
    }
    for( int a = 0; a < 3; a++ )
    {
        const float* v   = from + a * 4;
        const float  dot = v[ 0 ] * axis[ 0 ] + v[ 1 ] * axis[ 1 ] + v[ 2 ] * axis[ 2 ];
        for( int i = 0; i < 3; i++ )
        {
            const int   j = ( i + 1 ) % 3, l = ( i + 2 ) % 3;
            const float cross = axis[ j ] * v[ l ] - axis[ l ] * v[ j ];
            to[ a * 4 + i ]   = v[ i ] * c + cross * sn + axis[ i ] * dot * ( 1 - c );
        }
    }
}
}

// arrows to move the selected object of the map, rings to turn it
void RTGL1::LiveEditor::ObjectGizmo( const RgDrawFrameInfo& drawInfo, const map_edit_state_s& s )
{
    const map_edit_object_t& o  = *s.object;
    const ImGuiIO&           io = ImGui::GetIO();
    float                    projection[ 16 ];

    if( !mapTool.dragging )
    {
        AxesFromTurn( o.turn, mapTool.dragMatrix );
        std::copy_n( o.pivot, 3, mapTool.dragMatrix + 12 );
        mapTool.dragMatrix[ 15 ] = 1;
        std::copy_n( mapTool.dragMatrix, 16, mapTool.dragStart );
        std::copy_n( o.shift, 3, mapTool.dragShift );
        std::copy_n( o.shift, 3, mapTool.dragSent );
        std::copy_n( o.turn, 3, mapTool.dragSent + 3 );
    }
    Matrix::MakeProjectionMatrix( projection, io.DisplaySize.x / io.DisplaySize.y, drawInfo.fovYRadians, drawInfo.cameraNear, drawInfo.cameraFar );
    projection[ 1 * 4 + 1 ] = -projection[ 1 * 4 + 1 ];
    ImGuizmo::SetOrthographic( false );
    ImGuizmo::SetDrawlist( ImGui::GetBackgroundDrawList() );
    ImGuizmo::SetRect( 0, 0, io.DisplaySize.x, io.DisplaySize.y );
    ImGuizmo::Manipulate( drawInfo.view, projection, ImGuizmo::TRANSLATE | ImGuizmo::ROTATE_X | ImGuizmo::ROTATE_Y | ImGuizmo::ROTATE_Z, ImGuizmo::WORLD,
                          mapTool.dragMatrix );
    if( !ImGuizmo::IsUsing() )
    {
        if( mapTool.dragging )
        {
            MapCommand( "done \"moving %s\"", o.name );
        }
        mapTool.dragging = false;
        return;
    }
    mapTool.dragging = true;

    float       to[ 6 ], axes[ 16 ];
    const float snap = std::max( float( mapTool.snap ), 1.0f );
    std::copy_n( mapTool.dragMatrix, 16, axes );
    SnapTurn( mapTool.dragStart, axes, io.KeyShift ? 1.0f : 15.0f );
    for( int k = 0; k < 3; k++ )
    {
        const float away = mapTool.dragMatrix[ 12 + k ] - mapTool.dragStart[ 12 + k ];
        to[ k ]          = mapTool.dragShift[ k ] + ( io.KeyShift ? away : std::round( away / snap ) * snap );
    }
    TurnFromAxes( axes, to + 3 );
    const auto differs = [ & ]( int first ) {
        for( int k = first; k < first + 3; k++ )
        {
            if( std::abs( to[ k ] - mapTool.dragSent[ k ] ) > 0.01f )
            {
                return true;
            }
        }
        return false;
    };
    if( differs( 0 ) )
    {
        MapCommand( "object shift %.4f %.4f %.4f", to[ 0 ], to[ 1 ], to[ 2 ] );
        std::copy_n( to, 3, mapTool.dragSent );
    }
    if( differs( 3 ) )
    {
        MapCommand( "object turn %.4f %.4f %.4f", to[ 3 ], to[ 4 ], to[ 5 ] );
        std::copy_n( to + 3, 3, mapTool.dragSent + 3 );
    }
}

void RTGL1::LiveEditor::DrawMapOverlay( const RgDrawFrameInfo& drawInfo )
{
    const map_edit_state_t* s = MapState();
    if( !IsMapToolActive() || !s || s->kind != 2 )
    {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList*    draw = ImGui::GetBackgroundDrawList();
    const Screen   screen( drawInfo );
    float          inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    const float* eye = &inv[ 12 ];
    const char*  hint = "";
    std::string  text;

    mapTool.way  = std::min( mapTool.way, s->numways - 1 + ( s->hover && s->chosen ? 1 : 0 ) );
    mapTool.zone = std::min( mapTool.zone, s->numzones - 1 );
    mapTool.hole = std::min( mapTool.hole, s->numholes - 1 );

    if( mapTool.mode == MapTool::Move )
    {
        if( mapTool.zone < 0 )
        {
            hint = "Click the area that you want to move";
            if( s->aimzone >= 0 && !io.WantCaptureMouse )
            {
                text = std::string( "Click to move " ) + s->zones[ s->aimzone ].name;
                hint = text.c_str();
            }
        }
        else
        {
            const map_edit_zone_t& z = s->zones[ mapTool.zone ];
            Box( screen, draw, z.mins, z.maxs, COLOR_ZONE, 1.5f );
            float at[ 3 ], to[ 3 ];
            for( int k = 0; k < 3; k++ )
            {
                at[ k ] = mapTool.grab[ k ] + ( mapTool.dragging ? mapTool.dragAt[ k ] : z.offset[ k ] );
            }
            const bool moves = MapGizmo( drawInfo, at, to );
            if( moves )
            {
                float offset[ 3 ];
                for( int k = 0; k < 3; k++ )
                {
                    offset[ k ] = to[ k ] - mapTool.grab[ k ];
                }
                if( !mapTool.dragging || !std::equal( offset, offset + 3, mapTool.dragAt ) )
                {
                    std::copy_n( offset, 3, mapTool.dragAt );
                    MapCommand( "zone %d %.4f %.4f %.4f", mapTool.zone, offset[ 0 ], offset[ 1 ], offset[ 2 ] );
                }
                char line[ 128 ];
                std::snprintf( line, sizeof( line ), "%s: %+.0f %+.0f %+.0f", z.name, to[ 0 ] - mapTool.dragFrom[ 0 ], to[ 1 ] - mapTool.dragFrom[ 1 ], to[ 2 ] - mapTool.dragFrom[ 2 ] );
                text = line;
            }
            else
            {
                text = std::string( "Pull an arrow to move " ) + z.name + ". Click another area for that one. Esc: none";
                if( mapTool.dragging )
                {
                    MapCommand( "done \"moving %s\"", z.name );
                }
            }
            mapTool.dragging = moves;
            hint             = text.c_str();
        }
    }
    else if( mapTool.mode == MapTool::Connect )
    {
        for( int w = 0; w < s->numways; w++ )
        {
            const map_edit_way_t& way = s->ways[ w ];
            const bool            mine = w == mapTool.way;
            const float           width = mine ? 3.0f : 1.5f;

            screen.Outline( draw, way.ends[ 0 ], COLOR_WAY, width );
            screen.Outline( draw, way.ends[ 1 ], COLOR_WAY, width );
            for( int i = 0; i <= way.numpath; i++ )
            {
                screen.Line( draw, PathPoint( way, i ), PathPoint( way, i + 1 ), COLOR_WAY, width );
            }
            for( int i = 0; i <= way.numpath; i++ )
            {
                const float *a = PathPoint( way, i ), *b = PathPoint( way, i + 1 );
                const float  middle[ 3 ] = { ( a[ 0 ] + b[ 0 ] ) * 0.5f, ( a[ 1 ] + b[ 1 ] ) * 0.5f, ( a[ 2 ] + b[ 2 ] ) * 0.5f };
                ImVec2       at;
                if( DistanceTo( middle, eye ) < 6000.0f && screen.Point( middle, at ) )
                {
                    const bool  aim = mapTool.handle.way == w && mapTool.handle.add && mapTool.handle.point == i;
                    const float r   = aim ? 9.0f : 6.0f;
                    draw->AddCircleFilled( at, r, COLOR_SHADE );
                    draw->AddLine( { at.x - r + 2, at.y }, { at.x + r - 2, at.y }, aim ? COLOR_AIM : COLOR_WAY, 2.0f );
                    draw->AddLine( { at.x, at.y - r + 2 }, { at.x, at.y + r - 2 }, aim ? COLOR_AIM : COLOR_WAY, 2.0f );
                }
            }
            for( int i = 0; i < way.numpath; i++ )
            {
                ImVec2 at;
                if( screen.Point( way.path[ i ], at ) )
                {
                    const bool aim = ( mapTool.handle.way == w && !mapTool.handle.add && mapTool.handle.point == i ) || ( mine && mapTool.point == i );
                    draw->AddRectFilled( { at.x - 7, at.y - 7 }, { at.x + 7, at.y + 7 }, COLOR_SHADE );
                    draw->AddRectFilled( { at.x - 5, at.y - 5 }, { at.x + 5, at.y + 5 }, aim ? COLOR_AIM : COLOR_WAY );
                }
            }
        }
        const bool selected = mapTool.way >= 0 && mapTool.way < s->numways && mapTool.point >= 0 && mapTool.point < s->ways[ mapTool.way ].numpath;
        if( selected )
        {
            const map_edit_way_t& way = s->ways[ mapTool.way ];
            float                 to[ 3 ];
            const bool moves = MapGizmo( drawInfo, mapTool.dragging ? mapTool.dragAt : way.path[ mapTool.point ], to );
            if( moves && ( !mapTool.dragging || !std::equal( to, to + 3, mapTool.dragAt ) ) )
            {
                std::copy_n( to, 3, mapTool.dragAt );
                MapCommand( "way %d point %d %.4f %.4f %.4f", mapTool.way, mapTool.point, to[ 0 ], to[ 1 ], to[ 2 ] );
            }
            if( !moves && mapTool.dragging )
            {
                MapCommand( "done \"moving a point\"" );
            }
            mapTool.dragging = moves;
        }

        const bool free = !io.WantCaptureMouse && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing();
        if( s->chosen )
        {
            screen.Outline( draw, *s->chosen, COLOR_CHOSEN, 4.0f );
        }
        if( s->hover && free && !mapTool.takeTexture && mapTool.handle.way < 0 )
        {
            screen.Outline( draw, *s->hover, COLOR_AIM, 3.0f );
            if( s->chosen )
            {
                screen.Line( draw, s->chosen->center, s->hover->center, COLOR_AIM, 1.5f );
            }
        }
        if( mapTool.takeTexture )
        {
            text = std::string( "Click a wall to take its texture: " ) + ( s->aimtexture ? s->aimtexture : "" );
            hint = text.c_str();
        }
        else if( free && mapTool.handle.way >= 0 )
        {
            hint = mapTool.handle.add ? "Click to put a point here, for a bend" : "Click this point, then pull its arrows";
        }
        else if( s->chosen )
        {
            hint = s->hover ? "Click to connect the two" : "Now point at the second opening. Tab: fly there. Esc: start over";
        }
        else
        {
            hint = s->hover ? "Click to start a tunnel at this opening" : "Point at an opening, or at the wall that closes a corridor";
        }
    }
    else if( mapTool.mode == MapTool::Things )
    {
        DrawThingsOverlay( drawInfo, *s, text );
        hint = text.c_str();
    }
    else
    {
        mapTool.aimHole = -1;
        float best = 20.0f;
        for( int i = 0; i < s->numholes; i++ )
        {
            const map_edit_outline_t& h = s->holes[ i ];
            const bool                mine = i == mapTool.hole;
            ImVec2                    at;
            screen.Outline( draw, h, mine ? COLOR_AIM : COLOR_HOLE, mine ? 4.0f : 2.5f );
            if( screen.Point( h.center, at ) )
            {
                draw->AddCircleFilled( at, 8.0f, COLOR_SHADE );
                draw->AddCircle( at, 6.0f, mine ? COLOR_AIM : COLOR_HOLE, 0, 2.0f );
                const float away = std::hypot( at.x - mouseX, at.y - mouseY );
                if( away < best && !io.WantCaptureMouse )
                {
                    best            = away;
                    mapTool.aimHole = i;
                }
            }
        }
        for( int i = 0; i < s->numpatches; i++ )
        {
            if( DistanceTo( s->patches[ i ].center, eye ) < 4000.0f )
            {
                screen.Outline( draw, s->patches[ i ], COLOR_CHOSEN, 1.5f );
            }
        }
        hint = !s->searched ? "Press Search in the window" : s->numholes ? "Red: holes. Green: closed ones" : "No holes left. Green: closed ones";
    }

    if( hint[ 0 ] )
    {
        const ImVec2 size = ImGui::CalcTextSize( hint );
        const float  x    = ( sceneRect[ 0 ] + std::min( sceneRect[ 2 ], io.DisplaySize.x ) - size.x ) * 0.5f;
        const float  y    = std::max( sceneRect[ 1 ], ImGui::GetFrameHeight() ) + 12.0f;
        draw->AddRectFilled( { x - 12, y - 6 }, { x + size.x + 12, y + size.y + 6 }, IM_COL32( 0, 0, 0, 190 ), 6.0f );
        draw->AddText( { x, y }, IM_COL32_WHITE, hint );
    }
}

void RTGL1::LiveEditor::DrawMapPanel()
{
    const map_edit_state_t* s = MapState();
    if( !s )
    {
        ImGui::TextWrapped( "Only maps from Blender can be changed here: maps with a world.glb. An original map becomes one with\n"
                            "python tools/bsp-to-glb.py <map>" );
        return;
    }
    if( s->kind == 1 )
    {
        ImGui::TextWrapped( "%s comes from Blender. To change it here, the game keeps a copy of it and writes down what you change. "
                            "The original file is not touched.", currentMap.c_str() );
        if( ImGui::Button( "Make it editable", ImVec2( -FLT_MIN, 0 ) ) )
        {
            MapCommand( "create" );
        }
        Tip( "The map starts again for this, once" );
        return;
    }

    if( s->messages != mapTool.messages )
    {
        if( mapTool.messages >= 0 && s->messages > 0 )
        {
            mapTool.message = s->message;
        }
        mapTool.messages = s->messages;
    }

    const auto use = [ & ]( MapTool::Mode which ) {
        if( s->chosen || s->ghost || mapTool.taking )
        {
            MapCommand( "cancel" );
        }
        if( s->object )
        {
            MapCommand( "object none" );
        }
        mapTool.taking      = false;
        mapTool.mode        = which;
        mapTool.takeTexture = false;
        mapTool.lastSerial  = -1;
        mapTool.prop        = -1;
    };

    // what one always needs, in one line. The rest is behind "More"
    bool add = false;
    {
        ImGui::BeginDisabled( !s->undo );
        if( ImGui::Button( "Undo" ) )
        {
            MapCommand( "undo" );
        }
        ImGui::EndDisabled();
        Tip( s->undo ? ( std::string( s->undo ) + "   Ctrl+Z" ).c_str() : "Ctrl+Z" );
        ImGui::SameLine();
        ImGui::BeginDisabled( !s->redo );
        if( ImGui::Button( "Redo" ) )
        {
            MapCommand( "redo" );
        }
        ImGui::EndDisabled();
        Tip( s->redo ? ( std::string( s->redo ) + "   Ctrl+Y" ).c_str() : "Ctrl+Y" );

        char label[ 32 ];
        std::snprintf( label, sizeof( label ), "Steps of %d", mapTool.snap );
        ImGui::SameLine();
        ImGui::SetNextItemWidth( ImGui::CalcTextSize( "Steps of 64" ).x + ImGui::GetFrameHeight() * 1.5f );
        if( ImGui::BeginCombo( "##steps", label ) )
        {
            for( int step : { 1, 4, 8, 16, 64 } )
            {
                std::snprintf( label, sizeof( label ), "%d units", step );
                if( ImGui::Selectable( label, mapTool.snap == step ) )
                {
                    mapTool.snap = step;
                }
            }
            ImGui::EndCombo();
        }
        Tip( "How far things jump when you pull them. With Shift: 1 unit" );

        const float wide = ImGui::CalcTextSize( "More" ).x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SameLine( std::max( ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - wide ) );
        if( ImGui::Button( "More" ) )
        {
            ImGui::OpenPopup( "##more" );
        }
        if( ImGui::BeginPopup( "##more" ) )
        {
            add = ImGui::MenuItem( "Add your own model (.glb)" );
            if( ImGui::MenuItem( "Save something of the map into the library" ) )
            {
                use( MapTool::Things );
                mapTool.taking = true;
            }
            if( ImGui::BeginMenu( "What you changed", s->numchanges > 0 ) )
            {
                for( int i = 0; i < s->numchanges; i++ )
                {
                    // removed ones can not be clicked in the map any more
                    const map_edit_object_t& o = s->changes[ i ];
                    if( ImGui::MenuItem( ( std::string( o.name ) + ( o.gone ? " (removed)" : "" ) + "##" + std::to_string( o.number ) ).c_str() ) )
                    {
                        use( MapTool::Things );
                        MapCommand( "object select %d", o.number );
                    }
                }
                ImGui::EndMenu();
            }
            if( ImGui::MenuItem( "Make the real light now", nullptr, false, s->changed != 0 ) )
            {
                MapCommand( "finish" );
            }
            Tip( "While you change things, the light is only a preview. This makes the real one in the background, and finds out what is "
                 "visible from where. It also happens when the map is started the next time" );
            ImGui::Separator();
            ImGui::TextDisabled( "Whole maps" );
            if( ImGui::MenuItem( "Move an area", nullptr, mapTool.mode == MapTool::Move ) )
            {
                use( MapTool::Move );
            }
            if( ImGui::MenuItem( "Connect two openings", nullptr, mapTool.mode == MapTool::Connect ) )
            {
                use( MapTool::Connect );
            }
            if( ImGui::MenuItem( "Close holes", nullptr, mapTool.mode == MapTool::Holes ) )
            {
                use( MapTool::Holes );
            }
            ImGui::EndPopup();
        }
    }
    ImGui::Separator();
    if( add )
    {
        mapTool.mode = MapTool::Things;
    }

    // below: one line that says how things are
    const float below = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2;
    ImGui::BeginChild( "##tool", ImVec2( 0, std::max( 200.0f, ImGui::GetContentRegionAvail().y - below ) ), false );
    if( mapTool.mode != MapTool::Things )
    {
        const bool back = ImGui::Button( "Back" );
        ImGui::SameLine();
        Headline( mapTool.mode == MapTool::Move ? "Move an area" : mapTool.mode == MapTool::Connect ? "Connect two openings" : "Close holes" );
        ImGui::Spacing();
        if( back )
        {
            use( MapTool::Things );
        }
    }

    if( mapTool.mode == MapTool::Things )
    {
        DrawThingsPanel( *s, add );
    }
    else if( mapTool.mode == MapTool::Move )
    {
        if( ImGui::BeginListBox( "##zones", ImVec2( -FLT_MIN, ImGui::GetTextLineHeightWithSpacing() * std::clamp( s->numzones, 3, 12 ) + 8 ) ) )
        {
            for( int i = 0; i < s->numzones; i++ )
            {
                if( ImGui::Selectable( s->zones[ i ].name, i == mapTool.zone ) )
                {
                    mapTool.zone = i;
                    for( int k = 0; k < 3; k++ )
                    {
                        // where one looks, or its middle
                        mapTool.grab[ k ] = ( s->aimzone == i ? s->aim[ k ] : ( s->zones[ i ].mins[ k ] + s->zones[ i ].maxs[ k ] ) * 0.5f ) - s->zones[ i ].offset[ k ];
                    }
                }
            }
            ImGui::EndListBox();
        }
        if( mapTool.zone >= 0 && mapTool.zone < s->numzones )
        {
            const map_edit_zone_t& z = s->zones[ mapTool.zone ];
            float                  offset[ 3 ] = { z.offset[ 0 ], z.offset[ 1 ], z.offset[ 2 ] };
            ImGui::TextUnformatted( "Moved by, in units" );
            ImGui::SetNextItemWidth( -FLT_MIN );
            if( ImGui::DragFloat3( "##offset", offset, float( mapTool.snap ) * 0.25f, 0, 0, "%.0f" ) )
            {
                MapCommand( "zone %d %.4f %.4f %.4f", mapTool.zone, offset[ 0 ], offset[ 1 ], offset[ 2 ] );
            }
            if( ImGui::IsItemDeactivatedAfterEdit() )
            {
                MapCommand( "done \"moving %s\"", z.name );
            }
            if( ImGui::Button( "Go there" ) )
            {
                MapCommand( "go %.1f %.1f %.1f", ( z.mins[ 0 ] + z.maxs[ 0 ] ) * 0.5f, ( z.mins[ 1 ] + z.maxs[ 1 ] ) * 0.5f, ( z.mins[ 2 ] + z.maxs[ 2 ] ) * 0.5f );
            }
            ImGui::SameLine();
            ImGui::BeginDisabled( z.offset[ 0 ] == 0 && z.offset[ 1 ] == 0 && z.offset[ 2 ] == 0 );
            if( ImGui::Button( "Back to where it was in Blender" ) )
            {
                MapCommand( "zone %d 0 0 0", mapTool.zone );
                MapCommand( "done \"moving %s back\"", z.name );
            }
            ImGui::EndDisabled();
        }
    }
    else if( mapTool.mode == MapTool::Connect )
    {
        ImGui::TextWrapped( "Click an opening, then the other one. A wall that closes a corridor is opened for it." );
        if( s->numways )
        {
            if( ImGui::BeginListBox( "##ways", ImVec2( -FLT_MIN, ImGui::GetTextLineHeightWithSpacing() * std::clamp( s->numways, 3, 8 ) + 8 ) ) )
            {
                for( int i = 0; i < s->numways; i++ )
                {
                    char label[ 128 ];
                    std::snprintf( label, sizeof( label ), "%d: %s to %s%s", i + 1, s->ways[ i ].ends[ 0 ].zone ? s->ways[ i ].ends[ 0 ].zone : "?",
                                   s->ways[ i ].ends[ 1 ].zone ? s->ways[ i ].ends[ 1 ].zone : "?", s->ways[ i ].water ? ", water" : "" );
                    if( ImGui::Selectable( label, i == mapTool.way ) )
                    {
                        mapTool.way   = i;
                        mapTool.point = -1;
                    }
                }
                ImGui::EndListBox();
            }
        }
        if( mapTool.way >= 0 && mapTool.way < s->numways )
        {
            const map_edit_way_t& way = s->ways[ mapTool.way ];
            const int             w   = mapTool.way;
            ImGui::TextWrapped( "Click a + on its line to make a bend, then pull the point." );

            bool water = way.water != 0;
            if( ImGui::Checkbox( "Water in it", &water ) )
            {
                MapCommand( "way %d water %d", w, water ? 1 : 0 );
            }
            if( way.water )
            {
                float level = way.level;
                ImGui::SameLine();
                ImGui::SetNextItemWidth( -FLT_MIN );
                if( ImGui::DragFloat( "##level", &level, 1.0f, 0, 0, "up to %.0f" ) )
                {
                    MapCommand( "way %d level %.2f", w, level );
                }
                if( ImGui::IsItemDeactivatedAfterEdit() )
                {
                    MapCommand( "done \"height of the water\"" );
                }
            }

            ImGui::TextUnformatted( "Walls like" );
            const char* names[] = { "the first opening", "the second", "half and half" };
            for( int i = 0; i < 3; i++ )
            {
                ImGui::SameLine();
                if( ImGui::RadioButton( names[ i ], way.walls == i ) )
                {
                    MapCommand( "way %d walls %d", w, i );
                }
            }
            if( ImGui::Button( mapTool.takeTexture ? "Click a wall now" : "Take the texture of another wall" ) )
            {
                mapTool.takeTexture = !mapTool.takeTexture;
                mapTool.lastSerial  = -1;
            }
            if( way.walls == 3 )
            {
                ImGui::SameLine();
                ImGui::TextDisabled( "%s", way.texture );
            }

            if( ImGui::Button( "Go there" ) )
            {
                const map_edit_outline_t& e = way.ends[ 0 ];
                MapCommand( "go %.1f %.1f %.1f %.1f %.1f %.1f", e.center[ 0 ] + e.normal[ 0 ] * 96, e.center[ 1 ] + e.normal[ 1 ] * 96, e.center[ 2 ] + e.normal[ 2 ] * 96,
                            e.center[ 0 ], e.center[ 1 ], e.center[ 2 ] );
            }
            ImGui::SameLine();
            ImGui::BeginDisabled( way.numpath == 0 );
            if( ImGui::Button( "Make it straight" ) )
            {
                MapCommand( "way %d straight", w );
                mapTool.point = -1;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if( ImGui::Button( "Remove the tunnel" ) )
            {
                MapCommand( "way %d delete", w );
                mapTool.way = mapTool.point = -1;
            }
            Tip( "The walls that were opened for it are closed again. Del does it, too: with a point selected, only that point" );
        }
    }
    else
    {
        if( ImGui::Button( "Search the whole map", ImVec2( -FLT_MIN, 0 ) ) )
        {
            MapCommand( "holes" );
            mapTool.hole = -1;
        }
        if( s->numholes )
        {
            if( ImGui::Button( "Close all", ImVec2( -FLT_MIN, 0 ) ) )
            {
                MapCommand( "close all" );
                MapCommand( "holes" );
            }
            Tip( "Look at the large ones first: they may be openings that you want to connect" );
        }
        if( ImGui::BeginChild( "##holes", ImVec2( 0, ImGui::GetTextLineHeightWithSpacing() * 14 ), true ) )
        {
            for( int i = 0; i < s->numholes; i++ )
            {
                const map_edit_outline_t& h = s->holes[ i ];
                char                      label[ 128 ];
                ImGui::PushID( i );
                if( ImGui::SmallButton( "Close" ) )
                {
                    MapCommand( "close %d", i );
                    mapTool.hole = -1;
                }
                ImGui::SameLine();
                std::snprintf( label, sizeof( label ), "%.0f units, %s%s", h.size, h.zone ? h.zone : "", h.water ? ", water" : "" );
                if( ImGui::Selectable( label, i == mapTool.hole ) )
                {
                    const float away = std::clamp( h.size, 48.0f, 512.0f );
                    mapTool.hole     = i;
                    MapCommand( "go %.1f %.1f %.1f %.1f %.1f %.1f", h.center[ 0 ] + h.normal[ 0 ] * away, h.center[ 1 ] + h.normal[ 1 ] * away,
                                h.center[ 2 ] + h.normal[ 2 ] * away, h.center[ 0 ], h.center[ 1 ], h.center[ 2 ] );
                }
                Tip( "Go and look at it" );
                ImGui::PopID();
            }
            if( s->numpatches && ImGui::TreeNode( "closed", "%d closed", s->numpatches ) )
            {
                for( int i = 0; i < s->numpatches; i++ )
                {
                    ImGui::PushID( 1000 + i );
                    if( ImGui::SmallButton( "Open again" ) )
                    {
                        MapCommand( "open %d", i );
                    }
                    ImGui::SameLine();
                    ImGui::Text( "%.0f units, %s%s", s->patches[ i ].size, s->patches[ i ].zone ? s->patches[ i ].zone : "", s->patches[ i ].water ? ", water" : "" );
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
        }
        ImGui::EndChild();
    }

    ImGui::EndChild();
    ImGui::Separator();
    if( !mapTool.message.empty() )
    {
        ImGui::TextUnformatted( mapTool.message.c_str() );
        Tip( mapTool.message.c_str() );
    }
    else
    {
        ImGui::TextDisabled( s->changed ? "Saved. The light is a preview, the real one is made at the next start" : "Saved" );
    }
}

void RTGL1::LiveEditor::ThingKeys( const map_edit_state_s& s )
{
    const ImGuiIO& io = ImGui::GetIO();
    if( io.WantTextInput || ImGui::IsAnyItemActive() || ImGuizmo::IsUsing() || ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) )
    {
        return;
    }
    const bool selected = mapTool.prop >= 0 && mapTool.prop < s.numprops;
    if( !io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_R, false ) )
    {
        const int turn = io.KeyShift ? 15 : 90;
        if( s.ghost )
        {
            MapCommand( "turn %d", turn );
        }
        else if( selected )
        {
            MapCommand( "prop %d turn %d", mapTool.prop, turn );
        }
        else if( s.object )
        {
            MapCommand( "object turn %.4f %.4f %.4f", s.object->turn[ 0 ], s.object->turn[ 1 ] + turn, s.object->turn[ 2 ] );
            MapCommand( "done \"turning %s\"", s.object->name );
        }
    }
    if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_D, false ) && !selected && s.object && !s.ghost )
    {
        MapCommand( "object copy" );
    }
    if( io.KeyCtrl && ImGui::IsKeyPressed( ImGuiKey_D, false ) && selected && !s.ghost )
    {
        MapCommand( "prop %d copy", mapTool.prop );
        mapTool.prop = -1;
    }
}

void RTGL1::LiveEditor::DrawThingsOverlay( const RgDrawFrameInfo& drawInfo, const map_edit_state_s& s, std::string& hint )
{
    const ImGuiIO& io   = ImGui::GetIO();
    ImDrawList*    draw = ImGui::GetBackgroundDrawList();
    const Screen   screen( drawInfo );

    if( mapTool.taking )
    {
        if( s.taken )
        {
            Box( screen, draw, s.takenmins, s.takenmaxs, COLOR_CHOSEN, 3.0f );
        }
        hint = s.taken ? "Shift+click adds more to it. Then press Save in the window. Esc: stop" : "Click something of the map that you want to use again. Esc: stop";
        return;
    }
    mapTool.prop = s.ghost ? -1 : std::min( mapTool.prop, s.numprops - 1 );
    if( s.ghost )
    {
        hint = s.ghostshown ? "Click to put it here. R: turn, Shift+R: turn a little. Esc: stop" : "Point at a floor, a wall or a ceiling";
        return;
    }
    const bool free = !io.WantCaptureMouse && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing();
    if( free && s.pointed && ( !s.object || s.object->number != s.pointed->number ) )
    {
        Box( screen, draw, s.pointed->corners, COLOR_WAY, 1.5f );
        hint = std::string( "Click to select: " ) + s.pointed->name;
    }
    else if( free && s.aimprop >= 0 && s.aimprop < s.numprops && s.aimprop != mapTool.prop )
    {
        Box( screen, draw, s.props[ s.aimprop ].corners, COLOR_WAY, 1.5f );
        hint = "Click to select this " + Title( s.props[ s.aimprop ].asset );
    }
    else
    {
        hint = "Click an object to move it, or choose something new in the window";
    }
    if( mapTool.prop < 0 )
    {
        if( s.object )
        {
            for( int i = 0; i < s.numothers; i++ )
            {
                Box( screen, draw, s.others[ i ].corners, COLOR_CHOSEN, 1.5f );
            }
            Box( screen, draw, s.object->corners, COLOR_AIM, 2.5f );
            if( hint.rfind( "Click to", 0 ) != 0 )
            {
                hint = "Arrows move it, rings turn it. Shift: small steps. Shift+click: select more. Del: remove. Esc: none";
            }
            ObjectGizmo( drawInfo, s );
        }
        return;
    }
    const map_edit_prop_t& p = s.props[ mapTool.prop ];
    Box( screen, draw, p.corners, COLOR_AIM, 2.5f );
    if( hint[ 0 ] != 'C' || s.aimprop < 0 || s.aimprop == mapTool.prop )
    {
        hint = "Pull an arrow to move it. R: turn, Ctrl+D: copy, Del: delete. Esc: none";
    }
    float      to[ 3 ];
    const bool moves = MapGizmo( drawInfo, mapTool.dragging ? mapTool.dragAt : p.origin, to );
    if( moves && ( !mapTool.dragging || !std::equal( to, to + 3, mapTool.dragAt ) ) )
    {
        std::copy_n( to, 3, mapTool.dragAt );
        MapCommand( "prop %d move %.4f %.4f %.4f", mapTool.prop, to[ 0 ], to[ 1 ], to[ 2 ] );
    }
    if( !moves && mapTool.dragging )
    {
        MapCommand( "done \"moving %s\"", Title( p.asset ).c_str() );
    }
    mapTool.dragging = moves;
}

void RTGL1::LiveEditor::EnsureThingPictures( uint32_t frameIndex, VkCommandBuffer materialCmd, TextureManager& textures )
{
    const map_edit_state_t* s = IsMapToolActive() && mapTool.mode == MapTool::Things ? MapState() : nullptr;
    if( !s || !s->pictures || mapTool.pictures.empty() || mapTool.pictures == mapTool.oldPictures )
    {
        return;
    }
    const RgOriginalTextureInfo info = {
        .pTextureName = mapTool.pictures.c_str(),
        .pPixels      = s->pictures,
        .size         = { uint32_t( s->pictureswidth ), uint32_t( s->picturesheight ) },
        .filter       = RG_SAMPLER_FILTER_LINEAR,
        .addressModeU = RG_SAMPLER_ADDRESS_MODE_CLAMP,
        .addressModeV = RG_SAMPLER_ADDRESS_MODE_CLAMP,
    };
    if( !mapTool.oldPictures.empty() )
    {
        textures.TryDestroyMaterial( frameIndex, mapTool.oldPictures.c_str() );
    }
    textures.TryCreateMaterial( materialCmd, frameIndex, info, overrideFolder );
    mapTool.oldPictures = mapTool.pictures;
}

void RTGL1::LiveEditor::DrawThingsPanel( const map_edit_state_s& s, bool add )
{
    // one thing at a time: what is selected, or the library
    if( !s.ghost && !mapTool.taking && !add && !ImGui::IsPopupOpen( "Add a .glb" ) )
    {
        const bool mine = mapTool.prop >= 0 && mapTool.prop < s.numprops;
        if( mine || s.object )
        {
            if( mine )
            {
                DrawThingSettings( s );
            }
            else
            {
                DrawObjectSettings( s );
            }
            ImGui::Dummy( ImVec2( 0, ImGui::GetFrameHeight() * 0.5f ) );
            if( RowButton( "Place something new", 1, 0, "Esc: select nothing" ) )
            {
                mapTool.prop = -1;
                if( s.object )
                {
                    MapCommand( "object none" );
                }
            }
            return;
        }
    }
    if( !s.scanned )
    {
        if( mapTool.asked != s.serial )
        {
            MapCommand( "assets quiet" );
            mapTool.asked = s.serial;
        }
        return;
    }
    if( !s.numassets )
    {
        ImGui::TextWrapped( "The folder HungerRedux/assets is empty. python tools/assets.py make fills it with things of the original maps." );
    }
    mapTool.pictures = "__rt_editor_things_" + std::to_string( s.picturesserial );

    std::set< std::string > categories( std::begin( CATEGORIES ), std::end( CATEGORIES ) );
    for( int i = 0; i < s.numassets; i++ )
    {
        categories.insert( std::string( s.assets[ i ].name, std::strcspn( s.assets[ i ].name, "/" ) ) );
    }
    DrawNewThing( s, add );
    if( mapTool.taking )
    {
        return;
    }
    ImGui::SetNextItemWidth( -FLT_MIN );
    ImGui::InputTextWithHint( "##search", "Search the library", mapTool.search, sizeof( mapTool.search ) );
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float       right = ImGui::GetWindowContentRegionMax().x;
        float             x     = ImGui::GetCursorPosX();
        const float       left  = x;
        const auto        chip  = [ & ]( const std::string& name, const std::string& title ) {
            const float wide = ImGui::CalcTextSize( title.c_str() ).x + style.FramePadding.x * 2;
            if( x > left && x + wide <= right )
            {
                ImGui::SameLine( x );
            }
            else
            {
                x = left;
            }
            x += wide + 4.0f;
            const bool on = mapTool.category == name;
            ImGui::PushStyleColor( ImGuiCol_Button, on ? style.Colors[ ImGuiCol_ButtonActive ] : ImVec4( 0, 0, 0, 0 ) );
            ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 9.0f );
            if( ImGui::SmallButton( ( title + "##category" ).c_str() ) )
            {
                mapTool.category = name;
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        };
        chip( "", "all" );
        for( const std::string& name : categories )
        {
            chip( name, Category( name ) );
        }
    }

    // every word has to be in the name
    std::vector< int >         shown;
    std::vector< std::string > words;
    for( const char* p = mapTool.search; *p; )
    {
        const size_t length = std::strcspn( p, " " );
        if( length )
        {
            std::string word( p, length );
            std::transform( word.begin(), word.end(), word.begin(), []( unsigned char c ) { return char( std::tolower( c ) ); } );
            words.push_back( word );
        }
        p += length + ( p[ length ] ? 1 : 0 );
    }
    for( int i = 0; i < s.numassets; i++ )
    {
        const std::string name = s.assets[ i ].name;
        if( ( mapTool.category.empty() || name.rfind( mapTool.category + "/", 0 ) == 0 ) &&
            std::all_of( words.begin(), words.end(), [ & ]( const std::string& w ) { return name.find( w ) != std::string::npos; } ) )
        {
            shown.push_back( i );
        }
    }
    std::sort( shown.begin(), shown.end(), [ & ]( int a, int b ) { return std::strcmp( s.assets[ a ].name, s.assets[ b ].name ) < 0; } );

    // room for what is at the mouse, or the pictures would jump when one is clicked
    const float below = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetStyle().ItemSpacing.y;
    if( ImGui::BeginChild( "##things", ImVec2( 0, std::max( 180.0f, ImGui::GetContentRegionAvail().y - below ) ), false ) )
    {
        const float  gap     = 4.0f, wide = ImGui::GetContentRegionAvail().x + gap;
        const int    columns = std::max( 1, int( wide / ( 92.0f + gap ) ) );
        const float  size    = std::floor( wide / columns ) - gap;
        const ImVec2 cell( float( s.picture ) / s.pictureswidth, float( s.picture ) / std::max( 1, s.picturesheight ) );
        const int    rows = ( int( shown.size() ) + columns - 1 ) / columns;
        const float  text = ImGui::GetTextLineHeight() + 4.0f; // its name below the picture

        ImGuiListClipper clipper;
        clipper.Begin( rows, size + text + gap );
        while( clipper.Step() )
        {
            for( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ )
            {
                const ImVec2 start = ImGui::GetCursorScreenPos();
                for( int c = 0; c < columns && row * columns + c < int( shown.size() ); c++ )
                {
                    const map_edit_asset_t& a = s.assets[ shown[ row * columns + c ] ];
                    const ImVec2            at( start.x + c * ( size + gap ), start.y ), end( at.x + size, at.y + size );
                    const ImVec2            uv( ( a.cell % s.columns ) * cell.x, ( a.cell / s.columns ) * cell.y );

                    ImGui::SetCursorScreenPos( at );
                    ImGui::PushID( a.name );
                    const bool pressed = ImGui::InvisibleButton( "##thing", ImVec2( size, size + text ) );
                    const bool hovered = ImGui::IsItemHovered();
                    ImGui::PopID();
                    const bool        held  = s.ghost && !std::strcmp( s.ghost, a.name );
                    ImDrawList*       draw  = ImGui::GetWindowDrawList();
                    const std::string title = Title( a.name );
                    draw->AddImageRounded( ImTextureID( mapTool.pictures.c_str() ), at, end, uv, ImVec2( uv.x + cell.x, uv.y + cell.y ), IM_COL32_WHITE, 5.0f );
                    if( hovered || held )
                    {
                        draw->AddRect( at, end, held ? COLOR_CHOSEN : COLOR_AIM, 5.0f, 0, 2.0f );
                    }
                    const float room = ImGui::CalcTextSize( title.c_str() ).x;
                    draw->PushClipRect( { at.x, end.y }, { end.x, end.y + text }, true );
                    draw->AddText( { at.x + std::max( 0.0f, ( size - room ) * 0.5f ), end.y + 1.0f }, ImGui::GetColorU32( hovered || held ? ImGuiCol_Text : ImGuiCol_TextDisabled ), title.c_str() );
                    draw->PopClipRect();
                    if( hovered )
                    {
                        const char* what = WhatIs( a.classname );
                        ImGui::SetTooltip( "%s\n%.0f x %.0f x %.0f units%s%s%s", title.c_str(), a.size[ 0 ], a.size[ 1 ], a.size[ 2 ], what[ 0 ] ? "\n" : "", what, a.lights ? "\nwith light" : "" );
                    }
                    if( pressed )
                    {
                        mapTool.taking     = false;
                        mapTool.prop       = -1;
                        mapTool.lastSerial = -1;
                        MapCommand( "place \"%s\"", a.name );
                    }
                }
                ImGui::SetCursorScreenPos( start );
                ImGui::Dummy( ImVec2( size, size + text + gap - ImGui::GetStyle().ItemSpacing.y ) );
            }
        }
        if( shown.empty() )
        {
            ImGui::TextDisabled( "Nothing with this name" );
        }
    }
    ImGui::EndChild();

    ImGui::Separator();
    if( !s.ghost )
    {
        ImGui::TextDisabled( "%d things", int( shown.size() ) );
        ImGui::TextDisabled( "Click one, then click in the map" );
        return;
    }
    ImGui::Text( "At the mouse: %s", Title( s.ghost ).c_str() );
    const int turns[] = { -90, -15, 15, 90 };
    for( int i = 0; i < 4; i++ )
    {
        char label[ 32 ];
        std::snprintf( label, sizeof( label ), "%+d##ghost", turns[ i ] );
        if( RowButton( label, 5, i, "Turn it. R: a quarter, Shift+R: a little" ) )
        {
            MapCommand( "turn %d", turns[ i ] );
        }
    }
    if( RowButton( "Stop", 5, 4, "Esc" ) )
    {
        MapCommand( "cancel" );
    }
}

void RTGL1::LiveEditor::DrawObjectSettings( const map_edit_state_s& s )
{
    const map_edit_object_t& o    = *s.object;
    const char*              what = WhatIs( o.classname );

    Headline( s.numothers ? ( std::string( o.name ) + " and " + std::to_string( s.numothers ) + " more" ).c_str() : o.name );
    ImGui::TextDisabled( "%s%s%s%s", o.zone, what[ 0 ] ? ", " : "", what, o.gone ? ", removed" : o.changed ? ", changed" : "" );
    ImGui::Spacing();
    if( !o.gone )
    {
        float shift[ 3 ] = { o.shift[ 0 ], o.shift[ 1 ], o.shift[ 2 ] };
        float turn[ 3 ]  = { o.turn[ 0 ], o.turn[ 1 ], o.turn[ 2 ] };
        Label( "Moved" );
        ImGui::SetNextItemWidth( -FLT_MIN );
        if( ImGui::InputFloat3( "##moved", shift, "%.1f" ) && ImGui::IsItemDeactivatedAfterEdit() )
        {
            MapCommand( "object shift %.4f %.4f %.4f", shift[ 0 ], shift[ 1 ], shift[ 2 ] );
            MapCommand( "done \"moving %s\"", o.name );
        }
        Tip( "East, north, up, in units. A person is 72 units tall" );
        Label( "Turned" );
        ImGui::SetNextItemWidth( -FLT_MIN );
        if( ImGui::InputFloat3( "##turned", turn, "%.1f" ) && ImGui::IsItemDeactivatedAfterEdit() )
        {
            MapCommand( "object turn %.4f %.4f %.4f", turn[ 0 ], turn[ 1 ], turn[ 2 ] );
            MapCommand( "done \"turning %s\"", o.name );
        }
        Tip( "Forward, around, to the side, in degrees" );
        ImGui::Spacing();
        if( RowButton( "Copy##object", 2, 0, "Ctrl+D. It also becomes a thing of the library" ) )
        {
            MapCommand( "object copy" );
        }
        if( RowButton( "Remove##object", 2, 1, "Del" ) )
        {
            MapCommand( "object delete" );
        }
    }
    if( RowButton( "With what touches it", o.changed ? 2 : 1, 0, "Selects everything small that stands against it, for example a desk with all that is on it. Shift+click does it one by one" ) )
    {
        MapCommand( "object touching" );
    }
    if( o.changed && RowButton( "Put it back", 2, 1, "Where the map had it at first" ) )
    {
        MapCommand( "object reset" );
    }
}

void RTGL1::LiveEditor::DrawThingSettings( const map_edit_state_s& s )
{
    const map_edit_prop_t& p = s.props[ mapTool.prop ];
    const int              n = mapTool.prop;

    const bool  tree = !std::strcmp( p.classname, "th_tree" );
    const char* what = WhatIs( p.classname );
    Headline( Title( p.asset ).c_str() );
    ImGui::TextDisabled( "%s%s%s, placed by you", p.zone >= 0 && p.zone < s.numzones ? s.zones[ p.zone ].name : "in no area", what[ 0 ] ? ", " : "", what );
    ImGui::Spacing();
    if( p.missing )
    {
        ImGui::TextWrapped( "It is not in the folder assets any more, so it is not shown." );
    }
    Label( "Turn" );
    const int turns[] = { -90, -15, 15, 90 };
    for( int i = 0; i < 4; i++ )
    {
        char label[ 32 ];
        std::snprintf( label, sizeof( label ), "%+d##prop", turns[ i ] );
        if( RowButton( label, 4, i ) )
        {
            MapCommand( "prop %d turn %d", n, turns[ i ] );
        }
    }
    ImGui::Spacing();
    if( RowButton( "Move with the mouse", 3, 0 ) )
    {
        MapCommand( "prop %d carry", n );
    }
    if( RowButton( "Copy", 3, 1, "Ctrl+D" ) )
    {
        MapCommand( "prop %d copy", n );
    }
    if( RowButton( "Remove", 3, 2, "Del" ) )
    {
        MapCommand( "prop %d delete", n );
        mapTool.prop = -1;
        return;
    }
    ImGui::Spacing();

    const auto own = Keys( p.keys );
    if( tree )
    {
        const auto number = []( const auto& keys, const char* name, float other ) {
            for( const auto& [ key, value ] : keys )
            {
                other = key == name ? float( std::atof( value.c_str() ) ) : other;
            }
            return other;
        };
        const float usual = std::max( 1.0f, number( Keys( p.assetkeys ), "tall", 400.0f ) );
        float       size  = mapTool.lamp >= 0 ? mapTool.lamp : number( own, "tall", usual ) / usual;
        Label( "Size" );
        ImGui::SetNextItemWidth( -FLT_MIN );
        if( ImGui::SliderFloat( "##size", &size, 0.3f, 3.0f, "x %.2f" ) )
        {
            mapTool.lamp = size;
        }
        if( ImGui::IsItemDeactivatedAfterEdit() )
        {
            MapCommand( "prop %d size %.3f", n, size );
            mapTool.lamp = -1;
        }
        return;
    }
    if( p.lights )
    {
        float lamp = 1.0f;
        for( const auto& [ key, value ] : own )
        {
            if( key == "lamp" )
            {
                lamp = float( std::atof( value.c_str() ) );
            }
        }
        float shown = mapTool.lamp >= 0 ? mapTool.lamp : lamp;
        Label( "Light" );
        ImGui::SetNextItemWidth( -FLT_MIN );
        if( ImGui::SliderFloat( "##lamp", &shown, 0.0f, 5.0f, shown > 0 ? "x %.2f" : "off" ) )
        {
            mapTool.lamp = shown;
        }
        if( ImGui::IsItemDeactivatedAfterEdit() )
        {
            MapCommand( "prop %d key lamp %.3f", n, shown );
            mapTool.lamp = -1;
        }
    }
    if( !std::strcmp( p.classname, "world" ) || p.missing || !ImGui::TreeNode( "Settings of the entity" ) )
    {
        return;
    }
    // those of the asset, with what is different here
    ImGui::TextDisabled( "%s", p.classname );
    auto keys = Keys( p.assetkeys );
    for( const auto& mine : own )
    {
        auto it = std::find_if( keys.begin(), keys.end(), [ & ]( const auto& k ) { return k.first == mine.first; } );
        if( it != keys.end() )
        {
            it->second = mine.second;
        }
        else if( mine.first != "lamp" )
        {
            keys.push_back( mine );
        }
    }
    for( const auto& [ key, value ] : keys )
    {
        char text[ 128 ];
        std::snprintf( text, sizeof( text ), "%s", value.c_str() );
        ImGui::PushID( key.c_str() );
        ImGui::SetNextItemWidth( 180 );
        if( ImGui::InputText( key.c_str(), text, sizeof( text ), ImGuiInputTextFlags_EnterReturnsTrue ) )
        {
            MapCommand( "prop %d key \"%s\" \"%s\"", n, key.c_str(), text );
        }
        ImGui::PopID();
    }
    ImGui::SetNextItemWidth( 120 );
    ImGui::InputTextWithHint( "##key", "targetname", mapTool.key, sizeof( mapTool.key ) );
    ImGui::SameLine();
    ImGui::SetNextItemWidth( 120 );
    ImGui::InputTextWithHint( "##value", "value", mapTool.value, sizeof( mapTool.value ) );
    ImGui::SameLine();
    if( ImGui::Button( "Set" ) && mapTool.key[ 0 ] )
    {
        MapCommand( "prop %d key \"%s\" \"%s\"", n, mapTool.key, mapTool.value );
        mapTool.key[ 0 ] = mapTool.value[ 0 ] = 0;
    }
    ImGui::TextDisabled( "Enter saves a value" );
    ImGui::TreePop();
}

// "Add" and "Save from the map"
void RTGL1::LiveEditor::DrawNewThing( const map_edit_state_s& s, bool add )
{
    const auto details = [ & ] {
        ImGui::SetNextItemWidth( 220 );
        ImGui::InputTextWithHint( "##name", "name", mapTool.name, sizeof( mapTool.name ) );
        ImGui::SetNextItemWidth( 220 );
        if( ImGui::BeginCombo( "##newcategory", mapTool.newCategory.c_str(), ImGuiComboFlags_HeightLarge ) )
        {
            for( const char* c : CATEGORIES )
            {
                if( ImGui::Selectable( c, mapTool.newCategory == c ) )
                {
                    mapTool.newCategory = c;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::TextUnformatted( "It belongs on the" );
        for( int i = 0; i < 3; i++ )
        {
            ImGui::SameLine();
            ImGui::RadioButton( PLACES[ i ], &mapTool.newPlace, i );
        }
    };

    if( add )
    {
        MapCommand( "assets quiet" ); // what is new in the folder
        mapTool.file.clear();
        mapTool.name[ 0 ] = 0;
        ImGui::OpenPopup( "Add a .glb" );
    }
    if( mapTool.taking )
    {
        const bool stop = ImGui::Button( "Back" );
        ImGui::SameLine();
        Headline( "Save into the library" );
        ImGui::TextWrapped( s.taken ? "Shift+click adds more to it." : "Click something in the map. Then you can place it anywhere." );
        ImGui::Spacing();
        if( stop )
        {
            mapTool.taking = false;
            MapCommand( "cancel" );
        }
    }

    if( mapTool.taking && s.taken )
    {
        ImGui::Text( "%d triangles", s.taken );
        details();
        ImGui::BeginDisabled( !mapTool.name[ 0 ] );
        if( ImGui::Button( "Save" ) )
        {
            MapCommand( "save \"%s/%s\" %s", mapTool.newCategory.c_str(), mapTool.name, PLACES[ mapTool.newPlace ] );
            mapTool.taking    = false;
            mapTool.name[ 0 ] = 0;
        }
        ImGui::EndDisabled();
    }

    ImGui::SetNextWindowSize( ImVec2( 460, 0 ) );
    if( !ImGui::BeginPopup( "Add a .glb" ) )
    {
        return;
    }
    ImGui::TextWrapped( "Put your files into HungerRedux/assets/import, or type where one is. Its front looks to -Y in Blender. Lights in it come along." );
    if( ImGui::BeginListBox( "##imports", ImVec2( -FLT_MIN, 140 ) ) )
    {
        for( int i = 0; i < s.numimports; i++ )
        {
            if( ImGui::Selectable( s.imports[ i ], mapTool.file == s.imports[ i ], ImGuiSelectableFlags_DontClosePopups ) )
            {
                mapTool.file      = s.imports[ i ];
                mapTool.path[ 0 ] = 0;
                std::snprintf( mapTool.name, sizeof( mapTool.name ), "%.*s", int( std::strcspn( s.imports[ i ], "." ) ), s.imports[ i ] );
            }
        }
        if( !s.numimports )
        {
            ImGui::TextDisabled( "nothing in assets/import" );
        }
        ImGui::EndListBox();
    }
    ImGui::SetNextItemWidth( -FLT_MIN );
    if( ImGui::InputTextWithHint( "##path", "C:/models/chair.glb", mapTool.path, sizeof( mapTool.path ) ) && mapTool.path[ 0 ] )
    {
        std::string path = mapTool.path;
        path.erase( std::remove( path.begin(), path.end(), '"' ), path.end() );
        std::replace( path.begin(), path.end(), '\\', '/' );
        mapTool.file           = path;
        const std::string last = path.substr( path.rfind( '/' ) + 1 );
        std::snprintf( mapTool.name, sizeof( mapTool.name ), "%s", last.substr( 0, last.rfind( '.' ) ).c_str() );
    }
    details();
    ImGui::BeginDisabled( mapTool.file.empty() || !mapTool.name[ 0 ] );
    if( ImGui::Button( "Add" ) )
    {
        MapCommand( "import \"%s\" \"%s/%s\" %s", mapTool.file.c_str(), mapTool.newCategory.c_str(), mapTool.name, PLACES[ mapTool.newPlace ] );
        mapTool.category = mapTool.newCategory;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
}

// The game takes the picture and the saved game first (cl_report.c), so the box comes some frames later and is not in it
void RTGL1::LiveEditor::DrawBugReport()
{
    if( !bugReport || ++bugReport < 9 )
    {
        return;
    }
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos( { screen.x * 0.5f, screen.y * 0.45f }, ImGuiCond_Always, { 0.5f, 0.5f } );
    ImGui::SetNextWindowSize( { 720.0f, 0.0f } );
    ImGui::Begin( "What is wrong here?", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize );
    if( bugReport == 9 )
    {
        ImGui::SetWindowFocus();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth( -1.0f );
    const bool enter  = ImGui::InputText( "##words", bugWords, sizeof( bugWords ), ImGuiInputTextFlags_EnterReturnsTrue );
    const bool save   = ImGui::Button( "Save the report (Enter)" ) || enter;
    ImGui::SameLine();
    const bool cancel = ImGui::Button( "Cancel (Esc)" ) || ImGui::IsKeyPressed( ImGuiKey_Escape, false );
    ImGui::End();
    if( save )
    {
        std::string words = bugWords;
        std::replace( words.begin(), words.end(), '"', '\'' );
        cvarHost.pfnCommand( cvarHost.pUserData, ( "bug_report_end \"" + words + "\"" ).c_str() );
    }
    else if( cancel )
    {
        cvarHost.pfnCommand( cvarHost.pUserData, "bug_report_cancel" );
    }
    if( save || cancel )
    {
        bugReport = 0;
    }
}
