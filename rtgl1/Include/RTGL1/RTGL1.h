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

#ifndef RTGL1_H_
#define RTGL1_H_

#include <stdint.h>

#if defined( _WIN32 )
    #ifdef RG_LIBRARY_EXPORTS
        #define RGAPI __declspec( dllexport )
    #else
        #define RGAPI __declspec( dllimport )
    #endif // RTGL1_EXPORTS
    #define RGCONV __cdecl
#else
    #define RGAPI
    #define RGCONV
#endif // defined(_WIN32)

#define RG_RTGL_VERSION_API "1.03.0000"

#ifdef RG_USE_SURFACE_WIN32
    #include <windows.h>
#endif // RG_USE_SURFACE_WIN32
#ifdef RG_USE_SURFACE_METAL
    #ifdef __OBJC__
@class CAMetalLayer;
    #else
typedef void CAMetalLayer;
    #endif
#endif // RG_USE_SURFACE_METAL
#ifdef RG_USE_SURFACE_WAYLAND
    #include <wayland-client.h>
#endif // RG_USE_SURFACE_WAYLAND
#ifdef RG_USE_SURFACE_XCB
    #include <xcb/xcb.h>
#endif // RG_USE_SURFACE_XCB
#ifdef RG_USE_SURFACE_XLIB
    #include <X11/Xlib.h>
#endif // RG_USE_SURFACE_XLIB

