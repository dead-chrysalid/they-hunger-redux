// gl_budget.h - how many pieces of geometry a frame has, see gl_budget.c
#pragma once
qboolean R_BudgetPiece( const RgMeshInfo *mesh, const RgMeshPrimitiveInfo *piece );	// false: leave it out
void R_BudgetFrame( void );		// before the frame is drawn by the renderer
void R_Pieces_f( void );
