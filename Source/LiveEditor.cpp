// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "LiveEditor.h"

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
    // This context has no ImGui platform/renderer backend to build the atlas
    // during its NewFrame call. Build it eagerly; EnsureFontTexture uploads the
    // resulting pixels through RTGL on the first rendered editor frame.
    unsigned char* fontPixels{};
    int fontWidth{}, fontHeight{};
    io.Fonts->GetTexDataAsRGBA32( &fontPixels, &fontWidth, &fontHeight );
    ImGui::StyleColorsDark();
    {
        ImGuiStyle& style                     = ImGui::GetStyle();
        style.Colors[ ImGuiCol_WindowBg ].w   = 1.0f;
        style.Colors[ ImGuiCol_ChildBg ].w    = 1.0f;
        style.Colors[ ImGuiCol_PopupBg ].w    = 1.0f;
        style.Colors[ ImGuiCol_MenuBarBg ].w  = 1.0f;
        style.WindowRounding                  = 2.0f;
        style.FrameRounding                   = 2.0f;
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
            activeTab = WorkspaceTab::Lights;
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
        sceneImportExport.MakeGltfPath( currentMap ), backupFolder );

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
        if( lightDataNeedsRepair )
        {
            statusMessage = "Ignored an extra Sun in the saved map lights; open the editor to repair the glTF";
        }
        return true;
    }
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
    lightsSeeded = false;
    normalizeVolumetricOnNextFrame = true;
    ReadGltfLayout();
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
    for( const GenericLight& value : scene.GetStaticLights() )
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
    lightsSeeded = true;
    normalizeVolumetricOnNextFrame = true;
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
    if( editorMode == RG_EDITOR_MODE_MAP && requestPick )
    {
        if( !io.WantCaptureMouse && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing() )
        {
            PickAtCursor( drawInfo, scene );
        }
        else
        {
            requestPick = false;
        }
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
        DrawReticleAndGlyphs( drawInfo );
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
        else if( key == "atmosphere" ) windows.atmosphere = v;
        else if( key == "look" ) windows.look = v;
        else if( key == "rendering" ) windows.rendering = v;
        else if( key == "materials" ) windows.materials = v;
        else if( key == "surface" ) windows.surface = v;
        else if( key == "tuning" ) windows.tuning = v;
        else if( key == "debug" ) windows.debug = v;
        else if( key == "internals" ) windows.internals = v;
        else if( key == "help" ) windows.help = v;
    }
}

