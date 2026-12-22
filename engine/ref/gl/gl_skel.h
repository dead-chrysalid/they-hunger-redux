/*
gl_skel.h - client playback of modern skeletal models: cross-fades, overlay
layers and springs. Sampling itself is in common/skel_pose.c
*/
#pragma once
#ifndef GL_SKEL_H
#define GL_SKEL_H

#include "skel_pose.h"

void R_SkelNewMap( void );

// turns the sampled pose of the current sequence into the one to show
void R_SkelAnimate( cl_entity_t *e, model_t *mod, const studiohdr_t *hdr, float frame, double time, float pos[][3], vec4_t *q );

// lets a joint swing. call for every joint once its world transform is known, parents first
void R_SkelSpring( const cl_entity_t *e, const studiohdr_t *hdr, int bone, matrix3x4 transform );

// r_skel_debug: joints and hitboxes over the picture
extern cvar_t *r_skel_debug;
void R_SkelDebugAdd( const cl_entity_t *e, const studiohdr_t *hdr, float frame, const matrix3x4 *shown, const matrix3x4 *traced );
void R_SkelDebugDraw( void );

#endif//GL_SKEL_H
