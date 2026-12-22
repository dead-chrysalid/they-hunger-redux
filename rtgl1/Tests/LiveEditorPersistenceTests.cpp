// Copyright (c) 2026 They Still Hunger contributors
// SPDX-License-Identifier: MIT

#include "LiveEditorPersistence.h"

#include <cassert>
#include <chrono>
#include <fstream>
#include <sstream>

namespace
{
std::string Read( const std::filesystem::path& path )
{
    std::ifstream file( path, std::ios::binary );
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

void Write( const std::filesystem::path& path, std::string_view text )
{
    std::filesystem::create_directories( path.parent_path() );
    std::ofstream file( path, std::ios::binary | std::ios::trunc );
    file.write( text.data(), static_cast< std::streamsize >( text.size() ) );
}

bool ValidJsonShape( const std::filesystem::path& path, std::string& error )
{
    const std::string text = Read( path );
    if( text.find( "\"array\"" ) == std::string::npos )
    {
        error = "test validator rejected document";
        return false;
    }
    return true;
}
}

int main()
{
    using RTGL1::LiveEditorDocument;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ( "rtgl-live-editor-tests-" + std::to_string( stamp ) );
    const auto backup = root / "backups";
    const auto path = root / "rt" / "textures.json";
    const std::string original =
        "{\n"
        "  // preserved root comment\n"
        "  \"version\": 0,\n"
        "  \"unknownRoot\": { \"keep\": true },\n"
        "  \"array\": [\n"
        "    { \"textureName\": \"brick\", \"roughnessDefault\": 0.4, \"unknown\": 7 }\n"
        "  ]\n"
        "}\n";
    Write( path, original );

    std::string error;
    LiveEditorDocument document( path, backup );
    assert( document.Load( error ) );
    document.BeginAction();
    assert( document.SetArrayObjectField(
        "array", "textureName", "brick", "roughnessDefault", "0.8", error ) );
    assert( document.SetArrayObjectField(
        "array", "textureName", "brick", "metallicDefault", "0.25", error ) );
    assert( document.EndActionAndSave( ValidJsonShape, error ) );
    const std::string edited = Read( path );
    assert( edited.find( "preserved root comment" ) != std::string::npos );
    assert( edited.find( "\"unknownRoot\"" ) != std::string::npos );
    assert( edited.find( "\"unknown\": 7" ) != std::string::npos );
    assert( edited.find( "0.8" ) != std::string::npos );
    assert( edited.find( "metallicDefault" ) != std::string::npos );

    assert( document.CanUndo() );
    assert( document.Undo( ValidJsonShape, error ) );
    assert( Read( path ) == original );
    assert( document.CanRedo() );
    assert( document.Redo( ValidJsonShape, error ) );
    assert( Read( path ) == edited );

    document.BeginAction();
    assert( document.SetArrayObjectField(
        "array", "textureName", "brick", "metallicDefault", std::nullopt, error ) );
    assert( document.EndActionAndSave( ValidJsonShape, error ) );
    assert( Read( path ).find( "metallicDefault" ) == std::string::npos );

    const std::string beforeRejectedSave = Read( path );
    document.BeginAction();
    assert( document.SetArrayObjectField(
        "array", "textureName", "brick", "roughnessDefault", "0.1", error ) );
    const auto reject = []( const std::filesystem::path&, std::string& message ) {
        message = "intentional validation failure";
        return false;
    };
    assert( !document.EndActionAndSave( reject, error ) );
    assert( document.IsDirty() );
    assert( Read( path ) == beforeRejectedSave );
    assert( document.RetrySave( ValidJsonShape, error ) );
    assert( !document.IsDirty() );

    document.BeginAction();
    assert( document.SetRootObjectField( "extras", "rt_suppress_original_lights", "true", error ) );
    assert( document.SetRootObjectField( "extras", "rt_editor_lights", "[]", error ) );
    assert( document.EndActionAndSave( ValidJsonShape, error ) );
    const std::string withExtras = Read( path );
    assert( withExtras.find( "\"extras\"" ) != std::string::npos );
    assert( withExtras.find( "rt_suppress_original_lights" ) != std::string::npos );
    assert( withExtras.find( "\"unknownRoot\"" ) != std::string::npos );

    document.BeginAction();
    assert( document.SetRootNestedObjectField(
        "extensions", "KHR_lights_punctual", "lights", "[]", error ) );
    assert( document.SetRootArrayObjectField(
        "array", 0, "editorTag", "\"preserved-object\"", error ) );
    assert( document.AppendRootArrayElement(
        "array", "{ \"textureName\": \"metal\", \"keep\": 3 }", error ) );
    assert( document.SetRootArrayElement(
        "array", 1, "{ \"textureName\": \"metal-edited\", \"keep\": 3 }", error ) );
    assert( document.EnsureRootStringArrayContains(
        "extensionsUsed", "KHR_lights_punctual", error ) );
    assert( document.EnsureRootStringArrayContains(
        "extensionsUsed", "KHR_lights_punctual", error ) );
    assert( document.EndActionAndSave( ValidJsonShape, error ) );
    const std::string withGltfFields = Read( path );
    assert( withGltfFields.find( "KHR_lights_punctual" ) != std::string::npos );
    assert( withGltfFields.find( "preserved-object" ) != std::string::npos );
    assert( withGltfFields.find( "metal-edited" ) != std::string::npos );
    assert( withGltfFields.find( "\"keep\": 3" ) != std::string::npos );

    document.BeginAction();
    assert( document.SetArrayObjectField(
        "array", "textureName", "brick", "roughnessDefault", "0.2", error ) );
    const std::string external = original + "\n";
    Write( path, external );
    assert( !document.EndActionAndSave( ValidJsonShape, error ) );
    assert( document.HasExternalConflict() );
    assert( Read( path ) == external );
    assert( document.DiscardAndReload( error ) );
    assert( !document.HasExternalConflict() );

    // A second document for the same path must preserve the session's first backup.
    const auto backupFile = backup / "rt_textures.json.bak";
    assert( std::filesystem::exists( backupFile ) );
    const std::string firstBackup = Read( backupFile );
    LiveEditorDocument second( path, backup );
    assert( second.Load( error ) );
    second.BeginAction();
    assert( second.SetArrayObjectField(
        "array", "textureName", "brick", "roughnessDefault", "0.6", error ) );
    assert( second.EndActionAndSave( ValidJsonShape, error ) );
    assert( Read( backupFile ) == firstBackup );

    // A file created after a missing document was loaded is an external edit.
    const auto createdLaterPath = root / "created-later.json";
    LiveEditorDocument createdLater( createdLaterPath, backup );
    assert( createdLater.Load( error ) );
    createdLater.BeginAction();
    assert( createdLater.SetRootField( "newEditorValue", "true", error ) );
    Write( createdLaterPath, original );
    assert( !createdLater.EndActionAndSave( ValidJsonShape, error ) );
    assert( createdLater.HasExternalConflict() );
    assert( Read( createdLaterPath ) == original );

    std::filesystem::remove_all( root );
    return 0;
}
