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
#ifndef CMENUPLAYERMODELVIEW_H
#define CMENUPLAYERMODELVIEW_H

// HLSDK includes
#include "mathlib.h"
#include "const.h"
#include "keydefs.h"
#include "ref_params.h"
#include "cl_entity.h"
#include "com_model.h"
#include "entity_types.h"
// HLSDK includes end
#include "BaseItem.h"

class CMenuPlayerModelView : public CMenuBaseItem
{
public:
	CMenuPlayerModelView();
	void VidInit() override;
	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void CalcFov();
	void SetPreviewModel( const char *path, const char *sequenceName = "idle",
		const char *fallbackSequenceName = NULL, float framingScale = 1.0f,
		int body = 0, int skin = 0 );
	void SetPreviewFraming( float scale, float horizontalOffset, float verticalOffset );
	void SetAutoRotate( bool enabled, float degreesPerSecond = 18.0f );

	HIMAGE hPlayerImage;

	ref_viewpass_t refdef;
	cl_entity_t *ent;

	bool bDrawAsPlayer;

	enum
	{
		PMV_DONTCARE = 0,
		PMV_SHOWMODEL,
		PMV_SHOWIMAGE
	} eOverrideMode;


	CColor backgroundColor;
	CColor outlineFocusColor;
private:
	int FindSequence( const char *primary, const char *fallback ) const;
	void FitModelToView( float framingScale );
	void ApplyPreviewModel();

	cl_entity_t ent2;
	char previewModel[128];
	char previewSequence[64];
	char previewFallbackSequence[64];
	float previewFramingScale;
	float previewScale;
	float previewHorizontalOffset;
	float previewVerticalOffset;
	float previewYaw;
	float previewAnimationStart;
	int previewBody;
	int previewSkin;

	bool mouseYawControl;
	bool autoRotate;
	float autoRotateSpeed;
	int lastRotateTime;

	int prevCursorX, prevCursorY;
};

#endif // CMENUPLAYERMODELVIEW_H
