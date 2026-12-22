/*
gl_skel_debug.c - joints, hitboxes and names drawn over the picture

r_skel_debug adds up: 1 joints, 2 hitboxes, 4 attachments, 8 names.
Lines are collected while the models are set up and drawn with the HUD, so
they show through everything and take no part in the lighting.

Joints are shown as drawn. Hitboxes are where the game tests bullets: without
the client's fades, layers and springs.
*/
#include "gl_local.h"
#include "studio.h"
#include "gl_skel.h"

#define SKEL_DEBUG_LINES	8192
#define SKEL_DEBUG_TEXTS	512
#define SKEL_DEBUG_ENTITIES	128
#define SKEL_DEBUG_RANGE	1500.0f

typedef struct
{
	vec3_t	a, b;
	byte	color[4];
} skel_line_t;

typedef struct
{
	vec3_t	place;
	int	row;
	byte	color[4];
	char	text[96];
} skel_text_t;

cvar_t	*r_skel_debug;

static skel_line_t	lines[SKEL_DEBUG_LINES];
static skel_text_t	texts[SKEL_DEBUG_TEXTS];
static const cl_entity_t	*seen[SKEL_DEBUG_ENTITIES];
static int	numlines, numtexts, numseen;

// in the order of the hitgroups: generic, head, chest, stomach, left arm, right arm, left leg, right leg
static const byte	groupcolor[8][4] =
{
	{ 200, 200, 200, 255 }, { 255, 70, 60, 255 }, { 255, 210, 50, 255 }, { 110, 230, 80, 255 },
	{ 70, 200, 255, 255 }, { 80, 120, 255, 255 }, { 220, 110, 255, 255 }, { 255, 130, 200, 255 },
};

static void R_SkelDebugLine( const vec3_t a, const vec3_t b, const byte *color )
{
	skel_line_t	*line = &lines[numlines];

	if( numlines == SKEL_DEBUG_LINES ) return;
	VectorCopy( a, line->a );
	VectorCopy( b, line->b );
	memcpy( line->color, color, 4 );
	numlines++;
}

static void R_SkelDebugText( const vec3_t place, int row, const byte *color, const char *text )
{
	skel_text_t	*out = &texts[numtexts];

	if( numtexts == SKEL_DEBUG_TEXTS ) return;
	VectorCopy( place, out->place );
	out->row = row;
	memcpy( out->color, color, 4 );
	Q_strncpy( out->text, text, sizeof( out->text ));
	numtexts++;
}

