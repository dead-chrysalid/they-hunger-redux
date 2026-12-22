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
#include "util.h"
#include "cbase.h"
#include "effects.h"
#include "weapons.h"
#include "explode.h"

#include "player.h"
#include "pm_shared.h"
#include "turret_shared.h"
#include "skill.h"

extern int gmsgTurret;
void EjectBrass( const Vector &vecOrigin, const Vector &vecVelocity, float rotation, int model, int soundtype );

// Mounted gun tuning (player-controlled func_tank): a heavy machine gun that
// hits hard, climbs and spreads under sustained fire, and overheats.
cvar_t turret_damage = { "turret_damage", "26", FCVAR_SERVER };
cvar_t turret_rate = { "turret_rate", "11", FCVAR_SERVER };          // rounds per second
cvar_t turret_heat_shots = { "turret_heat_shots", "48", FCVAR_SERVER }; // shots from cold to overheated
cvar_t turret_cool_rate = { "turret_cool_rate", "0.34", FCVAR_SERVER }; // heat lost per second at rest
cvar_t turret_spread = { "turret_spread", "0.008", FCVAR_SERVER };    // cone of the first shot
cvar_t turret_bloom = { "turret_bloom", "0.004", FCVAR_SERVER };      // added per shot
cvar_t turret_bloom_max = { "turret_bloom_max", "0.042", FCVAR_SERVER };
cvar_t turret_kick = { "turret_kick", "0.8", FCVAR_SERVER };          // view climb per shot, degrees

void Turret_RegisterCvars( void )
{
	CVAR_REGISTER( &turret_damage );
	CVAR_REGISTER( &turret_rate );
	CVAR_REGISTER( &turret_heat_shots );
	CVAR_REGISTER( &turret_cool_rate );
	CVAR_REGISTER( &turret_spread );
	CVAR_REGISTER( &turret_bloom );
	CVAR_REGISTER( &turret_bloom_max );
	CVAR_REGISTER( &turret_kick );
}

const float TURRET_OVERHEAT_RECOVER = 0.25f; // an overheated gun fires again below this heat
const float TURRET_COOL_DELAY = 0.2f;        // the barrel starts cooling this long after a shot
const float TURRET_BLOOM_DECAY = 0.12f;      // cone shrink per second when not firing

#define SF_TANK_ACTIVE			0x0001
#define SF_TANK_PLAYER			0x0002
#define SF_TANK_HUMANS			0x0004
#define SF_TANK_ALIENS			0x0008
#define SF_TANK_LINEOFSIGHT		0x0010
#define SF_TANK_CANCONTROL		0x0020
#define SF_TANK_SOUNDON			0x8000

enum TANKBULLET
{
	TANK_BULLET_NONE = 0,
	TANK_BULLET_9MM = 1,
	TANK_BULLET_MP5 = 2,
	TANK_BULLET_12MM = 3
};

//			Custom damage
//			env_laser (duration is 0.5 rate of fire)
//			rockets
//			explosion?

class CFuncTank : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void Think( void );
	void TrackTarget( void );

	virtual void Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker );
	virtual Vector UpdateTargetPosition( CBaseEntity *pTarget )
	{
		return pTarget->BodyTarget( pev->origin );
	}

	void StartRotSound( void );
	void StopRotSound( void );

	// Bmodels don't go across transitions
	virtual int ObjectCaps( void )
	{
		int caps = CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION;
		if( ( pev->spawnflags & SF_TANK_CANCONTROL ) && !m_pController )
			caps |= FCAP_IMPULSE_USE;
		return caps;
	}

	inline BOOL IsActive( void ) { return (pev->spawnflags & SF_TANK_ACTIVE)?TRUE:FALSE; }
	inline void TankActivate( void ) { pev->spawnflags |= SF_TANK_ACTIVE; pev->nextthink = pev->ltime + 0.1f; m_fireLast = 0; }
	inline void TankDeactivate( void ) { pev->spawnflags &= ~SF_TANK_ACTIVE; m_fireLast = 0; StopRotSound(); }
	inline BOOL CanFire( void ) { return (gpGlobals->time - m_lastSightTime) < m_persist; }
	BOOL InRange( float range );

	// Acquire a target.  pPlayer is a player in the PVS
	edict_t		*FindTarget( edict_t *pPlayer );

	void		TankTrace( const Vector &vecStart, const Vector &vecForward, const Vector &vecSpread, TraceResult &tr );

	Vector		BarrelPosition( void )
	{
		Vector forward, right, up;
		UTIL_MakeVectorsPrivate( pev->angles, forward, right, up );
		return pev->origin + (forward * m_barrelPos.x) + (right * m_barrelPos.y) + (up * m_barrelPos.z);
	}

	void		AdjustAnglesForBarrel( Vector &angles, float distance );

	virtual int	Save( CSave &save );
	virtual int	Restore( CRestore &restore );
	static	TYPEDESCRIPTION m_SaveData[];

	BOOL OnControls( entvars_t *pevTest );
	BOOL StartControl( CBasePlayer* pController );
	void StopControl( void );
	void ControllerPostFrame( void );
	virtual void StopFire( void ){}

	// mounted gun (SF_TANK_CANCONTROL): shown by a studio prop, fired from the gunner's eyes
	BOOL IsMountable( void ) { return ( pev->spawnflags & SF_TANK_CANCONTROL ) != 0; }
	CBaseEntity *DisplayEntity( void ) { return m_hProp != 0 ? (CBaseEntity *)m_hProp : this; }
	BOOL CanMount( void ) { return IsMountable() && !m_pController; }
	void SyncProp( void );
	void FireMounted( void );
	void ClampAim( Vector &angles );
	void SendMountState( BOOL force );
	void SendViewAnim( int anim );
	Vector GunnerEye( const Vector &aim ); // where the mounted view sits for this aim
	void FollowParent( void );              // a gun riding a train ("parent")
	BOOL HasParent( void ) { return m_iszParent != 0; }

