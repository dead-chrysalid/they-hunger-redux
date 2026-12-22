// They Hunger Redux arsenal.
//
// One table-driven weapon class for the umbrella and the firearms; the
// chainsaw keeps its own class (chainsaw.cpp). View models carry the uniform
// arms rig (tools/viewmodels in the orchestration repo), so they hold no hands.
//
// New weapons reuse the historic numeric IDs (see weapons.h) so saves, HUD
// bitfields and the per-ID spread/recoil tuning keep working. Classnames of
// removed weapons and old maps resolve through g_ArsenalAliases.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"
#include "game.h"
#include "skill.h"
#include "melee_impact_shared.h"
#include "pm_shared.h"

#include <string.h>
#include <math.h>

// Rounds in a pickup or a found gun: Normal as authored, Easy more (skill.cfg sk_ammo_pickup_scale).
static int ArsenalScaledAmmo( int rounds )
{
	const float scale = gSkillData.ammoPickupScale > 0.0f ? gSkillData.ammoPickupScale : 1.0f;
	return Q_max( 1, (int)ceilf( rounds * scale - 0.01f ));
}

namespace
{
enum ArsenalKind
{
	ARSENAL_MELEE,
	ARSENAL_SEMI,  // one shot per trigger pull
	ARSENAL_AUTO,
	ARSENAL_PUMP   // shell-by-shell reload
};

// sequence indices in the view model; -1 when the model has none
struct ArsenalAnims
{
	int idle;
	int fire[4];
	int fireCount;
	int fireLast;      // last round in the magazine (slide locked / empty)
	int reload;        // full reload; for ARSENAL_PUMP: start / insert / end below
	int reloadStart;
	int reloadInsert;
	int reloadEnd;
	int draw;
	int heavy;         // melee secondary hit / miss
	int heavyMiss;
	int sprintIn;
	int sprintRun;
	int sprintOut;
};

// A detachable suppressor: its own animation set and fire sound while fitted.
struct ArsenalSilencer
{
	ArsenalAnims anims;
	const char *fireSound;
	int attach;
	int detach;
};

// Hold-and-release melee (the axes): the attack button winds up and holds the
// swing; letting go swings, and a longer hold hits harder. [0] is the primary
// (sideways sweep), [1] the secondary (overhead chop).
struct ArsenalCharge
{
	int windup[2];        // sequences; the last frame is held while the button is
	int swing[2];
	float impact[2];      // seconds from release to the hit
	float recover[2];     // seconds from release to the next swing
	float damage[2];
	float stamina[2];     // cost when the swing starts
	float chargeTime;     // seconds of holding past the wind-up for full power
	float chargeBonus;    // full power multiplies damage by 1 + this
	float range;
	float arc[2];         // degrees covered by the hit traces (yaw sweep / pitch chop)
	float swingPitch;     // pitch of the swing sound (100 = as recorded)
	float punch[2];       // view kick on the hit
};

struct ArsenalWeaponDef
{
	const char *classname;
	int id;
	int slot;
	int position;
	ArsenalKind kind;
	const char *ammo;
	int maxAmmo;
	int clip;
	int defaultAmmo;
	int weight;
	float skilldata_t::*damage;
	float cycle;        // seconds between shots or swings
	int pellets;
	int bulletType;
	float heavyStamina; // melee heavy attack cost
	const char *viewModel;
	const char *worldModel;
	const char *playerModel;
	const char *playerAnim;
	const char *fireSound;
	const char *emptySound;
	ArsenalAnims anims;
	const float *durations; // per sequence: (frames - 1) / fps of the view model
	int durationCount;
	const ArsenalSilencer *silencer; // toggled with +weaponability (IN_ALT1)
	int aimFov; // FOV while aiming with +attack2; 0: cannot aim. The K43 adds its scope on top.
	const ArsenalCharge *charge; // hold-and-release melee
};

// Sequence durations of the shipped view models; regenerate with
// tools/viewmodels when a model changes.
const float g_UmbrellaDurations[] = { 1.667f, 1.000f, 1.000f, 1.250f, 1.500f, 1.333f, 1.000f, 1.000f, 0.320f, 0.593f, 0.320f };
const float g_Colt1902Durations[] = { 0.000f, 0.735f, 0.735f, 0.735f, 0.735f, 2.714f, 1.000f };
const float g_LugerDurations[] = { 1.875f, 0.750f, 0.750f, 0.750f, 0.714f, 2.946f, 1.000f, 3.108f,
	1.875f, 0.750f, 0.750f, 0.750f, 0.714f, 2.946f, 1.000f, 3.189f };
const float g_WebleyDurations[] = { 0.625f, 0.793f, 0.793f, 0.639f, 2.333f, 1.000f };
const float g_TommyDurations[] = { 0.833f, 3.250f, 1.200f, 0.667f, 0.667f, 0.667f };
const float g_WinchesterDurations[] = { 0.833f, 1.000f, 1.000f, 0.491f, 0.900f, 0.600f, 1.000f };
const float g_K43Durations[] = { 9.688f, 1.286f, 1.286f, 3.786f, 1.000f };
// idle, draw, slash wind-up, slash swing, chop wind-up, chop swing
const float g_FireaxeDurations[] = { 4.000f, 0.900f, 0.267f, 0.806f, 0.438f, 1.087f };
const float g_PyramidaxeDurations[] = { 4.000f, 1.500f, 0.750f, 1.208f, 0.958f, 1.667f };

const ArsenalCharge g_FireaxeCharge =
{
	{ 2, 4 }, { 3, 5 },
	{ 0.11f, 0.33f }, { 0.55f, 1.00f },
	{ 30.0f, 50.0f }, { 0.0f, 200.0f },
	0.8f, 0.8f, 84.0f, { 70.0f, 30.0f }, 88.0f, { 2.0f, 4.0f }
};

const ArsenalCharge g_PyramidaxeCharge =
{
	{ 2, 4 }, { 3, 5 },
	{ 0.17f, 0.50f }, { 1.20f, 1.90f },
	{ 90.0f, 150.0f }, { 120.0f, 260.0f },
	1.2f, 1.0f, 96.0f, { 90.0f, 40.0f }, 68.0f, { 4.0f, 8.0f }
};

#define DURATIONS( a ) a, ARRAYSIZE( a )
// seconds after sprinting before attacking again: the viewmodel leaves the sprint pose
#define ARSENAL_SPRINT_RECOVER 0.3f

const ArsenalSilencer g_LugerSilencer =
{
	{ 0, { 1, 2, 3 }, 3, 4, 5, -1, -1, -1, 6, -1, -1, -1, -1, -1 },
	"weapons/usp1.wav", 7, 15
};
//                     idle  fire            n  last reload st  ins end  draw heavy miss sprint
#define NO_EXTRA                                       -1, -1, -1
#define NO_MELEE                                                       -1, -1
#define NO_SPRINT                                                                -1, -1, -1

const ArsenalWeaponDef g_Arsenal[] =
{
	{ "weapon_umbrella", WEAPON_UMBRELLA, 0, 0, ARSENAL_MELEE, NULL, -1, WEAPON_NOCLIP, 0, 5,
		&skilldata_t::plrDmgUmbrella, 0.50f, 1, BULLET_NONE, 200.0f,
		"models/weapons/view/v_umbrella.mdl", "models/weapons/world/w_umbrella.mdl", "models/weapons/player/p_crowbar.mdl",
		"crowbar", "weapons/cbar_miss1.wav", NULL,
		{ 0, { 1, 2, 6, 7 }, 4, -1, -1, NO_EXTRA, 3, 4, 5, NO_SPRINT }, DURATIONS( g_UmbrellaDurations ) },

	// Fire axe: a slower, harder umbrella that cuts limbs off. Both swings are held and released.
	{ "weapon_fireaxe", WEAPON_AXE, 0, 1, ARSENAL_MELEE, NULL, -1, WEAPON_NOCLIP, 0, 6,
		&skilldata_t::plrDmgValvebat, 0.60f, 1, BULLET_NONE, 0.0f,
		"models/weapons/view/v_fireaxe.mdl", "models/weapons/world/w_fireaxe.mdl", "models/weapons/player/p_crowbar.mdl",
		"crowbar", "weapons/cbar_miss1.wav", NULL,
		{ 0, { 3 }, 1, -1, -1, NO_EXTRA, 1, 5, 5, NO_SPRINT }, DURATIONS( g_FireaxeDurations ), NULL, 0, &g_FireaxeCharge },

	// Great cleaver: very slow, enormous damage.
	{ "weapon_pyramidaxe", WEAPON_PYRAMIDAXE, 0, 2, ARSENAL_MELEE, NULL, -1, WEAPON_NOCLIP, 0, 7,
		&skilldata_t::plrDmgValvebat, 1.20f, 1, BULLET_NONE, 0.0f,
		"models/weapons/view/v_pyramidaxe.mdl", "models/weapons/world/w_pyramidaxe.mdl", "models/weapons/player/p_crowbar.mdl",
		"crowbar", "weapons/cbar_miss1.wav", NULL,
		{ 0, { 3 }, 1, -1, -1, NO_EXTRA, 1, 5, 5, NO_SPRINT }, DURATIONS( g_PyramidaxeDurations ), NULL, 0, &g_PyramidaxeCharge },

	// 9mm pistol: Colt 1902. Damage, spread and recoil tune as the former beretta slot.
	{ "weapon_colt1902", WEAPON_COLT1902, 1, 0, ARSENAL_SEMI, "9MM", 150, 10, 10, 15,
		&skilldata_t::plrDmgBeretta, 0.20f, 1, BULLET_PLAYER_9MM, 0.0f,
		"models/weapons/view/v_colt1902.mdl", "models/weapons/world/w_colt1902.mdl", "models/weapons/player/p_9mmhandgun.mdl",
		"onehanded", "weapons/p228-1.wav", "weapons/dryfire_pistol.wav",
		{ 0, { 1, 2, 3 }, 3, 4, 5, NO_EXTRA, 6, NO_MELEE, NO_SPRINT }, DURATIONS( g_Colt1902Durations ), NULL, 70 },

	// Chapter 3 upgrade over the Colt, same 9mm ammo (unsuppressed sequences of the model).
	{ "weapon_luger", WEAPON_LUGER, 1, 1, ARSENAL_SEMI, "9MM", 150, 12, 12, 16,
		&skilldata_t::plrDmgFiveseven, 0.17f, 1, BULLET_PLAYER_9MM, 0.0f,
		"models/weapons/view/v_luger.mdl", "models/weapons/world/w_luger.mdl", "models/weapons/player/p_9mmhandgun.mdl",
		"onehanded", "weapons/usp_unsil-1.wav", "weapons/dryfire_pistol.wav",
		{ 8, { 9, 10, 11 }, 3, 12, 13, NO_EXTRA, 14, NO_MELEE, NO_SPRINT }, DURATIONS( g_LugerDurations ),
		&g_LugerSilencer, 70 },

	// Magnum: Webley revolver.
	{ "weapon_webley", WEAPON_WEBLEY, 1, 2, ARSENAL_SEMI, ".455 WEBLEY", 36, 6, 6, 18,
		&skilldata_t::plrDmgDeagle, 0.45f, 1, BULLET_PLAYER_357, 0.0f,
		"models/weapons/view/v_webley.mdl", "models/weapons/world/w_webley.mdl", "models/weapons/player/p_taurus.mdl",
		"python", "weapons/fiveseven-1.wav", "weapons/dryfire_pistol.wav",
		{ 0, { 1, 2 }, 2, 3, 4, NO_EXTRA, 5, NO_MELEE, NO_SPRINT }, DURATIONS( g_WebleyDurations ), NULL, 70 },

	{ "weapon_tommy", WEAPON_TOMMY, 2, 0, ARSENAL_AUTO, ".45 ACP", 200, 50, 30, 20,
		&skilldata_t::plrDmgM4A1, 0.086f, 1, BULLET_PLAYER_MP5, 0.0f,
		"models/weapons/view/v_tommy.mdl", "models/weapons/world/w_tommy.mdl", "models/weapons/player/p_9mmar.mdl",
		"mp5", "weapons/ump45-1.wav", "weapons/dryfire_rifle.wav",
		{ 0, { 3, 4, 5 }, 3, -1, 1, NO_EXTRA, 2, NO_MELEE, NO_SPRINT }, DURATIONS( g_TommyDurations ), NULL, 65 },

	// Pump shotgun: the fire sequences include the pump.
	{ "weapon_winchester", WEAPON_WINCHESTER, 2, 1, ARSENAL_PUMP, "12GA BUCKSHOT", 48, 7, 5, 15,
		&skilldata_t::plrDmgMossberg, 0.95f, 8, BULLET_PLAYER_BUCKSHOT, 0.0f,
		"models/weapons/view/v_winchester.mdl", "models/weapons/world/w_winchester.mdl", "models/weapons/player/p_shotgun.mdl",
		"shotgun", "weapons/m3-1.wav", "weapons/dryfire_rifle.wav",
		{ 0, { 1, 2 }, 2, -1, -1, 5, 3, 4, 6, NO_MELEE, NO_SPRINT }, DURATIONS( g_WinchesterDurations ), NULL, 70 },

	// Sniper: semi-automatic Gewehr 43 (K43), iron sights only.
	{ "weapon_k43", WEAPON_K43, 2, 2, ARSENAL_SEMI, "7.92 MAUSER", 50, 10, 5, 22,
		&skilldata_t::plrDmgAWP, 0.35f, 1, BULLET_PLAYER_357, 0.0f,
		"models/weapons/view/v_k43.mdl", "models/weapons/world/w_k43.mdl", "models/weapons/player/p_sniper.mdl",
		"mp5", "weapons/sg550-1.wav", "weapons/dryfire_rifle.wav",
		{ 0, { 1, 2 }, 2, -1, 3, NO_EXTRA, 4, NO_MELEE, NO_SPRINT }, DURATIONS( g_K43Durations ), NULL, 55 },
};

struct ArsenalAlias
{
	const char *alias;
	const char *canonical;
};

// Map entities and saves of the previous rosters. Removed weapons fall back to
// the closest new one; the axe slot (WEAPON_AXE) will take the bats and knife.
const ArsenalAlias g_ArsenalAliases[] =
{
	{ "weapon_crowbar", "weapon_umbrella" },
	{ "weapon_valvebat", "weapon_fireaxe" },
	{ "weapon_th_shovel", "weapon_fireaxe" },
	{ "weapon_axe", "weapon_fireaxe" },
	{ "weapon_knife", "weapon_umbrella" },
	{ "weapon_beretta", "weapon_colt1902" },
	{ "weapon_glock", "weapon_colt1902" },
	{ "weapon_9mmhandgun", "weapon_colt1902" },
	{ "weapon_deagle", "weapon_webley" },
	{ "weapon_python", "weapon_webley" },
	{ "weapon_357", "weapon_webley" },
	{ "weapon_fiveseven", "weapon_webley" },
	{ "weapon_th_taurus", "weapon_webley" },
	{ "weapon_uzi", "weapon_tommy" },
	{ "weapon_th_ap9", "weapon_tommy" },
	{ "weapon_m4a1", "weapon_tommy" },
	{ "weapon_mp5", "weapon_tommy" },
	{ "weapon_9mmAR", "weapon_tommy" },
	{ "weapon_m60", "weapon_tommy" },
	{ "weapon_th_chaingun", "weapon_tommy" },
	{ "weapon_mossberg", "weapon_winchester" },
	{ "weapon_shotgun", "weapon_winchester" },
	{ "weapon_awp", "weapon_k43" },
	{ "weapon_th_sniper", "weapon_k43" },
	{ "weapon_g3sg1", "weapon_k43" },
	{ "weapon_einar1", "weapon_k43" },
	{ "weapon_scout", "weapon_k43" },
	{ "weapon_crossbow", "weapon_k43" },
	{ "weapon_tesla", "weapon_k43" },
	{ "weapon_gauss", "weapon_k43" },
	{ "weapon_hornetgun", "weapon_k43" },
};

const ArsenalWeaponDef *FindArsenalWeapon( const char *classname )
{
	if( !classname )
		return NULL;
	for( int i = 0; i < ARRAYSIZE( g_ArsenalAliases ); ++i )
	{
		if( !stricmp( classname, g_ArsenalAliases[i].alias ))
		{
			classname = g_ArsenalAliases[i].canonical;
			break;
		}
	}
	for( int i = 0; i < ARRAYSIZE( g_Arsenal ); ++i )
	{
		if( !stricmp( classname, g_Arsenal[i].classname ))
			return &g_Arsenal[i];
	}
	return NULL;
}

const ArsenalWeaponDef *FindArsenalWeaponById( int id )
{
	for( int i = 0; i < ARRAYSIZE( g_Arsenal ); ++i )
	{
		if( g_Arsenal[i].id == id )
			return &g_Arsenal[i];
	}
	return NULL;
}

float AnimDuration( const ArsenalWeaponDef &def, int animation )
{
	if( animation >= 0 && animation < def.durationCount )
		return def.durations[animation];
	return 0.1f;
}
}

