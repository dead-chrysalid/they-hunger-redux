/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/

#include "hud.h"
#include "weapon_fx.h"
#include "cl_util.h"
#include "const.h"
#include "customentity.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "entity_types.h"
#include "usercmd.h"
#include "pm_defs.h"
#include "pm_materials.h"

#include "eventscripts.h"
#include "ev_hldm.h"
#include "effect_messages.h"

#include "r_efx.h"
#include "event_api.h"
#include "event_args.h"
#include "in_defs.h"
#include "../game_shared/weapon_spread_shared.h"
#include "../game_shared/weapon_recoil_shared.h"

#include <string.h>

#include "r_studioint.h"
#include "parsemsg.h"
#include "com_model.h"

extern engine_studio_api_t IEngineStudio;

extern "C" char PM_FindTextureType( char *name );

void V_ApplyWeaponRecoilKick( int iWeaponId, float flEventScale = 1.0f, unsigned int iRandomSeed = 0 );
void V_GetWeaponRecoilAngles( float *angles );
void VectorAngles( const float *forward, float *angles );

static void EV_ApplyLocalRecoilToFireAngles( int idx, float *angles )
{
	if( !EV_IsLocal( idx ) )
		return;

	vec3_t recoilAngles;
	V_GetWeaponRecoilAngles( recoilAngles );
	VectorAdd( angles, recoilAngles, angles );
}

static void EV_HLDM_GetFallbackPlayerTracerStart( float *vecSrc, float *forward, float *right, float *vecTracerSrc )
{
	vec3_t offset( 0, 0, -4 );

	for( int i = 0; i < 3; i++ )
	{
		vecTracerSrc[i] = vecSrc[i] + offset[i] + right[i] * 2 + forward[i] * 16;
	}
}

struct EV_HLDM_TracerViewmodelOffset
{
	const char *pszViewmodel;
	float flForward;
	float flRight;
	float flUp;
};

static const EV_HLDM_TracerViewmodelOffset g_TracerViewmodelOffsets[] =
{
	{ "models/weapons/view/v_beretta.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_deagle.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_uzi.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_fiveseven.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_m4a1.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_mossberg.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_awp.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_g3sg1.mdl", 0.0f, 0.0f, 0.0f },
	{ "models/weapons/view/v_m60.mdl", 0.0f, 0.0f, 0.0f },
	// Per-weapon manual tracer origin tuning from viewmodel attachment 0.
	// Values are local view axes: forward, right, up.
	{ "models/weapons/view/v_9mmar.mdl",      0.0f, 0.0f, 0.0f }, // MP5
	{ "models/weapons/view/v_9mmhandgun.mdl", 0.0f, 4.0f, -5.0f }, // Glock
	{ "models/weapons/view/v_ap9.mdl",        0.0f, 6.0f, -6.0f }, // AP9
	{ "models/weapons/view/v_357.mdl",        0.0f, 0.0f, 0.0f }, // Python
	{ "models/weapons/view/v_taurus.mdl",     0.0f, 0.0f, 0.0f }, // Taurus
	{ "models/weapons/view/v_shotgun.mdl",    0.0f, 0.0f, 0.0f }, // Shotgun
	{ "models/weapons/view/v_hkg36.mdl",      0.0f, 0.0f, 0.0f }, // Sniper
	{ "models/weapons/view/v_mosin.mdl",      0.0f, 0.0f, 0.0f }, // TFC Sniper
	{ "models/weapons/view/v_tfac.mdl",       0.0f, 0.0f, 0.0f }, // Chaingun
};

static const EV_HLDM_TracerViewmodelOffset *EV_HLDM_FindTracerViewmodelOffset( const char *pszViewmodel )
{
	if( !pszViewmodel )
		return NULL;

	for( int i = 0; i < (int)( sizeof( g_TracerViewmodelOffsets ) / sizeof( g_TracerViewmodelOffsets[0] ) ); i++ )
	{
		if( !stricmp( pszViewmodel, g_TracerViewmodelOffsets[i].pszViewmodel ) )
			return &g_TracerViewmodelOffsets[i];
	}

	return NULL;
}

static void EV_HLDM_ApplyTracerViewmodelOffset( float *vecTracerSrc, float *forward, float *right, float *up, const EV_HLDM_TracerViewmodelOffset *pOffset )
{
	if( !pOffset )
		return;

	for( int i = 0; i < 3; i++ )
	{
		vecTracerSrc[i] += forward[i] * pOffset->flForward;
		vecTracerSrc[i] += right[i] * pOffset->flRight;
		vecTracerSrc[i] += up[i] * pOffset->flUp;
	}
}

static qboolean EV_HLDM_GetViewmodelTracerStart( int idx, float *vecSrc, float *forward, float *right, float *up, float *vecTracerSrc )
{
	if( !EV_IsLocal( idx ) )
		return false;

	cl_entity_t *view = GetViewEntity();
	if( !view || !view->model )
		return false;

	const EV_HLDM_TracerViewmodelOffset *pOffset = EV_HLDM_FindTracerViewmodelOffset( view->model->name );
	if( !pOffset )
		return false;

	vec3_t delta;
	VectorSubtract( view->attachment[0], vecSrc, delta );

	// Studio attachments can be unset before the viewmodel has rendered. Keep the
	// old synthetic muzzle if the attachment is missing or obviously stale.
	const float flDistance = Length( delta );
	if( flDistance < 1.0f || flDistance > 96.0f )
		return false;

	VectorCopy( view->attachment[0], vecTracerSrc );
	EV_HLDM_ApplyTracerViewmodelOffset( vecTracerSrc, forward, right, up, pOffset );
	return true;
}

static void EV_HLDM_GetPlayerTracerStart( int idx, float *vecSrc, float *forward, float *right, float *up, float *vecTracerSrc )
{
	if( EV_HLDM_GetViewmodelTracerStart( idx, vecSrc, forward, right, up, vecTracerSrc ) )
		return;

	EV_HLDM_GetFallbackPlayerTracerStart( vecSrc, forward, right, vecTracerSrc );
}

extern cvar_t *cl_lw;

extern "C"
{
// HLDM
void EV_FireGlock1( struct event_args_s *args );
void EV_FireGlock2( struct event_args_s *args );
void EV_FireShotGunSingle( struct event_args_s *args );
void EV_FireShotGunDouble( struct event_args_s *args );
void EV_FireMP5( struct event_args_s *args );
void EV_FirePython( struct event_args_s *args );
void EV_FireGauss( struct event_args_s *args );
void EV_SpinGauss( struct event_args_s *args );

void EV_TrainPitchAdjust( struct event_args_s *args );
void EV_VehiclePitchAdjust( event_args_t *args );

void EV_FireAP9( struct event_args_s *args );
void EV_FireChaingun1( struct event_args_s *args );
void EV_FireChaingun2( struct event_args_s *args );
void EV_FireSniper( struct event_args_s *args );
void EV_FireSniper2( struct event_args_s *args );
void EV_FireTaurus( struct event_args_s *args );
void EV_VehiclePitchAdjust( event_args_t *args );
}

#define VECTOR_CONE_1DEGREES Vector( 0.00873f, 0.00873f, 0.00873f )
#define VECTOR_CONE_2DEGREES Vector( 0.01745f, 0.01745f, 0.01745f )
#define VECTOR_CONE_3DEGREES Vector( 0.02618f, 0.02618f, 0.02618f )
#define VECTOR_CONE_4DEGREES Vector( 0.03490f, 0.03490f, 0.03490f )
#define VECTOR_CONE_5DEGREES Vector( 0.04362f, 0.04362f, 0.04362f )
#define VECTOR_CONE_6DEGREES Vector( 0.05234f, 0.05234f, 0.05234f )
#define VECTOR_CONE_7DEGREES Vector( 0.06105f, 0.06105f, 0.06105f )	
#define VECTOR_CONE_8DEGREES Vector( 0.06976f, 0.06976f, 0.06976f )
#define VECTOR_CONE_9DEGREES Vector( 0.07846f, 0.07846f, 0.07846f )
#define VECTOR_CONE_10DEGREES Vector( 0.08716f, 0.08716f, 0.08716f )
#define VECTOR_CONE_15DEGREES Vector( 0.13053f, 0.13053f, 0.13053f )
#define VECTOR_CONE_20DEGREES Vector( 0.17365f, 0.17365f, 0.17365f )

