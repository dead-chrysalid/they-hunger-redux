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

#include "VulkanDevice.h"
#include <chrono>
#include <set>

#include "HaltonSequence.h"
#include "Matrix.h"
#include "RenderResolutionHelper.h"
#include "RgException.h"
#include "Utils.h"

#include "Generated/ShaderCommonC.h"

#include <algorithm>
#include <cstring>

VkCommandBuffer RTGL1::VulkanDevice::BeginFrame( const RgStartFrameInfo& info )
{
    uint32_t frameIndex = currentFrameState.IncrementFrameIndexAndGet();

    if( !waitForOutOfFrameFence )
    {
        // wait for previous cmd with the same frame index
        Utils::WaitAndResetFence( device, frameFences[ frameIndex ] );
    }
    else
    {
        Utils::WaitAndResetFences(
            device, frameFences[ frameIndex ], outOfFrameFences[ frameIndex ] );
    }

    benchmark->OnFrameFenceWaited(
        frameIndex, std::max( 0.0, currentFrameTime - previousFrameTime ) * 1000.0 );

    swapchain->RequestVsync( vsync );
    swapchain->AcquireImage( imageAvailableSemaphores[ frameIndex ] );

    VkSemaphore semaphoreToWaitOnSubmit = imageAvailableSemaphores[ frameIndex ];


    // if out-of-frame cmd exist, submit it
    {
        VkCommandBuffer preFrameCmd = currentFrameState.GetPreFrameCmdAndRemove();
        if( preFrameCmd != VK_NULL_HANDLE )
        {
            // Signal inFrameSemaphore after completion.
            // Signal outOfFrameFences, but for the next frame
            // because we can't reset cmd pool with cmds (in this case
            // it's preFrameCmd) that are in use.
            cmdManager->Submit( preFrameCmd,
                                semaphoreToWaitOnSubmit,
                                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                inFrameSemaphores[ frameIndex ],
                                outOfFrameFences[ ( frameIndex + 1 ) % MAX_FRAMES_IN_FLIGHT ] );

            // should wait other semaphore in this case
            semaphoreToWaitOnSubmit = inFrameSemaphores[ frameIndex ];

            waitForOutOfFrameFence = true;
        }
        else
        {
            waitForOutOfFrameFence = false;
        }
    }
    currentFrameState.SetSemaphore( semaphoreToWaitOnSubmit );


    if( devmode && devmode->reloadShaders )
    {
        shaderManager->ReloadShaders();
        devmode->reloadShaders = false;
    }
    sceneImportExport->PrepareForFrame();


    // reset cmds for current frame index
    cmdManager->PrepareForFrame( frameIndex );

    // clear the data that were created MAX_FRAMES_IN_FLIGHT ago
    worldSamplerManager->PrepareForFrame( frameIndex );
    genericSamplerManager->PrepareForFrame( frameIndex );
    textureManager->PrepareForFrame( frameIndex );
    cubemapManager->PrepareForFrame( frameIndex );
    rasterizer->PrepareForFrame( frameIndex );
    decalManager->PrepareForFrame( frameIndex );
    if( debugWindows )
    {
        if( !debugWindows->PrepareForFrame( frameIndex ) )
        {
            debugWindows.reset();
        }
    }
    if( devmode )
    {
        devmode->primitivesTable.clear();
    }

    VkCommandBuffer cmd = cmdManager->StartGraphicsCmd();
    benchmark->BeginCmd( cmd, frameIndex );
    BeginCmdLabel( cmd, "Prepare for frame" );

    textureManager->TryHotReload( cmd, frameIndex );
    lightManager->PrepareForFrame( cmd, frameIndex );
    scene->PrepareForFrame( cmd,
                            frameIndex,
                            info.ignoreExternalGeometry ||
                                ( devmode && devmode->ignoreExternalGeometry ) );

    {
        // radiance cache entries are world-space: drop them on a map change
        if( sharcMapName != Utils::SafeCstr( info.pMapName ) )
        {
            sharcMapName = Utils::SafeCstr( info.pMapName );
            sharcCache->RequestReset();
        }
        sceneImportExport->CheckForNewScene( Utils::SafeCstr( info.pMapName ),
                                             cmd,
                                             frameIndex,
                                             *scene,
                                             *textureManager,
                                             *textureMetaManager );
        for( RgSpotLightUploadInfo l : scene->GetMapGeometryLights() )
        {
            UploadLight( &l );
        }
        scene->SubmitStaticLights(
            frameIndex,
            *lightManager,
            // SHIPPING HACK
            uniform->GetData()->volumeAllowTintUnderwater &&
                uniform->GetData()->cameraMediaType == RG_MEDIA_TYPE_WATER,
            Utils::PackColorFromFloat( uniform->GetData()->volumeUnderwaterColor ) );
    }

    return cmd;
}