#ifdef __cplusplus
extern "C" {
#endif

#if !defined( RG_DEFINE_NON_DISPATCHABLE_HANDLE )
    #if defined( __LP64__ ) || defined( _WIN64 ) || ( defined( __x86_64__ ) && !defined( __ILP32__ ) ) || defined( _M_X64 ) || defined( __ia64 ) || defined( _M_IA64 ) || defined( __aarch64__ ) || defined( __powerpc64__ )
        #define RG_DEFINE_NON_DISPATCHABLE_HANDLE( object ) typedef struct object##_T* object;
    #else
        #define RG_DEFINE_NON_DISPATCHABLE_HANDLE( object ) typedef uint64_t object;
    #endif
#endif

typedef uint32_t RgBool32;
#define RG_FALSE        0
#define RG_TRUE         1

RG_DEFINE_NON_DISPATCHABLE_HANDLE( RgInstance )
#define RG_NULL_HANDLE  0

typedef enum RgResult
{
    RG_RESULT_SUCCESS,
    RG_RESULT_SUCCESS_FOUND_MESH,
    RG_RESULT_SUCCESS_FOUND_TEXTURE,
    RG_RESULT_WRONG_INSTANCE,
    RG_RESULT_ALREADY_INITIALIZED,
    RG_RESULT_GRAPHICS_API_ERROR,
    RG_RESULT_INTERNAL_ERROR,
    RG_RESULT_CANT_FIND_SUPPORTED_PHYSICAL_DEVICE,
    RG_RESULT_FRAME_WASNT_STARTED,
    RG_RESULT_FRAME_WASNT_ENDED,
    RG_RESULT_WRONG_FUNCTION_CALL,
    RG_RESULT_WRONG_FUNCTION_ARGUMENT,
    RG_RESULT_ERROR_CANT_FIND_HARDCODED_RESOURCES,
    RG_RESULT_ERROR_CANT_FIND_SHADER,
} RgResult;

typedef enum RgMessageSeverityFlagBits
{
    RG_MESSAGE_SEVERITY_VERBOSE = 1,
    RG_MESSAGE_SEVERITY_INFO    = 2,
    RG_MESSAGE_SEVERITY_WARNING = 4,
    RG_MESSAGE_SEVERITY_ERROR   = 8,
} RgMessageSeverityFlagBits;
typedef uint32_t RgMessageSeverityFlags;

typedef void ( *PFN_rgPrint )( const char* pMessage, RgMessageSeverityFlags flags, void* pUserData );
typedef void ( *PFN_rgOpenFile )( const char* pFilePath, void* pUserData, const void** ppOutData, uint32_t* pOutDataSize, void** ppOutFileUserHandle );
typedef void ( *PFN_rgCloseFile )( void* pFileUserHandle, void* pUserData );

typedef struct RgWin32SurfaceCreateInfo   RgWin32SurfaceCreateInfo;
typedef struct RgMetalSurfaceCreateInfo   RgMetalSurfaceCreateInfo;
typedef struct RgWaylandSurfaceCreateInfo RgWaylandSurfaceCreateInfo;
typedef struct RgXcbSurfaceCreateInfo     RgXcbSurfaceCreateInfo;
typedef struct RgXlibSurfaceCreateInfo    RgXlibSurfaceCreateInfo;

#ifdef RG_USE_SURFACE_WIN32
typedef struct RgWin32SurfaceCreateInfo
{
    HINSTANCE           hinstance;
    HWND                hwnd;
} RgWin32SurfaceCreateInfo;
#endif // RG_USE_SURFACE_WIN32

#ifdef RG_USE_SURFACE_METAL
typedef struct RgMetalSurfaceCreateInfo
{
    const CAMetalLayer* pLayer;
} RgMetalSurfaceCreateInfo;
#endif // RG_USE_SURFACE_METAL

#ifdef RG_USE_SURFACE_WAYLAND
typedef struct RgWaylandSurfaceCreateInfo
{
    struct wl_display*  display;
    struct wl_surface*  surface;
} RgWaylandSurfaceCreateInfo;
#endif // RG_USE_SURFACE_WAYLAND

#ifdef RG_USE_SURFACE_XCB
typedef struct RgXcbSurfaceCreateInfo
{
    xcb_connection_t*   connection;
    xcb_window_t        window;
} RgXcbSurfaceCreateInfo;
#endif // RG_USE_SURFACE_XCB

#ifdef RG_USE_SURFACE_XLIB
typedef struct RgXlibSurfaceCreateInfo
{
    Display*            dpy;
    Window              window;
} RgXlibSurfaceCreateInfo;
#endif // RG_USE_SURFACE_XLIB

typedef enum RgTextureSwizzling
{
    RG_TEXTURE_SWIZZLING_NULL_ROUGHNESS_METALLIC,
    RG_TEXTURE_SWIZZLING_NULL_METALLIC_ROUGHNESS,
    RG_TEXTURE_SWIZZLING_OCCLUSION_ROUGHNESS_METALLIC,
    RG_TEXTURE_SWIZZLING_OCCLUSION_METALLIC_ROUGHNESS,
    RG_TEXTURE_SWIZZLING_ROUGHNESS_METALLIC,
    RG_TEXTURE_SWIZZLING_METALLIC_ROUGHNESS,
} RgTextureSwizzling;

typedef struct RgFloat2D
{
    float data[ 2 ];
} RgFloat2D;

typedef struct RgFloat3D
{
    float data[ 3 ];
} RgFloat3D;

typedef struct RgFloat4D
{
    float data[ 4 ];
} RgFloat4D;

typedef float ( *PFN_rgLightMatters )( const RgFloat3D* pPosition );

typedef struct RgInstanceCreateInfo
{
    // Application name.
    const char*                 pAppName;
    // Application GUID. Generate it for your application and specify it here.
    const char*                 pAppGUID;

    // Exactly one of these surface create infos must be not null.
    RgWin32SurfaceCreateInfo*   pWin32SurfaceInfo;
    RgMetalSurfaceCreateInfo*   pMetalSurfaceCreateInfo;
    RgWaylandSurfaceCreateInfo* pWaylandSurfaceCreateInfo;
    RgXcbSurfaceCreateInfo*     pXcbSurfaceCreateInfo;
    RgXlibSurfaceCreateInfo*    pXlibSurfaceCreateInfo;

    // Path to the development configuration file. It's read line by line. Case-insensitive.
    // "VulkanValidation"   - validate each Vulkan API call and print using pfnPrint
    // "Developer"          - load PNG texture files instead of KTX2; reload a texture if its PNG file was changed
    // "FPSMonitor"         - show FPS at the window name
    // Default: "RayTracedGL1.txt"
    const char*                 pConfigPath;

    const char*                 pOverrideFolderPath;

    // Optional function to print messages from the library.
    // Requires "VulkanValidation" in the configuration file.
    PFN_rgPrint                 pfnPrint;
    // Custom user data that is passed to pfnUserPrint.
    void*                       pUserPrintData;
    // Optional. How much of a lamp at that position counts, while the indirect light comes from the lightmap:
    // 0 if it lights nothing that the camera can see (it is left out), below 1 to fade it out with its distance.
    PFN_rgLightMatters          pfnLightMatters;
    RgMessageSeverityFlags      allowedMessages;

    // How many texture layers should be used to get albedo color for primary rays / indrect illumination.
    uint32_t                    primaryRaysMaxAlbedoLayers;
    uint32_t                    indirectIlluminationMaxAlbedoLayers;

    RgBool32                    rayCullBackFacingTriangles;
    // Allow RG_GEOMETRY_VISIBILITY_TYPE_SKY.
    // If true, RG_GEOMETRY_VISIBILITY_TYPE_WORLD_2 must not be used.
    RgBool32                    allowGeometryWithSkyFlag;
    RgBool32                    allowTexCoordLayer1;
    RgBool32                    allowTexCoordLayer2;
    RgBool32                    allowTexCoordLayer3;
    // Which layer to interpret as a lightmap. Can be 1, 2 or 3.
    uint32_t                    lightmapTexCoordLayerIndex;

    // Memory that must be allocated for vertex and index buffers of rasterized geometry.
    // It can't be changed after rgCreateInstance.
    // If buffer is full, rasterized data will be ignored
    uint32_t                    rasterizedMaxVertexCount;
    uint32_t                    rasterizedMaxIndexCount;
    // Apply gamma correction to packed rasterized vertex colors.
    RgBool32                    rasterizedVertexColorGamma;

    // Size of a cubemap side to render rasterized sky in.
    uint32_t                    rasterizedSkyCubemapSize;
    
    // If true, 'filter' in RgMaterialCreateInfo, RgCubemapCreateInfo
    // will set only magnification filter.
    RgBool32                    textureSamplerForceMinificationFilterLinear;
    RgBool32                    textureSamplerForceNormalMapFilterLinear;

    RgTextureSwizzling          pbrTextureSwizzling;

    RgBool32                    effectWipeIsUsed;

    // Used for exporting.
    // Up is also used for additional water flow calculations.
    RgFloat3D                   worldUp;
    RgFloat3D                   worldForward;
    // Used for exporting.
    // 1 game unit should correspond to (worldScale) meters.
    float                       worldScale;

} RgInstanceCreateInfo;

RGAPI RgResult RGCONV rgCreateInstance( const RgInstanceCreateInfo* pInfo, RgInstance* pResult );
RGAPI RgResult RGCONV rgDestroyInstance( RgInstance instance );


// Row-major transformation matrix.
typedef struct RgTransform
{
    float       matrix[ 3 ][ 4 ];
} RgTransform;

typedef struct RgMatrix3D
{
    float       matrix[ 3 ][ 3 ];
} RgMatrix3D;

typedef struct RgExtent2D
{
    uint32_t    width;
    uint32_t    height;
} RgExtent2D;

// Struct is used to transform from NDC to window coordinates.
// x, y, width, height are specified in pixels. (x,y) defines top-left corner.
typedef struct RgViewport
{
    float       x;
    float       y;
    float       width;
    float       height;
    float       minDepth;
    float       maxDepth;
} RgViewport;

typedef uint32_t RgColor4DPacked32;



typedef enum RgMeshPrimitiveFlagBits
{
    RG_MESH_PRIMITIVE_ALPHA_TESTED          = 1,
    RG_MESH_PRIMITIVE_TRANSLUCENT           = 2,
    RG_MESH_PRIMITIVE_FIRST_PERSON          = 4,
    RG_MESH_PRIMITIVE_FIRST_PERSON_VIEWER   = 8,
    RG_MESH_PRIMITIVE_SKY                   = 16,
    RG_MESH_PRIMITIVE_MIRROR                = 32,
    RG_MESH_PRIMITIVE_GLASS                 = 64,
    RG_MESH_PRIMITIVE_WATER                 = 128,
    RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS = 256,
    RG_MESH_PRIMITIVE_FORCE_EXACT_NORMALS   = 512,
    // If roughness is too small, act as a mirror (perfect reflection).
    RG_MESH_PRIMITIVE_MIRROR_IF_SMOOTH      = 1024,
    // If roughness is too small, act as a glass (perfect reflection/refraction).
    RG_MESH_PRIMITIVE_GLASS_IF_SMOOTH       = 2048,
    // Ignore refracting geometry behind this primitive.
    RG_MESH_PRIMITIVE_IGNORE_REFRACT_AFTER  = 4096,
    RG_MESH_PRIMITIVE_ACID                  = 8192,
    RG_MESH_PRIMITIVE_THIN_MEDIA            = 16384,
    RG_MESH_PRIMITIVE_SKY_VISIBILITY        = 32768,
	// Raster-overlay extensions. They reuse the existing flags field and keep API 4 ABI intact.
	RG_MESH_PRIMITIVE_INTERACTION_OUTLINE     = 65536,
	RG_MESH_PRIMITIVE_CULL_FRONT              = 131072,
	RG_MESH_PRIMITIVE_INTERACTION_MASK        = 262144,
	RG_MESH_PRIMITIVE_INTERACTION_OUTLINE_OCCLUDED = 524288,
	RG_MESH_PRIMITIVE_INTERACTION_OUTLINE_SELECTED = 1048576,
	// Draw after full-frame post effects. This keeps active UI sharp while the
	// world, HUD, and obscured menu layers can be blurred underneath it.
	RG_MESH_PRIMITIVE_UI_OVERLAY                    = 2097152,
	// A 3D primitive composited with UI. Unlike ordinary flat UI, it needs a
	// private depth test/write pass so its triangles preserve model occlusion.
	RG_MESH_PRIMITIVE_UI_3D                         = 4194304,
	// A narrowly authored first-person effect card that sits just beneath its
	// opaque housing and needs a small depth tolerance in the private 3D pass.
	RG_MESH_PRIMITIVE_DEPTH_PULL_FORWARD            = 8388608,
	// Populate a non-world raster depth target without touching its color. Used
	// to let separately composited effects occlude against ray-traced geometry.
	RG_MESH_PRIMITIVE_RASTER_DEPTH_ONLY              = 16777216,
	// Layer 1 is a wound layer: the vertex color alpha is the damage amount (0..1),
	// the layer texture's alpha is an erosion threshold. Where the damage exceeds
	// the threshold, layer 1 replaces the base (with a wet, blood-darkened rim).
	RG_MESH_PRIMITIVE_WOUND_LAYER1                   = 33554432,
	// Leaves, grass, bark: fully rough and non-metallic whatever the global material
	// defaults are (no specular sheen on vegetation).
	RG_MESH_PRIMITIVE_FOLIAGE                        = 67108864,
	// instanced vegetation models: a tree crown seen by primary / reflection rays only, shaded
	// with its vertex normals and occlusion (vertex colors), not blocking shadow rays
	RG_MESH_PRIMITIVE_CANOPY                         = 134217728,
	// instanced vegetation models: seen by shadow (and indirect) rays only, e.g. a low-detail crown
	RG_MESH_PRIMITIVE_SHADOW_PROXY                   = 268435456,
	// rgProvideMapGeometry: only plants stand on it. It is drawn by someone else, or not at all
	RG_MESH_PRIMITIVE_GROUND_ONLY                    = 536870912,
	// with GLASS and THIN_MEDIA: what is behind is tinted by the texture (a bottle)
	RG_MESH_PRIMITIVE_TINTED_GLASS                   = 1073741824,
} RgMeshPrimitiveFlagBits;
typedef uint32_t RgMeshPrimitiveFlags;

typedef struct RgPrimitiveVertex
{
    float               position[ 3 ];      uint32_t _padding0;
    float               normal[ 3 ];        uint32_t _padding1;
    float               tangent[ 4 ];
    float               texCoord[ 2 ];
    RgColor4DPacked32   color;              uint32_t _padding2;
} RgPrimitiveVertex;

typedef struct RgEditorPortalInfo
{
    RgFloat3D           inPosition;
    RgFloat3D           inDirection;
    RgFloat3D           outPosition;
    RgFloat3D           outDirection;
} RgEditorPortalInfo;

typedef enum RgTextureLayerBlendType
{
    RG_TEXTURE_LAYER_BLEND_TYPE_OPAQUE,
    RG_TEXTURE_LAYER_BLEND_TYPE_ALPHA,
    RG_TEXTURE_LAYER_BLEND_TYPE_ADD,
    RG_TEXTURE_LAYER_BLEND_TYPE_SHADE,
} RgTextureLayerBlendType;

typedef struct RgEditorTextureLayerInfo
{
    const RgFloat2D*                pTexCoord;
    const char*                     pTextureName;
    RgTextureLayerBlendType         blend;
    RgColor4DPacked32               color;
} RgEditorTextureLayerInfo;

typedef struct RgEditorPBRInfo
{
    // Multipliers for Roughness-Metallic texture.
    // If no texture present, multipliers are used directly as plain values.
    // Clamped to [0.0, 1.0]
    // Default: 1.0, if Roughness-Metallic texture exists
    //          0.0, otherwise
    float                           metallicDefault;
    // Default: 1.0
    float                           roughnessDefault;
} RgEditorPBRInfo;

typedef struct RgEditorSurfaceDetailInfo
{
    // Material whose albedo (normalized by its average), _orm and _n are tiled over the surface.
    // Null, if none.
    const char*                     pDetailMaterialName;
    // World units per detail tile.
    float                           detailSize;
    // [0, 1]
    float                           detailStrength;
    // Parallax occlusion mapping depth in world units, height is the alpha of the _orm texture.
    // 0, if disabled.
    float                           parallaxDepth;
    // If set and the primitive has an _orm texture: RgEditorPBRInfo::roughnessDefault
    // becomes the texture's average roughness (the texture is scaled),
    // RgEditorPBRInfo::metallicDefault replaces the texture's metallic.
    RgBool32                        roughnessOverride;
    RgBool32                        metallicOverride;
    // keep material maps in the retro look (see RgRetroFlagBits)
    RgBool32                        retroKeepPbr;
    // retro look: keep only the parallax from the _orm height
    RgBool32                        retroParallax;
} RgEditorSurfaceDetailInfo;

typedef struct RgEditorAttachedLightInfo
{
    float                           intensity;
    RgColor4DPacked32               color;
} RgEditorAttachedLightInfo;

typedef struct RgEditorInfo
{
    RgBool32                        portalExists;
    RgEditorPortalInfo              portal;
    RgTextureLayerBlendType         layerBaseBlend;
    RgBool32                        layer1Exists;
    RgEditorTextureLayerInfo        layer1;
    RgBool32                        layer2Exists;
    RgEditorTextureLayerInfo        layer2;
    RgBool32                        layer3Exists;
    RgEditorTextureLayerInfo        layer3;
    RgBool32                        pbrInfoExists;
    RgEditorPBRInfo                 pbrInfo;
    RgBool32                        attachedLightExists;
    RgBool32                        attachedLightEvenOnDynamic;
    RgEditorAttachedLightInfo       attachedLight;
    RgBool32                        surfaceDetailExists;
    RgEditorSurfaceDetailInfo       surfaceDetail;
} RgEditorInfo;

// Primitive is an indexed or non-indexed geometry with a material.
typedef struct RgMeshPrimitiveInfo
{
    const char*                     pPrimitiveNameInMesh;
    uint32_t                        primitiveIndexInMesh;
    RgMeshPrimitiveFlags            flags;

    const RgPrimitiveVertex*        pVertices;
    uint32_t                        vertexCount;
    const uint32_t*                 pIndices;
    uint32_t                        indexCount;

    const char*                     pTextureName;
    uint32_t                        textureFrame;

    // If alpha < 1.0, then RG_MESH_PRIMITIVE_TRANSLUCENT is assumed.
    RgColor4DPacked32               color;
    float                           emissive;

    // Additional info for the Editor. Can be null.
    const RgEditorInfo*             pEditorInfo;

    // How far it is burnt, 0..1: black patches in the texture grow with it.
    float                           scorch;
    // How much the edges of these patches glow, 0..1.
    float                           scorchGlow;
} RgMeshPrimitiveInfo;

// Mesh is a set of primitives.
typedef struct RgMeshInfo
{
    // Object is an instance of a mesh.
    uint32_t                        uniqueObjectID;
    // Name and primitive index is used to override meshes.
    const char*                     pMeshName;
    RgTransform                     transform;
    // Set to true, if an object can be exported.
    RgBool32                        isExportable;
    const char*                     animationName;
    float                           animationTime;
} RgMeshInfo;

RGAPI RgResult RGCONV rgUploadMeshPrimitive( RgInstance                 instance,
                                             const RgMeshInfo*          pMesh,
                                             const RgMeshPrimitiveInfo* pPrimitive );

RGAPI RgResult RGCONV rgUploadNonWorldPrimitive( RgInstance                 instance,
                                                 const RgMeshPrimitiveInfo* pPrimitive,
                                                 const float*               pViewProjection,
                                                 const RgViewport*          pViewport );



typedef struct RgDecalUploadInfo
{
    // Transformation from [-0.5, 0.5] cube to a scaled oriented box.
    // Orientation should transform (0,0,1) to decal's normal.
    RgTransform         transform;
    const char*         pTextureName;
    // 0: the texture as is. Otherwise the decal takes this color on average,
    // keeping the light and dark detail of its texture (alpha is ignored).
    RgColor4DPacked32   colorOverride;
    // 0: the surface keeps its own finish. Up to 1: under the decal the surface turns into a
    // smooth liquid film (roughness goes down, metallic to 0), weighted by the decal's alpha.
    float               wetness;
} RgDecalUploadInfo;

RGAPI RgResult RGCONV rgUploadDecal( RgInstance instance, const RgDecalUploadInfo* pInfo );

// Render specified vertex geometry, if 'pointToCheck' is not hidden.
typedef struct RgLensFlareUploadInfo
{
    // Must be in world space.
    uint32_t                    vertexCount;
    const RgPrimitiveVertex*    pVertices;
    // Must not be null.
    uint32_t                    indexCount;
    const uint32_t*             pIndices;
    const char*                 pTextureName;
    // Point in the world space.
    RgFloat3D                   pointToCheck;
} RgLensFlareUploadInfo;

RGAPI RgResult RGCONV rgUploadLensFlare( RgInstance instance, const RgLensFlareUploadInfo* pInfo );



typedef struct RgLightExtraInfo
{
    RgBool32            exists;
    int                 lightstyle;
    // Use the light source for scattering.
    // Only one per scene is allowed.
    // If GLTF is used, this can be overwritten by a GLTF's sun.
    RgBool32            isVolumetric;
    // Exclude the light from scattering from all lights
    // (RgDrawFrameVolumetricParams::lightSamples > 0), e.g. short flashes.
    RgBool32            noScattering;
    // A fill ("ambient") light placed to brighten a map: still shadowed, but no specular
    // highlights and no volumetric scattering. 1: fill, -1: never, 0: scene lights decide by
    // distance (one floating in the air, away from any geometry, is a fill light).
    int                 ambient;
    // Placed by the map editor: shown together with the lights of the scene file, and not in the
    // list of the light editor.
    RgBool32            placed;
} RgLightExtraInfo;

typedef struct RgDirectionalLightUploadInfo
{
    // Used to match the same light source from the previous frame.
    uint64_t            uniqueID;
    RgBool32            isExportable;
    RgLightExtraInfo    extra;
    RgColor4DPacked32   color;
    // Luminous flux received by a surface, in lumen / m^2
    // (i.e. illuminance, in lux)
    float               intensity;
    RgFloat3D           direction;
    float               angularDiameterDegrees;
} RgDirectionalLightUploadInfo;

typedef struct RgSphericalLightUploadInfo
{
    // Used to match the same light source from the previous frame.
    uint64_t            uniqueID;
    RgBool32            isExportable;
    RgLightExtraInfo    extra;
    RgColor4DPacked32   color;
    // Luminous flux in lumen
    float               intensity;
    RgFloat3D           position;
    float               radius;
} RgSphericalLightUploadInfo;

typedef struct RgPolygonalLightUploadInfo
{
    // Used to match the same light source from the previous frame.
    uint64_t            uniqueID;
    RgBool32            isExportable;
    RgLightExtraInfo    extra;
    RgColor4DPacked32   color;
    // Luminous flux in lumen
    float               intensity;
    RgFloat3D           positions[ 3 ];
} RgPolygonalLightUploadInfo;

// Only one spotlight is available in a scene.
typedef struct RgSpotLightUploadInfo
{
    // Used to match the same light source from the previous frame.
    uint64_t            uniqueID;
    RgBool32            isExportable;
    RgLightExtraInfo    extra;
    RgColor4DPacked32   color;
    // Luminous flux in lumen
    float               intensity;
    RgFloat3D           position;
    RgFloat3D           direction;
    float               radius;
    // Inner cone angle. In radians.
    float               angleOuter;
    // Outer cone angle. In radians.
    float               angleInner;
} RgSpotLightUploadInfo;

RGAPI RgResult RGCONV rgUploadDirectionalLight( RgInstance instance, const RgDirectionalLightUploadInfo* pInfo );
RGAPI RgResult RGCONV rgUploadSphericalLight( RgInstance instance, const RgSphericalLightUploadInfo* pInfo );
RGAPI RgResult RGCONV rgUploadSpotLight( RgInstance instance, const RgSpotLightUploadInfo* pInfo );
RGAPI RgResult RGCONV rgUploadPolygonalLight( RgInstance instance, const RgPolygonalLightUploadInfo* pInfo );



typedef enum RgSamplerFilter
{
    RG_SAMPLER_FILTER_AUTO,
    RG_SAMPLER_FILTER_LINEAR,
    RG_SAMPLER_FILTER_NEAREST,
} RgSamplerFilter;

typedef enum RgSamplerAddressMode
{
    RG_SAMPLER_ADDRESS_MODE_REPEAT,
    RG_SAMPLER_ADDRESS_MODE_CLAMP,
} RgSamplerAddressMode;

typedef struct RgOriginalTextureInfo
{
    const char*             pTextureName;
    // R8G8B8A8 pixel data. Must be (size.width * size.height * 4) bytes.
    const void*             pPixels;
    RgExtent2D              size;
    RgSamplerFilter         filter;
    RgSamplerAddressMode    addressModeU;
    RgSamplerAddressMode    addressModeV;
} RgOriginalTextureInfo;

typedef struct RgOriginalCubemapInfo
{
    const char*             pTextureName;
    // R8G8B8A8 pixel data. Each must be (sideSize * sideSize * 4) bytes.
    const void*             pPixelsPositiveX;
    const void*             pPixelsNegativeX;
    const void*             pPixelsPositiveY;
    const void*             pPixelsNegativeY;
    const void*             pPixelsPositiveZ;
    const void*             pPixelsNegativeZ;
    uint32_t                sideSize;
} RgOriginalCubemapInfo;

RGAPI RgResult RGCONV rgProvideOriginalTexture( RgInstance instance, const RgOriginalTextureInfo* pInfo );
RGAPI RgResult RGCONV rgProvideOriginalCubemapTexture( RgInstance instance, const RgOriginalCubemapInfo* pInfo );
RGAPI RgResult RGCONV rgMarkOriginalTextureAsDeleted( RgInstance instance, const char* pTextureName );



typedef struct RgStartFrameInfo
{
    const char* pMapName;
    RgBool32    ignoreExternalGeometry;
} RgStartFrameInfo;

RGAPI RgResult RGCONV rgStartFrame( RgInstance instance, const RgStartFrameInfo* pInfo );



typedef enum RgStructureType
{
    RG_STRUCTURE_TYPE_NONE,
    RG_STRUCTURE_TYPE_RENDER_RESOLUTION,
    RG_STRUCTURE_TYPE_ILLUMINATION,
    RG_STRUCTURE_TYPE_VOLUMETRIC,
    RG_STRUCTURE_TYPE_TONEMAPPING,
    RG_STRUCTURE_TYPE_BLOOM,
    RG_STRUCTURE_TYPE_REFLECTREFRACT,
    RG_STRUCTURE_TYPE_SKY,
    RG_STRUCTURE_TYPE_TEXTURES,
    RG_STRUCTURE_TYPE_LIGHTMAP,
    RG_STRUCTURE_TYPE_POSTEFFECTS,
	RG_STRUCTURE_TYPE_INTERACTION_OUTLINE,
    RG_STRUCTURE_TYPE_FRAME_GENERATION,
    RG_STRUCTURE_TYPE_DENOISER,
} RgStructureType;

typedef enum RgSkyType
{
    RG_SKY_TYPE_COLOR,
    RG_SKY_TYPE_CUBEMAP,
    RG_SKY_TYPE_RASTERIZED_GEOMETRY,
} RgSkyType;

typedef struct RgDrawFrameTonemappingParams
{
    RgStructureType sType;
    void*           pNext;
    RgBool32        disableEyeAdaptation;
    float           ev100Min;
    float           ev100Max;
    float           luminanceWhitePoint;
    // A per channel adjustment, use <0 decrease, 0=no change, >0 increase.
    // Default: 0 0 0
    RgFloat3D       saturation;
    // One channel must be 1.0, the rest can be <= 1.0 but not zero.
    // Default: 1.0 1.0 1.0
    RgFloat3D       crosstalk;
    // Film look: grading, display curve and film/print artifacts. Ignored if look.enable is false.
    struct RgLookParams
    {
        // If true, the scene's color grade / film grain (scene meta) are not applied.
        RgBool32  enable;
        // 0 - LPM (saturation, crosstalk above), 1 - filmic curve below
        uint32_t  tonemapper;
        // Filmic curve: slope in log space (1 - linear), Default: 1.35
        float     contrast;
        // Filmic curve: scene value that maps to white. Default: 16
        float     hdrMax;
        // Filmic curve: display-linear output for 0.18 input. Default: 0.18
        float     midGreyOut;
        // [0..1] Desaturation of primaries before the curve, so bright colors roll to white. Default: 0.15
        float     inset;
        // [0..1] Part of the inset restored after the curve. Default: 0.03
        float     outset;
        // Scene-linear saturation multiplier. Default: 1
        float     saturation;
        // White balance, EV per channel. Default: 0 0 0
        RgFloat3D whiteBalance;
        // Split toning, EV per channel added below / above mid grey. Default: 0 0 0
        RgFloat3D shadowTint;
        RgFloat3D highlightTint;
        // [0..1] Display black level (faded print blacks). Default: 0
        float     blackLift;
        // [0..1] Display white level. Default: 1
        float     whiteClip;
        // [0..1] Mix toward luminance in display space after everything (bleach / faded stock). Default: 0
        float     fade;
        // [0..1] Darkened corners. Default: 0
        float     vignette;
        // Levels per channel in display space, 0 disables. Default: 0
        float     posterize;
        // [0..1] Ordered dither strength for posterize. Default: 1
        float     dither;
        // [0..1] Film grain strength. Default: 0
        float     grain;
        // Grain size in output pixels. Default: 1.5
        float     grainSize;
        // [0..1] 0 - grain strongest in midtones (negative film), 1 - in shadows (video noise)
        float     grainShadows;
        // Gate weave amplitude, in output pixels. Default: 0
        float     weave;
        // [0..1] Projector brightness flicker. Default: 0
        float     flicker;
        // Bloom color multiplier; red-orange gives film halation. Default: 1 1 1
        RgFloat3D bloomTint;
    } look;
} RgDrawFrameTonemappingParams;

typedef struct RgDrawFrameSkyParams
{
    RgStructureType sType;
    void*           pNext;
    RgSkyType       skyType;
    // Used as a main color for RG_SKY_TYPE_COLOR.
    RgFloat3D       skyColorDefault;
    // The result sky color is multiplied by this value.
    float           skyColorMultiplier;
    float           skyColorSaturation;
    // A point from which rays are traced while using RG_SKY_TYPE_RASTERIZED_GEOMETRY.
    RgFloat3D       skyViewerPosition;
    // If sky type is RG_SKY_TYPE_CUBEMAP, this cubemap is used.
    const char*     pSkyCubemapTextureName;
    // Apply this transform to the direction when sampling a sky cubemap (RG_SKY_TYPE_CUBEMAP).
    // If equals to zero, then default value is used.
    // Default: identity matrix.
    RgMatrix3D      skyCubemapRotationTransform;
    // the map's sky name: a procedural sky preset from rt/data/skies.json replaces the original
    // sky, if one lists it and proceduralSky is set
    const char*     pSkyName;
    RgBool32        proceduralSky;
    // weather: the height rain falls to in each cell of a top-down grid over the map (the first
    // solid surface under the open sky), so it stops at roofs; INT16_MAX: never rains there.
    // The array must stay valid until rgDrawFrame returns. Null: no rain.
    const int16_t*  pRainCeiling;
    uint32_t        rainCeilingWidth;
    uint32_t        rainCeilingHeight;
    float           rainCeilingOriginX; // world position of cell (0,0)'s corner
    float           rainCeilingOriginY;
    float           rainCeilingCell;    // cell size in world units
    // the map's name, for a sky preset picked for one map ("map:<name>" in skies.json)
    const char*     pMapName;
    // a lightning strike now (if the preset has lightning or not)
    RgBool32        forceLightningStrike;
    // this weather (rt/data/weather.json, by name) instead of the map's: to preview one
    const char*     pWeatherPreview;
    // where the player is, for maps with more than one weather: the name of a map (what weather.json has for it) or
    // of a weather, and that map's sky name. Null or empty: the map's own. When it changes, the weather goes over to
    // it within weatherZoneFade seconds; at once if that is 0 or the map is new.
    const char*     pWeatherZone;
    const char*     pWeatherZoneSky;
    float           weatherZoneFade;
} RgDrawFrameSkyParams;

typedef struct RgDrawFrameTexturesParams
{
    RgStructureType sType;
    void*           pNext;
    // What sampler filter to use for materials with RG_MATERIAL_CREATE_DYNAMIC_SAMPLER_FILTER_BIT.
    // Should be changed infrequently, as it reloads all texture descriptors.
    RgSamplerFilter dynamicSamplerFilter;
    float           normalMapStrength;
    // Multiplier for emission map values for indirect lighting.
    float           emissionMapBoost;
    // Upper bound for emissive materials in primary albedo channel (i.e. on screen).
    float           emissionMaxScreenColor;
    // Default: 0.0
    float           minRoughness;
    // RgRetroFlags: a path traced, albedo-only look for low resolution textures.
    // Default: 0
    uint32_t        retroFlags;
    // Uniform roughness of non-metal surfaces with RG_RETRO_ALBEDO_ONLY. Default: 0.75
    float           retroRoughness;
    // With RG_RETRO_ALBEDO_ONLY: per-texel relief from albedo luminance (pixel bevels), 0 disables.
    // Default: 0
    float           retroTexelNormalStrength;
    // Noise-free part of the pixel relief: texel borders darkened in the albedo. Default: 0
    float           retroTexelShade;
} RgDrawFrameTexturesParams;

typedef enum RgRetroFlagBits
{
    // Sharp texels when magnified, filtered when minified (stable under jitter).
    RG_RETRO_TEXELS          = 1,
    // Ignore _orm / _n maps except on glass, mirror, water, acid, thin media,
    // "if smooth" surfaces and textures marked retroKeepPbr; uniform roughness otherwise.
    RG_RETRO_ALBEDO_ONLY     = 2,
    // Shade at texel centers: lighting steps in texel-sized blocks.
    RG_RETRO_TEXEL_LIGHTING  = 4,
} RgRetroFlagBits;

typedef struct RgDrawFrameIlluminationParams
{
    RgStructureType sType;
    void*           pNext;
    // Shadow rays are cast, if illumination bounce index is in [0, maxBounceShadows).
    uint32_t        maxBounceShadows;
    // If false, only one bounce will be cast from a primary surface.
    // If true, a bounce of that bounce will be also cast.
    // If false, reflections and indirect diffuse might appear darker,
    // since inside of them, shadowed areas are just pitch black.
    // Default: true
    RgBool32        enableSecondBounceForIndirect;
    // Size of the side of a cell for the light grid. Use RG_DEBUG_DRAW_LIGHT_GRID_BIT for the debug view.
    // Each cell is used to store a fixed amount of light samples that are important for the cell's center and radius.
    // Default: 1.0
    float           cellWorldSize;
    // If 0.0, then the change of illumination won't be checked, i.e. if a light source suddenly disappeared,
    // its lighting still will be visible. But if it's 1.0, then lighting will be dropped at the given screen region
    // and the accumulation will start from scratch.
    // Default: 0.5
    float           directDiffuseSensitivityToChange;
    // Default: 0.2
    float           indirectDiffuseSensitivityToChange;
    // Default: 0.5
    float           specularSensitivityToChange;
    // The higher the value, the more polygonal lights act like a spotlight. 
    // Default: 2.0
    float           polygonalLightSpotlightFactor;
    // For which light first-person viewer shadows should be ignored.
    // E.g. first-person flashlight.
    // Null, if none.
    uint64_t*       lightUniqueIdIgnoreFirstPersonViewerShadows;
    uint32_t        lightstyleValuesCount;
    const float*    pLightstyleValues;
    // NVIDIA SHaRC world-space radiance cache for multi-bounce indirect diffuse.
    // Ignored if the library was built without it or the device lacks 64-bit buffer atomics.
    // Default: false
    RgBool32        radianceCache;
    // Look development: multipliers for direct / indirect diffuse before denoising.
    // Default: 1.0
    float           directDiffuseMult;
    // Default: 1.0
    float           indirectDiffuseMult;
    // Stylized contact occlusion of diffuse light: one short ray per pixel, denoised with it.
    // 0 disables. Default: 0
    float           aoStrength;
    // Default: 1.0
    float           aoRadius;
    // DEBUG_SHOW_FLAG_* bits (see GenerateShaderCommon.py), OR'ed with the dev menu ones.
    // Default: 0
    uint32_t        debugShowFlags;
    // Hybrid (noise-free) lighting: no ReSTIR, no indirect path tracing, no denoiser.
    // Direct light: every light is evaluated, the strongest 'hybridMaxShadowedLights' per pixel get
    // shadow rays of their own; the rest share one shadow ray per pixel, towards one of them
    // picked by strength, times 'hybridUnshadowedFill'. The first-person flashlight
    // ('lightUniqueIdIgnoreFirstPersonViewerShadows') is always traced.
    // Indirect diffuse comes from 'hybridIndirectSource'.
    // Reflections / refractions (water, glass, mirrors) are unchanged.
    // Default: false
    RgBool32           hybridEnable;
    // Clamped to [0, 8]. Default: 4
    uint32_t           hybridMaxShadowedLights;
    // Default: 1.0
    float              hybridUnshadowedFill;
    // 0: flat 'hybridAmbientColor' everywhere.
    // 1: lightmap (layer 'lightmapTexCoordLayerIndex', must be provided by the host) times
    //    'hybridLightmapScale'; surfaces without a lightmap use 'hybridAmbientColor'.
    // 2: baked: the lightmap atlas of the imported static scene (UVs are generated on import,
    //    see 'lightmapBake'); surfaces without one use 'hybridAmbientColor'.
    // Default: 0
    uint32_t           hybridIndirectSource;
    // Linear, in the units of light colors. Default: (0.02, 0.02, 0.02)
    RgFloat3D          hybridAmbientColor;
    // Default: 1.0
    float              hybridLightmapScale;
    // Contact occlusion of indirect diffuse ('aoStrength', 'aoRadius'): rays per pixel in a fixed
    // per-pixel pattern (stable over time, no accumulation). Clamped to [0, 16]. Default: 4
    uint32_t           hybridAoRays;
    // Indirect specular approximation: the indirect diffuse times this, applied with the
    // material's specular color. Default: 0.0
    float              hybridSpecularAmbient;
    // Soft shadows: shadow rays per traced light, each to a different point of the light
    // (a fixed per-pixel pattern), then the shadow term is blurred, edge-aware.
    // Clamped to [1, 4]. Default: 1
    uint32_t           hybridShadowSamples;
    // Multiplier of the light size used for shadow sampling, i.e. of penumbra widths. Default: 1.0
    float              hybridLightSize;
    // If not 0, the shadow / occlusion sample patterns change every frame and are accumulated
    // over up to this many frames (reprojected, clamped to the current neighbourhood), so the
    // shared shadow ray of the untraced lights converges instead of leaving a fixed grain.
    // 0: fixed per-pixel patterns, no accumulation. Clamped to [0, 32]. Default: 8
    uint32_t           hybridTemporalFrames;
    // A light (other than the flashlight) gets its own shadow ray only if it's at least this
    // share of all light reaching the pixel; weaker ones join the shared ray. Default: 0.03
    float              hybridLightMinShare;
    // Shadow and AO rays for one pixel of each 2x2 block per frame (rotating), the others reuse
    // its result (depth / normal checked) and the temporal accumulation. Default: true
    RgBool32           hybridQuarterRays;
    // Use baked static shadow maps for static point / spot lights in hybrid mode (dynamic casters
    // still trace against the dynamic-only mask; dynamic lights and sun/moon stay ray traced).
    // Default: true
    RgBool32           hybridBakedShadows;
    // While true, path traces the indirect light of the imported static scene into its lightmap
    // atlas, one sample per texel per frame; setting it to true restarts the bake. After
    // 'lightmapBakeSamples' samples the result is saved next to the scene's glTF and loaded
    // with the scene from then on. Default: false
    RgBool32           lightmapBake;
    // Default: 512
    uint32_t           lightmapBakeSamples;
    // Grass wind (procedural vegetation): sway of the blade tips, in units per 14 units of
    // blade height; 0 disables the animation. Default: 0
    float              grassWindStrength;
    // Wave speed, radians per second. Default: 1.6
    float              grassWindSpeed;
    // Direction the wind blows to, degrees around the up axis (0 = +X). Default: 30
    float              grassWindDirection;
    // 0..1: how much slow gust fronts modulate the waves. Default: 0.5
    float              grassWindGust;
    // grass: light coming through the blades when it is behind them (0 none)
    float              grassTranslucency;
    // instanced trees: crown sway amplitude in degrees (with the grass wind's direction / speed)
    float              treeSway;
    // instanced trees: crown shadows, how dark (0..1) and how soft (spread of the light, tan)
    float              treeShadowOpacity;
    float              treeShadowSoftness;
    // ground material transitions: how far (world units) a ground texture reaches into its neighbour; 0: off
    float              groundBlendWidth;
    // ground material transitions: dither cell (world units) the border is broken into; 0: smooth border
    float              groundDitherCell;
    // grass parts around characters: feet position (xyz) and radius (w), up to 8
    uint32_t           grassActorCount;
    float              grassActors[ 8 ][ 4 ];
    // how far grass bends away from them, 0..1 (0: off)
    float              grassPush;
    // moving brush entities (func_rotating...): brush model index (the N of "*N") and the
    // entity's transform from its model space (3x4 rows), up to 16. Vegetation the scene grew
    // on them follows them
    uint32_t           moverCount;
    uint32_t           moverModel[ 16 ];
    float              moverTransform[ 16 ][ 3 ][ 4 ];
} RgDrawFrameIlluminationParams;

typedef struct RgDrawFrameVolumetricParams
{
    RgStructureType sType;
    void*           pNext;
    RgBool32        enable;
    // Default: 8.0
    float           maxHistoryLength;
    // If true, volumetric illumination is not calculated, just
    // using simple depth-based fog with ambient color.
    RgBool32        useSimpleDepthBased;
    // Farthest distance for volumetric illumination calculation.
    // Should be minimal to have better precision around camera.
    // Default: 100.0
    float           volumetricFar;
    RgFloat3D       ambientColor;
    // Default: 0.2
    float           scaterring;
    // g parameter [-1..1] for the Henyey–Greenstein phase function.
    // Default: 0.0 (isotropic)
    float           assymetry;
    // If true, maintain a world-space grid, each cell of which contains
    // illumination, that is used for scattering.
    RgBool32        useIlluminationVolume;
    // If light source is not provided (RgLightExtraInfo::isVolumetric), use this fallback info.
    // If color is too dim or direction is invalid,
    // then no light sources for scattering.
    RgFloat3D       fallbackSourceColor;
    RgFloat3D       fallbackSourceDirection;
    // Multiplier for light for scattering.
    float           lightMultiplier;
    RgBool32        allowTintUnderwater;
    RgFloat3D       underwaterColor;
    // 0: scattering only from one light (RgLightExtraInfo::isVolumetric, or the sun / fallback).
    // N > 0: N light samples per froxel per frame from all lights, accumulated over time
    // in froxel space. Default: 0
    uint32_t        lightSamples;
    // [0..1] Density variation from drifting 3D noise. Default: 0
    float           noiseAmount;
    // Noise frequency, in 1/world units. Default: 0.01
    float           noiseScale;
    // Noise drift speed, in noise periods per second. Default: 0.05
    float           noiseSpeed;
    // With lightSamples > 0: the directional light (sun / moon) gets its own shadow ray in every
    // froxel instead of competing in the light sampling, times this: crisp, stable sun shafts.
    // 0: the sun is sampled like the other lights. Default: 1.0
    float           sunShaftMultiplier;
} RgDrawFrameVolumetricParams;

typedef struct RgDrawFrameBloomParams
{
    RgStructureType sType;
    void*           pNext;
    // Negative value disables bloom pass
    float           bloomIntensity;
    float           inputThreshold;
    float           bloomEmissionMultiplier;
    float           lensDirtIntensity;
    // Screen-space light shafts ("god rays") towards the directional light (sun / moon): the sky
    // and the pixels brighter than 'inputThreshold' are smeared radially towards it.
    // 0 disables. Default: 0
    float           lightShaftsIntensity;
    // Fraction of the distance to the sun on screen that a shaft covers. Default: 0.6
    float           lightShaftsLength;
    // Stylized layers over the sky (skybox / cubemap / color), all 0 by default:
    // [0..1] coverage of a drifting procedural cloud layer, tinted from the sky itself
    float           skyClouds;
    // cloud drift speed, in cloud-noise periods per second
    float           skyCloudSpeed;
    // intensity of twinkling stars, shown where the sky is dark and not clouded
    float           skyStars;
    // intensity of a soft halo around the directional light (sun / moon)
    float           skyGlow;
    // Separate bloom controls for sun / moon / sky, lamps (emissives), and volumetric fog.
    float           bloomSunIntensity;
    float           bloomSunThreshold;
    float           bloomVolumetricMult;
    float           bloomLampIntensity;
    float           bloomLampThreshold;
} RgDrawFrameBloomParams;

typedef struct RgPostEffectWipe
{
    // [0..1] where 1 is whole screen width.
    float       stripWidth;
    RgBool32    beginNow;
    float       duration;
} RgPostEffectWipe;

typedef struct RgPostEffectRadialBlur
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
} RgPostEffectRadialBlur;

