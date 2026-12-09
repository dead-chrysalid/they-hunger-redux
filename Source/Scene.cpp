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

#include "Scene.h"

#include "CmdLabel.h"
#include "GeomInfoManager.h"
#include "GltfImporter.h"
#include "RgException.h"
#include "UniqueID.h"

#include "Generated/ShaderCommonC.h"

#include <cstring>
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


    // copy geom and tri infos to device-local
    geomInfoMgr->CopyFromStaging( cmd, frameIndex );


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

    // edge bevels for dynamic hard-edged geometry: computed once per distinct content
    RgMeshPrimitiveInfo bevelPrim;
    const RgMeshPrimitiveInfo* toUpload = &primitive;
    if( !isStatic && ( primitive.flags & RG_MESH_PRIMITIVE_BEVEL_EDGES ) && primitive.vertexCount > 0 &&
        primitive.vertexCount < 65536 )
    {
        uint64_t h   = 1469598103934665603ull;
        auto     mix = [ &h ]( const void* data, size_t size ) {
            const auto* b = static_cast< const uint8_t* >( data );
            for( size_t i = 0; i < size; i++ )
            {
                h = ( h ^ b[ i ] ) * 1099511628211ull;
            }
        };
        for( uint32_t i = 0; i < primitive.vertexCount; i++ )
        {
            mix( primitive.pVertices[ i ].position, sizeof( float ) * 3 );
        }
        if( primitive.pIndices )
        {
            mix( primitive.pIndices, sizeof( uint32_t ) * primitive.indexCount );
        }
        mix( &primitive.vertexCount, sizeof( uint32_t ) );

        auto it = bevelCache.find( h );
        if( it == bevelCache.end() )
        {
            if( bevelCache.size() > 8192 )
            {
                bevelCache.clear();
            }
            BevelCached c;
            MakeBevelVertices( primitive.pVertices,
                               primitive.vertexCount,
                               primitive.pIndices,
                               primitive.indexCount,
                               c.vertices,
                               c.indices );
            it = bevelCache.emplace( h, std::move( c ) ).first;
        }
        BevelCached& c = it->second;
        // texture coordinates / colors may change while positions don't: refresh those
        {
            const uint32_t count = primitive.pIndices ? primitive.indexCount : primitive.vertexCount;
            if( c.vertices.size() == ( count / 3 ) * 3 )
            {
                for( uint32_t k = 0; k < c.vertices.size(); k++ )
                {
                    const uint32_t src = primitive.pIndices ? primitive.pIndices[ k ] : k;
                    const auto&    s   = primitive.pVertices[ src ];
                    auto&          d   = c.vertices[ k ];
                    std::memcpy( d.normal, s.normal, sizeof( d.normal ) );
                    std::memcpy( d.tangent, s.tangent, sizeof( d.tangent ) );
                    std::memcpy( d.texCoord, s.texCoord, sizeof( d.texCoord ) );
                    d.color = s.color;
                }
            }
        }
        if( !c.vertices.empty() )
        {
            bevelPrim             = primitive;
            bevelPrim.pVertices   = c.vertices.data();
            bevelPrim.vertexCount = uint32_t( c.vertices.size() );
            bevelPrim.pIndices    = c.indices.data();
            bevelPrim.indexCount  = uint32_t( c.indices.size() );
            toUpload              = &bevelPrim;
        }
    }
    if( !isStatic && ( toUpload->flags & RG_MESH_PRIMITIVE_BEVEL_EDGES ) && toUpload == &primitive )
    {
        // not prepared: its spare vertex fields must be ignored
        bevelPrim = primitive;
        bevelPrim.flags &= ~RgMeshPrimitiveFlags( RG_MESH_PRIMITIVE_BEVEL_EDGES );
        toUpload = &bevelPrim;
    }

    if( !asManager->AddMeshPrimitive(
            frameIndex, mesh, *toUpload, uniqueID, isStatic, textureManager, *geomInfoMgr ) )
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
        if( isExportable )
        {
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

void RTGL1::Scene::NewScene( VkCommandBuffer           cmd,
                             uint32_t                  frameIndex,
                             const GltfImporter&       staticScene,
                             TextureManager&           textureManager,
                             const TextureMetaManager& textureMeta )
{
    staticUniqueIDs.clear();
    staticMeshNames.clear();
    staticLights.clear();
    staticPickPrimitives.clear();
    editorLights.reset();

    textureManager.FreeAllImportedMaterials( frameIndex );

    assert( !makingStatic );
    makingStatic = asManager->BeginStaticGeometry();

    if( staticScene )
    {
        staticScene.UploadToScene( cmd, frameIndex, *this, textureManager, textureMeta );
    }
    else
    {
        debug::Info( "New scene is empty" );
    }

    debug::Info( "Rebuilding static geometry. Waiting device idle..." );
    asManager->SubmitStaticGeometry( makingStatic );

    debug::Info( "Static geometry was rebuilt" );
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

            scene.NewScene( cmd, frameIndex, staticScene, textureManager, textureMeta );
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
