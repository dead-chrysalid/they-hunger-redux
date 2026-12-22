/*
interaction.cpp - selected-target prompt and per-frame entity glow tags
*/

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "hud_text.h"
#include "hud_v6.h"
#include "interaction_shared.h"
#include "pm_shared.h"
#include "entity_types.h"

#include <ctype.h>
#include <math.h>
#include <string.h>

DECLARE_MESSAGE( m_Interaction, Interaction )

namespace
{
struct InteractionHudCvarDefinition
{
	const char *name;
	const char *defaultValue;
};

const InteractionHudCvarDefinition g_InteractionHudCvars[] =
{
	{ "hud_interact_prompt_enabled", "1" },
	{ "hud_interact_preview", "0" },
	{ "hud_interact_debug", "0" },
	{ "hud_interact_x_offset", "0" },
	{ "hud_interact_y_offset", "145" },
	{ "hud_interact_font_size", "22" },
	{ "hud_interact_padding_x", "12" },
	{ "hud_interact_padding_y", "7" },
	{ "hud_interact_key_width", "34" },
	{ "hud_interact_gap", "8" },
	{ "hud_interact_fade_response", "18" },
	{ "hud_interact_pulse_period", "1.10" },
	{ "hud_interact_pulse_amount", "0.08" },
	{ "hud_interact_text_red", "242" },
	{ "hud_interact_text_green", "242" },
	{ "hud_interact_text_blue", "236" },
	{ "hud_interact_accent_red", "239" },
	{ "hud_interact_accent_green", "200" },
	{ "hud_interact_accent_blue", "88" },
	{ "hud_interact_background_red", "7" },
	{ "hud_interact_background_green", "8" },
	{ "hud_interact_background_blue", "10" },
	{ "hud_interact_background_alpha", "190" },
	{ "hud_interact_state_timeout", "0.40" },
};

const char *g_InteractionGlowCountName = "_interaction_glow_count";
const char *g_InteractionGlowSelectedName = "_interaction_glow_selected";
const char *g_InteractionGlowItemFullDistanceName = "_interaction_glow_item_full_distance";
const char *g_InteractionGlowItemZeroDistanceName = "_interaction_glow_item_zero_distance";
const char *g_InteractionGlowEnemyFullDistanceName = "_interaction_glow_enemy_full_distance";
const char *g_InteractionGlowEnemyZeroDistanceName = "_interaction_glow_enemy_zero_distance";
const char *g_InteractionGlowCandidateNames[INTERACTION_MAX_CANDIDATES] =
{
	"_interaction_glow_00", "_interaction_glow_01", "_interaction_glow_02", "_interaction_glow_03",
	"_interaction_glow_04", "_interaction_glow_05", "_interaction_glow_06", "_interaction_glow_07",
	"_interaction_glow_08", "_interaction_glow_09", "_interaction_glow_10", "_interaction_glow_11",
	"_interaction_glow_12", "_interaction_glow_13", "_interaction_glow_14", "_interaction_glow_15",
	"_interaction_glow_16", "_interaction_glow_17", "_interaction_glow_18", "_interaction_glow_19",
	"_interaction_glow_20", "_interaction_glow_21", "_interaction_glow_22", "_interaction_glow_23",
	"_interaction_glow_24", "_interaction_glow_25", "_interaction_glow_26", "_interaction_glow_27",
	"_interaction_glow_28", "_interaction_glow_29", "_interaction_glow_30", "_interaction_glow_31",
};
int g_iInteractionGlowBridgeCount = 0;

int InteractionByte( const char *name, int fallback )
{
	return HudV6CvarInt( name, fallback, 0, 255 );
}

const char *InteractionAction( int kind )
{
	switch( kind )
	{
	case INTERACTION_ITEM: return "PICK UP ITEM";
	case INTERACTION_AMMO: return "PICK UP AMMO";
	case INTERACTION_WEAPON: return "PICK UP WEAPON";
	case INTERACTION_MEDKIT: return "PICK UP MEDKIT";
	default: return "USE";
	}
}

void InteractionKeyLabel( char *out, int outSize )
{
	const char *binding = gEngfuncs.Key_LookupBinding( "use" );
	if( !binding || !binding[0] || binding[0] == '<' )
		binding = "E";
	int write = 0;
	for( ; binding[write] && write + 1 < outSize; ++write )
		out[write] = (char)toupper( (unsigned char)binding[write] );
	out[write] = '\0';
}

int InteractionMeasure( unsigned int style, const char *text )
{
	if( HudTextAvailable( style ) )
		return HudTextMeasureString( style, text, NULL );
	return gHUD.DrawHudStringLen( (char *)text );
}

void InteractionDrawText( unsigned int style, int x, int y, const char *text,
	int red, int green, int blue, int alpha )
{
	if( HudTextAvailable( style ) )
	{
		HudTextDrawString( style, x, y, ScreenWidth, text, red, green, blue, alpha, false );
		return;
	}
	gHUD.DrawHudString( x, y, ScreenWidth, (char *)text, red, green, blue );
}
}

