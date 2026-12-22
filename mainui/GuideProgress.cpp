#include "extdll_menu.h"
#include "BaseMenu.h"
#include "GuideProgress.h"

namespace
{
const char *GUIDE_WEAPONS_UNLOCKED = "sh_guide_weapons_unlocked";
const char *GUIDE_WEAPONS_NEW = "sh_guide_weapons_new";
const char *GUIDE_WEAPONS_NOTICE = "sh_guide_weapons_notice";
const char *GUIDE_ENEMIES_UNLOCKED = "sh_bestiary_unlocked";
const char *GUIDE_ENEMIES_NEW = "sh_bestiary_new";
const char *GUIDE_ENEMIES_NOTICE = "sh_bestiary_notice";

unsigned int GuideMask( const char *name )
{
	const float value = EngFuncs::GetCvarFloat( name );
	return value > 0.0f ? static_cast<unsigned int>( value ) : 0u;
}
}

void GuideProgress_RegisterCvars()
{
	EngFuncs::CvarRegister( GUIDE_WEAPONS_UNLOCKED, "0", FCVAR_ARCHIVE );
	EngFuncs::CvarRegister( GUIDE_WEAPONS_NEW, "0", FCVAR_ARCHIVE );
	EngFuncs::CvarRegister( GUIDE_WEAPONS_NOTICE, "0", FCVAR_ARCHIVE );
	EngFuncs::CvarRegister( GUIDE_ENEMIES_UNLOCKED, "0", FCVAR_ARCHIVE );
	EngFuncs::CvarRegister( GUIDE_ENEMIES_NEW, "0", FCVAR_ARCHIVE );
	EngFuncs::CvarRegister( GUIDE_ENEMIES_NOTICE, "0", FCVAR_ARCHIVE );
}

bool GuideProgress_IsUnlocked( bool weapon, int index )
{
	if( index < 0 || index >= 31 )
		return false;
	const char *name = weapon ? GUIDE_WEAPONS_UNLOCKED : GUIDE_ENEMIES_UNLOCKED;
	return ( GuideMask( name ) & ( 1u << index ) ) != 0;
}

bool GuideProgress_IsNew( bool weapon, int index )
{
	if( index < 0 || index >= 31 )
		return false;
	const char *name = weapon ? GUIDE_WEAPONS_NEW : GUIDE_ENEMIES_NEW;
	return ( GuideMask( name ) & ( 1u << index ) ) != 0;
}

void GuideProgress_MarkCardSeen( bool weapon, int index )
{
	if( index < 0 || index >= 31 )
		return;
	const char *name = weapon ? GUIDE_WEAPONS_NEW : GUIDE_ENEMIES_NEW;
	EngFuncs::CvarSetValue( name,
		static_cast<float>( GuideMask( name ) & ~( 1u << index ) ) );
}