class CArsenalWeapon : public CBasePlayerWeapon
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
	void ItemPostFrame( void );
	void WeaponIdle( void );
	BOOL UseDecrement( void ) { return FALSE; }

private:
	const ArsenalWeaponDef *Definition( void ) const { return FindArsenalWeaponById( m_iId ); }
	BOOL IsStateSet( int bit ) const { return ( pev->iuser1 & bit ) != 0; }
	BOOL IsSilenced( const ArsenalWeaponDef &def ) const { return def.silencer && IsStateSet( ROSTER_STATE_SILENCED ); }
	const ArsenalAnims &Anims( const ArsenalWeaponDef &def ) const { return IsSilenced( def ) ? def.silencer->anims : def.anims; }
	void ToggleSilencer( const ArsenalWeaponDef &def );
	void SetState( int bit, BOOL enabled );
	BOOL IsEmpty( const ArsenalWeaponDef &def ) const;
	void PlayAnim( const ArsenalWeaponDef &def, int animation, float lockAttacks );
	void FireGun( const ArsenalWeaponDef &def );
	void MeleeAttack( const ArsenalWeaponDef &def, BOOL heavy );
	void EndPumpReload( const ArsenalWeaponDef &def );
	void BeginSprint( const ArsenalWeaponDef &def );
	void EndSprint( const ArsenalWeaponDef &def );
	BOOL CanAim( const ArsenalWeaponDef &def ) const;
	void ChargedMeleeFrame( const ArsenalWeaponDef &def );
	void ChargedMeleeHit( const ArsenalWeaponDef &def );
	void CancelCharge( const ArsenalWeaponDef &def );
	void SetAiming( const ArsenalWeaponDef *def, BOOL aiming );
	BOOL SprintStrongAttack( const ArsenalWeaponDef &def );
	void SetStrongSwing( BOOL swinging );

	float m_flAimLockUntil; // draw and suppressor sequences keep the weapon out of aim
	float m_flSprintRecoverUntil; // the viewmodel is still leaving the sprint pose
	float m_flStrongSwingUntil; // a strong melee swing started in a sprint is still playing
	// hold-and-release melee (not saved: a swing in progress is dropped on load)
	int m_iChargeSwing;           // 0 none, 1 primary, 2 secondary
	BOOL m_fChargeReleased;
	float m_flChargeReady;        // wind-up done: releasing swings from here on
	float m_flChargeRelease;
	float m_flChargePower;        // 0..1
	BOOL m_fChargeHit;
};

