/*
turret_shared.h - mounted gun (player-controlled func_tank) state shared by server and client
*/
#ifndef TURRET_SHARED_H
#define TURRET_SHARED_H

// "Turret" user message, TURRET_MESSAGE_SIZE bytes:
//   byte  flags     TURRET_FLAG_*
//   byte  heat      0..255
//   byte  spread    weapon cone x 1000 (0.05 = 50)
//   short yaw       aim centre, degrees x 10 (relative to the parent's yaw when there is one)
//   byte  yawRange  degrees either side (0 = all round)
//   char  pitchUp   degrees above the horizon the view may look (view pitch -pitchUp)
//   char  pitchDown degrees below the horizon
//   long  pivot[3]  the gun's pivot x 8 (in the parent's frame when there is one)
//   short parent    entity the gun rides on (a train), 0: none
//   short prop      the gun's world model, hidden while mounted
#define TURRET_MESSAGE_SIZE 24
#define TURRET_FLAG_MOUNTED    ( 1 << 0 )
#define TURRET_FLAG_OVERHEATED ( 1 << 1 )

// the first-person gun's pivot sits this far in front of and below the eye
// (tools/turret/make_mountedgun.py VIEW_OFFSET); the mounted view keeps the eye there
#define TURRET_VIEW_FORWARD 30.0f
#define TURRET_VIEW_DOWN 17.0f

#define TURRET_VIEWMODEL "models/v_mountedgun.mdl"
#define TURRET_WORLDMODEL "models/mountedgun.mdl"

enum TurretViewAnim
{
	TURRET_ANIM_IDLE = 0,
	TURRET_ANIM_FIRE,
	TURRET_ANIM_DRAW,
	TURRET_ANIM_HOLSTER
};

#endif // TURRET_SHARED_H
