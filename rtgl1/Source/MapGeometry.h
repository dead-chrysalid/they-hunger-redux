// The geometry of a map that has no scene file (a map from Blender), as the game handed it over: kept here, so that the
// static scene can be rebuilt at any time (rgProvideMapGeometry).

#pragma once

#include "Material.h"
#include "RTGL1/RTGL1.h"

#include <string>
#include <vector>

namespace RTGL1
{

struct MapGeometry
{
    struct Primitive
    {
        std::string                      name;
        std::string                      textureName;
        uint32_t                         index;
        RgMeshPrimitiveFlags             flags;
        RgColor4DPacked32                color;
        float                            emissive;
        std::vector< RgPrimitiveVertex > vertices;
        std::vector< uint32_t >          indices;
        // what the static scene was built with
        MaterialTextures                 textures;
    };

    std::string              mapName;
    std::string              lookLikeMap;   // whose weather and settings to use
    std::string              plants;        // see rgProvideMapGeometry
    std::string              meshName;
    uint32_t                 uniqueObjectID;
    RgTransform              transform;
    std::vector< Primitive > primitives;
};

// Smooths the normals between faces that meet at less than the angle
void SmoothNormals( std::vector< RgPrimitiveVertex >& vertices,
                    const std::vector< uint32_t >&    indices,
                    float                             cosThreshold );

}
