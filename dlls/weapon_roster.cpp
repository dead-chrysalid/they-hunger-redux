// New They Still Hunger weapon roster.
//
// The roster deliberately keeps the historic numeric weapon IDs so old saves,
// BSP entity lumps, HUD bitfields, and client API 10 remain compatible. Entity
// class names and ItemInfo describe the new weapons; legacy map class names are
// aliases resolved here instead of exposing the removed weapons.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"
#include "game.h"
#include "melee_impact_shared.h"

#include <string.h>

namespace
{
enum RosterKind
{
	ROSTER_MELEE,
	ROSTER_GUN,
	ROSTER_SHOTGUN,
	ROSTER_TESLA
};

struct RosterWeaponDef
{
	const char *classname;
	int id;
	int slot;
	int position;
	RosterKind kind;
	const char *ammo;
	int maxAmmo;
	int clip;
	int defaultAmmo;
	int weight;
	float damage;
	float cycle;
	int pellets;
	float spread;
	int bulletType;
	const char *viewModel;
	const char *worldModel;
	const char *playerModel;
	const char *fireSound;
	const char *silencedSound;
	const char *reloadSound;
	int idleAnim;
	int fireAnim;
	int fireAnimCount;
	int adsFireAnim;
	int reloadAnim;
	float reloadTime;
	int drawAnim;
	int adsInAnim;
	int adsOutAnim;
	int adsHoldAnim;
	int emptyIdleAnim;
	int emptyFireAnim;
	int silencerOnAnim;
	int silencerOffAnim;
};

float RosterDamage( const RosterWeaponDef &def )
{
	switch( def.id )
	{
	case WEAPON_UMBRELLA: return gSkillData.plrDmgUmbrella;
	case WEAPON_VALVEBAT: return gSkillData.plrDmgValvebat;
	case WEAPON_KNIFE: return gSkillData.plrDmgKnife;
	case WEAPON_BERETTA: return gSkillData.plrDmgBeretta;
	case WEAPON_DEAGLE: return gSkillData.plrDmgDeagle;
	case WEAPON_UZI: return gSkillData.plrDmgUzi;
	case WEAPON_FIVESEVEN: return gSkillData.plrDmgFiveseven;
	case WEAPON_M4A1: return gSkillData.plrDmgM4A1;
	case WEAPON_MOSSBERG: return gSkillData.plrDmgMossberg;
	case WEAPON_G3SG1: return gSkillData.plrDmgG3SG1;
	case WEAPON_SCOUT: return gSkillData.plrDmgScout;
	case WEAPON_TESLA: return gSkillData.plrDmgTesla;
	case WEAPON_M60: return gSkillData.plrDmgM60;
	case WEAPON_AWP: return gSkillData.plrDmgAWP;
	default: return def.damage;
	}
}

static const RosterWeaponDef g_Roster[] =
{
	{ "weapon_umbrella", WEAPON_UMBRELLA, 0, 0, ROSTER_MELEE, NULL, -1, WEAPON_NOCLIP, 0, 5,
		10, 0.50f, 1, 0, BULLET_NONE,
		"models/weapons/view/v_umbrella.mdl", "models/weapons/world/w_umbrella.mdl", "models/weapons/player/p_crowbar.mdl",
		"weapons/cbar_miss1.wav", NULL, NULL, 0, 1, 2, -1, -1, 0, 3, -1, -1, -1, -1, -1, -1, -1 },
	{ "weapon_valvebat", WEAPON_VALVEBAT, 0, 1, ROSTER_MELEE, NULL, -1, WEAPON_NOCLIP, 0, 8,
		14, 0.65f, 1, 0, BULLET_NONE,
		"models/weapons/view/v_valvebat.mdl", "models/weapons/world/w_valvebat.mdl", "models/weapons/player/p_shovel.mdl",
		"weapons/valvebat/hzknife_slash1.wav", NULL, NULL, 0, 1, 2, -1, -1, 0, 3, -1, -1, -1, -1, -1, -1, -1 },
	{ "weapon_knife", WEAPON_KNIFE, 0, 2, ROSTER_MELEE, NULL, -1, WEAPON_NOCLIP, 0, 10,
		8, 0.28f, 1, 0, BULLET_NONE,
		"models/weapons/view/v_knife.mdl", "models/weapons/world/w_knife.mdl", "models/weapons/player/p_crowbar.mdl",
		"weapons/knife/hzknife_slash1.wav", NULL, NULL, 0, 1, 2, -1, -1, 0, 3, -1, -1, -1, -1, -1, -1, -1 },
	{ "weapon_beretta", WEAPON_BERETTA, 1, 0, ROSTER_GUN, "9MM", 150, 15, 15, 15,
		7, 0.22f, 1, 0.014f, BULLET_PLAYER_9MM,
		"models/weapons/view/v_beretta.mdl", "models/weapons/world/w_beretta.mdl", "models/weapons/player/p_9mmhandgun.mdl",
		"weapons/beretta/usp_unsil-1.wav", "weapons/beretta/usp1.wav", "weapons/beretta/magin.wav", 0, 1, 1, 13, 2, 1.75f, 3, 11, 10, 12, -1, -1, 4, 9 },
	{ "weapon_deagle", WEAPON_DEAGLE, 1, 1, ROSTER_GUN, ".50 ACTION EXPRESS", 35, 7, 7, 18,
		40, 0.42f, 1, 0.012f, BULLET_PLAYER_357,
		"models/weapons/view/v_deagle.mdl", "models/weapons/world/w_deagle.mdl", "models/weapons/player/p_taurus.mdl",
		"weapons/deagle/deagle-1.wav", NULL, "weapons/deagle/de_clipin.wav", 0, 1, 1, 5, 3, 2.25f, 4, 7, 8, 9, 14, 2, -1, -1 },
	{ "weapon_uzi", WEAPON_UZI, 1, 2, ROSTER_GUN, "9MM", 150, 30, 30, 16,
		5, 0.075f, 1, 0.016f, BULLET_PLAYER_9MM,
		"models/weapons/view/v_uzi.mdl", "models/weapons/world/w_uzi.mdl", "models/weapons/player/p_ap9.mdl",
		"weapons/uzi/tmp-1.wav", NULL, "weapons/uzi/magin.wav", 0, 3, 3, 6, 1, 2.2f, 2, 8, 9, 7, -1, -1, -1, -1 },
	{ "weapon_fiveseven", WEAPON_FIVESEVEN, 1, 3, ROSTER_GUN, "5.7 X 28MM", 100, 20, 20, 16,
		9, 0.24f, 1, 0.018f, BULLET_PLAYER_9MM,
		"models/weapons/view/v_fiveseven.mdl", "models/weapons/world/w_fiveseven.mdl", "models/weapons/player/p_taurus.mdl",
		"weapons/fiveseven/fiveseven-1.wav", NULL, "weapons/fiveseven/MagIn.wav", 0, 1, 2, 4, 5, 2.1f, 6, 7, 8, 9, -1, 3, -1, -1 },

	{ "weapon_m4a1", WEAPON_M4A1, 2, 0, ROSTER_GUN, "5.56 X 45MM", 180, 30, 30, 20,
		10, 0.10f, 1, 0.014f, BULLET_PLAYER_MP5,
		"models/weapons/view/v_m4a1.mdl", "models/weapons/world/w_m4a1.mdl", "models/weapons/player/p_9mmar.mdl",
		"weapons/m4a1/m4a1_unsil-1.wav", "weapons/m4a1/m4a1-1.wav", "weapons/m4a1/magin.wav", 0, 1, 3, 14, 4, 2.35f, 5, 15, 16, 17, -1, -1, 6, 13 },
	{ "weapon_mossberg", WEAPON_MOSSBERG, 2, 1, ROSTER_SHOTGUN, "12GA BUCKSHOT", 64, 8, 8, 15,
		5, 0.82f, 8, 0.014f, BULLET_PLAYER_BUCKSHOT,
		"models/weapons/view/v_mossberg.mdl", "models/weapons/world/w_mossberg.mdl", "models/weapons/player/p_shotgun.mdl",
		"weapons/mossberg/mossberg-1.wav", NULL, "weapons/mossberg/insertshell.wav", 0, 1, 2, 3, 11, 0.55f, 14, 5, 6, 7, -1, -1, -1, -1 },
	{ "weapon_awp", WEAPON_AWP, 2, 2, ROSTER_GUN, ".308 WINCHESTER", 20, 5, 5, 25,
		60, 1.55f, 1, 0.008f, BULLET_PLAYER_357,
		"models/weapons/view/v_awp.mdl", "models/weapons/world/w_awp.mdl", "models/weapons/player/p_sniper.mdl",
		"weapons/awp/awp-1.wav", NULL, "weapons/awp/clipin.wav", 0, 1, 3, 4, 11, 3.2f, 12, 5, 6, 7, -1, -1, -1, -1 },
	{ "weapon_g3sg1", WEAPON_G3SG1, 2, 3, ROSTER_GUN, "5.56 X 45MM", 180, 20, 10, 22,
		16, 0.31f, 1, 0.010f, BULLET_PLAYER_MP5,
		"models/weapons/view/v_g3sg1.mdl", "models/weapons/world/w_g3sg1.mdl", "models/weapons/player/p_sniper.mdl",
		"weapons/g3/G3SG1-1.wav", NULL, "weapons/g3/MagIn.wav", 0, 1, 2, 3, 10, 2.6f, 11, 4, 5, 6, -1, -1, -1, -1 },

	{ "weapon_scout", WEAPON_SCOUT, 3, 0, ROSTER_GUN, "BOLT", 30, 5, 5, 18,
		28, 1.2f, 1, 0.006f, BULLET_PLAYER_357,
		"models/weapons/view/v_scout.mdl", "models/weapons/world/w_crossbow.mdl", "models/weapons/player/p_sniper.mdl",
		"weapons/scout/scout_fire-1.wav", NULL, "weapons/scout/xbow_clipin.wav", 0, 1, 1, 3, 18, 1.35f, 20, 5, 6, 7, 11, 2, -1, -1 },
	{ "weapon_tesla", WEAPON_TESLA, 3, 1, ROSTER_TESLA, "BATTERY", 48, 8, 4, 23,
		30, 0.45f, 1, 0.008f, BULLET_PLAYER_357,
		"models/weapons/view/v_tesla.mdl", "models/weapons/world/w_tesla.mdl", "models/weapons/player/p_hkg36.mdl",
		"weapons/tesla/tesla-shoot.wav", NULL, NULL, 0, 1, 1, -1, 2, 2.4f, 3, -1, -1, -1, -1, -1, -1, -1 },
	{ "weapon_m60", WEAPON_M60, 3, 2, ROSTER_GUN, "5.56 X 45MM", 180, 100, 50, 26,
		12, 0.09f, 1, 0.016f, BULLET_PLAYER_MP5,
		"models/weapons/view/v_m60.mdl", "models/weapons/world/w_m60.mdl", "models/weapons/player/p_9mmar.mdl",
		"weapons/m60/m60-1.wav", NULL, "weapons/m60/m60_boxin.wav", 0, 1, 2, 3, 10, 4.8f, 11, 4, 5, 6, -1, -1, -1, -1 }
};

// Sequence durations are derived from the sequence FPS and frame counts in the
// shipped viewmodels: (numframes - 1) / fps. Keep action locks and idle
// transitions tied to the authored animation rather than arbitrary constants.
static const float g_UmbrellaDurations[] = { 1.667f, 1.000f, 1.000f, 1.250f, 1.500f, 1.333f, 1.000f, 1.000f, 0.320f, 0.593f, 0.320f };
static const float g_ValveBatDurations[] = { 1.667f, 1.667f, 1.667f, 1.333f, 1.767f, 1.667f, 1.667f, 1.667f, 1.767f, 1.767f, 0.320f, 0.593f, 0.320f };
static const float g_KnifeDurations[] = { 2.083f, 0.933f, 0.933f, 1.000f, 1.522f, 0.933f, 0.933f, 0.933f, 0.320f, 0.593f, 0.320f };
static const float g_BerettaDurations[] = { 0.267f, 0.867f, 2.912f, 1.000f, 3.000f, 0.267f, 0.867f, 2.912f, 1.000f, 3.000f, 0.200f, 0.200f, 0.0f, 0.867f, 0.867f, 0.200f, 0.200f, 0.0f, 0.225f, 0.667f, 0.225f, 0.225f, 0.667f, 0.225f };
static const float g_DeagleDurations[] = { 9.000f, 0.833f, 0.833f, 2.297f, 1.000f, 0.833f, 0.833f, 0.300f, 0.300f, 0.0f, 0.300f, 0.300f, 0.0f, 2.297f, 9.000f, 0.375f, 0.588f, 0.375f, 0.375f, 0.588f, 0.375f };
static const float g_UziDurations[] = { 0.0f, 2.462f, 1.000f, 0.300f, 0.300f, 0.300f, 0.300f, 0.0f, 0.200f, 0.200f, 0.200f, 0.583f, 0.200f };
static const float g_FivesevenDurations[] = { 5.625f, 1.000f, 1.000f, 0.938f, 1.000f, 2.850f, 1.000f, 0.267f, 0.267f, 0.400f, 0.528f, 0.267f, 0.267f };
static const float g_M4A1Durations[] = { 0.312f, 0.500f, 0.500f, 0.500f, 3.000f, 1.135f, 1.964f, 0.312f, 0.500f, 0.500f, 0.500f, 3.000f, 1.135f, 1.964f, 0.500f, 0.200f, 0.200f, 0.400f, 0.500f, 0.200f, 0.200f, 0.400f, 0.267f, 0.615f, 0.267f, 0.267f, 0.615f, 0.267f };
static const float g_MossbergDurations[] = { 5.000f, 1.125f, 1.163f, 1.125f, 1.163f, 0.320f, 0.320f, 0.400f, 0.302f, 0.640f, 0.302f, 0.581f, 0.938f, 0.469f, 1.125f };
static const float g_AWPDurations[] = { 0.0f, 1.829f, 1.829f, 1.829f, 1.829f, 0.400f, 0.400f, 0.400f, 0.360f, 0.720f, 0.360f, 3.889f, 1.000f };
static const float g_G3SG1Durations[] = { 0.033f, 0.500f, 0.500f, 0.500f, 0.400f, 0.400f, 0.400f, 0.267f, 0.593f, 0.267f, 3.684f, 0.933f };
static const float g_ScoutDurations[] = { 0.0f, 1.469f, 0.312f, 1.469f, 0.312f, 0.400f, 0.400f, 0.400f, 0.400f, 0.400f, 0.400f, 0.533f, 0.267f, 0.615f, 0.267f, 0.267f, 0.615f, 0.267f, 2.558f, 2.558f, 1.422f, 0.593f };
static const float g_TeslaDurations[] = { 2.967f, 1.000f, 3.333f, 1.500f, 0.320f, 2.963f, 0.320f };
static const float g_M60Durations[] = { 2.667f, 1.000f, 1.000f, 1.000f, 0.320f, 0.320f, 0.400f, 0.320f, 0.615f, 0.320f, 4.680f, 1.176f };

struct RosterAnimationTable
{
	int id;
	const float *durations;
	int count;
};

static const RosterAnimationTable g_RosterAnimationTables[] =
{
	{ WEAPON_UMBRELLA, g_UmbrellaDurations, ARRAYSIZE( g_UmbrellaDurations ) },
	{ WEAPON_VALVEBAT, g_ValveBatDurations, ARRAYSIZE( g_ValveBatDurations ) },
	{ WEAPON_KNIFE, g_KnifeDurations, ARRAYSIZE( g_KnifeDurations ) },
	{ WEAPON_BERETTA, g_BerettaDurations, ARRAYSIZE( g_BerettaDurations ) },
	{ WEAPON_DEAGLE, g_DeagleDurations, ARRAYSIZE( g_DeagleDurations ) },
	{ WEAPON_UZI, g_UziDurations, ARRAYSIZE( g_UziDurations ) },
	{ WEAPON_FIVESEVEN, g_FivesevenDurations, ARRAYSIZE( g_FivesevenDurations ) },
	{ WEAPON_M4A1, g_M4A1Durations, ARRAYSIZE( g_M4A1Durations ) },
	{ WEAPON_MOSSBERG, g_MossbergDurations, ARRAYSIZE( g_MossbergDurations ) },
	{ WEAPON_AWP, g_AWPDurations, ARRAYSIZE( g_AWPDurations ) },
	{ WEAPON_G3SG1, g_G3SG1Durations, ARRAYSIZE( g_G3SG1Durations ) },
	{ WEAPON_SCOUT, g_ScoutDurations, ARRAYSIZE( g_ScoutDurations ) },
	{ WEAPON_TESLA, g_TeslaDurations, ARRAYSIZE( g_TeslaDurations ) },
	{ WEAPON_M60, g_M60Durations, ARRAYSIZE( g_M60Durations ) }
};

float RosterAnimationDuration( int weaponId, int animation )
{
	for( int i = 0; i < ARRAYSIZE( g_RosterAnimationTables ); ++i )
	{
		const RosterAnimationTable& table = g_RosterAnimationTables[i];
		if( table.id == weaponId && animation >= 0 && animation < table.count )
			return table.durations[animation];
	}
	return 0.1f;
}

struct RosterAlias
{
	const char *alias;
	const char *canonical;
};

static const RosterAlias g_RosterAliases[] =
{
	{ "weapon_crowbar", "weapon_umbrella" },
	{ "weapon_th_shovel", "weapon_valvebat" },
	{ "weapon_glock", "weapon_beretta" },
	{ "weapon_9mmhandgun", "weapon_beretta" },
	{ "weapon_python", "weapon_deagle" },
	{ "weapon_357", "weapon_deagle" },
	{ "weapon_th_ap9", "weapon_uzi" },
	{ "weapon_th_taurus", "weapon_fiveseven" },
	{ "weapon_mp5", "weapon_m4a1" },
	{ "weapon_9mmAR", "weapon_m4a1" },
	{ "weapon_shotgun", "weapon_mossberg" },
	{ "weapon_th_sniper", "weapon_awp" },
	{ "weapon_einar1", "weapon_g3sg1" },
	{ "weapon_crossbow", "weapon_scout" },
	{ "weapon_gauss", "weapon_tesla" },
	{ "weapon_hornetgun", "weapon_tesla" },
	{ "weapon_th_chaingun", "weapon_m60" }
};

const RosterWeaponDef *FindRosterWeapon( const char *classname )
{
	if( !classname )
		return NULL;

	const char *resolved = classname;
	for( int i = 0; i < (int)( sizeof( g_RosterAliases ) / sizeof( g_RosterAliases[0] ) ); ++i )
	{
		if( !stricmp( resolved, g_RosterAliases[i].alias ) )
		{
			resolved = g_RosterAliases[i].canonical;
			break;
		}
	}

	for( int i = 0; i < (int)( sizeof( g_Roster ) / sizeof( g_Roster[0] ) ); ++i )
	{
		if( !stricmp( resolved, g_Roster[i].classname ) )
			return &g_Roster[i];
	}

	return NULL;
}

const RosterWeaponDef *FindRosterWeaponById( int id )
{
	for( int i = 0; i < (int)( sizeof( g_Roster ) / sizeof( g_Roster[0] ) ); ++i )
	{
		if( g_Roster[i].id == id )
			return &g_Roster[i];
	}
	return NULL;
}

BOOL IsBreakableEntity( CBaseEntity *entity )
{
	return entity && FClassnameIs( entity->pev, "func_breakable" );
}

BOOL IsZombieEntity( CBaseEntity *entity )
{
	if( !entity || FStringNull( entity->pev->classname ) )
		return FALSE;
	const char *name = STRING( entity->pev->classname );
	return strstr( name, "zombie" ) != NULL || strstr( name, "Zombie" ) != NULL;
}

BOOL IsAttackFromBehind( CBasePlayer *player, CBaseEntity *target )
{
	if( !player || !target )
		return FALSE;
	const Vector toAttacker = ( player->pev->origin - target->pev->origin ).Normalize();
	UTIL_MakeVectors( target->pev->angles );
	return DotProduct( gpGlobals->v_forward, toAttacker ) < -0.35f;
}

const char *const ABILITY_ACTIVATE_SOUND = "common/ability_activate.wav";
const char *const TESLA_IDLE_SOUND = "weapons/tesla/tesla-idle.wav";
const char *const TESLA_RELOAD_SOUND = "weapons/tesla/tesla-reload.wav";
const float TESLA_IDLE_RESTART_TIME = 14.0f;
}