// play a strike sound based on the texture that was hit by the attack traceline.  VecSrc/VecEnd are the
// original traceline endpoints used by the attacker, iBulletType is the type of bullet that hit the texture.
// returns volume of strike instrument (melee) to play
float EV_HLDM_PlayTextureSound( int idx, pmtrace_t *ptr, float *vecSrc, float *vecEnd, int iBulletType )
{
	// hit the world, try to play sound based on texture material type
	char chTextureType = CHAR_TEX_CONCRETE;
	float fvol;
	float fvolbar;
	const char *rgsz[4];
	int cnt;
	float fattn = ATTN_NORM;
	int entity;
	cl_entity_t *ent;
	char *pTextureName;
	char texname[64];
	char szbuffer[64];

	entity = gEngfuncs.pEventAPI->EV_IndexFromTrace( ptr );

	// FIXME check if playtexture sounds movevar is set
	//
	chTextureType = 0;

	// Player
	if( ( entity >= 1 && entity <= gEngfuncs.GetMaxClients() )
	    || ( ( ent = gEngfuncs.GetEntityByIndex( entity )) && ( ent->curstate.eflags & EFLAG_FLESH_SOUND )))
	{
		// hit body
		chTextureType = CHAR_TEX_FLESH;
	}
	else if( entity == 0 )
	{
		// get texture from entity or world (world is ent(0))
		pTextureName = (char *)gEngfuncs.pEventAPI->EV_TraceTexture( ptr->ent, vecSrc, vecEnd );

		if ( pTextureName )
		{
			strcpy( texname, pTextureName );
			pTextureName = texname;

			// strip leading '-0' or '+0~' or '{' or '!'
			if( *pTextureName == '-' || *pTextureName == '+' )
			{
				pTextureName += 2;
			}

			if( *pTextureName == '{' || *pTextureName == '!' || *pTextureName == '~' || *pTextureName == ' ' )
			{
				pTextureName++;
			}

			// '}}'
			strcpy( szbuffer, pTextureName );
			szbuffer[CBTEXTURENAMEMAX - 1] = 0;

			// get texture type
			chTextureType = PM_FindTextureType( szbuffer );
		}
	}

	// Roster melee traces and their material sounds are authoritative on the
	// server. Suppress the legacy client material sound so it cannot layer a
	// pitch-shifted vanilla clang over tomahawk_wall.wav.
	if( iBulletType == BULLET_PLAYER_MELEE )
		return 0.0f;
	
	switch (chTextureType)
	{
	default:
	case CHAR_TEX_CONCRETE:
		fvol = 0.9;
		fvolbar = 0.6;
		rgsz[0] = "player/pl_step1.wav";
		rgsz[1] = "player/pl_step2.wav";
		cnt = 2;
		break;
	case CHAR_TEX_METAL:
		fvol = 0.9;
		fvolbar = 0.3;
		rgsz[0] = "player/pl_metal1.wav";
		rgsz[1] = "player/pl_metal2.wav";
		cnt = 2;
		break;
	case CHAR_TEX_DIRT:
		fvol = 0.9;
		fvolbar = 0.1;
		rgsz[0] = "player/pl_dirt1.wav";
		rgsz[1] = "player/pl_dirt2.wav";
		rgsz[2] = "player/pl_dirt3.wav";
		cnt = 3;
		break;
	case CHAR_TEX_VENT:
		fvol = 0.5;
		fvolbar = 0.3;
		rgsz[0] = "player/pl_duct1.wav";
		rgsz[1] = "player/pl_duct1.wav";
		cnt = 2;
		break;
	case CHAR_TEX_GRATE:
		fvol = 0.9;
		fvolbar = 0.5;
		rgsz[0] = "player/pl_grate1.wav";
		rgsz[1] = "player/pl_grate4.wav";
		cnt = 2;
		break;
	case CHAR_TEX_TILE:
		fvol = 0.8;
		fvolbar = 0.2;
		rgsz[0] = "player/pl_tile1.wav";
		rgsz[1] = "player/pl_tile3.wav";
		rgsz[2] = "player/pl_tile2.wav";
		rgsz[3] = "player/pl_tile4.wav";
		cnt = 4;
		break;
	case CHAR_TEX_SLOSH:
		fvol = 0.9;
		fvolbar = 0.0;
		rgsz[0] = "player/pl_slosh1.wav";
		rgsz[1] = "player/pl_slosh3.wav";
		rgsz[2] = "player/pl_slosh2.wav";
		rgsz[3] = "player/pl_slosh4.wav";
		cnt = 4;
		break;
	case CHAR_TEX_WOOD:
		fvol = 0.9;
		fvolbar = 0.2;
		rgsz[0] = "debris/wood1.wav";
		rgsz[1] = "debris/wood2.wav";
		rgsz[2] = "debris/wood3.wav";
		cnt = 3;
		break;
	case CHAR_TEX_GLASS:
	case CHAR_TEX_COMPUTER:
		fvol = 0.8;
		fvolbar = 0.2;
		rgsz[0] = "debris/glass1.wav";
		rgsz[1] = "debris/glass2.wav";
		rgsz[2] = "debris/glass3.wav";
		cnt = 3;
		break;
	case CHAR_TEX_FLESH:
		if( iBulletType == BULLET_PLAYER_MELEE )
			return 0.0; // melee weapon already makes this sound
		fvol = 1.0;
		fvolbar = 0.2;
		rgsz[0] = "weapons/bullet_hit1.wav";
		rgsz[1] = "weapons/bullet_hit2.wav";
		fattn = 1.0;
		cnt = 2;
		break;
	}

	// play material hit sound
	gEngfuncs.pEventAPI->EV_PlaySound( 0, ptr->endpos, CHAN_STATIC, rgsz[gEngfuncs.pfnRandomLong( 0, cnt - 1 )], fvol, fattn, 0, 96 + gEngfuncs.pfnRandomLong( 0, 0xf ) );
	return fvolbar;
}

char *EV_HLDM_DamageDecal( physent_t *pe )
{
	static char decalname[32];
	int idx;

	if( pe->classnumber == 1 )
	{
		idx = gEngfuncs.pfnRandomLong( 0, 2 );
		sprintf( decalname, "{break%i", idx + 1 );
	}
	else if( pe->rendermode != kRenderNormal )
	{
		strcpy( decalname, "{bproof1" );
	}
	else
	{
		idx = gEngfuncs.pfnRandomLong( 0, 4 );
		sprintf( decalname, "{shot%i", idx + 1 );
	}
	return decalname;
}

