#include "FirePass.h"

#include "CmdLabel.h"
#include "Generated/ShaderCommonC.h"
#include "Utils.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
// in sync with Shaders/Fire.h
constexpr uint32_t FIRE_MAX_CELLS    = 512;
constexpr uint32_t FIRE_MAX_CLUSTERS = 16;
constexpr uint32_t FIRE_BRICK_XY     = 48;
constexpr uint32_t FIRE_BRICK_Z      = 64;
constexpr uint32_t FIRE_BINS         = 8;
constexpr uint32_t FIRE_MAX_INDICES  = 16384;
constexpr uint32_t FIRE_NOISE_SIZE   = 64;
constexpr uint32_t FIRE_FLAG_HAZE    = 1;

constexpr VkExtent3D FIELD_SIZE = { FIRE_BRICK_XY * 4, FIRE_BRICK_XY * 4, FIRE_BRICK_Z };
constexpr VkExtent3D NOISE_SIZE = { FIRE_NOISE_SIZE, FIRE_NOISE_SIZE, FIRE_NOISE_SIZE };

// more than this wide, and flames next to each other get a box of their own
constexpr float MAX_BOX = 420.0f;
constexpr float SMOKE_TOP = 3.2f; // heights of the flame

struct GpuCell
{
    float posRadius[ 4 ];
    float shape[ 4 ];
    float lean[ 4 ];
    float clearance[ 8 ];
};
struct GpuCluster
{
    float boxMin[ 4 ];
    float boxMax[ 4 ];
    float brick[ 4 ];
};
struct GpuFrame
{
    int32_t    counts[ 4 ];
    float      params[ 4 ];
    float      wind[ 4 ];
    float      hot[ 4 ];
    float      mid[ 4 ];
    float      cool[ 4 ];
    float      smoke[ 4 ];
    GpuCluster clusters[ FIRE_MAX_CLUSTERS ];
    uint32_t   bins[ FIRE_MAX_CLUSTERS * FIRE_BINS * FIRE_BINS ];
    GpuCell    cells[ FIRE_MAX_CELLS ];
    uint32_t   indices[ FIRE_MAX_INDICES ];
};
static_assert( sizeof( GpuCell ) == 80 && sizeof( GpuCluster ) == 48 );
static_assert( offsetof( GpuFrame, clusters ) == 7 * 16 );
static_assert( offsetof( GpuFrame, cells ) % 16 == 0 );

struct Push
{
    int32_t v[ 5 ];
};

struct Box
{
    float lo[ 3 ], hi[ 3 ];
};

// everything a cell can reach: flame, swaying, smoke
Box BoxOf( const RgFireCell& c, bool smoke )
{
    const float top  = c.height * ( smoke ? SMOKE_TOP * 1.1f : 1.55f );
    const float side = std::max( c.radius * ( smoke ? 2.6f : 2.1f ), c.radius * 1.5f + c.height * 0.2f );
    Box         b    = {};
    for( int k = 0; k < 2; k++ )
    {
        const float lean = c.lean.data[ k ] * ( smoke ? 2.0f : 1.2f );
        b.lo[ k ]        = c.position.data[ k ] - side + std::min( lean, 0.0f );
        b.hi[ k ]        = c.position.data[ k ] + side + std::max( lean, 0.0f );
    }
    b.lo[ 2 ] = c.position.data[ 2 ] - c.radius * 0.4f;
    b.hi[ 2 ] = c.position.data[ 2 ] + std::min( top, c.ceiling + 2.0f );
    return b;
}

void ComputeBarrier( VkCommandBuffer cmd )
{
    VkMemoryBarrier2 b = {
        .sType         = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask  = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
        .dstStageMask  = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
    };
    VkDependencyInfoKHR info = {
        .sType              = VK_STRUCTURE_TYPE_DEPENDENCY_INFO_KHR,
        .memoryBarrierCount = 1,
        .pMemoryBarriers    = &b,
    };
    RTGL1::svkCmdPipelineBarrier2KHR( cmd, &info );
}
}

