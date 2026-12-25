#pragma once

// beyond rt_draw_distance. size: of the whole thing, large things are seen from farther away
qboolean R_PointTooFar( const vec3_t at, float size );
qboolean R_TooFar( const vec3_t mins, const vec3_t maxs );
// corpses, loose objects and temporary entities. The server leaves out all others
qboolean R_EntityTooFar( cl_entity_t *e );
