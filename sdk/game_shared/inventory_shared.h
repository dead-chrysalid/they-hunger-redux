/*
inventory_shared.h - the item table shared by the server and the client

Everything the player carries is an inventory item: weapons, ammunition,
consumables and key items. The server owns the state (weapons as player
items, ammo in m_rgAmmo, consumables in m_rgQuickItems, key items in
m_rgKeyItems) and sends the client an ordered list of (item, count); the
client looks names, descriptions and art up here by item id.

Adding an item is one row in g_InventoryItems (ids are saved: append only).
Art: gfx/inventory/<art>.png (icon) and <art>_spin.png (turntable sheet),
rendered by tools/inventory in the orchestration repo.
*/
#ifndef INVENTORY_SHARED_H
#define INVENTORY_SHARED_H

#include <string.h>

enum InventoryItemId
{
	INV_NONE = 0,
	// weapons
	INV_UMBRELLA,
	INV_FIREAXE,
	INV_PYRAMIDAXE,
	INV_CHAINSAW,
	INV_COLT1902,
	INV_LUGER,
	INV_WEBLEY,
	INV_TOMMY,
	INV_WINCHESTER,
	INV_K43,
	INV_TNT,
	// ammunition
	INV_AMMO_9MM,
	INV_AMMO_455,
	INV_AMMO_45ACP,
	INV_AMMO_12GA,
	INV_AMMO_792,
	INV_AMMO_FUEL,
	// consumables (QuickItemType order)
	INV_MEDKIT,
	INV_MOLOTOV, // a weapon; here because the numbers are saved
	// key items follow; give with item_inventory / "inv_give <key>"
	INV_FUSE,
	INV_COUNT
};

enum InventoryCategory
{
	INV_CAT_ALL = 0, // filter only
	INV_CAT_WEAPON,
	INV_CAT_AMMO,
	INV_CAT_ITEM,
	INV_CAT_COUNT
};

enum InventoryKind
{
	INV_KIND_WEAPON,     // key: weapon classname
	INV_KIND_AMMO,       // key: ammo name (GetAmmoIndex)
	INV_KIND_CONSUMABLE, // key: QuickItemType index
	INV_KIND_KEY         // key: key item name
};

enum
{
	INV_BIND_SLOTS = 10,  // number keys 1..9, 0
	INV_MAX_ORDER = 64,   // items held at once
	INV_MAX_KEY_ITEMS = 16
};

struct InventoryItemDef
{
	int id;
	int category;
	int kind;
	const char *key;
	int quickItem;         // INV_KIND_CONSUMABLE: QuickItemType, else -1
	const char *name;
	const char *description;
	const char *art;
	bool bindable;
	const char *stackAmmo; // INV_KIND_WEAPON thrown one at a time: the count is this ammo
};

