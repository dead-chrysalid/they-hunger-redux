#pragma once

// 0 beyond rt_draw_distance, below 1 shortly before it. size: of the whole thing, large things are seen from farther away
float R_DistanceShare( const vec3_t at, float size );
qboolean R_TooFar( const vec3_t mins, const vec3_t maxs );
// corpses, loose objects and temporary entities. The server leaves out all others
qboolean R_EntityTooFar( cl_entity_t *e );
// for a lamp of the map: full up to rt_light_distance, nothing from half as much more on
float R_LampShare( const vec3_t at );
