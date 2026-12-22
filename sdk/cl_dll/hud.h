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
//			
//  hud.h
//
// class CHud declaration
//
// CHud handles the message, calculation, and drawing the HUD
//
#pragma once
#if !defined(HUD_H)
#define HUD_H
#define RGB_YELLOWISH 0x00FFA000 //255,160,0
#define RGB_REDISH 0x00FF1010 //255,160,0
#define RGB_GREENISH 0x0000A000 //0,160,0

#include "wrect.h"
#include "cl_dll.h"
#include "ammo.h"
#include "cvardef.h"
#include "hud_effects_shared.h"
#include "../game_shared/pickup_fx_shared.h"

#define DHN_DRAWZERO 1
#define DHN_2DIGITS  2
#define DHN_3DIGITS  4
#define MIN_ALPHA	 200	

#define		HUDELEM_ACTIVE	1

typedef struct
{
	int x, y;
} POSITION;

enum 
{ 
	MAX_PLAYERS = 64,
	MAX_TEAMS = 64,
	MAX_TEAM_NAME = 16
};

typedef struct
{
	unsigned char r, g, b, a;
} RGBA;

typedef struct cvar_s cvar_t;

int HUD_IsGame( const char *game );

#define HUD_ACTIVE	1
#define HUD_INTERMISSION 2

#define MAX_PLAYER_NAME_LENGTH		32

#define	MAX_MOTD_LENGTH				1536

#define MAX_SERVERNAME_LENGTH	64
#define MAX_TEAMNAME_SIZE 32

//
//-----------------------------------------------------
//
class CHudBase
{
public:
	POSITION  m_pos;
	int   m_type;
	int	  m_iFlags; // active, moving, 
	virtual		~CHudBase() {}
	virtual int Init( void ) { return 0; }
	virtual int VidInit( void ) { return 0; }
	virtual int Draw( float flTime ) { return 0; }
	virtual void Think( void ) { return; }
	virtual void Reset( void ) { return; }
	virtual void InitHUDData( void ) {}		// called every time a server is connected to
};

struct HUDLIST
{
	CHudBase	*p;
	HUDLIST		*pNext;
};

//
//-----------------------------------------------------
#if USE_VGUI
#include "voice_status.h" // base voice handling class
#endif
#include "hud_spectator.h"