class CRosterBolt : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );
	void EXPORT BoltTouch( CBaseEntity *other );
	static CRosterBolt *CreateBolt( CBasePlayer *owner, const Vector& start,
		const Vector& direction, float damage );
};

LINK_ENTITY_TO_CLASS( roster_bolt, CRosterBolt )

void CRosterBolt::Precache( void )
{
	PRECACHE_MODEL( "models/crossbow_bolt.mdl" );
	PRECACHE_SOUND( "weapons/xbow_hitbod1.wav" );
	PRECACHE_SOUND( "weapons/xbow_hitbod2.wav" );
	PRECACHE_SOUND( "weapons/xbow_hit1.wav" );
}

void CRosterBolt::Spawn( void )
{
	Precache();
	pev->movetype = MOVETYPE_FLY;
	pev->solid = SOLID_BBOX;
	pev->gravity = 0.5f;
	SET_MODEL( ENT( pev ), "models/crossbow_bolt.mdl" );
	UTIL_SetSize( pev, g_vecZero, g_vecZero );
	SetTouch( &CRosterBolt::BoltTouch );
}

CRosterBolt *CRosterBolt::CreateBolt( CBasePlayer *owner, const Vector& start,
	const Vector& direction, float damage )
{
	CRosterBolt *bolt = GetClassPtr( (CRosterBolt *)NULL );
	bolt->pev->classname = MAKE_STRING( "roster_bolt" );
	bolt->Spawn();
	UTIL_SetOrigin( bolt->pev, start );
	bolt->pev->angles = UTIL_VecToAngles( direction );
	bolt->pev->owner = owner->edict();
	bolt->pev->dmg = damage;
	bolt->pev->velocity = direction * ( owner->pev->waterlevel == 3 ? 1000.0f : 2000.0f );
	bolt->pev->avelocity.z = 10.0f;
	return bolt;
}

