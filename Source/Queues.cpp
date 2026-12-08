// Copyright (c) 2020-2021 Sultim Tsyrendashiev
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

#include "Queues.h"

using namespace RTGL1;

uint32_t Queues::GetIndexGraphics() const
{
    return indexGraphics;
}

uint32_t Queues::GetIndexCompute() const
{
    return indexCompute;
}

uint32_t Queues::GetIndexTransfer() const
{
    return indexTransfer;
}

VkQueue Queues::GetGraphics() const
{
    return graphics;
}

VkQueue Queues::GetCompute() const
{
    return compute;
}

VkQueue Queues::GetTransfer() const
{
    return transfer;
}

Queues::Queues( VkPhysicalDevice physDevice, VkSurfaceKHR surface )
    : defaultQueuePriority( 0 )
    , indexGraphics( UINT32_MAX )
    , indexCompute( UINT32_MAX )
    , indexTransfer( UINT32_MAX )
    , graphics( VK_NULL_HANDLE )
    , compute( VK_NULL_HANDLE )
    , transfer( VK_NULL_HANDLE )
{
    uint32_t queueFamilyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( physDevice, &queueFamilyCount, nullptr );
    assert( queueFamilyCount > 0 );

    queueFamilyProperties.resize( queueFamilyCount );
    vkGetPhysicalDeviceQueueFamilyProperties(
        physDevice, &queueFamilyCount, queueFamilyProperties.data() );

    for( uint32_t i = 0; i < queueFamilyProperties.size(); i++ )
    {
        auto     flags = queueFamilyProperties[ i ].queueFlags;

        VkBool32 presentSupported;
        VkResult r =
            vkGetPhysicalDeviceSurfaceSupportKHR( physDevice, i, surface, &presentSupported );
        VK_CHECKERROR( r );

        if( ( flags & VK_QUEUE_GRAPHICS_BIT ) != 0 && ( flags & VK_QUEUE_COMPUTE_BIT ) != 0 &&
            ( flags & VK_QUEUE_TRANSFER_BIT ) != 0 && presentSupported )
        {
            indexGraphics = i;
        }

        if( ( flags & VK_QUEUE_GRAPHICS_BIT ) == 0 && ( flags & VK_QUEUE_COMPUTE_BIT ) != 0 &&
            ( flags & VK_QUEUE_TRANSFER_BIT ) == 0 )
        {
            indexCompute = i;
        }

        if( ( flags & VK_QUEUE_GRAPHICS_BIT ) == 0 && ( flags & VK_QUEUE_COMPUTE_BIT ) == 0 &&
            ( flags & VK_QUEUE_TRANSFER_BIT ) != 0 )
        {
            indexTransfer = i;
        }
    }

    assert( indexGraphics != UINT32_MAX );

    if( indexCompute == UINT32_MAX )
    {
        indexCompute = indexGraphics;
    }

    if( indexTransfer == UINT32_MAX )
    {
        indexTransfer = indexGraphics;
    }

    // Count queues already taken: one per distinct family above
    familyPriorities.resize( queueFamilyProperties.size() );
    familyPriorities[ indexGraphics ].push_back( 1.0f );
    if( indexCompute != indexGraphics )
    {
        familyPriorities[ indexCompute ].push_back( 1.0f );
    }
    if( indexTransfer != indexGraphics && indexTransfer != indexCompute )
    {
        familyPriorities[ indexTransfer ].push_back( 1.0f );
    }

    auto take = [ this ]( uint32_t family, float priority ) -> DedicatedQueue {
        auto& used = familyPriorities[ family ];
        if( used.size() >= queueFamilyProperties[ family ].queueCount )
        {
            return {};
        }
        used.push_back( priority );
        return DedicatedQueue{ .family = family, .index = uint32_t( used.size() - 1 ) };
    };
    auto hasFlags = [ this ]( uint32_t i, VkQueueFlags required, VkQueueFlags forbidden ) {
        auto f = queueFamilyProperties[ i ].queueFlags;
        return ( f & required ) == required && ( f & forbidden ) == 0;
    };
    auto canPresent = [ & ]( uint32_t i ) {
        VkBool32 supported = VK_FALSE;
        return vkGetPhysicalDeviceSurfaceSupportKHR( physDevice, i, surface, &supported ) ==
                   VK_SUCCESS &&
               supported;
    };
    const uint32_t familyCount = uint32_t( queueFamilyProperties.size() );

    // Same preferences as AMD's reference framework (Cauldron):
    // present: a graphics+compute family that can present, else any transfer family that can
    for( uint32_t pass = 0; pass < 2 && fgPresent.family == UINT32_MAX; pass++ )
    {
        for( uint32_t i = 0; i < familyCount && fgPresent.family == UINT32_MAX; i++ )
        {
            bool ok = pass == 0 ? hasFlags( i, VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT, 0 )
                                : hasFlags( i, VK_QUEUE_TRANSFER_BIT, 0 );
            if( ok && canPresent( i ) )
            {
                fgPresent = take( i, 1.0f );
            }
        }
    }
    // image acquire: no capability needed, prefer the least capable family
    for( uint32_t pass = 0; pass < 3 && fgImageAcquire.family == UINT32_MAX; pass++ )
    {
        for( uint32_t i = 0; i < familyCount && fgImageAcquire.family == UINT32_MAX; i++ )
        {
            bool ok = pass == 0   ? hasFlags( i, 0, VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT )
                      : pass == 1 ? hasFlags( i, 0, VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT )
                                  : hasFlags( i, 0, VK_QUEUE_GRAPHICS_BIT );
            if( ok )
            {
                fgImageAcquire = take( i, 0.9f );
            }
        }
    }
    // async compute: a compute-only family, else any compute family
    for( uint32_t pass = 0; pass < 2 && fgAsyncCompute.family == UINT32_MAX; pass++ )
    {
        for( uint32_t i = 0; i < familyCount && fgAsyncCompute.family == UINT32_MAX; i++ )
        {
            bool ok = pass == 0 ? hasFlags( i, VK_QUEUE_COMPUTE_BIT, VK_QUEUE_GRAPHICS_BIT )
                                : hasFlags( i, VK_QUEUE_COMPUTE_BIT, 0 );
            if( ok )
            {
                fgAsyncCompute = take( i, 1.0f );
            }
        }
    }

    if( !HasFrameGenerationQueues() )
    {
        debug::Warning( "Frame generation: not enough device queues (present {}, acquire {}, "
                        "async compute {}); frame generation is unavailable",
                        fgPresent.family != UINT32_MAX,
                        fgImageAcquire.family != UINT32_MAX,
                        fgAsyncCompute.family != UINT32_MAX );
    }
}