//
//-----------------------------------------------------
//
class CHudAmmo : public CHudBase
{
public:
	enum { WEAPON_SELECT_AMMO_COUNT_FRAMES = 14 };

	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	void Think( void );
	void Reset( void );
	int DrawWList( float flTime );
	int MsgFunc_CurWeapon( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_WeaponList( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_AmmoX( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_AmmoPickup( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_WeapPickup( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_ItemPickup( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_PickupFx( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_HideWeapon( const char *pszName, int iSize, void *pbuf );
	void NotifyWeaponFired( int iWeaponId, float flPreShotSpread, float flPostShotSpread );
	void NotifyRosterWeaponFired( int iWeaponId );
	void DrawCrosshairOverlay( void );
	int GetCrosshairLeafSpriteIndex( void ) const { return m_HUD_crosshairLeaf; }
	int GetCrosshairDotSpriteIndex( void ) const { return m_HUD_crosshairDot; }

	void SlotInput( int iSlot );
	void _cdecl UserCmd_Slot1( void );
	void _cdecl UserCmd_Slot2( void );
	void _cdecl UserCmd_Slot3( void );
	void _cdecl UserCmd_Slot4( void );
	void _cdecl UserCmd_Slot5( void );
	void _cdecl UserCmd_Slot6( void );
	void _cdecl UserCmd_Slot7( void );
	void _cdecl UserCmd_Slot8( void );
	void _cdecl UserCmd_Slot9( void );
	void _cdecl UserCmd_Slot10( void );
	void _cdecl UserCmd_Close( void );
	void _cdecl UserCmd_NextWeapon( void );
	void _cdecl UserCmd_PrevWeapon( void );

private:
	enum { PICKUP_FX_MAX_ACTIVE = 3 };
	void QueuePickupFx( int category );
	void DrawPickupFx( float flTime );
	void ClearPickupFx( void );

	void UpdateWeaponSpread( int iWeaponId, float flNow );
	float GetWeaponSpread( int iWeaponId, float flNow );
	float m_fFade;
	RGBA  m_rgba;
	WEAPON *m_pWeapon;
public:
	WEAPON *CurrentWeapon( void ) const { return m_pWeapon; }
private:
	int m_HUD_crosshairLeaf;
	int m_HUD_crosshairDot;
	int m_HUD_weaponCardBackground;
	int m_HUD_weaponCardGlow;
	int m_HUD_pickupFx[PICKUP_FX_CATEGORY_COUNT];
	int m_iPickupFxCategory[PICKUP_FX_MAX_ACTIVE];
	float m_flPickupFxStartTime[PICKUP_FX_MAX_ACTIVE];

	float m_flSpreadBase[MAX_WEAPONS];
	float m_flSpreadLastUpdate[MAX_WEAPONS];
};

//
//-----------------------------------------------------
//
class CHudAmmoSecondary : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	void Reset( void );
	int Draw(float flTime);

	int MsgFunc_SecAmmoVal( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_SecAmmoIcon( const char *pszName, int iSize, void *pbuf );

private:
	enum {
		MAX_SEC_AMMO_VALUES = 4
	};

	int m_HUD_ammoicon; // sprite indices
	int m_iAmmoAmounts[MAX_SEC_AMMO_VALUES];
	float m_fFade;
};


#include "health.h"


#define FADE_TIME 100


//
//-----------------------------------------------------
//
class CHudGeiger: public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	int MsgFunc_Geiger( const char *pszName, int iSize, void *pbuf );
	
private:
	int m_iGeigerRange;
};

//
//-----------------------------------------------------
//
class CHudTrain : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	int MsgFunc_Train( const char *pszName, int iSize, void *pbuf );

private:
	int m_iSprites[5];
	int m_iPos;
};

#if !USE_VGUI || USE_NOVGUI_MOTD
class CHudMOTD : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	void Reset( void );

	int MsgFunc_MOTD( const char *pszName, int iSize, void *pbuf );
	void Scroll( int dir );
	void Scroll( float amount );
	float scroll;
	bool m_bShow;

protected:
	static int MOTD_DISPLAY_TIME;
	char m_szMOTD[MAX_MOTD_LENGTH];

	int m_iLines;
	int m_iMaxLength;
};
#endif

#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
class CHudScoreboard : public CHudBase
{
public:
	int Init( void );
	void InitHUDData( void );
	int VidInit( void );
	int Draw( float flTime );
	int DrawPlayers( int xoffset, float listslot, int nameoffset = 0, const char *team = NULL ); // returns the ypos where it finishes drawing
	void UserCmd_ShowScores( void );
	void UserCmd_HideScores( void );
	int MsgFunc_ScoreInfo( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_TeamInfo( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_TeamScore( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_TeamScores( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_TeamNames( const char *pszName, int iSize, void *pbuf );
	void DeathMsg( int killer, int victim );

	int m_iNumTeams;

	int m_iLastKilledBy;
	int m_fLastKillTime;
	int m_iPlayerNum;
	int m_iShowscoresHeld;

	void GetAllPlayersInfo( void );
};
#endif

//
//-----------------------------------------------------
//
class CHudStatusBar : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	void Reset( void );
	void ParseStatusString( int line_num );

	int MsgFunc_StatusText( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_StatusValue( const char *pszName, int iSize, void *pbuf );

protected:
	enum
	{ 
		MAX_STATUSTEXT_LENGTH = 128,
		MAX_STATUSBAR_VALUES = 8,
		MAX_STATUSBAR_LINES = 2
	};

	char m_szStatusText[MAX_STATUSBAR_LINES][MAX_STATUSTEXT_LENGTH];  // a text string describing how the status bar is to be drawn
	char m_szStatusBar[MAX_STATUSBAR_LINES][MAX_STATUSTEXT_LENGTH];	// the constructed bar that is drawn
	int m_iStatusValues[MAX_STATUSBAR_VALUES];  // an array of values for use in the status bar

	int m_bReparseString; // set to TRUE whenever the m_szStatusBar needs to be recalculated

	// an array of colors...one color for each line
	float *m_pflNameColors[MAX_STATUSBAR_LINES];
};

struct extra_player_info_t
{
	short frags;
	short deaths;
	short playerclass;
	short teamnumber;
	char teamname[MAX_TEAM_NAME];
};

struct team_info_t
{
	char name[MAX_TEAM_NAME];
	short frags;
	short deaths;
	short ping;
	short packetloss;
	short ownteam;
	short players;
	int already_drawn;
	int scores_overriden;
	int teamnumber;
};

extern hud_player_info_t	g_PlayerInfoList[MAX_PLAYERS + 1];	   // player info from the engine
extern extra_player_info_t  g_PlayerExtraInfo[MAX_PLAYERS + 1];   // additional player info sent directly to the client dll
extern team_info_t			g_TeamInfo[MAX_TEAMS + 1];
extern int					g_IsSpectator[MAX_PLAYERS + 1];

//
//-----------------------------------------------------
//
class CHudDeathNotice : public CHudBase
{
public:
	int Init( void );
	void InitHUDData( void );
	int VidInit( void );
	int Draw( float flTime );
	int MsgFunc_DeathMsg( const char *pszName, int iSize, void *pbuf );

private:
	int m_HUD_d_skull;  // sprite index of skull icon
};

//
//-----------------------------------------------------
//
class CHudMenu : public CHudBase
{
public:
	int Init( void );
	void InitHUDData( void );
	int VidInit( void );
	void Reset( void );
	int Draw( float flTime );
	int MsgFunc_ShowMenu( const char *pszName, int iSize, void *pbuf );

	void SelectMenuItem( int menu_item );

	int m_fMenuDisplayed;
	int m_bitsValidSlots;
	float m_flShutoffTime;
	int m_fWaitingForMore;
};

//
//-----------------------------------------------------
//
class CHudSayText : public CHudBase
{
public:
	int Init( void );
	void InitHUDData( void );
	int VidInit( void );
	int Draw( float flTime );
	int MsgFunc_SayText( const char *pszName, int iSize, void *pbuf );
	void SayTextPrint( const char *pszBuf, int iBufSize, int clientIndex = -1 );
	void EnsureTextFitsInOneLineAndWrapIfHaveTo( int line );
	friend class CHudSpectator;

private:
	struct cvar_s *	m_HUD_saytext;
	struct cvar_s *	m_HUD_saytext_time;
};

//
//-----------------------------------------------------
//
class CHudBattery : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	int MsgFunc_Battery( const char *pszName,  int iSize, void *pbuf );
	
private:
	HSPRITE m_hSprite1;
	HSPRITE m_hSprite2;
	wrect_t *m_prc1;
	wrect_t *m_prc2;
	int m_iBat;
	float m_fFade;
	int m_iHeight;		// width of the battery innards
};

//
//-----------------------------------------------------
//
class CHudFlashlight: public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	void Reset( void );
	int MsgFunc_Flashlight( const char *pszName,  int iSize, void *pbuf );
	int MsgFunc_FlashBat( const char *pszName,  int iSize, void *pbuf );
	bool IsOn( void ) const { return m_fOn != 0; }

private:
	HSPRITE m_hSprite1;
	HSPRITE m_hSprite2;
	HSPRITE m_hBeam;
	wrect_t *m_prc1;
	wrect_t *m_prc2;
	wrect_t *m_prcBeam;
	float m_flBat;	
	int m_iBat;	
	int m_fOn;
	float m_fFade;
	int m_iWidth;		// width of the battery innards
};

class CHudStamina : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	void Reset( void );
	int MsgFunc_Stamina( const char *pszName, int iSize, void *pbuf );

private:
	float m_flTargetFraction;
	float m_flDisplayedFraction;
	float m_flVisibility;
	float m_flLastDrawTime;
	int m_iOxygenMode;
public:
	float Fraction( void ) const { return m_flTargetFraction; }
	int Mode( void ) const { return m_iOxygenMode; } // 0 stamina, 1 oxygen, others: weapon gauges
};

class CHudInteraction : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	void Reset( void );
	int MsgFunc_Interaction( const char *pszName, int iSize, void *pbuf );
	void ApplyEntityGlow( struct cl_entity_s *entity );
	void ForceCandidateEntities( void );

private:
	void PublishGlowBridge( void );
	struct Candidate
	{
		int entityIndex;
		int kind;
	};
	Candidate m_Candidates[32];
	int m_iCandidateCount;
	int m_iSelectedEntity;
	int m_iSelectedKind;
	int m_iItemGlowFullDistance;
	int m_iItemGlowZeroDistance;
	int m_iEnemyGlowFullDistance;
	int m_iEnemyGlowZeroDistance;
	float m_flExpiresAt;
	float m_flPromptAlpha;
	float m_flLastDrawTime;
	float m_flEntityFrameTime;
	bool m_bCandidateSeen[32];
};

//
//-----------------------------------------------------
//
const int maxHUDMessages = 16;
struct message_parms_t
{
	client_textmessage_t	*pMessage;
	float	time;
	int x, y;
	int	totalWidth, totalHeight;
	int width;
	int lines;
	int lineLength;
	int length;
	int r, g, b;
	int text;
	int fadeBlend;
	float charTime;
	float fadeTime;
};

//
//-----------------------------------------------------
//

class CHudTextMessage : public CHudBase
{
public:
	int Init( void );
	static char *LocaliseTextString( const char *msg, char *dst_buffer, int buffer_size );
	static char *BufferedLocaliseTextString( const char *msg );
	const char *LookupString( const char *msg_name, int *msg_dest = NULL );
	int MsgFunc_TextMsg( const char *pszName, int iSize, void *pbuf );
};

//
//-----------------------------------------------------
//

class CHudMessage : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	int Draw( float flTime );
	int MsgFunc_HudText( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_GameTitle( const char *pszName, int iSize, void *pbuf );

	float FadeBlend( float fadein, float fadeout, float hold, float localTime );
	int XPosition( float x, int width, int lineWidth );
	int YPosition( float y, int height );

	void MessageAdd( const char *pName, float time );
	void MessageAdd(client_textmessage_t * newMessage );
	void MessageDrawScan( client_textmessage_t *pMessage, float time );
	void MessageScanStart( void );
	void MessageScanNextChar( void );
	void Reset( void );

private:
	client_textmessage_t		*m_pMessages[maxHUDMessages];
	float						m_startTime[maxHUDMessages];
	client_textmessage_t		m_CustomMessages[maxHUDMessages];
	char						m_CustomText[maxHUDMessages][1024];
	message_parms_t				m_parms;
	float						m_gameTitleTime;
	client_textmessage_t		*m_pGameTitle;

	int m_HUD_title_life;
	int m_HUD_title_half;
};

//
//-----------------------------------------------------
//
#define MAX_SPRITE_NAME_LENGTH	64

class CHudStatusIcons : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	void Reset( void );
	int Draw( float flTime );
	int MsgFunc_StatusIcon( const char *pszName, int iSize, void *pbuf );

	enum
	{
		MAX_ICONSPRITENAME_LENGTH = MAX_SPRITE_NAME_LENGTH,
		MAX_ICONSPRITES = 4
	};
	
	//had to make these public so CHud could access them (to enable concussion icon)
	//could use a friend declaration instead...
	void EnableIcon( const char *pszIconName, unsigned char red, unsigned char green, unsigned char blue );
	void DisableIcon( const char *pszIconName );

private:
	typedef struct
	{
		char szSpriteName[MAX_ICONSPRITENAME_LENGTH];
		HSPRITE spr;
		wrect_t rc;
		unsigned char r, g, b;
	} icon_sprite_t;

	icon_sprite_t m_IconList[MAX_ICONSPRITES];
};

//
//-----------------------------------------------------
//
class CHudScreenOverlays
{
public:
	CHudScreenOverlays();
	int Init( void );
	int VidInit( void );
	void Reset( void );
	void TriggerOverlay( int effectId, int alpha, float fadeInTime, float holdTime, float fadeOutTime, int pulseAlpha = 0, int pulseCount = 0, float pulse1Time = 0.0f, float pulse2Time = 0.0f, float pulseDuration = 0.0f );
	int DrawTopmost( float flTime );

private:
	enum
	{
		MAX_ACTIVE_OVERLAYS = 4
	};

	typedef struct
	{
		int effectId;
		int alpha;
		float startTime;
		float fadeInTime;
		float holdTime;
		float fadeOutTime;
		int pulseAlpha;
		int pulseCount;
		float pulseTimes[2];
		float pulseDuration;
	} screen_overlay_t;

	bool IsOverlayActive( const screen_overlay_t& overlay, float flTime ) const;

	screen_overlay_t m_Overlays[MAX_ACTIVE_OVERLAYS];
};

//
//-----------------------------------------------------
//
#include "hud_inventory.h"

class CHud
{
private:
	HUDLIST						*m_pHudList;
	HSPRITE						m_hsprLogo;
	int							m_iLogo;
	client_sprite_t				*m_pSpriteList;
	int							m_iSpriteCount;
	int							m_iSpriteCountAllRes;
	wrect_t						m_rcMissingSprite;
	float						m_flMouseSensitivity;
	int							m_iConcussionEffect; 

public:
	HSPRITE						m_hsprCursor;
	float m_flTime;	   // the current client time
	float m_fOldTime;  // the time at which the HUD was last redrawn
	double m_flTimeDelta; // the difference between flTime and fOldTime
	float m_flHitMarkerTime;
	int m_iLastHitGroup;
	int m_iLastHitHpPercent;
	int m_iLastHitFlags;
	float m_flHitMarkerAlpha; // Current animated alpha, normalized to 0..1
	float m_flKillEffectTime;
	float m_flKillEffectSoundTime;
	Vector	m_vecOrigin;
	Vector	m_vecAngles;
	int		m_iKeyBits;
	int		m_iHideHUDDisplay;
	int		m_iFOV;
	int		m_Teamplay;
	int		m_iRes;
	int		m_iMaxRes;
	int		m_HUD_hitmarker;
	int		m_iHudNumbersYOffset;
	cvar_t  *m_pCvarStealMouse;
	cvar_t	*m_pCvarDraw;
	cvar_t  *m_pAllowHD;
	cvar_t  *m_pCvarHitMarker;
	cvar_t  *m_pCvarHitMarkerLength;
	cvar_t  *m_pCvarHitMarkerGap;
	cvar_t  *m_pCvarHitMarkerOpacity;
	cvar_t  *m_pCvarHitMarkerBodyRed;
	cvar_t  *m_pCvarHitMarkerBodyGreen;
	cvar_t  *m_pCvarHitMarkerBodyBlue;
	cvar_t  *m_pCvarHitMarkerHeadRed;
	cvar_t  *m_pCvarHitMarkerHeadGreen;
	cvar_t  *m_pCvarHitMarkerHeadBlue;
	cvar_t  *m_pCvarHitMarkerStartScale;
	cvar_t  *m_pCvarHitMarkerPeakScale;
	cvar_t  *m_pCvarHitMarkerEndScale;
	cvar_t  *m_pCvarHitMarkerFadeInTime;
	cvar_t  *m_pCvarHitMarkerPopTime;
	cvar_t  *m_pCvarHitMarkerFadeOutTime;
	cvar_t  *m_pCvarHitLogs;
	cvar_t  *m_pCvarKillFxEnable;
	cvar_t  *m_pCvarKillFxSound;
	cvar_t  *m_pCvarKillFxSoundVolume;
	cvar_t  *m_pCvarKillFxSoundBoost;
	cvar_t  *m_pCvarKillFxSoundDelay;
	cvar_t  *m_pCvarKillFxVignette;
	cvar_t  *m_pCvarKillFxVignetteAlpha;
	cvar_t  *m_pCvarKillFxVignetteSize;
	cvar_t  *m_pCvarKillFxFadeInTime;
	cvar_t  *m_pCvarKillFxHoldTime;
	cvar_t  *m_pCvarKillFxFadeOutTime;
	cvar_t  *m_pCvarKillFxDistortion;

	int m_iFontHeight;
	int DrawHudNumber( int x, int y, int iFlags, int iNumber, int r, int g, int b );
	int DrawHudString( int x, int y, int iMaxX, const char *szString, int r, int g, int b );
	int DrawHudStringReverse( int xpos, int ypos, int iMinX, const char *szString, int r, int g, int b );
	int DrawHudNumberString( int xpos, int ypos, int iMinX, int iNumber, int r, int g, int b );
	int GetNumWidth( int iNumber, int iFlags );
	int DrawHudStringLen( const char *szIt );
	void DrawDarkRectangle( int x, int y, int wide, int tall );
	int GetSpriteLogicalWidth( int index ) const;
	int GetSpriteLogicalHeight( int index ) const;
	bool GetSpritePreserveColor( int index ) const;
	void DrawSprite( int index, int x, int y, int r, int g, int b, int a = 255 );
	void DrawSpriteScaled( int index, int x, int y, int width, int height, int r, int g, int b, int a = 255 );
	void DrawSpriteTransformed( int index, int x, int y, int width, int height, int flags, int r, int g, int b, int a = 255 );

private:
	// Allocated in the first call to CHud::VidInit() when hud.json is loaded.
	// freed in ~CHud()
	HSPRITE *m_rghSprites;	/*[HUD_SPRITE_COUNT]*/			// sprites loaded from hud.json
	wrect_t *m_rgrcRects;	/*[HUD_SPRITE_COUNT]*/
	wrect_t *m_rgrcLogicalRects;	/*[HUD_SPRITE_COUNT]*/
	int *m_rgiSpritePreserveColor;	/*[HUD_SPRITE_COUNT]*/
	char *m_rgszSpriteNames; /*[HUD_SPRITE_COUNT][MAX_SPRITE_NAME_LENGTH]*/

	struct cvar_s *default_fov;
public:
	HSPRITE GetSprite( int index ) 
	{
		return ( index < 0 ) ? 0 : m_rghSprites[index];
	}

	wrect_t& GetSpriteRect( int index )
	{
		if( index < 0 || index >= m_iSpriteCount || !m_rgrcRects )
			return m_rcMissingSprite;
		return m_rgrcRects[index];
	}

	wrect_t& GetSpriteLogicalRect( int index )
	{
		if( index < 0 || index >= m_iSpriteCount || !m_rgrcLogicalRects )
			return m_rcMissingSprite;
		return m_rgrcLogicalRects[index];
	}

	inline bool IsHL25( void )
	{
		// a1ba: only HL25 have higher resolution HUD spritesheets
		// and only accept HUD style changes if user has allowed HD sprites
		return m_iMaxRes > 640 && m_pAllowHD->value;
	}
	
	int GetSpriteIndex( const char *SpriteName );	// gets a sprite index, for use in the m_rghSprites[] array

	CHudAmmo		m_Ammo;
	CHudHealth		m_Health;
	CHudSpectator		m_Spectator;
	CHudGeiger		m_Geiger;
	CHudBattery		m_Battery;
	CHudStamina		m_Stamina;
	CHudInteraction	m_Interaction;
	CHudTrain		m_Train;
	CHudFlashlight	m_Flash;
	CHudMessage		m_Message;
	CHudStatusBar   m_StatusBar;
	CHudDeathNotice m_DeathNotice;
	CHudSayText		m_SayText;
	CHudMenu		m_Menu;
	CHudAmmoSecondary	m_AmmoSecondary;
	CHudTextMessage m_TextMessage;
	CHudStatusIcons m_StatusIcons;
	CHudScreenOverlays m_ScreenOverlays;
	CHudInventory	m_Inventory;
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
	CHudScoreboard	m_Scoreboard;
#endif
#if !USE_VGUI || USE_NOVGUI_MOTD
	CHudMOTD	m_MOTD;
#endif

	void Init( void );
	void VidInit( void );
	void Think(void);
	int Redraw( float flTime, int intermission );
	int UpdateClientData( client_data_t *cdata, float time );

	CHud() : m_iSpriteCount(0), m_iSpriteCountAllRes(0), m_pHudList(NULL)
	{
		memset( &m_rcMissingSprite, 0, sizeof( m_rcMissingSprite ) );
		m_rghSprites = NULL;
		m_rgrcRects = NULL;
		m_rgrcLogicalRects = NULL;
		m_rgiSpritePreserveColor = NULL;
		m_rgszSpriteNames = NULL;
		m_pSpriteList = NULL;
		m_HUD_hitmarker = -1;
	}
	~CHud();			// destructor, frees allocated memory

	// user messages
	int _cdecl MsgFunc_Damage( const char *pszName, int iSize, void *pbuf );
	int _cdecl MsgFunc_GameMode( const char *pszName, int iSize, void *pbuf );
	int _cdecl MsgFunc_Logo( const char *pszName,  int iSize, void *pbuf );
	int _cdecl MsgFunc_ResetHUD( const char *pszName,  int iSize, void *pbuf );
	void _cdecl MsgFunc_InitHUD( const char *pszName, int iSize, void *pbuf );
	void _cdecl MsgFunc_ViewMode( const char *pszName, int iSize, void *pbuf );
	int _cdecl MsgFunc_SetFOV( const char *pszName,  int iSize, void *pbuf );
	int  _cdecl MsgFunc_Concuss( const char *pszName, int iSize, void *pbuf );
	int _cdecl MsgFunc_HitMarker( const char *pszName, int iSize, void *pbuf );
	int _cdecl MsgFunc_ScreenOverlay( const char *pszName, int iSize, void *pbuf );
	int _cdecl MsgFunc_KillEffect( const char *pszName, int iSize, void *pbuf );
	void TriggerKillEffect( void );
	void PlayPendingKillEffectSound( float flTime );
	int DrawKillEffectVignette( float flTime );

	// Screen information
	SCREENINFO	m_scrinfo;

	int	m_iWeaponBits;
	int	m_fPlayerDead;
	int m_iIntermission;

	// sprite indexes
	int m_HUD_number_0;

	int m_iNoConsolePrint;

	void AddHudElem( CHudBase *p );

	float GetSensitivity();

	void GetAllPlayersInfo( void );
};

extern CHud gHUD;

extern int g_iPlayerClass;
extern int g_iTeamNumber;
extern int g_iUser1;
extern int g_iUser2;
extern int g_iUser3;
#endif