typedef struct RgPostEffectChromaticAberration
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
    float       intensity;
} RgPostEffectChromaticAberration;

typedef struct RgPostEffectInverseBlackAndWhite
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
    // Keep saturated red hues while desaturating the rest of the image.
    RgBool32    preserveRed;
} RgPostEffectInverseBlackAndWhite;

typedef struct RgPostEffectHueShift
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
} RgPostEffectHueShift;

typedef struct RgPostEffectDistortedSides
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
} RgPostEffectDistortedSides;

typedef struct RgPostEffectWaves
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
    float       amplitude;
    float       speed;
    float       xMultiplier;
} RgPostEffectWaves;

typedef struct RgPostEffectColorTint
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
    float       intensity;
    RgFloat3D   color;
} RgPostEffectColorTint;

typedef struct RgPostEffectCRT
{
    RgBool32    isActive;
} RgPostEffectCRT;

typedef struct RgPostEffectTeleport
{
    RgBool32    isActive;
    float       transitionDurationIn;
    float       transitionDurationOut;
} RgPostEffectTeleport;

// They Hunger Redux: VHS / old TV signal (see EfVhs.comp for the meaning of each value)
typedef struct RgPostEffectVhs
{
    RgBool32    isActive;
    float       intensity;
    float       scanlines;
    float       lineCount;
    float       noise;
    float       noiseEdge;
    float       noiseSize;
    float       tracking;
    float       trackingSpeed;
    float       trackingHeight;
    float       jitter;
    float       distortion;
    float       chroma;
    float       bleed;
    float       vignette;
    float       vignetteRadius;
    float       desaturate;
    float       brightness;
    float       pulse;
    float       seed;
    float       blur;
    float       headSwitch;
    float       center;       // effect strength in the middle of the screen
    float       centerRadius;
    float       dim;          // darkens the picture under the signal
    float       dropouts;     // white dropout dashes
    float       tear;         // a drifting tear: the picture under a line skews sideways
    float       tearSpeed;    // screens per second
    float       ringing;      // echoes trailing edges
    float       flagging;     // the top of the frame bends sideways
    float       roll;         // vertical hold slips
    float       hum;          // a slow dark bar rolling through the picture
} RgPostEffectVhs;