RTGL1::FirePass::FirePass( VkDevice                            _device,
                           CommandBufferManager&               cmdManager,
                           std::shared_ptr< MemoryAllocator >& _allocator,
                           std::shared_ptr< Framebuffers >     _framebuffers,
                           const ShaderManager&                shaderManager,
                           const GlobalUniform&                uniform,
                           const Tonemapping&                  tonemapping )
    : device( _device ), allocator( _allocator ), framebuffers( std::move( _framebuffers ) )
{
    buffer = std::make_unique< AutoBuffer >( allocator );
    buffer->Create( sizeof( GpuFrame ), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, "Fire buffer" );

    {
        VkCommandBuffer cmd = cmdManager.StartGraphicsCmd();
        field = CreateVolume( cmd, VK_FORMAT_R16G16B16A16_SFLOAT, FIELD_SIZE, "Fire field" );
        noise = CreateVolume( cmd, VK_FORMAT_R8G8B8A8_UNORM, NOISE_SIZE, "Fire noise" );
        cmdManager.Submit( cmd );
        cmdManager.WaitGraphicsIdle();
    }
    CreateDescriptors();

    VkDescriptorSetLayout setLayouts[] = {
        framebuffers->GetDescSetLayout(),
        uniform.GetDescSetLayout(),
        tonemapping.GetDescSetLayout(),
        descLayout,
    };
    VkPushConstantRange push = {
        .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        .offset     = 0,
        .size       = sizeof( Push ),
    };
    VkPipelineLayoutCreateInfo layoutInfo = {
        .sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount         = uint32_t( std::size( setLayouts ) ),
        .pSetLayouts            = setLayouts,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges    = &push,
    };
    VkResult r = vkCreatePipelineLayout( device, &layoutInfo, nullptr, &pipelineLayout );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, pipelineLayout, VK_OBJECT_TYPE_PIPELINE_LAYOUT, "Fire pipeline layout" );

    CreatePipelines( &shaderManager );
}

RTGL1::FirePass::~FirePass()
{
    DestroyPipelines();
    vkDestroyPipelineLayout( device, pipelineLayout, nullptr );
    vkDestroyDescriptorPool( device, descPool, nullptr );
    vkDestroyDescriptorSetLayout( device, descLayout, nullptr );
    vkDestroySampler( device, clampSampler, nullptr );
    vkDestroySampler( device, wrapSampler, nullptr );
    for( Volume* v : { &field, &noise } )
    {
        vkDestroyImageView( device, v->view, nullptr );
        vkDestroyImage( device, v->image, nullptr );
        MemoryAllocator::FreeDedicated( device, v->memory );
    }
}

RTGL1::FirePass::Volume RTGL1::FirePass::CreateVolume( VkCommandBuffer cmd,
                                                       VkFormat        format,
                                                       VkExtent3D      size,
                                                       const char*     name )
{
    Volume            v;
    VkImageCreateInfo info = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_3D,
        .format        = format,
        .extent        = size,
        .mipLevels     = 1,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkResult r = vkCreateImage( device, &info, nullptr, &v.image );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, v.image, VK_OBJECT_TYPE_IMAGE, name );

    VkMemoryRequirements reqs;
    vkGetImageMemoryRequirements( device, v.image, &reqs );
    v.memory = allocator->AllocDedicated(
        reqs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, MemoryAllocator::AllocType::DEFAULT, name );
    r = vkBindImageMemory( device, v.image, v.memory, 0 );
    VK_CHECKERROR( r );

    VkImageViewCreateInfo viewInfo = {
        .sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image            = v.image,
        .viewType         = VK_IMAGE_VIEW_TYPE_3D,
        .format           = format,
        .subresourceRange = { .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
                              .baseMipLevel   = 0,
                              .levelCount     = 1,
                              .baseArrayLayer = 0,
                              .layerCount     = 1 },
    };
    r = vkCreateImageView( device, &viewInfo, nullptr, &v.view );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, v.view, VK_OBJECT_TYPE_IMAGE_VIEW, name );

    Utils::BarrierImage(
        cmd, v.image, 0, VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL );
    return v;
}

