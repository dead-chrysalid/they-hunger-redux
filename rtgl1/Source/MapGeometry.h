// The geometry of a map that has no scene file (a map from Blender), as the game handed it over: kept here, so that the
// static scene can be rebuilt at any time (rgProvideMapGeometry).

#pragma once

#include "LightmapUnwrap.h"
#include "Material.h"
#include "RTGL1/RTGL1.h"

#include <memory>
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
        std::vector< RgFloat2D >         lightmapUV;
        // what the static scene was built with
        MaterialTextures                 textures;
    };

    std::string              mapName;
    std::string              lookLikeMap;   // whose weather and settings to use
    std::string              plants;        // see rgProvideMapGeometry
    uint32_t                 bakeKey;       // other lights, another key: bake again
    uint64_t                 contentHash;   // of the primitives as they came: the lightmap splits them
    std::string              meshName;
    uint32_t                 uniqueObjectID;
    RgTransform              transform;
    std::vector< Primitive > primitives;
    // made once: the static scene is rebuilt often while something is edited
    std::shared_ptr< LightmapLayout > lightmap;
};

// Smooths the normals between faces that meet at less than the angle
void SmoothNormals( std::vector< RgPrimitiveVertex >& vertices,
                    const std::vector< uint32_t >&    indices,
                    float                             cosThreshold );

}