// They Hunger Redux: blood on the lens and body states (see EfHorror.comp)
typedef struct RgPostEffectHorror
{
    RgBool32    isActive;
    float       hitAge[ 4 ];      // seconds, < 0 for an unused slot
    float       hitCode[ 4 ];     // kind (0 general, 1 claw, 2 bullet) + 4 * direction(0..63) + 256 * id
    float       hitStrength[ 4 ]; // 0..1
    float       bloodOpacity;
    float       dripSpeed;
    float       breathless;
    float       exhaustion;
    float       danger;
    float       dangerRate;
    float       heal;
    float       healAge;
    float       bloodSize;
    float       beat;             // heartbeat envelope 0..1 (stamina)
} RgPostEffectHorror;

typedef struct RgDrawFramePostEffectsParams
{
    RgStructureType                         sType;
    void*                                   pNext;
    // Must be null, if effectWipeIsUsed was false.
    const RgPostEffectWipe*                 pWipe;
    const RgPostEffectRadialBlur*           pRadialBlur;
    const RgPostEffectChromaticAberration*  pChromaticAberration;
    const RgPostEffectInverseBlackAndWhite* pInverseBlackAndWhite;
    const RgPostEffectHueShift*             pHueShift;
    const RgPostEffectDistortedSides*       pDistortedSides;
    const RgPostEffectWaves*                pWaves;
    const RgPostEffectColorTint*            pColorTint;
    const RgPostEffectTeleport*             pTeleport;
    const RgPostEffectCRT*                  pCRT;
    // scene: before the HUD (blood, body states, then the VHS signal over them)
    const RgPostEffectHorror*               pHorror;
    const RgPostEffectVhs*                  pVhsScene;
    // menus: over the blurred game and HUD, under the menu windows
    const RgPostEffectVhs*                  pVhsMenu;
} RgDrawFramePostEffectsParams;

