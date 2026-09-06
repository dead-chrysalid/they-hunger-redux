/*
PlayerModelView.cpp -- player model view
Copyright (C) 2018 a1batross

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "extdll_menu.h"
#include "BaseMenu.h"
#include "PlayerModelView.h"
#include "studio.h"

#include <ctype.h>

CMenuPlayerModelView::CMenuPlayerModelView() : CMenuBaseItem()
{
	memset( &refdef, 0, sizeof( refdef ) );

	ent = NULL;
	previewModel[0] = '\0';
	previewSequence[0] = '\0';
	previewFallbackSequence[0] = '\0';
	previewFramingScale = 1.0f;
	previewScale = 1.0f;
	previewHorizontalOffset = 0.0f;
	previewVerticalOffset = 0.0f;
	previewYaw = 180.0f;
	previewAnimationStart = 0.0f;
	previewBody = 0;
	previewSkin = 0;
	mouseYawControl = false;
	autoRotate = false;
	autoRotateSpeed = 18.0f;
	lastRotateTime = 0;
	prevCursorX = 0;
	prevCursorY = 0;
	hPlayerImage = 0;
	eFocusAnimation = QM_HIGHLIGHTIFFOCUS;

	eOverrideMode = PMV_DONTCARE;
	refdef.fov_x = 40.0f;
	bDrawAsPlayer = true;
}

void CMenuPlayerModelView::VidInit()
{
	backgroundColor.SetDefault( uiColorHelp );
	colorStroke.SetDefault( uiInputFgColor );
	colorFocus.SetDefault( uiInputTextColor );

	if( iStrokeWidth == 0 )
		iStrokeWidth = uiStatic.outlineWidth;

	CMenuBaseItem::VidInit();

	refdef.viewport[0] = m_scPos.x;
	refdef.viewport[1] = m_scPos.y;
	refdef.viewport[2] = m_scSize.w;
	refdef.viewport[3] = m_scSize.h;
	CalcFov();

	// Each preview owns its entity. The engine-provided player-model entity is a
	// singleton and cannot represent several guide cards in the same frame.
	ent = &ent2;

	memset( ent, 0, sizeof( cl_entity_t ));

	// adjust entity params
	ent->index = 0;
	ent->curstate.body = 0;
	ent->curstate.number = 1;	// IMPORTANT: always set playerindex to 1
	ent->curstate.animtime = gpGlobals->time;	// start animation
	ent->curstate.sequence = 1;
	ent->curstate.scale = 1.0f;
	ent->curstate.frame = 0.0f;
	ent->curstate.framerate = 1.0f;
	ent->curstate.effects |= EF_FULLBRIGHT;
	ent->curstate.controller[0] = 127;
	ent->curstate.controller[1] = 127;
	ent->curstate.controller[2] = 127;
	ent->curstate.controller[3] = 127;
	ent->latched.prevcontroller[0] = 127;
	ent->latched.prevcontroller[1] = 127;
	ent->latched.prevcontroller[2] = 127;
	ent->latched.prevcontroller[3] = 127;
	ent->origin[0] = ent->curstate.origin[0] = 45.0f / tan( DEG2RAD( refdef.fov_y / 2.0f ));
	ent->origin[2] = ent->curstate.origin[2] = 2.0f;
	ent->angles[1] = ent->curstate.angles[1] = previewYaw;

	ent->player = bDrawAsPlayer; // yes, draw me as playermodel
	lastRotateTime = uiStatic.realTime;
	ApplyPreviewModel();
}

static bool SequenceNameContains( const char *label, const char *needle )
{
	if( !label || !needle || !needle[0] )
		return false;

	for( const char *start = label; *start; ++start )
	{
		const char *a = start;
		const char *b = needle;
		while( *a && *b && tolower( (unsigned char)*a ) == tolower( (unsigned char)*b ) )
		{
			++a;
			++b;
		}
		if( !*b )
			return true;
	}

	return false;
}

int CMenuPlayerModelView::FindSequence( const char *primary, const char *fallback ) const
{
	if( !ent || !ent->model || !ent->model->cache.data )
		return 0;

	studiohdr_t *header = (studiohdr_t *)ent->model->cache.data;
	if( header->numseq <= 0 || header->seqindex <= 0 )
		return 0;

	mstudioseqdesc_t *sequences = (mstudioseqdesc_t *)((byte *)header + header->seqindex);
	const char *names[2] = { primary, fallback };

	for( int pass = 0; pass < 2; ++pass )
	{
		for( int name = 0; name < 2; ++name )
		{
			if( !names[name] || !names[name][0] )
				continue;

			for( int sequence = 0; sequence < header->numseq; ++sequence )
			{
				if( pass == 0 ? !stricmp( sequences[sequence].label, names[name] )
					: SequenceNameContains( sequences[sequence].label, names[name] ) )
					return sequence;
			}
		}
	}

	return 0;
}

void CMenuPlayerModelView::FitModelToView( float framingScale )
{
	if( !ent || !ent->model )
		return;

	framingScale = bound( 0.5f, framingScale, 3.0f );
	const float centerZ = (ent->model->mins[2] + ent->model->maxs[2]) * 0.5f;
	const float halfHeight = Q_max( 4.0f, (ent->model->maxs[2] - ent->model->mins[2]) * 0.5f );
	const float halfWidth = Q_max( 4.0f, Q_max(
		Q_max( fabs( ent->model->mins[0] ), fabs( ent->model->maxs[0] ) ),
		Q_max( fabs( ent->model->mins[1] ), fabs( ent->model->maxs[1] ) ) ) );
	const float verticalDistance = halfHeight / tan( DEG2RAD( refdef.fov_y * 0.5f ) );
	const float horizontalDistance = halfWidth / tan( DEG2RAD( refdef.fov_x * 0.5f ) );
	const float distance = Q_max( verticalDistance, horizontalDistance ) * 1.25f *
		framingScale / bound( 0.25f, previewScale, 4.0f );

	ent->origin[0] = ent->curstate.origin[0] = bound( 18.0f, distance, 1800.0f );
	ent->origin[1] = ent->curstate.origin[1] = previewHorizontalOffset;
	ent->origin[2] = ent->curstate.origin[2] = -centerZ + previewVerticalOffset;
}

void CMenuPlayerModelView::SetPreviewModel( const char *path, const char *sequenceName,
	const char *fallbackSequenceName, float framingScale, int body, int skin )
{
	if( !path || !path[0] )
		return;

	Q_strncpy( previewModel, path, sizeof( previewModel ) );
	Q_strncpy( previewSequence, sequenceName ? sequenceName : "idle", sizeof( previewSequence ) );
	Q_strncpy( previewFallbackSequence, fallbackSequenceName ? fallbackSequenceName : "",
		sizeof( previewFallbackSequence ) );
	previewFramingScale = framingScale;
	previewBody = body;
	previewSkin = skin;
	previewYaw = 180.0f;
	previewAnimationStart = gpGlobals->time;
	ApplyPreviewModel();
	lastRotateTime = uiStatic.realTime;
}

void CMenuPlayerModelView::SetPreviewFraming( float scale, float horizontalOffset,
	float verticalOffset )
{
	previewScale = bound( 0.25f, scale, 4.0f );
	previewHorizontalOffset = horizontalOffset;
	previewVerticalOffset = verticalOffset;
	FitModelToView( previewFramingScale );
}

void CMenuPlayerModelView::ApplyPreviewModel()
{
	if( !ent || !previewModel[0] )
		return;

	EngFuncs::SetModel( ent, previewModel );
	ent->curstate.body = previewBody;
	ent->curstate.skin = previewSkin;
	ent->curstate.sequence = FindSequence( previewSequence,
		previewFallbackSequence[0] ? previewFallbackSequence : NULL );
	ent->curstate.frame = 0.0f;
	ent->curstate.animtime = previewAnimationStart;
	ent->curstate.framerate = 1.0f;
	ent->angles[1] = ent->curstate.angles[1] = previewYaw;
	ent->player = bDrawAsPlayer;
	FitModelToView( previewFramingScale );
}

void CMenuPlayerModelView::SetAutoRotate( bool enabled, float degreesPerSecond )
{
	autoRotate = enabled;
	autoRotateSpeed = degreesPerSecond;
	lastRotateTime = uiStatic.realTime;
}

bool CMenuPlayerModelView::KeyUp( int key )
{
	if( !ent )
		return true;

	if( UI::Key::IsLeftMouse( key ) && mouseYawControl )
		mouseYawControl = false;

	return false;
}

bool CMenuPlayerModelView::KeyDown( int key )
{
	if( !ent )
		return true;

	if( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize )
		&& !mouseYawControl )
	{
		mouseYawControl = true;
		prevCursorX =  uiStatic.cursorX;
		prevCursorY =  uiStatic.cursorY;
	}

	float yaw = previewYaw;

	if( UI::Key::IsLeftArrow( key ))
		yaw -= 10.0f;
	else if( UI::Key::IsRightArrow( key ))
		yaw += 10.0f;
	else if( UI::Key::IsEnter( key ))
		ent->curstate.sequence++;
	else return CMenuBaseItem::KeyDown( key );

	if( yaw > 180.0f ) yaw -= 360.0f;
	else if( yaw < -180.0f ) yaw += 360.0f;

	previewYaw = yaw;
	ent->angles[1] = ent->curstate.angles[1] = previewYaw;

	PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
	return true;
}


void CMenuPlayerModelView::Draw()
{
	if( autoRotate && ent )
	{
		int elapsed = uiStatic.realTime - lastRotateTime;
		if( !mouseYawControl && elapsed > 0 && elapsed < 250 )
		{
			float yaw = previewYaw + autoRotateSpeed * (elapsed / 1000.0f);
			if( yaw > 180.0f )
				yaw -= 360.0f;
			previewYaw = yaw;
			ent->angles[1] = ent->curstate.angles[1] = previewYaw;
		}
		lastRotateTime = uiStatic.realTime;
	}

	// draw the background
	UI_FillRect( m_scPos, m_scSize, backgroundColor );

	// draw the rectangle
	if( eFocusAnimation == QM_HIGHLIGHTIFFOCUS && IsCurrentSelected() )
		UI_DrawRectangleExt( m_scPos, m_scSize, colorFocus, iStrokeWidth );
	else
		UI_DrawRectangleExt( m_scPos, m_scSize, colorStroke, iStrokeWidth );

	if( ( eOverrideMode == PMV_DONTCARE && !ui_showmodels->value ) || // controlled by engine cvar
		( eOverrideMode == PMV_SHOWIMAGE ) ) // controlled by menucode
	{
		if( hPlayerImage )
		{
			EngFuncs::PIC_Set( hPlayerImage, 255, 255, 255, 255 );
			EngFuncs::PIC_DrawTrans( m_scPos, m_scSize );
		}
		else
		{
			UI_DrawString( font, m_scPos, m_scSize, "No preview", colorBase, m_scChSize, QM_CENTER, ETF_SHADOW );
		}
	}
	else
	{
		EngFuncs::ClearScene();

		if( uiStatic.enableAlphaFactor )
		{
			ent->curstate.rendermode = kRenderTransTexture;
			ent->curstate.renderamt = uiStatic.alphaFactor * 255;
		}
		else
		{
			ent->curstate.rendermode = kRenderNormal;
			ent->curstate.renderamt = 255;
		}

		if( mouseYawControl )
		{
			float diffX = uiStatic.cursorX - prevCursorX;
			if( diffX )
			{
				float yaw = previewYaw;

				yaw += diffX / uiStatic.scaleX;

				if( yaw > 180.0f )
					yaw -= 360.0f;
				else if( yaw < -180.0f )
					yaw += 360.0f;
				previewYaw = yaw;
				ent->angles[1] = ent->curstate.angles[1] = previewYaw;
			}

			prevCursorX = uiStatic.cursorX;
#if 0 // Disabled. Pitch changing is ugly
			float diffY = uiStatic.cursorY - prevCursorY;
			if( diffY )
			{
				float pitch = refdef.viewangles[2];

				pitch += diffY / uiStatic.scaleY;

				if( pitch > 180.0f )
					pitch -= 360.0f;
				else if( pitch < -180.0f )
					pitch += 360.0f;
				refdef.viewangles[2] = pitch;
				ent->angles[2] = ent->curstate.angles[2] = -pitch;
			}
#endif

			prevCursorY = uiStatic.cursorY;
		}

		// draw the player model
		EngFuncs::CL_CreateVisibleEntity( ET_NORMAL, ent );
		EngFuncs::RenderScene( &refdef );
	}
}

/*
=================
UI_PlayerSetup_CalcFov

assume refdef is valid
=================
*/
void CMenuPlayerModelView::CalcFov( )
{
	float x = refdef.viewport[2] / tan( DEG2RAD( refdef.fov_x ) * 0.5f );
	float half_fov_y = atan( refdef.viewport[3] / x );
	refdef.fov_y = RAD2DEG( half_fov_y ) * 2;
}
