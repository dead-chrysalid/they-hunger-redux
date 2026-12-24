// Fire on the server: what burns, what it spreads to, whom it hurts, when it goes out.
//
// Fire lives in places on surfaces ("cells"). A place has fuel lying on it, or burns, or has burnt.
// A burning place looks around itself along its surface, up walls and around corners, and sets on fire
// what can burn there: the kinds come from HungerRedux/fire_materials.txt. All places are in one
// entity, fire_manager, which exists only on maps with fire and is saved with them. The client is told
// about places when something about them changes ("FireCell", "FireEnt") and does the rest: moving
// flames, light, sound of the fire (sdk/cl_dll/fire_fx.cpp, engine/ref/gl/gl_fire.c).
//
// For maps: docs/fire.md. For testing: fire_test.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "player.h"
#include "schedule.h"
#include "soundent.h"
#include "animation.h"
#include "func_break.h"
#include "gamerules.h"
#include "fire.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

extern cvar_t *g_enable_cheats;
extern Vector g_vecAttackDir;
extern char TEXTURETYPE_Find( char *name );

namespace
{
const int MAX_CELLS = 640;		// shared/fire_fx.h has the same number
const int MAX_BURNERS = 64;
const int MAX_PARENTS = 64;
const int MAX_KINDS = 24;
const int MAX_RULES = 512;
const int MAX_ZONES = 64;
const int NO_PARENT = 255;
const float TICK = 0.1f;
const float ENDLESS = 1e6f;

enum { CELL_FREE = 0, CELL_FUEL, CELL_BURNING, CELL_ASH };
enum
{
	CF_SKY = 1,		// rain falls on it
	CF_PLAYER = 2,		// the player is to blame
	CF_KEPT = 4,		// belongs to an env_fire
	CF_DIRTY = 8
};

// saved as it is: a change of the layout needs a new CELLS_VERSION
struct Cell
{
	float origin[3];	// on a moving thing: in its space
	float normal[3];
	float age;		// seconds in this state
	float life;		// how long it burns
	float fuse;		// fuel: seconds until it catches fire by itself, 0: not at all
	float vigor;		// 1..0: how much it still wants to spread
	float radius;
	float height;
	float heat;		// fuel: 0..1, it burns at 1
	unsigned char state, kind, parent, flags;
	unsigned char burn, scorch, fuel, sent;	// what the client was told, 0..255
	int owner;		// entity index of its env_fire
};
const int CELLS_VERSION = 1;
const int CELLS_PER_FIELD = 160;

struct Kind
{
	char name[24];
	float life;	// seconds a place burns
	float spread;	// tries per second to set the next place on fire
	float loss;	// how much of the wish to spread is gone with each place
	float height, radius;
	float smoke, scorch;
};

enum { RULE_TEXTURE, RULE_SOUND, RULE_ENTITY };
struct Rule
{
	int type;
	char pattern[48];
	int kind;	// -1: never burns
};

Kind g_kinds[MAX_KINDS];
int g_kindCount;
Rule g_rules[MAX_RULES];
int g_ruleCount;
int g_kindFuel, g_kindWood;

EHANDLE g_zones[MAX_ZONES];
int g_zoneCount;

int gmsgFireCell, gmsgFireEnt;

cvar_t sv_fire = { "sv_fire", "1", FCVAR_SERVER };
cvar_t sv_fire_cells = { "sv_fire_cells", "192", FCVAR_SERVER };	// burning at the same time
cvar_t sv_fire_spread = { "sv_fire_spread", "1", FCVAR_SERVER };
cvar_t sv_fire_time = { "sv_fire_time", "1", FCVAR_SERVER };
cvar_t sv_fire_damage = { "sv_fire_damage", "10", FCVAR_SERVER };	// a second, in the flames
cvar_t sv_fire_player_time = { "sv_fire_player_time", "2", FCVAR_SERVER };	// burns on for
cvar_t sv_fire_monster_time = { "sv_fire_monster_time", "10", FCVAR_SERVER };
cvar_t sv_fire_monster_damage = { "sv_fire_monster_damage", "11", FCVAR_SERVER };	// a second
cvar_t sv_fire_panic = { "sv_fire_panic", "1", FCVAR_SERVER };	// the living run about
cvar_t sv_fire_undead_speed = { "sv_fire_undead_speed", "0.625", FCVAR_SERVER };	// how fast the burning dead still walk
cvar_t sv_fire_rain = { "sv_fire_rain", "-1", FCVAR_SERVER };	// -1: the map's weather

float Clamp01( float v ) { return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v ); }
unsigned char ToByte( float v ) { return (unsigned char)( Clamp01( v ) * 255.0f + 0.5f ); }
Vector ToVector( const float *v ) { return Vector( v[0], v[1], v[2] ); }

//=========================================================
// kinds and what is of them
//=========================================================
int FindKind( const char *name )
{
	for( int i = 0; i < g_kindCount; ++i )
	{
		if( !stricmp( g_kinds[i].name, name ))
			return i;
	}
	return -1;
}

Kind *SetKind( const char *name, float life, float spread, float loss, float height, float radius, float smoke, float scorch )
{
	int i = FindKind( name );
	if( i < 0 )
	{
		if( g_kindCount >= MAX_KINDS )
			return NULL;
		i = g_kindCount++;
	}
	Kind &k = g_kinds[i];
	strncpy( k.name, name, sizeof( k.name ) - 1 );
	k.name[sizeof( k.name ) - 1] = 0;
	k.life = life; k.spread = spread; k.loss = loss;
	k.height = height; k.radius = radius;
	k.smoke = smoke; k.scorch = scorch;
	return &k;
}

void AddRule( int type, const char *pattern, const char *kind )
{
	if( g_ruleCount >= MAX_RULES )
		return;
	const int found = FindKind( kind );
	if( found < 0 && stricmp( kind, "none" ))
	{
		ALERT( at_console, "fire_materials.txt: there is no kind \"%s\"\n", kind );
		return;
	}
	Rule &r = g_rules[g_ruleCount++];
	r.type = type;
	r.kind = found;
	strncpy( r.pattern, pattern, sizeof( r.pattern ) - 1 );
	r.pattern[sizeof( r.pattern ) - 1] = 0;
}

// * stands for anything
bool Matches( const char *pattern, const char *name )
{
	for( ; *pattern; ++pattern, ++name )
	{
		if( *pattern == '*' )
		{
			if( !pattern[1] )
				return true;
			for( ; *name; ++name )
			{
				if( Matches( pattern + 1, name ))
					return true;
			}
			return false;
		}
		if( tolower( (unsigned char)*pattern ) != tolower( (unsigned char)*name ))
			return false;
	}
	return *name == 0;
}

// -2: no rule
int FindRule( int type, const char *name )
{
	for( int i = g_ruleCount - 1; i >= 0; --i ) // the last one wins
	{
		if( g_rules[i].type == type && Matches( g_rules[i].pattern, name ))
			return g_rules[i].kind;
	}
	return -2;
}

void LoadMaterials( void )
{
	g_kindCount = g_ruleCount = 0;
	//       name     life  spread loss   height radius smoke scorch
	SetKind( "fuel",  15,   0.0f,  0.0f,  64,    16,    0.6f, 0.75f );
	SetKind( "grass", 5,    1.0f,  0.08f, 36,    22,    0.35f, 0.7f );
	SetKind( "wood",  26,   0.24f, 0.16f, 60,    16,    0.7f, 1.0f );
	SetKind( "cloth", 12,   0.7f,  0.10f, 48,    15,    0.8f, 0.9f );
	SetKind( "paper", 6,    1.1f,  0.10f, 30,    13,    0.4f, 0.9f );
	SetKind( "hay",   13,   1.3f,  0.07f, 62,    18,    0.6f, 1.0f );
	AddRule( RULE_SOUND, "W", "wood" );

	int length = 0;
	char *file = (char *)LOAD_FILE_FOR_ME( "fire_materials.txt", &length );
	if( file )
	{
		const char *p = file;
		while( *p )
		{
			char line[256];
			int n = 0;
			while( *p && *p != '\n' )
			{
				if( n < (int)sizeof( line ) - 1 && *p != '\r' )
					line[n++] = *p;
				++p;
			}
			if( *p )
				++p;
			line[n] = 0;
			if( char *comment = strstr( line, "//" ))
				*comment = 0;
			char what[24], name[48], kind[24];
			float v[7];
			if( sscanf( line, "kind %23s %f %f %f %f %f %f %f", name, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6] ) == 8 )
				SetKind( name, v[0], v[1], v[2], v[3], v[4], v[5], v[6] );
			else if( sscanf( line, "%23s %47s %23s", what, name, kind ) == 3 )
			{
				if( !stricmp( what, "texture" ))
					AddRule( RULE_TEXTURE, name, kind );
				else if( !stricmp( what, "sound" ))
					AddRule( RULE_SOUND, name, kind );
				else if( !stricmp( what, "entity" ))
					AddRule( RULE_ENTITY, name, kind );
				else
					ALERT( at_console, "fire_materials.txt: what is \"%s\"?\n", line );
			}
		}
		FREE_FILE( file );
	}
	g_kindFuel = FindKind( "fuel" );
	g_kindWood = FindKind( "wood" );
}

// what m_iFlammable of an entity says: -1 never, 0 nothing, 1 burns, 2 + n of the kind n.
int EntityKind( CBaseEntity *entity )
{
	if( entity->m_iFlammable < 0 )
		return -1;
	if( entity->m_iFlammable >= 2 && entity->m_iFlammable - 2 < g_kindCount )
		return entity->m_iFlammable - 2;
	const int rule = FindRule( RULE_ENTITY, STRING( entity->pev->classname ));
	if( rule != -2 )
		return rule;
	return entity->m_iFlammable == 1 ? g_kindWood : -2;
}

