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
#include "extdll.h"
#include "eiface.h"
#include "util.h"
#include "fire.h"
#include "game.h"
#include "pickup_layout.h"
#include "regress.h"
#include "navtest.h"
#include "navmesh.h"
#include "model_viewer.h"
#include "script.h"
void Turret_RegisterCvars( void ); // func_tank.cpp
#include "vcs_info.h"

static cvar_t build_commit = { "sv_game_build_commit", g_VCSInfo_Commit };
static cvar_t build_branch = { "sv_game_build_branch", g_VCSInfo_Branch };

cvar_t displaysoundlist = {"displaysoundlist","0"};
// "map x y z pitch yaw": where th_restart_here puts the player once the map has restarted
cvar_t th_respawn_at = { "th_respawn_at", "" };

// multiplayer server rules
cvar_t fragsleft	= { "mp_fragsleft","0", FCVAR_SERVER | FCVAR_UNLOGGED };	  // Don't spam console/log files/users with this changing
cvar_t timeleft		= { "mp_timeleft","0" , FCVAR_SERVER | FCVAR_UNLOGGED };	  // "      "

// multiplayer server rules
cvar_t teamplay		= { "mp_teamplay","0", FCVAR_SERVER };
cvar_t fraglimit	= { "mp_fraglimit","0", FCVAR_SERVER };
cvar_t timelimit	= { "mp_timelimit","0", FCVAR_SERVER };
cvar_t friendlyfire	= { "mp_friendlyfire","0", FCVAR_SERVER };
cvar_t falldamage	= { "mp_falldamage","0", FCVAR_SERVER };
cvar_t weaponstay	= { "mp_weaponstay","0", FCVAR_SERVER };
cvar_t selfgauss	= { "selfgauss", "1", FCVAR_SERVER };
cvar_t chargerfix	= { "chargerfix", "0", FCVAR_SERVER };
cvar_t satchelfix	= { "satchelfix", "1", FCVAR_SERVER };
cvar_t explosionfix	= { "explosionfix", "0", FCVAR_SERVER };
cvar_t monsteryawspeedfix	= { "monsteryawspeedfix", "1", FCVAR_SERVER };
cvar_t corpsephysics = { "corpsephysics", "0", FCVAR_SERVER };
static cvar_t sv_ragdolls_storage = { "sv_ragdolls", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t *sv_ragdolls = &sv_ragdolls_storage;
static cvar_t sv_dismemberment_storage = { "sv_dismemberment", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t *sv_dismemberment = &sv_dismemberment_storage;
cvar_t sv_ignore_monster_fade_corpse = { "sv_ignore_monster_fade_corpse", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t killfx_human_head_gibs = { "killfx_human_head_gibs", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_kill_push = { "sv_kill_push", "0.5", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_kill_push_min = { "sv_kill_push_min", "260", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_kill_push_max = { "sv_kill_push_max", "520", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_kill_push_damage = { "sv_kill_push_damage", "4", FCVAR_SERVER | FCVAR_ARCHIVE };
extern cvar_t sv_corpses;	// corpse_cleanup.cpp
cvar_t sv_ragdoll_death_speed = { "sv_ragdoll_death_speed", "105", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_ragdoll_death_lift = { "sv_ragdoll_death_lift", "20", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_zork_heart_hit_radius = { "sv_zork_heart_hit_radius", "5", FCVAR_SERVER | FCVAR_ARCHIVE };
static cvar_t sv_physical_bullets_storage = { "sv_physical_bullets", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t *sv_physical_bullets = &sv_physical_bullets_storage;
cvar_t sv_bullet_speed = { "sv_bullet_speed", "6000", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_bullet_gravity = { "sv_bullet_gravity", "0.5", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_bullet_size = { "sv_bullet_size", "4", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_bullet_aim_mode = { "sv_bullet_aim_mode", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_bullet_zero_distance = { "sv_bullet_zero_distance", "1024", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_player_bullet_view_punch = { "sv_player_bullet_view_punch", "2", FCVAR_SERVER | FCVAR_ARCHIVE };
static cvar_t sv_hitscan_impact_delay_storage = { "sv_hitscan_impact_delay", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
static cvar_t sv_hitscan_impact_delay_min_storage = { "sv_hitscan_impact_delay_min", "0.02", FCVAR_SERVER | FCVAR_ARCHIVE };
static cvar_t sv_hitscan_impact_delay_max_storage = { "sv_hitscan_impact_delay_max", "0.06", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t *sv_hitscan_impact_delay = &sv_hitscan_impact_delay_storage;
cvar_t *sv_hitscan_impact_delay_min = &sv_hitscan_impact_delay_min_storage;
cvar_t *sv_hitscan_impact_delay_max = &sv_hitscan_impact_delay_max_storage;
cvar_t sv_stamina_enabled = { "sv_stamina_enabled", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_max = { "sv_stamina_max", "1000", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_regen_rate = { "sv_stamina_regen_rate", "300", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_regen_delay = { "sv_stamina_regen_delay", "0.7", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_depleted_regen_delay = { "sv_stamina_depleted_regen_delay", "2.2", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_sprint_drain_rate = { "sv_stamina_sprint_drain_rate", "200", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_sprint_min_speed = { "sv_stamina_sprint_min_speed", "200", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_sprint_resume_fraction = { "sv_stamina_sprint_resume_fraction", "0.03", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_sprint_cooldown = { "sv_stamina_sprint_cooldown", "0.35", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_jump_cost = { "sv_stamina_jump_cost", "200", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_stamina_underwater_seconds = { "sv_stamina_underwater_seconds", "30", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_adrenaline_blue_intensity = { "sv_adrenaline_blue_intensity", "15", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_enabled = { "sv_interact_enabled", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
static cvar_t sv_interact_pickups_require_use_storage = { "sv_interact_pickups_require_use", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
static cvar_t sv_interact_outline_radius_storage = { "sv_interact_outline_radius", "240", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t *sv_interact_pickups_require_use = &sv_interact_pickups_require_use_storage;
cvar_t *sv_interact_outline_radius = &sv_interact_outline_radius_storage;
cvar_t sv_interact_outline_full_opacity_radius = { "sv_interact_outline_full_opacity_radius", "240", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_use_range = { "sv_interact_use_range", "96", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_aim_dot = { "sv_interact_aim_dot", "0.55", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_hitbox_targeting = { "sv_interact_hitbox_targeting", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_update_rate = { "sv_interact_update_rate", "12", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_max_candidates = { "sv_interact_max_candidates", "16", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_require_los = { "sv_interact_require_los", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_item_require_los = { "sv_interact_item_require_los", "1", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_outline_enemies = { "sv_interact_outline_enemies", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_outline_friendlies = { "sv_interact_outline_friendlies", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_enemy_radius = { "sv_interact_enemy_radius", "640", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_enemy_full_opacity_radius = { "sv_interact_enemy_full_opacity_radius", "540", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_enemy_require_los = { "sv_interact_enemy_require_los", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_friendly_require_los = { "sv_interact_friendly_require_los", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t sv_interact_debug = { "sv_interact_debug", "0", FCVAR_SERVER | FCVAR_ARCHIVE };
cvar_t pushablemode = { "pushablemode", "0", FCVAR_SERVER };
cvar_t forcerespawn	= { "mp_forcerespawn","1", FCVAR_SERVER };
cvar_t flashlight	= { "mp_flashlight","0", FCVAR_SERVER };
cvar_t aimcrosshair	= { "mp_autocrosshair","1", FCVAR_SERVER };
cvar_t decalfrequency	= { "decalfrequency","30", FCVAR_SERVER };
cvar_t teamlist		= { "mp_teamlist","hgrunt;scientist", FCVAR_SERVER };
cvar_t teamoverride	= { "mp_teamoverride","1" };
cvar_t defaultteam	= { "mp_defaultteam","0" };
cvar_t allowmonsters	= { "mp_allowmonsters","0", FCVAR_SERVER };
cvar_t bhopcap		= { "mp_bhopcap", "1", FCVAR_SERVER };

cvar_t allow_spectators = { "allow_spectators", "0", FCVAR_SERVER };	// 0 prevents players from being spectators
cvar_t multibyte_only = { "mp_multibyte_only", "0", FCVAR_SERVER };

cvar_t mp_chattime	= { "mp_chattime","10", FCVAR_SERVER };

// Engine Cvars
cvar_t *g_psv_gravity;
cvar_t *g_psv_aim;
cvar_t *g_psv_allow_autoaim;
cvar_t *g_footsteps;
cvar_t *g_enable_cheats;

cvar_t *g_psv_developer;

//CVARS FOR SKILL LEVEL SETTINGS
cvar_t sk_th_zombie_chicken_health1 = { "sk_th_zombie_chicken_health1", "10" };
cvar_t sk_th_zombie_chicken_health2 = { "sk_th_zombie_chicken_health2", "12" };
cvar_t sk_th_zombie_chicken_health3 = { "sk_th_zombie_chicken_health3", "15" };
// Agrunt
cvar_t	sk_th_zork_health1 = {"sk_th_zork_health1","1440"};
cvar_t	sk_th_zork_health2 = {"sk_th_zork_health2","1760"};
cvar_t	sk_th_zork_health3 = {"sk_th_zork_health3","2240"};

// They Still Hunger enemies with distinct balance identities. Keeping these
// separate prevents later tuning of their nearest vanilla base class from
// changing boss and variant health by accident.
cvar_t sk_th_barnacle_health1 = { "sk_th_barnacle_health1", "24" };
cvar_t sk_th_barnacle_health2 = { "sk_th_barnacle_health2", "30" };
cvar_t sk_th_barnacle_health3 = { "sk_th_barnacle_health3", "38" };
cvar_t sk_th_babykelly_health1 = { "sk_th_babykelly_health1", "36" };
cvar_t sk_th_babykelly_health2 = { "sk_th_babykelly_health2", "45" };
cvar_t sk_th_babykelly_health3 = { "sk_th_babykelly_health3", "56" };
cvar_t sk_th_hand_health1 = { "sk_th_hand_health1", "19" };
cvar_t sk_th_hand_health2 = { "sk_th_hand_health2", "24" };
cvar_t sk_th_hand_health3 = { "sk_th_hand_health3", "30" };
cvar_t sk_th_zombiebull_health1 = { "sk_th_zombiebull_health1", "192" };
cvar_t sk_th_zombiebull_health2 = { "sk_th_zombiebull_health2", "240" };
cvar_t sk_th_zombiebull_health3 = { "sk_th_zombiebull_health3", "300" };
cvar_t sk_th_megasquid_health1 = { "sk_th_megasquid_health1", "520" };
cvar_t sk_th_megasquid_health2 = { "sk_th_megasquid_health2", "650" };
cvar_t sk_th_megasquid_health3 = { "sk_th_megasquid_health3", "813" };
cvar_t sk_th_cyberfranklin_health1 = { "sk_th_cyberfranklin_health1", "1400" };
cvar_t sk_th_cyberfranklin_health2 = { "sk_th_cyberfranklin_health2", "1800" };
cvar_t sk_th_cyberfranklin_health3 = { "sk_th_cyberfranklin_health3", "2200" };
cvar_t sk_th_chester_rockwood_health1 = { "sk_th_chester_rockwood_health1", "2600" };
cvar_t sk_th_chester_rockwood_health2 = { "sk_th_chester_rockwood_health2", "3000" };
cvar_t sk_th_chester_rockwood_health3 = { "sk_th_chester_rockwood_health3", "3500" };
cvar_t sk_ammo_pickup_scale1 = { "sk_ammo_pickup_scale1", "1.5" };
cvar_t sk_ammo_pickup_scale2 = { "sk_ammo_pickup_scale2", "1" };
cvar_t sk_ammo_pickup_scale3 = { "sk_ammo_pickup_scale3", "1" };
cvar_t sk_medkit_heal1 = { "sk_medkit_heal1", "75" };
cvar_t sk_medkit_heal2 = { "sk_medkit_heal2", "75" };
cvar_t sk_medkit_heal3 = { "sk_medkit_heal3", "75" };
cvar_t sk_th_zork_heart_expose1 = { "sk_th_zork_heart_expose1", "0.5" };
cvar_t sk_th_zork_heart_expose2 = { "sk_th_zork_heart_expose2", "0.5" };
cvar_t sk_th_zork_heart_expose3 = { "sk_th_zork_heart_expose3", "0.5" };
cvar_t sk_th_zork_heart_mult1 = { "sk_th_zork_heart_mult1", "3" };
cvar_t sk_th_zork_heart_mult2 = { "sk_th_zork_heart_mult2", "3" };
cvar_t sk_th_zork_heart_mult3 = { "sk_th_zork_heart_mult3", "3" };
cvar_t sk_th_zombie_fresh_health1 = { "sk_th_zombie_fresh_health1", "68" };
cvar_t sk_th_zombie_fresh_health2 = { "sk_th_zombie_fresh_health2", "85" };
cvar_t sk_th_zombie_fresh_health3 = { "sk_th_zombie_fresh_health3", "105" };

cvar_t	sk_th_zork_dmg_punch1 = {"sk_th_zork_dmg_punch1","10"};
cvar_t	sk_th_zork_dmg_punch2 = {"sk_th_zork_dmg_punch2","20"};
cvar_t	sk_th_zork_dmg_punch3 = {"sk_th_zork_dmg_punch3","20"};

// Apache
cvar_t	sk_th_apache_health1 = {"sk_th_apache_health1","1000"};
cvar_t	sk_th_apache_health2 = {"sk_th_apache_health2","1200"};
cvar_t	sk_th_apache_health3 = {"sk_th_apache_health3","1500"};

// Barney
cvar_t	sk_th_zombie_cop_health1 = {"sk_th_zombie_cop_health1","36"};
cvar_t	sk_th_zombie_cop_health2 = {"sk_th_zombie_cop_health2","45"};
cvar_t	sk_th_zombie_cop_health3 = {"sk_th_zombie_cop_health3","56"};

// Bullsquid
cvar_t	sk_th_bullsquid_health1 = {"sk_th_bullsquid_health1","56"};
cvar_t	sk_th_bullsquid_health2 = {"sk_th_bullsquid_health2","70"};
cvar_t	sk_th_bullsquid_health3 = {"sk_th_bullsquid_health3","88"};

cvar_t	sk_th_bullsquid_dmg_bite1 = {"sk_th_bullsquid_dmg_bite1","15"};
cvar_t	sk_th_bullsquid_dmg_bite2 = {"sk_th_bullsquid_dmg_bite2","25"};
cvar_t	sk_th_bullsquid_dmg_bite3 = {"sk_th_bullsquid_dmg_bite3","25"};

cvar_t	sk_th_bullsquid_dmg_whip1 = {"sk_th_bullsquid_dmg_whip1","25"};
cvar_t	sk_th_bullsquid_dmg_whip2 = {"sk_th_bullsquid_dmg_whip2","35"};
cvar_t	sk_th_bullsquid_dmg_whip3 = {"sk_th_bullsquid_dmg_whip3","35"};

cvar_t	sk_th_bullsquid_dmg_spit1 = {"sk_th_bullsquid_dmg_spit1","10"};
cvar_t	sk_th_bullsquid_dmg_spit2 = {"sk_th_bullsquid_dmg_spit2","10"};
cvar_t	sk_th_bullsquid_dmg_spit3 = {"sk_th_bullsquid_dmg_spit3","15"};


// Big Momma
cvar_t	sk_bigmomma_health_factor1 = {"sk_bigmomma_health_factor1","1.0"};
cvar_t	sk_bigmomma_health_factor2 = {"sk_bigmomma_health_factor2","1.5"};
cvar_t	sk_bigmomma_health_factor3 = {"sk_bigmomma_health_factor3","2"};

cvar_t	sk_bigmomma_dmg_slash1 = {"sk_bigmomma_dmg_slash1","50"};
cvar_t	sk_bigmomma_dmg_slash2 = {"sk_bigmomma_dmg_slash2","60"};
cvar_t	sk_bigmomma_dmg_slash3 = {"sk_bigmomma_dmg_slash3","70"};

cvar_t	sk_bigmomma_dmg_blast1 = {"sk_bigmomma_dmg_blast1","100"};
cvar_t	sk_bigmomma_dmg_blast2 = {"sk_bigmomma_dmg_blast2","120"};
cvar_t	sk_bigmomma_dmg_blast3 = {"sk_bigmomma_dmg_blast3","160"};

cvar_t	sk_bigmomma_radius_blast1 = {"sk_bigmomma_radius_blast1","250"};
cvar_t	sk_bigmomma_radius_blast2 = {"sk_bigmomma_radius_blast2","250"};
cvar_t	sk_bigmomma_radius_blast3 = {"sk_bigmomma_radius_blast3","275"};

// Gargantua
cvar_t	sk_gargantua_health1 = {"sk_gargantua_health1","800"};
cvar_t	sk_gargantua_health2 = {"sk_gargantua_health2","800"};
cvar_t	sk_gargantua_health3 = {"sk_gargantua_health3","1000"};

cvar_t	sk_gargantua_dmg_slash1	= {"sk_gargantua_dmg_slash1","10"};
cvar_t	sk_gargantua_dmg_slash2	= {"sk_gargantua_dmg_slash2","30"};
cvar_t	sk_gargantua_dmg_slash3	= {"sk_gargantua_dmg_slash3","30"};

cvar_t	sk_gargantua_dmg_fire1 = {"sk_gargantua_dmg_fire1","3"};
cvar_t	sk_gargantua_dmg_fire2 = {"sk_gargantua_dmg_fire2","5"};
cvar_t	sk_gargantua_dmg_fire3 = {"sk_gargantua_dmg_fire3","5"};

cvar_t	sk_gargantua_dmg_stomp1	= {"sk_gargantua_dmg_stomp1","50"};
cvar_t	sk_gargantua_dmg_stomp2	= {"sk_gargantua_dmg_stomp2","100"};
cvar_t	sk_gargantua_dmg_stomp3	= {"sk_gargantua_dmg_stomp3","100"};


// Hassassin
cvar_t	sk_hassassin_health1 = {"sk_hassassin_health1","30"};
cvar_t	sk_hassassin_health2 = {"sk_hassassin_health2","50"};
cvar_t	sk_hassassin_health3 = {"sk_hassassin_health3","50"};


// Headcrab
cvar_t	sk_th_head_crab_health1 = {"sk_th_head_crab_health1","10"};
cvar_t	sk_th_head_crab_health2 = {"sk_th_head_crab_health2","12"};
cvar_t	sk_th_head_crab_health3 = {"sk_th_head_crab_health3","15"};

cvar_t	sk_th_head_crab_dmg_bite1 = {"sk_th_head_crab_dmg_bite1","5"};
cvar_t	sk_th_head_crab_dmg_bite2 = {"sk_th_head_crab_dmg_bite2","10"};
cvar_t	sk_th_head_crab_dmg_bite3 = {"sk_th_head_crab_dmg_bite3","10"};


// Hgrunt 
cvar_t	sk_th_soldier_health1 = {"sk_th_soldier_health1","52"};
cvar_t	sk_th_soldier_health2 = {"sk_th_soldier_health2","65"};
cvar_t	sk_th_soldier_health3 = {"sk_th_soldier_health3","81"};

cvar_t	sk_th_soldier_kick1 = {"sk_th_soldier_kick1","5"};
cvar_t	sk_th_soldier_kick2 = {"sk_th_soldier_kick2","10"};
cvar_t	sk_th_soldier_kick3 = {"sk_th_soldier_kick3","10"};

cvar_t	sk_th_soldier_pellets1 = {"sk_th_soldier_pellets1","3"};
cvar_t	sk_th_soldier_pellets2 = {"sk_th_soldier_pellets2","5"};
cvar_t	sk_th_soldier_pellets3 = {"sk_th_soldier_pellets3","6"};

cvar_t	sk_th_soldier_gspeed1 = {"sk_th_soldier_gspeed1","400"};
cvar_t	sk_th_soldier_gspeed2 = {"sk_th_soldier_gspeed2","600"};
cvar_t	sk_th_soldier_gspeed3 = {"sk_th_soldier_gspeed3","800"};

// Houndeye
// enemies on modern models (th_enemies.cpp)
#define TH_SKILL( name, easy, medium, hard ) { "sk_th_" name "1", easy }, { "sk_th_" name "2", medium }, { "sk_th_" name "3", hard }
static cvar_t sk_th_enemies[] =
{
	TH_SKILL( "fatty_health", "260", "350", "350" ),
	TH_SKILL( "fatty_dmg_fist", "20", "30", "30" ),
	TH_SKILL( "fatty_dmg_slam", "32", "45", "45" ),
	TH_SKILL( "fatty_dmg_charge", "38", "55", "55" ),
	TH_SKILL( "executioner_health", "320", "450", "450" ),
	TH_SKILL( "executioner_dmg_swing", "26", "38", "38" ),
	TH_SKILL( "executioner_dmg_chop", "42", "60", "60" ),
	TH_SKILL( "dog_health", "110", "160", "160" ),
	TH_SKILL( "dog_dmg_bite", "15", "24", "24" ),
	TH_SKILL( "dog_dmg_leap", "20", "30", "30" ),
	TH_SKILL( "mosquito_health", "12", "18", "18" ),
	TH_SKILL( "mosquito_dmg_spit", "4", "6", "6" ),
};

cvar_t	sk_th_hound_health1 = {"sk_th_hound_health1","22"};
cvar_t	sk_th_hound_health2 = {"sk_th_hound_health2","28"};
cvar_t	sk_th_hound_health3 = {"sk_th_hound_health3","35"};

cvar_t	sk_th_hound_dmg_bite1 = {"sk_th_hound_dmg_bite1","10"};
cvar_t	sk_th_hound_dmg_bite2 = {"sk_th_hound_dmg_bite2","15"};
cvar_t	sk_th_hound_dmg_bite3 = {"sk_th_hound_dmg_bite3","15"};


// ISlave
cvar_t	sk_th_kelly_health1 = {"sk_th_kelly_health1","36"};
cvar_t	sk_th_kelly_health2 = {"sk_th_kelly_health2","45"};
cvar_t	sk_th_kelly_health3 = {"sk_th_kelly_health3","56"};

cvar_t	sk_th_kelly_dmg_claw1 = {"sk_th_kelly_dmg_claw1","8"};
cvar_t	sk_th_kelly_dmg_claw2 = {"sk_th_kelly_dmg_claw2","10"};
cvar_t	sk_th_kelly_dmg_claw3 = {"sk_th_kelly_dmg_claw3","10"};

cvar_t	sk_th_kelly_dmg_clawrake1	= {"sk_th_kelly_dmg_clawrake1","25"};
cvar_t	sk_th_kelly_dmg_clawrake2	= {"sk_th_kelly_dmg_clawrake2","25"};
cvar_t	sk_th_kelly_dmg_clawrake3	= {"sk_th_kelly_dmg_clawrake3","25"};
	
cvar_t	sk_th_kelly_dmg_zap1 = {"sk_th_kelly_dmg_zap1","10"};
cvar_t	sk_th_kelly_dmg_zap2 = {"sk_th_kelly_dmg_zap2","10"};
cvar_t	sk_th_kelly_dmg_zap3 = {"sk_th_kelly_dmg_zap3","15"};


// Icthyosaur
cvar_t	sk_th_zombie_shark_health1	= {"sk_th_zombie_shark_health1","144"};
cvar_t	sk_th_zombie_shark_health2	= {"sk_th_zombie_shark_health2","180"};
cvar_t	sk_th_zombie_shark_health3	= {"sk_th_zombie_shark_health3","225"};

cvar_t	sk_th_zombie_shark_dmg_bite1	= {"sk_th_zombie_shark_dmg_bite1","15"};
cvar_t	sk_th_zombie_shark_dmg_bite2	= {"sk_th_zombie_shark_dmg_bite2","25"};
cvar_t	sk_th_zombie_shark_dmg_bite3	= {"sk_th_zombie_shark_dmg_bite3","50"};


// Leech
cvar_t	sk_th_zombie_fish_health1 = {"sk_th_zombie_fish_health1","2"};
cvar_t	sk_th_zombie_fish_health2 = {"sk_th_zombie_fish_health2","2"};
cvar_t	sk_th_zombie_fish_health3 = {"sk_th_zombie_fish_health3","2"};

cvar_t	sk_th_zombie_fish_dmg_bite1 = {"sk_th_zombie_fish_dmg_bite1","2"};
cvar_t	sk_th_zombie_fish_dmg_bite2 = {"sk_th_zombie_fish_dmg_bite2","2"};
cvar_t	sk_th_zombie_fish_dmg_bite3 = {"sk_th_zombie_fish_dmg_bite3","2"};

// Controller
cvar_t	sk_controller_health1 = {"sk_controller_health1","60"};
cvar_t	sk_controller_health2 = {"sk_controller_health2","60"};
cvar_t	sk_controller_health3 = {"sk_controller_health3","100"};

cvar_t	sk_controller_dmgzap1 = {"sk_controller_dmgzap1","15"};
cvar_t	sk_controller_dmgzap2 = {"sk_controller_dmgzap2","25"};
cvar_t	sk_controller_dmgzap3 = {"sk_controller_dmgzap3","35"};

cvar_t	sk_controller_speedball1 = {"sk_controller_speedball1","650"};
cvar_t	sk_controller_speedball2 = {"sk_controller_speedball2","800"};
cvar_t	sk_controller_speedball3 = {"sk_controller_speedball3","1000"};

cvar_t	sk_controller_dmgball1 = {"sk_controller_dmgball1","3"};
cvar_t	sk_controller_dmgball2 = {"sk_controller_dmgball2","4"};
cvar_t	sk_controller_dmgball3 = {"sk_controller_dmgball3","5"};

// Nihilanth
cvar_t	sk_nihilanth_health1 = {"sk_nihilanth_health1","800"};
cvar_t	sk_nihilanth_health2 = {"sk_nihilanth_health2","800"};
cvar_t	sk_nihilanth_health3 = {"sk_nihilanth_health3","1000"};

cvar_t	sk_nihilanth_zap1 = {"sk_nihilanth_zap1","30"};
cvar_t	sk_nihilanth_zap2 = {"sk_nihilanth_zap2","30"};
cvar_t	sk_nihilanth_zap3 = {"sk_nihilanth_zap3","50"};

// Scientist
cvar_t	sk_scientist_health1 = {"sk_scientist_health1","20"};
cvar_t	sk_scientist_health2 = {"sk_scientist_health2","20"};
cvar_t	sk_scientist_health3 = {"sk_scientist_health3","20"};

// Snark
cvar_t	sk_th_zombie_rat_health1 = {"sk_th_zombie_rat_health1","2"};
cvar_t	sk_th_zombie_rat_health2 = {"sk_th_zombie_rat_health2","2"};
cvar_t	sk_th_zombie_rat_health3 = {"sk_th_zombie_rat_health3","2"};

cvar_t	sk_th_zombie_rat_dmg_bite1 = {"sk_th_zombie_rat_dmg_bite1","10"};
cvar_t	sk_th_zombie_rat_dmg_bite2 = {"sk_th_zombie_rat_dmg_bite2","10"};
cvar_t	sk_th_zombie_rat_dmg_bite3 = {"sk_th_zombie_rat_dmg_bite3","10"};

cvar_t	sk_th_zombie_rat_dmg_pop1 = {"sk_th_zombie_rat_dmg_pop1","5"};
cvar_t	sk_th_zombie_rat_dmg_pop2 = {"sk_th_zombie_rat_dmg_pop2","5"};
cvar_t	sk_th_zombie_rat_dmg_pop3 = {"sk_th_zombie_rat_dmg_pop3","5"};

// Zombie
cvar_t	sk_th_zombie_health1 = {"sk_th_zombie_health1","57"};
cvar_t	sk_th_zombie_health2 = {"sk_th_zombie_health2","72"};
cvar_t	sk_th_zombie_health3 = {"sk_th_zombie_health3","90"};

cvar_t	sk_th_zombie_dmg_one_slash1 = {"sk_th_zombie_dmg_one_slash1","10"};
cvar_t	sk_th_zombie_dmg_one_slash2 = {"sk_th_zombie_dmg_one_slash2","20"};
cvar_t	sk_th_zombie_dmg_one_slash3 = {"sk_th_zombie_dmg_one_slash3","20"};

cvar_t	sk_th_zombie_dmg_both_slash1 = {"sk_th_zombie_dmg_both_slash1","25"};
cvar_t	sk_th_zombie_dmg_both_slash2 = {"sk_th_zombie_dmg_both_slash2","40"};
cvar_t	sk_th_zombie_dmg_both_slash3 = {"sk_th_zombie_dmg_both_slash3","40"};

//Turret
cvar_t	sk_turret_health1 = {"sk_turret_health1","50"};
cvar_t	sk_turret_health2 = {"sk_turret_health2","50"};
cvar_t	sk_turret_health3 = {"sk_turret_health3","60"};

// MiniTurret
cvar_t	sk_miniturret_health1 = {"sk_miniturret_health1","40"};
cvar_t	sk_miniturret_health2 = {"sk_miniturret_health2","40"};
cvar_t	sk_miniturret_health3 = {"sk_miniturret_health3","50"};

// Sentry Turret
cvar_t	sk_sentry_health1 = {"sk_sentry_health1","40"};
cvar_t	sk_sentry_health2 = {"sk_sentry_health2","40"};
cvar_t	sk_sentry_health3 = {"sk_sentry_health3","50"};

// PLAYER WEAPONS

// Melee whack
cvar_t	sk_plr_crowbar1 = {"sk_plr_crowbar1","10"};
cvar_t	sk_plr_crowbar2 = {"sk_plr_crowbar2","10"};
cvar_t	sk_plr_crowbar3 = {"sk_plr_crowbar3","10"};

// Glock Round
cvar_t	sk_plr_9mm_bullet1 = {"sk_plr_9mm_bullet1","8"};
cvar_t	sk_plr_9mm_bullet2 = {"sk_plr_9mm_bullet2","8"};
cvar_t	sk_plr_9mm_bullet3 = {"sk_plr_9mm_bullet3","8"};

// 357 Round
cvar_t	sk_plr_357_bullet1 = {"sk_plr_357_bullet1","40"};
cvar_t	sk_plr_357_bullet2 = {"sk_plr_357_bullet2","40"};
cvar_t	sk_plr_357_bullet3 = {"sk_plr_357_bullet3","40"};

// MP5 Round
cvar_t	sk_plr_9mmAR_bullet1 = {"sk_plr_9mmAR_bullet1","5"};
cvar_t	sk_plr_9mmAR_bullet2 = {"sk_plr_9mmAR_bullet2","5"};
cvar_t	sk_plr_9mmAR_bullet3 = {"sk_plr_9mmAR_bullet3","5"};


// M203 grenade
cvar_t	sk_plr_9mmAR_grenade1 = {"sk_plr_9mmAR_grenade1","100"};
cvar_t	sk_plr_9mmAR_grenade2 = {"sk_plr_9mmAR_grenade2","100"};
cvar_t	sk_plr_9mmAR_grenade3 = {"sk_plr_9mmAR_grenade3","100"};


// Shotgun buckshot
cvar_t	sk_plr_buckshot1 = {"sk_plr_buckshot1","5"};
cvar_t	sk_plr_buckshot2 = {"sk_plr_buckshot2","5"};
cvar_t	sk_plr_buckshot3 = {"sk_plr_buckshot3","5"};


// Crossbow
cvar_t	sk_plr_xbow_bolt_client1 = {"sk_plr_xbow_bolt_client1","10"};
cvar_t	sk_plr_xbow_bolt_client2 = {"sk_plr_xbow_bolt_client2","10"};
cvar_t	sk_plr_xbow_bolt_client3 = {"sk_plr_xbow_bolt_client3","10"};

cvar_t	sk_plr_xbow_bolt_monster1 = {"sk_plr_xbow_bolt_monster1","50"};
cvar_t	sk_plr_xbow_bolt_monster2 = {"sk_plr_xbow_bolt_monster2","50"};
cvar_t	sk_plr_xbow_bolt_monster3 = {"sk_plr_xbow_bolt_monster3","50"};


// RPG
cvar_t	sk_plr_rpg1 = {"sk_plr_rpg1","100"};
cvar_t	sk_plr_rpg2 = {"sk_plr_rpg2","100"};
cvar_t	sk_plr_rpg3 = {"sk_plr_rpg3","100"};


// Zero Point Generator
cvar_t	sk_plr_gauss1 = {"sk_plr_gauss1","20"};
cvar_t	sk_plr_gauss2 = {"sk_plr_gauss2","20"};
cvar_t	sk_plr_gauss3 = {"sk_plr_gauss3","20"};


// Hand Grendade
cvar_t	sk_plr_hand_grenade1 = {"sk_plr_hand_grenade1","100"};
cvar_t	sk_plr_hand_grenade2 = {"sk_plr_hand_grenade2","100"};
cvar_t	sk_plr_hand_grenade3 = {"sk_plr_hand_grenade3","100"};

cvar_t sk_plr_hand_grenade_radius1 = {"sk_plr_hand_grenade_radius1","250"};
cvar_t sk_plr_hand_grenade_radius2 = {"sk_plr_hand_grenade_radius2","250"};
cvar_t sk_plr_hand_grenade_radius3 = {"sk_plr_hand_grenade_radius3","250"};
cvar_t sk_plr_rat_dmg_bite1 = {"sk_plr_rat_dmg_bite1","40"};
cvar_t sk_plr_rat_dmg_bite2 = {"sk_plr_rat_dmg_bite2","50"};
cvar_t sk_plr_rat_dmg_bite3 = {"sk_plr_rat_dmg_bite3","60"};
cvar_t sk_plr_awp1 = {"sk_plr_awp1","60"};
cvar_t sk_plr_awp2 = {"sk_plr_awp2","60"};
cvar_t sk_plr_awp3 = {"sk_plr_awp3","60"};
cvar_t sk_plr_umbrella1 = {"sk_plr_umbrella1","10"};
cvar_t sk_plr_umbrella2 = {"sk_plr_umbrella2","10"};
cvar_t sk_plr_umbrella3 = {"sk_plr_umbrella3","10"};
cvar_t sk_plr_valvebat1 = {"sk_plr_valvebat1","14"};
cvar_t sk_plr_valvebat2 = {"sk_plr_valvebat2","14"};
cvar_t sk_plr_valvebat3 = {"sk_plr_valvebat3","14"};
cvar_t sk_plr_knife1 = {"sk_plr_knife1","8"};
cvar_t sk_plr_knife2 = {"sk_plr_knife2","8"};
cvar_t sk_plr_knife3 = {"sk_plr_knife3","8"};
cvar_t sk_plr_beretta1 = {"sk_plr_beretta1","7"};
cvar_t sk_plr_beretta2 = {"sk_plr_beretta2","7"};
cvar_t sk_plr_beretta3 = {"sk_plr_beretta3","7"};
cvar_t sk_plr_deagle1 = {"sk_plr_deagle1","40"};
cvar_t sk_plr_deagle2 = {"sk_plr_deagle2","40"};
cvar_t sk_plr_deagle3 = {"sk_plr_deagle3","40"};
cvar_t sk_plr_uzi1 = {"sk_plr_uzi1","5"};
cvar_t sk_plr_uzi2 = {"sk_plr_uzi2","5"};
cvar_t sk_plr_uzi3 = {"sk_plr_uzi3","5"};
cvar_t sk_plr_fiveseven1 = {"sk_plr_fiveseven1","9"};
cvar_t sk_plr_fiveseven2 = {"sk_plr_fiveseven2","9"};
cvar_t sk_plr_fiveseven3 = {"sk_plr_fiveseven3","9"};
cvar_t sk_plr_m4a11 = {"sk_plr_m4a11","10"};
cvar_t sk_plr_m4a12 = {"sk_plr_m4a12","10"};
cvar_t sk_plr_m4a13 = {"sk_plr_m4a13","10"};
cvar_t sk_plr_mossberg1 = {"sk_plr_mossberg1","5"};
cvar_t sk_plr_mossberg2 = {"sk_plr_mossberg2","5"};
cvar_t sk_plr_mossberg3 = {"sk_plr_mossberg3","5"};
cvar_t sk_plr_g3sg11 = {"sk_plr_g3sg11","16"};
cvar_t sk_plr_g3sg12 = {"sk_plr_g3sg12","16"};
cvar_t sk_plr_g3sg13 = {"sk_plr_g3sg13","16"};
cvar_t sk_plr_scout1 = {"sk_plr_scout1","28"};
cvar_t sk_plr_scout2 = {"sk_plr_scout2","28"};
cvar_t sk_plr_scout3 = {"sk_plr_scout3","28"};
cvar_t sk_plr_tesla1 = {"sk_plr_tesla1","30"};
cvar_t sk_plr_tesla2 = {"sk_plr_tesla2","30"};
cvar_t sk_plr_tesla3 = {"sk_plr_tesla3","30"};
cvar_t sk_plr_m601 = {"sk_plr_m601","12"};
cvar_t sk_plr_m602 = {"sk_plr_m602","12"};
cvar_t sk_plr_m603 = {"sk_plr_m603","12"};
cvar_t sk_plr_chainsaw1 = {"sk_plr_chainsaw1","10"};
cvar_t sk_plr_chainsaw2 = {"sk_plr_chainsaw2","10"};
cvar_t sk_plr_chainsaw3 = {"sk_plr_chainsaw3","10"};
cvar_t sk_plr_knife_zombie1 = {"sk_plr_knife_zombie1","24"};
cvar_t sk_plr_knife_zombie2 = {"sk_plr_knife_zombie2","24"};
cvar_t sk_plr_knife_zombie3 = {"sk_plr_knife_zombie3","24"};
cvar_t sk_plr_knife_breakable1 = {"sk_plr_knife_breakable1","2"};
cvar_t sk_plr_knife_breakable2 = {"sk_plr_knife_breakable2","2"};
cvar_t sk_plr_knife_breakable3 = {"sk_plr_knife_breakable3","2"};
cvar_t sk_plr_valvebat_breakable1 = {"sk_plr_valvebat_breakable1","80"};
cvar_t sk_plr_valvebat_breakable2 = {"sk_plr_valvebat_breakable2","80"};
cvar_t sk_plr_valvebat_breakable3 = {"sk_plr_valvebat_breakable3","80"};


// Satchel Charge
cvar_t	sk_plr_satchel1	= {"sk_plr_satchel1","150"};
cvar_t	sk_plr_satchel2	= {"sk_plr_satchel2","150"};
cvar_t	sk_plr_satchel3	= {"sk_plr_satchel3","150"};


// Tripmine
cvar_t	sk_plr_tripmine1 = {"sk_plr_tripmine1","150"};
cvar_t	sk_plr_tripmine2 = {"sk_plr_tripmine2","150"};
cvar_t	sk_plr_tripmine3 = {"sk_plr_tripmine3","150"};


// WORLD WEAPONS
cvar_t	sk_th_enemy_heavy_bullet1 = {"sk_th_enemy_heavy_bullet1","8"};
cvar_t	sk_th_enemy_heavy_bullet2 = {"sk_th_enemy_heavy_bullet2","10"};
cvar_t	sk_th_enemy_heavy_bullet3 = {"sk_th_enemy_heavy_bullet3","10"};

cvar_t	sk_th_enemy_rifle_bullet1 = {"sk_th_enemy_rifle_bullet1","3"};
cvar_t	sk_th_enemy_rifle_bullet2 = {"sk_th_enemy_rifle_bullet2","4"};
cvar_t	sk_th_enemy_rifle_bullet3 = {"sk_th_enemy_rifle_bullet3","5"};

cvar_t	sk_th_zombie_cop_bullet1 = {"sk_th_zombie_cop_bullet1","5"};
cvar_t	sk_th_zombie_cop_bullet2 = {"sk_th_zombie_cop_bullet2","5"};
cvar_t	sk_th_zombie_cop_bullet3 = {"sk_th_zombie_cop_bullet3","8"};


// HORNET
cvar_t	sk_th_zork_dmg_hornet1 = {"sk_th_zork_dmg_hornet1","4"};
cvar_t	sk_th_zork_dmg_hornet2 = {"sk_th_zork_dmg_hornet2","5"};
cvar_t	sk_th_zork_dmg_hornet3 = {"sk_th_zork_dmg_hornet3","8"};

// HEALTH/CHARGE
cvar_t	sk_suitcharger1	= { "sk_suitcharger1","75" };
cvar_t	sk_suitcharger2	= { "sk_suitcharger2","50" };		
cvar_t	sk_suitcharger3	= { "sk_suitcharger3","35" };		

cvar_t	sk_battery1	= { "sk_battery1","15" };			
cvar_t	sk_battery2	= { "sk_battery2","15" };			
cvar_t	sk_battery3	= { "sk_battery3","10" };			

cvar_t	sk_healthcharger1	= { "sk_healthcharger1","50" };		
cvar_t	sk_healthcharger2	= { "sk_healthcharger2","40" };		
cvar_t	sk_healthcharger3	= { "sk_healthcharger3","25" };		

cvar_t	sk_healthkit1	= { "sk_healthkit1","40" };		
cvar_t	sk_healthkit2	= { "sk_healthkit2","40" };		
cvar_t	sk_healthkit3	= { "sk_healthkit3","30" };		

cvar_t	sk_scientist_heal1	= { "sk_scientist_heal1","25" };	
cvar_t	sk_scientist_heal2	= { "sk_scientist_heal2","25" };	
cvar_t	sk_scientist_heal3	= { "sk_scientist_heal3","25" };	


// monster damage adjusters
cvar_t	sk_th_hitgroup_head1	= { "sk_th_hitgroup_head1","3" };
cvar_t	sk_th_hitgroup_head2	= { "sk_th_hitgroup_head2","3" };
cvar_t	sk_th_hitgroup_head3	= { "sk_th_hitgroup_head3","3" };

cvar_t	sk_th_hitgroup_chest1	= { "sk_th_hitgroup_chest1","1" };
cvar_t	sk_th_hitgroup_chest2	= { "sk_th_hitgroup_chest2","1" };
cvar_t	sk_th_hitgroup_chest3	= { "sk_th_hitgroup_chest3","1" };

cvar_t	sk_th_hitgroup_stomach1	= { "sk_th_hitgroup_stomach1","1" };
cvar_t	sk_th_hitgroup_stomach2	= { "sk_th_hitgroup_stomach2","1" };
cvar_t	sk_th_hitgroup_stomach3	= { "sk_th_hitgroup_stomach3","1" };

cvar_t	sk_th_hitgroup_arm1	= { "sk_th_hitgroup_arm1","1" };
cvar_t	sk_th_hitgroup_arm2	= { "sk_th_hitgroup_arm2","1" };
cvar_t	sk_th_hitgroup_arm3	= { "sk_th_hitgroup_arm3","1" };

cvar_t	sk_th_hitgroup_leg1	= { "sk_th_hitgroup_leg1","1" };
cvar_t	sk_th_hitgroup_leg2	= { "sk_th_hitgroup_leg2","1" };
cvar_t	sk_th_hitgroup_leg3	= { "sk_th_hitgroup_leg3","1" };

// player damage adjusters
cvar_t	sk_player_head1	= { "sk_player_head1","3" };
cvar_t	sk_player_head2	= { "sk_player_head2","3" };
cvar_t	sk_player_head3	= { "sk_player_head3","3" };

cvar_t	sk_player_chest1 = { "sk_player_chest1","1" };
cvar_t	sk_player_chest2 = { "sk_player_chest2","1" };
cvar_t	sk_player_chest3 = { "sk_player_chest3","1" };

cvar_t	sk_player_stomach1 = { "sk_player_stomach1","1" };
cvar_t	sk_player_stomach2 = { "sk_player_stomach2","1" };
cvar_t	sk_player_stomach3 = { "sk_player_stomach3","1" };

cvar_t	sk_player_arm1	= { "sk_player_arm1","1" };
cvar_t	sk_player_arm2	= { "sk_player_arm2","1" };
cvar_t	sk_player_arm3	= { "sk_player_arm3","1" };

cvar_t	sk_player_leg1	= { "sk_player_leg1","1" };
cvar_t	sk_player_leg2	= { "sk_player_leg2","1" };
cvar_t	sk_player_leg3	= { "sk_player_leg3","1" };

// END Cvars for Skill Level settings

cvar_t sv_pushable_fixed_tick_fudge = { "sv_pushable_fixed_tick_fudge", "15" };
cvar_t sv_busters = { "sv_busters", "0" };

extern void WeaponRecoilRegisterServerCvars( void );
extern void WeaponSpreadRegisterServerCvars( void );

// Register your console variables here
// This gets called one time when the game is initialied
void TreeColliders_Init( void );

void GameDLLInit( void )
{
	TreeColliders_Init();
	g_engfuncs.pfnAddServerCommand("ragdoll_checksettings", Ragdoll_QueueSettingsCheck);
	PickupLayout_RegisterCommands();
	Regress_RegisterCommands();
	NavTest_RegisterCommands();
	Nav_RegisterCommands();
	ModelViewer_RegisterCommands();
	Script_RegisterCommands();
	Fire_RegisterCommands();
	Turret_RegisterCvars();
	g_psv_gravity = CVAR_GET_POINTER( "sv_gravity" );
	g_psv_aim = CVAR_GET_POINTER( "sv_aim" );
	g_psv_allow_autoaim = CVAR_GET_POINTER( "sv_allow_autoaim" );
	g_footsteps = CVAR_GET_POINTER( "mp_footsteps" );

	g_psv_developer = CVAR_GET_POINTER( "developer" );

	g_enable_cheats = CVAR_GET_POINTER( "sv_cheats" );

	CVAR_REGISTER( &build_commit );
	CVAR_REGISTER( &build_branch );

	CVAR_REGISTER( &displaysoundlist );
	CVAR_REGISTER( &th_respawn_at );
	CVAR_REGISTER( &allow_spectators );

	CVAR_REGISTER( &teamplay );
	CVAR_REGISTER( &fraglimit );
	CVAR_REGISTER( &timelimit );

	CVAR_REGISTER( &fragsleft );
	CVAR_REGISTER( &timeleft );

	CVAR_REGISTER( &friendlyfire );
	CVAR_REGISTER( &falldamage );
	CVAR_REGISTER( &weaponstay );
	CVAR_REGISTER( &selfgauss );
	CVAR_REGISTER( &chargerfix );
	CVAR_REGISTER( &satchelfix );
	CVAR_REGISTER( &explosionfix );
	CVAR_REGISTER( &monsteryawspeedfix );
	CVAR_REGISTER( &corpsephysics );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_ragdolls_storage.name ))
		sv_ragdolls = existing;
	else
		CVAR_REGISTER( &sv_ragdolls_storage );
	CVAR_REGISTER( &sv_ignore_monster_fade_corpse );
	CVAR_REGISTER( &sv_kill_push );
	CVAR_REGISTER( &sv_kill_push_min );
	CVAR_REGISTER( &sv_kill_push_max );
	CVAR_REGISTER( &sv_kill_push_damage );
	CVAR_REGISTER( &sv_ragdoll_death_speed );
	CVAR_REGISTER( &sv_corpses );
	CVAR_REGISTER( &sv_ragdoll_death_lift );
	CVAR_REGISTER( &killfx_human_head_gibs );
	if( cvar_t *existing = CVAR_GET_POINTER(sv_dismemberment_storage.name) ) sv_dismemberment=existing;
	else CVAR_REGISTER(&sv_dismemberment_storage);
	CVAR_REGISTER( &sv_zork_heart_hit_radius );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_physical_bullets_storage.name ))
		sv_physical_bullets = existing;
	else
		CVAR_REGISTER( &sv_physical_bullets_storage );
	CVAR_REGISTER( &sv_bullet_speed );
	CVAR_REGISTER( &sv_bullet_gravity );
	CVAR_REGISTER( &sv_bullet_size );
	CVAR_REGISTER( &sv_bullet_aim_mode );
	CVAR_REGISTER( &sv_bullet_zero_distance );
	CVAR_REGISTER( &sv_player_bullet_view_punch );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_hitscan_impact_delay_storage.name ) )
		sv_hitscan_impact_delay = existing;
	else
		CVAR_REGISTER( &sv_hitscan_impact_delay_storage );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_hitscan_impact_delay_min_storage.name ) )
		sv_hitscan_impact_delay_min = existing;
	else
		CVAR_REGISTER( &sv_hitscan_impact_delay_min_storage );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_hitscan_impact_delay_max_storage.name ) )
		sv_hitscan_impact_delay_max = existing;
	else
		CVAR_REGISTER( &sv_hitscan_impact_delay_max_storage );
	CVAR_REGISTER( &sv_stamina_enabled );
	CVAR_REGISTER( &sv_stamina_max );
	CVAR_REGISTER( &sv_stamina_regen_rate );
	CVAR_REGISTER( &sv_stamina_regen_delay );
	CVAR_REGISTER( &sv_stamina_depleted_regen_delay );
	CVAR_REGISTER( &sv_stamina_sprint_drain_rate );
	CVAR_REGISTER( &sv_stamina_sprint_min_speed );
	CVAR_REGISTER( &sv_stamina_sprint_resume_fraction );
	CVAR_REGISTER( &sv_stamina_sprint_cooldown );
	CVAR_REGISTER( &sv_stamina_jump_cost );
	CVAR_REGISTER( &sv_stamina_underwater_seconds );
	CVAR_REGISTER( &sv_adrenaline_blue_intensity );
	CVAR_REGISTER( &sv_interact_enabled );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_interact_pickups_require_use_storage.name ))
		sv_interact_pickups_require_use = existing;
	else
		CVAR_REGISTER( &sv_interact_pickups_require_use_storage );
	if( cvar_t *existing = CVAR_GET_POINTER( sv_interact_outline_radius_storage.name ))
		sv_interact_outline_radius = existing;
	else
		CVAR_REGISTER( &sv_interact_outline_radius_storage );
	CVAR_REGISTER( &sv_interact_outline_full_opacity_radius );
	CVAR_REGISTER( &sv_interact_use_range );
	CVAR_REGISTER( &sv_interact_aim_dot );
	CVAR_REGISTER( &sv_interact_hitbox_targeting );
	CVAR_REGISTER( &sv_interact_update_rate );
	CVAR_REGISTER( &sv_interact_max_candidates );
	CVAR_REGISTER( &sv_interact_require_los );
	CVAR_REGISTER( &sv_interact_item_require_los );
	CVAR_REGISTER( &sv_interact_outline_enemies );
	CVAR_REGISTER( &sv_interact_outline_friendlies );
	CVAR_REGISTER( &sv_interact_enemy_radius );
	CVAR_REGISTER( &sv_interact_enemy_full_opacity_radius );
	CVAR_REGISTER( &sv_interact_enemy_require_los );
	CVAR_REGISTER( &sv_interact_friendly_require_los );
	CVAR_REGISTER( &sv_interact_debug );
	CVAR_REGISTER( &pushablemode );
	CVAR_REGISTER( &forcerespawn );
	CVAR_REGISTER( &flashlight );
	CVAR_REGISTER( &aimcrosshair );
	CVAR_REGISTER( &decalfrequency );
	CVAR_REGISTER( &teamlist );
	CVAR_REGISTER( &teamoverride );
	CVAR_REGISTER( &defaultteam );
	CVAR_REGISTER( &allowmonsters );
	CVAR_REGISTER( &bhopcap );
	CVAR_REGISTER( &multibyte_only );

	CVAR_REGISTER( &mp_chattime );
	CVAR_REGISTER( &sv_busters );
	WeaponSpreadRegisterServerCvars();
	WeaponRecoilRegisterServerCvars();


// REGISTER CVARS FOR SKILL LEVEL STUFF
	// Agrunt
	CVAR_REGISTER( &sk_th_zork_health1 );// {"sk_th_zork_health1","0"};
	CVAR_REGISTER( &sk_th_zork_health2 );// {"sk_th_zork_health2","0"};
	CVAR_REGISTER( &sk_th_zork_health3 );// {"sk_th_zork_health3","0"};
	CVAR_REGISTER( &sk_th_barnacle_health1 );
	CVAR_REGISTER( &sk_th_barnacle_health2 );
	CVAR_REGISTER( &sk_th_barnacle_health3 );
	CVAR_REGISTER( &sk_th_babykelly_health1 );
	CVAR_REGISTER( &sk_th_babykelly_health2 );
	CVAR_REGISTER( &sk_th_babykelly_health3 );
	CVAR_REGISTER( &sk_th_hand_health1 );
	CVAR_REGISTER( &sk_th_hand_health2 );
	CVAR_REGISTER( &sk_th_hand_health3 );
	CVAR_REGISTER( &sk_th_zombiebull_health1 );
	CVAR_REGISTER( &sk_th_zombiebull_health2 );
	CVAR_REGISTER( &sk_th_zombiebull_health3 );
	CVAR_REGISTER( &sk_th_megasquid_health1 );
	CVAR_REGISTER( &sk_th_megasquid_health2 );
	CVAR_REGISTER( &sk_th_megasquid_health3 );
	CVAR_REGISTER( &sk_th_cyberfranklin_health1 );
	CVAR_REGISTER( &sk_th_cyberfranklin_health2 );
	CVAR_REGISTER( &sk_th_cyberfranklin_health3 );
	CVAR_REGISTER( &sk_th_chester_rockwood_health1 );
	CVAR_REGISTER( &sk_th_chester_rockwood_health2 );
	CVAR_REGISTER( &sk_th_chester_rockwood_health3 );
	CVAR_REGISTER( &sk_ammo_pickup_scale1 );
	CVAR_REGISTER( &sk_ammo_pickup_scale2 );
	CVAR_REGISTER( &sk_ammo_pickup_scale3 );
	CVAR_REGISTER( &sk_medkit_heal1 );
	CVAR_REGISTER( &sk_medkit_heal2 );
	CVAR_REGISTER( &sk_medkit_heal3 );
	CVAR_REGISTER( &sk_th_zork_heart_expose1 );
	CVAR_REGISTER( &sk_th_zork_heart_expose2 );
	CVAR_REGISTER( &sk_th_zork_heart_expose3 );
	CVAR_REGISTER( &sk_th_zork_heart_mult1 );
	CVAR_REGISTER( &sk_th_zork_heart_mult2 );
	CVAR_REGISTER( &sk_th_zork_heart_mult3 );
	CVAR_REGISTER( &sk_th_zombie_fresh_health1 );
	CVAR_REGISTER( &sk_th_zombie_fresh_health2 );
	CVAR_REGISTER( &sk_th_zombie_fresh_health3 );

	CVAR_REGISTER( &sk_th_zork_dmg_punch1 );// {"sk_th_zork_dmg_punch1","0"};
	CVAR_REGISTER( &sk_th_zork_dmg_punch2 );// {"sk_th_zork_dmg_punch2","0"};
	CVAR_REGISTER( &sk_th_zork_dmg_punch3 );// {"sk_th_zork_dmg_punch3","0"};

	// Apache
	CVAR_REGISTER( &sk_th_apache_health1 );// {"sk_th_apache_health1","0"};
	CVAR_REGISTER( &sk_th_apache_health2 );// {"sk_th_apache_health2","0"};
	CVAR_REGISTER( &sk_th_apache_health3 );// {"sk_th_apache_health3","0"};

	// Barney
	CVAR_REGISTER( &sk_th_zombie_cop_health1 );// {"sk_th_zombie_cop_health1","0"};
	CVAR_REGISTER( &sk_th_zombie_cop_health2 );// {"sk_th_zombie_cop_health2","0"};
	CVAR_REGISTER( &sk_th_zombie_cop_health3 );// {"sk_th_zombie_cop_health3","0"};

	// Bullsquid
	CVAR_REGISTER( &sk_th_bullsquid_health1 );// {"sk_th_bullsquid_health1","0"};
	CVAR_REGISTER( &sk_th_bullsquid_health2 );// {"sk_th_bullsquid_health2","0"};
	CVAR_REGISTER( &sk_th_bullsquid_health3 );// {"sk_th_bullsquid_health3","0"};

	CVAR_REGISTER( &sk_th_bullsquid_dmg_bite1 );// {"sk_th_bullsquid_dmg_bite1","0"};
	CVAR_REGISTER( &sk_th_bullsquid_dmg_bite2 );// {"sk_th_bullsquid_dmg_bite2","0"};
	CVAR_REGISTER( &sk_th_bullsquid_dmg_bite3 );// {"sk_th_bullsquid_dmg_bite3","0"};

	CVAR_REGISTER( &sk_th_bullsquid_dmg_whip1 );// {"sk_th_bullsquid_dmg_whip1","0"};
	CVAR_REGISTER( &sk_th_bullsquid_dmg_whip2 );// {"sk_th_bullsquid_dmg_whip2","0"};
	CVAR_REGISTER( &sk_th_bullsquid_dmg_whip3 );// {"sk_th_bullsquid_dmg_whip3","0"};

	CVAR_REGISTER( &sk_th_bullsquid_dmg_spit1 );// {"sk_th_bullsquid_dmg_spit1","0"};
	CVAR_REGISTER( &sk_th_bullsquid_dmg_spit2 );// {"sk_th_bullsquid_dmg_spit2","0"};
	CVAR_REGISTER( &sk_th_bullsquid_dmg_spit3 );// {"sk_th_bullsquid_dmg_spit3","0"};

	CVAR_REGISTER( &sk_bigmomma_health_factor1 );// {"sk_bigmomma_health_factor1","1.0"};
	CVAR_REGISTER( &sk_bigmomma_health_factor2 );// {"sk_bigmomma_health_factor2","1.0"};
	CVAR_REGISTER( &sk_bigmomma_health_factor3 );// {"sk_bigmomma_health_factor3","1.0"};

	CVAR_REGISTER( &sk_bigmomma_dmg_slash1 );// {"sk_bigmomma_dmg_slash1","50"};
	CVAR_REGISTER( &sk_bigmomma_dmg_slash2 );// {"sk_bigmomma_dmg_slash2","50"};
	CVAR_REGISTER( &sk_bigmomma_dmg_slash3 );// {"sk_bigmomma_dmg_slash3","50"};

	CVAR_REGISTER( &sk_bigmomma_dmg_blast1 );// {"sk_bigmomma_dmg_blast1","100"};
	CVAR_REGISTER( &sk_bigmomma_dmg_blast2 );// {"sk_bigmomma_dmg_blast2","100"};
	CVAR_REGISTER( &sk_bigmomma_dmg_blast3 );// {"sk_bigmomma_dmg_blast3","100"};

	CVAR_REGISTER( &sk_bigmomma_radius_blast1 );// {"sk_bigmomma_radius_blast1","250"};
	CVAR_REGISTER( &sk_bigmomma_radius_blast2 );// {"sk_bigmomma_radius_blast2","250"};
	CVAR_REGISTER( &sk_bigmomma_radius_blast3 );// {"sk_bigmomma_radius_blast3","250"};

	// Gargantua
	CVAR_REGISTER( &sk_gargantua_health1 );// {"sk_gargantua_health1","0"};
	CVAR_REGISTER( &sk_gargantua_health2 );// {"sk_gargantua_health2","0"};
	CVAR_REGISTER( &sk_gargantua_health3 );// {"sk_gargantua_health3","0"};

	CVAR_REGISTER( &sk_gargantua_dmg_slash1 );// {"sk_gargantua_dmg_slash1","0"};
	CVAR_REGISTER( &sk_gargantua_dmg_slash2 );// {"sk_gargantua_dmg_slash2","0"};
	CVAR_REGISTER( &sk_gargantua_dmg_slash3 );// {"sk_gargantua_dmg_slash3","0"};

	CVAR_REGISTER( &sk_gargantua_dmg_fire1 );// {"sk_gargantua_dmg_fire1","0"};
	CVAR_REGISTER( &sk_gargantua_dmg_fire2 );// {"sk_gargantua_dmg_fire2","0"};
	CVAR_REGISTER( &sk_gargantua_dmg_fire3 );// {"sk_gargantua_dmg_fire3","0"};

	CVAR_REGISTER( &sk_gargantua_dmg_stomp1 );// {"sk_gargantua_dmg_stomp1","0"};
	CVAR_REGISTER( &sk_gargantua_dmg_stomp2 );// {"sk_gargantua_dmg_stomp2","0"};
	CVAR_REGISTER( &sk_gargantua_dmg_stomp3	);// {"sk_gargantua_dmg_stomp3","0"};

	// Hassassin
	CVAR_REGISTER( &sk_hassassin_health1 );// {"sk_hassassin_health1","0"};
	CVAR_REGISTER( &sk_hassassin_health2 );// {"sk_hassassin_health2","0"};
	CVAR_REGISTER( &sk_hassassin_health3 );// {"sk_hassassin_health3","0"};

	// Headcrab
	CVAR_REGISTER( &sk_th_head_crab_health1 );// {"sk_th_head_crab_health1","0"};
	CVAR_REGISTER( &sk_th_head_crab_health2 );// {"sk_th_head_crab_health2","0"};
	CVAR_REGISTER( &sk_th_head_crab_health3 );// {"sk_th_head_crab_health3","0"};

	CVAR_REGISTER( &sk_th_head_crab_dmg_bite1 );// {"sk_th_head_crab_dmg_bite1","0"};
	CVAR_REGISTER( &sk_th_head_crab_dmg_bite2 );// {"sk_th_head_crab_dmg_bite2","0"};
	CVAR_REGISTER( &sk_th_head_crab_dmg_bite3 );// {"sk_th_head_crab_dmg_bite3","0"};

	// Hgrunt
	CVAR_REGISTER( &sk_th_soldier_health1 );// {"sk_th_soldier_health1","0"};
	CVAR_REGISTER( &sk_th_soldier_health2 );// {"sk_th_soldier_health2","0"};
	CVAR_REGISTER( &sk_th_soldier_health3 );// {"sk_th_soldier_health3","0"};

	CVAR_REGISTER( &sk_th_soldier_kick1 );// {"sk_th_soldier_kick1","0"};
	CVAR_REGISTER( &sk_th_soldier_kick2 );// {"sk_th_soldier_kick2","0"};
	CVAR_REGISTER( &sk_th_soldier_kick3 );// {"sk_th_soldier_kick3","0"};

	CVAR_REGISTER( &sk_th_soldier_pellets1 );
	CVAR_REGISTER( &sk_th_soldier_pellets2 );
	CVAR_REGISTER( &sk_th_soldier_pellets3 );

	CVAR_REGISTER( &sk_th_soldier_gspeed1 );
	CVAR_REGISTER( &sk_th_soldier_gspeed2 );
	CVAR_REGISTER( &sk_th_soldier_gspeed3 );

	// Houndeye
	for( int i = 0; i < (int)ARRAYSIZE( sk_th_enemies ); ++i )
		CVAR_REGISTER( &sk_th_enemies[i] );

	CVAR_REGISTER( &sk_th_hound_health1 );// {"sk_th_hound_health1","0"};
	CVAR_REGISTER( &sk_th_hound_health2 );// {"sk_th_hound_health2","0"};
	CVAR_REGISTER( &sk_th_hound_health3 );// {"sk_th_hound_health3","0"};

	CVAR_REGISTER( &sk_th_hound_dmg_bite1 );// {"sk_th_hound_dmg_bite1","0"};
	CVAR_REGISTER( &sk_th_hound_dmg_bite2 );// {"sk_th_hound_dmg_bite2","0"};
	CVAR_REGISTER( &sk_th_hound_dmg_bite3 );// {"sk_th_hound_dmg_bite3","0"};

	// ISlave
	CVAR_REGISTER( &sk_th_kelly_health1 );// {"sk_th_kelly_health1","0"};
	CVAR_REGISTER( &sk_th_kelly_health2 );// {"sk_th_kelly_health2","0"};
	CVAR_REGISTER( &sk_th_kelly_health3 );// {"sk_th_kelly_health3","0"};

	CVAR_REGISTER( &sk_th_kelly_dmg_claw1 );// {"sk_th_kelly_dmg_claw1","0"};
	CVAR_REGISTER( &sk_th_kelly_dmg_claw2 );// {"sk_th_kelly_dmg_claw2","0"};
	CVAR_REGISTER( &sk_th_kelly_dmg_claw3 );// {"sk_th_kelly_dmg_claw3","0"};

	CVAR_REGISTER( &sk_th_kelly_dmg_clawrake1 );// {"sk_th_kelly_dmg_clawrake1","0"};
	CVAR_REGISTER( &sk_th_kelly_dmg_clawrake2 );// {"sk_th_kelly_dmg_clawrake2","0"};
	CVAR_REGISTER( &sk_th_kelly_dmg_clawrake3 );// {"sk_th_kelly_dmg_clawrake3","0"};

	CVAR_REGISTER( &sk_th_kelly_dmg_zap1 );// {"sk_th_kelly_dmg_zap1","0"};
	CVAR_REGISTER( &sk_th_kelly_dmg_zap2 );// {"sk_th_kelly_dmg_zap2","0"};
	CVAR_REGISTER( &sk_th_kelly_dmg_zap3 );// {"sk_th_kelly_dmg_zap3","0"};

	// Icthyosaur
	CVAR_REGISTER( &sk_th_zombie_shark_health1 );// {"sk_th_zombie_shark_health1","0"};
	CVAR_REGISTER( &sk_th_zombie_shark_health2 );// {"sk_th_zombie_shark_health2","0"};
	CVAR_REGISTER( &sk_th_zombie_shark_health3 );// {"sk_th_zombie_shark_health3","0"};

	CVAR_REGISTER( &sk_th_zombie_shark_dmg_bite1 );// {"sk_th_zombie_shark_health3","0"};
	CVAR_REGISTER( &sk_th_zombie_shark_dmg_bite2 );// {"sk_th_zombie_shark_health3","0"};
	CVAR_REGISTER( &sk_th_zombie_shark_dmg_bite3 );// {"sk_th_zombie_shark_health3","0"};

	// Leech
	CVAR_REGISTER( &sk_th_zombie_fish_health1 );// {"sk_th_zombie_fish_health1","0"};
	CVAR_REGISTER( &sk_th_zombie_fish_health2 );// {"sk_th_zombie_fish_health2","0"};
	CVAR_REGISTER( &sk_th_zombie_fish_health3 );// {"sk_th_zombie_fish_health3","0"};

	CVAR_REGISTER( &sk_th_zombie_fish_dmg_bite1 );// {"sk_th_zombie_fish_dmg_bite1","0"};
	CVAR_REGISTER( &sk_th_zombie_fish_dmg_bite2 );// {"sk_th_zombie_fish_dmg_bite2","0"};
	CVAR_REGISTER( &sk_th_zombie_fish_dmg_bite3 );// {"sk_th_zombie_fish_dmg_bite3","0"};

	// Controller
	CVAR_REGISTER( &sk_controller_health1 );
	CVAR_REGISTER( &sk_controller_health2 );
	CVAR_REGISTER( &sk_controller_health3 );

	CVAR_REGISTER( &sk_controller_dmgzap1 );
	CVAR_REGISTER( &sk_controller_dmgzap2 );
	CVAR_REGISTER( &sk_controller_dmgzap3 );

	CVAR_REGISTER( &sk_controller_speedball1 );
	CVAR_REGISTER( &sk_controller_speedball2 );
	CVAR_REGISTER( &sk_controller_speedball3 );

	CVAR_REGISTER( &sk_controller_dmgball1 );
	CVAR_REGISTER( &sk_controller_dmgball2 );
	CVAR_REGISTER( &sk_controller_dmgball3 );

	// Nihilanth
	CVAR_REGISTER( &sk_nihilanth_health1 );// {"sk_nihilanth_health1","0"};
	CVAR_REGISTER( &sk_nihilanth_health2 );// {"sk_nihilanth_health2","0"};
	CVAR_REGISTER( &sk_nihilanth_health3 );// {"sk_nihilanth_health3","0"};

	CVAR_REGISTER( &sk_nihilanth_zap1 );
	CVAR_REGISTER( &sk_nihilanth_zap2 );
	CVAR_REGISTER( &sk_nihilanth_zap3 );

	// Scientist
	CVAR_REGISTER( &sk_scientist_health1 );// {"sk_scientist_health1","0"};
	CVAR_REGISTER( &sk_scientist_health2 );// {"sk_scientist_health2","0"};
	CVAR_REGISTER( &sk_scientist_health3 );// {"sk_scientist_health3","0"};

	// Snark
	CVAR_REGISTER( &sk_th_zombie_rat_health1 );// {"sk_th_zombie_rat_health1","0"};
	CVAR_REGISTER( &sk_th_zombie_rat_health2 );// {"sk_th_zombie_rat_health2","0"};
	CVAR_REGISTER( &sk_th_zombie_rat_health3 );// {"sk_th_zombie_rat_health3","0"};

	CVAR_REGISTER( &sk_th_zombie_rat_dmg_bite1 );// {"sk_th_zombie_rat_dmg_bite1","0"};
	CVAR_REGISTER( &sk_th_zombie_rat_dmg_bite2 );// {"sk_th_zombie_rat_dmg_bite2","0"};
	CVAR_REGISTER( &sk_th_zombie_rat_dmg_bite3 );// {"sk_th_zombie_rat_dmg_bite3","0"};

	CVAR_REGISTER( &sk_th_zombie_rat_dmg_pop1 );// {"sk_th_zombie_rat_dmg_pop1","0"};
	CVAR_REGISTER( &sk_th_zombie_rat_dmg_pop2 );// {"sk_th_zombie_rat_dmg_pop2","0"};
	CVAR_REGISTER( &sk_th_zombie_rat_dmg_pop3 );// {"sk_th_zombie_rat_dmg_pop3","0"};

	// Zombie
	CVAR_REGISTER( &sk_th_zombie_health1 );// {"sk_th_zombie_health1","0"};
	CVAR_REGISTER( &sk_th_zombie_health2 );// {"sk_th_zombie_health3","0"};
	CVAR_REGISTER( &sk_th_zombie_health3 );// {"sk_th_zombie_health3","0"};

	CVAR_REGISTER( &sk_th_zombie_dmg_one_slash1 );// {"sk_th_zombie_dmg_one_slash1","0"};
	CVAR_REGISTER( &sk_th_zombie_dmg_one_slash2 );// {"sk_th_zombie_dmg_one_slash2","0"};
	CVAR_REGISTER( &sk_th_zombie_dmg_one_slash3 );// {"sk_th_zombie_dmg_one_slash3","0"};

	CVAR_REGISTER( &sk_th_zombie_dmg_both_slash1 );// {"sk_th_zombie_dmg_both_slash1","0"};
	CVAR_REGISTER( &sk_th_zombie_dmg_both_slash2 );// {"sk_th_zombie_dmg_both_slash2","0"};
	CVAR_REGISTER( &sk_th_zombie_dmg_both_slash3 );// {"sk_th_zombie_dmg_both_slash3","0"};

	//Turret
	CVAR_REGISTER( &sk_turret_health1 );// {"sk_turret_health1","0"};
	CVAR_REGISTER( &sk_turret_health2 );// {"sk_turret_health2","0"};
	CVAR_REGISTER( &sk_turret_health3 );// {"sk_turret_health3","0"};

	// MiniTurret
	CVAR_REGISTER( &sk_miniturret_health1 );// {"sk_miniturret_health1","0"};
	CVAR_REGISTER( &sk_miniturret_health2 );// {"sk_miniturret_health2","0"};
	CVAR_REGISTER( &sk_miniturret_health3 );// {"sk_miniturret_health3","0"};

	// Sentry Turret
	CVAR_REGISTER( &sk_sentry_health1 );// {"sk_sentry_health1","0"};
	CVAR_REGISTER( &sk_sentry_health2 );// {"sk_sentry_health2","0"};
	CVAR_REGISTER( &sk_sentry_health3 );// {"sk_sentry_health3","0"};


	// PLAYER WEAPONS

	// Melee whack
	CVAR_REGISTER( &sk_plr_crowbar1 );// {"sk_plr_crowbar1","0"};
	CVAR_REGISTER( &sk_plr_crowbar2 );// {"sk_plr_crowbar2","0"};
	CVAR_REGISTER( &sk_plr_crowbar3 );// {"sk_plr_crowbar3","0"};

	// Glock Round
	CVAR_REGISTER( &sk_plr_9mm_bullet1 );// {"sk_plr_9mm_bullet1","0"};
	CVAR_REGISTER( &sk_plr_9mm_bullet2 );// {"sk_plr_9mm_bullet2","0"};
	CVAR_REGISTER( &sk_plr_9mm_bullet3 );// {"sk_plr_9mm_bullet3","0"};

	// 357 Round
	CVAR_REGISTER( &sk_plr_357_bullet1 );// {"sk_plr_357_bullet1","0"};
	CVAR_REGISTER( &sk_plr_357_bullet2 );// {"sk_plr_357_bullet2","0"};
	CVAR_REGISTER( &sk_plr_357_bullet3 );// {"sk_plr_357_bullet3","0"};

	// MP5 Round
	CVAR_REGISTER( &sk_plr_9mmAR_bullet1 );// {"sk_plr_9mmAR_bullet1","0"};
	CVAR_REGISTER( &sk_plr_9mmAR_bullet2 );// {"sk_plr_9mmAR_bullet2","0"};
	CVAR_REGISTER( &sk_plr_9mmAR_bullet3 );// {"sk_plr_9mmAR_bullet3","0"};

	// M203 grenade
	CVAR_REGISTER( &sk_plr_9mmAR_grenade1 );// {"sk_plr_9mmAR_grenade1","0"};
	CVAR_REGISTER( &sk_plr_9mmAR_grenade2 );// {"sk_plr_9mmAR_grenade2","0"};
	CVAR_REGISTER( &sk_plr_9mmAR_grenade3 );// {"sk_plr_9mmAR_grenade3","0"};

	// Shotgun buckshot
	CVAR_REGISTER( &sk_plr_buckshot1 );// {"sk_plr_buckshot1","0"};
	CVAR_REGISTER( &sk_plr_buckshot2 );// {"sk_plr_buckshot2","0"};
	CVAR_REGISTER( &sk_plr_buckshot3 );// {"sk_plr_buckshot3","0"};

	// Crossbow
	CVAR_REGISTER( &sk_plr_xbow_bolt_monster1 );// {"sk_plr_xbow_bolt1","0"};
	CVAR_REGISTER( &sk_plr_xbow_bolt_monster2 );// {"sk_plr_xbow_bolt2","0"};
	CVAR_REGISTER( &sk_plr_xbow_bolt_monster3 );// {"sk_plr_xbow_bolt3","0"};

	CVAR_REGISTER( &sk_plr_xbow_bolt_client1 );// {"sk_plr_xbow_bolt1","0"};
	CVAR_REGISTER( &sk_plr_xbow_bolt_client2 );// {"sk_plr_xbow_bolt2","0"};
	CVAR_REGISTER( &sk_plr_xbow_bolt_client3 );// {"sk_plr_xbow_bolt3","0"};

	// RPG
	CVAR_REGISTER( &sk_plr_rpg1 );// {"sk_plr_rpg1","0"};
	CVAR_REGISTER( &sk_plr_rpg2 );// {"sk_plr_rpg2","0"};
	CVAR_REGISTER( &sk_plr_rpg3 );// {"sk_plr_rpg3","0"};

	// Gauss Gun
	CVAR_REGISTER( &sk_plr_gauss1 );// {"sk_plr_gauss1","0"};
	CVAR_REGISTER( &sk_plr_gauss2 );// {"sk_plr_gauss2","0"};
	CVAR_REGISTER( &sk_plr_gauss3 );// {"sk_plr_gauss3","0"};

	// Hand Grendade
	CVAR_REGISTER( &sk_plr_hand_grenade1 );// {"sk_plr_hand_grenade1","0"};
	CVAR_REGISTER( &sk_plr_hand_grenade2 );// {"sk_plr_hand_grenade2","0"};
	CVAR_REGISTER( &sk_plr_hand_grenade3 );// {"sk_plr_hand_grenade3","0"};
	CVAR_REGISTER( &sk_plr_hand_grenade_radius1 );
	CVAR_REGISTER( &sk_plr_hand_grenade_radius2 );
	CVAR_REGISTER( &sk_plr_hand_grenade_radius3 );
	CVAR_REGISTER( &sk_plr_rat_dmg_bite1 );
	CVAR_REGISTER( &sk_plr_rat_dmg_bite2 );
	CVAR_REGISTER( &sk_plr_rat_dmg_bite3 );
	CVAR_REGISTER( &sk_plr_awp1 );
	CVAR_REGISTER( &sk_plr_awp2 );
	CVAR_REGISTER( &sk_plr_awp3 );
	CVAR_REGISTER( &sk_plr_umbrella1 );
	CVAR_REGISTER( &sk_plr_umbrella2 );
	CVAR_REGISTER( &sk_plr_umbrella3 );
	CVAR_REGISTER( &sk_plr_valvebat1 );
	CVAR_REGISTER( &sk_plr_valvebat2 );
	CVAR_REGISTER( &sk_plr_valvebat3 );
	CVAR_REGISTER( &sk_plr_knife1 );
	CVAR_REGISTER( &sk_plr_knife2 );
	CVAR_REGISTER( &sk_plr_knife3 );
	CVAR_REGISTER( &sk_plr_beretta1 );
	CVAR_REGISTER( &sk_plr_beretta2 );
	CVAR_REGISTER( &sk_plr_beretta3 );
	CVAR_REGISTER( &sk_plr_deagle1 );
	CVAR_REGISTER( &sk_plr_deagle2 );
	CVAR_REGISTER( &sk_plr_deagle3 );
	CVAR_REGISTER( &sk_plr_uzi1 );
	CVAR_REGISTER( &sk_plr_uzi2 );
	CVAR_REGISTER( &sk_plr_uzi3 );
	CVAR_REGISTER( &sk_plr_fiveseven1 );
	CVAR_REGISTER( &sk_plr_fiveseven2 );
	CVAR_REGISTER( &sk_plr_fiveseven3 );
	CVAR_REGISTER( &sk_plr_m4a11 );
	CVAR_REGISTER( &sk_plr_m4a12 );
	CVAR_REGISTER( &sk_plr_m4a13 );
	CVAR_REGISTER( &sk_plr_mossberg1 );
	CVAR_REGISTER( &sk_plr_mossberg2 );
	CVAR_REGISTER( &sk_plr_mossberg3 );
	CVAR_REGISTER( &sk_plr_g3sg11 );
	CVAR_REGISTER( &sk_plr_g3sg12 );
	CVAR_REGISTER( &sk_plr_g3sg13 );
	CVAR_REGISTER( &sk_plr_scout1 );
	CVAR_REGISTER( &sk_plr_scout2 );
	CVAR_REGISTER( &sk_plr_scout3 );
	CVAR_REGISTER( &sk_plr_tesla1 );
	CVAR_REGISTER( &sk_plr_tesla2 );
	CVAR_REGISTER( &sk_plr_tesla3 );
	CVAR_REGISTER( &sk_plr_m601 );
	CVAR_REGISTER( &sk_plr_m602 );
	CVAR_REGISTER( &sk_plr_m603 );
	CVAR_REGISTER( &sk_plr_chainsaw1 );
	CVAR_REGISTER( &sk_plr_chainsaw2 );
	CVAR_REGISTER( &sk_plr_chainsaw3 );
	CVAR_REGISTER( &sk_plr_knife_zombie1 );
	CVAR_REGISTER( &sk_plr_knife_zombie2 );
	CVAR_REGISTER( &sk_plr_knife_zombie3 );
	CVAR_REGISTER( &sk_plr_knife_breakable1 );
	CVAR_REGISTER( &sk_plr_knife_breakable2 );
	CVAR_REGISTER( &sk_plr_knife_breakable3 );
	CVAR_REGISTER( &sk_plr_valvebat_breakable1 );
	CVAR_REGISTER( &sk_plr_valvebat_breakable2 );
	CVAR_REGISTER( &sk_plr_valvebat_breakable3 );

	// Satchel Charge
	CVAR_REGISTER( &sk_plr_satchel1 );// {"sk_plr_satchel1","0"};
	CVAR_REGISTER( &sk_plr_satchel2 );// {"sk_plr_satchel2","0"};
	CVAR_REGISTER( &sk_plr_satchel3 );// {"sk_plr_satchel3","0"};

	// Tripmine
	CVAR_REGISTER( &sk_plr_tripmine1 );// {"sk_plr_tripmine1","0"};
	CVAR_REGISTER( &sk_plr_tripmine2 );// {"sk_plr_tripmine2","0"};
	CVAR_REGISTER( &sk_plr_tripmine3 );// {"sk_plr_tripmine3","0"};

	// WORLD WEAPONS
	CVAR_REGISTER( &sk_th_enemy_heavy_bullet1 );// {"sk_th_enemy_heavy_bullet1","0"};
	CVAR_REGISTER( &sk_th_enemy_heavy_bullet2 );// {"sk_th_enemy_heavy_bullet2","0"};
	CVAR_REGISTER( &sk_th_enemy_heavy_bullet3 );// {"sk_th_enemy_heavy_bullet3","0"};

	CVAR_REGISTER( &sk_th_enemy_rifle_bullet1 );// {"sk_th_zombie_cop_bullet1","0"};
	CVAR_REGISTER( &sk_th_enemy_rifle_bullet2 );// {"sk_th_zombie_cop_bullet1","0"};
	CVAR_REGISTER( &sk_th_enemy_rifle_bullet3 );// {"sk_th_zombie_cop_bullet1","0"};

	CVAR_REGISTER( &sk_th_zombie_cop_bullet1 );// {"sk_th_zombie_cop_bullet1","0"};
	CVAR_REGISTER( &sk_th_zombie_cop_bullet2 );// {"sk_th_zombie_cop_bullet2","0"};
	CVAR_REGISTER( &sk_th_zombie_cop_bullet3 );// {"sk_th_zombie_cop_bullet3","0"};

	// HORNET
	CVAR_REGISTER( &sk_th_zork_dmg_hornet1 );// {"sk_th_zork_dmg_hornet1","0"};
	CVAR_REGISTER( &sk_th_zork_dmg_hornet2 );// {"sk_th_zork_dmg_hornet2","0"};
	CVAR_REGISTER( &sk_th_zork_dmg_hornet3 );// {"sk_th_zork_dmg_hornet3","0"};

	// HEALTH/SUIT CHARGE DISTRIBUTION
	CVAR_REGISTER( &sk_suitcharger1 );
	CVAR_REGISTER( &sk_suitcharger2 );
	CVAR_REGISTER( &sk_suitcharger3 );

	CVAR_REGISTER( &sk_battery1 );
	CVAR_REGISTER( &sk_battery2 );
	CVAR_REGISTER( &sk_battery3 );

	CVAR_REGISTER( &sk_healthcharger1 );
	CVAR_REGISTER( &sk_healthcharger2 );
	CVAR_REGISTER( &sk_healthcharger3 );

	CVAR_REGISTER( &sk_healthkit1 );
	CVAR_REGISTER( &sk_healthkit2 );
	CVAR_REGISTER( &sk_healthkit3 );

	CVAR_REGISTER( &sk_scientist_heal1 );
	CVAR_REGISTER( &sk_scientist_heal2 );
	CVAR_REGISTER( &sk_scientist_heal3 );

	// monster damage adjusters
	CVAR_REGISTER( &sk_th_hitgroup_head1 );
	CVAR_REGISTER( &sk_th_hitgroup_head2 );
	CVAR_REGISTER( &sk_th_hitgroup_head3 );

	CVAR_REGISTER( &sk_th_hitgroup_chest1 );
	CVAR_REGISTER( &sk_th_hitgroup_chest2 );
	CVAR_REGISTER( &sk_th_hitgroup_chest3 );

	CVAR_REGISTER( &sk_th_hitgroup_stomach1 );
	CVAR_REGISTER( &sk_th_hitgroup_stomach2 );
	CVAR_REGISTER( &sk_th_hitgroup_stomach3 );

	CVAR_REGISTER( &sk_th_hitgroup_arm1 );
	CVAR_REGISTER( &sk_th_hitgroup_arm2 );
	CVAR_REGISTER( &sk_th_hitgroup_arm3 );

	CVAR_REGISTER( &sk_th_hitgroup_leg1 );
	CVAR_REGISTER( &sk_th_hitgroup_leg2 );
	CVAR_REGISTER( &sk_th_hitgroup_leg3 );

	// player damage adjusters
	CVAR_REGISTER( &sk_player_head1 );
	CVAR_REGISTER( &sk_player_head2 );
	CVAR_REGISTER( &sk_player_head3 );

	CVAR_REGISTER( &sk_player_chest1 );
	CVAR_REGISTER( &sk_player_chest2 );
	CVAR_REGISTER( &sk_player_chest3 );

	CVAR_REGISTER( &sk_player_stomach1 );
	CVAR_REGISTER( &sk_player_stomach2 );
	CVAR_REGISTER( &sk_player_stomach3 );

	CVAR_REGISTER( &sk_player_arm1 );
	CVAR_REGISTER( &sk_player_arm2 );
	CVAR_REGISTER( &sk_player_arm3 );

	CVAR_REGISTER( &sk_player_leg1 );
	CVAR_REGISTER( &sk_player_leg2 );
	CVAR_REGISTER( &sk_player_leg3 );

	CVAR_REGISTER( &sk_th_zombie_chicken_health1 );
	CVAR_REGISTER( &sk_th_zombie_chicken_health2 );
	CVAR_REGISTER( &sk_th_zombie_chicken_health3 );
// END REGISTER CVARS FOR SKILL LEVEL STUFF

	CVAR_REGISTER( &sv_pushable_fixed_tick_fudge );

	SERVER_COMMAND( "exec skill.cfg\n" );
}
