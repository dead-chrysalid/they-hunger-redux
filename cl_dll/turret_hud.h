#pragma once
#if !defined( TURRET_HUD_H )
#define TURRET_HUD_H

// Mounted gun state from the server's "Turret" message (turret_shared.h).
struct TurretClientState
{
	bool mounted;
	bool overheated;
	float heat;      // 0..1
	float spread;    // bullet cone
	float yawCenter;
	float yawRange;  // 0: all round
	float pitchUp;   // degrees above the horizon
	float pitchDown; // degrees below
	float pivot[3];  // in the parent's frame when parent != 0
	int parent;      // entity the gun rides on, 0: none
	int prop;        // the gun's world model (hidden while mounted)
};

extern TurretClientState g_Turret;

int Turret_MsgFunc( const char *name, int size, void *buffer );
void Turret_Reset( void );
void Turret_LevelReset( void );
void Turret_ClampViewAngles( float *angles ); // keep the view inside the gun's traverse
// the mounted eye for these view angles; FALSE when not mounted (blends in and out)
bool Turret_ViewOrigin( const float *viewangles, const float *normalEye, float *out );

#endif
