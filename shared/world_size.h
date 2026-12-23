/*
world_size.h - how far the world reaches

Positions go from -WORLD_LIMIT to +WORLD_LIMIT on every axis. The original limit was 4096. A float has steps of
1/128 unit at the end, which is what the network sends, too.
*/
#ifndef WORLD_SIZE_H
#define WORLD_SIZE_H

#define WORLD_LIMIT		131072.0f
#define WORLD_LIMIT_BITS	17		// WORLD_LIMIT = 1 << WORLD_LIMIT_BITS

#endif//WORLD_SIZE_H
