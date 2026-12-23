/*
skel.h - modern skeletal models (glTF 2.0 binary)

A .glb is compiled at load time into one relocatable block. Its head is a
regular studiohdr_t, so everything that reads studio structures (hitbox
traces, server animation code, ragdolls, wounds, dismemberment) works on it
unchanged. What the studio format cannot express follows in the skel_header_t
found through Skel_FromStudio().

See Documentation/skeletal-animation.md for the asset conventions.
*/
#pragma once
#ifndef SKEL_H
#define SKEL_H

#include <stdint.h>
#include "studio.h"

#define IDGLBHEADER		(('F'<<24)+('T'<<16)+('l'<<8)+'g')	// little-endian "glTF"
#define IDSKELHEADER	(('L'<<24)+('E'<<16)+('K'<<8)+'S')	// little-endian "SKEL"
#define SKEL_VERSION	1

#define SKEL_MAX_SPRINGS	32
#define SKEL_MAX_LIGHTS	16
#define SKEL_MAX_BLENDS		16	// clips in one blend grid

// clip and sequence flags
#define SKEL_ADDITIVE	0x0001	// pose is a difference to the bind pose, added on top

typedef enum
{
	SKEL_STEP = 0,
	SKEL_LINEAR,
	SKEL_CUBIC,		// values are in-tangent, value, out-tangent
} skelinterp_t;

// All offsets are in bytes from the start of studiohdr_t.

// one animated channel, keys have their own times
typedef struct
{
	int32_t		numkeys;		// 0: the joint keeps its rest value
	int32_t		interp;		// skelinterp_t
	int32_t		timeindex;	// float [numkeys]
	int32_t		valueindex;	// vec3_t (position) or vec4_t (xyzw rotation) per key
} skel_track_t;

typedef struct
{
	char		name[MAXSTUDIONAME];
	float		duration;		// seconds
	int32_t		flags;
	int32_t		trackindex;	// skel_track_t [numbones][2]: position, rotation
} skel_clip_t;

// extends the mstudioseqdesc_t with the same index
typedef struct
{
	int32_t		flags;
	float		fadein;		// seconds to take over from the previous sequence
	float		fadeout;		// seconds to give a layer back
	int32_t		columns, rows;	// blend grid: blending[0] selects the column, blending[1] the row
	int32_t		clipindex;	// int32_t [columns * rows]
	int32_t		mask;		// joint mask when played as a layer, -1 for every joint
} skel_sequence_t;

// extends the mstudiobonecontroller_t with the same index
typedef struct
{
	char		name[MAXSTUDIONAME];
	vec3_t		axis;		// in the parent joint's frame
} skel_controller_t;

typedef struct
{
	char		name[MAXSTUDIONAME];
	byte		weight[MAXSTUDIOBONES];
} skel_mask_t;

// secondary motion: the joint's tip follows the animation on a damped spring
typedef struct
{
	int32_t		bone;
	vec3_t		tip;		// in joint space
	float		stiffness;	// 1/s^2
	float		damping;		// 1/s
	float		gravity;		// units/s^2
	float		limit;		// largest deflection, radians
} skel_spring_t;

// a lamp that is part of the model and moves with a joint
typedef struct
{
	int32_t		bone;
	vec3_t		position;		// in joint space
	vec3_t		direction;	// in joint space, of a spot
	float		color[3];
	float		intensity;	// as _light of a map's lamp
	float		inner, outer;	// radians to the edge of the cone, outer 0: shines everywhere
	float		radius;		// of the source, units. 0: like the lamps of maps
	int32_t		bodypart;		// shines only while this body part ...
	int32_t		submodel;		// ... shows this choice. -1: always
	int32_t		scatters;		// seen in fog
} skel_light_t;

// where a body part comes off, in model space at the bind pose
typedef struct
{
	char		bodygroup[MAXSTUDIONAME];
	int32_t		bodypart;		// index into mstudiobodyparts_t
	int32_t		hitgroup;
	int32_t		bone;		// first joint of the removed part
	int32_t		stumpbone;	// joint that keeps the wound
	vec3_t		point;
	vec3_t		normal;		// points out of the stump
} skel_part_t;

// extends the mstudiotexture_t with the same index
typedef struct
{
	int32_t		dataindex;	// encoded image; only present while the model loads
	int32_t		datasize;		// 0: a plain color
	char		extension[4];
	byte		color[4];
} skel_texture_t;

typedef struct
{
	int32_t		id;
	int32_t		version;
	int32_t		restindex;	// float [numbones][7]: position, xyzw rotation
	int32_t		numclips, clipindex;
	int32_t		sequenceindex;
	int32_t		controllerindex;
	int32_t		nummasks, maskindex;
	int32_t		numsprings, springindex;
	int32_t		numparts, partindex;
	int32_t		textureindex;
	char		partsmodel[64];	// model with the detached pieces, one bodygroup for each part
	int32_t		numlights, lightindex;
} skel_header_t;

// NULL for the legacy format
static inline const skel_header_t *Skel_FromStudio( const studiohdr_t *hdr )
{
	const skel_header_t *skel;

	if( !hdr || hdr->studiohdr2index <= 0 || hdr->studiohdr2index > hdr->length - (int)sizeof( skel_header_t ))
		return NULL;
	skel = (const skel_header_t *)((const byte *)hdr + hdr->studiohdr2index);
	return ( skel->id == IDSKELHEADER && skel->version == SKEL_VERSION ) ? skel : NULL;
}

// One for each vertex: the way out of the body, as long as a wound may be deep there. Unlike the normals they
// are the same for all vertices at one point, so moving a surface along them never tears it.
static inline const vec3_t *Skel_SinkVectors( const studiohdr_t *hdr, const mstudiomodel_t *submodel )
{
	return Skel_FromStudio( hdr ) ? (const vec3_t *)((const byte *)hdr + submodel->normindex ) + submodel->numnorms : NULL;
}

#define SKEL_DATA( hdr, type, offset )	((const type *)((const byte *)( hdr ) + ( offset )))

#endif//SKEL_H