void CRosterBolt::BoltTouch( CBaseEntity *other )
{
	SetTouch( NULL );
	if( other && other->pev->takedamage )
	{
		TraceResult trace = UTIL_GetGlobalTrace();
		entvars_t *attacker = pev->owner ? VARS( pev->owner ) : pev;
		ClearMultiDamage();
		other->TraceAttack( attacker, pev->dmg, pev->velocity.Normalize(), &trace,
			DMG_BULLET | DMG_NEVERGIB );
		ApplyMultiDamage( pev, attacker );
		EMIT_SOUND( edict(), CHAN_BODY,
			RANDOM_LONG( 0, 1 ) ? "weapons/xbow_hitbod1.wav" : "weapons/xbow_hitbod2.wav",
			1.0f, ATTN_NORM );
		UTIL_Remove( this );
		return;
	}

	EMIT_SOUND_DYN( edict(), CHAN_BODY, "weapons/xbow_hit1.wav", 1.0f,
		ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 7 ) );
	if( UTIL_PointContents( pev->origin ) != CONTENTS_WATER )
		UTIL_Sparks( pev->origin );
	const Vector direction = pev->velocity.Normalize();
	UTIL_SetOrigin( pev, pev->origin - direction * 12.0f );
	pev->velocity = g_vecZero;
	pev->avelocity = g_vecZero;
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	SetThink( &CBaseEntity::SUB_Remove );
	pev->nextthink = gpGlobals->time + 10.0f;
}

class CWeaponRoster : public CBasePlayerWeapon
{
public:
	void Spawn( void );
	void Precache( void );
	int GetItemInfo( ItemInfo *p );
	int AddToPlayer( CBasePlayer *pPlayer );
	int iItemSlot( void );
	BOOL CanDeploy( void );
	BOOL Deploy( void );
	void Holster( int skiplocal = 0 );
	void PrimaryAttack( void );
	void SecondaryAttack( void );
	void Reload( void );
	void ItemPreFrame( void );
	void ItemPostFrame( void );
	void PrepareQuickItemUse( void );
	void WeaponIdle( void );
	BOOL UseDecrement( void ) { return FALSE; }

private:
	const RosterWeaponDef *Definition( void ) const { return FindRosterWeaponById( m_iId ); }
	BOOL IsStateSet( int bit ) const { return ( pev->iuser1 & bit ) != 0; }
	void SetState( int bit, BOOL enabled );
	BOOL IsEmpty( const RosterWeaponDef& def ) const;
	int CurrentIdleAnim( const RosterWeaponDef& def ) const;
	int CurrentDrawAnim( const RosterWeaponDef& def ) const;
	int CurrentReloadAnim( const RosterWeaponDef& def ) const;
	int CurrentFireAnim( const RosterWeaponDef& def, BOOL ads ) const;
	int CurrentADSInAnim( const RosterWeaponDef& def ) const;
	int CurrentADSOutAnim( const RosterWeaponDef& def ) const;
	int CurrentADSHoldAnim( const RosterWeaponDef& def ) const;
	int CurrentSprintInAnim( const RosterWeaponDef& def ) const;
	int CurrentSprintRunAnim( const RosterWeaponDef& def ) const;
	int CurrentSprintOutAnim( const RosterWeaponDef& def ) const;
	BOOL IsSemiAutomatic( const RosterWeaponDef& def ) const;
	void BeginSprint( const RosterWeaponDef& def );
	void EndSprint( const RosterWeaponDef& def );
	void BeginADS( const RosterWeaponDef& def );
	void EndADS( const RosterWeaponDef& def, BOOL playAnimation );
	void ToggleSilencer( const RosterWeaponDef& def );
	void ToggleLaser( const RosterWeaponDef& def );
	void ToggleSneak( const RosterWeaponDef& def );
	void CancelSneak( const RosterWeaponDef& def );
	void ToggleSight( const RosterWeaponDef& def );
	void CancelSight( const RosterWeaponDef& def );
	void SendLaserState( BOOL active );
	EHANDLE m_hLaserSpot;
	float m_flNextTeslaIdleSound;
	BOOL IsReloading( void ) const { return CBasePlayerWeapon::IsReloading() ||
		(m_iId == WEAPON_MOSSBERG && m_pPlayer && m_pPlayer->pev->weaponanim == 12 && m_flTimeWeaponIdle > UTIL_WeaponTimeBase()); }
	void FireGun( const RosterWeaponDef& def );
	void MeleeAttack( const RosterWeaponDef& def, BOOL wasSneaking, BOOL stab = FALSE );
};

LINK_ENTITY_TO_CLASS( weapon_umbrella, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_crowbar, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_valvebat, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_th_shovel, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_knife, CWeaponRoster )
// weapon_chainsaw uses the original CChainsaw implementation.
LINK_ENTITY_TO_CLASS( weapon_beretta, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_glock, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_9mmhandgun, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_deagle, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_python, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_357, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_uzi, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_th_ap9, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_fiveseven, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_th_taurus, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_m4a1, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_mp5, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_9mmAR, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_mossberg, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_shotgun, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_awp, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_th_sniper, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_g3sg1, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_einar1, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_scout, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_crossbow, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_tesla, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_gauss, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_hornetgun, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_m60, CWeaponRoster )
LINK_ENTITY_TO_CLASS( weapon_th_chaingun, CWeaponRoster )

