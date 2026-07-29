/*
hud_v6.h - shared layout, palette, gradients, and display-name helpers
*/
#ifndef CLDLL_HUD_V6_H
#define CLDLL_HUD_V6_H

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "hud_v6_cvars.h"

enum HudV6GradientDirection
{
	HUD_V6_GRADIENT_LEFT_TO_RIGHT,
	HUD_V6_GRADIENT_RIGHT_TO_LEFT,
	HUD_V6_GRADIENT_CENTER_TO_SIDES
};

enum
{
	HUD_V6_DARK_RED_R = 0x7F,
	HUD_V6_DARK_RED_G = 0x00,
	HUD_V6_DARK_RED_B = 0x00,
	HUD_V6_RED_R = 0xC1,
	HUD_V6_RED_G = 0x00,
	HUD_V6_RED_B = 0x00,
	HUD_V6_PINK_R = 0xFF,
	HUD_V6_PINK_G = 0x77,
	HUD_V6_PINK_B = 0x77,
	HUD_V6_TEXT_R = 0xCC,
	HUD_V6_TEXT_G = 0xCC,
	HUD_V6_TEXT_B = 0xCC,
	HUD_V6_GRADIENT_ALPHA = 175
};

inline float HudV6ScaleFactor()
{
	return ScreenHeight > 0 ? (float)ScreenHeight / 768.0f : 1.0f;
}

inline int HudV6Scale( int value )
{
	const float scaled = (float)value * HudV6ScaleFactor();
	return Q_max( 1, (int)( scaled + 0.5f ));
}

inline int HudV6ScaleValue( float value )
{
	const float scaled = value * HudV6ScaleFactor();
	return (int)( scaled < 0.0f ? scaled - 0.5f : scaled + 0.5f );
}

inline int HudV6DesignValue( const char *name, int fallback, int minimum, int maximum )
{
	return HudV6ScaleValue((float)HudV6CvarInt( name, fallback, minimum, maximum ));
}

inline int HudV6FontSize( const char *name, int fallback )
{
	static const int supportedSizes[] = { 18, 28, 36, 64 };
	const int requested = HudV6CvarInt( name, fallback, 18, 64 );
	int nearest = supportedSizes[0];
	int nearestDistance = requested > nearest ? requested - nearest : nearest - requested;
	for( int i = 1; i < (int)( sizeof( supportedSizes ) / sizeof( supportedSizes[0] )); ++i )
	{
		const int distance = requested > supportedSizes[i]
			? requested - supportedSizes[i] : supportedSizes[i] - requested;
		if( distance < nearestDistance )
		{
			nearest = supportedSizes[i];
			nearestDistance = distance;
		}
	}
	return nearest;
}

inline unsigned int HudV6FontStyle( const char *name, int fallback )
{
	switch( HudV6FontSize( name, fallback ))
	{
	case 18: return HUD_TEXT_STYLE_SMALL;
	case 28: return HUD_TEXT_STYLE_MEDIUM;
	case 64: return HUD_TEXT_STYLE_XLARGE;
	default: return HUD_TEXT_STYLE_LARGE;
	}
}

inline int HudV6ClampCount( int value )
{
	return Q_max( 0, Q_min( value, 999 ));
}

inline void HudV6DrawGradient( int x, int y, int width, int height, HudV6GradientDirection direction )
{
	if( width <= 0 || height <= 0 )
		return;

	const int peakAlpha = HudV6CvarInt(
		"hud_v6_gradient_alpha", HUD_V6_GRADIENT_ALPHA, 0, 255 );
	const int steps = Q_max( 1, Q_min( width, 96 ));
	for( int i = 0; i < steps; ++i )
	{
		const int x0 = x + ( i * width ) / steps;
		const int x1 = x + ( ( i + 1 ) * width ) / steps;
		const float t = ((float)i + 0.5f) / (float)steps;
		float darkness = 1.0f - t;
		if( direction == HUD_V6_GRADIENT_RIGHT_TO_LEFT )
			darkness = t;
		else if( direction == HUD_V6_GRADIENT_CENTER_TO_SIDES )
			darkness = (float)fabs( ( t * 2.0f ) - 1.0f );

		const int alpha = (int)( darkness * peakAlpha + 0.5f );
		gEngfuncs.pfnFillRGBABlend( x0, y, Q_max( 1, x1 - x0 ), height, 0, 0, 0, alpha );
	}
}