void EV_HLDM_GunshotDecalTrace( pmtrace_t *pTrace, char *decalName )
{
	int iRand;
	physent_t *pe;

	gEngfuncs.pEfxAPI->R_BulletImpactParticles( pTrace->endpos );

	iRand = gEngfuncs.pfnRandomLong( 0, 0x7FFF );
	if( iRand < ( 0x7fff / 2 ) )// not every bullet makes a sound.
	{
		switch( iRand % 5 )
		{
		case 0:
			gEngfuncs.pEventAPI->EV_PlaySound( -1, pTrace->endpos, 0, "weapons/ric1.wav", 1.0, ATTN_NORM, 0, PITCH_NORM );
			break;
		case 1:
			gEngfuncs.pEventAPI->EV_PlaySound( -1, pTrace->endpos, 0, "weapons/ric2.wav", 1.0, ATTN_NORM, 0, PITCH_NORM );
			break;
		case 2:
			gEngfuncs.pEventAPI->EV_PlaySound( -1, pTrace->endpos, 0, "weapons/ric3.wav", 1.0, ATTN_NORM, 0, PITCH_NORM );
			break;
		case 3:
			gEngfuncs.pEventAPI->EV_PlaySound( -1, pTrace->endpos, 0, "weapons/ric4.wav", 1.0, ATTN_NORM, 0, PITCH_NORM );
			break;
		case 4:
			gEngfuncs.pEventAPI->EV_PlaySound( -1, pTrace->endpos, 0, "weapons/ric5.wav", 1.0, ATTN_NORM, 0, PITCH_NORM );
			break;
		}
	}

	pe = gEngfuncs.pEventAPI->EV_GetPhysent( pTrace->ent );

	// Only decal brush models such as the world etc.
	if(  decalName && decalName[0] && pe && ( pe->solid == SOLID_BSP || pe->movetype == MOVETYPE_PUSHSTEP ) )
	{
		if( CVAR_GET_FLOAT( "r_decals" ) )
		{
			gEngfuncs.pEfxAPI->R_DecalShoot(
				gEngfuncs.pEfxAPI->Draw_DecalIndex( gEngfuncs.pEfxAPI->Draw_DecalIndexFromName( decalName ) ),
				gEngfuncs.pEventAPI->EV_IndexFromTrace( pTrace ), 0, pTrace->endpos, 0 );
		}
	}
}

static void EV_HLDM_CreateImpactFlash( const vec3_t pos )
{
	if( CVAR_GET_FLOAT( "r_bullet_impact_flash" ) == 0.0f )
		return;

	const float flRadius = Q_max( 1.0f, Q_min( CVAR_GET_FLOAT( "r_bullet_impact_flash_radius" ), 512.0f ));
	const float flLifetime = Q_max( 0.005f, Q_min( CVAR_GET_FLOAT( "r_bullet_impact_flash_lifetime" ), 1.0f ));
	// a rotating flash key keeps the flash out of volumetric scattering
	static int s_iFlashKey;
	s_iFlashKey = ( s_iFlashKey + 1 ) % DLIGHT_KEY_FLASH_COUNT;
	dlight_t *dl = gEngfuncs.pEfxAPI->CL_AllocDlight( DLIGHT_KEY_FLASH_BASE + s_iFlashKey );
	if( !dl )
		return;

	VectorCopy( pos, dl->origin );
	dl->radius = flRadius;
	dl->color.r = (byte)Q_max( 0, Q_min( (int)CVAR_GET_FLOAT( "r_bullet_impact_flash_red" ), 255 ));
	dl->color.g = (byte)Q_max( 0, Q_min( (int)CVAR_GET_FLOAT( "r_bullet_impact_flash_green" ), 255 ));
	dl->color.b = (byte)Q_max( 0, Q_min( (int)CVAR_GET_FLOAT( "r_bullet_impact_flash_blue" ), 255 ));
	dl->intensity = Q_max( 0.0f, Q_min( CVAR_GET_FLOAT( "r_bullet_impact_flash_intensity" ), 16.0f ));
	dl->die = gEngfuncs.GetClientTime() + flLifetime;
	dl->decay = flRadius / flLifetime;
}

void EV_HLDM_DecalGunshot( pmtrace_t *pTrace, int iBulletType )
{
	physent_t *pe;

	pe = gEngfuncs.pEventAPI->EV_GetPhysent( pTrace->ent );

	if( pe && ( pe->solid == SOLID_BSP || pe->movetype == MOVETYPE_PUSHSTEP ) )
	{
		switch( iBulletType )
		{
		case BULLET_PLAYER_9MM:
		case BULLET_MONSTER_9MM:
		case BULLET_PLAYER_MP5:
		case BULLET_MONSTER_MP5:
		case BULLET_PLAYER_BUCKSHOT:
		case BULLET_PLAYER_357:
		default:
			// smoke and decal
			EV_HLDM_GunshotDecalTrace( pTrace, EV_HLDM_DamageDecal( pe ) );
			break;
		}
	}
	else if( pe && CVAR_GET_FLOAT( "r_bullet_impact_flash_enemies" ) != 0.0f )
	{
		// Client traces cannot expose game-side hostility, but every enemy studio
		// model arrives through this non-brush path (including machine enemies).
		EV_HLDM_CreateImpactFlash( pTrace->endpos );
	}
}

// heavy rounds (buckshot, .357: Webley, K43) leave thicker, longer smoke trails; a shotgun
// blast's many pellets each a little thinner; pistols and SMGs a thin quick one
void EV_HLDM_SmokeTrail( const float *start, const float *end, int iBulletType )
{
	if( iBulletType == BULLET_PLAYER_MELEE || iBulletType == BULLET_NONE )
		return;
	float strength = 0.4f;
	if( iBulletType == BULLET_PLAYER_357 )
		strength = 1.0f;
	else if( iBulletType == BULLET_PLAYER_BUCKSHOT )
		strength = 0.75f;
	WeaponFx_Trail( start, end, strength );
}

void EV_HLDM_CreateTracer( int idx, float *vecSrc, float *end, float *forward, float *right, float *up )
{
	qboolean player = idx >= 1 && idx <= gEngfuncs.GetMaxClients() ? true : false;
	vec3_t vecTracerSrc;

	if( player )
	{
		EV_HLDM_GetPlayerTracerStart( idx, vecSrc, forward, right, up, vecTracerSrc );
	}
	else
	{
		VectorCopy( vecSrc, vecTracerSrc );
	}

	// the local player's tracer waits for the first-person muzzle flash (weapon_fx)
	WeaponFx_Tracer( idx, vecTracerSrc, end );
}

int EV_RosterTrail( const char *name, int size, void *buffer )
{
	if( !buffer || size != TRAIL_MESSAGE_SIZE ) return 1;
	BEGIN_READ( buffer, size );
	const int shooter = READ_BYTE();
	vec3_t start, end, angles, forward, right, up;
	for( int i = 0; i < 3; ++i ) start[i] = READ_COORD();
	for( int i = 0; i < 3; ++i ) end[i] = READ_COORD();
	const int bulletType = READ_BYTE();
	VectorSubtract( end, start, forward );
	VectorAngles( forward, angles );
	AngleVectors( angles, forward, right, up );
	EV_HLDM_CreateTracer( shooter, start, end, forward, right, up );
	EV_HLDM_SmokeTrail( start, end, bulletType );
	return 1;
}

// a hit on a bleeding monster: blood spray here, the wound and the flinch in the renderer
int EV_ImpactHit( const char *name, int size, void *buffer )
{
	if( !buffer || size != IMPACT_MESSAGE_SIZE ) return 1;
	BEGIN_READ( buffer, size );
	const int entity = READ_SHORT();
	vec3_t point, dir;
	for( int i = 0; i < 3; ++i ) point[i] = READ_COORD();
	for( int i = 0; i < 3; ++i ) dir[i] = READ_CHAR() / 127.0f;
	const int damage = READ_BYTE();
	const int kind = READ_BYTE();
	const int blood = READ_BYTE();
	WeaponFx_Impact( entity, point, dir, damage, kind, blood );
	return 1;
}

int EV_RosterRecoil( const char *name, int size, void *buffer )
{
	if( !buffer || size != 5 ) return 1;
	BEGIN_READ( buffer, size );
	const int weaponId = READ_BYTE();
	const unsigned int randomSeed = (unsigned int)READ_LONG();
	gHUD.m_Ammo.NotifyRosterWeaponFired( weaponId );
	V_ApplyWeaponRecoilKick( weaponId, 1.0f, randomSeed );
	return 1;
}

#define MAX_DEFERRED_HITSCAN_IMPACTS 256