void RTGL1::VulkanDevice::FillUniform( RTGL1::ShGlobalUniform* gu,
                                       const RgDrawFrameInfo&  drawInfo ) const
{
    const float IdentityMat4x4[ 16 ] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

    const float aspect = static_cast< float >( renderResolution.Width() ) /
                         static_cast< float >( renderResolution.Height() );

    {
        memcpy( gu->viewPrev, gu->view, 16 * sizeof( float ) );
        memcpy( gu->projectionPrev, gu->projection, 16 * sizeof( float ) );

        memcpy( gu->view, drawInfo.view, 16 * sizeof( float ) );

        Matrix::MakeProjectionMatrix(
            gu->projection, aspect, drawInfo.fovYRadians, drawInfo.cameraNear, drawInfo.cameraFar );

        Matrix::Inverse( gu->invView, gu->view );
        Matrix::Inverse( gu->invProjection, gu->projection );

        memcpy( gu->cameraPositionPrev, gu->cameraPosition, 3 * sizeof( float ) );
        gu->cameraPosition[ 0 ] = gu->invView[ 12 ];
        gu->cameraPosition[ 1 ] = gu->invView[ 13 ];
        gu->cameraPosition[ 2 ] = gu->invView[ 14 ];
    }

    {
        static_assert( sizeof( gu->instanceGeomInfoOffset ) ==
                       sizeof( gu->instanceGeomInfoOffsetPrev ) );
        memcpy( gu->instanceGeomInfoOffsetPrev,
                gu->instanceGeomInfoOffset,
                sizeof( gu->instanceGeomInfoOffset ) );
    }

    {
        gu->frameId   = frameId;
        gu->timeDelta = static_cast< float >(
            std::max< double >( currentFrameTime - previousFrameTime, 0.001 ) );
        gu->time = static_cast< float >( currentFrameTime );
    }

    {
        gu->renderWidth  = static_cast< float >( renderResolution.Width() );
        gu->renderHeight = static_cast< float >( renderResolution.Height() );
        // render width must be always even for checkerboarding!
        assert( ( int )gu->renderWidth % 2 == 0 );

        gu->upscaledRenderWidth  = static_cast< float >( renderResolution.UpscaledWidth() );
        gu->upscaledRenderHeight = static_cast< float >( renderResolution.UpscaledHeight() );

        RgFloat2D jitter = renderResolution.IsNvDlssEnabled()
                               ? HaltonSequence::GetJitter_Halton23( frameId )
                           : renderResolution.IsAmdFsrEnabled()
                               ? FSR::GetJitter( renderResolution.GetResolutionState(), frameId )
                               : RgFloat2D{ 0, 0 };

        gu->jitterX = jitter.data[ 0 ];
        gu->jitterY = jitter.data[ 1 ];
    }

    {
        const auto& params = AccessParams< RgDrawFrameTonemappingParams >( drawInfo );

        float luminanceMin = std::exp2( params.ev100Min ) * 12.5f / 100.0f;
        float luminanceMax = std::exp2( params.ev100Max ) * 12.5f / 100.0f;

        gu->stopEyeAdaptation   = params.disableEyeAdaptation;
        gu->minLogLuminance     = std::log2( luminanceMin );
        gu->maxLogLuminance     = std::log2( luminanceMax );
        gu->luminanceWhitePoint = params.luminanceWhitePoint;

        const auto& lk  = params.look;
        const bool  on  = lk.enable;
        gu->lookEnable     = on;
        gu->lookTonemapper = on ? std::min( lk.tonemapper, 1u ) : 0u;
        gu->lookContrast   = std::clamp( lk.contrast, 0.5f, 3.0f );
        gu->lookHdrMax     = std::max( lk.hdrMax, 1.0f );
        gu->lookMidOut     = std::clamp( lk.midGreyOut, 0.02f, 0.6f );
        gu->lookInset      = std::clamp( lk.inset, 0.0f, 0.95f );
        gu->lookOutset     = std::clamp( lk.outset, 0.0f, gu->lookInset );
        gu->lookSaturation = on ? std::max( lk.saturation, 0.0f ) : 1.0f;
        gu->lookWbR        = on ? lk.whiteBalance.data[ 0 ] : 0.0f;
        gu->lookWbG        = on ? lk.whiteBalance.data[ 1 ] : 0.0f;
        gu->lookWbB        = on ? lk.whiteBalance.data[ 2 ] : 0.0f;
        gu->lookShadowR    = on ? lk.shadowTint.data[ 0 ] : 0.0f;
        gu->lookShadowG    = on ? lk.shadowTint.data[ 1 ] : 0.0f;
        gu->lookShadowB    = on ? lk.shadowTint.data[ 2 ] : 0.0f;
        gu->lookHighR      = on ? lk.highlightTint.data[ 0 ] : 0.0f;
        gu->lookHighG      = on ? lk.highlightTint.data[ 1 ] : 0.0f;
        gu->lookHighB      = on ? lk.highlightTint.data[ 2 ] : 0.0f;
        gu->lookBlackLift  = std::clamp( lk.blackLift, 0.0f, 0.5f );
        gu->lookWhiteClip  = std::clamp( lk.whiteClip, 0.5f, 1.0f );
        gu->lookFade       = std::clamp( lk.fade, 0.0f, 1.0f );
        gu->lookVignette   = std::clamp( lk.vignette, 0.0f, 1.0f );
        gu->lookPosterize  = std::clamp( lk.posterize, 0.0f, 256.0f );
        gu->lookDither     = std::clamp( lk.dither, 0.0f, 1.0f );
        gu->lookGrain      = std::clamp( lk.grain, 0.0f, 1.0f );
        gu->lookGrainSize  = std::clamp( lk.grainSize, 0.5f, 8.0f );
        gu->lookGrainShadows = std::clamp( lk.grainShadows, 0.0f, 1.0f );
        gu->lookWeave      = std::clamp( lk.weave, 0.0f, 8.0f );
        gu->lookFlicker    = std::clamp( lk.flicker, 0.0f, 1.0f );
        gu->lookBloomTintR = on ? std::max( lk.bloomTint.data[ 0 ], 0.0f ) : 1.0f;
        gu->lookBloomTintG = on ? std::max( lk.bloomTint.data[ 1 ], 0.0f ) : 1.0f;
        gu->lookBloomTintB = on ? std::max( lk.bloomTint.data[ 2 ], 0.0f ) : 1.0f;
    }

    {
        gu->lightCount     = lightManager->GetLightCount();
        benchmark->lightCount = gu->lightCount;
        gu->lightCountPrev = lightManager->GetLightCountPrev();

        gu->directionalLightExists = lightManager->DoesDirectionalLightExist();
        {
            const RgFloat3D d  = lightManager->GetDirectionalLightDirection();
            gu->shaftSunExists = gu->directionalLightExists;
            gu->shaftSunDirX   = d.data[ 0 ];
            gu->shaftSunDirY   = d.data[ 1 ];
            gu->shaftSunDirZ   = d.data[ 2 ];
        }
    }

    {
        const auto& params = AccessParams< RgDrawFrameSkyParams >( drawInfo );

        static_assert( sizeof( gu->skyCubemapRotationTransform ) == sizeof( IdentityMat4x4 ) &&
                           sizeof( IdentityMat4x4 ) == 16 * sizeof( float ),
                       "Recheck skyCubemapRotationTransform sizes" );
        memcpy( gu->skyCubemapRotationTransform, IdentityMat4x4, 16 * sizeof( float ) );


        RG_SET_VEC3_A( gu->skyColorDefault, params.skyColorDefault.data );
        gu->skyColorMultiplier = std::max( 0.0f, params.skyColorMultiplier );

        // the map's weather (rt/data/weather.json, re-read when it changes; an older skies.json
        // still works): the map's own pick, else its sky name's, else the default
        memset( gu->skyProc, 0, sizeof( gu->skyProc ) );
        SkyRuntime& sr = *skyRuntime;
        sr.activePreset   = -1;
        sr.activeSky      = params.pSkyName ? params.pSkyName : "";
        sr.activeMap      = params.pMapName ? params.pMapName : "";
        sr.activeByMap    = false;
        sr.activeSource.clear();
        sr.effectiveValid = false;
        weatherFadeStorm  = -1.0f;
        const SkyPreset* weatherPreset = nullptr;
        std::optional< SkyPreset > weatherHere; // of the player, when it is not the one that is drawn
        {
            auto lower = []( std::string s ) {
                for( char& c : s )
                {
                    c = char( std::tolower( uint8_t( c ) ) );
                }
                return s;
            };
            const auto      weatherPath = ovrdFolder / DATABASE_FOLDER / "weather.json";
            const auto      skiesPath   = ovrdFolder / DATABASE_FOLDER / "skies.json";
            // asking the disk about a file takes a tenth of a millisecond and more: twice a second is enough
            static std::chrono::steady_clock::time_point nextLook{};
            const auto      clock = std::chrono::steady_clock::now();
            const bool      look  = !sr.loaded || clock >= nextLook;
            std::error_code ec;
            const bool      hasWeather = look && std::filesystem::exists( weatherPath, ec );
            const auto      srcPath    = hasWeather ? weatherPath : skiesPath;
            const auto      mtime = look ? std::filesystem::last_write_time( srcPath, ec ) : sr.time;
            sr.path               = weatherPath;
            if( look )
            {
                nextLook = clock + std::chrono::milliseconds( 500 );
            }
            // re-read on change, unless the editor holds unsaved edits
            if( look && !ec && ( !sr.loaded || ( mtime != sr.time && !sr.dirty ) ) )
            {
                if( hasWeather )
                {
                    sr.file = ReadWeatherFile( weatherPath );
                }
                else if( auto skies = ReadSkiesFile( skiesPath ) )
                {
                    sr.file = WeatherFromSkies( *skies );
                }
                else
                {
                    sr.file.reset();
                }
                sr.time   = mtime;
                sr.loaded = true;
            }
            if( sr.file )
            {
                const WeatherFile& wf   = *sr.file;
                auto               find = [ & ]( const std::string& name ) {
                    const std::string l = lower( name );
                    for( int i = 0; i < int( wf.weathers.size() ); i++ )
                    {
                        if( lower( wf.weathers[ i ].name ) == l )
                        {
                            return i;
                        }
                    }
                    return -1;
                };
                sr.lookLikeMap = lower( std::string( sceneImportExport->GetLookLikeMap() ) );

                // the weather of one place, with its adjustments; -1: none
                struct Found
                {
                    int         preset = -1;
                    const char* source = "";
                    bool        byMap  = false;
                    SkyPreset   values = {};
                };
                auto resolve = [ & ]( const WeatherFade::Look& look ) {
                    Found f;
                    auto  mit = wf.maps.end();
                    if( look.name.empty() )
                    {
                        mit = wf.maps.find( lower( sr.activeMap ) );
                        if( mit == wf.maps.end() && !sr.lookLikeMap.empty() )
                        {
                            mit = wf.maps.find( sr.lookLikeMap );
                        }
                    }
                    else
                    {
                        mit = wf.maps.find( lower( look.name ) );
                        if( mit == wf.maps.end() )
                        {
                            f.preset = find( look.name );
                            f.source = "trigger";
                        }
                    }
                    const MapWeather*  mw  = mit != wf.maps.end() ? &mit->second : nullptr;
                    const std::string& sky = look.name.empty() || look.sky.empty() ? sr.activeSky : look.sky;
                    if( f.preset < 0 && mw && !mw->weather.empty() )
                    {
                        f.preset = find( mw->weather );
                        f.source = "map";
                        f.byMap  = true;
                    }
                    if( f.preset < 0 && !sky.empty() )
                    {
                        const auto sit = wf.skies.find( lower( sky ) );
                        if( sit != wf.skies.end() )
                        {
                            f.preset = find( sit->second );
                            f.source = "sky name";
                        }
                    }
                    if( f.preset < 0 && !wf.defaultWeather.empty() )
                    {
                        f.preset = find( wf.defaultWeather );
                        f.source = "default";
                    }
                    if( f.preset >= 0 )
                    {
                        f.values = wf.weathers[ f.preset ];
                        if( mw )
                        {
                            ApplyWeatherAdjust( f.values, mw->adjust );
                        }
                    }
                    return f;
                };

                const WeatherFade::Look zone = { lower( Utils::SafeCstr( params.pWeatherZone ) ),
                                                 Utils::SafeCstr( params.pWeatherZoneSky ) };
                // the zones of this map, re-read when they change
                {
                    WeatherZones& wz  = sr.zones;
                    const auto    map = std::string( sceneImportExport->GetImportMapName() );
                    if( wz.map != map )
                    {
                        wz      = {};
                        wz.map  = map;
                        wz.path = ovrdFolder / SCENES_FOLDER / map / ( map + ".zones.json" );
                    }
                    std::error_code ez;
                    const auto      written = std::filesystem::last_write_time( wz.path, ez );
                    if( !map.empty() && !wz.dirty && ( ez ? !wz.file.zones.empty() : written != wz.time ) )
                    {
                        wz.time = ez ? std::filesystem::file_time_type{} : written;
                        wz.file = ez ? WeatherZonesFile{} : ReadWeatherZonesFile( wz.path ).value_or( WeatherZonesFile{} );
                        debug::Info( "{}: {} weather zones", map, wz.file.zones.size() );
                    }
                    memcpy( sr.camera, gu->cameraPosition, 3 * sizeof( float ) );
                    sr.zonesCount = zone.name.empty() && wz.Any() && !( params.pWeatherPreview && params.pWeatherPreview[ 0 ] );
                    sr.here       = sr.zonesCount ? WeatherZoneHere() : WeatherZones::Place{};
                }
                weatherFade.Update( sr.activeMap, zone.name + '|' + zone.sky, zone, params.weatherZoneFade, currentFrameTime );
                WeatherFade::Look lookFrom = weatherFade.from, lookTo = weatherFade.to;
                float             lookAmount = weatherFade.Amount();
                bool              lookFades  = weatherFade.Fading();
                if( sr.zonesCount && sr.here.from >= 0 )
                {
                    const auto& zones = sr.zones.file.zones;
                    lookFrom          = { lower( zones[ sr.here.from ].weather ), zones[ sr.here.from ].sky };
                    lookTo            = { lower( zones[ sr.here.to ].weather ), zones[ sr.here.to ].sky };
                    lookAmount        = sr.here.amount;
                    lookFades         = sr.here.from != sr.here.to;
                }
                sr.zone = lookFades && lookAmount < 0.5f && sr.zonesCount ? lookFrom.name : lookTo.name;

                // while light is baked, sky and sun are those of the zone whose turn it is.
                // Rain, wind and thunder stay with the player
                if( sr.zonesCount && lightmap->IsBaking() )
                {
                    if( const auto at = sr.zones.At( sr.camera ); at.from >= 0 )
                    {
                        const auto& zones = sr.zones.file.zones;
                        const Found a     = resolve( { lower( zones[ at.from ].weather ), zones[ at.from ].sky } );
                        const Found b     = resolve( { lower( zones[ at.to ].weather ), zones[ at.to ].sky } );
                        if( a.preset >= 0 && b.preset >= 0 )
                        {
                            weatherHere = BlendWeather( a.values, b.values, at.amount, gu->skyColorMultiplier );
                        }
                    }
                }

                Found now;
                if( params.pWeatherPreview && params.pWeatherPreview[ 0 ] )
                {
                    now.preset = find( params.pWeatherPreview );
                    now.source = "preview";
                    if( now.preset >= 0 )
                    {
                        now.values = wf.weathers[ now.preset ];
                    }
                }
                const bool preview = now.preset >= 0;
                if( !preview )
                {
                    now = resolve( lookTo );
                }
                if( now.preset >= 0 )
                {
                    sr.activePreset   = now.preset;
                    sr.activeSource   = now.source;
                    sr.activeByMap    = now.byMap;
                    sr.effective      = now.values;
                    sr.effectiveValid = true;
                    if( lookFades && !preview )
                    {
                        if( const Found old = resolve( lookFrom ); old.preset >= 0 )
                        {
                            const float t = lookAmount;
                            const auto& o = old.values;
                            sr.effective  = BlendWeather( o, now.values, t, gu->skyColorMultiplier );
                            float* q      = &gu->skyProc[ 20 * 4 ];
                            q[ 0 ]        = o.cloudScale;
                            q[ 1 ]        = o.cloudAltitude;
                            q[ 2 ]        = o.cloudWind;
                            q[ 3 ]        = o.cloudStretch;
                            q[ 4 ]        = o.cloudSpeed;
                            q[ 5 ]        = 1.0f - t;
                            // its fog: as FillUniform does it for the new one
                            q[ 6 ]            = 1.0f / std::max( o.fogPatchSize, 4.0f );
                            const float storm = std::clamp( o.stormWind, 0.0f, 1.0f );
                            q[ 7 ]            = storm > 0.0f
                                                    ? std::max( std::abs( o.fogDrift ), 60.0f + 260.0f * storm ) * q[ 6 ]
                                                    : o.fogDrift * q[ 6 ];
                            q[ 8 ]            = std::cos( o.cloudWind * 0.0174532925f );
                            q[ 9 ]            = std::sin( o.cloudWind * 0.0174532925f );
                            weatherFadeStorm  = std::clamp( now.values.stormWind, 0.0f, 1.0f );
                        }
                    }
                }
            }
            if( sr.effectiveValid )
            {
                const SkyPreset& p = sr.effective;
                weatherPreset      = &p;
                if( p.skyIntensity >= 0.0f && gu->skyColorMultiplier > 0.0f )
                {
                    gu->skyColorMultiplier = p.skyIntensity;
                }
                // the sky's own color lights the fog outdoors
                for( int i = 0; i < 3; i++ )
                {
                    sr.skyAmbient[ i ] = ( 0.6f * p.horizon[ i ] + 0.4f * p.zenith[ i ] ) *
                                         std::max( p.brightness, 0.0f ) * gu->skyColorMultiplier;
                }
                if( params.proceduralSky && !sr.activeSky.empty() && p.skyMode != "skybox" )
                {
                    auto set = [ & ]( int i, const std::array< float, 3 >& v, float w ) {
                        gu->skyProc[ i * 4 + 0 ] = v[ 0 ];
                        gu->skyProc[ i * 4 + 1 ] = v[ 1 ];
                        gu->skyProc[ i * 4 + 2 ] = v[ 2 ];
                        gu->skyProc[ i * 4 + 3 ] = w;
                    };
                    set( 0, p.zenith, 1.0f );
                    set( 1, p.horizon, p.glowStrength );
                    set( 2, p.glow, p.glowWidth );
                    set( 3, p.bodyColor, p.bodySize );
                    set( 4, p.bodyDir, p.bodyIntensity );
                    set( 5, p.moon2Dir, p.moon2Size );
                    set( 6, p.cloudColor, std::clamp( p.clouds, 0.0f, 1.0f ) );
                    set( 7, p.cloudLit, p.cloudScale );
                    set( 8, p.silhouetteColor, p.silhouette == "none" ? 0.0f : p.silhouetteHeight );
                    set( 9, p.waterTint, p.water ? 1.0f : 0.0f );
                    set( 10, { p.moon ? 1.0f : 0.0f, p.cloudSpeed, p.stars }, p.silhouette == "forest" ? 1.0f : 0.0f );
                    set( 11, { p.moon2Intensity, p.horizonSharpness, p.cloudLitPower }, p.cloudBrightness );
                    set( 12, { p.brightness, p.starDensity, p.starSize }, p.starTwinkle );
                    set( 13, p.moon2Color, p.bodyHalo );
                    set( 14, { p.cloudSoftness, p.cloudOpacity, p.cloudAltitude }, p.cloudWind );
                    set( 15, { p.cloudStretch, p.waterRipple, p.waterReflect }, p.forestDensity );
                    set( 16, { p.fogHorizon, p.fogZenith, p.fogFade }, 0.0f );
                }
                lightManager->SetWeatherSun( { p.sunTint[ 0 ] * p.sunStrength,
                                               p.sunTint[ 1 ] * p.sunStrength,
                                               p.sunTint[ 2 ] * p.sunStrength } );
            }
            else
            {
                lightManager->SetWeatherSun( { 1, 1, 1 } );
            }
        }
        // lightning, rain and wind follow the preset (none: clear weather)
        const SkyPreset* felt = weatherHere ? &*weatherHere : weatherPreset;
        sr.rainKind           = felt ? felt->rainKind : 0.0f;
        weather.Update( currentFrameTime, felt, sr.strikeRequest || !!params.forceLightningStrike );
        sr.strikeRequest = false;
        if( weatherPreset )
        {
            gu->skyProc[ 17 * 4 + 0 ] = weather.rain;
            gu->skyProc[ 17 * 4 + 1 ] = weather.brightness;
            gu->skyProc[ 17 * 4 + 2 ] = weather.wind;
            gu->skyProc[ 17 * 4 + 3 ] = weather.boltAlpha;
            gu->skyProc[ 18 * 4 + 0 ] = weather.dir[ 0 ];
            gu->skyProc[ 18 * 4 + 1 ] = weather.dir[ 1 ];
            gu->skyProc[ 18 * 4 + 2 ] = weather.dir[ 2 ];
            gu->skyProc[ 18 * 4 + 3 ] = weather.flash;
            gu->skyProc[ 19 * 4 + 0 ] = weather.color[ 0 ];
            gu->skyProc[ 19 * 4 + 1 ] = weather.color[ 1 ];
            gu->skyProc[ 19 * 4 + 2 ] = weather.color[ 2 ];
            gu->skyProc[ 19 * 4 + 3 ] = weather.seed;
        }
        // the world flares with the flash through the map's sun / moon light
        lightManager->SetFlash( weather.flash * weather.brightness, weather.color );

        // where rain lands (roofs, the ground, water) in windows of the map's grid around the
        // camera: rain, wet surfaces, ripples, and which air is outdoors for the fog
        gu->rainGridValid   = 0;
        gu->rainCoarseValid = 0;
        bool camOpen        = true;
        if( params.pRainCeiling && params.rainCeilingWidth > 0 && params.rainCeilingHeight > 0 &&
            params.rainCeilingCell > 0.0f && weatherPreset )
        {
            const float cell = params.rainCeilingCell;
            const int   W    = int( params.rainCeilingWidth );
            const int   H    = int( params.rainCeilingHeight );
            auto        at   = [ & ]( int gx, int gy ) -> int16_t {
                return gx >= 0 && gy >= 0 && gx < W && gy < H ? params.pRainCeiling[ gy * W + gx ] : INT16_MAX;
            };
            auto store = []( uint32_t* arr, int k, int16_t h ) {
                uint32_t&      slot = arr[ k >> 1 ];
                const uint32_t bits = uint16_t( h );
                slot = ( k & 1 ) ? ( ( slot & 0x0000FFFFu ) | ( bits << 16 ) ) : ( ( slot & 0xFFFF0000u ) | bits );
            };
            const int camX = int( std::floor( ( gu->cameraPosition[ 0 ] - params.rainCeilingOriginX ) / cell ) );
            const int camY = int( std::floor( ( gu->cameraPosition[ 1 ] - params.rainCeilingOriginY ) / cell ) );
            {
                const int16_t h = at( camX, camY );
                camOpen         = h != INT16_MAX && float( h & ~1 ) <= gu->cameraPosition[ 2 ] + 4.0f;
            }
            {
                constexpr int N  = 64;
                const int     cx = camX - N / 2;
                const int     cy = camY - N / 2;
                for( int y = 0; y < N; y++ )
                {
                    for( int x = 0; x < N; x++ )
                    {
                        store( gu->rainCeiling, y * N + x, at( cx + x, cy + y ) );
                    }
                }
                gu->rainGridOriginX = params.rainCeilingOriginX + float( cx ) * cell;
                gu->rainGridOriginY = params.rainCeilingOriginY + float( cy ) * cell;
                gu->rainGridCell    = cell;
                gu->rainGridValid   = 1;
            }
            {
                // 4x4 fine cells each: the lowest open landing spot, water if most of it is
                constexpr int N  = 32;
                constexpr int F  = 4;
                const int     cx = ( camX / F ) * F - ( N / 2 ) * F;
                const int     cy = ( camY / F ) * F - ( N / 2 ) * F;
                for( int y = 0; y < N; y++ )
                {
                    for( int x = 0; x < N; x++ )
                    {
                        int lowest = INT16_MAX, water = 0, open = 0;
                        for( int j = 0; j < F; j++ )
                        {
                            for( int i = 0; i < F; i++ )
                            {
                                const int16_t h = at( cx + x * F + i, cy + y * F + j );
                                if( h == INT16_MAX )
                                {
                                    continue;
                                }
                                open++;
                                water += h & 1;
                                lowest = std::min( lowest, int( h & ~1 ) );
                            }
                        }
                        const int16_t v = lowest == INT16_MAX
                                              ? int16_t( INT16_MAX )
                                              : int16_t( std::min( lowest, 32764 ) | ( water * 2 > open ? 1 : 0 ) );
                        store( gu->rainCeilingCoarse, y * N + x, v );
                    }
                }
                gu->rainCoarseOriginX = params.rainCeilingOriginX + float( cx ) * cell;
                gu->rainCoarseOriginY = params.rainCeilingOriginY + float( cy ) * cell;
                gu->rainCoarseCell    = cell * F;
                gu->rainCoarseValid   = 1;
            }
        }
        {
            const SkyPreset* p = weatherPreset;
            float*           f = gu->weatherFog;
            float*           r = gu->weatherRain;
            memset( f, 0, sizeof( gu->weatherFog ) );
            memset( r, 0, sizeof( gu->weatherRain ) );
            f[ 2 ]  = 1.0f;          // indoor density
            f[ 9 ]  = 100.0f;        // patch size
            f[ 11 ] = camOpen ? 1.0f : 0.0f;
            if( p )
            {
                f[ 0 ]  = std::max( p->fogGround, 0.0f );
                f[ 1 ]  = std::max( p->fogGroundHeight, 1.0f );
                f[ 2 ]  = std::max( p->fogIndoor, 0.0f );
                f[ 3 ]  = std::max( p->fogSkyLight, 0.0f );
                f[ 4 ]  = sr.skyAmbient[ 0 ];
                f[ 5 ]  = sr.skyAmbient[ 1 ];
                f[ 6 ]  = sr.skyAmbient[ 2 ];
                f[ 7 ]  = std::max( p->rainHaze, 0.0f ) * weather.rain;
                f[ 8 ]  = std::clamp( p->fogPatchiness, 0.0f, 1.0f );
                f[ 9 ]  = std::max( p->fogPatchSize, 4.0f );
                f[ 10 ] = p->fogDrift;
                const bool  ownIn = p->fogIndoorAmbient[ 0 ] >= 0.0f;
                const auto& ia    = ownIn ? p->fogIndoorAmbient : p->fogAmbient;
                const float ig    = std::max( p->fogIndoorGlow, 0.0f );
                f[ 12 ]           = std::max( ia[ 0 ], 0.0f ) * ig;
                f[ 13 ]           = std::max( ia[ 1 ], 0.0f ) * ig;
                f[ 14 ]           = std::max( ia[ 2 ], 0.0f ) * ig;
                f[ 15 ]           = 1.0f;
                r[ 0 ]  = std::clamp( p->rainWetness, 0.0f, 1.0f ) * std::min( weather.rain * 2.0f, 1.0f );
                r[ 1 ]  = float( std::clamp( int( p->rainKind + 0.5f ), 0, 2 ) ); // the kind of rain
                r[ 2 ]  = std::max( p->rainRipples, 0.0f );
                r[ 3 ]  = weather.rain;
            }
        }
        gu->skyColorSaturation = std::max( 0.0f, params.skyColorSaturation );

        switch( params.skyType )
        {
            case RG_SKY_TYPE_COLOR: {
                gu->skyType = SKY_TYPE_COLOR;
                break;
            }
            case RG_SKY_TYPE_CUBEMAP: {
                gu->skyType = SKY_TYPE_CUBEMAP;
                break;
            }
            case RG_SKY_TYPE_RASTERIZED_GEOMETRY: {
                gu->skyType = SKY_TYPE_RASTERIZED_GEOMETRY;
                break;
            }
            default: gu->skyType = SKY_TYPE_COLOR;
        }

        gu->skyCubemapIndex =
            cubemapManager->TryGetDescriptorIndex( params.pSkyCubemapTextureName );

        if( !Utils::IsAlmostZero( params.skyCubemapRotationTransform ) )
        {
            Utils::SetMatrix3ToGLSLMat4( gu->skyCubemapRotationTransform,
                                         params.skyCubemapRotationTransform );
        }

        RgFloat3D skyViewerPosition = params.skyViewerPosition;

        for( uint32_t i = 0; i < 6; i++ )
        {
            float* viewProjDst = &gu->viewProjCubemap[ 16 * i ];

            Matrix::GetCubemapViewProjMat(
                viewProjDst, i, skyViewerPosition.data, drawInfo.cameraNear, drawInfo.cameraFar );
        }
    }

    gu->debugShowFlags = devmode ? devmode->debugShowFlags : 0;

    {
        const auto& params = AccessParams< RgDrawFrameTexturesParams >( drawInfo );

        gu->normalMapStrength      = params.normalMapStrength;
        gu->emissionMapBoost       = std::max( params.emissionMapBoost, 0.0f );
        gu->emissionMaxScreenColor = std::max( params.emissionMaxScreenColor, 0.0f );
        gu->minRoughness           = std::clamp( params.minRoughness, 0.0f, 1.0f );
        gu->retroFlags             = params.retroFlags;
        gu->retroRoughness         = std::clamp( params.retroRoughness, 0.0f, 1.0f );
        gu->retroTexelNormalStrength = std::max( params.retroTexelNormalStrength, 0.0f );
        gu->retroTexelShade          = std::clamp( params.retroTexelShade, 0.0f, 1.0f );
    }

    {
        const auto& params = AccessParams< RgDrawFrameIlluminationParams >( drawInfo );

        gu->maxBounceShadowsLights     = params.maxBounceShadows;
        gu->polyLightSpotlightFactor   = std::max( 0.0f, params.polygonalLightSpotlightFactor );
        gu->indirSecondBounce          = !!params.enableSecondBounceForIndirect;
        sharcCache->FillUniform( *gu, !!params.radianceCache );
        gu->lightDirectMult   = std::max( params.directDiffuseMult, 0.0f );
        gu->lightIndirectMult = std::max( params.indirectDiffuseMult, 0.0f );
        gu->aoStrength        = std::clamp( params.aoStrength, 0.0f, 1.0f );
        gu->aoRadius          = std::max( params.aoRadius, 0.001f );
        gu->debugShowFlags |= params.debugShowFlags;
        gu->lightIndexIgnoreFPVShadows = lightManager->GetLightIndexForShaders(
            currentFrameState.GetFrameIndex(), params.lightUniqueIdIgnoreFirstPersonViewerShadows );
        gu->cellWorldSize       = std::max( params.cellWorldSize, 0.001f );
        gu->gradientMultDiffuse = std::clamp( params.directDiffuseSensitivityToChange, 0.0f, 1.0f );
        gu->gradientMultIndirect =
            std::clamp( params.indirectDiffuseSensitivityToChange, 0.0f, 1.0f );
        gu->gradientMultSpecular = std::clamp( params.specularSensitivityToChange, 0.0f, 1.0f );

        gu->hybridEnable            = !!params.hybridEnable;
        gu->hybridMaxShadowedLights = std::min< uint32_t >( params.hybridMaxShadowedLights,
                                                            HYBRID_MAX_SHADOWED_LIGHTS );
        gu->hybridIndirectSource    = params.hybridIndirectSource;
        gu->hybridAoRays            = std::min< uint32_t >( params.hybridAoRays, 16 );
        gu->hybridAmbientR          = std::max( params.hybridAmbientColor.data[ 0 ], 0.0f );
        gu->hybridAmbientG          = std::max( params.hybridAmbientColor.data[ 1 ], 0.0f );
        gu->hybridAmbientB          = std::max( params.hybridAmbientColor.data[ 2 ], 0.0f );
        gu->hybridLightmapScale     = std::max( params.hybridLightmapScale, 0.0f );
        gu->hybridUnshadowedFill    = std::clamp( params.hybridUnshadowedFill, 0.0f, 1.0f );
        gu->hybridSpecularAmbient   = std::max( params.hybridSpecularAmbient, 0.0f );
        gu->hybridShadowSamples     = std::clamp< uint32_t >( params.hybridShadowSamples, 1, 4 );
        gu->hybridLightSize         = std::max( params.hybridLightSize, 0.0f );
        gu->hybridTemporalFrames    = std::min< uint32_t >( params.hybridTemporalFrames, 32 );
        gu->hybridLightMinShare     = std::clamp( params.hybridLightMinShare, 0.0f, 0.5f );
        gu->hybridQuarterRays       = !!params.hybridQuarterRays;
        {
            const auto& il        = AccessParams< RgDrawFrameIlluminationParams >( drawInfo );
            gu->grassTranslucency = std::clamp( il.grassTranslucency, 0.0f, 4.0f );
            gu->grassActorCount   = std::min< uint32_t >( il.grassActorCount, 8 );
            gu->grassPush         = std::clamp( il.grassPush, 0.0f, 1.0f );
            for( uint32_t a = 0; a < gu->grassActorCount; a++ )
            {
                for( int c = 0; c < 4; c++ )
                {
                    gu->grassActors[ a * 4 + c ] = il.grassActors[ a ][ c ];
                }
            }
            gu->treeShadowOpacity = std::clamp( il.treeShadowOpacity, 0.0f, 1.0f );
            gu->treeShadowSpread  = std::clamp( il.treeShadowSoftness, 0.0f, 2.0f );
            gu->treeSwayAngle     = treeSway.angle;
            gu->treeSwayTime      = treeSway.time;
            gu->treeSwayTimePrev  = treeSwayPrevTime;
            gu->treeSwayDirX      = treeSway.dirX;
            gu->treeSwayDirY      = treeSway.dirY;
            gu->treeSwaySpeed     = treeSway.speed;
        }

        lightmap->FillUniform( *gu );
        FillWeatherZones( *gu );
        staticShadowMap->FillUniform( *gu, !!params.hybridEnable && !!params.hybridBakedShadows );
        {
            const auto meta = sceneMetaManager->Access( SceneMetaName() );
            gu->lightmapBakeEmission =
                meta && meta->lightmapEmission ? std::max( *meta->lightmapEmission, 0.0f ) : 0.0f;
        }
    }

    {
        const auto& params = AccessParams< RgDrawFrameBloomParams >( drawInfo );

        gu->bloomThreshold          = std::max( params.inputThreshold, 0.0f );
        gu->bloomIntensity          = std::max( params.bloomIntensity, 0.0f );
        gu->shaftIntensity          = std::max( params.lightShaftsIntensity, 0.0f );
        gu->shaftLength             = std::clamp( params.lightShaftsLength, 0.0f, 2.0f );
        gu->shaftThreshold          = std::max( params.inputThreshold, 0.0f );
        gu->skyFxClouds             = std::clamp( params.skyClouds, 0.0f, 1.0f );
        gu->skyFxCloudSpeed         = params.skyCloudSpeed;
        gu->skyFxStars              = std::max( params.skyStars, 0.0f );
        gu->skyFxGlow               = std::max( params.skyGlow, 0.0f );
        gu->bloomEmissionMultiplier = std::max( params.bloomEmissionMultiplier, 0.0f );
        gu->lensDirtIntensity       = std::max( params.lensDirtIntensity, 0.0f );
        gu->bloomSunIntensity       = std::max( params.bloomSunIntensity, 0.0f );
        gu->bloomSunThreshold       = std::max( params.bloomSunThreshold, 0.0f );
        gu->bloomVolumetricMult     = std::max( params.bloomVolumetricMult, 0.0f );
        gu->bloomLampIntensity      = std::max( params.bloomLampIntensity, 0.0f );
        gu->bloomLampThreshold      = std::max( params.bloomLampThreshold, 0.0f );
    }

    {
        const auto& params = AccessParams< RgDrawFrameReflectRefractParams >( drawInfo );

        switch( params.typeOfMediaAroundCamera )
        {
            case RG_MEDIA_TYPE_VACUUM: gu->cameraMediaType = MEDIA_TYPE_VACUUM; break;
            case RG_MEDIA_TYPE_WATER: gu->cameraMediaType = MEDIA_TYPE_WATER; break;
            case RG_MEDIA_TYPE_GLASS: gu->cameraMediaType = MEDIA_TYPE_GLASS; break;
            case RG_MEDIA_TYPE_ACID: gu->cameraMediaType = MEDIA_TYPE_ACID; break;
            default: gu->cameraMediaType = MEDIA_TYPE_VACUUM;
        }

        gu->reflectRefractMaxDepth = std::min( 16u, params.maxReflectRefractDepth );

        gu->indexOfRefractionGlass = std::max( 0.0f, params.indexOfRefractionGlass );
        gu->indexOfRefractionWater = std::max( 0.0f, params.indexOfRefractionWater );
        gu->thinMediaWidth         = std::max( 0.0f, params.thinMediaWidth );

        memcpy( gu->waterColorAndDensity, params.waterColor.data, 3 * sizeof( float ) );
        gu->waterColorAndDensity[ 3 ] = 0.0f;

        memcpy( gu->acidColorAndDensity, params.acidColor.data, 3 * sizeof( float ) );
        gu->acidColorAndDensity[ 3 ] = std::max( 0.0f, params.acidDensity );

        gu->waterWaveSpeed    = params.waterWaveSpeed;
        gu->waterWaveStrength = params.waterWaveNormalStrength;
        gu->waterTextureDerivativesMultiplier =
            std::max( 0.0f, params.waterWaveTextureDerivativesMultiplier );
        gu->waterTextureAreaScale =
            params.waterTextureAreaScale < 0.0001f ? 1.0f : params.waterTextureAreaScale;

        gu->twirlPortalNormal = !!params.portalNormalTwirl;
        gu->waterRefractionDistortion =
            params.waterRefractionDistortion <= 0.0f ? 1.0f : std::clamp( params.waterRefractionDistortion, 0.0f, 1.0f );
        gu->waterRefractionBend =
            params.waterRefractionBend < 0.0f ? 1.0f : std::clamp( params.waterRefractionBend, 0.0f, 1.0f );
    }

    gu->rayCullBackFaces  = rayCullBackFacingTriangles ? 1 : 0;
    gu->rayLength         = clamp( drawInfo.rayLength, 0.1f, float( MAX_RAY_LENGTH ) );
    gu->primaryRayMinDist = clamp( drawInfo.cameraNear, 0.001f, gu->rayLength );

    {
        gu->rayCullMaskWorld = 0;

        if( drawInfo.rayCullMaskWorld & RG_DRAW_FRAME_RAY_CULL_WORLD_0_BIT )
        {
            gu->rayCullMaskWorld |= INSTANCE_MASK_WORLD_0;
        }

        if( drawInfo.rayCullMaskWorld & RG_DRAW_FRAME_RAY_CULL_WORLD_1_BIT )
        {
            gu->rayCullMaskWorld |= INSTANCE_MASK_WORLD_1;
        }

        if( drawInfo.rayCullMaskWorld & RG_DRAW_FRAME_RAY_CULL_WORLD_2_BIT )
        {
            if( allowGeometryWithSkyFlag )
            {
                throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT,
                                   "RG_DRAW_FRAME_RAY_CULL_WORLD_2_BIT cannot be used, as "
                                   "RgInstanceCreateInfo::allowGeometryWithSkyFlag was true" );
            }

            gu->rayCullMaskWorld |= INSTANCE_MASK_WORLD_2;
        }

#if RAYCULLMASK_SKY_IS_WORLD2
        if( drawInfo.rayCullMaskWorld & RG_DRAW_FRAME_RAY_CULL_SKY_BIT )
        {
            if( !allowGeometryWithSkyFlag )
            {
                throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT,
                                   "RG_DRAW_FRAME_RAY_CULL_SKY_BIT cannot be used, as "
                                   "RgInstanceCreateInfo::allowGeometryWithSkyFlag was false" );
            }

            gu->rayCullMaskWorld |= INSTANCE_MASK_WORLD_2;
        }