LINK_ENTITY_TO_CLASS( weapon_umbrella, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_fireaxe, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_pyramidaxe, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_axe, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_colt1902, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_luger, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_webley, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_tommy, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_winchester, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_k43, CArsenalWeapon )
// previous rosters and Half-Life names
LINK_ENTITY_TO_CLASS( weapon_crowbar, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_valvebat, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_th_shovel, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_knife, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_beretta, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_glock, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_9mmhandgun, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_deagle, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_python, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_357, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_fiveseven, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_th_taurus, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_uzi, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_th_ap9, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_m4a1, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_mp5, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_9mmAR, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_m60, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_th_chaingun, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_mossberg, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_shotgun, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_awp, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_th_sniper, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_g3sg1, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_einar1, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_scout, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_crossbow, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_tesla, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_gauss, CArsenalWeapon )
LINK_ENTITY_TO_CLASS( weapon_hornetgun, CArsenalWeapon )

void CArsenalWeapon::Spawn( void )
{
	const ArsenalWeaponDef *def = FindArsenalWeapon( STRING( pev->classname ));
	if( !def )
	{
		REMOVE_ENTITY( ENT( pev ));
		return;
	}
	pev->classname = MAKE_STRING( def->classname );
	m_iId = def->id;
	pev->iuser1 = 0;
	m_flAimLockUntil = 0.0f;
	m_flSprintRecoverUntil = 0.0f;
	m_flStrongSwingUntil = 0.0f;
	m_iChargeSwing = 0;
	Precache();
	SET_MODEL( ENT( pev ), def->worldModel );
	// a found gun carries a partial load; Easy scales it like ammo pickups
	m_iDefaultAmmo = def->defaultAmmo > 0 ? ArsenalScaledAmmo( def->defaultAmmo ) : 0;
	if( def->clip == WEAPON_NOCLIP )
		m_iClip = WEAPON_NOCLIP;
	FallInit();
}

