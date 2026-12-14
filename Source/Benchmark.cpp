// Copyright (c) 2026 They Hunger Redux contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "Benchmark.h"

#include "PhysicalDevice.h"
#include "Utils.h"

#include "Stb/stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace
{
constexpr uint32_t QueryIndex( uint32_t frameIndex, uint32_t mark )
{
    return frameIndex * RTGL1::Benchmark::MARK_COUNT + mark;
}

// B10G11R11_UFLOAT: R in bits 0..10, G in 11..21, B in 22..31.
// 11-bit / 10-bit unsigned floats: 5-bit exponent, 6/5-bit mantissa.
float DecodeUFloat( uint32_t bits, uint32_t mantissaBits )
{
    const uint32_t mantissa = bits & ( ( 1u << mantissaBits ) - 1 );
    const uint32_t exponent = bits >> mantissaBits;

    if( exponent == 0 )
    {
        return std::ldexp( float( mantissa ), -14 - int( mantissaBits ) );
    }
    if( exponent == 31 )
    {
        return mantissa ? 0.0f : 65504.0f;
    }
    return std::ldexp( 1.0f + float( mantissa ) / float( 1u << mantissaBits ), int( exponent ) - 15 );
}

uint8_t LinearToSrgb8( float c )
{
    c = std::clamp( c, 0.0f, 1.0f );
    float s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow( c, 1.0f / 2.4f ) - 0.055f;
    return uint8_t( std::clamp( s * 255.0f + 0.5f, 0.0f, 255.0f ) );
}

float Percentile( std::vector< float > v, float p )
{
    if( v.empty() )
    {
        return 0;
    }
    std::sort( v.begin(), v.end() );
    size_t i = size_t( std::clamp( p, 0.0f, 1.0f ) * float( v.size() - 1 ) + 0.5f );
    return v[ std::min( i, v.size() - 1 ) ];
}
}

RTGL1::Benchmark::Benchmark( VkDevice _device, std::shared_ptr< PhysicalDevice > _physDevice )
    : device( _device ), physDevice( std::move( _physDevice ) )
{
    VkPhysicalDeviceProperties props = {};
    vkGetPhysicalDeviceProperties( physDevice->Get(), &props );

    timestampPeriodNs   = props.limits.timestampPeriod;
    timestampsSupported = props.limits.timestampComputeAndGraphics && timestampPeriodNs > 0;

    if( timestampsSupported )
    {
        VkQueryPoolCreateInfo info = {
            .sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .queryType  = VK_QUERY_TYPE_TIMESTAMP,
            .queryCount = MARK_COUNT * MAX_FRAMES_IN_FLIGHT,
        };
        VkResult r = vkCreateQueryPool( device, &info, nullptr, &queryPool );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, queryPool, VK_OBJECT_TYPE_QUERY_POOL, "Benchmark timestamps" );
    }
}

RTGL1::Benchmark::~Benchmark()
{
    for( auto& rb : readbacks )
    {
        DestroyReadback( rb );
    }
    if( queryPool != VK_NULL_HANDLE )
    {
        vkDestroyQueryPool( device, queryPool, nullptr );
    }
}