#else
    #error Handle RG_DRAW_FRAME_RAY_CULL_SKY_BIT, if there is no WORLD_2
#endif


        if( allowGeometryWithSkyFlag )
        {
            gu->rayCullMaskWorld_Shadow = gu->rayCullMaskWorld & ( ~INSTANCE_MASK_WORLD_2 );
        }
        else
        {
            gu->rayCullMaskWorld_Shadow = gu->rayCullMaskWorld;
        }
    }

    gu->waterNormalTextureIndex = textureManager->GetWaterNormalTextureIndex();
    gu->dirtMaskTextureIndex    = textureManager->GetDirtMaskTextureIndex();

    gu->cameraRayConeSpreadAngle = atanf( ( 2.0f * tanf( drawInfo.fovYRadians * 0.5f ) ) /
                                          float( renderResolution.Height() ) );

    RG_SET_VEC3_A( gu->worldUpVector, sceneImportExport->GetWorldUp().data );

    {
        const auto& params = AccessParams< RgDrawFrameLightmapParams >( drawInfo );

        gu->lightmapScreenCoverage = params.lightmapScreenCoverage < 0.01f
                                         ? 0
                                         : std::clamp( params.lightmapScreenCoverage, 0.0f, 1.0f );
    }

    {
        const auto& params = AccessParams< RgDrawFrameVolumetricParams >( drawInfo );

        gu->volumeCameraNear = std::max( drawInfo.cameraNear, 0.001f );
        gu->volumeCameraFar  = std::min( drawInfo.cameraFar, params.volumetricFar );

        {
            if( params.enable )
            {
                gu->volumeEnableType =
                    params.useSimpleDepthBased ? VOLUME_ENABLE_SIMPLE : VOLUME_ENABLE_VOLUMETRIC;
            }
            else
            {
                gu->volumeEnableType = VOLUME_ENABLE_NONE;
            }
            gu->volumeScattering = params.scaterring;
            gu->volumeAsymmetry  = std::clamp( params.assymetry, -1.0f, 1.0f );

            RG_SET_VEC3_A( gu->volumeAmbient, params.ambientColor.data );
            RG_MAX_VEC3( gu->volumeAmbient, 0.0f );

            gu->illumVolumeEnable = params.useIlluminationVolume;

            if( auto uniqueId = scene->TryGetVolumetricLight(
                    AccessParams< RgDrawFrameIlluminationParams >( drawInfo ) ) )
            {
                gu->volumeLightSourceIndex = lightManager->GetLightIndexForShaders(
                    currentFrameState.GetFrameIndex(), &uniqueId.value() );
            }
            else
            {
                gu->volumeLightSourceIndex = LIGHT_INDEX_NONE;
            }

            RG_SET_VEC3_A( gu->volumeFallbackSrcColor, params.fallbackSourceColor.data );
            RG_MAX_VEC3( gu->volumeFallbackSrcColor, 0.0f );

            RG_SET_VEC3_A( gu->volumeFallbackSrcDirection, params.fallbackSourceDirection.data );

            gu->volumeFallbackSrcExists = Utils::TryNormalize( gu->volumeFallbackSrcDirection ) &&
                                          ( gu->volumeFallbackSrcColor[ 0 ] > 0.01f &&
                                            gu->volumeFallbackSrcColor[ 1 ] > 0.01f &&
                                            gu->volumeFallbackSrcColor[ 2 ] > 0.01f );

            gu->volumeLightMult = std::max( 0.0f, params.lightMultiplier );

            // the old illumination grid is the multi-light path with one sample
            gu->volumeLightSamples =
                float( std::min( std::max( params.lightSamples, params.useIlluminationVolume ? 1u : 0u ), 8u ) );
            gu->volumeNoiseAmount = std::clamp( params.noiseAmount, 0.0f, 1.0f );
            gu->volumeNoiseScale  = std::max( params.noiseScale, 0.0f );
            gu->volumeNoiseSpeed  = params.noiseSpeed;
            gu->volumeSunMult     = std::max( params.sunShaftMultiplier, 0.0f );
            // the weather's fog replaces the cvar / scenes.json values
            float windAngle = 0.4f;
            if( skyRuntime->effectiveValid )
            {
                const SkyPreset& w     = skyRuntime->effective;
                gu->volumeScattering   = std::max( w.fogDensity, 0.0f );
                gu->volumeCameraFar    = std::min( drawInfo.cameraFar, std::max( w.fogReach, 100.0f ) );
                gu->volumeAsymmetry    = std::clamp( w.fogGlow, -1.0f, 1.0f );
                gu->volumeAmbient[ 0 ] = std::max( w.fogAmbient[ 0 ], 0.0f );
                gu->volumeAmbient[ 1 ] = std::max( w.fogAmbient[ 1 ], 0.0f );
                gu->volumeAmbient[ 2 ] = std::max( w.fogAmbient[ 2 ], 0.0f );
                gu->volumeLightMult    = std::max( w.fogLight, 0.0f );
                gu->volumeSunMult      = std::max( w.fogSunShafts, 0.0f );
                gu->volumeNoiseAmount  = std::clamp( w.fogPatchiness, 0.0f, 1.0f );
                gu->volumeNoiseScale   = 1.0f / std::max( w.fogPatchSize, 4.0f );
                gu->volumeNoiseSpeed   = w.fogDrift * gu->volumeNoiseScale;
                windAngle              = w.cloudWind * 0.0174532925f;
            }
            // fog drifts with the wind; a storm drives it hard and breaks it into wisps
            {
                const float storm = weather.wind;
                // the pattern of a weather keeps its own speed while that weather fades in
                const float drive = weatherFadeStorm >= 0.0f ? weatherFadeStorm : storm;
                gu->volumeWindX = std::cos( windAngle );
                gu->volumeWindY = std::sin( windAngle );
                if( storm > 0.0f )
                {
                    gu->volumeNoiseAmount = std::max( gu->volumeNoiseAmount, 0.55f * storm );
                    if( gu->volumeNoiseScale <= 0.0f )
                    {
                        gu->volumeNoiseScale = 0.004f;
                    }
                }
                if( drive > 0.0f )
                {
                    // noise space moves at speed / scale world units a second: 60 (a breeze) .. 320 (a gale)
                    gu->volumeNoiseSpeed = std::max( std::abs( gu->volumeNoiseSpeed ),
                                                     ( 60.0f + 260.0f * drive ) * gu->volumeNoiseScale );
                }
            }

            gu->volumeAllowTintUnderwater = params.allowTintUnderwater;
            RG_SET_VEC3_A( gu->volumeUnderwaterColor, params.underwaterColor.data );
            RG_MAX_VEC3( gu->volumeUnderwaterColor, 0.0f );
        }

        if( gu->volumeEnableType != VOLUME_ENABLE_NONE )
        {
            memcpy( gu->volumeViewProj_Prev, gu->volumeViewProj, 16 * sizeof( float ) );
            memcpy( gu->volumeViewProjInv_Prev, gu->volumeViewProjInv, 16 * sizeof( float ) );

            float volumeproj[ 16 ];
            Matrix::MakeProjectionMatrix( volumeproj,
                                          aspect,
                                          drawInfo.fovYRadians,
                                          gu->volumeCameraNear,
                                          gu->volumeCameraFar );

            Matrix::Multiply( gu->volumeViewProj, gu->view, volumeproj );
            Matrix::Inverse( gu->volumeViewProjInv, gu->volumeViewProj );
        }
    }

    gu->antiFireflyEnabled = devmode ? devmode->antiFirefly : true;
}

