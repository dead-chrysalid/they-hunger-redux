/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/

#include "Framework.h"
#include "keydefs.h"
#include "SourceUI.h"
#include "Table.h"

#define MAX_CELLSTRING CS_SIZE

class CMenuLoadGame;

class CSourceDeleteSaveWindow : public CSourceWindow
{
public:
	CSourceDeleteSaveWindow( CMenuLoadGame *owner ) :
		CSourceWindow( "CSourceDeleteSaveWindow" ), m_owner( owner ), m_overwrite( false ) {}
	void Draw() override;
	void SetOverwrite( bool overwrite )
	{
		m_overwrite = overwrite;
		m_title = overwrite ? "REPLACE SAVE" : "DELETE SAVE";
		m_yes.SetNameAndStatus( overwrite ? "REPLACE" : "DELETE", "" );
	}

private:
	void _Init() override;
	void Confirm();

	CSourceButton m_yes;
	CSourceButton m_no;
	CMenuLoadGame *m_owner;
	bool m_overwrite;
};

class CMenuSavePreview : public CMenuBaseItem
{
public:
	CMenuSavePreview() : CMenuBaseItem(), fallback( "{GRAF001" )
	{
		iFlags = QMF_INACTIVE;
	}

	void Draw() override;

	CImage fallback;
};

class CMenuSavesListModel : public CMenuBaseModel
{
public:
	CMenuSavesListModel( CMenuLoadGame *parent ) : parent( parent ), m_iNumItems( 0 ) { }

	void Update() override;
	int GetColumns() const override
	{
		// time, name, gametime
		return 3;
	}
	int GetRows() const override
	{
		return m_iNumItems;
	}
	const char *GetCellText( int line, int column ) override
	{
		return m_szCells[line][column];
	}
	unsigned int GetAlignmentForColumn(int column) const override
	{
		if( column == 2 )
			return QM_RIGHT;
		return QM_LEFT;
	}
	void OnDeleteEntry( int line ) override;

	char		saveName[UI_MAXGAMES][CS_SIZE];
	char		delName[UI_MAXGAMES][CS_SIZE];

private:
	CMenuLoadGame *parent;
	char		m_szCells[UI_MAXGAMES][3][MAX_CELLSTRING];
	int			m_iNumItems;
};

class CMenuLoadGame : public CSourceWindow
{
public:
	CMenuLoadGame() : CSourceWindow( "CMenuLoadGame" ), m_fSaveMode( false ),
		savesListModel( this ), deleteConfirm( this ) { hintText[0] = 0; }

	// true to turn this menu into save mode, false to turn into load mode
	void SetSaveMode( bool saveMode );
	bool IsSaveMode() { return m_fSaveMode; }
	void UpdateList()
	{
		savesListModel.Update();
		savesList.SetCurrentIndex( 0 );
		UpdateGame();
		SetCursorToItem( savesList );
	}
	void Draw() override;

private:
	void _Init( void );

	void LoadGame();
	void SaveGame();
	void ConfirmSave();
	void UpdateGame();
	void DeleteGame();
	void ConfirmDelete();

	CSourceButton load;
	CSourceButton save;
	CSourceButton remove;

	CMenuTable	savesList;

	CMenuSavePreview	levelShot;
	bool m_fSaveMode;
	char		hintText[MAX_HINT_TEXT];

	CMenuSavesListModel savesListModel;
	CSourceDeleteSaveWindow deleteConfirm;

	friend class CMenuSavesListModel;
	friend class CSourceDeleteSaveWindow;
};

void CMenuSavePreview::Draw()
{
	SourceUIDrawPanel( m_scPos, m_scSize, 205 );
	const int inset = Q_max( 1, (int)uiStatic.scaleY );
	Point imagePos( m_scPos.x + inset, m_scPos.y + inset );
	Size imageSize( m_scSize.w - inset * 2, m_scSize.h - inset * 2 );
	if( szName && *szName )
	{
		char saveshot[128];

		snprintf( saveshot, sizeof( saveshot ),
				  "save/%s.bmp", szName );

		if( EngFuncs::FileExists( saveshot ))
			UI_DrawPic( imagePos, imageSize, uiColorWhite, saveshot );
		else
			UI_DrawPic( imagePos, imageSize, uiColorWhite, fallback, QM_DRAWADDITIVE );
	}
	else
		UI_DrawPic( imagePos, imageSize, uiColorWhite, fallback, QM_DRAWADDITIVE );

	UI_DrawRectangleExt( m_scPos, m_scSize, uiColorWhite, inset );
}

