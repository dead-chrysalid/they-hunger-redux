/*
th_enemies.cpp - the enemies built on modern skeletal models

CModernMonster holds what they share: gore, flinches played as an overlay
layer, staggering, head tracking, wide melee strikes and voices. The four
enemies only describe how they move and fight. Timing lives in the models:
animation events (MOB_AE_*) say when a blow lands or a foot touches down.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "schedule.h"
#include "studio.h"
#include "skel.h"
#include "animation.h"
#include "player.h"
#include "weapons.h"
#include "decals.h"
#include "gamerules.h"
#include "game.h"
#include "dismemberment.h"
#include "th_enemies.h"
#include "model_viewer.h"
#include "swamp.h"
#include "../game_shared/hud_effects_shared.h"

#define MODEL_DIR	"models/characters/enemies/"

// animation events, see `events` in tools/mobs
#define MOB_AE_HIT1		1	// blow from the right (executioner: sweep, mosquito: spit)
#define MOB_AE_HIT2		2	// blow from the left (executioner: backswing)
#define MOB_AE_SWING		3	// the swing starts
#define MOB_AE_HEAVY		4	// slam or chop lands (dog: takes off)
#define MOB_AE_VOICE		5
#define MOB_AE_THUD		6	// body hits the floor
#define MOB_AE_BREATH		7	// one heavy breath per stride
#define MOB_AE_SCREAM		8	// battle cry before a charge
#define MOB_AE_STEP_FATTY	2010
#define MOB_AE_STEP_EXECUTIONER	2011
#define MOB_AE_STEP_DOG	2012

#define VOICE_MAX	5

struct MobVoice
{
	const char *idle[VOICE_MAX], *alert[VOICE_MAX], *attack[VOICE_MAX], *pain[VOICE_MAX], *die[VOICE_MAX];
	int	pitch;
};

static const char *g_fleshSounds[] = { "debris/dismemberment/flesh1.wav", "debris/dismemberment/flesh3.wav", "debris/dismemberment/flesh6.wav" };
static const char *g_fistSounds[] = { "zombie/claw_strike1.wav", "zombie/claw_strike2.wav", "zombie/claw_strike3.wav" };
static const char *g_missSounds[] = { "zombie/claw_miss1.wav", "zombie/claw_miss2.wav" };
static const char *g_stepSounds[] = { "player/pl_dirt1.wav", "player/pl_dirt2.wav", "player/pl_dirt3.wav", "player/pl_dirt4.wav" };
static const char *g_thudSounds[] = { "common/bodydrop3.wav", "common/bodydrop4.wav" };
static const char *g_axeSounds[] = { "executioner/axe_swing1.wav", "executioner/axe_swing2.wav" };
static const char *g_biteSounds[] = { "houndeye/rex_bite1.wav", "houndeye/rex_bite2.wav", "houndeye/rex_bite3.wav" };
static const char *g_chargeSounds[] = { "fatty/charge1.wav", "fatty/charge2.wav" };
static const char *g_breathSounds[] = { "mutantdog/breath1.wav", "mutantdog/breath2.wav", "mutantdog/breath3.wav", "mutantdog/breath4.wav" };

#define RAM_SOUND		"fatty/ram.wav"
#define CRASH_SOUND		"fatty/crash.wav"
#define AXE_GROUND_SOUND	"weapons/valvebat/tomahawk_wall.wav"
#define WINGS_SOUND		"mosquito/wings_loop.wav"
#define SPIT_SOUND		"bullchicken/bc_attack2.wav"
#define SPIT_HIT_SOUND	"bullchicken/bc_spithit1.wav"
#define SPIT_SPRITE		"sprites/redbspit.spr"
#define AXE_MODEL		MODEL_DIR "executioner_axe.glb"
#define AXE_WEAPON		"weapon_pyramidaxe"

static inline float Clamp( float low, float value, float high )
{
	return value < low ? low : value > high ? high : value;
}

static const char *PickSound( const char *const *list )
{
	int count = 0;
	while( count < VOICE_MAX && list[count] ) ++count;
	return count ? list[RANDOM_LONG( 0, count - 1 )] : NULL;
}

//=========================================================
// CModernMonster
//=========================================================
class CModernMonster : public CBaseMonster
{
public:
	virtual const char *ModelName( void ) = 0;
	virtual const MobVoice &Voice( void ) = 0;
	virtual float StaggerDamage( void ) { return 60.0f; }	// this much in a short time breaks its attack
	virtual BOOL CanStagger( void ) { return TRUE; }
	virtual void Provoke( void ) {}	// debug: use the special attack at the next chance

	void Precache( void );
	void SpawnModel( float health );
	int Classify( void ) { return CLASS_ALIEN_MONSTER; }
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	void MonsterThink( void );
	void RunAI( void );
	int IgnoreConditions( void );
	Schedule_t *GetSchedule( void );
	Schedule_t *GetScheduleOfType( int Type );
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	BOOL CheckRangeAttack1( float, float ) { return FALSE; }
	BOOL CheckRangeAttack2( float, float ) { return FALSE; }

	void TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType );
	int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
	void Killed( entvars_t *pevAttacker, int iGib );

	void Speak( const char *const *list, float volume = 1.0f );
	void IdleSound( void ) { Speak( Voice().idle, 0.8f ); }
	void AlertSound( void ) { Speak( Voice().alert ); }
	void PainSound( void ) { Speak( Voice().pain ); }
	void DeathSound( void ) { Speak( Voice().die ); }
	void PlayRandom( int channel, const char *const *list, int count, float volume, int pitch );
	void Step( float volume, int pitch, float shake );

	// Hurts everything within reach and minDot of the facing direction. push is relative to
	// the facing (x forward, y left, z up), punch goes to a player's view. Returns the hits.
	int Strike( float reach, float minDot, float damage, int damageType, const Vector &punch, const Vector &push );

	void ShowSequence( int sequence );	// debug: loop one sequence, no AI. -1 ends it

	CUSTOM_SCHEDULES;

protected:
	void TrackEnemy( void );

	float	m_flNextFlinch;
	float	m_flNextPainSound;
	float	m_flStagger;	// recent damage, bleeds off
	float	m_flNextStagger;
	BOOL	m_fStaggerDue;
	BOOL	m_fAlerted;
	float	m_flHeadYaw, m_flHeadPitch;
	int	m_iShowSequence;	// sequence + 1
	BOOL	m_fPartsTrace;
	Vector	m_vecPartsDirection;
};

TYPEDESCRIPTION CModernMonster::m_SaveData[] =
{
	DEFINE_FIELD( CModernMonster, m_flNextFlinch, FIELD_TIME ),
	DEFINE_FIELD( CModernMonster, m_flNextPainSound, FIELD_TIME ),
	DEFINE_FIELD( CModernMonster, m_flStagger, FIELD_FLOAT ),
	DEFINE_FIELD( CModernMonster, m_flNextStagger, FIELD_TIME ),
	DEFINE_FIELD( CModernMonster, m_fStaggerDue, FIELD_BOOLEAN ),
	DEFINE_FIELD( CModernMonster, m_fAlerted, FIELD_BOOLEAN ),
	DEFINE_FIELD( CModernMonster, m_flHeadYaw, FIELD_FLOAT ),
	DEFINE_FIELD( CModernMonster, m_flHeadPitch, FIELD_FLOAT ),
	DEFINE_FIELD( CModernMonster, m_iShowSequence, FIELD_INTEGER ),
};

int CModernMonster::Save( CSave &save )
{
	return CBaseMonster::Save( save ) && save.WriteFields( "CModernMonster", this, m_SaveData, ARRAYSIZE( m_SaveData ));
}

int CModernMonster::Restore( CRestore &restore )
{
	m_fPartsTrace = FALSE;
	return CBaseMonster::Restore( restore ) && restore.ReadFields( "CModernMonster", this, m_SaveData, ARRAYSIZE( m_SaveData ));
}

static Task_t tlModernStagger[] =
{
	{ TASK_STOP_MOVING, 0.0f },
	{ TASK_PLAY_SEQUENCE, (float)ACT_BIG_FLINCH },
};

static Schedule_t slModernStagger[] =
{
	{ tlModernStagger, ARRAYSIZE( tlModernStagger ), 0, 0, "Modern Stagger" },
};

static Task_t tlModernAlert[] =
{
	{ TASK_STOP_MOVING, 0.0f },
	{ TASK_FACE_ENEMY, 0.0f },
	{ TASK_PLAY_SEQUENCE_FACE_ENEMY, (float)ACT_THREAT_DISPLAY },
};

static Schedule_t slModernAlert[] =
{
	{ tlModernAlert, ARRAYSIZE( tlModernAlert ), bits_COND_CAN_MELEE_ATTACK1 | bits_COND_CAN_MELEE_ATTACK2 | bits_COND_ENEMY_DEAD | bits_COND_HEAVY_DAMAGE, 0, "Modern Alert" },
};

DEFINE_CUSTOM_SCHEDULES( CModernMonster )
{
	slModernStagger,
	slModernAlert,
};

IMPLEMENT_CUSTOM_SCHEDULES( CModernMonster, CBaseMonster )

static void PrecacheVoice( const char *const *list )
{
	for( int i = 0; i < VOICE_MAX && list[i]; ++i )
		PRECACHE_SOUND( (char *)list[i] );
}

void CModernMonster::Precache( void )
{
	const MobVoice &voice = Voice();

	pev->model = MAKE_STRING( ModelName() );
	PRECACHE_MODEL( (char *)ModelName() );
	DismembermentPrecache( ModelName() );
	PrecacheVoice( voice.idle );
	PrecacheVoice( voice.alert );
	PrecacheVoice( voice.attack );
	PrecacheVoice( voice.pain );
	PrecacheVoice( voice.die );
	PRECACHE_SOUND_ARRAY( g_missSounds );
	PRECACHE_SOUND_ARRAY( g_fistSounds );
	PRECACHE_SOUND_ARRAY( g_fleshSounds );
	PRECACHE_SOUND_ARRAY( g_stepSounds );
	PRECACHE_SOUND_ARRAY( g_thudSounds );
}

// hull, eyes and hitboxes come from the model
void CModernMonster::SpawnModel( float health )
{
	Precache();
	SET_MODEL( ENT( pev ), ModelName() );

	const studiohdr_t *header = (const studiohdr_t *)GET_MODEL_PTR( edict() );
	if( header )
	{
		UTIL_SetSize( pev, Vector( header->min[0], header->min[1], header->min[2] ), Vector( header->max[0], header->max[1], header->max[2] ));
		pev->view_ofs = Vector( header->eyeposition[0], header->eyeposition[1], header->eyeposition[2] );
	}
	else UTIL_SetSize( pev, VEC_HUMAN_HULL_MIN, VEC_HUMAN_HULL_MAX );

	pev->solid = SOLID_SLIDEBOX;
	pev->movetype = MOVETYPE_STEP;
	pev->effects = 0;
	m_bloodColor = BLOOD_COLOR_RED;
	if( !pev->health ) pev->health = health;
	m_flFieldOfView = 0.2f;
	m_MonsterState = MONSTERSTATE_NONE;
	m_afCapability = bits_CAP_DOORS_GROUP;
	const Vector eyes = pev->view_ofs;
	MonsterInit();
	pev->view_ofs = eyes;
	InitBoneControllers();
}

void CModernMonster::PlayRandom( int channel, const char *const *list, int count, float volume, int pitch )
{
	EMIT_SOUND_DYN( edict(), channel, list[RANDOM_LONG( 0, count - 1 )], volume, ATTN_NORM, 0, pitch + RANDOM_LONG( -5, 5 ));
}

void CModernMonster::Speak( const char *const *list, float volume )
{
	const char *sound = PickSound( list );
	if( sound )
		EMIT_SOUND_DYN( edict(), CHAN_VOICE, sound, volume, ATTN_NORM, 0, Voice().pitch + RANDOM_LONG( -4, 4 ));
}

void CModernMonster::Step( float volume, int pitch, float shake )
{
	if( !FBitSet( pev->flags, FL_ONGROUND )) return;
	PlayRandom( CHAN_BODY, g_stepSounds, ARRAYSIZE( g_stepSounds ), volume, pitch );
	if( shake > 0.0f ) UTIL_ScreenShake( pev->origin, shake, 40.0f, 0.35f, 260.0f );
}

int CModernMonster::Strike( float reach, float minDot, float damage, int damageType, const Vector &punch, const Vector &push )
{
	Vector forward, right, up;
	UTIL_MakeVectorsPrivate( Vector( 0, pev->angles.y, 0 ), forward, right, up );
	const Vector center = Center();
	const Vector shove = forward * push.x - right * push.y + up * push.z;
	int hits = 0;

	CBaseEntity *victim = NULL;
	while(( victim = UTIL_FindEntityInSphere( victim, center, reach + 64.0f )) != NULL )
	{
		if( victim == this || victim->pev->takedamage == DAMAGE_NO || !FBitSet( victim->pev->flags, FL_CLIENT | FL_MONSTER ) || !victim->IsAlive( ))
			continue;
		if( victim != (CBaseEntity *)m_hEnemy && IRelationship( victim ) < R_DL )
			continue;
		Vector to = victim->pev->origin - pev->origin;
		to.z = 0.0f;
		const float distance = to.Length();
		if( distance - victim->pev->size.x * 0.5f > reach ) continue;
		if( victim->pev->absmin.z > pev->absmax.z + 24.0f || victim->pev->absmax.z < pev->absmin.z - 24.0f ) continue;
		if( distance > 1.0f && DotProduct( to / distance, forward ) < minDot ) continue;

		TraceResult tr;
		UTIL_TraceLine( center, victim->Center(), ignore_monsters, edict(), &tr );
		if( tr.flFraction < 1.0f ) continue;

		if( victim->IsPlayer( ))
			victim->pev->punchangle = punch;
		victim->pev->velocity = victim->pev->velocity + shove;
		if( push.z > 0.0f ) ClearBits( victim->pev->flags, FL_ONGROUND );
		SpawnBlood( victim->Center() - forward * 8.0f, victim->BloodColor(), damage );
		victim->TakeDamage( pev, pev, damage, damageType );
		++hits;
	}
	if( hits ) return hits;

	// doors, crates and other things in the way
	TraceResult tr;
	UTIL_TraceHull( center, center + forward * reach, dont_ignore_monsters, head_hull, edict(), &tr );
	CBaseEntity *thing = tr.flFraction < 1.0f ? CBaseEntity::Instance( tr.pHit ) : NULL;
	if( thing && thing->pev->takedamage != DAMAGE_NO && !FBitSet( thing->pev->flags, FL_CLIENT | FL_MONSTER ))
	{
		thing->TakeDamage( pev, pev, damage, damageType );
		return 1;
	}
	return 0;
}

void CModernMonster::HandleAnimEvent( MonsterEvent_t *pEvent )
{
	switch( pEvent->event )
	{
	case MOB_AE_SWING:
		if( RANDOM_LONG( 0, 2 )) Speak( Voice().attack );
		break;
	case MOB_AE_VOICE:
		AlertSound();
		break;
	case MOB_AE_THUD:
		PlayRandom( CHAN_BODY, g_thudSounds, ARRAYSIZE( g_thudSounds ), 1.0f, 85 );
		break;
	default:
		CBaseMonster::HandleAnimEvent( pEvent );
		break;
	}
}

//=========================================================
// AI
//=========================================================
int CModernMonster::IgnoreConditions( void )
{
	int ignore = CBaseMonster::IgnoreConditions();
	// flinches are a layer over whatever it is doing, they do not interrupt a fight
	if( m_MonsterState == MONSTERSTATE_COMBAT )
		ignore |= bits_COND_LIGHT_DAMAGE | bits_COND_HEAVY_DAMAGE;
	return ignore;
}

Schedule_t *CModernMonster::GetSchedule( void )
{
	if( m_MonsterState == MONSTERSTATE_COMBAT && !m_fAlerted && HasConditions( bits_COND_NEW_ENEMY ) && !HasConditions( bits_COND_ENEMY_DEAD ) && m_hEnemy != 0 )
	{
		// the first time it sees somebody, if there is time for it
		m_fAlerted = TRUE;
		if(( m_hEnemy->pev->origin - pev->origin ).Length() > 200.0f && LookupActivity( ACT_THREAT_DISPLAY ) != ACTIVITY_NOT_AVAILABLE )
			return slModernAlert;
	}
	return CBaseMonster::GetSchedule();
}

Schedule_t *CModernMonster::GetScheduleOfType( int Type )
{
	// hit by someone it can't see: turn and look for them, these don't hide
	if( Type == SCHED_TAKE_COVER_FROM_ORIGIN )
		Type = SCHED_ALERT_FACE;
	return CBaseMonster::GetScheduleOfType( Type );
}

void CModernMonster::RunAI( void )
{
	if( m_fStaggerDue )
	{
		m_fStaggerDue = FALSE;
		if( IsAlive() && m_MonsterState != MONSTERSTATE_SCRIPT && CanStagger( ))
		{
			ClearLayer();
			ChangeSchedule( slModernStagger );
		}
	}
	CBaseMonster::RunAI();
	m_flStagger = Q_max( 0.0f, m_flStagger - StaggerDamage() * 0.05f );
	TrackEnemy();
}

// the head follows the enemy as far as the neck allows
void CModernMonster::TrackEnemy( void )
{
	float yaw = 0.0f, pitch = 0.0f;

	if( IsAlive() && m_hEnemy != 0 && m_Activity != ACT_MELEE_ATTACK1 && m_Activity != ACT_MELEE_ATTACK2 && m_Activity != ACT_RANGE_ATTACK1 )
	{
		const Vector look = UTIL_VecToAngles( m_hEnemy->EyePosition() - EyePosition( ));
		yaw = UTIL_AngleDiff( look.y, pev->angles.y );
		pitch = -UTIL_AngleDiff( look.x, 0.0f );
		if( fabs( yaw ) > 100.0f ) yaw = pitch = 0.0f;
	}
	m_flHeadYaw = UTIL_Approach( yaw, m_flHeadYaw, 14.0f );
	m_flHeadPitch = UTIL_Approach( pitch, m_flHeadPitch, 9.0f );
	SetBoneController( 0, m_flHeadYaw );
	SetBoneController( 1, m_flHeadPitch );
}

void CModernMonster::ShowSequence( int sequence )
{
	m_iShowSequence = sequence + 1;
	if( m_iShowSequence )
	{
		pev->sequence = sequence;
		pev->frame = 0;
		ResetSequenceInfo();
		pev->velocity = g_vecZero;
	}
	else
	{
		m_Activity = ACT_RESET;
		m_IdealActivity = ACT_IDLE;
	}
}

void CModernMonster::MonsterThink( void )
{
	if( !m_iShowSequence || !IsAlive( ))
	{
		CBaseMonster::MonsterThink();
		return;
	}
	pev->nextthink = gpGlobals->time + 0.1f;
	StudioFrameAdvance();
	if( m_fSequenceFinished && !m_fSequenceLoops && gpGlobals->time - m_flLastEventCheck > 0.8f )
	{
		pev->frame = 0;
		ResetSequenceInfo();
	}
	else if( !m_fSequenceFinished ) m_flLastEventCheck = gpGlobals->time;
}

//=========================================================
// damage and gore
//=========================================================
void CModernMonster::TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType )
{
	if( DismembermentHasParts( pev ) && !g_pGameRules->IsMultiplayer( ))
	{
		const BOOL allowed = DismembermentDamageAllowed( pevAttacker, bitsDamageType );
		if( m_fRagdoll && flDamage > 0 && allowed )
			DismembermentDetach( this, ptr->iHitgroup, vecDir );
		if( DismembermentMissing( this, ptr->iHitgroup ))
			ptr->iHitgroup = HITGROUP_GENERIC;
		if( IsAlive( ))
		{
			m_fPartsTrace = allowed;
			m_vecPartsDirection = vecDir;
		}
	}
	CBaseMonster::TraceAttack( pevAttacker, flDamage, vecDir, ptr, bitsDamageType );
}

int CModernMonster::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	const BOOL wasAlive = IsAlive();

	m_fPartsTrace = m_fPartsTrace && DismembermentDamageAllowed( pevAttacker, bitsDamageType );
	const int result = CBaseMonster::TakeDamage( pevInflictor, pevAttacker, flDamage, bitsDamageType );
	m_fPartsTrace = FALSE;
	if( !wasAlive || !IsAlive() || flDamage <= 0.0f )
		return result;

	if( gpGlobals->time >= m_flNextPainSound )
	{
		m_flNextPainSound = gpGlobals->time + RANDOM_FLOAT( 0.8f, 1.8f );
		PainSound();
	}
	if( gpGlobals->time >= m_flNextFlinch && m_Activity != ACT_BIG_FLINCH )
	{
		m_flNextFlinch = gpGlobals->time + 0.6f;
		PlayLayer( LookupActivity( ACT_SMALL_FLINCH ));
	}
	m_flStagger += flDamage;
	if( m_flStagger >= StaggerDamage() && gpGlobals->time >= m_flNextStagger )
	{
		m_flStagger = 0.0f;
		m_flNextStagger = gpGlobals->time + 4.0f;
		m_fStaggerDue = TRUE;
	}
	return result;
}

void CModernMonster::Killed( entvars_t *pevAttacker, int iGib )
{
	ClearLayer();
	m_iShowSequence = 0;
	if( DismembermentHasParts( pev ) && !g_pGameRules->IsMultiplayer( ))
	{
		if( !HasMemory( bits_MEMORY_KILLED ) && m_fPartsTrace )
			DismembermentKill( this, pevAttacker, m_LastHitGroup, m_vecPartsDirection );
		iGib = GIB_NEVER;	// it comes apart at the joints instead
	}
	CBaseMonster::Killed( pevAttacker, iGib );
}

//=========================================================
// Fatty: slow, tired, hits like a truck
//
// Somebody who stays out of his reach for a while makes him scream and charge. He aims only until he
// starts running and then goes dead straight: through his victim, past it, or into a wall that stuns him.
//=========================================================
#define CHARGE_MIN_RANGE	130.0f
#define CHARGE_MAX_RANGE	700.0f
#define CHARGE_OVERRUN	200.0f	// how far he runs past where his victim stood
#define CHARGE_STEP		8.0f

enum { CHARGE_NONE = 0, CHARGE_WINDUP, CHARGE_RUN, CHARGE_END };

class CFatty : public CModernMonster
{
public:
	void Spawn( void );
	const char *ModelName( void ) { return MODEL_DIR "fatty.glb"; }
	const MobVoice &Voice( void );
	float StaggerDamage( void ) { return 110.0f; }
	BOOL AllowsExecution( void ) { return FALSE; }
	void Precache( void );
	BOOL CanStagger( void ) { return m_iCharge < CHARGE_RUN; }
	void Provoke( void ) { m_flPatience = 0.0f; }
	void SetYawSpeed( void ) { pev->yaw_speed = m_Activity == ACT_WALK ? 70 : 50; }
	BOOL CheckRangeAttack1( float flDot, float flDist );
	Schedule_t *GetScheduleOfType( int Type );
	void ScheduleChange( void ) { m_iCharge = CHARGE_NONE; }
	void StartTask( Task_t *pTask );
	void RunTask( Task_t *pTask );
	void RunAI( void );
	BOOL CheckMeleeAttack1( float flDot, float flDist ) { return flDist <= 68.0f && flDot >= 0.7f && !SlamReady( ); }
	BOOL CheckMeleeAttack2( float flDot, float flDist ) { return flDist <= 68.0f && flDot >= 0.7f && SlamReady( ); }
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
	CUSTOM_SCHEDULES;
private:
	BOOL SlamReady( void ) { return gpGlobals->time >= m_flNextSlam; }
	void Satisfied( float low, float high ) { m_flPatience = RANDOM_FLOAT( low, high ); }
	void ChargeMove( float distance );
	BOOL Ram( void );
	void EndCharge( Activity activity );

	float	m_flNextSlam;
	float	m_flPatience;	// seconds in sight of an enemy until he charges
	int	m_iCharge;
	float	m_flChargeLeft;	// units
	float	m_flChargeSpeed;
};

LINK_ENTITY_TO_CLASS( monster_th_fatty, CFatty )

TYPEDESCRIPTION CFatty::m_SaveData[] =
{
	DEFINE_FIELD( CFatty, m_flNextSlam, FIELD_TIME ),
	DEFINE_FIELD( CFatty, m_flPatience, FIELD_FLOAT ),
	DEFINE_FIELD( CFatty, m_iCharge, FIELD_INTEGER ),
	DEFINE_FIELD( CFatty, m_flChargeLeft, FIELD_FLOAT ),
	DEFINE_FIELD( CFatty, m_flChargeSpeed, FIELD_FLOAT ),
};
IMPLEMENT_SAVERESTORE( CFatty, CModernMonster )

// the whole charge is one task, see RunTask
static Task_t tlFattyCharge[] =
{
	{ TASK_STOP_MOVING, 0.0f },
	{ TASK_RANGE_ATTACK1, 0.0f },
};

static Schedule_t slFattyCharge[] =
{
	{ tlFattyCharge, ARRAYSIZE( tlFattyCharge ), 0, 0, "Fatty Charge" },
};

DEFINE_CUSTOM_SCHEDULES( CFatty )
{
	slFattyCharge,
};
IMPLEMENT_CUSTOM_SCHEDULES( CFatty, CModernMonster )

void CFatty::Spawn( void )
{
	SpawnModel( GetSkillCvar( "sk_th_fatty_health" ));
	Satisfied( 5.0f, 8.0f );
}

void CFatty::Precache( void )
{
	CModernMonster::Precache();
	PRECACHE_SOUND_ARRAY( g_chargeSounds );
	PRECACHE_SOUND( RAM_SOUND );
	PRECACHE_SOUND( CRASH_SOUND );
}

Schedule_t *CFatty::GetScheduleOfType( int Type )
{
	if( Type == SCHED_RANGE_ATTACK1 )
		return slFattyCharge;
	return CModernMonster::GetScheduleOfType( Type );
}

void CFatty::RunAI( void )
{
	CModernMonster::RunAI();
	if( m_iCharge == CHARGE_NONE && m_hEnemy != 0 && HasConditions( bits_COND_SEE_ENEMY ))
		m_flPatience -= 0.1f;
}

BOOL CFatty::CheckRangeAttack1( float flDot, float flDist )
{
	if( m_flPatience > 0.0f || m_hEnemy == 0 || !FBitSet( pev->flags, FL_ONGROUND ) || flDot < 0.8f || flDist < CHARGE_MIN_RANGE || flDist > CHARGE_MAX_RANGE )
		return FALSE;
	if( fabs( m_hEnemy->pev->absmin.z - pev->absmin.z ) > 40.0f ) return FALSE;

	// room for all of him, apart from steps
	TraceResult tr;
	const Vector from = pev->origin + Vector( 0, 0, 40 );
	Vector to = m_hEnemy->pev->origin;
	to.z = m_hEnemy->pev->absmin.z + 40.0f;
	UTIL_TraceHull( from, to, dont_ignore_monsters, head_hull, edict(), &tr );
	return tr.flFraction == 1.0f || tr.pHit == m_hEnemy->edict();
}

void CFatty::StartTask( Task_t *pTask )
{
	if( pTask->iTask == TASK_RANGE_ATTACK1 )
	{
		m_iCharge = CHARGE_WINDUP;
		m_IdealActivity = ACT_RANGE_ATTACK1;
		return;
	}
	CModernMonster::StartTask( pTask );
}

void CFatty::RunTask( Task_t *pTask )
{
	if( pTask->iTask != TASK_RANGE_ATTACK1 )
	{
		CModernMonster::RunTask( pTask );
		return;
	}
	switch( m_iCharge )
	{
	case CHARGE_WINDUP:
		if( m_hEnemy == 0 || !m_hEnemy->IsAlive( ))
		{
			TaskComplete();
			break;
		}
		MakeIdealYaw( m_hEnemy->pev->origin );
		ChangeYaw( 110 );
		if( m_Activity == ACT_RANGE_ATTACK1 && m_fSequenceFinished )
		{
			const float distance = ( m_hEnemy->pev->origin - pev->origin ).Length2D();
			m_iCharge = CHARGE_RUN;
			m_IdealActivity = ACT_SPECIAL_ATTACK1;
			m_flChargeLeft = Clamp( 320.0f, distance + CHARGE_OVERRUN, CHARGE_MAX_RANGE + CHARGE_OVERRUN );
			m_flChargeSpeed = 120.0f;
			pev->ideal_yaw = pev->angles.y;	// no more steering
		}
		break;
	case CHARGE_RUN:
		if( m_Activity != ACT_SPECIAL_ATTACK1 ) break;
		m_flChargeSpeed = Q_min( m_flChargeSpeed + 90.0f, m_flGroundSpeed );
		ChargeMove( m_flChargeSpeed * 0.1f );
		if( m_iCharge == CHARGE_RUN && m_flChargeLeft <= 0.0f ) EndCharge( ACT_LAND );
		break;
	default:
		// skids to a halt
		if( m_IdealActivity == ACT_LAND && m_flChargeSpeed > 20.0f )
		{
			m_flChargeSpeed *= 0.55f;
			for( float left = m_flChargeSpeed * 0.1f; left > 0.0f; left -= CHARGE_STEP )
				if( !WALK_MOVE( edict(), pev->angles.y, Q_min( left, CHARGE_STEP ), WALKMOVE_NORMAL )) break;
		}
		if( m_Activity == m_IdealActivity && m_fSequenceFinished ) TaskComplete();
		break;
	}
}

void CFatty::EndCharge( Activity activity )
{
	m_iCharge = CHARGE_END;
	m_IdealActivity = activity;
	Satisfied( 8.0f, 13.0f );
}

// Whoever is in front of his belly gets run over. TRUE if somebody was.
BOOL CFatty::Ram( void )
{
	Vector forward, right, up;
	UTIL_MakeVectorsPrivate( Vector( 0, pev->angles.y, 0 ), forward, right, up );
	BOOL hit = FALSE;

	CBaseEntity *victim = NULL;
	while(( victim = UTIL_FindEntityInSphere( victim, Center(), 90.0f )) != NULL )
	{
		if( victim == this || victim->pev->takedamage == DAMAGE_NO || !FBitSet( victim->pev->flags, FL_CLIENT | FL_MONSTER ) || !victim->IsAlive( ))
			continue;
		if( victim != (CBaseEntity *)m_hEnemy && IRelationship( victim ) < R_DL ) continue;
		if( victim->pev->absmin.z > pev->absmax.z || victim->pev->absmax.z < pev->absmin.z ) continue;
		const Vector to = victim->pev->origin - pev->origin;
		const float half = victim->pev->size.x * 0.5f, side = -DotProduct( to, right );
		const float ahead = DotProduct( to, forward );
		if( ahead < 0.0f || ahead > pev->maxs.x + half + 14.0f || fabs( side ) > pev->maxs.y + half + 4.0f ) continue;

		// off his feet and thrown clear, more to the side the further off the middle he was hit
		victim->pev->velocity = forward * 460.0f - right * ( side * 6.0f ) + up * 250.0f;
		ClearBits( victim->pev->flags, FL_ONGROUND );
		if( victim->IsPlayer( ))
			victim->pev->punchangle = Vector( -28, side > 0.0f ? -12 : 12, side > 0.0f ? 24 : -24 );
		SpawnBlood( victim->Center() - forward * 8.0f, victim->BloodColor(), 40 );
		victim->TakeDamage( pev, pev, GetSkillCvar( "sk_th_fatty_dmg_charge" ), DMG_CLUB );
		hit = TRUE;
	}
	if( hit )
	{
		EMIT_SOUND_DYN( edict(), CHAN_WEAPON, RAM_SOUND, 1.0f, ATTN_NORM, 0, RANDOM_LONG( 94, 104 ));
		UTIL_ScreenShake( pev->origin, 14.0f, 80.0f, 0.9f, 360.0f );
	}
	return hit;
}

void CFatty::ChargeMove( float distance )
{
	UTIL_MakeVectors( Vector( 0, pev->angles.y, 0 ));
	const Vector forward = gpGlobals->v_forward;

	for( ; distance > 0.0f; distance -= CHARGE_STEP )
	{
		const float step = Q_min( distance, CHARGE_STEP );
		if( Ram( ))
		{
			EndCharge( ACT_LAND );
			return;
		}
		if( WALK_MOVE( edict(), pev->angles.y, step, WALKMOVE_NORMAL ))
		{
			m_flChargeLeft -= step;
			continue;
		}

		TraceResult tr;
		const Vector from = pev->origin + Vector( 0, 0, 20 );
		TRACE_MONSTER_HULL( edict(), from, from + forward * ( step + 8.0f ), dont_ignore_monsters, edict(), &tr );
		CBaseEntity *thing = tr.flFraction < 1.0f || tr.fStartSolid ? CBaseEntity::Instance( tr.pHit ) : NULL;
		if( thing && thing->pev->takedamage != DAMAGE_NO && !FBitSet( thing->pev->flags, FL_CLIENT | FL_MONSTER ))
		{
			// crates, planks and glass do not stop him
			thing->TakeDamage( pev, pev, 200.0f, DMG_CLUB );
			if( thing->pev->solid == SOLID_NOT || FBitSet( thing->pev->flags, FL_KILLME ))
			{
				UTIL_ScreenShake( pev->origin, 6.0f, 60.0f, 0.5f, 320.0f );
				return;	// its remains only let him through on the next think
			}
		}
		if( thing && !FBitSet( thing->pev->flags, FL_MONSTER ) && DotProduct( tr.vecPlaneNormal, forward ) < -0.4f )
		{
			// a wall
			EMIT_SOUND_DYN( edict(), CHAN_WEAPON, CRASH_SOUND, 1.0f, ATTN_NORM, 0, RANDOM_LONG( 94, 104 ));
			UTIL_ScreenShake( pev->origin, 12.0f, 70.0f, 1.0f, 520.0f );
			PainSound();
			EndCharge( ACT_SPECIAL_ATTACK2 );
		}
		else EndCharge( ACT_LAND );	// a ledge, a friend, or just a graze
		return;
	}
}

// The one that lay in the shed of the swamp: mosquitoes have laid their eggs into his back. They hatch when he dies
class CFattyEggs : public CFatty
{
public:
	const char *ModelName( void ) { return MODEL_DIR "fatty_eggs.glb"; }
	void Precache( void );
	void Killed( entvars_t *pevAttacker, int iGib );
};

LINK_ENTITY_TO_CLASS( monster_th_fatty_eggs, CFattyEggs )

void CFattyEggs::Precache( void )
{
	CFatty::Precache();
	UTIL_PrecacheOther( "monster_th_mosquito" );
	PRECACHE_SOUND( "swamp/hatch.wav" );
}

void CFattyEggs::Killed( entvars_t *pevAttacker, int iGib )
{
	const BOOL first = !HasMemory( bits_MEMORY_KILLED );
	CFatty::Killed( pevAttacker, iGib );
	if( !first ) return;

	// the last part of the body is what is left of the eggs
	const studiohdr_t *header = (const studiohdr_t *)GET_MODEL_PTR( edict() );
	if( header ) SetBodygroup( header->numbodyparts - 1, 1 );
	EMIT_SOUND( edict(), CHAN_ITEM, "swamp/hatch.wav", 1.0f, ATTN_NORM );

	UTIL_MakeVectors( Vector( 0, pev->angles.y, 0 ));
	const Vector back = pev->origin - gpGlobals->v_forward * 26.0f + Vector( 0, 0, 62 ), right = gpGlobals->v_right;
	UTIL_BloodStream( back, Vector( 0, 0, 1 ), BLOOD_COLOR_YELLOW, 120 );
	const int count = g_iSkillLevel == SKILL_EASY ? 2 : 3;
	for( int i = 0; i < count; i++ )
	{
		const Vector at = back + right * ( 30.0f * ( i - ( count - 1 ) * 0.5f )) + Vector( 0, 0, 14.0f * i );
		TraceResult tr;
		UTIL_TraceHull( Center() + Vector( 0, 0, 24 ), at, ignore_monsters, head_hull, edict(), &tr );
		if( tr.fStartSolid ) continue;
		CBaseEntity::Create( "monster_th_mosquito", tr.vecEndPos, pev->angles );
	}
}

const MobVoice &CFatty::Voice( void )
{
	static const MobVoice voice =
	{
		{ "zombie/zo_idle1.wav", "zombie/zo_idle2.wav", "zombie/zo_idle3.wav", "zombie/zo_idle4.wav" },
		{ "zombie/zo_alert10.wav", "zombie/zo_alert20.wav", "zombie/zo_alert30.wav" },
		{ "zombie/zo_attack1.wav", "zombie/zo_attack2.wav" },
		{ "zombie/zo_pain1.wav", "zombie/zo_pain2.wav" },
		{ "zombie/zo_alert30.wav", "zombie/zo_pain1.wav" },
		70
	};
	return voice;
}

void CFatty::HandleAnimEvent( MonsterEvent_t *pEvent )
{
	switch( pEvent->event )
	{
	case MOB_AE_SWING:
		PlayRandom( CHAN_WEAPON, g_missSounds, ARRAYSIZE( g_missSounds ), 0.9f, 68 );
		CModernMonster::HandleAnimEvent( pEvent );
		break;
	case MOB_AE_HIT1:
	case MOB_AE_HIT2:
	{
		const float side = pEvent->event == MOB_AE_HIT1 ? 1.0f : -1.0f;
		if( Strike( 62.0f, 0.5f, GetSkillCvar( "sk_th_fatty_dmg_fist" ), DMG_CLUB, Vector( 6, 10 * side, -16 * side ), Vector( 150, 170 * side, 60 )))
		{
			PlayRandom( CHAN_WEAPON, g_fistSounds, ARRAYSIZE( g_fistSounds ), 1.0f, 72 );
			Satisfied( 6.0f, 10.0f );
		}
		break;
	}
	case MOB_AE_HEAVY:
		m_flNextSlam = gpGlobals->time + RANDOM_FLOAT( 6.0f, 10.0f );
		if( Strike( 66.0f, 0.4f, GetSkillCvar( "sk_th_fatty_dmg_slam" ), DMG_CLUB, Vector( 22, 0, 0 ), Vector( 260, 0, 120 )))
		{
			PlayRandom( CHAN_WEAPON, g_fistSounds, ARRAYSIZE( g_fistSounds ), 1.0f, 58 );
			Satisfied( 6.0f, 10.0f );
		}
		PlayRandom( CHAN_BODY, g_thudSounds, ARRAYSIZE( g_thudSounds ), 1.0f, 62 );
		UTIL_ScreenShake( pev->origin, 7.0f, 60.0f, 0.7f, 320.0f );
		break;
	case MOB_AE_STEP_FATTY:
		if( m_iCharge == CHARGE_RUN ) Step( 1.0f, 50, 3.5f );
		else Step( 0.8f, 58, 1.2f );
		break;
	case MOB_AE_SCREAM:
		EMIT_SOUND_DYN( edict(), CHAN_VOICE, g_chargeSounds[RANDOM_LONG( 0, ARRAYSIZE( g_chargeSounds ) - 1 )], 1.0f, 0.5f, 0, RANDOM_LONG( 96, 104 ));
		UTIL_ScreenShake( pev->origin, 3.0f, 90.0f, 1.2f, 420.0f );
		break;
	case MOB_AE_THUD:
		UTIL_ScreenShake( pev->origin, 4.0f, 50.0f, 0.5f, 260.0f );
		// fall through
	default:
		CModernMonster::HandleAnimEvent( pEvent );
		break;
	}
}

//=========================================================
// Executioner: runs you down and swings a giant axe
//=========================================================
// His axe, the way to get the great cleaver. While it tumbles it is a loose physics prop and the
// weapon waits hidden with it; at rest the weapon takes the prop's place, same model, same pose.
class CDroppedAxe : public CBaseEntity
{
public:
	static void Drop( CBaseMonster *owner, const char *joint );
	void EXPORT Follow( void );
	int ObjectCaps( void ) { return CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION; }
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
private:
	void Settle( CBaseEntity *weapon, BOOL falls );
	EHANDLE	m_hProp;		// gone after loading a save
	EHANDLE	m_hWeapon;
	int	m_iStill;
};

LINK_ENTITY_TO_CLASS( dropped_axe, CDroppedAxe )

TYPEDESCRIPTION CDroppedAxe::m_SaveData[] =
{
	DEFINE_FIELD( CDroppedAxe, m_hProp, FIELD_EHANDLE ),
	DEFINE_FIELD( CDroppedAxe, m_hWeapon, FIELD_EHANDLE ),
	DEFINE_FIELD( CDroppedAxe, m_iStill, FIELD_INTEGER ),
};
IMPLEMENT_SAVERESTORE( CDroppedAxe, CBaseEntity )

void CDroppedAxe::Drop( CBaseMonster *owner, const char *joint )
{
	Vector position = owner->Center(), angles( 0, owner->pev->angles.y, 0 );
	CBaseEntity *prop = DismembermentDropProp( owner, AXE_MODEL, joint );
	if( prop )
	{
		prop->pev->impulse = 1;	// not something to carry around
		position = prop->pev->origin;
		angles = prop->pev->angles;
	}
	CBaseEntity *weapon = CBaseEntity::Create( AXE_WEAPON, position, angles, NULL );
	if( !weapon ) return;
	weapon->pev->spawnflags |= SF_NORESPAWN;
	SET_MODEL( weapon->edict(), AXE_MODEL );

	CDroppedAxe *axe = GetClassPtr( (CDroppedAxe *)NULL );
	axe->pev->classname = MAKE_STRING( "dropped_axe" );
	axe->m_hProp = prop;
	axe->m_hWeapon = weapon;
	if( !prop )
	{
		axe->Settle( weapon, TRUE );
		return;
	}
	weapon->pev->effects |= EF_NODRAW;
	weapon->pev->solid = SOLID_NOT;
	weapon->pev->movetype = MOVETYPE_NONE;
	weapon->SetThink( NULL );
	weapon->SetTouch( NULL );
	axe->pev->dmgtime = gpGlobals->time + 2.5f;
	axe->SetThink( &CDroppedAxe::Follow );
	axe->pev->nextthink = gpGlobals->time + 0.1f;
}

void CDroppedAxe::Follow( void )
{
	CBaseEntity *weapon = m_hWeapon, *prop = m_hProp;
	Vector position, angles;

	if( !weapon )
	{
		if( prop ) UTIL_Remove( prop );
		UTIL_Remove( this );
		return;
	}
	if( !prop || !DismembermentPropPose( prop, position, angles ))
	{
		if( prop ) UTIL_Remove( prop );
		Settle( weapon, TRUE );
		return;
	}
	const BOOL still = ( position - weapon->pev->origin ).Length() < 0.8f;
	m_iStill = still ? m_iStill + 1 : 0;
	UTIL_SetOrigin( weapon->pev, position );
	weapon->pev->angles = angles;
	pev->nextthink = gpGlobals->time + 0.1f;
	if( m_iStill >= 3 || gpGlobals->time > pev->dmgtime )
	{
		UTIL_Remove( prop );
		Settle( weapon, FALSE );
	}
}

void CDroppedAxe::Settle( CBaseEntity *weapon, BOOL falls )
{
	const Vector start = weapon->pev->origin;
	TraceResult tr;
	UTIL_TraceLine( start, start - Vector( 0, 0, falls ? 4096 : 48 ), ignore_monsters, weapon->edict(), &tr );
	CBaseEntity *floor = tr.flFraction < 1.0f ? CBaseEntity::Instance( tr.pHit ) : NULL;

	if( !floor && !falls )
	{
		Settle( weapon, TRUE );	// out of time in mid-air
		return;
	}
	if( falls )
	{
		weapon->pev->angles = Vector( 0, weapon->pev->angles.y, 0 );
		if( !tr.fStartSolid && floor ) weapon->pev->origin = tr.vecEndPos + Vector( 0, 0, 5 );	// lying flat
	}
	weapon->pev->effects &= ~EF_NODRAW;
	// stays in the exact pose physics left it in, unless what it lies on can move away
	weapon->pev->movetype = floor && floor->pev->movetype == MOVETYPE_PUSH && !FClassnameIs( floor->pev, "worldspawn" ) ? MOVETYPE_TOSS : MOVETYPE_NONE;
	weapon->pev->velocity = weapon->pev->avelocity = g_vecZero;
	((CBasePlayerItem *)weapon)->Materialize();
	UTIL_Remove( this );
}

class CExecutioner : public CModernMonster
{
public:
	void Spawn( void ) { SpawnModel( GetSkillCvar( "sk_th_executioner_health" )); m_iAxe = LookupBodygroup( "axe" ); }
	void Precache( void );
	const char *ModelName( void ) { return MODEL_DIR "executioner.glb"; }
	const MobVoice &Voice( void );
	float StaggerDamage( void ) { return 90.0f; }
	void Provoke( void ) { m_flNextChop = 0.0f; }
	BOOL AllowsExecution( void ) { return FALSE; }
	void SetYawSpeed( void ) { pev->yaw_speed = m_Activity == ACT_RUN ? 150 : 100; }
	BOOL CheckMeleeAttack1( float flDot, float flDist ) { return flDist <= 88.0f && flDot >= 0.6f && !ChopReady( ); }
	BOOL CheckMeleeAttack2( float flDot, float flDist ) { return flDist <= 88.0f && flDot >= 0.75f && ChopReady( ); }
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	void Killed( entvars_t *pevAttacker, int iGib );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
private:
	BOOL ChopReady( void ) { return gpGlobals->time >= m_flNextChop; }
	void DropAxe( void );
	float	m_flNextChop;
	int	m_iAxe;
};

LINK_ENTITY_TO_CLASS( monster_th_executioner, CExecutioner )

TYPEDESCRIPTION CExecutioner::m_SaveData[] =
{
	DEFINE_FIELD( CExecutioner, m_flNextChop, FIELD_TIME ),
	DEFINE_FIELD( CExecutioner, m_iAxe, FIELD_INTEGER ),
};
IMPLEMENT_SAVERESTORE( CExecutioner, CModernMonster )

const MobVoice &CExecutioner::Voice( void )
{
	static const MobVoice voice =
	{
		{ "bullchicken/bc_idle1.wav", "bullchicken/bc_idle2.wav", "bullchicken/bc_idle3.wav", "bullchicken/bc_idle5.wav" },
		{ "bullchicken/bc_attackgrowl.wav", "bullchicken/bc_attackgrowl2.wav", "bullchicken/bc_attackgrowl3.wav" },
		{ "bullchicken/bc_attackgrowl2.wav", "bullchicken/bc_attackgrowl3.wav" },
		{ "bullchicken/bc_pain1.wav", "bullchicken/bc_pain2.wav", "bullchicken/bc_pain3.wav", "bullchicken/bc_pain4.wav" },
		{ "bullchicken/bc_die1.wav", "bullchicken/bc_die2.wav", "bullchicken/bc_die3.wav" },
		66
	};
	return voice;
}

void CExecutioner::Precache( void )
{
	CModernMonster::Precache();
	PRECACHE_MODEL( AXE_MODEL );
	UTIL_PrecacheOther( AXE_WEAPON );
	PRECACHE_SOUND_ARRAY( g_axeSounds );
	PRECACHE_SOUND( AXE_GROUND_SOUND );
}

void CExecutioner::HandleAnimEvent( MonsterEvent_t *pEvent )
{
	switch( pEvent->event )
	{
	case MOB_AE_SWING:
		PlayRandom( CHAN_WEAPON, g_axeSounds, ARRAYSIZE( g_axeSounds ), 1.0f, 92 );
		CModernMonster::HandleAnimEvent( pEvent );
		break;
	case MOB_AE_HIT1:
	case MOB_AE_HIT2:
	{
		// a wide arc, it cuts everybody in front
		const float side = pEvent->event == MOB_AE_HIT1 ? 1.0f : -1.0f;
		if( Strike( 84.0f, 0.1f, GetSkillCvar( "sk_th_executioner_dmg_swing" ), DMG_SLASH, Vector( 5, 14 * side, -22 * side ), Vector( 90, 260 * side, 80 )))
			PlayRandom( CHAN_ITEM, g_fleshSounds, ARRAYSIZE( g_fleshSounds ), 1.0f, 85 );
		break;
	}
	case MOB_AE_HEAVY:
		m_flNextChop = gpGlobals->time + RANDOM_FLOAT( 5.0f, 9.0f );
		if( Strike( 90.0f, 0.85f, GetSkillCvar( "sk_th_executioner_dmg_chop" ), DMG_SLASH, Vector( 28, 0, 6 ), Vector( 60, 0, 0 )))
			PlayRandom( CHAN_ITEM, g_fleshSounds, ARRAYSIZE( g_fleshSounds ), 1.0f, 75 );
		EMIT_SOUND_DYN( edict(), CHAN_BODY, AXE_GROUND_SOUND, 1.0f, ATTN_NORM, 0, 62 );
		UTIL_ScreenShake( pev->origin, 6.0f, 70.0f, 0.5f, 280.0f );
		break;
	case MOB_AE_STEP_EXECUTIONER:
		Step( m_Activity == ACT_RUN ? 0.9f : 0.6f, 72, m_Activity == ACT_RUN ? 0.6f : 0.0f );
		break;
	default:
		CModernMonster::HandleAnimEvent( pEvent );
		break;
	}
}

// it falls out of his hands wherever the swing had taken it
void CExecutioner::DropAxe( void )
{
	if( m_iAxe < 0 || GetBodygroup( m_iAxe ) != 0 ) return;
	CDroppedAxe::Drop( this, "axe" );
	SetBodygroup( m_iAxe, 1 );
}

void CExecutioner::Killed( entvars_t *pevAttacker, int iGib )
{
	if( !HasMemory( bits_MEMORY_KILLED )) DropAxe();
	CModernMonster::Killed( pevAttacker, iGib );
}

//=========================================================
// Dog: fast, and it jumps
//=========================================================
class CHungerDog : public CModernMonster
{
public:
	void Spawn( void ) { SpawnModel( GetSkillCvar( "sk_th_dog_health" )); }
	void Precache( void );
	const char *ModelName( void ) { return MODEL_DIR "dog.glb"; }
	const MobVoice &Voice( void );
	float StaggerDamage( void ) { return 55.0f; }
	BOOL CanStagger( void ) { return m_Activity != ACT_RANGE_ATTACK1; }
	void SetYawSpeed( void ) { pev->yaw_speed = m_Activity == ACT_RUN ? 260 : 180; }
	BOOL CheckMeleeAttack1( float flDot, float flDist ) { return flDist <= 72.0f && flDot >= 0.7f; }
	BOOL CheckMeleeAttack2( float, float ) { return FALSE; }
	void Provoke( void ) { m_flNextLeap = 0.0f; }
	BOOL CheckRangeAttack1( float flDot, float flDist );
	Schedule_t *GetScheduleOfType( int Type );
	void StartTask( Task_t *pTask );
	void RunTask( Task_t *pTask );
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	void EXPORT LeapTouch( CBaseEntity *pOther );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
	CUSTOM_SCHEDULES;
private:
	void Launch( void );
	float	m_flNextLeap;
	float	m_flLaunched;	// 0 while it still crouches
};

LINK_ENTITY_TO_CLASS( monster_th_dog, CHungerDog )

TYPEDESCRIPTION CHungerDog::m_SaveData[] =
{
	DEFINE_FIELD( CHungerDog, m_flNextLeap, FIELD_TIME ),
	DEFINE_FIELD( CHungerDog, m_flLaunched, FIELD_TIME ),
};
IMPLEMENT_SAVERESTORE( CHungerDog, CModernMonster )

static Task_t tlDogLeap[] =
{
	{ TASK_STOP_MOVING, 0.0f },
	{ TASK_FACE_IDEAL, 0.0f },
	{ TASK_RANGE_ATTACK1, 0.0f },
	{ TASK_PLAY_SEQUENCE, (float)ACT_LAND },
};

static Schedule_t slDogLeap[] =
{
	{ tlDogLeap, ARRAYSIZE( tlDogLeap ), 0, 0, "Dog Leap" },
};

DEFINE_CUSTOM_SCHEDULES( CHungerDog )
{
	slDogLeap,
};
IMPLEMENT_CUSTOM_SCHEDULES( CHungerDog, CModernMonster )

const MobVoice &CHungerDog::Voice( void )
{
	static const MobVoice voice =
	{
		{ "mutantdog/idle1.wav", "mutantdog/idle2.wav", "mutantdog/idle3.wav" },
		{ "mutantdog/alert1.wav", "mutantdog/alert2.wav", "mutantdog/alert3.wav" },
		{ "mutantdog/attack1.wav", "mutantdog/attack3.wav" },
		{ "mutantdog/pain1.wav", "mutantdog/pain3.wav", "mutantdog/pain4.wav", "mutantdog/pain5.wav" },
		{ "mutantdog/die1.wav", "mutantdog/die2.wav", "mutantdog/die3.wav" },
		100
	};
	return voice;
}

void CHungerDog::Precache( void )
{
	CModernMonster::Precache();
	PRECACHE_SOUND_ARRAY( g_biteSounds );
	PRECACHE_SOUND_ARRAY( g_breathSounds );
}

Schedule_t *CHungerDog::GetScheduleOfType( int Type )
{
	if( Type == SCHED_RANGE_ATTACK1 )
		return slDogLeap;
	return CModernMonster::GetScheduleOfType( Type );
}

BOOL CHungerDog::CheckRangeAttack1( float flDot, float flDist )
{
	if( m_hEnemy == 0 || gpGlobals->time < m_flNextLeap || !FBitSet( pev->flags, FL_ONGROUND ) || flDot < 0.85f || flDist < 120.0f || flDist > 380.0f )
		return FALSE;
	const float rise = m_hEnemy->pev->absmin.z - pev->absmin.z;
	if( rise > 72.0f || rise < -160.0f ) return FALSE;

	// the arc has to be free
	TraceResult tr;
	const Vector from = pev->origin + Vector( 0, 0, 40 );
	UTIL_TraceHull( from, m_hEnemy->Center() + Vector( 0, 0, 16 ), dont_ignore_monsters, head_hull, edict(), &tr );
	return tr.flFraction == 1.0f || tr.pHit == m_hEnemy->edict();
}

void CHungerDog::Launch( void )
{
	const float gravity = Q_max( 100.0f, g_psv_gravity->value );
	Vector jump;

	UTIL_MakeVectors( Vector( 0, pev->angles.y, 0 ));
	if( m_hEnemy != 0 )
	{
		// meets the enemy where it is going, chest high
		Vector to = m_hEnemy->Center() - Center();
		const float duration = Clamp( 0.35f, Vector( to.x, to.y, 0 ).Length() / 560.0f, 0.75f );
		Vector lead = m_hEnemy->pev->velocity * duration * 0.7f;
		lead.z = 0.0f;
		to = to + lead;
		jump = to / duration;
		jump.z = Clamp( 120.0f, to.z / duration + gravity * duration * 0.5f, 420.0f );
	}
	else jump = gpGlobals->v_forward * 420.0f + Vector( 0, 0, 230 );

	ClearBits( pev->flags, FL_ONGROUND );
	UTIL_SetOrigin( pev, pev->origin + Vector( 0, 0, 1 ));
	pev->velocity = jump;
	m_flLaunched = gpGlobals->time;
	m_flNextLeap = gpGlobals->time + RANDOM_FLOAT( 3.0f, 5.0f );
	SetTouch( &CHungerDog::LeapTouch );
}

void CHungerDog::LeapTouch( CBaseEntity *pOther )
{
	if( pOther->pev->takedamage == DAMAGE_NO || pOther->Classify() == Classify() || FBitSet( pev->flags, FL_ONGROUND ))
		return;
	SetTouch( NULL );

	Vector shove = pev->velocity * 0.6f;
	shove.z = 120.0f;
	if( pOther->IsPlayer( ))
		pOther->pev->punchangle = Vector( -16, RANDOM_LONG( -8, 8 ), RANDOM_LONG( -10, 10 ));
	if( FBitSet( pOther->pev->flags, FL_CLIENT | FL_MONSTER ))
	{
		pOther->pev->velocity = pOther->pev->velocity + shove;
		SpawnBlood( pOther->Center(), pOther->BloodColor(), 25 );
	}
	PlayRandom( CHAN_WEAPON, g_biteSounds, ARRAYSIZE( g_biteSounds ), 1.0f, 85 );
	pOther->TakeDamage( pev, pev, GetSkillCvar( "sk_th_dog_dmg_leap" ), DMG_SLASH );
	// it drops down in front of its victim
	pev->velocity = Vector( pev->velocity.x * -0.15f, pev->velocity.y * -0.15f, Q_min( pev->velocity.z, 0.0f ));
}

void CHungerDog::StartTask( Task_t *pTask )
{
	if( pTask->iTask == TASK_RANGE_ATTACK1 )
	{
		m_flLaunched = 0.0f;
		m_IdealActivity = ACT_RANGE_ATTACK1;
		return;
	}
	CModernMonster::StartTask( pTask );
}

void CHungerDog::RunTask( Task_t *pTask )
{
	if( pTask->iTask == TASK_RANGE_ATTACK1 )
	{
		const float air = gpGlobals->time - m_flLaunched;
		if( !m_flLaunched )
		{
			// keeps aiming while it crouches
			if( m_hEnemy != 0 )
			{
				MakeIdealYaw( m_hEnemy->pev->origin );
				ChangeYaw( pev->yaw_speed );
			}
			if( m_Activity == ACT_RANGE_ATTACK1 && m_fSequenceFinished ) TaskFail();
		}
		else if(( air > 0.15f && FBitSet( pev->flags, FL_ONGROUND )) || air > 3.0f )
		{
			SetTouch( NULL );
			TaskComplete();
		}
		return;
	}
	CModernMonster::RunTask( pTask );
}

void CHungerDog::HandleAnimEvent( MonsterEvent_t *pEvent )
{
	switch( pEvent->event )
	{
	case MOB_AE_HIT1:
	case MOB_AE_HIT2:
	{
		const float side = pEvent->event == MOB_AE_HIT1 ? 0.0f : 1.0f;
		if( Strike( 62.0f, 0.5f, GetSkillCvar( "sk_th_dog_dmg_bite" ), DMG_SLASH, Vector( 8, 8 * side, RANDOM_LONG( -8, 8 )), Vector( 110, 60 * side, 40 )))
			PlayRandom( CHAN_WEAPON, g_biteSounds, ARRAYSIZE( g_biteSounds ), 1.0f, 88 );
		else
			PlayRandom( CHAN_WEAPON, g_missSounds, ARRAYSIZE( g_missSounds ), 0.7f, 110 );
		break;
	}
	case MOB_AE_HEAVY:
		Launch();
		break;
	case MOB_AE_BREATH:
		PlayRandom( CHAN_ITEM, g_breathSounds, ARRAYSIZE( g_breathSounds ), 0.9f, 98 );
		break;
	case MOB_AE_STEP_DOG:
		Step( 0.35f, 115, 0.0f );
		break;
	default:
		CModernMonster::HandleAnimEvent( pEvent );
		break;
	}
}

//=========================================================
// what the mosquito shoots
//=========================================================
class CBloodSpit : public CBaseEntity
{
public:
	static void Shoot( CBaseMonster *owner, const Vector &origin, const Vector &velocity );
	void Spawn( void );
	void EXPORT Fly( void );
	void EXPORT Splash( CBaseEntity *pOther );
};

LINK_ENTITY_TO_CLASS( mosquito_blood, CBloodSpit )

void CBloodSpit::Spawn( void )
{
	pev->classname = MAKE_STRING( "mosquito_blood" );
	pev->movetype = MOVETYPE_TOSS;
	pev->solid = SOLID_BBOX;
	pev->gravity = 0.25f;
	pev->rendermode = kRenderTransAlpha;
	pev->renderamt = 255;
	pev->scale = 0.3f;
	SET_MODEL( ENT( pev ), SPIT_SPRITE );
	UTIL_SetSize( pev, g_vecZero, g_vecZero );
	SetTouch( &CBloodSpit::Splash );
	SetThink( &CBloodSpit::Fly );
	pev->nextthink = gpGlobals->time + 0.05f;
	pev->dmgtime = gpGlobals->time + 4.0f;
}

void CBloodSpit::Shoot( CBaseMonster *owner, const Vector &origin, const Vector &velocity )
{
	CBloodSpit *spit = GetClassPtr( (CBloodSpit *)NULL );
	UTIL_SetOrigin( spit->pev, origin );
	spit->Spawn();
	spit->pev->velocity = velocity;
	spit->pev->owner = owner->edict();
}

void CBloodSpit::Fly( void )
{
	pev->nextthink = gpGlobals->time + 0.05f;
	pev->frame = pev->frame + 1 >= MODEL_FRAMES( pev->modelindex ) ? 0 : pev->frame + 1;
	if( gpGlobals->time > pev->dmgtime || pev->waterlevel ) UTIL_Remove( this );
}

void CBloodSpit::Splash( CBaseEntity *pOther )
{
	const Vector direction = pev->velocity.Normalize();
	EMIT_SOUND_DYN( edict(), CHAN_WEAPON, SPIT_HIT_SOUND, 0.8f, ATTN_NORM, 0, RANDOM_LONG( 125, 140 ));

	if( pOther->pev->takedamage != DAMAGE_NO )
	{
		entvars_t *shooter = pev->owner ? VARS( pev->owner ) : pev;
		pOther->TakeDamage( pev, shooter, GetSkillCvar( "sk_th_mosquito_dmg_spit" ), DMG_GENERIC );
		if( pOther->IsPlayer( ))
			UTIL_ScreenOverlay( pOther, HUD_SCREEN_OVERLAY_BLOOD, 40, 0.05f, 0.4f, 0.9f );
	}
	else
	{
		TraceResult tr;
		UTIL_TraceLine( pev->origin - direction * 8.0f, pev->origin + direction * 24.0f, ignore_monsters, edict(), &tr );
		UTIL_BloodDecalTrace( &tr, BLOOD_COLOR_RED );
	}
	UTIL_BloodDrips( pev->origin - direction * 4.0f, -direction, BLOOD_COLOR_RED, 25 );
	SetTouch( NULL );
	UTIL_Remove( this );
}

//=========================================================
// Mosquito: circles its victim and spits blood
//=========================================================
class CMosquito : public CModernMonster
{
public:
	void Spawn( void );
	void Precache( void );
	const char *ModelName( void ) { return MODEL_DIR "mosquito.glb"; }
	const MobVoice &Voice( void );
	BOOL CanStagger( void ) { return FALSE; }
	void SetYawSpeed( void ) { pev->yaw_speed = 240; }
	BOOL CheckMeleeAttack1( float, float ) { return FALSE; }
	BOOL CheckMeleeAttack2( float, float ) { return FALSE; }
	BOOL CheckRangeAttack1( float flDot, float flDist );
	Schedule_t *GetSchedule( void );
	Schedule_t *GetScheduleOfType( int Type );
	void StartTask( Task_t *pTask );
	void RunTask( Task_t *pTask );
	void RunAI( void );
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
	void Killed( entvars_t *pevAttacker, int iGib );
	void UpdateOnRemove( void );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
	CUSTOM_SCHEDULES;

private:
	Vector	Goal( void );
	void	Steer( void );
	float	FreePath( const Vector &direction, float distance );

	Vector	m_vecHome;
	Vector	m_vecWander;	// from home while idle, detour direction while blocked
	float	m_flNextPlan;	// new orbit or wander point
	float	m_flDetour;	// flies m_vecWander until then
	float	m_flOrbit;	// sideways share, the sign is the direction
	float	m_flRange, m_flHeight;
	float	m_flNextSpit;
	float	m_flNextWings;
};

LINK_ENTITY_TO_CLASS( monster_th_mosquito, CMosquito )

TYPEDESCRIPTION CMosquito::m_SaveData[] =
{
	DEFINE_FIELD( CMosquito, m_vecHome, FIELD_POSITION_VECTOR ),
	DEFINE_FIELD( CMosquito, m_vecWander, FIELD_VECTOR ),
	DEFINE_FIELD( CMosquito, m_flNextPlan, FIELD_TIME ),
	DEFINE_FIELD( CMosquito, m_flDetour, FIELD_TIME ),
	DEFINE_FIELD( CMosquito, m_flOrbit, FIELD_FLOAT ),
	DEFINE_FIELD( CMosquito, m_flRange, FIELD_FLOAT ),
	DEFINE_FIELD( CMosquito, m_flHeight, FIELD_FLOAT ),
	DEFINE_FIELD( CMosquito, m_flNextSpit, FIELD_TIME ),
};
IMPLEMENT_SAVERESTORE( CMosquito, CModernMonster )

enum { TASK_MOSQUITO_FLY = LAST_COMMON_TASK + 1 };

static Task_t tlMosquitoFly[] =
{
	{ TASK_MOSQUITO_FLY, 0.0f },
};

static Schedule_t slMosquitoFly[] =
{
	{ tlMosquitoFly, ARRAYSIZE( tlMosquitoFly ), bits_COND_NEW_ENEMY | bits_COND_ENEMY_DEAD | bits_COND_CAN_RANGE_ATTACK1, 0, "Mosquito Fly" },
};

static Task_t tlMosquitoSpit[] =
{
	{ TASK_RANGE_ATTACK1, 0.0f },
};

static Schedule_t slMosquitoSpit[] =
{
	{ tlMosquitoSpit, ARRAYSIZE( tlMosquitoSpit ), bits_COND_ENEMY_DEAD, 0, "Mosquito Spit" },
};

DEFINE_CUSTOM_SCHEDULES( CMosquito )
{
	slMosquitoFly,
	slMosquitoSpit,
};
IMPLEMENT_CUSTOM_SCHEDULES( CMosquito, CModernMonster )

const MobVoice &CMosquito::Voice( void )
{
	static const MobVoice voice =
	{
		{ NULL },
		{ NULL },
		{ NULL },
		{ "headcrab/hc_pain1.wav", "headcrab/hc_pain3.wav" },
		{ "headcrab/hc_die1.wav", "headcrab/hc_die2.wav" },
		170
	};
	return voice;
}

void CMosquito::Precache( void )
{
	CModernMonster::Precache();
	PRECACHE_MODEL( SPIT_SPRITE );
	PRECACHE_SOUND( WINGS_SOUND );
	PRECACHE_SOUND( SPIT_SOUND );
	PRECACHE_SOUND( SPIT_HIT_SOUND );
}

void CMosquito::Spawn( void )
{
	pev->movetype = MOVETYPE_FLY;	// before MonsterInit, so nothing drops it to the floor
	SpawnModel( GetSkillCvar( "sk_th_mosquito_health" ));
	pev->movetype = MOVETYPE_FLY;
	SetBits( pev->flags, FL_FLY );
	m_flFieldOfView = -0.2f;
	m_vecHome = pev->origin;
	m_flRange = 180.0f;
	m_flHeight = 40.0f;
	m_flOrbit = RANDOM_LONG( 0, 1 ) ? 0.8f : -0.8f;
	m_flNextSpit = gpGlobals->time + RANDOM_FLOAT( 0.5f, 2.0f );
}

BOOL CMosquito::CheckRangeAttack1( float flDot, float flDist )
{
	Vector lamp;
	if( BugLamp_Draws( pev->origin, entindex(), lamp )) return FALSE;
	return gpGlobals->time >= m_flNextSpit && flDist >= 48.0f && flDist <= 460.0f && flDot >= 0.75f;
}

Schedule_t *CMosquito::GetSchedule( void )
{
	switch( m_MonsterState )
	{
	case MONSTERSTATE_COMBAT:
		if( HasConditions( bits_COND_ENEMY_DEAD ))
			break;
		if( HasConditions( bits_COND_CAN_RANGE_ATTACK1 ) && HasConditions( bits_COND_SEE_ENEMY ))
			return slMosquitoSpit;
		return slMosquitoFly;
	case MONSTERSTATE_IDLE:
	case MONSTERSTATE_ALERT:
		return slMosquitoFly;
	default:
		break;
	}
	return CModernMonster::GetSchedule();
}

Schedule_t *CMosquito::GetScheduleOfType( int Type )
{
	// whatever the default AI wants of a walking monster
	if( Type == SCHED_FAIL || Type == SCHED_CHASE_ENEMY || Type == SCHED_COMBAT_FACE )
		return slMosquitoFly;
	return CModernMonster::GetScheduleOfType( Type );
}

void CMosquito::StartTask( Task_t *pTask )
{
	switch( pTask->iTask )
	{
	case TASK_MOSQUITO_FLY:
		m_iTaskStatus = TASKSTATUS_RUNNING;
		break;
	case TASK_DIE:
		CModernMonster::StartTask( pTask );
		if( !m_fRagdoll && !FBitSet( pev->flags, FL_ONGROUND )) m_IdealActivity = ACT_FALL;
		break;
	default:
		CModernMonster::StartTask( pTask );
		break;
	}
}

void CMosquito::RunTask( Task_t *pTask )
{
	switch( pTask->iTask )
	{
	case TASK_MOSQUITO_FLY:
		break;
	case TASK_DIE:
		if( m_IdealActivity == ACT_FALL )
		{
			if( FBitSet( pev->flags, FL_ONGROUND )) m_IdealActivity = ACT_DIESIMPLE;
			break;
		}
		// fall through
	default:
		CModernMonster::RunTask( pTask );
		break;
	}
}

float CMosquito::FreePath( const Vector &direction, float distance )
{
	TraceResult tr;
	const Vector center = Center();
	UTIL_TraceHull( center, center + direction * distance, dont_ignore_monsters, head_hull, edict(), &tr );
	if( tr.fStartSolid || UTIL_PointContents( tr.vecEndPos ) == CONTENTS_WATER ) return 0.0f;
	return tr.flFraction;
}

Vector CMosquito::Goal( void )
{
	Vector lamp;
	if( BugLamp_Draws( pev->origin, entindex(), lamp )) return lamp;

	CBaseEntity *enemy = m_hEnemy;

	if( !enemy || m_MonsterState != MONSTERSTATE_COMBAT )
	{
		if( gpGlobals->time >= m_flNextPlan )
		{
			m_flNextPlan = gpGlobals->time + RANDOM_FLOAT( 1.5f, 4.0f );
			m_vecWander = Vector( RANDOM_FLOAT( -110, 110 ), RANDOM_FLOAT( -110, 110 ), RANDOM_FLOAT( -20, 40 ));
		}
		return m_vecHome + m_vecWander;
	}
	m_vecHome = pev->origin;	// it stays where it lost its victim
	if( !HasConditions( bits_COND_SEE_ENEMY ))
		return m_vecEnemyLKP + Vector( 0, 0, 36 );

	if( gpGlobals->time >= m_flNextPlan )
	{
		m_flNextPlan = gpGlobals->time + RANDOM_FLOAT( 0.8f, 2.2f );
		m_flOrbit = RANDOM_FLOAT( 0.4f, 1.2f ) * ( RANDOM_LONG( 0, 2 ) ? 1.0f : -1.0f ) * ( m_flOrbit < 0.0f ? -1.0f : 1.0f );
		m_flRange = RANDOM_FLOAT( 120.0f, 230.0f );
		m_flHeight = RANDOM_FLOAT( 0.0f, 56.0f );
	}
	const Vector eyes = enemy->EyePosition();
	Vector away = pev->origin - eyes;
	away.z = 0.0f;
	away = away.Length() > 1.0f ? away.Normalize() : Vector( 1, 0, 0 );
	const Vector side( -away.y, away.x, 0 );
	return eyes + ( away + side * m_flOrbit ).Normalize() * m_flRange + Vector( 0, 0, m_flHeight - 12.0f );
}

void CMosquito::Steer( void )
{
	const BOOL fighting = m_MonsterState == MONSTERSTATE_COMBAT && m_hEnemy != 0;
	const BOOL spitting = m_pSchedule == slMosquitoSpit && !TaskIsComplete();
	Vector lamp;
	const BOOL drawn = BugLamp_Draws( pev->origin, entindex(), lamp );
	const float speed = drawn ? 210.0f : spitting ? 50.0f : fighting ? 235.0f : 75.0f;
	const Vector goal = Goal();
	Vector way = goal - pev->origin;
	const float distance = way.Length();
	Vector direction = distance > 1.0f ? way / distance : g_vecZero;

	ClearBits( pev->flags, FL_ONGROUND );

	if( gpGlobals->time < m_flDetour ) direction = m_vecWander;
	else if( distance > 24.0f && FreePath( direction, Q_min( distance, 90.0f )) < 1.0f )
	{
		// something is in the way: take the open direction that leads there best
		float best = -10.0f;
		Vector choice = direction;
		for( int i = 0; i < 14; ++i )
		{
			const float yaw = i * ( M_PI / 4.0f );
			const Vector probe = i < 8 ? Vector( cos( yaw ), sin( yaw ), 0 ) :
				i < 12 ? Vector( cos( yaw * 2 ), sin( yaw * 2 ), 1 ).Normalize() : Vector( 0, 0, i == 12 ? 1 : -1 );
			const float score = DotProduct( probe, direction ) + FreePath( probe, 130.0f ) * 2.0f + RANDOM_FLOAT( 0, 0.3f );
			if( score > best )
			{
				best = score;
				choice = probe;
			}
		}
		m_vecWander = direction = choice;
		m_flDetour = gpGlobals->time + 0.5f;
		m_flNextPlan = gpGlobals->time;
	}

	Vector wanted = direction * ( gpGlobals->time < m_flDetour ? speed : Q_min( speed, distance * 3.0f ));

	// restless, and never in step with the others
	const float phase = gpGlobals->time * 5.0f + entindex() * 1.7f;
	wanted = wanted + Vector( sin( phase ), cos( phase * 1.3f ), sin( phase * 1.7f )) * ( fighting ? 45.0f : 18.0f );

	CBaseEntity *other = NULL;
	while(( other = UTIL_FindEntityInSphere( other, pev->origin, 52.0f )) != NULL )
	{
		if( other == this || !FClassnameIs( other->pev, STRING( pev->classname )) || !other->IsAlive( )) continue;
		const Vector apart = pev->origin - other->pev->origin;
		wanted = wanted + ( apart.Length() > 1.0f ? apart.Normalize() : Vector( 0, 0, 1 )) * 90.0f;
	}

	// off the floor and out of the water
	TraceResult tr;
	UTIL_TraceLine( pev->origin + Vector( 0, 0, 8 ), pev->origin - Vector( 0, 0, 24 ), ignore_monsters, edict(), &tr );
	if( tr.flFraction < 1.0f || UTIL_PointContents( pev->origin - Vector( 0, 0, 24 )) == CONTENTS_WATER )
		wanted.z = Q_max( wanted.z, 70.0f );

	Vector change = wanted - pev->velocity;
	const float most = fighting ? 85.0f : 40.0f;	// for each think
	if( change.Length() > most ) change = change.Normalize() * most;
	pev->velocity = pev->velocity + change;

	// faces its victim, otherwise where it is going
	UTIL_MakeVectors( Vector( 0, pev->angles.y, 0 ));
	if( fighting && !drawn && HasConditions( bits_COND_SEE_ENEMY )) MakeIdealYaw( m_hEnemy->pev->origin );
	else if( Vector( pev->velocity.x, pev->velocity.y, 0 ).Length() > 25.0f )
		pev->ideal_yaw = UTIL_VecToYaw( pev->velocity );
	ChangeYaw( pev->yaw_speed );

	SetBlending( 0, Clamp( -45.0f, DotProduct( pev->velocity, gpGlobals->v_right ) * 0.25f, 45.0f ));
	if( !spitting && m_IdealActivity != ACT_FALL )
	{
		const float moving = pev->velocity.Length();
		m_IdealActivity = moving > 120.0f ? ACT_RUN : moving > 45.0f ? ACT_WALK : ACT_IDLE;
	}
}

void CMosquito::RunAI( void )
{
	CModernMonster::RunAI();
	if( !IsAlive() || m_MonsterState == MONSTERSTATE_SCRIPT || m_MonsterState == MONSTERSTATE_PRONE || pev->movetype != MOVETYPE_FLY )
		return;
	Steer();
	if( gpGlobals->time >= m_flNextWings )
	{
		// changing the pitch starts the loop for anybody who does not hear it yet
		m_flNextWings = gpGlobals->time + 0.2f;
		EMIT_SOUND_DYN( edict(), CHAN_BODY, WINGS_SOUND, 0.55f, ATTN_STATIC, SND_CHANGE_PITCH | SND_CHANGE_VOL,
			(int)( 92.0f + Q_min( pev->velocity.Length(), 260.0f ) * 0.09f + sin( gpGlobals->time * 3.0f + entindex( )) * 4.0f ));
	}
}

void CMosquito::HandleAnimEvent( MonsterEvent_t *pEvent )
{
	if( pEvent->event != MOB_AE_HIT1 )
	{
		CModernMonster::HandleAnimEvent( pEvent );
		return;
	}
	Vector needle, angles;
	GetAttachment( 0, needle, angles );
	m_flNextSpit = gpGlobals->time + RANDOM_FLOAT( 1.6f, 3.2f );
	m_flNextPlan = gpGlobals->time;	// darts off afterwards
	EMIT_SOUND_DYN( edict(), CHAN_WEAPON, SPIT_SOUND, 0.8f, ATTN_NORM, 0, RANDOM_LONG( 160, 175 ));

	Vector aim;
	const float speed = 620.0f;
	if( m_hEnemy != 0 )
	{
		const Vector target = m_hEnemy->BodyTarget( needle );
		const float duration = ( target - needle ).Length() / speed;
		aim = target + m_hEnemy->pev->velocity * duration * 0.5f - needle;
		aim.z += 0.5f * g_psv_gravity->value * 0.25f * duration * duration;
		aim = aim.Normalize();
	}
	else
	{
		UTIL_MakeVectors( pev->angles );
		aim = gpGlobals->v_forward;
	}
	aim = aim + Vector( RANDOM_FLOAT( -0.03f, 0.03f ), RANDOM_FLOAT( -0.03f, 0.03f ), RANDOM_FLOAT( -0.02f, 0.02f ));
	CBloodSpit::Shoot( this, needle, aim * speed );
	UTIL_BloodDrips( needle, aim, BLOOD_COLOR_RED, 10 );
	pev->velocity = pev->velocity - aim * 70.0f;
}

int CMosquito::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	const int result = CModernMonster::TakeDamage( pevInflictor, pevAttacker, flDamage, bitsDamageType );
	if( IsAlive() && pev->movetype == MOVETYPE_FLY )
	{
		pev->velocity = pev->velocity - g_vecAttackDir * Q_min( 260.0f, flDamage * 12.0f );
		m_flNextPlan = gpGlobals->time;
	}
	return result;
}

void CMosquito::Killed( entvars_t *pevAttacker, int iGib )
{
	STOP_SOUND( edict(), CHAN_BODY, WINGS_SOUND );
	pev->movetype = MOVETYPE_STEP;
	ClearBits( pev->flags, FL_FLY | FL_ONGROUND );
	CModernMonster::Killed( pevAttacker, iGib );
}

void CMosquito::UpdateOnRemove( void )
{
	STOP_SOUND( edict(), CHAN_BODY, WINGS_SOUND );
	CModernMonster::UpdateOnRemove();
}

//=========================================================
// debug commands
//=========================================================
struct MobType { const char *name, *classname; float height; };

static const MobType g_mobs[] =
{
	{ "fatty", "monster_th_fatty", 0.0f },
	{ "fatty_eggs", "monster_th_fatty_eggs", 0.0f },
	{ "executioner", "monster_th_executioner", 0.0f },
	{ "dog", "monster_th_dog", 0.0f },
	{ "mosquito", "monster_th_mosquito", 56.0f },
};

static const struct { const char *name; int group; } g_mobParts[] =
{
	{ "head", HITGROUP_HEAD }, { "left_arm", HITGROUP_LEFTARM }, { "right_arm", HITGROUP_RIGHTARM },
	{ "left_leg", HITGROUP_LEFTLEG }, { "right_leg", HITGROUP_RIGHTLEG },
};

static void Print( CBasePlayer *player, const char *format, ... )
{
	char text[256];
	va_list args;
	va_start( args, format );
	vsnprintf( text, sizeof( text ), format, args );
	va_end( args );
	ClientPrint( player->pev, HUD_PRINTCONSOLE, text );
}

// mob_spawn also takes any other monster class, to compare with; those carry this name
#define SPAWNED_NAME	"mob_spawned"

static CBaseMonster *NextSpawned( CBaseMonster *last, BOOL modernOnly = FALSE )
{
	CBaseEntity *entity = last;
	while(( entity = UTIL_FindEntityInSphere( entity, g_vecZero, 65536.0f )) != NULL )
	{
		if( FBitSet( entity->pev->flags, FL_KILLME )) continue;
		for( int i = 0; i < (int)ARRAYSIZE( g_mobs ); ++i )
			if( FClassnameIs( entity->pev, g_mobs[i].classname )) return (CBaseMonster *)entity;
		if( !modernOnly && FStrEq( STRING( entity->pev->targetname ), SPAWNED_NAME ) && entity->MyMonsterPointer( ))
			return entity->MyMonsterPointer();
	}
	return NULL;
}

static CModernMonster *NextMob( CModernMonster *last )
{
	return (CModernMonster *)NextSpawned( last, TRUE );
}

// the living one closest to the crosshair
static CModernMonster *AimedMob( CBasePlayer *player )
{
	CModernMonster *best = NULL, *mob = NULL;
	float bestDot = -2.0f;
	UTIL_MakeVectors( player->pev->v_angle );
	while(( mob = NextMob( mob )) != NULL )
	{
		const float dot = DotProduct(( mob->Center() - player->EyePosition( )).Normalize(), gpGlobals->v_forward );
		if( mob->IsAlive() && dot > bestDot )
		{
			bestDot = dot;
			best = mob;
		}
	}
	if( !best ) Print( player, "No living mob. Spawn one with mob_spawn.\n" );
	return best;
}

static void MobSpawn( CBasePlayer *player )
{
	const MobType *type = NULL;
	for( int i = 0; i < (int)ARRAYSIZE( g_mobs ); ++i )
		if( CMD_ARGC() > 1 && FStrEq( CMD_ARGV( 1 ), g_mobs[i].name )) type = &g_mobs[i];
	MobType other = { CMD_ARGV( 1 ), NULL, 0.0f };
	if( !type && ( !strncmp( other.name, "monster_", 8 ) || !strncmp( other.name, "einar_", 6 )))
	{
		other.name = other.classname = STRING( ALLOC_STRING( other.name ));
		type = &other;
	}
	if( !type )
	{
		Print( player, "Usage: mob_spawn <fatty|executioner|dog|mosquito|monster_...> [count] [passive]\n" );
		return;
	}
	int count = 1;
	BOOL passive = FALSE;
	for( int i = 2; i < CMD_ARGC(); ++i )
	{
		if( FStrEq( CMD_ARGV( i ), "passive" )) passive = TRUE;
		else count = (int)Clamp( 1, atoi( CMD_ARGV( i )), 16 );
	}

	Vector forward, right, up;
	UTIL_MakeVectorsPrivate( Vector( 0, player->pev->v_angle.y, 0 ), forward, right, up );
	Vector aim, unused, unused2;
	UTIL_MakeVectorsPrivate( player->pev->v_angle, aim, unused, unused2 );
	const Vector eye = player->EyePosition();
	TraceResult tr;
	UTIL_TraceLine( eye, eye + aim * 900.0f, ignore_monsters, player->edict(), &tr );
	const Vector middle = tr.vecEndPos + tr.vecPlaneNormal * 24.0f;

	UTIL_PrecacheOther( type->classname );
	int spawned = 0;
	for( int i = 0; i < count; ++i )
	{
		// a line across the view, more rows behind it
		const int row = i / 4, column = i % 4, columns = Q_min( 4, count - row * 4 );
		const Vector spot = middle + right * (( column - ( columns - 1 ) * 0.5f ) * 84.0f ) + forward * ( row * 84.0f );
		UTIL_TraceLine( spot + Vector( 0, 0, 24 ), spot - Vector( 0, 0, 2048 ), ignore_monsters, player->edict(), &tr );
		if( tr.fStartSolid ) UTIL_TraceLine( spot, spot - Vector( 0, 0, 2048 ), ignore_monsters, player->edict(), &tr );
		if( tr.fStartSolid || tr.flFraction == 1.0f ) continue;
		const Vector origin = tr.vecEndPos + Vector( 0, 0, type->height + 2.0f );
		const Vector center = origin + Vector( 0, 0, 37 );
		TraceResult space;
		UTIL_TraceHull( center, center, dont_ignore_monsters, type->height > 0.0f ? head_hull : human_hull, player->edict(), &space );
		if( space.fStartSolid || space.fAllSolid ) continue;

		CBaseEntity *mob = CBaseEntity::Create( (char *)type->classname, origin, Vector( 0, player->pev->v_angle.y + 180.0f, 0 ), NULL );
		if( !mob ) continue;
		if( type == &other ) mob->pev->targetname = MAKE_STRING( SPAWNED_NAME );
		if( passive ) SetBits( mob->pev->spawnflags, SF_MONSTER_PRISONER );
		++spawned;
	}
	Print( player, "%d %s spawned%s.\n", spawned, type->name, spawned < count ? ", no room for the rest" : "" );
}

static int FindSequence( CBasePlayer *player, CModernMonster *mob, const char *name )
{
	const int sequence = mob->LookupSequence( name );
	if( sequence >= 0 ) return sequence;
	const studiohdr_t *header = (const studiohdr_t *)GET_MODEL_PTR( mob->edict( ));
	if( header )
	{
		const mstudioseqdesc_t *desc = (const mstudioseqdesc_t *)((const byte *)header + header->seqindex );
		Print( player, "%s has:\n", STRING( mob->pev->model ));
		for( int i = 0; i < header->numseq; ++i )
			Print( player, "  %s (%.2f s)\n", desc[i].label, ( desc[i].numframes - 1 ) / desc[i].fps );
	}
	return -1;
}

BOOL MobCommand( CBasePlayer *player, const char *command )
{
	if( strncmp( command, "mob_", 4 )) return FALSE;
	if( CVAR_GET_FLOAT( "sv_cheats" ) == 0.0f || g_pGameRules->IsMultiplayer( ))
	{
		Print( player, "mob_ commands need sv_cheats 1 in single player.\n" );
		return TRUE;
	}
	CModernMonster *mob = NULL;
	CBaseMonster *any = NULL;

	if( ModelViewer_Command( player, command )) return TRUE;
	if( FStrEq( command, "mob_spawn" )) MobSpawn( player );
	else if( FStrEq( command, "mob_anim" ))
	{
		if(( mob = AimedMob( player )) == NULL ) return TRUE;
		if( FStrEq( CMD_ARGV( 1 ), "off" )) mob->ShowSequence( -1 );
		else
		{
			const int sequence = FindSequence( player, mob, CMD_ARGV( 1 ));
			if( sequence >= 0 ) mob->ShowSequence( sequence );
		}
	}
	else if( FStrEq( command, "mob_layer" ))
	{
		if(( mob = AimedMob( player )) == NULL ) return TRUE;
		mob->PlayLayer( FindSequence( player, mob, CMD_ARGV( 1 )));
	}
	else if( FStrEq( command, "mob_kill" ))
	{
		// mob_kill [part ...]: everybody dies, losing these parts
		while(( any = NextSpawned( any )) != NULL )
		{
			if( !any->IsAlive( )) continue;
			UTIL_MakeVectors( player->pev->v_angle );
			g_vecAttackDir = -gpGlobals->v_forward;
			extern BOOL g_dismemberHeadAllowed;
			const BOOL headWas = g_dismemberHeadAllowed;
			g_dismemberHeadAllowed = TRUE;
			for( int i = 1; i < CMD_ARGC(); ++i )
				for( int part = 0; part < (int)ARRAYSIZE( g_mobParts ); ++part )
					if( FStrEq( CMD_ARGV( i ), g_mobParts[part].name ) || FStrEq( CMD_ARGV( i ), "all" ))
						DismembermentDetach( any, g_mobParts[part].group, gpGlobals->v_forward );
			g_dismemberHeadAllowed = headWas;
			any->TakeDamage( player->pev, player->pev, any->pev->health + 10.0f, DMG_GENERIC | DMG_NEVERGIB );
		}
	}
	else if( FStrEq( command, "mob_provoke" ))
	{
		if(( mob = AimedMob( player )) != NULL ) mob->Provoke();
	}
	else if( FStrEq( command, "mob_remove" ))
	{
		while(( any = NextSpawned( any )) != NULL )
		{
			any->pev->solid = SOLID_NOT;	// a new one may take its place in this very frame
			UTIL_Remove( any );
		}
	}
	else if( FStrEq( command, "mob_info" ))
	{
		char you[160];
		snprintf( you, sizeof( you ), "mob_info: player health %.0f at %.0f %.0f %.0f holding %s\n", player->pev->health, player->pev->origin.x, player->pev->origin.y, player->pev->origin.z,
			player->m_pActiveItem ? STRING( player->m_pActiveItem->pev->classname ) : "nothing" );
		g_engfuncs.pfnServerPrint( you );
		while(( any = NextSpawned( any )) != NULL )
		{
			const studiohdr_t *header = (const studiohdr_t *)GET_MODEL_PTR( any->edict( ));
			const mstudioseqdesc_t *desc = header ? (const mstudioseqdesc_t *)((const byte *)header + header->seqindex ) + any->pev->sequence : NULL;
			char line[256];
			snprintf( line, sizeof( line ), "mob %d %s: health %.0f state %d %s '%s' frame %.0f at %.0f %.0f %.0f speed %.0f enemy %d schedule %s ragdoll %d body %d\n",
				any->entindex(), STRING( any->pev->classname ), any->pev->health, any->m_MonsterState, any->IsAlive() ? "alive" : "dead",
				desc ? desc->label : "-", any->pev->frame, any->pev->origin.x, any->pev->origin.y, any->pev->origin.z,
				any->pev->velocity.Length() > 1.0f ? any->pev->velocity.Length() : any->m_flGroundSpeed, any->m_hEnemy != 0 ? any->m_hEnemy->entindex() : 0,
				any->m_pSchedule ? any->m_pSchedule->pName : "-", any->m_fRagdoll, any->pev->body );
			g_engfuncs.pfnServerPrint( line );
		}
	}
	else
	{
		Print( player, "mob_spawn <fatty|executioner|dog|mosquito|monster_...> [count] [passive]\n" );
		Print( player, "mob_anim <sequence|off>    loop a sequence on the mob you look at\n" );
		Print( player, "mob_layer <sequence>       play a sequence over what it is doing\n" );
		Print( player, "mob_kill [head left_arm right_arm left_leg right_leg | all]\n" );
		Print( player, "mob_provoke                use its special attack (charge, leap, chop) next\n" );
		Print( player, "mob_view <model> [sequence]    look at any model, all sequences in turn\n" );
		Print( player, "mob_info, mob_remove\n" );
	}
	return TRUE;
}