char TextureSound( const char *name )
{
	char clean[64];
	if( *name == '-' || *name == '+' )
		name += 2;
	if( *name == '{' || *name == '!' || *name == '~' || *name == ' ' )
		name++;
	strncpy( clean, name, sizeof( clean ) - 1 );
	clean[sizeof( clean ) - 1] = 0;
	if( strlen( clean ) > CBTEXTURENAMEMAX - 1 )
		clean[CBTEXTURENAMEMAX - 1] = 0;
	return TEXTURETYPE_Find( clean );
}

int TextureKind( const char *name )
{
	int kind = FindRule( RULE_TEXTURE, name );
	if( kind != -2 )
		return kind;
	const char sound[2] = { TextureSound( name ), 0 };
	kind = FindRule( RULE_SOUND, sound );
	return kind == -2 ? -1 : kind;
}

bool IsSky( const TraceResult &tr, const Vector &from, const Vector &to )
{
	if( tr.flFraction == 1.0f )
		return true;
	if( UTIL_PointContents( tr.vecEndPos ) == CONTENTS_SKY )
		return true;
	float a[3], b[3];
	from.CopyToArray( a );
	to.CopyToArray( b );
	const char *name = TRACE_TEXTURE( tr.pHit ? tr.pHit : ENT( 0 ), a, b );
	return name && !strnicmp( name, "sky", 3 );
}

bool Wet( const Vector &spot )
{
	const int c = UTIL_PointContents( spot );
	return c == CONTENTS_WATER || c == CONTENTS_SLIME;
}

float Rain( void )
{
	if( sv_fire_rain.value >= 0.0f )
		return Clamp01( sv_fire_rain.value );
	// the renderer has the weather; there is none in the tests without a picture
	cvar_t *rain = CVAR_GET_POINTER( "rt_weather_rain" );
	return rain ? Clamp01( rain->value ) : 0.0f;
}

BOOL NameIs( CBaseEntity *entity, const char *name )
{
	return FStrEq( STRING( entity->pev->classname ), name );
}
}

//=========================================================
// fire_manager: all fire of a map
//=========================================================
class CFireManager : public CPointEntity
{
public:
	void Spawn( void );
	void Precache( void );
	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	void Tick( void );
	void Send( void );
	void Forget( void ) { m_fClear = TRUE; m_iNextSend = 0; }

	int FreeCell( void );
	int Near( const Vector &spot, float distance, bool withFuel );
	int Add( const Vector &spot, const Vector &normal, int kind, int state, CBaseEntity *parent, float vigor, bool player );
	void Light( int index, float life = 0.0f );
	void Out( int index, bool hiss );
	bool TryPlace( const TraceResult &tr, const Vector &from, const Vector &to, float vigor, bool force, bool player );
	bool Spread( int index );
	Vector World( const Cell &cell ) const;
	Vector WorldNormal( const Cell &cell ) const;
	int Parent( CBaseEntity *entity );
	int SurfaceKind( const TraceResult &tr, const Vector &from, const Vector &to );
	int BurningCount( void ) const { return m_iBurning; }

	void Places( void );
	void Parents( void );
	void Touching( void );
	void Burners( void );
	int Burner( CBaseEntity *entity, bool make );
	void Hurt( CBaseEntity *victim, float damage, bool player );
	entvars_t *Blame( bool player );
	void Sound( const Vector &spot, const char *name, float volume, float every, float &next );

	Cell m_cells[MAX_CELLS];
	int m_iVersion;
	int m_iHigh;		// cells from here on are free
	EHANDLE m_hParents[MAX_PARENTS];
	float m_flParentTime[MAX_PARENTS];	// seconds it has burnt

	EHANDLE m_hBurners[MAX_BURNERS];
	float m_flBurn[MAX_BURNERS];		// seconds left
	float m_flLevel[MAX_BURNERS];		// 0..1
	float m_flScorch[MAX_BURNERS];		// 0..1
	float m_flNextHurt[MAX_BURNERS];
	float m_flNextPanic[MAX_BURNERS];
	float m_flNextScream[MAX_BURNERS];
	int m_iBurnerFlags[MAX_BURNERS];	// 1: the player did it, 2: it runs, 4: it walks slower

	EHANDLE m_hPlayerHurt;
	float m_flNextTick;
	float m_flNextTouch;

	// not saved
	int m_iBurning;
	int m_iNextSend;
	int m_iCatchUp;		// messages in which more is sent
	BOOL m_fClear;
	int m_iSentBurner[MAX_BURNERS];		// entity, or 0
	unsigned char m_iSentLevel[MAX_BURNERS], m_iSentScorch[MAX_BURNERS];
	float m_flNextIgniteSound, m_flNextHiss, m_flNextDanger;
	float m_flRain;
};

LINK_ENTITY_TO_CLASS( fire_manager, CFireManager )

#define CELLS( n ) { FIELD_CHARACTER, "m_cells" #n, (int)( offsetof( CFireManager, m_cells ) + n * CELLS_PER_FIELD * sizeof( Cell )), \
	(short)( CELLS_PER_FIELD * sizeof( Cell )), 0 }

TYPEDESCRIPTION CFireManager::m_SaveData[] =
{
	CELLS( 0 ), CELLS( 1 ), CELLS( 2 ), CELLS( 3 ),
	DEFINE_FIELD( CFireManager, m_iVersion, FIELD_INTEGER ),
	DEFINE_FIELD( CFireManager, m_iHigh, FIELD_INTEGER ),
	DEFINE_ARRAY( CFireManager, m_hParents, FIELD_EHANDLE, MAX_PARENTS ),
	DEFINE_ARRAY( CFireManager, m_flParentTime, FIELD_FLOAT, MAX_PARENTS ),
	DEFINE_ARRAY( CFireManager, m_hBurners, FIELD_EHANDLE, MAX_BURNERS ),
	DEFINE_ARRAY( CFireManager, m_flBurn, FIELD_FLOAT, MAX_BURNERS ),
	DEFINE_ARRAY( CFireManager, m_flLevel, FIELD_FLOAT, MAX_BURNERS ),
	DEFINE_ARRAY( CFireManager, m_flScorch, FIELD_FLOAT, MAX_BURNERS ),
	DEFINE_ARRAY( CFireManager, m_iBurnerFlags, FIELD_INTEGER, MAX_BURNERS ),
};

int CFireManager::Save( CSave &save )
{
	if( !CPointEntity::Save( save ))
		return 0;
	return save.WriteFields( "CFireManager", this, m_SaveData, ARRAYSIZE( m_SaveData ));
}

static CFireManager *g_fire;	// NULL as long as nothing has burnt

int CFireManager::Restore( CRestore &restore )
{
	if( !CPointEntity::Restore( restore ))
		return 0;
	const int result = restore.ReadFields( "CFireManager", this, m_SaveData, ARRAYSIZE( m_SaveData ));
	if( m_iVersion != CELLS_VERSION )
	{
		memset( m_cells, 0, sizeof( m_cells ));
		m_iHigh = 0;
		m_iVersion = CELLS_VERSION;
	}
	m_fClear = TRUE;
	g_fire = this;
	return result;
}

void CFireManager::Spawn( void )
{
	Precache();
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	m_iVersion = CELLS_VERSION;
	m_fClear = TRUE;
}

static const char *g_screamsHuman[] = { "fire/scream_human1.wav", "fire/scream_human2.wav", "fire/scream_human3.wav" };
static const char *g_screamsZombie[] = { "fire/scream_zombie1.wav", "fire/scream_zombie2.wav", "fire/scream_zombie3.wav" };

void CFireManager::Precache( void )
{
	PRECACHE_SOUND( "fire/ignite1.wav" );
	PRECACHE_SOUND( "fire/ignite2.wav" );
	PRECACHE_SOUND( "fire/hiss1.wav" );
	PRECACHE_SOUND( "fire/loop_small.wav" );
	PRECACHE_SOUND( "fire/loop_large.wav" );
	PRECACHE_SOUND( "fire/loop_body.wav" );
	PRECACHE_SOUND_ARRAY( g_screamsHuman );
	PRECACHE_SOUND_ARRAY( g_screamsZombie );
}

static CFireManager *Manager( bool make )
{
	if( g_fire && ( g_fire->pev->flags & FL_KILLME ))
		g_fire = NULL;
	if( !g_fire && make && sv_fire.value )
	{
		// the sounds were precached with the world, this only spawns an entity
		edict_t *e = CREATE_NAMED_ENTITY( MAKE_STRING( "fire_manager" ));
		if( FNullEnt( e ))
			return NULL;
		DispatchSpawn( e );
		g_fire = (CFireManager *)CBaseEntity::Instance( e );
	}
	return g_fire;
}

//=========================================================
// places
//=========================================================
Vector CFireManager::World( const Cell &cell ) const
{
	const Vector v = ToVector( cell.origin );
	if( cell.parent == NO_PARENT )
		return v;
	CBaseEntity *parent = ( (EHANDLE &)m_hParents[cell.parent] );
	if( !parent )
		return v;
	Vector f, r, u;
	UTIL_MakeVectorsPrivate( parent->pev->angles, f, r, u );
	return parent->pev->origin + f * v.x - r * v.y + u * v.z;
}

Vector CFireManager::WorldNormal( const Cell &cell ) const
{
	const Vector v = ToVector( cell.normal );
	if( cell.parent == NO_PARENT )
		return v;
	CBaseEntity *parent = ( (EHANDLE &)m_hParents[cell.parent] );
	if( !parent )
		return v;
	Vector f, r, u;
	UTIL_MakeVectorsPrivate( parent->pev->angles, f, r, u );
	return f * v.x - r * v.y + u * v.z;
}