void CArsenalWeapon::Precache( void )
{
	const ArsenalWeaponDef *def = FindArsenalWeapon( STRING( pev->classname ));
	if( !def )
		def = Definition();
	if( !def )
		return;

	// World precache asks for ItemInfo before DispatchSpawn.
	m_iId = def->id;

	PRECACHE_MODEL( (char *)def->viewModel );
	PRECACHE_MODEL( (char *)def->worldModel );
	PRECACHE_MODEL( (char *)def->playerModel );
	PRECACHE_MODEL( "models/weapons/view/v_arms.mdl" );
	if( def->fireSound ) PRECACHE_SOUND( (char *)def->fireSound );
	if( def->emptySound ) PRECACHE_SOUND( (char *)def->emptySound );
	if( def->silencer ) PRECACHE_SOUND( (char *)def->silencer->fireSound );

	if( def->kind == ARSENAL_MELEE )
	{
		PRECACHE_SOUND( "weapons/cbar_hit1.wav" );
		PRECACHE_SOUND( "weapons/cbar_hit2.wav" );
		PRECACHE_SOUND( "weapons/cbar_hitbod1.wav" );
		PRECACHE_SOUND( "weapons/cbar_hitbod2.wav" );
		PRECACHE_SOUND( "weapons/cbar_hitbod3.wav" );
		PRECACHE_SOUND( SH_MELEE_METAL_SOUND );
	}
}

int CArsenalWeapon::GetItemInfo( ItemInfo *p )
{
	const ArsenalWeaponDef *def = Definition();
	if( !def )
		def = FindArsenalWeapon( STRING( pev->classname ));
	if( !def )
		return 0;
	m_iId = def->id;
	p->pszName = def->classname;
	p->pszAmmo1 = def->ammo;
	p->iMaxAmmo1 = def->maxAmmo;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = def->clip;
	p->iSlot = def->slot;
	p->iPosition = def->position;
	p->iFlags = 0;
	p->iId = def->id;
	p->iWeight = def->weight;
	return 1;
}

int CArsenalWeapon::AddToPlayer( CBasePlayer *pPlayer )
{
	if( !CBasePlayerWeapon::AddToPlayer( pPlayer ))
		return FALSE;
	MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
		WRITE_BYTE( m_iId );
	MESSAGE_END();
	return TRUE;
}

int CArsenalWeapon::iItemSlot( void )
{
	const ArsenalWeaponDef *def = Definition();
	return def ? def->slot + 1 : 0;
}

BOOL CArsenalWeapon::CanDeploy( void )
{
	const ArsenalWeaponDef *def = Definition();
	if( def && def->kind == ARSENAL_MELEE )
		return TRUE;
	return CBasePlayerWeapon::CanDeploy();
}

void CArsenalWeapon::SetState( int bit, BOOL enabled )
{
	if( enabled ) pev->iuser1 |= bit;
	else pev->iuser1 &= ~bit;
}

BOOL CArsenalWeapon::IsEmpty( const ArsenalWeaponDef &def ) const
{
	if( !def.ammo )
		return FALSE;
	return m_iClip <= 0;
}

void CArsenalWeapon::PlayAnim( const ArsenalWeaponDef &def, int animation, float lockAttacks )
{
	if( animation < 0 )
		return;
	SendWeaponAnim( animation );
	const float duration = AnimDuration( def, animation );
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + lockAttacks;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
}

BOOL CArsenalWeapon::Deploy( void )
{
	const ArsenalWeaponDef *def = Definition();
	if( !def )
		return FALSE;
	pev->iuser1 &= ROSTER_STATE_SILENCED; // the suppressor stays fitted while holstered
	m_fInSpecialReload = 0;
	m_iChargeSwing = 0;
	m_flStrongSwingUntil = 0.0f;
	const int draw = Anims( *def ).draw;
	const BOOL deployed = DefaultDeploy( def->viewModel, def->playerModel, draw, def->playerAnim );
	if( deployed )
	{
		const float duration = AnimDuration( *def, draw );
		const float drawLock = Q_min( duration, 0.35f );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + drawLock;
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + drawLock;
		m_flAimLockUntil = UTIL_WeaponTimeBase() + drawLock;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
	}
	return deployed;
}

void CArsenalWeapon::Holster( int skiplocal )
{
	SetAiming( Definition(), FALSE );
	pev->iuser1 &= ROSTER_STATE_SILENCED;
	m_iChargeSwing = 0;
	m_flStrongSwingUntil = 0.0f;
	SetStrongSwing( FALSE );
	m_fInReload = FALSE;
	m_fInSpecialReload = 0;
	if( m_pPlayer )
	{
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.35f;
		m_pPlayer->pev->viewmodel = 0;
	}
}

void CArsenalWeapon::BeginSprint( const ArsenalWeaponDef &def )
{
	if( def.anims.sprintIn < 0 )
		return;
	SetState( ROSTER_STATE_SPRINT, TRUE );
	m_fInReload = FALSE;
	m_fInSpecialReload = 0;
	PlayAnim( def, def.anims.sprintIn, AnimDuration( def, def.anims.sprintIn ));
}

void CArsenalWeapon::EndSprint( const ArsenalWeaponDef &def )
{
	if( !IsStateSet( ROSTER_STATE_SPRINT ))
		return;
	SetState( ROSTER_STATE_SPRINT, FALSE );
	// back to ready is cosmetic: an attack may interrupt it
	PlayAnim( def, def.anims.sprintOut, 0.0f );
}

void CArsenalWeapon::PrimaryAttack( void )
{
	const ArsenalWeaponDef *def = Definition();
	if( !def || !m_pPlayer )
		return;
	if( def->kind == ARSENAL_MELEE )
	{
		MeleeAttack( *def, FALSE );
		return;
	}
	if( def->kind != ARSENAL_AUTO )
		SetState( ROSTER_STATE_TRIGGER_HELD, TRUE );
	if( def->kind == ARSENAL_PUMP && m_fInSpecialReload )
	{
		EndPumpReload( *def );
		return;
	}
	FireGun( *def );
}

