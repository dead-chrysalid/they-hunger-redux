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
#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif

//
// hud.cpp
//
// implementation of CHud class
//

#include "hud.h"
#include "hud_asset_manifest.h"
#include "cl_util.h"
#include <string.h>
#include <stdio.h>
#include "parsemsg.h"
#if USE_VGUI
#include "vgui_int.h"
#include "vgui_TeamFortressViewport.h"
#endif

#include "demo.h"
#include "demo_api.h"

hud_player_info_t	 g_PlayerInfoList[MAX_PLAYERS+1];	   // player info from the engine
extra_player_info_t  g_PlayerExtraInfo[MAX_PLAYERS+1];   // additional player info sent directly to the client dll
team_info_t		g_TeamInfo[MAX_TEAMS + 1];
int		g_IsSpectator[MAX_PLAYERS+1];
int g_iPlayerClass;
int g_iTeamNumber;
int g_iUser1 = 0;
int g_iUser2 = 0;
int g_iUser3 = 0;

#if USE_VGUI
#include "vgui_ScorePanel.h"

class CHLVoiceStatusHelper : public IVoiceStatusHelper
{
public:
	virtual void GetPlayerTextColor(int entindex, int color[3])
	{
		color[0] = color[1] = color[2] = 255;

		if( entindex >= 0 && entindex < sizeof(g_PlayerExtraInfo)/sizeof(g_PlayerExtraInfo[0]) )
		{
			int iTeam = g_PlayerExtraInfo[entindex].teamnumber;

			if ( iTeam < 0 )
			{
				iTeam = 0;
			}

			iTeam = iTeam % iNumberOfTeamColors;

			color[0] = iTeamColors[iTeam][0];
			color[1] = iTeamColors[iTeam][1];
			color[2] = iTeamColors[iTeam][2];
		}
	}

	virtual void UpdateCursorState()
	{
		gViewPort->UpdateCursorState();
	}

	virtual int	GetAckIconHeight()
	{
		return ScreenHeight - gHUD.m_iFontHeight*3 - 6;
	}

	virtual bool			CanShowSpeakerLabels()
	{
		if( gViewPort && gViewPort->m_pScoreBoard )
			return !gViewPort->m_pScoreBoard->isVisible();
		else
			return false;
	}
};
static CHLVoiceStatusHelper g_VoiceStatusHelper;
#endif

cvar_t *hud_textmode;
float g_hud_text_color[3];

extern client_sprite_t *GetSpriteList( client_sprite_t *pList, const char *psz, int iRes, int iCount );

extern cvar_t *sensitivity;
cvar_t *cl_lw = NULL;
cvar_t *cl_viewbob = NULL;

void ShutdownInput( void );

