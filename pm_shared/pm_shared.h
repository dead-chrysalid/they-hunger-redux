/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
#pragma once
#if !defined(PM_SHARED_H)
#define PM_SHARED_H

void PM_Init( struct playermove_s *ppmove );
void PM_Move( struct playermove_s *ppmove, int server );
char PM_FindTextureType( char *name );

// Spectator Movement modes (stored in pev->iuser1, so the physics code can get at them)
#define OBS_NONE			0
#define OBS_CHASE_LOCKED		1
#define OBS_CHASE_FREE			2
#define OBS_ROAMING			3		
#define OBS_IN_EYE			4
#define OBS_MAP_FREE			5
#define OBS_MAP_CHASE			6

// Player movement flags passed through playermove iuser4.
#define PM_PLAYER_DISABLE_SPRINT	( 1 << 0 )
#define PM_PLAYER_STAMINA_SPRINT_LOCKED	( 1 << 1 )
#define PM_PLAYER_STAMINA_JUMP_LOCKED	( 1 << 2 )
#define PM_PLAYER_SPRINT_COOLDOWN	( 1 << 3 )
#define PM_PLAYER_WEAPON_RELOADING	( 1 << 4 )
#define PM_PLAYER_MASSACRE_LOCKED ( 1 << 5 )
#define PM_PLAYER_MASSACRE_CHARGING ( 1 << 6 )
#define PM_PLAYER_CARRYING_BODY ( 1 << 7 )
#define PM_PLAYER_THROW_ATTACK_BLOCKED ( 1 << 8 )
#define PM_PLAYER_AIMING ( 1 << 9 ) // holding a firearm aimed (RMB): slower, viewmodel aim pose
#define PM_PLAYER_SPRINTING ( 1 << 10 ) // the server counts the player as sprinting: viewmodel sprint pose, no attacks
#define PM_PLAYER_STRONG_SWING ( 1 << 11 ) // a strong melee swing runs inside a sprint: no sprint pose meanwhile
#define PM_PLAYER_MOUNTED ( 1 << 12 ) // on a mounted gun: no walking, jumping or ducking, no weapon
#define PM_PLAYER_CHAINSAW_EXEC ( 1 << 13 ) // locked in a DOOM-style chainsaw bisection execution
#define PM_PLAYER_SPRINT_DISABLED	( PM_PLAYER_DISABLE_SPRINT | PM_PLAYER_STAMINA_SPRINT_LOCKED | PM_PLAYER_SPRINT_COOLDOWN | PM_PLAYER_WEAPON_RELOADING | PM_PLAYER_MASSACRE_LOCKED | PM_PLAYER_CHAINSAW_EXEC )
#endif//PM_SHARED_H
