// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "JsonParser.h"

namespace RTGL1
{
#define RT_SCENE_META_OPTIONAL_FIELDS( F ) \
    F( sky ) F( forceSkyPlainColor ) F( scatter ) F( volumeFar ) \
    F( volumeAssymetry ) F( volumeLightMultiplier ) F( volumeAmbient ) \
    F( volumeUnderwaterColor ) F( tonemapDisableEyeAdaptation ) \
    F( tonemapEv100Min ) F( tonemapEv100Max ) F( tonemapWhitePoint ) \
    F( tonemapSaturation ) F( tonemapCrosstalk ) F( bloomIntensity ) \
    F( bloomInputThreshold ) F( bloomEmissionMultiplier ) F( bloomLensDirtIntensity ) \
    F( colorGradeEnabled ) F( colorGradeSaturation ) F( colorGradeVibrance ) \
    F( colorGradeTemperature ) F( colorGradeTint ) F( colorGradeRedHueCenter ) \
    F( colorGradeRedHueWidth ) F( colorGradeRedHueSoftness ) F( colorGradeRedHueShift ) \
    F( colorGradeRedSaturation ) F( colorGradeRedExposure ) \
    F( colorGradeRedMinSaturation ) F( colorGradeRedMinLuminance ) \
    F( colorGradeRedMaxLuminance ) F( filmGrainEnabled ) F( filmGrainIntensity ) \
    F( filmGrainMean ) F( filmGrainVariance ) F( filmGrainSignalToNoise ) \
    F( filmGrainSize ) F( filmGrainColorAmount ) F( filmGrainAnimationSpeed ) \
    F( dofEnabled ) F( dofFocusDistance ) F( dofFocusRange ) F( dofNearStrength ) \
    F( dofFarStrength ) F( dofMaxBlurPixels ) F( dofSampleCount ) \
    F( chromaticAberrationIntensity ) F( lightmapEmission )

inline void MergeSceneMetaPatch( SceneMeta& dst, const SceneMeta& src )
{
#define MERGE_FIELD( name ) if( src.name ) dst.name = src.name;
    RT_SCENE_META_OPTIONAL_FIELDS( MERGE_FIELD )
#undef MERGE_FIELD
}

inline size_t CountConfiguredSceneFields( const SceneMeta& src )
{
    size_t count = 0;
#define COUNT_FIELD( name ) if( src.name ) ++count;
    RT_SCENE_META_OPTIONAL_FIELDS( COUNT_FIELD )
#undef COUNT_FIELD
    return count;
}
}
