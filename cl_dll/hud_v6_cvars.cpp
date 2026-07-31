/*
hud_v6_cvars.cpp - archived toast controls and live HUD v7 tuning controls
*/

#include "hud.h"
#include "cl_util.h"
#include "hud_v6_cvars.h"

namespace
{
struct HudV6CvarDefinition
{
	const char *name;
	const char *defaultValue;
};

const HudV6CvarDefinition g_HudV6Cvars[] =
{
	{ "hud_v6_toast_x", "8" },
	{ "hud_v6_toast_bottom", "216" },
	{ "hud_v6_toast_font_size", "28" },
	{ "hud_v6_toast_max_width_fraction", "0.45" },
	{ "hud_v6_toast_line_gap", "0" },
	{ "hud_v6_toast_visible_rows", "12" },
	{ "hud_v6_toast_character_time", "0.02" },
	{ "hud_v6_toast_lifetime", "8.0" },

	{ "hud_v7_status_x", "16" },
	{ "hud_v7_status_bottom", "16" },
	{ "hud_v7_status_height", "96" },
	{ "hud_v7_status_scale", "1.0" },
	{ "hud_v7_status_weapon_icon_x", "14" },
	{ "hud_v7_status_weapon_icon_y", "10" },
	{ "hud_v7_status_weapon_icon_width", "95" },
	{ "hud_v7_status_weapon_icon_height", "38" },
	{ "hud_v7_status_weapon_icon_scale", "1.0" },
	{ "hud_v7_status_health_x", "12" },
	{ "hud_v7_status_health_y", "72" },
	{ "hud_v7_status_health_font_size", "22" },
	{ "hud_v7_status_bar_x", "55" },
	{ "hud_v7_status_bar_y", "78" },
	{ "hud_v7_status_bar_width", "151" },
	{ "hud_v7_status_bar_height", "11" },
	{ "hud_v7_status_bar_scale", "1.0" },
	{ "hud_v7_status_bar_shadow_x", "0" },
	{ "hud_v7_status_bar_shadow_y", "1" },
	{ "hud_v7_status_bar_shadow_alpha", "160" },
	{ "hud_v7_status_item_icon_x", "218" },
	{ "hud_v7_status_item_icon_y", "69" },
	{ "hud_v7_status_item_icon_width", "24" },
	{ "hud_v7_status_item_icon_height", "24" },
	{ "hud_v7_status_item_icon_scale", "1.0" },
	{ "hud_v7_status_item_count_x", "244" },
	{ "hud_v7_status_item_count_y", "72" },
	{ "hud_v7_status_item_count_font_size", "22" },
	{ "hud_v7_status_ammo_count_x", "120" },
	{ "hud_v7_status_ammo_count_y", "20" },
	{ "hud_v7_status_ammo_count_font_size", "28" },
	{ "hud_v7_status_ammo_slash_x", "105" },
	{ "hud_v7_status_ammo_slash_y", "46" },
	{ "hud_v7_status_ammo_slash_font_size", "22" },
	{ "hud_v7_status_ammo_name_x", "122" },
	{ "hud_v7_status_ammo_name_y", "48" },
	{ "hud_v7_status_ammo_name_font_size", "18" },
	{ "hud_v7_status_hazard_cycle_time", "0.5" },
	{ "hud_v7_status_hazard_blink_time", "0.25" },
	{ "hud_v7_status_hazard_lifetime", "2.0" },

	{ "hud_v7_weapon_x", "28" },
	{ "hud_v7_weapon_y", "103" },
	{ "hud_v7_weapon_scale", "1.0" },
	{ "hud_v7_weapon_bucket_x", "3" },
	{ "hud_v7_weapon_bucket_y", "0" },
	{ "hud_v7_weapon_bucket_font_size", "18" },
	{ "hud_v7_weapon_cards_x", "0" },
	{ "hud_v7_weapon_cards_y", "16" },
	{ "hud_v7_weapon_card_width", "84" },
	{ "hud_v7_weapon_card_height", "44" },
	{ "hud_v7_weapon_card_gap", "8" },
	{ "hud_v7_weapon_card_background_alpha", "150" },
	{ "hud_v7_weapon_card_roundness", "4" },
	{ "hud_v7_weapon_icon_x", "8" },
	{ "hud_v7_weapon_icon_y", "4" },
	{ "hud_v7_weapon_icon_width", "68" },
	{ "hud_v7_weapon_icon_height", "25" },
	{ "hud_v7_weapon_icon_scale", "1.0" },
	{ "hud_v7_weapon_name_x", "7" },
	{ "hud_v7_weapon_name_y", "31" },
	{ "hud_v7_weapon_name_font_size", "14" },
	{ "hud_v7_weapon_ammo_right", "7" },
	{ "hud_v7_weapon_ammo_y", "31" },
	{ "hud_v7_weapon_ammo_font_size", "14" },
	{ "hud_v7_weapon_selection_padding", "2" },
	{ "hud_v7_weapon_selection_roundness", "5" },
	{ "hud_v7_weapon_selection_thickness", "2" },
	{ "hud_v7_weapon_selection_alpha", "255" },
	{ "hud_v7_weapon_selection_glow_size", "4" },
	{ "hud_v7_weapon_selection_glow_alpha", "110" },
	{ "hud_v7_weapon_selection_glow_layers", "4" },
	{ "hud_v7_weapon_selection_slide_speed", "18.0" },
};
}

void HudV6RegisterCvars()
{
	for( int i = 0; i < (int)( sizeof( g_HudV6Cvars ) / sizeof( g_HudV6Cvars[0] )); ++i )
		CVAR_CREATE( g_HudV6Cvars[i].name, g_HudV6Cvars[i].defaultValue, FCVAR_ARCHIVE );
}

float HudV6CvarFloat( const char *name, float fallback, float minimum, float maximum )
{
	cvar_t *cvar = name ? gEngfuncs.pfnGetCvarPointer( name ) : NULL;
	const float value = cvar ? cvar->value : fallback;
	return Q_max( minimum, Q_min( value, maximum ));
}

int HudV6CvarInt( const char *name, int fallback, int minimum, int maximum )
{
	const float value = HudV6CvarFloat( name, (float)fallback, (float)minimum, (float)maximum );
	return (int)( value < 0.0f ? value - 0.5f : value + 0.5f );
}
