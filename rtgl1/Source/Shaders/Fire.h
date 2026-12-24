// Volumetric fire: what CmFireField, CmFireMarch, CmFireComposite and CmFireEmbers share.
// The C++ side is FirePass.cpp; keep the structs in sync.
//
// The cells (places that burn) are sorted into clusters. Each cluster has a box in the world
// and a brick of a 3D texture. CmFireField writes the smooth shape of the flames into the
// bricks, CmFireMarch goes through them along the view ray and carves the flames out with
// noise that rises.

#ifndef FIRE_H_
#define FIRE_H_

#define FIRE_MAX_CELLS     512
#define FIRE_MAX_CLUSTERS  16
#define FIRE_BRICK_XY      48
#define FIRE_BRICK_Z       64
#define FIRE_BINS          8      // columns of a brick, in x and y, with their own list of cells
#define FIRE_MAX_INDICES   16384
#define FIRE_NOISE_SIZE    64

#define FIRE_FLAG_HAZE     1
#define FIRE_FLAG_DEBUG    2

struct FireCell
{
    vec4 posRadius;    // where it burns, how wide
    vec4 shape;        // height, intensity 0..1, smoke 0..1, seed
    vec4 lean;         // how far the tip is pushed (units), w: the ceiling above, units
    vec4 clear0;       // free space around it in 8 directions (45 degrees each, from +x), units
    vec4 clear1;
};

struct FireCluster
{
    vec4 boxMin;       // w: the size of its flames, units: scale of the noise
    vec4 boxMax;       // w: how fast they rise, units per second
    vec4 brick;        // xyz: corner of the brick in the texture, texels; w: height of the smoke
};

layout( set = DESC_SET_FIRE, binding = 0, std430 ) readonly buffer FireFrame_BT
{
    ivec4       fireCounts;     // cells, clusters, steps, flags
    vec4        fireParams;     // time, brightness, smoke, detail
    vec4        fireWind;       // xy: units per second, z: haze strength, w: ember brightness
    vec4        fireColorHot;
    vec4        fireColorMid;
    vec4        fireColorCool;
    vec4        fireSmokeColor; // rgb, w: exposure-relative ambient light on it
    FireCluster fireClusters[ FIRE_MAX_CLUSTERS ];
    uint        fireBins[ FIRE_MAX_CLUSTERS * FIRE_BINS * FIRE_BINS ];   // first index << 16 | count
    FireCell    fireCells[ FIRE_MAX_CELLS ];
    uint        fireIndices[ FIRE_MAX_INDICES ];
};

#define fireTime       fireParams.x
#define fireBrightness fireParams.y
#define fireSmoke      fireParams.z
#define fireDetail     fireParams.w

#ifdef FIRE_WRITE_FIELD
layout( set = DESC_SET_FIRE, binding = 1, rgba16f ) uniform writeonly image3D fireFieldImage;
#endif
layout( set = DESC_SET_FIRE, binding = 2 ) uniform sampler3D fireField;
#ifdef FIRE_WRITE_NOISE
layout( set = DESC_SET_FIRE, binding = 3, rgba8 ) uniform writeonly image3D fireNoiseImage;
#endif
layout( set = DESC_SET_FIRE, binding = 4 ) uniform sampler3D fireNoiseTex;

const vec3 FIRE_FIELD_SIZE = vec3( FIRE_BRICK_XY * 4, FIRE_BRICK_XY * 4, FIRE_BRICK_Z );

vec4 fireNoise( const vec3 p )
{
    return textureLod( fireNoiseTex, p, 0.0 );
}

// xyz of a point in the box of a cluster -> texture coordinate of its brick
vec4 fireFieldAt( const FireCluster c, const vec3 p )
{
    const vec3 size = vec3( FIRE_BRICK_XY, FIRE_BRICK_XY, FIRE_BRICK_Z );
    const vec3 rel  = clamp( ( p - c.boxMin.xyz ) / ( c.boxMax.xyz - c.boxMin.xyz ), vec3( 0.0 ), vec3( 1.0 ) );
    return textureLod( fireField, ( c.brick.xyz + clamp( rel * size, vec3( 0.5 ), size - 0.5 ) ) / FIRE_FIELD_SIZE, 0.0 );
}

uint firePcg( const uint v )
{
    const uint s = v * 747796405u + 2891336453u;
    const uint w = ( ( s >> ( ( s >> 28u ) + 4u ) ) ^ s ) * 277803737u;
    return ( w >> 22u ) ^ w;
}

float fireRand( inout uint state )
{
    state = firePcg( state );
    return float( state >> 8 ) / 16777216.0;
}

#endif
