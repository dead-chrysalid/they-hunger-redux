// A current under water that follows a path: whoever swims into it is carried along.
//
// info_current: a point of the path. "target" is the name of the next one.
//   speed   how fast the water is here, in units per second
//   radius  how far from the line it reaches here
// Between two points both change evenly. A point has no volume, so a path can wind as it likes, and it moves along
// when the area around it is moved in the map editor.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "current.h"

class CInfoCurrent : public CPointEntity
{
public:
	void KeyValue( KeyValueData *data ) override
	{
		if( FStrEq( data->szKeyName, "radius" ))
		{
			pev->scale = atof( data->szValue );
			data->fHandled = TRUE;
		}
		else CPointEntity::KeyValue( data );
	}
	void Spawn( void ) override
	{
		Precache();
		pev->solid = SOLID_NOT;
		pev->movetype = MOVETYPE_NONE;
		if( pev->speed <= 0 ) pev->speed = 200;
		if( pev->scale <= 0 ) pev->scale = 96;
	}
	void Precache( void ) override { PRECACHE_SOUND( "ambience/waterfall3.wav" ); }
	CBaseEntity *Next( void ) { return FStringNull( pev->target ) ? NULL : UTIL_FindEntityByTargetname( NULL, STRING( pev->target )); }
};

LINK_ENTITY_TO_CLASS( info_current, CInfoCurrent )

namespace
{
const char *const RUSH = "ambience/waterfall3.wav";
bool heard;			// the sound is on
float bubbles;		// when the next ones come
float heading;		// where the water went before

float Limited( float v ) { return v < 0 ? 0 : v > 1 ? 1 : v; }

struct Flow
{
	Vector velocity;
	float speed;
};

// The water at a place. False: no current there
bool FlowAt( const Vector &at, Flow *flow )
{
	CBaseEntity *from = NULL, *to = NULL;
	float best = 1, along = 0;
	for( CBaseEntity *e = NULL; ( e = UTIL_FindEntityByClassname( e, "info_current" )) != NULL; )
	{
		CBaseEntity *next = static_cast<CInfoCurrent *>( e )->Next();
		if( !next || !FClassnameIs( next->pev, "info_current" )) continue;
		const Vector line = next->pev->origin - e->pev->origin;
		const float length2 = DotProduct( line, line );
		if( length2 < 1 ) continue;
		const float t = DotProduct( at - e->pev->origin, line ) / length2;
		if( t < 0 && FStringNull( e->pev->targetname )) continue;		// before the first point
		if( t > 1 && FStringNull( next->pev->target )) continue;		// after the last one
		const float u = Limited( t );
		const float off = ( at - ( e->pev->origin + line * u )).Length() / ( e->pev->scale + ( next->pev->scale - e->pev->scale ) * u );
		if( off < best ) best = off, from = e, to = next, along = u;
	}
	if( !from ) return false;

	flow->speed = from->pev->speed + ( to->pev->speed - from->pev->speed ) * along;
	// not along the line but to a place further down: that leads around bends and back to the middle
	float ahead = 60 + flow->speed * 0.15f;
	Vector start = from->pev->origin + ( to->pev->origin - from->pev->origin ) * along, aim = to->pev->origin;
	for( int i = 0; i < 16; i++ )
	{
		const Vector line = to->pev->origin - start;
		const float length = line.Length();
		if( length >= ahead ) { aim = start + line * ( ahead / length ); break; }
		CBaseEntity *next = static_cast<CInfoCurrent *>( to )->Next();
		if( !next || !FClassnameIs( next->pev, "info_current" ))
		{
			aim = length > 1 ? to->pev->origin + line * (( ahead - length ) / length ) : to->pev->origin + ( to->pev->origin - from->pev->origin ).Normalize() * ahead;
			break;
		}
		ahead -= length;
		start = aim = to->pev->origin;
		from = to;
		to = next;
	}
	flow->velocity = ( aim - at ).Normalize() * flow->speed;
	return true;
}
}

void Current_Reset( void )
{
	heard = false;
	bubbles = 0;
}

void Current_Player( CBasePlayer *player )
{
	entvars_t *pev = player->pev;
	Flow flow;
	const bool carried = pev->waterlevel >= 2 && pev->movetype == MOVETYPE_WALK && player->IsAlive() && FlowAt( player->Center(), &flow );
	if( !carried )
	{
		if( heard ) STOP_SOUND( player->edict(), CHAN_STATIC, RUSH );
		heard = false;
		return;
	}

	// Water slows a swimmer by "friction" of what they are faster than the water. The game only knows water that stands
	// still, so what is missing is added here.
	const float dt = Q_min( gpGlobals->frametime, 0.05f );
	pev->velocity = pev->velocity + flow.velocity * ( CVAR_GET_FLOAT( "sv_friction" ) * dt );
	pev->flags &= ~FL_ONGROUND;

	// The view turns with the bends, on top of what the player does with the mouse
	const float yaw = UTIL_VecToYaw( flow.velocity );
	if( heard && flow.speed > 150 )
	{
		const float turn = UTIL_AngleDiff( yaw, heading );
		if( fabs( turn ) < 30 )
		{
			pev->avelocity.y = ( pev->fixangle == 2 ? pev->avelocity.y : 0 ) + turn;
			pev->fixangle = 2;
		}
	}
	heading = yaw;

	const float strength = Limited( flow.speed / 600 );
	EMIT_SOUND_DYN( player->edict(), CHAN_STATIC, RUSH, 0.15f + 0.85f * strength, ATTN_NORM, heard ? SND_CHANGE_VOL | SND_CHANGE_PITCH : 0, 70 + (int)( 30 * strength ));
	heard = true;
	if( gpGlobals->time >= bubbles || bubbles > gpGlobals->time + 1 )
	{
		bubbles = gpGlobals->time + 0.12f;
		const Vector way = flow.velocity.Normalize(), eye = pev->origin + pev->view_ofs;
		UTIL_BubbleTrail( eye + way * 90 + Vector( RANDOM_FLOAT( -30, 30 ), RANDOM_FLOAT( -30, 30 ), -30 ), eye + way * ( 120 + flow.speed * 0.4f ), 2 + (int)( 6 * strength ));
		pev->punchangle = pev->punchangle + Vector( RANDOM_FLOAT( -1, 1 ), RANDOM_FLOAT( -1, 1 ), RANDOM_FLOAT( -1.5f, 1.5f )) * strength;
	}
}