int EV_TeslaShot( const char *name, int size, void *buffer )
{
	if( !buffer || size != TESLA_MESSAGE_SIZE ) return 1;
	BEGIN_READ( buffer, size );
	const int shooter = READ_BYTE();
	vec3_t start, end;
	for( int i = 0; i < 3; ++i ) start[i] = READ_COORD();
	for( int i = 0; i < 3; ++i ) end[i] = READ_COORD();
	const int sprite = gEngfuncs.pEventAPI->EV_FindModelIndex( "sprites/lgtning.spr" );
	if( !sprite ) return 1;
	cl_entity_t *view = gEngfuncs.GetViewModel();
	if( EV_IsLocal( shooter ) && view && view->model &&
		!stricmp( view->model->name, "models/weapons/view/v_tesla.mdl" ) )
	{
		// Start at the rendered viewmodel muzzle. This remains stable with the
		// project-specific viewmodel scale and does not depend on user-entity
		// attachment encoding in the renderer.
		vec3_t muzzle;
		VectorCopy( view->attachment[0], muzzle );
		float muzzleDistanceSquared = 0.0f;
		for( int axis = 0; axis < 3; ++axis )
		{
			const float delta = muzzle[axis] - start[axis];
			muzzleDistanceSquared += delta * delta;
		}
		// Attachments are populated by studio drawing; on the first rendered
		// frame they can still be zero or stale, so retain the server muzzle.
		if( muzzleDistanceSquared > 65536.0f )
			VectorCopy( start, muzzle );
		gEngfuncs.pEfxAPI->R_BeamPoints( muzzle, end, sprite,
			0.16f, 0.3f, 0.2f, 1.0f, 18, 0, 20, 0.3f, 0.65f, 1.0f );
	}
	else
		gEngfuncs.pEfxAPI->R_BeamPoints( start, end, sprite,
			0.16f, 0.3f, 0.2f, 1.0f, 18, 0, 20, 0.3f, 0.65f, 1.0f );
	return 1;
}

struct EV_HLDM_DeferredImpact
{
	qboolean active;
	float flImpactTime;
	int iShooter;
	pmtrace_t trace;
	vec3_t vecSrc;
	vec3_t vecEnd;
	int iBulletType;
};

static EV_HLDM_DeferredImpact g_DeferredHitscanImpacts[MAX_DEFERRED_HITSCAN_IMPACTS];
static float g_flLastDeferredImpactUpdate = -1.0f;

static qboolean EV_HLDM_ImpactDelayEnabled( void )
{
	if( CVAR_GET_FLOAT( "sv_hitscan_impact_delay" ) == 0.0f )
		return false;

	return CVAR_GET_FLOAT( "sv_hitscan_impact_delay_min" ) > 0.0f ||
		CVAR_GET_FLOAT( "sv_hitscan_impact_delay_max" ) > 0.0f;
}

static float EV_HLDM_ImpactDelayForFraction( float flTraceFraction )
{
	const float flConfiguredMin = Q_max( 0.0f, CVAR_GET_FLOAT( "sv_hitscan_impact_delay_min" ) );
	const float flConfiguredMax = Q_max( 0.0f, CVAR_GET_FLOAT( "sv_hitscan_impact_delay_max" ) );
	const float flMin = Q_min( flConfiguredMin, flConfiguredMax );
	const float flMax = Q_max( flConfiguredMin, flConfiguredMax );
	const float flDistanceFraction = Q_min( 1.0f, Q_max( 0.0f, flTraceFraction ) );

	return flMin + ( flMax - flMin ) * flDistanceFraction;
}

static void EV_HLDM_PlayHitscanImpact( int idx, pmtrace_t *pTrace, float *vecSrc, float *vecEnd, int iBulletType )
{
	switch( iBulletType )
	{
	default:
	case BULLET_PLAYER_9MM:
	case BULLET_PLAYER_MP5:
	case BULLET_PLAYER_357:
		EV_HLDM_PlayTextureSound( idx, pTrace, vecSrc, vecEnd, iBulletType );
		EV_HLDM_DecalGunshot( pTrace, iBulletType );
		break;

	case BULLET_PLAYER_BUCKSHOT:
		EV_HLDM_DecalGunshot( pTrace, iBulletType );
		break;
	}
}

static void EV_HLDM_QueueHitscanImpact( int idx, const pmtrace_t &trace, float *vecSrc, float *vecEnd, int iBulletType )
{
	if( !EV_HLDM_ImpactDelayEnabled() )
	{
		pmtrace_t immediateTrace = trace;
		EV_HLDM_PlayHitscanImpact( idx, &immediateTrace, vecSrc, vecEnd, iBulletType );
		return;
	}

	for( int i = 0; i < MAX_DEFERRED_HITSCAN_IMPACTS; ++i )
	{
		EV_HLDM_DeferredImpact &impact = g_DeferredHitscanImpacts[i];
		if( impact.active )
			continue;

		impact.active = true;
		impact.flImpactTime = gEngfuncs.GetClientTime() + EV_HLDM_ImpactDelayForFraction( trace.fraction );
		impact.iShooter = idx;
		impact.trace = trace;
		VectorCopy( vecSrc, impact.vecSrc );
		VectorCopy( vecEnd, impact.vecEnd );
		impact.iBulletType = iBulletType;
		return;
	}

	// This should only be reachable under pathological fire rates. Never lose an
	// impact just because the cosmetic queue is saturated.
	pmtrace_t immediateTrace = trace;
	EV_HLDM_PlayHitscanImpact( idx, &immediateTrace, vecSrc, vecEnd, iBulletType );
}

void EV_HLDM_UpdateDeferredImpacts( void )
{
	const float flClientTime = gEngfuncs.GetClientTime();
	if( g_flLastDeferredImpactUpdate >= 0.0f && flClientTime + 0.001f < g_flLastDeferredImpactUpdate )
		EV_HLDM_ResetDeferredImpacts();

	g_flLastDeferredImpactUpdate = flClientTime;

	for( int i = 0; i < MAX_DEFERRED_HITSCAN_IMPACTS; ++i )
	{
		EV_HLDM_DeferredImpact &impact = g_DeferredHitscanImpacts[i];
		if( !impact.active || impact.flImpactTime > flClientTime )
			continue;

		impact.active = false;
		EV_HLDM_PlayHitscanImpact(
			impact.iShooter,
			&impact.trace,
			impact.vecSrc,
			impact.vecEnd,
			impact.iBulletType );
	}
}

void EV_HLDM_ResetDeferredImpacts( void )
{
	for( int i = 0; i < MAX_DEFERRED_HITSCAN_IMPACTS; ++i )
		g_DeferredHitscanImpacts[i].active = false;

	g_flLastDeferredImpactUpdate = -1.0f;
}

/*
================
FireBullets

Go to the trouble of combining multiple pellets into a single damage call.
================
*/
void EV_HLDM_FireBullets( int idx, float *forward, float *right, float *up, int cShots, float *vecSrc, float *vecDirShooting, float flDistance, int iBulletType, float flSpreadX, float flSpreadY )
{
	// The server owns physical-bullet flight and impact effects. Keeping this
	// legacy client trace would paint decals and play hits before the round arrives.
	if( iBulletType != BULLET_NONE && iBulletType != BULLET_PLAYER_MELEE &&
		CVAR_GET_FLOAT( "sv_physical_bullets" ) != 0.0f && CVAR_GET_FLOAT( "sv_bullet_speed" ) > 0.0f )
	{
		return;
	}

	int i;
	pmtrace_t tr;
	int iShot;

	for( iShot = 1; iShot <= cShots; iShot++ )	
	{
		vec3_t vecDir, vecEnd;
		float x, y, z;

		do{
			x = gEngfuncs.pfnRandomFloat( -0.5, 0.5 ) + gEngfuncs.pfnRandomFloat( -0.5, 0.5 );
			y = gEngfuncs.pfnRandomFloat( -0.5, 0.5 ) + gEngfuncs.pfnRandomFloat( -0.5, 0.5 );
			z = x * x + y * y;
		}while( z > 1 );

		for( i = 0 ; i < 3; i++ )
		{
			vecDir[i] = vecDirShooting[i] + x * flSpreadX * right[i] + y * flSpreadY * up [i];
			vecEnd[i] = vecSrc[i] + flDistance * vecDir[i];
		}

		gEngfuncs.pEventAPI->EV_SetUpPlayerPrediction( false, true );

		// Store off the old count
		gEngfuncs.pEventAPI->EV_PushPMStates();

		// Now add in all of the players.
		gEngfuncs.pEventAPI->EV_SetSolidPlayers( idx - 1 );	

		gEngfuncs.pEventAPI->EV_SetTraceHull( 2 );
		gEngfuncs.pEventAPI->EV_PlayerTrace( vecSrc, vecEnd, PM_NORMAL, -1, &tr );

		EV_HLDM_CreateTracer( idx, vecSrc, tr.endpos, forward, right, up );

		EV_HLDM_SmokeTrail( vecSrc, tr.endpos, iBulletType );

		// The tracer belongs to the immediate firing event. Impact presentation is
		// replayed from this exact trace when the simulated round arrives.
		if( tr.fraction != 1.0f )
			EV_HLDM_QueueHitscanImpact( idx, tr, vecSrc, vecEnd, iBulletType );

		gEngfuncs.pEventAPI->EV_PopPMStates();
	}
}

