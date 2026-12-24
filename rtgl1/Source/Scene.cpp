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

#include "Benchmark.h"
#include "Scene.h"
#include "Vegetation.h"
#include <algorithm>

#include "CmdLabel.h"
#include "GeomInfoManager.h"
#include "GltfExporter.h"
#include "GltfImporter.h"
#include "TextureManager.h"
#include "TextureMeta.h"
#include "Utils.h"
#include "RgException.h"
#include "UniqueID.h"

#include "Generated/ShaderCommonC.h"

#include <numeric>

RTGL1::Scene::Scene( VkDevice                                _device,
                     const PhysicalDevice&                   _physDevice,
                     std::shared_ptr< MemoryAllocator >&     _allocator,
                     std::shared_ptr< CommandBufferManager > _cmdManager,
                     const GlobalUniform&                    _uniform,
                     const ShaderManager&                    _shaderManager,
                     bool                                    _enableTexCoordLayer1,
                     bool                                    _enableTexCoordLayer2,
                     bool                                    _enableTexCoordLayer3 )
{
    VertexCollectorFilterTypeFlags_Init();

    geomInfoMgr = std::make_shared< GeomInfoManager >( _device, _allocator );

    asManager = std::make_shared< ASManager >( _device,
                                               _physDevice,
                                               _allocator,
                                               std::move( _cmdManager ),
                                               geomInfoMgr,
                                               _enableTexCoordLayer1,
                                               _enableTexCoordLayer2,
                                               _enableTexCoordLayer3 );

    vertPreproc =
        std::make_shared< VertexPreprocessing >( _device, _uniform, *asManager, _shaderManager );
}

void RTGL1::Scene::PrepareForFrame( VkCommandBuffer cmd,
                                    uint32_t        frameIndex,
                                    bool            _ignoreExternalGeometry )
{
    assert( !makingDynamic );
    assert( !makingStatic );
    this->ignoreExternalGeometry = _ignoreExternalGeometry;

    geomInfoMgr->PrepareForFrame( frameIndex );

    makingDynamic = asManager->BeginDynamicGeometry( cmd, frameIndex );
    dynamicUniqueIDs.clear();
    mapLights.clear();
    placedLights.clear();
    dynamicPickPrimitives.clear();
    editorDynamicCaptureThisFrame = editorDynamicCaptureRequested;
    editorDynamicCaptureRequested = false;
}

