/*
interaction_shared.h - compact interaction kinds and render-frame glow tag
*/
#ifndef GAME_SHARED_INTERACTION_SHARED_H
#define GAME_SHARED_INTERACTION_SHARED_H

enum InteractionKind
{
	INTERACTION_NONE = 0,
	INTERACTION_USE,
	INTERACTION_ITEM,
	INTERACTION_AMMO,
	INTERACTION_WEAPON,
	INTERACTION_MEDKIT,
	INTERACTION_ENEMY,
	INTERACTION_FRIENDLY
};

#define INTERACTION_MAX_CANDIDATES 32

/* Interaction user-message framing. Keep this explicit so incompatible layouts
 * are rejected instead of being interpreted as entity indices. */
#define INTERACTION_MESSAGE_MAGIC       0x49
#define INTERACTION_MESSAGE_VERSION     1
#define INTERACTION_MESSAGE_HEADER_SIZE 14
#define INTERACTION_MESSAGE_ENTRY_SIZE  3

/* Written by HUD_AddEntity only; normal game state keeps the low 24 bits. */
#define INTERACTION_GLOW_MARKER       0x49000000
#define INTERACTION_GLOW_MARKER_MASK  0xFF000000
#define INTERACTION_GLOW_KIND_SHIFT   16
#define INTERACTION_GLOW_KIND_MASK    0x00FF0000
#define INTERACTION_GLOW_SELECTED     0x00008000
#define INTERACTION_GLOW_DATA_MASK    0x00FF8000

#endif // GAME_SHARED_INTERACTION_SHARED_H