namespace
{
struct LoadedHudSprite
{
	HSPRITE sprite;
	wrect_t rect;
	wrect_t logicalRect;
	int preserveColor;
	char name[MAX_SPRITE_NAME_LENGTH];
};

bool HasLoadedHudSprite( const LoadedHudSprite *sprites, int count, const char *name )
{
	if( !name || !name[0] )
	{
		return false;
	}

	for( int i = 0; i < count; ++i )
	{
		if( !stricmp( sprites[i].name, name ) )
		{
			return true;
		}
	}

	return false;
}

void AppendLoadedHudSprite( LoadedHudSprite *sprites, int maxCount, int& count, const char *name, HSPRITE sprite, const wrect_t& rect, const wrect_t& logicalRect, int preserveColor )
{
	if( !sprites || maxCount <= 0 || !name || !name[0] || !sprite || count >= maxCount || HasLoadedHudSprite( sprites, count, name ) )
	{
		return;
	}

	sprites[count].sprite = sprite;
	sprites[count].rect = rect;
	sprites[count].logicalRect = logicalRect;
	sprites[count].preserveColor = preserveColor;
	memset( sprites[count].name, 0, sizeof( sprites[count].name ) );
	strlcpy( sprites[count].name, name, sizeof( sprites[count].name ) );
	count++;
}

void AppendManifestHudSprites( LoadedHudSprite *sprites, int maxCount, int& count, const HudAssetEntry *entries, int entryCount )
{
	if( !entries || entryCount <= 0 )
	{
		return;
	}

	for( int i = 0; i < entryCount; ++i )
	{
		HSPRITE sprite = 0;
		wrect_t rect;
		wrect_t logicalRect;
		memset( &rect, 0, sizeof( rect ) );
		memset( &logicalRect, 0, sizeof( logicalRect ) );

		if( !Hud_LoadManifestSpriteById( entries, entryCount, entries[i].id, &sprite, &rect ) )
		{
			continue;
		}

		logicalRect.left = 0;
		logicalRect.top = 0;
		logicalRect.right = entries[i].logicalWidth > 0 ? entries[i].logicalWidth : ( rect.right - rect.left );
		logicalRect.bottom = entries[i].logicalHeight > 0 ? entries[i].logicalHeight : ( rect.bottom - rect.top );

		AppendLoadedHudSprite( sprites, maxCount, count, entries[i].id, sprite, rect, logicalRect, entries[i].preserveColor );
	}
}

client_sprite_t *FindBestLegacyHudSprite( client_sprite_t *legacyList, int legacyCount, const char *name, int preferredRes )
{
	if( !legacyList || legacyCount <= 0 || !name || !name[0] )
	{
		return NULL;
	}

	client_sprite_t *best = NULL;

	for( int i = 0; i < legacyCount; ++i )
	{
		client_sprite_t *candidate = &legacyList[i];
		if( stricmp( candidate->szName, name ) )
		{
			continue;
		}

		if( candidate->iRes == preferredRes )
		{
			return candidate;
		}

		if( !best || candidate->iRes > best->iRes )
		{
			best = candidate;
		}
	}

	return best;
}

void AppendLegacyHudSprites( LoadedHudSprite *sprites, int maxCount, int& count, client_sprite_t *legacyList, int legacyCount, int legacyRes )
{
	if( !legacyList || legacyCount <= 0 )
	{
		return;
	}

	for( int i = 0; i < legacyCount; ++i )
	{
		client_sprite_t& sprite = legacyList[i];

		if( HasLoadedHudSprite( sprites, count, sprite.szName ) )
		{
			continue;
		}

		client_sprite_t *selected = FindBestLegacyHudSprite( legacyList, legacyCount, sprite.szName, legacyRes );
		if( !selected )
		{
			continue;
		}

		char spritePath[256];
		sprintf( spritePath, "sprites/%s.spr", selected->szSprite );

		HSPRITE handle = SPR_Load( spritePath );
		if( !handle )
		{
			gEngfuncs.Con_Printf( "HUD asset fallback: failed to load legacy sprite %s from %s\n", selected->szName, spritePath );
			continue;
		}

		wrect_t logicalRect;
		logicalRect.left = 0;
		logicalRect.top = 0;
		logicalRect.right = selected->rc.right - selected->rc.left;
		logicalRect.bottom = selected->rc.bottom - selected->rc.top;

		AppendLoadedHudSprite( sprites, maxCount, count, selected->szName, handle, selected->rc, logicalRect, 0 );
	}
}
}

//DECLARE_MESSAGE( m_Logo, Logo )
int __MsgFunc_Logo( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_Logo( pszName, iSize, pbuf );
}

//DECLARE_MESSAGE( m_Logo, Logo )
int __MsgFunc_ResetHUD( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_ResetHUD( pszName, iSize, pbuf );
}

int __MsgFunc_InitHUD( const char *pszName, int iSize, void *pbuf )
{
	gHUD.MsgFunc_InitHUD( pszName, iSize, pbuf );
	return 1;
}

int __MsgFunc_ViewMode( const char *pszName, int iSize, void *pbuf )
{
	gHUD.MsgFunc_ViewMode( pszName, iSize, pbuf );
	return 1;
}

int __MsgFunc_SetFOV( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_SetFOV( pszName, iSize, pbuf );
}

int __MsgFunc_Concuss( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_Concuss( pszName, iSize, pbuf );
}

int __MsgFunc_HitMarker( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_HitMarker( pszName, iSize, pbuf );
}

int __MsgFunc_ScreenOverlay( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_ScreenOverlay( pszName, iSize, pbuf );
}

int __MsgFunc_MeleeFX( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_MeleeFX( pszName, iSize, pbuf );
}

int __MsgFunc_KillEffect( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_KillEffect( pszName, iSize, pbuf );
}

int __MsgFunc_GameMode( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_GameMode( pszName, iSize, pbuf );
}

void __CmdFunc_KillEffectTest( void )
{
	gHUD.TriggerKillEffect();
}