void RTGL1::Scene::SubmitForFrame( VkCommandBuffer                         cmd,
                                   uint32_t                                frameIndex,
                                   const std::shared_ptr< GlobalUniform >& uniform,
                                   uint32_t uniformData_rayCullMaskWorld,
                                   bool     allowGeometryWithSkyFlag,
                                   bool     disableRTGeometry )
{
    // always submit dynamic geometry on the frame ending
    asManager->SubmitDynamicGeometry( makingDynamic, cmd, frameIndex );
    if( g_benchmark )
    {
        g_benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_SCENE_DYN );
    }

    const bool newGrass     = asManager->StreamGrass( cmd, frameIndex, uniform->GetData()->cameraPosition );
    bool       grassIsMoved = false;

    // grass wind: move the blade tips, refit their BLAS (once more at strength 0, to rest)
    if( !asManager->GetWindRanges().empty() && ( wind.strength > 0 || windWasActive ) &&
        asManager->SelectWindRanges( uniform->GetData()->cameraPosition, windRadius ) )
    {
        vertPreproc->AnimateWind( cmd,
                                  frameIndex,
                                  *uniform,
                                  *asManager,
                                  wind.time,
                                  wind.strength,
                                  wind.speed,
                                  wind.directionDeg,
                                  wind.gust );
        grassIsMoved  = true;
        windWasActive = wind.strength > 0;
    }
    if( newGrass || grassIsMoved )
    {
        asManager->RefitWindBLAS( cmd, grassIsMoved );
    }
    if( g_benchmark )
    {
        g_benchmark->WriteMark( cmd, frameIndex, Benchmark::MARK_SCENE_WIND );
    }


    // copy geom and tri infos to device-local
    geomInfoMgr->CopyFromStaging( cmd, frameIndex );


    // editor-placed trees
    asManager->ApplyPendingTaggedInstances();

    // vegetation on moving brush entities: entity transform * (world at rest -> its model space)
    for( Mover& m : movers )
    {
        for( const auto& [ model, e ] : moverPending )
        {
            if( model != m.brushModel )
            {
                continue;
            }
            RgTransform t = e;
            for( int r = 0; r < 3; r++ )
            {
                t.matrix[ r ][ 3 ] -= e.matrix[ r ][ 0 ] * m.restOrigin[ 0 ] + e.matrix[ r ][ 1 ] * m.restOrigin[ 1 ] +
                                      e.matrix[ r ][ 2 ] * m.restOrigin[ 2 ];
            }
            asManager->SetTaggedTransform( m.tag, t );
            if( !m.logged )
            {
                m.logged = true;
                debug::Info( "Vegetation follows moving brush entity *{}", m.brushModel );
            }
        }
    }

    // prepare tlas infos, and fill uniform with info about that tlas
    const auto [ prepare, push ] = asManager->PrepareForBuildingTLAS( frameIndex,
                                                                      *uniform->GetData(),
                                                                      uniformData_rayCullMaskWorld,
                                                                      allowGeometryWithSkyFlag,
                                                                      disableRTGeometry,
                                                                      ignoreExternalGeometry );

    // upload uniform data
    uniform->Upload( cmd, frameIndex );


    vertPreproc->Preprocess(
        cmd, frameIndex, VERT_PREPROC_MODE_ONLY_DYNAMIC, *uniform, *asManager, push );


    asManager->BuildTLAS( cmd, frameIndex, prepare );
}

RTGL1::UploadResult RTGL1::Scene::UploadPrimitive( uint32_t                   frameIndex,
                                                   const RgMeshInfo&          mesh,
                                                   const RgMeshPrimitiveInfo& primitive,
                                                   const TextureManager&      textureManager,
                                                   bool                       isStatic )
{
    uint64_t uniqueID = UniqueID::MakeForPrimitive( mesh, primitive );

    if( !isStatic )
    {
        if( !ignoreExternalGeometry )
        {
            if( mesh.isExportable )
            {
                // if dynamic-exportable was already uploaded
                // (i.e. found a matching mesh inside a static scene)
                // otherwise, continue as dynamic
                if( StaticMeshExists( mesh ) )
                {
                    return UploadResult::ExportableStatic;
                }
            }
        }
    }

    if( !InsertPrimitiveInfo( uniqueID, isStatic, mesh, primitive ) )
    {
        return UploadResult::Fail;
    }

    if( !asManager->AddMeshPrimitive(
            frameIndex, mesh, primitive, uniqueID, isStatic, textureManager, *geomInfoMgr ) )
    {
        return UploadResult::Fail;
    }

    CapturePickPrimitive( mesh, primitive, isStatic );

    return isStatic
               ? ( mesh.isExportable ? UploadResult::ExportableStatic : UploadResult::Static )
               : ( mesh.isExportable ? UploadResult::ExportableDynamic : UploadResult::Dynamic );
}

RTGL1::UploadResult RTGL1::Scene::UploadLight( uint32_t               frameIndex,
                                               const GenericLightPtr& light,
                                               LightManager*          lightManager,
                                               bool                   isStatic )
{
    bool isExportable =
        std::visit( []( auto&& specific ) { return specific->isExportable; }, light );

    if( !isStatic )
    {
        const bool placed = std::visit(
            []( auto&& specific ) { return specific->extra.exists && specific->extra.placed; }, light );
        if( placed )
        {
            std::visit( [ this ]( auto&& specific ) { placedLights.push_back( *specific ); }, light );
        }
        else if( isExportable )
        {
            std::visit( [ this ]( auto&& specific ) { mapLights.push_back( *specific ); }, light );

            if( StaticLightExists( light ) )
            {
                return UploadResult::ExportableStatic;
            }
        }
    }

    if( !InsertLightInfo( isStatic, light ) )
    {
        return UploadResult::Fail;
    }

    std::visit(
        [ & ]( auto&& specific ) {
            // adding static to light manager is done separately in SubmitStaticLights
            if( !isStatic )
            {
                assert( lightManager );
                lightManager->Add( frameIndex, *specific );
            }
        },
        light );

    return isStatic ? ( isExportable ? UploadResult::ExportableStatic : UploadResult::Static )
                    : ( isExportable ? UploadResult::ExportableDynamic : UploadResult::Dynamic );
}