//======================
//	    GLOCK START
//======================
// Shared Glock fire implementation for EV_FireGlock1 and EV_FireGlock2.
static void EV_FireGlock_Impl( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;
	int empty;

	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell;
	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	empty = args->bparam1;
	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex( "models/shell.mdl" );// brass shell

	if( EV_IsLocal( idx ) )
	{
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( empty ? GLOCK_SHOOT_EMPTY : GLOCK_SHOOT, 1 );
		V_ApplyWeaponRecoilKick( WEAPON_GLOCK, 1.0f, args->iparam2 );
	}
 
	EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 20, -12, 4 );

	EV_EjectBrass( ShellOrigin, ShellVelocity, angles[YAW], shell, TE_BOUNCE_SHELL );

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, gEngfuncs.pfnRandomLong( 0, 1 ) ? "weapons/pl_gun1.wav" : "weapons/pl_gun2.wav", gEngfuncs.pfnRandomFloat( 0.46, 0.5 ), ATTN_NORM, 0, PITCH_NORM );

	EV_GetGunPosition( args, vecSrc, origin );

	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_9MM, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_GLOCK, args->fparam1, args->fparam2 );
}

void EV_FireGlock1( event_args_t *args )
{
	EV_FireGlock_Impl( args );
}

void EV_FireGlock2( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell;
	vec3_t vecSrc, vecAiming;
	vec3_t vecSpread;
	vec3_t up, right, forward;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );
	int empty = args->bparam1;

	// Glock uses different body in multiplayer versus single player
	int multiplayer = gEngfuncs.GetMaxClients() == 1 ? 0 : 1;
	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex( "models/shell.mdl" );// brass shell

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( empty ? GLOCK_SHOOT_EMPTY : GLOCK_SHOOT, multiplayer );
		V_ApplyWeaponRecoilKick( WEAPON_GLOCK, 1.0f, args->iparam2 );
	}

	EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 20, -12, 4 );

        EV_EjectBrass( ShellOrigin, ShellVelocity, angles[YAW], shell, TE_BOUNCE_SHELL );

	if( !multiplayer )
	{
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/pl_gun3.wav", gEngfuncs.pfnRandomFloat( 0.92, 1.0 ), ATTN_NORM, 0, 98 + gEngfuncs.pfnRandomLong( 0, 3 ) );
	}
	else
	{
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, gEngfuncs.pfnRandomLong( 0, 1 ) ? "weapons/pl_gun1.wav" : "weapons/pl_gun2.wav", gEngfuncs.pfnRandomFloat( 0.46, 0.5 ), ATTN_NORM, 0, 100 );
	}

	EV_GetGunPosition( args, vecSrc, origin );

	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_9MM, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_GLOCK, args->fparam1, args->fparam2 );
}
//======================
//	   GLOCK END
//======================

//======================
//	  SHOTGUN START
//======================
void EV_FireShotGunDouble( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	int j;
	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell;
	vec3_t vecSrc, vecAiming;
	//vec3_t vecSpread;
	vec3_t up, right, forward;
	//float flSpread = 0.01;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex("models/shotgunshell.mdl");// brass shell

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( SHOTGUN_FIRE2, 0 );
		V_ApplyWeaponRecoilKick( WEAPON_SHOTGUN, 1.55f, args->iparam2 );
	}

	for( j = 0; j < 2; j++ )
	{
		EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 32, -12, 6 );

		EV_EjectBrass( ShellOrigin, ShellVelocity, angles[ YAW ], shell, TE_BOUNCE_SHOTSHELL ); 
	}

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/dbarrel1.wav", gEngfuncs.pfnRandomFloat( 0.98, 1.0 ), ATTN_NORM, 0, 85 + gEngfuncs.pfnRandomLong( 0, 0x1f ) );

	EV_GetGunPosition( args, vecSrc, origin );
	VectorCopy( forward, vecAiming );

	if( gEngfuncs.GetMaxClients() > 1 )
	{
		EV_HLDM_FireBullets( idx, forward, right, up, 8, vecSrc, vecAiming, 2048, BULLET_PLAYER_BUCKSHOT, args->fparam1, args->fparam1 );
	}
	else
	{
		EV_HLDM_FireBullets( idx, forward, right, up, 12, vecSrc, vecAiming, 2048, BULLET_PLAYER_BUCKSHOT, args->fparam1, args->fparam1 );
	}

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_SHOTGUN, args->fparam1, args->fparam2 );
}

void EV_FireShotGunSingle( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell;
	vec3_t vecSrc, vecAiming;
	//vec3_t vecSpread;
	vec3_t up, right, forward;
	//float flSpread = 0.01;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex("models/shotgunshell.mdl");// brass shell

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( SHOTGUN_FIRE, 0 );
		V_ApplyWeaponRecoilKick( WEAPON_SHOTGUN, 1.0f, args->iparam2 );
	}

	EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 32, -12, 6 );

	EV_EjectBrass ( ShellOrigin, ShellVelocity, angles[YAW], shell, TE_BOUNCE_SHOTSHELL ); 

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/sbarrel1.wav", gEngfuncs.pfnRandomFloat( 0.95, 1.0 ), ATTN_NORM, 0, 93 + gEngfuncs.pfnRandomLong( 0, 0x1f ) );

	EV_GetGunPosition( args, vecSrc, origin );
	VectorCopy( forward, vecAiming );

	if( gEngfuncs.GetMaxClients() > 1 )
	{
		EV_HLDM_FireBullets( idx, forward, right, up, 4, vecSrc, vecAiming, 2048, BULLET_PLAYER_BUCKSHOT, args->fparam1, args->fparam1 );
	}
	else
	{
		EV_HLDM_FireBullets( idx, forward, right, up, 6, vecSrc, vecAiming, 2048, BULLET_PLAYER_BUCKSHOT, args->fparam1, args->fparam1 );
	}

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_SHOTGUN, args->fparam1, args->fparam2 );
}
//======================
//	   SHOTGUN END
//======================

//======================
//	    MP5 START
//======================
void EV_FireMP5( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell;
	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;
	//float flSpread = 0.01;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex("models/shell.mdl");// brass shell

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( MP5_FIRE1 + gEngfuncs.pfnRandomLong( 0, 2 ), 0 );
		V_ApplyWeaponRecoilKick( WEAPON_MP5, 1.0f, args->iparam2 );
	}

	EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 20, -12, 4 );

	EV_EjectBrass ( ShellOrigin, ShellVelocity, angles[YAW], shell, TE_BOUNCE_SHELL ); 

	switch( gEngfuncs.pfnRandomLong( 0, 1 ) )
	{
	case 0:
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/hks1.wav", 1, ATTN_NORM, 0, 94 + gEngfuncs.pfnRandomLong( 0, 0xf ) );
		break;
	case 1:
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/hks2.wav", 1, ATTN_NORM, 0, 94 + gEngfuncs.pfnRandomLong( 0, 0xf ) );
		break;
	}

	EV_GetGunPosition( args, vecSrc, origin );
	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_MP5, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_MP5, args->fparam1, args->fparam2 );
}

