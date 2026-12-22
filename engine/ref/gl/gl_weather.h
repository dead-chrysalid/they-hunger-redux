#pragma once

#if XASH_RAYTRACING
#include <RTGL1/RTGL1.h>

void R_WeatherInit( void );
void R_WeatherNewMap( void );
// the map's rain grid for the renderer
void R_WeatherFillSky( RgDrawFrameSkyParams *sky );
// the renderer's weather into the rt_weather_* cvars (thunder and rain sounds in the client)
void R_WeatherAfterFrame( RgInstance instance, const float *vieworg );
#endif
