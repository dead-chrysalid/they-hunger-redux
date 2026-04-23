#pragma once

#ifndef WEAPON_GLOCK
#define WEAPON_GLOCK 2
#endif
#ifndef WEAPON_PYTHON
#define WEAPON_PYTHON 3
#endif
#ifndef WEAPON_MP5
#define WEAPON_MP5 4
#endif
#ifndef WEAPON_CROSSBOW
#define WEAPON_CROSSBOW 6
#endif
#ifndef WEAPON_SHOTGUN
#define WEAPON_SHOTGUN 7
#endif
#ifndef WEAPON_AP9
#define WEAPON_AP9 17
#endif
#ifndef WEAPON_SNIPER
#define WEAPON_SNIPER 19
#endif
#ifndef WEAPON_TFCSNIPER
#define WEAPON_TFCSNIPER 20
#endif
#ifndef WEAPON_TAURUS
#define WEAPON_TAURUS 21
#endif
#ifndef WEAPON_CHAINGUN
#define WEAPON_CHAINGUN 22
#endif

enum WeaponSpreadFlags
{
	WEAPON_SPREAD_DYNAMIC_CROSSHAIR = 1 << 0
};

struct WeaponSpreadStateModifier
{
	float minSpreadAdd;
	float maxSpreadAdd;
	float focusRateAdd;
	float spreadBias;
};

struct WeaponSpreadTuning
{
	float minSpread;
	float maxSpread;
	float focusRate;
	float shotSpreadAdd;
	WeaponSpreadStateModifier sprint;
	WeaponSpreadStateModifier ads;
	int flags;
};

inline WeaponSpreadStateModifier WeaponSpreadMakeModifier( float flMinSpreadAdd, float flMaxSpreadAdd, float flFocusRateAdd, float flSpreadBias )
{
	WeaponSpreadStateModifier modifier;
	modifier.minSpreadAdd = flMinSpreadAdd;
	modifier.maxSpreadAdd = flMaxSpreadAdd;
	modifier.focusRateAdd = flFocusRateAdd;
	modifier.spreadBias = flSpreadBias;
	return modifier;
}

inline WeaponSpreadTuning WeaponSpreadMakeTuning( float flMinSpread, float flMaxSpread, float flFocusRate, float flShotSpreadAdd,
	const WeaponSpreadStateModifier& sprintModifier, const WeaponSpreadStateModifier& adsModifier, int iFlags )
{
	WeaponSpreadTuning tuning;
	tuning.minSpread = flMinSpread;
	tuning.maxSpread = flMaxSpread;
	tuning.focusRate = flFocusRate;
	tuning.shotSpreadAdd = flShotSpreadAdd;
	tuning.sprint = sprintModifier;
	tuning.ads = adsModifier;
	tuning.flags = iFlags;
	return tuning;
}

inline float WeaponSpreadMax( float a, float b )
{
	return ( a > b ) ? a : b;
}

inline float WeaponSpreadClamp( float value, float minValue, float maxValue )
{
	if( value < minValue )
		return minValue;
	if( value > maxValue )
		return maxValue;
	return value;
}