int CHudInteraction::Init( void )
{
	for( int i = 0; i < (int)( sizeof( g_InteractionHudCvars ) /
		sizeof( g_InteractionHudCvars[0] ) ); ++i )
	{
		CVAR_CREATE( g_InteractionHudCvars[i].name,
			g_InteractionHudCvars[i].defaultValue, FCVAR_ARCHIVE );
	}
	CVAR_CREATE( g_InteractionGlowCountName, "0", 0 );
	CVAR_CREATE( g_InteractionGlowSelectedName, "0", 0 );
	CVAR_CREATE( g_InteractionGlowItemFullDistanceName, "200", 0 );
	CVAR_CREATE( g_InteractionGlowItemZeroDistanceName, "240", 0 );
	CVAR_CREATE( g_InteractionGlowEnemyFullDistanceName, "540", 0 );
	CVAR_CREATE( g_InteractionGlowEnemyZeroDistanceName, "640", 0 );
	for( int i = 0; i < INTERACTION_MAX_CANDIDATES; ++i )
		CVAR_CREATE( g_InteractionGlowCandidateNames[i], "0", 0 );
	HOOK_MESSAGE( Interaction );
	m_iFlags = HUD_ACTIVE;
	Reset();
	gHUD.AddHudElem( this );
	return 1;
}

int CHudInteraction::VidInit( void )
{
	Reset();
	return 1;
}

void CHudInteraction::Reset( void )
{
	m_iCandidateCount = 0;
	m_iSelectedEntity = 0;
	m_iSelectedKind = INTERACTION_NONE;
	m_iItemGlowFullDistance = 200;
	m_iItemGlowZeroDistance = 240;
	m_iEnemyGlowFullDistance = 540;
	m_iEnemyGlowZeroDistance = 640;
	m_flExpiresAt = 0.0f;
	m_flPromptAlpha = 0.0f;
	m_flLastDrawTime = -1.0f;
	m_flEntityFrameTime = -1.0f;
	memset( m_Candidates, 0, sizeof( m_Candidates ) );
	memset( m_bCandidateSeen, 0, sizeof( m_bCandidateSeen ) );
	PublishGlowBridge();
	m_iFlags |= HUD_ACTIVE;
}

