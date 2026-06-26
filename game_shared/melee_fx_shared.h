//========= Copyright (c) 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: shared IDs for client-side melee feedback effects.
//
// $NoKeywords: $
//=============================================================================

#pragma once

enum MeleeFeedbackEffect
{
	MELEE_FEEDBACK_NONE = 0,
	MELEE_FEEDBACK_UMBRELLA_MISS,
	MELEE_FEEDBACK_UMBRELLA_HIT,
	MELEE_FEEDBACK_SHOVEL_PRIMARY,
	MELEE_FEEDBACK_SHOVEL_SECONDARY
};

#define MELEE_FEEDBACK_MESSAGE_SIZE 5