void RTGL1::LiveEditor::SaveWindowState() const
{
    std::ofstream file( overrideFolder / DEVMODE_WINDOWS_FILE, std::ios::trunc );
    file << "lights " << windows.lights << "\n"
         << "atmosphere " << windows.atmosphere << "\n"
         << "look " << windows.look << "\n"
         << "rendering " << windows.rendering << "\n"
         << "materials " << windows.materials << "\n"
         << "surface " << windows.surface << "\n"
         << "tuning " << windows.tuning << "\n"
         << "debug " << windows.debug << "\n"
         << "internals " << windows.internals << "\n"
         << "help " << windows.help << "\n";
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
        changed |= ImGui::MenuItem( "Atmosphere and fog", "2", &windows.atmosphere );
        changed |= ImGui::MenuItem( "Look and post", "3", &windows.look );
        changed |= ImGui::MenuItem( "Rendering", "4", &windows.rendering );
        changed |= ImGui::MenuItem( "Materials", "5", &windows.materials );
        changed |= ImGui::MenuItem( "Selected surface", "6", &windows.surface );
        changed |= ImGui::MenuItem( "Game tuning", "7", &windows.tuning );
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
    ImGui::BulletText( "Windows menu or keys 1-9 open and close windows; layout is remembered." );
    ImGui::Separator();
    ImGui::TextUnformatted( "Where edits are saved" );
    ImGui::BulletText( "Lights: the map's glTF scene." );
    ImGui::BulletText( "Atmosphere / per-map look: rt/data/scenes.json (this map or defaults)." );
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
        for( const char* name : { "Lights", "Atmosphere and fog", "Materials", "Selected surface" } )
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

    // number keys toggle windows when no text field has focus
    if( !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() )
    {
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
        if( ImGui::IsKeyPressed( ImGuiKey_F1, false ) )
        {
            windows.help = !windows.help;
            SaveWindowState();
        }
    }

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
    window( "Atmosphere and fog",
            windows.atmosphere,
            WorkspaceTab::Atmosphere,
            { 510, top },
            { 480, 680 },
            [ & ] {
                if( ImGui::CollapsingHeader( "This map (scenes.json)",
                                             ImGuiTreeNodeFlags_DefaultOpen ) )
                {
                    DrawAtmospherePanel( sceneMeta );
                }
                if( ImGui::CollapsingHeader( "Global fog settings (cvars)",
                                             ImGuiTreeNodeFlags_DefaultOpen ) )
                {
                    ImGui::TextDisabled( "Per-map values above override density, ambient,\n"
                                         "light intensity, asymmetry and distance." );
                    DrawCvarGroup( "Volumetrics", renderSearch, std::size( renderSearch ) );
                }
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
    if( !control && ImGui::IsKeyPressed( ImGuiKey_R, false ) && selectedLight >= 0 )
    {
        rotateGizmo = !rotateGizmo;
        statusMessage = rotateGizmo ? "Rotate gizmo" : "Move gizmo";
    }
    if( !control && ImGui::IsKeyPressed( ImGuiKey_Delete, false ) )
    {
        DeleteSelectedLight( scene );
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
        DuplicateSelectedLight( scene );
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_Z, false ) )
    {
        if( activeTab == WorkspaceTab::Lights ) UndoLights( scene );
        if( activeTab == WorkspaceTab::Atmosphere ||
            activeTab == WorkspaceTab::Tonemapping )
            UndoSceneSettings( sceneMeta, false );
        if( activeTab == WorkspaceTab::Textures )
            UndoTexture( textureMeta, sceneImportExport, false );
    }
    if( control && ImGui::IsKeyPressed( ImGuiKey_Y, false ) )
    {
        if( activeTab == WorkspaceTab::Lights ) RedoLights( scene );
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

    if( selectedLight < 0 || selectedLight >= static_cast< int >( lights.size() ) )
    {
        ImGui::TextDisabled( "Select a light or click a light glyph in flight mode." );
        return;
    }
    EditableLight& editable = lights[ selectedLight ];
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
    const bool lightstyleChanged = ImGui::SliderInt( "Lightstyle", &extra.lightstyle, 0, 63 );
    if( ImGui::IsItemActivated() ) BeginLightAction();
    if( lightstyleChanged )
    {
        ApplyLights( scene );
    }
    if( ImGui::IsItemDeactivated() )
        EndLightAction( ImGui::IsItemDeactivatedAfterEdit(), scene );
    bool volumetric = extra.isVolumetric != 0;
    if( ImGui::Checkbox( "Volumetric source", &volumetric ) )
    {
        const std::string previousVolumetric = DescribeVolumetricSource();
        BeginLightAction();
        extra.isVolumetric = volumetric;
        NormalizeVolumetric( volumetric
                                 ? std::optional< size_t >( static_cast< size_t >( selectedLight ) )
                                 : std::nullopt );
        EndLightAction( true, scene );
        ShowVolumetricChange( previousVolumetric );
        if( previousVolumetric == DescribeVolumetricSource() && !volumetric )
            statusMessage = "A volumetric source is required while lights exist";
    }

    if( ImGui::Button( "Duplicate" ) )
    {
        DuplicateSelectedLight( scene );
        return;
    }
    ImGui::SameLine();
    if( ImGui::Button( "Delete" ) )
    {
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
        .lightstyle = std::clamp( extra.lightstyle, 0, 63 ),
        .isVolumetric = extra.isVolumetric != 0,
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
                                      .isVolumetric = source.isVolumetric } );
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
        json += "            \"lightstyle\": " + std::to_string( std::clamp( extra.lightstyle, 0, 63 ) ) + ",\n";
        json += std::string( "            \"isVolumetric\": " ) + ( extra.isVolumetric ? "true" : "false" ) + "\n";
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
                std::to_string( std::clamp( extra.lightstyle, 0, 63 ) ) + ",\n";
        json += std::string( "                \"isVolumetric\": " ) +
                ( extra.isVolumetric ? "true" : "false" ) + "\n";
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
    if( !gltfDocument->SetRootObjectField( "extras", "rt_suppress_original_lights", "true", error ) ||
        !gltfDocument->SetRootObjectField( "extras", "rt_editor_lights", serialized, error ) )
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