int CHudInteraction::MsgFunc_Interaction( const char *pszName, int iSize, void *pbuf )
{
	if( !pbuf || iSize < INTERACTION_MESSAGE_HEADER_SIZE )
	{
		if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
			gEngfuncs.Con_Printf( "Interaction client rejected short message: size=%d\n", iSize );
		return 1;
	}

	BEGIN_READ( pbuf, iSize );
	const int messageMagic = READ_BYTE();
	const int messageVersion = READ_BYTE();
	if( messageMagic != INTERACTION_MESSAGE_MAGIC ||
		messageVersion != INTERACTION_MESSAGE_VERSION )
	{
		if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
		{
			gEngfuncs.Con_Printf(
				"Interaction client rejected protocol: size=%d magic=0x%02X version=%d\n",
				iSize, messageMagic, messageVersion );
		}
		return 1;
	}

	const int selectedEntity = READ_SHORT();
	const int selectedKind = READ_BYTE();
	const int itemFullDistanceRaw = READ_SHORT();
	const int itemZeroDistanceRaw = READ_SHORT();
	const int enemyFullDistanceRaw = READ_SHORT();
	const int enemyZeroDistanceRaw = READ_SHORT();
	int itemFullDistance = Q_max( 0, itemFullDistanceRaw );
	const int itemZeroDistance = Q_max( 0, itemZeroDistanceRaw );
	int enemyFullDistance = Q_max( 0, enemyFullDistanceRaw );
	const int enemyZeroDistance = Q_max( 0, enemyZeroDistanceRaw );
	itemFullDistance = Q_min( itemFullDistance, itemZeroDistance );
	enemyFullDistance = Q_min( enemyFullDistance, enemyZeroDistance );
	const int candidateCount = READ_BYTE();
	const int expectedSize = INTERACTION_MESSAGE_HEADER_SIZE +
		candidateCount * INTERACTION_MESSAGE_ENTRY_SIZE;
	if( candidateCount < 0 || candidateCount > INTERACTION_MAX_CANDIDATES ||
		iSize != expectedSize )
	{
		if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
		{
			gEngfuncs.Con_Printf(
				"Interaction client rejected payload: size=%d expected=%d candidates=%d\n",
				iSize, expectedSize, candidateCount );
		}
		return 1;
	}

	Candidate candidates[INTERACTION_MAX_CANDIDATES];
	memset( candidates, 0, sizeof( candidates ) );
	bool payloadValid = true;
	const int count = candidateCount;
	for( int i = 0; i < count; ++i )
	{
		const int entityIndex = READ_SHORT();
		const int kind = READ_BYTE();
		if( entityIndex <= 0 || kind <= INTERACTION_NONE || kind > INTERACTION_FRIENDLY )
			payloadValid = false;
		candidates[i].entityIndex = entityIndex;
		candidates[i].kind = kind;
	}
	if( selectedEntity > 0 &&
		( selectedKind <= INTERACTION_NONE || selectedKind >= INTERACTION_ENEMY ) )
		payloadValid = false;
	if( !payloadValid )
	{
		if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
			gEngfuncs.Con_Printf( "Interaction client rejected invalid entity payload\n" );
		return 1;
	}

	m_iSelectedEntity = selectedEntity > 0 ? selectedEntity : 0;
	m_iSelectedKind = m_iSelectedEntity > 0 ? selectedKind : INTERACTION_NONE;
	m_iItemGlowFullDistance = itemFullDistance;
	m_iItemGlowZeroDistance = itemZeroDistance;
	m_iEnemyGlowFullDistance = enemyFullDistance;
	m_iEnemyGlowZeroDistance = enemyZeroDistance;
	m_iCandidateCount = count;
	memcpy( m_Candidates, candidates, sizeof( m_Candidates ) );
	m_flExpiresAt = gEngfuncs.GetClientTime() +
		HudV6CvarFloat( "hud_interact_state_timeout", 0.40f, 0.10f, 2.0f );
	PublishGlowBridge();
	if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
	{
		gEngfuncs.Con_Printf(
			"Interaction client state: size=%d candidates=%d selected=%d kind=%d first=%d/%d ranges=%d-%d/%d-%d\n",
			iSize, m_iCandidateCount, m_iSelectedEntity, m_iSelectedKind,
			m_iCandidateCount > 0 ? m_Candidates[0].entityIndex : 0,
			m_iCandidateCount > 0 ? m_Candidates[0].kind : INTERACTION_NONE,
			m_iItemGlowFullDistance, m_iItemGlowZeroDistance,
			m_iEnemyGlowFullDistance, m_iEnemyGlowZeroDistance );
	}
	m_iFlags |= HUD_ACTIVE;
	return 1;
}

void CHudInteraction::PublishGlowBridge( void )
{
	const int safeCount = Q_max( 0, Q_min( m_iCandidateCount, INTERACTION_MAX_CANDIDATES ) );
	int outlinedSelectedEntity = 0;
	for( int i = 0; i < safeCount; ++i )
	{
		if( m_Candidates[i].entityIndex == m_iSelectedEntity &&
			m_Candidates[i].kind == m_iSelectedKind )
		{
			outlinedSelectedEntity = m_iSelectedEntity;
			break;
		}
	}
	gEngfuncs.Cvar_SetValue( g_InteractionGlowSelectedName, (float)outlinedSelectedEntity );
	gEngfuncs.Cvar_SetValue( g_InteractionGlowCountName, (float)safeCount );
	gEngfuncs.Cvar_SetValue( g_InteractionGlowItemFullDistanceName,
		(float)m_iItemGlowFullDistance );
	gEngfuncs.Cvar_SetValue( g_InteractionGlowItemZeroDistanceName,
		(float)m_iItemGlowZeroDistance );
	gEngfuncs.Cvar_SetValue( g_InteractionGlowEnemyFullDistanceName,
		(float)m_iEnemyGlowFullDistance );
	gEngfuncs.Cvar_SetValue( g_InteractionGlowEnemyZeroDistanceName,
		(float)m_iEnemyGlowZeroDistance );
	for( int i = 0; i < safeCount; ++i )
	{
		const int packed = ( ( m_Candidates[i].kind & 0xFF ) << 16 ) |
			( m_Candidates[i].entityIndex & 0xFFFF );
		gEngfuncs.Cvar_SetValue( g_InteractionGlowCandidateNames[i], (float)packed );
	}
	for( int i = safeCount; i < g_iInteractionGlowBridgeCount; ++i )
		gEngfuncs.Cvar_SetValue( g_InteractionGlowCandidateNames[i], 0.0f );
	g_iInteractionGlowBridgeCount = safeCount;
}

