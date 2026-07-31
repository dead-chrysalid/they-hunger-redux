/*
hud_v6_cvars.h - archived toast controls and live HUD v7 tuning controls
*/
#ifndef CLDLL_HUD_V6_CVARS_H
#define CLDLL_HUD_V6_CVARS_H

void HudV6RegisterCvars();

float HudV6CvarFloat( const char *name, float fallback, float minimum, float maximum );
int HudV6CvarInt( const char *name, int fallback, int minimum, int maximum );

#endif // CLDLL_HUD_V6_CVARS_H
