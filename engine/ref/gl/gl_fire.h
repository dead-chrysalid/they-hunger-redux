#ifndef GL_FIRE_H
#define GL_FIRE_H
// Fire: the cells of the game and burning models as flames (RayTracedGL1 draws them, rgProvideFire),
// their light, burnt ground and spilled fuel, and how burnt a model is.
#if XASH_RAYTRACING
void R_FireInit( void );
void R_FireNewMap( void );
// for each studio model with its final bones
void R_FireModel( const cl_entity_t *e, const studiohdr_t *hdr, const matrix3x4 *bones );
// how black the entity is and how much that glows
void R_FireScorch( const cl_entity_t *e, float *scorch, float *glow );
// before the frame is drawn: lights, decals, flames
void R_FireSubmit( void );
#endif
#endif