void RTGL1::Scene::UploadGrass( std::vector< GrassPatch >&& patches, uint32_t maxBlades, const TextureManager& textureManager )
{
    assert( makingStatic );
    asManager->SetGrass( std::move( patches ), maxBlades, textureManager );
}

std::optional< uint32_t > RTGL1::Scene::UploadInstancedModel( std::span< const RgMeshPrimitiveInfo > parts,
                                                             const TextureManager& textureManager,
                                                             bool                  windAnimated,
                                                             bool                  grass )
{
    if( !makingStatic )
    {
        assert( 0 );
        return std::nullopt;
    }
    return asManager->AddInstancedModel( parts, textureManager, windAnimated, grass );
}

void RTGL1::Scene::SetMoverTransforms( std::span< const std::pair< uint32_t, RgTransform > > entityTransforms )
{
    moverPending.assign( entityTransforms.begin(), entityTransforms.end() );
}

bool RTGL1::Scene::AddModelInstance( uint32_t model, const RgTransform& transform, uint32_t tag )
{
    if( !makingStatic )
    {
        assert( 0 );
        return false;
    }
    return asManager->AddModelInstance( model, transform, tag );
}

const RTGL1::VegetationTreeModel* RTGL1::Scene::FindTreeModel( std::string_view name ) const
{
    for( const auto& m : treeEdit.catalog )
    {
        if( m.name == name )
        {
            return &m;
        }
    }
    return nullptr;
}

void RTGL1::Scene::ApplyTreeEdits( const TreePlacement* preview )
{
    std::vector< std::pair< uint32_t, RgTransform > > list;
    for( const TreePlacement& t : treeEdit.trees )
    {
        if( const auto* m = FindTreeModel( t.model ) )
        {
            list.emplace_back( m->model, TreePlacementTransform( *m, t ) );
        }
    }
    asManager->ReplaceTaggedInstances( 1, list );

    std::vector< std::pair< uint32_t, RgTransform > > pv;
    if( preview )
    {
        if( const auto* m = FindTreeModel( preview->model ) )
        {
            pv.emplace_back( m->model, TreePlacementTransform( *m, *preview ) );
        }
    }
    asManager->ReplaceTaggedInstances( 2, pv );
}

void RTGL1::Scene::SubmitStaticLights( uint32_t          frameIndex,
                                       LightManager&     lightManager,
                                       bool              isUnderwater,
                                       RgColor4DPacked32 underwaterColor ) const
{
    const auto& lights = editorLights ? *editorLights : staticLights;
    for( const GenericLight& l : lights )
    {
        std::visit(
            [ & ]< typename T >( const T& specific ) {

                // SHIPPING HACK - BEGIN: tint sun if underwater
                if constexpr( std::is_same_v< RgDirectionalLightUploadInfo, T > )
                {
                    if( isUnderwater )
                    {
                        RgDirectionalLightUploadInfo tinted = specific;

                        tinted.color = underwaterColor;

                        lightManager.Add( frameIndex, tinted );
                        return;
                    }
                }
                // SHIPPING HACK - END

                lightManager.Add( frameIndex, specific );
            },
            l );
    }
}

