#pragma once
#if !defined( PICKUP_LAYOUT_H )
#define PICKUP_LAYOUT_H

// Per-map pickup placement (pickups/<map>.txt), see pickup_layout.cpp.
void PickupLayout_BeginMap( void );  // CWorld::Spawn: fresh map loads only
void PickupLayout_EndMap( void );    // ServerActivate
BOOL PickupLayout_ReplacesMapEntity( class CBaseEntity *entity ); // drop this BSP pickup
BOOL PickupLayout_CrateObject( const char *model, string_t *object ); // TRUE: the layout decides

void PickupLayout_RegisterCommands( void ); // pickups_report, pickups_autoreport
void PickupLayout_Frame( void );            // StartFrame

#endif
