/*
hud_v6_cvars.cpp - archived HUD v6 tuning controls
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
	{ "hud_v6_gradient_alpha", "175" },

	{ "hud_v6_weapon_x", "16" },
	{ "hud_v6_weapon_y", "16" },
	{ "hud_v6_weapon_header_font_size", "36" },
	{ "hud_v6_weapon_row_font_size", "36" },
	{ "hud_v6_weapon_name_font_size", "18" },
	{ "hud_v6_weapon_ammo_font_size", "18" },
	{ "hud_v6_weapon_columns", "15" },
	{ "hud_v6_weapon_row_gap", "0" },
	{ "hud_v6_weapon_text_inset", "4" },
	{ "hud_v6_weapon_text_y_offset", "0" },
	{ "hud_v6_weapon_icon_inset_x", "3" },
	{ "hud_v6_weapon_icon_inset_y", "3" },
	{ "hud_v6_weapon_icon_offset_x", "0" },
	{ "hud_v6_weapon_icon_offset_y", "0" },
	{ "hud_v6_weapon_icon_scale", "1.0" },
	{ "hud_v6_weapon_background_inset_left", "2" },
	{ "hud_v6_weapon_background_inset_right", "2" },
	{ "hud_v6_weapon_background_inset_top", "2" },
	{ "hud_v6_weapon_background_inset_bottom", "2" },

	{ "hud_v6_toast_x", "8" },
	{ "hud_v6_toast_bottom", "216" },
	{ "hud_v6_toast_font_size", "28" },
	{ "hud_v6_toast_max_width_fraction", "0.45" },
	{ "hud_v6_toast_line_gap", "0" },
	{ "hud_v6_toast_visible_rows", "12" },
	{ "hud_v6_toast_character_time", "0.02" },
	{ "hud_v6_toast_lifetime", "8.0" },

	{ "hud_v6_stack_x", "8" },
	{ "hud_v6_stack_bottom", "8" },
	{ "hud_v6_stack_panel_height", "55" },
	{ "hud_v6_stack_gap", "4" },
	{ "hud_v6_item_width", "112" },
	{ "hud_v6_item_padding_x", "8" },
	{ "hud_v6_item_amount_font_size", "36" },
	{ "hud_v6_item_label_font_size", "18" },
	{ "hud_v6_item_amount_y", "4" },
	{ "hud_v6_item_label_y", "34" },
	{ "hud_v6_health_width", "306" },
	{ "hud_v6_health_state_font_size", "36" },
	{ "hud_v6_health_bracket_font_size", "36" },
	{ "hud_v6_health_state_width", "60" },
	{ "hud_v6_health_state_y_offset", "0" },
	{ "hud_v6_health_state_to_bracket_gap", "10" },
	{ "hud_v6_health_bracket_bar_gap", "3" },
	{ "hud_v6_health_padding_right", "8" },
	{ "hud_v6_health_bar_height", "3" },
	{ "hud_v6_health_bar_y_offset", "0" },
	{ "hud_v6_health_hazard_cycle_time", "0.5" },
	{ "hud_v6_health_hazard_blink_time", "0.25" },
	{ "hud_v6_health_hazard_lifetime", "2.0" },

	{ "hud_v6_ammo_right", "16" },
	{ "hud_v6_ammo_bottom", "16" },
	{ "hud_v6_ammo_panel_width", "128" },
	{ "hud_v6_ammo_panel_height", "83" },
	{ "hud_v6_ammo_current_font_size", "36" },
	{ "hud_v6_ammo_slash_font_size", "64" },
	{ "hud_v6_ammo_reserve_font_size", "28" },
	{ "hud_v6_ammo_clipless_font_size", "36" },
	{ "hud_v6_ammo_label_font_size", "18" },
	{ "hud_v6_ammo_background_inset_left", "0" },
	{ "hud_v6_ammo_background_inset_right", "0" },
	{ "hud_v6_ammo_background_inset_top", "0" },
	{ "hud_v6_ammo_background_inset_bottom", "0" },
	{ "hud_v6_ammo_current_right", "46" },
	{ "hud_v6_ammo_current_y", "8" },
	{ "hud_v6_ammo_slash_center_x", "64" },
	{ "hud_v6_ammo_slash_y", "12" },
	{ "hud_v6_ammo_reserve_left", "76" },
	{ "hud_v6_ammo_reserve_y", "42" },
	{ "hud_v6_ammo_label_right", "8" },
	{ "hud_v6_ammo_label_y", "64" },
	{ "hud_v6_ammo_clipless_reserve_right", "8" },
	{ "hud_v6_ammo_clipless_reserve_y", "8" },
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