protected:
	CBasePlayer* m_pController;
	float		m_flNextAttack;
	Vector		m_vecControllerUsePos;
	
	float		m_yawCenter;	// "Center" yaw
	float		m_yawRate;		// Max turn rate to track targets
	float		m_yawRange;		// Range of turning motion (one-sided: 30 is +/- 30 degress from center)
								// Zero is full rotation
	float		m_yawTolerance;	// Tolerance angle

	float		m_pitchCenter;	// "Center" pitch
	float		m_pitchRate;	// Max turn rate on pitch
	float		m_pitchRange;	// Range of pitch motion as above
	float		m_pitchTolerance;	// Tolerance angle

	float		m_fireLast;		// Last time I fired
	float		m_fireRate;		// How many rounds/second
	float		m_lastSightTime;// Last time I saw target
	float		m_persist;		// Persistence of firing (how long do I shoot when I can't see)
	float		m_minRange;		// Minimum range to aim/track
	float		m_maxRange;		// Max range to aim/track

	Vector		m_barrelPos;	// Length of the freakin barrel
	float		m_spriteScale;	// Scale of any sprites we shoot
	string_t	m_iszSpriteSmoke;
	string_t	m_iszSpriteFlash;
	TANKBULLET	m_bulletType;	// Bullet type
	int			m_iBulletDamage; // 0 means use Bullet type's default damage
	
	Vector		m_sightOrigin;	// Last sight of target
	int			m_spread;		// firing spread
	string_t	m_iszMaster;	// Master entity (game_team_master or multisource)

	EHANDLE		m_hProp;		// studio model shown in place of the brush (mountable guns)
	string_t	m_iszParent;	// train the gun rides on (mountedgun "parent")
	EHANDLE		m_hParent;
	BOOL		m_fParentLinked;
	Vector		m_vecLocalOrigin; // pivot in the parent's frame
	float		m_flLocalYaw;     // aim centre relative to the parent's yaw
	BOOL		m_fLocalGiven;    // "localorigin" / "localyaw" given: in the train model's own frame
	float		m_flHeat;		// 0 cold .. 1 overheated
	BOOL		m_fOverheated;
	float		m_flBloom;		// extra cone from sustained fire
	float		m_flLastShot;
	// not saved: rebuilt after a restore
	float		m_flLastFrame;
	BOOL		m_fMountSent;
	int			m_iSentFlags;
	int			m_iSentHeat;
	int			m_iSentSpread;
	float		m_flNextStateSend;
	int			m_iShell;
};

TYPEDESCRIPTION	CFuncTank::m_SaveData[] =
{
	DEFINE_FIELD( CFuncTank, m_yawCenter, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_yawRate, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_yawRange, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_yawTolerance, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_pitchCenter, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_pitchRate, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_pitchRange, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_pitchTolerance, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_fireLast, FIELD_TIME ),
	DEFINE_FIELD( CFuncTank, m_fireRate, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_lastSightTime, FIELD_TIME ),
	DEFINE_FIELD( CFuncTank, m_persist, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_minRange, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_maxRange, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_barrelPos, FIELD_VECTOR ),
	DEFINE_FIELD( CFuncTank, m_spriteScale, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_iszSpriteSmoke, FIELD_STRING ),
	DEFINE_FIELD( CFuncTank, m_iszSpriteFlash, FIELD_STRING ),
	DEFINE_FIELD( CFuncTank, m_bulletType, FIELD_INTEGER ),
	DEFINE_FIELD( CFuncTank, m_sightOrigin, FIELD_VECTOR ),
	DEFINE_FIELD( CFuncTank, m_spread, FIELD_INTEGER ),
	DEFINE_FIELD( CFuncTank, m_pController, FIELD_CLASSPTR ),
	DEFINE_FIELD( CFuncTank, m_vecControllerUsePos, FIELD_VECTOR ),
	DEFINE_FIELD( CFuncTank, m_flNextAttack, FIELD_TIME ),
	DEFINE_FIELD( CFuncTank, m_iBulletDamage, FIELD_INTEGER ),
	DEFINE_FIELD( CFuncTank, m_iszMaster, FIELD_STRING ),
	DEFINE_FIELD( CFuncTank, m_hProp, FIELD_EHANDLE ),
	DEFINE_FIELD( CFuncTank, m_iszParent, FIELD_STRING ),
	DEFINE_FIELD( CFuncTank, m_hParent, FIELD_EHANDLE ),
	DEFINE_FIELD( CFuncTank, m_fParentLinked, FIELD_BOOLEAN ),
	DEFINE_FIELD( CFuncTank, m_vecLocalOrigin, FIELD_VECTOR ),
	DEFINE_FIELD( CFuncTank, m_flLocalYaw, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_fLocalGiven, FIELD_BOOLEAN ),
	DEFINE_FIELD( CFuncTank, m_flHeat, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_fOverheated, FIELD_BOOLEAN ),
	DEFINE_FIELD( CFuncTank, m_flBloom, FIELD_FLOAT ),
	DEFINE_FIELD( CFuncTank, m_flLastShot, FIELD_TIME ),
};

IMPLEMENT_SAVERESTORE( CFuncTank, CBaseEntity )

static Vector gTankSpread[] =
{
	Vector( 0, 0, 0 ),		// perfect
	Vector( 0.025, 0.025, 0.025 ),	// small cone
	Vector( 0.05, 0.05, 0.05 ),  // medium cone
	Vector( 0.1, 0.1, 0.1 ),	// large cone
	Vector( 0.25, 0.25, 0.25 ),	// extra-large cone
};

#define MAX_FIRING_SPREADS ARRAYSIZE( gTankSpread )

// The world model of a mounted gun. The brush stays solid but hidden; this
// prop is what the player sees, outlines and uses (Use goes to the tank).
class CMountedGunProp : public CBaseEntity
{
public:
	void Spawn( void )
	{
		Precache();
		pev->movetype = MOVETYPE_NONE;
		pev->solid = SOLID_NOT;
		SET_MODEL( edict(), TURRET_WORLDMODEL );
	}
	void Precache( void ) { PRECACHE_MODEL( TURRET_WORLDMODEL ); }
	CFuncTank *Tank( void )
	{
		CBaseEntity *tank = FNullEnt( pev->owner ) ? NULL : CBaseEntity::Instance( pev->owner );
		return tank ? (CFuncTank *)tank : NULL;
	}
	int ObjectCaps( void )
	{
		CFuncTank *tank = Tank();
		int caps = CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION;
		if( tank && tank->CanMount() )
			caps |= FCAP_IMPULSE_USE;
		return caps;
	}
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
	{
		CFuncTank *tank = Tank();
		if( tank )
			tank->Use( pActivator, pCaller, useType, value );
	}
};

LINK_ENTITY_TO_CLASS( mountedgun_prop, CMountedGunProp )

// Vertical mounting shaft/pedestal under a static mountedgun (models/mountedgun_post.mdl).
class CMountedGunPost : public CBaseEntity
{
public:
	void Spawn( void )
	{
		Precache();
		pev->movetype = MOVETYPE_NONE;
		pev->solid = SOLID_NOT;
		SET_MODEL( edict(), "models/mountedgun_post.mdl" );
		UTIL_SetOrigin( pev, pev->origin );
	}
	void Precache( void ) { PRECACHE_MODEL( "models/mountedgun_post.mdl" ); }
};

LINK_ENTITY_TO_CLASS( mountedgun_post, CMountedGunPost )