// TFFree Command Menu
void __CmdFunc_OpenCommandMenu( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->ShowCommandMenu( gViewPort->m_StandardMenu );
	}
#endif
}

// TFC "special" command
void __CmdFunc_InputPlayerSpecial( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->InputPlayerSpecial();
	}
#endif
}

void __CmdFunc_CloseCommandMenu( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->InputSignalHideCommandMenu();
	}
#endif
}

void __CmdFunc_ForceCloseCommandMenu( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->HideCommandMenu();
	}
#endif
}

// TFFree Command Menu Message Handlers
int __MsgFunc_ValClass( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
			return gViewPort->MsgFunc_ValClass( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_TeamNames( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_TeamNames( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_Feign( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_Feign( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_Detpack( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_Detpack( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_VGUIMenu( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_VGUIMenu( pszName, iSize, pbuf );
#endif
	return 0;
}

#if USE_VGUI && !USE_NOVGUI_MOTD
int __MsgFunc_MOTD(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_MOTD( pszName, iSize, pbuf );
	return 0;
}
#endif

int __MsgFunc_BuildSt( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_BuildSt( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_RandomPC( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_RandomPC( pszName, iSize, pbuf );
#endif
	return 0;
}
 
int __MsgFunc_ServerName( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_ServerName( pszName, iSize, pbuf );
#endif
	return 0;
}

#if USE_VGUI && !USE_NOVGUI_SCOREBOARD
int __MsgFunc_ScoreInfo(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_ScoreInfo( pszName, iSize, pbuf );
	return 0;
}

int __MsgFunc_TeamScore(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_TeamScore( pszName, iSize, pbuf );
	return 0;
}

int __MsgFunc_TeamInfo(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_TeamInfo( pszName, iSize, pbuf );
	return 0;
}
#endif

int __MsgFunc_Spectator( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_Spectator( pszName, iSize, pbuf );
#endif
	return 0;
}

#if USE_VGUI
int __MsgFunc_SpecFade(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_SpecFade( pszName, iSize, pbuf );
	return 0;
}

int __MsgFunc_ResetFade(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_ResetFade( pszName, iSize, pbuf );
	return 0;

}
#endif

int __MsgFunc_AllowSpec( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_AllowSpec( pszName, iSize, pbuf );
#endif
	return 0;
}
 
// This is called every time the DLL is loaded
void CHud::Init( void )
{
	HOOK_MESSAGE( Logo );
	HOOK_MESSAGE( ResetHUD );
	HOOK_MESSAGE( GameMode );
	HOOK_MESSAGE( InitHUD );
	HOOK_MESSAGE( ViewMode );
	HOOK_MESSAGE( SetFOV );
	HOOK_MESSAGE( Concuss );
	HOOK_MESSAGE( HitMarker );
	HOOK_MESSAGE( ScreenOverlay );
	HOOK_MESSAGE( MeleeFX );
	HOOK_MESSAGE( KillEffect );

	// TFFree CommandMenu
	HOOK_COMMAND( "+commandmenu", OpenCommandMenu );
	HOOK_COMMAND( "-commandmenu", CloseCommandMenu );
	HOOK_COMMAND( "ForceCloseCommandMenu", ForceCloseCommandMenu );
	HOOK_COMMAND( "special", InputPlayerSpecial );
	HOOK_COMMAND( "killfx_test", KillEffectTest );

	HOOK_MESSAGE( ValClass );
	HOOK_MESSAGE( TeamNames );
	HOOK_MESSAGE( Feign );
	HOOK_MESSAGE( Detpack );
	HOOK_MESSAGE( BuildSt );
	HOOK_MESSAGE( RandomPC );
	HOOK_MESSAGE( ServerName );

#if USE_VGUI && !USE_NOVGUI_MOTD
	HOOK_MESSAGE( MOTD );
#endif

#if USE_VGUI && !USE_NOVGUI_SCOREBOARD
	HOOK_MESSAGE( ScoreInfo );
	HOOK_MESSAGE( TeamScore );
	HOOK_MESSAGE( TeamInfo );
#endif

	HOOK_MESSAGE( Spectator );
	HOOK_MESSAGE( AllowSpec );

#if USE_VGUI
	HOOK_MESSAGE( SpecFade );
	HOOK_MESSAGE( ResetFade );
#endif

	// VGUI Menus
	HOOK_MESSAGE( VGUIMenu );

	CVAR_CREATE( "hud_classautokill", "1", FCVAR_ARCHIVE | FCVAR_USERINFO );		// controls whether or not to suicide immediately on TF class switch
	CVAR_CREATE( "hud_takesshots", "0", FCVAR_ARCHIVE );		// controls whether or not to automatically take screenshots at the end of a round
	hud_textmode = CVAR_CREATE ( "hud_textmode", "0", FCVAR_ARCHIVE );

	m_iLogo = 0;
	m_iFOV = 0;

	CVAR_CREATE( "zoom_sensitivity_ratio", "1.2", FCVAR_ARCHIVE );
	CVAR_CREATE( "cl_autowepswitch", "1", FCVAR_ARCHIVE | FCVAR_USERINFO );
	default_fov = CVAR_CREATE( "default_fov", "90", FCVAR_ARCHIVE );
	m_pCvarStealMouse = CVAR_CREATE( "hud_capturemouse", "1", FCVAR_ARCHIVE );
	m_pCvarDraw = CVAR_CREATE( "hud_draw", "1", FCVAR_ARCHIVE );
	m_pAllowHD = CVAR_CREATE ( "hud_allow_hd", "1", FCVAR_ARCHIVE );
	m_pCvarHitMarker = CVAR_CREATE( "hit_markers", "1", FCVAR_ARCHIVE );
	m_pCvarHitMarkerSimple = CVAR_CREATE( "hit_markers_simple", "0", FCVAR_ARCHIVE );
	m_pCvarHitMarkerSimpleLength = CVAR_CREATE( "hit_markers_simple_length", "14", FCVAR_ARCHIVE );
	m_pCvarHitMarkerSize = CVAR_CREATE( "hit_markers_size", "14", FCVAR_ARCHIVE );
	m_pCvarHitMarkerGap = CVAR_CREATE( "hit_markers_gap", "7", FCVAR_ARCHIVE );
	m_pCvarHitMarkerOpacity = CVAR_CREATE( "hit_markers_opacity", "1.0", FCVAR_ARCHIVE );
	m_pCvarHitMarkerStartScale = CVAR_CREATE( "hit_markers_start_scale", "0.8", FCVAR_ARCHIVE );
	m_pCvarHitMarkerPeakScale = CVAR_CREATE( "hit_markers_peak_scale", "1.0", FCVAR_ARCHIVE );
	m_pCvarHitMarkerEndScale = CVAR_CREATE( "hit_markers_end_scale", "0.7", FCVAR_ARCHIVE );
	m_pCvarHitMarkerFadeInTime = CVAR_CREATE( "hit_markers_fade_in_time", "0.025", FCVAR_ARCHIVE );
	m_pCvarHitMarkerPopTime = CVAR_CREATE( "hit_markers_pop_time", "0.05", FCVAR_ARCHIVE );
	m_pCvarHitMarkerFadeOutTime = CVAR_CREATE( "hit_markers_fade_out_time", "0.28", FCVAR_ARCHIVE );
	m_pCvarHitLogs = CVAR_CREATE( "hit_logs", "0", FCVAR_ARCHIVE );
	m_pCvarKillFxEnable = CVAR_CREATE( "killfx_enable", "1", FCVAR_ARCHIVE );
	m_pCvarKillFxSound = CVAR_CREATE( "killfx_sound", "1", FCVAR_ARCHIVE );
	m_pCvarKillFxSoundVolume = CVAR_CREATE( "killfx_sound_volume", "1.0", FCVAR_ARCHIVE );
	m_pCvarKillFxSoundBoost = CVAR_CREATE( "killfx_sound_boost", "3.2", FCVAR_ARCHIVE );
	m_pCvarKillFxSoundDelay = CVAR_CREATE( "killfx_sound_delay", "0.05", FCVAR_ARCHIVE );
	m_pCvarKillFxVignette = CVAR_CREATE( "killfx_vignette", "1", FCVAR_ARCHIVE );
	m_pCvarKillFxVignetteAlpha = CVAR_CREATE( "killfx_vignette_alpha", "52", FCVAR_ARCHIVE );
	m_pCvarKillFxVignetteSize = CVAR_CREATE( "killfx_vignette_size", "0.18", FCVAR_ARCHIVE );
	m_pCvarKillFxFadeInTime = CVAR_CREATE( "killfx_fade_in_time", "0.025", FCVAR_ARCHIVE );
	m_pCvarKillFxHoldTime = CVAR_CREATE( "killfx_hold_time", "0.04", FCVAR_ARCHIVE );
	m_pCvarKillFxFadeOutTime = CVAR_CREATE( "killfx_fade_out_time", "0.32", FCVAR_ARCHIVE );
	m_pCvarKillFxDistortion = CVAR_CREATE( "killfx_distortion", "1", FCVAR_ARCHIVE );
	cl_lw = gEngfuncs.pfnGetCvarPointer( "cl_lw" );
	cl_viewbob = CVAR_CREATE( "cl_viewbob", "1", FCVAR_ARCHIVE );

	m_pSpriteList = NULL;

	// Clear any old HUD list
	if( m_pHudList )
	{
		HUDLIST *pList;
		while ( m_pHudList )
		{
			pList = m_pHudList;
			m_pHudList = m_pHudList->pNext;
			free( pList );
		}
		m_pHudList = NULL;
	}

	// In case we get messages before the first update -- time will be valid
	m_flTime = 1.0;

	m_Ammo.Init();
	m_Health.Init();
	m_SayText.Init();
	m_Spectator.Init();
	m_Geiger.Init();
	m_Train.Init();
	m_Battery.Init();
	m_Flash.Init();
	m_Message.Init();
	m_StatusBar.Init();
	m_DeathNotice.Init();
	m_AmmoSecondary.Init();
	m_TextMessage.Init();
	m_StatusIcons.Init();
	m_ScreenOverlays.Init();
#if USE_VGUI
	GetClientVoiceMgr()->Init(&g_VoiceStatusHelper, (vgui::Panel**)&gViewPort);
#endif

#if !USE_VGUI || USE_NOVGUI_MOTD
	m_MOTD.Init();
#endif
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
	m_Scoreboard.Init();
#endif

	m_Menu.Init();

	MsgFunc_ResetHUD( 0, 0, NULL );
	ClientCmd( "richpresence_gamemode\n" );
	ClientCmd( "richpresence_update\n" );
}

// CHud destructor
// cleans up memory allocated for m_rg* arrays
CHud::~CHud()
{
	delete[] m_rghSprites;
	delete[] m_rgrcRects;
	delete[] m_rgrcLogicalRects;
	delete[] m_rgiSpritePreserveColor;
	delete[] m_rgszSpriteNames;

	if( m_pHudList )
	{
		HUDLIST *pList;
		while( m_pHudList )
		{
			pList = m_pHudList;
			m_pHudList = m_pHudList->pNext;
			free( pList );
		}
		m_pHudList = NULL;
	}
}

// GetSpriteIndex()
// searches through the sprite list loaded from hud.txt for a name matching SpriteName
// returns an index into the gHUD.m_rghSprites[] array
// returns 0 if sprite not found
int CHud::GetSpriteIndex( const char *SpriteName )
{
	// look through the loaded sprite name list for SpriteName
	for( int i = 0; i < m_iSpriteCount; i++ )
	{
		if( strncmp( SpriteName, m_rgszSpriteNames + ( i * MAX_SPRITE_NAME_LENGTH), MAX_SPRITE_NAME_LENGTH ) == 0 )
			return i;
	}

	return -1; // invalid sprite
}

void CHud::VidInit( void )
{
	m_scrinfo.iSize = sizeof(m_scrinfo);
	GetScreenInfo( &m_scrinfo );

	// ----------
	// Load Sprites
	// ---------
	//m_hsprFont = LoadSprite("sprites/%d_font.spr");

	m_hsprLogo = 0;	
	m_hsprCursor = 0;
	m_flHitMarkerTime = -1.0f;
	m_flHitMarkerAlpha = 0.0f;
	m_flKillEffectTime = -1.0f;
	m_flKillEffectSoundTime = -1.0f;
	m_iLastHitGroup = 0;
	m_iLastHitHpPercent = 0;
	m_iLastHitFlags = 0;

	// Keep the legacy hud.txt list available as a temporary fallback while the
	// manifest-based asset library is being populated.
	m_iMaxRes = 640;
	client_sprite_t *pSpriteList = m_pSpriteList ? m_pSpriteList : SPR_GetList( "sprites/hud.txt", &m_iSpriteCountAllRes );
	if( pSpriteList )
	{
		for( int i = 0; i < m_iSpriteCountAllRes; i++ )
		{
			if( m_iMaxRes < pSpriteList[i].iRes )
				m_iMaxRes = pSpriteList[i].iRes;
		}
	}

	m_iRes = GetSpriteRes( ScreenWidth, ScreenHeight );
	m_pSpriteList = pSpriteList;

	HudAssetEntry *manifestEntries = NULL;
	const int manifestCount = Hud_LoadAssetManifestFile( "sprites/hud.json", &manifestEntries );

	const int maxLoadedSprites = Q_max( manifestCount, 0 ) + Q_max( m_iSpriteCountAllRes, 0 );
	LoadedHudSprite *loadedSprites = maxLoadedSprites > 0 ? new LoadedHudSprite[maxLoadedSprites] : NULL;
	int loadedSpriteCount = 0;

	AppendManifestHudSprites( loadedSprites, maxLoadedSprites, loadedSpriteCount, manifestEntries, manifestCount );
	AppendLegacyHudSprites( loadedSprites, maxLoadedSprites, loadedSpriteCount, m_pSpriteList, m_iSpriteCountAllRes, m_iRes );
	Hud_FreeAssetManifestEntries( manifestEntries );

	delete[] m_rghSprites;
	delete[] m_rgrcRects;
	delete[] m_rgrcLogicalRects;
	delete[] m_rgiSpritePreserveColor;
	delete[] m_rgszSpriteNames;

	m_iSpriteCount = loadedSpriteCount;

	if( m_iSpriteCount > 0 )
	{
		m_rghSprites = new HSPRITE[m_iSpriteCount];
		m_rgrcRects = new wrect_t[m_iSpriteCount];
		m_rgrcLogicalRects = new wrect_t[m_iSpriteCount];
		m_rgiSpritePreserveColor = new int[m_iSpriteCount];
		m_rgszSpriteNames = new char[m_iSpriteCount * MAX_SPRITE_NAME_LENGTH];

		for( int i = 0; i < m_iSpriteCount; ++i )
		{
			m_rghSprites[i] = loadedSprites[i].sprite;
			m_rgrcRects[i] = loadedSprites[i].rect;
			m_rgrcLogicalRects[i] = loadedSprites[i].logicalRect;
			m_rgiSpritePreserveColor[i] = loadedSprites[i].preserveColor;
			strlcpy( &m_rgszSpriteNames[i * MAX_SPRITE_NAME_LENGTH], loadedSprites[i].name, MAX_SPRITE_NAME_LENGTH );
		}
	}
	else
	{
		m_rghSprites = NULL;
		m_rgrcRects = NULL;
		m_rgrcLogicalRects = NULL;
		m_rgiSpritePreserveColor = NULL;
		m_rgszSpriteNames = NULL;
	}

	delete[] loadedSprites;

	// assumption: number_1, number_2, etc, are all listed and loaded sequentially
	m_HUD_number_0 = GetSpriteIndex( "number_0" );
	m_HUD_hitmarkers[0] = GetSpriteIndex( "hitmarker_1" );
	m_HUD_hitmarkers[1] = GetSpriteIndex( "hitmarker_2" );
	m_HUD_hitmarkers[2] = GetSpriteIndex( "hitmarker_3" );
	m_HUD_hitmarkers[3] = GetSpriteIndex( "hitmarker_4" );
	m_HUD_hitmarkerNeutral = GetSpriteIndex( "hitmarker_neutral" );

	if( m_HUD_number_0 == -1 )
	{
		const char *msg = "There is something wrong with your game data! Please, reinstall\n";

		if( HUD_MessageBox( msg ) )
		{
			gEngfuncs.pfnClientCmd( "quit\n" );
		}

		return;
	}

	m_iFontHeight = m_rgrcRects[m_HUD_number_0].bottom - m_rgrcRects[m_HUD_number_0].top;

	m_Ammo.VidInit();
	m_Health.VidInit();
	m_Spectator.VidInit();
	m_Geiger.VidInit();
	m_Train.VidInit();
	m_Battery.VidInit();
	m_Flash.VidInit();
	m_Message.VidInit();
	m_StatusBar.VidInit();
	m_DeathNotice.VidInit();
	m_SayText.VidInit();
	m_Menu.VidInit();
	m_AmmoSecondary.VidInit();
	m_TextMessage.VidInit();
	m_StatusIcons.VidInit();
	m_ScreenOverlays.VidInit();
#if USE_VGUI
	GetClientVoiceMgr()->VidInit();
#endif
#if !USE_VGUI || USE_NOVGUI_MOTD
	m_MOTD.VidInit();
#endif
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
	m_Scoreboard.VidInit();
#endif
}

int CHud::MsgFunc_Logo( const char *pszName,  int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	// update Train data
	m_iLogo = READ_BYTE();

	return 1;
}

float g_lastFOV = 0.0;

/*
============
COM_FileBase
============
*/
// Extracts the base name of a file (no path, no extension, assumes '/' as path separator)
void COM_FileBase ( const char *in, char *out )
{
	int len, start, end;

	len = strlen( in );

	// scan backward for '.'
	end = len - 1;
	while( end && in[end] != '.' && in[end] != '/' && in[end] != '\\' )
		end--;

	if( in[end] != '.' )		// no '.', copy to end
		end = len - 1;
	else 
		end--;					// Found ',', copy to left of '.'

	// Scan backward for '/'
	start = len - 1;
	while( start >= 0 && in[start] != '/' && in[start] != '\\' )
		start--;

	if( in[start] != '/' && in[start] != '\\' )
		start = 0;
	else 
		start++;

	// Length of new string
	len = end - start + 1;

	// Copy partial string
	strlcpy( out, &in[start], len + 1 );
}

/*
=================
HUD_IsGame

=================
*/
int HUD_IsGame( const char *game )
{
	const char *gamedir;
	char gd[1024];

	gamedir = gEngfuncs.pfnGetGameDirectory();
	if( gamedir && gamedir[0] )
	{
		COM_FileBase( gamedir, gd );
		if( !stricmp( gd, game ) )
			return 1;
	}
	return 0;
}

/*
=====================
HUD_GetFOV

Returns last FOV
=====================
*/
float HUD_GetFOV( void )
{
	if( gEngfuncs.pDemoAPI->IsRecording() )
	{
		// Write it
		int i = 0;
		unsigned char buf[100];

		// Active
		*(float *)&buf[i] = g_lastFOV;
		i += sizeof(float);

		Demo_WriteBuffer( TYPE_ZOOM, i, buf );
	}

	if( gEngfuncs.pDemoAPI->IsPlayingback() )
	{
		g_lastFOV = g_demozoom;
	}
	return g_lastFOV;
}

int CHud::MsgFunc_SetFOV( const char *pszName,  int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	int newfov = READ_BYTE();
	int def_fov = CVAR_GET_FLOAT( "default_fov" );

	g_lastFOV = newfov;

	if( newfov == 0 )
	{
		m_iFOV = def_fov;
	}
	else
	{
		m_iFOV = newfov;
	}

	// the clients fov is actually set in the client data update section of the hud

	// Set a new sensitivity
	if( m_iFOV == def_fov )
	{  
		// reset to saved sensitivity
		m_flMouseSensitivity = 0;
	}
	else
	{  
		// set a new sensitivity that is proportional to the change from the FOV default
		m_flMouseSensitivity = sensitivity->value * ((float)newfov / (float)def_fov) * CVAR_GET_FLOAT("zoom_sensitivity_ratio");
	}

	return 1;
}

void CHud::AddHudElem( CHudBase *phudelem )
{
	HUDLIST *pdl, *ptemp;

	//phudelem->Think();

	if( !phudelem )
		return;

	pdl = (HUDLIST *)malloc( sizeof(HUDLIST) );
	if( !pdl )
		return;

	memset( pdl, 0, sizeof(HUDLIST) );
	pdl->p = phudelem;

	if( !m_pHudList )
	{
		m_pHudList = pdl;
		return;
	}

	ptemp = m_pHudList;

	while( ptemp->pNext )
		ptemp = ptemp->pNext;

	ptemp->pNext = pdl;
}

float CHud::GetSensitivity( void )
{
	return m_flMouseSensitivity;
}

void CHud::GetAllPlayersInfo()
{
	for( int i = 1; i < MAX_PLAYERS; i++ )
	{
		GetPlayerInfo( i, &g_PlayerInfoList[i] );

		if( g_PlayerInfoList[i].thisplayer )
		{
#if USE_VGUI
			if(gViewPort)
				gViewPort->m_pScoreBoard->m_iPlayerNum = i;
#endif
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
			m_Scoreboard.m_iPlayerNum = i;  // !!!HACK: this should be initialized elsewhere... maybe gotten from the engine
#endif
		}
	}
}