void CWeaponRoster::Spawn( void )
{
	const RosterWeaponDef *def = FindRosterWeapon( STRING( pev->classname ) );
	if( !def )
	{
		REMOVE_ENTITY( ENT( pev ) );
		return;
	}

	pev->classname = MAKE_STRING( def->classname );
	m_iId = def->id;
	pev->iuser1 = ( def->id == WEAPON_BERETTA || def->id == WEAPON_M4A1 ) ? ROSTER_STATE_SILENCED : 0;
	pev->iuser2 = -1; // last replicated laser visibility, force initial synchronization
	Precache();
	SET_MODEL( ENT( pev ), def->worldModel );
	m_iDefaultAmmo = def->defaultAmmo;
	if( def->clip == WEAPON_NOCLIP )
		m_iClip = WEAPON_NOCLIP;
	FallInit();
}

void CWeaponRoster::Precache( void )
{
	const RosterWeaponDef *def = FindRosterWeapon( STRING( pev->classname ) );
	if( !def )
		def = Definition();
	if( !def )
		return;

	// World precache asks for ItemInfo before DispatchSpawn. Assign the ID here
	// as well as in Spawn so ammo types and WeaponList entries are registered.
	m_iId = def->id;

	PRECACHE_MODEL( (char *)def->viewModel );
	PRECACHE_MODEL( (char *)def->worldModel );
	PRECACHE_MODEL( (char *)def->playerModel );
	if( def->fireSound ) PRECACHE_SOUND( (char *)def->fireSound );
	if( def->silencedSound ) PRECACHE_SOUND( (char *)def->silencedSound );
	if( def->reloadSound ) PRECACHE_SOUND( (char *)def->reloadSound );
	if( def->id == WEAPON_KNIFE )
	{
		PRECACHE_MODEL( "models/weapons/view/v_knife_glass.mdl" );
		PRECACHE_SOUND( (char *)ABILITY_ACTIVATE_SOUND );
	}
	if( def->id == WEAPON_BERETTA )
	{
		PRECACHE_SOUND( "weapons/beretta/silencer_on.wav" );
		PRECACHE_SOUND( "weapons/beretta/silencer_off.wav" );
	}
	if( def->id == WEAPON_M4A1 )
	{
		PRECACHE_SOUND( "weapons/m4a1/silencer_on.wav" );
		PRECACHE_SOUND( "weapons/m4a1/silencer_off.wav" );
	}

	if( def->kind == ROSTER_MELEE )
	{
		PRECACHE_SOUND( "weapons/cbar_hit1.wav" );
		PRECACHE_SOUND( "weapons/cbar_hit2.wav" );
		PRECACHE_SOUND( "weapons/cbar_hitbod1.wav" );
		PRECACHE_SOUND( "weapons/cbar_hitbod2.wav" );
		PRECACHE_SOUND( "weapons/cbar_hitbod3.wav" );
		PRECACHE_SOUND( SH_MELEE_METAL_SOUND );
	}
	if( def->kind == ROSTER_TESLA )
	{
		PRECACHE_MODEL( "sprites/lgtning.spr" );
		PRECACHE_SOUND( (char *)TESLA_IDLE_SOUND );
		PRECACHE_SOUND( (char *)TESLA_RELOAD_SOUND );
		PRECACHE_SOUND( "debris/zap4.wav" );
	}
	if( def->id == WEAPON_FIVESEVEN )
		PRECACHE_MODEL( "sprites/laserdot.spr" );
	if( def->id == WEAPON_SCOUT )
	{
		UTIL_PrecacheOther( "roster_bolt" );
		PRECACHE_SOUND( (char *)ABILITY_ACTIVATE_SOUND );
	}
}

int CWeaponRoster::GetItemInfo( ItemInfo *p )
{
	const RosterWeaponDef *def = Definition();
	if( !def )
		def = FindRosterWeapon( STRING( pev->classname ) );
	if( !def ) return 0;
	m_iId = def->id;
	p->pszName = def->classname;
	p->pszAmmo1 = def->ammo;
	p->iMaxAmmo1 = def->maxAmmo;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = def->clip;
	p->iSlot = def->slot;
	p->iPosition = def->position;
	p->iFlags = ( def->id == WEAPON_SCOUT ) ? ITEM_FLAG_SELECTONEMPTY : 0;
	p->iId = def->id;
	p->iWeight = def->weight;
	return 1;
}

int CWeaponRoster::AddToPlayer( CBasePlayer *pPlayer )
{
	if( !CBasePlayerWeapon::AddToPlayer( pPlayer ) ) return FALSE;
	MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
		WRITE_BYTE( m_iId );
	MESSAGE_END();
	return TRUE;
}

int CWeaponRoster::iItemSlot( void )
{
	const RosterWeaponDef *def = Definition();
	return def ? def->slot + 1 : 0;
}

BOOL CWeaponRoster::CanDeploy( void )
{
	const RosterWeaponDef *def = Definition();
	if( def && ( def->kind == ROSTER_MELEE || def->id == WEAPON_SCOUT ) ) return TRUE;
	return CBasePlayerWeapon::CanDeploy();
}

void CWeaponRoster::SetState( int bit, BOOL enabled )
{
	if( enabled ) pev->iuser1 |= bit;
	else pev->iuser1 &= ~bit;
}

BOOL CWeaponRoster::IsEmpty( const RosterWeaponDef& def ) const
{
	if( def.ammo == NULL ) return FALSE;
	if( def.clip == WEAPON_NOCLIP )
		return !m_pPlayer || m_iPrimaryAmmoType < 0 || m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0;
	return m_iClip <= 0;
}

int CWeaponRoster::CurrentIdleAnim( const RosterWeaponDef& def ) const
{
	if( IsEmpty( def ) && def.emptyIdleAnim >= 0 ) return def.emptyIdleAnim;
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 5;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 7;
	return def.idleAnim;
}

int CWeaponRoster::CurrentDrawAnim( const RosterWeaponDef& def ) const
{
	if( def.id == WEAPON_SCOUT && IsEmpty( def ) ) return 21;
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 8;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 12;
	return def.drawAnim;
}

int CWeaponRoster::CurrentReloadAnim( const RosterWeaponDef& def ) const
{
	if( def.id == WEAPON_SCOUT && IsEmpty( def ) ) return 19;
	if( def.id == WEAPON_DEAGLE && !IsEmpty( def ) ) return 13;
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 7;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 11;
	return def.reloadAnim;
}

int CWeaponRoster::CurrentFireAnim( const RosterWeaponDef& def, BOOL ads ) const
{
	if( def.id == WEAPON_DEAGLE && IsEmpty( def ) ) return ads ? 6 : 2;
	if( def.id == WEAPON_FIVESEVEN && IsEmpty( def ) ) return ads ? 4 : 3;
	if( def.id == WEAPON_SCOUT && IsEmpty( def ) ) return ads ? 4 : 2;
	if( ads )
	{
		if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 14;
		if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 18;
		if( def.adsFireAnim >= 0 ) return def.adsFireAnim;
	}
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 6;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 8 + RANDOM_LONG( 0, 2 );
	return def.fireAnim + ( def.fireAnimCount > 1 ? RANDOM_LONG( 0, def.fireAnimCount - 1 ) : 0 );
}

int CWeaponRoster::CurrentADSInAnim( const RosterWeaponDef& def ) const
{
	if( def.id == WEAPON_SCOUT && IsEmpty( def ) ) return 8;
	if( def.id == WEAPON_DEAGLE && IsEmpty( def ) ) return 10;
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 16;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 19;
	return def.adsInAnim;
}

int CWeaponRoster::CurrentADSOutAnim( const RosterWeaponDef& def ) const
{
	if( def.id == WEAPON_SCOUT && IsEmpty( def ) ) return 9;
	if( def.id == WEAPON_DEAGLE && IsEmpty( def ) ) return 11;
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 15;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 20;
	return def.adsOutAnim;
}