void CFuncTank::Spawn( void )
{
	Precache();

	if( pev->model )
	{
		pev->movetype = MOVETYPE_PUSH;  // so it doesn't get pushed by anything
		pev->solid = SOLID_BSP;
		SET_MODEL( ENT( pev ), STRING( pev->model ) );
	}
	else
	{
		// a point gun (mountedgun): only the studio prop shows it
		pev->movetype = MOVETYPE_NONE;
		pev->solid = SOLID_NOT;
		UTIL_SetOrigin( pev, pev->origin );
	}

	m_yawCenter = pev->angles.y;
	m_pitchCenter = pev->angles.x;

	if( IsActive() )
		pev->nextthink = pev->ltime + 1.0f;

	m_sightOrigin = BarrelPosition(); // Point at the end of the barrel

	if( m_fireRate <= 0 )
		m_fireRate = 1;
	if( m_spread > (int)MAX_FIRING_SPREADS )
		m_spread = 0;

	pev->oldorigin = pev->origin;

	if( IsMountable() )
	{
		// the brush (a rocket launcher on they16) gives way to the machine gun model
		CBaseEntity *prop = CBaseEntity::Create( "mountedgun_prop", pev->origin, g_vecZero, edict() );
		if( prop )
		{
			m_hProp = prop;
			// interaction box around the middle of the barrel, clear of the mount
			// (a gun on a vehicle turns with it: a box all round the pivot)
			Vector forward;
			UTIL_MakeVectorsPrivate( Vector( 0, m_yawCenter, 0 ), forward, NULL, NULL );
			const Vector middle = HasParent() ? Vector( 0, 0, 4 ) : forward * 22.0f + Vector( 0, 0, 4 );
			const Vector half = HasParent() ? Vector( 34, 34, 8 ) : Vector( 22, 22, 7 );
			UTIL_SetSize( prop->pev, middle - half, middle + half );
			pev->effects |= EF_NODRAW;
			SyncProp();
		}
	}
	if( HasParent() )
		pev->nextthink = gpGlobals->time + 0.1f; // link once the train has spawned
}

void CFuncTank::SyncProp( void )
{
	CBaseEntity *prop = m_hProp;
	if( !prop )
		return;
	// studio models take pitch the other way round
	prop->pev->angles = Vector( -pev->angles.x, pev->angles.y, pev->angles.z );
	UTIL_SetOrigin( prop->pev, pev->origin );
	// the gunner's client hides it while mounted (it still needs the entity)
	prop->pev->effects &= ~EF_NODRAW;
}

void CFuncTank::Precache( void )
{
	if( m_iszSpriteSmoke )
		PRECACHE_MODEL( STRING( m_iszSpriteSmoke ) );

	if( m_iszSpriteFlash )
		PRECACHE_MODEL( STRING( m_iszSpriteFlash ) );

	if( pev->noise )
		PRECACHE_SOUND( STRING( pev->noise ) );

	if( IsMountable() )
	{
		PRECACHE_MODEL( TURRET_VIEWMODEL );
		UTIL_PrecacheOther( "mountedgun_prop" );
		m_iShell = PRECACHE_MODEL( "models/shell.mdl" );
		PRECACHE_SOUND( "weapons/m60/m60-1.wav" );
		PRECACHE_SOUND( "weapons/m60/m60_bolt.wav" );
		PRECACHE_SOUND( "weapons/m60/m60_coverdown.wav" );
		PRECACHE_SOUND( "weapons/m60/m60_chain.wav" );
		PRECACHE_SOUND( "ambience/steamburst1.wav" );
	}
}

void CFuncTank::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "yawrate" ) )
	{
		m_yawRate = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "yawrange" ) )
	{
		m_yawRange = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "yawtolerance" ) )
	{
		m_yawTolerance = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "pitchrange" ) )
	{
		m_pitchRange = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "pitchrate" ) )
	{
		m_pitchRate = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "pitchtolerance" ) )
	{
		m_pitchTolerance = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "firerate" ) )
	{
		m_fireRate = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "barrel" ) )
	{
		m_barrelPos.x = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "barrely" ) )
	{
		m_barrelPos.y = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "barrelz" ) )
	{
		m_barrelPos.z = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "spritescale" ) )
	{
		m_spriteScale = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "spritesmoke" ) )
	{
		m_iszSpriteSmoke = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "spriteflash" ) )
	{
		m_iszSpriteFlash = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "rotatesound" ) )
	{
		pev->noise = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "persistence" ) )
	{
		m_persist = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "bullet" ) )
	{
		m_bulletType = (TANKBULLET)atoi( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "bullet_damage" ) )
	{
		m_iBulletDamage = atoi( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq(pkvd->szKeyName, "firespread" ) )
	{
		m_spread = atoi( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "minRange" ) )
	{
		m_minRange = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "maxRange" ) )
	{
		m_maxRange = atof( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "localorigin" ) )
	{
		UTIL_StringToVector( (float *)m_vecLocalOrigin, pkvd->szValue );
		m_fLocalGiven = TRUE;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "localyaw" ) )
	{
		m_flLocalYaw = atof( pkvd->szValue );
		m_fLocalGiven = TRUE;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "parent" ) )
	{
		m_iszParent = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "master" ) )
	{
		m_iszMaster = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CBaseEntity::KeyValue( pkvd );
}

////////////// START NEW STUFF //////////////

//==================================================================================
// TANK CONTROLLING
BOOL CFuncTank::OnControls( entvars_t *pevTest )
{
	if( !( pev->spawnflags & SF_TANK_CANCONTROL ) )
		return FALSE;

	// a gun on a moving train carries its gunner along: only Use lets go
	if( HasParent() )
		return ( pevTest->origin - pev->origin ).Length() < 200.0f;

	if( ( m_vecControllerUsePos - pevTest->origin ).Length() < 30 )
		return TRUE;

	return FALSE;
}

BOOL CFuncTank::StartControl( CBasePlayer *pController )
{
	if( m_pController != NULL )
		return FALSE;

	// Team only or disabled?
	if( m_iszMaster )
	{
		if( !UTIL_IsMasterTriggered( m_iszMaster, pController ) )
			return FALSE;
	}

	m_pController = pController;
	m_pController->m_pTank = this;
	if( m_pController->m_pActiveItem )
		m_pController->m_pActiveItem->Holster();
	m_pController->pev->weaponmodel = 0;
	m_pController->pev->viewmodel = MAKE_STRING( TURRET_VIEWMODEL );
	m_pController->pev->iuser4 |= PM_PLAYER_MOUNTED;
	m_pController->pev->velocity = g_vecZero;
	SendViewAnim( TURRET_ANIM_DRAW );
	m_flNextAttack = gpGlobals->time + 0.3f;
	m_flLastFrame = gpGlobals->time;
	EMIT_SOUND_DYN( m_pController->edict(), CHAN_ITEM, "weapons/m60/m60_bolt.wav", 0.9f, ATTN_NORM, 0, 92 );

	m_pController->m_iHideHUD |= HIDEHUD_WEAPONS;
	m_vecControllerUsePos = m_pController->pev->origin;
	m_fMountSent = FALSE;
	SendMountState( TRUE );
	SyncProp();

	pev->nextthink = pev->ltime + 0.1f;

	return TRUE;
}