void RTGL1::VulkanDevice::Render( VkCommandBuffer cmd, const RgDrawFrameInfo& drawInfo )
{
    // end of "Prepare for frame" label
    EndCmdLabel( cmd );


    const uint32_t frameIndex = currentFrameState.GetFrameIndex();


    sceneImportExport->TryExport( *textureManager );

    if( liveEditor )
    {
        liveEditor->SetLightmapState( { .hasLayout = lightmap && lightmap->HasLayout(),
                                        .available = lightmap && lightmap->IsAvailable(),
                                        .baking    = lightmap && lightmap->IsBaking() } );
        liveEditor->Draw( drawInfo,
                          swapchain->GetWidth(),
                          swapchain->GetHeight(),
                          currentFrameState.GetFrameIndex(),
                          currentFrameState.GetCmdBufferForMaterials( cmdManager ),
                          *scene,
                          *sceneImportExport,
                          *sceneMetaManager,
                          *textureMetaManager,
                          *textureManager,
                          *rasterizer );
    }


    bool mipLodBiasUpdated =
        worldSamplerManager->TryChangeMipLodBias( frameIndex, renderResolution.GetMipLodBias() );
    const RgFloat2D jitter = { uniform->GetData()->jitterX, uniform->GetData()->jitterY };

    textureManager->SubmitDescriptors(
        frameIndex, AccessParams< RgDrawFrameTexturesParams >( drawInfo ), mipLodBiasUpdated );
    cubemapManager->SubmitDescriptors( frameIndex );

    lightManager->SetLightstyles( AccessParams< RgDrawFrameIlluminationParams >( drawInfo ) );
    lightManager->SubmitForFrame( cmd, frameIndex );
    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_SCENE_PRE );
    g_benchmark = benchmark.get();

    {
        // moving brush entities: the vegetation on them follows
        const auto&                                       il = AccessParams< RgDrawFrameIlluminationParams >( drawInfo );
        std::vector< std::pair< uint32_t, RgTransform > > mv;
        for( uint32_t i = 0; i < std::min< uint32_t >( il.moverCount, 16 ); i++ )
        {
            RgTransform t;
            std::memcpy( &t.matrix, il.moverTransform[ i ], sizeof( t.matrix ) );
            mv.emplace_back( il.moverModel[ i ], t );
        }
        scene->SetMoverTransforms( mv );
    }

    // submit geometry and upload uniform after getting data from a scene
    scene->SubmitForFrame( cmd,
                           frameIndex,
                           uniform,
                           uniform->GetData()->rayCullMaskWorld,
                           allowGeometryWithSkyFlag,
                           drawInfo.disableRayTracedGeometry );
    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_SCENE_AS );


    framebuffers->PrepareForSize( renderResolution.GetResolutionState() );


    if( !drawInfo.disableRasterization )
    {
        rasterizer->SubmitForFrame( cmd, frameIndex );

        // draw rasterized sky to albedo before tracing primary rays
        if( uniform->GetData()->skyType == RG_SKY_TYPE_RASTERIZED_GEOMETRY )
        {
            rasterizer->DrawSkyToCubemap( cmd, frameIndex, *textureManager, *uniform );
            rasterizer->DrawSkyToAlbedo(
                cmd,
                frameIndex,
                *textureManager,
                uniform->GetData()->view,
                AccessParams< RgDrawFrameSkyParams >( drawInfo ).skyViewerPosition,
                uniform->GetData()->projection,
                jitter,
                renderResolution );
        }
    }


    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_SCENE_END );
    {
        lightGrid->Build( cmd, frameIndex, uniform, blueNoise, lightManager );

        decalManager->SubmitForFrame( cmd, frameIndex );
        portalList->SubmitForFrame( cmd, frameIndex );

        float volumetricMaxHistoryLen =
            AccessParams< RgDrawFrameRenderResolutionParams >( drawInfo ).resetUpscalerHistory
                ? 0
                : AccessParams< RgDrawFrameVolumetricParams >( drawInfo ).maxHistoryLength;

        const auto params = pathTracer->Bind( cmd,
                                              frameIndex,
                                              renderResolution.Width(),
                                              renderResolution.Height(),
                                              *scene,
                                              *uniform,
                                              *textureManager,
                                              framebuffers,
                                              restirBuffers,
                                              *blueNoise,
                                              *lightManager,
                                              *cubemapManager,
                                              *rasterizer->GetRenderCubemap(),
                                              *portalList,
                                              *volumetric,
                                              *lightmap,
                                              *staticShadowMap );

        pathTracer->TracePrimaryRays( params );

        // draw decals on top of primary surface
        decalManager->Draw( cmd, frameIndex, uniform, framebuffers, textureManager );
        benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_PRIMARY_END );

        if( uniform->GetData()->reflectRefractMaxDepth > 0 )
        {
            pathTracer->TraceReflectionRefractionRays( params );
        }
        benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_REFL_END );

        lightManager->BarrierLightGrid( cmd, frameIndex );

        if( lightmapBakeThisFrame )
        {
            // after the light grid: the bake samples lights through it
            pathTracer->TraceLightmapBake( params, lightmap->GetWidth(), lightmap->GetBakeLaunchHeight() );
            lightmap->BarrierAfterBake( cmd );
        }

        const bool hybrid = uniform->GetData()->hybridEnable != 0;
        if( hybrid )
        {
            if( shadowBakeJobCount > 0 )
            {
                pathTracer->TraceShadowBake( params, SHADOW_MAP_TILE_SIZE, shadowBakeJobCount );
                staticShadowMap->BarrierAfterBake( cmd );
            }
            staticShadowMap->BuildLightTiles( cmd, frameIndex, *framebuffers, *uniform, *lightManager );
            // noise-free direct + cheap indirect, no reservoirs, no denoiser
            pathTracer->TraceDirectllumination( params );
            benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_DIRECT_END );
            pathTracer->TraceVolumetric( params );
            benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_VOLUME_END );
            hybridComposite->Composite( cmd, frameIndex, uniform );
            nrdUsedPrevFrame = false;
        }
        else
        {
        pathTracer->CalculateInitialReservoirs( params );
        pathTracer->TraceDirectllumination( params );
        benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_DIRECT_END );
        if( uniform->GetData()->sharcEnabled )
        {
            sharcCache->PrepareForUpdate( cmd );
            pathTracer->TraceSharcUpdate( params );
            sharcCache->Resolve( cmd, frameIndex, *uniform );
        }
        pathTracer->TraceIndirectllumination( params );
        pathTracer->TraceVolumetric( params );
        benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_VOLUME_END );

        pathTracer->CalculateGradientsSamples( params );
        const bool useNrd =
            AccessParams< RgDrawFrameDenoiserParams >( drawInfo ).denoiser == RG_DENOISER_NRD_RELAX &&
            nrdDenoiser->IsAvailable();
        if( useNrd )
        {
            nrdDenoiser->Denoise(
                cmd,
                frameIndex,
                uniform,
                renderResolution.GetResolutionState(),
                NrdDenoiser::DenoiseInfo{
                    // NRD history is stale if SVGF ran in between
                    .resetHistory = !nrdUsedPrevFrame ||
                                    !!AccessParams< RgDrawFrameRenderResolutionParams >( drawInfo )
                                          .resetUpscalerHistory,
                    .timeDeltaMs = float( std::max( currentFrameTime - previousFrameTime, 0.0 ) * 1000.0 ),
                } );
        }
        if( !useNrd || !nrdDenoiser->IsAvailable() )
        {
            denoiser->Denoise( cmd, frameIndex, uniform );
        }
        nrdUsedPrevFrame = useNrd && nrdDenoiser->IsAvailable();
        }
        volumetric->ProcessScattering(
            cmd, frameIndex, *uniform, *blueNoise, *framebuffers, volumetricMaxHistoryLen );
        tonemapping->CalculateExposure( cmd, frameIndex, uniform );
    }

    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_COMPOSITE_END );
    imageComposition->PrepareForRaster( cmd, frameIndex, uniform.get() );
    firePass->Draw( cmd, frameIndex, *uniform, *tonemapping );
    volumetric->BarrierToReadIllumination( cmd, frameIndex );

    if( !drawInfo.disableRasterization )
    {
        // draw rasterized geometry into the final image
        rasterizer->DrawToFinalImage( cmd,
                                      frameIndex,
                                      *textureManager,
                                      *uniform,
                                      *tonemapping,
                                      *volumetric,
                                      uniform->GetData()->view,
                                      uniform->GetData()->projection,
                                      jitter,
                                      renderResolution,
                                      AccessParams< RgDrawFrameInteractionOutlineParams >( drawInfo ),
                                      drawInfo.cameraNear,
                                      drawInfo.cameraFar );
    }

    imageComposition->Finalize( cmd,
                                frameIndex,
                                *uniform,
                                *tonemapping,
                                AccessParams< RgDrawFrameTonemappingParams >( drawInfo ) );


    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_LIGHTING_END );

    const auto& bloomParams = AccessParams< RgDrawFrameBloomParams >( drawInfo );
    bool        enableBloom = bloomParams.bloomIntensity > 0.0f ||
                       bloomParams.bloomSunIntensity > 0.0f ||
                       bloomParams.bloomLampIntensity > 0.0f;
    if( enableBloom )
    {
        bloom->Prepare( cmd, frameIndex, *uniform, *tonemapping );
    }


    FramebufferImageIndex accum = FramebufferImageIndex::FB_IMAGE_INDEX_FINAL;
    {
        const auto& params = AccessParams< RgDrawFrameRenderResolutionParams >( drawInfo );
        double      timeDelta = std::max< double >( currentFrameTime - previousFrameTime, 0.0001 );

        // upscale finalized image
        if( renderResolution.IsNvDlssEnabled() )
        {
            accum = nvDlss->Apply( cmd,
                                   frameIndex,
                                   framebuffers,
                                   renderResolution,
                                   jitter,
                                   timeDelta,
                                   params.resetUpscalerHistory );
        }
        else if( renderResolution.IsAmdFsrEnabled() )
        {
            accum = amdFsr->Apply( cmd,
                                    frameIndex,
                                    framebuffers,
                                    renderResolution,
                                    jitter,
                                    timeDelta,
                                    drawInfo.cameraNear,
                                    drawInfo.cameraFar,
                                    drawInfo.fovYRadians,
                                    params.resetUpscalerHistory );
        }

        accum = framebuffers->BlitForEffects(
            cmd, frameIndex, accum, renderResolution.GetBlitFilter(), params.pPixelizedRenderSize );
    }
    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_UPSCALE_END );


    const CommonnlyUsedEffectArguments args = { cmd,
                                                frameIndex,
                                                framebuffers,
                                                uniform,
                                                renderResolution.UpscaledWidth(),
                                                renderResolution.UpscaledHeight(),
                                                float( currentFrameTime ) };
    {
        if( renderResolution.IsDedicatedSharpeningEnabled() )
        {
            accum = sharpening->Apply( cmd,
                                       frameIndex,
                                       framebuffers,
                                       renderResolution.UpscaledWidth(),
                                       renderResolution.UpscaledHeight(),
                                       accum,
                                       renderResolution.GetSharpeningTechnique(),
                                       renderResolution.GetSharpeningIntensity() );
        }
        if( enableBloom )
        {
            accum = bloom->Apply( cmd,
                                  frameIndex,
                                  *uniform,
                                  *textureManager,
                                  renderResolution.UpscaledWidth(),
                                  renderResolution.UpscaledHeight(),
                                  accum );
        }

        const auto& postef = AccessParams< RgDrawFramePostEffectsParams >( drawInfo );
        const SceneMeta scenePost =
            sceneMetaManager->Access( SceneMetaName() ).value_or( SceneMeta{} );

        if( effectDepthOfField->Setup( args, scenePost ) )
        {
            accum = effectDepthOfField->Apply( args, accum );
        }

        // the storm's rain (sky preset): needs the rain grid, else it would fall indoors
        {
            float length = 1.0f, bright = 1.0f, splashes = 1.0f;
            int   kind = 0;
            if( skyRuntime->effectiveValid )
            {
                const auto& p = skyRuntime->effective;
                length        = p.rainLength;
                bright        = p.rainBrightness;
                splashes      = p.rainSplashes;
                kind          = std::clamp( int( p.rainKind + 0.5f ), 0, 2 );
            }
            // how fast drops fall (units / s): a downpour's big drops ~9 m/s, rain ~6.5, drizzle ~2
            // rain falls straight down (no wind lean/gust drift)
            const float fall = kind == 0 ? 360.0f : ( kind == 1 ? 260.0f : 75.0f );
            const float rain = uniform->GetData()->rainGridValid ? weather.rain : 0.0f;
            if( effectRain->Setup( args, rain, length, bright, 0.0f, 0.0f, splashes, float( kind ), fall ) )
            {
                accum = effectRain->Apply( args, accum );
            }
        }

        if( effectTeleport->Setup( args, postef.pTeleport ) )
        {
            accum = effectTeleport->Apply( args, accum );
        }
        if( effectColorTint->Setup( args, postef.pColorTint ) )
        {
            accum = effectColorTint->Apply( args, accum );
        }
        if( effectInverseBW->Setup( args, postef.pInverseBlackAndWhite ) )
        {
            accum = effectInverseBW->Apply( args, accum );
        }
        if( effectHueShift->Setup( args, postef.pHueShift ) )
        {
            accum = effectHueShift->Apply( args, accum );
        }
        RgPostEffectChromaticAberration chromaticAberrationOverride{};
        const RgPostEffectChromaticAberration* chromaticAberration =
            postef.pChromaticAberration;
        if( scenePost.chromaticAberrationIntensity )
        {
			const float requestedIntensity = chromaticAberration && chromaticAberration->isActive
				? std::clamp( chromaticAberration->intensity, 0.0f, 2.0f ) : 0.0f;
			const float sceneIntensity = std::clamp(
				*scenePost.chromaticAberrationIntensity, 0.0f, 2.0f );
			const float effectiveIntensity = std::max( sceneIntensity, requestedIntensity );
            chromaticAberrationOverride = {
				.isActive = effectiveIntensity > 0.0f,
                .transitionDurationIn = 0.0f,
                .transitionDurationOut = 0.0f,
				.intensity = effectiveIntensity,
            };
            chromaticAberration = &chromaticAberrationOverride;
        }
        if( effectChromaticAberration->Setup( args, chromaticAberration ) )
        {
            accum = effectChromaticAberration->Apply( args, accum );
        }
        if( effectDistortedSides->Setup( args, postef.pDistortedSides ) )
        {
            accum = effectDistortedSides->Apply( args, accum );
        }
        if( effectWaves->Setup( args, postef.pWaves ) )
        {
            accum = effectWaves->Apply( args, accum );
        }
        const auto& look = AccessParams< RgDrawFrameTonemappingParams >( drawInfo ).look;
        if( !look.enable && effectFilmLook->Setup( args, scenePost ) )
        {
            accum = effectFilmLook->Apply( args, accum );
        }
        if( effectRetroLook->Setup( args, look ) )
        {
            accum = effectRetroLook->Apply( args, accum );
        }
        // blood and body states, then the tape signal over everything in the picture
        if( effectHorror->Setup( args, postef.pHorror ) )
        {
            accum = effectHorror->Apply( args, accum );
        }
        if( effectVhsScene->Setup( args, postef.pVhsScene ) )
        {
            accum = effectVhsScene->Apply( args, accum );
        }
    }

    // frame generation interpolates the scene without HUD / UI
    if( frameGeneration->IsActive() )
    {
        framebuffers->BarrierOne( cmd, frameIndex, accum, RTGL1::Framebuffers::BarrierType::Storage );
        auto [ img, view, fmt, sz ] =
            framebuffers->GetImageHandles( accum, frameIndex, renderResolution.GetResolutionState() );
        frameGeneration->CopyHudless( cmd, img, sz );
    }
    bool fgSkip = drawInfo.presentPrevFrame;

    // draw geometry such as HUD into an upscaled framebuf
    if( !drawInfo.disableRasterization )
    {
        framebuffers->BarrierOne( cmd, frameIndex, accum, RTGL1::Framebuffers::BarrierType::Storage );

		rasterizer->DrawToSwapchain( cmd,
                                     frameIndex,
                                     accum,
                                     *textureManager,
                                     uniform->GetData()->view,
                                     uniform->GetData()->projection,
								 renderResolution.UpscaledWidth(),
								 renderResolution.UpscaledHeight(),
								 false );
	}

	// Unlike ordinary scene post effects, menu blur includes rasterized HUD and
	// obscured MainUI geometry. The active menu/window is collected separately
	// and composited after this proper two-pass Gaussian.
	{
		const auto& postef = AccessParams< RgDrawFramePostEffectsParams >( drawInfo );
		if( effectRadialBlur->Setup( args, postef.pRadialBlur ) )
		{
			fgSkip = true;
			accum = effectRadialBlur->Apply( args, accum );
		}
		// the menus' own channel: over the blurred game, under the menu windows
		if( effectVhsMenu->Setup( args, postef.pVhsMenu ) )
		{
			fgSkip = true;
			accum = effectVhsMenu->Apply( args, accum );
		}
	}

	if( !drawInfo.disableRasterization )
	{
		framebuffers->BarrierOne( cmd, frameIndex, accum, RTGL1::Framebuffers::BarrierType::Storage );
		rasterizer->DrawToSwapchain( cmd,
			frameIndex,
			accum,
			*textureManager,
			uniform->GetData()->view,
			uniform->GetData()->projection,
			renderResolution.UpscaledWidth(),
			renderResolution.UpscaledHeight(),
			true );
	}

    // post-effect that work on swapchain geometry too
    {
        const auto& postef = AccessParams< RgDrawFramePostEffectsParams >( drawInfo );

        if( effectWipe->Setup( args, postef.pWipe, swapchain, frameId ) )
        {
            fgSkip = true;
            accum = effectWipe->Apply( args, blueNoise, accum );
        }
        if( postef.pCRT != nullptr && postef.pCRT->isActive )
        {
            fgSkip = true;
            effectCrtDemodulateEncode->Setup( args );
            accum = effectCrtDemodulateEncode->Apply( args, accum );

            effectCrtDecode->Setup( args );
            accum = effectCrtDecode->Apply( args, accum );
        }
    }

    benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_POST_END );
    if( !drawInfo.presentPrevFrame )
    {
        framebuffers->BarrierOne( cmd, frameIndex, accum );
        auto [ img, view, fmt, sz ] =
            framebuffers->GetImageHandles( accum, frameIndex, renderResolution.GetResolutionState() );
        benchmark->TryCapture( cmd, frameIndex, img, fmt, sz.width, sz.height );
    }

    if( frameGeneration->IsActive() )
    {
        const auto& fgParams  = AccessParams< RgDrawFrameFrameGenerationParams >( drawInfo );
        const auto& resParams = AccessParams< RgDrawFrameRenderResolutionParams >( drawInfo );
        const double dt       = std::max< double >( currentFrameTime - previousFrameTime, 0.0001 );

        frameGeneration->Prepare( cmd,
                                  frameIndex,
                                  framebuffers,
                                  renderResolution.GetResolutionState(),
                                  FrameGeneration::PrepareInfo{
                                      .enableGeneration = !fgSkip && !fgParams.skipGeneration,
                                      .reset            = !!resParams.resetUpscalerHistory,
                                      .jitter           = jitter,
                                      .timeDeltaMs      = float( dt * 1000.0 ),
                                      .cameraNear       = drawInfo.cameraNear,
                                      .cameraFar        = drawInfo.cameraFar,
                                      .fovYRadians      = drawInfo.fovYRadians,
                                      .invView          = uniform->GetData()->invView,
                                  } );
    }

    // blit result image to present on a surface
    framebuffers->PresentToSwapchain(
        cmd, frameIndex, swapchain, accum, VK_FILTER_NEAREST, drawInfo.presentPrevFrame );

    if( debugWindows )
    {
        debugWindows->SubmitForFrame( cmd, frameIndex );
    }
}