void CHudInteraction::ApplyEntityGlow( struct cl_entity_s *entity )
{
	if( !entity || entity->index <= 0 )
		return;

	if( ( entity->curstate.iuser4 & INTERACTION_GLOW_MARKER_MASK ) ==
		INTERACTION_GLOW_MARKER )
	{
		entity->curstate.iuser4 &= ~INTERACTION_GLOW_MARKER_MASK;
		entity->curstate.iuser4 &= ~INTERACTION_GLOW_DATA_MASK;
	}

	const float clientTime = gEngfuncs.GetClientTime();
	if( clientTime != m_flEntityFrameTime )
	{
		m_flEntityFrameTime = clientTime;
		memset( m_bCandidateSeen, 0, sizeof( m_bCandidateSeen ) );
	}

	if( clientTime > m_flExpiresAt )
		return;

	for( int i = 0; i < m_iCandidateCount; ++i )
	{
		if( m_Candidates[i].entityIndex != entity->index )
			continue;
		m_bCandidateSeen[i] = true;
		entity->curstate.iuser4 |= INTERACTION_GLOW_MARKER;
		entity->curstate.iuser4 |=
			( m_Candidates[i].kind << INTERACTION_GLOW_KIND_SHIFT ) &
			INTERACTION_GLOW_KIND_MASK;
		if( m_iSelectedEntity > 0 && entity->index == m_iSelectedEntity )
			entity->curstate.iuser4 |= INTERACTION_GLOW_SELECTED;
		if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
		{
			static float s_flNextInteractionClientDebug = 0.0f;
			if( clientTime >= s_flNextInteractionClientDebug ||
				clientTime + 2.0f < s_flNextInteractionClientDebug )
			{
				gEngfuncs.Con_Printf(
					"Interaction client debug: entity=%d kind=%d selected=%d tag=0x%08X\n",
					entity->index, m_Candidates[i].kind,
					entity->index == m_iSelectedEntity, entity->curstate.iuser4 );
				s_flNextInteractionClientDebug = clientTime + 1.0f;
			}
		}
		return;
	}
}

void CHudInteraction::ForceCandidateEntities( void )
{
	const float clientTime = gEngfuncs.GetClientTime();
	if( clientTime != m_flEntityFrameTime )
	{
		m_flEntityFrameTime = clientTime;
		memset( m_bCandidateSeen, 0, sizeof( m_bCandidateSeen ) );
	}
	if( clientTime > m_flExpiresAt )
		return;

	for( int i = 0; i < m_iCandidateCount; ++i )
	{
		if( m_bCandidateSeen[i] || m_Candidates[i].entityIndex <= 0 )
			continue;
		cl_entity_t *entity = gEngfuncs.GetEntityByIndex( m_Candidates[i].entityIndex );
		if( HudV6CvarFloat( "hud_interact_debug", 0.0f, 0.0f, 1.0f ) > 0.0f )
		{
			static float s_flNextInteractionForceDebug = 0.0f;
			if( clientTime >= s_flNextInteractionForceDebug ||
				clientTime + 2.0f < s_flNextInteractionForceDebug )
			{
				gEngfuncs.Con_Printf(
					"Interaction force debug: candidate=%d entity=%d model=%d effects=0x%X\n",
					m_Candidates[i].entityIndex, entity ? entity->index : 0,
					entity && entity->model ? entity->curstate.modelindex : 0,
					entity ? entity->curstate.effects : 0 );
				s_flNextInteractionForceDebug = clientTime + 1.0f;
			}
		}
		if( !entity || entity->index != m_Candidates[i].entityIndex || !entity->model ||
			( entity->curstate.effects & EF_NODRAW ) )
			continue;
		ApplyEntityGlow( entity );
		gEngfuncs.CL_CreateVisibleEntity( ET_NORMAL, entity );
	}
}