int CFireManager::Parent( CBaseEntity *entity )
{
	int free = -1;
	for( int i = 0; i < MAX_PARENTS; ++i )
	{
		CBaseEntity *known = m_hParents[i];
		if( known == entity )
			return i;
		if( !known && free < 0 )
		{
			bool used = false; // its cells go first (Parents)
			for( int c = 0; c < m_iHigh && !used; ++c )
				used = m_cells[c].state != CELL_FREE && m_cells[c].parent == i;
			if( !used )
				free = i;
		}
	}
	if( free >= 0 )
	{
		m_hParents[free] = entity;
		m_flParentTime[free] = 0.0f;
	}
	return free;
}

int CFireManager::FreeCell( void )
{
	for( int i = 0; i < MAX_CELLS; ++i )
	{
		if( m_cells[i].state == CELL_FREE )
		{
			m_iHigh = Q_max( m_iHigh, i + 1 );
			return i;
		}
	}
	// the oldest burnt place is forgotten
	int oldest = -1;
	for( int i = 0; i < MAX_CELLS; ++i )
	{
		if( m_cells[i].state == CELL_ASH && ( oldest < 0 || m_cells[i].age > m_cells[oldest].age ))
			oldest = i;
	}
	return oldest;
}

// the place nearest to this spot, or -1
int CFireManager::Near( const Vector &spot, float distance, bool withFuel )
{
	int best = -1;
	float least = distance * distance;
	for( int i = 0; i < m_iHigh; ++i )
	{
		const Cell &c = m_cells[i];
		if( c.state == CELL_FREE || ( c.state == CELL_FUEL && !withFuel ))
			continue;
		const Vector d = World( c ) - spot;
		const float square = DotProduct( d, d );
		if( square < least )
		{
			least = square;
			best = i;
		}
	}
	return best;
}

int CFireManager::SurfaceKind( const TraceResult &tr, const Vector &from, const Vector &to )
{
	CBaseEntity *hit = CBaseEntity::Instance( tr.pHit );
	if( hit && tr.pHit != ENT( 0 ))
	{
		const int kind = EntityKind( hit );
		if( kind != -2 )
			return kind;
		CBreakable *breakable = dynamic_cast<CBreakable *>( hit );
		if( breakable && ( breakable->m_Material == matMetal || breakable->m_Material == matGlass || breakable->m_Material == matUnbreakableGlass ))
			return -1;
		if( breakable && breakable->m_Material == matWood )
			return g_kindWood;
	}
	for( int i = 0; i < g_zoneCount; ++i )
	{
		CBaseEntity *zone = g_zones[i];
		const Vector &p = tr.vecEndPos;
		if( zone && p.x >= zone->pev->absmin.x && p.y >= zone->pev->absmin.y && p.z >= zone->pev->absmin.z &&
			p.x <= zone->pev->absmax.x && p.y <= zone->pev->absmax.y && p.z <= zone->pev->absmax.z )
			return zone->m_iFlammable < 0 ? -1 : ( zone->m_iFlammable >= 2 ? zone->m_iFlammable - 2 : g_kindWood );
	}
	float a[3], b[3];
	const Vector dir = ( to - from ).Normalize();
	( tr.vecEndPos - dir * 4.0f ).CopyToArray( a );
	( tr.vecEndPos + dir * 8.0f ).CopyToArray( b );
	const char *name = TRACE_TEXTURE( tr.pHit ? tr.pHit : ENT( 0 ), a, b );
	if( !name )
		return -1;
	if( !strnicmp( name, "sky", 3 ))
		return -1;
	return TextureKind( name );
}

int CFireManager::Add( const Vector &spot, const Vector &normal, int kind, int state, CBaseEntity *parent, float vigor, bool player )
{
	if( kind < 0 || kind >= g_kindCount || Wet( spot + normal * 3.0f ))
		return -1;
	if( state == CELL_BURNING && m_iBurning >= (int)sv_fire_cells.value )
		return -1;
	const int i = FreeCell();
	if( i < 0 )
		return -1;
	Cell &c = m_cells[i];
	const Kind &k = g_kinds[kind];
	memset( &c, 0, sizeof( c ));
	c.parent = NO_PARENT;
	Vector at = spot, up = normal;
	if( parent && parent->pev != VARS( ENT( 0 )))
	{
		const int slot = Parent( parent );
		if( slot < 0 )
			return -1;
		c.parent = (unsigned char)slot;
		Vector f, r, u;
		UTIL_MakeVectorsPrivate( parent->pev->angles, f, r, u );
		const Vector d = spot - parent->pev->origin;
		at = Vector( DotProduct( d, f ), -DotProduct( d, r ), DotProduct( d, u ));
		up = Vector( DotProduct( normal, f ), -DotProduct( normal, r ), DotProduct( normal, u ));
	}
	at.CopyToArray( c.origin );
	up.CopyToArray( c.normal );
	c.kind = (unsigned char)kind;
	c.state = CELL_FUEL;
	c.vigor = vigor;
	c.radius = k.radius * RANDOM_FLOAT( 0.85f, 1.2f );
	c.height = k.height * RANDOM_FLOAT( 0.7f, 1.25f );
	c.fuel = kind == g_kindFuel ? 255 : 0;
	c.flags = CF_DIRTY | ( player ? CF_PLAYER : 0 );

	TraceResult tr;
	const Vector from = spot + normal * 4.0f, to = from + Vector( 0, 0, 8192 );
	UTIL_TraceLine( from, to, ignore_monsters, NULL, &tr );
	if( IsSky( tr, from, to ))
		c.flags |= CF_SKY;
	if( state == CELL_BURNING )
		Light( i );
	return i;
}

void CFireManager::Light( int index, float life )
{
	Cell &c = m_cells[index];
	const Kind &k = g_kinds[c.kind];
	const Vector at = World( c );
	c.state = CELL_BURNING;
	c.age = 0.0f;
	c.life = ( life > 0.0f ? life : k.life * RANDOM_FLOAT( 0.7f, 1.3f )) * Q_max( 0.05f, sv_fire_time.value );
	c.burn = 255;
	c.flags |= CF_DIRTY;
	m_iBurning++;
	Sound( at, RANDOM_LONG( 0, 1 ) ? "fire/ignite1.wav" : "fire/ignite2.wav", c.kind == g_kindFuel ? 0.9f : 0.45f, 0.5f, m_flNextIgniteSound );
}

void CFireManager::Out( int index, bool hiss )
{
	Cell &c = m_cells[index];
	if( c.state == CELL_BURNING )
	{
		if( hiss )
			Sound( World( c ), "fire/hiss1.wav", 0.7f, 0.25f, m_flNextHiss );
		c.scorch = ToByte( g_kinds[c.kind].scorch * Clamp01( 0.25f + c.age / 4.0f ));
		c.state = CELL_ASH;
	}
	else if( c.state == CELL_FUEL )
		c.state = CELL_FREE;
	c.burn = 0;
	c.fuel = 0;
	c.age = 0.0f;
	c.flags |= CF_DIRTY;
}

void CFireManager::Sound( const Vector &spot, const char *name, float volume, float every, float &next )
{
	if( gpGlobals->time < next && next - gpGlobals->time < 10.0f )
		return;
	next = gpGlobals->time + every * RANDOM_FLOAT( 0.8f, 1.4f );
	UTIL_EmitAmbientSound( ENT( 0 ), spot, name, volume, ATTN_NORM, 0, RANDOM_LONG( 92, 108 ));
}

// fire reaches the spot where this trace ended
bool CFireManager::TryPlace( const TraceResult &tr, const Vector &from, const Vector &to, float vigor, bool force, bool player )
{
	if( tr.fAllSolid || tr.fStartSolid || tr.flFraction == 1.0f )
		return false;
	int kind = SurfaceKind( tr, from, to );
	if( kind < 0 && force )
		kind = g_kindWood;
	const float gap = kind >= 0 ? g_kinds[kind].radius : g_kinds[g_kindFuel].radius;
	const int close = Near( tr.vecEndPos, gap * 1.15f, true );
	if( close >= 0 )
	{
		if( m_cells[close].state != CELL_FUEL )
			return false;
		if( m_iBurning >= (int)sv_fire_cells.value )
			return false;
		Light( close );
		return true;
	}
	if( kind < 0 )
		return false;
	return Add( tr.vecEndPos, tr.vecPlaneNormal, kind, CELL_BURNING, CBaseEntity::Instance( tr.pHit ), vigor, player ) >= 0;
}

bool CFireManager::Spread( int index )
{
	const Cell &c = m_cells[index];
	const Kind &k = g_kinds[c.kind];
	const Vector at = World( c ), n = WorldNormal( c );
	const float vigor = c.vigor - k.loss * RANDOM_FLOAT( 0.6f, 1.4f );
	const bool player = ( c.flags & CF_PLAYER ) != 0;

	Vector dir( RANDOM_FLOAT( -1, 1 ), RANDOM_FLOAT( -1, 1 ), RANDOM_FLOAT( -1, 1 ) + 0.55f );
	dir = dir - n * DotProduct( dir, n );
	if( dir.Length() < 0.05f )
		return false;
	dir = dir.Normalize();
	const float step = c.radius * RANDOM_FLOAT( 1.2f, 1.7f );

	TraceResult tr;
	const Vector a = at + n * 6.0f, b = a + dir * step;
	UTIL_TraceLine( a, b, ignore_monsters, NULL, &tr );
	if( tr.fStartSolid )
		return false;
	if( tr.flFraction < 1.0f )
		return TryPlace( tr, a, b, vigor, false, player );	// up a wall
	const Vector d = b - n * 22.0f;
	UTIL_TraceLine( b, d, ignore_monsters, NULL, &tr );
	if( tr.flFraction < 1.0f )
		return TryPlace( tr, b, d, vigor, false, player );	// further on the same surface
	const Vector e = d - dir * step;
	UTIL_TraceLine( d, e, ignore_monsters, NULL, &tr );		// around the edge
	return TryPlace( tr, d, e, vigor, false, player );
}