typedef enum RgMediaType
{
    RG_MEDIA_TYPE_VACUUM,
    RG_MEDIA_TYPE_WATER,
    RG_MEDIA_TYPE_GLASS,
    RG_MEDIA_TYPE_ACID,
} RgMediaType;

typedef struct RgDrawFrameReflectRefractParams
{
    RgStructureType sType;
    void*           pNext;
    uint32_t        maxReflectRefractDepth;
    // Media type, in which camera currently is.
    RgMediaType     typeOfMediaAroundCamera;
    // Default: 1.52
    float           indexOfRefractionGlass;
    // Default: 1.33
    float           indexOfRefractionWater;
    float           thinMediaWidth;
    float           waterWaveSpeed;
    float           waterWaveNormalStrength;
    // Color at 1 meter depth.
    RgFloat3D       waterColor;
    // Color at 1 meter depth.
    RgFloat3D       acidColor;
    float           acidDensity;
    // The lower this value, the sharper water normal textures.
    // Default: 1.0
    float           waterWaveTextureDerivativesMultiplier;
    // The larger this value, the larger the area one water texture covers.
    // If equals to 0.0, then default value is used.
    // Default: 1.0
    float           waterTextureAreaScale;
    // If true, portal normal will be twirled around its 'inPosition'.
    RgBool32        portalNormalTwirl;
    // 0..1: how much the water waves bend the view through the surface (the reflection keeps
    // the full waves). 0 here means 1 (the old behaviour) for callers that don't set it;
    // pass a tiny value for "flat"
    float           waterRefractionDistortion;
    // 0..1: how much the water surface bends the view through it. 1 is physical (things under
    // water look shifted from where they are); 0 is straight through. Fresnel keeps the real IOR.
    // Negative means 1.
    float           waterRefractionBend;
} RgDrawFrameReflectRefractParams;