void RTGL1::Benchmark::OnFrameFenceWaited( uint32_t frameIndex, double cpuFrameDeltaMs )
{
    if( readbacks[ frameIndex ].pending )
    {
        WritePng( readbacks[ frameIndex ] );
    }

    if( !timestampsSupported || !slotWritten[ frameIndex ] )
    {
        return;
    }
    slotWritten[ frameIndex ] = false;

    uint64_t ticks[ MARK_COUNT ] = {};
    VkResult r                   = vkGetQueryPoolResults( device,
                                        queryPool,
                                        QueryIndex( frameIndex, 0 ),
                                        MARK_COUNT,
                                        sizeof( ticks ),
                                        ticks,
                                        sizeof( uint64_t ),
                                        VK_QUERY_RESULT_64_BIT );
    if( r != VK_SUCCESS )
    {
        return;
    }

    auto ms = [ & ]( Mark from, Mark to ) {
        return ticks[ to ] >= ticks[ from ]
                   ? float( double( ticks[ to ] - ticks[ from ] ) * timestampPeriodNs * 1e-6 )
                   : 0.0f;
    };

    Sample s = {
        .gpuTotal = ms( MARK_FRAME_BEGIN, MARK_POST_END ),
        .lighting = ms( MARK_FRAME_BEGIN, MARK_LIGHTING_END ),
        .upscale  = ms( MARK_LIGHTING_END, MARK_UPSCALE_END ),
        .post     = ms( MARK_UPSCALE_END, MARK_POST_END ),
        .cpuDelta = float( cpuFrameDeltaMs ),
        .scene     = ms( MARK_FRAME_BEGIN, MARK_SCENE_END ),
        .primary   = ms( MARK_SCENE_END, MARK_PRIMARY_END ),
        .refl      = ms( MARK_PRIMARY_END, MARK_REFL_END ),
        .direct    = ms( MARK_REFL_END, MARK_DIRECT_END ),
        .volume    = ms( MARK_DIRECT_END, MARK_VOLUME_END ),
        .composite = ms( MARK_VOLUME_END, MARK_COMPOSITE_END ),
        .scenePre  = ms( MARK_FRAME_BEGIN, MARK_SCENE_PRE ),
        .sceneAs   = ms( MARK_SCENE_WIND, MARK_SCENE_AS ),
        .sceneRest = ms( MARK_SCENE_AS, MARK_SCENE_END ),
        .sceneDyn  = ms( MARK_SCENE_PRE, MARK_SCENE_DYN ),
        .sceneWind = ms( MARK_SCENE_DYN, MARK_SCENE_WIND ),
        .lights    = float( lightCount ),
    };
    lastGpuMs = s.gpuTotal;

    if( recording )
    {
        samples.push_back( s );
    }
}

void RTGL1::Benchmark::BeginCmd( VkCommandBuffer cmd, uint32_t frameIndex )
{
    if( !timestampsSupported )
    {
        return;
    }
    vkCmdResetQueryPool( cmd, queryPool, QueryIndex( frameIndex, 0 ), MARK_COUNT );
    WriteMark( cmd, frameIndex, MARK_FRAME_BEGIN );
}

void RTGL1::Benchmark::WriteMark( VkCommandBuffer cmd, uint32_t frameIndex, Mark mark )
{
    if( !timestampsSupported )
    {
        return;
    }
    vkCmdWriteTimestamp( cmd,
                         mark == MARK_FRAME_BEGIN ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                                                  : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                         queryPool,
                         QueryIndex( frameIndex, mark ) );
    if( mark == MARK_POST_END )
    {
        slotWritten[ frameIndex ] = true;
    }
}

void RTGL1::Benchmark::TryCapture( VkCommandBuffer cmd,
                                   uint32_t        frameIndex,
                                   VkImage         image,
                                   VkFormat        format,
                                   uint32_t        width,
                                   uint32_t        height )
{
    if( capturePath.empty() )
    {
        return;
    }
    if( format != VK_FORMAT_B10G11R11_UFLOAT_PACK32 )
    {
        debug::Warning( "Benchmark: capture of format {} is not supported", int( format ) );
        capturePath.clear();
        return;
    }

    Readback& rb = readbacks[ frameIndex ];
    EnsureReadback( rb, VkDeviceSize( width ) * height * sizeof( uint32_t ) );

    Utils::BarrierImage( cmd,
                         image,
                         VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                         VK_ACCESS_TRANSFER_READ_BIT,
                         VK_IMAGE_LAYOUT_GENERAL,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT );

    VkBufferImageCopy region = {
        .bufferOffset      = 0,
        .bufferRowLength   = 0,
        .bufferImageHeight = 0,
        .imageSubresource  = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageOffset       = { 0, 0, 0 },
        .imageExtent       = { width, height, 1 },
    };
    vkCmdCopyImageToBuffer(
        cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.buffer, 1, &region );

    Utils::BarrierImage( cmd,
                         image,
                         VK_ACCESS_TRANSFER_READ_BIT,
                         VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                             VK_ACCESS_TRANSFER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         VK_IMAGE_LAYOUT_GENERAL,
                         VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT );

    rb.width   = width;
    rb.height  = height;
    rb.path    = capturePath;
    rb.pending = true;
    capturePath.clear();
}