void CFireManager::Places( void )
{
	m_iBurning = 0;
	int high = 0;
	for( int i = 0; i < m_iHigh; ++i )
	{
		if( m_cells[i].state == CELL_BURNING )
			m_iBurning++;
		if( m_cells[i].state != CELL_FREE )
			high = i + 1;
	}
	for( int i = high; i < m_iHigh; ++i ) // freed ones, the client must know
	{
		if( m_cells[i].flags & CF_DIRTY )
			high = i + 1;
	}
	m_iHigh = high;
	const int turn = (int)( gpGlobals->time / TICK );

	for( int i = 0; i < m_iHigh; ++i )
	{
		Cell &c = m_cells[i];
		if( c.state == CELL_FREE )
			continue;
		c.age += TICK;
		if( c.state == CELL_ASH )
			continue;
		const Vector at = World( c );
		if((( turn + i ) % 8 ) == 0 && Wet( at + WorldNormal( c ) * 3.0f ))
		{
			Out( i, true );
			continue;
		}
		const float rain = ( c.flags & CF_SKY ) ? m_flRain : 0.0f;

		if( c.state == CELL_FUEL )
		{
			if( c.fuse > 0.0f )
			{
				c.fuse -= TICK;
				if( c.fuse <= 0.0f )
				{
					c.fuse = 0.0f;
					Light( i, c.life );
				}
				continue;
			}
			// a flame next to it lights it
			if((( turn + i ) % 2 ) == 0 && m_iBurning > 0 )
			{
				const float reach = c.radius * 2.1f;
				float heat = 0.0f;
				for( int j = 0; j < m_iHigh; ++j )
				{
					const Cell &o = m_cells[j];
					if( o.state != CELL_BURNING || o.age < 0.12f )
						continue;
					const Vector d = World( o ) - at;
					if( fabs( d.x ) < reach && fabs( d.y ) < reach && fabs( d.z ) < reach + 10.0f && DotProduct( d, d ) < reach * reach )
						heat += 1.0f;
				}
				c.heat += heat * 0.45f;
				if( c.heat >= 1.0f )
					Light( i, c.life );
			}
			continue;
		}

		// burning
		const Kind &k = g_kinds[c.kind];
		const float hurry = 1.0f + rain * ( c.kind == g_kindFuel ? 2.0f : 5.0f );
		if( c.life < ENDLESS )
			c.age += TICK * ( hurry - 1.0f );
		if( c.age >= c.life )
		{
			Out( i, rain > 0.2f && RANDOM_LONG( 0, 2 ) == 0 );
			continue;
		}
		// it burns down over the last third
		float level = c.life < ENDLESS ? Clamp01(( 1.0f - c.age / c.life ) / 0.38f ) : 1.0f;
		level = ( 0.25f + 0.75f * level ) * ( 1.0f - 0.45f * rain );
		const unsigned char burn = ToByte( level );
		const unsigned char scorch = ToByte( k.scorch * Clamp01( c.age / Q_min( 8.0f, c.life * 0.6f )));
		const unsigned char fuel = c.kind == g_kindFuel ? ToByte( Clamp01( 1.3f - 1.3f * c.age / c.life )) : 0;
		if( abs( burn - c.burn ) > 36 || abs( scorch - c.scorch ) > 60 || abs( fuel - c.fuel ) > 60 )
		{
			c.burn = burn;
			c.scorch = scorch;
			c.fuel = fuel;
			c.flags |= CF_DIRTY;
		}
		const float wish = k.spread * sv_fire_spread.value * TICK * ( 1.0f - Clamp01( rain * 1.6f )) * Clamp01( c.age ) * 2.0f;
		if( c.kind == g_kindFuel )
		{
			// fuel does not spread by itself, but it sets on fire what it lies on or runs against
			if( RANDOM_FLOAT( 0, 1 ) < 0.5f * TICK * sv_fire_spread.value * ( 1.0f - rain ))
			{
				c.vigor = 1.0f;
				Spread( i );
			}
		}
		else if( c.vigor > 0.0f && RANDOM_FLOAT( 0, 1 ) < wish )
			Spread( i );
	}
}

// what is attached to doors, crates and other things
void CFireManager::Parents( void )
{
	int burning[MAX_PARENTS];
	bool player[MAX_PARENTS];
	memset( burning, 0, sizeof( burning ));
	memset( player, 0, sizeof( player ));
	for( int i = 0; i < m_iHigh; ++i )
	{
		Cell &c = m_cells[i];
		if( c.state == CELL_FREE || c.parent == NO_PARENT )
			continue;
		CBaseEntity *parent = m_hParents[c.parent];
		if( !parent || ( parent->pev->effects & EF_NODRAW ) || ( parent->pev->flags & FL_KILLME ) || parent->pev->solid == SOLID_NOT )
		{
			// it is gone: what burnt on it falls down, its burnt places are gone, too
			const bool burnt = c.state == CELL_BURNING;
			const Vector at = parent ? World( c ) : ToVector( c.origin );
			const bool blame = ( c.flags & CF_PLAYER ) != 0;
			Out( i, false );
			c.state = CELL_FREE;
			c.scorch = 0;
			if( burnt )
			{
				TraceResult tr;
				UTIL_TraceLine( at, at - Vector( 0, 0, 160 ), ignore_monsters, parent ? parent->edict() : NULL, &tr );
				if( !tr.fStartSolid && tr.flFraction < 1.0f && Near( tr.vecEndPos, 14.0f, true ) < 0 )
				{
					const int n = Add( tr.vecEndPos, tr.vecPlaneNormal, g_kindWood, CELL_BURNING, CBaseEntity::Instance( tr.pHit ), 0.2f, blame );
					if( n >= 0 )
						m_cells[n].life = RANDOM_FLOAT( 4.0f, 9.0f );
				}
			}
			continue;
		}
		if( c.state == CELL_BURNING )
		{
			burning[c.parent]++;
			player[c.parent] |= ( c.flags & CF_PLAYER ) != 0;
		}
	}
	for( int i = 0; i < MAX_PARENTS; ++i )
	{
		CBaseEntity *parent = m_hParents[i];
		if( !parent || !burning[i] )
			continue;
		m_flParentTime[i] += TICK * Q_min( 3.0f, 0.5f + 0.25f * burning[i] );
		CBreakable *breakable = dynamic_cast<CBreakable *>( parent );
		if( !breakable || !breakable->IsBreakable() || parent->pev->takedamage == DAMAGE_NO )
			continue;
		if( m_flParentTime[i] > 11.0f || breakable->Explodable() )
		{
			// burnt through
			UTIL_SetOrigin( pev, ( parent->pev->absmin + parent->pev->absmax ) * 0.5f );
			parent->TakeDamage( pev, Blame( player[i] ), parent->pev->health + 1.0f, DMG_BURN );
		}
	}
}

entvars_t *CFireManager::Blame( bool player )
{
	CBaseEntity *one = player ? UTIL_PlayerByIndex( 1 ) : NULL;
	return one ? one->pev : VARS( ENT( 0 ));
}

//=========================================================
// whom it hurts
//=========================================================
BOOL Fire_CanBurn( CBaseEntity *entity )
{
	if( !entity || entity->m_iFlammable < 0 || ( entity->pev->effects & EF_NODRAW ) || ( entity->pev->flags & ( FL_KILLME | FL_GODMODE | FL_NOTARGET )) == FL_KILLME )
		return FALSE;
	if( entity->IsPlayer() )
		return entity->IsAlive();
	const int kind = EntityKind( entity );
	if( kind == -1 )
		return FALSE;
	if( kind >= 0 )
		return entity->pev->modelindex != 0;
	CBaseMonster *monster = entity->MyMonsterPointer();
	if( !monster || !( entity->pev->flags & FL_MONSTER ) || entity->pev->modelindex == 0 )
		return FALSE;
	if( monster->m_MonsterState == MONSTERSTATE_SCRIPT || ( entity->IsAlive() && entity->pev->takedamage == DAMAGE_NO ))
		return FALSE;
	const int c = entity->Classify();
	return c != CLASS_MACHINE && c != CLASS_NONE && c != CLASS_INSECT;
}

int CFireManager::Burner( CBaseEntity *entity, bool make )
{
	int free = -1, burnt = -1;
	for( int i = 0; i < MAX_BURNERS; ++i )
	{
		CBaseEntity *known = m_hBurners[i];
		if( known == entity )
			return i;
		if( !known )
		{
			if( free < 0 )
				free = i;
		}
		else if( m_flBurn[i] <= 0.0f && burnt < 0 )
			burnt = i;
	}
	if( !make )
		return -1;
	const int i = free >= 0 ? free : burnt;
	if( i < 0 )
		return -1;
	m_hBurners[i] = entity;
	m_flBurn[i] = m_flLevel[i] = m_flScorch[i] = 0.0f;
	m_flNextHurt[i] = m_flNextPanic[i] = m_flNextScream[i] = 0.0f;
	m_iBurnerFlags[i] = 0;
	return i;
}

void CFireManager::Hurt( CBaseEntity *victim, float damage, bool player )
{
	// the body falls the way it ran
	Vector ahead = victim->pev->velocity;
	ahead.z = 0.0f;
	if( ahead.Length() < 10.0f )
	{
		UTIL_MakeVectorsPrivate( victim->pev->angles, ahead, NULL, NULL );
		ahead.z = 0.0f;
	}
	UTIL_SetOrigin( pev, victim->Center() - ahead.Normalize() * 32.0f );
	// Blame matters for a kill only: until then the player would hear a hit marker with each tick.
	const bool kill = victim->pev->health <= damage;
	victim->TakeDamage( pev, Blame( player && kill && !victim->IsPlayer() ), damage, DMG_BURN | DMG_NEVERGIB );
}