static const InventoryItemDef g_InventoryItems[] =
{
	{ INV_NONE, INV_CAT_ITEM, INV_KIND_KEY, "", -1, "", "", "", false },

	{ INV_UMBRELLA, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_umbrella", -1,
		"Umbrella", "A sturdy umbrella. Keeps the rain off, mostly.", "umbrella", true },
	{ INV_FIREAXE, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_fireaxe", -1,
		"Fire axe", "Off a station wall. Hold the swing back, then let it bite.", "fireaxe", true },
	{ INV_PYRAMIDAXE, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_pyramidaxe", -1,
		"Great cleaver", "Far too heavy for a man. Swing it anyway.", "pyramidaxe", true },
	{ INV_CHAINSAW, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_chainsaw", -1,
		"Chainsaw", "Loud, hungry, and runs on fuel.", "chainsaw", true },
	{ INV_COLT1902, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_colt1902", -1,
		"Colt 1902", "Old army pistol with a long magazine. Takes 9mm.", "colt1902", true },
	{ INV_LUGER, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_luger", -1,
		"Luger P08", "German service pistol. 9mm. A suppressor fits it.", "luger", true },
	{ INV_WEBLEY, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_webley", -1,
		"Webley", "Six rounds of .455. Kicks like a mule.", "webley", true },
	{ INV_TOMMY, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_tommy", -1,
		"Tommy gun", "Thompson submachine gun. Eats .45 ACP fast.", "tommy", true },
	{ INV_WINCHESTER, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_winchester", -1,
		"Winchester", "Pump-action trench gun. 12 gauge.", "winchester", true },
	{ INV_K43, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_k43", -1,
		"Gewehr 43", "Semi-automatic rifle, iron sights. 7.92mm.", "k43", true },
	{ INV_TNT, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_tnt", -1,
		"Dynamite", "Light the fuse, hold it as long as you dare, throw.", "tnt", true, "TNT" },

	{ INV_AMMO_9MM, INV_CAT_AMMO, INV_KIND_AMMO, "9MM", -1,
		"9mm rounds", "Pistol ammunition for the Colt and the Luger.", "ammo_9mm", false },
	{ INV_AMMO_455, INV_CAT_AMMO, INV_KIND_AMMO, ".455 WEBLEY", -1,
		".455 Webley", "Heavy revolver cartridges.", "ammo_455", false },
	{ INV_AMMO_45ACP, INV_CAT_AMMO, INV_KIND_AMMO, ".45 ACP", -1,
		".45 ACP", "Drum food for the Tommy gun.", "ammo_45acp", false },
	{ INV_AMMO_12GA, INV_CAT_AMMO, INV_KIND_AMMO, "12GA BUCKSHOT", -1,
		"12 gauge shells", "Buckshot for the Winchester.", "ammo_12ga", false },
	{ INV_AMMO_792, INV_CAT_AMMO, INV_KIND_AMMO, "7.92 MAUSER", -1,
		"7.92mm Mauser", "Rifle rounds for the Gewehr 43.", "ammo_792", false },
	{ INV_AMMO_FUEL, INV_CAT_AMMO, INV_KIND_AMMO, "FUEL", -1,
		"Fuel", "Two-stroke mix for the chainsaw.", "ammo_fuel", false },

	{ INV_MEDKIT, INV_CAT_ITEM, INV_KIND_CONSUMABLE, "item_medkit", 0,
		"First aid kit", "Bandages, iodine and a shot of morphine. Restores health.", "medkit", true },
	{ INV_MOLOTOV, INV_CAT_WEAPON, INV_KIND_WEAPON, "weapon_molotov", -1,
		"Molotov", "Petrol, a bottle, a rag. Light it, throw it, step back.", "molotov", true, "MOLOTOV" },

	{ INV_FUSE, INV_CAT_ITEM, INV_KIND_KEY, "fuse", -1,
		"Fuse", "A thick glass fuse, still whole. It belongs in a fuse box.", "fuse", false },
};

static const char *const g_InventoryCategoryNames[INV_CAT_COUNT] =
{
	"All", "Weapons", "Ammo", "Items"
};

inline const InventoryItemDef *InventoryItem( int id )
{
	if( id <= INV_NONE || id >= INV_COUNT )
		return NULL;
	return &g_InventoryItems[id];
}

inline int InventoryFindByKey( int kind, const char *key )
{
	if( !key )
		return INV_NONE;
	for( int i = 1; i < INV_COUNT; ++i )
	{
		if( g_InventoryItems[i].kind == kind && !strcmp( g_InventoryItems[i].key, key ))
			return i;
	}
	return INV_NONE;
}

inline int InventoryFindByQuickItem( int quickItem )
{
	for( int i = 1; i < INV_COUNT; ++i )
	{
		if( g_InventoryItems[i].kind == INV_KIND_CONSUMABLE && g_InventoryItems[i].quickItem == quickItem )
			return i;
	}
	return INV_NONE;
}

// Health state shown instead of hit points (Resident Evil style).
enum InventoryHealthState
{
	INV_HEALTH_FINE = 0,
	INV_HEALTH_CAUTION,
	INV_HEALTH_DANGER
};

inline int InventoryHealthStateFor( int health, int maxHealth )
{
	if( maxHealth <= 0 )
		maxHealth = 100;
	const int percent = health * 100 / maxHealth;
	if( percent > 60 )
		return INV_HEALTH_FINE;
	if( percent >= 30 )
		return INV_HEALTH_CAUTION;
	return INV_HEALTH_DANGER;
}

// "Inventory" user message: byte count, then per item { byte id, short count },
// INV_BIND_SLOTS bytes of bound item ids, byte equipped weapon item,
// byte armed throwable item, byte health, byte max health.

#endif // INVENTORY_SHARED_H
