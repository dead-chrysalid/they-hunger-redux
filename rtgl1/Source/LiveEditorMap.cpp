// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

// The window "Map building": moves areas of a map, connects openings, closes holes. The engine has the map and does the
// work (engine/engine/common/mesh_edit.c). Here is what is seen of it, and what the mouse does.

#include "LiveEditor.h"

#include "DrawFrameInfo.h"
#include "Matrix.h"
#include "Utils.h"
#include "map_edit.h"

#include <imgui.h>
#include "ImGuizmo/ImGuizmo.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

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

bool BigButton( const char* label, bool on, float width )
{
    if( on )
    {
        ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_ButtonActive ) );
    }
    const bool pressed = ImGui::Button( label, ImVec2( width, ImGui::GetFrameHeight() * 1.5f ) );
    if( on )
    {
        ImGui::PopStyleColor();
    }
    return pressed;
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
        MapCommand( "%s %.4f %.4f %.4f %.6f %.6f %.6f", openings ? "hover" : "aim", now[ 0 ], now[ 1 ], now[ 2 ], now[ 3 ], now[ 4 ], now[ 5 ] );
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
    if( mapTool.mode == MapTool::Move )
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
    else if( s->chosen )
    {
        MapCommand( "cancel" );
    }
    else
    {
        mapTool.zone = mapTool.way = mapTool.point = mapTool.hole = -1;
    }
    return true;
}

void RTGL1::LiveEditor::MapDelete()
{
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
            float corners[ 8 ][ 3 ];
            for( int i = 0; i < 8; i++ )
            {
                for( int k = 0; k < 3; k++ )
                {
                    corners[ i ][ k ] = i >> k & 1 ? z.maxs[ k ] : z.mins[ k ];
                }
            }
            for( int i = 0; i < 8; i++ )
            {
                for( int k = 0; k < 3; k++ )
                {
                    if( !( i >> k & 1 ) )
                    {
                        screen.Line( draw, corners[ i ], corners[ i | 1 << k ], COLOR_ZONE, 1.5f );
                    }
                }
            }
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

    const float third = ( ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2 ) / 3;
    const auto  tool  = [ & ]( const char* label, MapTool::Mode which, const char* tip ) {
        if( BigButton( label, mapTool.mode == which, third ) && mapTool.mode != which )
        {
            if( s->chosen )
            {
                MapCommand( "cancel" );
            }
            mapTool.mode        = which;
            mapTool.takeTexture = false;
            mapTool.lastSerial  = -1;
        }
        Tip( tip );
    };
    tool( "Move an area", MapTool::Move, "Move a whole map with everything in it" );
    ImGui::SameLine();
    tool( "Connect", MapTool::Connect, "Make a tunnel between two openings" );
    ImGui::SameLine();
    tool( "Holes", MapTool::Holes, "Find and close holes in walls and water" );

    {
        const float half = ( ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x ) / 2;
        ImGui::BeginDisabled( !s->undo );
        if( ImGui::Button( s->undo ? ( std::string( "Undo: " ) + s->undo + "###mapundo" ).c_str() : "Undo###mapundo", ImVec2( half, 0 ) ) )
        {
            MapCommand( "undo" );
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled( !s->redo );
        if( ImGui::Button( s->redo ? ( std::string( "Redo: " ) + s->redo + "###mapredo" ).c_str() : "Redo###mapredo", ImVec2( half, 0 ) ) )
        {
            MapCommand( "redo" );
        }
        ImGui::EndDisabled();
    }
    ImGui::TextDisabled( "F10: walk from here, and back   Tab: fly   Ctrl+Z, Ctrl+Y" );
    ImGui::Separator();

    const auto snaps = [ & ] {
        ImGui::TextUnformatted( "Steps of" );
        for( int step : { 1, 4, 8, 16, 64 } )
        {
            char label[ 16 ];
            std::snprintf( label, sizeof( label ), "%d##snap", step );
            ImGui::SameLine();
            if( ImGui::RadioButton( label, mapTool.snap == step ) )
            {
                mapTool.snap = step;
            }
        }
    };

    if( mapTool.mode == MapTool::Move )
    {
        snaps();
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
            snaps();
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

    ImGui::Separator();
    if( !mapTool.message.empty() )
    {
        ImGui::TextWrapped( "%s", mapTool.message.c_str() );
    }
    ImGui::BeginDisabled( !s->changed );
    if( ImGui::Button( "Make light and visibility", ImVec2( -FLT_MIN, 0 ) ) )
    {
        MapCommand( "finish" );
    }
    ImGui::EndDisabled();
    Tip( "While you change things, the light is only a preview. This makes the real one in the background. It also happens when the "
         "map is started the next time" );
    ImGui::TextDisabled( s->changed ? "Light: preview. Your changes are saved." : "Light: up to date. Your changes are saved." );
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
