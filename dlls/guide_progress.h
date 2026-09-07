#pragma once

struct entvars_s;

enum GuideUnlockKind
{
	GUIDE_UNLOCK_WEAPON = 0,
	GUIDE_UNLOCK_ENEMY = 1,
};

void GuideProgress_NotifyEnemyKilled( entvars_s *victim, entvars_s *attacker );