/*
=================
CMenuSavesListModel::Update
=================
*/
void CMenuSavesListModel::Update( void )
{
	char	comment[256];
	char	**filenames;
	int	i = 0, j, numFiles;
	memset( saveName, 0, sizeof( saveName ) );
	memset( delName, 0, sizeof( delName ) );
	memset( m_szCells, 0, sizeof( m_szCells ) );

	filenames = EngFuncs::GetFilesList( "save/*.sav", &numFiles, TRUE );

	// sort the saves in reverse order (oldest past at the end)
	qsort( filenames, numFiles, sizeof( char* ), (cmpfunc)COM_CompareSaves );

	if( parent->IsSaveMode() && CL_IsActive() )
	{
		// create new entry for current save game
		Q_strncpy( saveName[i], "new", CS_SIZE ); // special name, handled in SV_Save_f
		Q_strncpy( delName[i], "", CS_SIZE );
		strcpy( m_szCells[i][0], L( "GameUI_SaveGame_Current" ) );
		strcpy( m_szCells[i][1], L( "GameUI_SaveGame_NewSavedGame" ) );
		strcpy( m_szCells[i][2], L( "GameUI_SaveGame_New" ) );
		i++;
	}

	for ( j = 0; j < numFiles; i++, j++ )
	{
		if( i >= UI_MAXGAMES ) break;

		if( !EngFuncs::GetSaveComment( filenames[j], comment ))
		{
			if( comment[0] )
			{
				// get name string even if not found - SV_GetComment can be mark saves
				// as <CORRUPTED> <OLD VERSION> etc
				Q_strncpy( m_szCells[i][0], comment, MAX_CELLSTRING );
				m_szCells[i][1][0] = 0;
				m_szCells[i][2][0] = 0;
				COM_FileBase( filenames[j], saveName[i] );
				COM_FileBase( filenames[j], delName[i] );
			}
			continue;
		}

		// strip path, leave only filename (empty slots doesn't have savename)
		COM_FileBase( filenames[j], saveName[i] );
		COM_FileBase( filenames[j], delName[i] );

		// they are defined by comment string format
		const char *time = comment + CS_SIZE;
		const char *date = comment + CS_SIZE + CS_TIME;
		const char *elapsedTime = comment + CS_SIZE + CS_TIME * 2;

		char *title = comment;
		char type[CS_SIZE] = {}, *p = nullptr;
		const char *translated_title = nullptr;

		// if comments begin with [ and there is second ]
		if( comment[0] == '[' && ( p = strchr( comment, ']' )))
		{
			title = p + 1;
			Q_strncpy( type, comment, title - comment + 1 );
		}

		if( *title == '#' )
		{
			// strip everything after first space
			char s[CS_SIZE];

			p = strchr( title, ' ' );

			size_t len = p ? (p - title + 1) : ( CS_SIZE - ( title - comment ));

			Q_strncpy( s, title, len );
			translated_title = L( s );
		}
		else
		{
			translated_title = title;
		}

		// fill save desc
		snprintf( m_szCells[i][0], MAX_CELLSTRING, "%s %s", time, date );
		snprintf( m_szCells[i][1], MAX_CELLSTRING, "%s%s", type, translated_title );
		Q_strncpy( m_szCells[i][2], elapsedTime, MAX_CELLSTRING );

	}

	m_iNumItems = i;

	if ( saveName[0][0] == 0 )
	{
		parent->load.SetGrayed( true );
	}
	else
	{
		parent->levelShot.szName = saveName[0];
		parent->load.SetGrayed( false );
	}

	if ( saveName[0][0] == 0 || !CL_IsActive() )
		parent->save.SetGrayed( true );
	else parent->save.SetGrayed( false );

	if ( delName[0][0] == 0 )
		parent->remove.SetGrayed( true );
	else parent->remove.SetGrayed( false );
}

void CMenuSavesListModel::OnDeleteEntry(int line)
{
	parent->ConfirmDelete();
}

/*
=================
UI_LoadGame_Init
=================
*/
void CMenuLoadGame::_Init( void )
{
	Configure( "LOAD GAME", 1040, 650 );
	AddChrome();

	save.SetNameAndStatus( L( "GameUI_Save" ), L( "Save current game" ) );
	save.onReleased = VoidCb( &CMenuLoadGame::ConfirmSave );
	save.SetRect( 690, 382, 310, 44 );
	save.iFlags |= QMF_NOTIFY;

	load.SetNameAndStatus( L( "GameUI_Load" ), L( "Load saved game" ) );
	load.onReleased = VoidCb( &CMenuLoadGame::LoadGame );
	load.SetRect( 690, 382, 310, 44 );
	load.iFlags |= QMF_NOTIFY;

	remove.SetNameAndStatus( L( "Delete" ), L( "Delete saved game" ) );
	remove.onReleased = VoidCb( &CMenuLoadGame::ConfirmDelete );
	remove.SetRect( 690, 438, 310, 44 );
	remove.iFlags |= QMF_NOTIFY;

	savesList.szName = hintText;
	savesList.onChanged = VoidCb( &CMenuLoadGame::UpdateGame );
	savesList.SetupColumn( 0, L( "GameUI_Time" ), 0.30f );
	savesList.SetupColumn( 1, L( "GameUI_Game" ), 0.55f );
	savesList.SetupColumn( 2, "ELAPSED", 0.15f );

	savesList.SetModel( &savesListModel );
	savesList.SetCharSize( QM_SMALLFONT );
	savesList.SetModernStyle( true, 32 );
	savesList.SetRect( 34, 84, 620, 520 );
	savesList.bShowScrollBar = false;
	savesList.iBackgroundColor = SourceUIColor( 5, 5, 6, 185 );
	savesList.iHeaderColor = SourceUIColor( 255, 255, 255, 24 );

	levelShot.SetRect( 690, 84, 310, 233 );

	AddItem( load );
	AddItem( save );
	AddItem( remove );
	AddItem( levelShot );
	AddItem( savesList );
}