int CWeaponRoster::CurrentADSHoldAnim( const RosterWeaponDef& def ) const
{
	if( def.id == WEAPON_SCOUT && IsEmpty( def ) ) return 10;
	if( def.id == WEAPON_DEAGLE && IsEmpty( def ) ) return 12;
	if( def.id == WEAPON_BERETTA && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 17;
	if( def.id == WEAPON_M4A1 && !IsStateSet( ROSTER_STATE_SILENCED ) ) return 21;
	return def.adsHoldAnim;
}

int CWeaponRoster::CurrentSprintInAnim( const RosterWeaponDef& def ) const
{
	switch( def.id )
	{
	case WEAPON_UMBRELLA: return 8;
	case WEAPON_VALVEBAT: return 10;
	case WEAPON_KNIFE: return 8;
	case WEAPON_BERETTA: return IsStateSet( ROSTER_STATE_SILENCED ) ? 18 : 21;
	case WEAPON_DEAGLE: return IsEmpty( def ) ? 18 : 15;
	case WEAPON_UZI: return 10;
	case WEAPON_FIVESEVEN: return 11;
	case WEAPON_M4A1: return IsStateSet( ROSTER_STATE_SILENCED ) ? 22 : 25;
	case WEAPON_MOSSBERG: return 8;
	case WEAPON_AWP: return 8;
	case WEAPON_G3SG1: return 7;
	case WEAPON_SCOUT: return IsEmpty( def ) ? 15 : 12;
	case WEAPON_TESLA: return 4;
	case WEAPON_M60: return 7;
	default: return -1;
	}
}

int CWeaponRoster::CurrentSprintRunAnim( const RosterWeaponDef& def ) const
{
	switch( def.id )
	{
	case WEAPON_UMBRELLA: return 9;
	case WEAPON_VALVEBAT: return 11;
	case WEAPON_KNIFE: return 9;
	case WEAPON_BERETTA: return IsStateSet( ROSTER_STATE_SILENCED ) ? 19 : 22;
	case WEAPON_DEAGLE: return IsEmpty( def ) ? 19 : 16;
	case WEAPON_UZI: return 11;
	case WEAPON_FIVESEVEN: return 10;
	case WEAPON_M4A1: return IsStateSet( ROSTER_STATE_SILENCED ) ? 23 : 26;
	case WEAPON_MOSSBERG: return 9;
	case WEAPON_AWP: return 9;
	case WEAPON_G3SG1: return 8;
	case WEAPON_SCOUT: return IsEmpty( def ) ? 16 : 13;
	case WEAPON_TESLA: return 5;
	case WEAPON_M60: return 8;
	default: return -1;
	}
}

int CWeaponRoster::CurrentSprintOutAnim( const RosterWeaponDef& def ) const
{
	switch( def.id )
	{
	case WEAPON_UMBRELLA: return 10;
	case WEAPON_VALVEBAT: return 12;
	case WEAPON_KNIFE: return 10;
	case WEAPON_BERETTA: return IsStateSet( ROSTER_STATE_SILENCED ) ? 20 : 23;
	case WEAPON_DEAGLE: return IsEmpty( def ) ? 20 : 17;
	case WEAPON_UZI: return 12;
	case WEAPON_FIVESEVEN: return 12;
	case WEAPON_M4A1: return IsStateSet( ROSTER_STATE_SILENCED ) ? 24 : 27;
	case WEAPON_MOSSBERG: return 10;
	case WEAPON_AWP: return 10;
	case WEAPON_G3SG1: return 9;
	case WEAPON_SCOUT: return IsEmpty( def ) ? 17 : 14;
	case WEAPON_TESLA: return 6;
	case WEAPON_M60: return 9;
	default: return -1;
	}
}

BOOL CWeaponRoster::IsSemiAutomatic( const RosterWeaponDef& def ) const
{
	return ( def.kind == ROSTER_GUN || def.kind == ROSTER_SHOTGUN ||
		def.kind == ROSTER_TESLA ) && def.id != WEAPON_UZI &&
		def.id != WEAPON_M4A1 && def.id != WEAPON_M60;
}

void CWeaponRoster::BeginSprint( const RosterWeaponDef& def )
{
	const int animation = CurrentSprintInAnim( def );
	if( animation < 0 ) return;
	EndADS( def, FALSE );
	if( def.id == WEAPON_KNIFE ) CancelSneak( def );
	SetState( ROSTER_STATE_SPRINT, TRUE );
	SetState( ROSTER_STATE_CHAINSAW_ATTACK, FALSE );
	m_fInReload = FALSE;
	m_fInSpecialReload = 0;
	SendWeaponAnim( animation );
	const float duration = RosterAnimationDuration( def.id, animation );
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
}

void CWeaponRoster::EndSprint( const RosterWeaponDef& def )
{
	if( !IsStateSet( ROSTER_STATE_SPRINT ) ) return;
	SetState( ROSTER_STATE_SPRINT, FALSE );
	const int animation = CurrentSprintOutAnim( def );
	if( animation < 0 ) return;
	SendWeaponAnim( animation );
	const float duration = RosterAnimationDuration( def.id, animation );
	// Return-to-ready is cosmetic: firing, ADS or abilities can interrupt it.
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase();
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
}

BOOL CWeaponRoster::Deploy( void )
{
	pev->iuser2 = -1;
	const RosterWeaponDef *def = Definition();
	if( !def ) return FALSE;
	EndADS( *def, FALSE );
	SetState( ROSTER_STATE_SPRINT, FALSE );
	SetState( ROSTER_STATE_CHAINSAW_ATTACK, FALSE );
	if( def->id == WEAPON_KNIFE ) CancelSneak( *def );
	if( def->id == WEAPON_SCOUT ) CancelSight( *def );
	const int drawAnimation = CurrentDrawAnim( *def );
	const BOOL deployed = DefaultDeploy( def->viewModel, def->playerModel, drawAnimation,
		def->kind == ROSTER_MELEE ? "crowbar" : "mp5" );
	if( deployed )
	{
		if( def->kind == ROSTER_TESLA )
		{
			STOP_SOUND( m_pPlayer->edict(), CHAN_STATIC, TESLA_IDLE_SOUND );
			EMIT_SOUND( m_pPlayer->edict(), CHAN_STATIC, TESLA_IDLE_SOUND, 1.0f, ATTN_NORM );
			m_flNextTeslaIdleSound = gpGlobals->time + TESLA_IDLE_RESTART_TIME;
		}
		const float duration = RosterAnimationDuration( def->id, drawAnimation );
		const float drawLock = Q_min( duration, 0.15f );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + drawLock;
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + drawLock;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
	}
	return deployed;
}

void CWeaponRoster::Holster( int skiplocal )
{
	if( m_iId == WEAPON_FIVESEVEN ) SendLaserState( FALSE );
	const RosterWeaponDef *def = Definition();
	if( def )
	{
		if( def->kind == ROSTER_TESLA && m_pPlayer )
		{
			STOP_SOUND( m_pPlayer->edict(), CHAN_STATIC, TESLA_IDLE_SOUND );
			m_flNextTeslaIdleSound = 0.0f;
		}
		EndADS( *def, FALSE );
		SetState( ROSTER_STATE_SPRINT, FALSE );
		SetState( ROSTER_STATE_CHAINSAW_ATTACK, FALSE );
		if( def->id == WEAPON_KNIFE ) CancelSneak( *def );
		if( def->id == WEAPON_SCOUT ) CancelSight( *def );
		if( def->id == WEAPON_M60 && m_pPlayer ) m_pPlayer->pev->maxspeed = 0;
	}
	m_fInReload = FALSE;
	m_fInSpecialReload = 0;
	if( m_pPlayer )
	{
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.35f;
		m_pPlayer->pev->viewmodel = 0;
	}
}

void CWeaponRoster::PrepareQuickItemUse( void )
{
	if( m_iId == WEAPON_FIVESEVEN ) SendLaserState( FALSE );
	const RosterWeaponDef *def = Definition();
	if( !def ) return;
	EndADS( *def, FALSE );
	if( def->id == WEAPON_KNIFE ) CancelSneak( *def );
	if( def->id == WEAPON_SCOUT ) CancelSight( *def );
	// This is not a holster/deploy: only restore a valid unscoped idle pose.
	SendWeaponAnim( CurrentIdleAnim( *def ) );
}

void CWeaponRoster::BeginADS( const RosterWeaponDef& def )
{
	const int animation = CurrentADSInAnim( def );
	if( animation < 0 || !m_pPlayer || IsStateSet( ROSTER_STATE_SPRINT ) ) return;
	SetState( ROSTER_STATE_ADS, TRUE );
	const BOOL scoped = def.id == WEAPON_AWP || def.id == WEAPON_G3SG1;
	// Start the FOV ease with the animation, not when it finishes. The client
	// independently waits for ADS-in completion before revealing the scope.
	m_pPlayer->pev->fov = m_pPlayer->m_iFOV = (scoped || def.id == WEAPON_SCOUT) ? 25 : 65;
	SendWeaponAnim( animation );
	const float duration = RosterAnimationDuration( def.id, animation );
	pev->fuser1 = 0;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
}

void CWeaponRoster::EndADS( const RosterWeaponDef& def, BOOL playAnimation )
{
	pev->fuser1 = 0;
	if( !IsStateSet( ROSTER_STATE_ADS ) )
	{
		if( m_pPlayer ) m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		return;
	}
	SetState( ROSTER_STATE_ADS, FALSE );
	if( m_pPlayer ) m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
	const int animation = CurrentADSOutAnim( def );
	if( playAnimation && animation >= 0 )
	{
		SendWeaponAnim( animation );
		const float duration = RosterAnimationDuration( def.id, animation );
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
	}
}

void CWeaponRoster::ToggleSilencer( const RosterWeaponDef& def )
{
	EndADS( def, FALSE );
	const BOOL attach = !IsStateSet( ROSTER_STATE_SILENCED );
	SetState( ROSTER_STATE_SILENCED, attach );
	SendWeaponAnim( attach ? def.silencerOnAnim : def.silencerOffAnim );
	const char *sound = NULL;
	if( def.id == WEAPON_BERETTA ) sound = attach ? "weapons/beretta/silencer_on.wav" : "weapons/beretta/silencer_off.wav";
	else if( def.id == WEAPON_M4A1 ) sound = attach ? "weapons/m4a1/silencer_on.wav" : "weapons/m4a1/silencer_off.wav";
	if( sound ) EMIT_SOUND( m_pPlayer->edict(), CHAN_ITEM, sound, 0.8f, ATTN_NORM );
	const int animation = attach ? def.silencerOnAnim : def.silencerOffAnim;
	const float duration = RosterAnimationDuration( def.id, animation );
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
}

void CWeaponRoster::ToggleLaser( const RosterWeaponDef& def )
{
	SetState( ROSTER_STATE_LASER, !IsStateSet( ROSTER_STATE_LASER ) );
	SendLaserState( IsStateSet( ROSTER_STATE_LASER ) );
	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.25f;
}

void CWeaponRoster::ToggleSneak( const RosterWeaponDef& def )
{
	if( !m_pPlayer ) return;
	const BOOL enable = !IsStateSet( ROSTER_STATE_SNEAK );
	if( enable && ( m_pPlayer->GetStamina() <= 0.0f || m_pPlayer->pev->waterlevel == 3 ) ) return;
	SetState( ROSTER_STATE_SNEAK, enable );
	if( enable )
	{
		EMIT_SOUND( m_pPlayer->edict(), CHAN_ITEM, ABILITY_ACTIVATE_SOUND, 1.0f, ATTN_NORM );
		m_pPlayer->pev->flags |= FL_NOTARGET;
		m_pPlayer->pev->viewmodel = MAKE_STRING( "models/weapons/view/v_knife_glass.mdl" );
	}
	else
	{
		m_pPlayer->pev->flags &= ~FL_NOTARGET;
		m_pPlayer->pev->viewmodel = MAKE_STRING( def.viewModel );
	}
	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.25f;
	m_pPlayer->SendStaminaUpdate( TRUE );
}

void CWeaponRoster::CancelSneak( const RosterWeaponDef& def )
{
	if( !m_pPlayer ) return;
	SetState( ROSTER_STATE_SNEAK, FALSE );
	m_pPlayer->pev->flags &= ~FL_NOTARGET;
	if( m_pPlayer->m_pActiveItem == this )
	{
		m_pPlayer->pev->viewmodel = MAKE_STRING( def.viewModel );
	}
	m_pPlayer->SendStaminaUpdate( TRUE );
}

void CWeaponRoster::ToggleSight( const RosterWeaponDef& def )
{
	if( !m_pPlayer || def.id != WEAPON_SCOUT ) return;
	const BOOL enable = !IsStateSet( ROSTER_STATE_SIGHT );
	if( enable && m_pPlayer->GetStamina() <= 0.0f ) return;
	SetState( ROSTER_STATE_SIGHT, enable );
	if( enable )
		EMIT_SOUND( m_pPlayer->edict(), CHAN_ITEM, ABILITY_ACTIVATE_SOUND, 1.0f, ATTN_NORM );
	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.25f;
	m_pPlayer->SendStaminaUpdate( TRUE );
	m_pPlayer->SendWeaponAbilityUpdate( TRUE );
	m_pPlayer->UpdateInteractionCandidates( TRUE );
}

void CWeaponRoster::CancelSight( const RosterWeaponDef& def )
{
	if( !m_pPlayer || def.id != WEAPON_SCOUT || !IsStateSet( ROSTER_STATE_SIGHT ) ) return;
	SetState( ROSTER_STATE_SIGHT, FALSE );
	m_pPlayer->SendStaminaUpdate( TRUE );
	m_pPlayer->SendWeaponAbilityUpdate( TRUE );
	m_pPlayer->UpdateInteractionCandidates( TRUE );
}

void CWeaponRoster::PrimaryAttack( void )
{
	const RosterWeaponDef *def = Definition();
	if( !def || !m_pPlayer ) return;
	if( IsSemiAutomatic( *def ) ) SetState( ROSTER_STATE_TRIGGER_HELD, TRUE );
	const BOOL wasSneaking = IsStateSet( ROSTER_STATE_SNEAK );
	if( wasSneaking )
	{
		m_pPlayer->ConsumeStamina( m_pPlayer->GetStamina(), FALSE );
		CancelSneak( *def );
		MeleeAttack( *def, TRUE, TRUE );
		return;
	}
	if( def->kind == ROSTER_MELEE ) MeleeAttack( *def, FALSE );
	else FireGun( *def );
}

void CWeaponRoster::SecondaryAttack( void )
{
	const RosterWeaponDef *def = Definition();
	if( !def || !m_pPlayer ) return;
	if( def->kind == ROSTER_MELEE )
	{
		if( IsStateSet( ROSTER_STATE_SNEAK ) )
		{
			m_pPlayer->ConsumeStamina( m_pPlayer->GetStamina(), FALSE );
			CancelSneak( *def );
			MeleeAttack( *def, TRUE, TRUE );
			return;
		}
		float staminaCost = 0.0f;
		switch( def->id )
		{
		case WEAPON_UMBRELLA: staminaCost = 200.0f; break;
		case WEAPON_VALVEBAT: staminaCost = 300.0f; break;
		case WEAPON_KNIFE: staminaCost = 150.0f; break;
		}
		if( staminaCost > 0.0f && !m_pPlayer->ConsumeStamina( staminaCost, TRUE ) )
			return;
		m_pPlayer->SendStaminaUpdate( TRUE );
		MeleeAttack( *def, FALSE, TRUE );
		return;
	}
	if( def->adsInAnim >= 0 && !IsStateSet( ROSTER_STATE_ADS ) ) BeginADS( *def );
}

void CWeaponRoster::FireGun( const RosterWeaponDef& def )
{
	if( IsEmpty( def ) )
	{
		PlayEmptySound();
		// The Deagle and Scout empty-fire sequences contain their last-shot state.
		// A trigger pull on an already empty magazine must not replay that shot.
		if( def.id == WEAPON_DEAGLE || def.id == WEAPON_SCOUT )
		{
			m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.2f;
			return;
		}
		if( def.emptyFireAnim >= 0 )
		{
			SendWeaponAnim( def.emptyFireAnim );
			const float duration = RosterAnimationDuration( def.id, def.emptyFireAnim );
			m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + duration;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
		}
		else
			m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.2f;
		return;
	}

	if( def.clip == WEAPON_NOCLIP ) m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType]--;
	else m_iClip--;

	UTIL_MakeVectors( m_pPlayer->pev->v_angle + m_pPlayer->pev->punchangle );
	Vector src = m_pPlayer->GetGunPosition();
	Vector direction = GetRecoilAdjustedAimVector( gpGlobals->v_forward );
	m_pPlayer->pev->effects |= EF_MUZZLEFLASH;
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
	m_pPlayer->m_iWeaponVolume = ( IsStateSet( ROSTER_STATE_SILENCED ) ? QUIET_GUN_VOLUME : NORMAL_GUN_VOLUME );
	m_pPlayer->m_iWeaponFlash = NORMAL_GUN_FLASH;

	if( def.id == WEAPON_SCOUT )
		CRosterBolt::CreateBolt( m_pPlayer, src - gpGlobals->v_up * 2.0f, direction, RosterDamage( def ) );
	else
	{
		const float spread = GetCurrentSpread();
		m_pPlayer->FireBulletsPlayer( def.pellets, src, direction,
			Vector( spread, spread, spread ), 8192, def.bulletType,
			RosterDamage( def ), m_pPlayer->pev, m_pPlayer->random_seed,
			def.kind == ROSTER_TESLA ? 2 : 1 );
	}

	ApplyShotSpreadKick();
	ApplyShotRecoilKick();
	MESSAGE_BEGIN( MSG_ONE, gmsgRosterRecoil, NULL, m_pPlayer->pev );
		WRITE_BYTE( def.id );
		WRITE_LONG( m_pPlayer->random_seed );
	MESSAGE_END();

	const char *sound = ( IsStateSet( ROSTER_STATE_SILENCED ) && def.silencedSound ) ? def.silencedSound : def.fireSound;
	if( sound ) EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, sound, 1.0f, ATTN_NORM, 0, 96 + RANDOM_LONG( 0, 8 ) );
	const int animation = CurrentFireAnim( def, IsStateSet( ROSTER_STATE_ADS ) );
	SendWeaponAnim( animation );
	const float animationDuration = RosterAnimationDuration( def.id, animation );
	// A new shot may interrupt the recovery portion of the firing animation.
	// Idle still waits for the full authored sequence when the trigger is released.
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + def.cycle;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + animationDuration;
}