typedef enum RgRenderUpscaleTechnique
{
    RG_RENDER_UPSCALE_TECHNIQUE_LINEAR,
    RG_RENDER_UPSCALE_TECHNIQUE_NEAREST,
    RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2,
    RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS,
} RgRenderUpscaleTechnique;

typedef enum RgRenderSharpenTechnique
{
    RG_RENDER_SHARPEN_TECHNIQUE_NONE,
    RG_RENDER_SHARPEN_TECHNIQUE_NAIVE,
    RG_RENDER_SHARPEN_TECHNIQUE_AMD_CAS,
} RgRenderSharpenTechnique;

typedef enum RgRenderResolutionMode
{
    RG_RENDER_RESOLUTION_MODE_CUSTOM,
    RG_RENDER_RESOLUTION_MODE_ULTRA_PERFORMANCE,
    RG_RENDER_RESOLUTION_MODE_PERFORMANCE,
    RG_RENDER_RESOLUTION_MODE_BALANCED,
    RG_RENDER_RESOLUTION_MODE_QUALITY,
    RG_RENDER_RESOLUTION_MODE_ULTRA_QUALITY,    // with AMD_FSR, same as QUALITY
} RgRenderResolutionMode;

typedef struct RgDrawFrameRenderResolutionParams
{
    RgStructureType             sType;
    void*                       pNext;
    RgRenderUpscaleTechnique    upscaleTechnique;
    RgRenderSharpenTechnique    sharpenTechnique; 
    RgRenderResolutionMode      resolutionMode;
    // Used, if resolutionMode is RG_RENDER_RESOLUTION_MODE_CUSTOM
    RgExtent2D                  customRenderSize;
    // If not null, final image will be downscaled to this size at the very end.
    // Needed, if pixelized look is needed, but the actual rendering should
    // be done in higher resolution.
    const RgExtent2D*           pPixelizedRenderSize;
    // Drop history, e.g. if there's camera changed its position drastically.
    RgBool32                    resetUpscalerHistory;
    // Sharpening intensity in [0.0, 1.0] (used by CAS / FSR RCAS). Negative falls back to default.
    float                       sharpenIntensity;
} RgDrawFrameRenderResolutionParams;

