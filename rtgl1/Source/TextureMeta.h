// Copyright (c) 2022 Sultim Tsyrendashiev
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

#pragma once

#include "Common.h"
#include "Containers.h"
#include "IFileDependency.h"
#include "JsonParser.h"

#include <string>
#include <unordered_set>
#include <vector>

namespace RTGL1
{

class TextureMetaManager : public IFileDependency
{
public:
    explicit TextureMetaManager( std::filesystem::path databaseFolder );
    ~TextureMetaManager() override = default;

    TextureMetaManager( const TextureMetaManager& other )                = delete;
    TextureMetaManager( TextureMetaManager&& other ) noexcept            = delete;
    TextureMetaManager& operator=( const TextureMetaManager& other )     = delete;
    TextureMetaManager& operator=( TextureMetaManager&& other ) noexcept = delete;

    bool Modify( RgMeshPrimitiveInfo& prim, RgEditorInfo& editor, bool isStatic ) const;
    // valid until a setting changes
    const std::optional< TextureMeta >& Access( const char* pTextureName ) const;
    std::optional< TextureMetaConfig > AccessConfig( std::string_view textureName,
                                                     bool perScene ) const;
    void SetLiveOverride( std::string textureName,
                          TextureMetaConfig value,
                          bool perScene );
    void ClearLiveOverrides();
    std::vector< std::string > GetConfiguredTextureNames() const;

    const std::filesystem::path& GetGlobalPath() const { return sourceGlobal; }
    const std::filesystem::path& GetScenePath() const { return sourceScene; }

    void RereadFromFiles( std::string_view currentSceneName );
    void OnFileChanged( FileType type, const std::filesystem::path& filepath ) override;

private:
    void RereadFromFiles( std::filesystem::path sceneFile );
    std::optional< TextureMeta > Resolve( const char* pTextureName ) const;

private:
    std::filesystem::path databaseFolder;

    std::filesystem::path sourceGlobal;
    std::filesystem::path sourceScene;

    rgl::unordered_map< std::string, TextureMetaConfig > dataGlobal;
    rgl::unordered_map< std::string, TextureMetaConfig > dataScene;
    rgl::unordered_map< std::string, TextureMetaConfig > liveGlobal;
    rgl::unordered_map< std::string, TextureMetaConfig > liveScene;

    // what was found out: it is asked for each part of each thing in every frame
    struct NameHash
    {
        using is_transparent = void;
        size_t operator()( std::string_view s ) const { return std::hash< std::string_view >{}( s ); }
    };
    mutable std::unordered_map< std::string, std::optional< TextureMeta >, NameHash, std::equal_to<> > resolved;

    // stable c-strings for RgEditorInfo fields
    const char* InternName( const std::string& name ) const
    {
        return internedNames.insert( name ).first->c_str();
    }
    mutable std::unordered_set< std::string > internedNames;
};

}
