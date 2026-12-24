/*
script.cpp - Lua scripts for maps. The guide for authors is docs/lua-scripting.md

maps/<map>/script.lua defines stages and handlers. Each running one is a
coroutine (a task), so it can wait. A game can be saved while they wait:
coroutines can't be written to a file, so every task keeps a log of what it
asked the game and what it was told. After loading, the function runs again
from its top, but reads the answers from the log and changes nothing, until it
stands at the wait where the game was saved. Everything that can differ
between two runs has to go through the log: that is what CallOp is for.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "player.h"
#include "saverestore.h"
#include "shake.h"
#include "skill.h"
#include "gamerules.h"
#include "script.h"
#include "cinema.h"

#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

extern cvar_t *g_enable_cheats;

#define SCRIPT_CLASS	"map_script"

namespace
{
const size_t MAX_LOG = 4000;		// entries of one task
const int MAX_DEPTH = 16;		// tasks that start each other at once
const int MAX_STEPS = 20;		// millions of instructions without a wait
const float POLL = 0.1f;		// seconds between two looks at a condition
const float WATCH = 0.5f;		// seconds between two looks at the files

void Print( const char *format, ... )
{
	char text[1024];
	va_list args;
	va_start( args, format );
	vsnprintf( text, sizeof( text ), format, args );
	va_end( args );
	g_engfuncs.pfnServerPrint( text );
}

float Now( void ) { return gpGlobals->time; }

CBasePlayer *Player( void )
{
	CBasePlayer *player = (CBasePlayer *)UTIL_PlayerByIndex( 1 );
	return player && player->pev && !FBitSet( player->pev->flags, FL_KILLME ) ? player : NULL;
}

// --- values that can be saved -------------------------------------------------------------------

struct Value
{
	char type = '0';	// '0' nil, 't' true, 'f' false, 'i' integer, 'n' number, 's' text, 'e' entity, 'p' the player
	long long integer = 0;
	double number = 0;
	std::string text;
	EHANDLE entity;

	Value() { entity = (CBaseEntity *)NULL; }
	explicit Value( bool b ) : Value() { type = b ? 't' : 'f'; }
	explicit Value( double n ) : Value() { type = 'n'; number = n; }
	explicit Value( const std::string &s ) : Value() { type = 's'; text = s; }
	explicit Value( CBaseEntity *e ) : Value() { if( e ) { type = e->IsPlayer() ? 'p' : 'e'; entity = e; } }
};
typedef std::map<std::string, Value> Values;

struct Entry
{
	std::string op;
	std::vector<Value> values;
};

enum Waiting { WAIT_NOTHING, WAIT_TIME, WAIT_CONDITION, WAIT_FIRED };

// what is saved of a task
struct Progress
{
	std::string name;		// of the stage, or "on <name>"
	std::vector<Value> args;
	std::vector<Entry> log;
	bool forgetful = false;	// the log got too long: starts again after loading
	Waiting waiting = WAIT_NOTHING;
	float left = -1;		// seconds until the wait ends or gives up, -1 never
};

struct Task : Progress
{
	lua_State *co = NULL;
	int ref = LUA_NOREF;
	size_t replayed = 0;	// entries of the log used up
	bool resumesWait = false;	// the next wait was already going on when the game was saved
	bool changed = false;	// the script does something else than the log says
	bool dead = false;
	std::string next;		// stage to go to
	float clock = 0;		// when the last wait was due. The next counts from there, so that frames do not add up
	float until = -1;		// when the wait ends
	float poll = 0;
	int condition = LUA_NOREF;
	std::string fired;		// name it waits for
};

struct SourceFile
{
	std::string path, text;
};

// a local at the top of the script, as it was when the script was loaded
struct Constant
{
	int function, index;
	std::string name;
	bool simple;		// a number, text, true, false or nil
	Value value;
};

// one loaded version of the script
struct Program
{
	std::vector<Constant> constants;
	lua_State *L = NULL;
	std::map<std::string, int> stages, handlers;
	std::vector<SourceFile> files;
	~Program() { if( L ) lua_close( L ); }
};

std::unique_ptr<Program> program;
std::vector<std::unique_ptr<Task>> tasks;
Values state, campaign;
bool started;			// the stage "start" has been run
std::vector<Progress> pending;	// restored, not running yet
bool restored;
Task *current;			// the one that is executing
bool looking;			// inside a condition: may ask, but not act
int depth;
int steps;
float nextWatch;
std::map<std::string, string_t> strings;	// names given to the engine, which keeps pointers

string_t EngineString( const std::string &text )
{
	auto found = strings.find( text );
	if( found == strings.end( )) found = strings.emplace( text, ALLOC_STRING( text.c_str( ))).first;
	return found->second;
}

// --- values in Lua ------------------------------------------------------------------------------

struct EntityRef
{
	EHANDLE handle;
	bool player;
};

CBaseEntity *Resolve( EntityRef *ref )
{
	return ref->player ? (CBaseEntity *)Player() : (CBaseEntity *)ref->handle;
}

void Push( lua_State *L, const Value &v )
{
	switch( v.type )
	{
	case 't': lua_pushboolean( L, 1 ); break;
	case 'f': lua_pushboolean( L, 0 ); break;
	case 'i': lua_pushinteger( L, v.integer ); break;
	case 'n': lua_pushnumber( L, v.number ); break;
	case 's': lua_pushlstring( L, v.text.data(), v.text.size( )); break;
	case 'e':
	case 'p':
	{
		EntityRef *ref = (EntityRef *)lua_newuserdatauv( L, sizeof( EntityRef ), 0 );
		ref->handle = v.type == 'e' ? v.entity : EHANDLE();
		if( v.type == 'p' ) ref->handle = (CBaseEntity *)NULL;
		ref->player = v.type == 'p';
		luaL_setmetatable( L, "entity" );
		break;
	}
	default: lua_pushnil( L );
	}
}

bool Get( lua_State *L, int index, Value &v )
{
	v = Value();
	switch( lua_type( L, index ))
	{
	case LUA_TNIL:
	case LUA_TNONE: return true;
	case LUA_TBOOLEAN: v.type = lua_toboolean( L, index ) ? 't' : 'f'; return true;
	case LUA_TNUMBER:
		if( lua_isinteger( L, index )) { v.type = 'i'; v.integer = lua_tointeger( L, index ); }
		else { v.type = 'n'; v.number = lua_tonumber( L, index ); }
		return true;
	case LUA_TSTRING:
	{
		size_t length;
		const char *text = lua_tolstring( L, index, &length );
		v.type = 's';
		v.text.assign( text, length );
		return true;
	}
	case LUA_TUSERDATA:
		if( EntityRef *ref = (EntityRef *)luaL_testudata( L, index, "entity" ))
		{
			v.type = ref->player ? 'p' : 'e';
			v.entity = ref->handle;
			return true;
		}
	}
	return false;
}

std::string Describe( const Value &v )
{
	char text[128];
	switch( v.type )
	{
	case 't': return "true";
	case 'f': return "false";
	case 'i': snprintf( text, sizeof( text ), "%lld", v.integer ); return text;
	case 'n': snprintf( text, sizeof( text ), "%g", v.number ); return text;
	case 's': return "\"" + v.text + "\"";
	case 'p': return "player";
	case 'e':
	{
		EHANDLE h = v.entity;
		CBaseEntity *e = h;
		if( !e ) return "a removed entity";
		snprintf( text, sizeof( text ), "%s %d%s%s", STRING( e->pev->classname ), e->entindex(), e->pev->targetname ? " " : "", e->pev->targetname ? STRING( e->pev->targetname ) : "" );
		return text;
	}
	}
	return "nil";
}

// --- the log ------------------------------------------------------------------------------------

int Changed( lua_State *L )
{
	current->changed = true;
	return luaL_error( L, "the script has changed" );
}

// true when the answer comes from the log. It is on the stack then
bool Replay( lua_State *L, const char *op, int *results )
{
	Task *t = current;
	if( t->replayed < t->log.size( ))
	{
		const Entry &entry = t->log[t->replayed];
		if( entry.op != op ) Changed( L );
		++t->replayed;
		luaL_checkstack( L, (int)entry.values.size() + 1, NULL );
		for( const Value &v : entry.values ) Push( L, v );
		*results = (int)entry.values.size();
		return true;
	}
	return false;
}

void Record( Task *t, const char *op, std::vector<Value> values )
{
	if( t->forgetful ) return;
	if( t->log.size() >= MAX_LOG )
	{
		t->forgetful = true;
		t->log.clear();
		t->replayed = 0;
		Print( "Warning: script: \"%s\" has done more than %d things. If the game is saved now, it starts again from its top after loading. Split it with go().\n",
			t->name.c_str(), (int)MAX_LOG );
		return;
	}
	t->log.push_back( { op, std::move( values ) } );
	t->replayed = t->log.size();
}

enum OpKind { ASKS, ACTS };

struct Op
{
	const char *name;
	lua_CFunction function;
	OpKind kind;
};

// every function that asks or changes the game comes through here
int CallOp( lua_State *L )
{
	const Op *op = (const Op *)lua_touserdata( L, lua_upvalueindex( 1 ));
	int results;

	if( looking )
	{
		if( op->kind == ACTS ) return luaL_error( L, "%s() changes the game, which a wait_until condition must not do", op->name );
		return op->function( L );
	}
	if( !current ) return luaL_error( L, "%s() only works inside a stage or an on() function", op->name );
	if( Replay( L, op->name, &results )) return results;
	if( current->resumesWait ) return Changed( L );

	Task *t = current;
	results = op->function( L );
	std::vector<Value> values( results );
	for( int i = 0; i < results; ++i ) Get( L, i - results, values[i] );
	Record( t, op->name, std::move( values ));
	return results;
}

// state.x and campaign.x
Values &StateTable( lua_State *L ) { return lua_toboolean( L, lua_upvalueindex( 1 )) ? campaign : state; }

int StateGet( lua_State *L )
{
	const char *key = luaL_checkstring( L, 2 );
	const bool logged = current && !looking;
	int results;
	if( logged && Replay( L, "state", &results )) return results;
	if( logged && current->resumesWait ) return Changed( L );
	Values &table = StateTable( L );
	auto found = table.find( key );
	const Value value = found == table.end() ? Value() : found->second;
	Push( L, value );
	if( logged ) Record( current, "state", { value } );
	return 1;
}

int StateSet( lua_State *L )
{
	const std::string key = luaL_checkstring( L, 2 );
	const bool global = lua_toboolean( L, lua_upvalueindex( 1 )) != 0;
	Value value;
	int results;
	if( looking ) return luaL_error( L, "a wait_until condition must not change state.%s", key.c_str( ));
	if( !Get( L, 3, value ))
		return luaL_error( L, "%s.%s can be a number, text, true, false or an entity, not a %s", global ? "campaign" : "state", key.c_str(), luaL_typename( L, 3 ));
	if( global && ( value.type == 'e' || value.type == 'p' ))
		return luaL_error( L, "campaign.%s can't be an entity, those belong to one map", key.c_str( ));
	if( current && Replay( L, "set", &results )) return 0;
	if( current && current->resumesWait ) return Changed( L );
	if( value.type == '0' ) StateTable( L ).erase( key );
	else StateTable( L )[key] = value;
	if( current ) Record( current, "set", {} );
	return 0;
}

int StatePairs( lua_State *L ) { return luaL_error( L, "state can't be listed with pairs(), read its values by name" ); }

// --- running ------------------------------------------------------------------------------------

void StartTask( const Progress &progress, bool replay );
void Continue( Task *t, const char *op, std::vector<Value> values );

void StepHook( lua_State *L, lua_Debug * )
{
	if( ++steps > MAX_STEPS ) luaL_error( L, "runs without end, there is no wait() in a loop" );
}

void Free( Task *t )
{
	if( t->ref != LUA_NOREF && program ) luaL_unref( program->L, LUA_REGISTRYINDEX, t->ref );
	if( t->condition != LUA_NOREF && program ) luaL_unref( program->L, LUA_REGISTRYINDEX, t->condition );
	t->ref = t->condition = LUA_NOREF;
	t->co = NULL;
}

void Sweep( void )
{
	if( depth > 0 ) return;
	for( size_t i = 0; i < tasks.size(); )
	{
		if( tasks[i]->dead )
		{
			Free( tasks[i].get( ));
			tasks.erase( tasks.begin() + i );
		}
		else ++i;
	}
}

Task *Running( const std::string &name )
{
	for( auto &t : tasks ) if( !t->dead && t->name == name ) return t.get();
	return NULL;
}

// Locals at the top of the script are not saved. Find the ones the functions use, to notice when one is changed
void FindConstants( lua_State *L, int function, std::set<const void *> &seen )
{
	lua_rawgeti( L, LUA_REGISTRYINDEX, function );
	const char *name;
	for( int i = 1; !lua_iscfunction( L, -1 ) && ( name = lua_getupvalue( L, -1, i )) != NULL; ++i )
	{
		const void *id = lua_upvalueid( L, -2, i );
		if( seen.insert( id ).second )
		{
			Constant c = { function, i, name, false, Value() };
			c.simple = Get( L, -1, c.value ) && c.value.type != 'e' && c.value.type != 'p';
			if( lua_isfunction( L, -1 ))
			{
				lua_pushvalue( L, -1 );
				FindConstants( L, luaL_ref( L, LUA_REGISTRYINDEX ), seen );
			}
			if( c.name != "_ENV" ) program->constants.push_back( c );
		}
		lua_pop( L, 1 );
	}
	lua_pop( L, 1 );
}

void CheckConstants( Task *t )
{
	lua_State *L = program->L;
	for( Constant &c : program->constants )
	{
		Value now;
		lua_rawgeti( L, LUA_REGISTRYINDEX, c.function );
		if( !lua_getupvalue( L, -1, c.index )) { lua_pop( L, 1 ); continue; }
		const bool simple = Get( L, -1, now ) && now.type != 'e' && now.type != 'p';
		lua_pop( L, 2 );
		if( simple == c.simple && ( !simple || ( now.type == c.value.type && now.integer == c.value.integer && now.number == c.value.number && now.text == c.value.text )))
			continue;
		Print( "Warning: script: \"%s\" changed \"%s\", a local at the top of the script. It is forgotten when the game is saved, use state.%s\n",
			t->name.c_str(), c.name.c_str(), c.name.c_str( ));
		c.simple = simple;
		c.value = now;
	}
}

void Resume( Task *t, int arguments )
{
	Task *const was = current;
	const int stepsWere = steps;
	int results = 0;

	current = t;
	t->waiting = WAIT_NOTHING;
	steps = 0;
	++depth;
	lua_sethook( t->co, StepHook, LUA_MASKCOUNT, 1000000 );
	const int status = lua_resume( t->co, program->L, arguments, &results );
	--depth;
	steps = stepsWere;
	current = was;
	CheckConstants( t );

	if( status == LUA_YIELD )
	{
		lua_pop( t->co, results );
		if( t->next.empty( )) return;	// it waits
		Progress progress;
		progress.name = t->next;
		progress.args = t->args;
		t->dead = true;
		++depth;	// stages that go() in a circle without a wait have to end somewhere
		StartTask( progress, false );
		--depth;
		return;
	}

	t->dead = true;
	if( status == LUA_OK ) return;
	if( t->changed )
	{
		Progress progress;
		progress.name = t->name;
		progress.args = t->args;
		Print( "script: \"%s\" was changed since it started, it begins again from its top\n", t->name.c_str( ));
		StartTask( progress, false );
		return;
	}
	luaL_traceback( program->L, t->co, lua_tostring( t->co, -1 ), 0 );
	Print( "^1Error:^7 script: \"%s\" stopped: %s\n", t->name.c_str(), lua_tostring( program->L, -1 ));
	lua_pop( program->L, 1 );
}

void StartTask( const Progress &progress, bool replay )
{
	if( !program ) return;
	const bool handler = !progress.name.compare( 0, 3, "on " );
	const auto &functions = handler ? program->handlers : program->stages;
	const auto found = functions.find( handler ? progress.name.substr( 3 ) : progress.name );
	if( found == functions.end( ))
	{
		Print( "Warning: script: \"%s\" does not exist\n", progress.name.c_str( ));
		return;
	}
	if( depth >= MAX_DEPTH )
	{
		Print( "^1Error:^7 script: \"%s\" was not started, too many start each other without a wait()\n", progress.name.c_str( ));
		return;
	}

	Task *t = new Task;
	tasks.emplace_back( t );
	t->name = progress.name;
	t->args = progress.args;
	t->clock = Now();
	if( replay && !progress.forgetful )
	{
		t->log = progress.log;
		t->left = progress.left;
		t->resumesWait = true;
	}
	t->co = lua_newthread( program->L );
	t->ref = luaL_ref( program->L, LUA_REGISTRYINDEX );
	lua_rawgeti( t->co, LUA_REGISTRYINDEX, found->second );
	int arguments = 0;
	if( handler )
		for( const Value &v : t->args ) { Push( t->co, v ); ++arguments; }
	Resume( t, arguments );
}

// a wait is over
void Continue( Task *t, const char *op, std::vector<Value> values )
{
	if( t->condition != LUA_NOREF ) luaL_unref( program->L, LUA_REGISTRYINDEX, t->condition );
	t->condition = LUA_NOREF;
	t->fired.clear();
	for( const Value &v : values ) Push( t->co, v );
	const int count = (int)values.size();
	Record( t, op, std::move( values ));
	Resume( t, count );
}

// the common part of all waits. seconds < 0: no limit
int Wait( lua_State *L, Waiting kind, float seconds )
{
	Task *t = current;
	t->waiting = kind;
	t->until = seconds < 0 ? -1 : t->clock + seconds;
	if( t->resumesWait )
	{
		t->until = t->left < 0 ? -1 : Now() + t->left;
		t->resumesWait = false;
	}
	t->poll = 0;
	return lua_yield( L, 0 );
}

bool WaitAllowed( lua_State *L, const char *op, int *results )
{
	if( looking ) luaL_error( L, "%s() can't be used in a wait_until condition", op );
	if( !current ) luaL_error( L, "%s() only works inside a stage or an on() function", op );
	return !Replay( L, op, results );
}

int LuaWait( lua_State *L )
{
	int results;
	const float seconds = (float)luaL_checknumber( L, 1 );
	if( !WaitAllowed( L, "wait", &results )) return results;
	return Wait( L, WAIT_TIME, Q_max( seconds, 0.0f ));
}

int LuaWaitUntil( lua_State *L )
{
	int results;
	luaL_checktype( L, 1, LUA_TFUNCTION );
	const float timeout = (float)luaL_optnumber( L, 2, -1 );
	if( !WaitAllowed( L, "wait_until", &results )) return results;
	lua_pushvalue( L, 1 );
	current->condition = luaL_ref( L, LUA_REGISTRYINDEX );
	return Wait( L, WAIT_CONDITION, timeout );
}

int LuaWaitFor( lua_State *L )
{
	int results;
	const std::string name = luaL_checkstring( L, 1 );
	const float timeout = (float)luaL_optnumber( L, 2, -1 );
	if( !WaitAllowed( L, "wait_for", &results )) return results;
	current->fired = name;
	return Wait( L, WAIT_FIRED, timeout );
}

int LuaGo( lua_State *L )
{
	const char *name = luaL_checkstring( L, 1 );
	if( looking || !current ) return luaL_error( L, "go() only works inside a stage or an on() function" );
	if( !program->stages.count( name )) return luaL_error( L, "there is no stage \"%s\"", name );
	if( current->replayed < current->log.size() || current->resumesWait ) return Changed( L );
	current->next = name;
	return lua_yield( L, 0 );
}

bool Look( Task *t )
{
	lua_State *L = program->L;
	const int stepsWere = steps;
	lua_rawgeti( L, LUA_REGISTRYINDEX, t->condition );
	looking = true;
	steps = 0;
	lua_sethook( L, StepHook, LUA_MASKCOUNT, 1000000 );
	const int status = lua_pcall( L, 0, 1, 0 );
	lua_sethook( L, NULL, 0, 0 );
	steps = stepsWere;
	looking = false;
	const bool result = status == LUA_OK && lua_toboolean( L, -1 );
	if( status != LUA_OK )
	{
		Print( "^1Error:^7 script: \"%s\" stopped: %s\n", t->name.c_str(), lua_tostring( L, -1 ));
		t->dead = true;
	}
	lua_pop( L, 1 );
	return result;
}

// --- what scripts can do ------------------------------------------------------------------------

// all entities a script means: by name, or one it already has
std::vector<CBaseEntity *> Who( lua_State *L, int index )
{
	std::vector<CBaseEntity *> found;
	if( EntityRef *ref = (EntityRef *)luaL_testudata( L, index, "entity" ))
	{
		CBaseEntity *e = Resolve( ref );
		if( e && !FBitSet( e->pev->flags, FL_KILLME )) found.push_back( e );
		return found;
	}
	if( lua_isnoneornil( L, index )) luaL_argerror( L, index, "a name or an entity is missing" );
	const char *name = luaL_checkstring( L, index );
	CBaseEntity *e = NULL;
	while(( e = UTIL_FindEntityByTargetname( e, name )) != NULL )
		if( !FBitSet( e->pev->flags, FL_KILLME )) found.push_back( e );
	return found;
}

Vector Middle( CBaseEntity *e ) { return e->IsBSPModel() ? ( e->pev->absmin + e->pev->absmax ) * 0.5f : e->pev->origin; }

float Number( lua_State *L, int table, int index )
{
	lua_rawgeti( L, table, index );
	if( !lua_isnumber( L, -1 )) luaL_error( L, "a place is {x, y, z}, the name of an entity or an entity" );
	const float n = (float)lua_tonumber( L, -1 );
	lua_pop( L, 1 );
	return n;
}

// {x, y, z}, a name or an entity
bool Place( lua_State *L, int index, Vector &spot, float *yaw )
{
	index = lua_absindex( L, index );
	if( lua_istable( L, index ))
	{
		spot = Vector( Number( L, index, 1 ), Number( L, index, 2 ), Number( L, index, 3 ));
		return true;
	}
	const std::vector<CBaseEntity *> found = Who( L, index );
	if( found.empty( )) return false;
	spot = Middle( found[0] );
	if( yaw ) *yaw = found[0]->IsPlayer() ? found[0]->pev->v_angle.y : found[0]->pev->angles.y;
	return true;
}

int WarnNobody( lua_State *L, const char *op, int index )
{
	luaL_where( L, 1 );
	Print( "Warning: script: %s%s: nothing is called \"%s\"\n", lua_tostring( L, -1 ), op, lua_type( L, index ) == LUA_TSTRING ? lua_tostring( L, index ) : "(removed entity)" );
	lua_pop( L, 1 );
	return 0;
}

CBaseEntity *Activator( void )
{
	if( current && !current->args.empty() && current->args[0].type == 'e' )
		if( CBaseEntity *e = current->args[0].entity ) return e;
	return Player();
}

const char *const useNames[] = { "off", "on", "set", "toggle", NULL };	// USE_TYPE

int LuaFire( lua_State *L )
{
	const USE_TYPE type = (USE_TYPE)luaL_checkoption( L, 2, "toggle", useNames );
	const float value = (float)luaL_optnumber( L, 3, 0 );
	CBaseEntity *activator = Activator();
	const std::vector<CBaseEntity *> targets = Who( L, 1 );
	if( lua_type( L, 1 ) != LUA_TSTRING )
	{
		for( CBaseEntity *e : targets ) e->Use( activator, activator, type, value );
		return 0;
	}
	const std::string name = lua_tostring( L, 1 );
	bool known = !targets.empty() || program->handlers.count( name );
	for( auto &t : tasks ) known |= !t->dead && t->fired == name;
	if( !known ) return WarnNobody( L, "fire", 1 );
	FireTargets( name.c_str(), activator, activator, type, value );
	return 0;
}

int LuaRemove( lua_State *L )
{
	for( CBaseEntity *e : Who( L, 1 ))
	{
		if( e->IsPlayer() || e->entindex() == 0 ) return luaL_error( L, "the player and the world can't be removed" );
		UTIL_Remove( e );
	}
	return 0;
}

// CBaseMonster::IsAlive is true until the death animation ends, and a corpse has health again
bool Alive( CBaseEntity *e )
{
	CBaseMonster *monster = e->MyMonsterPointer();
	return e->IsAlive() && e->pev->deadflag == DEAD_NO && e->pev->health > 0 && !( monster && !e->IsPlayer() && monster->HasMemory( bits_MEMORY_KILLED ));
}

int LuaKill( lua_State *L )
{
	entvars_t *world = VARS( INDEXENT( 0 ));
	for( CBaseEntity *e : Who( L, 1 ))
	{
		if( !Alive( e ) || !e->pev->takedamage ) continue;
		CBaseMonster *monster = e->MyMonsterPointer();
		if( monster && monster->m_MonsterState == MONSTERSTATE_SCRIPT )
		{
			// nothing dies inside a scripted_sequence
			monster->CineCleanup();
			monster->m_MonsterState = MONSTERSTATE_IDLE;
		}
		e->TakeDamage( world, world, e->pev->health + 1000.0f, DMG_GENERIC | DMG_NEVERGIB );
	}
	return 0;
}

int LuaHurt( lua_State *L )
{
	entvars_t *world = VARS( INDEXENT( 0 ));
	const float amount = (float)luaL_checknumber( L, 2 );
	for( CBaseEntity *e : Who( L, 1 ))
		if( e->pev->takedamage ) e->TakeDamage( world, world, amount, DMG_GENERIC );
	return 0;
}

int LuaMove( lua_State *L )
{
	Vector spot;
	float yaw = 0;
	const bool turns = !lua_istable( L, 2 );
	if( !Place( L, 2, spot, &yaw )) return WarnNobody( L, "move", 2 );
	for( CBaseEntity *e : Who( L, 1 ))
	{
		UTIL_SetOrigin( e->pev, spot );
		e->pev->velocity = g_vecZero;
		if( !turns ) continue;
		e->pev->angles = Vector( 0, yaw, 0 );
		if( e->IsPlayer( )) { e->pev->v_angle = e->pev->angles; e->pev->fixangle = TRUE; }
	}
	return 0;
}

// spawn{class = "monster_zombie", at = "spot1", name = "wave1", ...}: other keys as in the map editor
int LuaSpawn( lua_State *L )
{
	luaL_checktype( L, 1, LUA_TTABLE );
	lua_getfield( L, 1, "class" );
	if( !lua_isstring( L, -1 )) return luaL_error( L, "spawn needs class = \"...\"" );
	const std::string classname = lua_tostring( L, -1 );
	if( classname == "worldspawn" || classname == "player" || classname == SCRIPT_CLASS )
		return luaL_error( L, "can't spawn a %s", classname.c_str( ));

	Vector spot;
	float yaw = 0;
	lua_getfield( L, 1, "at" );
	if( lua_isnil( L, -1 )) return luaL_error( L, "spawn needs a place: at = \"name\", at = entity or at = {x, y, z}" );
	if( !Place( L, -1, spot, &yaw )) return WarnNobody( L, "spawn", -1 );
	lua_getfield( L, 1, "angle" );
	if( !lua_isnil( L, -1 )) yaw = (float)luaL_checknumber( L, -1 );

	std::vector<std::pair<std::string, std::string>> keys;
	char text[96];
	snprintf( text, sizeof( text ), "%f %f %f", spot.x, spot.y, spot.z );
	keys.emplace_back( "origin", text );
	snprintf( text, sizeof( text ), "0 %f 0", yaw );
	keys.emplace_back( "angles", text );
	lua_pushnil( L );
	while( lua_next( L, 1 ))
	{
		if( lua_type( L, -2 ) != LUA_TSTRING ) return luaL_error( L, "spawn takes named values only, like name = \"...\"" );
		std::string key = lua_tostring( L, -2 );
		if( key != "class" && key != "at" && key != "angle" )
		{
			if( key == "name" ) key = "targetname";
			if( lua_type( L, -1 ) == LUA_TNUMBER )
			{
				snprintf( text, sizeof( text ), "%.6g", lua_tonumber( L, -1 ));
				keys.emplace_back( key, text );
			}
			else if( lua_type( L, -1 ) == LUA_TSTRING ) keys.emplace_back( key, lua_tostring( L, -1 ));
			else return luaL_error( L, "spawn: %s has to be a number or text", key.c_str( ));
		}
		lua_pop( L, 1 );
	}

	edict_t *edict = CREATE_NAMED_ENTITY( EngineString( classname ));
	if( FNullEnt( edict )) return luaL_error( L, "there is no entity class \"%s\"", classname.c_str( ));
	for( auto &key : keys )
	{
		KeyValueData data;
		data.szClassName = (char *)classname.c_str();
		data.szKeyName = (char *)key.first.c_str();
		data.szValue = (char *)key.second.c_str();
		data.fHandled = FALSE;
		DispatchKeyValue( edict, &data );
	}
	if( DispatchSpawn( edict ) < 0 )
	{
		REMOVE_ENTITY( edict );
		return 0;
	}
	Push( L, Value( CBaseEntity::Instance( edict )));
	return 1;
}

int LuaSound( lua_State *L )
{
	const std::string file = luaL_checkstring( L, 1 );
	const float volume = (float)luaL_optnumber( L, 3, 1 );
	CBaseEntity *source = Player();
	if( !lua_isnoneornil( L, 2 ))
	{
		const std::vector<CBaseEntity *> found = Who( L, 2 );
		if( found.empty( )) return WarnNobody( L, "sound", 2 );
		source = found[0];
	}
	if( !source ) return 0;
	const char *name = STRING( EngineString( file ));
	if( name[0] != '!' ) PRECACHE_SOUND( (char *)name );
	EMIT_SOUND_DYN( Cinema_Voice( source ), name[0] == '!' ? CHAN_VOICE : CHAN_AUTO, name, volume, source->IsPlayer() ? ATTN_NONE : ATTN_NORM, 0, PITCH_NORM );
	return 0;
}

int LuaText( lua_State *L )
{
	const char *message = luaL_checkstring( L, 1 );
	hudtextparms_t p;
	memset( &p, 0, sizeof( p ));
	p.x = -1;
	p.y = 0.7f;
	p.r1 = p.g1 = p.b1 = 230;
	p.a1 = 255;
	p.fadeinTime = 0.3f;
	p.fadeoutTime = 0.6f;
	p.holdTime = (float)luaL_optnumber( L, 2, 4 );
	p.channel = 3;
	UTIL_HudMessageAll( p, message );
	return 0;
}

int LuaShake( lua_State *L )
{
	if( CBasePlayer *player = Player( ))
		UTIL_ScreenShakeAll( player->pev->origin, (float)luaL_checknumber( L, 1 ), 40.0f, (float)luaL_checknumber( L, 2 ));
	return 0;
}

int LuaFadeOut( lua_State *L )
{
	UTIL_ScreenFadeAll( Vector( 0, 0, 0 ), (float)luaL_checknumber( L, 1 ), (float)luaL_optnumber( L, 2, 0 ), 255, FFADE_OUT | ( lua_isnoneornil( L, 2 ) ? FFADE_STAYOUT : 0 ));
	return 0;
}

// fade_in(seconds, red, green, blue): from that color instead of black
int LuaFadeIn( lua_State *L )
{
	const Vector color( (float)luaL_optnumber( L, 2, 0 ), (float)luaL_optnumber( L, 3, 0 ), (float)luaL_optnumber( L, 4, 0 ));
	UTIL_ScreenFadeAll( color, (float)luaL_checknumber( L, 1 ), 0, 255, FFADE_IN );
	return 0;
}

// --- scenes: actors and seats, see cinema.cpp

std::vector<CCineActor *> Actors( lua_State *L, int index, const char *op )
{
	std::vector<CCineActor *> found;
	const std::vector<CBaseEntity *> all = Who( L, index );
	if( all.empty( )) WarnNobody( L, op, index );
	for( CBaseEntity *e : all )
	{
		if( CCineActor *a = Cinema_Actor( e )) found.push_back( a );
		else luaL_error( L, "%s: that is a %s, not a cine_actor", op, STRING( e->pev->classname ));
	}
	return found;
}

float Field( lua_State *L, int table, const char *key, float other )
{
	if( !lua_istable( L, table )) return other;
	lua_getfield( L, table, key );
	const float value = lua_isnil( L, -1 ) ? other : (float)luaL_checknumber( L, -1 );
	lua_pop( L, 1 );
	return value;
}

Vector Three( lua_State *L, int index )
{
	luaL_checktype( L, index, LUA_TTABLE );
	return Vector( Number( L, index, 1 ), Number( L, index, 2 ), Number( L, index, 3 ));
}

// anim(who, sequence, {speed = 1, layer = true}) returns how long it takes
int LuaAnim( lua_State *L )
{
	const char *name = luaL_checkstring( L, 2 );
	const float speed = Field( L, 3, "speed", 1 );
	bool layer = false;
	if( lua_istable( L, 3 )) { lua_getfield( L, 3, "layer" ); layer = lua_toboolean( L, -1 ) != 0; lua_pop( L, 1 ); }
	float seconds = 0;
	for( CCineActor *a : Actors( L, 1, "anim" ))
	{
		seconds = a->Play( name, speed, layer );
		if( seconds < 0 ) return luaL_error( L, "%s has no animation \"%s\"", STRING( a->pev->model ), name );
	}
	lua_pushnumber( L, seconds );
	return 1;
}

// part(who, group, number): which choice of a bodygroup is shown
int LuaPart( lua_State *L )
{
	const char *group = luaL_checkstring( L, 2 );
	const int value = (int)luaL_checkinteger( L, 3 );
	for( CCineActor *a : Actors( L, 1, "part" ))
		if( !a->SetPart( group, value )) return luaL_error( L, "%s has no bodygroup \"%s\"", STRING( a->pev->model ), group );
	return 0;
}

// attach(who, parent, {forward, left, up}, {up, left, roll}); without a parent it lets go
int LuaAttach( lua_State *L )
{
	CBaseEntity *parent = NULL;
	if( !lua_isnoneornil( L, 2 ))
	{
		const std::vector<CBaseEntity *> found = Who( L, 2 );
		if( found.empty( )) return WarnNobody( L, "attach", 2 );
		parent = found[0];
	}
	for( CCineActor *a : Actors( L, 1, "attach" ))
		a->Attach( parent, parent ? Three( L, 3 ) : a->pev->origin, !parent ? a->pev->angles : lua_istable( L, 4 ) ? Three( L, 4 ) : g_vecZero );
	return 0;
}

// glide(who, place, seconds, {up, left, roll}, height of the arc): in the parent's space if there is one
int LuaGlide( lua_State *L )
{
	const Vector to = Three( L, 2 );
	const float seconds = (float)luaL_checknumber( L, 3 ), arc = (float)luaL_optnumber( L, 5, 0 );
	Vector turn;
	const bool turns = lua_istable( L, 4 );
	if( turns ) turn = Three( L, 4 );
	for( CCineActor *a : Actors( L, 1, "glide" )) a->Glide( to, seconds, turns ? &turn : NULL, arc );
	return 0;
}

// face(who, whom, degrees per second); nobody: stops
int LuaFace( lua_State *L )
{
	CBaseEntity *whom = NULL;
	if( !lua_isnoneornil( L, 2 ))
	{
		const std::vector<CBaseEntity *> found = Who( L, 2 );
		if( found.empty( )) return WarnNobody( L, "face", 2 );
		whom = found[0];
	}
	for( CCineActor *a : Actors( L, 1, "face" )) { a->m_hFacing = whom; a->m_flTurnSpeed = (float)luaL_optnumber( L, 3, 60 ); }
	return 0;
}

// drive(who, path, speed, acceleration, start)
int LuaDrive( lua_State *L )
{
	const char *path = luaL_checkstring( L, 2 );
	if( !Cinema_HasPath( path )) return luaL_error( L, "there is no path \"%s\"", path );
	for( CCineActor *a : Actors( L, 1, "drive" ))
		a->Drive( path, (float)luaL_checknumber( L, 3 ), (float)luaL_optnumber( L, 4, 0 ), (float)luaL_optnumber( L, 5, -1 ));
	return 0;
}

// usable(who, true or false): lights up when looked at, and then fires its target. Else it is not seen
int LuaUsable( lua_State *L )
{
	const bool usable = lua_toboolean( L, 2 ) != 0;
	for( CCineActor *a : Actors( L, 1, "usable" )) a->SetUsable( usable );
	return 0;
}

int LuaDriven( lua_State *L )
{
	const std::vector<CBaseEntity *> found = Who( L, 1 );
	CCineActor *a = found.empty() ? NULL : Cinema_Actor( found[0] );
	lua_pushnumber( L, a ? a->m_flDistance : 0 );
	return 1;
}

// motor(who, file, pitch at rest, pitch at 500 units/s, volume); without a file it stops
int LuaMotor( lua_State *L )
{
	const char *file = lua_isnoneornil( L, 2 ) ? NULL : luaL_checkstring( L, 2 );
	for( CCineActor *a : Actors( L, 1, "motor" ))
		a->Motor( file, (float)luaL_optnumber( L, 3, 100 ), (float)luaL_optnumber( L, 4, 100 ), (float)luaL_optnumber( L, 5, 1 ));
	return 0;
}

int LuaSilence( lua_State *L )
{
	const char *file = luaL_checkstring( L, 2 );
	for( CBaseEntity *e : Who( L, 1 ))
		for( int channel = CHAN_AUTO; channel <= CHAN_STATIC; ++channel )
		{
			STOP_SOUND( e->edict(), channel, file );
			if( Cinema_Voice( e ) != e->edict( )) STOP_SOUND( Cinema_Voice( e ), channel, file );
		}
	return 0;
}

// seat(actor, {forward, left, up}, {side = 120, up = 60, down = 60}); seat() gets out
int LuaSeat( lua_State *L )
{
	if( lua_isnoneornil( L, 1 )) { Cinema_Seat( NULL, g_vecZero, g_vecZero ); return 0; }
	const std::vector<CCineActor *> found = Actors( L, 1, "seat" );
	if( !found.empty( )) Cinema_Seat( found[0], Three( L, 2 ), Vector( Field( L, 3, "side", 120 ), Field( L, 3, "up", 60 ), Field( L, 3, "down", 60 )));
	return 0;
}

// a flash of lightning in the sky, from weather that has lightning
int LuaLightning( lua_State * )
{
	if( CBasePlayer *player = Player( )) CLIENT_COMMAND( player->edict(), "rt_weather_strike\n" );
	return 0;
}

// bolt({x, y, z}, {x, y, z}, width, seconds)
int LuaBolt( lua_State *L )
{
	const Vector from = Three( L, 1 ), to = Three( L, 2 );
	const int sprite = PRECACHE_MODEL( "sprites/lgtning.spr" );
	MESSAGE_BEGIN( MSG_BROADCAST, SVC_TEMPENTITY );
		WRITE_BYTE( TE_BEAMPOINTS );
		for( const Vector &v : { from, to } ) { WRITE_COORD( v.x ); WRITE_COORD( v.y ); WRITE_COORD( v.z ); }
		WRITE_SHORT( sprite );
		WRITE_BYTE( 0 );
		WRITE_BYTE( 20 );
		WRITE_BYTE( (int)( luaL_optnumber( L, 4, 0.3 ) * 10 ));
		WRITE_BYTE( (int)luaL_optnumber( L, 3, 60 ));
		WRITE_BYTE( 60 );
		WRITE_BYTE( 200 );
		WRITE_BYTE( 215 );
		WRITE_BYTE( 255 );
		WRITE_BYTE( 255 );
		WRITE_BYTE( 0 );
	MESSAGE_END();
	return 0;
}

int LuaGoMap( lua_State *L )
{
	Cinema_GoTo( luaL_checkstring( L, 1 ), luaL_optstring( L, 2, "" ), luaL_optstring( L, 3, "" ));
	return 0;
}

int LuaGive( lua_State *L )
{
	if( CBasePlayer *player = Player( )) player->GiveNamedItem( STRING( EngineString( luaL_checkstring( L, 1 ))));
	return 0;
}

int LuaHas( lua_State *L )
{
	CBasePlayer *player = Player();
	lua_pushboolean( L, player && player->HasNamedPlayerItem( luaL_checkstring( L, 1 )));
	return 1;
}

int LuaStart( lua_State *L )
{
	const std::string name = luaL_checkstring( L, 1 );
	if( !program->stages.count( name )) return luaL_error( L, "there is no stage \"%s\"", name.c_str( ));
	if( Running( name )) return 0;
	Progress progress;
	progress.name = name;
	StartTask( progress, false );
	return 0;
}

int LuaStop( lua_State *L )
{
	const std::string name = luaL_checkstring( L, 1 );
	if( current && current->name == name ) return luaL_error( L, "a stage ends itself with return, not stop()" );
	if( Task *t = Running( name )) t->dead = true;
	return 0;
}

int LuaRunning( lua_State *L )
{
	lua_pushboolean( L, Running( luaL_checkstring( L, 1 )) != NULL );
	return 1;
}

int LuaPrint( lua_State *L )
{
	std::string line;
	for( int i = 1; i <= lua_gettop( L ); ++i )
	{
		if( i > 1 ) line += " ";
		line += luaL_tolstring( L, i, NULL );
		lua_pop( L, 1 );
	}
	Print( "script: %s\n", line.c_str( ));
	return 0;
}

int LuaCount( lua_State *L ) { lua_pushinteger( L, (lua_Integer)Who( L, 1 ).size( )); return 1; }
int LuaExists( lua_State *L ) { lua_pushboolean( L, !Who( L, 1 ).empty( )); return 1; }

int LuaAlive( lua_State *L )
{
	int alive = 0;
	for( CBaseEntity *e : Who( L, 1 )) alive += Alive( e ) ? 1 : 0;
	lua_pushinteger( L, alive );
	return 1;
}

int LuaHealth( lua_State *L )
{
	const std::vector<CBaseEntity *> found = Who( L, 1 );
	lua_pushnumber( L, found.empty() || ( found[0]->MyMonsterPointer() && !Alive( found[0] )) ? 0 : found[0]->pev->health );
	return 1;
}

int LuaPos( lua_State *L )
{
	const std::vector<CBaseEntity *> found = Who( L, 1 );
	if( found.empty( )) return 0;
	const Vector spot = Middle( found[0] );
	for( int i = 0; i < 3; ++i ) lua_pushnumber( L, spot[i] );
	return 3;
}

int LuaClass( lua_State *L )
{
	const std::vector<CBaseEntity *> found = Who( L, 1 );
	if( found.empty( )) return 0;
	lua_pushstring( L, STRING( found[0]->pev->classname ));
	return 1;
}

int LuaName( lua_State *L )
{
	const std::vector<CBaseEntity *> found = Who( L, 1 );
	if( found.empty( )) return 0;
	lua_pushstring( L, STRING( found[0]->pev->targetname ));
	return 1;
}

int LuaFind( lua_State *L )
{
	const std::vector<CBaseEntity *> found = Who( L, 1 );
	const size_t index = (size_t)luaL_optinteger( L, 2, 1 ) - 1;
	if( index >= found.size( )) return 0;
	Push( L, Value( found[index] ));
	return 1;
}

// from the first place to the nearest of the second
int LuaDistance( lua_State *L )
{
	Vector from, to;
	if( !Place( L, 1, from, NULL )) { lua_pushnumber( L, 1000000 ); return 1; }
	if( lua_istable( L, 2 ))
	{
		Place( L, 2, to, NULL );
		lua_pushnumber( L, ( to - from ).Length( ));
		return 1;
	}
	float nearest = 1000000;
	for( CBaseEntity *e : Who( L, 2 )) nearest = Q_min( nearest, ( Middle( e ) - from ).Length( ));
	lua_pushnumber( L, nearest );
	return 1;
}

// like math.random
int LuaRandom( lua_State *L )
{
	if( lua_isnoneornil( L, 1 )) { lua_pushnumber( L, RANDOM_FLOAT( 0, 1 )); return 1; }
	const lua_Integer first = luaL_checkinteger( L, 1 ), second = luaL_optinteger( L, 2, 0 );
	const lua_Integer low = lua_isnoneornil( L, 2 ) ? 1 : first, high = lua_isnoneornil( L, 2 ) ? first : second;
	if( low > high ) return luaL_error( L, "random: nothing between %d and %d", (int)low, (int)high );
	lua_pushinteger( L, RANDOM_LONG( (int)low, (int)high ));
	return 1;
}

int LuaDifficulty( lua_State *L ) { lua_pushinteger( L, g_iSkillLevel ); return 1; }
int LuaTime( lua_State *L ) { lua_pushnumber( L, Now( )); return 1; }

const Op ops[] =
{
	{ "fire", LuaFire, ACTS }, { "remove", LuaRemove, ACTS }, { "kill", LuaKill, ACTS }, { "hurt", LuaHurt, ACTS }, { "move", LuaMove, ACTS },
	{ "spawn", LuaSpawn, ACTS }, { "sound", LuaSound, ACTS }, { "text", LuaText, ACTS }, { "shake", LuaShake, ACTS },
	{ "fade_out", LuaFadeOut, ACTS }, { "fade_in", LuaFadeIn, ACTS }, { "give", LuaGive, ACTS },
	{ "start", LuaStart, ACTS }, { "stop", LuaStop, ACTS }, { "print", LuaPrint, ACTS },
	{ "has", LuaHas, ASKS }, { "running", LuaRunning, ASKS }, { "count", LuaCount, ASKS }, { "exists", LuaExists, ASKS }, { "alive", LuaAlive, ASKS },
	{ "health", LuaHealth, ASKS }, { "pos", LuaPos, ASKS }, { "class", LuaClass, ASKS }, { "name", LuaName, ASKS }, { "find", LuaFind, ASKS },
	{ "anim", LuaAnim, ACTS }, { "part", LuaPart, ACTS }, { "attach", LuaAttach, ACTS }, { "glide", LuaGlide, ACTS }, { "face", LuaFace, ACTS },
	{ "drive", LuaDrive, ACTS }, { "motor", LuaMotor, ACTS }, { "silence", LuaSilence, ACTS }, { "seat", LuaSeat, ACTS },
	{ "usable", LuaUsable, ACTS },
	{ "lightning", LuaLightning, ACTS }, { "bolt", LuaBolt, ACTS }, { "go_map", LuaGoMap, ACTS }, { "driven", LuaDriven, ASKS },
	{ "distance", LuaDistance, ASKS }, { "random", LuaRandom, ASKS }, { "difficulty", LuaDifficulty, ASKS }, { "time", LuaTime, ASKS },
};

const char prelude[] =
	"function wait_dead(who, timeout) return wait_until(function() return alive(who) == 0 end, timeout) end\n"
	"function wait_driven(who, far, timeout) return wait_until(function() return driven(who) >= far end, timeout) end\n"
	"function wait_near(who, range, timeout) return wait_until(function() return distance(player, who) <= range end, timeout) end\n";

// --- loading a script ---------------------------------------------------------------------------

int EntityText( lua_State *L )
{
	Value v;
	Get( L, 1, v );
	lua_pushstring( L, Describe( v ).c_str( ));
	return 1;
}

int EntitySame( lua_State *L )
{
	EntityRef *a = (EntityRef *)luaL_testudata( L, 1, "entity" ), *b = (EntityRef *)luaL_testudata( L, 2, "entity" );
	lua_pushboolean( L, a && b && a->player == b->player && ( a->player || (CBaseEntity *)a->handle == (CBaseEntity *)b->handle ));
	return 1;
}

int UnknownGlobal( lua_State *L ) { return luaL_error( L, "unknown name \"%s\"", lua_type( L, 2 ) == LUA_TSTRING ? lua_tostring( L, 2 ) : "?" ); }
int LateGlobal( lua_State *L )
{
	return luaL_error( L, "\"%s\" would be forgotten when the game is saved: use local %s, or state.%s to keep it",
		lua_tostring( L, 2 ), lua_tostring( L, 2 ), lua_tostring( L, 2 ));
}

int Define( lua_State *L, std::map<std::string, int> &table, const char *what )
{
	const std::string name = luaL_checkstring( L, 1 );
	luaL_checktype( L, 2, LUA_TFUNCTION );
	if( current || looking ) return luaL_error( L, "%s() belongs at the top of the script, not inside a function", what );
	if( table.count( name )) return luaL_error( L, "%s \"%s\" is there twice", what, name.c_str( ));
	lua_pushvalue( L, 2 );
	table[name] = luaL_ref( L, LUA_REGISTRYINDEX );
	return 0;
}

int LuaStage( lua_State *L ) { return Define( L, program->stages, "stage" ); }
int LuaOn( lua_State *L ) { return Define( L, program->handlers, "on" ); }

bool ReadText( const std::string &path, std::string &text )
{
	int length = 0;
	byte *file = LOAD_FILE_FOR_ME( (char *)path.c_str(), &length );
	if( !file ) return false;
	text.assign( (const char *)file, length );
	FREE_FILE( file );
	if( !text.compare( 0, 3, "\xEF\xBB\xBF" )) text.erase( 0, 3 );
	return true;
}

int LuaInclude( lua_State *L )
{
	const std::string name = luaL_checkstring( L, 1 ), path = "scripts/" + name + ".lua";
	if( current || looking ) return luaL_error( L, "include() belongs at the top of the script" );
	if( name.find( ".." ) != std::string::npos ) return luaL_error( L, "include takes a name in the scripts folder" );
	for( const SourceFile &f : program->files ) if( f.path == path ) return 0;
	SourceFile file = { path, "" };
	if( !ReadText( path, file.text )) return luaL_error( L, "%s does not exist", path.c_str( ));
	program->files.push_back( file );
	if( luaL_loadbufferx( L, file.text.data(), file.text.size(), ( "@" + path ).c_str(), "t" ) != LUA_OK ) return lua_error( L );
	lua_call( L, 0, 0 );
	return 0;
}

// models and sounds of something that is spawned later, so that the game does not stop to load them
int LuaPrecache( lua_State *L )
{
	if( current || looking ) return luaL_error( L, "precache() belongs at the top of the script" );
	const std::string name = luaL_checkstring( L, 1 );
	const char *text = STRING( EngineString( name ));
	if( name.size() > 4 && !name.compare( name.size() - 4, 4, ".wav" )) PRECACHE_SOUND( (char *)text );
	else if( name.find( '/' ) != std::string::npos ) PRECACHE_MODEL( (char *)text );
	else UTIL_PrecacheOther( text );
	return 0;
}

// path(name, {{x, y, z}, ...}) for drive()
int LuaPath( lua_State *L )
{
	if( current || looking ) return luaL_error( L, "path() belongs at the top of the script" );
	const char *name = luaL_checkstring( L, 1 );
	luaL_checktype( L, 2, LUA_TTABLE );
	std::vector<Vector> points;
	const lua_Integer count = (lua_Integer)lua_rawlen( L, 2 );
	for( lua_Integer i = 1; i <= count; ++i )
	{
		lua_rawgeti( L, 2, i );
		points.push_back( Three( L, lua_gettop( L )));
		lua_pop( L, 1 );
	}
	if( points.size() < 2 ) return luaL_error( L, "path \"%s\" needs two points at least", name );
	Cinema_SetPath( name, points );
	return 0;
}

int Traceback( lua_State *L )
{
	luaL_traceback( L, L, lua_tostring( L, 1 ), 1 );
	return 1;
}

void Library( lua_State *L )
{
	luaL_requiref( L, "_G", luaopen_base, 1 );
	luaL_requiref( L, LUA_TABLIBNAME, luaopen_table, 1 );
	luaL_requiref( L, LUA_STRLIBNAME, luaopen_string, 1 );
	luaL_requiref( L, LUA_MATHLIBNAME, luaopen_math, 1 );
	luaL_requiref( L, LUA_UTF8LIBNAME, luaopen_utf8, 1 );
	lua_settop( L, 0 );
	// no files, no code from text, nothing that hides an error or differs between two runs
	for( const char *name : { "dofile", "loadfile", "load", "collectgarbage", "pcall", "xpcall", "warn" } )
	{
		lua_pushnil( L );
		lua_setglobal( L, name );
	}

	luaL_newmetatable( L, "entity" );
	lua_newtable( L );		// entity:health() is health( entity )
	for( const Op &op : ops )
	{
		lua_pushlightuserdata( L, (void *)&op );
		lua_pushcclosure( L, CallOp, 1 );
		lua_pushvalue( L, -1 );
		lua_setglobal( L, op.name );
		lua_setfield( L, -2, op.name );
	}
	lua_setfield( L, -2, "__index" );
	lua_pushcfunction( L, EntityText );
	lua_setfield( L, -2, "__tostring" );
	lua_pushcfunction( L, EntitySame );
	lua_setfield( L, -2, "__eq" );
	lua_pop( L, 1 );

	lua_getglobal( L, "math" );
	lua_getglobal( L, "random" );
	lua_setfield( L, -2, "random" );
	lua_pushnil( L );
	lua_setfield( L, -2, "randomseed" );
	lua_pop( L, 1 );

	const luaL_Reg plain[] = { { "wait", LuaWait }, { "wait_until", LuaWaitUntil }, { "wait_for", LuaWaitFor }, { "go", LuaGo },
		{ "stage", LuaStage }, { "on", LuaOn }, { "include", LuaInclude }, { "precache", LuaPrecache }, { "path", LuaPath } };
	for( const luaL_Reg &r : plain ) lua_register( L, r.name, r.func );

	for( int global = 0; global < 2; ++global )
	{
		lua_newtable( L );
		lua_newtable( L );
		const luaL_Reg methods[] = { { "__index", StateGet }, { "__newindex", StateSet }, { "__pairs", StatePairs } };
		for( const luaL_Reg &m : methods )
		{
			lua_pushboolean( L, global );
			lua_pushcclosure( L, m.func, 1 );
			lua_setfield( L, -2, m.name );
		}
		lua_setmetatable( L, -2 );
		lua_setglobal( L, global ? "campaign" : "state" );
	}
	Value player;
	player.type = 'p';
	Push( L, player );
	lua_setglobal( L, "player" );
	lua_pushstring( L, STRING( gpGlobals->mapname ));
	lua_setglobal( L, "map" );

	luaL_dostring( L, prelude );
	lua_pushglobaltable( L );
	lua_newtable( L );
	lua_pushcfunction( L, UnknownGlobal );
	lua_setfield( L, -2, "__index" );
	lua_setmetatable( L, -2 );
	lua_pop( L, 1 );
}

int LineAt( const std::string &text, size_t position )
{
	int line = 1;
	for( size_t i = 0; i < position && i < text.size(); ++i ) line += text[i] == '\n';
	return line;
}

struct Token
{
	enum { NAME, TEXT, SIGN } kind;
	std::string text;
	int line;
};

// just enough of Lua to tell names, texts and comments apart
std::vector<Token> Tokens( const std::string &source )
{
	std::vector<Token> tokens;
	size_t at = 0;
	const auto longEnd = [&]( size_t from ) { return Q_min( source.find( "]]", from ), source.size( )); };
	while( at < source.size( ))
	{
		const char c = source[at];
		const size_t begin = at;
		const auto add = [&]( int kind, const std::string &text ) { tokens.push_back( { (decltype( Token::kind ))kind, text, LineAt( source, begin ) } ); };
		if( !source.compare( at, 4, "--[[" )) at = longEnd( at ) + 2;
		else if( !source.compare( at, 2, "--" )) at = Q_min( source.find( '\n', at ), source.size( ));
		else if( !source.compare( at, 2, "[[" ))
		{
			at = longEnd( at );
			add( Token::TEXT, source.substr( begin + 2, at - begin - 2 ));
			at += 2;
		}
		else if( c == '"' || c == '\'' )
		{
			for( ++at; at < source.size() && source[at] != c; ++at ) if( source[at] == '\\' ) ++at;
			add( Token::TEXT, source.substr( begin + 1, Q_min( at, source.size( )) - begin - 1 ));
			++at;
		}
		else if( isalpha( (unsigned char)c ) || c == '_' )
		{
			while( at < source.size() && ( isalnum( (unsigned char)source[at] ) || source[at] == '_' )) ++at;
			add( Token::NAME, source.substr( begin, at - begin ));
		}
		else
		{
			at += source.compare( at, 2, ".." ) ? 1 : 2;
			if( !isspace( (unsigned char)c )) add( Token::SIGN, source.substr( begin, at - begin ));
		}
	}
	return tokens;
}

// Names are only text, so a misspelt one would just never happen. Compare the ones written out in the script
// with the map and with each other.
void CheckNames( void )
{
	static const std::set<std::string> calls = { "fire", "go", "start", "stop", "on", "wait_for", "wait_dead", "wait_near" };
	static const std::set<std::string> keys = { "name", "target", "targetname", "killtarget", "TriggerTarget", "netname" };
	std::string entities;
	int length = 0;
	char path[128];
	snprintf( path, sizeof( path ), "maps/%s.bsp", STRING( gpGlobals->mapname ));
	if( byte *file = LOAD_FILE_FOR_ME( path, &length ))
	{
		int lump[2];	// the entities are the first one
		if( length > 12 )
		{
			memcpy( lump, file + 4, sizeof( lump ));
			if( lump[0] > 0 && lump[1] > 0 && lump[0] <= length && lump[1] <= length - lump[0] ) entities.assign( (const char *)file + lump[0], lump[1] );
		}
		FREE_FILE( file );
	}

	struct Use { std::string path, call, name; int line; };
	std::vector<Use> uses;
	std::set<std::string> known, fired;
	for( const SourceFile &f : program->files )
	{
		const std::vector<Token> t = Tokens( f.text );
		for( size_t i = 0; i + 2 < t.size(); ++i )
		{
			if( t[i].kind != Token::NAME ) continue;
			const size_t text = t[i + 1].text == "(" && t[i + 1].kind == Token::SIGN ? i + 2 : i + 1;
			const bool whole = text + 1 >= t.size() || t[text + 1].text != "..";	// not "wave" .. number
			if( calls.count( t[i].text ) && t[text].kind == Token::TEXT && whole ) uses.push_back( { f.path, t[i].text, t[text].text, t[i].line } );
			if( keys.count( t[i].text ) && t[i + 1].text == "=" && t[i + 2].kind == Token::TEXT )
			{
				known.insert( t[i + 2].text );
				fired.insert( t[i + 2].text );
			}
		}
	}
	for( const Use &u : uses )
	{
		if( u.call == "fire" ) fired.insert( u.name );
		if( u.call == "wait_for" || u.call == "on" ) known.insert( u.name );
	}
	for( const Use &u : uses )
	{
		// a multi_manager has the names as keys, a repeated one with #1 behind it
		const bool inMap = entities.find( "\"" + u.name + "\"" ) != std::string::npos || entities.find( "\"" + u.name + "#" ) != std::string::npos;
		const char *problem = NULL;
		if( u.call == "go" || u.call == "start" || u.call == "stop" )
		{
			if( !program->stages.count( u.name )) problem = "there is no such stage";
		}
		else if( u.call == "on" || u.call == "wait_for" )
		{
			if( !inMap && !fired.count( u.name )) problem = "nothing in the map fires that name";
		}
		else if( !inMap && !known.count( u.name ) && !UTIL_FindEntityByTargetname( NULL, u.name.c_str( )))
			problem = "nothing in the map has that name";
		if( problem ) Print( "Warning: script: %s:%d: %s \"%s\": %s\n", u.path.c_str(), u.line, u.call.c_str(), u.name.c_str(), problem );
	}
}

std::string ScriptPath( void ) { return std::string( "maps/" ) + STRING( gpGlobals->mapname ) + "/script.lua"; }

Progress Pack( const Task &t )
{
	Progress p = t;
	p.left = t.until < 0 ? -1 : Q_max( t.until - Now(), 0.0f );
	return p;
}

// false: the program that was there before goes on
bool Load( void )
{
	SourceFile main = { ScriptPath(), "" };
	if( !ReadText( main.path, main.text )) return false;

	std::vector<Progress> running = pending;
	for( auto &t : tasks )
		if( !t->dead && t->waiting != WAIT_NOTHING ) running.push_back( Pack( *t ));

	std::unique_ptr<Program> previous = std::move( program );
	program.reset( new Program );
	program->files.push_back( main );
	lua_State *L = program->L = luaL_newstate();
	Library( L );

	steps = 0;
	lua_sethook( L, StepHook, LUA_MASKCOUNT, 1000000 );
	lua_pushcfunction( L, Traceback );
	const int status = luaL_loadbufferx( L, main.text.data(), main.text.size(), ( "@" + main.path ).c_str(), "t" );
	if( status != LUA_OK || lua_pcall( L, 0, 0, 1 ) != LUA_OK )
	{
		Print( "^1Error:^7 script: %s\n", lua_tostring( L, -1 ));
		const std::vector<SourceFile> files = program->files;	// watch these for the correction
		if( previous )
		{
			Print( "script: not reloaded, the version from before goes on\n" );
			previous->files = files;
			program = std::move( previous );
		}
		else
		{
			lua_close( program->L );	// nothing runs, but the files are watched
			program->L = NULL;
			program->stages.clear();
			program->handlers.clear();
		}
		return false;
	}
	lua_settop( L, 0 );
	lua_sethook( L, NULL, 0, 0 );
	lua_pushglobaltable( L );
	lua_getmetatable( L, -1 );
	lua_pushcfunction( L, LateGlobal );
	lua_setfield( L, -2, "__newindex" );
	lua_settop( L, 0 );

	tasks.clear();	// their coroutines go with the program before
	previous.reset();
	pending.clear();
	std::set<const void *> seen;
	for( auto &f : program->stages ) FindConstants( L, f.second, seen );
	for( auto &f : program->handlers ) FindConstants( L, f.second, seen );
	CheckNames();
	for( const Progress &p : running ) StartTask( p, true );
	Sweep();
	Print( "script: %s loaded, %d stages, %d handlers%s\n", main.path.c_str(), (int)program->stages.size(), (int)program->handlers.size(),
		running.empty() ? "" : ( ", " + std::to_string( running.size( )) + " running" ).c_str( ));
	return true;
}

void Clear( void )
{
	tasks.clear();
	program.reset();
	state.clear();
	strings.clear();
	started = false;
	current = NULL;
	looking = false;
	depth = 0;
}

// --- saving -------------------------------------------------------------------------------------

struct Writer
{
	std::string out;
	std::vector<EHANDLE> entities;

	void Int( long long n ) { char t[32]; snprintf( t, sizeof( t ), "%lld ", n ); out += t; }
	void Float( double n ) { char t[40]; snprintf( t, sizeof( t ), "%.17g ", n ); out += t; }
	void Text( const std::string &s ) { Int( (long long)s.size( )); out += s; out += ' '; }
	void Put( const Value &v )
	{
		out += v.type;
		out += ' ';
		if( v.type == 'i' ) Int( v.integer );
		else if( v.type == 'n' ) Float( v.number );
		else if( v.type == 's' ) Text( v.text );
		else if( v.type == 'e' )
		{
			size_t i = 0;
			EHANDLE handle = v.entity;
			for( ; i < entities.size() && (CBaseEntity *)entities[i] != (CBaseEntity *)handle; ++i );
			if( i == entities.size( )) entities.push_back( handle );
			Int( (long long)i );
		}
	}
	void Put( const std::vector<Value> &list ) { Int( (long long)list.size( )); for( const Value &v : list ) Put( v ); }
	void Put( const Values &table ) { Int( (long long)table.size( )); for( auto &v : table ) { Text( v.first ); Put( v.second ); } }
};

struct Reader
{
	const std::string &in;
	std::vector<EHANDLE> &entities;
	size_t at = 0;

	std::string Word( void )
	{
		const size_t end = Q_min( in.find( ' ', at ), in.size( ));
		const std::string word = in.substr( at, end - at );
		at = Q_min( end + 1, in.size( ));
		return word;
	}
	long long Int( void ) { return atoll( Word().c_str( )); }
	double Float( void ) { return atof( Word().c_str( )); }
	std::string Text( void )
	{
		const size_t size = Count();
		const std::string s = in.substr( at, size );
		at = Q_min( at + size + 1, in.size( ));
		return s;
	}
	int Count( void )
	{
		const long long n = Int(), left = (long long)( in.size() - at );
		return (int)( n < 0 ? 0 : n < left ? n : left );
	}
	Value One( void )
	{
		Value v;
		const std::string type = Word();
		v.type = type.empty() ? '0' : type[0];
		if( v.type == 'i' ) v.integer = Int();
		else if( v.type == 'n' ) v.number = Float();
		else if( v.type == 's' ) v.text = Text();
		else if( v.type == 'e' )
		{
			const size_t i = (size_t)Int();
			if( i < entities.size( )) v.entity = entities[i];
		}
		return v;
	}
	std::vector<Value> List( void ) { std::vector<Value> list( Count( )); for( Value &v : list ) v = One(); return list; }
	Values Table( void ) { Values table; for( int n = Count(); n > 0; --n ) { const std::string key = Text(); table[key] = One(); } return table; }
};

// the save format knows only fields of fixed size
struct Part
{
	int more;		// another one follows
	int length;
	int count;
	char text[2048];
	EHANDLE entities[32];
};

TYPEDESCRIPTION partFields[] =
{
	DEFINE_FIELD( Part, more, FIELD_INTEGER ),
	DEFINE_FIELD( Part, length, FIELD_INTEGER ),
	DEFINE_FIELD( Part, count, FIELD_INTEGER ),
	DEFINE_ARRAY( Part, text, FIELD_CHARACTER, 2048 ),
	DEFINE_ARRAY( Part, entities, FIELD_EHANDLE, 32 ),
};

void WriteParts( CSave &save, const Writer &writer )
{
	size_t text = 0, entity = 0;
	do
	{
		Part part;
		memset( &part, 0, sizeof( part ));
		part.length = (int)Q_min( sizeof( part.text ), writer.out.size() - text );
		part.count = (int)Q_min( ARRAYSIZE( part.entities ), writer.entities.size() - entity );
		memcpy( part.text, writer.out.data() + text, part.length );
		for( int i = 0; i < part.count; ++i ) part.entities[i] = writer.entities[entity + i];
		text += part.length;
		entity += part.count;
		part.more = text < writer.out.size() || entity < writer.entities.size();
		save.WriteFields( "LuaPart", &part, partFields, ARRAYSIZE( partFields ));
		if( !part.more ) break;
	} while( true );
}

bool ReadParts( CRestore &restore, std::string &text, std::vector<EHANDLE> &entities )
{
	Part part;
	do
	{
		memset( &part, 0, sizeof( part ));
		if( restore.Empty() || !restore.ReadFields( "LuaPart", &part, partFields, ARRAYSIZE( partFields ))) return false;
		text.append( part.text, Q_max( 0, Q_min( part.length, (int)sizeof( part.text ))));
		for( int i = 0; i < part.count && i < (int)ARRAYSIZE( part.entities ); ++i ) entities.push_back( part.entities[i] );
	} while( part.more );
	return true;
}

const int SAVE_VERSION = 1;

// carries the script through saved games. There is one in every map with a script
class CMapScript : public CPointEntity
{
public:
	int Save( CSave &save )
	{
		if( !CPointEntity::Save( save )) return 0;
		Writer w;
		std::vector<Progress> running = pending;
		for( auto &t : tasks ) if( !t->dead && t->waiting != WAIT_NOTHING ) running.push_back( Pack( *t ));
		w.Int( SAVE_VERSION );
		w.Int( started );
		w.Put( state );
		w.Int( (long long)running.size( ));
		for( const Progress &p : running )
		{
			w.Text( p.name );
			w.Int( p.forgetful );
			w.Float( p.left );
			w.Put( p.args );
			w.Int( (long long)p.log.size( ));
			for( const Entry &e : p.log ) { w.Text( e.op ); w.Put( e.values ); }
		}
		WriteParts( save, w );
		return 1;
	}

	int Restore( CRestore &restore )
	{
		if( !CPointEntity::Restore( restore )) return 0;
		std::string text;
		std::vector<EHANDLE> entities;
		if( !ReadParts( restore, text, entities )) return 1;
		Reader r = { text, entities };
		if( r.Int() != SAVE_VERSION ) return 1;
		Clear();
		pending.clear();
		started = r.Int() != 0;
		state = r.Table();
		for( int n = r.Count(); n > 0; --n )
		{
			Progress p;
			p.name = r.Text();
			p.forgetful = r.Int() != 0;
			p.left = (float)r.Float();
			p.args = r.List();
			for( int k = r.Count(); k > 0; --k )
			{
				Entry e;
				e.op = r.Text();
				e.values = r.List();
				p.log.push_back( std::move( e ));
			}
			pending.push_back( std::move( p ));
		}
		restored = true;
		return 1;
	}
};
}

LINK_ENTITY_TO_CLASS( map_script, CMapScript )

// --- called by the game -------------------------------------------------------------------------

void Script_MapStarted( void )
{
	if( !restored )
	{
		Clear();
		pending.clear();
	}
	restored = false;
	std::string text;
	if( g_pGameRules->IsMultiplayer() || !ReadText( ScriptPath(), text )) return;
	if( !UTIL_FindEntityByClassname( NULL, SCRIPT_CLASS ))
	{
		edict_t *edict = CREATE_NAMED_ENTITY( MAKE_STRING( SCRIPT_CLASS ));
		if( !FNullEnt( edict )) DispatchSpawn( edict );
	}
	nextWatch = 0;
	Load();
}

void Script_MapEnded( void )
{
	Clear();
	pending.clear();
	restored = false;
}

void Script_Frame( void )
{
	if( !program ) return;
	if( nextWatch == 0 || nextWatch > Now() + WATCH ) nextWatch = Now() + WATCH;
	if( Now() >= nextWatch )
	{
		nextWatch = Now() + WATCH;
		std::string text;
		bool changed = false;
		for( SourceFile &f : program->files )
			if( ReadText( f.path, text ) && text != f.text )
			{
				changed = true;
				f.text = text;
			}
		if( changed ) Load();
	}
	if( !program || !program->L ) return;

	CBasePlayer *player = Player();
	if( !player ) return;
	if( !started )
	{
		started = true;
		if( program->stages.count( "start" ))
		{
			Progress progress;
			progress.name = "start";
			StartTask( progress, false );
		}
	}

	const size_t count = tasks.size();	// the ones that start meanwhile wait for the next frame
	for( size_t i = 0; i < count; ++i )
	{
		Task *t = tasks[i].get();
		if( t->dead ) continue;
		const bool due = t->until >= 0 && Now() >= t->until;
		if( t->waiting == WAIT_TIME && due )
		{
			t->clock = t->until;
			Continue( t, "wait", {} );
		}
		else if( t->waiting == WAIT_CONDITION && ( due || Now() >= t->poll ))
		{
			t->poll = Now() + POLL;
			t->clock = Now();
			const bool met = Look( t );
			if( !t->dead && ( met || due )) Continue( t, "wait_until", { Value( met ) } );
		}
		else if( t->waiting == WAIT_FIRED && due )
		{
			t->clock = Now();
			Continue( t, "wait_for", { Value( false ) } );
		}
	}
	Sweep();
}

void Script_Fired( const char *name, CBaseEntity *activator, int type, float value )
{
	if( !program || !program->L || !name || !*name ) return;
	std::vector<Task *> waiting;
	for( auto &t : tasks )
		if( !t->dead && t->waiting == WAIT_FIRED && t->fired == name ) waiting.push_back( t.get( ));

	// first the on() function, so that a stage that waited can use what it did
	if( program->handlers.count( name ))
	{
		Progress progress;
		progress.name = std::string( "on " ) + name;
		if( Running( progress.name ))
			ALERT( at_aiconsole, "script: \"%s\" is still busy, this time is ignored\n", progress.name.c_str( ));
		else
		{
			progress.args = { Value( activator ), Value( std::string( type >= USE_OFF && type <= USE_TOGGLE ? useNames[type] : "toggle" )), Value( (double)value ) };
			StartTask( progress, false );
		}
	}
	for( Task *t : waiting )
	{
		if( t->dead || t->waiting != WAIT_FIRED ) continue;
		t->clock = Now();
		Continue( t, "wait_for", { activator ? Value( activator ) : Value( true ) } );
	}
	Sweep();
}

void Script_NewGame( void ) { campaign.clear(); }

void Script_SaveCampaign( CSave &save )
{
	Writer w;
	w.Int( SAVE_VERSION );
	w.Put( campaign );
	WriteParts( save, w );
}

void Script_RestoreCampaign( CRestore &restore )
{
	std::string text;
	std::vector<EHANDLE> entities;
	campaign.clear();
	if( !ReadParts( restore, text, entities )) return;	// saved by an older version
	Reader r = { text, entities };
	if( r.Int() == SAVE_VERSION ) campaign = r.Table();
}

// --- console ------------------------------------------------------------------------------------

namespace
{
bool Allowed( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 )
	{
		Print( "script commands need sv_cheats 1\n" );
		return false;
	}
	if( program && program->L ) return true;
	Print( "No script is running, %s %s\n", ScriptPath().c_str(), program ? "has an error" : "does not exist" );
	return false;
}

void Info_f( void )
{
	if( !Allowed( )) return;
	std::string names;
	for( auto &s : program->stages ) names += " " + s.first;
	Print( "script: %s\n  stages:%s\n", ScriptPath().c_str(), names.c_str( ));
	names.clear();
	for( auto &h : program->handlers ) names += " " + h.first;
	Print( "  on:%s\n", names.c_str( ));
	for( auto &t : tasks )
	{
		if( t->dead ) continue;
		lua_Debug where;
		int line = 0;
		for( int level = 0; lua_getstack( t->co, level, &where ); ++level )
		{
			lua_getinfo( t->co, "Sl", &where );
			// the line of the script, not of a helper
			if( where.currentline > 0 && where.source[0] == '@' ) { line = where.currentline; break; }
		}
		char left[64] = "";
		if( t->until >= 0 ) snprintf( left, sizeof( left ), "%s%.1f s", t->waiting == WAIT_TIME ? "" : ", gives up in ", t->until - Now( ));
		Print( "  running \"%s\", line %d: waits %s%s%s (%d entries)\n", t->name.c_str(), line,
			t->waiting == WAIT_CONDITION ? "until something is true" : t->waiting == WAIT_FIRED ? "for " : "", t->fired.c_str(), left, (int)t->log.size( ));
	}
	for( auto &v : state ) Print( "  state.%s = %s\n", v.first.c_str(), Describe( v.second ).c_str( ));
	for( auto &v : campaign ) Print( "  campaign.%s = %s\n", v.first.c_str(), Describe( v.second ).c_str( ));
}

void Reload_f( void )
{
	if( !g_enable_cheats || g_enable_cheats->value == 0 ) Print( "script commands need sv_cheats 1\n" );
	else if( program ) Load();
	else Script_MapStarted();	// the file is new
}

void Restart_f( void )
{
	if( !Allowed( )) return;
	for( auto &t : tasks ) t->dead = true;
	Sweep();
	state.clear();
	started = false;
	Load();
}

void Stage_f( void )
{
	if( !Allowed( )) return;
	const std::string name = CMD_ARGV( 1 );
	if( !program->stages.count( name )) { Print( "There is no stage \"%s\"\n", name.c_str( )); return; }
	for( auto &t : tasks ) if( t->name == name ) t->dead = true;
	Progress progress;
	progress.name = name;
	StartTask( progress, false );
	Sweep();
}

// one line of Lua, for trying things out
void Run_f( void )
{
	if( !Allowed( )) return;
	lua_State *L = program->L;
	const std::string code = CMD_ARGS();
	if( luaL_loadbufferx( L, code.data(), code.size(), "=console", "t" ) != LUA_OK )
	{
		Print( "%s\n", lua_tostring( L, -1 ));
		lua_pop( L, 1 );
		return;
	}
	const std::string name = "console";
	if( program->stages.count( name )) luaL_unref( L, LUA_REGISTRYINDEX, program->stages[name] );
	program->stages[name] = luaL_ref( L, LUA_REGISTRYINDEX );
	for( auto &t : tasks ) if( t->name == name ) t->dead = true;
	Progress progress;
	progress.name = name;
	StartTask( progress, false );
	Sweep();
}
}

void Script_RegisterCommands( void )
{
	g_engfuncs.pfnAddServerCommand( "script_info", Info_f );
	g_engfuncs.pfnAddServerCommand( "script_reload", Reload_f );
	g_engfuncs.pfnAddServerCommand( "script_restart", Restart_f );
	g_engfuncs.pfnAddServerCommand( "script_stage", Stage_f );
	g_engfuncs.pfnAddServerCommand( "script_run", Run_f );
}
