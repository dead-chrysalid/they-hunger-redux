// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "LiveEditor.h"
#include "Const.h"

#include "DrawFrameInfo.h"
#include "GltfImporter.h"
#include "Matrix.h"
#include "Rasterizer.h"
#include "Scene.h"
#include "SceneMeta.h"
#include "TextureManager.h"
#include "TextureMeta.h"
#include "TextureMetaResolve.h"
#include "Utils.h"
#include "Generated/ShaderCommonC.h"

#include <imgui.h>
#include <imgui_internal.h>
#include "ImGuizmo/ImGuizmo.h"

#include "cgltf/cgltf.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <vector>

namespace
{
constexpr const char* EDITOR_FONT_TEXTURE = "__rt_live_editor_font";

struct ImGuiContextScope
{
    ImGuiContext* previous;
    explicit ImGuiContextScope( ImGuiContext* context )
        : previous( ImGui::GetCurrentContext() )
    {
        ImGui::SetCurrentContext( context );
    }
    ~ImGuiContextScope() { ImGui::SetCurrentContext( previous ); }
};

bool TextContainsInsensitive( const char* text, const char* filter )
{
    if( !filter || !filter[ 0 ] )
    {
        return true;
    }
    if( !text )
    {
        return false;
    }

    const size_t filterLength = std::strlen( filter );
    for( const char* start = text; *start; start++ )
    {
        size_t i = 0;
        while( i < filterLength && start[ i ] &&
               std::tolower( static_cast< unsigned char >( start[ i ] ) ) ==
                   std::tolower( static_cast< unsigned char >( filter[ i ] ) ) )
        {
            i++;
        }
        if( i == filterLength )
        {
            return true;
        }
    }
    return false;
}

std::string JsonFloat( float value )
{
    char buffer[ 64 ];
    auto [ end, ec ] = std::to_chars( buffer, std::end( buffer ), value );
    if( ec != std::errc{} )
    {
        return "0";
    }
    return std::string( buffer, end );
}

template< typename T, size_t N >
std::string JsonArray( const std::array< T, N >& values )
{
    std::string result = "[";
    for( size_t i = 0; i < N; i++ )
    {
        if( i )
        {
            result += ", ";
        }
        if constexpr( std::is_floating_point_v< T > )
        {
            result += JsonFloat( values[ i ] );
        }
        else
        {
            result += std::to_string( values[ i ] );
        }
    }
    return result + "]";
}

std::string JsonIndexArray( const std::vector< size_t >& values )
{
    std::string result = "[";
    for( size_t i = 0; i < values.size(); i++ )
    {
        if( i ) result += ", ";
        result += std::to_string( values[ i ] );
    }
    return result + "]";
}

RgFloat3D LightPosition( const RTGL1::GenericLight& light, const RgFloat3D& nodePosition )
{
    return std::visit(
        [ & ]( const auto& value ) -> RgFloat3D {
            using T = std::decay_t< decltype( value ) >;
            if constexpr( std::is_same_v< T, RgSphericalLightUploadInfo > ||
                          std::is_same_v< T, RgSpotLightUploadInfo > )
            {
                return value.position;
            }
            return nodePosition;
        },
        light );
}

RgFloat3D LightDirection( const RTGL1::GenericLight& light )
{
    return std::visit(
        []( const auto& value ) -> RgFloat3D {
            using T = std::decay_t< decltype( value ) >;
            if constexpr( std::is_same_v< T, RgDirectionalLightUploadInfo > ||
                          std::is_same_v< T, RgSpotLightUploadInfo > )
            {
                return value.direction;
            }
            return { 0, 0, -1 };
        },
        light );
}

uint64_t LightId( const RTGL1::GenericLight& light )
{
    return std::visit( []( const auto& value ) { return value.uniqueID; }, light );
}

float& LightIntensity( RTGL1::GenericLight& light )
{
    return std::visit( []( auto& value ) -> float& { return value.intensity; }, light );
}

float LightIntensity( const RTGL1::GenericLight& light )
{
    return std::visit( []( const auto& value ) { return value.intensity; }, light );
}

RgColor4DPacked32& LightColor( RTGL1::GenericLight& light )
{
    return std::visit( []( auto& value ) -> RgColor4DPacked32& { return value.color; }, light );
}

RgColor4DPacked32 LightColor( const RTGL1::GenericLight& light )
{
    return std::visit( []( const auto& value ) { return value.color; }, light );
}

RgLightExtraInfo& LightExtra( RTGL1::GenericLight& light )
{
    return std::visit( []( auto& value ) -> RgLightExtraInfo& { return value.extra; }, light );
}

const RgLightExtraInfo& LightExtra( const RTGL1::GenericLight& light )
{
    return std::visit(
        []( const auto& value ) -> const RgLightExtraInfo& { return value.extra; }, light );
}

const char* LightType( const RTGL1::GenericLight& light )
{
    return std::visit(
        []( const auto& value ) {
            using T = std::decay_t< decltype( value ) >;
            if constexpr( std::is_same_v< T, RgDirectionalLightUploadInfo > )
            {
                return "directional";
            }
            if constexpr( std::is_same_v< T, RgSpotLightUploadInfo > )
            {
                return "spot";
            }
            return "point";
        },
        light );
}

RTGL1::GenericLight MakeLight( int type,
                               uint64_t id,
                               RgFloat3D position,
                               RgFloat3D direction,
                               RgColor4DPacked32 color,
                               float intensity,
                               RgLightExtraInfo extra,
                               float sourceRadius = 0.05f )
{
    if( type == 2 )
    {
        return RgDirectionalLightUploadInfo{
            .uniqueID = id,
            .isExportable = true,
            .extra = extra,
            .color = color,
            .intensity = intensity,
            .direction = direction,
            .angularDiameterDegrees = 0.5f,
        };
    }
    if( type == 1 )
    {
        return RgSpotLightUploadInfo{
            .uniqueID = id,
            .isExportable = true,
            .extra = extra,
            .color = color,
            .intensity = intensity,
            .position = position,
            .direction = direction,
            .radius = sourceRadius,
            .angleOuter = 0.7853982f,
            .angleInner = 0.0f,
        };
    }
    return RgSphericalLightUploadInfo{
        .uniqueID = id,
        .isExportable = true,
        .extra = extra,
        .color = color,
        .intensity = intensity,
        .position = position,
        .radius = sourceRadius,
    };
}

ImGuiKey ToImGuiKey( int scancode )
{
    if( scancode >= 4 && scancode <= 29 )
    {
        return static_cast< ImGuiKey >( ImGuiKey_A + scancode - 4 );
    }
    if( scancode >= 30 && scancode <= 38 )
    {
        return static_cast< ImGuiKey >( ImGuiKey_1 + scancode - 30 );
    }
    if( scancode >= 58 && scancode <= 69 )
    {
        return static_cast< ImGuiKey >( ImGuiKey_F1 + scancode - 58 );
    }
    switch( scancode )
    {
        case 39: return ImGuiKey_0;
        case 40: return ImGuiKey_Enter;
        case 41: return ImGuiKey_Escape;
        case 42: return ImGuiKey_Backspace;
        case 43: return ImGuiKey_Tab;
        case 44: return ImGuiKey_Space;
        case 73: return ImGuiKey_Insert;
        case 74: return ImGuiKey_Home;
        case 75: return ImGuiKey_PageUp;
        case 76: return ImGuiKey_Delete;
        case 77: return ImGuiKey_End;
        case 78: return ImGuiKey_PageDown;
        case 79: return ImGuiKey_RightArrow;
        case 80: return ImGuiKey_LeftArrow;
        case 81: return ImGuiKey_DownArrow;
        case 82: return ImGuiKey_UpArrow;
        case 224:
        case 228: return ImGuiKey_LeftCtrl;
        case 225:
        case 229: return ImGuiKey_LeftShift;
        case 226:
        case 230: return ImGuiKey_LeftAlt;
        case 227:
        case 231: return ImGuiKey_LeftSuper;
        default: return ImGuiKey_None;
    }
}

bool RayTriangle( const RgFloat3D& origin,
                  const RgFloat3D& direction,
                  const RgFloat3D& a,
                  const RgFloat3D& b,
                  const RgFloat3D& c,
                  float& distance )
{
    auto sub = []( const RgFloat3D& x, const RgFloat3D& y ) {
        return RgFloat3D{ x.data[ 0 ] - y.data[ 0 ],
                          x.data[ 1 ] - y.data[ 1 ],
                          x.data[ 2 ] - y.data[ 2 ] };
    };
    auto cross = []( const RgFloat3D& x, const RgFloat3D& y ) {
        return RgFloat3D{ x.data[ 1 ] * y.data[ 2 ] - x.data[ 2 ] * y.data[ 1 ],
                          x.data[ 2 ] * y.data[ 0 ] - x.data[ 0 ] * y.data[ 2 ],
                          x.data[ 0 ] * y.data[ 1 ] - x.data[ 1 ] * y.data[ 0 ] };
    };
    auto dot = []( const RgFloat3D& x, const RgFloat3D& y ) {
        return x.data[ 0 ] * y.data[ 0 ] + x.data[ 1 ] * y.data[ 1 ] +
               x.data[ 2 ] * y.data[ 2 ];
    };
    const RgFloat3D edge1 = sub( b, a );
    const RgFloat3D edge2 = sub( c, a );
    const RgFloat3D h = cross( direction, edge2 );
    const float determinant = dot( edge1, h );
    if( std::abs( determinant ) < 0.000001f )
    {
        return false;
    }
    const float inverse = 1.0f / determinant;
    const RgFloat3D s = sub( origin, a );
    const float u = inverse * dot( s, h );
    if( u < 0.0f || u > 1.0f )
    {
        return false;
    }
    const RgFloat3D q = cross( s, edge1 );
    const float v = inverse * dot( direction, q );
    if( v < 0.0f || u + v > 1.0f )
    {
        return false;
    }
    distance = inverse * dot( edge2, q );
    return distance > 0.001f;
}

bool Project( const float* view,
              float fov,
              float width,
              float height,
              const RgFloat3D& point,
              ImVec2& result )
{
    float projection[ 16 ];
    RTGL1::Matrix::MakeProjectionMatrix( projection, width / height, fov, 0.01f, 100000.0f );
    // RTGL's Vulkan projection has a negative Y scale. ImGui and ImGuizmo
    // perform their own clip-to-screen Y flip, so undo the Vulkan flip here.
    projection[ 1 * 4 + 1 ] = -projection[ 1 * 4 + 1 ];
    auto mul = []( const float* m, const float* v, float* out ) {
        for( int row = 0; row < 4; row++ )
        {
            out[ row ] = m[ 0 * 4 + row ] * v[ 0 ] + m[ 1 * 4 + row ] * v[ 1 ] +
                         m[ 2 * 4 + row ] * v[ 2 ] + m[ 3 * 4 + row ] * v[ 3 ];
        }
    };
    float world[ 4 ]{ point.data[ 0 ], point.data[ 1 ], point.data[ 2 ], 1.0f };
    float camera[ 4 ], clip[ 4 ];
    mul( view, world, camera );
    mul( projection, camera, clip );
    if( clip[ 3 ] <= 0.0001f )
    {
        return false;
    }
    const float ndcX = clip[ 0 ] / clip[ 3 ];
    const float ndcY = clip[ 1 ] / clip[ 3 ];
    // Do not generate ImGui triangles at enormous off-screen coordinates. Apart
    // from being invisible, those triangles are particularly expensive in the
    // swapchain raster path and used to make looking toward a dense light set
    // much slower than looking away from it.
    if( ndcX < -1.05f || ndcX > 1.05f || ndcY < -1.05f || ndcY > 1.05f )
    {
        return false;
    }
    result.x = ( ndcX * 0.5f + 0.5f ) * width;
    result.y = ( -ndcY * 0.5f + 0.5f ) * height;
    return true;
}

RgFloat3D Cross( const RgFloat3D& a, const RgFloat3D& b )
{
    return { a.data[ 1 ] * b.data[ 2 ] - a.data[ 2 ] * b.data[ 1 ],
             a.data[ 2 ] * b.data[ 0 ] - a.data[ 0 ] * b.data[ 2 ],
             a.data[ 0 ] * b.data[ 1 ] - a.data[ 1 ] * b.data[ 0 ] };
}

float Distance( const RgFloat3D& a, const RgFloat3D& b )
{
    const float x = a.data[ 0 ] - b.data[ 0 ];
    const float y = a.data[ 1 ] - b.data[ 1 ];
    const float z = a.data[ 2 ] - b.data[ 2 ];
    return std::sqrt( x * x + y * y + z * z );
}

struct ProjectedLightGlyph
{
    ImVec2 screen{};
    float cameraDistance{};
    float scale{ 1.0f };
    float hitRadius{ 10.0f };
    bool directional{};
};

bool ProjectLightGlyph( const RgDrawFrameInfo& drawInfo,
                        const ImVec2& displaySize,
                        const RgFloat3D& camera,
                        const RTGL1::GenericLight& light,
                        const RgFloat3D& nodePosition,
                        ProjectedLightGlyph& result )
{
    result.directional = std::holds_alternative< RgDirectionalLightUploadInfo >( light );
    RgFloat3D point = LightPosition( light, nodePosition );
    if( result.directional )
    {
        const RgFloat3D direction = LightDirection( light );
        point = { camera.data[ 0 ] - direction.data[ 0 ] * 128.0f,
                  camera.data[ 1 ] - direction.data[ 1 ] * 128.0f,
                  camera.data[ 2 ] - direction.data[ 2 ] * 128.0f };
    }
    if( !Project( drawInfo.view,
                  drawInfo.fovYRadians,
                  displaySize.x,
                  displaySize.y,
                  point,
                  result.screen ) )
    {
        return false;
    }
    result.cameraDistance = Distance( point, camera );
    result.scale = RTGL1::live_editor_logic::GlyphScale( result.cameraDistance );
    result.hitRadius = ( result.directional ? 14.0f : 10.0f ) * result.scale;
    return true;
}

void DrawSunGlyph( ImDrawList* draw,
                   const ImVec2& center,
                   float scale,
                   ImU32 lightColor,
                   bool selected )
{
    constexpr float TWO_PI = 6.28318530718f;
    const ImU32 black = IM_COL32( 0, 0, 0, 255 );
    draw->AddCircleFilled( center, 5.0f * scale, lightColor, 20 );
    draw->AddCircle( center, 7.0f * scale, black, 20, 2.0f );
    for( int i = 0; i < 8; i++ )
    {
        const float angle = TWO_PI * static_cast< float >( i ) / 8.0f;
        const ImVec2 inner{ center.x + std::cos( angle ) * 8.5f * scale,
                           center.y + std::sin( angle ) * 8.5f * scale };
        const ImVec2 outer{ center.x + std::cos( angle ) * 13.0f * scale,
                           center.y + std::sin( angle ) * 13.0f * scale };
        draw->AddLine( inner, outer, black, 3.5f );
        draw->AddLine( inner, outer, lightColor, 1.5f );
    }
    if( selected )
    {
        draw->AddCircle( center, 15.5f * scale, IM_COL32( 255, 255, 255, 255 ), 24, 2.0f );
    }
}

void DrawProjectedRing( ImDrawList* draw,
                        const RgDrawFrameInfo& drawInfo,
                        const ImVec2& displaySize,
                        const RgFloat3D& center,
                        const RgFloat3D& axisA,
                        const RgFloat3D& axisB,
                        float radius,
                        ImU32 color,
                        float thickness )
{
    constexpr size_t SEGMENT_COUNT = 32;
    constexpr float TWO_PI = 6.28318530718f;
    std::array< ImVec2, SEGMENT_COUNT > ring{};
    std::array< bool, SEGMENT_COUNT > visible{};
    for( size_t i = 0; i < SEGMENT_COUNT; i++ )
    {
        const float radians = TWO_PI * static_cast< float >( i ) /
                              static_cast< float >( SEGMENT_COUNT );
        const float x = std::cos( radians ) * radius;
        const float y = std::sin( radians ) * radius;
        const RgFloat3D point{ center.data[ 0 ] + axisA.data[ 0 ] * x + axisB.data[ 0 ] * y,
                              center.data[ 1 ] + axisA.data[ 1 ] * x + axisB.data[ 1 ] * y,
                              center.data[ 2 ] + axisA.data[ 2 ] * x + axisB.data[ 2 ] * y };
        visible[ i ] = Project( drawInfo.view,
                                drawInfo.fovYRadians,
                                displaySize.x,
                                displaySize.y,
                                point,
                                ring[ i ] );
    }
    for( size_t i = 0; i < SEGMENT_COUNT; i++ )
    {
        const size_t next = ( i + 1 ) % SEGMENT_COUNT;
        if( visible[ i ] && visible[ next ] )
        {
            draw->AddLine( ring[ i ], ring[ next ], color, thickness );
        }
    }
}

void DrawProjectedSpotCone( ImDrawList* draw,
                            const RgDrawFrameInfo& drawInfo,
                            const ImVec2& displaySize,
                            const RgSpotLightUploadInfo& spot,
                            float angle,
                            float length,
                            ImU32 color,
                            bool drawSpokes,
                            float thickness )
{
    constexpr size_t SEGMENT_COUNT = 24;
    constexpr float TWO_PI = 6.28318530718f;

    const RgFloat3D direction =
        RTGL1::Utils::SafeNormalize( spot.direction, { 0, 0, -1 } );
    const RgFloat3D reference =
        std::abs( direction.data[ 2 ] ) < 0.95f ? RgFloat3D{ 0, 0, 1 }
                                                : RgFloat3D{ 0, 1, 0 };
    const RgFloat3D right = RTGL1::Utils::SafeNormalize( Cross( direction, reference ),
                                                         { 1, 0, 0 } );
    const RgFloat3D up = RTGL1::Utils::SafeNormalize( Cross( right, direction ), { 0, 1, 0 } );

    const float safeAngle = std::clamp( angle, 0.0f, 1.55334306f );
    // Treat length as the slant length of the editor visualization. A fixed
    // axial length makes tan(angle) approach infinity near 90 degrees, which
    // was why valid wide spotlights produced map-sized wireframes.
    const float axialLength = std::cos( safeAngle ) * length;
    const float radius      = std::sin( safeAngle ) * length;
    const RgFloat3D center{ spot.position.data[ 0 ] + direction.data[ 0 ] * axialLength,
                           spot.position.data[ 1 ] + direction.data[ 1 ] * axialLength,
                           spot.position.data[ 2 ] + direction.data[ 2 ] * axialLength };

    ImVec2 apex{};
    const bool apexVisible = Project( drawInfo.view,
                                      drawInfo.fovYRadians,
                                      displaySize.x,
                                      displaySize.y,
                                      spot.position,
                                      apex );
    std::array< ImVec2, SEGMENT_COUNT > ring{};
    std::array< bool, SEGMENT_COUNT > visible{};
    for( size_t i = 0; i < SEGMENT_COUNT; i++ )
    {
        const float radians = TWO_PI * static_cast< float >( i ) /
                              static_cast< float >( SEGMENT_COUNT );
        const float x = std::cos( radians ) * radius;
        const float y = std::sin( radians ) * radius;
        const RgFloat3D point{ center.data[ 0 ] + right.data[ 0 ] * x + up.data[ 0 ] * y,
                              center.data[ 1 ] + right.data[ 1 ] * x + up.data[ 1 ] * y,
                              center.data[ 2 ] + right.data[ 2 ] * x + up.data[ 2 ] * y };
        visible[ i ] = Project( drawInfo.view,
                                drawInfo.fovYRadians,
                                displaySize.x,
                                displaySize.y,
                                point,
                                ring[ i ] );
    }

    for( size_t i = 0; i < SEGMENT_COUNT; i++ )
    {
        const size_t next = ( i + 1 ) % SEGMENT_COUNT;
        if( visible[ i ] && visible[ next ] )
        {
            draw->AddLine( ring[ i ], ring[ next ], color, thickness );
        }
        if( drawSpokes && apexVisible && visible[ i ] && i % 6 == 0 )
        {
            draw->AddLine( apex, ring[ i ], color, thickness );
        }
    }
}

struct UiClipVertex
{
    ImVec2 position;
    ImVec2 uv;
    ImU32  color;
};

ImU32 LerpUiColor( ImU32 a, ImU32 b, float t )
{
    auto channel = [ t ]( ImU32 lhs, ImU32 rhs, int shift ) {
        const float x = static_cast< float >( ( lhs >> shift ) & 0xFF );
        const float y = static_cast< float >( ( rhs >> shift ) & 0xFF );
        return static_cast< ImU32 >( std::clamp( std::lround( x + ( y - x ) * t ),
                                                0L,
                                                255L ) );
    };
    return channel( a, b, IM_COL32_R_SHIFT ) << IM_COL32_R_SHIFT |
           channel( a, b, IM_COL32_G_SHIFT ) << IM_COL32_G_SHIFT |
           channel( a, b, IM_COL32_B_SHIFT ) << IM_COL32_B_SHIFT |
           channel( a, b, IM_COL32_A_SHIFT ) << IM_COL32_A_SHIFT;
}

UiClipVertex LerpUiVertex( const UiClipVertex& a, const UiClipVertex& b, float t )
{
    return {
        .position = { a.position.x + ( b.position.x - a.position.x ) * t,
                      a.position.y + ( b.position.y - a.position.y ) * t },
        .uv = { a.uv.x + ( b.uv.x - a.uv.x ) * t,
                a.uv.y + ( b.uv.y - a.uv.y ) * t },
        .color = LerpUiColor( a.color, b.color, t ),
    };
}

size_t ClipUiTriangle( const std::array< UiClipVertex, 3 >& triangle,
                       const ImVec4& clip,
                       std::array< UiClipVertex, 12 >& result )
{
    std::array< UiClipVertex, 12 > polygon{};
    std::copy( triangle.begin(), triangle.end(), polygon.begin() );
    size_t polygonCount = triangle.size();
    for( int edge = 0; edge < 4 && polygonCount > 0; edge++ )
    {
        auto distance = [ edge, &clip ]( const UiClipVertex& v ) {
            switch( edge )
            {
                case 0: return v.position.x - clip.x;
                case 1: return clip.z - v.position.x;
                case 2: return v.position.y - clip.y;
                default: return clip.w - v.position.y;
            }
        };
        std::array< UiClipVertex, 12 > clipped{};
        size_t clippedCount = 0;
        UiClipVertex previous = polygon[ polygonCount - 1 ];
        float previousDistance = distance( previous );
        for( size_t i = 0; i < polygonCount; i++ )
        {
            const UiClipVertex& current = polygon[ i ];
            const float currentDistance = distance( current );
            const bool previousInside = previousDistance >= 0.0f;
            const bool currentInside  = currentDistance >= 0.0f;
            if( previousInside != currentInside )
            {
                const float denominator = previousDistance - currentDistance;
                const float t = std::abs( denominator ) > 0.000001f
                                    ? previousDistance / denominator
                                    : 0.0f;
                clipped[ clippedCount++ ] = LerpUiVertex( previous, current, t );
            }
            if( currentInside ) clipped[ clippedCount++ ] = current;
            previous = current;
            previousDistance = currentDistance;
        }
        polygon = clipped;
        polygonCount = clippedCount;
    }
    std::copy_n( polygon.begin(), polygonCount, result.begin() );
    return polygonCount;
}

RgPrimitiveVertex MakeUiPrimitiveVertex( const UiClipVertex& source )
{
    RgPrimitiveVertex result{};
    result.position[ 0 ] = source.position.x;
    result.position[ 1 ] = source.position.y;
    result.normal[ 2 ]   = 1.0f;
    result.texCoord[ 0 ] = source.uv.x;
    result.texCoord[ 1 ] = source.uv.y;
    result.color         = source.color;
    return result;
}
} // namespace

RTGL1::LiveEditor::LiveEditor( std::filesystem::path _overrideFolder )
    : overrideFolder( std::move( _overrideFolder ) )
    , backupFolder( overrideFolder / "editor-backups" /
                    ( "session-" + std::to_string(
                        std::chrono::duration_cast< std::chrono::milliseconds >(
                            std::chrono::system_clock::now().time_since_epoch() ).count() ) ) )
{
#ifdef RG_USE_IMGUI
    ImGuiContextScope scope( nullptr );
    imguiContext = ImGui::CreateContext();
    ImGui::SetCurrentContext( imguiContext );
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    // developer mode window layout, loaded by the first NewFrame
    imguiIniPath   = ( overrideFolder / "devmode_layout.ini" ).string();
    io.IniFilename = imguiIniPath.c_str();
    io.BackendPlatformName = "xash-rt-live-editor";
    // the font of the system, larger and easier to read than the built-in one
    if( const char* folder = std::getenv( "WINDIR" ) )
    {
        const std::string font = std::string( folder ) + "\\Fonts\\segoeui.ttf";
        if( std::filesystem::exists( font ) )
        {
            io.Fonts->AddFontFromFileTTF( font.c_str(), 17.0f );
        }
    }
    // This context has no ImGui platform/renderer backend to build the atlas
    // during its NewFrame call. Build it eagerly; EnsureFontTexture uploads the
    // resulting pixels through RTGL on the first rendered editor frame.
    unsigned char* fontPixels{};
    int fontWidth{}, fontHeight{};
    io.Fonts->GetTexDataAsRGBA32( &fontPixels, &fontWidth, &fontHeight );
    ImGui::StyleColorsDark();
    {
        ImGuiStyle& style                     = ImGui::GetStyle();
        const auto  gray  = []( float v ) { return ImVec4( v, v, v * 1.04f, 1.0f ); };
        const auto  rust  = []( float v ) { return ImVec4( 0.72f * v, 0.33f * v, 0.20f * v, 1.0f ); };
        style.Colors[ ImGuiCol_Text ]                 = ImVec4( 0.90f, 0.89f, 0.86f, 1.0f );
        style.Colors[ ImGuiCol_TextDisabled ]         = ImVec4( 0.58f, 0.57f, 0.55f, 1.0f );
        style.Colors[ ImGuiCol_WindowBg ]             = gray( 0.105f );
        style.Colors[ ImGuiCol_ChildBg ]              = gray( 0.105f );
        style.Colors[ ImGuiCol_PopupBg ]              = gray( 0.13f );
        style.Colors[ ImGuiCol_MenuBarBg ]            = gray( 0.13f );
        style.Colors[ ImGuiCol_Border ]               = gray( 0.24f );
        style.Colors[ ImGuiCol_Separator ]            = gray( 0.22f );
        style.Colors[ ImGuiCol_FrameBg ]              = gray( 0.17f );
        style.Colors[ ImGuiCol_FrameBgHovered ]       = gray( 0.23f );
        style.Colors[ ImGuiCol_FrameBgActive ]        = gray( 0.27f );
        style.Colors[ ImGuiCol_Button ]               = gray( 0.22f );
        style.Colors[ ImGuiCol_ButtonHovered ]        = gray( 0.31f );
        style.Colors[ ImGuiCol_ButtonActive ]         = rust( 1.0f );
        style.Colors[ ImGuiCol_Header ]               = gray( 0.20f );
        style.Colors[ ImGuiCol_HeaderHovered ]        = gray( 0.28f );
        style.Colors[ ImGuiCol_HeaderActive ]         = rust( 0.9f );
        style.Colors[ ImGuiCol_TitleBg ]              = gray( 0.08f );
        style.Colors[ ImGuiCol_TitleBgActive ]        = gray( 0.15f );
        style.Colors[ ImGuiCol_TitleBgCollapsed ]     = gray( 0.08f );
        style.Colors[ ImGuiCol_Tab ]                  = gray( 0.13f );
        style.Colors[ ImGuiCol_TabHovered ]           = gray( 0.30f );
        style.Colors[ ImGuiCol_TabActive ] = gray( 0.24f );
        style.Colors[ ImGuiCol_TabUnfocused ] = gray( 0.11f );
        style.Colors[ ImGuiCol_TabUnfocusedActive ] = gray( 0.18f );
        style.Colors[ ImGuiCol_DockingPreview ] = rust( 0.8f );
        style.Colors[ ImGuiCol_NavHighlight ] = rust( 1.0f );
        style.Colors[ ImGuiCol_CheckMark ]            = rust( 1.3f );
        style.Colors[ ImGuiCol_SliderGrab ]           = rust( 1.0f );
        style.Colors[ ImGuiCol_SliderGrabActive ]     = rust( 1.3f );
        style.Colors[ ImGuiCol_ScrollbarBg ]          = gray( 0.105f );
        style.Colors[ ImGuiCol_ScrollbarGrab ]        = gray( 0.26f );
        style.Colors[ ImGuiCol_ScrollbarGrabHovered ] = gray( 0.34f );
        style.Colors[ ImGuiCol_ScrollbarGrabActive ]  = rust( 1.0f );
        style.Colors[ ImGuiCol_ResizeGrip ]           = gray( 0.22f );
        style.Colors[ ImGuiCol_ResizeGripHovered ]    = gray( 0.34f );
        style.Colors[ ImGuiCol_ResizeGripActive ]     = rust( 1.0f );
        style.Colors[ ImGuiCol_TextSelectedBg ]       = rust( 0.7f );
        style.WindowPadding                           = ImVec2( 10, 10 );
        style.FramePadding                            = ImVec2( 8, 4 );
        style.ItemSpacing                             = ImVec2( 6, 6 );
        style.WindowRounding                          = 5.0f;
        style.ChildRounding                           = 4.0f;
        style.PopupRounding                           = 5.0f;
        style.FrameRounding                           = 4.0f;
        style.GrabRounding                            = 4.0f;
        style.ScrollbarRounding                       = 6.0f;
        style.ScrollbarSize                           = 11.0f;
    }
#endif
}

RTGL1::LiveEditor::~LiveEditor()
{
#ifdef RG_USE_IMGUI
    if( imguiContext )
    {
        ImGuiContextScope scope( imguiContext );
        ImGui::DestroyContext( imguiContext );
        imguiContext = nullptr;
    }
#endif
}

void RTGL1::LiveEditor::SetEnabled( bool value,
                                   Scene& scene,
                                   SceneImportExport& sceneImportExport )
{
    if( enabled == value )
    {
        return;
    }
    if( !value && editorMode == RG_EDITOR_MODE_MAP && lightAction )
    {
        EndLightAction( SerializeLights( lights ) != SerializeLights( lightActionStart ), scene );
    }
    if( !value )
    {
        CommitCvars();
    }
    enabled = value;
    requestPick = false;
    selectedLight = -1;
    selectedSurface = {};
    keyDown.fill( false );
    scene.SetEditorCaptureEnabled( enabled && editorMode == RG_EDITOR_MODE_MAP );
    if( enabled )
    {
        workspaceOpen = true;
        if( editorMode == RG_EDITOR_MODE_MAP )
        {
            mode.ResetToEdit();
            // whoever builds walks around between two changes, and goes on with it
            activeTab = windows.map ? WorkspaceTab::Map : WorkspaceTab::Lights;
            requestedTab = WorkspaceTab::None;
            defaultEmitterRadius = live_editor_logic::DefaultEmitterRadius(
                sceneImportExport.GetWorldScale() );
            lightsSeeded = false;
            normalizeVolumetricOnNextFrame = true;
            statusMessage = "RT editor edit mode";
            sceneImportExport.RequestReimport();
        }
        else
        {
            statusMessage = "Cvar Editor";
        }
    }
    else
    {
        workspaceOpen = false;
        mode.ResetToEdit();
        lightClipboard.reset();
        normalizeVolumetricOnNextFrame = false;
        statusMessage = editorMode == RG_EDITOR_MODE_CVARS
                            ? "Cvar Editor disabled"
                            : "RT editor disabled";
        scene.SetEditorLights( std::nullopt );
    }
}

void RTGL1::LiveEditor::SetMode( RgEditorMode value,
                                Scene& scene,
                                SceneImportExport& sceneImportExport )
{
    if( value != RG_EDITOR_MODE_MAP && value != RG_EDITOR_MODE_CVARS )
    {
        return;
    }
    // one developer mode: the cvar editor is its Game tuning window
    if( value == RG_EDITOR_MODE_CVARS )
    {
        if( !windowsLoaded && imguiContext )
        {
            ImGuiContextScope scope( imguiContext );
            LoadWindowState();
        }
        windows.tuning = true;
        focusTuning    = true;
        SaveWindowState();
        value = RG_EDITOR_MODE_MAP;
    }
    if( editorMode == value )
    {
        return;
    }

    const bool wasEnabled = enabled;
    if( wasEnabled )
    {
        SetEnabled( false, scene, sceneImportExport );
    }
    editorMode = value;
    if( wasEnabled )
    {
        SetEnabled( true, scene, sceneImportExport );
    }
}

void RTGL1::LiveEditor::SetCvarHost( const RgEditorCvarHost* host )
{
    cvarHost = host ? *host : RgEditorCvarHost{};
}

void RTGL1::LiveEditor::CommitCvars()
{
    if( !cvarCommit.Consume() )
    {
        return;
    }
    if( cvarHost.pfnCommit )
    {
        cvarHost.pfnCommit( cvarHost.pUserData );
    }
    statusMessage = "Cvar changes saved";
}

bool RTGL1::LiveEditor::SubmitInput( const RgEditorInputEvent& event, Scene& scene )
{
    if( !enabled || !imguiContext )
    {
        return false;
    }
    ImGuiContextScope scope( imguiContext );
    ImGuiIO& io = ImGui::GetIO();

    if( editorMode == RG_EDITOR_MODE_CVARS )
    {
        if( event.type == RG_EDITOR_INPUT_KEY )
        {
            bool wasDown = false;
            if( event.key >= 0 && event.key < static_cast< int >( keyDown.size() ) )
            {
                wasDown = keyDown[ event.key ];
                keyDown[ event.key ] = event.down != 0;
            }
            const bool pressed = event.down && !wasDown;
            if( pressed && event.key == 41 )
            {
                CommitCvars();
                enabled = false;
                workspaceOpen = false;
                keyDown.fill( false );
                statusMessage = "Cvar Editor disabled";
                return true;
            }
            if( ImGuiKey key = ToImGuiKey( event.key ); key != ImGuiKey_None )
            {
                io.AddKeyEvent( key, event.down != 0 );
            }
            io.AddKeyEvent( ImGuiMod_Ctrl, ( event.modifiers & 1 ) != 0 );
            io.AddKeyEvent( ImGuiMod_Shift, ( event.modifiers & 2 ) != 0 );
            io.AddKeyEvent( ImGuiMod_Alt, ( event.modifiers & 4 ) != 0 );
            io.AddKeyEvent( ImGuiMod_Super, ( event.modifiers & 8 ) != 0 );
        }
        else if( event.type == RG_EDITOR_INPUT_TEXT )
        {
            io.AddInputCharactersUTF8( event.text );
        }
        else if( event.type == RG_EDITOR_INPUT_MOUSE_MOVE )
        {
            mouseX = event.x;
            mouseY = event.y;
            io.AddMousePosEvent( event.x, event.y );
        }
        else if( event.type == RG_EDITOR_INPUT_MOUSE_BUTTON )
        {
            if( event.button >= 0 && event.button < 5 )
            {
                io.AddMouseButtonEvent( event.button, event.down != 0 );
            }
        }
        else if( event.type == RG_EDITOR_INPUT_MOUSE_WHEEL )
        {
            io.AddMouseWheelEvent( 0.0f, event.wheel );
        }
        return true;
    }

    if( event.type == RG_EDITOR_INPUT_KEY )
    {
        bool wasDown = false;
        if( event.key >= 0 && event.key < static_cast< int >( keyDown.size() ) )
        {
            wasDown = keyDown[ event.key ];
            keyDown[ event.key ] = event.down != 0;
        }
        const bool pressed = event.down && !wasDown;

        if( live_editor_logic::IsShiftScancode( event.key ) )
        {
            mode.SetShift( event.key, event.down != 0 );
            workspaceOpen = mode.IsEditing();
            requestPick = false;
            if( ImGuiKey key = ToImGuiKey( event.key ); key != ImGuiKey_None )
            {
                io.AddKeyEvent( key, event.down != 0 );
            }
            io.AddKeyEvent( ImGuiMod_Shift, mode.leftShift || mode.rightShift );
            statusMessage = workspaceOpen ? "RT editor edit mode"
                                          : "RT editor temporary flight mode";
            // Let Xash update its movement key state for both press and release.
            return false;
        }
        if( pressed && event.key == 43 )
        {
            mode.Toggle();
            workspaceOpen = mode.IsEditing();
            requestPick = false;
            requestedTab = WorkspaceTab::None;
            statusMessage = workspaceOpen ? "RT editor edit mode" : "RT editor flight mode";
            return true;
        }
        if( event.key == 43 )
        {
            return true;
        }
        if( pressed && event.key == 41 && !workspaceOpen )
        {
            return true;
        }
        if( workspaceOpen )
        {
            if( ImGuiKey key = ToImGuiKey( event.key ); key != ImGuiKey_None )
            {
                io.AddKeyEvent( key, event.down != 0 );
            }
            io.AddKeyEvent( ImGuiMod_Ctrl, ( event.modifiers & 1 ) != 0 );
            io.AddKeyEvent( ImGuiMod_Shift, ( event.modifiers & 2 ) != 0 );
            io.AddKeyEvent( ImGuiMod_Alt, ( event.modifiers & 4 ) != 0 );
            io.AddKeyEvent( ImGuiMod_Super, ( event.modifiers & 8 ) != 0 );
        }
    }
    else if( event.type == RG_EDITOR_INPUT_TEXT )
    {
        if( workspaceOpen ) io.AddInputCharactersUTF8( event.text );
    }
    else if( event.type == RG_EDITOR_INPUT_MOUSE_MOVE )
    {
        mouseX = event.x;
        mouseY = event.y;
        if( workspaceOpen ) io.AddMousePosEvent( event.x, event.y );
    }
    else if( event.type == RG_EDITOR_INPUT_MOUSE_BUTTON )
    {
        if( workspaceOpen && event.button >= 0 && event.button < 5 )
        {
            io.AddMouseButtonEvent( event.button, event.down != 0 );
        }
        if( workspaceOpen && event.button == 0 && event.down )
        {
            requestPick = true;
            scene.RequestEditorDynamicCapture();
        }
        if( workspaceOpen && event.button == 1 && event.down )
        {
            requestTreeMove = true;
        }
        // Editor clicks never reach gameplay, including in flight mode.
        return true;
    }
    else if( event.type == RG_EDITOR_INPUT_MOUSE_WHEEL )
    {
        if( workspaceOpen ) io.AddMouseWheelEvent( 0.0f, event.wheel );
        return true;
    }
    return workspaceOpen;
}

void RTGL1::LiveEditor::GetStatus( RgEditorStatus& status ) const
{
    status = {};
    status.available = true;
    status.active = enabled;
    status.workspaceOpen = workspaceOpen;
    status.wantsInput = workspaceOpen;
    status.wantsCursor = workspaceOpen;
    status.hasUnsavedChanges = hasUnsavedChanges || cvarCommit.IsDirty();
    status.mapSerial = mapSerial;
    std::snprintf( status.mapName, std::size( status.mapName ), "%s", currentMap.c_str() );
    std::snprintf( status.message, std::size( status.message ), "%s", statusMessage.c_str() );
}

void RTGL1::LiveEditor::OnMap( std::string_view mapName,
                               Scene& scene,
                               SceneImportExport& sceneImportExport,
                               SceneMetaManager& sceneMeta,
                               TextureMetaManager& textureMeta )
{
    if( currentMap == mapName )
    {
        return;
    }
    currentMap = mapName;
    mapSerial++;
    mode.ResetToEdit();
    workspaceOpen = true;
    requestPick = false;
    keyDown.fill( false );
    selectedLight = -1;
    selectedSurface = {};
    lights.clear();
    lightUndo.clear();
    lightRedo.clear();
    brightnessUndo.clear();
    brightnessRedo.clear();
    lightsSeeded = false;
    lightDataNeedsRepair = false;
    normalizeVolumetricOnNextFrame = true;
    lightIdCounter = 1;
    selectedTexture.clear();
    textureEdit = {};
    textureEditPerScene = texturePerScene;
    sceneEdit = sceneMeta.AccessConfig( currentMap, true ).value_or( SceneMeta{} );
    sceneEdit.sceneName = currentMap;
    sceneMeta.SetLiveOverride( currentMap, sceneEdit );
    globalSceneEdit = sceneMeta.AccessConfig( currentMap, false ).value_or( SceneMeta{} );
    sceneMeta.SetLiveOverride( {}, globalSceneEdit, false );
    textureMeta.ClearLiveOverrides();
    defaultEmitterRadius = live_editor_logic::DefaultEmitterRadius(
        sceneImportExport.GetWorldScale() );

    scenesDocument = std::make_unique< LiveEditorDocument >( sceneMeta.GetPath(), backupFolder );
    globalTexturesDocument =
        std::make_unique< LiveEditorDocument >( textureMeta.GetGlobalPath(), backupFolder );
    sceneTexturesDocument =
        std::make_unique< LiveEditorDocument >( textureMeta.GetScenePath(), backupFolder );
    gltfDocument = std::make_unique< LiveEditorDocument >(
        sceneImportExport.MakeGltfPath( currentMap ),
        backupFolder,
        "{\n    \"asset\": { \"version\": \"2.0\", \"generator\": \"RT editor\" },\n"
        "    \"scene\": 0,\n    \"scenes\": [ { \"nodes\": [ 0 ] } ],\n"
        "    \"nodes\": [ { \"name\": \"" RTGL1_MAIN_ROOT_NODE "\" } ]\n}\n" );

    std::string error;
    for( auto* document : { scenesDocument.get(),
                            globalTexturesDocument.get(),
                            sceneTexturesDocument.get(),
                            gltfDocument.get() } )
    {
        if( document && !document->Load( error ) )
        {
            statusMessage = error;
        }
    }

    ReadGltfLayout();
    LoadMapEntityTool();
    const bool loadedStoredLights = LoadStoredLights();
    needsGltfMirror = loadedStoredLights &&
                      ( !gltfHasEditorPunctualMirror || lightDataNeedsRepair );
    scene.SetEditorCaptureEnabled( enabled );
    if( enabled )
    {
        sceneImportExport.RequestReimport();
    }
}

bool RTGL1::LiveEditor::LoadStoredLights()
{
    lightDataNeedsRepair = false;
    if( !gltfDocument ) return false;
    if( auto stored = json_parser::ReadEditorGltf( gltfDocument->Path() );
        stored && stored->rt_suppress_original_lights )
    {
        bool directionalSeen = false;
        for( const EditorGltfLight& source : stored->rt_editor_lights )
        {
            const bool directional = source.type == "directional";
            if( !live_editor_logic::AcceptUniqueDirectionalLight( directional,
                                                                   directionalSeen ) )
            {
                lightDataNeedsRepair = true;
                continue;
            }
            lights.push_back( FromEditorGltfLight( source ) );
        }
        lightsSeeded = true;
        debug::Info( "Editor: {} saved lights from {}", lights.size(), gltfDocument->Path().string() );
        if( lightDataNeedsRepair )
        {
            statusMessage = "Ignored an extra Sun in the saved map lights; open the editor to repair the glTF";
        }
        return true;
    }
    debug::Info( "Editor: no saved lights in {}; using the scene's", gltfDocument->Path().string() );
    return false;
}

void RTGL1::LiveEditor::ReadGltfLayout()
{
    gltfMainNodeIndex = SIZE_MAX;
    gltfNodeCount = 0;
    gltfLightNodeSlots.clear();
    gltfMainNonLightChildren.clear();
    gltfHasEditorPunctualMirror = false;
    if( !gltfDocument ) return;

    cgltf_options options{};
    cgltf_data* data{};
    if( cgltf_parse_file( &options, gltfDocument->Path().string().c_str(), &data ) !=
            cgltf_result_success ||
        !data )
    {
        if( data ) cgltf_free( data );
        return;
    }
    fixtureBrightness.clear();
    if( const char* extras = data->extras.data )
    {
        // "rt_fixture_brightness": { "<texture>": <multiplier>, ... }
        if( const char* key = std::strstr( extras, "\"rt_fixture_brightness\"" ) )
        {
            const char* open  = std::strchr( key, '{' );
            const char* close = open ? std::strchr( open, '}' ) : nullptr;
            for( const char* p = open; p && close && p < close; )
            {
                const char* q0 = std::strchr( p, '"' );
                if( !q0 || q0 > close ) break;
                const char* q1 = std::strchr( q0 + 1, '"' );
                if( !q1 || q1 > close ) break;
                const char* colon = std::strchr( q1, ':' );
                if( !colon || colon > close ) break;
                char* end = nullptr;
                const float v = std::strtof( colon + 1, &end );
                if( end && end != colon + 1 && v > 0.0f )
                {
                    fixtureBrightness[ std::string( q0 + 1, q1 ) ] = v;
                }
                p = end ? end : colon + 1;
            }
        }
    }
    gltfNodeCount = data->nodes_count;
    for( size_t i = 0; i < data->nodes_count; i++ )
    {
        if( data->nodes[ i ].light )
        {
            gltfLightNodeSlots.push_back( i );
            const char* nodeExtras = data->nodes[ i ].extras.data;
            const char* lightExtras = data->nodes[ i ].light->extras.data;
            gltfHasEditorPunctualMirror |=
                ( nodeExtras && std::strstr( nodeExtras, "rt_editor_id" ) ) ||
                ( lightExtras && std::strstr( lightExtras, "rt_editor_id" ) );
        }
    }

    cgltf_scene* activeScene = data->scene;
    if( !activeScene && data->scenes_count > 0 ) activeScene = &data->scenes[ 0 ];
    if( activeScene && activeScene->nodes_count == 1 && activeScene->nodes[ 0 ] )
    {
        cgltf_node* mainNode = activeScene->nodes[ 0 ];
        gltfMainNodeIndex = static_cast< size_t >( mainNode - data->nodes );
        for( size_t i = 0; i < mainNode->children_count; i++ )
        {
            cgltf_node* child = mainNode->children[ i ];
            if( child && !child->light )
            {
                gltfMainNonLightChildren.push_back(
                    static_cast< size_t >( child - data->nodes ) );
            }
        }
    }
    cgltf_free( data );
}

void RTGL1::LiveEditor::PollExternalChanges( SceneImportExport& sceneImportExport,
                                             SceneMetaManager& sceneMeta,
                                             TextureMetaManager& textureMeta )
{
    std::string error;
    bool scenesReloaded = false;
    bool globalReloaded = false;
    bool mapTexturesReloaded = false;
    bool gltfReloaded = false;
    auto poll = [ & ]( LiveEditorDocument* document, bool& reloaded ) {
        if( document && !document->ReloadIfClean( error, &reloaded ) && !error.empty() )
            statusMessage = error;
    };
    poll( scenesDocument.get(), scenesReloaded );
    poll( globalTexturesDocument.get(), globalReloaded );
    poll( sceneTexturesDocument.get(), mapTexturesReloaded );
    poll( gltfDocument.get(), gltfReloaded );

    if( scenesReloaded )
    {
        sceneMeta.ClearLiveOverrides();
        sceneMeta.OnFileChanged( FileType::JSON, sceneMeta.GetPath() );
        sceneEdit = sceneMeta.AccessConfig( currentMap, true ).value_or( SceneMeta{} );
        sceneEdit.sceneName = currentMap;
        sceneMeta.SetLiveOverride( currentMap, sceneEdit );
        globalSceneEdit = sceneMeta.AccessConfig( currentMap, false ).value_or( SceneMeta{} );
        sceneMeta.SetLiveOverride( {}, globalSceneEdit, false );
        statusMessage = "Reloaded externally changed scenes.json";
    }
    if( globalReloaded || mapTexturesReloaded )
    {
        textureMeta.ClearLiveOverrides();
        textureMeta.RereadFromFiles( std::string_view( currentMap ) );
        if( !selectedTexture.empty() )
        {
            textureEdit = textureMeta.AccessConfig( selectedTexture, texturePerScene )
                              .value_or( TextureMetaConfig{} );
            textureEdit.textureName = selectedTexture;
        }
        sceneImportExport.RequestReimport();
        statusMessage = "Reloaded externally changed textures.json";
    }
    if( gltfReloaded )
    {
        lights.clear();
        lightUndo.clear();
        lightRedo.clear();
        brightnessUndo.clear();
        brightnessRedo.clear();
        lightsSeeded = false;
        normalizeVolumetricOnNextFrame = true;
        ReadGltfLayout();
        const bool loadedStoredLights = LoadStoredLights();
        needsGltfMirror = loadedStoredLights &&
                          ( !gltfHasEditorPunctualMirror || lightDataNeedsRepair );
        if( !loadedStoredLights ) deferLightSeed = true;
        sceneImportExport.RequestReimport();
        statusMessage = "Reloaded externally changed map glTF";
    }
}

void RTGL1::LiveEditor::DiscardConflictsAndReload( SceneImportExport& sceneImportExport,
                                                   SceneMetaManager& sceneMeta,
                                                   TextureMetaManager& textureMeta )
{
    std::string error;
    bool failed = false;
    auto reload = [ & ]( LiveEditorDocument* document ) {
        if( document && document->HasExternalConflict() && !document->DiscardAndReload( error ) )
            failed = true;
    };
    reload( scenesDocument.get() );
    reload( globalTexturesDocument.get() );
    reload( sceneTexturesDocument.get() );
    reload( gltfDocument.get() );
    if( failed )
    {
        statusMessage = error;
        return;
    }

    sceneMeta.ClearLiveOverrides();
    sceneMeta.OnFileChanged( FileType::JSON, sceneMeta.GetPath() );
    sceneEdit = sceneMeta.AccessConfig( currentMap, true ).value_or( SceneMeta{} );
    sceneEdit.sceneName = currentMap;
    sceneMeta.SetLiveOverride( currentMap, sceneEdit );
    globalSceneEdit = sceneMeta.AccessConfig( currentMap, false ).value_or( SceneMeta{} );
    sceneMeta.SetLiveOverride( {}, globalSceneEdit, false );
    textureMeta.ClearLiveOverrides();
    textureMeta.RereadFromFiles( std::string_view( currentMap ) );
    if( !selectedTexture.empty() )
    {
        textureEdit = textureMeta.AccessConfig( selectedTexture, texturePerScene )
                          .value_or( TextureMetaConfig{} );
        textureEdit.textureName = selectedTexture;
    }
    lights.clear();
    lightUndo.clear();
    lightRedo.clear();
    brightnessUndo.clear();
    brightnessRedo.clear();
    lightsSeeded = false;
    normalizeVolumetricOnNextFrame = true;
    ReadGltfLayout();
    LoadMapEntityTool();
    const bool loadedStoredLights = LoadStoredLights();
    needsGltfMirror = loadedStoredLights &&
                      ( !gltfHasEditorPunctualMirror || lightDataNeedsRepair );
    if( !loadedStoredLights ) deferLightSeed = true;
    sceneImportExport.RequestReimport();
    statusMessage = "Discarded the conflicting editor action and reloaded external files";
}

void RTGL1::LiveEditor::SeedLights( const Scene& scene )
{
    if( lightsSeeded )
    {
        return;
    }
    lights.clear();
    size_t index = 1;
    // a map from Blender has no scene file before the first change here: start with its own lights. An empty list
    // that was saved is meant to be empty
    bool saved = false;
    if( gltfDocument )
    {
        const auto stored = json_parser::ReadEditorGltf( gltfDocument->Path() );
        saved             = stored && stored->rt_suppress_original_lights;
    }
    const auto& source =
        scene.GetStaticLights().empty() && !saved ? scene.GetMapLights() : scene.GetStaticLights();
    for( const GenericLight& value : source )
    {
        if( std::holds_alternative< RgPolygonalLightUploadInfo >( value ) )
        {
            continue;
        }
        const bool directional =
            std::holds_alternative< RgDirectionalLightUploadInfo >( value );
        const bool spot = std::holds_alternative< RgSpotLightUploadInfo >( value );
        const std::string name = directional ? "Sun"
                                 : spot      ? "Spot " + std::to_string( index )
                                             : "Point " + std::to_string( index );
        EditableLight editable{
            .id = std::to_string( LightId( value ) ),
            .name = name,
            .value = value,
            .nodePosition = LightPosition( value, {} ),
        };
        lights.push_back( std::move( editable ) );
        index++;
    }
    // the scene keeps ids but not names: take the names saved with the map, by id
    // (otherwise every editor session renamed the lights "Point N")
    if( gltfDocument )
    {
        if( auto stored = json_parser::ReadEditorGltf( gltfDocument->Path() );
            stored && stored->rt_suppress_original_lights )
        {
            std::map< std::string, std::string > names;
            for( const EditorGltfLight& source : stored->rt_editor_lights )
            {
                if( !source.name.empty() ) names[ source.rt_editor_id ] = source.name;
            }
            for( EditableLight& l : lights )
            {
                if( auto it = names.find( l.id ); it != names.end() ) l.name = it->second;
            }
        }
    }
    lightsSeeded = true;
    normalizeVolumetricOnNextFrame = true;
    debug::Info( "Editor: starts with {} lights", lights.size() );
}

void RTGL1::LiveEditor::ApplyLights( Scene& scene ) const
{
    if( !enabled || !lightsSeeded )
    {
        return;
    }
    std::vector< GenericLight > values;
    values.reserve( lights.size() );
    for( const EditableLight& light : lights )
    {
        values.push_back( light.value );
    }
    scene.SetEditorLights( std::move( values ) );
}

void RTGL1::LiveEditor::PickAtCursor( const RgDrawFrameInfo& drawInfo, const Scene& scene )
{
    requestPick = false;
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    float inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    const auto ray = live_editor_logic::MakeCursorRay( inv,
                                                        drawInfo.fovYRadians,
                                                        displaySize.x,
                                                        displaySize.y,
                                                        mouseX,
                                                        mouseY );
    const RgFloat3D origin = ray.origin;
    const RgFloat3D direction = ray.direction;

    float bestLight = std::numeric_limits< float >::max();
    int hitLight = -1;
    for( size_t i = 0; i < lights.size(); i++ )
    {
        ProjectedLightGlyph glyph{};
        if( !ProjectLightGlyph( drawInfo,
                                displaySize,
                                origin,
                                lights[ i ].value,
                                lights[ i ].nodePosition,
                                glyph ) )
        {
            continue;
        }
        const float dx = glyph.screen.x - mouseX;
        const float dy = glyph.screen.y - mouseY;
        if( live_editor_logic::GlyphHitTest( dx, dy, glyph.hitRadius ) &&
            glyph.cameraDistance < bestLight )
        {
            bestLight = glyph.cameraDistance;
            hitLight = static_cast< int >( i );
        }
    }
    if( hitLight >= 0 )
    {
        selectedLight = hitLight;
        selectedSurface = {};
        requestedTab = WorkspaceTab::Lights;
        return;
    }

    float nearest = std::numeric_limits< float >::max();
    SurfaceSelection result{};
    auto test = [ & ]( const std::vector< Scene::PickPrimitive >& primitives ) {
        for( const auto& primitive : primitives )
        {
            if( !live_editor_logic::IsPickablePrimitive( primitive.flags ) )
            {
                continue;
            }
            for( size_t i = 0; i + 2 < primitive.indices.size(); i += 3 )
            {
                const uint32_t ia = primitive.indices[ i + 0 ];
                const uint32_t ib = primitive.indices[ i + 1 ];
                const uint32_t ic = primitive.indices[ i + 2 ];
                if( ia >= primitive.positions.size() || ib >= primitive.positions.size() ||
                    ic >= primitive.positions.size() )
                {
                    continue;
                }
                float distance{};
                if( RayTriangle( origin,
                                 direction,
                                 primitive.positions[ ia ],
                                 primitive.positions[ ib ],
                                 primitive.positions[ ic ],
                                 distance ) &&
                    distance < nearest )
                {
                    nearest = distance;
                    result = {
                        .valid = true,
                        .objectId = primitive.uniqueObjectID,
                        .primitiveIndex = primitive.primitiveIndex,
                        .meshName = primitive.meshName,
                        .primitiveName = primitive.primitiveName,
                        .textureName = primitive.textureName,
                        .hitPosition = { origin.data[ 0 ] + direction.data[ 0 ] * distance,
                                         origin.data[ 1 ] + direction.data[ 1 ] * distance,
                                         origin.data[ 2 ] + direction.data[ 2 ] * distance },
                    };
                }
            }
        }
    };
    test( scene.GetStaticPickPrimitives() );
    test( scene.GetDynamicPickPrimitives() );
    selectedSurface = std::move( result );
    selectedLight = -1;
    if( selectedSurface.valid )
    {
        selectedTexture = CanonicalTextureRuleName( selectedSurface.textureName );
        requestedTab = WorkspaceTab::Surface;
    }
}

void RTGL1::LiveEditor::Draw( const RgDrawFrameInfo& drawInfo,
                              uint32_t displayWidth,
                              uint32_t displayHeight,
                              uint32_t frameIndex,
                              VkCommandBuffer materialCmd,
                              Scene& scene,
                              SceneImportExport& sceneImportExport,
                              SceneMetaManager& sceneMeta,
                              TextureMetaManager& textureMeta,
                              TextureManager& textureManager,
                              Rasterizer& rasterizer )
{
#ifndef RG_USE_IMGUI
    return;
#else
    if( editorMode == RG_EDITOR_MODE_MAP )
    {
        OnMap( sceneImportExport.GetImportMapName(),
               scene,
               sceneImportExport,
               sceneMeta,
               textureMeta );
    }
    else if( currentMap != sceneImportExport.GetImportMapName() )
    {
        currentMap = sceneImportExport.GetImportMapName();
        mapSerial++;
    }
    TickLightmapRebake();
    if( !enabled || !imguiContext )
    {
        return;
    }

    if( editorMode == RG_EDITOR_MODE_MAP )
    {
        PollExternalChanges( sceneImportExport, sceneMeta, textureMeta );
        RefreshUnsavedStatus();
        if( deferLightSeed )
        {
            deferLightSeed = false;
        }
        else
        {
            SeedLights( scene );
            if( normalizeVolumetricOnNextFrame && lightsSeeded && !lightAction )
            {
                NormalizeVolumetricAfterLoad( scene );
            }
            ApplyLights( scene );
        }
        if( needsGltfMirror && lightsSeeded && gltfDocument && !lightAction )
        {
            // Older editor builds stored only the RT-specific authoritative extras.
            // Migrate them on first editor entry so existing work becomes visible to
            // Blender without requiring a meaningless nudge to one of the fields.
            needsGltfMirror = false;
            gltfDocument->BeginAction();
            if( SaveLights() )
                statusMessage = "Migrated existing lights to standard glTF and saved";
        }
    }
    ImGuiContextScope scope( imguiContext );
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2( static_cast< float >( displayWidth ),
                             static_cast< float >( displayHeight ) );
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();

    if( workspaceOpen )
    {
        DrawDevMode( drawInfo, scene, sceneImportExport, sceneMeta, textureMeta, textureManager );
    }
    else
    {
        ImGui::SetNextWindowPos( ImVec2( io.DisplaySize.x * 0.5f, 12.0f ),
                                 ImGuiCond_Always,
                                 ImVec2( 0.5f, 0.0f ) );
        ImGui::SetNextWindowBgAlpha( 0.45f );
        if( ImGui::Begin( "##flying",
                          nullptr,
                          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings ) )
        {
            ImGui::TextUnformatted( "Developer mode: flying   Tab: cursor   F10: exit" );
        }
        ImGui::End();
    }
    if( editorMode == RG_EDITOR_MODE_MAP )
    {
        UpdateTreeHover( drawInfo, scene );
        UpdateMapTool( drawInfo );
    }
    if( editorMode == RG_EDITOR_MODE_MAP && ( requestPick || requestTreeMove ) )
    {
        const bool free = !io.WantCaptureMouse && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing();
        if( free && workspaceOpen && windows.trees && activeTab == WorkspaceTab::Trees )
        {
            TreeClick( drawInfo, scene, requestTreeMove );
        }
        else if( free && workspaceOpen && windows.entities && activeTab == WorkspaceTab::Entities )
        {
            EntityClick( drawInfo, scene, requestTreeMove );
        }
        else if( IsMapToolActive() )
        {
            if( free && requestPick )
            {
                MapClick();
            }
        }
        else if( free && requestPick )
        {
            PickAtCursor( drawInfo, scene );
        }
        requestPick     = false;
        requestTreeMove = false;
    }
    if( editorMode == RG_EDITOR_MODE_MAP )
    {
        // keep glyphs inside the free (undocked) part of the screen
        ImDrawList* foreground = ImGui::GetForegroundDrawList();
        if( workspaceOpen )
        {
            foreground->PushClipRect( ImVec2( sceneRect[ 0 ], sceneRect[ 1 ] ),
                                      ImVec2( sceneRect[ 2 ], sceneRect[ 3 ] ),
                                      false );
        }
        if( IsMapToolActive() )
        {
            DrawMapOverlay( drawInfo );
        }
        else
        {
            DrawReticleAndGlyphs( drawInfo );
        }
        DrawTreeGlyphs( drawInfo, scene );
        DrawEntityGlyphs( drawInfo );
        if( workspaceOpen )
        {
            foreground->PopClipRect();
        }
    }

    ImGui::Render();
    RenderImGui( frameIndex, materialCmd, textureManager, rasterizer );

    if( editorMode == RG_EDITOR_MODE_MAP )
    {
        RefreshUnsavedStatus();
    }
#endif
}

// Boxes with a weather and a sun of their own: rt/scenes/<map>/<map>.zones.json
void RTGL1::LiveEditor::DrawWeatherZones( const RgDrawFrameInfo& drawInfo )
{
    SkyRuntime&   sr    = *skyRuntime;
    WeatherZones& wz    = sr.zones;
    auto&         zones = wz.file.zones;
    if( wz.map.empty() || !ImGui::CollapsingHeader( "Weather zones of this map", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        return;
    }
    if( wz.dirty && !ImGui::IsAnyItemActive() )
    {
        wz.dirty = false;
        std::error_code ec;
        if( WriteWeatherZonesFile( wz.path, wz.file ) )
        {
            wz.time   = std::filesystem::last_write_time( wz.path, ec );
            skyStatus = "Zones saved. Bake the light again when the sun or a border was changed.";
        }
        else
        {
            skyStatus = "Zones: save failed";
        }
    }
    auto label = [ & ]( int i ) { return zones[ i ].name.empty() ? zones[ i ].weather : zones[ i ].name; };
    if( zones.empty() )
    {
        ImGui::TextDisabled( "None: the same weather everywhere" );
    }
    else if( !sr.zonesCount )
    {
        ImGui::TextDisabled( "Off now: a trigger, a script or the preview decides" );
    }
    else if( sr.here.from == sr.here.to )
    {
        ImGui::Text( "You are in: %s", label( sr.here.from ).c_str() );
    }
    else
    {
        ImGui::Text( "You are between: %s %.0f %%, %s %.0f %%", label( sr.here.from ).c_str(), 100.0f * ( 1.0f - sr.here.amount ),
                     label( sr.here.to ).c_str(), 100.0f * sr.here.amount );
    }
    auto boxHere = [ & ] {
        WeatherZoneBox b;
        for( int k = 0; k < 3; k++ )
        {
            b.min[ k ] = std::floor( sr.camera[ k ] / 16.0f ) * 16.0f - ( k == 2 ? 256.0f : 512.0f );
            b.max[ k ] = b.min[ k ] + ( k == 2 ? 512.0f : 1024.0f );
        }
        return b;
    };
    if( ImGui::BeginCombo( "Zone", zoneSelected >= 0 && zoneSelected < int( zones.size() ) ? label( zoneSelected ).c_str() : "(pick one)" ) )
    {
        for( int i = 0; i < int( zones.size() ); i++ )
        {
            ImGui::PushID( i );
            if( ImGui::Selectable( label( i ).c_str(), i == zoneSelected ) )
            {
                zoneSelected = i;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if( ImGui::Button( "New zone here" ) )
    {
        WeatherZone z;
        z.name = "zone " + std::to_string( zones.size() + 1 );
        if( sr.here.from >= 0 && sr.here.Main() < int( zones.size() ) )
        {
            const WeatherZone& like = zones[ sr.here.Main() ];
            z.weather = like.weather, z.sky = like.sky, z.sun = like.sun;
        }
        else
        {
            // so far one weather everywhere: that stays, as a zone around everything
            z.weather = sr.activeMap;
            z.sky     = sr.activeSky;
            WeatherZone all = z;
            all.name        = "everywhere else";
            all.boxes       = { { { -65536, -65536, -65536 }, { 65536, 65536, 65536 } } };
            zones.push_back( all );
        }
        z.boxes = { boxHere() };
        zones.push_back( z );
        zoneSelected = int( zones.size() ) - 1;
        wz.dirty     = true;
    }
    ImGui::SameLine();
    if( ImGui::Button( "Select the one I'm in" ) && sr.here.from >= 0 )
    {
        zoneSelected = sr.here.Main();
    }
    if( zoneSelected >= 0 && zoneSelected < int( zones.size() ) )
    {
        WeatherZone& z = zones[ zoneSelected ];
        ImGui::PushID( "zone" );
        char text[ 96 ];
        std::snprintf( text, sizeof( text ), "%s", z.name.c_str() );
        if( ImGui::InputText( "Name", text, sizeof( text ) ) )
        {
            z.name   = text;
            wz.dirty = true;
        }
        if( ImGui::BeginCombo( "Weather here", z.weather.c_str() ) )
        {
            auto pick = [ & ]( const std::string& name ) {
                if( ImGui::Selectable( name.c_str(), name == z.weather ) )
                {
                    z.weather = name;
                    wz.dirty  = true;
                }
            };
            ImGui::TextDisabled( "Weathers" );
            for( const auto& w : sr.file->weathers )
            {
                pick( w.name );
            }
            ImGui::Separator();
            ImGui::TextDisabled( "As it was in" );
            for( const auto& [ name, m ] : sr.file->maps )
            {
                pick( name );
            }
            ImGui::EndCombo();
        }
        wz.dirty |= ImGui::DragFloat( "Goes over within", &z.blend, 8.0f, 0.0f, 8192.0f, "%.0f units" );
        bool own = z.sun.has_value();
        if( ImGui::Checkbox( "Own sun / moon", &own ) )
        {
            z.sun    = own ? std::optional( WeatherZoneSun{ .intensity = 20.0f } ) : std::nullopt;
            wz.dirty = true;
        }
        if( z.sun )
        {
            wz.dirty |= ImGui::ColorEdit3( "Sun color", z.sun->color.data(), ImGuiColorEditFlags_Float );
            wz.dirty |= ImGui::SliderFloat( "Sun strength", &z.sun->intensity, 0.0f, 100.0f, "%.1f", ImGuiSliderFlags_Logarithmic );
            wz.dirty |= ImGui::SliderFloat( "Sun height", &z.sun->pitch, -90.0f, 0.0f, "%.0f deg" );
            wz.dirty |= ImGui::SliderFloat( "Sun direction", &z.sun->yaw, -180.0f, 180.0f, "%.0f deg" );
        }
        int gone = -1;
        for( int i = 0; i < int( z.boxes.size() ); i++ )
        {
            ImGui::PushID( i );
            WeatherZoneBox& b = z.boxes[ i ];
            float           at[ 3 ], size[ 3 ];
            for( int k = 0; k < 3; k++ )
            {
                at[ k ]   = ( b.min[ k ] + b.max[ k ] ) * 0.5f;
                size[ k ] = b.max[ k ] - b.min[ k ];
            }
            bool changed = ImGui::DragFloat3( "Box at", at, 8.0f, 0.0f, 0.0f, "%.0f" );
            changed |= ImGui::DragFloat3( "Size", size, 8.0f, 16.0f, 262144.0f, "%.0f" );
            if( changed )
            {
                for( int k = 0; k < 3; k++ )
                {
                    b.min[ k ] = at[ k ] - size[ k ] * 0.5f;
                    b.max[ k ] = at[ k ] + size[ k ] * 0.5f;
                }
                wz.dirty = true;
            }
            if( ImGui::SmallButton( "Shift+click: delete this box" ) && ImGui::GetIO().KeyShift )
            {
                gone = i;
            }
            ImGui::PopID();
        }
        if( gone >= 0 )
        {
            z.boxes.erase( z.boxes.begin() + gone );
            wz.dirty = true;
        }
        if( ImGui::Button( "Another box here" ) )
        {
            z.boxes.push_back( boxHere() );
            wz.dirty = true;
        }
        ImGui::SameLine();
        if( ImGui::Button( "Shift+click: delete the zone" ) && ImGui::GetIO().KeyShift )
        {
            zones.erase( zones.begin() + zoneSelected );
            zoneSelected = -1;
            wz.dirty     = true;
        }
        ImGui::PopID();
    }
    ImGui::Checkbox( "Show the boxes", &zonesShown );
    ImGui::Separator();

    if( zonesShown )
    {
        ImDrawList*  draw        = ImGui::GetBackgroundDrawList();
        const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
        for( int i = 0; i < int( zones.size() ); i++ )
        {
            float r, g, bl;
            ImGui::ColorConvertHSVtoRGB( std::fmod( float( i ) * 0.618f, 1.0f ), 0.65f, 1.0f, r, g, bl );
            const bool  selected = i == zoneSelected;
            const ImU32 col      = ImGui::ColorConvertFloat4ToU32( { r, g, bl, selected ? 1.0f : 0.45f } );
            for( const auto& b : zones[ i ].boxes )
            {
                for( int edge = 0; edge < 12; edge++ )
                {
                    const int axis = edge / 4, u = ( axis + 1 ) % 3, v = ( axis + 2 ) % 3;
                    // in short pieces: a long line that starts behind the camera would be missing as a whole
                    constexpr int PIECES = 24;
                    ImVec2        last{};
                    bool          lastSeen = false;
                    for( int s = 0; s <= PIECES; s++ )
                    {
                        RgFloat3D p{};
                        p.data[ axis ] = b.min[ axis ] + ( b.max[ axis ] - b.min[ axis ] ) * float( s ) / PIECES;
                        p.data[ u ]    = edge & 1 ? b.max[ u ] : b.min[ u ];
                        p.data[ v ]    = edge & 2 ? b.max[ v ] : b.min[ v ];
                        ImVec2     at{};
                        const bool seen = Project( drawInfo.view, drawInfo.fovYRadians, displaySize.x, displaySize.y, p, at );
                        if( seen && lastSeen )
                        {
                            draw->AddLine( last, at, col, selected ? 2.5f : 1.0f );
                        }
                        last     = at;
                        lastSeen = seen;
                    }
                }
            }
        }
    }
}

void RTGL1::LiveEditor::DrawWeatherPanel( const RgDrawFrameInfo& drawInfo, Scene& scene )
{
    if( !skyRuntime )
    {
        ImGui::TextDisabled( "No weather data." );
        return;
    }
    SkyRuntime& sr = *skyRuntime;
    if( !sr.file )
    {
        sr.file   = WeatherFile{};
        sr.loaded = true;
    }
    WeatherFile& wf = *sr.file;

    auto lower = []( std::string s ) {
        for( char& c : s )
        {
            c = char( std::tolower( uint8_t( c ) ) );
        }
        return s;
    };
    auto findWeather = [ & ]( const std::string& name ) {
        for( int i = 0; i < int( wf.weathers.size() ); i++ )
        {
            if( lower( wf.weathers[ i ].name ) == lower( name ) )
            {
                return i;
            }
        }
        return -1;
    };
    auto save = [ & ]( const char* what ) {
        if( WriteWeatherFile( sr.path, wf ) )
        {
            std::error_code ec;
            sr.time   = std::filesystem::last_write_time( sr.path, ec );
            sr.dirty  = false;
            skyStatus = what;
        }
        else
        {
            skyStatus = "Save failed: is rt/data/weather.json writable?";
        }
    };
    // edits save themselves once the slider / field is let go
    if( sr.dirty && !ImGui::IsAnyItemActive() )
    {
        save( "Saved." );
    }

    // behind a trigger_weather, the place it leads to is what is seen and edited
    const std::string mapKey = sr.zone.empty() ? lower( sr.activeMap ) : wf.maps.contains( sr.zone ) ? sr.zone : std::string{};
    // the first edit of a map that looks like another one starts from what is seen
    auto mapEntry = [ & ]() -> MapWeather& {
        if( !wf.maps.contains( mapKey ) )
        {
            const auto like = wf.maps.find( sr.lookLikeMap );
            const MapWeather start = like != wf.maps.end() ? like->second : MapWeather{};
            wf.maps[ mapKey ] = start;
        }
        return wf.maps[ mapKey ];
    };
    MapWeather*       mw     = nullptr;
    if( auto it = wf.maps.find( mapKey ); it != wf.maps.end() )
    {
        mw = &it->second;
    }

    DrawWeatherZones( drawInfo );

    ImGui::Text( "Map: %s", sr.activeMap.empty() ? "(none)" : sr.activeMap.c_str() );
    if( !sr.zone.empty() )
    {
        ImGui::SameLine();
        ImGui::Text( "- here with the weather of: %s", sr.zone.c_str() );
    }
    ImGui::SameLine();
    ImGui::TextDisabled( "(sky name: %s)", sr.activeSky.empty() ? "none" : sr.activeSky.c_str() );

    // the map's weather: picked here and saved at once
    {
        const char* cur = sr.activePreset >= 0 && sr.activePreset < int( wf.weathers.size() )
                              ? wf.weathers[ sr.activePreset ].name.c_str()
                              : "(none)";
        if( ImGui::BeginCombo( "Weather", cur ) )
        {
            for( int i = 0; i < int( wf.weathers.size() ); i++ )
            {
                if( ImGui::Selectable( wf.weathers[ i ].name.c_str(), i == sr.activePreset ) && !mapKey.empty() )
                {
                    mapEntry().weather = wf.weathers[ i ].name;
                    save( ( "This map now has \"" + wf.weathers[ i ].name + "\"" ).c_str() );
                    sr.loaded = false;
                }
            }
            ImGui::Separator();
            if( ImGui::Selectable( "(by the sky name, else the default)", mw && mw->weather.empty() ) && mw )
            {
                mw->weather.clear();
                if( mw->adjust.empty() )
                {
                    wf.maps.erase( mapKey );
                    mw = nullptr;
                }
                save( "This map follows its sky name again" );
                sr.loaded = false;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextDisabled( sr.activeSource == "map"        ? "(this map's pick)"
                             : sr.activeSource == "sky name" ? "(by sky name)"
                             : sr.activeSource == "default"  ? "(the default)"
                             : sr.activeSource == "preview"  ? "(previewing: rt_weather_preview)"
                                                             : "" );
    }
    if( sr.activePreset < 0 || sr.activePreset >= int( wf.weathers.size() ) )
    {
        ImGui::TextWrapped( "No weather applies to this map. Pick one above, or make one:" );
        if( ImGui::Button( "New weather" ) && !mapKey.empty() )
        {
            SkyPreset w;
            w.name = "new weather";
            wf.weathers.push_back( w );
            mapEntry().weather = w.name;
            save( "Made a new weather" );
            sr.loaded = false;
        }
        return;
    }

    SkyPreset& base = wf.weathers[ sr.activePreset ];

    // managing weathers
    if( ImGui::Button( "Duplicate" ) && !mapKey.empty() )
    {
        SkyPreset copy = base;
        std::string name = base.name + " copy";
        while( findWeather( name ) >= 0 )
        {
            name += "+";
        }
        copy.name = name;
        wf.weathers.push_back( copy );
        mapEntry().weather = name;
        save( ( "Made \"" + name + "\" for this map" ).c_str() );
        sr.loaded = false;
        return;
    }
    ImGui::SameLine();
    {
        const bool isDefault = lower( wf.defaultWeather ) == lower( base.name );
        ImGui::BeginDisabled( isDefault );
        if( ImGui::Button( isDefault ? "The default" : "Make default" ) )
        {
            wf.defaultWeather = base.name;
            save( ( "\"" + base.name + "\" is the default for maps without one" ).c_str() );
        }
        ImGui::EndDisabled();
        if( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
        {
            ImGui::SetTooltip( "The weather of maps that have none of their own and no sky-name match" );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( isDefault );
        if( ImGui::Button( "Delete" ) && ImGui::GetIO().KeyShift )
        {
            const std::string gone = base.name;
            for( auto it = wf.maps.begin(); it != wf.maps.end(); )
            {
                if( lower( it->second.weather ) == lower( gone ) )
                {
                    it->second.weather.clear();
                }
                it = it->second.weather.empty() && it->second.adjust.empty() ? wf.maps.erase( it ) : std::next( it );
            }
            std::erase_if( wf.skies, [ & ]( const auto& kv ) { return lower( kv.second ) == lower( gone ); } );
            wf.weathers.erase( wf.weathers.begin() + sr.activePreset );
            save( ( "Deleted \"" + gone + "\"" ).c_str() );
            sr.loaded = false;
            return;
        }
        ImGui::EndDisabled();
        if( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
        {
            ImGui::SetTooltip( isDefault ? "The default weather can't be deleted" : "Shift+click: delete this weather; its maps fall back to the default" );
        }
    }
    {
        if( ImGui::IsWindowAppearing() || weatherRename[ 0 ] == 0 )
        {
            std::snprintf( weatherRename, sizeof( weatherRename ), "%s", base.name.c_str() );
        }
        if( ImGui::InputText( "Name", weatherRename, sizeof( weatherRename ), ImGuiInputTextFlags_EnterReturnsTrue ) )
        {
            const std::string from = base.name, to = weatherRename;
            if( !to.empty() && to != from && findWeather( to ) < 0 )
            {
                for( auto& [ k, m ] : wf.maps )
                {
                    if( lower( m.weather ) == lower( from ) )
                    {
                        m.weather = to;
                    }
                }
                for( auto& [ k, v ] : wf.skies )
                {
                    if( lower( v ) == lower( from ) )
                    {
                        v = to;
                    }
                }
                if( lower( wf.defaultWeather ) == lower( from ) )
                {
                    wf.defaultWeather = to;
                }
                base.name = to;
                save( ( "Renamed to \"" + to + "\"" ).c_str() );
            }
        }
        if( ImGui::IsItemDeactivated() )
        {
            weatherRename[ 0 ] = 0;
        }
    }
    {
        // who uses it
        std::string users;
        for( const auto& [ k, m ] : wf.maps )
        {
            if( lower( m.weather ) == lower( base.name ) )
            {
                users += ( users.empty() ? "" : ", " ) + k;
            }
        }
        for( const auto& [ k, v ] : wf.skies )
        {
            if( lower( v ) == lower( base.name ) )
            {
                users += ( users.empty() ? "sky " : ", sky " ) + k;
            }
        }
        if( lower( wf.defaultWeather ) == lower( base.name ) )
        {
            users += users.empty() ? "every other map" : ", every other map";
        }
        ImGui::TextDisabled( "Used by: %s", users.empty() ? "(nothing)" : users.c_str() );
    }

    // what an edit changes: the weather everywhere, or this map only
    ImGui::Separator();
    int nAdjust = mw ? int( mw->adjust.size() ) : 0;
    if( ImGui::RadioButton( "Edit the weather (all its maps)", !weatherMapMode ) )
    {
        weatherMapMode = false;
    }
    ImGui::SameLine();
    if( ImGui::RadioButton( "Adjust this map only", weatherMapMode ) )
    {
        weatherMapMode = true;
    }
    if( nAdjust > 0 )
    {
        ImGui::TextColored( ImVec4( 1.0f, 0.75f, 0.3f, 1.0f ), "This map adjusts %d value%s", nAdjust, nAdjust == 1 ? "" : "s" );
        ImGui::SameLine();
        if( ImGui::SmallButton( "Clear them" ) && ImGui::GetIO().KeyShift )
        {
            mw->adjust.clear();
            save( "Cleared this map's adjustments" );
            sr.loaded = false;
        }
        if( ImGui::IsItemHovered() )
        {
            ImGui::SetTooltip( "Shift+click: this map takes the weather's values as they are" );
        }
    }
    if( !skyStatus.empty() )
    {
        ImGui::TextDisabled( "%s", skyStatus.c_str() );
    }
    ImGui::Separator();

    // the values shown: the weather's own, or this map's (adjusted) ones
    SkyPreset eff = base;
    if( mw )
    {
        ApplyWeatherAdjust( eff, mw->adjust );
    }
    const SkyPreset& shown = weatherMapMode ? eff : base;

    auto adjusted = [ & ]( const char* key ) { return mw && mw->adjust.contains( key ); };
    // a value's label: orange where this map adjusts it; in map mode a reset button
    auto decorate = [ & ]( const char* key, bool changed ) {
        if( adjusted( key ) )
        {
            if( weatherMapMode )
            {
                ImGui::SameLine();
                ImGui::PushID( key );
                if( ImGui::SmallButton( "x" ) )
                {
                    mw->adjust.erase( key );
                    sr.dirty = true;
                }
                ImGui::PopID();
                if( ImGui::IsItemHovered() )
                {
                    ImGui::SetTooltip( "Back to the weather's value" );
                }
            }
            else if( ImGui::IsItemHovered() )
            {
                ImGui::SetTooltip( "This map adjusts this value (see \"Adjust this map only\")" );
            }
        }
        if( changed )
        {
            sr.dirty = true;
            skyStatus.clear();
        }
    };
    auto setField = [ & ]( const char* key, std::vector< float > v, auto apply ) {
        if( weatherMapMode )
        {
            if( !mapKey.empty() )
            {
                mw = &mapEntry();
                wf.maps[ mapKey ].adjust[ key ] = std::move( v );
            }
        }
        else
        {
            apply( base );
        }
    };
    auto pushAdjusted = [ & ]( const char* key ) {
        const bool a = adjusted( key );
        if( a )
        {
            ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 1.0f, 0.75f, 0.3f, 1.0f ) );
        }
        return a;
    };
    auto F = [ & ]( const char* label, const char* key, float SkyPreset::*m, float lo, float hi,
                    const char* fmt = "%.3f", bool log = false, const char* tip = nullptr ) {
        float      v   = shown.*m;
        const bool pop = pushAdjusted( key );
        const bool ch  = ImGui::SliderFloat( label, &v, lo, hi, fmt, log ? ImGuiSliderFlags_Logarithmic : 0 );
        if( pop )
        {
            ImGui::PopStyleColor();
        }
        if( tip && ImGui::IsItemHovered() )
        {
            ImGui::SetTooltip( "%s", tip );
        }
        if( ch )
        {
            setField( key, { v }, [ & ]( SkyPreset& p ) { p.*m = v; } );
        }
        decorate( key, ch );
    };
    auto C = [ & ]( const char* label, const char* key, std::array< float, 3 > SkyPreset::*m, const char* tip = nullptr ) {
        std::array< float, 3 > v   = shown.*m;
        const bool             pop = pushAdjusted( key );
        const bool ch = ImGui::ColorEdit3( label, v.data(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR );
        if( pop )
        {
            ImGui::PopStyleColor();
        }
        if( tip && ImGui::IsItemHovered() )
        {
            ImGui::SetTooltip( "%s", tip );
        }
        if( ch )
        {
            setField( key, { v[ 0 ], v[ 1 ], v[ 2 ] }, [ & ]( SkyPreset& p ) { p.*m = v; } );
        }
        decorate( key, ch );
    };
    auto D = [ & ]( const char* label, const char* key, std::array< float, 3 > SkyPreset::*m ) {
        std::array< float, 3 > v   = shown.*m;
        const bool             pop = pushAdjusted( key );
        const bool             ch  = ImGui::DragFloat3( label, v.data(), 0.01f, -1.0f, 1.0f );
        if( pop )
        {
            ImGui::PopStyleColor();
        }
        if( ch )
        {
            setField( key, { v[ 0 ], v[ 1 ], v[ 2 ] }, [ & ]( SkyPreset& p ) { p.*m = v; } );
        }
        decorate( key, ch );
    };
    auto B = [ & ]( const char* label, const char* key, bool SkyPreset::*m ) {
        bool       v   = shown.*m;
        const bool pop = pushAdjusted( key );
        const bool ch  = ImGui::Checkbox( label, &v );
        if( pop )
        {
            ImGui::PopStyleColor();
        }
        if( ch )
        {
            setField( key, { v ? 1.0f : 0.0f }, [ & ]( SkyPreset& p ) { p.*m = v; } );
        }
        decorate( key, ch );
    };

    if( ImGui::CollapsingHeader( "Sky", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        ImGui::BeginDisabled( weatherMapMode );
        int mode = base.skyMode == "skybox" ? 1 : 0;
        if( ImGui::Combo( "Sky", &mode, "Procedural (below)\0The map's skybox images\0" ) )
        {
            base.skyMode = mode == 1 ? "skybox" : "procedural";
            sr.dirty     = true;
        }
        ImGui::EndDisabled();
        {
            const bool autoSky = shown.skyIntensity < 0.0f;
            bool       own     = !autoSky;
            if( ImGui::Checkbox( "##ownsky", &own ) )
            {
                const float v = own ? 1.0f : -1.0f;
                setField( "skyIntensity", { v }, [ & ]( SkyPreset& p ) { p.skyIntensity = v; } );
                sr.dirty = true;
            }
            ImGui::SameLine();
            if( own )
            {
                F( "Sky brightness", "skyIntensity", &SkyPreset::skyIntensity, 0.0f, 200.0f, "%.2f", true,
                   "How bright the sky is, and how much it lights the world" );
            }
            else
            {
                ImGui::TextDisabled( "Sky brightness: the renderer's default (tick to set)" );
            }
        }
        if( shown.skyMode != "skybox" )
        {
            F( "Overall", "brightness", &SkyPreset::brightness, 0.0f, 4.0f );
            C( "Zenith", "zenith", &SkyPreset::zenith );
            C( "Horizon", "horizon", &SkyPreset::horizon );
            F( "Horizon sharpness", "horizonSharpness", &SkyPreset::horizonSharpness, 0.05f, 3.0f );
            C( "Glow color", "glow", &SkyPreset::glow );
            F( "Glow strength", "glowStrength", &SkyPreset::glowStrength, 0.0f, 4.0f );
            F( "Glow width", "glowWidth", &SkyPreset::glowWidth, 0.01f, 1.0f );
        }
    }
    if( ImGui::CollapsingHeader( "Sun / moon" ) )
    {
        ImGui::TextDisabled( "The light" );
        C( "Light tint", "sunTint", &SkyPreset::sunTint, "Multiplies the color of the map's sun / moon light" );
        F( "Light strength", "sunStrength", &SkyPreset::sunStrength, 0.0f, 4.0f, "%.2f", false,
           "Overcast weather dims the sun; 1 keeps the map's own" );
        if( shown.skyMode != "skybox" )
        {
            ImGui::TextDisabled( "The disc in the sky" );
            B( "Is a moon (craters, phase)", "moon", &SkyPreset::moon );
            C( "Disc color", "bodyColor", &SkyPreset::bodyColor );
            F( "Disc size (deg)", "bodySize", &SkyPreset::bodySize, 0.1f, 20.0f, "%.2f" );
            F( "Disc intensity", "bodyIntensity", &SkyPreset::bodyIntensity, 0.0f, 50.0f, "%.2f", true );
            F( "Halo", "bodyHalo", &SkyPreset::bodyHalo, 0.0f, 10.0f, "%.2f" );
            D( "Direction (no map sun)", "bodyDir", &SkyPreset::bodyDir );
            F( "2nd moon size (0: off)", "moon2Size", &SkyPreset::moon2Size, 0.0f, 20.0f, "%.2f" );
            if( shown.moon2Size > 0.0f )
            {
                C( "2nd moon color", "moon2Color", &SkyPreset::moon2Color );
                F( "2nd moon intensity", "moon2Intensity", &SkyPreset::moon2Intensity, 0.0f, 20.0f, "%.2f", true );
                D( "2nd moon direction", "moon2Dir", &SkyPreset::moon2Dir );
            }
        }
        // the map's own sun light (its direction, color, brightness)
        int sun = -1;
        for( int i = 0; i < int( lights.size() ); i++ )
        {
            if( std::holds_alternative< RgDirectionalLightUploadInfo >( lights[ i ].value ) )
            {
                sun = i;
            }
        }
        if( ImGui::TreeNode( "This map's sun light" ) )
        {
            if( sun >= 0 )
            {
                ImGui::PushID( "mapsun" );
                DrawLightProperties( drawInfo, scene, sun );
                ImGui::PopID();
            }
            else
            {
                ImGui::TextWrapped( "This map has no sun / moon light. Create one in the Lights window (Create sun)." );
            }
            ImGui::TreePop();
        }
    }
    if( shown.skyMode != "skybox" && ImGui::CollapsingHeader( "Clouds" ) )
    {
        F( "Coverage", "clouds", &SkyPreset::clouds, 0.0f, 1.0f );
        F( "Opacity", "cloudOpacity", &SkyPreset::cloudOpacity, 0.0f, 1.0f );
        F( "Edge softness", "cloudSoftness", &SkyPreset::cloudSoftness, 0.01f, 1.0f );
        F( "Scale", "cloudScale", &SkyPreset::cloudScale, 0.1f, 8.0f, "%.2f", true );
        F( "Altitude (horizon squash)", "cloudAltitude", &SkyPreset::cloudAltitude, 0.01f, 1.0f );
        F( "Stretch along wind", "cloudStretch", &SkyPreset::cloudStretch, 0.5f, 8.0f, "%.2f" );
        F( "Speed", "cloudSpeed", &SkyPreset::cloudSpeed, 0.0f, 0.1f, "%.4f", true );
        C( "Own color", "cloudColor", &SkyPreset::cloudColor );
        C( "Lit color (toward the light)", "cloudLit", &SkyPreset::cloudLit );
        F( "Lit falloff", "cloudLitPower", &SkyPreset::cloudLitPower, 1.0f, 64.0f, "%.1f", true );
        F( "Cloud brightness", "cloudBrightness", &SkyPreset::cloudBrightness, 0.0f, 4.0f );
    }
    if( shown.skyMode != "skybox" && ImGui::CollapsingHeader( "Stars, horizon, water" ) )
    {
        F( "Stars", "stars", &SkyPreset::stars, 0.0f, 10.0f, "%.2f" );
        F( "Star density", "starDensity", &SkyPreset::starDensity, 0.0f, 10.0f, "%.2f" );
        F( "Star size", "starSize", &SkyPreset::starSize, 0.1f, 4.0f, "%.2f" );
        F( "Twinkle", "starTwinkle", &SkyPreset::starTwinkle, 0.0f, 2.5f, "%.2f" );
        ImGui::BeginDisabled( weatherMapMode );
        const char* kinds[] = { "none", "mountains", "forest" };
        int         k       = base.silhouette == "forest" ? 2 : base.silhouette == "none" ? 0 : 1;
        if( ImGui::Combo( "Silhouette", &k, kinds, 3 ) )
        {
            base.silhouette = kinds[ k ];
            sr.dirty        = true;
        }
        ImGui::EndDisabled();
        F( "Silhouette height", "silhouetteHeight", &SkyPreset::silhouetteHeight, 0.0f, 0.4f );
        C( "Silhouette color", "silhouetteColor", &SkyPreset::silhouetteColor );
        if( k == 2 )
        {
            F( "Forest density", "forestDensity", &SkyPreset::forestDensity, 50.0f, 3000.0f, "%.0f", true );
        }
        B( "Water below the horizon", "water", &SkyPreset::water );
        if( shown.water )
        {
            C( "Water tint", "waterTint", &SkyPreset::waterTint );
            F( "Water ripple", "waterRipple", &SkyPreset::waterRipple, 0.0f, 5.0f, "%.2f" );
            F( "Water reflection", "waterReflect", &SkyPreset::waterReflect, 0.0f, 2.0f, "%.2f" );
        }
    }
    if( ImGui::CollapsingHeader( "Fog", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        ImGui::TextDisabled( "Outdoors (weather)" );
        F( "Outdoor density", "fogDensity", &SkyPreset::fogDensity, 0.0f, 20.0f, "%.2f", true,
           "How thick the outdoor air is" );
        F( "Ground fog", "fogGround", &SkyPreset::fogGround, 0.0f, 20.0f, "%.2f", true,
           "Extra fog lying on the open ground, in valleys and over water (times outdoor density)" );
        if( shown.fogGround > 0.0f )
        {
            F( "Ground fog height", "fogGroundHeight", &SkyPreset::fogGroundHeight, 8.0f, 1024.0f, "%.0f u", true );
        }
        C( "Outdoor glow", "fogAmbient", &SkyPreset::fogAmbient, "Base glow of outdoor fog" );
        F( "Sky light", "fogSkyLight", &SkyPreset::fogSkyLight, 0.0f, 40.0f, "%.2f", true,
           "Fog under the open sky takes the sky's color" );

        ImGui::TextDisabled( "Indoors (rooms, catacombs, caves)" );
        F( "Indoor density", "fogIndoor", &SkyPreset::fogIndoor, 0.0f, 20.0f, "%.2f", true,
           "Independent fog / dust density under roofs (works even when outdoor density is 0)" );
        {
            const bool ownColor = shown.fogIndoorAmbient[ 0 ] >= 0.0f;
            bool       own      = ownColor;
            if( ImGui::Checkbox( "##ownindoorfog", &own ) )
            {
                const std::array< float, 3 > v =
                    own ? shown.fogAmbient : std::array< float, 3 >{ -1.0f, -1.0f, -1.0f };
                setField( "fogIndoorAmbient", { v[ 0 ], v[ 1 ], v[ 2 ] },
                          [ & ]( SkyPreset& p ) { p.fogIndoorAmbient = v; } );
            }
            ImGui::SameLine();
            if( own )
            {
                C( "Indoor color", "fogIndoorAmbient", &SkyPreset::fogIndoorAmbient,
                   "Base glow color of indoor fog / dust" );
            }
            else
            {
                ImGui::TextDisabled( "Indoor color: same as outdoor glow (tick to set)" );
            }
        }
        F( "Indoor glow", "fogIndoorGlow", &SkyPreset::fogIndoorGlow, 0.0f, 10.0f, "%.2f", true,
           "Brightness multiplier on indoor fog / dust glow (0: only lit by lamps)" );

        ImGui::TextDisabled( "Shape & motion" );
        F( "Banks and gaps", "fogPatchiness", &SkyPreset::fogPatchiness, 0.0f, 1.0f, "%.2f", false,
           "0: even haze .. 1: drifting banks of fog with clear air between" );
        F( "Bank size", "fogPatchSize", &SkyPreset::fogPatchSize, 10.0f, 2000.0f, "%.0f u", true );
        F( "Drift", "fogDrift", &SkyPreset::fogDrift, 0.0f, 200.0f, "%.1f u/s", true,
           "How fast the fog moves along the wind (the clouds' wind direction)" );

        ImGui::TextDisabled( "Light" );
        F( "Lamps", "fogLight", &SkyPreset::fogLight, 0.0f, 50.0f, "%.2f", true,
           "How much lamps and other lights shine in the fog" );
        F( "Halos", "fogGlow", &SkyPreset::fogGlow, 0.0f, 0.95f, "%.2f", false,
           "0: lights scatter evenly .. 1: bright halos looking toward them" );
        F( "Sun / moon", "fogSunShafts", &SkyPreset::fogSunShafts, 0.0f, 8.0f, "%.2f", false,
           "How much the sun or moon shines in the fog (volumetric shafts)" );
        F( "Reach", "fogReach", &SkyPreset::fogReach, 300.0f, 8000.0f, "%.0f u", true,
           "How far the fog is simulated: farther is coarser" );
        if( shown.skyMode != "skybox" )
        {
            ImGui::TextDisabled( "Over the sky" );
            F( "At the horizon", "fogHorizon", &SkyPreset::fogHorizon, 0.0f, 1.0f );
            F( "Overhead", "fogZenith", &SkyPreset::fogZenith, 0.0f, 1.0f );
            F( "Fade height", "fogFade", &SkyPreset::fogFade, 0.01f, 1.0f );
        }
    }
    if( ImGui::CollapsingHeader( "Rain", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        F( "Rain", "rain", &SkyPreset::rain, 0.0f, 1.0f, "%.2f", false, "0: dry .. 1: a downpour" );
        if( shown.rain > 0.0f )
        {
            {
                int        kind = std::clamp( int( shown.rainKind + 0.5f ), 0, 2 );
                const bool pop  = pushAdjusted( "rainKind" );
                const bool ch   = ImGui::Combo( "Kind", &kind, "Downpour (storm)\0Soft rain\0Drizzle\0" );
                if( pop )
                {
                    ImGui::PopStyleColor();
                }
                if( ImGui::IsItemHovered() )
                {
                    ImGui::SetTooltip( "Each its own drops, pattern, splashes and sound;\n\"Rain\" is how much of it falls" );
                }
                if( ch )
                {
                    const float v = float( kind );
                    setField( "rainKind", { v }, [ & ]( SkyPreset& p ) { p.rainKind = v; } );
                }
                decorate( "rainKind", ch );
            }
            F( "Streak length", "rainLength", &SkyPreset::rainLength, 0.2f, 3.0f, "%.2f" );
            F( "Drop brightness", "rainBrightness", &SkyPreset::rainBrightness, 0.0f, 4.0f, "%.2f" );
            F( "Wet surfaces", "rainWetness", &SkyPreset::rainWetness, 0.0f, 1.0f, "%.2f" );
            F( "Splashes", "rainSplashes", &SkyPreset::rainSplashes, 0.0f, 2.0f, "%.2f" );
            F( "Ripples on water", "rainRipples", &SkyPreset::rainRipples, 0.0f, 2.0f, "%.2f" );
            F( "Haze", "rainHaze", &SkyPreset::rainHaze, 0.0f, 3.0f, "%.2f", false, "The rain greys the air outdoors" );
        }
    }
    if( cvarHost.pfnGetValue && cvarHost.pfnSetValue &&
        ImGui::CollapsingHeader( "Rain audio", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        auto cvarSlider = [ & ]( const char* label,
                                 const char* cvarName,
                                 float       lo,
                                 float       hi,
                                 const char* fmt,
                                 const char* tip = nullptr ) {
            float v = 0.0f;
            if( !cvarHost.pfnGetValue( cvarHost.pUserData, cvarName, &v ) )
            {
                return;
            }
            if( ImGui::SliderFloat( label, &v, lo, hi, fmt ) )
            {
                cvarHost.pfnSetValue( cvarHost.pUserData, cvarName, v );
            }
            if( tip && ImGui::IsItemHovered() )
            {
                ImGui::SetTooltip( "%s", tip );
            }
        };

        cvarSlider( "Weather volume", "cl_weather_volume", 0.0f, 2.0f, "%.2f",
                    "Master volume for all rain, wind, and thunder" );

        ImGui::Spacing();
        ImGui::TextDisabled( "Soft rain (3D droplets)" );
        cvarSlider( "Rain bed", "cl_weather_rain_bed", 0.0f, 1.0f, "%.2f",
                    "Continuous distant rain air behind droplets (0 = droplets only)" );
        cvarSlider( "Rain drops / sec", "cl_weather_rain_drops_rate", 0.0f, 25.0f, "%.1f",
                    "Average soft rain droplets falling around you per second" );
        cvarSlider( "Rain drop volume", "cl_weather_rain_drops_vol", 0.0f, 1.0f, "%.2f" );
        cvarSlider( "Roof taps / sec", "cl_weather_roof_drops_rate", 0.0f, 15.0f, "%.1f",
                    "Soft overhead roof taps per second when sheltered" );

        ImGui::Spacing();
        ImGui::TextDisabled( "Drizzle (3D droplets)" );
        cvarSlider( "Drizzle bed", "cl_weather_drizzle_bed", 0.0f, 1.0f, "%.2f",
                    "Continuous air bed for drizzle (0 = droplets only)" );
        cvarSlider( "Drizzle drops / sec", "cl_weather_drizzle_drops_rate", 0.0f, 15.0f, "%.1f",
                    "Average drizzle droplets falling around you per second" );
        cvarSlider( "Drizzle drop volume", "cl_weather_drizzle_drops_vol", 0.0f, 1.0f, "%.2f" );

        ImGui::Spacing();
        ImGui::TextDisabled( "Droplet 3D scatter" );
        cvarSlider( "Min distance", "cl_weather_drops_min_dist", 12.0f, 150.0f, "%.0f" );
        cvarSlider( "Max distance", "cl_weather_drops_max_dist", 40.0f, 400.0f, "%.0f" );
        cvarSlider( "Pitch spread", "cl_weather_drops_pitch_var", 0.0f, 40.0f, "%.0f%%",
                    "Random pitch variation per droplet" );
        cvarSlider( "Double-drop chance", "cl_weather_drops_cluster", 0.0f, 0.8f, "%.2f",
                    "Chance of a soft quick second droplet (like drops off a leaf)" );

        if( ImGui::Button( "Reset rain audio defaults" ) )
        {
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_volume", 1.0f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_rain_bed", 0.16f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_rain_drops_rate", 6.5f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_rain_drops_vol", 0.26f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drizzle_bed", 0.04f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drizzle_drops_rate", 2.2f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drizzle_drops_vol", 0.18f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_roof_drops_rate", 3.5f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drops_min_dist", 45.0f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drops_max_dist", 210.0f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drops_pitch_var", 18.0f );
            cvarHost.pfnSetValue( cvarHost.pUserData, "cl_weather_drops_cluster", 0.20f );
        }
    }
    if( ImGui::CollapsingHeader( "Lightning and wind", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        F( "Lightning", "lightning", &SkyPreset::lightning, 0.0f, 1.0f, "%.2f", false, "How often it strikes" );
        if( shown.lightning > 0.0f )
        {
            F( "Flash brightness", "lightningBrightness", &SkyPreset::lightningBrightness, 0.0f, 40.0f, "%.1f", true );
            C( "Flash color", "lightningColor", &SkyPreset::lightningColor );
        }
        if( ImGui::Button( "Strike now" ) )
        {
            sr.strikeRequest = true;
        }
        F( "Storm wind", "stormWind", &SkyPreset::stormWind, 0.0f, 1.0f, "%.2f", false,
           "Gusts in the grass, trees, and fog" );
        F( "Wind direction (deg)", "cloudWind", &SkyPreset::cloudWind, -180.0f, 180.0f, "%.0f" );
    }
}

void RTGL1::LiveEditor::SetRendererHooks( std::function< void() > _drawInternals,
                                          std::function< void() > _reloadShaders )
{
    drawInternals = std::move( _drawInternals );
    reloadShaders = std::move( _reloadShaders );
}

namespace
{
constexpr const char* DEVMODE_WINDOWS_FILE = "devmode_windows.txt";

struct DevWindowEntry
{
    const char* key;
    const char* title;
    const char* shortcut;
    bool RTGL1::LiveEditor::DevWindows::*flag;
};

bool CategoryInTop( const char* category, const char* top )
{
    const size_t n = std::strlen( top );
    return std::strncmp( category, top, n ) == 0 &&
           ( category[ n ] == '\0' || category[ n ] == ' ' );
}

bool IsDevCategory( const char* category )
{
    return CategoryInTop( category, "Rendering" ) || CategoryInTop( category, "Look" ) ||
           CategoryInTop( category, "Volumetrics" );
}
} // namespace

void RTGL1::LiveEditor::LoadWindowState()
{
    windowsLoaded = true;

    std::ifstream file( overrideFolder / DEVMODE_WINDOWS_FILE );
    std::string   key;
    int           value;
    while( file >> key >> value )
    {
        const bool v = value != 0;
        if( key == "lights" ) windows.lights = v;
        else if( key == "trees" ) windows.trees = v;
        else if( key == "entities" ) windows.entities = v;
        else if( key == "map" )
        {
            windows.map = v;
            if( v ) activeTab = WorkspaceTab::Map;
        }
        else if( key == "atmosphere" ) windows.atmosphere = v;
        else if( key == "look" ) windows.look = v;
        else if( key == "rendering" ) windows.rendering = v;
        else if( key == "materials" ) windows.materials = v;
        else if( key == "surface" ) windows.surface = v;
        else if( key == "tuning" ) windows.tuning = v;
        else if( key == "debug" ) windows.debug = v;
        else if( key == "internals" ) windows.internals = v;
        else if( key == "help" ) windows.help = v;
        else if( key == "aside" ) windows.aside = value;
    }
}

void RTGL1::LiveEditor::SaveWindowState() const
{
    std::ofstream file( overrideFolder / DEVMODE_WINDOWS_FILE, std::ios::trunc );
    file << "trees " << windows.trees << "\n"
         << "entities " << windows.entities << "\n"
         << "map " << windows.map << "\n";
    file << "lights " << windows.lights << "\n"
         << "atmosphere " << windows.atmosphere << "\n"
         << "look " << windows.look << "\n"
         << "rendering " << windows.rendering << "\n"
         << "materials " << windows.materials << "\n"
         << "surface " << windows.surface << "\n"
         << "tuning " << windows.tuning << "\n"
         << "debug " << windows.debug << "\n"
         << "internals " << windows.internals << "\n"
         << "help " << windows.help << "\n"
         << "aside " << windows.aside << "\n";
}

// Whoever builds a map needs only that window. The others are put aside, and come back when it is closed
void RTGL1::LiveEditor::KeepMapWindowAlone()
{
    bool* const others[] = { &windows.lights,  &windows.atmosphere, &windows.look,  &windows.rendering, &windows.materials, &windows.surface,
                             &windows.tuning,  &windows.debug,      &windows.internals, &windows.help,  &windows.trees,     &windows.entities };
    if( windows.map == mapWindowWasOpen )
    {
        return;
    }
    for( int i = 0; i < int( std::size( others ) ); i++ )
    {
        if( windows.map )
        {
            windows.aside |= *others[ i ] ? 1 << i : 0;
            *others[ i ] = false;
        }
        else if( windows.aside & ( 1 << i ) )
        {
            *others[ i ] = true;
        }
    }
    if( !windows.map )
    {
        windows.aside = 0;
    }
    mapWindowWasOpen = windows.map;
    SaveWindowState();
}

void RTGL1::LiveEditor::DrawMainMenuBar( SceneImportExport& sceneImportExport,
                                         SceneMetaManager&  sceneMeta,
                                         TextureMetaManager& textureMeta )
{
    if( !ImGui::BeginMainMenuBar() )
    {
        return;
    }

    if( ImGui::BeginMenu( "Windows" ) )
    {
        bool changed = false;
        changed |= ImGui::MenuItem( "Lights", "1", &windows.lights );
        changed |= ImGui::MenuItem( "Weather", "2", &windows.atmosphere );
        changed |= ImGui::MenuItem( "Look and post", "3", &windows.look );
        changed |= ImGui::MenuItem( "Rendering", "4", &windows.rendering );
        changed |= ImGui::MenuItem( "Materials", "5", &windows.materials );
        changed |= ImGui::MenuItem( "Selected surface", "6", &windows.surface );
        changed |= ImGui::MenuItem( "Game tuning", "7", &windows.tuning );
        if( !MapState() )
        {
            // in a map from Blender they are things like all others
            changed |= ImGui::MenuItem( "Trees", nullptr, &windows.trees );
        }
        changed |= ImGui::MenuItem( "Map entities", nullptr, &windows.entities );
        changed |= ImGui::MenuItem( "Map building", "0", &windows.map );
        ImGui::Separator();
        changed |= ImGui::MenuItem( "Debug views", "8", &windows.debug );
        changed |= ImGui::MenuItem(
            "Renderer internals", "9", &windows.internals, static_cast< bool >( drawInternals ) );
        ImGui::Separator();
        changed |= ImGui::MenuItem( "Help", "F1", &windows.help );
        if( ImGui::MenuItem( "Close all" ) )
        {
            windows = DevWindows{};
            windows.lights = false;
            changed        = true;
        }
        if( changed )
        {
            SaveWindowState();
        }
        ImGui::EndMenu();
    }
    if( ImGui::BeginMenu( "Look preset" ) )
    {
        DrawLookPresets();
        ImGui::EndMenu();
    }

    ImGui::Separator();
    ImGui::TextUnformatted( currentMap.empty() ? "(no map)" : currentMap.c_str() );
    ImGui::Separator();
    const bool unsaved = hasUnsavedChanges || cvarCommit.IsDirty();
    ImGui::TextColored( unsaved ? ImVec4( 1, 0.55f, 0.2f, 1 ) : ImVec4( 0.45f, 1, 0.45f, 1 ),
                        unsaved ? "Unsaved" : "Saved" );
    ImGui::Separator();
    ImGui::TextDisabled( "Tab: fly   F10: exit   F1: help" );
    if( !statusMessage.empty() )
    {
        ImGui::Separator();
        ImGui::TextDisabled( "%s", statusMessage.c_str() );
    }
    ImGui::EndMainMenuBar();

    // a file changed on disk during an editor action
    const bool externalConflict =
        ( scenesDocument && scenesDocument->HasExternalConflict() ) ||
        ( globalTexturesDocument && globalTexturesDocument->HasExternalConflict() ) ||
        ( sceneTexturesDocument && sceneTexturesDocument->HasExternalConflict() ) ||
        ( gltfDocument && gltfDocument->HasExternalConflict() );
    if( externalConflict )
    {
        ImGui::SetNextWindowPos( ImVec2( ImGui::GetIO().DisplaySize.x * 0.5f, 60 ),
                                 ImGuiCond_Always,
                                 ImVec2( 0.5f, 0.0f ) );
        if( ImGui::Begin( "File conflict",
                          nullptr,
                          ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse ) )
        {
            ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 1.0f, 0.35f, 0.2f, 1.0f ) );
            ImGui::TextUnformatted( "A file changed externally during an editor action.\n"
                                    "Saving is blocked so the external edit is not overwritten." );
            ImGui::PopStyleColor();
            if( ImGui::Button( "Discard editor action and reload external files" ) )
            {
                DiscardConflictsAndReload( sceneImportExport, sceneMeta, textureMeta );
            }
        }
        ImGui::End();
    }
}

void RTGL1::LiveEditor::DrawLookPresets()
{
    if( !cvarHost.pfnListLookPresets || !cvarHost.pfnCommand )
    {
        ImGui::TextDisabled( "No presets available from the host" );
        return;
    }
    if( ImGui::IsWindowAppearing() || lookPresets.empty() )
    {
        std::array< char, 4096 > buffer{};
        cvarHost.pfnListLookPresets( cvarHost.pUserData, buffer.data(), uint32_t( buffer.size() ) );
        lookPresets.clear();
        std::string_view all( buffer.data() );
        while( !all.empty() )
        {
            const size_t end = all.find( '\n' );
            if( end != 0 )
            {
                lookPresets.emplace_back( all.substr( 0, end ) );
            }
            if( end == std::string_view::npos )
            {
                break;
            }
            all.remove_prefix( end + 1 );
        }
        std::ranges::sort( lookPresets );
    }
    if( lookPresets.empty() )
    {
        ImGui::TextDisabled( "No presets in looks/*.cfg" );
        return;
    }
    for( const std::string& name : lookPresets )
    {
        if( ImGui::MenuItem( name.c_str(), nullptr, name == activeLookPreset ) )
        {
            activeLookPreset = name;
            cvarHost.pfnCommand( cvarHost.pUserData, ( "exec looks/" + name + ".cfg" ).c_str() );
            // the preset changes cvars that the editor exports
            cvarCommit.MarkDirty();
            statusMessage = "Applied look preset " + name + " (saved as release defaults on exit)";
        }
    }
}

bool RTGL1::LiveEditor::DrawCvarControl( const RgEditorCvarDescriptor& descriptor )
{
    bool changed      = false;
    bool editFinished = false;

    ImGui::PushID( descriptor.pName );

    if( descriptor.type == RG_EDITOR_CVAR_VEC3 )
    {
        std::array< char, 128 > text{};
        float                   v[ 3 ]    = {};
        const bool              available = cvarHost.pfnGetString && cvarHost.pfnSetString &&
                                cvarHost.pfnGetString( cvarHost.pUserData,
                                                       descriptor.pName,
                                                       text.data(),
                                                       uint32_t( text.size() ) );
        if( available )
        {
            std::sscanf( text.data(), "%f %f %f", &v[ 0 ], &v[ 1 ], &v[ 2 ] );
        }
        ImGui::BeginDisabled( !available );
        ImGui::SetNextItemWidth( 260.0f );
        changed = ImGui::DragFloat3( descriptor.pLabel,
                                     v,
                                     descriptor.step,
                                     descriptor.minimum,
                                     descriptor.maximum,
                                     descriptor.pFormat ? descriptor.pFormat : "%.3f" );
        editFinished = ImGui::IsItemDeactivatedAfterEdit();
        if( ImGui::IsItemHovered() )
        {
            ImGui::SetTooltip( "%s", descriptor.pName );
        }
        ImGui::SameLine();
        const bool reset = ImGui::SmallButton( "Reset" );
        ImGui::EndDisabled();
        if( available && changed )
        {
            char value[ 128 ];
            std::snprintf( value, sizeof( value ), "%g %g %g", v[ 0 ], v[ 1 ], v[ 2 ] );
            if( cvarHost.pfnSetString( cvarHost.pUserData, descriptor.pName, value ) )
            {
                cvarCommit.MarkDirty();
            }
        }
        if( available && reset &&
            cvarHost.pfnSetString( cvarHost.pUserData, descriptor.pName, nullptr ) )
        {
            cvarCommit.MarkDirty();
            editFinished = true;
        }
        ImGui::PopID();
        return editFinished;
    }

    float      value     = 0.0f;
    const bool available =
        cvarHost.pfnGetValue( cvarHost.pUserData, descriptor.pName, &value ) != 0;

    ImGui::BeginDisabled( !available );
    ImGui::SetNextItemWidth( 260.0f );
    if( descriptor.type == RG_EDITOR_CVAR_BOOL )
    {
        bool enabledValue = value > 0.5f;
        changed           = ImGui::Checkbox( descriptor.pLabel, &enabledValue );
        value             = enabledValue ? 1.0f : 0.0f;
        editFinished      = changed;
    }
    else if( cvar_editor_logic::IsFontSizeDescriptor( descriptor ) )
    {
        int integerValue = cvar_editor_logic::NormalizeFontSize(
            static_cast< int >( std::lround( value ) ) );
        int selectedIndex = 0;
        for( int option = 0; option < cvar_editor_logic::FontSizeOptionCount(); option++ )
        {
            if( cvar_editor_logic::FontSizeOptionAt( option ) == integerValue )
            {
                selectedIndex = option;
                break;
            }
        }
        if( ImGui::BeginCombo( descriptor.pLabel,
                               cvar_editor_logic::FontSizeOptionLabelAt( selectedIndex ) ) )
        {
            for( int option = 0; option < cvar_editor_logic::FontSizeOptionCount(); option++ )
            {
                const bool selected = option == selectedIndex;
                if( ImGui::Selectable( cvar_editor_logic::FontSizeOptionLabelAt( option ),
                                       selected ) )
                {
                    integerValue = cvar_editor_logic::FontSizeOptionAt( option );
                    changed      = true;
                }
                if( selected )
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        value        = static_cast< float >( integerValue );
        editFinished = changed;
    }
    else if( descriptor.type == RG_EDITOR_CVAR_INT )
    {
        int integerValue = static_cast< int >( std::lround( value ) );
        changed          = ImGui::DragInt( descriptor.pLabel,
                                  &integerValue,
                                  std::max( descriptor.step, 0.05f ),
                                  static_cast< int >( std::lround( descriptor.minimum ) ),
                                  static_cast< int >( std::lround( descriptor.maximum ) ),
                                  descriptor.pFormat ? descriptor.pFormat : "%d" );
        value        = static_cast< float >( integerValue );
        editFinished = ImGui::IsItemDeactivatedAfterEdit();
    }
    else
    {
        changed      = ImGui::DragFloat( descriptor.pLabel,
                                    &value,
                                    descriptor.step,
                                    descriptor.minimum,
                                    descriptor.maximum,
                                    descriptor.pFormat ? descriptor.pFormat : "%.3f" );
        editFinished = ImGui::IsItemDeactivatedAfterEdit();
    }
    if( ImGui::IsItemHovered() )
    {
        ImGui::SetTooltip( "%s", descriptor.pName );
    }
    ImGui::SameLine();
    const bool reset = ImGui::SmallButton( "Reset" );
    ImGui::EndDisabled();

    if( !available )
    {
        ImGui::SameLine();
        ImGui::TextDisabled( "Unavailable" );
    }
    else if( changed )
    {
        value = cvar_editor_logic::NormalizeValue( descriptor, value );
        if( cvarHost.pfnSetValue( cvarHost.pUserData, descriptor.pName, value ) )
        {
            cvarCommit.MarkDirty();
        }
    }
    if( available && reset )
    {
        if( cvarHost.pfnSetValue( cvarHost.pUserData,
                                  descriptor.pName,
                                  cvar_editor_logic::ResetValue( descriptor ) ) )
        {
            cvarCommit.MarkDirty();
            editFinished = true;
        }
    }
    ImGui::PopID();
    return editFinished;
}

void RTGL1::LiveEditor::DrawCvarGroup( const char* topCategory, char* search, size_t searchSize )
{
    if( !cvarHost.pDescriptors || cvarHost.descriptorCount == 0 || !cvarHost.pfnGetValue ||
        !cvarHost.pfnSetValue )
    {
        ImGui::TextWrapped( "No cvar controls are available from the active host." );
        return;
    }

    ImGui::PushID( topCategory ? topCategory : "other" );
    ImGui::SetNextItemWidth( -FLT_MIN );
    ImGui::InputTextWithHint(
        "##filter", "Filter by label, category, or cvar name", search, searchSize );

    auto belongs = [ & ]( const RgEditorCvarDescriptor& d ) {
        if( !cvar_editor_logic::IsValidDescriptor( d ) )
        {
            return false;
        }
        if( topCategory ? !CategoryInTop( d.pCategory, topCategory ) : IsDevCategory( d.pCategory ) )
        {
            return false;
        }
        return TextContainsInsensitive( d.pName, search ) ||
               TextContainsInsensitive( d.pLabel, search ) ||
               TextContainsInsensitive( d.pCategory, search );
    };

    // group "A / B / C" categories by their first part, then show the rest as headers
    std::vector< std::string >  tops;
    std::vector< const char* >  categories;
    for( uint32_t i = 0; i < cvarHost.descriptorCount; i++ )
    {
        const RgEditorCvarDescriptor& d = cvarHost.pDescriptors[ i ];
        if( !belongs( d ) )
        {
            continue;
        }
        if( std::ranges::none_of( categories,
                                  [ & ]( const char* c ) { return std::strcmp( c, d.pCategory ) == 0; } ) )
        {
            categories.push_back( d.pCategory );
        }
        std::string_view cat( d.pCategory );
        std::string      top( cat.substr( 0, cat.find( " / " ) ) );
        if( std::ranges::find( tops, top ) == tops.end() )
        {
            tops.push_back( top );
        }
    }

    bool commit = false;
    for( const std::string& top : tops )
    {
        // with a single top group (Rendering, Look...), skip the extra level
        const bool nested = tops.size() > 1;
        if( nested && !ImGui::TreeNodeEx( top.c_str(),
                                          search[ 0 ] ? ImGuiTreeNodeFlags_DefaultOpen
                                                      : ImGuiTreeNodeFlags_None ) )
        {
            continue;
        }
        for( const char* category : categories )
        {
            std::string_view cat( category );
            if( cat.substr( 0, cat.find( " / " ) ) != top )
            {
                continue;
            }
            const size_t     sep   = cat.find( " / " );
            const std::string label = sep == std::string_view::npos
                                          ? std::string( cat )
                                          : std::string( cat.substr( sep + 3 ) );
            ImGui::PushID( category );
            const bool open = ImGui::CollapsingHeader(
                label.c_str(),
                ( search[ 0 ] || !nested ) ? ImGuiTreeNodeFlags_DefaultOpen
                                           : ImGuiTreeNodeFlags_None );
            if( open )
            {
                for( uint32_t i = 0; i < cvarHost.descriptorCount; i++ )
                {
                    const RgEditorCvarDescriptor& d = cvarHost.pDescriptors[ i ];
                    if( belongs( d ) && std::strcmp( d.pCategory, category ) == 0 )
                    {
                        commit |= DrawCvarControl( d );
                    }
                }
            }
            ImGui::PopID();
        }
        if( nested )
        {
            ImGui::TreePop();
        }
    }
    if( tops.empty() )
    {
        ImGui::TextDisabled( "Nothing matches the filter" );
    }
    if( commit )
    {
        CommitCvars();
    }
    ImGui::PopID();
}

void RTGL1::LiveEditor::DrawDebugPanel()
{
    if( reloadShaders && ImGui::Button( "Reload shaders", ImVec2( -FLT_MIN, 0 ) ) )
    {
        reloadShaders();
        statusMessage = "Shaders reloaded";
    }

    ImGui::Separator();
    ImGui::TextUnformatted( "Debug views (rt_debug_show)" );
    float      raw       = 0;
    const bool available = cvarHost.pfnGetValue &&
                           cvarHost.pfnGetValue( cvarHost.pUserData, "rt_debug_show", &raw );
    if( !available )
    {
        ImGui::TextDisabled( "rt_debug_show is not available" );
        return;
    }
    uint32_t flags = static_cast< uint32_t >( std::max( raw, 0.0f ) + 0.5f );

    struct Flag
    {
        uint32_t    bit;
        const char* name;
    };
    constexpr Flag lightingFlags[] = {
        { DEBUG_SHOW_FLAG_ONLY_DIRECT_DIFFUSE, "Direct diffuse only" },
        { DEBUG_SHOW_FLAG_ONLY_INDIRECT_DIFFUSE, "Indirect diffuse only" },
        { DEBUG_SHOW_FLAG_ONLY_SPECULAR, "Specular only" },
        { DEBUG_SHOW_FLAG_ALBEDO_WHITE, "White albedo" },
    };
    constexpr Flag bufferFlags[] = {
        { DEBUG_SHOW_FLAG_NORMALS, "Normals" },
        { DEBUG_SHOW_FLAG_MOTION_VECTORS, "Motion vectors" },
        { DEBUG_SHOW_FLAG_UNFILTERED_DIFFUSE, "Unfiltered direct" },
        { DEBUG_SHOW_FLAG_UNFILTERED_INDIRECT, "Unfiltered indirect" },
        { DEBUG_SHOW_FLAG_UNFILTERED_SPECULAR, "Unfiltered specular" },
        { DEBUG_SHOW_FLAG_LIGHT_GRID, "Light grid cells" },
    };

    bool changed = false;
    ImGui::TextDisabled( "Lighting" );
    for( const Flag& f : lightingFlags )
    {
        changed |= ImGui::CheckboxFlags( f.name, &flags, f.bit );
    }
    ImGui::TextDisabled( "Buffers" );
    for( const Flag& f : bufferFlags )
    {
        changed |= ImGui::CheckboxFlags( f.name, &flags, f.bit );
    }
    if( ImGui::Button( "Clear" ) )
    {
        flags   = 0;
        changed = true;
    }
    if( changed )
    {
        // a debug view, not a release default: no commit
        cvarHost.pfnSetValue( cvarHost.pUserData, "rt_debug_show", float( flags ) );
    }
}

void RTGL1::LiveEditor::DrawHelpPanel()
{
    ImGui::TextUnformatted( "Developer mode" );
    ImGui::Separator();
    ImGui::BulletText( "F10 opens and closes developer mode; F9 opens it on Game tuning." );
    ImGui::BulletText( "Tab switches between the cursor (edit) and flying; hold Shift to fly briefly." );
    ImGui::BulletText( "0 opens Map building: move areas, connect openings, close holes. See docs/map-editor.md." );
    ImGui::BulletText( "Windows menu or keys 1-9 open and close windows; layout is remembered." );
    ImGui::Separator();
    ImGui::TextUnformatted( "Where edits are saved" );
    ImGui::BulletText( "Lights: the map's glTF scene." );
    ImGui::BulletText( "Weather (sky, sun, fog, rain, lightning): rt/data/weather.json; maps pick one and adjust it." );
    ImGui::BulletText( "Per-map look (tone mapping, grade): rt/data/scenes.json (this map or defaults)." );
    ImGui::BulletText( "Materials: rt/data/textures.json (global or this map)." );
    ImGui::BulletText( "Cvars (Rendering, Look, fog, Game tuning): exported as release defaults\n"
                       "to cvar_editor.cfg, which runs after the user's config." );
    ImGui::BulletText( "Debug views are not saved." );
    ImGui::Separator();
    ImGui::TextUnformatted( "Editing lights" );
    ImGui::BulletText( "Click a light glyph or a surface to select it." );
    ImGui::BulletText( "R: move/rotate gizmo   Del: delete" );
    ImGui::BulletText( "Ctrl+C / V / D: copy / paste / duplicate   Ctrl+Z / Y: undo / redo" );
}

void RTGL1::LiveEditor::DrawDevMode( const RgDrawFrameInfo& drawInfo,
                                     Scene&                 scene,
                                     SceneImportExport&     sceneImportExport,
                                     SceneMetaManager&      sceneMeta,
                                     TextureMetaManager&    textureMeta,
                                     TextureManager&        textureManager )
{
    if( !windowsLoaded )
    {
        LoadWindowState();
        if( MapState() && !std::filesystem::exists( overrideFolder / DEVMODE_WINDOWS_FILE ) )
        {
            windows        = DevWindows{};
            windows.lights = false;
            windows.map    = true;
            requestedTab   = WorkspaceTab::Map;
        }
        mapWindowWasOpen = windows.map;
    }

    DrawMainMenuBar( sceneImportExport, sceneMeta, textureMeta );

    // windows dock around a see-through centre that keeps flying and picking
    const ImGuiID dockspace =
        ImGui::DockSpaceOverViewport( nullptr, ImGuiDockNodeFlags_PassthruCentralNode );
    if( ImGuiDockNode* node = ImGui::DockBuilderGetNode( dockspace );
        node && node->IsLeafNode() && !node->IsSplitNode() && node->Windows.Size == 0 &&
        !std::filesystem::exists( imguiIniPath ) && !defaultLayoutBuilt )
    {
        defaultLayoutBuilt = true;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::DockBuilderRemoveNode( dockspace );
        ImGui::DockBuilderAddNode( dockspace,
                                   ImGuiDockNodeFlags_DockSpace |
                                       ImGuiDockNodeFlags_PassthruCentralNode );
        ImGui::DockBuilderSetNodeSize( dockspace, viewport->WorkSize );
        ImGuiID center = dockspace;
        const ImGuiID left =
            ImGui::DockBuilderSplitNode( center, ImGuiDir_Left, 0.25f, nullptr, &center );
        const ImGuiID right =
            ImGui::DockBuilderSplitNode( center, ImGuiDir_Right, 0.33f, nullptr, &center );
        for( const char* name : { "Map building", "Lights", "Weather", "Materials", "Selected surface" } )
        {
            ImGui::DockBuilderDockWindow( name, left );
        }
        for( const char* name : { "Look and post", "Rendering", "Game tuning", "Debug views" } )
        {
            ImGui::DockBuilderDockWindow( name, right );
        }
        ImGui::DockBuilderFinish( dockspace );
    }
    sceneRect = { 0.0f, 0.0f, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y };
    if( const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode( dockspace ) )
    {
        sceneRect = { central->Pos.x,
                      central->Pos.y,
                      central->Pos.x + central->Size.x,
                      central->Pos.y + central->Size.y };
    }

    DrawBugReport();

    // number keys toggle windows when no text field has focus
    if( !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() )
    {
        // while flying, the game itself has the key and its own box
        if( ImGui::IsKeyPressed( ImGuiKey_T, false ) && !ImGui::GetIO().KeyCtrl && workspaceOpen && cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "bug_report_begin" );
            bugReport     = 1;
            bugWords[ 0 ] = 0;
        }
        bool* const byKey[] = { &windows.lights,    &windows.atmosphere, &windows.look,
                                &windows.rendering, &windows.materials,  &windows.surface,
                                &windows.tuning,    &windows.debug,      &windows.internals };
        for( int i = 0; i < int( std::size( byKey ) ); i++ )
        {
            if( ImGui::IsKeyPressed( static_cast< ImGuiKey >( ImGuiKey_1 + i ), false ) &&
                !ImGui::GetIO().KeyCtrl )
            {
                *byKey[ i ] = !*byKey[ i ];
                SaveWindowState();
            }
        }
        if( ImGui::IsKeyPressed( ImGuiKey_0, false ) && !ImGui::GetIO().KeyCtrl )
        {
            windows.map = !windows.map;
            if( windows.map )
            {
                requestedTab = WorkspaceTab::Map;
            }
            SaveWindowState();
        }
        if( ImGui::IsKeyPressed( ImGuiKey_F1, false ) )
        {
            windows.help = !windows.help;
            SaveWindowState();
        }
    }

    if( MapState() )
    {
        windows.trees = false;
    }
    KeepMapWindowAlone();

    const float top = ImGui::GetFrameHeight() + 8.0f;
    const float W   = ImGui::GetIO().DisplaySize.x;

    auto window = [ & ]( const char* title,
                         bool&       open,
                         WorkspaceTab tab,
                         ImVec2      pos,
                         ImVec2      size,
                         auto&&      body ) {
        if( &open == &windows.tuning && focusTuning )
        {
            focusTuning = false;
            ImGui::SetNextWindowFocus();
        }
        if( tab != WorkspaceTab::None && requestedTab == tab )
        {
            open = true;
            ImGui::SetNextWindowFocus();
            requestedTab = WorkspaceTab::None;
        }
        if( !open )
        {
            return;
        }
        ImGui::SetNextWindowPos( pos, ImGuiCond_FirstUseEver );
        ImGui::SetNextWindowSize( size, ImGuiCond_FirstUseEver );
        const bool wasOpen = open;
        if( ImGui::Begin( title, &open ) )
        {
            if( tab != WorkspaceTab::None &&
                ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) )
            {
                activeTab = tab;
            }
            body();
        }
        ImGui::End();
        if( wasOpen != open )
        {
            SaveWindowState();
        }
    };

    window( "Lights", windows.lights, WorkspaceTab::Lights, { 16, top }, { 480, 680 }, [ & ] {
        DrawLightPanel( drawInfo, scene );
    } );
    window( "Weather", windows.atmosphere, WorkspaceTab::None, { 510, top }, { 480, 760 }, [ & ] {
        DrawWeatherPanel( drawInfo, scene );
    } );
    window( "Look and post",
            windows.look,
            WorkspaceTab::Tonemapping,
            { W - 500, top },
            { 480, 760 },
            [ & ] {
                if( ImGui::BeginCombo( "Preset",
                                       activeLookPreset.empty() ? "(apply a preset)"
                                                                : activeLookPreset.c_str() ) )
                {
                    DrawLookPresets();
                    ImGui::EndCombo();
                }
                DrawCvarGroup( "Look", lookSearch, std::size( lookSearch ) );
                if( ImGui::CollapsingHeader( "Per-map tone mapping, grade and grain (scenes.json)" ) )
                {
                    ImGui::TextDisabled( "The scenes.json grade and grain apply only while the\n"
                                         "film look (rt_look) is off." );
                    DrawTonemappingPanel( drawInfo, sceneMeta );
                }
            } );
    window( "Rendering",
            windows.rendering,
            WorkspaceTab::None,
            { W - 500, top + 40 },
            { 480, 700 },
            [ & ] { DrawCvarGroup( "Rendering", renderSearch, std::size( renderSearch ) ); } );
    window( "Materials",
            windows.materials,
            WorkspaceTab::Textures,
            { 510, top + 40 },
            { 520, 720 },
            [ & ] { DrawTexturePanel( textureMeta, textureManager, sceneImportExport, scene ); } );
    window( "Selected surface",
            windows.surface,
            WorkspaceTab::Surface,
            { 16, top + 40 },
            { 420, 360 },
            [ & ] { DrawMeshPanel(); } );
    window( "Game tuning",
            windows.tuning,
            WorkspaceTab::None,
            { 16, top + 80 },
            { 560, 720 },
            [ & ] { DrawCvarGroup( nullptr, cvarSearch, std::size( cvarSearch ) ); } );
    window( "Debug views",
            windows.debug,
            WorkspaceTab::None,
            { W - 340, top + 80 },
            { 320, 420 },
            [ & ] { DrawDebugPanel(); } );
    if( drawInternals )
    {
        window( "Renderer internals",
                windows.internals,
                WorkspaceTab::None,
                { 60, top + 60 },
                { 900, 700 },
                [ & ] { drawInternals(); } );
    }
    window( "Trees", windows.trees, WorkspaceTab::Trees, { 16, top + 120 }, { 440, 640 }, [ & ] {
        DrawTreePanel( scene );
    } );
    window( "Map entities",
            windows.entities,
            WorkspaceTab::Entities,
            { 16, top + 100 },
            { 480, 720 },
            [ & ] { DrawEntityPanel( drawInfo, scene ); } );
    if( treeTool.requestReimport )
    {
        // rebuild the map's static scene (and its vegetation) in place, from the saved files
        treeTool.requestReimport = false;
        sceneImportExport.RequestReimport();
    }
    window( "Map building", windows.map, WorkspaceTab::Map, { 16, top + 20 }, { 460, 760 }, [ & ] {
        DrawMapPanel();
    } );
    window( "Help", windows.help, WorkspaceTab::None, { W * 0.5f - 260, top + 60 }, { 520, 420 }, [ & ] {
        DrawHelpPanel();
    } );

    HandleHotkeys( scene, sceneImportExport, sceneMeta, textureMeta );
}

void RTGL1::LiveEditor::BeginLightAction()
{
    if( lightAction )
    {
        return;
    }
    lightActionStart = lights;
    brightnessActionStart = fixtureBrightness;
    lightAction = true;
    if( gltfDocument )
    {
        gltfDocument->BeginAction();
    }
}

void RTGL1::LiveEditor::EndLightAction( bool changed, Scene& scene )
{
    if( !lightAction )
    {
        return;
    }
    changed = SerializeLights( lights ) != SerializeLights( lightActionStart );
    lightAction = false;
    if( !changed )
    {
        if( gltfDocument )
        {
            gltfDocument->CancelAction();
        }
        return;
    }
    if( !HasValidDirectionalLightSet() )
    {
        lights = std::move( lightActionStart );
        selectedLight = std::min( selectedLight, static_cast< int >( lights.size() ) - 1 );
        if( gltfDocument ) gltfDocument->CancelAction();
        ApplyLights( scene );
        statusMessage = "A map can only contain one Sun; the existing Sun was kept";
        return;
    }
    lightUndo.push_back( std::move( lightActionStart ) );
    lightRedo.clear();
    brightnessUndo.push_back( std::move( brightnessActionStart ) );
    brightnessRedo.clear();
    ApplyLights( scene );
    SaveLights();
}

bool RTGL1::LiveEditor::HasDirectionalLight( std::optional< size_t > except ) const
{
    for( size_t i = 0; i < lights.size(); i++ )
    {
        if( except && i == *except ) continue;
        if( std::holds_alternative< RgDirectionalLightUploadInfo >( lights[ i ].value ) )
            return true;
    }
    return false;
}

bool RTGL1::LiveEditor::HasValidDirectionalLightSet() const
{
    bool directionalSeen = false;
    for( const EditableLight& light : lights )
    {
        const bool directional =
            std::holds_alternative< RgDirectionalLightUploadInfo >( light.value );
        if( !live_editor_logic::AcceptUniqueDirectionalLight( directional, directionalSeen ) )
            return false;
    }
    return true;
}

void RTGL1::LiveEditor::RefreshUnsavedStatus()
{
    const auto pending = []( const std::unique_ptr< LiveEditorDocument >& document ) {
        return document && ( document->IsDirty() || document->IsInAction() );
    };
    hasUnsavedChanges = lightAction || pending( scenesDocument ) ||
                        pending( globalTexturesDocument ) ||
                        pending( sceneTexturesDocument ) || pending( gltfDocument );
}

std::string RTGL1::LiveEditor::DescribeVolumetricSource() const
{
    const EditableLight* marked = nullptr;
    for( const EditableLight& light : lights )
    {
        if( LightExtra( light.value ).isVolumetric )
        {
            if( marked ) return "multiple marked lights";
            marked = &light;
        }
    }
    return marked ? marked->name : "none";
}

bool RTGL1::LiveEditor::NormalizeVolumetric( std::optional< size_t > preferred )
{
    if( lights.empty() ) return false;

    std::vector< live_editor_logic::VolumetricCandidate > candidates;
    candidates.reserve( lights.size() );
    size_t markedCount = 0;
    for( const EditableLight& light : lights )
    {
        const bool marked = LightExtra( light.value ).isVolumetric != 0;
        markedCount += marked ? 1 : 0;
        candidates.push_back( {
            .marked = marked,
            .directional = std::holds_alternative< RgDirectionalLightUploadInfo >( light.value ),
            .intensity = LightIntensity( light.value ),
        } );
    }

    std::optional< size_t > chosen;
    if( markedCount == 1 )
    {
        chosen = live_editor_logic::SelectVolumetricCandidate( candidates, true, preferred );
    }
    else if( markedCount > 1 )
    {
        chosen = live_editor_logic::SelectVolumetricCandidate( candidates, true, preferred );
    }
    else
    {
        chosen = live_editor_logic::SelectVolumetricCandidate( candidates, false, preferred );
    }

    bool changed = false;
    for( size_t i = 0; i < lights.size(); i++ )
    {
        RgLightExtraInfo& extra = LightExtra( lights[ i ].value );
        extra.exists = true;
        const bool shouldBeMarked = chosen && i == *chosen;
        if( ( extra.isVolumetric != 0 ) != shouldBeMarked )
        {
            extra.isVolumetric = shouldBeMarked;
            changed = true;
        }
    }
    return changed;
}

void RTGL1::LiveEditor::ShowVolumetricChange( std::string_view previous )
{
    const std::string current = DescribeVolumetricSource();
    if( previous == current ) return;
    statusMessage = "Volumetric source changed: " + std::string( previous ) + " -> " + current;
    if( gltfDocument && gltfDocument->IsDirty() )
        statusMessage += " (unsaved)";
    else
        statusMessage += " (saved)";
}

void RTGL1::LiveEditor::NormalizeVolumetricAfterLoad( Scene& scene )
{
    normalizeVolumetricOnNextFrame = false;
    const std::string previous = DescribeVolumetricSource();
    if( !NormalizeVolumetric() ) return;

    ApplyLights( scene );
    // looking is not a change: a file would take the lights over from the map
    if( gltfDocument && !gltfDocument->IsOnDisk() ) return;
    if( gltfDocument ) gltfDocument->BeginAction();
    if( SaveLights() ) needsGltfMirror = false;
    ShowVolumetricChange( previous );
}

void RTGL1::LiveEditor::UndoLights( Scene& scene )
{
    if( lightUndo.empty() )
    {
        return;
    }
    const std::string previousVolumetric = DescribeVolumetricSource();
    lightRedo.push_back( lights );
    lights = std::move( lightUndo.back() );
    lightUndo.pop_back();
    if( !brightnessUndo.empty() )
    {
        brightnessRedo.push_back( fixtureBrightness );
        fixtureBrightness = std::move( brightnessUndo.back() );
        brightnessUndo.pop_back();
    }
    selectedLight = std::min( selectedLight, static_cast< int >( lights.size() ) - 1 );
    NormalizeVolumetric();
    ApplyLights( scene );
    if( gltfDocument )
    {
        gltfDocument->BeginAction();
    }
    SaveLights();
    ShowVolumetricChange( previousVolumetric );
}

void RTGL1::LiveEditor::RedoLights( Scene& scene )
{
    if( lightRedo.empty() )
    {
        return;
    }
    const std::string previousVolumetric = DescribeVolumetricSource();
    lightUndo.push_back( lights );
    lights = std::move( lightRedo.back() );
    lightRedo.pop_back();
    if( !brightnessRedo.empty() )
    {
        brightnessUndo.push_back( fixtureBrightness );
        fixtureBrightness = std::move( brightnessRedo.back() );
        brightnessRedo.pop_back();
    }
    selectedLight = std::min( selectedLight, static_cast< int >( lights.size() ) - 1 );
    NormalizeVolumetric();
    ApplyLights( scene );
    if( gltfDocument )
    {
        gltfDocument->BeginAction();
    }
    SaveLights();
    ShowVolumetricChange( previousVolumetric );
}

uint64_t RTGL1::LiveEditor::NewLightId()
{
    for( ;; )
    {
        const uint64_t candidate = ( uint64_t( mapSerial ) << 32 ) | lightIdCounter++;
        const std::string text = std::to_string( candidate );
        if( std::ranges::none_of( lights,
                                 [ & ]( const EditableLight& light ) {
                                     return light.id == text || LightId( light.value ) == candidate;
                                 } ) )
        {
            return candidate;
        }
    }
}

void RTGL1::LiveEditor::DuplicateSelectedLight( Scene& scene )
{
    if( selectedLight < 0 || selectedLight >= static_cast< int >( lights.size() ) ) return;
    const std::string previousVolumetric = DescribeVolumetricSource();
    BeginLightAction();
    EditableLight copy = lights[ selectedLight ];
    const bool transferVolumetric = LightExtra( copy.value ).isVolumetric != 0;
    const uint64_t id = NewLightId();
    copy.id = std::to_string( id );
    copy.name += " copy";
    std::visit( [ id ]( auto& value ) { value.uniqueID = id; }, copy.value );
    lights.push_back( std::move( copy ) );
    selectedLight = static_cast< int >( lights.size() ) - 1;
    NormalizeVolumetric( transferVolumetric
                             ? std::optional< size_t >( static_cast< size_t >( selectedLight ) )
                             : std::nullopt );
    EndLightAction( true, scene );
    ShowVolumetricChange( previousVolumetric );
}

void RTGL1::LiveEditor::DeleteSelectedLight( Scene& scene )
{
    if( selectedLight < 0 || selectedLight >= static_cast< int >( lights.size() ) ) return;
    const std::string previousVolumetric = DescribeVolumetricSource();
    BeginLightAction();
    lights.erase( lights.begin() + selectedLight );
    selectedLight = std::min( selectedLight, static_cast< int >( lights.size() ) - 1 );
    NormalizeVolumetric();
    EndLightAction( true, scene );
    ShowVolumetricChange( previousVolumetric );
}

void RTGL1::LiveEditor::CopySelectedLight()
{
    if( selectedLight < 0 || selectedLight >= static_cast< int >( lights.size() ) )
        return;

    lightClipboard = lights[ selectedLight ];
    const std::string serialized =
        json_parser::MakeEditorLightClipboard( ToEditorGltfLight( *lightClipboard ) );
    if( serialized.empty() )
    {
        statusMessage = "Failed to serialize copied light";
        return;
    }

    ImGui::SetClipboardText( serialized.c_str() );
    statusMessage = "Copied light to clipboard: " + lightClipboard->name;
}

void RTGL1::LiveEditor::PasteSelectedLight( Scene& scene )
{
    if( selectedLight < 0 || selectedLight >= static_cast< int >( lights.size() ) )
    {
        return;
    }

    if( const char* clipboardText = ImGui::GetClipboardText();
        clipboardText && clipboardText[ 0 ] != '\0' )
    {
        if( auto copied = json_parser::ReadEditorLightClipboard( clipboardText ) )
        {
            lightClipboard = FromEditorGltfLight( *copied );
        }
        else
        {
            statusMessage = "Clipboard does not contain an RT editor light";
            return;
        }
    }
    else if( !lightClipboard )
    {
        statusMessage = "No copied light available";
        return;
    }

    const std::string previousVolumetric = DescribeVolumetricSource();
    BeginLightAction();
    EditableLight& target = lights[ selectedLight ];
    const uint64_t targetId = LightId( target.value );
    const RgFloat3D targetPosition = LightPosition( target.value, target.nodePosition );
    const RgFloat3D targetNodePosition = target.nodePosition;

    EditableLight replacement = *lightClipboard;
    replacement.id = target.id;
    replacement.nodePosition = targetNodePosition;
    std::visit( [ targetId ]( auto& value ) { value.uniqueID = targetId; }, replacement.value );
    if( auto* point = std::get_if< RgSphericalLightUploadInfo >( &replacement.value ) )
        point->position = targetPosition;
    if( auto* spot = std::get_if< RgSpotLightUploadInfo >( &replacement.value ) )
        spot->position = targetPosition;

    const bool transferVolumetric = LightExtra( replacement.value ).isVolumetric != 0;
    target = std::move( replacement );
    NormalizeVolumetric( transferVolumetric
                             ? std::optional< size_t >( static_cast< size_t >( selectedLight ) )
                             : std::nullopt );
    EndLightAction( true, scene );
    ShowVolumetricChange( previousVolumetric );
}

void RTGL1::LiveEditor::CopyAtmosphere()
{
    atmosphereClipboard = EditorAtmosphere{
        .sky = sceneEdit.sky,
        .forceSkyPlainColor = sceneEdit.forceSkyPlainColor,
        .scatter = sceneEdit.scatter,
        .volumeFar = sceneEdit.volumeFar,
        .volumeAssymetry = sceneEdit.volumeAssymetry,
        .volumeLightMultiplier = sceneEdit.volumeLightMultiplier,
        .volumeAmbient = sceneEdit.volumeAmbient,
        .volumeUnderwaterColor = sceneEdit.volumeUnderwaterColor,
    };
    const std::string serialized =
        json_parser::MakeEditorAtmosphereClipboard( *atmosphereClipboard );
    if( serialized.empty() )
    {
        statusMessage = "Failed to serialize atmosphere settings";
        return;
    }

    ImGui::SetClipboardText( serialized.c_str() );
    statusMessage = "Copied atmosphere settings to clipboard: " + currentMap;
}

void RTGL1::LiveEditor::PasteAtmosphere( SceneMetaManager& manager )
{
    if( !scenesDocument )
    {
        return;
    }

    if( const char* clipboardText = ImGui::GetClipboardText();
        clipboardText && clipboardText[ 0 ] != '\0' )
    {
        if( auto copied = json_parser::ReadEditorAtmosphereClipboard( clipboardText ) )
        {
            atmosphereClipboard = std::move( *copied );
        }
        else
        {
            statusMessage = "Clipboard does not contain RT editor atmosphere settings";
            return;
        }
    }
    else if( !atmosphereClipboard )
    {
        statusMessage = "No copied atmosphere settings available";
        return;
    }

    const EditorAtmosphere& pasted = *atmosphereClipboard;
    scenesDocument->BeginAction();
    std::string error;
    auto setFloat = [ & ]( std::string_view field, const std::optional< float >& value ) {
        const std::string json = value ? JsonFloat( *value ) : std::string{};
        return scenesDocument->SetArrayObjectField(
            "array",
            "sceneName",
            currentMap,
            field,
            value ? std::optional< std::string_view >( json ) : std::nullopt,
            error );
    };
    auto setColor = [ & ]( std::string_view field,
                           const std::optional< std::array< float, 3 > >& value ) {
        const std::string json = value ? JsonArray( *value ) : std::string{};
        return scenesDocument->SetArrayObjectField(
            "array",
            "sceneName",
            currentMap,
            field,
            value ? std::optional< std::string_view >( json ) : std::nullopt,
            error );
    };

    const bool changed =
        setFloat( "sky", pasted.sky ) &&
        setColor( "forceSkyPlainColor", pasted.forceSkyPlainColor ) &&
        setFloat( "scatter", pasted.scatter ) &&
        setFloat( "volumeFar", pasted.volumeFar ) &&
        setFloat( "volumeAssymetry", pasted.volumeAssymetry ) &&
        setFloat( "volumeLightMultiplier", pasted.volumeLightMultiplier ) &&
        setColor( "volumeAmbient", pasted.volumeAmbient ) &&
        setColor( "volumeUnderwaterColor", pasted.volumeUnderwaterColor );
    if( !changed )
    {
        scenesDocument->CancelAction();
        statusMessage = error;
        return;
    }

    const bool saved = scenesDocument->EndActionAndSave( ValidateScenes, error );
    sceneEdit.sky = pasted.sky;
    sceneEdit.forceSkyPlainColor = pasted.forceSkyPlainColor;
    sceneEdit.scatter = pasted.scatter;
    sceneEdit.volumeFar = pasted.volumeFar;
    sceneEdit.volumeAssymetry = pasted.volumeAssymetry;
    sceneEdit.volumeLightMultiplier = pasted.volumeLightMultiplier;
    sceneEdit.volumeAmbient = pasted.volumeAmbient;
    sceneEdit.volumeUnderwaterColor = pasted.volumeUnderwaterColor;
    manager.SetLiveOverride( currentMap, sceneEdit );

    if( saved )
    {
        statusMessage = "Pasted atmosphere settings into " + currentMap + " and saved";
    }
    else
    {
        statusMessage = error;
        hasUnsavedChanges = true;
    }
}

void RTGL1::LiveEditor::UndoSceneSettings( SceneMetaManager& manager, bool redo )
{
    if( !scenesDocument ) return;
    std::string error;
    const bool changed = redo ? scenesDocument->Redo( ValidateScenes, error )
                              : scenesDocument->Undo( ValidateScenes, error );
    if( changed )
    {
        manager.ClearLiveOverrides();
        manager.OnFileChanged( FileType::JSON, manager.GetPath() );
        sceneEdit = manager.AccessConfig( currentMap, true ).value_or( SceneMeta{} );
        sceneEdit.sceneName = currentMap;
        manager.SetLiveOverride( currentMap, sceneEdit );
        globalSceneEdit = manager.AccessConfig( currentMap, false ).value_or( SceneMeta{} );
        manager.SetLiveOverride( {}, globalSceneEdit, false );
        statusMessage = redo ? "Redid scene settings action and saved"
                             : "Undid scene settings action and saved";
    }
    else if( !error.empty() )
    {
        statusMessage = error;
    }
}

void RTGL1::LiveEditor::UndoTexture( TextureMetaManager& manager,
                                     SceneImportExport& sceneImportExport,
                                     bool redo )
{
    LiveEditorDocument* document =
        texturePerScene ? sceneTexturesDocument.get() : globalTexturesDocument.get();
    if( !document ) return;
    std::string error;
    const bool changed = redo ? document->Redo( ValidateTextures, error )
                              : document->Undo( ValidateTextures, error );
    if( changed )
    {
        manager.ClearLiveOverrides();
        manager.RereadFromFiles( std::string_view( currentMap ) );
        if( !selectedTexture.empty() )
        {
            textureEdit = manager.AccessConfig( selectedTexture, texturePerScene )
                              .value_or( TextureMetaConfig{} );
            textureEdit.textureName = selectedTexture;
            textureEditPerScene = texturePerScene;
        }
        sceneImportExport.RequestReimport();
        statusMessage = redo ? "Redid texture action and saved"
                             : "Undid texture action and saved";
    }
    else if( !error.empty() )
    {
        statusMessage = error;
    }
}

void RTGL1::LiveEditor::HandleHotkeys( Scene& scene,
                                       SceneImportExport& sceneImportExport,
                                       SceneMetaManager& sceneMeta,
                                       TextureMetaManager& textureMeta )
{
    ImGuiIO& io = ImGui::GetIO();
    const bool popupOpen = ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup );

    if( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) && !popupOpen &&
        !ImGui::IsAnyItemActive() && IsMapToolActive() )
    {
        MapEscape();
    }
    else if( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) && !popupOpen &&
             !ImGui::IsAnyItemActive() )
    {
        selectedLight = -1;
        selectedSurface = {};
        requestedTab = WorkspaceTab::None;
        statusMessage = "Selection cleared";
    }

    if( io.WantTextInput || ImGui::IsAnyItemActive() || popupOpen || ImGuizmo::IsUsing() )
    {
        return;
    }

    const bool control = io.KeyCtrl;
    const bool hasEntityGizmo = activeTab == WorkspaceTab::Entities &&
                                ( entityTool.selKind == EntitySelectionKind::Pickup ||
                                  entityTool.selKind == EntitySelectionKind::Corpse ) &&
                                entityTool.selIndex >= 0;
    if( !control && ImGui::IsKeyPressed( ImGuiKey_R, false ) &&
        ( selectedLight >= 0 || hasEntityGizmo ) )
    {
        rotateGizmo = !rotateGizmo;
        statusMessage = rotateGizmo ? "Rotate gizmo" : "Move gizmo";
    }
    if( !control && ImGui::IsKeyPressed( ImGuiKey_Delete, false ) )
    {
        if( activeTab == WorkspaceTab::Trees )
        {
            auto& trees = scene.GetTreeEditData().trees;
            if( treeTool.selected >= 0 && treeTool.selected < int( trees.size() ) )
            {
                auto before = trees;
                trees.erase( trees.begin() + treeTool.selected );
                treeTool.selected = -1;
                CommitTrees( scene, std::move( before ) );
            }
        }
        else if( activeTab == WorkspaceTab::Entities )
        {
            DeleteSelectedEntity();
        }
        else if( activeTab == WorkspaceTab::Map )
        {
            MapDelete();
        }
        else
        {
            DeleteSelectedLight( scene );
        }
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_C, false ) )
    {
        if( activeTab == WorkspaceTab::Lights && selectedLight >= 0 &&
            selectedLight < static_cast< int >( lights.size() ) )
            CopySelectedLight();
        if( activeTab == WorkspaceTab::Atmosphere ) CopyAtmosphere();
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_V, false ) )
    {
        if( activeTab == WorkspaceTab::Lights ) PasteSelectedLight( scene );
        if( activeTab == WorkspaceTab::Atmosphere ) PasteAtmosphere( sceneMeta );
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_D, false ) )
    {
        if( activeTab == WorkspaceTab::Entities )
            DuplicateSelectedEntity();
        else if( activeTab != WorkspaceTab::Map )
            DuplicateSelectedLight( scene );
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_Z, false ) )
    {
        if( activeTab == WorkspaceTab::Lights ) UndoLights( scene );
        if( activeTab == WorkspaceTab::Map ) MapCommand( "undo" );
        if( activeTab == WorkspaceTab::Trees ) UndoTrees( scene, false );
        if( activeTab == WorkspaceTab::Entities ) UndoEntities( false );
        if( activeTab == WorkspaceTab::Atmosphere ||
            activeTab == WorkspaceTab::Tonemapping )
            UndoSceneSettings( sceneMeta, false );
        if( activeTab == WorkspaceTab::Textures )
            UndoTexture( textureMeta, sceneImportExport, false );
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_Y, false ) )
    {
        if( activeTab == WorkspaceTab::Lights ) RedoLights( scene );
        if( activeTab == WorkspaceTab::Map ) MapCommand( "redo" );
        if( activeTab == WorkspaceTab::Trees ) UndoTrees( scene, true );
        if( activeTab == WorkspaceTab::Entities ) UndoEntities( true );
        if( activeTab == WorkspaceTab::Atmosphere ||
            activeTab == WorkspaceTab::Tonemapping )
            UndoSceneSettings( sceneMeta, true );
        if( activeTab == WorkspaceTab::Textures )
            UndoTexture( textureMeta, sceneImportExport, true );
    }
}

void RTGL1::LiveEditor::DrawLightPanel( const RgDrawFrameInfo& drawInfo, Scene& scene )
{
    float inverseView[ 16 ];
    Matrix::Inverse( inverseView, drawInfo.view );
    const RgFloat3D createPosition{ inverseView[ 12 ] - inverseView[ 8 ] * 64.0f,
                                    inverseView[ 13 ] - inverseView[ 9 ] * 64.0f,
                                    inverseView[ 14 ] - inverseView[ 10 ] * 64.0f };
    const RgFloat3D createDirection = Utils::SafeNormalize(
        { -inverseView[ 8 ], -inverseView[ 9 ], -inverseView[ 10 ] },
        { 0, 0, -1 } );
    if( ImGui::Button( "Create point" ) )
    {
        const std::string previousVolumetric = DescribeVolumetricSource();
        BeginLightAction();
        const uint64_t id = NewLightId();
        lights.push_back( { .id = std::to_string( id ),
                            .name = "Point light",
                            .value = MakeLight( 0,
                                                id,
                                                createPosition,
                                                { 0, 0, -1 },
                                                0xFFFFFFFF,
                                                500.0f,
                                                { .exists = true },
                                                defaultEmitterRadius ),
                            .nodePosition = createPosition } );
        selectedLight = static_cast< int >( lights.size() ) - 1;
        NormalizeVolumetric( static_cast< size_t >( selectedLight ) );
        EndLightAction( true, scene );
        ShowVolumetricChange( previousVolumetric );
    }
    ImGui::SameLine();
    if( ImGui::Button( "Create spot" ) )
    {
        const std::string previousVolumetric = DescribeVolumetricSource();
        BeginLightAction();
        const uint64_t id = NewLightId();
        lights.push_back( { .id = std::to_string( id ),
                            .name = "Spot light",
                             .value = MakeLight( 1,
                                                 id,
                                                 createPosition,
                                                 createDirection,
                                                0xFFFFFFFF,
                                                500.0f,
                                                { .exists = true },
                                                defaultEmitterRadius ),
                            .nodePosition = createPosition } );
        selectedLight = static_cast< int >( lights.size() ) - 1;
        NormalizeVolumetric( static_cast< size_t >( selectedLight ) );
        EndLightAction( true, scene );
        ShowVolumetricChange( previousVolumetric );
    }
    ImGui::SameLine();
    const bool hasSun = HasDirectionalLight();
    ImGui::BeginDisabled( hasSun );
    if( ImGui::Button( "Create sun" ) )
    {
        const std::string previousVolumetric = DescribeVolumetricSource();
        BeginLightAction();
        const uint64_t id = NewLightId();
        lights.push_back( { .id = std::to_string( id ),
                            .name = "Directional light",
                             .value = MakeLight( 2,
                                                 id,
                                                 createPosition,
                                                 createDirection,
                                                 0xFFFFFFFF,
                                                3.0f,
                                                { .exists = true } ),
                            .nodePosition = createPosition } );
        selectedLight = static_cast< int >( lights.size() ) - 1;
        NormalizeVolumetric( static_cast< size_t >( selectedLight ) );
        EndLightAction( true, scene );
        ShowVolumetricChange( previousVolumetric );
    }
    if( hasSun && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
        ImGui::SetTooltip( "This map already has a Sun" );
    ImGui::EndDisabled();

    ImGui::BeginChild( "LightList", ImVec2( 0, 150 ), true );
    ImGuiListClipper lightClipper;
    lightClipper.Begin( static_cast< int >( lights.size() ) );
    while( lightClipper.Step() )
    {
        for( int i = lightClipper.DisplayStart; i < lightClipper.DisplayEnd; i++ )
        {
            std::string label = lights[ i ].name + "##" + lights[ i ].id;
            if( ImGui::Selectable( label.c_str(), selectedLight == i ) )
            {
                selectedLight = i;
                selectedSurface = {};
            }
        }
    }
    ImGui::EndChild();

    ImGui::BeginDisabled( lightUndo.empty() );
    if( ImGui::Button( "Undo" ) ) UndoLights( scene );
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled( lightRedo.empty() );
    if( ImGui::Button( "Redo" ) ) RedoLights( scene );
    ImGui::EndDisabled();

    DrawFixtureBrightness( scene );

    if( selectedLight < 0 || selectedLight >= static_cast< int >( lights.size() ) )
    {
        ImGui::TextDisabled( "Select a light or click a light glyph in flight mode." );
        return;
    }
    DrawLightProperties( drawInfo, scene, selectedLight );
}

void RTGL1::LiveEditor::DrawLightProperties( const RgDrawFrameInfo& drawInfo, Scene& scene, int index )
{
    if( index < 0 || index >= static_cast< int >( lights.size() ) )
    {
        return;
    }
    EditableLight& editable = lights[ index ];
    char name[ 128 ];
    std::snprintf( name, std::size( name ), "%s", editable.name.c_str() );
    if( ImGui::InputText( "Name", name, std::size( name ), ImGuiInputTextFlags_EnterReturnsTrue ) )
    {
        editable.name = name;
    }
    if( ImGui::IsItemActivated() ) BeginLightAction();
    const bool nameDeactivated = ImGui::IsItemDeactivated();
    const bool nameEdited      = ImGui::IsItemDeactivatedAfterEdit();
    if( nameDeactivated )
    {
        if( nameEdited ) editable.name = name;
        EndLightAction( nameEdited, scene );
    }

    int type = std::strcmp( LightType( editable.value ), "point" ) == 0 ? 0
               : std::strcmp( LightType( editable.value ), "spot" ) == 0 ? 1
                                                                          : 2;
    const char* types[] = { "Point", "Spot", "Directional" };
    if( ImGui::Combo( "Type", &type, types, 3 ) )
    {
        BeginLightAction();
        float sourceRadius = defaultEmitterRadius;
        if( const auto* point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
            sourceRadius = point->radius;
        if( const auto* spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
            sourceRadius = spot->radius;
        editable.value = MakeLight( type,
                                    LightId( editable.value ),
                                    LightPosition( editable.value, editable.nodePosition ),
                                    LightDirection( editable.value ),
                                    LightColor( editable.value ),
                                    LightIntensity( editable.value ),
                                    LightExtra( editable.value ),
                                    sourceRadius );
        NormalizeVolumetric();
        EndLightAction( true, scene );
    }

    RgFloat3D position = LightPosition( editable.value, editable.nodePosition );
    const bool positionChanged = ImGui::DragFloat3( "Translation", position.data, 1.0f );
    if( ImGui::IsItemActivated() ) BeginLightAction();
    if( positionChanged )
    {
        editable.nodePosition = position;
        if( auto point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
            point->position = position;
        if( auto spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
            spot->position = position;
        ApplyLights( scene );
    }
    if( ImGui::IsItemDeactivated() )
        EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );

    RgFloat3D direction = LightDirection( editable.value );
    const bool directionChanged =
        ImGui::DragFloat3( "Direction", direction.data, 0.01f, -1.0f, 1.0f );
    if( ImGui::IsItemActivated() ) BeginLightAction();
    if( directionChanged )
    {
        direction = Utils::SafeNormalize( direction, { 0, 0, -1 } );
        if( auto sun = std::get_if< RgDirectionalLightUploadInfo >( &editable.value ) )
            sun->direction = direction;
        if( auto spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
            spot->direction = direction;
        ApplyLights( scene );
    }
    if( ImGui::IsItemDeactivated() )
        EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );

    auto colorBytes = Utils::UnpackColor4DPacked32Components( LightColor( editable.value ) );
    float color[] = { colorBytes[ 0 ] / 255.0f,
                      colorBytes[ 1 ] / 255.0f,
                      colorBytes[ 2 ] / 255.0f };
    const bool colorChanged = ImGui::ColorEdit3( "Color", color );
    if( ImGui::IsItemActivated() ) BeginLightAction();
    if( colorChanged )
    {
        LightColor( editable.value ) = Utils::PackColorFromFloat( color[ 0 ], color[ 1 ], color[ 2 ], 1 );
        ApplyLights( scene );
    }
    if( ImGui::IsItemDeactivated() )
        EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );

    const bool intensityChanged = ImGui::DragFloat(
        "Intensity", &LightIntensity( editable.value ), 1000.0f, 0.0f, 1000000.0f, "%.0f" );
    if( ImGui::IsItemActivated() ) BeginLightAction();
    if( intensityChanged )
    {
        LightIntensity( editable.value ) =
            live_editor_logic::IntegerIntensity( LightIntensity( editable.value ) );
        ApplyLights( scene );
    }
    if( ImGui::IsItemDeactivated() )
        EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );

    if( auto point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
    {
        const bool radiusChanged =
            ImGui::DragFloat( "Emitter radius (game units)", &point->radius, 0.01f, 0.0f, 10000.0f );
        if( ImGui::IsItemHovered() )
            ImGui::SetTooltip( "Point lights sample a spherical emitter. Flux is distributed over pi*r^2; very small radii create concentrated, noisy emitters. 0.05 metres equals %.3f game units on this map.", defaultEmitterRadius );
        if( ImGui::IsItemActivated() ) BeginLightAction();
        if( radiusChanged )
        {
            ApplyLights( scene );
        }
        if( ImGui::IsItemDeactivated() )
            EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
    }
    if( auto spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
    {
        const bool radiusChanged =
            ImGui::DragFloat( "Emitter radius (game units)", &spot->radius, 0.01f, 0.0f, 10000.0f );
        if( ImGui::IsItemHovered() )
            ImGui::SetTooltip( "Spotlights sample a disk perpendicular to their direction. Flux is distributed over pi*r^2; very small radii create concentrated, noisy emitters. 0.05 metres equals %.3f game units on this map.", defaultEmitterRadius );
        if( ImGui::IsItemActivated() ) BeginLightAction();
        if( radiusChanged )
        {
            ApplyLights( scene );
        }
        if( ImGui::IsItemDeactivated() )
            EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
        const bool innerChanged = ImGui::SliderAngle( "Inner cone", &spot->angleInner, 0, 89 );
        if( ImGui::IsItemActivated() ) BeginLightAction();
        if( innerChanged )
        {
            spot->angleInner = std::min( spot->angleInner, spot->angleOuter );
            ApplyLights( scene );
        }
        if( ImGui::IsItemDeactivated() )
            EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
        const bool outerChanged = ImGui::SliderAngle( "Outer cone", &spot->angleOuter, 0, 89 );
        if( ImGui::IsItemActivated() ) BeginLightAction();
        if( outerChanged )
        {
            spot->angleOuter = std::max( spot->angleOuter, spot->angleInner );
            ApplyLights( scene );
        }
        if( ImGui::IsItemDeactivated() )
            EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
    }
    if( auto sun = std::get_if< RgDirectionalLightUploadInfo >( &editable.value ) )
    {
        const bool angularChanged = ImGui::DragFloat( "Angular diameter (degrees)",
                                                       &sun->angularDiameterDegrees,
                                                       0.01f,
                                                       0.0f,
                                                       180.0f );
        if( ImGui::IsItemActivated() ) BeginLightAction();
        if( angularChanged )
        {
            ApplyLights( scene );
        }
        if( ImGui::IsItemDeactivated() )
            EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
    }

    auto& extra = LightExtra( editable.value );
    extra.exists = true;
    const bool lightstyleChanged = ImGui::SliderInt( "Lightstyle", &extra.lightstyle, 0, 255 );
    if( ImGui::IsItemActivated() ) BeginLightAction();
    if( lightstyleChanged )
    {
        ApplyLights( scene );
    }
    if( ImGui::IsItemDeactivated() )
        EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
    {
        // fill ("ambient") light: shadowed, but no highlights and no volumetric scattering
        const char* modes[] = { "Auto (floating = fill)", "Fill light", "Normal light" };
        int         mode    = extra.ambient > 0 ? 1 : extra.ambient < 0 ? 2 : 0;
        if( ImGui::Combo( "Fill light", &mode, modes, 3 ) )
        {
            BeginLightAction();
            extra.ambient = mode == 1 ? 1 : mode == 2 ? -1 : 0;
            EndLightAction( true, scene );
        }
        if( ImGui::IsItemHovered() )
        {
            ImGui::SetTooltip( "A fill light brightens without glinting: it keeps its shadows, but makes no\n"
                               "specular highlights and doesn't light the volumetric fog. Auto: a light more\n"
                               "than 40 units from any geometry is one (applied when the map loads)." );
        }
    }
    bool volumetric = extra.isVolumetric != 0;
    if( ImGui::Checkbox( "Volumetric source", &volumetric ) )
    {
        const std::string previousVolumetric = DescribeVolumetricSource();
        BeginLightAction();
        extra.isVolumetric = volumetric;
        NormalizeVolumetric( volumetric
                                 ? std::optional< size_t >( static_cast< size_t >( index ) )
                                 : std::nullopt );
        EndLightAction( true, scene );
        ShowVolumetricChange( previousVolumetric );
        if( previousVolumetric == DescribeVolumetricSource() && !volumetric )
            statusMessage = "A volumetric source is required while lights exist";
    }

    if( ImGui::Button( "Duplicate" ) )
    {
        selectedLight = index;
        DuplicateSelectedLight( scene );
        return;
    }
    ImGui::SameLine();
    if( ImGui::Button( "Delete" ) )
    {
        selectedLight = index;
        DeleteSelectedLight( scene );
        return;
    }

    // In-viewport transform gizmo. Translation is retained even for a sun node,
    // where it intentionally has no illumination effect.
    RgTransform transform = Utils::MakeTransform( position, direction );
    float matrix[ 16 ] = RG_TRANSFORM_TO_GLTF_MATRIX( transform );
    float projection[ 16 ];
    ImGuiIO& io = ImGui::GetIO();
    Matrix::MakeProjectionMatrix( projection,
                                  io.DisplaySize.x / io.DisplaySize.y,
                                  drawInfo.fovYRadians,
                                  drawInfo.cameraNear,
                                  drawInfo.cameraFar );
    projection[ 1 * 4 + 1 ] = -projection[ 1 * 4 + 1 ];
    ImGuizmo::SetOrthographic( false );
    ImGuizmo::SetDrawlist( ImGui::GetForegroundDrawList() );
    ImGuizmo::SetRect( 0, 0, io.DisplaySize.x, io.DisplaySize.y );
    if( ImGui::RadioButton( "Move gizmo", !rotateGizmo ) )
        rotateGizmo = false;
    ImGui::SameLine();
    if( ImGui::RadioButton( "Rotate gizmo", rotateGizmo ) )
        rotateGizmo = true;
    const ImGuizmo::OPERATION operation =
        rotateGizmo ? ImGuizmo::ROTATE : ImGuizmo::TRANSLATE;
    const bool wasUsing = ImGuizmo::IsUsing();
    ImGuizmo::Manipulate( drawInfo.view,
                          projection,
                          operation,
                          ImGuizmo::WORLD,
                          matrix );
    const bool isUsing = ImGuizmo::IsUsing();
    if( isUsing && !wasUsing ) BeginLightAction();
    if( isUsing )
    {
        editable.nodePosition = { matrix[ 12 ], matrix[ 13 ], matrix[ 14 ] };
        RgFloat3D newDirection = Utils::SafeNormalize( { matrix[ 8 ], matrix[ 9 ], matrix[ 10 ] },
                                                       { 0, 0, -1 } );
        if( auto point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
            point->position = editable.nodePosition;
        if( auto spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
        {
            spot->position = editable.nodePosition;
            spot->direction = newDirection;
        }
        if( auto sun = std::get_if< RgDirectionalLightUploadInfo >( &editable.value ) )
            sun->direction = newDirection;
        ApplyLights( scene );
    }
    if( !isUsing && wasUsing ) EndLightAction( true, scene );
}

bool RTGL1::LiveEditor::SaveSceneField( std::string_view field,
                                        std::optional< std::string_view > value,
                                        bool perScene )
{
    if( !scenesDocument ) return false;
    if( !scenesDocument->IsInAction() ) scenesDocument->BeginAction();
    std::string error;
    const bool changed = perScene
        ? scenesDocument->SetArrayObjectField(
              "array", "sceneName", currentMap, field, value, error )
        : scenesDocument->SetRootObjectField( "defaults", field, value, error );
    if( !changed ||
        !scenesDocument->EndActionAndSave( ValidateScenes, error ) )
    {
        statusMessage = error;
        hasUnsavedChanges = true;
        return false;
    }
    statusMessage = "Saved scene settings action";
    return true;
}

void RTGL1::LiveEditor::DrawAtmospherePanel( SceneMetaManager& manager )
{
    auto reloadEditorValue = [ & ] {
        manager.ClearLiveOverrides();
        manager.OnFileChanged( FileType::JSON, manager.GetPath() );
        sceneEdit = manager.AccessConfig( currentMap, true ).value_or( SceneMeta{} );
        sceneEdit.sceneName = currentMap;
        manager.SetLiveOverride( currentMap, sceneEdit );
        globalSceneEdit = manager.AccessConfig( currentMap, false ).value_or( SceneMeta{} );
        manager.SetLiveOverride( {}, globalSceneEdit, false );
    };
    if( scenesDocument )
    {
        std::string error;
        ImGui::BeginDisabled( !scenesDocument->CanUndo() );
        if( ImGui::Button( "Undo atmosphere" ) )
        {
            if( scenesDocument->Undo( ValidateScenes, error ) )
            {
                reloadEditorValue();
                statusMessage = "Undid atmosphere action and saved";
            }
            else if( !error.empty() ) statusMessage = error;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled( !scenesDocument->CanRedo() );
        if( ImGui::Button( "Redo atmosphere" ) )
        {
            if( scenesDocument->Redo( ValidateScenes, error ) )
            {
                reloadEditorValue();
                statusMessage = "Redid atmosphere action and saved";
            }
            else if( !error.empty() ) statusMessage = error;
        }
        ImGui::EndDisabled();
    }

    if( ImGui::Button( "Copy atmosphere" ) ) CopyAtmosphere();
    ImGui::SameLine();
    if( ImGui::Button( "Paste atmosphere" ) ) PasteAtmosphere( manager );

    auto optionalFloat = [ & ]( const char* label,
                                const char* field,
                                std::optional< float >& value,
                                float defaultValue,
                                float minimum,
                                float maximum ) {
        bool used = value.has_value();
        ImGui::PushID( field );
        if( ImGui::Checkbox( "Used", &used ) )
        {
            value = used ? std::optional< float >( defaultValue ) : std::nullopt;
            manager.SetLiveOverride( currentMap, sceneEdit );
            const std::string json = value ? JsonFloat( *value ) : std::string{};
            SaveSceneField( field, value ? std::optional< std::string_view >( json ) : std::nullopt );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( !used );
        float edit = value.value_or( defaultValue );
        if( ImGui::DragFloat( label, &edit, ( maximum - minimum ) / 500.0f, minimum, maximum ) )
        {
            if( ImGui::IsItemActivated() && scenesDocument ) scenesDocument->BeginAction();
            value = std::clamp( edit, minimum, maximum );
            manager.SetLiveOverride( currentMap, sceneEdit );
        }
        if( ImGui::IsItemDeactivatedAfterEdit() && value )
        {
            const std::string json = JsonFloat( *value );
            SaveSceneField( field, json );
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    };
    auto optionalColor = [ & ]( const char* label,
                                const char* field,
                                std::optional< std::array< float, 3 > >& value ) {
        bool used = value.has_value();
        ImGui::PushID( field );
        if( ImGui::Checkbox( "Used", &used ) )
        {
            value = used ? std::optional( std::array< float, 3 >{ 1, 1, 1 } ) : std::nullopt;
            manager.SetLiveOverride( currentMap, sceneEdit );
            const std::string json = value ? JsonArray( *value ) : std::string{};
            SaveSceneField( field, value ? std::optional< std::string_view >( json ) : std::nullopt );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( !used );
        std::array< float, 3 > edit = value.value_or( std::array< float, 3 >{ 1, 1, 1 } );
        if( ImGui::ColorEdit3( label, edit.data(), ImGuiColorEditFlags_Float ) )
        {
            if( ImGui::IsItemActivated() && scenesDocument ) scenesDocument->BeginAction();
            for( float& c : edit ) c = std::clamp( c, 0.0f, 1.0f );
            value = edit;
            manager.SetLiveOverride( currentMap, sceneEdit );
        }
        if( ImGui::IsItemDeactivatedAfterEdit() && value )
        {
            const std::string json = JsonArray( *value );
            SaveSceneField( field, json );
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    };

    ImGui::TextWrapped( "Unused values fall back to renderer defaults." );
    optionalFloat( "Sky multiplier", "sky", sceneEdit.sky, 1.0f, 0.0f, 100.0f );
    optionalColor( "Forced sky color", "forceSkyPlainColor", sceneEdit.forceSkyPlainColor );
    optionalFloat( "Scattering", "scatter", sceneEdit.scatter, 0.0f, 0.0f, 100.0f );
    optionalFloat( "Volumetric distance", "volumeFar", sceneEdit.volumeFar, 1000.0f, 0.001f, 1000000.0f );
    optionalFloat( "Asymmetry", "volumeAssymetry", sceneEdit.volumeAssymetry, 0.0f, 0.0f, 1.0f );
    optionalFloat( "Light multiplier", "volumeLightMultiplier", sceneEdit.volumeLightMultiplier, 1.0f, 0.0f, 1000.0f );
    optionalColor( "Ambient color", "volumeAmbient", sceneEdit.volumeAmbient );
    optionalColor( "Underwater tint", "volumeUnderwaterColor", sceneEdit.volumeUnderwaterColor );
}

void RTGL1::LiveEditor::DrawTonemappingPanel( const RgDrawFrameInfo& drawInfo,
                                              SceneMetaManager& manager )
{
    const auto& tonemapping = AccessParams< RgDrawFrameTonemappingParams >( drawInfo );
    const auto& bloom = AccessParams< RgDrawFrameBloomParams >( drawInfo );
    const auto& postEffects = AccessParams< RgDrawFramePostEffectsParams >( drawInfo );
    const auto asArray = []( const RgFloat3D& value ) {
        return std::array{ value.data[ 0 ], value.data[ 1 ], value.data[ 2 ] };
    };
    auto reloadEditorValue = [ & ] {
        manager.ClearLiveOverrides();
        manager.OnFileChanged( FileType::JSON, manager.GetPath() );
        sceneEdit = manager.AccessConfig( currentMap, true ).value_or( SceneMeta{} );
        sceneEdit.sceneName = currentMap;
        manager.SetLiveOverride( currentMap, sceneEdit );
        globalSceneEdit = manager.AccessConfig( currentMap, false ).value_or( SceneMeta{} );
        manager.SetLiveOverride( {}, globalSceneEdit, false );
    };

    const char* scopes[] = { "Global defaults", "Current map override" };
    int scope = toneEditPerScene ? 1 : 0;
    if( ImGui::Combo( "Values", &scope, scopes, int( std::size( scopes ) ) ) )
        toneEditPerScene = scope == 1;

    SceneMeta& toneEdit = toneEditPerScene ? sceneEdit : globalSceneEdit;
    const SceneMeta inherited = toneEditPerScene
        ? manager.AccessConfig( currentMap, false ).value_or( SceneMeta{} )
        : SceneMeta{};
    auto preview = [ & ] {
        manager.SetLiveOverride( toneEditPerScene ? currentMap : std::string{},
                                 toneEdit,
                                 toneEditPerScene );
    };
    auto inheritedBool = [ & ]( std::optional< bool > SceneMeta::* field,
                                bool rendererDefault ) {
        const auto& value = inherited.*field;
        return toneEditPerScene && value ? *value : rendererDefault;
    };
    auto inheritedFloat = [ & ]( std::optional< float > SceneMeta::* field,
                                 float rendererDefault ) {
        const auto& value = inherited.*field;
        return toneEditPerScene && value ? *value : rendererDefault;
    };
    auto inheritedVector = [ & ](
                               std::optional< std::array< float, 3 > > SceneMeta::* field,
                               std::array< float, 3 > rendererDefault ) {
        const auto& value = inherited.*field;
        return toneEditPerScene && value ? *value : rendererDefault;
    };
    if( scenesDocument )
    {
        std::string error;
        ImGui::BeginDisabled( !scenesDocument->CanUndo() );
        if( ImGui::Button( "Undo tone mapping" ) )
        {
            if( scenesDocument->Undo( ValidateScenes, error ) )
            {
                reloadEditorValue();
                statusMessage = "Undid scene settings action and saved";
            }
            else if( !error.empty() ) statusMessage = error;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled( !scenesDocument->CanRedo() );
        if( ImGui::Button( "Redo tone mapping" ) )
        {
            if( scenesDocument->Redo( ValidateScenes, error ) )
            {
                reloadEditorValue();
                statusMessage = "Redid scene settings action and saved";
            }
            else if( !error.empty() ) statusMessage = error;
        }
        ImGui::EndDisabled();
    }

    auto optionalBool = [ & ]( const char* label,
                               const char* field,
                               std::optional< bool >& value,
                               bool defaultValue,
                               const char* tooltip ) {
        bool used = value.has_value();
        ImGui::PushID( field );
        if( ImGui::Checkbox( "Used", &used ) )
        {
            value = used ? std::optional< bool >( defaultValue ) : std::nullopt;
            preview();
            const std::string json = value ? ( *value ? "true" : "false" ) : "";
            SaveSceneField( field,
                            value ? std::optional< std::string_view >( json ) : std::nullopt,
                            toneEditPerScene );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( !used );
        bool edit = value.value_or( defaultValue );
        if( ImGui::Checkbox( label, &edit ) )
        {
            value = edit;
            preview();
            SaveSceneField( field, edit ? "true" : "false", toneEditPerScene );
        }
        if( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
            ImGui::SetTooltip( "%s", tooltip );
        ImGui::EndDisabled();
        ImGui::PopID();
    };
    auto optionalFloat = [ & ]( const char* label,
                                const char* field,
                                std::optional< float >& value,
                                float defaultValue,
                                float minimum,
                                float maximum,
                                const char* tooltip ) {
        bool used = value.has_value();
        ImGui::PushID( field );
        if( ImGui::Checkbox( "Used", &used ) )
        {
            value = used ? std::optional< float >( std::clamp( defaultValue,
                                                               minimum,
                                                               maximum ) )
                         : std::nullopt;
            preview();
            const std::string json = value ? JsonFloat( *value ) : std::string{};
            SaveSceneField( field,
                            value ? std::optional< std::string_view >( json ) : std::nullopt,
                            toneEditPerScene );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( !used );
        float edit = value.value_or( defaultValue );
        if( ImGui::DragFloat( label,
                              &edit,
                              std::max( ( maximum - minimum ) / 500.0f, 0.001f ),
                              minimum,
                              maximum ) )
        {
            if( ImGui::IsItemActivated() && scenesDocument ) scenesDocument->BeginAction();
            value = std::clamp( edit, minimum, maximum );
            preview();
        }
        if( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
            ImGui::SetTooltip( "%s", tooltip );
        if( ImGui::IsItemDeactivatedAfterEdit() && value )
        {
            const std::string json = JsonFloat( *value );
            SaveSceneField( field, json, toneEditPerScene );
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    };
    auto optionalVector = [ & ]( const char* label,
                                 const char* field,
                                 std::optional< std::array< float, 3 > >& value,
                                 std::array< float, 3 > defaultValue,
                                 float minimum,
                                 float maximum,
                                 bool normalizeCrosstalk,
                                 const char* tooltip ) {
        bool used = value.has_value();
        ImGui::PushID( field );
        if( ImGui::Checkbox( "Used", &used ) )
        {
            value = used ? std::optional( defaultValue ) : std::nullopt;
            preview();
            const std::string json = value ? JsonArray( *value ) : std::string{};
            SaveSceneField( field,
                            value ? std::optional< std::string_view >( json ) : std::nullopt,
                            toneEditPerScene );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( !used );
        auto edit = value.value_or( defaultValue );
        if( ImGui::DragFloat3( label, edit.data(), 0.01f, minimum, maximum ) )
        {
            if( ImGui::IsItemActivated() && scenesDocument ) scenesDocument->BeginAction();
            for( float& channel : edit ) channel = std::clamp( channel, minimum, maximum );
            if( normalizeCrosstalk )
                edit = live_editor_logic::NormalizeCrosstalk( edit );
            value = edit;
            preview();
        }
        if( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
            ImGui::SetTooltip( "%s", tooltip );
        if( ImGui::IsItemDeactivatedAfterEdit() && value )
        {
            const std::string json = JsonArray( *value );
            SaveSceneField( field, json, toneEditPerScene );
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    };

    ImGui::TextWrapped( toneEditPerScene
        ? "Unused map values inherit global defaults, then renderer values. Changes preview live and save when an interaction ends."
        : "Unused global values inherit renderer values. Changes preview live and save when an interaction ends." );

    if( ImGui::CollapsingHeader( "Exposure", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalBool(
            "Freeze eye adaptation",
            "tonemapDisableEyeAdaptation",
            toneEdit.tonemapDisableEyeAdaptation,
            inheritedBool( &SceneMeta::tonemapDisableEyeAdaptation,
                           tonemapping.disableEyeAdaptation != 0 ),
            "Stops updating the measured scene luminance at its current value. This is not a manual exposure control." );
        optionalFloat( "Minimum EV100",
                       "tonemapEv100Min",
                       toneEdit.tonemapEv100Min,
                       inheritedFloat( &SceneMeta::tonemapEv100Min, tonemapping.ev100Min ),
                       -3.0f,
                       tonemapping.ev100Max,
                       "Brightest exposure the adaptation range may select. Lower EV100 produces a brighter image." );
        optionalFloat( "Maximum EV100",
                       "tonemapEv100Max",
                       toneEdit.tonemapEv100Max,
                       inheritedFloat( &SceneMeta::tonemapEv100Max, tonemapping.ev100Max ),
                       tonemapping.ev100Min,
                       16.0f,
                       "Darkest exposure the adaptation range may select. Higher EV100 produces a darker image." );
        optionalFloat( "White point",
                       "tonemapWhitePoint",
                       toneEdit.tonemapWhitePoint,
                       inheritedFloat( &SceneMeta::tonemapWhitePoint,
                                       tonemapping.luminanceWhitePoint ),
                       0.01f,
                       1000.0f,
                       "Luminance mapped to display white. Larger values preserve more highlight detail." );
    }

    if( ImGui::CollapsingHeader( "Color mapping", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalVector( "RGB saturation adjustment",
                        "tonemapSaturation",
                        toneEdit.tonemapSaturation,
                        inheritedVector( &SceneMeta::tonemapSaturation,
                                         asArray( tonemapping.saturation ) ),
                        -1.0f,
                        1.0f,
                        false,
                        "Per-channel saturation adjustment: -1 removes that channel's saturation, 0 is neutral, and positive values increase it." );
        optionalVector( "RGB highlight crosstalk",
                        "tonemapCrosstalk",
                        toneEdit.tonemapCrosstalk,
                        inheritedVector( &SceneMeta::tonemapCrosstalk,
                                         asArray( tonemapping.crosstalk ) ),
                        0.001f,
                        1.0f,
                        true,
                        "Controls how saturated highlights roll toward white. The strongest channel is normalized to 1; lower companion channels preserve more colored highlights." );
    }

    if( ImGui::CollapsingHeader( "Color grading", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalBool( "Enable color grading",
                      "colorGradeEnabled",
                      toneEdit.colorGradeEnabled,
                      inheritedBool( &SceneMeta::colorGradeEnabled, false ),
                      "Applies the display-referred grade after tonemapping and bloom, before the HUD." );
        optionalFloat( "Global saturation",
                       "colorGradeSaturation",
                       toneEdit.colorGradeSaturation,
                       inheritedFloat( &SceneMeta::colorGradeSaturation, 0.0f ),
                       -1.0f,
                       1.0f,
                       "-1 is monochrome, 0 is neutral, and positive values increase saturation." );
        optionalFloat( "Global vibrance",
                       "colorGradeVibrance",
                       toneEdit.colorGradeVibrance,
                       inheritedFloat( &SceneMeta::colorGradeVibrance, 0.0f ),
                       -1.0f,
                       1.0f,
                       "Adjusts muted colors more strongly than already-saturated colors." );
        optionalFloat( "Temperature",
                       "colorGradeTemperature",
                       toneEdit.colorGradeTemperature,
                       inheritedFloat( &SceneMeta::colorGradeTemperature, 0.0f ),
                       -1.0f,
                       1.0f,
                       "Negative is cooler; positive is warmer." );
        optionalFloat( "Tint",
                       "colorGradeTint",
                       toneEdit.colorGradeTint,
                       inheritedFloat( &SceneMeta::colorGradeTint, 0.0f ),
                       -1.0f,
                       1.0f,
                       "Negative moves toward magenta; positive moves toward green." );

        ImGui::Separator();
        ImGui::TextUnformatted( "Selective red / blood" );
        ImGui::TextWrapped( "The hue, saturation, and luminance gates isolate blood-red pixels without lifting orange or skin-toned hues." );
        optionalFloat( "Hue center (degrees)",
                       "colorGradeRedHueCenter",
                       toneEdit.colorGradeRedHueCenter,
                       inheritedFloat( &SceneMeta::colorGradeRedHueCenter, 0.0f ),
                       -180.0f,
                       180.0f,
                       "0 is pure red. Move this slightly negative for crimson or positive toward orange." );
        optionalFloat( "Core half-width (degrees)",
                       "colorGradeRedHueWidth",
                       toneEdit.colorGradeRedHueWidth,
                       inheritedFloat( &SceneMeta::colorGradeRedHueWidth, 8.0f ),
                       0.0f,
                       90.0f,
                       "Hue range receiving the full selective-red adjustment." );
        optionalFloat( "Edge softness (degrees)",
                       "colorGradeRedHueSoftness",
                       toneEdit.colorGradeRedHueSoftness,
                       inheritedFloat( &SceneMeta::colorGradeRedHueSoftness, 12.0f ),
                       0.0f,
                       90.0f,
                       "Feathering beyond the core range. Reduce it if orange is affected." );
        optionalFloat( "Minimum source saturation",
                       "colorGradeRedMinSaturation",
                       toneEdit.colorGradeRedMinSaturation,
                       inheritedFloat( &SceneMeta::colorGradeRedMinSaturation, 0.25f ),
                       0.0f,
                       1.0f,
                       "Rejects neutral and weakly colored pixels before selective-red grading." );
        optionalFloat( "Minimum luminance",
                       "colorGradeRedMinLuminance",
                       toneEdit.colorGradeRedMinLuminance,
                       inheritedFloat( &SceneMeta::colorGradeRedMinLuminance, 0.0f ),
                       0.0f,
                       1.0f,
                       "Lower boundary of the selective-red luminance range." );
        optionalFloat( "Maximum luminance",
                       "colorGradeRedMaxLuminance",
                       toneEdit.colorGradeRedMaxLuminance,
                       inheritedFloat( &SceneMeta::colorGradeRedMaxLuminance, 1.0f ),
                       0.0f,
                       1.0f,
                       "Upper boundary; lower it to avoid bright orange-red lights." );
        optionalFloat( "Red exposure (EV)",
                       "colorGradeRedExposure",
                       toneEdit.colorGradeRedExposure,
                       inheritedFloat( &SceneMeta::colorGradeRedExposure, 0.0f ),
                       -4.0f,
                       4.0f,
                       "Brightness adjustment applied only inside the selective-red mask." );
        optionalFloat( "Red saturation",
                       "colorGradeRedSaturation",
                       toneEdit.colorGradeRedSaturation,
                       inheritedFloat( &SceneMeta::colorGradeRedSaturation, 0.0f ),
                       -1.0f,
                       2.0f,
                       "Saturation adjustment applied only inside the selective-red mask." );
        optionalFloat( "Red hue shift (degrees)",
                       "colorGradeRedHueShift",
                       toneEdit.colorGradeRedHueShift,
                       inheritedFloat( &SceneMeta::colorGradeRedHueShift, 0.0f ),
                       -90.0f,
                       90.0f,
                       "Shifts only the selected reds around the hue wheel." );
    }

    if( ImGui::CollapsingHeader( "Film grain", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalBool( "Enable film grain",
                      "filmGrainEnabled",
                      toneEdit.filmGrainEnabled,
                      inheritedBool( &SceneMeta::filmGrainEnabled, false ),
                      "Applies animated multiplicative Gaussian grain before the HUD." );
        optionalFloat( "Intensity",
                       "filmGrainIntensity",
                       toneEdit.filmGrainIntensity,
                       inheritedFloat( &SceneMeta::filmGrainIntensity, 0.5f ),
                       0.0f,
                       1.0f,
                       "Visibility of the grain." );
        optionalFloat( "Variance",
                       "filmGrainVariance",
                       toneEdit.filmGrainVariance,
                       inheritedFloat( &SceneMeta::filmGrainVariance, 0.5f ),
                       0.0f,
                       1.0f,
                       "Spread of the Gaussian noise; lower values are smoother." );
        optionalFloat( "Mean",
                       "filmGrainMean",
                       toneEdit.filmGrainMean,
                       inheritedFloat( &SceneMeta::filmGrainMean, 0.5f ),
                       0.0f,
                       1.0f,
                       "Bias of the noise distribution. 0.5 is brightness-neutral." );
        optionalFloat( "Signal-to-noise ratio",
                       "filmGrainSignalToNoise",
                       toneEdit.filmGrainSignalToNoise,
                       inheritedFloat( &SceneMeta::filmGrainSignalToNoise, 6.0f ),
                       0.0f,
                       16.0f,
                       "Higher values suppress grain more strongly in bright pixels; 0 disables luminance weighting." );
        optionalFloat( "Grain size (pixels)",
                       "filmGrainSize",
                       toneEdit.filmGrainSize,
                       inheritedFloat( &SceneMeta::filmGrainSize, 1.0f ),
                       0.5f,
                       8.0f,
                       "Size of each noise cell in output pixels." );
        optionalFloat( "Color amount",
                       "filmGrainColorAmount",
                       toneEdit.filmGrainColorAmount,
                       inheritedFloat( &SceneMeta::filmGrainColorAmount, 0.0f ),
                       0.0f,
                       1.0f,
                       "0 gives monochrome grain; 1 gives independent RGB grain." );
        optionalFloat( "Animation speed",
                       "filmGrainAnimationSpeed",
                       toneEdit.filmGrainAnimationSpeed,
                       inheritedFloat( &SceneMeta::filmGrainAnimationSpeed, 1.0f ),
                       0.0f,
                       4.0f,
                       "0 freezes the grain pattern; 1 updates at film-like speed." );
    }

    if( ImGui::CollapsingHeader( "Depth of field" ) )
    {
        optionalBool( "Enable depth of field",
                      "dofEnabled",
                      toneEdit.dofEnabled,
                      inheritedBool( &SceneMeta::dofEnabled, false ),
                      "Uses the ray-traced world-depth buffer; the HUD remains sharp." );
        optionalFloat( "Focus distance (game units)",
                       "dofFocusDistance",
                       toneEdit.dofFocusDistance,
                       inheritedFloat( &SceneMeta::dofFocusDistance, 256.0f ),
                       0.001f,
                       1000000.0f,
                       "Distance from the camera to the center of the sharp plane." );
        optionalFloat( "Focus range (game units)",
                       "dofFocusRange",
                       toneEdit.dofFocusRange,
                       inheritedFloat( &SceneMeta::dofFocusRange, 128.0f ),
                       0.001f,
                       1000000.0f,
                       "Half-width of the sharp zone and the following blur transition." );
        optionalFloat( "Near blur strength",
                       "dofNearStrength",
                       toneEdit.dofNearStrength,
                       inheritedFloat( &SceneMeta::dofNearStrength, 1.0f ),
                       0.0f,
                       1.0f,
                       "Strength for geometry nearer than the focus plane." );
        optionalFloat( "Far blur strength",
                       "dofFarStrength",
                       toneEdit.dofFarStrength,
                       inheritedFloat( &SceneMeta::dofFarStrength, 1.0f ),
                       0.0f,
                       1.0f,
                       "Strength for geometry farther than the focus plane." );
        optionalFloat( "Maximum blur radius (pixels)",
                       "dofMaxBlurPixels",
                       toneEdit.dofMaxBlurPixels,
                       inheritedFloat( &SceneMeta::dofMaxBlurPixels, 12.0f ),
                       0.0f,
                       32.0f,
                       "Maximum output-resolution gather radius." );
        optionalFloat( "Sample count",
                       "dofSampleCount",
                       toneEdit.dofSampleCount,
                       inheritedFloat( &SceneMeta::dofSampleCount, 16.0f ),
                       4.0f,
                       24.0f,
                       "Higher values smooth the blur at a proportional GPU cost." );
    }

    if( ImGui::CollapsingHeader( "Lens" ) )
    {
        const float engineChromaticAberration =
            postEffects.pChromaticAberration
                ? postEffects.pChromaticAberration->intensity
                : 0.0f;
        optionalFloat( "Chromatic aberration",
                       "chromaticAberrationIntensity",
                       toneEdit.chromaticAberrationIntensity,
                       inheritedFloat( &SceneMeta::chromaticAberrationIntensity,
                                       engineChromaticAberration ),
                       0.0f,
                       2.0f,
                       "Overrides the existing engine effect. 0 disables it; small values around 0.02-0.1 are usually enough." );
    }

    if( ImGui::CollapsingHeader( "Bloom", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        ImGui::TextWrapped( "Bloom intensity 0 disables the bloom pass." );
        optionalFloat( "Intensity",
                       "bloomIntensity",
                       toneEdit.bloomIntensity,
                       inheritedFloat( &SceneMeta::bloomIntensity, bloom.bloomIntensity ),
                       0.0f,
                       10.0f,
                       "Overall strength of the blurred highlight contribution." );
        optionalFloat( "Input threshold",
                       "bloomInputThreshold",
                       toneEdit.bloomInputThreshold,
                       inheritedFloat( &SceneMeta::bloomInputThreshold,
                                       bloom.inputThreshold ),
                       0.0f,
                       100.0f,
                       "Minimum scene brightness that contributes to bloom." );
        optionalFloat( "Emission multiplier",
                       "bloomEmissionMultiplier",
                       toneEdit.bloomEmissionMultiplier,
                       inheritedFloat( &SceneMeta::bloomEmissionMultiplier,
                                       bloom.bloomEmissionMultiplier ),
                       0.0f,
                       1000.0f,
                       "Extra bloom weight applied to emissive materials." );
        optionalFloat( "Lens dirt intensity",
                       "bloomLensDirtIntensity",
                       toneEdit.bloomLensDirtIntensity,
                       inheritedFloat( &SceneMeta::bloomLensDirtIntensity,
                                       bloom.lensDirtIntensity ),
                       0.0f,
                       10.0f,
                       "Strength of the lens-dirt texture modulation. Set to 0 to disable it." );
    }
}

bool RTGL1::LiveEditor::SaveTextureField( std::string_view texture,
                                          bool perScene,
                                          std::string_view field,
                                          std::optional< std::string_view > value )
{
    const std::string ruleName = CanonicalTextureRuleName( texture );
    LiveEditorDocument* document =
        perScene ? sceneTexturesDocument.get() : globalTexturesDocument.get();
    if( !document ) return false;
    if( !document->IsInAction() ) document->BeginAction();
    std::string error;
    if( !document->SetArrayObjectField(
            "array", "textureName", ruleName, field, value, error ) ||
        !document->EndActionAndSave( ValidateTextures, error ) )
    {
        statusMessage = error;
        hasUnsavedChanges = true;
        return false;
    }
    statusMessage = "Saved texture action";
    return true;
}

void RTGL1::LiveEditor::DrawTexturePanel( TextureMetaManager& manager,
                                          TextureManager& textures,
                                          SceneImportExport& sceneImportExport,
                                          Scene& scene )
{
    ImGui::InputTextWithHint( "Search", "texture name", textureSearch, std::size( textureSearch ) );
    int ruleScope = texturePerScene ? 1 : 0;
    const char* ruleScopes[] = { "Global (all maps)", "Current map only" };
    if( ImGui::Combo( "Rule scope", &ruleScope, ruleScopes, std::size( ruleScopes ) ) )
    {
        texturePerScene = ruleScope == 1;
    }
    if( ImGui::IsItemHovered() )
        ImGui::SetTooltip( "Choose which textures.json receives edits. Current-map fields override global fields; unused fields inherit." );

    std::vector< std::string > names;
    std::vector< std::string > loadedNames;
    for( const std::string& material : textures.GetMaterialNames() )
    {
        const std::string ruleName = CanonicalTextureRuleName( material );
        if( std::ranges::find( loadedNames, ruleName ) == loadedNames.end() )
            loadedNames.push_back( ruleName );
    }
    names = loadedNames;
    for( const std::string& configured : manager.GetConfiguredTextureNames() )
    {
        const std::string ruleName = CanonicalTextureRuleName( configured );
        if( std::ranges::find( names, ruleName ) == names.end() ) names.push_back( ruleName );
    }
    std::ranges::sort( names );
    std::vector< const std::string* > filteredNames;
    filteredNames.reserve( names.size() );
    for( const std::string& name : names )
    {
        if( !textureSearch[ 0 ] || name.find( textureSearch ) != std::string::npos )
        {
            filteredNames.push_back( &name );
        }
    }
    ImGui::BeginChild( "TextureBrowser", ImVec2( 0, 180 ), true );
    ImGuiListClipper textureClipper;
    textureClipper.Begin( static_cast< int >( filteredNames.size() ) );
    while( textureClipper.Step() )
    {
        for( int i = textureClipper.DisplayStart; i < textureClipper.DisplayEnd; i++ )
        {
            const std::string& name = *filteredNames[ i ];
            if( ImGui::Selectable( name.c_str(), selectedTexture == name ) )
            {
                selectedTexture = name;
                textureEdit = manager.AccessConfig( name, texturePerScene )
                                  .value_or( TextureMetaConfig{} );
                textureEdit.textureName = name;
                textureEditPerScene = texturePerScene;
            }
        }
    }
    ImGui::EndChild();
    if( selectedTexture.empty() )
    {
        ImGui::TextDisabled( "Select a texture or click a visible surface in edit mode." );
        return;
    }
    if( textureEdit.textureName != selectedTexture || textureEditPerScene != texturePerScene )
    {
        textureEdit = manager.AccessConfig( selectedTexture, texturePerScene )
                          .value_or( TextureMetaConfig{} );
        textureEdit.textureName = selectedTexture;
        textureEditPerScene = texturePerScene;
    }
    ImGui::Text( "Texture: %s", selectedTexture.c_str() );
    const TextureMetaConfig globalConfig =
        manager.AccessConfig( selectedTexture, false ).value_or( TextureMetaConfig{} );
    const TextureMetaConfig mapConfig =
        manager.AccessConfig( selectedTexture, true ).value_or( TextureMetaConfig{} );
    const size_t globalFields = CountConfiguredTextureFields( globalConfig );
    const size_t mapFields = CountConfiguredTextureFields( mapConfig );
    ImGui::TextDisabled( "Effective source: %zu map override fields, %zu global fields, then renderer defaults",
                         mapFields,
                         globalFields );
    if( std::ranges::find( loadedNames, selectedTexture ) != loadedNames.end() )
    {
        ImGui::Image( reinterpret_cast< ImTextureID >( selectedTexture.data() ), ImVec2( 128, 128 ) );
        ImGui::SameLine();
        ImGui::TextWrapped( "Loaded texture preview\nEditing layer: %s",
                            texturePerScene ? "current map" : "global" );
    }
    else
    {
        ImGui::TextDisabled( "Configured but not currently loaded; no thumbnail is available." );
    }

    LiveEditorDocument* activeTextureDocument =
        texturePerScene ? sceneTexturesDocument.get() : globalTexturesDocument.get();
    if( activeTextureDocument )
    {
        std::string error;
        auto refreshTextureEditor = [ & ] {
            manager.ClearLiveOverrides();
            manager.RereadFromFiles( std::string_view( currentMap ) );
            textureEdit = manager.AccessConfig( selectedTexture, texturePerScene )
                              .value_or( TextureMetaConfig{} );
            textureEdit.textureName = selectedTexture;
            textureEditPerScene = texturePerScene;
            sceneImportExport.RequestReimport();
        };
        ImGui::BeginDisabled( !activeTextureDocument->CanUndo() );
        if( ImGui::Button( "Undo texture" ) )
        {
            if( activeTextureDocument->Undo( ValidateTextures, error ) )
            {
                refreshTextureEditor();
                statusMessage = "Undid texture action and saved";
            }
            else if( !error.empty() ) statusMessage = error;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled( !activeTextureDocument->CanRedo() );
        if( ImGui::Button( "Redo texture" ) )
        {
            if( activeTextureDocument->Redo( ValidateTextures, error ) )
            {
                refreshTextureEditor();
                statusMessage = "Redid texture action and saved";
            }
            else if( !error.empty() ) statusMessage = error;
        }
        ImGui::EndDisabled();
    }

    auto saveLive = [ & ]( const char* field, std::optional< std::string_view > json ) {
        manager.SetLiveOverride( selectedTexture, textureEdit, texturePerScene );
        SaveTextureField( selectedTexture, texturePerScene, field, json );
        sceneImportExport.RequestReimport();
    };
    auto optionalBool = [ & ]( const char* label, const char* field, std::optional< bool >& value ) {
        int state = value ? ( *value ? 2 : 1 ) : 0;
        const char* states[] = { "Unused (inherit)", "False", "True" };
        ImGui::PushID( field );
        if( ImGui::Combo( label, &state, states, 3 ) )
        {
            value = state == 0 ? std::nullopt : std::optional< bool >( state == 2 );
            const char* literal = state == 2 ? "true" : "false";
            saveLive( field,
                      value ? std::optional< std::string_view >( literal ) : std::nullopt );
        }
        ImGui::PopID();
    };
    auto optionalFloat = [ & ]( const char* label,
                                const char* field,
                                std::optional< float >& value,
                                float defaultValue,
                                float minimum,
                                float maximum,
                                float speed = 0.01f,
                                const char* format = "%.3f",
                                bool integral = false ) {
        bool used = value.has_value();
        ImGui::PushID( field );
        if( ImGui::Checkbox( "Used", &used ) )
        {
            value = used ? std::optional< float >( defaultValue ) : std::nullopt;
            const std::string json = value ? JsonFloat( *value ) : std::string{};
            saveLive( field, value ? std::optional< std::string_view >( json ) : std::nullopt );
        }
        ImGui::SameLine();
        ImGui::BeginDisabled( !used );
        float edit = value.value_or( defaultValue );
        if( ImGui::DragFloat( label, &edit, speed, minimum, maximum, format ) )
        {
            LiveEditorDocument* doc = texturePerScene ? sceneTexturesDocument.get()
                                                      : globalTexturesDocument.get();
            if( ImGui::IsItemActivated() && doc ) doc->BeginAction();
            edit = std::clamp( edit, minimum, maximum );
            value = integral ? std::trunc( edit ) : edit;
            manager.SetLiveOverride( selectedTexture, textureEdit, texturePerScene );
            sceneImportExport.RequestReimport();
        }
        if( ImGui::IsItemDeactivatedAfterEdit() && value )
        {
            const std::string json = JsonFloat( *value );
            saveLive( field, json );
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    };

    auto optionalChoice = [ & ]( const char*                       label,
                                 const char*                       field,
                                 std::optional< std::string >&     value,
                                 const std::vector< std::string >& options ) {
        ImGui::PushID( field );
        const std::string preview = value ? *value : std::string( "Unused (inherit)" );
        if( ImGui::BeginCombo( label, preview.c_str() ) )
        {
            if( ImGui::Selectable( "Unused (inherit)", !value ) )
            {
                value = std::nullopt;
                saveLive( field, std::nullopt );
            }
            for( const std::string& option : options )
            {
                if( ImGui::Selectable( option.c_str(), value && *value == option ) )
                {
                    value = option;
                    std::string json = "\"";
                    for( char c : option )
                    {
                        if( c == '"' || c == '\\' ) json += '\\';
                        json += c;
                    }
                    json += '"';
                    saveLive( field, json );
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    };

    if( ImGui::CollapsingHeader( "Visibility and alpha", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalBool( "Ignore", "forceIgnore", textureEdit.forceIgnore );
        optionalBool( "Ignore when rasterized", "forceIgnoreIfRasterized", textureEdit.forceIgnoreIfRasterized );
        optionalBool( "Force alpha test", "forceAlphaTest", textureEdit.forceAlphaTest );
        optionalBool( "Force translucent", "forceTranslucent", textureEdit.forceTranslucent );
        optionalBool( "Force opaque", "forceOpaque", textureEdit.forceOpaque );
    }
    if( ImGui::CollapsingHeader( "Normals and material", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalBool( "Generate normals", "forceGenerateNormals", textureEdit.forceGenerateNormals );
        optionalBool( "Exact normals", "forceExactNormals", textureEdit.forceExactNormals );
        optionalFloat( "Metallic", "metallicDefault", textureEdit.metallicDefault, 0.0f, 0.0f, 1.0f );
        optionalFloat( "Roughness", "roughnessDefault", textureEdit.roughnessDefault, 1.0f, 0.0f, 1.0f );
        optionalFloat( "Emissive", "emissiveMult", textureEdit.emissiveMult, 0.0f, 0.0f, 1.0f );
    }
    if( ImGui::CollapsingHeader( "Preset, parallax and detail", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        std::vector< std::string > presets, details;
        for( const std::string& name : manager.GetConfiguredTextureNames() )
        {
            if( name.starts_with( '@' ) ) presets.push_back( name );
        }
        for( const std::string& name : textures.GetMaterialNames() )
        {
            if( name.starts_with( "detail/" ) ) details.push_back( name );
        }
        std::ranges::sort( details );
        ImGui::TextWrapped( "Presets are textures.json entries named \"@name\"; their fields apply first. "
                            "Parallax height is the alpha of the _orm texture. "
                            "Detail materials are files in rt/mat/detail (restart to pick up new ones)." );
        optionalChoice( "Preset", "preset", textureEdit.preset, presets );
        optionalFloat( "Parallax depth (units)", "parallaxDepth", textureEdit.parallaxDepth, 2.0f, 0.0f, 32.0f, 0.05f );
        optionalChoice( "Detail material", "detailMaterial", textureEdit.detailMaterial, details );
        optionalFloat( "Detail size (units)", "detailSize", textureEdit.detailSize, 32.0f, 1.0f, 1024.0f, 0.5f );
        optionalFloat( "Detail strength", "detailStrength", textureEdit.detailStrength, 1.0f, 0.0f, 1.0f );
        optionalBool( "Keep PBR maps in retro look", "retroKeepPbr", textureEdit.retroKeepPbr );
        optionalBool( "Keep parallax in retro look", "retroParallax", textureEdit.retroParallax );
        optionalFloat( "Smooth normals angle", "smoothNormalsAngle", textureEdit.smoothNormalsAngle, 40.0f, 0.0f, 89.0f, 0.5f );
    }
    if( ImGui::CollapsingHeader( "Surface classification", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        ImGui::TextWrapped( "Water, glass, mirror, and acid are mutually exclusive at runtime; direct classifications take precedence over smoothness rules." );
        optionalBool( "Mirror", "isMirror", textureEdit.isMirror );
        optionalBool( "Water", "isWater", textureEdit.isWater );
        optionalBool( "Water if translucent", "isWaterIfTranslucent", textureEdit.isWaterIfTranslucent );
        optionalBool( "Glass", "isGlass", textureEdit.isGlass );
        optionalBool( "Glass if translucent", "isGlassIfTranslucent", textureEdit.isGlassIfTranslucent );
        optionalBool( "Acid", "isAcid", textureEdit.isAcid );
        optionalBool( "Glass if smooth", "isGlassIfSmooth", textureEdit.isGlassIfSmooth );
        optionalBool( "Mirror if smooth", "isMirrorIfSmooth", textureEdit.isMirrorIfSmooth );
        optionalBool( "Thin media", "isThinMedia", textureEdit.isThinMedia );
    }
    if( ImGui::CollapsingHeader( "Attached light", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        optionalFloat( "Intensity",
                       "lightIntensity",
                       textureEdit.attachedLightIntensity,
                       0.0f,
                       0.0f,
                       1000000.0f,
                       1000.0f,
                       "%.0f",
                       true );
        bool used = textureEdit.attachedLightColor.has_value();
        if( ImGui::Checkbox( "Use light color", &used ) )
        {
            textureEdit.attachedLightColor =
                used ? std::optional( std::array< uint8_t, 3 >{ 255, 255, 255 } ) : std::nullopt;
            const std::string json = textureEdit.attachedLightColor
                                         ? JsonArray( *textureEdit.attachedLightColor )
                                         : std::string{};
            saveLive( "lightColor",
                      textureEdit.attachedLightColor
                          ? std::optional< std::string_view >( json )
                          : std::nullopt );
        }
        if( textureEdit.attachedLightColor )
        {
            float color[ 3 ] = { ( *textureEdit.attachedLightColor )[ 0 ] / 255.0f,
                                 ( *textureEdit.attachedLightColor )[ 1 ] / 255.0f,
                                 ( *textureEdit.attachedLightColor )[ 2 ] / 255.0f };
            if( ImGui::ColorEdit3( "Light color", color ) )
            {
                LiveEditorDocument* doc = texturePerScene ? sceneTexturesDocument.get()
                                                          : globalTexturesDocument.get();
                if( ImGui::IsItemActivated() && doc ) doc->BeginAction();
                textureEdit.attachedLightColor = std::array< uint8_t, 3 >{
                    uint8_t( std::clamp( color[ 0 ], 0.0f, 1.0f ) * 255 ),
                    uint8_t( std::clamp( color[ 1 ], 0.0f, 1.0f ) * 255 ),
                    uint8_t( std::clamp( color[ 2 ], 0.0f, 1.0f ) * 255 ),
                };
                manager.SetLiveOverride( selectedTexture, textureEdit, texturePerScene );
            }
            if( ImGui::IsItemDeactivatedAfterEdit() )
            {
                const std::string json = JsonArray( *textureEdit.attachedLightColor );
                saveLive( "lightColor", json );
            }
        }
        optionalBool( "Light on dynamic models", "lightEvenOnDynamic", textureEdit.attachedLightEvenOnDynamic );
        if( selectedSurface.valid &&
            CanonicalTextureRuleName( selectedSurface.textureName ) == selectedTexture &&
            ImGui::Button( "Create punctual light here" ) )
        {
            const std::string previousVolumetric = DescribeVolumetricSource();
            BeginLightAction();
            const uint64_t id = NewLightId();
            lights.push_back( { .id = std::to_string( id ),
                                .name = selectedTexture + " light",
                                .value = MakeLight( 0,
                                                    id,
                                                    selectedSurface.hitPosition,
                                                    { 0, 0, -1 },
                                                    0xFFFFFFFF,
                                                    500.0f,
                                                    { .exists = true },
                                                    defaultEmitterRadius ),
                                .nodePosition = selectedSurface.hitPosition } );
            selectedLight = static_cast< int >( lights.size() ) - 1;
            NormalizeVolumetric( static_cast< size_t >( selectedLight ) );
            EndLightAction( true, scene );
            ShowVolumetricChange( previousVolumetric );
        }
    }
}

void RTGL1::LiveEditor::DrawMeshPanel()
{
    if( !selectedSurface.valid )
    {
        ImGui::TextDisabled( "No visible surface selected." );
        return;
    }
    ImGui::Text( "Mesh/node: %s", selectedSurface.meshName.c_str() );
    ImGui::Text( "Primitive: %s (#%u)",
                 selectedSurface.primitiveName.c_str(),
                 selectedSurface.primitiveIndex );
    ImGui::Text( "Object ID: %u", selectedSurface.objectId );
    ImGui::Text( "Texture: %s", selectedSurface.textureName.c_str() );
    ImGui::TextDisabled( "Mesh transforms, geometry, UVs, and glTF materials are read-only." );
    if( ImGui::Button( "Open texture configuration" ) )
    {
        selectedTexture = CanonicalTextureRuleName( selectedSurface.textureName );
        requestedTab = WorkspaceTab::Textures;
    }
}

void RTGL1::LiveEditor::DrawReticleAndGlyphs( const RgDrawFrameInfo& drawInfo )
{
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const ImVec2 center{ io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f };
    if( !workspaceOpen )
    {
        draw->AddLine( { center.x - 7, center.y }, { center.x + 7, center.y }, 0xFFFFFFFF, 1.5f );
        draw->AddLine( { center.x, center.y - 7 }, { center.x, center.y + 7 }, 0xFFFFFFFF, 1.5f );
    }
    float inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    RgFloat3D camera{ inv[ 12 ], inv[ 13 ], inv[ 14 ] };
    for( size_t i = 0; i < lights.size(); i++ )
    {
        const bool selected = selectedLight == static_cast< int >( i );
        const auto colorBytes = Utils::UnpackColor4DPacked32Components(
            std::visit( []( const auto& value ) { return value.color; }, lights[ i ].value ) );
        const ImU32 lightColor =
            IM_COL32( colorBytes[ 0 ], colorBytes[ 1 ], colorBytes[ 2 ], 255 );
        ProjectedLightGlyph glyph{};
        if( ProjectLightGlyph( drawInfo,
                               io.DisplaySize,
                               camera,
                               lights[ i ].value,
                               lights[ i ].nodePosition,
                               glyph ) )
        {
            if( glyph.directional )
            {
                DrawSunGlyph( draw, glyph.screen, glyph.scale, lightColor, selected );
            }
            else
            {
                draw->AddCircleFilled( glyph.screen, 6.0f * glyph.scale, lightColor, 20 );
                draw->AddCircle( glyph.screen,
                                 10.0f * glyph.scale,
                                 IM_COL32( 0, 0, 0, 255 ),
                                 20,
                                 2.0f );
                if( selected )
                {
                    draw->AddCircle( glyph.screen,
                                     12.0f * glyph.scale,
                                     IM_COL32( 255, 255, 255, 255 ),
                                     24,
                                     2.0f );
                }
            }
        }

        if( selected )
        {
            if( const auto* point =
                    std::get_if< RgSphericalLightUploadInfo >( &lights[ i ].value ) )
            {
                constexpr RgFloat3D X{ 1, 0, 0 };
                constexpr RgFloat3D Y{ 0, 1, 0 };
                constexpr RgFloat3D Z{ 0, 0, 1 };
                for( const auto& axes : std::array{ std::pair{ X, Y },
                                                     std::pair{ X, Z },
                                                     std::pair{ Y, Z } } )
                {
                    DrawProjectedRing( draw,
                                       drawInfo,
                                       io.DisplaySize,
                                       point->position,
                                       axes.first,
                                       axes.second,
                                       point->radius,
                                       IM_COL32( 0, 0, 0, 230 ),
                                       3.0f );
                    DrawProjectedRing( draw,
                                       drawInfo,
                                       io.DisplaySize,
                                       point->position,
                                       axes.first,
                                       axes.second,
                                       point->radius,
                                       lightColor,
                                       1.4f );
                }
            }
            if( const auto* spot = std::get_if< RgSpotLightUploadInfo >( &lights[ i ].value ) )
            {
                const RgFloat3D direction =
                    Utils::SafeNormalize( spot->direction, { 0, 0, -1 } );
                const RgFloat3D reference =
                    std::abs( direction.data[ 2 ] ) < 0.95f ? RgFloat3D{ 0, 0, 1 }
                                                            : RgFloat3D{ 0, 1, 0 };
                const RgFloat3D right =
                    Utils::SafeNormalize( Cross( direction, reference ), { 1, 0, 0 } );
                const RgFloat3D up =
                    Utils::SafeNormalize( Cross( right, direction ), { 0, 1, 0 } );
                DrawProjectedRing( draw,
                                   drawInfo,
                                   io.DisplaySize,
                                   spot->position,
                                   right,
                                   up,
                                   spot->radius,
                                   IM_COL32( 0, 0, 0, 230 ),
                                   3.0f );
                DrawProjectedRing( draw,
                                   drawInfo,
                                   io.DisplaySize,
                                   spot->position,
                                   right,
                                   up,
                                   spot->radius,
                                   lightColor,
                                   1.4f );
                DrawProjectedSpotCone( draw,
                                       drawInfo,
                                       io.DisplaySize,
                                       *spot,
                                       spot->angleOuter,
                                       40.0f,
                                       IM_COL32( colorBytes[ 0 ],
                                                 colorBytes[ 1 ],
                                                 colorBytes[ 2 ],
                                                 230 ),
                                       true,
                                       2.0f );
                DrawProjectedSpotCone( draw,
                                       drawInfo,
                                       io.DisplaySize,
                                       *spot,
                                       spot->angleInner,
                                       40.0f,
                                       IM_COL32( colorBytes[ 0 ],
                                                 colorBytes[ 1 ],
                                                 colorBytes[ 2 ],
                                                 150 ),
                                       false,
                                       1.25f );
            }
        }
    }
}

void RTGL1::LiveEditor::EnsureFontTexture( uint32_t frameIndex,
                                           VkCommandBuffer materialCmd,
                                           TextureManager& textures )
{
    if( fontUploaded ) return;
    ImGuiIO& io = ImGui::GetIO();
    unsigned char* pixels{};
    int width{}, height{};
    io.Fonts->GetTexDataAsRGBA32( &pixels, &width, &height );
    const RgOriginalTextureInfo info = {
        .pTextureName = EDITOR_FONT_TEXTURE,
        .pPixels = pixels,
        .size = { uint32_t( width ), uint32_t( height ) },
        .filter = RG_SAMPLER_FILTER_LINEAR,
        .addressModeU = RG_SAMPLER_ADDRESS_MODE_CLAMP,
        .addressModeV = RG_SAMPLER_ADDRESS_MODE_CLAMP,
    };
    fontUploaded = textures.TryCreateMaterial( materialCmd, frameIndex, info, overrideFolder );
}

void RTGL1::LiveEditor::RenderImGui( uint32_t frameIndex,
                                     VkCommandBuffer materialCmd,
                                     TextureManager& textures,
                                     Rasterizer& rasterizer )
{
    EnsureFontTexture( frameIndex, materialCmd, textures );
    if( !fontUploaded ) return;
    EnsureThingPictures( frameIndex, materialCmd, textures );
    ImDrawData* data = ImGui::GetDrawData();
    if( !data || data->DisplaySize.x <= 0 || data->DisplaySize.y <= 0 ) return;

    const float projection[ 16 ] = {
        2.0f / data->DisplaySize.x, 0, 0, 0,
        0, 2.0f / data->DisplaySize.y, 0, 0,
        0, 0, -1, 0,
        -1, -1, 0, 1,
    };
    const RgViewport viewport = { 0, 0, data->DisplaySize.x, data->DisplaySize.y, 0, 1 };

    uint32_t primitiveIndex = 0;
    for( int listIndex = 0; listIndex < data->CmdListsCount; listIndex++ )
    {
        const ImDrawList* list = data->CmdLists[ listIndex ];
        for( const ImDrawCmd& command : list->CmdBuffer )
        {
            if( command.UserCallback || command.ElemCount == 0 ) continue;
            ImVec4 clip{ command.ClipRect.x - data->DisplayPos.x,
                         command.ClipRect.y - data->DisplayPos.y,
                         command.ClipRect.z - data->DisplayPos.x,
                         command.ClipRect.w - data->DisplayPos.y };
            clip.x = std::clamp( clip.x, 0.0f, data->DisplaySize.x );
            clip.y = std::clamp( clip.y, 0.0f, data->DisplaySize.y );
            clip.z = std::clamp( clip.z, 0.0f, data->DisplaySize.x );
            clip.w = std::clamp( clip.w, 0.0f, data->DisplaySize.y );
            if( clip.x >= clip.z || clip.y >= clip.w ) continue;

            // ImGui relies on a per-command scissor. The RT raster collector has
            // no scissor in its public primitive description, so clip triangles
            // here while also emitting only the vertices referenced by this
            // command. Previously every command recopied the full draw-list
            // vertex buffer and rendered list contents outside their child box.
            std::vector< RgPrimitiveVertex > vertices;
            vertices.reserve( command.ElemCount );
            for( unsigned int element = 0; element + 2 < command.ElemCount; element += 3 )
            {
                std::array< UiClipVertex, 3 > triangle{};
                bool valid = true;
                for( unsigned int corner = 0; corner < 3; corner++ )
                {
                    const uint32_t index =
                        uint32_t( list->IdxBuffer[ command.IdxOffset + element + corner ] ) +
                        command.VtxOffset;
                    if( index >= static_cast< uint32_t >( list->VtxBuffer.Size ) )
                    {
                        valid = false;
                        break;
                    }
                    const ImDrawVert& source = list->VtxBuffer[ index ];
                    triangle[ corner ] = {
                        .position = { source.pos.x - data->DisplayPos.x,
                                      source.pos.y - data->DisplayPos.y },
                        .uv = source.uv,
                        .color = source.col,
                    };
                }
                if( !valid ) continue;
                std::array< UiClipVertex, 12 > polygon{};
                const size_t polygonCount = ClipUiTriangle( triangle, clip, polygon );
                for( size_t i = 1; i + 1 < polygonCount; i++ )
                {
                    vertices.push_back( MakeUiPrimitiveVertex( polygon[ 0 ] ) );
                    vertices.push_back( MakeUiPrimitiveVertex( polygon[ i ] ) );
                    vertices.push_back( MakeUiPrimitiveVertex( polygon[ i + 1 ] ) );
                }
            }
            if( vertices.empty() ) continue;

            const char* drawTexture = command.TextureId
                                          ? reinterpret_cast< const char* >( command.TextureId )
                                          : EDITOR_FONT_TEXTURE;
            const RgMeshPrimitiveInfo primitive = {
                .pPrimitiveNameInMesh = "RT editor UI",
                .primitiveIndexInMesh = primitiveIndex++,
                .flags = RG_MESH_PRIMITIVE_TRANSLUCENT,
                .pVertices = vertices.data(),
                .vertexCount = uint32_t( vertices.size() ),
                .pIndices = nullptr,
                .indexCount = 0,
                .pTextureName = drawTexture,
                .color = 0xFFFFFFFF,
                .emissive = 0,
            };
            rasterizer.Upload( frameIndex,
                               GeometryRasterType::SWAPCHAIN,
                               RG_TRANSFORM_IDENTITY,
                               primitive,
                               projection,
                               &viewport );
        }
    }
}

RTGL1::EditorGltfLight RTGL1::LiveEditor::ToEditorGltfLight(
    const EditableLight& editable )
{
    const auto color =
        Utils::UnpackColor4DPacked32Components( LightColor( editable.value ) );
    const RgFloat3D position = LightPosition( editable.value, editable.nodePosition );
    const RgFloat3D direction = LightDirection( editable.value );
    const RgLightExtraInfo& extra = LightExtra( editable.value );

    EditorGltfLight result{
        .rt_editor_id = editable.id,
        .name = editable.name,
        .type = LightType( editable.value ),
        .position = { position.data[ 0 ], position.data[ 1 ], position.data[ 2 ] },
        .direction = { direction.data[ 0 ], direction.data[ 1 ], direction.data[ 2 ] },
        .color = { color[ 0 ], color[ 1 ], color[ 2 ] },
        .intensity = LightIntensity( editable.value ),
        .lightstyle = std::clamp( extra.lightstyle, 0, 255 ),
        .isVolumetric = extra.isVolumetric != 0,
        .ambient = extra.ambient,
    };
    if( const auto* point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
        result.rt_source_radius = point->radius;
    if( const auto* spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
    {
        result.rt_source_radius = spot->radius;
        result.innerConeAngle = spot->angleInner;
        result.outerConeAngle = spot->angleOuter;
    }
    if( const auto* sun = std::get_if< RgDirectionalLightUploadInfo >( &editable.value ) )
        result.rt_angular_diameter_degrees = sun->angularDiameterDegrees;
    return result;
}

RTGL1::LiveEditor::EditableLight RTGL1::LiveEditor::FromEditorGltfLight(
    const EditorGltfLight& source )
{
    uint64_t id{};
    try
    {
        id = std::stoull( source.rt_editor_id );
    }
    catch( const std::exception& )
    {
        id = std::hash< std::string >{}( source.rt_editor_id );
    }
    const int type = source.type == "spot" ? 1 : source.type == "directional" ? 2 : 0;
    const RgFloat3D position{ RG_ACCESS_VEC3( source.position ) };
    const RgFloat3D direction =
        Utils::SafeNormalize( { RG_ACCESS_VEC3( source.direction ) }, { 0, 0, -1 } );
    GenericLight value = MakeLight( type,
                                    id,
                                    position,
                                    direction,
                                    Utils::PackColor( source.color[ 0 ],
                                                      source.color[ 1 ],
                                                      source.color[ 2 ],
                                                      255 ),
                                    source.intensity,
                                    { .exists = true,
                                      .lightstyle = source.lightstyle,
                                      .isVolumetric = source.isVolumetric,
                                      .ambient = source.ambient } );
    if( auto* point = std::get_if< RgSphericalLightUploadInfo >( &value ) )
        point->radius = source.rt_source_radius;
    if( auto* spot = std::get_if< RgSpotLightUploadInfo >( &value ) )
    {
        spot->radius = source.rt_source_radius;
        spot->angleInner = source.innerConeAngle;
        spot->angleOuter = source.outerConeAngle;
    }
    if( auto* sun = std::get_if< RgDirectionalLightUploadInfo >( &value ) )
        sun->angularDiameterDegrees = source.rt_angular_diameter_degrees;
    return EditableLight{
        .id = source.rt_editor_id,
        .name = source.name,
        .value = value,
        .nodePosition = position,
    };
}

std::string RTGL1::LiveEditor::SerializeLights( const std::vector< EditableLight >& values )
{
    std::string json = "[\n";
    for( size_t i = 0; i < values.size(); i++ )
    {
        const auto& editable = values[ i ];
        const auto color = Utils::UnpackColor4DPacked32Components(
            std::visit( []( const auto& v ) { return v.color; }, editable.value ) );
        const auto direction = LightDirection( editable.value );
        const auto position = LightPosition( editable.value, editable.nodePosition );
        float sourceRadius = 0.05f;
        float angular = 0.5f;
        float inner = 0;
        float outer = 0.7853982f;
        if( auto point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
            sourceRadius = point->radius;
        if( auto spot = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
        {
            sourceRadius = spot->radius;
            inner = spot->angleInner;
            outer = spot->angleOuter;
        }
        if( auto sun = std::get_if< RgDirectionalLightUploadInfo >( &editable.value ) )
            angular = sun->angularDiameterDegrees;
        const auto& extra = std::visit( []( const auto& v ) -> const RgLightExtraInfo& { return v.extra; }, editable.value );
        json += "        {\n";
        json += "            \"rt_editor_id\": " + LiveEditorDocument::Quote( editable.id ) + ",\n";
        json += "            \"name\": " + LiveEditorDocument::Quote( editable.name ) + ",\n";
        json += "            \"type\": " + LiveEditorDocument::Quote( LightType( editable.value ) ) + ",\n";
        json += "            \"position\": " + JsonArray( std::array{ position.data[ 0 ], position.data[ 1 ], position.data[ 2 ] } ) + ",\n";
        json += "            \"direction\": " + JsonArray( std::array{ direction.data[ 0 ], direction.data[ 1 ], direction.data[ 2 ] } ) + ",\n";
        json += "            \"color\": " + JsonArray( std::array{ color[ 0 ], color[ 1 ], color[ 2 ] } ) + ",\n";
        json += "            \"intensity\": " + JsonFloat( std::visit( []( const auto& v ) { return v.intensity; }, editable.value ) ) + ",\n";
        json += "            \"innerConeAngle\": " + JsonFloat( inner ) + ",\n";
        json += "            \"outerConeAngle\": " + JsonFloat( outer ) + ",\n";
        json += "            \"rt_source_radius\": " + JsonFloat( sourceRadius ) + ",\n";
        json += "            \"rt_angular_diameter_degrees\": " + JsonFloat( angular ) + ",\n";
        json += "            \"lightstyle\": " + std::to_string( std::clamp( extra.lightstyle, 0, 255 ) ) + ",\n";
        json += std::string( "            \"isVolumetric\": " ) + ( extra.isVolumetric ? "true" : "false" ) + ",\n";
        json += "            \"ambient\": " + std::to_string( extra.ambient ) + "\n";
        json += "        }";
        if( i + 1 < values.size() ) json += ',';
        json += '\n';
    }
    return json + "    ]";
}

std::string RTGL1::LiveEditor::SerializePunctualLights(
    const std::vector< EditableLight >& values )
{
    std::string json = "[\n";
    for( size_t i = 0; i < values.size(); i++ )
    {
        const EditableLight& editable = values[ i ];
        const auto color = Utils::UnpackColor4DPacked32Components( LightColor( editable.value ) );
        const bool directional =
            std::holds_alternative< RgDirectionalLightUploadInfo >( editable.value );
        const bool spot = std::holds_alternative< RgSpotLightUploadInfo >( editable.value );
        const float intensity = directional
                                    ? LightIntensity( editable.value )
                                    : LightIntensity( editable.value ) /
                                          ( 4.0f * float( Utils::M_PI ) );
        float sourceRadius = 0.05f;
        float angularDiameter = 0.5f;
        float inner = 0.0f;
        float outer = 0.7853982f;
        if( const auto* point = std::get_if< RgSphericalLightUploadInfo >( &editable.value ) )
            sourceRadius = point->radius;
        if( const auto* spotValue = std::get_if< RgSpotLightUploadInfo >( &editable.value ) )
        {
            sourceRadius = spotValue->radius;
            inner = spotValue->angleInner;
            outer = spotValue->angleOuter;
        }
        if( const auto* sun = std::get_if< RgDirectionalLightUploadInfo >( &editable.value ) )
            angularDiameter = sun->angularDiameterDegrees;
        const auto& extra = std::visit(
            []( const auto& v ) -> const RgLightExtraInfo& { return v.extra; }, editable.value );

        json += "        {\n";
        json += "            \"name\": " + LiveEditorDocument::Quote( editable.name ) + ",\n";
        json += "            \"color\": [" + JsonFloat( color[ 0 ] / 255.0f ) + ", " +
                JsonFloat( color[ 1 ] / 255.0f ) + ", " +
                JsonFloat( color[ 2 ] / 255.0f ) + "],\n";
        json += "            \"intensity\": " + JsonFloat( std::max( intensity, 0.0f ) ) +
                ",\n";
        json += "            \"type\": " +
                LiveEditorDocument::Quote( LightType( editable.value ) );
        if( spot )
        {
            json += ",\n            \"spot\": { \"innerConeAngle\": " + JsonFloat( inner ) +
                    ", \"outerConeAngle\": " + JsonFloat( outer ) + " }";
        }
        json += ",\n            \"extras\": {\n";
        json += "                \"rt_editor_id\": " +
                LiveEditorDocument::Quote( editable.id ) + ",\n";
        json += "                \"rt_source_radius\": " + JsonFloat( sourceRadius ) + ",\n";
        json += "                \"rt_angular_diameter_degrees\": " +
                JsonFloat( angularDiameter ) + ",\n";
        json += "                \"lightstyle\": " +
                std::to_string( std::clamp( extra.lightstyle, 0, 255 ) ) + ",\n";
        json += std::string( "                \"isVolumetric\": " ) +
                ( extra.isVolumetric ? "true" : "false" ) + ",\n";
        json += "                \"ambient\": " + std::to_string( extra.ambient ) + "\n";
        json += "            }\n        }";
        if( i + 1 < values.size() ) json += ',';
        json += '\n';
    }
    return json + "    ]";
}

std::string RTGL1::LiveEditor::SerializePunctualLightNode( const EditableLight& editable,
                                                           size_t lightIndex )
{
    const RgFloat3D position = LightPosition( editable.value, editable.nodePosition );
    std::string json = "{\n";
    json += "            \"extensions\": { \"KHR_lights_punctual\": { \"light\": " +
            std::to_string( lightIndex ) + " } },\n";
    json += "            \"name\": " + LiveEditorDocument::Quote( editable.name ) + ",\n";
    if( std::holds_alternative< RgSphericalLightUploadInfo >( editable.value ) )
    {
        json += "            \"translation\": " +
                JsonArray( std::array{ position.data[ 0 ], position.data[ 1 ], position.data[ 2 ] } ) +
                ",\n";
    }
    else
    {
        const RgFloat3D direction = LightDirection( editable.value );
        const RgTransform transform = Utils::MakeTransform(
            position,
            { -direction.data[ 0 ], -direction.data[ 1 ], -direction.data[ 2 ] } );
        const float matrix[ 16 ] = RG_TRANSFORM_TO_GLTF_MATRIX( transform );
        std::array< float, 16 > matrixArray{};
        std::copy( std::begin( matrix ), std::end( matrix ), matrixArray.begin() );
        json += "            \"matrix\": " + JsonArray( matrixArray ) + ",\n";
    }
    json += "            \"extras\": { \"rt_editor_id\": " +
            LiveEditorDocument::Quote( editable.id ) + " }\n";
    return json + "        }";
}

bool RTGL1::LiveEditor::SaveLights()
{
    if( !gltfDocument ) return false;
    if( !gltfDocument->IsInAction() ) gltfDocument->BeginAction();
    std::string error;
    const std::string serialized = SerializeLights( lights );
    std::string brightness = "{";
    for( const auto& [ texture, value ] : fixtureBrightness )
    {
        if( brightness.size() > 1 ) brightness += ", ";
        brightness += LiveEditorDocument::Quote( texture ) + ": " + JsonFloat( value );
    }
    brightness += "}";
    if( !gltfDocument->SetRootObjectField( "extras", "rt_suppress_original_lights", "true", error ) ||
        !gltfDocument->SetRootObjectField( "extras", "rt_editor_lights", serialized, error ) ||
        ( !fixtureBrightness.empty() &&
          !gltfDocument->SetRootObjectField( "extras", "rt_fixture_brightness", brightness, error ) ) )
    {
        statusMessage = error;
        hasUnsavedChanges = true;
        return false;
    }

    const bool canMirrorForStandardGltf = gltfMainNodeIndex != SIZE_MAX;
    if( canMirrorForStandardGltf )
    {
        const std::string punctualLights = SerializePunctualLights( lights );
        if( !gltfDocument->EnsureRootStringArrayContains(
                "extensionsUsed", "KHR_lights_punctual", error ) ||
            !gltfDocument->SetRootNestedObjectField(
                "extensions", "KHR_lights_punctual", "lights", punctualLights, error ) )
        {
            statusMessage = error;
            hasUnsavedChanges = true;
            return false;
        }

        while( gltfLightNodeSlots.size() < lights.size() )
        {
            const size_t lightIndex = gltfLightNodeSlots.size();
            const size_t nodeIndex = gltfNodeCount++;
            if( !gltfDocument->AppendRootArrayElement(
                    "nodes", SerializePunctualLightNode( lights[ lightIndex ], lightIndex ), error ) )
            {
                statusMessage = error;
                hasUnsavedChanges = true;
                return false;
            }
            gltfLightNodeSlots.push_back( nodeIndex );
        }

        for( size_t i = 0; i < gltfLightNodeSlots.size(); i++ )
        {
            const std::string node = i < lights.size()
                                         ? SerializePunctualLightNode( lights[ i ], i )
                                         : "{ \"name\": \"rt_editor_unused_light_node\", "
                                           "\"extras\": { \"rt_editor_unused\": true } }";
            if( !gltfDocument->SetRootArrayElement(
                    "nodes", gltfLightNodeSlots[ i ], node, error ) )
            {
                statusMessage = error;
                hasUnsavedChanges = true;
                return false;
            }
        }

        std::vector< size_t > rootChildren = gltfMainNonLightChildren;
        rootChildren.insert( rootChildren.end(),
                             gltfLightNodeSlots.begin(),
                             gltfLightNodeSlots.begin() + lights.size() );
        const std::string childrenJson = JsonIndexArray( rootChildren );
        if( !gltfDocument->SetRootArrayObjectField(
                "nodes", gltfMainNodeIndex, "children", childrenJson, error ) )
        {
            statusMessage = error;
            hasUnsavedChanges = true;
            return false;
        }
    }

    if( !gltfDocument->EndActionAndSave( ValidateGltf, error ) )
    {
        statusMessage = error;
        hasUnsavedChanges = true;
        return false;
    }
    if( canMirrorForStandardGltf ) gltfHasEditorPunctualMirror = true;
    statusMessage = canMirrorForStandardGltf
                        ? "Saved light action (RT and standard glTF)"
                        : "Saved light action (RT data; standard glTF layout unavailable)";
    return true;
}

bool RTGL1::LiveEditor::ValidateGltf( const std::filesystem::path& path, std::string& error )
{
    cgltf_options options{};
    cgltf_data* data{};
    const auto result = cgltf_parse_file( &options, path.string().c_str(), &data );
    if( data ) cgltf_free( data );
    if( result != cgltf_result_success )
    {
        error = "glTF validation parse failed for " + path.string() +
                " (cgltf result " + std::to_string( int( result ) ) + ")";
        return false;
    }
    return true;
}

bool RTGL1::LiveEditor::ValidateScenes( const std::filesystem::path& path, std::string& error )
{
    if( !json_parser::ReadFileAs< SceneMetaArray >( path ) )
    {
        error = "scenes.json validation failed: " + path.string();
        return false;
    }
    return true;
}

bool RTGL1::LiveEditor::ValidateTextures( const std::filesystem::path& path, std::string& error )
{
    if( !json_parser::ReadFileAs< TextureMetaArray >( path ) )
    {
        error = "textures.json validation failed: " + path.string();
        return false;
    }
    return true;
}

void RTGL1::LiveEditor::RetrySave()
{
    std::string error;
    bool ok = true;
    if( scenesDocument && scenesDocument->IsDirty() )
        ok &= scenesDocument->RetrySave( ValidateScenes, error );
    if( globalTexturesDocument && globalTexturesDocument->IsDirty() )
        ok &= globalTexturesDocument->RetrySave( ValidateTextures, error );
    if( sceneTexturesDocument && sceneTexturesDocument->IsDirty() )
        ok &= sceneTexturesDocument->RetrySave( ValidateTextures, error );
    if( gltfDocument && gltfDocument->IsDirty() )
        ok &= gltfDocument->RetrySave( ValidateGltf, error );
    statusMessage = ok ? "All pending editor files saved" : error;
}


// ---------------------------------------------------------------------------------------------
// Trees tab: the map's placed trees (rt/scenes/<map>/<map>.trees.json). Click places a tree (or
// a brush of them) on the ground under the cursor, or selects the tree under it; right click
// moves the selected tree there; Delete removes it. Every change is saved at once, and the game
// is told to respawn its trunk colliders ("trees_reload").

namespace
{
struct TreeHit
{
    bool      valid{};
    float     distance{};
    RgFloat3D point{};
    RgFloat3D normal{};
};

TreeHit RaycastStaticScene( const RTGL1::Scene& scene, const RgFloat3D& o, const RgFloat3D& d, float maxDist )
{
    TreeHit best{ .distance = maxDist };
    for( const auto& prim : scene.GetStaticPickPrimitives() )
    {
        if( prim.flags & RG_MESH_PRIMITIVE_FOLIAGE )
        {
            continue;
        }
        for( size_t i = 0; i + 2 < prim.indices.size(); i += 3 )
        {
            const uint32_t ia = prim.indices[ i ], ib = prim.indices[ i + 1 ], ic = prim.indices[ i + 2 ];
            if( ia >= prim.positions.size() || ib >= prim.positions.size() || ic >= prim.positions.size() )
            {
                continue;
            }
            float t{};
            if( RayTriangle( o, d, prim.positions[ ia ], prim.positions[ ib ], prim.positions[ ic ], t ) &&
                t < best.distance )
            {
                const RgFloat3D& a = prim.positions[ ia ];
                const RgFloat3D& b = prim.positions[ ib ];
                const RgFloat3D& c = prim.positions[ ic ];
                const RgFloat3D  e1{ b.data[ 0 ] - a.data[ 0 ], b.data[ 1 ] - a.data[ 1 ], b.data[ 2 ] - a.data[ 2 ] };
                const RgFloat3D  e2{ c.data[ 0 ] - a.data[ 0 ], c.data[ 1 ] - a.data[ 1 ], c.data[ 2 ] - a.data[ 2 ] };
                RgFloat3D        n = Cross( e1, e2 );
                const float      l = std::sqrt( n.data[ 0 ] * n.data[ 0 ] + n.data[ 1 ] * n.data[ 1 ] + n.data[ 2 ] * n.data[ 2 ] );
                if( l < 1e-6f )
                {
                    continue;
                }
                n = { n.data[ 0 ] / l, n.data[ 1 ] / l, n.data[ 2 ] / l };
                // facing the ray
                if( n.data[ 0 ] * d.data[ 0 ] + n.data[ 1 ] * d.data[ 1 ] + n.data[ 2 ] * d.data[ 2 ] > 0 )
                {
                    n = { -n.data[ 0 ], -n.data[ 1 ], -n.data[ 2 ] };
                }
                best = { .valid    = true,
                         .distance = t,
                         .point    = { o.data[ 0 ] + d.data[ 0 ] * t, o.data[ 1 ] + d.data[ 1 ] * t, o.data[ 2 ] + d.data[ 2 ] * t },
                         .normal   = n };
            }
        }
    }
    return best;
}

// the nearest placed tree the ray enters (its crown's vertical cylinder), within maxDist
int PickPlacedTree( const RTGL1::Scene& scene, const RgFloat3D& o, const RgFloat3D& d, float maxDist )
{
    const auto& ted  = const_cast< RTGL1::Scene& >( scene ).GetTreeEditData();
    int         best = -1;
    for( size_t i = 0; i < ted.trees.size(); i++ )
    {
        const auto& t = ted.trees[ i ];
        const auto* m = scene.FindTreeModel( t.model );
        if( !m )
        {
            continue;
        }
        const float r  = std::max( m->radius * t.scale * 0.6f, 16.0f );
        const float z0 = t.p[ 2 ], z1 = t.p[ 2 ] + m->height * t.scale;
        // ray vs infinite vertical cylinder, then the height range
        const float ox = o.data[ 0 ] - t.p[ 0 ], oy = o.data[ 1 ] - t.p[ 1 ];
        const float a  = d.data[ 0 ] * d.data[ 0 ] + d.data[ 1 ] * d.data[ 1 ];
        const float b  = 2 * ( ox * d.data[ 0 ] + oy * d.data[ 1 ] );
        const float c  = ox * ox + oy * oy - r * r;
        float       enter;
        if( a < 1e-8f )
        {
            if( c > 0 )
            {
                continue;
            }
            enter = 0;
        }
        else
        {
            const float disc = b * b - 4 * a * c;
            if( disc < 0 )
            {
                continue;
            }
            const float s  = std::sqrt( disc );
            const float t0 = ( -b - s ) / ( 2 * a ), t1 = ( -b + s ) / ( 2 * a );
            if( t1 < 0 )
            {
                continue;
            }
            enter = std::max( t0, 0.0f );
            // the height range along [enter, t1]
            const float za = o.data[ 2 ] + d.data[ 2 ] * enter, zb = o.data[ 2 ] + d.data[ 2 ] * t1;
            if( std::max( za, zb ) < z0 || std::min( za, zb ) > z1 )
            {
                continue;
            }
            if( za < z0 || za > z1 )
            {
                // enters through the top or bottom cap
                const float tz = std::abs( d.data[ 2 ] ) > 1e-6f ? ( ( za < z0 ? z0 : z1 ) - o.data[ 2 ] ) / d.data[ 2 ] : enter;
                enter          = std::max( enter, tz );
            }
        }
        if( enter < maxDist )
        {
            maxDist = enter;
            best    = int( i );
        }
    }
    return best;
}
// the nearest forest band tree whose crown (a vertical cylinder over the top 70%) the ray enters
int PickBandTree( const std::vector< RTGL1::BandTree >& band, const RgFloat3D& o, const RgFloat3D& d, float maxDist )
{
    int best = -1;
    for( size_t i = 0; i < band.size(); i++ )
    {
        const auto& t  = band[ i ];
        const float r  = std::max( t.r * 0.8f, 12.0f );
        const float z0 = t.p[ 2 ] + t.h * 0.3f, z1 = t.p[ 2 ] + t.h;
        const float ox = o.data[ 0 ] - t.p[ 0 ], oy = o.data[ 1 ] - t.p[ 1 ];
        const float a  = d.data[ 0 ] * d.data[ 0 ] + d.data[ 1 ] * d.data[ 1 ];
        if( a < 1e-8f )
        {
            continue;
        }
        const float b    = 2 * ( ox * d.data[ 0 ] + oy * d.data[ 1 ] );
        const float c    = ox * ox + oy * oy - r * r;
        const float disc = b * b - 4 * a * c;
        if( disc < 0 )
        {
            continue;
        }
        const float s  = std::sqrt( disc );
        const float t0 = ( -b - s ) / ( 2 * a ), t1 = ( -b + s ) / ( 2 * a );
        if( t1 < 0 )
        {
            continue;
        }
        // the part of the ray inside the cylinder that is also within the crown's heights
        float       enter = std::max( t0, 0.0f ), leave = t1;
        if( std::abs( d.data[ 2 ] ) > 1e-6f )
        {
            float ta = ( z0 - o.data[ 2 ] ) / d.data[ 2 ], tb = ( z1 - o.data[ 2 ] ) / d.data[ 2 ];
            if( ta > tb )
            {
                std::swap( ta, tb );
            }
            enter = std::max( enter, ta );
            leave = std::min( leave, tb );
        }
        else if( o.data[ 2 ] < z0 || o.data[ 2 ] > z1 )
        {
            continue;
        }
        if( enter <= leave && enter < maxDist )
        {
            maxDist = enter;
            best    = int( i );
        }
    }
    return best;
}

bool BandTreeErased( const RTGL1::BandTree& t, const std::vector< std::array< float, 3 > >& erase )
{
    for( const auto& e : erase )
    {
        const float dx = t.p[ 0 ] - e[ 0 ], dy = t.p[ 1 ] - e[ 1 ];
        if( dx * dx + dy * dy <= e[ 2 ] * e[ 2 ] )
        {
            return true;
        }
    }
    return false;
}
} // namespace

float RTGL1::LiveEditor::TreeRandom()
{
    treeTool.rng = treeTool.rng * 1664525u + 1013904223u;
    return float( treeTool.rng >> 8 ) / float( 1u << 24 );
}

void RTGL1::LiveEditor::RollNextTree()
{
    treeTool.nextYaw   = treeTool.randomYaw ? TreeRandom() * 360.0f : 0.0f;
    treeTool.nextScale = treeTool.scale * ( 1.0f + treeTool.scaleJitter * ( TreeRandom() * 2.0f - 1.0f ) );
}

void RTGL1::LiveEditor::CommitTrees( Scene& scene, std::vector< TreePlacement > before )
{
    auto& ted = scene.GetTreeEditData();
    for( auto& t : ted.trees )
    {
        if( const auto* m = scene.FindTreeModel( t.model ) )
        {
            TreePlacementCollider( *m, t );
        }
    }
    treeTool.undo.push_back( std::move( before ) );
    if( treeTool.undo.size() > 200 )
    {
        treeTool.undo.erase( treeTool.undo.begin() );
    }
    treeTool.redo.clear();
    scene.ApplyTreeEdits( nullptr );
    treeTool.previewShown = false;

    if( WriteTreesFile( ted.file, TreesFile{ .trees = ted.trees, .forestErase = ted.forestErase } ) )
    {
        ted.fromFile  = true;
        statusMessage = "Trees saved (" + std::to_string( ted.trees.size() ) + ")";
        if( cvarHost.pfnCommand )
        {
            // the game's trunk colliders follow the file
            cvarHost.pfnCommand( cvarHost.pUserData, "trees_reload" );
        }
    }
    else
    {
        statusMessage = "Can't write " + ted.file.string();
    }
}

void RTGL1::LiveEditor::UndoTrees( Scene& scene, bool redo )
{
    auto& from = redo ? treeTool.redo : treeTool.undo;
    auto& to   = redo ? treeTool.undo : treeTool.redo;
    if( from.empty() )
    {
        return;
    }
    auto& ted = scene.GetTreeEditData();
    to.push_back( ted.trees );
    ted.trees = std::move( from.back() );
    from.pop_back();
    treeTool.selected = -1;
    scene.ApplyTreeEdits( nullptr );
    treeTool.previewShown = false;
    if( WriteTreesFile( ted.file, TreesFile{ .trees = ted.trees, .forestErase = ted.forestErase } ) )
    {
        ted.fromFile = true;
        if( cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "trees_reload" );
        }
    }
    statusMessage = redo ? "Trees: redo" : "Trees: undo";
}

// forest band cleanup: every band tree within bandShowDist is drawn as a trunk-to-top line.
// Click toggles the one nearest the cursor; drag a rectangle to mark every tree whose line
// crosses it (Ctrl+drag: unmark). Marks are saved at once and apply when the map reloads.
namespace
{
struct BandScreen
{
    bool   visible = false;
    ImVec2 a, b; // base, top
    float  dist = 0;
};
BandScreen ProjectBandTree( const RgDrawFrameInfo& drawInfo, const ImVec2& size, const RTGL1::BandTree& t, float maxDist )
{
    BandScreen s;
    float      inv[ 16 ];
    RTGL1::Matrix::Inverse( inv, drawInfo.view );
    const float cx = t.p[ 0 ] - inv[ 12 ], cy = t.p[ 1 ] - inv[ 13 ], cz = t.p[ 2 ] + t.h * 0.5f - inv[ 14 ];
    s.dist = std::sqrt( cx * cx + cy * cy + cz * cz );
    if( s.dist > maxDist )
    {
        return s;
    }
    // the trunk-to-top segment in clip space, cut at the near plane (not culled when an end is
    // off-screen: Project() drops those, and long lines would pop in and out)
    float proj[ 16 ];
    RTGL1::Matrix::MakeProjectionMatrix( proj, size.x / size.y, drawInfo.fovYRadians, 0.01f, 100000.0f );
    proj[ 1 * 4 + 1 ] = -proj[ 1 * 4 + 1 ];
    auto toClip = [ & ]( float x, float y, float z, float* out ) {
        const float w[ 4 ] = { x, y, z, 1.0f };
        float       c[ 4 ];
        for( int r = 0; r < 4; r++ )
        {
            c[ r ] = drawInfo.view[ 0 * 4 + r ] * w[ 0 ] + drawInfo.view[ 1 * 4 + r ] * w[ 1 ] + drawInfo.view[ 2 * 4 + r ] * w[ 2 ] +
                     drawInfo.view[ 3 * 4 + r ] * w[ 3 ];
        }
        for( int r = 0; r < 4; r++ )
        {
            out[ r ] = proj[ 0 * 4 + r ] * c[ 0 ] + proj[ 1 * 4 + r ] * c[ 1 ] + proj[ 2 * 4 + r ] * c[ 2 ] + proj[ 3 * 4 + r ] * c[ 3 ];
        }
    };
    float a[ 4 ], b[ 4 ];
    toClip( t.p[ 0 ], t.p[ 1 ], t.p[ 2 ], a );
    toClip( t.p[ 0 ], t.p[ 1 ], t.p[ 2 ] + t.h, b );
    const float nearW = 1.0f;
    if( a[ 3 ] < nearW && b[ 3 ] < nearW )
    {
        return s;
    }
    if( a[ 3 ] < nearW || b[ 3 ] < nearW )
    {
        float*      in  = a[ 3 ] < nearW ? a : b;
        const float* o  = a[ 3 ] < nearW ? b : a;
        const float k   = ( nearW - in[ 3 ] ) / ( o[ 3 ] - in[ 3 ] );
        for( int r = 0; r < 4; r++ )
        {
            in[ r ] += ( o[ r ] - in[ r ] ) * k;
        }
    }
    auto toScreen = [ & ]( const float* c ) {
        const float x = std::clamp( c[ 0 ] / c[ 3 ], -8.0f, 8.0f ), y = std::clamp( c[ 1 ] / c[ 3 ], -8.0f, 8.0f );
        return ImVec2( ( x * 0.5f + 0.5f ) * size.x, ( -y * 0.5f + 0.5f ) * size.y );
    };
    s.a = toScreen( a );
    s.b = toScreen( b );
    // on screen at all
    const float x0 = std::min( s.a.x, s.b.x ), x1 = std::max( s.a.x, s.b.x );
    const float y0 = std::min( s.a.y, s.b.y ), y1 = std::max( s.a.y, s.b.y );
    s.visible = x1 >= 0 && x0 <= size.x && y1 >= 0 && y0 <= size.y;
    return s;
}
float SegmentDistance( const ImVec2& p, const ImVec2& a, const ImVec2& b )
{
    const float vx = b.x - a.x, vy = b.y - a.y;
    const float l2 = vx * vx + vy * vy;
    float       t  = l2 > 1e-6f ? ( ( p.x - a.x ) * vx + ( p.y - a.y ) * vy ) / l2 : 0.0f;
    t              = std::clamp( t, 0.0f, 1.0f );
    const float ex = a.x + vx * t - p.x, ey = a.y + vy * t - p.y;
    return std::sqrt( ex * ex + ey * ey );
}
bool SegmentInRect( const ImVec2& a, const ImVec2& b, float x0, float y0, float x1, float y1 )
{
    // sample along the line: enough for selecting trees
    for( int i = 0; i <= 8; i++ )
    {
        const float  t = float( i ) / 8.0f;
        const ImVec2 q{ a.x + ( b.x - a.x ) * t, a.y + ( b.y - a.y ) * t };
        if( q.x >= x0 && q.x <= x1 && q.y >= y0 && q.y <= y1 )
        {
            return true;
        }
    }
    return false;
}
void SetBandMark( std::vector< std::array< float, 3 > >& erase, const RTGL1::BandTree& t, bool mark )
{
    const bool marked = BandTreeErased( t, erase );
    if( mark && !marked )
    {
        erase.push_back( { t.p[ 0 ], t.p[ 1 ], 4.0f } );
    }
    else if( !mark && marked )
    {
        std::erase_if( erase, [ & ]( const std::array< float, 3 >& e ) {
            const float dx = t.p[ 0 ] - e[ 0 ], dy = t.p[ 1 ] - e[ 1 ];
            return dx * dx + dy * dy <= e[ 2 ] * e[ 2 ];
        } );
    }
}
}

void RTGL1::LiveEditor::BandSelect( const RgDrawFrameInfo& drawInfo, Scene& scene )
{
    auto&        ted  = scene.GetTreeEditData();
    ImGuiIO&     io   = ImGui::GetIO();
    const ImVec2 size = io.DisplaySize;
    const ImVec2 m{ mouseX, mouseY };

    // the tree nearest the cursor (within 12 px of its line)
    float best = 12.0f;
    for( size_t i = 0; i < ted.bandTrees.size(); i++ )
    {
        const auto s = ProjectBandTree( drawInfo, size, ted.bandTrees[ i ], treeTool.bandShowDist );
        if( !s.visible )
        {
            continue;
        }
        const float d = SegmentDistance( m, s.a, s.b );
        if( d < best )
        {
            best               = d;
            treeTool.bandHover = int( i );
        }
    }

    const bool free = !io.WantCaptureMouse && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing();
    if( free && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
    {
        treeTool.bandDragging = true;
        treeTool.bandDragX    = mouseX;
        treeTool.bandDragY    = mouseY;
    }
    if( !treeTool.bandDragging || !ImGui::IsMouseReleased( ImGuiMouseButton_Left ) )
    {
        return;
    }
    treeTool.bandDragging = false;

    const float x0 = std::min( treeTool.bandDragX, mouseX ), x1 = std::max( treeTool.bandDragX, mouseX );
    const float y0 = std::min( treeTool.bandDragY, mouseY ), y1 = std::max( treeTool.bandDragY, mouseY );
    const bool  unmark = io.KeyCtrl;
    int         changed = 0;
    if( x1 - x0 < 5 && y1 - y0 < 5 )
    {
        // a click: toggle the nearest
        if( treeTool.bandHover >= 0 )
        {
            const auto& t = ted.bandTrees[ treeTool.bandHover ];
            SetBandMark( ted.forestErase, t, !BandTreeErased( t, ted.forestErase ) );
            changed = 1;
        }
    }
    else
    {
        for( const auto& t : ted.bandTrees )
        {
            const auto s = ProjectBandTree( drawInfo, size, t, treeTool.bandShowDist );
            if( s.visible && SegmentInRect( s.a, s.b, x0, y0, x1, y1 ) && BandTreeErased( t, ted.forestErase ) == unmark )
            {
                SetBandMark( ted.forestErase, t, !unmark );
                changed++;
            }
        }
    }
    if( changed == 0 )
    {
        return;
    }
    statusMessage = "Forest band: " + std::to_string( changed ) + ( unmark ? " unmarked" : " changed" );
    if( !WriteTreesFile( ted.file, TreesFile{ .trees = ted.trees, .forestErase = ted.forestErase } ) )
    {
        statusMessage = "Can't write " + ted.file.string();
    }
}

void RTGL1::LiveEditor::UpdateTreeHover( const RgDrawFrameInfo& drawInfo, Scene& scene )
{
    std::memcpy( treeTool.lastView, drawInfo.view, sizeof( treeTool.lastView ) );
    treeTool.lastViewValid = true;
    auto&      ted    = scene.GetTreeEditData();
    const bool active = enabled && workspaceOpen && windows.trees && activeTab == WorkspaceTab::Trees &&
                        !ted.catalog.empty();
    if( ted.file != treeTool.file )
    {
        // another map
        treeTool.file     = ted.file;
        treeTool.selected = -1;
        treeTool.undo.clear();
        treeTool.redo.clear();
        treeTool.previewShown = false;
        treeTool.brushModels.assign( ted.catalog.size(), 0 );
        treeTool.model = 0;
        if( !treeTool.brushModels.empty() )
        {
            treeTool.brushModels[ 0 ] = 1;
        }
        RollNextTree();
    }
    treeTool.hoverValid = false;
    treeTool.bandHover  = -1;
    if( active && treeTool.forest )
    {
        BandSelect( drawInfo, scene );
    }
    else
    {
        treeTool.bandDragging = false;
    }
    if( active && !treeTool.forest && !ImGui::GetIO().WantCaptureMouse )
    {
        const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
        float        inv[ 16 ];
        Matrix::Inverse( inv, drawInfo.view );
        const auto ray = live_editor_logic::MakeCursorRay( inv, drawInfo.fovYRadians, displaySize.x, displaySize.y, mouseX, mouseY );
        const auto hit = RaycastStaticScene( scene, ray.origin, ray.direction, 20000.0f );
        if( hit.valid && hit.normal.data[ 2 ] > 0.5f )
        {
            treeTool.hoverValid = true;
            treeTool.hover      = hit.point;
        }
    }
    const bool wantPreview = treeTool.hoverValid && treeTool.preview && !treeTool.brush &&
                             treeTool.model >= 0 && treeTool.model < int( ted.catalog.size() );
    if( wantPreview )
    {
        const RgFloat3D& h = treeTool.hover;
        const RgFloat3D& p = treeTool.lastPreview;
        if( !treeTool.previewShown || std::abs( h.data[ 0 ] - p.data[ 0 ] ) + std::abs( h.data[ 1 ] - p.data[ 1 ] ) +
                                              std::abs( h.data[ 2 ] - p.data[ 2 ] ) > 2.0f )
        {
            const TreePlacement t = {
                .model = ted.catalog[ treeTool.model ].name,
                .p     = { h.data[ 0 ], h.data[ 1 ], h.data[ 2 ] },
                .yaw   = treeTool.nextYaw,
                .scale = treeTool.nextScale,
            };
            scene.ApplyTreeEdits( &t );
            treeTool.previewShown = true;
            treeTool.lastPreview  = h;
        }
    }
    else if( treeTool.previewShown )
    {
        scene.ApplyTreeEdits( nullptr );
        treeTool.previewShown = false;
    }
}

void RTGL1::LiveEditor::TreeClick( const RgDrawFrameInfo& drawInfo, Scene& scene, bool move )
{
    auto& ted = scene.GetTreeEditData();
    if( treeTool.forest )
    {
        // forest band cleanup: BandSelect handles the mouse
        return;
    }
    if( ted.catalog.empty() )
    {
        statusMessage = "No tree models for this map (rt/data/vegetation.json)";
        return;
    }
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    float        inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    const auto ray = live_editor_logic::MakeCursorRay( inv, drawInfo.fovYRadians, displaySize.x, displaySize.y, mouseX, mouseY );
    const auto hit = RaycastStaticScene( scene, ray.origin, ray.direction, 20000.0f );

    if( move )
    {
        if( treeTool.selected >= 0 && treeTool.selected < int( ted.trees.size() ) && hit.valid )
        {
            auto before = ted.trees;
            auto& t     = ted.trees[ treeTool.selected ];
            t.p         = { hit.point.data[ 0 ], hit.point.data[ 1 ], hit.point.data[ 2 ] };
            CommitTrees( scene, std::move( before ) );
        }
        return;
    }

    // a tree in front of the ground: select it
    const int picked = PickPlacedTree( scene, ray.origin, ray.direction, hit.valid ? hit.distance : 20000.0f );
    if( picked >= 0 )
    {
        treeTool.selected = picked;
        statusMessage     = "Tree " + std::to_string( picked ) + ": " + ted.trees[ picked ].model;
        return;
    }
    if( !hit.valid || hit.normal.data[ 2 ] < 0.5f )
    {
        treeTool.selected = -1;
        statusMessage     = "Trees: click on the ground";
        return;
    }

    auto before = ted.trees;
    if( !treeTool.brush )
    {
        if( treeTool.model < 0 || treeTool.model >= int( ted.catalog.size() ) )
        {
            return;
        }
        ted.trees.push_back( TreePlacement{
            .model = ted.catalog[ treeTool.model ].name,
            .p     = { hit.point.data[ 0 ], hit.point.data[ 1 ], hit.point.data[ 2 ] },
            .yaw   = treeTool.nextYaw,
            .scale = treeTool.nextScale,
        } );
        treeTool.selected = int( ted.trees.size() - 1 );
    }
    else
    {
        std::vector< int > models;
        for( size_t i = 0; i < treeTool.brushModels.size() && i < ted.catalog.size(); i++ )
        {
            if( treeTool.brushModels[ i ] )
            {
                models.push_back( int( i ) );
            }
        }
        if( models.empty() )
        {
            models.push_back( std::clamp( treeTool.model, 0, int( ted.catalog.size() ) - 1 ) );
        }
        int placed = 0;
        for( int attempt = 0; attempt < treeTool.brushCount * 8 && placed < treeTool.brushCount; attempt++ )
        {
            const float a = TreeRandom() * 6.2831853f;
            const float r = std::sqrt( TreeRandom() ) * treeTool.brushRadius;
            const float x = hit.point.data[ 0 ] + std::cos( a ) * r;
            const float y = hit.point.data[ 1 ] + std::sin( a ) * r;
            const auto  g = RaycastStaticScene( scene, { x, y, hit.point.data[ 2 ] + 256.0f }, { 0, 0, -1 }, 768.0f );
            if( !g.valid || g.normal.data[ 2 ] < 0.7f )
            {
                continue;
            }
            const bool crowded = std::ranges::any_of( ted.trees, [ & ]( const TreePlacement& t ) {
                const float dx = t.p[ 0 ] - x, dy = t.p[ 1 ] - y;
                return dx * dx + dy * dy < treeTool.spacing * treeTool.spacing;
            } );
            if( crowded )
            {
                continue;
            }
            RollNextTree();
            ted.trees.push_back( TreePlacement{
                .model = ted.catalog[ models[ size_t( TreeRandom() * models.size() ) % models.size() ] ].name,
                .p     = { g.point.data[ 0 ], g.point.data[ 1 ], g.point.data[ 2 ] },
                .yaw   = treeTool.nextYaw,
                .scale = treeTool.nextScale,
            } );
            placed++;
        }
        treeTool.selected = -1;
        if( placed == 0 )
        {
            statusMessage = "Trees: no room for the brush here";
            return;
        }
    }
    RollNextTree();
    CommitTrees( scene, std::move( before ) );
}

void RTGL1::LiveEditor::DrawTreeGlyphs( const RgDrawFrameInfo& drawInfo, const Scene& scene )
{
    if( !workspaceOpen || !windows.trees || activeTab != WorkspaceTab::Trees )
    {
        return;
    }
    ImDrawList*  draw        = ImGui::GetForegroundDrawList();
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    const auto&  ted         = const_cast< Scene& >( scene ).GetTreeEditData();
    const RgFloat3D ax{ 1, 0, 0 }, ay{ 0, 1, 0 };
    if( treeTool.forest )
    {
        // every band tree in range: a trunk-to-top line; marked ones red, the nearest yellow
        for( size_t i = 0; i < ted.bandTrees.size(); i++ )
        {
            const auto& t = ted.bandTrees[ i ];
            const auto  s = ProjectBandTree( drawInfo, displaySize, t, treeTool.bandShowDist );
            if( !s.visible )
            {
                continue;
            }
            const bool  marked = BandTreeErased( t, ted.forestErase );
            const bool  hover  = int( i ) == treeTool.bandHover;
            const float fade   = std::clamp( 1.2f - s.dist / std::max( treeTool.bandShowDist, 1.0f ), 0.35f, 1.0f );
            const ImU32 col    = hover    ? IM_COL32( 255, 225, 60, 255 )
                                 : marked ? IM_COL32( 255, 60, 40, int( 255 * fade ) )
                                          : IM_COL32( 170, 255, 170, int( 110 * fade ) );
            draw->AddLine( s.a, s.b, col, hover ? 3.0f : marked ? 2.5f : 1.0f );
            draw->AddCircleFilled( s.b, hover ? 5.0f : marked ? 4.0f : 2.0f, col );
            if( marked )
            {
                // a cross at the crown
                const ImVec2 c{ ( s.a.x + s.b.x ) * 0.5f, s.b.y + ( s.a.y - s.b.y ) * 0.35f };
                draw->AddLine( { c.x - 6, c.y - 6 }, { c.x + 6, c.y + 6 }, col, 2.0f );
                draw->AddLine( { c.x - 6, c.y + 6 }, { c.x + 6, c.y - 6 }, col, 2.0f );
            }
        }
        if( treeTool.bandDragging )
        {
            const ImVec2 a{ std::min( treeTool.bandDragX, mouseX ), std::min( treeTool.bandDragY, mouseY ) };
            const ImVec2 b{ std::max( treeTool.bandDragX, mouseX ), std::max( treeTool.bandDragY, mouseY ) };
            const bool   un = ImGui::GetIO().KeyCtrl;
            draw->AddRectFilled( a, b, un ? IM_COL32( 80, 160, 255, 40 ) : IM_COL32( 255, 80, 60, 40 ) );
            draw->AddRect( a, b, un ? IM_COL32( 80, 160, 255, 220 ) : IM_COL32( 255, 80, 60, 220 ), 0.0f, 0, 1.5f );
        }
        return;
    }
    if( treeTool.hoverValid && treeTool.brush )
    {
        DrawProjectedRing( draw, drawInfo, displaySize, treeTool.hover, ax, ay, treeTool.brushRadius, IM_COL32( 120, 220, 120, 220 ), 2.0f );
    }
    for( size_t i = 0; i < ted.trees.size(); i++ )
    {
        const auto& t = ted.trees[ i ];
        const bool   sel = int( i ) == treeTool.selected;
        // the trunk collider the game spawns
        DrawProjectedRing( draw,
                           drawInfo,
                           displaySize,
                           { t.p[ 0 ], t.p[ 1 ], t.p[ 2 ] + 2.0f },
                           ax,
                           ay,
                           std::max( t.r, 4.0f ),
                           sel ? IM_COL32( 255, 210, 60, 255 ) : IM_COL32( 255, 255, 255, 110 ),
                           sel ? 3.0f : 1.5f );
    }
}

void RTGL1::LiveEditor::DrawTreePanel( Scene& scene )
{
    auto& ted = scene.GetTreeEditData();
    if( ted.file.empty() )
    {
        ImGui::TextWrapped( "This map has no vegetation (rt/data/vegetation.json, and a scene glTF)." );
        return;
    }
    ImGui::TextWrapped( "%s", ted.file.filename().string().c_str() );
    ImGui::Text( "%d trees%s", int( ted.trees.size() ), ted.fromFile ? "" : "  (generated from the map's tree entities: not saved yet)" );
    if( !ted.fromFile && ImGui::Button( "Save as this map's trees" ) )
    {
        CommitTrees( scene, ted.trees );
    }
    if( !scene.TreeEditsFit() )
    {
        ImGui::TextColored( ImVec4( 1, 0.4f, 0.3f, 1 ), "Too many tree edits for this session: reload the map" );
    }
    if( ImGui::Checkbox( "Forest band cleanup", &treeTool.forest ) && treeTool.previewShown )
    {
        scene.ApplyTreeEdits( nullptr );
        treeTool.previewShown = false;
    }
    if( treeTool.forest )
    {
        ImGui::Text( "%d band trees, %d removal marks (%d trees removed at this load)",
                     int( ted.bandTrees.size() ), int( ted.forestErase.size() ), int( ted.bandErased ) );
        ImGui::TextDisabled( "Lines: band trees (red with a cross: marked for removal)\n"
                             "Click a line: mark / unmark that tree\n"
                             "Drag a rectangle: mark every line it touches (Ctrl+drag: unmark)\n"
                             "Marks are saved at once; Apply now rebuilds the band without them" );
        ImGui::SliderFloat( "Show trees within", &treeTool.bandShowDist, 250.0f, 8000.0f, "%.0f" );
        if( ImGui::Button( "Apply now" ) )
        {
            treeTool.requestReimport = true;
            statusMessage            = "Forest band: rebuilding the scene";
        }
        if( ImGui::IsItemHovered() )
        {
            ImGui::SetTooltip( "Rebuilds the map's scene in place: the marked trees are gone, you stay where you are" );
        }
        ImGui::SameLine();
        if( ImGui::Button( "Clear all marks" ) )
        {
            ted.forestErase.clear();
            WriteTreesFile( ted.file, TreesFile{ .trees = ted.trees, .forestErase = ted.forestErase } );
            statusMessage = "Forest band: marks cleared (Apply now brings the trees back)";
        }
        return;
    }
    ImGui::TextDisabled( "Click: place / select   Right click: move selected here\n"
                         "Delete: remove selected   Ctrl+Z / Ctrl+Y: undo / redo" );
    ImGui::Separator();

    if( ted.catalog.empty() )
    {
        ImGui::TextWrapped( "No tree models loaded (vegetation.json modelSets / editorSets)." );
        return;
    }
    treeTool.model = std::clamp( treeTool.model, 0, int( ted.catalog.size() ) - 1 );
    if( treeTool.brushModels.size() != ted.catalog.size() )
    {
        treeTool.brushModels.assign( ted.catalog.size(), 0 );
        treeTool.brushModels[ 0 ] = 1;
    }
    if( ImGui::BeginCombo( "Model", ted.catalog[ treeTool.model ].name.c_str() ) )
    {
        for( int i = 0; i < int( ted.catalog.size() ); i++ )
        {
            if( ImGui::Selectable( ted.catalog[ i ].name.c_str(), i == treeTool.model ) )
            {
                treeTool.model        = i;
                treeTool.previewShown = false;
            }
        }
        ImGui::EndCombo();
    }
    bool reroll = false;
    reroll |= ImGui::SliderFloat( "Scale", &treeTool.scale, 0.3f, 3.0f, "%.2f" );
    reroll |= ImGui::SliderFloat( "Scale variation", &treeTool.scaleJitter, 0.0f, 0.5f, "%.2f" );
    reroll |= ImGui::Checkbox( "Random rotation", &treeTool.randomYaw );
    ImGui::SameLine();
    if( ImGui::Button( "Reroll" ) )
    {
        reroll = true;
    }
    if( reroll )
    {
        RollNextTree();
        treeTool.previewShown = false;
    }
    ImGui::Checkbox( "Preview at cursor", &treeTool.preview );
    ImGui::Checkbox( "Brush", &treeTool.brush );
    if( treeTool.brush )
    {
        ImGui::SliderFloat( "Radius", &treeTool.brushRadius, 32.0f, 2048.0f, "%.0f" );
        ImGui::SliderInt( "Trees per click", &treeTool.brushCount, 1, 40 );
        ImGui::SliderFloat( "Min spacing", &treeTool.spacing, 16.0f, 512.0f, "%.0f" );
        ImGui::TextDisabled( "Brush models:" );
        for( size_t i = 0; i < ted.catalog.size(); i++ )
        {
            bool on = treeTool.brushModels[ i ] != 0;
            if( ImGui::Checkbox( ( ted.catalog[ i ].name + "##brush" ).c_str(), &on ) )
            {
                treeTool.brushModels[ i ] = on ? 1 : 0;
            }
        }
    }

    ImGui::Separator();
    if( treeTool.selected >= 0 && treeTool.selected < int( ted.trees.size() ) )
    {
        auto& t = ted.trees[ treeTool.selected ];
        ImGui::Text( "Selected: tree %d", treeTool.selected );
        bool changed = false, done = false;
        if( ImGui::BeginCombo( "Model##sel", t.model.c_str() ) )
        {
            for( const auto& c : ted.catalog )
            {
                if( ImGui::Selectable( c.name.c_str(), c.name == t.model ) && c.name != t.model )
                {
                    auto before = ted.trees;
                    ted.trees[ treeTool.selected ].model = c.name;
                    CommitTrees( scene, std::move( before ) );
                }
            }
            ImGui::EndCombo();
        }
        auto& s = ted.trees[ treeTool.selected ];
        auto  track = [ & ]( bool edited ) {
            if( ImGui::IsItemActivated() )
            {
                treeTool.dragStart = ted.trees;
            }
            changed |= edited;
            done |= ImGui::IsItemDeactivatedAfterEdit();
        };
        track( ImGui::DragFloat3( "Position", s.p.data(), 1.0f ) );
        track( ImGui::SliderFloat( "Yaw", &s.yaw, 0.0f, 360.0f, "%.0f" ) );
        track( ImGui::SliderFloat( "Scale##sel", &s.scale, 0.1f, 5.0f, "%.2f" ) );
        if( changed )
        {
            scene.ApplyTreeEdits( nullptr );
            treeTool.previewShown = false;
        }
        if( done )
        {
            CommitTrees( scene, std::move( treeTool.dragStart ) );
        }
        if( ImGui::Button( "Drop to ground" ) )
        {
            const auto g = RaycastStaticScene( scene, { s.p[ 0 ], s.p[ 1 ], s.p[ 2 ] + 64.0f }, { 0, 0, -1 }, 2048.0f );
            if( g.valid )
            {
                auto before = ted.trees;
                ted.trees[ treeTool.selected ].p[ 2 ] = g.point.data[ 2 ];
                CommitTrees( scene, std::move( before ) );
            }
        }
        ImGui::SameLine();
        if( ImGui::Button( "Delete" ) )
        {
            auto before = ted.trees;
            ted.trees.erase( ted.trees.begin() + treeTool.selected );
            treeTool.selected = -1;
            CommitTrees( scene, std::move( before ) );
        }
    }
    else
    {
        ImGui::TextDisabled( "No tree selected" );
    }
}

namespace
{
// "Fixture <texture> <n>" -> "<texture>"; empty for any other light
std::string FixtureTexture( const std::string& name )
{
    constexpr std::string_view prefix = "Fixture ";
    if( name.rfind( prefix, 0 ) != 0 )
    {
        return {};
    }
    const size_t space = name.rfind( ' ' );
    if( space == std::string::npos || space <= prefix.size() )
    {
        return {};
    }
    std::string tex = name.substr( prefix.size(), space - prefix.size() );
    // +0name / +aname are frames of one animated texture
    if( tex.size() > 2 && tex[ 0 ] == '+' )
    {
        tex = tex.substr( 2 );
    }
    return tex;
}
}

void RTGL1::LiveEditor::DrawFixtureBrightness( Scene& scene )
{
    std::map< std::string, int > groups;
    for( const EditableLight& l : lights )
    {
        if( std::string tex = FixtureTexture( l.name ); !tex.empty() )
        {
            groups[ tex ]++;
        }
    }
    if( groups.empty() )
    {
        return;
    }
    if( !ImGui::CollapsingHeader( "Fixture brightness (this map)" ) )
    {
        return;
    }
    ImGui::TextDisabled( "Scales every fixture light of a texture. Saved with the map;\n"
                         "tools/lighting keeps it when it rebuilds the lights." );
    for( const auto& [ tex, count ] : groups )
    {
        const float old = fixtureBrightness.count( tex ) ? fixtureBrightness[ tex ] : 1.0f;
        float value = old;
        const std::string label = tex + " (" + std::to_string( count ) + ")##fxb";
        const bool changed = ImGui::SliderFloat(
            label.c_str(), &value, 0.05f, 4.0f, "%.2f", ImGuiSliderFlags_Logarithmic );
        if( ImGui::IsItemActivated() )
        {
            BeginLightAction();
        }
        if( changed && value > 0.0f && old > 0.0f )
        {
            const float ratio = value / old;
            for( EditableLight& l : lights )
            {
                if( FixtureTexture( l.name ) == tex )
                {
                    LightIntensity( l.value ) *= ratio;
                }
            }
            fixtureBrightness[ tex ] = value;
            ApplyLights( scene ); // direct light follows at once
        }
        if( ImGui::IsItemDeactivated() )
        {
            const bool edited = ImGui::IsItemDeactivatedAfterEdit();
            EndLightAction( edited, scene );
            if( edited && lightmapState.hasLayout )
            {
                lightmapStale = true;
            }
        }
    }

    if( !lightmapState.hasLayout )
    {
        ImGui::TextDisabled( "This map has no baked lightmap: nothing to rebake." );
        return;
    }
    if( rebakeStep != 0 )
    {
        ImGui::TextUnformatted( rebakeStep == 1 ? "Preparing the lightmap bake..."
                                                : "Baking the lightmap..." );
        return;
    }
    if( lightmapStale )
    {
        ImGui::TextColored( ImVec4( 1.0f, 0.8f, 0.3f, 1.0f ),
                            "The baked bounce light still uses the old brightness." );
    }
    ImGui::BeginDisabled( !cvarHost.pfnSetValue );
    if( ImGui::Button( lightmapStale ? "Rebake lightmap (needed)" : "Rebake lightmap" ) )
    {
        // every brush entity in the scene, not only the visible ones: otherwise bake rays
        // pass through missing walls and pick up sky
        if( cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "sv_novis 1" );
        }
        rebakeStep      = 1;
        rebakeFrames    = 30;
        rebakeSawBaking = false;
        rebakeMapSerial = mapSerial;
    }
    ImGui::EndDisabled();
}

void RTGL1::LiveEditor::TickLightmapRebake()
{
    if( rebakeStep == 0 )
    {
        return;
    }
    auto finish = [ this ]( const char* message ) {
        if( cvarHost.pfnSetValue )
        {
            cvarHost.pfnSetValue( cvarHost.pUserData, "rt_lightmap_bake", 0.0f );
        }
        if( cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "sv_novis 0" );
        }
        rebakeStep    = 0;
        statusMessage = message;
    };
    if( rebakeMapSerial != mapSerial )
    {
        finish( "Lightmap bake cancelled: the map changed" );
        return;
    }
    if( rebakeStep == 1 )
    {
        if( --rebakeFrames <= 0 )
        {
            cvarHost.pfnSetValue( cvarHost.pUserData, "rt_lightmap_bake", 1.0f );
            rebakeStep   = 2;
            rebakeFrames = 120;
        }
        return;
    }
    if( lightmapState.baking )
    {
        rebakeSawBaking = true;
        return;
    }
    if( rebakeSawBaking )
    {
        lightmapStale = false;
        finish( "Lightmap rebaked and saved" );
    }
    else if( --rebakeFrames <= 0 )
    {
        finish( "Lightmap bake did not start" );
    }
}


// ============================================================================
// Map Entities editor (HungerRedux/pickups/<map>.txt + BSP crates & corpses)
// ============================================================================
namespace
{
const char* const kSkillOptions[] = { "all", "easy", "normal" };

int SkillToIndex( std::string_view skill )
{
    if( skill == "easy" ) return 1;
    if( skill == "normal" ) return 2;
    return 0;
}

bool ContainsNoCase( std::string_view haystack, std::string_view needle )
{
    if( needle.empty() ) return true;
    if( needle.size() > haystack.size() ) return false;
    for( size_t i = 0; i + needle.size() <= haystack.size(); ++i )
    {
        bool match = true;
        for( size_t j = 0; j < needle.size(); ++j )
        {
            if( std::tolower( static_cast< unsigned char >( haystack[ i + j ] ) ) !=
                std::tolower( static_cast< unsigned char >( needle[ j ] ) ) )
            {
                match = false;
                break;
            }
        }
        if( match ) return true;
    }
    return false;
}

std::string FormatItemDisplay( std::string_view classname )
{
    if( classname.empty() ) return "(empty)";
    if( const char* label = RTGL1::PrettyEntityLabel( classname ) )
    {
        return std::string( label ) + " (" + std::string( classname ) + ")";
    }
    return std::string( classname );
}

std::string ShortItemTag( std::string_view classname )
{
    if( classname.empty() ) return "empty";
    if( const char* label = RTGL1::PrettyEntityLabel( classname ) )
    {
        return label;
    }
    return std::string( classname );
}

bool DrawPickupClassCombo( const char* id, std::string& classname, bool allowNone )
{
    const auto&       catalog = RTGL1::GetPickupCatalog();
    const std::string preview = FormatItemDisplay( classname );
    bool              changed = false;
    if( ImGui::BeginCombo( id, preview.c_str() ) )
    {
        if( allowNone )
        {
            const bool sel = classname.empty();
            if( ImGui::Selectable( "(none / empty)", sel ) && !sel )
            {
                classname.clear();
                changed = true;
            }
            ImGui::Separator();
        }
        auto drawGroup = [ & ]( const char* header, RTGL1::MapEntityCategory cat ) {
            ImGui::TextDisabled( "%s", header );
            for( const auto& item : catalog )
            {
                if( item.category != cat ) continue;
                const bool        sel   = ( classname == item.classname );
                const std::string entry = std::string( item.label ) + "  [" + item.classname + "]";
                if( ImGui::Selectable( entry.c_str(), sel ) && !sel )
                {
                    classname = item.classname;
                    changed   = true;
                }
                if( sel ) ImGui::SetItemDefaultFocus();
            }
        };
        drawGroup( "Weapons", RTGL1::MapEntityCategory::Weapon );
        ImGui::Separator();
        drawGroup( "Ammo", RTGL1::MapEntityCategory::Ammo );
        ImGui::Separator();
        drawGroup( "Health & Items", RTGL1::MapEntityCategory::Medkit );
        ImGui::EndCombo();
    }
    return changed;
}

bool DrawSkillCombo( const char* id, std::string& skill )
{
    int idx = SkillToIndex( skill );
    if( ImGui::Combo( id, &idx, kSkillOptions, 3 ) )
    {
        skill = kSkillOptions[ idx ];
        return true;
    }
    return false;
}

ImU32 ColorForPickup( std::string_view classname )
{
    switch( RTGL1::ClassifyPickupClass( classname ) )
    {
        case RTGL1::MapEntityCategory::Weapon: return IM_COL32( 255, 165, 50, 235 );
        case RTGL1::MapEntityCategory::Ammo:   return IM_COL32( 70, 210, 255, 235 );
        case RTGL1::MapEntityCategory::Medkit: return IM_COL32( 85, 235, 115, 235 );
        default:                               return IM_COL32( 220, 220, 220, 220 );
    }
}

void MakeYawMatrix( const std::array< float, 3 >& pos, float yawDeg, float out[ 16 ] )
{
    const float rad = yawDeg * ( 3.14159265358979323846f / 180.0f );
    const float c   = std::cos( rad );
    const float s   = std::sin( rad );
    out[ 0 ]  = c;      out[ 1 ]  = s;      out[ 2 ]  = 0.0f; out[ 3 ]  = 0.0f;
    out[ 4 ]  = -s;     out[ 5 ]  = c;      out[ 6 ]  = 0.0f; out[ 7 ]  = 0.0f;
    out[ 8 ]  = 0.0f;   out[ 9 ]  = 0.0f;   out[ 10 ] = 1.0f; out[ 11 ] = 0.0f;
    out[ 12 ] = pos[ 0 ]; out[ 13 ] = pos[ 1 ]; out[ 14 ] = pos[ 2 ]; out[ 15 ] = 1.0f;
}

float ExtractYawDeg( const float m[ 16 ] )
{
    float deg = std::atan2( m[ 1 ], m[ 0 ] ) * ( 180.0f / 3.14159265358979323846f );
    while( deg < 0.0f ) deg += 360.0f;
    while( deg >= 360.0f ) deg -= 360.0f;
    return deg;
}

void MoveCorpseWithLoot( RTGL1::MapEntityState&        state,
                         int                           corpseIdx,
                         const std::array< float, 3 >& newOrigin )
{
    if( corpseIdx < 0 || corpseIdx >= static_cast< int >( state.corpses.size() ) )
    {
        return;
    }
    const auto lootIndices = RTGL1::FindCorpseLootIndices( state, corpseIdx );
    auto&      corpse      = state.corpses[ corpseIdx ];
    const float dx         = newOrigin[ 0 ] - corpse.origin[ 0 ];
    const float dy         = newOrigin[ 1 ] - corpse.origin[ 1 ];
    const float dz         = newOrigin[ 2 ] - corpse.origin[ 2 ];
    corpse.origin          = newOrigin;
    for( int idx : lootIndices )
    {
        state.pickups[ idx ].origin[ 0 ] += dx;
        state.pickups[ idx ].origin[ 1 ] += dy;
        state.pickups[ idx ].origin[ 2 ] += dz;
    }
}
} // namespace

void RTGL1::LiveEditor::LoadMapEntityTool()
{
    entityTool.doc           = LoadMapEntities( overrideFolder, currentMap );
    entityTool.selKind       = EntitySelectionKind::None;
    entityTool.selIndex      = -1;
    entityTool.gizmoDragging = false;
    entityTool.fieldDragging = false;
    entityTool.undo.clear();
    entityTool.redo.clear();
}

void RTGL1::LiveEditor::CommitEntities( MapEntityState before, const char* reason )
{
    entityTool.undo.push_back( std::move( before ) );
    if( entityTool.undo.size() > 150 )
    {
        entityTool.undo.erase( entityTool.undo.begin() );
    }
    entityTool.redo.clear();

    std::string error;
    if( SaveMapEntities( entityTool.doc, error ) )
    {
        entityTool.doc.fromFile = true;
        statusMessage           = reason ? std::string( "Entities: " ) + reason : "Entities saved";
        if( cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "pickups_reload" );
        }
    }
    else
    {
        statusMessage = "Entities save failed: " + error;
    }
}

void RTGL1::LiveEditor::UndoEntities( bool redo )
{
    auto& from = redo ? entityTool.redo : entityTool.undo;
    auto& to   = redo ? entityTool.undo : entityTool.redo;
    if( from.empty() )
    {
        return;
    }
    to.push_back( entityTool.doc.state );
    entityTool.doc.state = std::move( from.back() );
    from.pop_back();
    entityTool.selKind  = EntitySelectionKind::None;
    entityTool.selIndex = -1;

    std::string error;
    if( SaveMapEntities( entityTool.doc, error ) )
    {
        entityTool.doc.fromFile = true;
        if( cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "pickups_reload" );
        }
        statusMessage = redo ? "Entities: redo" : "Entities: undo";
    }
    else
    {
        statusMessage = "Entities save failed: " + error;
    }
}

void RTGL1::LiveEditor::DeleteSelectedEntity()
{
    auto& state = entityTool.doc.state;
    if( entityTool.selKind == EntitySelectionKind::Pickup &&
        entityTool.selIndex >= 0 &&
        entityTool.selIndex < static_cast< int >( state.pickups.size() ) )
    {
        auto before = state;
        state.pickups.erase( state.pickups.begin() + entityTool.selIndex );
        entityTool.selKind  = EntitySelectionKind::None;
        entityTool.selIndex = -1;
        CommitEntities( std::move( before ), "deleted pickup" );
    }
    else if( entityTool.selKind == EntitySelectionKind::Corpse &&
             entityTool.selIndex >= 0 &&
             entityTool.selIndex < static_cast< int >( state.corpses.size() ) )
    {
        auto  before = state;
        auto& corpse = state.corpses[ entityTool.selIndex ];
        if( corpse.isBsp )
        {
            corpse.deleted = !corpse.deleted;
            CommitEntities( std::move( before ), corpse.deleted ? "hid BSP corpse" : "restored BSP corpse" );
        }
        else
        {
            state.corpses.erase( state.corpses.begin() + entityTool.selIndex );
            entityTool.selKind  = EntitySelectionKind::None;
            entityTool.selIndex = -1;
            CommitEntities( std::move( before ), "deleted corpse" );
        }
    }
}

void RTGL1::LiveEditor::DuplicateSelectedEntity()
{
    auto& state = entityTool.doc.state;
    if( entityTool.selKind == EntitySelectionKind::Pickup &&
        entityTool.selIndex >= 0 &&
        entityTool.selIndex < static_cast< int >( state.pickups.size() ) )
    {
        auto        before = state;
        PickupEntry copy   = state.pickups[ entityTool.selIndex ];
        copy.origin[ 0 ] += 24.0f;
        copy.comment.clear();
        state.pickups.push_back( std::move( copy ) );
        entityTool.selIndex = static_cast< int >( state.pickups.size() ) - 1;
        CommitEntities( std::move( before ), "duplicated pickup" );
    }
    else if( entityTool.selKind == EntitySelectionKind::Corpse &&
             entityTool.selIndex >= 0 &&
             entityTool.selIndex < static_cast< int >( state.corpses.size() ) )
    {
        auto        before = state;
        CorpseEntry copy   = state.corpses[ entityTool.selIndex ];
        copy.isBsp         = false;
        copy.deleted       = false;
        copy.origin[ 0 ] += 32.0f;
        copy.origOrigin = copy.origin;
        state.corpses.push_back( std::move( copy ) );
        entityTool.selIndex = static_cast< int >( state.corpses.size() ) - 1;
        CommitEntities( std::move( before ), "duplicated corpse" );
    }
}

void RTGL1::LiveEditor::DrawEntityGizmo( const RgDrawFrameInfo& drawInfo )
{
    auto& state = entityTool.doc.state;
    std::array< float, 3 >* targetOrigin = nullptr;
    float*                  targetYaw    = nullptr;
    int                     corpseIdx    = -1;

    if( entityTool.selKind == EntitySelectionKind::Pickup &&
        entityTool.selIndex >= 0 &&
        entityTool.selIndex < static_cast< int >( state.pickups.size() ) )
    {
        targetOrigin = &state.pickups[ entityTool.selIndex ].origin;
        targetYaw    = &state.pickups[ entityTool.selIndex ].yaw;
    }
    else if( entityTool.selKind == EntitySelectionKind::Corpse &&
             entityTool.selIndex >= 0 &&
             entityTool.selIndex < static_cast< int >( state.corpses.size() ) &&
             !state.corpses[ entityTool.selIndex ].deleted )
    {
        corpseIdx    = entityTool.selIndex;
        targetOrigin = &state.corpses[ corpseIdx ].origin;
        targetYaw    = &state.corpses[ corpseIdx ].yaw;
    }
    if( !targetOrigin || !targetYaw )
    {
        return;
    }

    float matrix[ 16 ];
    MakeYawMatrix( *targetOrigin, *targetYaw, matrix );

    float    projection[ 16 ];
    ImGuiIO& io = ImGui::GetIO();
    Matrix::MakeProjectionMatrix( projection,
                                  io.DisplaySize.x / io.DisplaySize.y,
                                  drawInfo.fovYRadians,
                                  drawInfo.cameraNear,
                                  drawInfo.cameraFar );
    projection[ 1 * 4 + 1 ] = -projection[ 1 * 4 + 1 ];

    ImGuizmo::SetOrthographic( false );
    ImGuizmo::SetDrawlist( ImGui::GetForegroundDrawList() );
    ImGuizmo::SetRect( 0, 0, io.DisplaySize.x, io.DisplaySize.y );

    if( ImGui::RadioButton( "Move gizmo##ent", !rotateGizmo ) ) rotateGizmo = false;
    ImGui::SameLine();
    if( ImGui::RadioButton( "Rotate gizmo##ent", rotateGizmo ) ) rotateGizmo = true;

    const ImGuizmo::OPERATION op =
        rotateGizmo ? ImGuizmo::ROTATE_Z : ImGuizmo::TRANSLATE;

    const bool wasUsing = entityTool.gizmoDragging;
    ImGuizmo::Manipulate( drawInfo.view, projection, op, ImGuizmo::WORLD, matrix );
    const bool isUsing = ImGuizmo::IsUsing();

    if( isUsing && !wasUsing )
    {
        entityTool.gizmoDragging = true;
        entityTool.dragStart     = state;
    }
    if( isUsing )
    {
        if( rotateGizmo )
        {
            *targetYaw = ExtractYawDeg( matrix );
        }
        else
        {
            const std::array< float, 3 > newPos{ matrix[ 12 ], matrix[ 13 ], matrix[ 14 ] };
            if( corpseIdx >= 0 )
            {
                MoveCorpseWithLoot( state, corpseIdx, newPos );
            }
            else
            {
                *targetOrigin = newPos;
            }
        }
    }
    if( !isUsing && wasUsing )
    {
        entityTool.gizmoDragging = false;
        CommitEntities( std::move( entityTool.dragStart ),
                        rotateGizmo ? "rotated entity" : "moved entity" );
    }
}

void RTGL1::LiveEditor::DrawEntityPanel( const RgDrawFrameInfo& drawInfo, Scene& scene )
{
    if( currentMap.empty() )
    {
        ImGui::TextDisabled( "No map loaded." );
        return;
    }

    auto& state = entityTool.doc.state;
    ImGui::Text( "%s  (%d pickups, %d crates, %d corpses)",
                 entityTool.doc.pickupsFile.filename().string().c_str(),
                 static_cast< int >( state.pickups.size() ),
                 static_cast< int >( state.crates.size() ),
                 static_cast< int >( state.corpses.size() ) );
    if( !entityTool.doc.fromFile )
    {
        ImGui::TextColored( ImVec4( 1, 0.8f, 0.35f, 1 ),
                            "Seeded from BSP (first edit creates pickups/%s.txt)",
                            currentMap.c_str() );
    }

    if( ImGui::Button( "Undo##ent" ) ) UndoEntities( false );
    ImGui::SameLine();
    if( ImGui::Button( "Redo##ent" ) ) UndoEntities( true );
    ImGui::SameLine();
    if( ImGui::Button( "Reload##ent" ) )
    {
        LoadMapEntityTool();
        if( cvarHost.pfnCommand )
        {
            cvarHost.pfnCommand( cvarHost.pUserData, "pickups_reload" );
        }
        statusMessage = "Entities reloaded from disk";
    }

    ImGui::Separator();

    // --- Place New bar ---
    if( ImGui::CollapsingHeader( "Place new entity", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        ImGui::Checkbox( "Click viewport to place", &entityTool.placeMode );
        ImGui::SameLine();
        ImGui::Checkbox( "Place corpse", &entityTool.placeCorpse );

        if( !entityTool.placeCorpse )
        {
            const auto& catalog = GetPickupCatalog();
            entityTool.placePickupCatalog =
                std::clamp( entityTool.placePickupCatalog, 0, static_cast< int >( catalog.size() ) - 1 );
            std::string chosen = catalog[ entityTool.placePickupCatalog ].classname;
            if( DrawPickupClassCombo( "Item##place", chosen, false ) )
            {
                for( int i = 0; i < static_cast< int >( catalog.size() ); ++i )
                {
                    if( chosen == catalog[ i ].classname )
                    {
                        entityTool.placePickupCatalog = i;
                        break;
                    }
                }
            }
            ImGui::Combo( "Skill##place", &entityTool.placeSkill, kSkillOptions, 3 );
        }
        else
        {
            const auto& corpses = GetCorpseCatalog();
            entityTool.placeCorpseCatalog =
                std::clamp( entityTool.placeCorpseCatalog, 0, static_cast< int >( corpses.size() ) - 1 );
            if( ImGui::BeginCombo( "Corpse##place", corpses[ entityTool.placeCorpseCatalog ].label ) )
            {
                for( int i = 0; i < static_cast< int >( corpses.size() ); ++i )
                {
                    const bool sel = ( i == entityTool.placeCorpseCatalog );
                    if( ImGui::Selectable( corpses[ i ].label, sel ) )
                    {
                        entityTool.placeCorpseCatalog = i;
                    }
                }
                ImGui::EndCombo();
            }
        }

        if( ImGui::Button( "Place in front of camera" ) )
        {
            float inv[ 16 ];
            Matrix::Inverse( inv, drawInfo.view );
            RgFloat3D pos{ inv[ 12 ] - inv[ 8 ] * 72.0f,
                           inv[ 13 ] - inv[ 9 ] * 72.0f,
                           inv[ 14 ] - inv[ 10 ] * 72.0f };
            const auto floorHit = RaycastStaticScene( scene, pos, { 0, 0, -1 }, 256.0f );
            if( floorHit.valid )
            {
                pos = { floorHit.point.data[ 0 ],
                        floorHit.point.data[ 1 ],
                        floorHit.point.data[ 2 ] + ( entityTool.placeCorpse ? 2.0f : 8.0f ) };
            }
            const float camYaw = std::atan2( -inv[ 9 ], -inv[ 8 ] ) * ( 180.0f / 3.14159265358979323846f );
            auto        before = state;
            if( !entityTool.placeCorpse )
            {
                PickupEntry p;
                p.skill     = kSkillOptions[ entityTool.placeSkill ];
                p.classname = GetPickupCatalog()[ entityTool.placePickupCatalog ].classname;
                p.origin    = { pos.data[ 0 ], pos.data[ 1 ], pos.data[ 2 ] };
                p.yaw       = camYaw;
                state.pickups.push_back( std::move( p ) );
                entityTool.selKind  = EntitySelectionKind::Pickup;
                entityTool.selIndex = static_cast< int >( state.pickups.size() ) - 1;
                CommitEntities( std::move( before ), "placed pickup" );
            }
            else
            {
                CorpseEntry c;
                c.isBsp      = false;
                c.classname  = GetCorpseCatalog()[ entityTool.placeCorpseCatalog ].classname;
                c.origin     = { pos.data[ 0 ], pos.data[ 1 ], pos.data[ 2 ] };
                c.origOrigin = c.origin;
                c.yaw        = camYaw;
                c.origYaw    = camYaw;
                state.corpses.push_back( std::move( c ) );
                entityTool.selKind  = EntitySelectionKind::Corpse;
                entityTool.selIndex = static_cast< int >( state.corpses.size() ) - 1;
                CommitEntities( std::move( before ), "placed corpse" );
            }
        }
        ImGui::TextDisabled( "Left-click marker: select   Right-click surface: move selected" );
    }

    ImGui::Separator();

    // --- Filter & List ---
    ImGui::RadioButton( "All##entf", &entityTool.filterTab, 0 );
    ImGui::SameLine();
    ImGui::RadioButton( "Pickups##entf", &entityTool.filterTab, 1 );
    ImGui::SameLine();
    ImGui::RadioButton( "Crates##entf", &entityTool.filterTab, 2 );
    ImGui::SameLine();
    ImGui::RadioButton( "Corpses##entf", &entityTool.filterTab, 3 );

    ImGui::InputTextWithHint( "##entsearch", "Filter by name / *model...", entityTool.search, sizeof( entityTool.search ) );
    ImGui::SliderFloat( "Marker range", &entityTool.markerMaxDist, 300.0f, 6000.0f, "%.0f" );
    ImGui::Checkbox( "Show empty crates", &entityTool.showEmptyCrates );

    const float listHeight = 200.0f;
    if( ImGui::BeginChild( "##entlist", ImVec2( 0, listHeight ), true ) )
    {
        const std::string_view q( entityTool.search );

        if( entityTool.filterTab == 0 || entityTool.filterTab == 1 )
        {
            for( int i = 0; i < static_cast< int >( state.pickups.size() ); ++i )
            {
                const auto& p     = state.pickups[ i ];
                const auto  label = ShortItemTag( p.classname );
                if( !ContainsNoCase( p.classname, q ) && !ContainsNoCase( label, q ) )
                {
                    continue;
                }
                const int   ownerCorpse = FindOwnerCorpseIndex( state, i );
                const char* tag         = "[ITEM]";
                ImVec4      col( 0.9f, 0.9f, 0.9f, 1.0f );
                switch( ClassifyPickupClass( p.classname ) )
                {
                    case MapEntityCategory::Weapon: tag = "[WPN]"; col = ImVec4( 1.0f, 0.68f, 0.25f, 1.0f ); break;
                    case MapEntityCategory::Ammo:   tag = "[AMMO]"; col = ImVec4( 0.35f, 0.85f, 1.0f, 1.0f ); break;
                    case MapEntityCategory::Medkit: tag = "[MED]"; col = ImVec4( 0.4f, 0.95f, 0.5f, 1.0f ); break;
                    default: break;
                }
                char row[ 160 ];
                std::snprintf( row,
                               sizeof( row ),
                               "%s %s [%s]%s##p%d",
                               tag,
                               label.c_str(),
                               p.skill.c_str(),
                               ownerCorpse >= 0 ? " (in corpse)" : "",
                               i );
                const bool sel = ( entityTool.selKind == EntitySelectionKind::Pickup &&
                                   entityTool.selIndex == i );
                ImGui::PushStyleColor( ImGuiCol_Text, col );
                if( ImGui::Selectable( row, sel ) )
                {
                    entityTool.selKind  = EntitySelectionKind::Pickup;
                    entityTool.selIndex = i;
                }
                ImGui::PopStyleColor();
            }
        }

        if( entityTool.filterTab == 0 || entityTool.filterTab == 2 )
        {
            for( int i = 0; i < static_cast< int >( state.crates.size() ); ++i )
            {
                const auto& c = state.crates[ i ];
                if( !entityTool.showEmptyCrates && c.contents.empty() )
                {
                    continue;
                }
                const auto contentLabel = ShortItemTag( c.contents );
                if( !ContainsNoCase( c.model, q ) && !ContainsNoCase( c.contents, q ) &&
                    !ContainsNoCase( contentLabel, q ) )
                {
                    continue;
                }
                char row[ 160 ];
                std::snprintf( row,
                               sizeof( row ),
                               "[CRATE] %s -> %s%s##c%d",
                               c.model.c_str(),
                               contentLabel.c_str(),
                               c.contents.empty() ? "" : ( " [" + c.skill + "]" ).c_str(),
                               i );
                const bool sel = ( entityTool.selKind == EntitySelectionKind::Crate &&
                                   entityTool.selIndex == i );
                ImGui::PushStyleColor( ImGuiCol_Text,
                                       c.contents.empty() ? ImVec4( 0.65f, 0.62f, 0.52f, 1.0f )
                                                          : ImVec4( 1.0f, 0.9f, 0.45f, 1.0f ) );
                if( ImGui::Selectable( row, sel ) )
                {
                    entityTool.selKind  = EntitySelectionKind::Crate;
                    entityTool.selIndex = i;
                }
                ImGui::PopStyleColor();
            }
        }

        if( entityTool.filterTab == 0 || entityTool.filterTab == 3 )
        {
            for( int i = 0; i < static_cast< int >( state.corpses.size() ); ++i )
            {
                const auto& corpse = state.corpses[ i ];
                const auto  label  = ShortItemTag( corpse.classname );
                if( !ContainsNoCase( corpse.classname, q ) && !ContainsNoCase( label, q ) )
                {
                    continue;
                }
                const auto loot = FindCorpseLootIndices( state, i );
                char       row[ 160 ];
                std::snprintf( row,
                               sizeof( row ),
                               "[CORPSE] %s (%d loot)%s##k%d",
                               label.c_str(),
                               static_cast< int >( loot.size() ),
                               corpse.deleted ? " [HIDDEN]" : "",
                               i );
                const bool sel = ( entityTool.selKind == EntitySelectionKind::Corpse &&
                                   entityTool.selIndex == i );
                ImGui::PushStyleColor( ImGuiCol_Text,
                                       corpse.deleted ? ImVec4( 0.55f, 0.45f, 0.55f, 1.0f )
                                                      : ImVec4( 0.95f, 0.55f, 0.95f, 1.0f ) );
                if( ImGui::Selectable( row, sel ) )
                {
                    entityTool.selKind  = EntitySelectionKind::Corpse;
                    entityTool.selIndex = i;
                }
                ImGui::PopStyleColor();
            }
        }
    }
    ImGui::EndChild();

    ImGui::Separator();

    // --- Selected Entity Inspector ---
    if( entityTool.selKind == EntitySelectionKind::Pickup &&
        entityTool.selIndex >= 0 &&
        entityTool.selIndex < static_cast< int >( state.pickups.size() ) )
    {
        auto& p = state.pickups[ entityTool.selIndex ];
        ImGui::Text( "Selected pickup #%d", entityTool.selIndex );

        std::string cls = p.classname;
        if( DrawPickupClassCombo( "Item##sel", cls, false ) )
        {
            auto before                                 = state;
            state.pickups[ entityTool.selIndex ].classname = cls;
            CommitEntities( std::move( before ), "changed pickup item" );
        }
        std::string sk = p.skill;
        if( DrawSkillCombo( "Skill##sel", sk ) )
        {
            auto before                             = state;
            state.pickups[ entityTool.selIndex ].skill = sk;
            CommitEntities( std::move( before ), "changed pickup skill" );
        }

        const int ownerCorpse = FindOwnerCorpseIndex( state, entityTool.selIndex );
        if( ownerCorpse >= 0 )
        {
            ImGui::TextColored( ImVec4( 0.95f, 0.6f, 0.95f, 1.0f ),
                                "Inside corpse: %s",
                                ShortItemTag( state.corpses[ ownerCorpse ].classname ).c_str() );
            ImGui::SameLine();
            if( ImGui::SmallButton( "Select corpse" ) )
            {
                entityTool.selKind  = EntitySelectionKind::Corpse;
                entityTool.selIndex = ownerCorpse;
                return;
            }
        }

        if( ImGui::DragFloat3( "Position##sel", p.origin.data(), 1.0f, -16384.0f, 16384.0f, "%.1f" ) )
        {
            if( !entityTool.fieldDragging )
            {
                entityTool.fieldDragging = true;
                entityTool.dragStart     = state;
            }
        }
        if( ImGui::IsItemActivated() )
        {
            entityTool.fieldDragging = true;
            entityTool.dragStart     = state;
        }
        if( ImGui::IsItemDeactivatedAfterEdit() && entityTool.fieldDragging )
        {
            entityTool.fieldDragging = false;
            CommitEntities( std::move( entityTool.dragStart ), "moved pickup" );
        }

        if( ImGui::DragFloat( "Yaw##sel", &p.yaw, 1.0f, 0.0f, 360.0f, "%.0f" ) )
        {
            if( !entityTool.fieldDragging )
            {
                entityTool.fieldDragging = true;
                entityTool.dragStart     = state;
            }
        }
        if( ImGui::IsItemActivated() )
        {
            entityTool.fieldDragging = true;
            entityTool.dragStart     = state;
        }
        if( ImGui::IsItemDeactivatedAfterEdit() && entityTool.fieldDragging )
        {
            entityTool.fieldDragging = false;
            CommitEntities( std::move( entityTool.dragStart ), "rotated pickup" );
        }

        if( ImGui::Button( "Drop to floor" ) )
        {
            const auto hit = RaycastStaticScene(
                scene,
                { p.origin[ 0 ], p.origin[ 1 ], p.origin[ 2 ] + 16.0f },
                { 0, 0, -1 },
                512.0f );
            if( hit.valid )
            {
                auto before                                    = state;
                state.pickups[ entityTool.selIndex ].origin[ 2 ] = hit.point.data[ 2 ] + 8.0f;
                CommitEntities( std::move( before ), "dropped pickup to floor" );
            }
        }
        ImGui::SameLine();
        if( ImGui::Button( "Duplicate##sel" ) ) DuplicateSelectedEntity();
        ImGui::SameLine();
        if( ImGui::Button( "Delete##sel" ) ) DeleteSelectedEntity();

        DrawEntityGizmo( drawInfo );
    }
    else if( entityTool.selKind == EntitySelectionKind::Crate &&
             entityTool.selIndex >= 0 &&
             entityTool.selIndex < static_cast< int >( state.crates.size() ) )
    {
        auto& c = state.crates[ entityTool.selIndex ];
        ImGui::Text( "Selected crate %s  (%.0f, %.0f, %.0f)",
                     c.model.c_str(),
                     c.center[ 0 ],
                     c.center[ 1 ],
                     c.center[ 2 ] );
        std::string contents = c.contents;
        if( DrawPickupClassCombo( "Contents##crate", contents, true ) )
        {
            auto before                                  = state;
            state.crates[ entityTool.selIndex ].contents = contents;
            state.crates[ entityTool.selIndex ].hasOverride = true;
            CommitEntities( std::move( before ),
                            contents.empty() ? "cleared crate" : "updated crate contents" );
        }
        if( !c.contents.empty() )
        {
            std::string sk = c.skill;
            if( DrawSkillCombo( "Skill##crate", sk ) )
            {
                auto before                               = state;
                state.crates[ entityTool.selIndex ].skill = sk;
                CommitEntities( std::move( before ), "updated crate skill" );
            }
            if( ImGui::Button( "Clear contents" ) )
            {
                auto before = state;
                state.crates[ entityTool.selIndex ].contents.clear();
                CommitEntities( std::move( before ), "cleared crate" );
            }
        }
    }
    else if( entityTool.selKind == EntitySelectionKind::Corpse &&
             entityTool.selIndex >= 0 &&
             entityTool.selIndex < static_cast< int >( state.corpses.size() ) )
    {
        auto& corpse = state.corpses[ entityTool.selIndex ];
        ImGui::Text( "Selected corpse: %s (%s)",
                     ShortItemTag( corpse.classname ).c_str(),
                     corpse.isBsp ? "BSP" : "Placed" );

        if( !corpse.isBsp )
        {
            const auto& catalog = GetCorpseCatalog();
            if( ImGui::BeginCombo( "Type##corpse", ShortItemTag( corpse.classname ).c_str() ) )
            {
                for( const auto& item : catalog )
                {
                    const bool sel = ( corpse.classname == item.classname );
                    if( ImGui::Selectable( item.label, sel ) && !sel )
                    {
                        auto before                                     = state;
                        state.corpses[ entityTool.selIndex ].classname = item.classname;
                        CommitEntities( std::move( before ), "changed corpse type" );
                    }
                }
                ImGui::EndCombo();
            }
            int pose = corpse.pose;
            if( ImGui::SliderInt( "Pose##corpse", &pose, 0, 5 ) )
            {
                auto before                                = state;
                state.corpses[ entityTool.selIndex ].pose = pose;
                CommitEntities( std::move( before ), "changed corpse pose" );
            }
        }

        if( !corpse.deleted )
        {
            std::array< float, 3 > pos = corpse.origin;
            if( ImGui::DragFloat3( "Position##corpse", pos.data(), 1.0f, -16384.0f, 16384.0f, "%.1f" ) )
            {
                if( !entityTool.fieldDragging )
                {
                    entityTool.fieldDragging = true;
                    entityTool.dragStart     = state;
                }
                MoveCorpseWithLoot( state, entityTool.selIndex, pos );
            }
            if( ImGui::IsItemActivated() )
            {
                entityTool.fieldDragging = true;
                entityTool.dragStart     = state;
            }
            if( ImGui::IsItemDeactivatedAfterEdit() && entityTool.fieldDragging )
            {
                entityTool.fieldDragging = false;
                CommitEntities( std::move( entityTool.dragStart ), "moved corpse" );
            }

            if( ImGui::DragFloat( "Yaw##corpse", &corpse.yaw, 1.0f, 0.0f, 360.0f, "%.0f" ) )
            {
                if( !entityTool.fieldDragging )
                {
                    entityTool.fieldDragging = true;
                    entityTool.dragStart     = state;
                }
            }
            if( ImGui::IsItemActivated() )
            {
                entityTool.fieldDragging = true;
                entityTool.dragStart     = state;
            }
            if( ImGui::IsItemDeactivatedAfterEdit() && entityTool.fieldDragging )
            {
                entityTool.fieldDragging = false;
                CommitEntities( std::move( entityTool.dragStart ), "rotated corpse" );
            }

            if( ImGui::Button( "Drop to floor##corpse" ) )
            {
                const auto hit = RaycastStaticScene(
                    scene,
                    { corpse.origin[ 0 ], corpse.origin[ 1 ], corpse.origin[ 2 ] + 24.0f },
                    { 0, 0, -1 },
                    512.0f );
                if( hit.valid )
                {
                    auto before = state;
                    MoveCorpseWithLoot(
                        state,
                        entityTool.selIndex,
                        { corpse.origin[ 0 ], corpse.origin[ 1 ], hit.point.data[ 2 ] + 2.0f } );
                    CommitEntities( std::move( before ), "dropped corpse to floor" );
                }
            }
            ImGui::SameLine();
        }
        if( ImGui::Button( corpse.isBsp ? ( corpse.deleted ? "Restore corpse" : "Hide corpse" )
                                        : "Delete corpse" ) )
        {
            DeleteSelectedEntity();
            return;
        }

        if( !corpse.deleted )
        {
            DrawEntityGizmo( drawInfo );

            ImGui::Separator();
            const auto lootIndices = FindCorpseLootIndices( state, entityTool.selIndex );
            ImGui::Text( "Corpse loot (%d items)", static_cast< int >( lootIndices.size() ) );
            for( int k = 0; k < static_cast< int >( lootIndices.size() ); ++k )
            {
                const int idx = lootIndices[ k ];
                ImGui::PushID( idx );
                std::string cls = state.pickups[ idx ].classname;
                ImGui::SetNextItemWidth( 190.0f );
                if( DrawPickupClassCombo( "##cloot", cls, false ) )
                {
                    auto before                    = state;
                    state.pickups[ idx ].classname = cls;
                    CommitEntities( std::move( before ), "edited corpse loot" );
                }
                ImGui::SameLine();
                std::string sk = state.pickups[ idx ].skill;
                ImGui::SetNextItemWidth( 75.0f );
                if( DrawSkillCombo( "##cskill", sk ) )
                {
                    auto before                = state;
                    state.pickups[ idx ].skill = sk;
                    CommitEntities( std::move( before ), "edited corpse loot skill" );
                }
                ImGui::SameLine();
                if( ImGui::SmallButton( "X" ) )
                {
                    auto before = state;
                    state.pickups.erase( state.pickups.begin() + idx );
                    CommitEntities( std::move( before ), "removed corpse loot" );
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }

            // Add loot to corpse
            const auto& catalog = GetPickupCatalog();
            entityTool.addCorpseLootCatalog =
                std::clamp( entityTool.addCorpseLootCatalog, 0, static_cast< int >( catalog.size() ) - 1 );
            std::string addCls = catalog[ entityTool.addCorpseLootCatalog ].classname;
            ImGui::SetNextItemWidth( 190.0f );
            if( DrawPickupClassCombo( "##addloot", addCls, false ) )
            {
                for( int i = 0; i < static_cast< int >( catalog.size() ); ++i )
                {
                    if( addCls == catalog[ i ].classname )
                    {
                        entityTool.addCorpseLootCatalog = i;
                        break;
                    }
                }
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth( 75.0f );
            ImGui::Combo( "##addlootskill", &entityTool.addCorpseLootSkill, kSkillOptions, 3 );
            ImGui::SameLine();
            if( ImGui::Button( "+ Add loot" ) )
            {
                auto        before = state;
                PickupEntry p;
                p.skill     = kSkillOptions[ entityTool.addCorpseLootSkill ];
                p.classname = catalog[ entityTool.addCorpseLootCatalog ].classname;
                p.origin    = corpse.origin;
                p.yaw       = corpse.yaw;
                p.comment   = "corpse";
                state.pickups.push_back( std::move( p ) );
                CommitEntities( std::move( before ), "added corpse loot" );
            }
        }
    }
    else
    {
        ImGui::TextDisabled( "Select an entity from the list or click a marker in the viewport." );
    }
}

void RTGL1::LiveEditor::DrawEntityGlyphs( const RgDrawFrameInfo& drawInfo )
{
    if( !workspaceOpen || !windows.entities )
    {
        return;
    }

    ImDrawList*  drawList = ImGui::GetForegroundDrawList();
    const ImVec2 size     = ImGui::GetIO().DisplaySize;
    float        inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    const float camX = inv[ 12 ], camY = inv[ 13 ], camZ = inv[ 14 ];
    const float maxDist2 = entityTool.markerMaxDist * entityTool.markerMaxDist;

    const auto& state = entityTool.doc.state;
    auto        dist2 = [ & ]( const std::array< float, 3 >& p ) {
        const float dx = p[ 0 ] - camX, dy = p[ 1 ] - camY, dz = p[ 2 ] - camZ;
        return dx * dx + dy * dy + dz * dz;
    };

    // 1. Pickups (skip ones hidden inside corpses; the corpse marker displays them)
    if( entityTool.filterTab == 0 || entityTool.filterTab == 1 )
    {
        for( int i = 0; i < static_cast< int >( state.pickups.size() ); ++i )
        {
            const auto& p = state.pickups[ i ];
            if( FindOwnerCorpseIndex( state, i ) >= 0 )
            {
                continue;
            }
            const bool selected = ( entityTool.selKind == EntitySelectionKind::Pickup &&
                                    entityTool.selIndex == i );
            const float d2      = dist2( p.origin );
            if( !selected && d2 > maxDist2 )
            {
                continue;
            }
            ImVec2 pt;
            if( !Project( drawInfo.view,
                          drawInfo.fovYRadians,
                          size.x,
                          size.y,
                          { p.origin[ 0 ], p.origin[ 1 ], p.origin[ 2 ] + 8.0f },
                          pt ) )
            {
                continue;
            }
            const ImU32 col = ColorForPickup( p.classname );
            const float r   = selected ? 8.5f : 5.5f;
            drawList->AddCircleFilled( pt, r, col );
            drawList->AddCircle( pt, r + 1.5f, selected ? IM_COL32( 255, 255, 255, 255 ) : IM_COL32( 0, 0, 0, 180 ), 0, selected ? 2.5f : 1.2f );
            if( selected || d2 < 900.0f * 900.0f )
            {
                const auto label = ShortItemTag( p.classname );
                drawList->AddText( ImVec2( pt.x + r + 5.0f, pt.y - 7.0f ),
                                   selected ? IM_COL32( 255, 255, 255, 255 ) : col,
                                   label.c_str() );
            }
        }
    }

    // 2. Crates
    if( entityTool.filterTab == 0 || entityTool.filterTab == 2 )
    {
        for( int i = 0; i < static_cast< int >( state.crates.size() ); ++i )
        {
            const auto& c = state.crates[ i ];
            if( !c.fromBsp ) continue;
            if( !entityTool.showEmptyCrates && c.contents.empty() ) continue;
            const bool selected = ( entityTool.selKind == EntitySelectionKind::Crate &&
                                    entityTool.selIndex == i );
            const float d2      = dist2( c.center );
            if( !selected && d2 > maxDist2 ) continue;
            ImVec2 pt;
            if( !Project( drawInfo.view,
                          drawInfo.fovYRadians,
                          size.x,
                          size.y,
                          { c.center[ 0 ], c.center[ 1 ], c.center[ 2 ] },
                          pt ) )
            {
                continue;
            }
            const ImU32 col = c.contents.empty() ? IM_COL32( 165, 155, 125, 180 )
                                                 : IM_COL32( 255, 225, 95, 240 );
            const float r   = selected ? 8.0f : 5.5f;
            drawList->AddRectFilled( ImVec2( pt.x - r, pt.y - r ), ImVec2( pt.x + r, pt.y + r ), col );
            drawList->AddRect( ImVec2( pt.x - r - 1.5f, pt.y - r - 1.5f ),
                               ImVec2( pt.x + r + 1.5f, pt.y + r + 1.5f ),
                               selected ? IM_COL32( 255, 255, 255, 255 ) : IM_COL32( 0, 0, 0, 180 ),
                               0.0f,
                               0,
                               selected ? 2.5f : 1.2f );
            if( selected || ( !c.contents.empty() && d2 < 900.0f * 900.0f ) )
            {
                const std::string text = c.model + ": " + ShortItemTag( c.contents );
                drawList->AddText( ImVec2( pt.x + r + 5.0f, pt.y - 7.0f ),
                                   selected ? IM_COL32( 255, 255, 255, 255 ) : col,
                                   text.c_str() );
            }
        }
    }

    // 3. Corpses
    if( entityTool.filterTab == 0 || entityTool.filterTab == 3 )
    {
        for( int i = 0; i < static_cast< int >( state.corpses.size() ); ++i )
        {
            const auto& corpse = state.corpses[ i ];
            if( corpse.deleted ) continue;
            const bool selected = ( entityTool.selKind == EntitySelectionKind::Corpse &&
                                    entityTool.selIndex == i );
            const float d2      = dist2( corpse.origin );
            if( !selected && d2 > maxDist2 ) continue;
            ImVec2 pt;
            if( !Project( drawInfo.view,
                          drawInfo.fovYRadians,
                          size.x,
                          size.y,
                          { corpse.origin[ 0 ], corpse.origin[ 1 ], corpse.origin[ 2 ] + 12.0f },
                          pt ) )
            {
                continue;
            }
            const auto  loot = FindCorpseLootIndices( state, i );
            const ImU32 col  = loot.empty() ? IM_COL32( 195, 110, 195, 210 )
                                            : IM_COL32( 255, 105, 240, 245 );
            const float r    = selected ? 9.0f : 6.0f;
            const ImVec2 diamond[ 4 ] = {
                { pt.x, pt.y - r },
                { pt.x + r, pt.y },
                { pt.x, pt.y + r },
                { pt.x - r, pt.y },
            };
            drawList->AddConvexPolyFilled( diamond, 4, col );
            drawList->AddPolyline( diamond,
                                   4,
                                   selected ? IM_COL32( 255, 255, 255, 255 ) : IM_COL32( 0, 0, 0, 180 ),
                                   ImDrawFlags_Closed,
                                   selected ? 2.5f : 1.2f );
            if( selected || d2 < 900.0f * 900.0f )
            {
                std::string text = ShortItemTag( corpse.classname );
                if( !loot.empty() )
                {
                    text += " [";
                    for( size_t k = 0; k < loot.size(); ++k )
                    {
                        if( k > 0 ) text += ", ";
                        text += ShortItemTag( state.pickups[ loot[ k ] ].classname );
                    }
                    text += "]";
                }
                drawList->AddText( ImVec2( pt.x + r + 5.0f, pt.y - 7.0f ),
                                   selected ? IM_COL32( 255, 255, 255, 255 ) : col,
                                   text.c_str() );
            }
        }
    }
}

void RTGL1::LiveEditor::EntityClick( const RgDrawFrameInfo& drawInfo, Scene& scene, bool move )
{
    auto&        state       = entityTool.doc.state;
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    float        inv[ 16 ];
    Matrix::Inverse( inv, drawInfo.view );
    const auto ray = live_editor_logic::MakeCursorRay(
        inv, drawInfo.fovYRadians, displaySize.x, displaySize.y, mouseX, mouseY );
    const auto hit = RaycastStaticScene( scene, ray.origin, ray.direction, 20000.0f );

    // Right-click: move selected pickup or corpse to clicked surface
    if( move )
    {
        if( !hit.valid ) return;
        if( entityTool.selKind == EntitySelectionKind::Pickup &&
            entityTool.selIndex >= 0 &&
            entityTool.selIndex < static_cast< int >( state.pickups.size() ) )
        {
            auto before = state;
            state.pickups[ entityTool.selIndex ].origin = {
                hit.point.data[ 0 ], hit.point.data[ 1 ], hit.point.data[ 2 ] + 8.0f
            };
            CommitEntities( std::move( before ), "moved pickup" );
        }
        else if( entityTool.selKind == EntitySelectionKind::Corpse &&
                 entityTool.selIndex >= 0 &&
                 entityTool.selIndex < static_cast< int >( state.corpses.size() ) &&
                 !state.corpses[ entityTool.selIndex ].deleted )
        {
            auto before = state;
            MoveCorpseWithLoot(
                state,
                entityTool.selIndex,
                { hit.point.data[ 0 ], hit.point.data[ 1 ], hit.point.data[ 2 ] + 2.0f } );
            CommitEntities( std::move( before ), "moved corpse" );
        }
        return;
    }

    // Left-click: first check if clicking near any entity marker (within 18 px)
    EntitySelectionKind bestKind = EntitySelectionKind::None;
    int                 bestIdx  = -1;
    float               bestDist = 18.0f;

    auto testMarker = [ & ]( EntitySelectionKind kind, int idx, float x, float y, float z ) {
        ImVec2 pt;
        if( !Project( drawInfo.view, drawInfo.fovYRadians, displaySize.x, displaySize.y, { x, y, z }, pt ) )
        {
            return;
        }
        const float dx = pt.x - mouseX;
        const float dy = pt.y - mouseY;
        const float d  = std::sqrt( dx * dx + dy * dy );
        if( d < bestDist )
        {
            bestDist = d;
            bestKind = kind;
            bestIdx  = idx;
        }
    };

    if( entityTool.filterTab == 0 || entityTool.filterTab == 1 )
    {
        for( int i = 0; i < static_cast< int >( state.pickups.size() ); ++i )
        {
            if( FindOwnerCorpseIndex( state, i ) >= 0 ) continue;
            const auto& p = state.pickups[ i ];
            testMarker( EntitySelectionKind::Pickup, i, p.origin[ 0 ], p.origin[ 1 ], p.origin[ 2 ] + 8.0f );
        }
    }
    if( entityTool.filterTab == 0 || entityTool.filterTab == 2 )
    {
        for( int i = 0; i < static_cast< int >( state.crates.size() ); ++i )
        {
            const auto& c = state.crates[ i ];
            if( !c.fromBsp ) continue;
            if( !entityTool.showEmptyCrates && c.contents.empty() ) continue;
            testMarker( EntitySelectionKind::Crate, i, c.center[ 0 ], c.center[ 1 ], c.center[ 2 ] );
        }
    }
    if( entityTool.filterTab == 0 || entityTool.filterTab == 3 )
    {
        for( int i = 0; i < static_cast< int >( state.corpses.size() ); ++i )
        {
            const auto& corpse = state.corpses[ i ];
            if( corpse.deleted ) continue;
            testMarker( EntitySelectionKind::Corpse, i, corpse.origin[ 0 ], corpse.origin[ 1 ], corpse.origin[ 2 ] + 12.0f );
        }
    }

    if( bestKind != EntitySelectionKind::None )
    {
        entityTool.selKind  = bestKind;
        entityTool.selIndex = bestIdx;
        return;
    }

    // If Place mode is enabled, place new pickup or corpse at clicked surface
    if( entityTool.placeMode && hit.valid )
    {
        const float camYaw = std::atan2( -inv[ 9 ], -inv[ 8 ] ) * ( 180.0f / 3.14159265358979323846f );
        auto        before = state;
        if( !entityTool.placeCorpse )
        {
            PickupEntry p;
            p.skill     = kSkillOptions[ entityTool.placeSkill ];
            p.classname = GetPickupCatalog()[ entityTool.placePickupCatalog ].classname;
            p.origin    = { hit.point.data[ 0 ], hit.point.data[ 1 ], hit.point.data[ 2 ] + 8.0f };
            p.yaw       = camYaw;
            state.pickups.push_back( std::move( p ) );
            entityTool.selKind  = EntitySelectionKind::Pickup;
            entityTool.selIndex = static_cast< int >( state.pickups.size() ) - 1;
            CommitEntities( std::move( before ), "placed pickup" );
        }
        else
        {
            CorpseEntry c;
            c.isBsp      = false;
            c.classname  = GetCorpseCatalog()[ entityTool.placeCorpseCatalog ].classname;
            c.origin     = { hit.point.data[ 0 ], hit.point.data[ 1 ], hit.point.data[ 2 ] + 2.0f };
            c.origOrigin = c.origin;
            c.yaw        = camYaw;
            c.origYaw    = camYaw;
            state.corpses.push_back( std::move( c ) );
            entityTool.selKind  = EntitySelectionKind::Corpse;
            entityTool.selIndex = static_cast< int >( state.corpses.size() ) - 1;
            CommitEntities( std::move( before ), "placed corpse" );
        }
    }
}