void RTGL1::VulkanDevice::EditorSetEnabled( bool enabled )
{
    if( liveEditor )
    {
        liveEditor->SetEnabled( enabled, *scene, *sceneImportExport );
    }
}

void RTGL1::VulkanDevice::EditorSetMode( RgEditorMode mode )
{
    if( liveEditor )
    {
        liveEditor->SetMode( mode, *scene, *sceneImportExport );
    }
}

void RTGL1::VulkanDevice::EditorSetCvarHost( const RgEditorCvarHost* host )
{
    if( liveEditor )
    {
        liveEditor->SetCvarHost( host );
    }
}

bool RTGL1::VulkanDevice::EditorSubmitInput( const RgEditorInputEvent* event )
{
    if( !liveEditor || !event )
    {
        return false;
    }
    return liveEditor->SubmitInput( *event, *scene );
}

std::string_view RTGL1::VulkanDevice::SceneMetaName() const
{
    const std::string_view name = sceneImportExport->GetImportMapName(), like = sceneImportExport->GetLookLikeMap();
    return like.empty() || sceneMetaManager->AccessConfig( name, true ) ? name : like;
}

void RTGL1::VulkanDevice::ProvideMapGeometry( const char*                pMapName,
                                              const char*                pLookLikeMap,
                                              const char*                pPlants,
                                              uint32_t                   bakeKey,
                                              const RgMeshInfo*          pMesh,
                                              const RgMeshPrimitiveInfo* pPrimitives,
                                              uint32_t                   primitiveCount )
{
    if( Utils::IsCstrEmpty( pMapName ) || !pMesh || Utils::IsCstrEmpty( pMesh->pMeshName ) ||
        ( primitiveCount > 0 && !pPrimitives ) )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    auto geometry = std::make_unique< MapGeometry >( MapGeometry{
        .mapName        = pMapName,
        .lookLikeMap    = Utils::SafeCstr( pLookLikeMap ),
        .plants         = Utils::SafeCstr( pPlants ),
        .bakeKey        = bakeKey,
        .contentHash    = 0,
        .meshName       = pMesh->pMeshName,
        .uniqueObjectID = pMesh->uniqueObjectID,
        .transform      = pMesh->transform,
    } );
    for( const RgMeshPrimitiveInfo& p : std::span( pPrimitives, primitiveCount ) )
    {
        geometry->primitives.push_back( MapGeometry::Primitive{
            .name        = Utils::SafeCstr( p.pPrimitiveNameInMesh ),
            .textureName = Utils::SafeCstr( p.pTextureName ),
            .index       = p.primitiveIndexInMesh,
            .flags       = p.flags,
            .color       = p.color,
            .emissive    = p.emissive,
            .vertices    = { p.pVertices, p.pVertices + p.vertexCount },
            .indices     = { p.pIndices, p.pIndices + p.indexCount },
            .textures    = {},
        } );
    }
    {
        uint64_t   hash = 14695981039346656037ull;
        const auto add  = [ &hash ]( const void* data, size_t size ) {
            hash = ( hash ^ std::hash< std::string_view >{}( { static_cast< const char* >( data ), size } ) ) *
                   1099511628211ull;
        };
        add( &geometry->transform, sizeof( geometry->transform ) );
        for( const MapGeometry::Primitive& p : geometry->primitives )
        {
            add( p.name.data(), p.name.size() );
            add( p.textureName.data(), p.textureName.size() );
            const uint32_t numbers[] = { p.index, p.flags, p.color, std::bit_cast< uint32_t >( p.emissive ) };
            add( numbers, sizeof( numbers ) );
            add( p.vertices.data(), p.vertices.size() * sizeof( p.vertices[ 0 ] ) );
            add( p.indices.data(), p.indices.size() * sizeof( p.indices[ 0 ] ) );
        }
        geometry->contentHash = hash;
    }
    sceneImportExport->SetMapGeometry( std::move( geometry ) );
}