typedef struct RgDrawFrameLightmapParams
{
    RgStructureType             sType;
    void*                       pNext;
    // How much of the screen should be rendered in a lightmap mode.
    // In [0.0, 1.0]
    float                       lightmapScreenCoverage;
} RgDrawFrameLightmapParams;

typedef enum RgInteractionOutlineDiagnosticView
{
	RG_INTERACTION_OUTLINE_DIAGNOSTIC_FINAL = 0,
	RG_INTERACTION_OUTLINE_DIAGNOSTIC_FULL_SILHOUETTE,
	RG_INTERACTION_OUTLINE_DIAGNOSTIC_VISIBLE_COVERAGE,
	RG_INTERACTION_OUTLINE_DIAGNOSTIC_CONTOUR_SEEDS,
	RG_INTERACTION_OUTLINE_DIAGNOSTIC_DEPTH_REJECTION,
	RG_INTERACTION_OUTLINE_DIAGNOSTIC_DISTANCE_ALPHA,
} RgInteractionOutlineDiagnosticView;

typedef struct RgDrawFrameInteractionOutlineParams
{
	RgStructureType sType;
	void*           pNext;
	RgFloat3D       coreColor;
	float           nearbyCoreWidth;
	float           selectedCoreWidth;
	float           coreIntensity;
	float           haloFalloff;
	RgInteractionOutlineDiagnosticView diagnosticView;
} RgDrawFrameInteractionOutlineParams;

// AMD FSR frame generation. Requires the AMD FidelityFX runtime and dedicated
// present / image acquire / async compute queues. Switching 'enable' recreates the swapchain.
typedef struct RgDrawFrameFrameGenerationParams
{
    RgStructureType sType;
    void*           pNext;
    RgBool32        enable;
    // If true, the generated frame is not produced for this frame (e.g. menus, fades,
    // camera cuts); presentation still goes through the frame generation swapchain.
    RgBool32        skipGeneration;
} RgDrawFrameFrameGenerationParams;

typedef enum RgDenoiser
{
    // Built-in SVGF / ASVGF
    RG_DENOISER_SVGF,
    // NVIDIA NRD ReLAX (diffuse + specular); falls back to SVGF if unavailable
    RG_DENOISER_NRD_RELAX,
} RgDenoiser;

typedef struct RgDrawFrameDenoiserParams
{
    RgStructureType sType;
    void*           pNext;
    RgDenoiser      denoiser;
} RgDrawFrameDenoiserParams;

typedef enum RgDrawFrameRayCullFlagBits
{
    RG_DRAW_FRAME_RAY_CULL_WORLD_0_BIT  = 1,    // RG_GEOMETRY_VISIBILITY_TYPE_WORLD_0
    RG_DRAW_FRAME_RAY_CULL_WORLD_1_BIT  = 2,    // RG_GEOMETRY_VISIBILITY_TYPE_WORLD_1
    RG_DRAW_FRAME_RAY_CULL_WORLD_2_BIT  = 4,    // RG_GEOMETRY_VISIBILITY_TYPE_WORLD_2
    RG_DRAW_FRAME_RAY_CULL_SKY_BIT      = 8,    // RG_GEOMETRY_VISIBILITY_TYPE_SKY
} RgDrawFrameRayCullFlagBits;
typedef uint32_t RgDrawFrameRayCullFlags;

typedef struct RgDrawFrameInfo
{
    // View matrix is column major.
    float                       view[ 16 ];

    // Additional info for ray cones, it's used to calculate differentials for texture sampling. Also, for FSR2.
    float                       fovYRadians;
    // Near and far planes for a projection matrix.
    float                       cameraNear;
    float                       cameraFar;
    // Max value: 10000.0
    float                       rayLength;
    // What world parts to render. First-person related geometry is always enabled.
    RgDrawFrameRayCullFlags     rayCullMaskWorld;

    RgBool32                    disableRayTracedGeometry;
    RgBool32                    disableRasterization;
    RgBool32                    presentPrevFrame;

    double                      currentTime;

    RgBool32                    vsync;

    // A linked list of RgDrawFrame*Params structs.
    // sType of each must be specified corresponding to their type.
    void*                       pParams;
} RgDrawFrameInfo;

RGAPI RgResult RGCONV           rgDrawFrame( RgInstance instance, const RgDrawFrameInfo* pInfo );



// Developer live editor. The host owns input capture and forwards normalized events here.
typedef enum RgEditorInputType
{
    RG_EDITOR_INPUT_NONE = 0,
    RG_EDITOR_INPUT_KEY,
    RG_EDITOR_INPUT_TEXT,
    RG_EDITOR_INPUT_MOUSE_MOVE,
    RG_EDITOR_INPUT_MOUSE_BUTTON,
    RG_EDITOR_INPUT_MOUSE_WHEEL,
} RgEditorInputType;

typedef struct RgEditorInputEvent
{
    RgEditorInputType type;
    int32_t           key;
    RgBool32          down;
    int32_t           button;
    uint32_t          modifiers;
    float             x;
    float             y;
    float             dx;
    float             dy;
    float             wheel;
    char              text[ 32 ];
} RgEditorInputEvent;

typedef struct RgEditorStatus
{
    RgBool32 available;
    RgBool32 active;
    RgBool32 workspaceOpen;
    RgBool32 wantsInput;
    RgBool32 wantsCursor;
    RgBool32 hasUnsavedChanges;
    uint32_t mapSerial;
    char     mapName[ 64 ];
    char     message[ 256 ];
} RgEditorStatus;

typedef enum RgEditorMode
{
    RG_EDITOR_MODE_MAP = 1,
    RG_EDITOR_MODE_CVARS = 2,
} RgEditorMode;

typedef enum RgEditorCvarType
{
    RG_EDITOR_CVAR_BOOL = 0,
    RG_EDITOR_CVAR_INT,
    RG_EDITOR_CVAR_FLOAT,
    // three floats stored as an "x y z" string; needs pfnGetString / pfnSetString
    RG_EDITOR_CVAR_VEC3,
} RgEditorCvarType;

typedef struct RgEditorCvarDescriptor
{
    const char*      pName;
    const char*      pLabel;
    const char*      pCategory;
    RgEditorCvarType type;
    float            defaultValue;
    float            minimum;
    float            maximum;
    float            step;
    const char*      pFormat;
} RgEditorCvarDescriptor;

struct map_edit_state_s;

typedef struct RgEditorCvarHost
{
    void*                         pUserData;
    const RgEditorCvarDescriptor* pDescriptors;
    uint32_t                      descriptorCount;
    RgBool32( RGCONV* pfnGetValue )( void* pUserData, const char* pName, float* pValue );
    RgBool32( RGCONV* pfnSetValue )( void* pUserData, const char* pName, float value );
    void( RGCONV* pfnCommit )( void* pUserData );
    // Optional: string access (for RG_EDITOR_CVAR_VEC3).
    RgBool32( RGCONV* pfnGetString )( void* pUserData, const char* pName, char* pBuffer, uint32_t bufferSize );
    RgBool32( RGCONV* pfnSetString )( void* pUserData, const char* pName, const char* pValue );
    // Optional: run a console command.
    void( RGCONV* pfnCommand )( void* pUserData, const char* pCommand );
    // Optional: newline-separated names of look presets (applied with "exec looks/<name>.cfg").
    uint32_t( RGCONV* pfnListLookPresets )( void* pUserData, char* pBuffer, uint32_t bufferSize );
    // Optional: the map that is edited, see shared/map_edit.h. Valid until the next call.
    const struct map_edit_state_s*( RGCONV* pfnGetMapState )( void* pUserData );
} RgEditorCvarHost;