// who stands in the flames
void CFireManager::Touching( void )
{
	if( gpGlobals->time < m_flNextTouch && m_flNextTouch - gpGlobals->time < 5.0f )
		return;
	const float every = 0.3f;
	m_flNextTouch = gpGlobals->time + every;
	if( !m_iBurning )
		return;

	static Vector spots[MAX_CELLS];
	static int which[MAX_CELLS];
	int count = 0;
	Vector low( 1e9f, 1e9f, 1e9f ), high( -1e9f, -1e9f, -1e9f );
	for( int i = 0; i < m_iHigh; ++i )
	{
		if( m_cells[i].state != CELL_BURNING || m_cells[i].burn < 60 )
			continue;
		spots[count] = World( m_cells[i] );
		for( int k = 0; k < 3; ++k )
		{
			low[k] = Q_min( low[k], spots[count][k] - 48.0f );
			high[k] = Q_max( high[k], spots[count][k] + 80.0f );
		}
		which[count++] = i;
	}
	if( !count )
		return;
	if( gpGlobals->time >= m_flNextDanger || m_flNextDanger - gpGlobals->time > 5.0f )
	{
		m_flNextDanger = gpGlobals->time + 0.6f;
		CSoundEnt::InsertSound( bits_SOUND_DANGER, spots[RANDOM_LONG( 0, count - 1 )], 140, 0.6f );
	}

	for( int e = 1; e < gpGlobals->maxEntities; ++e )
	{
		edict_t *edict = INDEXENT( e );
		if( !edict || edict->free || !edict->pvPrivateData )
			continue;
		const entvars_t &v = edict->v;
		if( v.absmax.x < low.x || v.absmax.y < low.y || v.absmax.z < low.z ||
			v.absmin.x > high.x || v.absmin.y > high.y || v.absmin.z > high.z )
			continue;
		const bool living = ( v.flags & ( FL_MONSTER | FL_CLIENT )) != 0;
		CBaseEntity *entity = CBaseEntity::Instance( edict );
		if( !entity || ( !living && v.takedamage == DAMAGE_NO && entity->m_iFlammable <= 0 ))
			continue;
		float heat = 0.0f;
		bool player = false;
		for( int i = 0; i < count; ++i )
		{
			const Cell &c = m_cells[which[i]];
			const float reach = c.radius * 0.8f;
			const Vector &p = spots[i];
			const float dx = Q_max( Q_max( v.absmin.x - p.x, p.x - v.absmax.x ), 0.0f );
			const float dy = Q_max( Q_max( v.absmin.y - p.y, p.y - v.absmax.y ), 0.0f );
			if( dx * dx + dy * dy > reach * reach || v.absmin.z > p.z + c.height * 0.75f || v.absmax.z < p.z - 6.0f )
				continue;
			heat += c.burn / 255.0f;
			player |= ( c.flags & CF_PLAYER ) != 0;
		}
		if( heat < 0.2f )
			continue;

		if( !living && v.solid == SOLID_BSP )
		{
			// what blows up does so in a fire
			CBreakable *breakable = dynamic_cast<CBreakable *>( entity );
			if( breakable && breakable->Explodable() && v.takedamage != DAMAGE_NO && entity->m_iFlammable >= 0 )
			{
				UTIL_SetOrigin( pev, entity->Center() );
				entity->TakeDamage( pev, Blame( player ), 12.0f * every, DMG_BURN );
			}
			continue;
		}
		if( !Fire_CanBurn( entity ))
			continue;
		const bool alive = entity->IsAlive() != FALSE;
		if( alive )
			Hurt( entity, sv_fire_damage.value * every * Q_min( 1.0f, 0.4f + 0.3f * heat ), player );
		if( entity->pev->waterlevel < 2 )
		{
			const float time = entity->IsPlayer() ? sv_fire_player_time.value : ( entity->IsAlive() ? sv_fire_monster_time.value : 5.0f );
			const int b = Burner( entity, true );
			if( b >= 0 )
			{
				// a burnt body does not burn for ever
				if( entity->IsAlive() || m_flScorch[b] < 0.95f )
					m_flBurn[b] = Q_max( m_flBurn[b], time );
				if( player )
					m_iBurnerFlags[b] |= 1;
			}
		}
	}
}

static bool IsZombie( CBaseEntity *entity )
{
	const char *name = STRING( entity->pev->classname );
	return strstr( name, "zomb" ) || strstr( name, "zgrunt" ) || strstr( name, "bullsquid" ) || strstr( name, "th_" );
}

// The dead do not mind burning. The class does not tell: many of them are cops and soldiers with another model.
static bool IsUndead( CBaseEntity *entity )
{
	static const char *const names[] = { "zomb", "zgrunt", "skeleton", "islave", "th_fatty", "th_executioner", "th_dog", "/fatty", "/executioner", "/dog." };
	const char *name = STRING( entity->pev->classname ), *model = STRING( entity->pev->model );
	for( int i = 0; i < (int)ARRAYSIZE( names ); ++i )
	{
		if( strstr( name, names[i] ) || strstr( model, names[i] ))
			return true;
	}
	return false;
}

static bool IsHuman( CBaseEntity *entity )
{
	const int c = entity->Classify();
	return c == CLASS_HUMAN_PASSIVE || c == CLASS_HUMAN_MILITARY || c == CLASS_PLAYER_ALLY;
}

void CFireManager::Burners( void )
{
	for( int i = 0; i < MAX_BURNERS; ++i )
	{
		CBaseEntity *entity = m_hBurners[i];
		if( !entity || ( entity->pev->effects & EF_NODRAW ) || ( entity->pev->flags & FL_KILLME ))
		{
			if( entity )
				m_hBurners[i] = NULL;
			m_flBurn[i] = m_flLevel[i] = m_flScorch[i] = 0.0f;
			continue;
		}
		const bool player = entity->IsPlayer() != FALSE;
		if( player && !entity->IsAlive() )
			m_flBurn[i] = Q_min( m_flBurn[i], 4.0f );
		if( m_flBurn[i] <= 0.0f )
		{
			m_flLevel[i] = Q_max( 0.0f, m_flLevel[i] - TICK * 1.2f );
			if( player )
				m_flScorch[i] = 0.0f;
			continue;
		}
		const Vector at = entity->Center();
		const bool alive = entity->IsAlive() != FALSE;
		if( entity->pev->waterlevel >= 2 || Wet( at ) || ( player && entity->pev->waterlevel >= 1 ))
		{
			Sound( at, "fire/hiss1.wav", 1.0f, 0.4f, m_flNextHiss );
			m_flBurn[i] = 0.0f;
			continue;
		}
		float hurry = 1.0f;
		if( m_flRain > 0.05f )
		{
			TraceResult tr;
			const Vector to = at + Vector( 0, 0, 8192 );
			UTIL_TraceLine( at, to, ignore_monsters, entity->edict(), &tr );
			if( IsSky( tr, at, to ))
				hurry += 2.5f * m_flRain;
		}
		m_flBurn[i] -= TICK * hurry;
		const float wanted = Clamp01( m_flBurn[i] / ( player ? 1.0f : 3.0f )) * ( player ? 0.5f : 1.0f );
		m_flLevel[i] += Q_max( -TICK * 1.5f, Q_min( TICK * 1.8f, wanted - m_flLevel[i] ));
		if( !player )
			m_flScorch[i] = Q_min( 1.0f, m_flScorch[i] + TICK * m_flLevel[i] / 6.0f );

		if( alive && gpGlobals->time >= m_flNextHurt[i] )
		{
			m_flNextHurt[i] = gpGlobals->time + 0.5f;
			Hurt( entity, ( player ? sv_fire_damage.value * 0.4f : sv_fire_monster_damage.value ) * 0.5f, ( m_iBurnerFlags[i] & 1 ) != 0 );
			if( !entity->IsAlive() || entity->pev->deadflag != DEAD_NO )
			{
				// the body burns on for a while
				m_flBurn[i] = RANDOM_FLOAT( 7.0f, 11.0f );
				entity->pev->framerate = 1.0f;
				continue;
			}
		}
		if( alive && !player && gpGlobals->time >= m_flNextScream[i] )
		{
			const char *scream = IsHuman( entity ) ? g_screamsHuman[RANDOM_LONG( 0, 2 )] : ( IsZombie( entity ) ? g_screamsZombie[RANDOM_LONG( 0, 2 )] : NULL );
			m_flNextScream[i] = gpGlobals->time + RANDOM_FLOAT( 1.8f, 3.4f );
			if( scream )
				EMIT_SOUND_DYN( entity->edict(), CHAN_VOICE, scream, 1.0f, ATTN_NORM, 0, RANDOM_LONG( 90, 110 ));
		}
		// what it runs over burns, too
		if( m_flLevel[i] > 0.4f && RANDOM_FLOAT( 0, 1 ) < TICK * ( player ? 0.3f : 1.2f ))
		{
			TraceResult tr;
			const Vector from( at.x + RANDOM_FLOAT( -14, 14 ), at.y + RANDOM_FLOAT( -14, 14 ), at.z );
			const Vector to = from - Vector( 0, 0, 80 );
			UTIL_TraceLine( from, to, ignore_monsters, entity->edict(), &tr );
			TryPlace( tr, from, to, 0.6f, false, ( m_iBurnerFlags[i] & 1 ) != 0 );
		}
	}
}

//=========================================================
// what the burning do: the living panic, the dead come on, slower
//=========================================================
static Task_t tlFirePanic[] =
{
	{ TASK_STOP_MOVING, 0 },
	{ TASK_RUN_PATH, 0 },
	{ TASK_GET_PATH_TO_LASTPOSITION, 0 },
	{ TASK_RUN_PATH, 0 },
	{ TASK_WAIT_FOR_MOVEMENT, 0 },
};

static Schedule_t slFirePanic[] =
{
	{ tlFirePanic, ARRAYSIZE( tlFirePanic ), 0, 0, "FirePanic" },
};

