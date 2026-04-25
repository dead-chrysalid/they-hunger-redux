#pragma once

#include "cl_dll.h"
#include "wrect.h"

#define HUD_SPRITE_DRAW_NORMAL 0
#define HUD_SPRITE_DRAW_HOLES 1
#define HUD_SPRITE_DRAW_ADDITIVE 2

struct HudAssetEntry
{
	char id[64];
	char path[260];
	int logicalWidth;
	int logicalHeight;
	int drawMode;
	int preserveColor;
};

int Hud_LoadAssetManifestFile( const char *path, HudAssetEntry **outEntries );
void Hud_FreeAssetManifestEntries( HudAssetEntry *entries );
bool Hud_LoadManifestSpriteById( const HudAssetEntry *entries, int count, const char *id, HSPRITE *outSprite, wrect_t *outRect );