inline WeaponSpreadTuning WeaponSpreadGetTuning( int iWeaponId )
{
	const WeaponSpreadStateModifier noModifier = WeaponSpreadMakeModifier( 0.0f, 0.0f, 0.0f, 0.0f );

	switch( iWeaponId )
	{
	case WEAPON_GLOCK:
		return WeaponSpreadMakeTuning(
			0.030f, 0.060f, 0.016f, 0.007f,
			WeaponSpreadMakeModifier( 0.0f, 0.015f, -0.006f, 0.020f ),
			WeaponSpreadMakeModifier( -0.030f, -0.042f, 0.010f, 0.0f ),
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_PYTHON:
		return WeaponSpreadMakeTuning(
			0.00873f, 0.022f, 0.008f, 0.006f,
			WeaponSpreadMakeModifier( 0.0f, 0.010f, -0.003f, 0.020f ),
			WeaponSpreadMakeModifier( 0.0f, 0.0f, 0.004f, 0.0f ),
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_MP5:
		return WeaponSpreadMakeTuning(
			0.02618f, 0.050f, 0.022f, 0.0045f,
			WeaponSpreadMakeModifier( 0.008f, 0.020f, -0.008f, 0.018f ),
			noModifier,
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_CROSSBOW:
		return WeaponSpreadMakeTuning(
			0.0f, 0.0f, 0.0f, 0.0f,
			noModifier,
			noModifier,
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_SHOTGUN:
		return WeaponSpreadMakeTuning(
			0.08716f, 0.115f, 0.018f, 0.010f,
			WeaponSpreadMakeModifier( 0.0f, 0.018f, -0.006f, 0.022f ),
			WeaponSpreadMakeModifier( -0.04354f, -0.050f, 0.008f, 0.0f ),
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_AP9:
		return WeaponSpreadMakeTuning(
			0.070f, 0.100f, 0.022f, 0.006f,
			WeaponSpreadMakeModifier( 0.010f, 0.018f, -0.008f, 0.020f ),
			noModifier,
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_SNIPER:
	case WEAPON_TFCSNIPER:
		return WeaponSpreadMakeTuning(
			0.020f, 0.055f, 0.010f, 0.008f,
			WeaponSpreadMakeModifier( 0.0f, 0.025f, -0.004f, 0.030f ),
			WeaponSpreadMakeModifier( -0.016f, -0.047f, 0.006f, 0.0f ),
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_TAURUS:
		return WeaponSpreadMakeTuning(
			0.020f, 0.045f, 0.012f, 0.006f,
			WeaponSpreadMakeModifier( 0.0f, 0.015f, -0.004f, 0.018f ),
			WeaponSpreadMakeModifier( -0.020f, -0.030f, 0.008f, 0.0f ),
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	case WEAPON_CHAINGUN:
		return WeaponSpreadMakeTuning(
			0.100f, 0.150f, 0.015f, 0.004f,
			WeaponSpreadMakeModifier( 0.010f, 0.015f, -0.004f, 0.010f ),
			noModifier,
			WEAPON_SPREAD_DYNAMIC_CROSSHAIR );

	default:
		return WeaponSpreadMakeTuning( 0.0f, 0.0f, 0.0f, 0.0f, noModifier, noModifier, 0 );
	}
}

inline float WeaponSpreadGetEffectiveMin( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flMinSpread = tuning.minSpread;

	if( bSprinting )
		flMinSpread += tuning.sprint.minSpreadAdd;

	if( bInADS )
		flMinSpread += tuning.ads.minSpreadAdd;

	return WeaponSpreadMax( flMinSpread, 0.0f );
}

inline float WeaponSpreadGetEffectiveMax( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flMinSpread = WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting );
	float flMaxSpread = tuning.maxSpread;

	if( bSprinting )
		flMaxSpread += tuning.sprint.maxSpreadAdd;

	if( bInADS )
		flMaxSpread += tuning.ads.maxSpreadAdd;

	return WeaponSpreadMax( flMaxSpread, flMinSpread );
}

inline float WeaponSpreadGetEffectiveFocusRate( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flFocusRate = tuning.focusRate;

	if( bSprinting )
		flFocusRate += tuning.sprint.focusRateAdd;

	if( bInADS )
		flFocusRate += tuning.ads.focusRateAdd;

	return WeaponSpreadMax( flFocusRate, 0.0f );
}

inline float WeaponSpreadGetStateBias( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flSpreadBias = 0.0f;

	if( bSprinting )
		flSpreadBias += tuning.sprint.spreadBias;

	if( bInADS )
		flSpreadBias += tuning.ads.spreadBias;

	return flSpreadBias;
}

inline float WeaponSpreadGetBaseMinForState( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flEffectiveMinSpread = WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting );
	const float flSpreadBias = WeaponSpreadGetStateBias( tuning, bInADS, bSprinting );
	return WeaponSpreadMax( flEffectiveMinSpread - flSpreadBias, 0.0f );
}

inline float WeaponSpreadRecoverBase( float flBaseSpread, float flDeltaTime, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flBaseMinSpread = WeaponSpreadGetBaseMinForState( tuning, bInADS, bSprinting );

	if( flDeltaTime > 0.0f )
	{
		flBaseSpread -= WeaponSpreadGetEffectiveFocusRate( tuning, bInADS, bSprinting ) * flDeltaTime;
	}

	return WeaponSpreadMax( flBaseSpread, flBaseMinSpread );
}

inline float WeaponSpreadGetBaseMaxForState( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flBaseMinSpread = WeaponSpreadGetBaseMinForState( tuning, bInADS, bSprinting );
	const float flEffectiveMaxSpread = WeaponSpreadGetEffectiveMax( tuning, bInADS, bSprinting );
	const float flSpreadBias = WeaponSpreadGetStateBias( tuning, bInADS, bSprinting );
	return WeaponSpreadMax( flBaseMinSpread, flEffectiveMaxSpread - flSpreadBias );
}

inline float WeaponSpreadApplyShotKickToBase( float flBaseSpread, float flSpreadAdd, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flBaseMinSpread = WeaponSpreadGetBaseMinForState( tuning, bInADS, bSprinting );
	const float flBaseMaxSpread = WeaponSpreadGetBaseMaxForState( tuning, bInADS, bSprinting );

	flBaseSpread = WeaponSpreadMax( flBaseSpread, flBaseMinSpread );

	// State changes can temporarily leave spread above the state's max.
	// Preserve that value and let focus pull it back down smoothly instead of snapping.
	if( flBaseSpread >= flBaseMaxSpread )
		return flBaseSpread;

	return WeaponSpreadClamp( flBaseSpread + flSpreadAdd, flBaseMinSpread, flBaseMaxSpread );
}

inline float WeaponSpreadGetCurrent( float flBaseSpread, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flEffectiveMinSpread = WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting );
	const float flSpreadBias = WeaponSpreadGetStateBias( tuning, bInADS, bSprinting );
	return WeaponSpreadMax( flBaseSpread + flSpreadBias, flEffectiveMinSpread );
}