inline void HudV6Uppercase( char *text )
{
	if( !text )
		return;
	for( ; *text; ++text )
		*text = (char)toupper((unsigned char)*text );
}

inline void HudV6ReadableName( const char *name, const char *prefix, char *out, size_t outSize )
{
	if( !out || outSize == 0 )
		return;

	out[0] = '\0';
	if( !name || !name[0] )
		return;

	const char *source = name;
	const size_t prefixLength = prefix ? strlen( prefix ) : 0;
	if( prefixLength > 0 && !strnicmp( source, prefix, prefixLength ))
		source += prefixLength;

	size_t write = 0;
	for( ; *source && write + 1 < outSize; ++source )
	{
		char ch = *source;
		if( ch == '_' || ch == '-' )
			ch = ' ';
		out[write++] = (char)toupper((unsigned char)ch );
	}
	out[write] = '\0';
}

inline void HudV6WeaponName( const char *classname, char *out, size_t outSize )
{
	struct Alias
	{
		const char *classname;
		const char *display;
	};
	static const Alias aliases[] =
	{
		{ "weapon_crowbar", "UMBRELLA" },
		{ "weapon_umbrella", "UMBRELLA" },
		{ "weapon_th_shovel", "SHOVEL" },
		{ "weapon_chainsaw", "CHAINSAW" },
		{ "weapon_9mmhandgun", "HANDGUN" },
		{ "weapon_357", "REVOLVER" },
		{ "weapon_th_taurus", "TAURUS" },
		{ "weapon_th_ap9", "STEN MK II" },
		{ "weapon_9mmAR", "TOMMY GUN" },
		{ "weapon_shotgun", "SHOTGUN" },
		{ "weapon_crossbow", "CROSSBOW" },
		{ "weapon_einar1", "MOSIN" },
		{ "weapon_th_sniper", "G36" },
		{ "weapon_rpg", "RPG" },
		{ "weapon_gauss", "GAUSS" },
		{ "weapon_th_chaingun", "CHAINGUN" },
		{ "weapon_handgrenade", "DYNAMITE" },
		{ "weapon_satchel", "C4" },
		{ "weapon_tripmine", "TRIPMINE" },
		{ "weapon_snark", "RAT" },
		{ "weapon_syringe", "SYRINGE" },
		{ "weapon_th_medkit", "SYRINGE" }
	};

	for( int i = 0; i < (int)( sizeof( aliases ) / sizeof( aliases[0] )); ++i )
	{
		if( classname && !stricmp( classname, aliases[i].classname ))
		{
			strlcpy( out, aliases[i].display, outSize );
			return;
		}
	}

	HudV6ReadableName( classname, "weapon_", out, outSize );
}

inline void HudV6AmmoName( const char *name, char *out, size_t outSize )
{
	struct Alias
	{
		const char *name;
		const char *display;
	};
	static const Alias aliases[] =
	{
		{ "9mm", "HANDGUN AMMO" },
		{ "taurus", "HANDGUN AMMO" },
		{ "ap9", "STEN MK II AMMO" },
		{ "bullets", "RIFLE AMMO" },
		{ "gas", "FUEL" },
		{ "ARgrenades", "GRENADES" },
		{ "buckshot", "SHOTGUN AMMO" },
		{ "bolts", "BOLTS" },
		{ "357", "REVOLVER AMMO" },
		{ "uranium", "GAUSS AMMO" },
		{ "rockets", "ROCKETS" },
		{ "Hand Grenade", "DYNAMITE" },
		{ "handgrenade", "DYNAMITE" },
		{ "Syringe", "SYRINGE" },
		{ "syringe", "SYRINGE" }
	};

	for( int i = 0; i < (int)( sizeof( aliases ) / sizeof( aliases[0] )); ++i )
	{
		if( name && !stricmp( name, aliases[i].name ))
		{
			strlcpy( out, aliases[i].display, outSize );
			return;
		}
	}

	HudV6ReadableName( name, NULL, out, outSize );
}

#endif // CLDLL_HUD_V6_H