bool RTGL1::Scene::InsertPrimitiveInfo( uint64_t                   uniqueID,
                                        bool                       isStatic,
                                        const RgMeshInfo&          mesh,
                                        const RgMeshPrimitiveInfo& primitive )
{
    if( isStatic )
    {
        assert( !Utils::IsCstrEmpty( mesh.pMeshName ) );
        if( !Utils::IsCstrEmpty( mesh.pMeshName ) )
        {
            staticMeshNames.emplace( mesh.pMeshName );
        }

        if( !dynamicUniqueIDs.contains( uniqueID ) )
        {
            auto [ iter, isNew ] = staticUniqueIDs.emplace( uniqueID );
            if( isNew )
            {
                return true;
            }
        }
    }
    else
    {
        if( !staticUniqueIDs.contains( uniqueID ) )
        {
            auto [ iter, isNew ] = dynamicUniqueIDs.emplace( uniqueID );
            if( isNew )
            {
                return true;
            }
        }
    }

    debug::Warning( "Mesh primitive ({}->{}) with ID ({}->{}): "
                    "Trying to upload but a primitive with the same ID already exists",
                    Utils::SafeCstr( mesh.pMeshName ),
                    Utils::SafeCstr( primitive.pPrimitiveNameInMesh ),
                    mesh.uniqueObjectID,
                    primitive.primitiveIndexInMesh );
    return false;
}

bool RTGL1::Scene::InsertLightInfo( bool isStatic, const GenericLightPtr& light )
{
    constexpr auto getIdFromRef = []( const GenericLight& l ) -> uint64_t {
        return std::visit( []( auto&& specific ) { return specific.uniqueID; }, l );
    };
    constexpr auto getId = []( const GenericLightPtr& l ) -> uint64_t {
        return std::visit( []( auto&& specific ) { return specific->uniqueID; }, l );
    };

    if( isStatic )
    {
        // just check that there's no id collision
        auto foundSameId =
            std::ranges::find_if( staticLights, [ &light, getIdFromRef, getId ]( const GenericLight& other ) {
                return getIdFromRef( other ) == getId( light );
            } );

        if( foundSameId != staticLights.end() )
        {
            debug::Warning(
                "Trying add a static light with a uniqueID {} that other light already has",
                getId( light ) );
            return false;
        }

        // add to the list
        std::visit(
            [ this ]( auto&& specific ) { return this->staticLights.push_back( *specific ); },
            light );
        return true;
    }
    else
    {
        return true;
    }
}

void RTGL1::Scene::SetLightmapLayout( std::shared_ptr< LightmapLayout > layout )
{
    lightmapLayout = std::move( layout );
    lightmapGeneration++;
}

void RTGL1::Scene::NewScene( VkCommandBuffer           cmd,
                             uint32_t                  frameIndex,
                             const GltfImporter&       staticScene,
                             TextureManager&           textureManager,
                             const TextureMetaManager& textureMeta,
                             MapGeometry*              mapGeometry )
{
    mapGeometryLights.clear();
    staticUniqueIDs.clear();
    movers.clear();
    staticMeshNames.clear();
    staticLights.clear();
    staticPickPrimitives.clear();
    editorLights.reset();
    treeEdit = {};
    SetGroundGrid( {} );
    SetLightmapLayout( nullptr );
    hiddenTextures.clear();

    textureManager.FreeAllImportedMaterials( frameIndex );

    assert( !makingStatic );
    makingStatic = asManager->BeginStaticGeometry();

    if( staticScene || mapGeometry )
    {
        staticScene.UploadToScene( cmd, frameIndex, *this, textureManager, textureMeta, mapGeometry );
    }
    else
    {
        debug::Info( "New scene is empty" );
    }

    debug::Info( "Rebuilding static geometry. Waiting device idle..." );
    asManager->SubmitStaticGeometry( makingStatic );

    debug::Info( "Static geometry was rebuilt" );
}

