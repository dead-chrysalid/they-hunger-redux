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

#include "FolderObserver.h"

#include "Const.h"

namespace fs = std::filesystem;

namespace RTGL1
{
namespace
{
    constexpr auto CHECK_FREQUENCY = std::chrono::milliseconds( 500 );

    void InsertAllFolderFiles( std::deque< FolderObserver::DependentFile >& dst,
                               const fs::path&                              folder )
    {
        if( !fs::exists( folder ) )
        {
            return;
        }

        for( const fs::directory_entry& entry : fs::directory_iterator( folder ) )
        {
            if( entry.is_regular_file() )
            {
                FileType type = MakeFileType( entry.path() );

                if( type != FileType::Unknown )
                {
                    dst.push_back( FolderObserver::DependentFile{
                        .type          = type,
                        .path          = entry.path(),
                        .pathHash      = std::hash< fs::path >{}( entry.path() ),
                        .lastWriteTime = entry.last_write_time(),
                    } );
                }
            }
            else if( entry.is_directory() )
            {
                // ignore
                if( entry.path().filename() == TEXTURES_FOLDER_JUNCTION )
                {
                    continue;
                }

                InsertAllFolderFiles( dst, entry.path() );
            }
        }
    }
}
}

RTGL1::FolderObserver::FolderObserver( const fs::path &ovrdFolder )
{
    foldersToCheck = {
        ovrdFolder / DATABASE_FOLDER,
        ovrdFolder / SCENES_FOLDER,
        ovrdFolder / SHADERS_FOLDER,
        ovrdFolder / TEXTURES_FOLDER,
        ovrdFolder / TEXTURES_FOLDER_DEV,
    };
}

RTGL1::FolderObserver::~FolderObserver()
{
    if( pendingScan.valid() )
    {
        pendingScan.wait();
    }
}

void RTGL1::FolderObserver::RecheckFiles()
{
    if( !pendingScan.valid() )
    {
        if( Clock::now() - lastCheck < CHECK_FREQUENCY )
        {
            return;
        }
        // compared on the worker too: a thousand paths to hash are a hitch for the frame that gets them
        pendingScan = std::async( std::launch::async, [ folders = foldersToCheck, prev = std::move( prevAllFiles ) ]() {
            std::deque< DependentFile > files;
            for( const fs::path& f : folders )
            {
                try
                {
                    InsertAllFolderFiles( files, f );
                }
                catch( const fs::filesystem_error& )
                {
                    // a folder changed while iterating: next scan
                }
            }

            ScanResult result;
            result.files.reserve( files.size() );
            for( auto& cur : files )
            {
                // Match by full path (including hash collisions) in average constant time.
                const auto found = prev.find( cur.path );
                const bool same  = found != prev.end() && cur.lastWriteTime == found->second;
                result.files.emplace( cur.path, cur.lastWriteTime );
                if( !same )
                {
                    result.changed.push_back( std::move( cur ) );
                }
            }
            return result;
        } );
        return;
    }
    if( pendingScan.wait_for( std::chrono::seconds( 0 ) ) != std::future_status::ready )
    {
        return;
    }
    ScanResult result = pendingScan.get();

    prevAllFiles = std::move( result.files );
    for( const auto& cur : result.changed )
    {
        CallSubsbribers( &IFileDependency::OnFileChanged, cur.type, cur.path );
    }
    lastCheck = Clock::now();
}
