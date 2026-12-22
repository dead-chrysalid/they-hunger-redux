/*
model_viewer.cpp - look at any model in the game, and follow models that are reloaded

mob_view <model> [sequence]
  Puts a model in front of the player. Plays all its sequences in turn, or
  repeats one. It takes no part in the game: shots only report what they hit,
  animation events only report themselves. mob_anim, mob_layer and mob_remove
  work on it.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "studio.h"
#include "animation.h"
#include "player.h"
#include "model_viewer.h"

#define VIEWER_CLASS	"mob_viewer"

static void Tell( const char *format, ... )
{
	char text[256];
	va_list args;
	va_start( args, format );
	vsnprintf( text, sizeof( text ), format, args );
	va_end( args );
	g_engfuncs.pfnServerPrint( text );
}

class CModelViewer : public CBaseAnimating
{
public:
	int ObjectCaps( void ) { return CBaseAnimating::ObjectCaps() | FCAP_DONT_SAVE; }
	void Spawn( void );
	void EXPORT ViewThink( void );
	void Play( int sequence );
	void Refit( void );
	void HandleAnimEvent( MonsterEvent_t *event );
	void TraceAttack( entvars_t *attacker, float damage, Vector direction, TraceResult *tr, int type );
	int TakeDamage( entvars_t *, entvars_t *, float, int ) { return 0; }

	const studiohdr_t *Header( void ) { return (const studiohdr_t *)GET_MODEL_PTR( edict( )); }
	const mstudioseqdesc_t *Sequence( int i ) { return (const mstudioseqdesc_t *)((const byte *)Header() + Header()->seqindex ) + i; }

	BOOL	m_fRepeat;	// one sequence instead of all
	float	m_flNext;		// when the next one starts
};

LINK_ENTITY_TO_CLASS( mob_viewer, CModelViewer )

void CModelViewer::Spawn( void )
{
	PRECACHE_MODEL( (char *)STRING( pev->model ));
	SET_MODEL( edict(), STRING( pev->model ));
	if( !Header( )) return;

	pev->solid = SOLID_SLIDEBOX;
	pev->movetype = MOVETYPE_NONE;
	pev->takedamage = DAMAGE_YES;
	pev->health = 1000;
	SetBits( pev->flags, FL_MONSTER );
	InitBoneControllers();
	Refit();
	SetThink( &CModelViewer::ViewThink );
	pev->nextthink = gpGlobals->time + 0.1f;
}

// the box has to hold every sequence, or shots pass by a part that sticks out
void CModelViewer::Refit( void )
{
	Vector low = g_vecZero, high = g_vecZero;
	for( int i = 0; i < Header()->numseq; ++i )
	{
		for( int k = 0; k < 3; ++k )
		{
			low[k] = Q_min( low[k], Sequence( i )->bbmin[k] );
			high[k] = Q_max( high[k], Sequence( i )->bbmax[k] );
		}
	}
	// it turns, the box does not
	const float side = Q_max( Q_max( -low.x, high.x ), Q_max( -low.y, high.y ));
	UTIL_SetSize( pev, Vector( -side, -side, low.z ), Vector( side, side, Q_max( high.z, 1.0f )));
}

void CModelViewer::Play( int sequence )
{
	if( !Header() || sequence < 0 || sequence >= Header()->numseq ) return;
	pev->sequence = sequence;
	pev->frame = 0;
	ResetSequenceInfo();
	const mstudioseqdesc_t *desc = Sequence( sequence );
	const float duration = ( desc->numframes - 1 ) / desc->fps;
	m_flNext = gpGlobals->time + Q_max( duration, m_fSequenceLoops ? 2.5f : duration + 0.5f );
	Tell( "mob_view: %s '%s' %.2f s%s, %.0f units/s\n", STRING( pev->model ), desc->label, duration, m_fSequenceLoops ? ", loops" : "", m_flGroundSpeed );
}

void CModelViewer::ViewThink( void )
{
	pev->nextthink = gpGlobals->time + 0.1f;
	StudioFrameAdvance();
	DispatchAnimEvents();
	if( gpGlobals->time < m_flNext ) return;
	if( m_fRepeat )
	{
		if( m_fSequenceLoops ) return;
		pev->frame = 0;
		ResetSequenceInfo();
		m_flNext = gpGlobals->time + ( Sequence( pev->sequence )->numframes - 1 ) / Sequence( pev->sequence )->fps + 0.5f;
	}
	else Play(( pev->sequence + 1 ) % Header()->numseq );
}

void CModelViewer::HandleAnimEvent( MonsterEvent_t *event )
{
	Tell( "mob_view: '%s' event %d \"%s\"\n", Sequence( pev->sequence )->label, event->event, event->options ? event->options : "" );
}

void CModelViewer::TraceAttack( entvars_t *, float damage, Vector, TraceResult *tr, int )
{
	static const char *const groups[] = { "generic", "head", "chest", "stomach", "left arm", "right arm", "left leg", "right leg" };
	Tell( "mob_view: hit %s, damage %.0f\n", tr->iHitgroup >= 0 && tr->iHitgroup < (int)ARRAYSIZE( groups ) ? groups[tr->iHitgroup] : "other", damage );
	UTIL_Sparks( tr->vecEndPos );
}

static CModelViewer *NextViewer( CBaseEntity *last )
{
	while(( last = UTIL_FindEntityByClassname( last, VIEWER_CLASS )) != NULL )
		if( !FBitSet( last->pev->flags, FL_KILLME )) return (CModelViewer *)last;
	return NULL;
}

static int FindSequence( CModelViewer *viewer, const char *name )
{
	const int sequence = viewer->LookupSequence( name );
	if( sequence >= 0 ) return sequence;
	Tell( "%s has:\n", STRING( viewer->pev->model ));
	for( int i = 0; i < viewer->Header()->numseq; ++i )
		Tell( "  %s\n", viewer->Sequence( i )->label );
	return -1;
}

static void View( CBasePlayer *player )
{
	if( CMD_ARGC() < 2 )
	{
		Tell( "Usage: mob_view <model> [sequence]\n" );
		return;
	}
	char name[64];
	snprintf( name, sizeof( name ), "%s%s%s", strncmp( CMD_ARGV( 1 ), "models/", 7 ) ? "models/" : "", CMD_ARGV( 1 ), strrchr( CMD_ARGV( 1 ), '.' ) ? "" : ".glb" );
	byte *file = LOAD_FILE_FOR_ME( name, NULL );
	if( !file )
	{
		Tell( "mob_view: no file %s\n", name );
		return;
	}
	FREE_FILE( file );

	Vector forward, unused, unused2;
	UTIL_MakeVectorsPrivate( Vector( 0, player->pev->v_angle.y, 0 ), forward, unused, unused2 );
	TraceResult tr;
	const Vector eye = player->EyePosition();
	UTIL_TraceLine( eye, eye + forward * 110.0f, ignore_monsters, player->edict(), &tr );
	const Vector spot = tr.vecEndPos - forward * 8.0f;
	UTIL_TraceLine( spot, spot - Vector( 0, 0, 512 ), ignore_monsters, player->edict(), &tr );

	while( CModelViewer *old = NextViewer( NULL )) UTIL_Remove( old );
	CModelViewer *viewer = GetClassPtr( (CModelViewer *)NULL );
	viewer->pev->classname = MAKE_STRING( VIEWER_CLASS );
	viewer->pev->model = ALLOC_STRING( name );
	UTIL_SetOrigin( viewer->pev, tr.vecEndPos );
	viewer->pev->angles = Vector( 0, player->pev->v_angle.y + 180.0f, 0 );
	viewer->Spawn();
	if( !viewer->Header( ))
	{
		Tell( "mob_view: %s can't be shown, see the error above\n", name );
		UTIL_Remove( viewer );
		return;
	}
	const int sequence = CMD_ARGC() > 2 ? FindSequence( viewer, CMD_ARGV( 2 )) : -1;
	viewer->m_fRepeat = sequence >= 0;
	viewer->Play( Q_max( sequence, 0 ));
}

BOOL ModelViewer_Command( CBasePlayer *player, const char *command )
{
	if( FStrEq( command, "mob_view" ))
	{
		View( player );
		return TRUE;
	}
	CModelViewer *viewer = NextViewer( NULL );
	if( !viewer ) return FALSE;
	if( FStrEq( command, "mob_anim" ))
	{
		const int sequence = FStrEq( CMD_ARGV( 1 ), "off" ) ? 0 : FindSequence( viewer, CMD_ARGV( 1 ));
		if( sequence < 0 ) return TRUE;
		viewer->m_fRepeat = !FStrEq( CMD_ARGV( 1 ), "off" );
		viewer->Play( sequence );
		return TRUE;
	}
	if( FStrEq( command, "mob_layer" ))
	{
		viewer->PlayLayer( FindSequence( viewer, CMD_ARGV( 1 )));
		return TRUE;
	}
	if( FStrEq( command, "mob_remove" )) UTIL_Remove( viewer );
	return FALSE;	// others may want it as well
}

// The engine calls this when a .glb was changed: lengths, speeds and sizes may be different now
static void Reloaded_f( void )
{
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !e->pvPrivateData || !e->v.modelindex || !FStrEq( STRING( e->v.model ), CMD_ARGV( 1 ))) continue;
		CBaseEntity *entity = CBaseEntity::Instance( e );
		if( FClassnameIs( &e->v, VIEWER_CLASS ))
		{
			CModelViewer *viewer = (CModelViewer *)entity;
			viewer->Refit();
			viewer->Play( viewer->pev->sequence );
		}
		else if( CBaseMonster *monster = entity->MyMonsterPointer( ))
		{
			// go on from the same moment of the animation
			const float frame = monster->pev->frame;
			monster->ResetSequenceInfo();
			monster->pev->frame = frame;
		}
	}
}

void ModelViewer_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "skel_reloaded", Reloaded_f );
}
