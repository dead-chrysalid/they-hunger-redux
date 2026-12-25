/*
nav_build.h - where monsters can walk in a map from Blender
*/
#pragma once
#ifndef NAV_BUILD_H
#define NAV_BUILD_H

void Nav_Init( void );
void Nav_Frame( void );	// of the server: starts when the map runs, and takes the result
void Nav_Stop( void );	// before triangles are freed or changed
void Nav_Again( void );	// the triangles are final

#endif