void RTGL1::Scene::UploadMapGeometry( uint32_t                  frameIndex,
                                      MapGeometry&              geometry,
                                      const TextureManager&     textureManager,
                                      const TextureMetaManager& textureMeta,
                                      float                     oneGameUnitInMeters,
                                      const HiddenTriangle&     hidden,
                                      const std::filesystem::path& lightmapFile )
{
    const RgMeshInfo mesh = {
        .uniqueObjectID = geometry.uniqueObjectID,
        .pMeshName      = geometry.meshName.c_str(),
        .transform      = geometry.transform,
        .isExportable   = true,
    };
    size_t                                       triangles = 0;
    std::vector< RgSpotLightUploadInfo >         lights;

    // also when all of it is sent every frame, because it is being edited
    staticMeshNames.emplace( geometry.meshName );
    std::vector< PositionNormal > temp;

    if( !geometry.lightmap )
    {
        // with all triangles, also the ones that vegetation hides: so that editing it keeps the baked light valid
        std::vector< LightmapPrimitive > parts;
        for( const MapGeometry::Primitive& src : geometry.primitives )
        {
            parts.push_back( { .vertices = src.vertices, .indices = src.indices, .transform = geometry.transform } );
        }
        auto layout = std::make_shared< LightmapLayout >();
        // 0: it is being edited, a baked light would be wrong a moment later
        if( geometry.bakeKey != 0 && UnwrapLightmap( parts, 2048, geometry.mapName, *layout, true ) )
        {
            for( size_t i = 0; i < parts.size(); i++ )
            {
                geometry.primitives[ i ].vertices   = std::move( parts[ i ].vertices );
                geometry.primitives[ i ].indices    = std::move( parts[ i ].indices );
                geometry.primitives[ i ].lightmapUV = std::move( parts[ i ].lightmapUV );
            }
            layout->hash          = ( layout->hash ^ geometry.bakeKey ) * 1099511628211ull;
            layout->filePath      = lightmapFile;
            layout->bakeIfMissing = true;
        }
        geometry.lightmap = std::move( layout );
    }
    if( geometry.lightmap->width > 0 )
    {
        SetLightmapLayout( geometry.lightmap );
    }

    for( MapGeometry::Primitive& src : geometry.primitives )
    {
        src.textures = textureManager.GetMaterialTextures( src.textureName.c_str() );
        if( src.flags & RG_MESH_PRIMITIVE_GROUND_ONLY )
        {
            continue;
        }

        // as the game made it: the rules for textures may be different in the next rebuild
        auto                    vertices = src.vertices;
        std::vector< uint32_t > indices;
        indices.reserve( src.indices.size() );
        for( size_t t = 0; t + 2 < src.indices.size(); t += 3 )
        {
            RgFloat3D centre{};
            for( size_t k = t; k < t + 3; k++ )
            {
                for( int a = 0; a < 3; a++ )
                {
                    centre.data[ a ] += vertices[ src.indices[ k ] ].position[ a ] / 3;
                }
            }
            if( !hidden( src.textureName, centre ) )
            {
                indices.insert( indices.end(), &src.indices[ t ], &src.indices[ t ] + 3 );
            }
        }
        if( indices.empty() )
        {
            continue;
        }
        RgEditorInfo        editor   = {};
        if( src.lightmapUV.size() == vertices.size() )
        {
            editor.layer1Exists = true;
            editor.layer1       = {
                      .pTexCoord    = src.lightmapUV.data(),
                      .pTextureName = nullptr,
                      .blend        = RG_TEXTURE_LAYER_BLEND_TYPE_SHADE,
                      .color        = rgUtilPackColorByte4D( 255, 255, 255, 255 ),
            };
        }
        RgMeshPrimitiveInfo prim     = {
                .pPrimitiveNameInMesh = src.name.c_str(),
                .primitiveIndexInMesh = src.index,
                .flags                = src.flags,
                .pVertices            = vertices.data(),
                .vertexCount          = uint32_t( vertices.size() ),
                .pIndices             = indices.data(),
                .indexCount           = uint32_t( indices.size() ),
                .pTextureName         = src.textureName.c_str(),
                .textureFrame         = 0,
                .color                = src.color,
                .emissive             = src.emissive,
                .pEditorInfo          = &editor,
        };
        if( !textureMeta.Modify( prim, editor, true ) )
        {
            continue;
        }

        // as for the scenes of the other maps
        const auto  meta  = textureMeta.Access( src.textureName.c_str() );
        const float angle = meta ? meta->smoothNormalsAngle : TextureMeta{}.smoothNormalsAngle;
        if( angle > 0.0f && !( meta && meta->forceGenerateNormals ) &&
            !( prim.flags & RG_MESH_PRIMITIVE_FORCE_EXACT_NORMALS ) )
        {
            SmoothNormals( vertices, indices, std::cos( Utils::DegToRad( angle ) ) );
            prim.flags |= RG_MESH_PRIMITIVE_DONT_GENERATE_NORMALS;
        }

        if( UploadPrimitive( frameIndex, mesh, prim, textureManager, true ) == UploadResult::Fail )
        {
            debug::Warning( "Map geometry: can't upload {} triangles with the texture {}",
                            indices.size() / 3,
                            src.textureName );
            continue;
        }
        triangles += indices.size() / 3;

        if( editor.attachedLightExists && editor.attachedLightEvenOnDynamic )
        {
            editor.attachedLight.intensity =
                Utils::IntensityFromNonMetric( editor.attachedLight.intensity, oneGameUnitInMeters );
            GltfExporter::MakeLightsForPrimitiveDynamic( mesh, prim, oneGameUnitInMeters, temp, lights );
            for( RgSpotLightUploadInfo& l : lights )
            {
                const auto hash =
                    std::hash< std::string >{}( geometry.meshName + src.textureName +
                                                std::to_string( mapGeometryLights.size() ) );
                l.uniqueID     = uint64_t( hash % UINT32_MAX ) << 16ull;
                l.isExportable = false;
                mapGeometryLights.push_back( l );
            }
            temp.clear();
            lights.clear();
        }
    }
    debug::Info( "Map geometry: {} triangles in {} parts", triangles, geometry.primitives.size() );
}