void CMenuLoadGame::LoadGame()
{
	const int row = savesList.GetCurrentIndex();
	if( row < 0 || row >= savesListModel.GetRows() ) return;
	const char *saveName = savesListModel.saveName[row];
	if( saveName[0] )
	{
		char	cmd[128];
		sprintf( cmd, "load \"%s\"\n", saveName );

		EngFuncs::StopBackgroundTrack( );

		EngFuncs::ClientCmd( FALSE, cmd );

		UI_CloseMenu();
	}
}

void CMenuLoadGame::SaveGame()
{
	const int row = savesList.GetCurrentIndex();
	if( !CL_IsActive() || gpGlobals->maxClients > 1 || row < 0 || row >= savesListModel.GetRows() ) return;
	const char *saveName = savesListModel.saveName[row];
	if( saveName[0] )
	{
		char	cmd[128];

		sprintf( cmd, "save/%s.bmp", saveName );
		EngFuncs::PIC_Free( cmd );

		sprintf( cmd, "save \"%s\"\n", saveName );
		EngFuncs::ClientCmd( FALSE, cmd );

		UI_CloseMenu();
	}
}

void CMenuLoadGame::UpdateGame()
{
	const int row = savesList.GetCurrentIndex();
	const bool valid = row >= 0 && row < savesListModel.GetRows() && savesListModel.saveName[row][0];
	load.SetGrayed( !valid );
	save.SetGrayed( !valid || !CL_IsActive() || gpGlobals->maxClients > 1 );
	if( !valid )
	{
		remove.SetGrayed( true );
		levelShot.szName = NULL;
		return;
	}
	// first item is for creating new saves
	if( IsSaveMode() && row == 0 )
	{
		remove.SetGrayed( true );
		levelShot.szName = NULL;
	}
	else
	{
		remove.SetGrayed( false );
		levelShot.szName = savesListModel.saveName[row];
	}
}

void CMenuLoadGame::DeleteGame()
{
	const int row = savesList.GetCurrentIndex();
	if( row < 0 || row >= savesListModel.GetRows() ) return;
	const char *delName = savesListModel.delName[row];

	if( delName[0] )
	{
		char	cmd[128];
		sprintf( cmd, "killsave \"%s\"\n", delName );

		EngFuncs::ClientCmd( TRUE, cmd );

		sprintf( cmd, "save/%s.bmp", delName );
		EngFuncs::PIC_Free( cmd );

		savesListModel.Update();
		savesList.SetCurrentIndex( Q_max( 0, Q_min( row, savesListModel.GetRows() - 1 ) ) );
		UpdateGame();
	}
}

void CMenuLoadGame::ConfirmDelete()
{
	const int row = savesList.GetCurrentIndex();
	if( row < 0 || row >= savesListModel.GetRows() || !savesListModel.delName[row][0] )
		return;
	deleteConfirm.Show();
	deleteConfirm.SetOverwrite( false );
}

void CMenuLoadGame::ConfirmSave()
{
	const int row = savesList.GetCurrentIndex();
	if( row < 0 || row >= savesListModel.GetRows() || !CL_IsActive() ) return;
	if( !savesListModel.delName[row][0] ) { SaveGame(); return; }
	deleteConfirm.Show();
	deleteConfirm.SetOverwrite( true );
}

void CSourceDeleteSaveWindow::_Init()
{
	Configure( "DELETE SAVE", 560, 250 );
	AddChrome();
	m_yes.SetNameAndStatus( "DELETE", "" );
	m_yes.SetRect( 58, 166, 190, 44 );
	m_yes.onReleased = VoidCb( &CSourceDeleteSaveWindow::Confirm );
	AddItem( m_yes );
	m_no.SetNameAndStatus( "CANCEL", "" );
	m_no.SetRect( 312, 166, 190, 44 );
	m_no.onReleased = VoidCb( &CSourceWindow::CloseWindow );
	AddItem( m_no );
}