void RTGL1::VulkanDevice::ProvideFire( const RgFireInfo* pInfo )
{
    if( pInfo == nullptr || ( pInfo->cellCount > 0 && pInfo->pCells == nullptr ) )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }
    firePass->Provide( *pInfo );
}

void RTGL1::VulkanDevice::GetGeometryCounts( RgGeometryCounts* counts ) const
{
    if( counts )
    {
        *counts = scene ? scene->GetASManager()->GetGeometryCounts( currentFrameState.GetFrameIndex() )
                        : RgGeometryCounts{};
    }
}

void RTGL1::VulkanDevice::GetWeather( RgWeatherState* state ) const
{
    if( !state )
    {
        return;
    }
    state->rain           = weather.rain;
    state->stormWind      = weather.wind;
    state->flash          = weather.flash;
    state->strikeCount    = weather.strikes;
    state->strikeDistance = weather.distance;
    state->strikeAge      = float( currentFrameTime - weather.strikeStart );
    state->rainKind       = uint32_t( std::clamp( int( skyRuntime->rainKind + 0.5f ), 0, 2 ) );
}

void RTGL1::VulkanDevice::EditorGetStatus( RgEditorStatus* status ) const
{
    if( !status )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Editor status is null" );
    }
    if( liveEditor )
    {
        liveEditor->GetStatus( *status );
    }
    else
    {
        *status = {};
    }
}

