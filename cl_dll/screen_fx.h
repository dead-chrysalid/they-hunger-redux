// They Hunger Redux: screen effects state (blood on the lens, body states, VHS).
// The renderer draws them (RTGL1 EfHorror / EfVhs); this file only collects what
// happened and sends it once a frame through the _rt_fx cvar.
#pragma once

void ScreenFx_Damage( int damage, long bitsDamage, const float *vecFrom );
void ScreenFx_Heal( void );
void ScreenFx_Splash( float strength ); // blood thrown on the lens from the front (no hit)
void ScreenFx_SetRage( float level );     // Chainsaw Massacre: drives the heartbeat vignette
void ScreenFx_Frame( void );
void ScreenFx_Reset( void );
void ScreenFx_Init( void ); // test commands