const std::shared_ptr< RTGL1::ASManager >& RTGL1::Scene::GetASManager()
{
    return asManager;
}

const std::shared_ptr< RTGL1::VertexPreprocessing >& RTGL1::Scene::GetVertexPreprocessing()
{
    return vertPreproc;
}

std::optional< uint64_t > RTGL1::Scene::TryGetVolumetricLight(
    const RgDrawFrameIlluminationParams& params ) const
{
    auto lightstyles = std::span( params.pLightstyleValues, params.lightstyleValuesCount );

    const auto& lights = editorLights ? *editorLights : staticLights;
    if( auto best = LightManager::TryGetVolumetricLight( lights, lightstyles ) )
    {
        return best;
    }

    // if nothing, just try find sun
    for( const GenericLight& var : lights )
    {
        if( auto sun = std::get_if< RgDirectionalLightUploadInfo >( &var ) )
        {
            return sun->uniqueID;
        }
    }

    return std::nullopt;
}

bool RTGL1::Scene::StaticMeshExists( const RgMeshInfo& mesh ) const
{
    if( Utils::IsCstrEmpty( mesh.pMeshName ) )
    {
        return false;
    }

    // TODO: actually, need to consider RgMeshInfo::uniqueObjectID,
    // as there might be different instances of the same mesh
    return staticMeshNames.contains( std::string( mesh.pMeshName ) );
}

bool RTGL1::Scene::StaticLightExists( const GenericLightPtr& light ) const
{
    std::visit( []( auto&& specific ) { assert( specific->isExportable ); }, light );

    // TODO: compare ID-s?
    return editorLights ? true : !staticLights.empty();
}

void RTGL1::Scene::SetEditorLights( std::optional< std::vector< GenericLight > > lights )
{
    editorLights = std::move( lights );
}

void RTGL1::Scene::SetEditorCaptureEnabled( bool enabled )
{
    editorCaptureEnabled = enabled;
    if( !enabled )
    {
        staticPickPrimitives.clear();
        dynamicPickPrimitives.clear();
        editorLights.reset();
        editorDynamicCaptureRequested = false;
        editorDynamicCaptureThisFrame = false;
    }
}

void RTGL1::Scene::RequestEditorDynamicCapture()
{
    editorDynamicCaptureRequested = editorCaptureEnabled;
}

