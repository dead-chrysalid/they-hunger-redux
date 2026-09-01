/*
boss_health_shared.h - boss portrait identifiers shared by server and client
*/
#ifndef BOSS_HEALTH_SHARED_H
#define BOSS_HEALTH_SHARED_H

enum BossHealthKind
{
	BOSS_HEALTH_NONE = 0,
	BOSS_HEALTH_COPTER,
	BOSS_HEALTH_FRANKLIN,
	BOSS_HEALTH_SHERIFF,
	BOSS_HEALTH_KIND_COUNT
};

#define BOSS_HEALTH_MESSAGE_SIZE 2

#endif // BOSS_HEALTH_SHARED_H