bool Queues::HasFrameGenerationQueues() const
{
    return fgPresent.family != UINT32_MAX && fgImageAcquire.family != UINT32_MAX &&
           fgAsyncCompute.family != UINT32_MAX;
}

void Queues::SetDevice( VkDevice device )
{
    vkGetDeviceQueue( device, indexGraphics, 0, &graphics );
    vkGetDeviceQueue( device, indexCompute, 0, &compute );
    vkGetDeviceQueue( device, indexTransfer, 0, &transfer );

    for( DedicatedQueue* q : { &fgPresent, &fgImageAcquire, &fgAsyncCompute } )
    {
        if( q->family != UINT32_MAX )
        {
            vkGetDeviceQueue( device, q->family, q->index, &q->queue );
        }
    }
}

std::vector< VkDeviceQueueCreateInfo > Queues::GetDeviceQueueCreateInfos() const
{
    std::vector< VkDeviceQueueCreateInfo > infos;

    for( uint32_t family = 0; family < familyPriorities.size(); family++ )
    {
        if( familyPriorities[ family ].empty() )
        {
            continue;
        }
        infos.push_back( VkDeviceQueueCreateInfo{
            .sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .queueFamilyIndex = family,
            .queueCount       = uint32_t( familyPriorities[ family ].size() ),
            .pQueuePriorities = familyPriorities[ family ].data(),
        } );
    }

    return infos;
}
