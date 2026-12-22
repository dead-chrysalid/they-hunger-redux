#pragma once

enum PickupFxCategory
{
	PICKUP_FX_NONE = 0,
	PICKUP_FX_WEAPON,
	PICKUP_FX_CONSUMABLE,
	PICKUP_FX_AMMO,
	PICKUP_FX_HEALING,
	PICKUP_FX_CATEGORY_COUNT
};

// Internal flag used by pickups that manufacture another pickup entity as an
// implementation detail, such as a health kit granting the syringe weapon.
#define SF_PICKUP_FX_SUPPRESS ( 1 << 29 )