void RTGL1::FirePass::CreateDescriptors()
{
    VkResult r;
    for( VkSampler* s : { &clampSampler, &wrapSampler } )
    {
        const VkSamplerAddressMode mode = s == &clampSampler ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                                                             : VK_SAMPLER_ADDRESS_MODE_REPEAT;
        VkSamplerCreateInfo        info = {
                   .sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                   .magFilter    = VK_FILTER_LINEAR,
                   .minFilter    = VK_FILTER_LINEAR,
                   .mipmapMode   = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                   .addressModeU = mode,
                   .addressModeV = mode,
                   .addressModeW = mode,
                   .maxLod       = VK_LOD_CLAMP_NONE,
        };
        r = vkCreateSampler( device, &info, nullptr, s );
        VK_CHECKERROR( r );
    }

    const VkDescriptorType types[] = {
        VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
        VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
        VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
    };
    VkDescriptorSetLayoutBinding bindings[ std::size( types ) ] = {};
    VkDescriptorPoolSize         poolSizes[ std::size( types ) ] = {};
    for( uint32_t i = 0; i < std::size( types ); i++ )
    {
        bindings[ i ]  = { .binding         = i,
                           .descriptorType  = types[ i ],
                           .descriptorCount = 1,
                           .stageFlags      = VK_SHADER_STAGE_COMPUTE_BIT };
        poolSizes[ i ] = { .type = types[ i ], .descriptorCount = 1 };
    }
    VkDescriptorSetLayoutCreateInfo layoutInfo = {
        .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = uint32_t( std::size( bindings ) ),
        .pBindings    = bindings,
    };
    r = vkCreateDescriptorSetLayout( device, &layoutInfo, nullptr, &descLayout );
    VK_CHECKERROR( r );
    VkDescriptorPoolCreateInfo poolInfo = {
        .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets       = 1,
        .poolSizeCount = uint32_t( std::size( poolSizes ) ),
        .pPoolSizes    = poolSizes,
    };
    r = vkCreateDescriptorPool( device, &poolInfo, nullptr, &descPool );
    VK_CHECKERROR( r );
    VkDescriptorSetAllocateInfo allocInfo = {
        .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool     = descPool,
        .descriptorSetCount = 1,
        .pSetLayouts        = &descLayout,
    };
    r = vkAllocateDescriptorSets( device, &allocInfo, &descSet );
    VK_CHECKERROR( r );
    SET_DEBUG_NAME( device, descSet, VK_OBJECT_TYPE_DESCRIPTOR_SET, "Fire Desc set" );

    VkDescriptorBufferInfo bufferInfo = { .buffer = buffer->GetDeviceLocal(), .offset = 0, .range = VK_WHOLE_SIZE };
    VkDescriptorImageInfo  images[]   = {
        {},
        { VK_NULL_HANDLE, field.view, VK_IMAGE_LAYOUT_GENERAL },
        { clampSampler, field.view, VK_IMAGE_LAYOUT_GENERAL },
        { VK_NULL_HANDLE, noise.view, VK_IMAGE_LAYOUT_GENERAL },
        { wrapSampler, noise.view, VK_IMAGE_LAYOUT_GENERAL },
    };
    VkWriteDescriptorSet writes[ std::size( types ) ] = {};
    for( uint32_t i = 0; i < std::size( types ); i++ )
    {
        writes[ i ] = { .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                        .dstSet          = descSet,
                        .dstBinding      = i,
                        .descriptorCount = 1,
                        .descriptorType  = types[ i ],
                        .pImageInfo      = i ? &images[ i ] : nullptr,
                        .pBufferInfo     = i ? nullptr : &bufferInfo };
    }
    vkUpdateDescriptorSets( device, uint32_t( std::size( writes ) ), writes, 0, nullptr );
}

void RTGL1::FirePass::OnShaderReload( const ShaderManager* shaderManager )
{
    DestroyPipelines();
    CreatePipelines( shaderManager );
    noiseReady = false;
}