void Fire_MonsterThink( CBaseMonster *monster )
{
	if( !g_fire )
		return;
	const int i = g_fire->Burner( monster, false );
	if( i < 0 )
		return;
	if( IsUndead( monster ))
	{
		// it comes for the player who set it on fire, or who stands there and watches
		CBaseEntity *player = UTIL_PlayerByIndex( 1 );
		if( g_fire->m_flBurn[i] > 0.0f && monster->m_hEnemy == 0 && monster->IsAlive() && monster->pev->deadflag == DEAD_NO && player &&
			( monster->m_MonsterState == MONSTERSTATE_IDLE || monster->m_MonsterState == MONSTERSTATE_ALERT ) &&
			!( monster->pev->spawnflags & SF_MONSTER_PRISONER ) && player->IsAlive() && !( player->pev->flags & FL_NOTARGET ) &&
			( player->pev->origin - monster->pev->origin ).Length() < 1200.0f && monster->IRelationship( player ) > R_NO && monster->FVisible( player ))
		{
			monster->m_hEnemy = player;
			monster->m_vecEnemyLKP = player->pev->origin;
			monster->SetConditions( bits_COND_NEW_ENEMY );
			monster->m_IdealMonsterState = MONSTERSTATE_COMBAT;
		}
		return;
	}
	const bool panic = sv_fire_panic.value && g_fire->m_flBurn[i] > 0.0f && monster->IsAlive() && monster->pev->deadflag == DEAD_NO &&
		monster->m_MonsterState != MONSTERSTATE_SCRIPT && monster->m_MonsterState != MONSTERSTATE_PRONE &&
		monster->pev->movetype == MOVETYPE_STEP;
	if( !panic )
	{
		if( g_fire->m_iBurnerFlags[i] & 2 )
		{
			g_fire->m_iBurnerFlags[i] &= ~2;
			if( monster->IsAlive() && monster->pev->deadflag == DEAD_NO )
			{
				monster->pev->framerate = 1.0f;
				monster->ClearSchedule();
			}
		}
		return;
	}
	g_fire->m_iBurnerFlags[i] |= 2;
	const bool arrived = monster->m_pSchedule != slFirePanic || monster->MovementIsComplete();
	if( arrived || gpGlobals->time >= g_fire->m_flNextPanic[i] )
	{
		// away from here, anywhere: the way that leads furthest of a few; now and then to the enemy
		Vector best = monster->pev->origin;
		float furthest = 0.0f;
		CBaseEntity *enemy = monster->m_hEnemy;
		const bool attack = enemy && RANDOM_LONG( 0, 3 ) == 0;
		for( int n = 0; n < 6; ++n )
		{
			float yaw = RANDOM_FLOAT( 0, 360 );
			if( n < 3 )
				yaw = monster->pev->angles.y + RANDOM_FLOAT( -110, 110 );
			if( attack && n < 2 )
				yaw = UTIL_VecToYaw( enemy->pev->origin - monster->pev->origin ) + RANDOM_FLOAT( -15, 15 );
			Vector dir( cos( yaw * M_PI / 180.0 ), sin( yaw * M_PI / 180.0 ), 0 );
			const float wanted = RANDOM_FLOAT( 90, 260 );
			const Vector goal = monster->pev->origin + dir * wanted;
			float distance = 0.0f;
			const int result = monster->CheckLocalMove( monster->pev->origin, goal, NULL, &distance );
			if( result == LOCALMOVE_VALID )
				distance = wanted;
			if( distance < 40.0f )
				continue;
			if( attack && n < 2 )
				distance += 400.0f;
			if( distance > furthest )
			{
				furthest = distance;
				best = monster->pev->origin + dir * Q_min( wanted, Q_max( 32.0f, ( attack && n < 2 ? distance - 400.0f : distance ) - 12.0f ));
			}
		}
		g_fire->m_flNextPanic[i] = gpGlobals->time + RANDOM_FLOAT( 0.7f, 1.7f );
		if( furthest > 0.0f )
		{
			monster->m_vecLastPosition = best;
			monster->ChangeSchedule( slFirePanic );
		}
	}
	// those who only walk hurry
	const float speed = monster->LookupActivity( ACT_RUN ) == ACTIVITY_NOT_AVAILABLE ? 2.1f : 1.25f;
	if( monster->m_pSchedule == slFirePanic )
		monster->pev->framerate = speed;
}

void Fire_MonsterPace( CBaseMonster *monster )
{
	const int i = g_fire ? g_fire->Burner( monster, false ) : -1;
	if( i < 0 || !IsUndead( monster ))
		return;
	const Activity activity = monster->m_Activity;
	const bool walks = activity == ACT_WALK || activity == ACT_RUN || activity == ACT_WALK_HURT || activity == ACT_RUN_HURT ||
		activity == ACT_WALK_SCARED || activity == ACT_RUN_SCARED;
	if( !walks || !monster->IsAlive() || monster->pev->deadflag != DEAD_NO )
		return;		// a blow is as fast as ever
	// The animation and the way it covers both follow the frame rate, so the feet do not slide. It is sent in
	// steps of 1/16: anything between them would be walked faster or slower than it is seen
	const float speed = floor( Q_max( 0.25f, Q_min( 1.0f, sv_fire_undead_speed.value )) * 16.0f ) / 16.0f;
	if( g_fire->m_flBurn[i] > 0.0f )
	{
		if( monster->pev->framerate >= 0.99f && speed < 1.0f )
		{
			monster->pev->framerate = Q_min( 0.9375f, floor( monster->pev->framerate * speed * 16.0f ) / 16.0f );
			g_fire->m_iBurnerFlags[i] |= 4;
		}
	}
	else if( g_fire->m_iBurnerFlags[i] & 4 )
	{
		g_fire->m_iBurnerFlags[i] &= ~4;
		if( monster->pev->framerate < 0.99f )
			monster->pev->framerate = 1.0f;
	}
}

//=========================================================
// the clock, and what the client is told
//=========================================================
void CFireManager::Tick( void )
{
	if( gpGlobals->time < m_flNextTick && m_flNextTick - gpGlobals->time < 1.0f )
		return;
	m_flNextTick = gpGlobals->time + TICK;
	m_flRain = Rain();
	Places();
	Parents();
	Touching();
	Burners();
}

void CFireManager::Send( void )
{
	if( !gmsgFireCell )
		return;
	CBasePlayer *player = (CBasePlayer *)UTIL_PlayerByIndex( 1 );
	if( !player || !player->pev )
		return;
	if( m_fClear )
	{
		m_fClear = FALSE;
		m_iCatchUp = MAX_CELLS / 100 + 1;
		MESSAGE_BEGIN( MSG_ALL, gmsgFireCell );
			WRITE_BYTE( 0 );
		MESSAGE_END();
		for( int i = 0; i < m_iHigh; ++i )
			m_cells[i].flags |= CF_DIRTY;
		memset( m_iSentBurner, 0, sizeof( m_iSentBurner ));
	}
	// everything at once would be a large message, but after loading a game nobody should wait for it
	int budget = m_iCatchUp > 0 ? 100 : 24;
	if( m_iCatchUp > 0 )
		--m_iCatchUp;
	for( int n = 0; n < m_iHigh && budget > 0; ++n )
	{
		const int i = ( m_iNextSend + n ) % m_iHigh;
		Cell &c = m_cells[i];
		if( !( c.flags & CF_DIRTY ))
			continue;
		c.flags &= ~CF_DIRTY;
		--budget;
		if( budget == 0 )
			m_iNextSend = i + 1;
		MESSAGE_BEGIN( MSG_ALL, gmsgFireCell );
		if( c.state == CELL_FREE )
		{
			WRITE_BYTE( 2 );
			WRITE_SHORT( i );
		}
		else
		{
			const Kind &k = g_kinds[c.kind < g_kindCount ? c.kind : 0];
			CBaseEntity *parent = c.parent == NO_PARENT ? NULL : (CBaseEntity *)m_hParents[c.parent];
			WRITE_BYTE( 1 );
			WRITE_SHORT( i );
			WRITE_SHORT( parent ? parent->entindex() : 0 );
			WRITE_COORD( c.origin[0] );
			WRITE_COORD( c.origin[1] );
			WRITE_COORD( c.origin[2] );
			for( int a = 0; a < 3; ++a )
				WRITE_CHAR( (int)( c.normal[a] * 127.0f ));
			WRITE_BYTE( (int)Q_min( 255.0f, c.radius * 4.0f ));
			WRITE_BYTE( (int)Q_min( 255.0f, c.height * 2.0f ));
			WRITE_BYTE( c.state == CELL_BURNING ? c.burn : 0 );
			WRITE_BYTE( ToByte( k.smoke ));
			WRITE_BYTE( c.scorch );
			WRITE_BYTE( c.fuel );
		}
		MESSAGE_END();
	}
	budget = 12;
	for( int i = 0; i < MAX_BURNERS && budget > 0; ++i )
	{
		CBaseEntity *entity = m_hBurners[i];
		const int index = entity ? entity->entindex() : 0;
		const unsigned char level = ToByte( m_flLevel[i] ), scorch = ToByte( m_flScorch[i] );
		if( m_iSentBurner[i] && m_iSentBurner[i] != index )
		{
			// somebody else has the number by now, or nobody
			MESSAGE_BEGIN( MSG_ALL, gmsgFireEnt );
				WRITE_SHORT( m_iSentBurner[i] );
				WRITE_BYTE( 0 );
				WRITE_BYTE( 0 );
			MESSAGE_END();
			m_iSentBurner[i] = 0;
			--budget;
		}
		if( !index || ( !level && !scorch && !m_iSentBurner[i] ))
			continue;
		if( m_iSentBurner[i] == index && abs( level - m_iSentLevel[i] ) < 24 && abs( scorch - m_iSentScorch[i] ) < 24 &&
			( level != 0 ) == ( m_iSentLevel[i] != 0 ) && ( scorch == 255 ) == ( m_iSentScorch[i] == 255 ))
			continue;
		m_iSentBurner[i] = index;
		m_iSentLevel[i] = level;
		m_iSentScorch[i] = scorch;
		MESSAGE_BEGIN( MSG_ALL, gmsgFireEnt );
			WRITE_SHORT( index );
			WRITE_BYTE( level );
			WRITE_BYTE( scorch );
		MESSAGE_END();
		--budget;
	}
}