void CFuncTank::StopControl()
{
	StopFire();

	// TODO: bring back the controllers current weapon
	if( !m_pController )
		return;

	m_pController->pev->iuser4 &= ~PM_PLAYER_MOUNTED;
	m_pController->pev->viewmodel = 0;
	if( m_pController->m_pActiveItem )
		m_pController->m_pActiveItem->Deploy();
	EMIT_SOUND_DYN( m_pController->edict(), CHAN_ITEM, "weapons/m60/m60_coverdown.wav", 0.7f, ATTN_NORM, 0, 96 );

	m_pController->m_iHideHUD &= ~HIDEHUD_WEAPONS;

	pev->nextthink = 0;

	if( gmsgTurret )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgTurret, NULL, m_pController->pev );
			WRITE_BYTE( 0 );
			WRITE_BYTE( 0 );
			WRITE_BYTE( 0 );
			WRITE_SHORT( 0 );
			WRITE_BYTE( 0 );
			WRITE_CHAR( 0 );
			WRITE_CHAR( 0 );
			WRITE_LONG( 0 );
			WRITE_LONG( 0 );
			WRITE_LONG( 0 );
			WRITE_SHORT( 0 );
			WRITE_SHORT( 0 );
		MESSAGE_END();
	}

	// leave the gun pointing where it was aimed
	Vector aim = m_pController->pev->v_angle;
	ClampAim( aim );
	pev->angles.x = aim.x;
	pev->angles.y = aim.y;
	pev->avelocity = g_vecZero;
	m_pController->m_pTank = NULL;
	m_pController = NULL;
	SyncProp();
	if( HasParent() )
		pev->nextthink = gpGlobals->time + 0.01f;

	if( IsActive() )
		pev->nextthink = pev->ltime + 1.0f;
}

void CFuncTank::ClampAim( Vector &angles )
{
	// view pitch: positive looks down, as the brush's pitch
	const float yaw = m_yawCenter + UTIL_AngleDistance( angles.y, m_yawCenter );
	if( m_yawRange > 0.0f && m_yawRange < 180.0f )
		angles.y = Q_max( m_yawCenter - m_yawRange, Q_min( yaw, m_yawCenter + m_yawRange ));
	const float pitch = UTIL_AngleDistance( angles.x, 0.0f );
	const float range = m_pitchRange > 0.0f ? m_pitchRange : 45.0f;
	angles.x = Q_max( m_pitchCenter - range, Q_min( pitch, m_pitchCenter + Q_min( range, 50.0f )));
}

void CFuncTank::SendViewAnim( int anim )
{
	if( !m_pController )
		return;
	m_pController->pev->weaponanim = anim;
	MESSAGE_BEGIN( MSG_ONE, SVC_WEAPONANIM, NULL, m_pController->pev );
		WRITE_BYTE( anim );
		WRITE_BYTE( 0 );
	MESSAGE_END();
}

void CFuncTank::SendMountState( BOOL force )
{
	if( !m_pController || !gmsgTurret )
		return;
	const int flags = TURRET_FLAG_MOUNTED | ( m_fOverheated ? TURRET_FLAG_OVERHEATED : 0 );
	const int heat = Q_max( 0, Q_min( 255, (int)( m_flHeat * 255.0f + 0.5f )));
	const float spread = turret_spread.value + m_flBloom;
	const int spreadByte = Q_max( 0, Q_min( 255, (int)( spread * 1000.0f + 0.5f )));
	if( !force && m_fMountSent && flags == m_iSentFlags )
	{
		// heat and spread changes go out at most 20 times a second
		if( heat == m_iSentHeat && spreadByte == m_iSentSpread )
			return;
		if( gpGlobals->time < m_flNextStateSend )
			return;
	}
	const float range = m_pitchRange > 0.0f ? m_pitchRange : 45.0f;
	MESSAGE_BEGIN( MSG_ONE, gmsgTurret, NULL, m_pController->pev );
		WRITE_BYTE( flags );
		WRITE_BYTE( heat );
		WRITE_BYTE( spreadByte );
		WRITE_SHORT( (int)( UTIL_AngleMod( HasParent() && m_hParent != 0 ? m_flLocalYaw : m_yawCenter ) * 10.0f ));
		WRITE_BYTE( m_yawRange > 0.0f && m_yawRange < 180.0f ? (int)m_yawRange : 0 );
		WRITE_CHAR( (int)Q_min( 89.0f, range - m_pitchCenter ));
		WRITE_CHAR( (int)Q_min( 89.0f, Q_min( range, 50.0f ) + m_pitchCenter ));
		const Vector pivot = HasParent() && m_hParent != 0 ? m_vecLocalOrigin : pev->origin;
		WRITE_LONG( (int)( pivot.x * 8.0f ));
		WRITE_LONG( (int)( pivot.y * 8.0f ));
		WRITE_LONG( (int)( pivot.z * 8.0f ));
		WRITE_SHORT( HasParent() && m_hParent != 0 ? m_hParent->entindex() : 0 );
		WRITE_SHORT( m_hProp != 0 ? m_hProp->entindex() : 0 );
	MESSAGE_END();
	m_fMountSent = TRUE;
	m_iSentFlags = flags;
	m_iSentHeat = heat;
	m_iSentSpread = spreadByte;
	m_flNextStateSend = gpGlobals->time + 0.05f;
}

// The mounted view: the eye sits behind and above the pivot so the first-person
// gun lands exactly on the world one (the client builds the same point).
Vector CFuncTank::GunnerEye( const Vector &aim )
{
	Vector forward, right, up;
	UTIL_MakeVectorsPrivate( aim, forward, right, up );
	return pev->origin - forward * TURRET_VIEW_FORWARD + up * TURRET_VIEW_DOWN;
}

static Vector RotateByAngles( const Vector &angles, const Vector &local )
{
	Vector forward, right, up;
	UTIL_MakeVectorsPrivate( angles, forward, right, up );
	return forward * local.x - right * local.y + up * local.z;
}

