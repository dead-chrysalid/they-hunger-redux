#ifndef GL_WOUNDS_H
#define GL_WOUNDS_H
// Impact damage on studio models: wounds that open the skin (a per-vertex damage
// amount the renderer turns into flesh, see RG_MESH_PRIMITIVE_WOUND_LAYER1) and a
// procedural flinch that kicks the bones around the hit. Hits arrive through the
// "r_impact" command from the client DLL.

#define WOUND_MAX_SPHERES 48

typedef struct
{
	vec3_t center;
	float  radius;
	float  strength;
} wound_sphere_t;

void R_WoundsInit( void );
void R_WoundsShutdown( void );
void R_WoundsNewMap( void );

// before the ragdoll takes the pose: bend the bones of a live model around recent hits
void R_WoundsFlinch( cl_entity_t *e, studiohdr_t *header, matrix3x4 *bones );

// once per drawn model, with its final bones: world space wound spheres, 0 if none
int R_WoundsSpheres( cl_entity_t *e, studiohdr_t *header, const matrix3x4 *bones,
	wound_sphere_t *out, int max );

// hits waiting to be placed on the mesh: a ray each
int R_WoundsPendingCount( cl_entity_t *e );
qboolean R_WoundsPendingRay( cl_entity_t *e, int index, vec3_t origin, vec3_t dir, float *maxDist );
// the closest mesh point found along a pending ray (dist), or the nearest vertex (miss)
void R_WoundsOffer( cl_entity_t *e, int index, float dist, float miss, int bone, const vec3_t local );

const char *R_WoundsTextureName( void );
float R_WoundsTessEdge( void );
qboolean R_WoundsDebug( void );
float R_WoundsTile( void );
float R_WoundsDepth( void );
int R_WoundsRevision( cl_entity_t *e );
float R_WoundsBrightness( void );


// r_cpu_profile 1: where the renderer's CPU time goes, printed every 2 seconds
enum { PROF_FRAME, PROF_RENDER, PROF_SUBMIT, PROF_STUDIO, PROF_BONES, PROF_SKIN, PROF_MESHES, PROF_WOUNDMESH, PROF_WOUNDRAYS, PROF_FLINCH, PROF_DECALS, PROF_RAGDOLL, PROF_SECTIONS };
enum { PROFC_WOUNDVERTS, PROFC_WOUNDMESHES, PROFC_PLAINMESHES, PROFC_DECALS, PROFC_STUDIOMODELS, PROFC_PIECES, PROFC_PIECESLEFTOUT, PROFC_PIECEVERTS, PROFC_COUNTERS };
extern qboolean r_prof_on;
double R_ProfNow( void );
void R_ProfAdd( int section, double seconds );
void R_ProfCount( int counter, int n );
void R_ProfFrame( void );
#define PROF_BEGIN( var ) const double var = r_prof_on ? R_ProfNow() : 0.0
#define PROF_END( section, var ) do { if( r_prof_on ) R_ProfAdd( section, R_ProfNow() - ( var )); } while( 0 )
#endif
