// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "LiveEditorLogic.h"
#include "CvarEditorLogic.h"

#include <cassert>
#include <cmath>
#include <vector>

int main()
{
    using namespace RTGL1::live_editor_logic;

    ModeState mode{};
    assert( mode.IsEditing() );
    mode.Toggle();
    assert( !mode.IsEditing() );
    mode.Toggle();
    mode.SetShift( 225, true );
    assert( !mode.IsEditing() );
    mode.SetShift( 229, true );
    mode.SetShift( 225, false );
    assert( !mode.IsEditing() );
    mode.SetShift( 229, false );
    assert( mode.IsEditing() );
    mode.SetShift( 225, true );
    mode.SetShift( 225, false ); // synthesized on focus loss
    assert( mode.IsEditing() );
    mode.ResetToEdit();
    assert( mode.IsEditing() );

    assert( std::abs( DefaultEmitterRadius( 0.025f ) - 2.0f ) < 0.0001f );
    assert( GlyphScale( 512.0f ) == 1.0f );
    assert( GlyphScale( 64.0f ) == 2.0f );
    assert( GlyphScale( 1.0f ) == 3.0f );
    assert( GlyphHitTest( 6.0f, 8.0f, 10.0f ) );
    assert( !GlyphHitTest( 6.1f, 8.0f, 10.0f ) );
    assert( IntegerIntensity( 160999.75f ) == 160999.0f );
    assert( IntegerIntensity( -1.0f ) == 0.0f );

    bool directionalSeen = false;
    assert( AcceptUniqueDirectionalLight( false, directionalSeen ) );
    assert( !directionalSeen );
    assert( AcceptUniqueDirectionalLight( true, directionalSeen ) );
    assert( directionalSeen );
    assert( !AcceptUniqueDirectionalLight( true, directionalSeen ) );
    assert( AcceptUniqueDirectionalLight( false, directionalSeen ) );

    const auto crosstalk = NormalizeCrosstalk( { 0.375f, 0.5f, 0.25f } );
    assert( std::abs( crosstalk[ 0 ] - 0.75f ) < 0.0001f );
    assert( std::abs( crosstalk[ 1 ] - 1.0f ) < 0.0001f );
    assert( std::abs( crosstalk[ 2 ] - 0.5f ) < 0.0001f );
    const auto clampedCrosstalk = NormalizeCrosstalk( { 0.0f, 2.0f, -1.0f } );
    assert( clampedCrosstalk[ 0 ] == 0.001f );
    assert( clampedCrosstalk[ 1 ] == 1.0f );
    assert( clampedCrosstalk[ 2 ] == 0.001f );

    enum class Tab
    {
        None,
        Lights,
        Textures,
    };
    Tab requested = Tab::Textures;
    assert( !ConsumeDeferredTab( requested, Tab::Lights, Tab::None ) );
    assert( requested == Tab::Textures );
    assert( ConsumeDeferredTab( requested, Tab::Textures, Tab::None ) );
    assert( requested == Tab::None );

    assert( IsPickablePrimitive( 0 ) );
    assert( !IsPickablePrimitive( RG_MESH_PRIMITIVE_FIRST_PERSON ) );
    assert( !IsPickablePrimitive( RG_MESH_PRIMITIVE_FIRST_PERSON_VIEWER ) );

    const float identity[ 16 ] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1,
    };
    const CursorRay center = MakeCursorRay( identity, 1.57079632679f, 1920, 1080, 960, 540 );
    assert( std::abs( center.direction.data[ 0 ] ) < 0.0001f );
    assert( std::abs( center.direction.data[ 1 ] ) < 0.0001f );
    assert( std::abs( center.direction.data[ 2 ] + 1.0f ) < 0.0001f );
    const CursorRay upperRight =
        MakeCursorRay( identity, 1.57079632679f, 1920, 1080, 1920, 0 );
    assert( upperRight.direction.data[ 0 ] > 0.0f );
    assert( upperRight.direction.data[ 1 ] > 0.0f );
    assert( upperRight.direction.data[ 2 ] < 0.0f );

    std::vector< VolumetricCandidate > candidates = {
        { .marked = false, .directional = false, .intensity = 500.0f },
        { .marked = false, .directional = true, .intensity = 3.0f },
        { .marked = false, .directional = true, .intensity = 2.0f },
    };
    assert( SelectVolumetricCandidate( candidates, false ) == 1 );
    candidates[ 0 ].marked = true;
    candidates[ 1 ].marked = true;
    assert( SelectVolumetricCandidate( candidates, true ) == 1 );
    assert( SelectVolumetricCandidate( candidates, true, 0 ) == 0 );
    candidates[ 1 ].directional = false;
    assert( SelectVolumetricCandidate( candidates, true ) == 0 );
    candidates = {
        { .marked = false, .directional = false, .intensity = 500.0f },
        { .marked = false, .directional = false, .intensity = 700.0f },
    };
    assert( SelectVolumetricCandidate( candidates, false ) == 1 );
    assert( SelectVolumetricCandidate( candidates, false, 0 ) == 0 );
    candidates.clear();
    assert( !SelectVolumetricCandidate( candidates, false ) );

    using namespace RTGL1::cvar_editor_logic;
    const RgEditorCvarDescriptor floatDescriptor = {
        "hud_v6_test_float",
        "Test float",
        "HUD v6 / Tests",
        RG_EDITOR_CVAR_FLOAT,
        4.0f,
        0.0f,
        10.0f,
        0.1f,
        "%.2f",
    };
    assert( IsValidDescriptor( floatDescriptor ) );
    assert( CanEditDescriptor( floatDescriptor, true ) );
    assert( !CanEditDescriptor( floatDescriptor, false ) ); // missing host cvar
    assert( NormalizeValue( floatDescriptor, -1.0f ) == 0.0f );
    assert( NormalizeValue( floatDescriptor, 12.0f ) == 10.0f );
    assert( ResetValue( floatDescriptor ) == 4.0f );

    RgEditorCvarDescriptor invalidDescriptor = floatDescriptor;
    invalidDescriptor.pName = "";
    assert( !IsValidDescriptor( invalidDescriptor ) );
    invalidDescriptor = floatDescriptor;
    invalidDescriptor.minimum = 5.0f;
    invalidDescriptor.maximum = 1.0f;
    assert( !IsValidDescriptor( invalidDescriptor ) );
    invalidDescriptor = floatDescriptor;
    invalidDescriptor.step = 0.0f;
    assert( !IsValidDescriptor( invalidDescriptor ) );

    RgEditorCvarDescriptor integerDescriptor = floatDescriptor;
    integerDescriptor.type = RG_EDITOR_CVAR_INT;
    assert( NormalizeValue( integerDescriptor, 4.6f ) == 5.0f );
    RgEditorCvarDescriptor fontDescriptor = integerDescriptor;
    fontDescriptor.pName = "hud_v6_test_font_size";
    fontDescriptor.defaultValue = 28.0f;
    fontDescriptor.minimum = 14.0f;
    fontDescriptor.maximum = 64.0f;
    assert( IsFontSizeDescriptor( fontDescriptor ) );
    assert( !IsFontSizeDescriptor( integerDescriptor ) );
    assert( FontSizeOptionCount() == 7 );
    assert( FontSizeOptionAt( 0 ) == 14 );
    assert( FontSizeOptionAt( 6 ) == 64 );
    assert( std::strcmp( FontSizeOptionLabelAt( 0 ), "14" ) == 0 );
    assert( std::strcmp( FontSizeOptionLabelAt( 4 ), "36" ) == 0 );
    assert( std::strcmp( FontSizeOptionLabelAt( 6 ), "64" ) == 0 );
    assert( NormalizeFontSize( 15 ) == 14 );
    assert( NormalizeFontSize( 20 ) == 18 );
    assert( NormalizeFontSize( 23 ) == 22 );
    assert( NormalizeFontSize( 29 ) == 28 );
    assert( NormalizeFontSize( 35 ) == 36 );
    assert( NormalizeFontSize( 47 ) == 48 );
    assert( NormalizeFontSize( 60 ) == 64 );
    assert( NormalizeValue( fontDescriptor, 29.0f ) == 28.0f );
    assert( ResetValue( fontDescriptor ) == 28.0f );
    RgEditorCvarDescriptor boolDescriptor = floatDescriptor;
    boolDescriptor.type = RG_EDITOR_CVAR_BOOL;
    assert( NormalizeValue( boolDescriptor, 0.5f ) == 0.0f );
    assert( NormalizeValue( boolDescriptor, 0.51f ) == 1.0f );

    CommitLatch commits;
    assert( !commits.Consume() );
    commits.MarkDirty();
    commits.MarkDirty(); // many live drag frames coalesce into one config commit
    assert( commits.IsDirty() );
    assert( commits.Consume() );
    assert( !commits.Consume() );

    EditorToggleState editor;
    editor.Toggle( RG_EDITOR_MODE_CVARS );
    assert( editor.enabled && editor.mode == RG_EDITOR_MODE_CVARS );
    editor.Toggle( RG_EDITOR_MODE_MAP );
    assert( editor.enabled && editor.mode == RG_EDITOR_MODE_MAP );
    editor.Toggle( RG_EDITOR_MODE_MAP );
    assert( !editor.enabled && editor.mode == RG_EDITOR_MODE_MAP );
    editor.Toggle( RG_EDITOR_MODE_CVARS );
    assert( editor.enabled && editor.mode == RG_EDITOR_MODE_CVARS );

    return 0;
}