void CFuncTank::FollowParent( void )
{
	if( !HasParent() )
		return;
	CBaseEntity *parent = m_hParent;
	if( !m_fParentLinked )
	{
		parent = UTIL_FindEntityByTargetname( NULL, STRING( m_iszParent ));
		if( !parent )
			return;
		m_hParent = parent;
		m_fParentLinked = TRUE;
		if( m_fLocalGiven )
		{
			// already in the train model's frame
		}
		else
		{
		// the placement is in the world as the map starts: keep it in the train's frame
		Vector forward, right, up;
		UTIL_MakeVectorsPrivate( parent->pev->angles, forward, right, up );
		const Vector d = pev->origin - parent->pev->origin;
		m_vecLocalOrigin = Vector( DotProduct( d, forward ), -DotProduct( d, right ), DotProduct( d, up ));
		m_flLocalYaw = UTIL_AngleDistance( m_yawCenter, parent->pev->angles.y );
		}
	}
	if( !parent )
	{
		// the train is gone (the they54 chopper crashes): so is the gun
		if( m_pController )
			StopControl();
		if( m_hProp != 0 )
			UTIL_Remove( m_hProp );
		m_hProp = NULL;
		UTIL_Remove( this );
		return;
	}
	UTIL_SetOrigin( pev, parent->pev->origin + RotateByAngles( parent->pev->angles, m_vecLocalOrigin ));
	m_yawCenter = UTIL_AngleMod( parent->pev->angles.y + m_flLocalYaw );
	if( !m_pController )
		pev->angles = Vector( 0, m_yawCenter, 0 );
}

// Called each frame by the player's PreThink while mounted
void CFuncTank::ControllerPostFrame( void )
{
	ASSERT( m_pController != NULL );

	// a restore drops the movement flag and the client's mount state
	m_pController->pev->iuser4 |= PM_PLAYER_MOUNTED;
	if( !m_pController->pev->viewmodel )
		m_pController->pev->viewmodel = MAKE_STRING( TURRET_VIEWMODEL );

	const float now = gpGlobals->time;
	const float dt = Q_max( 0.0f, Q_min( now - m_flLastFrame, 0.1f ));
	m_flLastFrame = now;

	if( now - m_flLastShot > TURRET_COOL_DELAY || m_fOverheated )
	{
		m_flHeat = Q_max( 0.0f, m_flHeat - turret_cool_rate.value * dt );
		m_flBloom = Q_max( 0.0f, m_flBloom - TURRET_BLOOM_DECAY * dt );
	}
	if( m_fOverheated && m_flHeat <= TURRET_OVERHEAT_RECOVER )
	{
		m_fOverheated = FALSE;
		EMIT_SOUND_DYN( m_pController->edict(), CHAN_ITEM, "weapons/m60/m60_bolt.wav", 0.8f, ATTN_NORM, 0, 100 );
	}

	// the gun follows the gunner's aim
	Vector aim = m_pController->pev->v_angle;
	ClampAim( aim );
	pev->angles.x = aim.x;
	pev->angles.y = aim.y;

	if( ( m_pController->pev->button & IN_ATTACK ) && now >= m_flNextAttack )
	{
		if( m_fOverheated )
		{
			if( m_pController->m_afButtonPressed & IN_ATTACK )
				EMIT_SOUND_DYN( m_pController->edict(), CHAN_ITEM, "weapons/dryfire_rifle.wav", 0.8f, ATTN_NORM, 0, 90 );
		}
		else
		{
			FireMounted();
			const float rate = Q_max( 1.0f, turret_rate.value );
			// keep the cadence steady across frames
			m_flNextAttack = Q_max( m_flNextAttack + 1.0f / rate, now - 0.5f / rate );
			if( m_flNextAttack < now )
				m_flNextAttack = now + 1.0f / rate;
		}
	}
	SendMountState( FALSE );
}

void CFuncTank::FireMounted( void )
{
	CBasePlayer *gunner = m_pController;
	Vector aim = gunner->pev->v_angle;
	ClampAim( aim );
	const Vector src = GunnerEye( aim );
	UTIL_MakeVectors( aim + gunner->pev->punchangle );
	const float spread = turret_spread.value + m_flBloom;
	gunner->FireBulletsPlayer( 1, src, gpGlobals->v_forward, Vector( spread, spread, spread ), 8192,
		BULLET_PLAYER_357, Q_max( 1.0f, turret_damage.value ), gunner->pev, RANDOM_LONG( 0, 0x7FFFFFFF ), 1 );

	gunner->pev->effects |= EF_MUZZLEFLASH;
	gunner->m_iWeaponVolume = LOUD_GUN_VOLUME;
	gunner->m_iWeaponFlash = BRIGHT_GUN_FLASH;
	SendViewAnim( TURRET_ANIM_FIRE );
	EMIT_SOUND_DYN( gunner->edict(), CHAN_WEAPON, "weapons/m60/m60-1.wav", 1.0f, ATTN_NORM, 0, 86 + RANDOM_LONG( 0, 8 ));
	if( RANDOM_LONG( 0, 3 ) == 0 )
		EMIT_SOUND_DYN( gunner->edict(), CHAN_STATIC, "weapons/m60/m60_chain.wav", 0.35f, ATTN_STATIC, 0, 95 + RANDOM_LONG( 0, 10 ));

	// a heavy gun shoves the view up and around; the climb is part of the aim
	const float kick = turret_kick.value;
	gunner->pev->punchangle.x -= RANDOM_FLOAT( kick * 0.75f, kick * 1.25f );
	gunner->pev->punchangle.y += RANDOM_FLOAT( -kick * 0.45f, kick * 0.45f );
	gunner->pev->punchangle.x = Q_max( gunner->pev->punchangle.x, -6.0f );
	UTIL_ScreenShake( src, 1.2f, 30.0f, 0.12f, 48.0f );

	// brass out of the right side
	const Vector shellOrigin = src + gpGlobals->v_forward * 22.0f + gpGlobals->v_right * 7.0f - gpGlobals->v_up * 12.0f;
	const Vector shellVelocity = gpGlobals->v_right * RANDOM_FLOAT( 70.0f, 110.0f ) +
		gpGlobals->v_up * RANDOM_FLOAT( 60.0f, 110.0f ) + gpGlobals->v_forward * RANDOM_FLOAT( -10.0f, 15.0f );
	if( m_iShell )
		EjectBrass( shellOrigin, shellVelocity, aim.y, m_iShell, TE_BOUNCE_SHELL );

	m_flLastShot = gpGlobals->time;
	m_flBloom = Q_min( turret_bloom_max.value, m_flBloom + turret_bloom.value );
	m_flHeat = Q_min( 1.0f, m_flHeat + 1.0f / Q_max( 1.0f, turret_heat_shots.value ));
	if( m_flHeat >= 1.0f )
	{
		m_fOverheated = TRUE;
		EMIT_SOUND_DYN( gunner->edict(), CHAN_ITEM, "ambience/steamburst1.wav", 0.7f, ATTN_NORM, 0, 110 );
		SendMountState( TRUE );
	}
}
////////////// END NEW STUFF //////////////

