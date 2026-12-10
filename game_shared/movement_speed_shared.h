#ifndef SH_MOVEMENT_SPEED_SHARED_H
#define SH_MOVEMENT_SPEED_SHARED_H

#define PLAYER_DEFAULT_RUN_SPEED 210.0f
#define PLAYER_SPRINT_SPEED_SCALE 1.55f
#define PLAYER_AIM_SPEED_SCALE 0.6f
#define PLAYER_MASSACRE_SPEED_SCALE 1.40f

// Input may request sprint speed; shared movement still enforces stamina,
// reload, water and ground restrictions authoritatively on both sides.
static inline float SH_CommandSpeedLimit( float clientMaxSpeed, int sprintRequested )
{
	return clientMaxSpeed * (sprintRequested ? PLAYER_SPRINT_SPEED_SCALE : 1.0f);
}

static inline float SH_SprintThreshold( float configuredThreshold, float clientMaxSpeed )
{
	float scale = clientMaxSpeed > 0.0f && clientMaxSpeed < PLAYER_DEFAULT_RUN_SPEED
		? clientMaxSpeed / PLAYER_DEFAULT_RUN_SPEED : 1.0f;
	return (configuredThreshold > 0.0f ? configuredThreshold : 0.0f) * scale;
}

#endif
