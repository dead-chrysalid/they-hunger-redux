/*
hud_v6.h - shared HUD scaling, font, and display-name helpers
*/
#ifndef CLDLL_HUD_V6_H
#define CLDLL_HUD_V6_H

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "hud_v6_cvars.h"

enum
{
	HUD_V6_TEXT_R = 0xCC,
	HUD_V6_TEXT_G = 0xCC,
	HUD_V6_TEXT_B = 0xCC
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
	static const int supportedSizes[] = { 14, 18, 22, 28, 36, 48, 64 };
	const int requested = HudV6CvarInt( name, fallback, 14, 64 );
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
	case 14: return HUD_TEXT_STYLE_TINY;
	case 18: return HUD_TEXT_STYLE_SMALL;
	case 22: return HUD_TEXT_STYLE_COMPACT;
	case 28: return HUD_TEXT_STYLE_MEDIUM;
	case 48: return HUD_TEXT_STYLE_DISPLAY;
	case 64: return HUD_TEXT_STYLE_XLARGE;
	default: return HUD_TEXT_STYLE_LARGE;
	}
}

inline int HudV6ClampCount( int value )
{
	return Q_max( 0, Q_min( value, 999 ));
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
		{ "weapon_th_shovel", "VALVE BAT" },
		{ "weapon_valvebat", "VALVE BAT" },
		{ "weapon_knife", "KNIFE" },
		{ "weapon_chainsaw", "CHAINSAW" },
		{ "weapon_9mmhandgun", "BERETTA" },
		{ "weapon_beretta", "BERETTA" },
		{ "weapon_357", "DEAGLE" },
		{ "weapon_deagle", "DEAGLE" },
		{ "weapon_th_taurus", "FIVE-SEVEN" },
		{ "weapon_fiveseven", "FIVE-SEVEN" },
		{ "weapon_th_ap9", "UZI" },
		{ "weapon_uzi", "UZI" },
		{ "weapon_9mmAR", "M4A1" },
		{ "weapon_m4a1", "M4A1" },
		{ "weapon_shotgun", "MOSSBERG" },
		{ "weapon_mossberg", "MOSSBERG" },
		{ "weapon_crossbow", "SCOUT" },
		{ "weapon_scout", "SCOUT" },
		{ "weapon_einar1", "G3SG1" },
		{ "weapon_g3sg1", "G3SG1" },
		{ "weapon_th_sniper", "AWP" },
		{ "weapon_awp", "AWP" },
		{ "weapon_gauss", "TESLA" },
		{ "weapon_tesla", "TESLA" },
		{ "weapon_th_chaingun", "M60" },
		{ "weapon_m60", "M60" }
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
