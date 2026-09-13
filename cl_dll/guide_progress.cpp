#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "guide_progress.h"
#include "ammohistory.h"

namespace
{
const char *GUIDE_WEAPONS_UNLOCKED = "sh_guide_weapons_unlocked";
const char *GUIDE_WEAPONS_NEW = "sh_guide_weapons_new";
const char *GUIDE_WEAPONS_NOTICE = "sh_guide_weapons_notice";
const char *GUIDE_ENEMIES_UNLOCKED = "sh_bestiary_unlocked";
const char *GUIDE_ENEMIES_NEW = "sh_bestiary_new";
const char *GUIDE_ENEMIES_NOTICE = "sh_bestiary_notice";

const int GUIDE_WEAPON_COUNT = 15;
const int GUIDE_ENEMY_COUNT = 21;

unsigned int GuideMask( const char *name )
{
	return static_cast<unsigned int>( Q_max( 0.0f, CVAR_GET_FLOAT( name ) ) );
}

void SetGuideMask( const char *name, unsigned int value )
{
	gEngfuncs.Cvar_SetValue( name, static_cast<float>( value ) );
}

void UnlockGuideEntry( bool weapon, int index )
{
	const int count = weapon ? GUIDE_WEAPON_COUNT : GUIDE_ENEMY_COUNT;
	if( index < 0 || index >= count )
		return;

	const char *unlockedName = weapon ? GUIDE_WEAPONS_UNLOCKED : GUIDE_ENEMIES_UNLOCKED;
	const char *newName = weapon ? GUIDE_WEAPONS_NEW : GUIDE_ENEMIES_NEW;
	const char *noticeName = weapon ? GUIDE_WEAPONS_NOTICE : GUIDE_ENEMIES_NOTICE;
	const unsigned int bit = 1u << index;
	const unsigned int unlocked = GuideMask( unlockedName );
	if( unlocked & bit )
		return;

	SetGuideMask( unlockedName, unlocked | bit );
	SetGuideMask( newName, GuideMask( newName ) | bit );
	gEngfuncs.Cvar_SetValue( noticeName, 1.0f );
	gHR.ShowGuideUnlock( weapon );
}

int WeaponGuideIndex( int weaponId )
{
	switch( weaponId )
	{
	case 1: return 0;  // umbrella
	case 18: return 1; // valve bat
	case 5: return 2;  // knife
	case 24: return 3; // chainsaw
	case 2: return 4;  // Beretta
	case 3: return 5;  // Deagle
	case 17: return 6; // Uzi
	case 21: return 7; // Five-Seven
	case 4: return 8;  // M4A1
	case 7: return 9;  // Mossberg
	case 19: return 10; // AWP
	case 20: return 11; // G3SG1
	case 6: return 12;  // Scout
	case 9: return 13;  // Tesla
	case 22: return 14; // M60
	default: return -1;
	}
}

int MsgFunc_GuideUnlock( const char *, int size, void *buffer )
{
	BEGIN_READ( buffer, size );
	const int kind = READ_BYTE();
	const int index = READ_BYTE();
	UnlockGuideEntry( kind == 0, index );
	return 1;
}

void GuideUnlockAll()
{
	SetGuideMask( GUIDE_WEAPONS_UNLOCKED, ( 1u << GUIDE_WEAPON_COUNT ) - 1u );
	SetGuideMask( GUIDE_WEAPONS_NEW, ( 1u << GUIDE_WEAPON_COUNT ) - 1u );
	gEngfuncs.Cvar_SetValue( GUIDE_WEAPONS_NOTICE, 1.0f );
	gHR.ShowGuideUnlock( true );
	SetGuideMask( GUIDE_ENEMIES_UNLOCKED, ( 1u << GUIDE_ENEMY_COUNT ) - 1u );
	SetGuideMask( GUIDE_ENEMIES_NEW, ( 1u << GUIDE_ENEMY_COUNT ) - 1u );
	gEngfuncs.Cvar_SetValue( GUIDE_ENEMIES_NOTICE, 1.0f );
	gHR.ShowGuideUnlock( false );
	ConsolePrint( "Weapon Guide and Bestiary entries unlocked.\n" );
}

void GuideResetProgress()
{
	SetGuideMask( GUIDE_WEAPONS_UNLOCKED, 0 );
	SetGuideMask( GUIDE_WEAPONS_NEW, 0 );
	gEngfuncs.Cvar_SetValue( GUIDE_WEAPONS_NOTICE, 0.0f );
	SetGuideMask( GUIDE_ENEMIES_UNLOCKED, 0 );
	SetGuideMask( GUIDE_ENEMIES_NEW, 0 );
	gEngfuncs.Cvar_SetValue( GUIDE_ENEMIES_NOTICE, 0.0f );
	ConsolePrint( "Weapon Guide and Bestiary progress reset.\n" );
}
}

void GuideProgress_Init()
{
	CVAR_CREATE( GUIDE_WEAPONS_UNLOCKED, "0", FCVAR_ARCHIVE );
	CVAR_CREATE( GUIDE_WEAPONS_NEW, "0", FCVAR_ARCHIVE );
	CVAR_CREATE( GUIDE_WEAPONS_NOTICE, "0", FCVAR_ARCHIVE );
	CVAR_CREATE( GUIDE_ENEMIES_UNLOCKED, "0", FCVAR_ARCHIVE );
	CVAR_CREATE( GUIDE_ENEMIES_NEW, "0", FCVAR_ARCHIVE );
	CVAR_CREATE( GUIDE_ENEMIES_NOTICE, "0", FCVAR_ARCHIVE );
	gEngfuncs.pfnHookUserMsg( "GuideUnlock", MsgFunc_GuideUnlock );
	gEngfuncs.pfnAddCommand( "guide_unlock_all", GuideUnlockAll );
	gEngfuncs.pfnAddCommand( "guide_reset_progress", GuideResetProgress );
}

void GuideProgress_UnlockWeapon( int weaponId )
{
	UnlockGuideEntry( true, WeaponGuideIndex( weaponId ) );
}