void CArsenalWeapon::SecondaryAttack( void )
{
	const ArsenalWeaponDef *def = Definition();
	if( !def || !m_pPlayer || def->kind != ARSENAL_MELEE || def->anims.heavy < 0 )
		return;
	if( def->heavyStamina > 0.0f && !m_pPlayer->ConsumeStamina( def->heavyStamina, TRUE ))
		return;
	m_pPlayer->SendStaminaUpdate( TRUE );
	MeleeAttack( *def, TRUE );
}

void CArsenalWeapon::FireGun( const ArsenalWeaponDef &def )
{
	if( IsEmpty( def ))
	{
		if( def.emptySound )
			EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_ITEM, def.emptySound, 0.8f, ATTN_NORM, 0, PITCH_NORM );
		else
			PlayEmptySound();
		m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.25f;
		return;
	}

	m_iClip--;

	UTIL_MakeVectors( m_pPlayer->pev->v_angle + m_pPlayer->pev->punchangle );
	const Vector src = m_pPlayer->GetGunPosition();
	const Vector direction = GetRecoilAdjustedAimVector( gpGlobals->v_forward );
	const BOOL silenced = IsSilenced( def );
	const ArsenalAnims &anims = Anims( def );
	if( !silenced )
		m_pPlayer->pev->effects |= EF_MUZZLEFLASH;
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
	// a suppressed shot barely alerts monsters
	m_pPlayer->m_iWeaponVolume = silenced ? QUIET_GUN_VOLUME : NORMAL_GUN_VOLUME;
	m_pPlayer->m_iWeaponFlash = silenced ? DIM_GUN_FLASH : NORMAL_GUN_FLASH;

	const float spread = GetCurrentSpread();
	m_pPlayer->FireBulletsPlayer( def.pellets, src, direction, Vector( spread, spread, spread ), 8192,
		def.bulletType, gSkillData.*def.damage, m_pPlayer->pev, m_pPlayer->random_seed, 1 );

	ApplyShotSpreadKick();
	ApplyShotRecoilKick();
	MESSAGE_BEGIN( MSG_ONE, gmsgRosterRecoil, NULL, m_pPlayer->pev );
		WRITE_BYTE( def.id );
		WRITE_LONG( m_pPlayer->random_seed );
	MESSAGE_END();

	const char *fireSound = silenced ? def.silencer->fireSound : def.fireSound;
	if( fireSound )
		EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, fireSound, silenced ? 0.6f : 1.0f,
			silenced ? ATTN_STATIC : ATTN_NORM, 0, 96 + RANDOM_LONG( 0, 8 ));

	int animation;
	if( m_iClip == 0 && anims.fireLast >= 0 )
		animation = anims.fireLast;
	else
		animation = anims.fire[RANDOM_LONG( 0, Q_max( 1, anims.fireCount ) - 1 )];
	SendWeaponAnim( animation );
	// a new shot may cut the recovery of the fire sequence; idle waits for all of it
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + def.cycle;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + AnimDuration( def, animation );
}

void CArsenalWeapon::MeleeAttack( const ArsenalWeaponDef &def, BOOL heavy )
{
	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	const Vector src = m_pPlayer->GetGunPosition();
	const Vector end = src + gpGlobals->v_forward * 78.0f;
	TraceResult tr;
	UTIL_TraceLine( src, end, dont_ignore_monsters, m_pPlayer->edict(), &tr );
	if( tr.flFraction >= 1.0f )
		UTIL_TraceHull( src, end, dont_ignore_monsters, head_hull, m_pPlayer->edict(), &tr );

	int animation;
	if( heavy )
		animation = tr.flFraction < 1.0f || def.anims.heavyMiss < 0 ? def.anims.heavy : def.anims.heavyMiss;
	else
		animation = def.anims.fire[RANDOM_LONG( 0, Q_max( 1, def.anims.fireCount ) - 1 )];
	SendWeaponAnim( animation );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
	if( def.fireSound )
		EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, def.fireSound, 0.9f, ATTN_NORM, 0, 96 + RANDOM_LONG( 0, 8 ));

	if( tr.flFraction < 1.0f && tr.pHit )
	{
		CBaseEntity *hit = CBaseEntity::Instance( tr.pHit );
		if( hit )
		{
			const float damage = gSkillData.*def.damage * ( heavy ? 1.4f * 1.5f : 1.2f );
			// resolve the impact before damage can destroy or hide the hit brush
			if( hit->Classify() != CLASS_NONE && hit->Classify() != CLASS_MACHINE )
			{
				static const char *bodySounds[] = { "weapons/cbar_hitbod1.wav", "weapons/cbar_hitbod2.wav", "weapons/cbar_hitbod3.wav" };
				EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_ITEM, bodySounds[RANDOM_LONG( 0, 2 )], 0.8f, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 4 ));
			}
			else
			{
				const float volume = TEXTURETYPE_PlaySound( &tr, src, src + ( end - src ) * 2.0f, BULLET_PLAYER_MELEE );
				if( volume > 0.0f )
					EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_ITEM, RANDOM_LONG( 0, 1 ) ? "weapons/cbar_hit1.wav" : "weapons/cbar_hit2.wav",
						volume, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 4 ));
				DecalGunshot( &tr, BULLET_PLAYER_MELEE );
			}
			ClearMultiDamage();
			hit->TraceAttack( m_pPlayer->pev, damage, gpGlobals->v_forward, &tr, DMG_CLUB | DMG_NEVERGIB );
			ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );
		}
	}
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + def.cycle * ( heavy ? 2.0f : 1.0f );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + AnimDuration( def, animation );
}

void CArsenalWeapon::EndPumpReload( const ArsenalWeaponDef &def )
{
	m_fInSpecialReload = 0;
	PlayAnim( def, def.anims.reloadEnd, AnimDuration( def, def.anims.reloadEnd ));
}

void CArsenalWeapon::Reload( void )
{
	const ArsenalWeaponDef *def = Definition();
	if( !def || def->clip == WEAPON_NOCLIP || !m_pPlayer )
		return;
	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 || m_iClip >= def->clip )
		return;
	// the player skips ItemPostFrame while m_flNextAttack locks a reload, so
	// aiming must end here (also covers the automatic reload of an empty gun)
	SetAiming( def, FALSE );

	if( def->kind == ARSENAL_PUMP )
	{
		// start, then one shell per insert, then pump; WeaponIdle drives the steps
		if( m_fInSpecialReload == 0 )
		{
			m_fInSpecialReload = 1;
			PlayAnim( *def, def->anims.reloadStart, AnimDuration( *def, def->anims.reloadStart ));
			return;
		}
		if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
			return;
		if( m_fInSpecialReload == 1 )
		{
			m_fInSpecialReload = 2;
			PlayAnim( *def, def->anims.reloadInsert, AnimDuration( *def, def->anims.reloadInsert ));
			return;
		}
		m_iClip++;
		m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType]--;
		if( m_iClip < def->clip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] > 0 )
		{
			m_fInSpecialReload = 1;
			Reload();
			return;
		}
		EndPumpReload( *def );
		return;
	}

	const int animation = Anims( *def ).reload;
	const float duration = AnimDuration( *def, animation );
	if( DefaultReload( def->clip, animation, duration ))
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + duration;
}