void Fire_Frame( void )
{
	CFireManager *fire = Manager( false );
	if( !fire )
		return;
	fire->Tick();
	fire->Send();
}

void Fire_Resend( void )
{
	if( g_fire )
		g_fire->Forget();
}

void Fire_LinkMessages( void )
{
	gmsgFireCell = REG_USER_MSG( "FireCell", -1 );
	gmsgFireEnt = REG_USER_MSG( "FireEnt", 4 );
}

//=========================================================
// for the rest of the game
//=========================================================
int Fire_Ignite( const Vector &spot, float radius, CBaseEntity *attacker )
{
	CFireManager *fire = Manager( true );
	if( !fire )
		return 0;
	const bool player = attacker && attacker->IsPlayer();
	int count = 0;
	for( int i = 0; i < fire->m_iHigh; ++i )
	{
		Cell &c = fire->m_cells[i];
		if( c.state == CELL_FUEL && ( fire->World( c ) - spot ).Length() < radius + c.radius )
		{
			if( player )
				c.flags |= CF_PLAYER;
			fire->Light( i, c.life );
			++count;
		}
	}
	const int tries = 6 + (int)( radius * radius / 250.0f );
	for( int i = 0; i < Q_min( tries, 60 ); ++i )
	{
		Vector dir( RANDOM_FLOAT( -1, 1 ), RANDOM_FLOAT( -1, 1 ), RANDOM_FLOAT( -1.4f, 0.6f ));
		if( i == 0 )
			dir = Vector( 0, 0, -1 );
		const Vector from = spot + Vector( 0, 0, 2 ), to = from + dir.Normalize() * ( radius + 4.0f );
		TraceResult tr;
		UTIL_TraceLine( from, to, ignore_monsters, attacker ? attacker->edict() : NULL, &tr );
		if( fire->TryPlace( tr, from, to, 1.0f, false, player ))
			++count;
	}
	return count;
}

int Fire_Spill( const Vector &spot, const Vector &normal, int places, BOOL lit, CBaseEntity *attacker )
{
	CFireManager *fire = Manager( true );
	if( !fire )
		return 0;
	const bool player = attacker && attacker->IsPlayer();
	edict_t *skip = attacker ? attacker->edict() : NULL;
	const float gap = g_kinds[g_kindFuel].radius * 1.25f;
	Vector centre = spot + normal * 5.0f;
	TraceResult tr;
	int count = 0;

	Vector right, up, n = normal;
	for( int round = 0; round < 2; ++round )
	{
		const bool wall = round == 0 && n.z < 0.6f;
		int here = wall ? places / 4 : places - count;	// most of it runs down to the ground
		if( round == 1 && ( count >= places || normal.z >= 0.6f ))
			break;
		if( round == 1 )
		{
			UTIL_TraceLine( centre, centre - Vector( 0, 0, 512 ), ignore_monsters, skip, &tr );
			if( tr.fStartSolid || tr.flFraction == 1.0f )
				break;
			n = tr.vecPlaneNormal;
			centre = tr.vecEndPos + n * 5.0f;
		}
		right = CrossProduct( n, fabs( n.z ) < 0.9f ? Vector( 0, 0, 1 ) : Vector( 1, 0, 0 )).Normalize();
		up = CrossProduct( right, n );
		const float turn = RANDOM_FLOAT( 0, 6.28f );
		// a sunflower's pattern, a little ragged
		for( int i = 0; i < here * 2 && here > 0; ++i )
		{
			if( i >= here && count >= places )
				break;
			const float r = gap * 0.62f * sqrt( (float)i ) * RANDOM_FLOAT( 0.88f, 1.12f ), a = turn + i * 2.39996f;
			const Vector to = centre + right * ( cos( a ) * r ) + up * ( sin( a ) * r );
			UTIL_TraceLine( centre, to, ignore_monsters, skip, &tr );
			if( tr.fStartSolid )
				continue;
			Vector at = tr.vecEndPos, face = tr.vecPlaneNormal;
			CBaseEntity *on = CBaseEntity::Instance( tr.pHit );
			if( tr.flFraction == 1.0f )
			{
				// down to the surface; over an edge it falls
				const Vector end = wall ? to - n * 14.0f : to - Vector( 0, 0, 200 );
				UTIL_TraceLine( to, end, ignore_monsters, skip, &tr );
				if( tr.fStartSolid || tr.flFraction == 1.0f )
					continue;
				at = tr.vecEndPos;
				face = tr.vecPlaneNormal;
				on = CBaseEntity::Instance( tr.pHit );
			}
			const int close = fire->Near( at, gap * 0.62f, true );
			if( close >= 0 && fire->m_cells[close].state != CELL_ASH )
			{
				// more fuel for what burns there
				fire->m_cells[close].age *= 0.3f;
				continue;
			}
			if( close >= 0 )
				fire->m_cells[close].state = CELL_FREE;
			const int cell = fire->Add( at, face, g_kindFuel, CELL_FUEL, on, 1.0f, player );
			if( cell < 0 )
				continue;
			Cell &c = fire->m_cells[cell];
			// the middle is deeper and burns longer
			const float outside = Clamp01( r / ( gap * 0.62f * sqrt( (float)Q_max( here, 1 )) + 1.0f ));
			c.life = g_kinds[g_kindFuel].life * ( 1.15f - 0.55f * outside ) * RANDOM_FLOAT( 0.85f, 1.15f );
			c.radius *= 1.1f - 0.25f * outside;
			c.height *= 1.25f - 0.5f * outside;
			if( lit )
				c.fuse = 0.02f + r / 260.0f + RANDOM_FLOAT( 0.0f, 0.12f );
			if( ++count >= places )
				break;
			if( wall && i >= here )
				break;
		}
	}
	return count;
}

void Fire_Extinguish( const Vector &spot, float radius )
{
	if( !g_fire )
		return;
	for( int i = 0; i < g_fire->m_iHigh; ++i )
	{
		if( g_fire->m_cells[i].state == CELL_BURNING && ( g_fire->World( g_fire->m_cells[i] ) - spot ).Length() < radius )
			g_fire->Out( i, true );
	}
	for( int i = 0; i < MAX_BURNERS; ++i )
	{
		CBaseEntity *entity = g_fire->m_hBurners[i];
		if( entity && ( entity->Center() - spot ).Length() < radius )
			g_fire->m_flBurn[i] = 0.0f;
	}
}

void Fire_Blast( const Vector &spot, float radius, CBaseEntity *attacker )
{
	if( !sv_fire.value || g_pGameRules->IsMultiplayer() )
		return;
	Fire_Ignite( spot, Q_min( 72.0f, radius * 0.3f ), attacker );
}

void Fire_BurnEntity( CBaseEntity *entity, float seconds, CBaseEntity *attacker )
{
	if( !Fire_CanBurn( entity ) || entity->pev->waterlevel >= 2 )
		return;
	CFireManager *fire = Manager( true );
	const int i = fire ? fire->Burner( entity, true ) : -1;
	if( i < 0 )
		return;
	fire->m_flBurn[i] = Q_max( fire->m_flBurn[i], seconds );
	if( attacker && attacker->IsPlayer() )
		fire->m_iBurnerFlags[i] |= 1;
}

BOOL Fire_IsBurning( CBaseEntity *entity )
{
	const int i = g_fire ? g_fire->Burner( entity, false ) : -1;
	return i >= 0 && g_fire->m_flBurn[i] > 0.0f;
}

float Fire_Scorch( CBaseEntity *entity )
{
	const int i = g_fire ? g_fire->Burner( entity, false ) : -1;
	return i >= 0 ? g_fire->m_flScorch[i] : 0.0f;
}

void Fire_CopyScorch( CBaseEntity *from, CBaseEntity *to )
{
	const int i = g_fire && from && to ? g_fire->Burner( from, false ) : -1;
	if( i < 0 || g_fire->m_flScorch[i] <= 0.0f )
		return;
	const float scorch = g_fire->m_flScorch[i], burn = g_fire->m_flBurn[i];
	const int n = g_fire->Burner( to, true );
	if( n < 0 )
		return;
	g_fire->m_flScorch[n] = scorch;
	g_fire->m_flBurn[n] = Q_min( burn, 5.0f );
}

BOOL Fire_KeyValue( CBaseEntity *entity, KeyValueData *pkvd )
{
	if( !FStrEq( pkvd->szKeyName, "flammable" ))
		return FALSE;
	if( !g_kindCount )
		LoadMaterials();
	const int kind = FindKind( pkvd->szValue );
	if( kind >= 0 )
		entity->m_iFlammable = 2 + kind;
	else if( FStrEq( pkvd->szValue, "none" ) || FStrEq( pkvd->szValue, "0" ))
		entity->m_iFlammable = -1;
	else
		entity->m_iFlammable = 1;
	pkvd->fHandled = TRUE;
	return TRUE;
}

//=========================================================
// for maps
//=========================================================
// func_fire_zone: everything inside is of the kind in "flammable", whatever its texture is ("0": nothing
// burns here)
class CFireZone : public CPointEntity
{
public:
	void Spawn( void )
	{
		pev->solid = SOLID_NOT;
		pev->movetype = MOVETYPE_NONE;
		SET_MODEL( ENT( pev ), STRING( pev->model ));
		pev->effects |= EF_NODRAW;
	}
};
LINK_ENTITY_TO_CLASS( func_fire_zone, CFireZone )