void RTGL1::VulkanDevice::EditorRetrySave()
{
    if( liveEditor )
    {
        liveEditor->RetrySave();
    }
}

void RTGL1::VulkanDevice::BenchmarkBegin( const char* pLabel )
{
    benchmark->Begin( Utils::SafeCstr( pLabel ) );
    benchFgPresents = frameGeneration->GetPresentCount();
    benchFrameId    = frameId;
}

void RTGL1::VulkanDevice::BenchmarkEnd( const char* pCsvPath,
                                        const char* pMapName,
                                        const char* pConfig )
{
    if( Utils::IsCstrEmpty( pCsvPath ) )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Benchmark CSV path is empty" );
    }
    benchmark->End( pCsvPath, Utils::SafeCstr( pMapName ), Utils::SafeCstr( pConfig ) );

    if( frameGeneration->IsActive() )
    {
        const uint64_t presents = frameGeneration->GetPresentCount() - benchFgPresents;
        const uint64_t frames   = frameId - benchFrameId;
        debug::Info( "Benchmark: frame generation presented {} frames for {} rendered ({:.2f}x)",
                     presents,
                     frames,
                     frames ? double( presents ) / double( frames ) : 0.0 );
    }
}

void RTGL1::VulkanDevice::RequestCapture( const char* pPngPath )
{
    if( Utils::IsCstrEmpty( pPngPath ) )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Capture path is empty" );
    }
    benchmark->RequestCapture( pPngPath );
}

const char* RTGL1::VulkanDevice::GetUpscalerName() const
{
    return amdFsr ? amdFsr->GetProviderName() : "";
}

const char* RTGL1::VulkanDevice::GetFrameGenerationName() const
{
    return frameGeneration && frameGeneration->IsActive() ? frameGeneration->GetProviderName() : "";
}

void RTGL1::VulkanDevice::EndFrame( VkCommandBuffer cmd )
{
    uint32_t frameIndex     = currentFrameState.GetFrameIndex();
    uint32_t swapchainCount = debugWindows && !debugWindows->IsMinimized() ? 2 : 1;

    VkSwapchainKHR swapchains[] = {
        swapchain->GetHandle(),
        debugWindows ? debugWindows->GetSwapchainHandle() : VK_NULL_HANDLE,
    };
    uint32_t swapchainIndices[] = {
        swapchain->GetCurrentImageIndex(),
        debugWindows ? debugWindows->GetSwapchainCurrentImageIndex() : 0,
    };
    VkSemaphore semaphoresToWait[] = {
        currentFrameState.GetSemaphoreForWaitAndRemove(),
        debugWindows ? debugWindows->GetSwapchainImageAvailableSemaphore( frameIndex )
                     : VK_NULL_HANDLE,
    };
    VkPipelineStageFlags stagesToWait[] = {
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
    };
    VkResult results[ 2 ] = {};

    // submit command buffer, but wait until presentation engine has completed using image
    cmdManager->Submit( cmd,
                        semaphoresToWait,
                        stagesToWait,
                        swapchainCount,
                        renderFinishedSemaphores[ frameIndex ],
                        frameFences[ frameIndex ] );

    // present to surfaces after finishing the rendering
    VkPresentInfoKHR presentInfo = {
        .sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores    = &renderFinishedSemaphores[ frameIndex ],
        .swapchainCount     = swapchainCount,
        .pSwapchains        = swapchains,
        .pImageIndices      = swapchainIndices,
        .pResults           = results,
    };

    // the frame generation proxy is only used without debug windows, see DrawFrame
    assert( !swapchain->IsFrameGenerationProxy() || swapchainCount == 1 );
    VkResult r = swapchain->Present( queues->GetGraphics(), &presentInfo );

    swapchain->OnQueuePresent( results[ 0 ] );
    if( debugWindows )
    {
        debugWindows->OnQueuePresent( results[ 1 ] );
    }

    frameId++;
}



// Interface implementation



void RTGL1::VulkanDevice::StartFrame( const RgStartFrameInfo* pInfo )
{
    if( currentFrameState.WasFrameStarted() )
    {
        throw RgException( RG_RESULT_FRAME_WASNT_ENDED );
    }

    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    VkCommandBuffer newFrameCmd = BeginFrame( *pInfo );
    currentFrameState.OnBeginFrame( newFrameCmd );
}