void CArsenalWeapon::ItemPostFrame( void )
{
	const ArsenalWeaponDef *def = Definition();
	if( !def || !m_pPlayer )
		return;

	// aiming: hold +attack2; anything but walking and shooting drops it
	SetAiming( def, ( m_pPlayer->pev->button & IN_ATTACK2 ) && CanAim( *def ));

	// sprinting: no attacks, and none until the viewmodel has left the sprint pose
	// (the client blends it procedurally; authored sprint animations play if present)
	const BOOL sprinting = m_pPlayer->m_fWasSprinting && !IsReloading();
	// strong melee swings are the exception: they run without breaking the sprint
	const BOOL strongSwing = sprinting && def->kind == ARSENAL_MELEE && SprintStrongAttack( *def );
	SetStrongSwing( strongSwing );
	if( strongSwing )
		return;
	if( sprinting )
	{
		if( def->charge && m_iChargeSwing )
		{
			// a swing already let go still lands; a held wind-up is dropped
			if( m_fChargeReleased )
			{
				ChargedMeleeFrame( *def );
				return;
			}
			CancelCharge( *def );
		}
		m_flSprintRecoverUntil = UTIL_WeaponTimeBase() + ARSENAL_SPRINT_RECOVER;
		if( def->anims.sprintIn < 0 )
			return;
		if( !IsStateSet( ROSTER_STATE_SPRINT ))
			BeginSprint( *def );
		else if( m_flTimeWeaponIdle <= UTIL_WeaponTimeBase() && def->anims.sprintRun >= 0 )
		{
			SendWeaponAnim( def->anims.sprintRun );
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + Q_max( AnimDuration( *def, def->anims.sprintRun ), 0.1f );
		}
		return;
	}
	EndSprint( *def );
	if( UTIL_WeaponTimeBase() < m_flSprintRecoverUntil )
		return;
	if( def->charge )
	{
		ChargedMeleeFrame( *def );
		return;
	}

	if( def->silencer && ( m_pPlayer->m_afButtonPressed & IN_ALT1 ) && !IsReloading() &&
		m_flNextPrimaryAttack <= UTIL_WeaponTimeBase() )
	{
		ToggleSilencer( *def );
		return;
	}

	// one shot per trigger pull for everything but automatics
	BOOL restoreHeldAttack = FALSE;
	if( def->kind == ARSENAL_SEMI || def->kind == ARSENAL_PUMP )
	{
		if( m_pPlayer->pev->button & IN_ATTACK )
		{
			if( IsStateSet( ROSTER_STATE_TRIGGER_HELD ))
			{
				m_pPlayer->pev->button &= ~IN_ATTACK;
				restoreHeldAttack = TRUE;
			}
		}
		else
			SetState( ROSTER_STATE_TRIGGER_HELD, FALSE );
	}
	// firearms have no secondary attack: keep +attack2 from blocking the base logic
	const BOOL heldSecondary = def->kind != ARSENAL_MELEE && ( m_pPlayer->pev->button & IN_ATTACK2 );
	if( heldSecondary )
		m_pPlayer->pev->button &= ~IN_ATTACK2;
	CBasePlayerWeapon::ItemPostFrame();
	if( heldSecondary )
		m_pPlayer->pev->button |= IN_ATTACK2;
	if( restoreHeldAttack )
		m_pPlayer->pev->button |= IN_ATTACK;
}

// Called while sprinting. Starts or carries on a strong swing (the axes' held chop,
// the umbrella's heavy hit); TRUE while one is playing, so the sprint branch leaves
// the viewmodel alone and the client drops the sprint pose.
BOOL CArsenalWeapon::SprintStrongAttack( const ArsenalWeaponDef &def )
{
	const float now = UTIL_WeaponTimeBase();
	const int buttons = m_pPlayer->pev->button;
	const BOOL ready = now >= m_flNextSecondaryAttack && m_pPlayer->m_flNextAttack <= now;
	if( def.charge )
	{
		const BOOL starting = !m_iChargeSwing && ( buttons & IN_ATTACK2 ) && !( buttons & IN_ATTACK ) &&
			ready && now >= m_flNextPrimaryAttack;
		if( m_iChargeSwing == 2 || starting )
		{
			EndSprint( def );
			ChargedMeleeFrame( def );
			if( m_iChargeSwing == 2 && m_fChargeReleased )
				m_flStrongSwingUntil = m_flChargeRelease + AnimDuration( def, def.charge->swing[1] );
			return m_iChargeSwing == 2 || now < m_flStrongSwingUntil;
		}
	}
	else if( def.anims.heavy >= 0 && ( buttons & IN_ATTACK2 ) && ready )
	{
		EndSprint( def );
		const float before = m_flNextSecondaryAttack;
		SecondaryAttack();
		if( m_flNextSecondaryAttack != before )
			m_flStrongSwingUntil = m_flTimeWeaponIdle;
	}
	return now < m_flStrongSwingUntil;
}

void CArsenalWeapon::SetStrongSwing( BOOL swinging )
{
	if( !m_pPlayer )
		return;
	if( swinging )
		m_pPlayer->pev->iuser4 |= PM_PLAYER_STRONG_SWING;
	else
		m_pPlayer->pev->iuser4 &= ~PM_PLAYER_STRONG_SWING;
}

void CArsenalWeapon::CancelCharge( const ArsenalWeaponDef &def )
{
	m_iChargeSwing = 0;
	if( def.anims.idle >= 0 )
		SendWeaponAnim( def.anims.idle );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + AnimDuration( def, def.anims.idle );
}

