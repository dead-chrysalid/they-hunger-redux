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
#if !defined(GAME_H)
#define GAME_H

extern void GameDLLInit( void );
extern void Ragdoll_QueueSettingsCheck( void );

extern cvar_t displaysoundlist;

// multiplayer server rules
extern cvar_t teamplay;
extern cvar_t fraglimit;
extern cvar_t timelimit;
extern cvar_t friendlyfire;
extern cvar_t falldamage;
extern cvar_t weaponstay;
extern cvar_t selfgauss;
extern cvar_t chargerfix;
extern cvar_t satchelfix;
extern cvar_t explosionfix;
extern cvar_t monsteryawspeedfix;
extern cvar_t corpsephysics;
extern cvar_t *sv_ragdolls;
extern cvar_t sv_ignore_monster_fade_corpse;
extern cvar_t killfx_human_head_gibs;
extern cvar_t sv_zork_heart_expose_fraction;
extern cvar_t sv_zork_heart_damage_scale;
extern cvar_t sv_zork_heart_hit_radius;
extern cvar_t *sv_physical_bullets;
extern cvar_t sv_bullet_speed;
extern cvar_t sv_bullet_gravity;
extern cvar_t sv_bullet_size;
extern cvar_t sv_bullet_aim_mode;
extern cvar_t sv_bullet_zero_distance;
extern cvar_t sv_player_bullet_view_punch;
extern cvar_t *sv_hitscan_impact_delay;
extern cvar_t *sv_hitscan_impact_delay_min;
extern cvar_t *sv_hitscan_impact_delay_max;
extern cvar_t sv_stamina_enabled;
extern cvar_t sv_stamina_max;
extern cvar_t sv_stamina_regen_rate;
extern cvar_t sv_stamina_regen_delay;
extern cvar_t sv_stamina_depleted_regen_delay;
extern cvar_t sv_stamina_sprint_drain_rate;
extern cvar_t sv_stamina_sprint_min_speed;
extern cvar_t sv_stamina_sprint_resume_fraction;
extern cvar_t sv_stamina_sprint_cooldown;
extern cvar_t sv_stamina_jump_cost;
extern cvar_t sv_stamina_underwater_seconds;
extern cvar_t *sv_scout_sight_drain_rate;
extern cvar_t sv_adrenaline_blue_intensity;
extern cvar_t sv_interact_enabled;
extern cvar_t *sv_interact_pickups_require_use;
extern cvar_t *sv_interact_outline_radius;
extern cvar_t sv_interact_outline_full_opacity_radius;
extern cvar_t sv_interact_use_range;
extern cvar_t sv_interact_aim_dot;
extern cvar_t sv_interact_hitbox_targeting;
extern cvar_t sv_interact_update_rate;
extern cvar_t sv_interact_max_candidates;
extern cvar_t sv_interact_require_los;
extern cvar_t sv_interact_item_require_los;
extern cvar_t sv_interact_outline_enemies;
extern cvar_t sv_interact_outline_friendlies;
extern cvar_t sv_interact_enemy_radius;
extern cvar_t sv_interact_enemy_full_opacity_radius;
extern cvar_t sv_interact_enemy_require_los;
extern cvar_t sv_interact_friendly_require_los;
extern cvar_t sv_interact_debug;
extern cvar_t pushablemode;
extern cvar_t forcerespawn;
extern cvar_t flashlight;
extern cvar_t *sv_dismemberment;
extern cvar_t aimcrosshair;
extern cvar_t decalfrequency;
extern cvar_t teamlist;
extern cvar_t teamoverride;
extern cvar_t defaultteam;
extern cvar_t allowmonsters;
extern cvar_t bhopcap;
extern cvar_t sv_pushable_fixed_tick_fudge;
extern cvar_t sv_busters;

// Engine Cvars
extern cvar_t *g_psv_gravity;
extern cvar_t *g_psv_aim;
extern cvar_t *g_psv_allow_autoaim;
extern cvar_t *g_footsteps;
extern cvar_t *g_enable_cheats;

extern cvar_t *g_psv_developer;
#endif // GAME_H