void RTGL1::VulkanDevice::DrawFrame( const RgDrawFrameInfo* pOriginalInfo )
{
    if( !currentFrameState.WasFrameStarted() )
    {
        throw RgException( RG_RESULT_FRAME_WASNT_STARTED );
    }

    if( pOriginalInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    DrawFrameInfoCopy modifiedCopy( *pOriginalInfo );
    {
        sceneMetaManager->Modify(
            SceneMetaName(),
            *AccessParamsForWrite< RgDrawFrameVolumetricParams >( modifiedCopy.info ),
            *AccessParamsForWrite< RgDrawFrameSkyParams >( modifiedCopy.info ),
            *AccessParamsForWrite< RgDrawFrameTonemappingParams >( modifiedCopy.info ),
            *AccessParamsForWrite< RgDrawFrameBloomParams >( modifiedCopy.info ) );

        Dev_Override( modifiedCopy );
    }
    const RgDrawFrameInfo& info = modifiedCopy.info;


    VkCommandBuffer cmd = currentFrameState.GetCmdBuffer();

    previousFrameTime = currentFrameTime;
    currentFrameTime  = info.currentTime;

    renderResolution.Setup( AccessParams< RgDrawFrameRenderResolutionParams >( info ),
                            swapchain->GetWidth(),
                            swapchain->GetHeight(),
                            nvDlss );

    if( observer )
    {
        observer->RecheckFiles();
    }

    if( renderResolution.Width() > 0 && renderResolution.Height() > 0 )
    {
        {
            const auto& illum     = AccessParams< RgDrawFrameIlluminationParams >( info );
            if( scene->GetGroundGridGeneration() != groundGridGeneration )
            {
                groundGridGeneration = scene->GetGroundGridGeneration();
                lightmap->SetGroundGrid( scene->GetGroundGrid(), illum.groundBlendWidth );
            }
            lightmap->SetGroundBlendWidth( std::max( illum.groundBlendWidth, 0.0f ),
                                           std::max( illum.groundDitherCell, 0.0f ) );
            lightmapBakeThisFrame = lightmap->PrepareForFrame( scene->GetLightmapLayout(),
                                                               scene->GetLightmapGeneration(),
                                                               // starts a frame later if lamps are missing in this one
                                                               illum.lightmapBake && !lightManager->IsLeavingOut(),
                                                               illum.lightmapBakeSamples,
                                                               illum.hybridEnable && illum.hybridIndirectSource ==
                                                                   HYBRID_INDIRECT_BAKED );
            lightmap->SetBakeZones( skyRuntime->zonesCount ? uint32_t( skyRuntime->zones.file.zones.size() ) : 1 );
            lightManager->SetLeaveOut( illum.hybridEnable &&
                                       illum.hybridIndirectSource == HYBRID_INDIRECT_BAKED &&
                                       lightmap->IsAvailable() && !lightmap->IsBaking() &&
                                       !illum.lightmapBake );
            shadowBakeJobCount = staticShadowMap->PrepareForFrame(
                cmd,
                currentFrameState.GetFrameIndex(),
                *scene,
                *lightManager,
                sceneImportExport->GetImportMapName(),
                renderResolution.Width(),
                renderResolution.Height(),
                !!illum.hybridEnable,
                !!illum.hybridBakedShadows );
            // a storm: harder, faster, gustier wind (the sky preset's stormWind)
            const float storm = weather.wind;
            // slow surges so the storm comes in waves rather than as a steady blow
            const float t     = float( currentFrameTime );
            const float surge = 0.75f + 0.25f * std::sin( t * 0.37f ) * std::sin( t * 0.23f + 1.3f ) +
                                0.15f * std::sin( t * 1.1f + 0.4f );
            const float windK = 1.0f + storm * 3.0f * surge;
            scene->SetWind( float( currentFrameTime ),
                            std::max( illum.grassWindStrength, storm > 0.0f ? 0.6f * storm : 0.0f ) * windK,
                            illum.grassWindSpeed * grassClock.Factor( currentFrameTime, 1.0f + storm * 1.2f, weatherFade.jumped ),
                            illum.grassWindDirection,
                            std::clamp( std::max( illum.grassWindGust, storm * 0.9f ), 0.0f, 1.0f ) );
            {
                const float dir     = illum.grassWindDirection * 0.0174532925f;
                treeSwayPrevTime    = treeSway.time;
                treeSway            = TreeSway{
                               .angle = std::clamp( std::max( illum.treeSway, storm * 1.5f ) * ( 1.0f + storm * 2.5f * surge ), 0.0f, 12.0f ) * 0.0174532925f,
                               .time  = float( currentFrameTime ),
                               .dirX  = std::cos( dir ),
                               .dirY  = std::sin( dir ),
                               .speed = std::max( illum.grassWindSpeed, 0.0f ) * treeClock.Factor( currentFrameTime, 1.0f + storm * 1.5f, weatherFade.jumped ),
                };
                scene->SetTreeSway( treeSway );
            }
        }
        FillUniform( uniform->GetData(), info );
        Dev_Draw();
        Render( cmd, info );
    }

    EndFrame( cmd );
    currentFrameState.OnEndFrame();

    if( lightmapBakeThisFrame )
    {
        lightmap->OnFrameEnd();
        lightmapBakeThisFrame = false;
    }

    // process in next frame
    vsync = info.vsync;
    frameGeneration->SetRequested(
        AccessParams< RgDrawFrameFrameGenerationParams >( info ).enable && !debugWindows );
}

namespace RTGL1
{
namespace
{
    bool IsRasterized( const RgMeshInfo& mesh, const RgMeshPrimitiveInfo& primitive )
    {
        if( primitive.flags & RG_MESH_PRIMITIVE_SKY )
        {
            return true;
        }

        if( !( primitive.flags & RG_MESH_PRIMITIVE_GLASS ) &&
            !( primitive.flags & RG_MESH_PRIMITIVE_WATER ) &&
            !( primitive.flags & RG_MESH_PRIMITIVE_ACID ) )
        {
            if( primitive.flags & RG_MESH_PRIMITIVE_TRANSLUCENT )
            {
                return true;
            }

            if( Utils::UnpackAlphaFromPacked32( primitive.color ) <
                MESH_TRANSLUCENT_ALPHA_THRESHOLD )
            {
                return true;
            }
        }

        return false;
    }
}
}

bool RTGL1::VulkanDevice::IsStaticMeshLoaded( const char* pMeshName ) const
{
    return scene && scene->IsStaticMeshLoaded( pMeshName ) &&
           sceneImportExport && sceneImportExport->TryGetExporter() == nullptr &&
           !( devmode && devmode->primitivesTableMode != Devmode::DebugPrimMode::None );
}

void RTGL1::VulkanDevice::UploadMeshPrimitive( const RgMeshInfo*          pMesh,
                                               const RgMeshPrimitiveInfo* pPrimitive )
{
    if( pMesh == nullptr || pPrimitive == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    if( pPrimitive->vertexCount == 0 || pPrimitive->pVertices == nullptr )
    {
        return;
    }
    Dev_TryBreak( pPrimitive->pTextureName, false );


    // copy to modify
    RgMeshPrimitiveInfo prim       = *pPrimitive;
    RgEditorInfo        primEditor = prim.pEditorInfo ? *prim.pEditorInfo : RgEditorInfo{};
    prim.pEditorInfo               = &primEditor;
    if( !textureMetaManager->Modify( prim, primEditor, false ) )
    {
        return;
    }
    if( scene->IsHiddenTexture( prim.pTextureName ) )
    {
        static bool logged = false;
        if( !logged )
        {
            logged = true;
            debug::Info( "Hidden texture primitive (dynamic): {}", Utils::SafeCstr( prim.pTextureName ) );
        }
        return;
    }


    if( primEditor.attachedLightExists )
    {
        primEditor.attachedLight.intensity = Utils::IntensityFromNonMetric(
            primEditor.attachedLight.intensity, sceneImportExport->GetWorldScale() );
    }


    if( IsRasterized( *pMesh, prim ) )
    {
        rasterizer->Upload( currentFrameState.GetFrameIndex(),
                            prim.flags & RG_MESH_PRIMITIVE_SKY ? GeometryRasterType::SKY
                                                               : GeometryRasterType::WORLD,
                            pMesh->transform,
                            prim,
                            nullptr,
                            nullptr );

        if( devmode && devmode->primitivesTableMode == Devmode::DebugPrimMode::Rasterized )
        {
            devmode->primitivesTable.push_back( Devmode::DebugPrim{
                .result         = UploadResult::Dynamic,
                .callIndex      = uint32_t( devmode->primitivesTable.size() ),
                .objectId       = pMesh->uniqueObjectID,
                .meshName       = Utils::SafeCstr( pMesh->pMeshName ),
                .primitiveIndex = prim.primitiveIndexInMesh,
                .primitiveName  = Utils::SafeCstr( prim.pPrimitiveNameInMesh ),
                .textureName    = Utils::SafeCstr( prim.pTextureName ),
            } );
        }
    }
    else
    {
        UploadResult r = scene->UploadPrimitive(
            currentFrameState.GetFrameIndex(), *pMesh, prim, *textureManager, false );

        if( devmode && devmode->primitivesTableMode == Devmode::DebugPrimMode::RayTraced )
        {
            devmode->primitivesTable.push_back( Devmode::DebugPrim{
                .result         = r,
                .callIndex      = uint32_t( devmode->primitivesTable.size() ),
                .objectId       = pMesh->uniqueObjectID,
                .meshName       = Utils::SafeCstr( pMesh->pMeshName ),
                .primitiveIndex = prim.primitiveIndexInMesh,
                .primitiveName  = Utils::SafeCstr( prim.pPrimitiveNameInMesh ),
                .textureName    = Utils::SafeCstr( prim.pTextureName ),
            } );
        }

        if( auto e = sceneImportExport->TryGetExporter() )
        {
            if( r == UploadResult::ExportableDynamic || r == UploadResult::ExportableStatic )
            {
                e->AddPrimitive( *pMesh, prim );
            }

            // SHIPPING_HACK: add lights even for non-exportable geometry
            e->AddPrimitiveLights( *pMesh, prim );
        }


        if( prim.pEditorInfo && prim.pEditorInfo->attachedLightExists )
        {
            if( prim.pEditorInfo->attachedLightEvenOnDynamic )
            {
                GltfExporter::MakeLightsForPrimitiveDynamic( *pMesh,
                                                             prim,
                                                             sceneImportExport->GetWorldScale(),
                                                             tempStorageInit,
                                                             tempStorageLights );

                auto hashCombine = []< typename T >( uint64_t seed, const T& v ) {
                    seed ^= std::hash< T >{}( v ) + 0x9e3779b9 + ( seed << 6 ) + ( seed >> 2 );
                    return seed;
                };

                uint64_t hashBase = 0;

                hashBase = hashCombine( hashBase,
                                        std::string_view( Utils::SafeCstr( prim.pTextureName ) ) );
                hashBase = hashCombine( hashBase,
                                        std::string_view( Utils::SafeCstr( pMesh->pMeshName ) ) );
                hashBase = hashCombine( hashBase, prim.primitiveIndexInMesh );

                uint64_t counter = 0;

                for( auto& l : tempStorageLights )
                {
                    // TODO: change ID; hope that there's no collision
                    uint64_t h32 = hashCombine( hashBase, counter ) % UINT32_MAX;

                    l.uniqueID = h32 << 16ull;
                    l.isExportable = false;

                    UploadLight( &l );

                    counter++;
                }

                tempStorageInit.clear();
                tempStorageLights.clear();
            }
        }
    }
}

void RTGL1::VulkanDevice::UploadNonWorldPrimitive( const RgMeshPrimitiveInfo* pPrimitive,
                                                   const float*               pViewProjection,
                                                   const RgViewport*          pViewport )
{
    if( pPrimitive == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }
    Dev_TryBreak( pPrimitive->pTextureName, false );

    rasterizer->Upload( currentFrameState.GetFrameIndex(),
                        GeometryRasterType::SWAPCHAIN,
                        RG_TRANSFORM_IDENTITY,
                        *pPrimitive,
                        pViewProjection,
                        pViewport );

    if( devmode && devmode->primitivesTableMode == Devmode::DebugPrimMode::NonWorld )
    {
        devmode->primitivesTable.push_back( Devmode::DebugPrim{
            .result         = UploadResult::Dynamic,
            .callIndex      = uint32_t( devmode->primitivesTable.size() ),
            .objectId       = 0,
            .meshName       = {},
            .primitiveIndex = pPrimitive->primitiveIndexInMesh,
            .primitiveName  = Utils::SafeCstr( pPrimitive->pPrimitiveNameInMesh ),
            .textureName    = Utils::SafeCstr( pPrimitive->pTextureName ),
        } );
    }
}

void RTGL1::VulkanDevice::UploadDecal( const RgDecalUploadInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }
    Dev_TryBreak( pInfo->pTextureName, false );

    decalManager->Upload( currentFrameState.GetFrameIndex(), *pInfo, textureManager );

    if( devmode && devmode->primitivesTableMode == Devmode::DebugPrimMode::Decal )
    {
        devmode->primitivesTable.push_back( Devmode::DebugPrim{
            .result         = UploadResult::Dynamic,
            .callIndex      = uint32_t( devmode->primitivesTable.size() ),
            .objectId       = 0,
            .meshName       = {},
            .primitiveIndex = 0,
            .primitiveName  = {},
            .textureName    = Utils::SafeCstr( pInfo->pTextureName ),
        } );
    }
}

void RTGL1::VulkanDevice::UploadLensFlare( const RgLensFlareUploadInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    float emisMult = 0.0f;

    if( auto meta = textureMetaManager->Access( pInfo->pTextureName ) )
    {
        emisMult = meta->emissiveMult;

        if( meta->forceIgnore || meta->forceIgnoreIfRasterized )
        {
            return;
        }
    }

    rasterizer->UploadLensFlare(
        currentFrameState.GetFrameIndex(), *pInfo, emisMult, *textureManager );

    if( devmode && devmode->primitivesTableMode == Devmode::DebugPrimMode::Rasterized )
    {
        devmode->primitivesTable.push_back( Devmode::DebugPrim{
            .result         = UploadResult::Dynamic,
            .callIndex      = uint32_t( devmode->primitivesTable.size() ),
            .objectId       = 0,
            .meshName       = {},
            .primitiveIndex = 0,
            .primitiveName  = {},
            .textureName    = Utils::SafeCstr( pInfo->pTextureName ),
        } );
    }
}

void RTGL1::VulkanDevice::UploadLight( const GenericLightPtr& light )
{
    UploadResult r =
        scene->UploadLight( currentFrameState.GetFrameIndex(), light, lightManager.get(), false );

    if( auto e = sceneImportExport->TryGetExporter() )
    {
        if( r == UploadResult::ExportableDynamic || r == UploadResult::ExportableStatic )
        {
            e->AddLight( light );
        }
    }
}

void RTGL1::VulkanDevice::UploadDirectionalLight( const RgDirectionalLightUploadInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    RgDirectionalLightUploadInfo info = *pInfo;
    if( skyRuntime->zonesCount )
    {
        if( const auto sun = skyRuntime->zones.SunAt( WeatherZoneHere() ) )
        {
            const float most = std::max( { sun->color[ 0 ], sun->color[ 1 ], sun->color[ 2 ], 1e-6f } );
            info.color       = Utils::PackColorFromFloat( sun->color[ 0 ] / most, sun->color[ 1 ] / most, sun->color[ 2 ] / most, 1.0f );
            info.intensity   = most;
            info.direction   = { sun->direction[ 0 ], sun->direction[ 1 ], sun->direction[ 2 ] };
        }
    }
    UploadLight( &info );
}

// where the camera is in the weather zones; while light is baked, the zone whose turn it is
RTGL1::WeatherZones::Place RTGL1::VulkanDevice::WeatherZoneHere() const
{
    const auto& zones = skyRuntime->zones;
    if( lightmap->IsBaking() && lightmap->GetBakeZone() < zones.file.zones.size() )
    {
        const int zone = int( lightmap->GetBakeZone() );
        return { zone, zone, 0.0f };
    }
    return zones.At( skyRuntime->camera );
}

// for the light bake: each place gets the light of its own zone
void RTGL1::VulkanDevice::FillWeatherZones( ShGlobalUniform& gu ) const
{
    const auto& zones     = skyRuntime->zones;
    gu.weatherZoneBake    = lightmap->GetBakeZone();
    gu.weatherZoneBoxCount = 0;
    if( !skyRuntime->zonesCount || !lightmap->IsBaking() )
    {
        return;
    }
    constexpr uint32_t most = std::size( gu.weatherZoneBoxes ) / 8;
    for( int i = 0; i < int( zones.file.zones.size() ); i++ )
    {
        for( const auto& b : zones.file.zones[ i ].boxes )
        {
            if( gu.weatherZoneBoxCount >= most )
            {
                debug::Warning( "More than {} boxes of weather zones: the light bake leaves out the rest", most );
                return;
            }
            float* q = &gu.weatherZoneBoxes[ 8 * gu.weatherZoneBoxCount++ ];
            for( int k = 0; k < 3; k++ )
            {
                q[ k ]     = b.min[ k ];
                q[ 4 + k ] = b.max[ k ];
            }
            q[ 3 ] = float( i );
            q[ 7 ] = float( zones.Layer( i, b ) );
        }
    }
}

void RTGL1::VulkanDevice::UploadSphericalLight( const RgSphericalLightUploadInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    // TODO: remove! add to extras or assume only metric space
    const_cast< RgSphericalLightUploadInfo* >( pInfo )->intensity =
        Utils::IntensityFromNonMetric( pInfo->intensity, sceneImportExport->GetWorldScale() );

    UploadLight( pInfo );
}

void RTGL1::VulkanDevice::UploadSpotlight( const RgSpotLightUploadInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    // TODO: remove! add to extras or assume only metric space
    const_cast< RgSpotLightUploadInfo* >( pInfo )->intensity =
        Utils::IntensityFromNonMetric( pInfo->intensity, sceneImportExport->GetWorldScale() );

    UploadLight( pInfo );
}

void RTGL1::VulkanDevice::UploadPolygonalLight( const RgPolygonalLightUploadInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }

    // TODO: remove! add to extras or assume only metric space
    const_cast< RgPolygonalLightUploadInfo* >( pInfo )->intensity =
        Utils::IntensityFromNonMetric( pInfo->intensity, sceneImportExport->GetWorldScale() );

    UploadLight( pInfo );
}

void RTGL1::VulkanDevice::ProvideOriginalTexture( const RgOriginalTextureInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }
    Dev_TryBreak( pInfo->pTextureName, true );

    textureManager->TryCreateMaterial( currentFrameState.GetCmdBufferForMaterials( cmdManager ),
                                       currentFrameState.GetFrameIndex(),
                                       *pInfo,
                                       ovrdFolder );
}

void RTGL1::VulkanDevice::ProvideOriginalCubemapTexture( const RgOriginalCubemapInfo* pInfo )
{
    if( pInfo == nullptr )
    {
        throw RgException( RG_RESULT_WRONG_FUNCTION_ARGUMENT, "Argument is null" );
    }
    Dev_TryBreak( pInfo->pTextureName, true );

    cubemapManager->TryCreateCubemap( currentFrameState.GetCmdBufferForMaterials( cmdManager ),
                                      currentFrameState.GetFrameIndex(),
                                      *pInfo,
                                      ovrdFolder );
}

void RTGL1::VulkanDevice::MarkOriginalTextureAsDeleted( const char* pTextureName )
{
    textureManager->TryDestroyMaterial( currentFrameState.GetFrameIndex(), pTextureName );
    cubemapManager->TryDestroyCubemap( currentFrameState.GetFrameIndex(), pTextureName );
}

bool RTGL1::VulkanDevice::IsSuspended() const
{
    if( !swapchain )
    {
        return false;
    }

    if( currentFrameState.WasFrameStarted() )
    {
        return false;
    }

    return !swapchain->IsExtentOptimal();
}

bool RTGL1::VulkanDevice::IsUpscaleTechniqueAvailable( RgRenderUpscaleTechnique technique ) const
{
    switch( technique )
    {
        case RG_RENDER_UPSCALE_TECHNIQUE_NEAREST:
        case RG_RENDER_UPSCALE_TECHNIQUE_LINEAR: return true;

        case RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2: return amdFsr->IsAvailable();

        case RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS: return nvDlss->IsDlssAvailable();

        default:
            throw RgException(
                RG_RESULT_WRONG_FUNCTION_ARGUMENT,
                "Incorrect technique was passed to rgIsRenderUpscaleTechniqueAvailable" );
    }
}

RgPrimitiveVertex* RTGL1::VulkanDevice::ScratchAllocForVertices( uint32_t vertexCount )
{
    // TODO: scratch allocator
    return new RgPrimitiveVertex[ vertexCount ];
}

void RTGL1::VulkanDevice::ScratchFree( const RgPrimitiveVertex* pPointer )
{
    // TODO: scratch allocator
    delete[] pPointer;
}

void RTGL1::VulkanDevice::Print( std::string_view msg, RgMessageSeverityFlags severity ) const
{
    if( devmode )
    {
        devmode->logs.emplace_back( severity, msg, std::hash< std::string_view >{}( msg ) );
    }

    if( userPrint )
    {
        userPrint->Print( msg.data(), severity );
    }
}
