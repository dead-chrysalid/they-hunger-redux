// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <RTGL1/RTGL1.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace RTGL1::cvar_editor_logic
{
inline bool IsFontSizeDescriptor( const RgEditorCvarDescriptor& descriptor )
{
    static constexpr char suffix[] = "_font_size";
    if( descriptor.type != RG_EDITOR_CVAR_INT || !descriptor.pName )
    {
        return false;
    }
    const size_t nameLength = std::strlen( descriptor.pName );
    const size_t suffixLength = sizeof( suffix ) - 1;
    return nameLength >= suffixLength &&
           std::strcmp( descriptor.pName + nameLength - suffixLength, suffix ) == 0;
}

inline int FontSizeOptionCount()
{
    return 7;
}

inline int FontSizeOptionAt( int index )
{
    static constexpr int sizes[] = { 14, 18, 22, 28, 36, 48, 64 };
    return sizes[ std::clamp( index, 0, FontSizeOptionCount() - 1 ) ];
}

inline const char* FontSizeOptionLabelAt( int index )
{
    static constexpr const char* labels[] = {
        "14", "18", "22", "28", "36", "48", "64"
    };
    return labels[ std::clamp( index, 0, FontSizeOptionCount() - 1 ) ];
}

inline int NormalizeFontSize( int value )
{
    int nearest = FontSizeOptionAt( 0 );
    int nearestDistance = std::abs( value - nearest );
    for( int i = 1; i < FontSizeOptionCount(); i++ )
    {
        const int candidate = FontSizeOptionAt( i );
        const int distance = std::abs( value - candidate );
        if( distance < nearestDistance )
        {
            nearest = candidate;
            nearestDistance = distance;
        }
    }
    return nearest;
}

inline bool IsValidDescriptor( const RgEditorCvarDescriptor& descriptor )
{
    const bool validType =
        descriptor.type == RG_EDITOR_CVAR_BOOL ||
        descriptor.type == RG_EDITOR_CVAR_INT ||
        descriptor.type == RG_EDITOR_CVAR_FLOAT ||
        descriptor.type == RG_EDITOR_CVAR_VEC3;
    return descriptor.pName && descriptor.pName[ 0 ] &&
           descriptor.pLabel && descriptor.pLabel[ 0 ] &&
           descriptor.pCategory && descriptor.pCategory[ 0 ] &&
           validType &&
           std::isfinite( descriptor.minimum ) &&
           std::isfinite( descriptor.maximum ) &&
           std::isfinite( descriptor.defaultValue ) &&
           std::isfinite( descriptor.step ) &&
           descriptor.minimum <= descriptor.maximum &&
           descriptor.step > 0.0f;
}

inline bool CanEditDescriptor( const RgEditorCvarDescriptor& descriptor, bool available )
{
    return available && IsValidDescriptor( descriptor );
}

inline float NormalizeValue( const RgEditorCvarDescriptor& descriptor, float value )
{
    value = std::clamp( value, descriptor.minimum, descriptor.maximum );
    if( descriptor.type == RG_EDITOR_CVAR_BOOL )
    {
        return value > 0.5f ? 1.0f : 0.0f;
    }
    if( descriptor.type == RG_EDITOR_CVAR_INT )
    {
        if( IsFontSizeDescriptor( descriptor ) )
        {
            return static_cast< float >( NormalizeFontSize(
                static_cast< int >( std::lround( value ) ) ) );
        }
        return std::round( value );
    }
    return value;
}

inline float ResetValue( const RgEditorCvarDescriptor& descriptor )
{
    return NormalizeValue( descriptor, descriptor.defaultValue );
}

class CommitLatch
{
public:
    void MarkDirty() { dirty = true; }
    bool IsDirty() const { return dirty; }

    bool Consume()
    {
        const bool result = dirty;
        dirty = false;
        return result;
    }

private:
    bool dirty = false;
};

struct EditorToggleState
{
    RgEditorMode mode = RG_EDITOR_MODE_MAP;
    bool enabled = false;

    void Toggle( RgEditorMode requestedMode )
    {
        if( enabled && mode == requestedMode )
        {
            enabled = false;
            return;
        }
        mode = requestedMode;
        enabled = true;
    }
};
}
