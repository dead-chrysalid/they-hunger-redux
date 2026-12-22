/*
skel_pose.h - pose sampling and blending for modern skeletal models

Shared by the engine (hitboxes, attachments) and the renderer, so both see the
same pose. Poses are parent-relative: pos[] and xyzw q[], one entry per joint.
*/
#pragma once
#ifndef SKEL_POSE_H
#define SKEL_POSE_H

#include "skel.h"

// clip at a time in seconds
void Skel_SampleClip( const studiohdr_t *hdr, int clip, float time, float pos[][3], vec4_t *q );

// sequence at a studio frame. blend[] is 0..1 along the columns and rows of the blend grid
void Skel_SampleSequence( const studiohdr_t *hdr, int sequence, float frame, const float blend[2], float pos[][3], vec4_t *q );

// adds controller values: radians or units, one for each mstudiobonecontroller_t
void Skel_AdjustPose( const studiohdr_t *hdr, const float *adj, float pos[][3], vec4_t *q );

// moves pose 1 towards pose 2. mask (0..255 per joint) may be NULL
void Skel_BlendPose( int numbones, float pos1[][3], vec4_t *q1, float pos2[][3], vec4_t *q2, float s, const byte *mask );

// adds the difference between an additive pose and the rest pose
void Skel_AddPose( const studiohdr_t *hdr, float pos1[][3], vec4_t *q1, float pos2[][3], vec4_t *q2, float s, const byte *mask );

// quaternion helpers, xyzw, always along the short way
void Skel_QuatSlerp( const vec4_t a, const vec4_t b, float s, vec4_t out );
void Skel_QuatMul( const vec4_t a, const vec4_t b, vec4_t out );
void Skel_QuatInverse( const vec4_t q, vec4_t out );
void Skel_QuatFromAxis( const vec3_t axis, float angle, vec4_t out );

#endif//SKEL_POSE_H