void RTGL1::FirePass::CreatePipelines( const ShaderManager* shaderManager )
{
    auto make = [ & ]( const char* shader, VkPipeline* out ) {
        VkComputePipelineCreateInfo info = {
            .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage  = shaderManager->GetStageInfo( shader ),
            .layout = pipelineLayout,
        };
        VkResult r = vkCreateComputePipelines( device, VK_NULL_HANDLE, 1, &info, nullptr, out );
        VK_CHECKERROR( r );
        SET_DEBUG_NAME( device, *out, VK_OBJECT_TYPE_PIPELINE, shader );
    };
    make( "CFireNoise", &makeNoise );
    make( "CFireField", &makeField );
    make( "CFireMarch", &march );
    make( "CFireComposite", &composite );
    make( "CFireEmbers", &embers );
}

void RTGL1::FirePass::DestroyPipelines()
{
    for( VkPipeline* p : { &makeNoise, &makeField, &march, &composite, &embers } )
    {
        vkDestroyPipeline( device, *p, nullptr );
        *p = VK_NULL_HANDLE;
    }
}

void RTGL1::FirePass::Provide( const RgFireInfo& info )
{
    settings = info;
    cells.clear();
    for( uint32_t i = 0; i < info.cellCount && cells.size() < FIRE_MAX_CELLS; i++ )
    {
        const RgFireCell& c = info.pCells[ i ];
        if( c.intensity > 0.01f && c.radius > 0.05f && c.height > 0.05f )
        {
            cells.push_back( c );
        }
    }
    settings.pCells = nullptr;
}