void RTGL1::Benchmark::Begin( std::string_view _label )
{
    label     = _label;
    recording = true;
    samples.clear();
}

bool RTGL1::Benchmark::End( std::string_view csvPath,
                            std::string_view mapName,
                            std::string_view config )
{
    recording = false;
    if( samples.empty() )
    {
        debug::Warning( "Benchmark '{}': no samples recorded", label );
        return false;
    }

    auto collect = [ & ]( float Sample::*field ) {
        std::vector< float > v;
        v.reserve( samples.size() );
        for( const auto& s : samples )
        {
            v.push_back( s.*field );
        }
        return v;
    };
    auto avg = []( const std::vector< float >& v ) {
        double sum = 0;
        for( float f : v )
        {
            sum += f;
        }
        return v.empty() ? 0.0f : float( sum / double( v.size() ) );
    };

    const auto gpu      = collect( &Sample::gpuTotal );
    const auto lighting = collect( &Sample::lighting );
    const auto upscale  = collect( &Sample::upscale );
    const auto post     = collect( &Sample::post );
    const auto cpu      = collect( &Sample::cpuDelta );

    const std::filesystem::path path( csvPath );
    const bool writeHeader = !std::filesystem::exists( path );
    if( path.has_parent_path() )
    {
        std::error_code ec;
        std::filesystem::create_directories( path.parent_path(), ec );
    }

    std::ofstream f( path, std::ios::app );
    if( !f )
    {
        debug::Warning( "Benchmark: can't open {}", path.string() );
        return false;
    }
    if( writeHeader )
    {
        f << "label,map,config,frames,gpu_avg_ms,gpu_p50_ms,gpu_p95_ms,gpu_p99_ms,"
             "lighting_avg_ms,upscale_avg_ms,post_avg_ms,cpu_frame_avg_ms,cpu_frame_p99_ms,"
             "scene_ms,primary_ms,refl_ms,direct_ms,volume_ms,composite_ms,scene_pre_ms,scene_tlas_ms,scene_rest_ms,scene_dyn_ms,scene_wind_ms,lights\n";
    }
    f << label << ',' << mapName << ',' << config << ',' << samples.size() << ',' << avg( gpu )
      << ',' << Percentile( gpu, 0.5f ) << ',' << Percentile( gpu, 0.95f ) << ','
      << Percentile( gpu, 0.99f ) << ',' << avg( lighting ) << ',' << avg( upscale ) << ','
      << avg( post ) << ',' << avg( cpu ) << ',' << Percentile( cpu, 0.99f ) << ','
      << avg( collect( &Sample::scene ) ) << ',' << avg( collect( &Sample::primary ) ) << ','
      << avg( collect( &Sample::refl ) ) << ',' << avg( collect( &Sample::direct ) ) << ','
      << avg( collect( &Sample::volume ) ) << ',' << avg( collect( &Sample::composite ) ) << ','
      << avg( collect( &Sample::scenePre ) ) << ',' << avg( collect( &Sample::sceneAs ) ) << ','
      << avg( collect( &Sample::sceneRest ) ) << ',' << avg( collect( &Sample::sceneDyn ) ) << ','
      << avg( collect( &Sample::sceneWind ) ) << ',' << avg( collect( &Sample::lights ) ) << '\n';

    // per frame, to find hitches: <csv>.<label>.frames.csv
    {
        std::ofstream ff( path.parent_path() / ( std::string( label ) + ".frames.csv" ) );
        ff << "frame,cpu_ms,gpu_ms,scene_ms,primary_ms,direct_ms\n";
        for( size_t i = 0; i < samples.size(); i++ )
        {
            const Sample& x = samples[ i ];
            ff << i << ',' << x.cpuDelta << ',' << x.gpuTotal << ',' << x.scene << ',' << x.primary << ','
               << x.direct << '\n';
        }
    }

    debug::Info( "Benchmark '{}': {} frames, GPU avg {:.2f} ms (lighting {:.2f}, upscale {:.2f}, post {:.2f})",
                 label,
                 samples.size(),
                 avg( gpu ),
                 avg( lighting ),
                 avg( upscale ),
                 avg( post ) );
    samples.clear();
    return true;
}

