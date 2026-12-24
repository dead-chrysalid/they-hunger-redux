/*
cinema.cpp - what map scripts need for scenes: actors and seats

A cine_actor is any model (.glb or .mdl) that a script moves. It drives along a path, holds on to
another actor that moves, glides from one place to another, turns towards somebody and plays the
animations of its model. It never blocks anything and does not think for itself.

The player can sit in an actor: the client then sees from the actor's position, turned with it, and
looks around freely within limits (cl_dll/cinema.cpp).

Everything moves in Cinema_Frame, before the rest of the world: first what drives, then what holds on
to it, then the player, so that nothing lags behind by a frame.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "player.h"
#include "saverestore.h"
#include "studio.h"
#include "skel.h"
#include "interaction_shared.h"
#include "cinema.h"
#include "worlds.h"
#include "shake.h"

#include <stdlib.h>
#include <map>
#include <string>

LINK_ENTITY_TO_CLASS( cine_actor, CCineActor )

TYPEDESCRIPTION CCineActor::m_SaveData[] =
{
	DEFINE_FIELD( CCineActor, m_iszPath, FIELD_STRING ),
	DEFINE_FIELD( CCineActor, m_flDistance, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flSpeed, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flTargetSpeed, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flAcceleration, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flAxles, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flRough, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flGauge, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_hParent, FIELD_EHANDLE ),
	DEFINE_FIELD( CCineActor, m_vecOffset, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecTurn, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecFrom, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecTo, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecTurnFrom, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecTurnTo, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_flGlideStart, FIELD_TIME ),
	DEFINE_FIELD( CCineActor, m_flGlideEnd, FIELD_TIME ),
	DEFINE_FIELD( CCineActor, m_flArc, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_hFacing, FIELD_EHANDLE ),
	DEFINE_FIELD( CCineActor, m_flTurnSpeed, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_iszMotor, FIELD_STRING ),
	DEFINE_FIELD( CCineActor, m_flMotorLow, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flMotorHigh, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_flMotorVolume, FIELD_FLOAT ),
	DEFINE_FIELD( CCineActor, m_fUsable, FIELD_BOOLEAN ),
	DEFINE_FIELD( CCineActor, m_fSeat, FIELD_BOOLEAN ),
	DEFINE_FIELD( CCineActor, m_vecEye, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecLimits, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecShelterMin, FIELD_VECTOR ),
	DEFINE_FIELD( CCineActor, m_vecShelterMax, FIELD_VECTOR ),
};
IMPLEMENT_SAVERESTORE( CCineActor, CBaseAnimating )

namespace
{
int gmsgSeat;
bool tellClient;

// --- paths --------------------------------------------------------------------------------------

struct Path
{
	std::vector<Vector> points;
	std::vector<float> at;		// distance from the start

	float Length( void ) const { return at.empty() ? 0 : at.back(); }

	Vector Tangent( size_t i ) const
	{
		const size_t a = i ? i - 1 : 0, b = Q_min( i + 1, points.size() - 1 );
		return ( points[b] - points[a] ) * ( 1.0f / Q_max( at[b] - at[a], 0.001f ));
	}

	// a smooth curve through all points; straight on before and after them
	Vector Spot( float s ) const
	{
		if( s <= 0 ) return points.front() + Tangent( 0 ) * s;
		if( s >= Length( )) return points.back() + Tangent( points.size() - 1 ) * ( s - Length( ));
		size_t low = 0, high = at.size() - 1;
		while( high - low > 1 )
		{
			const size_t middle = ( low + high ) / 2;
			( at[middle] <= s ? low : high ) = middle;
		}
		const float d = at[high] - at[low], t = ( s - at[low] ) / d, t2 = t * t, t3 = t2 * t;
		return points[low] * ( 2 * t3 - 3 * t2 + 1 ) + Tangent( low ) * ( d * ( t3 - 2 * t2 + t ))
			+ points[high] * ( 3 * t2 - 2 * t3 ) + Tangent( high ) * ( d * ( t3 - t2 ));
	}
};
std::map<std::string, Path> paths;

const Path *FindPath( string_t name )
{
	if( FStringNull( name )) return NULL;
	const auto found = paths.find( STRING( name ));
	return found == paths.end() ? NULL : &found->second;
}

// --- directions ---------------------------------------------------------------------------------
// Angles of entities: x is up, unlike in view angles.

struct Frame
{
	Vector forward, left, up;

	explicit Frame( const Vector &angles )
	{
		const float p = -angles.x * (float)M_PI / 180, y = angles.y * (float)M_PI / 180, r = angles.z * (float)M_PI / 180;
		const float sp = sin( p ), cp = cos( p ), sy = sin( y ), cy = cos( y ), sr = sin( r ), cr = cos( r );
		forward = Vector( cp * cy, cp * sy, -sp );
		left = Vector( sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp );
		up = Vector( cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp );
	}

	Vector Out( const Vector &v ) const { return forward * v.x + left * v.y + up * v.z; }

	// the angles of something that is turned by these in this frame
	Vector Turned( const Vector &angles ) const
	{
		const Frame own( angles );
		const Vector f = Out( own.forward ), l = Out( own.left ), u = Out( own.up );
		const float flat = sqrt( f.x * f.x + f.y * f.y );
		return Vector( atan2( f.z, flat ), atan2( f.y, f.x ), atan2( l.z, u.z )) * ( 180 / (float)M_PI );
	}
};

float Within( float low, float x, float high ) { return x < low ? low : x > high ? high : x; }
float Smooth( float t ) { return t * t * ( 3 - 2 * t ); }

Vector Between( const Vector &a, const Vector &b, float t )
{
	Vector v;
	for( int i = 0; i < 3; ++i ) v[i] = a[i] + UTIL_AngleDiff( b[i], a[i] ) * t;
	return v;
}

CCineActor *NextActor( CBaseEntity *last )
{
	while(( last = UTIL_FindEntityByClassname( last, "cine_actor" )) != NULL )
		if( !FBitSet( last->pev->flags, FL_KILLME )) return (CCineActor *)last;
	return NULL;
}

CCineActor *SeatActor( void )
{
	for( CCineActor *a = NextActor( NULL ); a; a = NextActor( a ))
		if( a->m_fSeat ) return a;
	return NULL;
}

CBasePlayer *Player( void ) { return (CBasePlayer *)UTIL_PlayerByIndex( 1 ); }

void SendSeat( CCineActor *actor )
{
	CBasePlayer *player = Player();
	if( !player || !gmsgSeat ) return;
	const Vector *v[] = { actor ? &actor->m_vecEye : NULL, actor ? &actor->m_vecLimits : NULL,
		actor ? &actor->m_vecShelterMin : NULL, actor ? &actor->m_vecShelterMax : NULL };
	MESSAGE_BEGIN( MSG_ONE, gmsgSeat, NULL, player->pev );
		WRITE_SHORT( actor ? actor->entindex() : 0 );
		for( const Vector *part : v )
			for( int i = 0; i < 3; ++i ) WRITE_SHORT( part ? (int)( (*part)[i] * 8 ) : 0 );
	MESSAGE_END();
}
}

// --- the actor ----------------------------------------------------------------------------------

CCineActor *Cinema_Actor( CBaseEntity *entity )
{
	return entity && FClassnameIs( entity->pev, "cine_actor" ) ? (CCineActor *)entity : NULL;
}

// The player's side hears nothing of where a hidden actor goes: its sounds would stay behind. So the car speaks for its radio
edict_t *Cinema_Voice( CBaseEntity *entity )
{
	for( CCineActor *a; ( a = Cinema_Actor( entity )) && FBitSet( a->pev->effects, EF_NODRAW ) && a->m_hParent; ) entity = a->m_hParent;
	return entity->edict();
}

void CCineActor::KeyValue( KeyValueData *pkvd )
{
	const float value = atof( pkvd->szValue );
	pkvd->fHandled = TRUE;
	if( FStrEq( pkvd->szKeyName, "axles" )) m_flAxles = value;
	else if( FStrEq( pkvd->szKeyName, "rough" )) m_flRough = value;
	else if( FStrEq( pkvd->szKeyName, "gauge" )) m_flGauge = value;
	else if( FStrEq( pkvd->szKeyName, "usable" )) m_fUsable = value != 0;
	else if( FStrEq( pkvd->szKeyName, "sequencename" )) pev->netname = ALLOC_STRING( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "shelter" ))
	{
		// what keeps the rain off the player: x and y from, to, and how high
		float v[5] = { 0 };
		sscanf( pkvd->szValue, "%f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4] );
		m_vecShelterMin = Vector( v[0], v[1], 0 );
		m_vecShelterMax = Vector( v[2], v[3], v[4] );
	}
	else CBaseAnimating::KeyValue( pkvd );
}

void CCineActor::Precache( void )
{
	if( pev->model ) PRECACHE_MODEL( (char *)STRING( pev->model ));
	if( m_iszMotor ) PRECACHE_SOUND( (char *)STRING( m_iszMotor ));
	m_iMotorPitch = 0;			// starts again after loading
}

void CCineActor::Spawn( void )
{
	if( FStringNull( pev->model ))
	{
		ALERT( at_error, "cine_actor \"%s\" has no model\n", STRING( pev->targetname ));
		UTIL_Remove( this );
		return;
	}
	Precache();
	pev->movetype = MOVETYPE_NONE;
	pev->solid = SOLID_NOT;
	SET_MODEL( edict(), STRING( pev->model ));
	UTIL_SetSize( pev, Vector( -4, -4, -4 ), Vector( 4, 4, 4 ));
	UTIL_SetOrigin( pev, pev->origin );
	m_vecOffset = pev->origin;
	m_vecTurn = pev->angles;
	InitBoneControllers();
	SetBlending( 0, 0 );
	if( !FStringNull( pev->target )) SetUsable( m_fUsable != 0 );
	if( FStringNull( pev->netname ) || Play( STRING( pev->netname ), pev->framerate ? pev->framerate : 1, false ) < 0 )
	{
		pev->sequence = 0;
		ResetSequenceInfo();
	}
	SetThink( &CCineActor::AnimThink );
	pev->nextthink = gpGlobals->time + 0.05f;
}

void CCineActor::AnimThink( void )
{
	pev->nextthink = gpGlobals->time + 0.05f;
	StudioFrameAdvance();
	DispatchAnimEvents( 0.05f );
}

// {"event": 1100, "options": "cinema/thump.wav"} is a sound, 1101 fires that name
void CCineActor::HandleAnimEvent( MonsterEvent_t *event )
{
	if( !event->options || !event->options[0] ) return;
	if( event->event == 1100 ) EMIT_SOUND( edict(), CHAN_BODY, event->options, 1, ATTN_NORM );
	else if( event->event == 1101 ) FireTargets( event->options, this, this, USE_TOGGLE, 0 );
}

// something to use is only there while it can be used: it lies over a part of a model that is always seen
void CCineActor::SetUsable( bool usable )
{
	m_fUsable = usable;
	if( usable ) ClearBits( pev->effects, EF_NODRAW );
	else SetBits( pev->effects, EF_NODRAW );
}

// without a target there is nothing to use: no outline for those that were only made visible
int CCineActor::InteractionKind( CBasePlayer * ) { return m_fUsable && !FStringNull( pev->target ) ? INTERACTION_USE : INTERACTION_NONE; }

void CCineActor::Use( CBaseEntity *pActivator, CBaseEntity *, USE_TYPE, float )
{
	if( m_fUsable && !FStringNull( pev->target )) FireTargets( STRING( pev->target ), pActivator, this, USE_TOGGLE, 0 );
}

float CCineActor::Play( const char *name, float speed, bool layer )
{
	const int sequence = LookupSequence( name );
	const studiohdr_t *header = (const studiohdr_t *)GET_MODEL_PTR( edict( ));
	if( sequence < 0 || !header ) return -1;
	const mstudioseqdesc_t *desc = (const mstudioseqdesc_t *)( (const byte *)header + header->seqindex ) + sequence;
	const float seconds = Q_max( desc->numframes - 1, 1 ) / desc->fps;
	if( layer )
	{
		PlayLayer( sequence );
		return seconds;
	}
	pev->sequence = sequence;
	pev->frame = 0;
	ResetSequenceInfo();
	pev->framerate = speed;
	return seconds / Q_max( (float)fabs( speed ), 0.01f );
}

bool CCineActor::SetPart( const char *group, int value )
{
	const studiohdr_t *header = (const studiohdr_t *)GET_MODEL_PTR( edict( ));
	const mstudiobodyparts_t *parts = header ? (const mstudiobodyparts_t *)( (const byte *)header + header->bodypartindex ) : NULL;
	for( int i = 0; header && i < header->numbodyparts; ++i )
	{
		if( stricmp( parts[i].name, group )) continue;
		SetBodygroup( i, value );
		return true;
	}
	return false;
}

void CCineActor::Drive( const char *path, float speed, float acceleration, float start )
{
	const bool other = FStringNull( m_iszPath ) || strcmp( STRING( m_iszPath ), path );
	if( other ) m_iszPath = ALLOC_STRING( path );
	if( start >= 0 ) m_flDistance = start;
	else if( other ) m_flDistance = 0;
	m_flTargetSpeed = speed;
	m_flAcceleration = acceleration;
	if( acceleration <= 0 ) m_flSpeed = speed;
	m_hParent = NULL;
}

void CCineActor::Attach( CBaseEntity *parent, const Vector &offset, const Vector &turn )
{
	m_hParent = parent;
	m_iszPath = 0;
	m_vecOffset = offset;
	m_vecTurn = turn;
	m_flGlideEnd = 0;
	Move( 0 );
}

void CCineActor::Glide( const Vector &to, float seconds, const Vector *turn, float arc )
{
	m_vecFrom = m_vecOffset;
	m_vecTo = to;
	m_vecTurnFrom = m_vecTurn;
	m_vecTurnTo = turn ? *turn : m_vecTurn;
	m_flGlideStart = gpGlobals->time;
	m_flGlideEnd = gpGlobals->time + Q_max( seconds, 0.001f );
	m_flArc = arc;
}

void CCineActor::Motor( const char *sound, float low, float high, float volume )
{
	if( m_iMotorPitch ) STOP_SOUND( Cinema_Voice( this ), CHAN_STATIC, STRING( m_iszMotor ));
	m_iMotorPitch = 0;
	m_iszMotor = sound ? ALLOC_STRING( sound ) : 0;
	if( sound ) PRECACHE_SOUND( (char *)STRING( m_iszMotor ));
	m_flMotorLow = low;
	m_flMotorHigh = high;
	m_flMotorVolume = volume;
}

void CCineActor::UpdateMotor( void )
{
	if( FStringNull( m_iszMotor )) return;
	// a little up and down, like an engine that is not new
	const float wave = 1.5f * sin( gpGlobals->time * 2.1f ) + sin( gpGlobals->time * 5.3f );
	const int pitch = (int)Within( 20.0f, m_flMotorLow + ( m_flMotorHigh - m_flMotorLow ) * m_flSpeed / 500.0f + wave, 250.0f );
	if( m_iMotorPitch && abs( pitch - m_iMotorPitch ) < 2 ) return;
	EMIT_SOUND_DYN( Cinema_Voice( this ), CHAN_STATIC, STRING( m_iszMotor ), m_flMotorVolume, ATTN_NORM, m_iMotorPitch ? SND_CHANGE_PITCH | SND_CHANGE_VOL : 0, pitch );
	m_iMotorPitch = pitch;
}

void CCineActor::Move( float dt )
{
	if( const Path *path = FindPath( m_iszPath ))
	{
		const float change = m_flAcceleration * dt;
		m_flSpeed = m_flAcceleration > 0 ? UTIL_Approach( m_flTargetSpeed, m_flSpeed, change ) : m_flTargetSpeed;
		m_flDistance += m_flSpeed * dt;
		if( m_flDistance >= path->Length( ))
		{
			m_flDistance = path->Length();
			m_flSpeed = m_flTargetSpeed = 0;
		}
		if( m_flGauge ) SetBoneController( 0, m_flSpeed * m_flGauge );
		// both axles follow the path, so it cuts corners like a real one
		const float half = Q_max( m_flAxles, 2.0f ) * 0.5f;
		const Vector front = path->Spot( m_flDistance + half ), rear = path->Spot( m_flDistance - half );
		const Vector ahead = path->Spot( m_flDistance + half * 3 );
		Vector angles = UTIL_VecToAngles( front - rear );
		if( angles.x > 180 ) angles.x -= 360;
		const float bend = UTIL_AngleDiff( UTIL_VecToAngles( ahead - front ).y, angles.y );	// + is to the left
		SetBlending( 0, Within( -30.0f, bend * 3.0f, 30.0f ));

		Vector spot = ( front + rear ) * 0.5f;
		if( m_flRough > 0 )
		{
			// the road: long waves and short bumps, by distance, so that a car that stands is still
			const float s = m_flDistance, k = m_flRough * Q_min( m_flSpeed / 250.0f, 1.0f );
			const float bump = 0.5f * sin( s * 0.021f ) + 0.32f * sin( s * 0.057f + 1 ) + 0.2f * sin( s * 0.131f + 2 );
			spot.z += bump * k;
			angles.x += k * ( 0.32f * sin( s * 0.027f + 0.6f ) + 0.16f * sin( s * 0.083f ));
			angles.z += k * ( 0.42f * sin( s * 0.019f + 2 ) + 0.18f * sin( s * 0.061f + 4 )) + bend * m_flSpeed * 0.0009f;
		}
		pev->angles = angles;
		UTIL_SetOrigin( pev, spot );
		return;
	}

	bool moves = m_hParent != 0;
	if( m_flGlideEnd > 0 )
	{
		const float t = Within( 0.0f, ( gpGlobals->time - m_flGlideStart ) / ( m_flGlideEnd - m_flGlideStart ), 1.0f );
		m_vecOffset = m_vecFrom + ( m_vecTo - m_vecFrom ) * ( m_flArc ? t : Smooth( t ));
		m_vecOffset.z += m_flArc * 4 * t * ( 1 - t );
		m_vecTurn = Between( m_vecTurnFrom, m_vecTurnTo, Smooth( t ));
		if( t >= 1 ) m_flGlideEnd = 0;
		moves = true;
	}
	Vector spot = m_vecOffset, angles = m_vecTurn;
	if( m_hParent != 0 )
	{
		const Frame frame( m_hParent->pev->angles );
		spot = m_hParent->pev->origin + frame.Out( m_vecOffset );
		angles = frame.Turned( m_vecTurn );
	}
	else if( m_hFacing != 0 )
	{
		const float want = UTIL_VecToYaw( m_hFacing->pev->origin - pev->origin ), step = m_flTurnSpeed * dt;
		m_vecTurn.y += Within( -step, UTIL_AngleDiff( want, m_vecTurn.y ), step );
		angles = m_vecTurn;
		moves = true;
	}
	if( !moves ) return;
	pev->angles = angles;
	UTIL_SetOrigin( pev, spot );
}

// --- the rest of the game -----------------------------------------------------------------------

void Cinema_SetPath( const char *name, const std::vector<Vector> &points )
{
	Path path;
	for( const Vector &p : points )
	{
		const float step = path.points.empty() ? 0 : ( p - path.points.back( )).Length();
		if( !path.points.empty() && step < 0.01f ) continue;
		path.at.push_back( path.Length() + step );
		path.points.push_back( p );
	}
	if( path.points.size() > 1 ) paths[name] = path;
}

bool Cinema_HasPath( const char *name ) { return paths.count( name ) != 0; }

void Cinema_Seat( CCineActor *actor, const Vector &eye, const Vector &limits )
{
	CCineActor *old = SeatActor();
	CBasePlayer *player = Player();
	if( old ) old->m_fSeat = FALSE;
	if( actor )
	{
		actor->m_fSeat = TRUE;
		actor->m_vecEye = eye;
		actor->m_vecLimits = limits;
	}
	if( player )
	{
		player->pev->movetype = actor ? MOVETYPE_NONE : MOVETYPE_WALK;
		player->pev->solid = actor ? SOLID_NOT : SOLID_SLIDEBOX;
		player->pev->takedamage = actor ? DAMAGE_NO : DAMAGE_AIM;
		player->pev->velocity = g_vecZero;
		if( actor ) player->pev->effects |= EF_NODRAW;
		else player->pev->effects &= ~EF_NODRAW;
		if( !old || !actor )
		{
			// view angles in a seat are relative to it
			player->pev->v_angle = player->pev->angles = actor ? g_vecZero : Vector( 0, old ? old->pev->angles.y : 0, 0 );
			player->pev->fixangle = TRUE;
		}
	}
	SendSeat( actor );
}

bool Cinema_Seated( CBasePlayer *player, Vector *eye, Vector *look )
{
	CCineActor *actor = SeatActor();
	if( !actor || !player ) return false;
	const Frame frame( actor->pev->angles );
	if( eye ) *eye = actor->pev->origin + frame.Out( actor->m_vecEye );
	if( look )
	{
		*look = frame.Turned( Vector( -player->pev->v_angle.x, player->pev->v_angle.y, 0 ));
		look->x = -look->x;
	}
	return true;
}

// The DLL is loaded again for the next map, which forgets its variables and its cvars. So where to start there waits in
// the environment of the process: "map|place|names to fire"
namespace
{
const char *const ARRIVAL = "HUNGER_ARRIVAL";

bool Arrival( std::string *spot, std::string *fire )
{
	const char *waiting = getenv( ARRIVAL );
	const std::string all = waiting ? waiting : "";
	const size_t a = all.find( '|' ), b = a == std::string::npos ? a : all.find( '|', a + 1 );
	if( b == std::string::npos || stricmp( all.substr( 0, a ).c_str(), STRING( gpGlobals->mapname ))) return false;
	*spot = all.substr( a + 1, b - a - 1 );
	*fire = all.substr( b + 1 );
	return true;
}
}

void Cinema_GoTo( const char *map, const char *spot, const char *fire )
{
	map = Worlds_Find( map );
	_putenv_s( ARRIVAL, ( std::string( map ) + "|" + spot + "|" + fire ).c_str( ));
	SERVER_COMMAND( UTIL_VarArgs( "map %s\n", map ));
}

edict_t *Cinema_Arrival( void )
{
	std::string spot, fire;
	if( !Arrival( &spot, &fire ) || spot.empty( )) return NULL;
	CBaseEntity *place = UTIL_FindEntityByTargetname( NULL, spot.c_str( ));
	if( !place ) ALERT( at_console, "go_map: there is no \"%s\" here\n", spot.c_str( ));
	return place ? place->edict() : NULL;
}

void Cinema_RegisterMessages( void ) { gmsgSeat = REG_USER_MSG( "Seat", -1 ); }
void Cinema_PlayerJoined( void ) { tellClient = true; }
void Cinema_MapStarted( void ) { tellClient = true; }

void Cinema_Frame( void )
{
	static float last;
	const float now = gpGlobals->time, dt = now > last && now - last < 1 ? now - last : 0;
	last = now;

	CBasePlayer *player = Player();
	std::string spot, fire;
	if( player && now > 1.3f && Arrival( &spot, &fire ))
	{
		_putenv_s( ARRIVAL, "" );
		UTIL_ScreenFadeAll( g_vecZero, 3, 0.3f, 255, FFADE_IN );
		for( size_t at = 0; at < fire.size(); )
		{
			const size_t end = Q_min( fire.find( ' ', at ), fire.size( ));
			if( end > at ) FireTargets( fire.substr( at, end - at ).c_str(), player, player, USE_TOGGLE, 0 );
			at = end + 1;
		}
	}

	for( CCineActor *a = NextActor( NULL ); a; a = NextActor( a )) if( a->m_hParent == 0 ) a->Move( dt );
	for( CCineActor *a = NextActor( NULL ); a; a = NextActor( a )) if( a->m_hParent != 0 ) a->Move( dt );
	for( CCineActor *a = NextActor( NULL ); a; a = NextActor( a )) a->UpdateMotor();

	Vector eye;
	if( Cinema_Seated( player, &eye, NULL ))
	{
		UTIL_SetOrigin( player->pev, eye - player->pev->view_ofs );
		player->pev->velocity = g_vecZero;
		player->pev->flFallVelocity = 0;
	}
	if( tellClient && player && now > 0.1f )
	{
		tellClient = false;
		SendSeat( SeatActor( ));
	}
}
