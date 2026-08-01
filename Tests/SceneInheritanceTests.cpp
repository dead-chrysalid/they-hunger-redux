// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "SceneMetaResolve.h"

#include <cassert>

int main()
{
    RTGL1::SceneMeta global{};
    global.tonemapSaturation = std::array< float, 3 >{ -0.25f, -0.25f, -0.25f };
    global.colorGradeEnabled = true;
    global.colorGradeSaturation = -0.45f;
    global.filmGrainEnabled = true;
    global.filmGrainIntensity = 0.5f;
    global.chromaticAberrationIntensity = 0.1f;

    RTGL1::SceneMeta map{};
    map.colorGradeSaturation = -0.2f;
    map.filmGrainEnabled = false;

    RTGL1::SceneMeta effective{};
    RTGL1::MergeSceneMetaPatch( effective, global );
    RTGL1::MergeSceneMetaPatch( effective, map );
    assert( effective.tonemapSaturation == global.tonemapSaturation );
    assert( effective.colorGradeEnabled && *effective.colorGradeEnabled );
    assert( effective.colorGradeSaturation == -0.2f );
    assert( effective.filmGrainEnabled && !*effective.filmGrainEnabled );
    assert( effective.filmGrainIntensity == 0.5f );
    assert( effective.chromaticAberrationIntensity == 0.1f );
    assert( RTGL1::CountConfiguredSceneFields( effective ) == 6 );
    return 0;
}