void CSourceDeleteSaveWindow::Draw()
{
	CSourceWindow::Draw();
	Point pos( m_scPos.x + 32 * uiStatic.scaleX, m_scPos.y + 78 * uiStatic.scaleY );
	Size size( m_scSize.w - 64 * uiStatic.scaleX, 62 * uiStatic.scaleY );
	UI_DrawString( uiStatic.hDefaultFont, pos, size,
		m_overwrite ? "Replace this save with your current progress?" : "Delete the selected saved game?",
		uiColorWhite, uiMediumFontSize * uiStatic.scaleY, QM_CENTER, ETF_FORCECOL );
}

void CSourceDeleteSaveWindow::Confirm()
{
	if( m_overwrite )
	{
		CloseWindow();
		m_owner->SaveGame();
	}
	else
	{
		m_owner->DeleteGame();
		CloseWindow();
	}
}

void CMenuLoadGame::SetSaveMode(bool saveMode)
{
	m_fSaveMode = saveMode;
	if( saveMode )
	{
		m_title = "SAVE GAME";
		save.SetVisibility( true );
		load.SetVisibility( false );
		szName = "CMenuSaveGame";
	}
	else
	{
		m_title = "LOAD GAME";
		save.SetVisibility( false );
		load.SetVisibility( true );
		szName = "CMenuLoadGame";
	}
}

void CMenuLoadGame::Draw()
{
	CSourceWindow::Draw();
	Point pos( m_scPos.x + 690 * uiStatic.scaleX, m_scPos.y + 500 * uiStatic.scaleY );
	const char *saveHelp[] = { "Select New Saved Game to", "create a save, or choose an", "existing entry to replace it." };
	const char *loadHelp[] = { "Choose a saved game to", "continue your journey." };
	const int lineCount = IsSaveMode() ? 3 : 2;
	for( int i = 0; i < lineCount; ++i )
	{
		UI_DrawString( uiStatic.hDefaultFont, pos, Size( 310 * uiStatic.scaleX, 24 * uiStatic.scaleY ),
			IsSaveMode() ? saveHelp[i] : loadHelp[i],
			SourceUIColor( 180, 180, 176 ), uiSmallFontSize * uiStatic.scaleY, QM_LEFT, ETF_FORCECOL );
		pos.y += 28 * uiStatic.scaleY;
	}
	if( !savesListModel.GetRows() )
	{
		pos = Point( m_scPos.x + 58 * uiStatic.scaleX, m_scPos.y + 210 * uiStatic.scaleY );
		UI_DrawString( uiStatic.hDefaultFont, pos, Size( 572 * uiStatic.scaleX, 28 * uiStatic.scaleY ),
			"No saved games yet.",
			SourceUIColor( 190, 190, 184 ), uiMediumFontSize * uiStatic.scaleY, QM_CENTER, ETF_FORCECOL );
		pos.y += 36 * uiStatic.scaleY;
		UI_DrawString( uiStatic.hDefaultFont, pos, Size( 572 * uiStatic.scaleX, 28 * uiStatic.scaleY ),
			"Start an episode from Campaign to begin.",
			SourceUIColor( 190, 190, 184 ), uiMediumFontSize * uiStatic.scaleY, QM_CENTER, ETF_FORCECOL );
	}
}

static CMenuLoadGame *menu_loadgame = NULL;

/*
=================
UI_LoadGame_Precache
=================
*/
void UI_LoadSaveGame_Precache( void )
{
	menu_loadgame = new CMenuLoadGame();
}

void UI_LoadSaveGame_Menu( bool saveMode )
{
	if( gMenu.m_gameinfo.gamemode == GAME_MULTIPLAYER_ONLY )
	{
		// completely ignore save\load menus for multiplayer_only
		return;
	}

	if( !EngFuncs::CheckGameDll( )) return;
	if( saveMode && ( !CL_IsActive() || gpGlobals->maxClients > 1 ) ) return;

	menu_loadgame->Show();
	menu_loadgame->SetSaveMode( saveMode );
	menu_loadgame->UpdateList();
}

void UI_LoadSaveGame_Shutdown( void )
{
	delete menu_loadgame;
}

/*
=================
UI_LoadGame_Menu
=================
*/
void UI_LoadGame_Menu( void )
{
	UI_LoadSaveGame_Menu( false );
}

void UI_SaveGame_Menu( void )
{
	UI_LoadSaveGame_Menu( true );
}
ADD_MENU4( menu_loadgame, UI_LoadSaveGame_Precache, UI_LoadGame_Menu, UI_LoadSaveGame_Shutdown );
ADD_MENU4( menu_savegame, NULL, UI_SaveGame_Menu, NULL );
