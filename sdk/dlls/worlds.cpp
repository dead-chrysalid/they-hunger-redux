// Mega maps: maps/worlds.txt says which original maps are part of which big one now. Whoever wants to go to an original
// map comes to the big one, at the same landmark.
//
//     // original   now in
//     they2         valley
#include "extdll.h"
#include "util.h"
#include "worlds.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

static std::unordered_map<std::string, std::string> worlds;

void Worlds_Load( void )
{
	worlds.clear();
	byte *text = LOAD_FILE_FOR_ME( (char *)"maps/worlds.txt", NULL );
	if( !text )
		return;
	for( char *line = strtok( (char *)text, "\r\n" ); line; line = strtok( NULL, "\r\n" ))
	{
		char from[64], to[64];
		if( line[0] == '/' || sscanf( line, "%63s %63s", from, to ) != 2 )
			continue;
		for( char *c = from; *c; c++ )
			*c = tolower( *c );
		worlds[from] = to;
	}
	FREE_FILE( text );
}

const char *Worlds_Find( const char *map )
{
	std::string low( map );
	for( char &c : low )
		c = tolower( c );
	auto found = worlds.find( low );
	// a small map that still exists, and the big one that is running
	return found == worlds.end() ? map : found->second.c_str();
}
