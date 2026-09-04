#ifndef SH_MELEE_IMPACT_SHARED_H
#define SH_MELEE_IMPACT_SHARED_H

#include "../pm_shared/pm_materials.h"

#define SH_MELEE_METAL_SOUND "weapons/valvebat/tomahawk_wall.wav"

inline bool SH_UseMetalMeleeSound( bool melee, char texture, bool metalBreakable )
{
	return melee && (metalBreakable || texture == CHAR_TEX_METAL ||
		texture == CHAR_TEX_VENT || texture == CHAR_TEX_GRATE);
}

#endif