void CFuncTank::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	if( pev->spawnflags & SF_TANK_CANCONTROL )
	{
		// player controlled turret
		if( pActivator->Classify() != CLASS_PLAYER )
			return;

		if( value == 2 && useType == USE_SET )
		{
			ControllerPostFrame();
		}
		else if( !m_pController && useType != USE_OFF )
		{
			StartControl( (CBasePlayer*)pActivator );
		}
		else
		{
			StopControl();
		}
	}
	else
	{
		if( !ShouldToggle( useType, IsActive() ) )
			return;

		if( IsActive() )
			TankDeactivate();
		else
			TankActivate();
	}
}

edict_t *CFuncTank::FindTarget( edict_t *pPlayer )
{
	return pPlayer;
}

BOOL CFuncTank::InRange( float range )
{
	if( range < m_minRange )
		return FALSE;
	if( m_maxRange > 0 && range > m_maxRange )
		return FALSE;

	return TRUE;
}

void CFuncTank::Think( void )
{
	pev->avelocity = g_vecZero;
	FollowParent();
	if( pev->flags & FL_KILLME )
		return;
	TrackTarget();
	SyncProp();
	if( HasParent() )
		pev->nextthink = gpGlobals->time + 0.01f; // ride along every frame

	if( fabs( pev->avelocity.x ) > 1 || fabs( pev->avelocity.y ) > 1 )
		StartRotSound();
	else
		StopRotSound();
}

void CFuncTank::TrackTarget( void )
{
	TraceResult tr;
	edict_t *pPlayer = FIND_CLIENT_IN_PVS( edict() );
	BOOL updateTime = FALSE;
	Vector angles, direction, targetPosition, barrelEnd;
	edict_t *pTarget = NULL;

	// Get a position to aim for
	if( m_pController )
	{
		// the mounted gun is aimed directly (ControllerPostFrame)
		pev->nextthink = pev->ltime + 0.05f;
		return;
	}
	else
	{
		if( IsActive() )
			pev->nextthink = pev->ltime + 0.1f;
		else
			return;

		if( FNullEnt( pPlayer ) )
		{
			if( IsActive() )
				pev->nextthink = pev->ltime + 2.0f;	// Wait 2 secs
			return;
		}
		pTarget = FindTarget( pPlayer );
		if( !pTarget )
			return;

		// Calculate angle needed to aim at target
		barrelEnd = BarrelPosition();
		targetPosition = pTarget->v.origin + pTarget->v.view_ofs;
		float range = ( targetPosition - barrelEnd ).Length();

		if( !InRange( range ) )
			return;

		UTIL_TraceLine( barrelEnd, targetPosition, dont_ignore_monsters, edict(), &tr );

		if( tr.flFraction == 1.0f || tr.pHit == pTarget )
		{
			CBaseEntity *pInstance = CBaseEntity::Instance(pTarget);
			if( InRange( range ) && pInstance && pInstance->IsAlive() )
			{
				updateTime = TRUE;
				m_sightOrigin = UpdateTargetPosition( pInstance );
			}
		}

		// Track sight origin
		// !!! I'm not sure what i changed
		direction = m_sightOrigin - pev->origin;
		//direction = m_sightOrigin - barrelEnd;
		angles = UTIL_VecToAngles( direction );

		// Calculate the additional rotation to point the end of the barrel at the target (not the gun's center) 
		AdjustAnglesForBarrel( angles, direction.Length() );
	}

	angles.x = -angles.x;

	// Force the angles to be relative to the center position
	angles.y = m_yawCenter + UTIL_AngleDistance( angles.y, m_yawCenter );
	angles.x = m_pitchCenter + UTIL_AngleDistance( angles.x, m_pitchCenter );

	// Limit against range in y
	if( angles.y > m_yawCenter + m_yawRange )
	{
		angles.y = m_yawCenter + m_yawRange;
		updateTime = FALSE;	// Don't update if you saw the player, but out of range
	}
	else if( angles.y < ( m_yawCenter - m_yawRange ) )
	{
		angles.y = ( m_yawCenter - m_yawRange );
		updateTime = FALSE; // Don't update if you saw the player, but out of range
	}

	if( updateTime )
		m_lastSightTime = gpGlobals->time;

	// Move toward target at rate or less
	float distY = UTIL_AngleDistance( angles.y, pev->angles.y );
	pev->avelocity.y = distY * 10;
	if( pev->avelocity.y > m_yawRate )
		pev->avelocity.y = m_yawRate;
	else if( pev->avelocity.y < -m_yawRate )
		pev->avelocity.y = -m_yawRate;

	// Limit against range in x
	if( angles.x > m_pitchCenter + m_pitchRange )
		angles.x = m_pitchCenter + m_pitchRange;
	else if( angles.x < m_pitchCenter - m_pitchRange )
		angles.x = m_pitchCenter - m_pitchRange;

	// Move toward target at rate or less
	float distX = UTIL_AngleDistance( angles.x, pev->angles.x );
	pev->avelocity.x = distX  * 10;

	if( pev->avelocity.x > m_pitchRate )
		pev->avelocity.x = m_pitchRate;
	else if( pev->avelocity.x < -m_pitchRate )
		pev->avelocity.x = -m_pitchRate;

	if( m_pController )
		return;

	if( CanFire() && ( ( fabs( distX ) < m_pitchTolerance && fabs( distY ) < m_yawTolerance ) || ( pev->spawnflags & SF_TANK_LINEOFSIGHT ) ) )
	{
		BOOL fire = FALSE;
		Vector forward;
		UTIL_MakeVectorsPrivate( pev->angles, forward, NULL, NULL );

		if( pev->spawnflags & SF_TANK_LINEOFSIGHT )
		{
			float length = direction.Length();
			UTIL_TraceLine( barrelEnd, barrelEnd + forward * length, dont_ignore_monsters, edict(), &tr );
			if( tr.pHit == pTarget )
				fire = TRUE;
		}
		else
			fire = TRUE;

		if( fire )
		{
			Fire( BarrelPosition(), forward, pev );
		}
		else
			m_fireLast = 0;
	}
	else
		m_fireLast = 0;
}

// If barrel is offset, add in additional rotation
void CFuncTank::AdjustAnglesForBarrel( Vector &angles, float distance )
{
	float r2, d2;

	if( m_barrelPos.y != 0 || m_barrelPos.z != 0 )
	{
		distance -= m_barrelPos.z;
		d2 = distance * distance;
		if( m_barrelPos.y )
		{
			r2 = m_barrelPos.y * m_barrelPos.y;
			if( d2 > r2 )
				angles.y += ( 180.0f / M_PI_F ) * atan2( m_barrelPos.y, sqrt( d2 - r2 ) );
		}
		if( m_barrelPos.z )
		{
			r2 = m_barrelPos.z * m_barrelPos.z;
			if( d2 > r2 )
				angles.x += ( 180.0f / M_PI_F ) * atan2( -m_barrelPos.z, sqrt( d2 - r2 ) );
		}
	}
}