void RTGL1::FirePass::Prepare( uint32_t frameIndex )
{
    auto* gpu = buffer->GetMappedAs< GpuFrame* >( frameIndex );

    // Neighbours of about the same size share a box. The sum of all of them is the same whatever box they are in,
    // so it isn't seen when that changes
    clusters.clear();
    const bool         withSmoke = settings.smoke > 0.0f;
    std::vector< Box > boxes( cells.size() );
    for( uint32_t i = 0; i < cells.size(); i++ )
    {
        const RgFireCell& c = cells[ i ];
        boxes[ i ]          = BoxOf( c, withSmoke && c.smoke > 0.0f );
        const Box& b        = boxes[ i ];
        Cluster*   best     = nullptr;
        float      bestSize = 1e30f;
        for( Cluster& k : clusters )
        {
            const float ratio = c.radius / k.scale;
            const bool  full  = clusters.size() == FIRE_MAX_CLUSTERS;
            if( ( ratio < 0.4f || ratio > 2.5f ) && !full )
            {
                continue;
            }
            float size = 0;
            bool  near_ = true;
            for( int a = 0; a < 3; a++ )
            {
                size  = std::max( size, std::max( k.hi[ a ], b.hi[ a ] ) - std::min( k.lo[ a ], b.lo[ a ] ) );
                near_ = near_ && b.lo[ a ] < k.hi[ a ] && b.hi[ a ] > k.lo[ a ];
            }
            if( ( ( near_ && size < std::max( MAX_BOX, c.radius * 12.0f ) ) || full ) && size < bestSize )
            {
                best     = &k;
                bestSize = size;
            }
        }
        if( !best )
        {
            clusters.push_back( {} );
            best = &clusters.back();
            std::memcpy( best->lo, b.lo, sizeof( b.lo ) );
            std::memcpy( best->hi, b.hi, sizeof( b.hi ) );
            best->scale = c.radius;
        }
        for( int a = 0; a < 3; a++ )
        {
            best->lo[ a ] = std::min( best->lo[ a ], b.lo[ a ] );
            best->hi[ a ] = std::max( best->hi[ a ], b.hi[ a ] );
        }
        best->cells.push_back( i );
    }

    uint32_t    used       = 0;
    const float voxels[ 3 ] = { float( FIRE_BRICK_XY ), float( FIRE_BRICK_XY ), float( FIRE_BRICK_Z ) };
    for( uint32_t n = 0; n < clusters.size(); n++ )
    {
        Cluster& k = clusters[ n ];
        float    radius = 0, height = 0;
        for( uint32_t i : k.cells )
        {
            radius += cells[ i ].radius;
            height += cells[ i ].height;
        }
        radius /= float( k.cells.size() );
        height /= float( k.cells.size() );

        GpuCluster& g = gpu->clusters[ n ];
        for( int a = 0; a < 3; a++ )
        {
            // sizes in steps and corners on a grid: the voxels stand still while the fire grows
            const float need  = ( k.hi[ a ] - k.lo[ a ] ) / ( voxels[ a ] - 2.0f );
            const float voxel = std::exp2( std::ceil( std::log2( std::max( need, 0.001f ) ) * 4.0f ) / 4.0f );
            k.lo[ a ]         = std::floor( k.lo[ a ] / voxel ) * voxel;
            k.hi[ a ]         = k.lo[ a ] + voxel * voxels[ a ];
            g.boxMin[ a ]     = k.lo[ a ];
            g.boxMax[ a ]     = k.hi[ a ];
        }
        g.boxMin[ 3 ] = radius;
        // turns of the noise per second: small flames flicker faster
        g.boxMax[ 3 ] = 0.62f * std::sqrt( 20.0f / std::clamp( radius, 0.4f, 60.0f ) );
        g.brick[ 0 ]  = float( ( n % 4 ) * FIRE_BRICK_XY );
        g.brick[ 1 ]  = float( ( n / 4 ) * FIRE_BRICK_XY );
        g.brick[ 2 ]  = 0.0f;
        g.brick[ 3 ]  = SMOKE_TOP;

        for( uint32_t y = 0; y < FIRE_BINS; y++ )
        {
            for( uint32_t x = 0; x < FIRE_BINS; x++ )
            {
                const float    w = ( k.hi[ 0 ] - k.lo[ 0 ] ) / FIRE_BINS, h = ( k.hi[ 1 ] - k.lo[ 1 ] ) / FIRE_BINS;
                const uint32_t first = used;
                for( uint32_t i : k.cells )
                {
                    const Box& b = boxes[ i ];
                    if( b.lo[ 0 ] < k.lo[ 0 ] + w * float( x + 1 ) && b.hi[ 0 ] > k.lo[ 0 ] + w * float( x ) &&
                        b.lo[ 1 ] < k.lo[ 1 ] + h * float( y + 1 ) && b.hi[ 1 ] > k.lo[ 1 ] + h * float( y ) &&
                        used < FIRE_MAX_INDICES )
                    {
                        gpu->indices[ used++ ] = i;
                    }
                }
                gpu->bins[ ( n * FIRE_BINS + y ) * FIRE_BINS + x ] = ( first << 16 ) | ( used - first );
            }
        }
    }

    for( uint32_t i = 0; i < cells.size(); i++ )
    {
        const RgFireCell& c = cells[ i ];
        GpuCell&          g = gpu->cells[ i ];
        std::memcpy( g.posRadius, c.position.data, sizeof( float ) * 3 );
        g.posRadius[ 3 ] = c.radius;
        g.shape[ 0 ]     = c.height;
        g.shape[ 1 ]     = std::clamp( c.intensity, 0.0f, 1.0f );
        g.shape[ 2 ]     = std::clamp( c.smoke, 0.0f, 1.0f );
        g.shape[ 3 ]     = c.seed;
        std::memcpy( g.lean, c.lean.data, sizeof( float ) * 3 );
        g.lean[ 3 ] = c.ceiling;
        std::memcpy( g.clearance, c.clearance, sizeof( g.clearance ) );
    }

    const auto put = []( float ( &dst )[ 4 ], const RgFloat3D& v, float w ) {
        std::memcpy( dst, v.data, sizeof( v.data ) );
        dst[ 3 ] = w;
    };
    gpu->counts[ 0 ] = int32_t( cells.size() );
    gpu->counts[ 1 ] = int32_t( clusters.size() );
    gpu->counts[ 2 ] = std::clamp( int32_t( settings.steps ), 8, 128 );
    gpu->counts[ 3 ] = settings.haze > 0.0f ? FIRE_FLAG_HAZE : 0;
    gpu->params[ 0 ] = settings.time;
    gpu->params[ 1 ] = settings.brightness;
    gpu->params[ 2 ] = settings.smoke;
    gpu->params[ 3 ] = settings.detail;
    gpu->wind[ 0 ]   = settings.wind.data[ 0 ];
    gpu->wind[ 1 ]   = settings.wind.data[ 1 ];
    gpu->wind[ 2 ]   = settings.haze;
    gpu->wind[ 3 ]   = settings.emberBrightness;
    put( gpu->hot, settings.colorHot, 0.0f );
    put( gpu->mid, settings.colorMid, 0.0f );
    put( gpu->cool, settings.colorCool, 0.0f );
    put( gpu->smoke, settings.colorSmoke, settings.smokeAmbient );
}