//======================
//	   PHYTON START 
//	     ( .357 )
//======================
void EV_FirePython( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;
	//float flSpread = 0.01;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	if( EV_IsLocal( idx ) )
	{
		// Python uses different body in multiplayer versus single player
		int multiplayer = gEngfuncs.GetMaxClients() == 1 ? 0 : 1;

		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( PYTHON_FIRE1, multiplayer ? 1 : 0 );
		V_ApplyWeaponRecoilKick( WEAPON_PYTHON, 1.0f, args->iparam2 );
	}

	switch( gEngfuncs.pfnRandomLong( 0, 1 ) )
	{
	case 0:
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/357_shot1.wav", gEngfuncs.pfnRandomFloat( 0.8, 0.9 ), ATTN_NORM, 0, PITCH_NORM );
		break;
	case 1:
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/357_shot2.wav", gEngfuncs.pfnRandomFloat( 0.8, 0.9 ), ATTN_NORM, 0, PITCH_NORM );
		break;
	}

	EV_GetGunPosition( args, vecSrc, origin );

	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_357, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_PYTHON, args->fparam1, args->fparam2 );
}
//======================
//	    PHYTON END 
//	     ( .357 )
//======================

//======================
//	   GAUSS START 
//======================
#define SND_STOP			(1 << 5)
#define SND_CHANGE_PITCH	(1 << 7)		// duplicated in protocol.h change sound pitch

void EV_SpinGauss( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;
	int iSoundState = 0;

	int pitch;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	pitch = args->iparam1;

	iSoundState = args->bparam1 ? SND_CHANGE_PITCH : 0;
	iSoundState = args->bparam2 ? SND_STOP : iSoundState;

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "ambience/pulsemachine.wav", 1.0, ATTN_NORM, iSoundState, pitch );
}

/*
==============================
EV_StopPreviousGauss

==============================
*/
void EV_StopPreviousGauss( int idx )
{
	// Make sure we don't have a gauss spin event in the queue for this guy
	gEngfuncs.pEventAPI->EV_KillEvents( idx, "events/gaussspin.sc" );
	gEngfuncs.pEventAPI->EV_StopSound( idx, CHAN_WEAPON, "ambience/pulsemachine.wav" );
}

extern float g_flApplyVel;

void EV_FireGauss( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;
	float flDamage = args->fparam1;
	//int primaryfire = args->bparam1;

	int m_fPrimaryFire = args->bparam1;
	//int m_iWeaponVolume = GAUSS_PRIMARY_FIRE_VOLUME;
	vec3_t vecSrc;
	vec3_t vecDest;
	//edict_t		*pentIgnore;
	pmtrace_t tr, beam_tr;
	float flMaxFrac = 1.0;
	//int nTotal = 0;
	int fHasPunched = 0;
	int fFirstBeam = 1;
	int nMaxHits = 10;
	physent_t *pEntity;
	int m_iBeam, m_iGlow, m_iBalls;
	vec3_t up, right, forward;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	if( args->bparam2 )
	{
		EV_StopPreviousGauss( idx );
		return;
	}

	//Con_Printf( "Firing gauss with %f\n", flDamage );
	EV_GetGunPosition( args, vecSrc, origin );

	m_iBeam = gEngfuncs.pEventAPI->EV_FindModelIndex( "sprites/smoke.spr" );
	m_iBalls = m_iGlow = gEngfuncs.pEventAPI->EV_FindModelIndex( "sprites/hotglow.spr" );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	VectorMA( vecSrc, 8192, forward, vecDest );

	if( EV_IsLocal( idx ) )
	{
		V_ApplyWeaponRecoilKick( WEAPON_GAUSS, m_fPrimaryFire ? 0.85f : 1.35f, args->iparam2 );
		gEngfuncs.pEventAPI->EV_WeaponAnimation( GAUSS_FIRE2, 0 );

		if( m_fPrimaryFire == false )
			 g_flApplyVel = flDamage; 
	}

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/gauss2.wav", 0.5f + flDamage * ( 1.0f / 400.0f ), ATTN_NORM, 0, 85 + gEngfuncs.pfnRandomLong( 0, 0x1f ) );

	while( flDamage > 10 && nMaxHits > 0 )
	{
		nMaxHits--;

		gEngfuncs.pEventAPI->EV_SetUpPlayerPrediction( false, true );
		
		// Store off the old count
		gEngfuncs.pEventAPI->EV_PushPMStates();
	
		// Now add in all of the players.
		gEngfuncs.pEventAPI->EV_SetSolidPlayers( idx - 1 );	

		gEngfuncs.pEventAPI->EV_SetTraceHull( 2 );
		gEngfuncs.pEventAPI->EV_PlayerTrace( vecSrc, vecDest, PM_NORMAL, -1, &tr );

		gEngfuncs.pEventAPI->EV_PopPMStates();

		if( tr.allsolid )
			break;

		if( fFirstBeam )
		{
			if( EV_IsLocal( idx ) )
			{
				// Add muzzle flash to current weapon model
				EV_MuzzleFlash();
			}
			fFirstBeam = 0;

			gEngfuncs.pEfxAPI->R_BeamEntPoint( 
				BEAMENT_WITH( idx, 1 ),
				tr.endpos,
				m_iBeam,
				0.1f,
				m_fPrimaryFire ? 1.0f : 2.5f,
				0.0f,
				(m_fPrimaryFire ? 128.0f : flDamage) / 255.0f,
				0,
				0,
				0,
				(m_fPrimaryFire ? 255 : 255) / 255.0f,
				(m_fPrimaryFire ? 128 : 255) / 255.0f,
				(m_fPrimaryFire ? 0 : 255) / 255.0f
			);
		}
		else
		{
			gEngfuncs.pEfxAPI->R_BeamPoints( vecSrc,
				tr.endpos,
				m_iBeam,
				0.1f,
				m_fPrimaryFire ? 1.0f : 2.5f,
				0.0f,
				(m_fPrimaryFire ? 128.0f : flDamage) / 255.0f,
				0,
				0,
				0,
				(m_fPrimaryFire ? 255 : 255) / 255.0f,
				(m_fPrimaryFire ? 128 : 255) / 255.0f,
				(m_fPrimaryFire ? 0 : 255) / 255.0f
			);
		}

		pEntity = gEngfuncs.pEventAPI->EV_GetPhysent( tr.ent );
		if( pEntity == NULL )
			break;

		if( pEntity->solid == SOLID_BSP )
		{
			float n;

			//pentIgnore = NULL;

			n = -DotProduct( tr.plane.normal, forward );

			if( n < 0.5f ) // 60 degrees	
			{
				// ALERT( at_console, "reflect %f\n", n );
				// reflect
				vec3_t r;

				VectorMA( forward, 2.0f * n, tr.plane.normal, r );

				flMaxFrac = flMaxFrac - tr.fraction;

				VectorCopy( r, forward );

				VectorMA( tr.endpos, 8.0, forward, vecSrc );
				VectorMA( vecSrc, 8192.0, forward, vecDest );

				gEngfuncs.pEfxAPI->R_TempSprite( tr.endpos, vec3_origin, 0.2, m_iGlow, kRenderGlow, kRenderFxNoDissipation, flDamage * n / 255.0f, flDamage * n * 0.5f * 0.1f, FTENT_FADEOUT );

				vec3_t fwd;
				VectorAdd( tr.endpos, tr.plane.normal, fwd );

				gEngfuncs.pEfxAPI->R_Sprite_Trail( TE_SPRITETRAIL, tr.endpos, fwd, m_iBalls, 3, 0.1, gEngfuncs.pfnRandomFloat( 10.0f, 20.0f ) / 100.0f, 100,
									255, 100 );

				// lose energy
				if( n == 0.0f )
				{
					n = 0.1f;
				}

				flDamage = flDamage * ( 1 - n );
			}
			else
			{
				// tunnel
				EV_HLDM_DecalGunshot( &tr, BULLET_MONSTER_12MM );

				gEngfuncs.pEfxAPI->R_TempSprite( tr.endpos, vec3_origin, 1.0, m_iGlow, kRenderGlow, kRenderFxNoDissipation, flDamage / 255.0f, 6.0f, FTENT_FADEOUT );

				// limit it to one hole punch
				if( fHasPunched )
				{
					break;
				}
				fHasPunched = 1;
				
				// try punching through wall if secondary attack (primary is incapable of breaking through)
				if( !m_fPrimaryFire )
				{
					vec3_t start;

					VectorMA( tr.endpos, 8.0, forward, start );

					// Store off the old count
					gEngfuncs.pEventAPI->EV_PushPMStates();

					// Now add in all of the players.
					gEngfuncs.pEventAPI->EV_SetSolidPlayers ( idx - 1 );

					gEngfuncs.pEventAPI->EV_SetTraceHull( 2 );
					gEngfuncs.pEventAPI->EV_PlayerTrace( start, vecDest, PM_NORMAL, -1, &beam_tr );

					if( !beam_tr.allsolid )
					{
						vec3_t delta;

						// trace backwards to find exit point
						gEngfuncs.pEventAPI->EV_PlayerTrace( beam_tr.endpos, tr.endpos, PM_NORMAL, -1, &beam_tr );

						VectorSubtract( beam_tr.endpos, tr.endpos, delta );

						n = Length( delta );

						if( n < flDamage )
						{
							if( n == 0 )
								n = 1;
							flDamage -= n;

							// absorption balls
							{
								vec3_t fwd;
								VectorSubtract( tr.endpos, forward, fwd );
								gEngfuncs.pEfxAPI->R_Sprite_Trail( TE_SPRITETRAIL, tr.endpos, fwd, m_iBalls, 3, 0.1, gEngfuncs.pfnRandomFloat( 10.0f, 20.0f ) / 100.0f, 100,
									255, 100 );
							}

	//////////////////////////////////// WHAT TO DO HERE
							// CSoundEnt::InsertSound( bits_SOUND_COMBAT, pev->origin, NORMAL_EXPLOSION_VOLUME, 3.0 );

							EV_HLDM_DecalGunshot( &beam_tr, BULLET_MONSTER_12MM );

							gEngfuncs.pEfxAPI->R_TempSprite( beam_tr.endpos, vec3_origin, 0.1, m_iGlow, kRenderGlow, kRenderFxNoDissipation, flDamage / 255.0f, 6.0f, FTENT_FADEOUT );

							// balls
							{
								vec3_t fwd;
								VectorSubtract( beam_tr.endpos, forward, fwd );
								gEngfuncs.pEfxAPI->R_Sprite_Trail( TE_SPRITETRAIL, beam_tr.endpos, fwd, m_iBalls, (int)( flDamage * 0.3f ), 0.1, gEngfuncs.pfnRandomFloat( 10.0f, 20.0f ) / 100.0f, 200,
									255, 40 );
							}

							VectorAdd( beam_tr.endpos, forward, vecSrc );
						}
					}
					else
					{
						flDamage = 0;
					}

					gEngfuncs.pEventAPI->EV_PopPMStates();
				}
				else
				{
					if( m_fPrimaryFire )
					{
						// slug doesn't punch through ever with primary 
						// fire, so leave a little glowy bit and make some balls
						gEngfuncs.pEfxAPI->R_TempSprite( tr.endpos, vec3_origin, 0.2, m_iGlow, kRenderGlow, kRenderFxNoDissipation, 200.0f / 255.0f, 0.3, FTENT_FADEOUT );
						{
							vec3_t fwd;
							VectorAdd( tr.endpos, tr.plane.normal, fwd );
							gEngfuncs.pEfxAPI->R_Sprite_Trail( TE_SPRITETRAIL, tr.endpos, fwd, m_iBalls, 8, 0.6, gEngfuncs.pfnRandomFloat( 10.0f, 20.0f ) / 100.0f, 100,
								255, 200 );
						}
					}

					flDamage = 0;
				}
			}
		}
		else
		{
			VectorAdd( tr.endpos, forward, vecSrc );
		}
	}
}
//======================
//	   GAUSS END 
//======================