void CWeaponRoster::MeleeAttack( const RosterWeaponDef& def, BOOL wasSneaking, BOOL stab )
{
	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	const Vector src = m_pPlayer->GetGunPosition();
	const Vector end = src + gpGlobals->v_forward * 78.0f;
	TraceResult tr;
	UTIL_TraceLine( src, end, dont_ignore_monsters, m_pPlayer->edict(), &tr );
	if( tr.flFraction >= 1.0f )
		UTIL_TraceHull( src, end, dont_ignore_monsters, head_hull, m_pPlayer->edict(), &tr );

	int animation = def.fireAnim + RANDOM_LONG( 0, Q_max( 0, def.fireAnimCount - 1 ) );
	if( stab )
	{
		animation = tr.flFraction < 1.0f ? 4 : 5; // authored stab / stab_miss
		if( def.id == WEAPON_VALVEBAT && tr.flFraction < 1.0f )
		{
			const int stabVariants[] = { 4, 8, 9 };
			animation = stabVariants[RANDOM_LONG( 0, 2 )];
		}
	}
	SendWeaponAnim( animation );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
	if( def.fireSound ) EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, def.fireSound, 0.9f, ATTN_NORM, 0, 96 + RANDOM_LONG( 0, 8 ) );

	if( tr.flFraction < 1.0f && tr.pHit )
	{
		CBaseEntity *hit = CBaseEntity::Instance( tr.pHit );
		if( hit )
		{
			float damage = RosterDamage( def );
			if( def.id == WEAPON_VALVEBAT && IsBreakableEntity( hit ) ) damage = gSkillData.plrDmgValvebatBreakable;
			if( def.id == WEAPON_KNIFE )
			{
				if( IsBreakableEntity( hit ) ) damage = gSkillData.plrDmgKnifeBreakable;
				else if( IsZombieEntity( hit ) ) damage = gSkillData.plrDmgKnifeZombie;
				if( wasSneaking && IsAttackFromBehind( m_pPlayer, hit ) ) damage *= 5.0f;
			}
			if( stab ) damage *= 1.5f;
			if( def.id == WEAPON_UMBRELLA || def.id == WEAPON_VALVEBAT )
				damage *= stab ? 1.4f : 1.2f;
			// Resolve the impact before damage can destroy/hide the hit brush.
			if( hit->Classify() != CLASS_NONE && hit->Classify() != CLASS_MACHINE )
			{
				const char *bodySounds[] = { "weapons/cbar_hitbod1.wav", "weapons/cbar_hitbod2.wav", "weapons/cbar_hitbod3.wav" };
				EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_ITEM, bodySounds[RANDOM_LONG( 0, 2 )], 0.8f, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 4 ) );
			}
			else
			{
				const float volume = TEXTURETYPE_PlaySound( &tr, src, src + (end - src) * 2.0f, BULLET_PLAYER_MELEE );
				if( volume > 0.0f )
					EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_ITEM, RANDOM_LONG( 0, 1 ) ? "weapons/cbar_hit1.wav" : "weapons/cbar_hit2.wav", volume, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 4 ) );
				DecalGunshot( &tr, BULLET_PLAYER_MELEE );
			}
			ClearMultiDamage();
			SetState( ROSTER_STATE_STEALTH_CRIT, wasSneaking );
			hit->TraceAttack( m_pPlayer->pev, damage, gpGlobals->v_forward, &tr,
				( def.id == WEAPON_KNIFE ? DMG_SLASH : DMG_CLUB ) | DMG_NEVERGIB );
			ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );
			SetState( ROSTER_STATE_STEALTH_CRIT, FALSE );
		}
	}
	const float animationDuration = RosterAnimationDuration( def.id, animation );
	float cadenceScale = 1.0f;
	if( stab )
		cadenceScale = def.id == WEAPON_KNIFE ? 3.0f : 2.0f;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + def.cycle * cadenceScale;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + animationDuration;
}