// the part of the picture, in half resolution, that the boxes cover
bool RTGL1::FirePass::ScreenRect( const ShGlobalUniform& gu, VkRect2D& rect ) const
{
    const auto mul = []( const float* m, const float ( &v )[ 4 ], float ( &out )[ 4 ] ) {
        for( int i = 0; i < 4; i++ )
        {
            out[ i ] = m[ i ] * v[ 0 ] + m[ 4 + i ] * v[ 1 ] + m[ 8 + i ] * v[ 2 ] + m[ 12 + i ] * v[ 3 ];
        }
    };
    float x0 = 1.0f, y0 = 1.0f, x1 = 0.0f, y1 = 0.0f;
    for( const Cluster& k : clusters )
    {
        float a0 = 1.0f, b0 = 1.0f, a1 = 0.0f, b1 = 0.0f;
        int   behind = 0;
        for( int c = 0; c < 8; c++ )
        {
            const float p[ 4 ] = { c & 1 ? k.hi[ 0 ] : k.lo[ 0 ],
                                   c & 2 ? k.hi[ 1 ] : k.lo[ 1 ],
                                   c & 4 ? k.hi[ 2 ] : k.lo[ 2 ],
                                   1.0f };
            float       v[ 4 ], s[ 4 ];
            mul( gu.view, p, v );
            mul( gu.projection, v, s );
            if( s[ 3 ] < 1.0f )
            {
                behind++;
                continue;
            }
            const float x = s[ 0 ] / s[ 3 ] * 0.5f + 0.5f, y = s[ 1 ] / s[ 3 ] * 0.5f + 0.5f;
            a0 = std::min( a0, x );
            a1 = std::max( a1, x );
            b0 = std::min( b0, y );
            b1 = std::max( b1, y );
        }
        if( behind == 8 )
        {
            continue;
        }
        if( behind )
        {
            a0 = b0 = 0.0f;
            a1 = b1 = 1.0f;
        }
        x0 = std::min( x0, a0 );
        x1 = std::max( x1, a1 );
        y0 = std::min( y0, b0 );
        y1 = std::max( y1, b1 );
    }
    x0 = std::clamp( x0, 0.0f, 1.0f );
    y0 = std::clamp( y0, 0.0f, 1.0f );
    x1 = std::clamp( x1, 0.0f, 1.0f );
    y1 = std::clamp( y1, 0.0f, 1.0f );
    if( x1 <= x0 || y1 <= y0 )
    {
        return false;
    }
    const int32_t w = ( int32_t( gu.renderWidth ) + 1 ) / 2, h = ( int32_t( gu.renderHeight ) + 1 ) / 2;
    const int32_t left   = std::max( 0, int32_t( x0 * float( w ) ) - 2 );
    const int32_t top    = std::max( 0, int32_t( y0 * float( h ) ) - 2 );
    const int32_t right  = std::min( w, int32_t( x1 * float( w ) ) + 3 );
    const int32_t bottom = std::min( h, int32_t( y1 * float( h ) ) + 3 );
    rect = { { left, top }, { uint32_t( right - left ), uint32_t( bottom - top ) } };
    return true;
}

