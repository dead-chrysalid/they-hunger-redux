// Regression checks, see regress.cpp
#pragma once
#ifndef REGRESS_H
#define REGRESS_H

void Regress_RegisterCommands( void );
void Regress_MapStarted( void );
void Regress_Frame( void );
// something happened that belongs to a scene, for test_scenes. Costs nothing when no test runs
void Regress_Event( const char *kind, const char *name, const char *more );

#endif