// Fire targets and spawn sprites
void CFuncTank::Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker )
{
	if( m_fireLast != 0 )
	{
		if( m_iszSpriteSmoke )
		{
			CSprite *pSprite = CSprite::SpriteCreate( STRING( m_iszSpriteSmoke ), barrelEnd, TRUE );
			pSprite->AnimateAndDie( RANDOM_FLOAT( 15.0f, 20.0f ) );
			pSprite->SetTransparency( kRenderTransAlpha, (int)pev->rendercolor.x, (int)pev->rendercolor.y, (int)pev->rendercolor.z, 255, kRenderFxNone );
			pSprite->pev->velocity.z = RANDOM_FLOAT( 40.0f, 80.0f );
			pSprite->SetScale( m_spriteScale );
		}
		if( m_iszSpriteFlash )
		{
			CSprite *pSprite = CSprite::SpriteCreate( STRING( m_iszSpriteFlash ), barrelEnd, TRUE );
			pSprite->AnimateAndDie( 60 );
			pSprite->SetTransparency( kRenderTransAdd, 255, 255, 255, 255, kRenderFxNoDissipation );
			pSprite->SetScale( m_spriteScale );

			// Hack Hack, make it stick around for at least 100 ms.
			pSprite->pev->nextthink += 0.1f;
		}
		SUB_UseTargets( this, USE_TOGGLE, 0 );
	}
	m_fireLast = gpGlobals->time;
}

void CFuncTank::TankTrace( const Vector &vecStart, const Vector &vecForward, const Vector &vecSpread, TraceResult &tr )
{
	// get circular gaussian spread
	float x, y, z;
	do
	{
		x = RANDOM_FLOAT( -0.5f, 0.5f ) + RANDOM_FLOAT( -0.5f, 0.5f );
		y = RANDOM_FLOAT( -0.5f, 0.5f ) + RANDOM_FLOAT( -0.5f, 0.5f );
		z = x * x + y * y;
	} while( z > 1 );
	Vector vecDir = vecForward +
		x * vecSpread.x * gpGlobals->v_right +
		y * vecSpread.y * gpGlobals->v_up;
	Vector vecEnd;

	vecEnd = vecStart + vecDir * 4096;
	UTIL_TraceLine( vecStart, vecEnd, dont_ignore_monsters, edict(), &tr );
}
	
void CFuncTank::StartRotSound( void )
{
	if( !pev->noise || ( pev->spawnflags & SF_TANK_SOUNDON ) )
		return;
	pev->spawnflags |= SF_TANK_SOUNDON;
	EMIT_SOUND( edict(), CHAN_STATIC, STRING( pev->noise ), 0.85, ATTN_NORM );
}

void CFuncTank::StopRotSound( void )
{
	if( pev->spawnflags & SF_TANK_SOUNDON )
		STOP_SOUND( edict(), CHAN_STATIC, STRING( pev->noise ) );
	pev->spawnflags &= ~SF_TANK_SOUNDON;
}

class CFuncTankGun : public CFuncTank
{
public:
	void Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker );
};

LINK_ENTITY_TO_CLASS( func_tank, CFuncTankGun )

// mountedgun: a player machine gun with no brush, placed by a map fix
// (mapfixes/<map>.txt); "parent" names a train it rides on.
class CMountedGun : public CFuncTankGun
{
public:
	void Spawn( void )
	{
		pev->spawnflags |= SF_TANK_CANCONTROL;
		pev->model = 0;
		if( !m_fireRate )
			m_fireRate = 10;
		if( !m_yawRange )
			m_yawRange = 75;
		if( !m_pitchRange )
			m_pitchRange = 50;
		if( !m_yawRate )
			m_yawRate = m_pitchRate = 600;
		CFuncTankGun::Spawn();
	}
};

LINK_ENTITY_TO_CLASS( mountedgun, CMountedGun )

void CFuncTankGun::Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker )
{
	int i;

	if( m_fireLast != 0 )
	{
		// FireBullets needs gpGlobals->v_up, etc.
		UTIL_MakeAimVectors( pev->angles );

		int bulletCount = (int)( ( gpGlobals->time - m_fireLast ) * m_fireRate );
		if( bulletCount > 0 )
		{
			for( i = 0; i < bulletCount; i++ )
			{
				// the shared bullet path: tracers, smoke trails and impacts like the player's guns
				int bulletType;
				float damage;
				switch( m_bulletType )
				{
				case TANK_BULLET_9MM:
					bulletType = BULLET_MONSTER_9MM;
					damage = gSkillData.monDmg9MM;
					break;
				case TANK_BULLET_MP5:
					bulletType = BULLET_MONSTER_MP5;
					damage = gSkillData.monDmgMP5;
					break;
				case TANK_BULLET_12MM:
					bulletType = BULLET_MONSTER_12MM;
					damage = gSkillData.monDmg12MM;
					break;
				default:
				case TANK_BULLET_NONE:
					bulletType = BULLET_NONE;
					damage = 0.0f;
					break;
				}
				if( bulletType == BULLET_NONE )
					continue;
				if( m_iBulletDamage )
					damage = (float)m_iBulletDamage;
				FireBulletsPlayer( 1, barrelEnd, forward, gTankSpread[m_spread], 4096, bulletType,
					Q_max( 1.0f, damage ), pevAttacker, RANDOM_LONG( 0, 0x7FFFFFFF ), 1 );
			}
			CFuncTank::Fire( barrelEnd, forward, pevAttacker );
		}
	}
	else
		CFuncTank::Fire( barrelEnd, forward, pevAttacker );
}

class CFuncTankLaser : public CFuncTank
{
public:
	void Activate( void );
	void KeyValue( KeyValueData *pkvd );
	void Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker );
	void Think( void );
	CLaser *GetLaser( void );

	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
	virtual void StopFire( void );

private:
	CLaser *m_pLaser;
	float m_laserTime;
};

LINK_ENTITY_TO_CLASS( func_tanklaser, CFuncTankLaser )

TYPEDESCRIPTION	CFuncTankLaser::m_SaveData[] =
{
	DEFINE_FIELD( CFuncTankLaser, m_pLaser, FIELD_CLASSPTR ),
	DEFINE_FIELD( CFuncTankLaser, m_laserTime, FIELD_TIME ),
};

IMPLEMENT_SAVERESTORE( CFuncTankLaser, CFuncTank )

void CFuncTankLaser::Activate( void )
{
	if( !GetLaser() )
	{
		UTIL_Remove( this );
		ALERT( at_error, "Laser tank with no env_laser!\n" );
	}
	else
	{
		m_pLaser->TurnOff();
	}
}