void CArsenalWeapon::ChargedMeleeFrame( const ArsenalWeaponDef &def )
{
	const ArsenalCharge &c = *def.charge;
	const float now = UTIL_WeaponTimeBase();
	const int buttons = m_pPlayer->pev->button;

	if( !m_iChargeSwing )
	{
		if( now < m_flNextPrimaryAttack || m_pPlayer->m_flNextAttack > now )
		{
			WeaponIdle();
			return;
		}
		int swing = 0;
		if( buttons & IN_ATTACK )
			swing = 1;
		else if( buttons & IN_ATTACK2 )
			swing = 2;
		if( !swing )
		{
			WeaponIdle();
			return;
		}
		const int k = swing - 1;
		if( c.stamina[k] > 0.0f )
		{
			if( !m_pPlayer->ConsumeStamina( c.stamina[k], TRUE ))
			{
				m_flNextPrimaryAttack = now + 0.3f; // too tired to lift it
				return;
			}
			m_pPlayer->SendStaminaUpdate( TRUE );
		}
		m_iChargeSwing = swing;
		m_fChargeReleased = FALSE;
		m_fChargeHit = FALSE;
		m_flChargeReady = now + AnimDuration( def, c.windup[k] );
		SendWeaponAnim( c.windup[k] );
		m_flTimeWeaponIdle = now + 1000.0f; // the last wind-up frame holds
		return;
	}

	const int k = m_iChargeSwing - 1;
	if( !m_fChargeReleased )
	{
		// only the heavy swing holds; the light one just plays (holding repeats it)
		const BOOL held = m_iChargeSwing == 2 && ( buttons & IN_ATTACK2 ) != 0;
		if( held || now < m_flChargeReady )
			return; // a tap still finishes the wind-up, then swings at no extra power
		m_fChargeReleased = TRUE;
		m_flChargeRelease = now;
		m_flChargePower = c.chargeTime > 0.0f ? Q_min( 1.0f, ( now - m_flChargeReady ) / c.chargeTime ) : 0.0f;
		SendWeaponAnim( c.swing[k] );
		m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
		if( def.fireSound )
			EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, def.fireSound, 0.9f, ATTN_NORM, 0,
				(int)c.swingPitch + RANDOM_LONG( -4, 4 ));
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = now + c.recover[k];
		m_flTimeWeaponIdle = now + AnimDuration( def, c.swing[k] );
		return;
	}

	if( !m_fChargeHit && now >= m_flChargeRelease + c.impact[k] )
	{
		m_fChargeHit = TRUE;
		ChargedMeleeHit( def );
	}
	if( m_fChargeHit )
		m_iChargeSwing = 0;
}

// Several traces across the swing (sideways for the sweep, top to bottom for the
// chop); every entity is hit once, the world once.
void CArsenalWeapon::ChargedMeleeHit( const ArsenalWeaponDef &def )
{
	const ArsenalCharge &c = *def.charge;
	const int k = m_iChargeSwing - 1;
	const int rays = 7;
	const Vector src = m_pPlayer->GetGunPosition();
	const float damage = c.damage[k] * ( 1.0f + c.chargeBonus * m_flChargePower );
	edict_t *hits[rays];
	int hitCount = 0;
	BOOL hitWorld = FALSE, hitAnything = FALSE;
	ClearMultiDamage();
	for( int r = 0; r < rays; ++r )
	{
		// centre first, so the world sound and decal come from where the player aims
		const int order[rays] = { 3, 2, 4, 1, 5, 0, 6 };
		const float t = order[r] / (float)( rays - 1 ) - 0.5f;
		Vector angles = m_pPlayer->pev->v_angle;
		if( k == 0 )
			angles.y -= t * c.arc[0]; // the sweep runs right to left
		else
			angles.x += t * c.arc[1];
		UTIL_MakeVectors( angles );
		const Vector end = src + gpGlobals->v_forward * c.range;
		TraceResult tr;
		UTIL_TraceLine( src, end, dont_ignore_monsters, m_pPlayer->edict(), &tr );
		if( tr.flFraction >= 1.0f && r == 0 )
			UTIL_TraceHull( src, end, dont_ignore_monsters, head_hull, m_pPlayer->edict(), &tr );
		if( tr.flFraction >= 1.0f || !tr.pHit )
			continue;
		CBaseEntity *hit = CBaseEntity::Instance( tr.pHit );
		if( !hit )
			continue;
		BOOL seen = FALSE;
		for( int i = 0; i < hitCount; ++i )
			seen = seen || hits[i] == tr.pHit;
		if( seen )
			continue;
		const BOOL flesh = hit->Classify() != CLASS_NONE && hit->Classify() != CLASS_MACHINE;
		if( !flesh && hitWorld )
			continue;
		hits[hitCount++] = tr.pHit;
		hitAnything = TRUE;
		if( flesh )
		{
			static const char *bodySounds[] = { "weapons/cbar_hitbod1.wav", "weapons/cbar_hitbod2.wav", "weapons/cbar_hitbod3.wav" };
			EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_ITEM, bodySounds[RANDOM_LONG( 0, 2 )], 1.0f, ATTN_NORM, 0,
				(int)c.swingPitch + RANDOM_LONG( 0, 8 ));
		}
		else
		{
			hitWorld = TRUE;
			const float volume = TEXTURETYPE_PlaySound( &tr, src, src + ( end - src ) * 2.0f, BULLET_PLAYER_MELEE );
			if( volume > 0.0f )
				EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_STATIC, RANDOM_LONG( 0, 1 ) ? "weapons/cbar_hit1.wav" : "weapons/cbar_hit2.wav",
					volume, ATTN_NORM, 0, (int)c.swingPitch + RANDOM_LONG( 0, 6 ));
			DecalGunshot( &tr, BULLET_PLAYER_MELEE );
		}
		hit->TraceAttack( m_pPlayer->pev, damage, gpGlobals->v_forward, &tr, DMG_SLASH | DMG_NEVERGIB );
	}
	ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );
	if( hitAnything )
	{
		m_pPlayer->pev->punchangle.x += c.punch[k] * ( 0.6f + 0.4f * m_flChargePower );
		if( k == 0 )
			m_pPlayer->pev->punchangle.y += c.punch[k] * 0.5f;
	}
}

BOOL CArsenalWeapon::CanAim( const ArsenalWeaponDef &def ) const
{
	if( def.aimFov <= 0 || !m_pPlayer || !m_pPlayer->IsAlive() )
		return FALSE;
	const entvars_t *pl = m_pPlayer->pev;
	if( !( pl->flags & FL_ONGROUND ) || pl->waterlevel >= 2 || pl->movetype == MOVETYPE_FLY )
		return FALSE; // jumping, falling, swimming, ladders
	if( IsReloading() || m_pPlayer->m_fWasSprinting || ( pl->button & ( IN_USE | IN_RELOAD | IN_ALT1 )))
		return FALSE;
	return UTIL_WeaponTimeBase() >= m_flAimLockUntil;
}

void CArsenalWeapon::SetAiming( const ArsenalWeaponDef *def, BOOL aiming )
{
	if( !m_pPlayer )
		return;
	if( aiming && def )
	{
		SetState( ROSTER_STATE_ADS, TRUE );
		m_pPlayer->m_iFOV = def->aimFov;
		m_pPlayer->pev->fov = def->aimFov;
		m_pPlayer->pev->iuser4 |= PM_PLAYER_AIMING;
		return;
	}
	m_pPlayer->pev->iuser4 &= ~PM_PLAYER_AIMING;
	if( IsStateSet( ROSTER_STATE_ADS ))
	{
		SetState( ROSTER_STATE_ADS, FALSE );
		m_pPlayer->m_iFOV = 0;
		m_pPlayer->pev->fov = 0;
	}
}