void R_SkelDebugAdd( const cl_entity_t *e, const studiohdr_t *hdr, float frame, const matrix3x4 *shown, const matrix3x4 *traced )
{
	static const byte	jointcolor[4] = { 255, 170, 40, 255 }, rootcolor[4] = { 255, 60, 60, 255 }, white[4] = { 255, 255, 255, 255 };
	static const byte	axiscolor[3][4] = {{ 255, 60, 60, 255 }, { 60, 255, 60, 255 }, { 90, 130, 255, 255 }};
	static const int	edges[12][2] = {{ 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }};
	const int		mode = (int)r_skel_debug->value;
	const mstudiobone_t	*bone = SKEL_DATA( hdr, mstudiobone_t, hdr->boneindex );
	const mstudiobbox_t	*box = SKEL_DATA( hdr, mstudiobbox_t, hdr->hitboxindex );
	const mstudioattachment_t	*attachment = SKEL_DATA( hdr, mstudioattachment_t, hdr->attachmentindex );
	const mstudioseqdesc_t	*desc = SKEL_DATA( hdr, mstudioseqdesc_t, hdr->seqindex ) + e->curstate.sequence;
	vec3_t	a, b, corner[8], local;
	int	i, k;

	if( e == gEngfuncs.GetViewModel( ))
		return;
	if( RP_LOCALCLIENT( e ) && !ENGINE_GET_PARM( PARM_THIRDPERSON ))
		return;	// the own body is only there for its shadow
	if( hdr->numbones < 2 && hdr->numseq < 2 && !Skel_FromStudio( hdr ))
		return;	// trees and other plain props
	VectorSubtract( e->origin, RI.vieworg, a );
	if( VectorLength( a ) > SKEL_DEBUG_RANGE ) return;
	for( i = 0; i < numseen; i++ )
		if( seen[i] == e ) return;	// one model may be set up several times
	if( numseen < SKEL_DEBUG_ENTITIES ) seen[numseen++] = e;

	for( i = 0; i < hdr->numbones; i++ )
	{
		Matrix3x4_OriginFromMatrix( shown[i], a );
		if( FBitSet( mode, 1 ))
		{
			if( bone[i].parent >= 0 )
			{
				Matrix3x4_OriginFromMatrix( shown[bone[i].parent], b );
				R_SkelDebugLine( a, b, jointcolor );
			}
			// a small cross marks the joint itself
			for( k = 0; k < 3; k++ )
			{
				VectorCopy( a, local );
				VectorCopy( a, b );
				local[k] -= 0.6f;
				b[k] += 0.6f;
				R_SkelDebugLine( local, b, bone[i].parent >= 0 ? white : rootcolor );
			}
		}
		if( FBitSet( mode, 8 )) R_SkelDebugText( a, 0, white, bone[i].name );
	}

	for( i = 0; FBitSet( mode, 2 ) && i < hdr->numhitboxes; i++ )
	{
		for( k = 0; k < 8; k++ )
		{
			local[0] = ( k & 1 ) ? box[i].bbmax[0] : box[i].bbmin[0];
			local[1] = ( k & 2 ) ? box[i].bbmax[1] : box[i].bbmin[1];
			local[2] = ( k & 4 ) ? box[i].bbmax[2] : box[i].bbmin[2];
			Matrix3x4_VectorTransform( traced[box[i].bone], local, corner[k] );
		}
		for( k = 0; k < 12; k++ )
			R_SkelDebugLine( corner[edges[k][0]], corner[edges[k][1]], groupcolor[bound( 0, box[i].group, 7 )] );
	}

	for( i = 0; FBitSet( mode, 4 ) && i < hdr->numattachments; i++ )
	{
		Matrix3x4_VectorTransform( shown[attachment[i].bone], attachment[i].org, a );
		for( k = 0; k < 3; k++ )
		{
			VectorSet( local, shown[attachment[i].bone][0][k], shown[attachment[i].bone][1][k], shown[attachment[i].bone][2][k] );
			VectorMA( a, 4.0f, local, b );
			R_SkelDebugLine( a, b, axiscolor[k] );
		}
		R_SkelDebugText( a, 1, axiscolor[1], Skel_FromStudio( hdr ) && attachment[i].unused[0] ? attachment[i].unused : va( "attachment %d", i ));
	}

	// what it is doing, above it
	VectorCopy( e->origin, a );
	a[2] += Q_max( hdr->bbmax[2], 16.0f ) + 8.0f;
	R_SkelDebugText( a, 0, white, va( "%d: %s", e->index, e->model->name ));
	R_SkelDebugText( a, 1, white, va( "%s  %.2f / %.2f s", desc->label, frame / desc->fps, ( desc->numframes - 1 ) / desc->fps ));
}

static qboolean R_SkelDebugProject( const vec3_t point, float *screen )
{
	return !TriWorldToScreen( point, screen );	// true is behind the viewer
}

// needs the 2D projection
void R_SkelDebugDraw( void )
{
	const float	width = Q_max( 1.0f, gpGlobals->height / 720.0f ) * 0.5f;
	vec3_t	a, b;
	int	i, charheight = 0;

	if( !numlines && !numtexts )
	{
		numseen = 0;
		return;
	}

	pglDisable( GL_TEXTURE_2D );
	pglEnable( GL_BLEND );
	pglTexEnvi( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
	pglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
	for( i = 0; i < numlines; i++ )
	{
		float	x, y, length;

		if( !R_SkelDebugProject( lines[i].a, a ) || !R_SkelDebugProject( lines[i].b, b ))
			continue;
		x = b[0] - a[0];
		y = b[1] - a[1];
		length = sqrtf( x * x + y * y );
		if( length < 0.01f ) continue;
		x *= width / length;
		y *= width / length;

		pglColor4ub( lines[i].color[0], lines[i].color[1], lines[i].color[2], 255 );
		pglBegin( GL_QUADS );
		pglVertex2f( a[0] + y, a[1] - x );
		pglVertex2f( b[0] + y, b[1] - x );
		pglVertex2f( b[0] - y, b[1] + x );
		pglVertex2f( a[0] - y, a[1] + x );
		pglEnd();
	}
	pglColor4ub( 255, 255, 255, 255 );
	pglEnable( GL_TEXTURE_2D );
	pglDisable( GL_BLEND );

	gEngfuncs.Con_DrawStringLen( NULL, NULL, &charheight );
	for( i = 0; i < numtexts; i++ )
	{
		rgba_t	color;

		if( !R_SkelDebugProject( texts[i].place, a )) continue;
		memcpy( color, texts[i].color, 4 );
		gEngfuncs.Con_DrawString( (int)a[0] + 3, (int)a[1] + texts[i].row * charheight, texts[i].text, color );
	}
	numlines = numtexts = numseen = 0;
}
