#pragma once

#include "cl_dll.h"
#include "wrect.h"

struct HudAssetEntry
{
	char id[64];
	char path[260];
	int logicalWidth;
	int logicalHeight;
	int preserveColor;
};

int Hud_LoadAssetManifestFile( const char *path, HudAssetEntry **outEntries );
void Hud_FreeAssetManifestEntries( HudAssetEntry *entries );
const HudAssetEntry *Hud_FindAssetManifestEntryById( const HudAssetEntry *entries, int count, const char *id );
bool Hud_LoadManifestSpriteById( const HudAssetEntry *entries, int count, const char *id, HSPRITE *outSprite, wrect_t *outRect );