void CWeaponRoster::Reload( void )
{
	const RosterWeaponDef *def = Definition();
	if( !def || def->clip == WEAPON_NOCLIP || def->reloadAnim < 0 || !m_pPlayer ) return;
	EndADS( *def, FALSE );
	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 || m_iClip >= def->clip ) return;

	if( def->id == WEAPON_MOSSBERG )
	{
		if( m_fInSpecialReload == 0 )
		{
			const int animation = 13; // start_reload
			const float duration = RosterAnimationDuration( def->id, animation );
			SendWeaponAnim( animation );
			m_fInSpecialReload = 1;
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
			return;
		}
		if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() ) return;
		if( m_fInSpecialReload == 1 )
		{
			const int animation = 11; // insert
			const float duration = RosterAnimationDuration( def->id, animation );
			SendWeaponAnim( animation );
			// insertshell.wav is emitted by the model's frame-4 sound event.
			m_fInSpecialReload = 2;
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
			return;
		}
		if( m_fInSpecialReload == 2 )
		{
			m_iClip++;
			m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType]--;
			if( m_iClip < def->clip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] > 0 )
			{
				m_fInSpecialReload = 1;
				Reload();
				return;
			}
			const int animation = 12; // after_reload
			const float duration = RosterAnimationDuration( def->id, animation );
			SendWeaponAnim( animation );
			m_fInSpecialReload = 0;
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
		}
		return;
	}

	const int animation = CurrentReloadAnim( *def );
	const float duration = RosterAnimationDuration( def->id, animation );
	if( DefaultReload( def->clip, animation, duration ) )
	{
		if( def->id == WEAPON_FIVESEVEN ) SendLaserState( FALSE );
		if( def->reloadSound && def->id != WEAPON_SCOUT ) EMIT_SOUND( m_pPlayer->edict(), CHAN_ITEM, def->reloadSound, 0.75f, ATTN_NORM );
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
	}
}

// Vanilla RPG-style persistent networked spot, with its own trace updates so
// firing/deploy cooldowns cannot freeze it. It is cosmetic and never saved.
class CRosterLaserSpot : public CBaseEntity
{
public:
	int ObjectCaps( void ) { return FCAP_DONT_SAVE; }
	void Spawn( void )
	{
		pev->movetype = MOVETYPE_NONE;
		pev->solid = SOLID_NOT;
		pev->rendermode = kRenderGlow;
		pev->renderfx = kRenderFxNoDissipation;
		pev->renderamt = 255;
		SET_MODEL( edict(), "sprites/laserdot.spr" );
		SetThink( &CRosterLaserSpot::UpdateSpot );
		pev->nextthink = gpGlobals->time + 0.01f;
	}
	void EXPORT UpdateSpot( void )
	{
		CBasePlayer *player = pev->owner ? dynamic_cast<CBasePlayer *>( CBaseEntity::Instance( pev->owner ) ) : NULL;
		if( !player || !player->IsAlive() || !player->m_pActiveItem ||
			player->m_pActiveItem->m_iId != WEAPON_FIVESEVEN ||
			!(player->m_pActiveItem->pev->iuser1 & ROSTER_STATE_LASER) )
		{
			UTIL_Remove( this );
			return;
		}
		UTIL_MakeVectors( player->pev->v_angle );
		const Vector src = player->GetGunPosition();
		TraceResult tr;
		UTIL_TraceLine( src, src + gpGlobals->v_forward * 8192.0f, dont_ignore_monsters, player->edict(), &tr );
		UTIL_SetOrigin( pev, tr.vecEndPos + tr.vecPlaneNormal * 1.0f );
		if( tr.flFraction >= 1.0f || tr.fStartSolid || tr.fAllSolid ) pev->effects |= EF_NODRAW;
		else pev->effects &= ~EF_NODRAW;
		pev->nextthink = gpGlobals->time + 0.01f;
	}
};

LINK_ENTITY_TO_CLASS( roster_laser_spot, CRosterLaserSpot )

void CWeaponRoster::SendLaserState( BOOL active )
{
	if( !active || !m_pPlayer )
	{
		if( m_hLaserSpot ) UTIL_Remove( m_hLaserSpot );
		m_hLaserSpot = NULL;
		return;
	}
	if( !m_hLaserSpot )
	{
		CRosterLaserSpot *spot = GetClassPtr( (CRosterLaserSpot *)NULL );
		spot->pev->classname = MAKE_STRING( "roster_laser_spot" );
		spot->pev->owner = m_pPlayer->edict();
		spot->Spawn();
		spot->UpdateSpot();
		m_hLaserSpot = spot;
	}
}

void CWeaponRoster::ItemPreFrame( void )
{
	if( m_pPlayer && m_iId == WEAPON_KNIFE && m_pPlayer->pev->waterlevel == 3 &&
		IsStateSet( ROSTER_STATE_SNEAK ) )
	{
		const RosterWeaponDef *def = Definition();
		if( def )
		{
			CancelSneak( *def );
			m_pPlayer->SendWeaponAbilityUpdate( TRUE );
		}
	}
}

