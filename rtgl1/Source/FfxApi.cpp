// Copyright (c) 2026 They Hunger Redux contributors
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

#include "FfxApi.h"

#include "Common.h"

#include <mutex>
#include <string>

#ifdef RG_USE_AMD_FSR

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace
{
constexpr wchar_t LOADER_DLL[] = L"amd_fidelityfx_loader_vk.dll";

std::string Narrow( const wchar_t* w )
{
    if( !w )
    {
        return {};
    }
    int n = WideCharToMultiByte( CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr );
    if( n <= 1 )
    {
        return {};
    }
    std::string s( size_t( n - 1 ), '\0' );
    WideCharToMultiByte( CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr );
    return s;
}

std::wstring ThisModuleDirectory()
{
    HMODULE self = nullptr;
    if( !GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                 GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast< LPCWSTR >( &ThisModuleDirectory ),
                             &self ) )
    {
        return {};
    }
    wchar_t path[ MAX_PATH ] = {};
    DWORD   len              = GetModuleFileNameW( self, path, MAX_PATH );
    if( len == 0 || len >= MAX_PATH )
    {
        return {};
    }
    std::wstring dir( path, len );
    size_t       slash = dir.find_last_of( L"\\/" );
    return slash == std::wstring::npos ? std::wstring{} : dir.substr( 0, slash + 1 );
}
}

void RTGL1::FfxOnMessage( uint32_t type, const wchar_t* message )
{
    if( type == FFX_API_MESSAGE_TYPE_ERROR )
    {
        debug::Error( "FidelityFX: {}", Narrow( message ) );
    }
    else
    {
        debug::Warning( "FidelityFX: {}", Narrow( message ) );
    }
}

RTGL1::FfxApi::FfxApi()
{
    // Never pick up a foreign copy from the search path (e.g. an injector's)
    // when ours is present next to the renderer.
    std::wstring dir = ThisModuleDirectory();
    HMODULE      m   = nullptr;
    if( !dir.empty() )
    {
        m = LoadLibraryExW( ( dir + LOADER_DLL ).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH );
    }
    if( !m )
    {
        m = LoadLibraryW( LOADER_DLL );
    }
    if( !m )
    {
        debug::Warning( "{} not found: AMD FSR upscaling and frame generation are unavailable",
                        Narrow( LOADER_DLL ) );
        return;
    }

    CreateContext  = reinterpret_cast< PfnFfxCreateContext >( GetProcAddress( m, "ffxCreateContext" ) );
    DestroyContext = reinterpret_cast< PfnFfxDestroyContext >( GetProcAddress( m, "ffxDestroyContext" ) );
    Configure      = reinterpret_cast< PfnFfxConfigure >( GetProcAddress( m, "ffxConfigure" ) );
    Query          = reinterpret_cast< PfnFfxQuery >( GetProcAddress( m, "ffxQuery" ) );
    Dispatch       = reinterpret_cast< PfnFfxDispatch >( GetProcAddress( m, "ffxDispatch" ) );

    if( !CreateContext || !DestroyContext || !Configure || !Query || !Dispatch )
    {
        debug::Warning( "{} has missing exports", Narrow( LOADER_DLL ) );
        CreateContext = nullptr;
        FreeLibrary( m );
        return;
    }
    module = m;

    ffxConfigureDescGlobalDebug debugDesc = {
        .header     = { .type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG },
        .effectId   = 0,
        .fpMessage  = &FfxOnMessage,
        .debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_WARNINGS,
    };
    Configure( nullptr, &debugDesc.header );
}

RTGL1::FfxApi::~FfxApi()
{
    if( module )
    {
        FreeLibrary( static_cast< HMODULE >( module ) );
    }
}

bool RTGL1::FfxApi::Valid() const
{
    return module != nullptr && CreateContext != nullptr;
}

#else

RTGL1::FfxApi::FfxApi() = default;
RTGL1::FfxApi::~FfxApi() = default;

bool RTGL1::FfxApi::Valid() const
{
    return false;
}

#endif

std::shared_ptr< RTGL1::FfxApi > RTGL1::FfxApi::Get()
{
    static std::mutex                 m;
    static std::weak_ptr< FfxApi >    weak;
    std::lock_guard                   lock( m );
    if( auto s = weak.lock() )
    {
        return s;
    }
    auto s = std::shared_ptr< FfxApi >( new FfxApi() );
    weak   = s;
    return s;
}