void EV_TrainPitchAdjust( event_args_t *args )
{
	int idx;
	vec3_t origin;

	unsigned short us_params;
	int noise;
	float m_flVolume;
	int pitch;
	int stop;

	const char *pszSound;

	idx = args->entindex;

	VectorCopy( args->origin, origin );

	us_params = (unsigned short)args->iparam1;
	stop = args->bparam1;

	m_flVolume = (float)( us_params & 0x003f ) / 40.0f;
	noise = (int)( ( ( us_params ) >> 12 ) & 0x0007 );
	pitch = (int)( 10.0f * (float)( ( us_params >> 6 ) & 0x003f ) );

	switch( noise )
	{
	case 1:
		pszSound = "plats/ttrain1.wav";
		break;
	case 2:
		pszSound = "plats/ttrain2.wav";
		break;
	case 3:
		pszSound = "plats/ttrain3.wav";
		break; 
	case 4:
		pszSound = "plats/ttrain4.wav";
		break;
	case 5:
		pszSound = "plats/ttrain6.wav";
		break;
	case 6:
		pszSound = "plats/ttrain7.wav";
		break;
	default:
		// no sound
		return;
	}

	if( stop )
	{
		gEngfuncs.pEventAPI->EV_StopSound( idx, CHAN_STATIC, pszSound );
	}
	else
	{
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_STATIC, pszSound, m_flVolume, ATTN_NORM, SND_CHANGE_PITCH, pitch );
	}
}

void EV_VehiclePitchAdjust( event_args_t *args )
{
	int idx;
	vec3_t origin;

	unsigned short us_params;
	int noise;
	float m_flVolume;
	int pitch;
	int stop;

	const char *pszSound;

	idx = args->entindex;

	VectorCopy( args->origin, origin );

	us_params = (unsigned short)args->iparam1;
	stop = args->bparam1;

	m_flVolume = (float)( us_params & 0x003f ) / 40.0f;
	noise = (int)( ( ( us_params ) >> 12 ) & 0x0007 );
	pitch = (int)( 10.0f * (float)( ( us_params >> 6 ) & 0x003f ) );

	switch( noise )
	{
	case 1:
		pszSound = "plats/vehicle1.wav";
		break;
	case 2:
		pszSound = "plats/vehicle2.wav";
		break;
	case 3:
		pszSound = "plats/vehicle3.wav";
		break;
	case 4:
		pszSound = "plats/vehicle4.wav";
		break;
	case 5:
		pszSound = "plats/vehicle6.wav";
		break;
	case 6:
		pszSound = "plats/vehicle7.wav";
		break;
	default:
		// no sound
		return;
	}

	if( stop )
	{
		gEngfuncs.pEventAPI->EV_StopSound( idx, CHAN_STATIC, pszSound );
	}
	else
	{
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_STATIC, pszSound, m_flVolume, ATTN_NORM, SND_CHANGE_PITCH, pitch );
	}
}

int EV_TFC_IsAllyTeam( int iTeam1, int iTeam2 )
{
	return 0;
}

//======================
//	    AP9 START
//======================
enum ap9_e
{
	AP9_IDLE = 0,
	AP9_RELOAD,
	AP9_DRAW,
	AP9_SHOOT1,
	AP9_SHOOT2,
	AP9_SHOOT3
};