int CHudInteraction::Draw( float flTime )
{
	if( HudV6CvarFloat( "hud_interact_prompt_enabled", 1.0f, 0.0f, 1.0f ) <= 0.0f )
		return 1;
	if( gHUD.m_fPlayerDead || gHUD.m_iIntermission || g_iUser1 != OBS_NONE ||
		( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ) )
		return 1;

	const bool preview = HudV6CvarFloat( "hud_interact_preview", 0.0f, 0.0f, 1.0f ) > 0.0f;
	const bool active = preview ||
		( m_iSelectedEntity > 0 && flTime <= m_flExpiresAt );
	if( m_flLastDrawTime < 0.0f || flTime < m_flLastDrawTime )
		m_flLastDrawTime = flTime;
	const float delta = Q_min( Q_max( flTime - m_flLastDrawTime, 0.0f ), 0.1f );
	const float response = HudV6CvarFloat( "hud_interact_fade_response", 18.0f, 1.0f, 60.0f );
	const float blend = 1.0f - expf( -response * delta );
	m_flPromptAlpha += ( ( active ? 1.0f : 0.0f ) - m_flPromptAlpha ) * blend;
	m_flLastDrawTime = flTime;
	if( m_flPromptAlpha < 0.01f )
		return 1;

	const int kind = preview ? INTERACTION_USE : m_iSelectedKind;
	const char *action = InteractionAction( kind );
	char key[24];
	InteractionKeyLabel( key, sizeof( key ) );
	const unsigned int style = HudV6FontStyle( "hud_interact_font_size", 22 );
	const int textHeight = Q_max( HudTextAvailable( style ) ? HudTextHeight( style ) : gHUD.m_iFontHeight, 1 );
	const int actionWidth = InteractionMeasure( style, action );
	const int keyTextWidth = InteractionMeasure( style, key );
	const int paddingX = HudV6DesignValue( "hud_interact_padding_x", 12, 0, 128 );
	const int paddingY = HudV6DesignValue( "hud_interact_padding_y", 7, 0, 64 );
	const int keyWidth = Q_max( keyTextWidth + paddingX,
		HudV6DesignValue( "hud_interact_key_width", 34, 8, 128 ) );
	const int gap = HudV6DesignValue( "hud_interact_gap", 8, 0, 128 );
	const int height = textHeight + paddingY * 2;
	const int width = paddingX + keyWidth + gap + actionWidth + paddingX;
	const int x = ScreenWidth / 2 - width / 2 +
		HudV6DesignValue( "hud_interact_x_offset", 0, -1024, 1024 );
	const int y = ScreenHeight / 2 +
		HudV6DesignValue( "hud_interact_y_offset", 145, -1024, 1024 );

	const float period = HudV6CvarFloat( "hud_interact_pulse_period", 1.10f, 0.05f, 10.0f );
	const float pulse = 0.5f - 0.5f * cosf( flTime * 6.28318530718f / period );
	const float pulseAmount = HudV6CvarFloat( "hud_interact_pulse_amount", 0.08f, 0.0f, 1.0f );
	const float alphaScale = m_flPromptAlpha * ( 1.0f - pulseAmount + pulseAmount * pulse );
	const int backgroundAlpha = (int)( (float)InteractionByte(
		"hud_interact_background_alpha", 190 ) * alphaScale + 0.5f );
	const int textAlpha = (int)( 255.0f * alphaScale + 0.5f );

	gEngfuncs.pfnFillRGBABlend( x, y, width, height,
		InteractionByte( "hud_interact_background_red", 7 ),
		InteractionByte( "hud_interact_background_green", 8 ),
		InteractionByte( "hud_interact_background_blue", 10 ), backgroundAlpha );
	gEngfuncs.pfnFillRGBABlend( x, y, keyWidth + paddingX, height,
		InteractionByte( "hud_interact_accent_red", 239 ),
		InteractionByte( "hud_interact_accent_green", 200 ),
		InteractionByte( "hud_interact_accent_blue", 88 ),
		(int)( 42.0f * alphaScale + 0.5f ) );

	const int textY = y + ( height - textHeight ) / 2;
	InteractionDrawText( style, x + paddingX + ( keyWidth - keyTextWidth ) / 2,
		textY, key,
		InteractionByte( "hud_interact_accent_red", 239 ),
		InteractionByte( "hud_interact_accent_green", 200 ),
		InteractionByte( "hud_interact_accent_blue", 88 ), textAlpha );
	InteractionDrawText( style, x + paddingX + keyWidth + gap, textY, action,
		InteractionByte( "hud_interact_text_red", 242 ),
		InteractionByte( "hud_interact_text_green", 242 ),
		InteractionByte( "hud_interact_text_blue", 236 ), textAlpha );
	return 1;
}
