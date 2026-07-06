#ifndef WEAPON_RECOIL_SHARED_H
#define WEAPON_RECOIL_SHARED_H

#ifndef WEAPON_NONE
#define WEAPON_NONE 0
#endif
#ifndef WEAPON_GLOCK
#define WEAPON_GLOCK 2
#endif
#ifndef WEAPON_PYTHON
#define WEAPON_PYTHON 3
#endif
#ifndef WEAPON_MP5
#define WEAPON_MP5 4
#endif
#ifndef WEAPON_SHOTGUN
#define WEAPON_SHOTGUN 7
#endif
#ifndef WEAPON_GAUSS
#define WEAPON_GAUSS 9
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

enum WeaponRecoilFlags
{
	WEAPON_RECOIL_ENABLED = 1 << 0
};

struct WeaponRecoilTuning
{
	float pitch;
	float pitchRandom;
	float yawMin;
	float yawMax;
	float attackTime;
	float returnRate;
	float maxPitch;
	int flags;
};

inline WeaponRecoilTuning WeaponRecoilMakeTuning( float flPitch, float flPitchRandom, float flYawMin, float flYawMax,
	float flAttackTime, float flReturnRate, float flMaxPitch, int iFlags )
{
	WeaponRecoilTuning tuning;
	tuning.pitch = flPitch;
	tuning.pitchRandom = flPitchRandom;
	tuning.yawMin = flYawMin;
	tuning.yawMax = flYawMax;
	tuning.attackTime = flAttackTime;
	tuning.returnRate = flReturnRate;
	tuning.maxPitch = flMaxPitch;
	tuning.flags = iFlags;
	return tuning;
}

inline const char *WeaponRecoilGetShortName( int iWeaponId )
{
	switch( iWeaponId )
	{
	case WEAPON_GLOCK:
		return "glock";
	case WEAPON_PYTHON:
		return "python";
	case WEAPON_MP5:
		return "mp5";
	case WEAPON_SHOTGUN:
		return "shotgun";
	case WEAPON_GAUSS:
		return "gauss";
	case WEAPON_AP9:
		return "ap9";
	case WEAPON_SNIPER:
		return "sniper";
	case WEAPON_TFCSNIPER:
		return "tfcsniper";
	case WEAPON_TAURUS:
		return "taurus";
	case WEAPON_CHAINGUN:
		return "chaingun";
	default:
		return "";
	}
}

inline WeaponRecoilTuning WeaponRecoilGetTuning( int iWeaponId )
{
	switch( iWeaponId )
	{
	case WEAPON_GLOCK:
		return WeaponRecoilMakeTuning( 1.00f, 0.10f, -0.12f, 0.12f, 0.050f, 5.2f, 2.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_PYTHON:
		return WeaponRecoilMakeTuning( 4.00f, 0.15f, -0.18f, 0.18f, 0.075f, 5.0f, 4.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_MP5:
		return WeaponRecoilMakeTuning( 1.00f, 0.20f, -0.16f, 0.16f, 0.090f, 5.5f, 6.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_SHOTGUN:
		return WeaponRecoilMakeTuning( 3.00f, 0.20f, -0.22f, 0.22f, 0.100f, 5.0f, 6.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_GAUSS:
		return WeaponRecoilMakeTuning( 1.00f, 0.10f, -0.10f, 0.10f, 0.090f, 5.4f, 3.5f, WEAPON_RECOIL_ENABLED );

	case WEAPON_AP9:
		return WeaponRecoilMakeTuning( 1.20f, 0.20f, -0.20f, 0.20f, 0.075f, 5.6f, 7.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_SNIPER:
		return WeaponRecoilMakeTuning( 1.50f, 0.10f, -0.08f, 0.08f, 0.105f, 4.8f, 4.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_TFCSNIPER:
		return WeaponRecoilMakeTuning( 3.00f, 0.10f, -0.08f, 0.08f, 0.100f, 4.8f, 4.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_TAURUS:
		return WeaponRecoilMakeTuning( 1.10f, 0.12f, -0.16f, 0.16f, 0.075f, 5.4f, 4.0f, WEAPON_RECOIL_ENABLED );

	case WEAPON_CHAINGUN:
		return WeaponRecoilMakeTuning( 1.00f, 0.04f, -0.18f, 0.20f, 0.100f, 6.0f, 4.0f, WEAPON_RECOIL_ENABLED );

	default:
		return WeaponRecoilMakeTuning( 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.0f, 0 );
	}
}

#endif
