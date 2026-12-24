#ifndef GL_LIQUID_H
#define GL_LIQUID_H
// Liquid in a bottle, see gl_liquid.c

// is this texture the inside of a bottle, or its glass?
qboolean R_IsLiquidTexture( const char *name );
qboolean R_IsBottleGlass( const char *name );
// draws the mesh only as high as the liquid stands in it
void R_LiquidDraw( const short *tricmds, float s, float t, vec3_t *verts, vec3_t *norms );
void R_LiquidInit( void );

#endif