void CWeaponRoster::ItemPostFrame( void )
{
	const RosterWeaponDef *def = Definition();
	if( !def || !m_pPlayer ) return;
	if( def->id == WEAPON_M60 ) m_pPlayer->pev->maxspeed = 147.0f;
	if( def->kind == ROSTER_TESLA && gpGlobals->time >= m_flNextTeslaIdleSound )
	{
		EMIT_SOUND( m_pPlayer->edict(), CHAN_STATIC, TESLA_IDLE_SOUND, 1.0f, ATTN_NORM );
		m_flNextTeslaIdleSound = gpGlobals->time + TESLA_IDLE_RESTART_TIME;
	}

	const BOOL sprinting = m_pPlayer->m_fWasSprinting && !IsReloading();
	if( def->id == WEAPON_FIVESEVEN )
		SendLaserState( IsStateSet( ROSTER_STATE_LASER ) && !sprinting && !IsReloading() && !IsStateSet( ROSTER_STATE_ADS ) );
	if( def->id == WEAPON_SCOUT && IsStateSet( ROSTER_STATE_SIGHT ) &&
		m_pPlayer->GetStamina() <= 0.0f )
		CancelSight( *def );
	if( sprinting )
	{
		if( !IsStateSet( ROSTER_STATE_SPRINT ) )
			BeginSprint( *def );
		else if( m_flTimeWeaponIdle <= UTIL_WeaponTimeBase() )
		{
			const int animation = CurrentSprintRunAnim( *def );
			if( animation >= 0 )
			{
				SendWeaponAnim( animation );
				const float duration = RosterAnimationDuration( def->id, animation );
				m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + Q_max( duration, 0.1f );
			}
		}
		return;
	}
	if( IsStateSet( ROSTER_STATE_SPRINT ) )
		EndSprint( *def );

	if( ( m_pPlayer->m_afButtonPressed & IN_ALT1 ) && !m_fInReload &&
		m_fInSpecialReload == 0 && m_flNextPrimaryAttack <= UTIL_WeaponTimeBase() &&
		m_flNextSecondaryAttack <= UTIL_WeaponTimeBase() )
	{
		if( def->id == WEAPON_KNIFE ) ToggleSneak( *def );
		else if( def->id == WEAPON_BERETTA || def->id == WEAPON_M4A1 ) ToggleSilencer( *def );
		else if( def->id == WEAPON_FIVESEVEN ) ToggleLaser( *def );
		else if( def->id == WEAPON_SCOUT ) ToggleSight( *def );
	}

	if( IsStateSet( ROSTER_STATE_ADS ) && !( m_pPlayer->pev->button & IN_ATTACK2 ) ) EndADS( *def, TRUE );
	if( def->id == WEAPON_KNIFE && IsStateSet( ROSTER_STATE_SNEAK ) )
	{
		m_pPlayer->ConsumeStamina( 100.0f * Q_max( gpGlobals->frametime, 0.0f ), FALSE );
		if( m_pPlayer->GetStamina() <= 0.0f ) CancelSneak( *def );
	}
	if( def->id == WEAPON_MOSSBERG && m_fInSpecialReload != 0 &&
		( m_pPlayer->pev->button & ( IN_ATTACK | IN_ATTACK2 ) ) )
	{
		m_fInSpecialReload = 0;
		const int animation = 12; // after_reload
		const float duration = RosterAnimationDuration( def->id, animation );
		SendWeaponAnim( animation );
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + duration;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
		m_pPlayer->pev->button &= ~( IN_ATTACK | IN_ATTACK2 | IN_RELOAD );
	}

	const BOOL semiAutomatic = IsSemiAutomatic( *def );
	BOOL restoreHeldAttack = FALSE;
	if( semiAutomatic )
	{
		if( m_pPlayer->pev->button & IN_ATTACK )
		{
			if( IsStateSet( ROSTER_STATE_TRIGGER_HELD ) )
			{
				m_pPlayer->pev->button &= ~IN_ATTACK;
				restoreHeldAttack = TRUE;
			}
		}
		else
			SetState( ROSTER_STATE_TRIGGER_HELD, FALSE );
	}
	// Holding ADS must not repeatedly consume the base class's attack branch.
	const BOOL heldADS = ( m_pPlayer->pev->button & IN_ATTACK2 ) &&
		( IsStateSet( ROSTER_STATE_ADS ) || (def->adsInAnim < 0 && def->kind != ROSTER_MELEE) );
	if( heldADS ) m_pPlayer->pev->button &= ~IN_ATTACK2;
	CBasePlayerWeapon::ItemPostFrame();
	if( heldADS ) m_pPlayer->pev->button |= IN_ATTACK2;
	if( restoreHeldAttack )
		m_pPlayer->pev->button |= IN_ATTACK;
}

void CWeaponRoster::WeaponIdle( void )
{
	ResetEmptySound();
	const RosterWeaponDef *def = Definition();
	if( !def || m_flTimeWeaponIdle > UTIL_WeaponTimeBase() ) return;
	if( def->id == WEAPON_MOSSBERG && m_fInSpecialReload != 0 )
	{
		Reload();
		return;
	}
	const int anim = IsStateSet( ROSTER_STATE_ADS ) ? CurrentADSHoldAnim( *def ) : CurrentIdleAnim( *def );
	if( anim >= 0 ) SendWeaponAnim( anim );
	const float duration = anim >= 0 ? RosterAnimationDuration( def->id, anim ) : 0.0f;
	// Single-frame holds are static poses; avoid resending them every server frame.
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + ( duration > 0.05f ? duration : 10.0f );
}

namespace
{
struct RosterAmmoDef
{
	const char *entity;
	const char *ammo;
	int give;
	int maximum;
	const char *model;
};

static const RosterAmmoDef g_RosterAmmo[] =
{
	{ "ammo_9mm", "9MM", 12, 150, "models/weapons/ammo/w_9mmclip.mdl" },
	{ "ammo_9mm_uzi", "9MM", 24, 150, "models/weapons/ammo/w_ap9clip.mdl" },
	{ "ammo_9mm_box", "9MM", 30, 150, "models/weapons/ammo/w_9mmarclip.mdl" },
	{ "ammo_50ae", ".50 ACTION EXPRESS", 4, 35, "models/weapons/ammo/w_357ammobox.mdl" },
	{ "ammo_57x28mm", "5.7 X 28MM", 15, 100, "models/weapons/ammo/w_taurusclip.mdl" },
	{ "ammo_556x45mm", "5.56 X 45MM", 20, 180, "models/weapons/ammo/w_9mmarclip.mdl" },
	{ "ammo_556x45mm_marksman", "5.56 X 45MM", 15, 180, "models/weapons/ammo/w_9mmarclip.mdl" },
	{ "ammo_12ga", "12GA BUCKSHOT", 6, 64, "models/weapons/ammo/w_shotbox.mdl" },
	{ "ammo_308win", ".308 WINCHESTER", 3, 20, "models/weapons/ammo/ammo_rifle.mdl" },
	{ "ammo_bolt", "BOLT", 5, 30, "models/weapons/ammo/w_crossbow_clip.mdl" },
	{ "ammo_battery", "BATTERY", 4, 48, "models/weapons/ammo/w_gaussammo.mdl" },
	{ "ammo_fuel", "FUEL", 20, 100, "models/weapons/ammo/w_gas.mdl" }
};

// Compatibility names share canonical quantities, limits and models.
static const RosterAlias g_RosterAmmoAliases[] =
{
	{ "ammo_9mmclip", "ammo_9mm" },
	{ "ammo_glockclip", "ammo_9mm" },
	{ "ammo_9mmAR", "ammo_556x45mm" },
	{ "ammo_mp5clip", "ammo_556x45mm" },
	{ "ammo_9mmbox", "ammo_9mm_box" },
	{ "ammo_th_ap9", "ammo_9mm_uzi" },
	{ "ammo_357", "ammo_50ae" },
	{ "ammo_th_taurus", "ammo_57x28mm" },
	{ "ammo_buckshot", "ammo_12ga" },
	{ "ammo_th_sniper", "ammo_308win" },
	{ "ammo_einar1", "ammo_556x45mm_marksman" },
	{ "ammo_crossbow", "ammo_bolt" },
	{ "ammo_gaussclip", "ammo_battery" },
	{ "ammo_chainsawfuel", "ammo_fuel" },
	{ "ammo_nails", "ammo_57x28mm" },
	{ "ammo_shells", "ammo_12ga" }
};

const RosterAmmoDef *FindRosterAmmo( const char *entity )
{
	if( !entity ) return NULL;
	for( int i = 0; i < ARRAYSIZE( g_RosterAmmoAliases ); ++i )
		if( !stricmp( entity, g_RosterAmmoAliases[i].alias ) )
		{
			entity = g_RosterAmmoAliases[i].canonical;
			break;
		}
	for( int i = 0; i < (int)( sizeof( g_RosterAmmo ) / sizeof( g_RosterAmmo[0] ) ); ++i )
		if( !stricmp( entity, g_RosterAmmo[i].entity ) ) return &g_RosterAmmo[i];
	return NULL;
}
}

class CRosterAmmo : public CBasePlayerAmmo
{
public:
	void Spawn( void )
	{
		const RosterAmmoDef *def = FindRosterAmmo( STRING( pev->classname ) );
		if( !def ) { REMOVE_ENTITY( ENT( pev ) ); return; }
		pev->classname = MAKE_STRING( def->entity );
		PRECACHE_MODEL( (char *)def->model );
		PRECACHE_SOUND( "items/9mmclip1.wav" );
		SET_MODEL( ENT( pev ), def->model );
		CBasePlayerAmmo::Spawn();
	}
	BOOL AddAmmo( CBaseEntity *other )
	{
		const RosterAmmoDef *def = FindRosterAmmo( STRING( pev->classname ) );
		if( !def || other->GiveAmmo( def->give, (char *)def->ammo, def->maximum ) == -1 ) return FALSE;
		EMIT_SOUND( ENT( pev ), CHAN_ITEM, "items/9mmclip1.wav", 1.0f, ATTN_NORM );
		return TRUE;
	}
};

LINK_ENTITY_TO_CLASS( ammo_9mm, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mm_uzi, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mm_box, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_50ae, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_57x28mm, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_556x45mm, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_556x45mm_marksman, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_12ga, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_308win, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_bolt, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_battery, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_fuel, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmclip, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_glockclip, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmAR, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_mp5clip, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmbox, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_th_ap9, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_357, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_th_taurus, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_buckshot, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_th_sniper, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_einar1, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_crossbow, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_gaussclip, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_chainsawfuel, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_nails, CRosterAmmo )
LINK_ENTITY_TO_CLASS( ammo_shells, CRosterAmmo )