void RTGL1::FirePass::Draw( VkCommandBuffer      cmd,
                            uint32_t             frameIndex,
                            const GlobalUniform& uniform,
                            const Tonemapping&   tonemapping )
{
    if( cells.empty() )
    {
        return;
    }
    CmdLabel label( cmd, "Fire" );

    Prepare( frameIndex );
    cells.clear(); // only for this frame

    VkRect2D   rect = {};
    const bool seen = ScreenRect( *uniform.GetData(), rect );
    if( !seen )
    {
        return;
    }

    buffer->CopyFromStaging( cmd, frameIndex );
    {
        VkBufferMemoryBarrier2KHR b = {
            .sType         = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2_KHR,
            .srcStageMask  = VK_PIPELINE_STAGE_2_COPY_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask  = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            .dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT,
            .buffer        = buffer->GetDeviceLocal(),
            .offset        = 0,
            .size          = VK_WHOLE_SIZE,
        };
        VkDependencyInfoKHR info = {
            .sType                    = VK_STRUCTURE_TYPE_DEPENDENCY_INFO_KHR,
            .bufferMemoryBarrierCount = 1,
            .pBufferMemoryBarriers    = &b,
        };
        svkCmdPipelineBarrier2KHR( cmd, &info );
    }

    VkDescriptorSet sets[] = {
        framebuffers->GetDescSet( frameIndex ),
        uniform.GetDescSet( frameIndex ),
        tonemapping.GetDescSet(),
        descSet,
    };
    vkCmdBindDescriptorSets( cmd,
                             VK_PIPELINE_BIND_POINT_COMPUTE,
                             pipelineLayout,
                             0,
                             uint32_t( std::size( sets ) ),
                             sets,
                             0,
                             nullptr );
    const auto push = [ & ]( const Push& p ) {
        vkCmdPushConstants( cmd, pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof( p ), &p );
    };
    const auto groups = []( uint32_t size, uint32_t group ) { return ( size + group - 1 ) / group; };

    // the frame before may still read the bricks
    ComputeBarrier( cmd );
    if( !noiseReady )
    {
        noiseReady = true;
        vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, makeNoise );
        vkCmdDispatch( cmd, FIRE_NOISE_SIZE / 8, FIRE_NOISE_SIZE / 8, FIRE_NOISE_SIZE / 8 );
        ComputeBarrier( cmd );
    }

    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, makeField );
    for( uint32_t i = 0; i < clusters.size(); i++ )
    {
        push( { { int32_t( i ) } } );
        vkCmdDispatch( cmd, FIRE_BRICK_XY / 8, FIRE_BRICK_XY / 8, FIRE_BRICK_Z / 8 );
    }

    using FI = FramebufferImageIndex;
    FI fs[]  = {
        FI::FB_IMAGE_INDEX_FINAL,
        FI::FB_IMAGE_INDEX_DEPTH_WORLD,
        FI::FB_IMAGE_INDEX_REACTIVITY,
        // free at this point, whatever the lighting used them for
        FI::FB_IMAGE_INDEX_NRD_DIFF_OUT,
        FI::FB_IMAGE_INDEX_NRD_SPEC_OUT,
        FI::FB_IMAGE_INDEX_NRD_DIFF_IN,
        FI::FB_IMAGE_INDEX_NRD_VIEW_Z,
    };
    framebuffers->BarrierMultiple( cmd, frameIndex, fs );
    ComputeBarrier( cmd );

    const int32_t  ox = rect.offset.x, oy = rect.offset.y;
    const uint32_t w = rect.extent.width, h = rect.extent.height;

    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, march );
    push( { { ox, oy, int32_t( w ), int32_t( h ) } } );
    vkCmdDispatch( cmd, groups( w, 8 ), groups( h, 8 ), 1 );
    ComputeBarrier( cmd );

    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, composite );
    for( int32_t stage = 0; stage < 2; stage++ )
    {
        push( { { ox * 2, oy * 2, int32_t( w * 2 ), int32_t( h * 2 ), stage } } );
        vkCmdDispatch( cmd, groups( w * 2, 8 ), groups( h * 2, 8 ), 1 );
        ComputeBarrier( cmd );
    }

    if( settings.emberCount > 0 && settings.emberBrightness > 0.0f )
    {
        Push  p    = { { int32_t( std::min( settings.emberCount, 4096u ) ) } };
        float size = std::max( settings.emberSize, 0.01f );
        std::memcpy( &p.v[ 1 ], &size, sizeof( size ) );
        vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_COMPUTE, embers );
        push( p );
        vkCmdDispatch( cmd, groups( uint32_t( p.v[ 0 ] ), 64 ), 1, 1 );
        ComputeBarrier( cmd );
    }
}
