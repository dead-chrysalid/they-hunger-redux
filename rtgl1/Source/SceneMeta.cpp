// Copyright (c) 2023 Sultim Tsyrendashiev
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

#include "SceneMeta.h"

#include "LiveEditorLogic.h"
#include "SceneMetaResolve.h"
#include "Utils.h"

RTGL1::SceneMetaManager::SceneMetaManager( std::filesystem::path filepath )
    : metafile( std::move( filepath ) )
{
    // initial
    OnFileChanged( FileType::JSON, metafile );
}

void RTGL1::SceneMetaManager::Modify( std::string_view             sceneName,
                                      RgDrawFrameVolumetricParams& volumetric,
                                      RgDrawFrameSkyParams&        sky,
                                      RgDrawFrameTonemappingParams& tonemapping,
                                      RgDrawFrameBloomParams&      bloom ) const
{
    const auto effective = Access( sceneName );
    if( !effective ) return;
    const SceneMeta& m = *effective;

    if( m.scatter )
    {
        volumetric.scaterring = *m.scatter;
    }

    if( m.sky )
    {
        sky.skyColorMultiplier = *m.sky;
    }

    if( m.forceSkyPlainColor )
    {
        sky.skyType = RG_SKY_TYPE_COLOR;
        sky.skyColorDefault = { RG_ACCESS_VEC3( *m.forceSkyPlainColor ) };
    }

    if( m.volumeFar )
    {
        volumetric.volumetricFar = *m.volumeFar;
    }

    if( m.volumeAssymetry )
    {
        volumetric.assymetry = std::clamp( *m.volumeAssymetry, 0.0f, 1.0f );
    }

    if( m.volumeLightMultiplier )
    {
        volumetric.lightMultiplier = std::max( 0.0f, *m.volumeLightMultiplier );
    }

    if( m.volumeAmbient )
    {
        volumetric.ambientColor = { RG_ACCESS_VEC3( *m.volumeAmbient ) };
    }

    if( m.volumeUnderwaterColor )
    {
        volumetric.allowTintUnderwater = true;
        volumetric.underwaterColor     = { RG_ACCESS_VEC3( *m.volumeUnderwaterColor ) };
    }

    if( m.tonemapDisableEyeAdaptation )
    {
        tonemapping.disableEyeAdaptation = *m.tonemapDisableEyeAdaptation;
    }
    if( m.tonemapEv100Min )
    {
        tonemapping.ev100Min = std::clamp( *m.tonemapEv100Min, -3.0f, 16.0f );
    }
    if( m.tonemapEv100Max )
    {
        tonemapping.ev100Max = std::clamp( *m.tonemapEv100Max, -3.0f, 16.0f );
    }
    if( tonemapping.ev100Min > tonemapping.ev100Max )
    {
        std::swap( tonemapping.ev100Min, tonemapping.ev100Max );
    }
    if( m.tonemapWhitePoint )
    {
        tonemapping.luminanceWhitePoint =
            std::clamp( *m.tonemapWhitePoint, 0.01f, 1000.0f );
    }
    if( m.tonemapSaturation )
    {
        auto value = *m.tonemapSaturation;
        for( float& channel : value ) channel = std::clamp( channel, -1.0f, 1.0f );
        tonemapping.saturation = { RG_ACCESS_VEC3( value ) };
    }
    if( m.tonemapCrosstalk )
    {
        const auto value = live_editor_logic::NormalizeCrosstalk( *m.tonemapCrosstalk );
        tonemapping.crosstalk = { RG_ACCESS_VEC3( value ) };
    }

    if( m.bloomIntensity )
    {
        bloom.bloomIntensity = std::clamp( *m.bloomIntensity, 0.0f, 10.0f );
    }
    if( m.bloomInputThreshold )
    {
        bloom.inputThreshold = std::clamp( *m.bloomInputThreshold, 0.0f, 100.0f );
    }
    if( m.bloomEmissionMultiplier )
    {
        bloom.bloomEmissionMultiplier =
            std::clamp( *m.bloomEmissionMultiplier, 0.0f, 1000.0f );
    }
    if( m.bloomLensDirtIntensity )
    {
        bloom.lensDirtIntensity =
            std::clamp( *m.bloomLensDirtIntensity, 0.0f, 10.0f );
    }
}

auto RTGL1::SceneMetaManager::Access( std::string_view sceneName ) const
    -> std::optional< SceneMeta >
{
    const std::string key( sceneName );
    SceneMeta result{};
    result.sceneName = key;
    MergeSceneMetaPatch( result, globalData );
    if( liveGlobalData ) MergeSceneMetaPatch( result, *liveGlobalData );
    if( auto found = sceneData.find( key ); found != sceneData.end() )
        MergeSceneMetaPatch( result, found->second );
    if( auto found = liveSceneData.find( key ); found != liveSceneData.end() )
        MergeSceneMetaPatch( result, found->second );
    return CountConfiguredSceneFields( result ) > 0 ? std::optional( result ) : std::nullopt;
}

auto RTGL1::SceneMetaManager::AccessConfig( std::string_view sceneName, bool perScene ) const
    -> std::optional< SceneMeta >
{
    if( !perScene )
    {
        if( liveGlobalData ) return liveGlobalData;
        return CountConfiguredSceneFields( globalData ) > 0 ? std::optional( globalData )
                                                            : std::nullopt;
    }

    const std::string key( sceneName );
    if( auto found = liveSceneData.find( key ); found != liveSceneData.end() )
        return found->second;
    if( auto found = sceneData.find( key ); found != sceneData.end() )
        return found->second;
    return std::nullopt;
}

void RTGL1::SceneMetaManager::SetLiveOverride( std::string sceneName,
                                               SceneMeta value,
                                               bool perScene )
{
    if( !perScene )
    {
        value.sceneName.clear();
        liveGlobalData = std::move( value );
        return;
    }
    value.sceneName = sceneName;
    liveSceneData.insert_or_assign( std::move( sceneName ), std::move( value ) );
}

void RTGL1::SceneMetaManager::ClearLiveOverrides()
{
    liveGlobalData.reset();
    liveSceneData.clear();
}

void RTGL1::SceneMetaManager::OnFileChanged( FileType type, const std::filesystem::path& filepath )
{
    if( type == FileType::JSON )
    {
        if( metafile == filepath )
        {
            globalData = {};
            sceneData.clear();

            if( auto arr = json_parser::ReadFileAs< SceneMetaArray >( metafile ) )
            {
                if( arr->defaults ) globalData = std::move( *arr->defaults );
                for( SceneMeta& m : arr->array )
                {
                    if( !sceneData.contains( m.sceneName ) )
                    {
                        std::string key = m.sceneName;
                        sceneData.insert_or_assign( key, std::move( m ) );
                    }
                    else
                    {
                        debug::Warning( "{}: sceneName \"{}\" seen not once in the array, ignoring",
                                        metafile.string(),
                                        m.sceneName );
                    }
                }

                debug::Info( "Reloaded scene meta: {}", metafile.string() );
            }
        }
    }
}