void RTGL1::Benchmark::RequestCapture( std::string_view pngPath )
{
    capturePath = pngPath;
}

void RTGL1::Benchmark::EnsureReadback( Readback& rb, VkDeviceSize size )
{
    if( rb.buffer != VK_NULL_HANDLE && rb.size >= size )
    {
        return;
    }
    DestroyReadback( rb );

    VkBufferCreateInfo bufferInfo = {
        .sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size        = size,
        .usage       = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkResult r = vkCreateBuffer( device, &bufferInfo, nullptr, &rb.buffer );
    VK_CHECKERROR( r );

    VkMemoryRequirements reqs = {};
    vkGetBufferMemoryRequirements( device, rb.buffer, &reqs );

    VkMemoryAllocateInfo allocInfo = {
        .sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize  = reqs.size,
        .memoryTypeIndex = physDevice->GetMemoryTypeIndex(
            reqs.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ),
    };
    r = vkAllocateMemory( device, &allocInfo, nullptr, &rb.memory );
    VK_CHECKERROR( r );
    r = vkBindBufferMemory( device, rb.buffer, rb.memory, 0 );
    VK_CHECKERROR( r );

    rb.size = size;
}

void RTGL1::Benchmark::DestroyReadback( Readback& rb )
{
    if( rb.buffer != VK_NULL_HANDLE )
    {
        vkDestroyBuffer( device, rb.buffer, nullptr );
    }
    if( rb.memory != VK_NULL_HANDLE )
    {
        vkFreeMemory( device, rb.memory, nullptr );
    }
    rb = {};
}

void RTGL1::Benchmark::WritePng( Readback& rb )
{
    rb.pending = false;

    void*    mapped = nullptr;
    VkResult r      = vkMapMemory( device, rb.memory, 0, VK_WHOLE_SIZE, 0, &mapped );
    if( r != VK_SUCCESS || !mapped )
    {
        debug::Warning( "Benchmark: can't map capture buffer" );
        return;
    }

    const auto*            src = static_cast< const uint32_t* >( mapped );
    std::vector< uint8_t > rgb( size_t( rb.width ) * rb.height * 3 );

    for( size_t i = 0; i < size_t( rb.width ) * rb.height; i++ )
    {
        const uint32_t p = src[ i ];
        rgb[ i * 3 + 0 ] = LinearToSrgb8( DecodeUFloat( p & 0x7FF, 6 ) );
        rgb[ i * 3 + 1 ] = LinearToSrgb8( DecodeUFloat( ( p >> 11 ) & 0x7FF, 6 ) );
        rgb[ i * 3 + 2 ] = LinearToSrgb8( DecodeUFloat( ( p >> 22 ) & 0x3FF, 5 ) );
    }
    vkUnmapMemory( device, rb.memory );

    const std::filesystem::path path( rb.path );
    if( path.has_parent_path() )
    {
        std::error_code ec;
        std::filesystem::create_directories( path.parent_path(), ec );
    }

    if( !stbi_write_png( path.string().c_str(),
                         int( rb.width ),
                         int( rb.height ),
                         3,
                         rgb.data(),
                         int( rb.width * 3 ) ) )
    {
        debug::Warning( "Benchmark: failed to write {}", path.string() );
        return;
    }
    debug::Info( "Benchmark: captured {}", path.string() );
}