void RTGL1::Scene::CapturePickPrimitive( const RgMeshInfo&          mesh,
                                         const RgMeshPrimitiveInfo& primitive,
                                         bool                       isStatic )
{
    if( !editorCaptureEnabled || ( !isStatic && !editorDynamicCaptureThisFrame ) ||
        primitive.pVertices == nullptr || primitive.vertexCount == 0 )
    {
        return;
    }

    PickPrimitive captured{
        .uniqueObjectID = mesh.uniqueObjectID,
        .primitiveIndex = primitive.primitiveIndexInMesh,
        .meshName = Utils::SafeCstr( mesh.pMeshName ),
        .primitiveName = Utils::SafeCstr( primitive.pPrimitiveNameInMesh ),
        .textureName = Utils::SafeCstr( primitive.pTextureName ),
        .flags = primitive.flags,
        .rasterized = false,
    };
    captured.positions.reserve( primitive.vertexCount );
    for( uint32_t i = 0; i < primitive.vertexCount; i++ )
    {
        const auto& p = primitive.pVertices[ i ].position;
        captured.positions.push_back(
            Utils::ApplyTransform( mesh.transform, RgFloat3D{ p[ 0 ], p[ 1 ], p[ 2 ] } ) );
    }
    if( primitive.pIndices && primitive.indexCount > 0 )
    {
        captured.indices.assign( primitive.pIndices, primitive.pIndices + primitive.indexCount );
    }
    else
    {
        captured.indices.resize( primitive.vertexCount );
        std::iota( captured.indices.begin(), captured.indices.end(), 0u );
    }
    ( isStatic ? staticPickPrimitives : dynamicPickPrimitives ).push_back( std::move( captured ) );
}


RTGL1::SceneImportExport::SceneImportExport( std::filesystem::path _scenesFolder,
                                             const RgFloat3D&      _worldUp,
                                             const RgFloat3D&      _worldForward,
                                             const float&          _worldScale )
    : scenesFolder( std::move( _scenesFolder ) )
    , worldUp( Utils::SafeNormalize( _worldUp, { 0, 1, 0 } ) )
    , worldForward( Utils::SafeNormalize( _worldForward, { 0, 0, 1 } ) )
    , worldScale( std::max( 0.0f, _worldScale ) )
{
}

void RTGL1::SceneImportExport::PrepareForFrame()
{
    if( exportRequested )
    {
        exporter        = std::make_unique< GltfExporter >( MakeWorldTransform(), GetWorldScale() );
        exportRequested = false;
    }
}

void RTGL1::SceneImportExport::CheckForNewScene( std::string_view    mapName,
                                                 VkCommandBuffer     cmd,
                                                 uint32_t            frameIndex,
                                                 Scene&              scene,
                                                 TextureManager&     textureManager,
                                                 TextureMetaManager& textureMeta )
{
    const bool hasGeometry = mapGeometry && mapGeometry->mapName == mapName;
    if( hasGeometry && currentMap == mapName )
    {
        // the static geometry refers to textures by their slots, and the game may have loaded them again
        for( const auto& p : mapGeometry->primitives )
        {
            const MaterialTextures now = textureManager.GetMaterialTextures( p.textureName.c_str() );
            if( !std::ranges::equal( now.indices, p.textures.indices ) )
            {
                reimportRequested = true;
                break;
            }
        }
    }

    if( currentMap != mapName || reimportRequested )
    {
        reimportRequested = false;
        debug::Verbose( "Starting new scene..." );

        currentMap = mapName;

        // before importer, as it relies on texture properties
        textureMeta.RereadFromFiles( GetImportMapName() );

        {
            auto staticScene = GltfImporter(
                GetImportMapName().empty() ? std::filesystem::path{} : MakeGltfPath( GetImportMapName() ),
                MakeWorldTransform(), GetWorldScale() );

            scene.NewScene( cmd,
                            frameIndex,
                            staticScene,
                            textureManager,
                            textureMeta,
                            hasGeometry ? mapGeometry.get() : nullptr );
        }
        debug::Verbose( "New scene is ready" );
    }
}

void RTGL1::SceneImportExport::TryExport( TextureManager& textureManager )
{
    if( exporter )
    {
        exporter->ExportToFiles( MakeGltfPath( GetExportMapName() ), textureManager );
        exporter.reset();
    }
}