void CFuncTankLaser::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "laserentity" ) )
	{
		pev->message = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CFuncTank::KeyValue( pkvd );
}

CLaser *CFuncTankLaser::GetLaser( void )
{
	if( m_pLaser )
		return m_pLaser;

	edict_t	*pentLaser;

	pentLaser = FIND_ENTITY_BY_TARGETNAME( NULL, STRING( pev->message ) );
	while( !FNullEnt( pentLaser ) )
	{
		// Found the landmark
		if( FClassnameIs( pentLaser, "env_laser" ) )
		{
			m_pLaser = (CLaser *)CBaseEntity::Instance( pentLaser );
			break;
		}
		else
			pentLaser = FIND_ENTITY_BY_TARGETNAME( pentLaser, STRING( pev->message ) );
	}

	return m_pLaser;
}

void CFuncTankLaser::Think( void )
{
	if( m_pLaser && (gpGlobals->time > m_laserTime) )
		m_pLaser->TurnOff();

	CFuncTank::Think();
}

void CFuncTankLaser::Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker )
{
	int i;
	TraceResult tr;

	if( m_fireLast != 0 && GetLaser() )
	{
		// TankTrace needs gpGlobals->v_up, etc.
		UTIL_MakeAimVectors( pev->angles );

		int bulletCount = (int)( ( gpGlobals->time - m_fireLast ) * m_fireRate );
		if( bulletCount )
		{
			for( i = 0; i < bulletCount; i++ )
			{
				m_pLaser->pev->origin = barrelEnd;
				TankTrace( barrelEnd, forward, gTankSpread[m_spread], tr );

				m_laserTime = gpGlobals->time;
				m_pLaser->TurnOn();
				m_pLaser->pev->dmgtime = gpGlobals->time - 1.0f;
				m_pLaser->FireAtPoint( tr );
				m_pLaser->pev->nextthink = 0;
			}
			CFuncTank::Fire( barrelEnd, forward, pev );
		}
	}
	else
	{
		CFuncTank::Fire( barrelEnd, forward, pev );
	}
}

void CFuncTankLaser::StopFire( void )
{
	if( m_pLaser )
		m_pLaser->TurnOff();
}

class CFuncTankRocket : public CFuncTank
{
public:
	void Precache( void );
	void Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker );
};

LINK_ENTITY_TO_CLASS( func_tankrocket, CFuncTankRocket )

void CFuncTankRocket::Precache( void )
{
	UTIL_PrecacheOther( "rpg_rocket" );
	CFuncTank::Precache();
}

void CFuncTankRocket::Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker )
{
	int i;

	if( m_fireLast != 0 )
	{
		int bulletCount = (int)( ( gpGlobals->time - m_fireLast ) * m_fireRate );
		if( bulletCount > 0 )
		{
			for( i = 0; i < bulletCount; i++ )
			{
				CBaseEntity::Create( "rpg_rocket", barrelEnd, pev->angles, edict() );
			}
			CFuncTank::Fire( barrelEnd, forward, pev );
		}
	}
	else
		CFuncTank::Fire( barrelEnd, forward, pev );
}

class CFuncTankMortar : public CFuncTank
{
public:
	void KeyValue( KeyValueData *pkvd );
	void Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker );
};

LINK_ENTITY_TO_CLASS( func_tankmortar, CFuncTankMortar )

void CFuncTankMortar::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "iMagnitude" ) )
	{
		pev->impulse = atoi( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CFuncTank::KeyValue( pkvd );
}

void CFuncTankMortar::Fire( const Vector &barrelEnd, const Vector &forward, entvars_t *pevAttacker )
{
	if( m_fireLast != 0 )
	{
		int bulletCount = (int)( ( gpGlobals->time - m_fireLast ) * m_fireRate );
		// Only create 1 explosion
		if( bulletCount > 0 )
		{
			TraceResult tr;

			// TankTrace needs gpGlobals->v_up, etc.
			UTIL_MakeAimVectors( pev->angles );

			TankTrace( barrelEnd, forward, gTankSpread[m_spread], tr );

			ExplosionCreate( tr.vecEndPos, pev->angles, edict(), pev->impulse, TRUE );

			CFuncTank::Fire( barrelEnd, forward, pev );
		}
	}
	else
		CFuncTank::Fire( barrelEnd, forward, pev );
}

//============================================================================
// FUNC TANK CONTROLS
//============================================================================
class CFuncTankControls : public CBaseEntity
{
public:
	virtual int ObjectCaps( void );
	virtual CBaseEntity *InteractionProxy( CBasePlayer *pPlayer );
	void Spawn( void );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void Think( void );

	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	CFuncTank *m_pTank;
};

LINK_ENTITY_TO_CLASS( func_tankcontrols, CFuncTankControls )

TYPEDESCRIPTION	CFuncTankControls::m_SaveData[] =
{
	DEFINE_FIELD( CFuncTankControls, m_pTank, FIELD_CLASSPTR ),
};

IMPLEMENT_SAVERESTORE( CFuncTankControls, CBaseEntity )

int CFuncTankControls::ObjectCaps( void ) 
{ 
	return ( CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | FCAP_IMPULSE_USE; 
}

CBaseEntity *CFuncTankControls::InteractionProxy( CBasePlayer *pPlayer )
{
	(void)pPlayer;
	return m_pTank ? m_pTank->DisplayEntity() : NULL;
}

void CFuncTankControls::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	// pass the Use command onto the controls
	if( m_pTank )
		m_pTank->Use( pActivator, pCaller, useType, value );

	ASSERT( m_pTank != NULL );	// if this fails,  most likely means save/restore hasn't worked properly
}

void CFuncTankControls::Think( void )
{
	edict_t *pTarget = NULL;

	do
	{
		pTarget = FIND_ENTITY_BY_TARGETNAME( pTarget, STRING( pev->target ) );
	} while( !FNullEnt( pTarget ) && strncmp( STRING( pTarget->v.classname ), "func_tank", 9 ) );

	if( FNullEnt( pTarget ) )
	{
		ALERT( at_console, "No tank %s\n", STRING( pev->target ) );
		return;
	}

	m_pTank = (CFuncTank*)Instance( pTarget );
}

void CFuncTankControls::Spawn( void )
{
	pev->solid = SOLID_TRIGGER;
	pev->movetype = MOVETYPE_NONE;
	pev->effects |= EF_NODRAW;
	SET_MODEL( ENT( pev ), STRING( pev->model ) );

	UTIL_SetSize( pev, pev->mins, pev->maxs );
	UTIL_SetOrigin( pev, pev->origin );

	pev->nextthink = gpGlobals->time + 0.3f;	// After all the func_tank's have spawned

	CBaseEntity::Spawn();
}
