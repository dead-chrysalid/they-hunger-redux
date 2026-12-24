// Actors and seats for scenes that a map script plays, see cinema.cpp and docs/lua-scripting.md
#pragma once
#include <vector>

class CBasePlayer;

class CCineActor : public CBaseAnimating
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	int ObjectCaps( void ) { return ( CBaseAnimating::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | ( m_fUsable && !FStringNull( pev->target ) ? FCAP_IMPULSE_USE : 0 ); }
	int InteractionKind( CBasePlayer * );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	int TakeDamage( entvars_t *, entvars_t *, float, int ) { return 0; }
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	void EXPORT AnimThink( void );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	float Play( const char *sequence, float speed, bool layer );	// how long it takes, -1: no such sequence
	bool SetPart( const char *group, int value );
	void Drive( const char *path, float speed, float acceleration, float start );
	void Attach( CBaseEntity *parent, const Vector &offset, const Vector &turn );
	void Glide( const Vector &to, float seconds, const Vector *turn, float arc );
	void Motor( const char *sound, float low, float high, float volume );
	void Move( float dt );
	void UpdateMotor( void );
	void SetUsable( bool usable );

	string_t	m_iszPath;
	float	m_flDistance, m_flSpeed, m_flTargetSpeed, m_flAcceleration;
	float	m_flAxles;		// between the axles, for the way it takes corners
	float	m_flRough;		// how much the road shakes it
	float	m_flGauge;		// degrees of the first bone controller for each unit per second: a speedometer
	EHANDLE	m_hParent;
	Vector	m_vecOffset, m_vecTurn;	// in the parent's space, or the world's
	Vector	m_vecFrom, m_vecTo, m_vecTurnFrom, m_vecTurnTo;
	float	m_flGlideStart, m_flGlideEnd, m_flArc;
	EHANDLE	m_hFacing;
	float	m_flTurnSpeed;
	string_t	m_iszMotor;
	float	m_flMotorLow, m_flMotorHigh, m_flMotorVolume;
	int	m_iMotorPitch;		// what the sound has now, 0: not playing
	BOOL	m_fUsable;
	BOOL	m_fSeat;			// the player sits in it
	Vector	m_vecEye, m_vecLimits;	// limits: to the side, up, down
	Vector	m_vecShelterMin, m_vecShelterMax;
};

edict_t *Cinema_Voice( CBaseEntity *entity );	// from where its sounds come
CCineActor *Cinema_Actor( CBaseEntity *entity );	// NULL if it is something else
void Cinema_SetPath( const char *name, const std::vector<Vector> &points );
bool Cinema_HasPath( const char *name );
void Cinema_Seat( CCineActor *actor, const Vector &eye, const Vector &limits );	// NULL: get out
bool Cinema_Seated( CBasePlayer *player, Vector *eye, Vector *look );	// where a seated player really looks
void Cinema_GoTo( const char *map, const char *spot, const char *fire );
edict_t *Cinema_Arrival( void );		// where the player starts, after go_map
void Cinema_RegisterMessages( void );
void Cinema_MapStarted( void );
void Cinema_Frame( void );
void Cinema_PlayerJoined( void );		// the client has to be told again