std::string_view RTGL1::SceneImportExport::GetLookLikeMap() const
{
    return mapGeometry && mapGeometry->mapName == currentMap ? std::string_view( mapGeometry->lookLikeMap ) : std::string_view{};
}

void RTGL1::SceneImportExport::SetMapGeometry( std::unique_ptr< MapGeometry > geometry )
{
    // the same map again, for example from a saved game: nothing to rebuild
    const auto same = []( const MapGeometry& a, const MapGeometry& b ) {
        return a.mapName == b.mapName && a.lookLikeMap == b.lookLikeMap && a.plants == b.plants &&
               a.meshName == b.meshName && a.uniqueObjectID == b.uniqueObjectID && a.bakeKey == b.bakeKey &&
               a.contentHash == b.contentHash && a.primitives.size() == b.primitives.size();
    };
    if( mapGeometry && geometry && same( *mapGeometry, *geometry ) )
    {
        return;
    }
    mapGeometry = std::move( geometry );
    if( mapGeometry && mapGeometry->mapName == currentMap )
    {
        RequestReimport();
    }
}

void RTGL1::SceneImportExport::RequestReimport()
{
    reimportRequested = true;
}

void RTGL1::SceneImportExport::OnFileChanged( FileType type, const std::filesystem::path& filepath )
{
    if( type == FileType::GLTF && filepath == MakeGltfPath( GetImportMapName() ) )
    {
        debug::Info( "Hot-reloading GLTF..." );
        RequestReimport();
    }
}

RTGL1::GltfExporter* RTGL1::SceneImportExport::TryGetExporter()
{
    return exporter.get();
}

const RgFloat3D& RTGL1::SceneImportExport::GetWorldUp() const
{
    if( dev.worldTransform.enable )
    {
        return dev.worldTransform.up;
    }

    assert( !Utils::IsAlmostZero( worldUp ) );
    return worldUp;
}

const RgFloat3D& RTGL1::SceneImportExport::GetWorldForward() const
{
    if( dev.worldTransform.enable )
    {
        return dev.worldTransform.forward;
    }

    assert( !Utils::IsAlmostZero( worldForward ) );
    return worldForward;
}

float RTGL1::SceneImportExport::GetWorldScale() const
{
    if( dev.worldTransform.enable )
    {
        return dev.worldTransform.scale;
    }

    assert( worldScale >= 0.0f );
    return worldScale;
}

RgTransform RTGL1::SceneImportExport::MakeWorldTransform() const
{
    return Utils::MakeTransform(
        Utils::Normalize( GetWorldUp() ), Utils::Normalize( GetWorldForward() ), GetWorldScale() );
}

std::string_view RTGL1::SceneImportExport::GetImportMapName() const
{
    if( dev.importName.enable )
    {
        dev.importName.value[ std::size( dev.importName.value ) - 1 ] = '\0';
        return dev.importName.value;
    }

    return currentMap;
}

std::string_view RTGL1::SceneImportExport::GetExportMapName() const
{
    if( dev.exportName.enable )
    {
        dev.exportName.value[ std::size( dev.exportName.value ) - 1 ] = '\0';
        return dev.exportName.value;
    }

    return currentMap;
}

std::filesystem::path RTGL1::SceneImportExport::MakeGltfPath( std::string_view mapName )
{
    auto exportName = std::string( mapName );

    std::ranges::replace( exportName, '\\', '_' );
    std::ranges::replace( exportName, '/', '_' );

    return scenesFolder / exportName / ( exportName + ".gltf" );
}

void RTGL1::SceneImportExport::RequestExport()
{
    exportRequested = true;
}

bool RTGL1::Scene::IsHiddenTexture( const char* textureName ) const
{
    if( hiddenTextures.empty() || Utils::IsCstrEmpty( textureName ) )
    {
        return false;
    }
    std::string base = VegetationTextureBaseName( textureName );
    if( base.empty() || base[ 0 ] != '{' )
    {
        return false;
    }
    base.erase( 0, 1 );
    return std::ranges::find( hiddenTextures, base ) != hiddenTextures.end();
}
