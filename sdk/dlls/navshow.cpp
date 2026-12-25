// While nav_show is on: the way of the monster that the player looks at, for cl_dll/navdraw.cpp
#include "navmesh.h"
#include "monsters.h"
#include "player.h"
#include "schedule.h"

static int gmsgNavWay;

void NavShow_LinkMessages( void )
{
	gmsgNavWay = REG_USER_MSG( "NavWay", -1 );	// count, points with what happens there, text
}

static CBaseMonster *LookedAt( CBasePlayer *pPlayer )
{
	UTIL_MakeVectors( pPlayer->pev->v_angle );
	const Vector eyes = pPlayer->EyePosition(), forward = gpGlobals->v_forward;
	CBaseMonster *pBest = NULL;
	float best = 0.95f;
	CBaseEntity *pEntity = NULL;
	while(( pEntity = UTIL_FindEntityInSphere( pEntity, eyes, 3000 )))
	{
		CBaseMonster *pMonster = pEntity->MyMonsterPointer();
		if( !pMonster || pMonster == pPlayer || !pMonster->IsAlive() || ( pMonster->pev->effects & EF_NODRAW )) continue;
		const float ahead = DotProduct(( pMonster->Center() - eyes ).Normalize(), forward );
		if( ahead > best ) best = ahead, pBest = pMonster;
	}
	return pBest;
}

void NavShow_Frame( void )
{
	static float next;
	if( gpGlobals->time < next && next < gpGlobals->time + 1 ) return;
	next = gpGlobals->time + 0.2f;
	if( !gmsgNavWay || !CVAR_GET_FLOAT( "nav_show" )) return;
	CBasePlayer *pPlayer = (CBasePlayer *)UTIL_PlayerByIndex( 1 );
	if( !pPlayer ) return;
	CBaseMonster *pMonster = LookedAt( pPlayer );
	if( !pMonster ) return;

	int first = pMonster->m_iRouteIndex, count = 0;
	while( first + count < ROUTE_SIZE && pMonster->m_Route[first + count].iType ) count++;
	const int kinds = count ? pMonster->m_Route[first].iType : 0;
	char text[180];
	snprintf( text, sizeof( text ), "%s: %s%s|to you: %.90s", STRING( pMonster->pev->classname ),
		!count ? "goes nowhere" : kinds & bits_MF_NAV ? "way of the navmesh" : kinds & bits_MF_TO_NODE ? "way of the nodes" : "straight on",
		Nav_IsCareful( pMonster ) ? ", careful after it got stuck" : "", Nav_Ready( pMonster ) ? Nav_Why( pMonster, pPlayer->pev->origin + pPlayer->pev->mins ) : "it does not use the navmesh" );
	MESSAGE_BEGIN( MSG_ONE, gmsgNavWay, NULL, pPlayer->pev );
		WRITE_BYTE( count ? count + 1 : 0 );
		if( count )
		{
			WRITE_COORD( pMonster->pev->origin.x );
			WRITE_COORD( pMonster->pev->origin.y );
			WRITE_COORD( pMonster->pev->origin.z );
			WRITE_BYTE( 0 );
		}
		for( int i = first; i < first + count; i++ )
		{
			const WayPoint_t &w = pMonster->m_Route[i];
			WRITE_COORD( w.vecLocation.x );
			WRITE_COORD( w.vecLocation.y );
			WRITE_COORD( w.vecLocation.z );
			WRITE_BYTE( !( w.iType & bits_MF_NAV ) ? 0 : w.iType & bits_MF_NAV_DOOR ? 1 : w.iType & bits_MF_NAV_DROP ? 2 : 0 );
		}
		WRITE_STRING( text );
	MESSAGE_END();
}