// env_fire: a fire that burns at this place.
//   radius  how far it reaches, 0: one flame
//   burntime  seconds, 0: until it is put out or switched off
//   flags 1: starts lit. Rain and water put it out
// env_fuel: a puddle of fuel, waiting for a flame
//   places  how large
class CEnvFire : public CPointEntity
{
public:
	void Spawn( void );
	void Precache( void ) { UTIL_PrecacheOther( "fire_manager" ); }
	void KeyValue( KeyValueData *pkvd );
	void EXPORT StartThink( void );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void Start( CBaseEntity *attacker );
	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
	float m_flRadius;
	float m_flTime;
	int m_iPlaces;
	BOOL m_fOn;
};
LINK_ENTITY_TO_CLASS( env_fire, CEnvFire )
LINK_ENTITY_TO_CLASS( env_fuel, CEnvFire )

TYPEDESCRIPTION CEnvFire::m_SaveData[] =
{
	DEFINE_FIELD( CEnvFire, m_flRadius, FIELD_FLOAT ),
	DEFINE_FIELD( CEnvFire, m_flTime, FIELD_FLOAT ),
	DEFINE_FIELD( CEnvFire, m_iPlaces, FIELD_INTEGER ),
	DEFINE_FIELD( CEnvFire, m_fOn, FIELD_BOOLEAN ),
};
IMPLEMENT_SAVERESTORE( CEnvFire, CPointEntity )

void CEnvFire::KeyValue( KeyValueData *pkvd )
{
	pkvd->fHandled = TRUE;
	if( FStrEq( pkvd->szKeyName, "radius" ))
		m_flRadius = atof( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "burntime" ))
		m_flTime = atof( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "places" ))
		m_iPlaces = atoi( pkvd->szValue );
	else
		CPointEntity::KeyValue( pkvd );
}

void CEnvFire::Spawn( void )
{
	Precache();
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	if( NameIs( this, "env_fuel" ) || ( pev->spawnflags & 1 ) || FStringNull( pev->targetname ))
	{
		SetThink( &CEnvFire::StartThink );
		pev->nextthink = gpGlobals->time + 0.5f;	// the doors and crates are there
	}
}

void CEnvFire::StartThink( void )
{
	Start( NULL );
}

void CEnvFire::Start( CBaseEntity *attacker )
{
	m_fOn = TRUE;
	if( NameIs( this, "env_fuel" ))
	{
		Fire_Spill( pev->origin, Vector( 0, 0, 1 ), m_iPlaces > 0 ? m_iPlaces : 14, FALSE, NULL );
		return;
	}
	CFireManager *fire = Manager( true );
	if( !fire )
		return;
	const int count = 1 + (int)( m_flRadius * m_flRadius / 260.0f );
	for( int i = 0; i < Q_min( count, 80 ); ++i )
	{
		const float r = count > 1 ? m_flRadius * sqrt( i / (float)count ) : 0.0f, a = i * 2.39996f;
		const Vector from = pev->origin + Vector( cos( a ) * r, sin( a ) * r, 6 );
		TraceResult tr;
		UTIL_TraceLine( pev->origin + Vector( 0, 0, 6 ), from, ignore_monsters, NULL, &tr );
		const Vector top = tr.vecEndPos, to = top - Vector( 0, 0, 96 );
		UTIL_TraceLine( top, to, ignore_monsters, NULL, &tr );
		if( tr.fStartSolid || tr.flFraction == 1.0f )
			continue;
		int kind = fire->SurfaceKind( tr, top, to );
		if( kind < 0 )
			kind = g_kindWood;
		const int cell = fire->Add( tr.vecEndPos, tr.vecPlaneNormal, kind, CELL_BURNING, CBaseEntity::Instance( tr.pHit ), 1.0f, false );
		if( cell < 0 )
			continue;
		Cell &c = fire->m_cells[cell];
		c.flags |= CF_KEPT;
		c.owner = entindex();
		c.life = m_flTime > 0.0f ? m_flTime * RANDOM_FLOAT( 0.8f, 1.2f ) : ENDLESS;
	}
}

void CEnvFire::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	if( NameIs( this, "env_fuel" ))
	{
		// somebody lights it
		Fire_Ignite( pev->origin, 24.0f, pActivator );
		return;
	}
	if( !ShouldToggle( useType, m_fOn ))
		return;
	if( !m_fOn )
	{
		Start( pActivator );
		return;
	}
	m_fOn = FALSE;
	for( int i = 0; g_fire && i < g_fire->m_iHigh; ++i )
	{
		Cell &c = g_fire->m_cells[i];
		if( c.state == CELL_BURNING && ( c.flags & CF_KEPT ) && c.owner == entindex() )
			g_fire->Out( i, false );
	}
}

//=========================================================
// maps and tests
//=========================================================
void Fire_MapStarted( void )
{
	LoadMaterials();
	g_fire = NULL;
	g_zoneCount = 0;
	for( int i = 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *e = INDEXENT( i );
		if( !e || e->free || !e->pvPrivateData )
			continue;
		if( FClassnameIs( &e->v, "fire_manager" ))
			g_fire = (CFireManager *)CBaseEntity::Instance( e );
		else if( FClassnameIs( &e->v, "func_fire_zone" ) && g_zoneCount < MAX_ZONES )
			g_zones[g_zoneCount++] = CBaseEntity::Instance( e );
	}
	Fire_Resend();
}

// fire_test ignite|spill|fuel|out x y z [size]   |  burn <classname>  |  here [size]  |  status
static void Fire_Test_f( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 )
	{
		ALERT( at_console, "fire_test needs sv_cheats 1\n" );
		return;
	}
	const char *what = CMD_ARGC() > 1 ? CMD_ARGV( 1 ) : "status";
	CBaseEntity *player = UTIL_PlayerByIndex( 1 );
	const Vector at( CMD_ARGC() > 4 ? atof( CMD_ARGV( 2 )) : 0, CMD_ARGC() > 4 ? atof( CMD_ARGV( 3 )) : 0, CMD_ARGC() > 4 ? atof( CMD_ARGV( 4 )) : 0 );
	const float size = CMD_ARGC() > 5 ? atof( CMD_ARGV( 5 )) : 0;
	if( !strcmp( what, "ignite" ))
		ALERT( at_console, "fire: %d places\n", Fire_Ignite( at, size > 0 ? size : 24, player ));
	else if( !strcmp( what, "spill" ) || !strcmp( what, "fuel" ))
		ALERT( at_console, "fire: %d places\n", Fire_Spill( at, Vector( 0, 0, 1 ), size > 0 ? (int)size : 18, !strcmp( what, "spill" ), player ));
	else if( !strcmp( what, "out" ))
		Fire_Extinguish( at, size > 0 ? size : 100000 );
	else if( !strcmp( what, "here" ) && player )
	{
		UTIL_MakeVectors( player->pev->v_angle );
		TraceResult tr;
		const Vector eye = player->EyePosition();
		UTIL_TraceLine( eye, eye + gpGlobals->v_forward * 2048, ignore_monsters, player->edict(), &tr );
		ALERT( at_console, "fire: %d places\n", Fire_Spill( tr.vecEndPos, tr.vecPlaneNormal, CMD_ARGC() > 2 ? atoi( CMD_ARGV( 2 )) : 18, TRUE, player ));
	}
	else if( !strcmp( what, "burn" ))
	{
		CBaseEntity *one = NULL;
		while(( one = UTIL_FindEntityByClassname( one, CMD_ARGC() > 2 ? CMD_ARGV( 2 ) : "monster_zombie" )) != NULL )
			Fire_BurnEntity( one, sv_fire_monster_time.value, player );
	}
	int state[4] = { 0, 0, 0, 0 }, attached = 0, bodies = 0, scorched = 0;
	for( int i = 0; g_fire && i < g_fire->m_iHigh; ++i )
	{
		state[g_fire->m_cells[i].state & 3]++;
		attached += g_fire->m_cells[i].state != CELL_FREE && g_fire->m_cells[i].parent != NO_PARENT;
	}
	for( int i = 0; g_fire && i < MAX_BURNERS; ++i )
	{
		bodies += g_fire->m_hBurners[i] != 0 && g_fire->m_flBurn[i] > 0.0f;
		scorched += g_fire->m_hBurners[i] != 0 && g_fire->m_flScorch[i] > 0.1f;
	}
	for( int e = 1; e < gpGlobals->maxEntities; ++e )
	{
		edict_t *edict = INDEXENT( e );
		CBaseEntity *entity = edict && !edict->free && edict->pvPrivateData && ( edict->v.flags & FL_MONSTER ) ? CBaseEntity::Instance( edict ) : NULL;
		CBaseMonster *monster = entity ? entity->MyMonsterPointer() : NULL;
		if( !monster || !Fire_IsBurning( monster ))
			continue;
		ALERT( at_console, "fire: body %d %s health %.0f activity %d rate %.4f speed %.1f at %.1f %.1f enemy %d schedule %s\n", e, STRING( monster->pev->classname ),
			monster->pev->health, monster->m_Activity, monster->pev->framerate, monster->m_flGroundSpeed, monster->pev->origin.x, monster->pev->origin.y,
			monster->m_hEnemy != 0 ? monster->m_hEnemy->entindex() : 0, monster->m_pSchedule ? monster->m_pSchedule->pName : "-" );
	}
	ALERT( at_console, "fire: time %.1f fuel %d burning %d ash %d on things %d; bodies burning %d scorched %d; rain %.2f\n",
		gpGlobals->time, state[CELL_FUEL], state[CELL_BURNING], state[CELL_ASH], attached, bodies, scorched, Rain() );
}

void Fire_RegisterCommands( void )
{
	cvar_t *all[] = { &sv_fire, &sv_fire_cells, &sv_fire_spread, &sv_fire_time, &sv_fire_damage, &sv_fire_player_time,
		&sv_fire_monster_time, &sv_fire_monster_damage, &sv_fire_panic, &sv_fire_undead_speed, &sv_fire_rain };
	for( int i = 0; i < (int)ARRAYSIZE( all ); ++i )
		CVAR_REGISTER( all[i] );
	g_engfuncs.pfnAddServerCommand( "fire_test", Fire_Test_f );
}
