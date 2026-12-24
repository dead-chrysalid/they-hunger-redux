#pragma once
// maps/worlds.txt: which big map an original map is part of now. See worlds.cpp
void Worlds_Load( void );
const char *Worlds_Find( const char *map );