RGAPI RgResult RGCONV rgEditorSetEnabled( RgInstance instance, RgBool32 enabled );
RGAPI RgResult RGCONV rgEditorSetMode( RgInstance instance, RgEditorMode mode );
RGAPI RgResult RGCONV rgEditorSetCvarHost( RgInstance instance,
                                           const RgEditorCvarHost* pHost );
RGAPI RgBool32 RGCONV rgEditorSubmitInput( RgInstance instance,
                                           const RgEditorInputEvent* pEvent );
RGAPI RgResult RGCONV rgEditorGetStatus( RgInstance instance, RgEditorStatus* pStatus );
RGAPI RgResult RGCONV rgEditorRetrySave( RgInstance instance );

// The weather of the current sky preset, as of the last rgDrawFrame: for sounds and gameplay.
typedef struct RgWeatherState
{
    float    rain;          // 0..1 how hard it rains (the preset's)
    float    stormWind;     // 0..1
    float    flash;         // current lightning flash, 0..1
    uint32_t strikeCount;   // increases with every lightning strike
    float    strikeDistance;// 0 (overhead) .. 1 (far away): thunder comes later and softer
    float    strikeAge;     // seconds since the last strike began
    uint32_t rainKind;      // 0 heavy, 1 soft rain, 2 drizzle
} RgWeatherState;
RGAPI RgResult RGCONV rgUtilGetWeather( RgInstance instance, RgWeatherState* pState );

// How full the buffers for ray traced geometry are. "Moving" is what was uploaded since rgStartFrame.
typedef struct RgGeometryCounts
{
    uint32_t geometries;        // moving
    uint32_t geometriesMax;
    uint32_t vertices;
    uint32_t verticesMax;
    uint32_t indices;
    uint32_t indicesMax;
    uint32_t mapGeometries;     // of the map, they stay
    uint32_t mapGeometriesMax;
    uint32_t leftOut;           // moving ones that had no room
} RgGeometryCounts;
RGAPI RgResult RGCONV rgUtilGetGeometryCounts( RgInstance instance, RgGeometryCounts* pCounts );
// The geometry of a map without a scene file. It is copied, and becomes static geometry when a frame with this
// RgStartFrameInfo::pMapName starts. From then on rgUtilIsStaticMeshLoaded is true for the mesh, and what is
// uploaded for it every frame is ignored. Call it at each map start: the same geometry again costs nothing.
// pLookLikeMap, or null: this other map's weather and settings are used where the map has none of its own.
// bakeKey: any number that changes with the lights of the map. The indirect light is baked again when it or the geometry did.
// 0: nothing is baked, the map is being edited.
// pPlants, or null: trees and forest edges of other maps (rt/scenes/<map>/) that grow in this one, unless it has its own:
// a line "<map> <x> <y> <z> <yaw>" for each, and "<map>*<n> *<m>" if what was brush model n of that map is m here.
RGAPI RgResult RGCONV rgProvideMapGeometry( RgInstance                 instance,
                                            const char*                pMapName,
                                            const char*                pLookLikeMap,
                                            const char*                pPlants,
                                            uint32_t                   bakeKey,
                                            const RgMeshInfo*          pMesh,
                                            const RgMeshPrimitiveInfo* pPrimitives,
                                            uint32_t                   primitiveCount );
RGAPI RgBool32 RGCONV rgUtilIsStaticMeshLoaded( RgInstance instance, const char* pMeshName );

// A place that burns. Units are those of the world.
typedef struct RgFireCell
{
    RgFloat3D position;     // the fuel: the bottom of the flame
    float     radius;
    float     height;
    float     intensity;    // 0..1
    float     smoke;        // 0..1
    float     seed;         // any number, another one for each flame
    RgFloat3D lean;         // how far the tip is pushed sideways
    float     ceiling;      // free height above it
    float     clearance[ 8 ]; // free space around it, every 45 degrees from +x: flames don't reach through walls
} RgFireCell;
typedef struct RgFireInfo
{
    const RgFireCell* pCells;   // at most 512
    uint32_t          cellCount;
    float             time;     // of the game: the flames stand still when it is paused
    float             brightness;
    float             smoke;    // multiplier, 0: none, which is faster
    float             detail;   // 0..1: how torn the flames are
    float             haze;     // how much hot air bends the picture
    RgFloat3D         wind;     // units per second
    uint32_t          steps;    // along each ray through a fire
    uint32_t          emberCount;
    float             emberSize;
    float             emberBrightness;
    RgFloat3D         colorHot;
    RgFloat3D         colorMid;
    RgFloat3D         colorCool;
    RgFloat3D         colorSmoke;
    float             smokeAmbient;
} RgFireInfo;
// What burns in the next rgDrawFrame. The cells are copied.
RGAPI RgResult RGCONV rgProvideFire( RgInstance instance, const RgFireInfo* pInfo );



typedef enum RgUtilImScratchTopology
{
    RG_UTIL_IM_SCRATCH_TOPOLOGY_TRIANGLES,
    RG_UTIL_IM_SCRATCH_TOPOLOGY_TRIANGLE_STRIP,
    RG_UTIL_IM_SCRATCH_TOPOLOGY_TRIANGLE_FAN,
    RG_UTIL_IM_SCRATCH_TOPOLOGY_QUADS,
} RgUtilImScratchTopology;

RGAPI RgPrimitiveVertex* RGCONV rgUtilScratchAllocForVertices( RgInstance instance, uint32_t vertexCount );
RGAPI void RGCONV               rgUtilScratchFree( RgInstance instance, const RgPrimitiveVertex* pPointer );
RGAPI void RGCONV               rgUtilScratchGetIndices( RgInstance instance, RgUtilImScratchTopology topology, uint32_t vertexCount, const uint32_t** ppOutIndices, uint32_t* pOutIndexCount );

RGAPI void RGCONV               rgUtilImScratchClear( RgInstance instance );
RGAPI void RGCONV               rgUtilImScratchStart( RgInstance instance, RgUtilImScratchTopology topology );
RGAPI void RGCONV               rgUtilImScratchVertex( RgInstance instance, float x, float y, float z );            // Push vertex to a list
RGAPI void RGCONV               rgUtilImScratchNormal( RgInstance instance, float x, float y, float z );
RGAPI void RGCONV               rgUtilImScratchTexCoord( RgInstance instance, float u, float v );
RGAPI void RGCONV               rgUtilImScratchTexCoord_Layer1( RgInstance instance, float u, float v );
RGAPI void RGCONV               rgUtilImScratchTexCoord_Layer2( RgInstance instance, float u, float v );
RGAPI void RGCONV               rgUtilImScratchTexCoord_Layer3( RgInstance instance, float u, float v );
RGAPI void RGCONV               rgUtilImScratchColor( RgInstance instance, RgColor4DPacked32 color );
// Append a whole indexed triangle list at once, outside Start/End. Indices are local to
// pVertices and already in the final winding. pTexCoordLayer1: per vertex, or null.
RGAPI void RGCONV  rgUtilImScratchTriangles( RgInstance instance, const RgPrimitiveVertex* pVertices, uint32_t vertexCount, const uint32_t* pIndices, uint32_t indexCount, const RgFloat2D* pTexCoordLayer1 );
RGAPI void RGCONV               rgUtilImScratchEnd( RgInstance instance );
RGAPI void RGCONV               rgUtilImScratchSetToPrimitive( RgInstance instance, RgMeshPrimitiveInfo* pTarget ); // Set accumulated vertices to pTarget

RGAPI RgBool32 RGCONV           rgUtilIsUpscaleTechniqueAvailable( RgInstance instance, RgRenderUpscaleTechnique technique );
RGAPI const char* RGCONV        rgUtilGetResultDescription( RgResult result );
RGAPI RgColor4DPacked32 RGCONV  rgUtilPackColorByte4D( uint8_t r, uint8_t g, uint8_t b, uint8_t a );
RGAPI RgColor4DPacked32 RGCONV  rgUtilPackColorFloat4D( float r, float g, float b, float a );
RGAPI void RGCONV               rgUtilExportAsTGA( RgInstance instance, const void* pPixels, uint32_t width, uint32_t height, const char* pPath );

// Benchmark harness. Begin starts collecting per-frame GPU timestamps; End appends one
// summary row (avg/percentiles of GPU frame time and pipeline stages) to a CSV file.
// RequestCapture writes the next fully composed frame (including HUD) as a PNG.
RGAPI RgResult RGCONV           rgUtilBenchmarkBegin( RgInstance instance, const char* pLabel );
RGAPI RgResult RGCONV           rgUtilBenchmarkEnd( RgInstance instance, const char* pCsvPath, const char* pMapName, const char* pConfig );
RGAPI RgResult RGCONV           rgUtilRequestCapture( RgInstance instance, const char* pPngPath );
// Human-readable name of the active upscaler provider, e.g. "FSR 4.1.2". Empty if none.
RGAPI const char* RGCONV        rgUtilGetUpscalerName( RgInstance instance );
// Name of the active frame generation provider. Empty if frame generation is not active.
RGAPI const char* RGCONV        rgUtilGetFrameGenerationName( RgInstance instance );

#ifdef __cplusplus
}
#endif

#endif // RTGL1_H_