void EV_FireAP9( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell;
	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;
	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex( "models/shell.mdl" );// brass shell

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( AP9_SHOOT1 + gEngfuncs.pfnRandomLong( 0, 2 ), 0 );
		V_ApplyWeaponRecoilKick( WEAPON_AP9, 1.0f, args->iparam2 );
	}

	EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 27, -10, 11 );

	EV_EjectBrass( ShellOrigin, ShellVelocity, angles[YAW], shell, TE_BOUNCE_SHELL );

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/ap9_fire.wav", 1, ATTN_NORM, 0, 94 + gEngfuncs.pfnRandomLong( 0, 0xf ) );

	EV_GetGunPosition( args, vecSrc, origin );
	VectorCopy( forward, vecAiming );

	if( gEngfuncs.GetMaxClients() > 1 )
	{
		EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_9MM, args->fparam1, args->fparam1 );
	}
	else
	{
		EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_MP5, args->fparam1, args->fparam1 );
	}

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_AP9, args->fparam1, args->fparam2 );
}
//======================
//	    AP9 END
//======================

//======================
//	    TAURUS START
//======================
enum taurus_e
{
	TAURUS_IDLE1 = 0,
	TAURUS_IDLE2,
	TAURUS_IDLE3,
	TAURUS_SHOOT,
	TAURUS_SHOOT2,
	TAURUS_SHOOT3,
	TAURUS_SHOOT_EMPTY,
	TAURUS_RELOAD,
	TAURUS_RELOAD2,
	TAURUS_DRAW,
	TAURUS_DRAW2
};

void EV_FireTaurus( event_args_t *args )
{
	int idx, empty;

	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;

	idx = args->entindex;
	empty = args->bparam1;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );

	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	if( EV_IsLocal( idx ) )
	{
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( empty ? TAURUS_SHOOT_EMPTY : ( TAURUS_SHOOT + gEngfuncs.pfnRandomLong( 0, 2 ) ), 0 );
		V_ApplyWeaponRecoilKick( WEAPON_TAURUS, 1.0f, args->iparam2 );
	}

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/tau_fire.wav", gEngfuncs.pfnRandomFloat(0.92, 1.0), ATTN_NORM, 0, 98 + gEngfuncs.pfnRandomLong( 0, 3 ) );

	EV_GetGunPosition( args, vecSrc, origin );

	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_9MM, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_TAURUS, args->fparam1, args->fparam2 );
}
//======================
//	    TAURUS END
//======================

//======================
//	   SNIPER START
//======================
enum sniper_e
{
	SNIPER_IDLE = 0,
	SNIPER_RELOAD,
	SNIPER_DRAW,
	SNIPER_SHOOT1
};

void EV_FireSniper( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;
	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );
	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();

		gEngfuncs.pEventAPI->EV_WeaponAnimation( SNIPER_SHOOT1, 0 );
		V_ApplyWeaponRecoilKick( WEAPON_SNIPER, 1.0f, args->iparam2 );
	}

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/sniper.wav", gEngfuncs.pfnRandomFloat( 0.8, 0.9 ), ATTN_NORM, 0, PITCH_NORM );

	EV_GetGunPosition( args, vecSrc, origin );

	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_357, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_SNIPER, args->fparam1, args->fparam2 );
}
//======================
//	SNIPER END
//======================

//======================
//	TFCSNIPER START
//======================
enum tfcsniper_e
{
	TFCSNIPER_IDLE = 0,
	TFCSNIPER_AIM,
	TFCSNIPER_FIRE,
	TFCSNIPER_DRAW,
	TFCSNIPER_HOLSTER,
	TFCSNIPER_AUTOIDLE,
	TFCSNIPER_AUTOFIRE,
	TFCSNIPER_AUTODRAW,
	TFCSNIPER_AUTOHOLSTER
};

void EV_FireSniper2( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;
	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );
	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();

		gEngfuncs.pEventAPI->EV_WeaponAnimation( 1, 0 ); // 1 is shoot1
		V_ApplyWeaponRecoilKick( WEAPON_TFCSNIPER, 1.0f, args->iparam2 );
	}

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/mosin-1.wav", gEngfuncs.pfnRandomFloat( 0.8f, 0.9f ), ATTN_NORM, 0, PITCH_NORM );

	EV_GetGunPosition( args, vecSrc, origin );

	VectorCopy( forward, vecAiming );

	EV_HLDM_FireBullets( idx, forward, right, up, 1, vecSrc, vecAiming, 8192, BULLET_PLAYER_357, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_TFCSNIPER, args->fparam1, args->fparam2 );
}

//======================
//	    EINAR1 END
//======================

//======================
//	 CHAINGUN START
//======================
enum chaingun_e
{
	CHAINGUN_IDLE = 0,
	CHAINGUN_IDLE2,
	CHAINGUN_SPINUP,
	CHAINGUN_SPINDOWN,
	CHAINGUN_FIRE,
	CHAINGUN_DRAW,
	CHAINGUN_HOLSTER
};

void EV_FireChaingun1( event_args_t *args )
{
	int idx, spinup;
	vec3_t origin;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	spinup = args->bparam1;

	if( spinup )
	{
		if( EV_IsLocal( idx ) )
			gEngfuncs.pEventAPI->EV_WeaponAnimation( CHAINGUN_SPINUP, 0 );
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/asscan1.wav", 1, ATTN_NORM, 0, PITCH_NORM );
	}
	else
	{
		gEngfuncs.pEventAPI->EV_KillEvents( idx, "events/chaingun2.sc" );
		gEngfuncs.pEventAPI->EV_StopSound( idx, CHAN_WEAPON, "weapons/asscan2.wav" );

		if( EV_IsLocal( idx ) )
			gEngfuncs.pEventAPI->EV_WeaponAnimation( CHAINGUN_SPINDOWN, 0 );
		gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/asscan3.wav", 1, ATTN_NORM, 0, PITCH_NORM );
	}
}

unsigned int g_iEjectBrass;

void EV_FireChaingun2( event_args_t *args )
{
	int idx;
	vec3_t origin;
	vec3_t angles;
	vec3_t velocity;

	vec3_t ShellVelocity;
	vec3_t ShellOrigin;
	int shell, iClipNotEmpty;
	int iBulletsCount;
	vec3_t vecSrc, vecAiming;
	vec3_t up, right, forward;

	idx = args->entindex;
	VectorCopy( args->origin, origin );
	VectorCopy( args->angles, angles );
	VectorCopy( args->velocity, velocity );
	iClipNotEmpty = args->bparam1;         
	EV_ApplyLocalRecoilToFireAngles( idx, angles );
	AngleVectors( angles, forward, right, up );

	shell = gEngfuncs.pEventAPI->EV_FindModelIndex( "models/shell.mdl" );// brass shell

	if( EV_IsLocal( idx ) )
	{
		// Add muzzle flash to current weapon model
		EV_MuzzleFlash();
		gEngfuncs.pEventAPI->EV_WeaponAnimation( CHAINGUN_FIRE, 0 );
		V_ApplyWeaponRecoilKick( WEAPON_CHAINGUN, 1.0f, args->iparam2 );
	}

	if( ( g_iEjectBrass++ ) % 2 )
	{
		EV_GetDefaultShellInfo( args, origin, velocity, ShellVelocity, ShellOrigin, forward, right, up, 20, -10, 5 );
		EV_EjectBrass( ShellOrigin, ShellVelocity, angles[YAW], shell, TE_BOUNCE_SHELL );
	}

	gEngfuncs.pEventAPI->EV_PlaySound( idx, origin, CHAN_WEAPON, "weapons/asscan2.wav", 1, ATTN_NORM, 0, 94 + gEngfuncs.pfnRandomLong( 0, 0xf ) );

	EV_GetGunPosition( args, vecSrc, origin );
	VectorCopy( forward, vecAiming );

	iBulletsCount = args->iparam1 > 0 ? args->iparam1 : ( iClipNotEmpty ? 4 : 2 );
	EV_HLDM_FireBullets( idx, forward, right, up, iBulletsCount, vecSrc, vecAiming, 8192, BULLET_PLAYER_MP5, args->fparam1, args->fparam1 );

	if( EV_IsLocal( idx ) )
		gHUD.m_Ammo.NotifyWeaponFired( WEAPON_CHAINGUN, args->fparam1, args->fparam2 );
}
//======================
//	 CHAINGUN END
//======================