void CArsenalWeapon::ToggleSilencer( const ArsenalWeaponDef &def )
{
	const BOOL fitting = !IsSilenced( def );
	const int animation = fitting ? def.silencer->attach : def.silencer->detach;
	SetAiming( &def, FALSE );
	SetState( ROSTER_STATE_SILENCED, fitting );
	SetState( ROSTER_STATE_TRIGGER_HELD, FALSE );
	m_flAimLockUntil = UTIL_WeaponTimeBase() + AnimDuration( def, animation );
	// the sequence's own events play the screw-on / screw-off sounds
	PlayAnim( def, animation, AnimDuration( def, animation ));
	m_pPlayer->SendWeaponAbilityUpdate();
}

void CArsenalWeapon::WeaponIdle( void )
{
	ResetEmptySound();
	const ArsenalWeaponDef *def = Definition();
	if( !def || m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;
	if( def->kind == ARSENAL_PUMP && m_fInSpecialReload != 0 )
	{
		Reload();
		return;
	}
	const int anim = Anims( *def ).idle;
	if( anim >= 0 )
		SendWeaponAnim( anim );
	const float duration = anim >= 0 ? AnimDuration( *def, anim ) : 0.0f;
	// single-frame idles are static poses: don't resend every frame
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + ( duration > 0.05f ? duration : 10.0f );
}

// --- ammo -----------------------------------------------------------------------

namespace
{
struct ArsenalAmmoDef
{
	const char *entity;
	const char *ammo;
	int give;
	int maximum;
	const char *model;
};

const ArsenalAmmoDef g_ArsenalAmmo[] =
{
	// rounds on Normal; Easy multiplies by sk_ammo_pickup_scale
	{ "ammo_9mm", "9MM", 10, 150, "models/weapons/ammo/w_9mm_mag.mdl" },
	{ "ammo_9mm_loose", "9MM", 5, 150, "models/weapons/ammo/w_9mm_mag.mdl" }, // zombie cop drop
	{ "ammo_9mm_box", "9MM", 20, 150, "models/weapons/ammo/w_9mm_box.mdl" },
	{ "ammo_455", ".455 WEBLEY", 4, 36, "models/weapons/ammo/w_357ammobox.mdl" },
	{ "ammo_45acp", ".45 ACP", 20, 200, "models/weapons/ammo/w_45acp_mag.mdl" },
	{ "ammo_12ga", "12GA BUCKSHOT", 5, 48, "models/weapons/ammo/w_12ga_shells.mdl" },
	{ "ammo_792mm", "7.92 MAUSER", 5, 50, "models/weapons/ammo/w_792_mag.mdl" },
	{ "ammo_fuel", "FUEL", 25, 100, "models/weapons/ammo/w_gas.mdl" }
};

const ArsenalAlias g_ArsenalAmmoAliases[] =
{
	{ "ammo_9mmclip", "ammo_9mm" },
	{ "ammo_glockclip", "ammo_9mm" },
	{ "ammo_9mmbox", "ammo_9mm_box" },
	{ "ammo_9mm_uzi", "ammo_45acp" },
	{ "ammo_th_ap9", "ammo_45acp" },
	{ "ammo_9mmAR", "ammo_45acp" },
	{ "ammo_mp5clip", "ammo_45acp" },
	{ "ammo_556x45mm", "ammo_45acp" },
	{ "ammo_556x45mm_marksman", "ammo_792mm" },
	{ "ammo_einar1", "ammo_792mm" },
	{ "ammo_357", "ammo_455" },
	{ "ammo_50ae", "ammo_455" },
	{ "ammo_57x28mm", "ammo_455" },
	{ "ammo_th_taurus", "ammo_455" },
	{ "ammo_nails", "ammo_455" },
	{ "ammo_buckshot", "ammo_12ga" },
	{ "ammo_shells", "ammo_12ga" },
	{ "ammo_308win", "ammo_792mm" },
	{ "ammo_th_sniper", "ammo_792mm" },
	{ "ammo_bolt", "ammo_792mm" },
	{ "ammo_crossbow", "ammo_792mm" },
	{ "ammo_battery", "ammo_792mm" },
	{ "ammo_gaussclip", "ammo_792mm" },
	{ "ammo_chainsawfuel", "ammo_fuel" }
};

const ArsenalAmmoDef *FindArsenalAmmo( const char *entity )
{
	if( !entity )
		return NULL;
	for( int i = 0; i < ARRAYSIZE( g_ArsenalAmmoAliases ); ++i )
	{
		if( !stricmp( entity, g_ArsenalAmmoAliases[i].alias ))
		{
			entity = g_ArsenalAmmoAliases[i].canonical;
			break;
		}
	}
	for( int i = 0; i < ARRAYSIZE( g_ArsenalAmmo ); ++i )
	{
		if( !stricmp( entity, g_ArsenalAmmo[i].entity ))
			return &g_ArsenalAmmo[i];
	}
	return NULL;
}
}

class CArsenalAmmo : public CBasePlayerAmmo
{
public:
	void Spawn( void )
	{
		const ArsenalAmmoDef *def = FindArsenalAmmo( STRING( pev->classname ));
		if( !def )
		{
			REMOVE_ENTITY( ENT( pev ));
			return;
		}
		pev->classname = MAKE_STRING( def->entity );
		PRECACHE_MODEL( (char *)def->model );
		PRECACHE_SOUND( "items/9mmclip1.wav" );
		SET_MODEL( ENT( pev ), def->model );
		CBasePlayerAmmo::Spawn();
	}
	BOOL AddAmmo( CBaseEntity *other )
	{
		const ArsenalAmmoDef *def = FindArsenalAmmo( STRING( pev->classname ));
		if( !def || other->GiveAmmo( ArsenalScaledAmmo( def->give ), (char *)def->ammo, def->maximum ) == -1 )
			return FALSE;
		EMIT_SOUND( ENT( pev ), CHAN_ITEM, "items/9mmclip1.wav", 1.0f, ATTN_NORM );
		return TRUE;
	}
};

LINK_ENTITY_TO_CLASS( ammo_9mm, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mm_box, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mm_loose, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_455, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_45acp, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_12ga, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_792mm, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_fuel, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmclip, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_glockclip, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmbox, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mm_uzi, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_th_ap9, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmAR, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_mp5clip, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_556x45mm, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_556x45mm_marksman, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_einar1, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_357, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_50ae, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_57x28mm, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_th_taurus, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_nails, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_buckshot, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_shells, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_308win, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_th_sniper, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_bolt, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_crossbow, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_battery, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_gaussclip, CArsenalAmmo )
LINK_ENTITY_TO_CLASS( ammo_chainsawfuel, CArsenalAmmo )
