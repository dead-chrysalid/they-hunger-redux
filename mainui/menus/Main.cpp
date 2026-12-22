/*
Main.cpp -- They Hunger Redux Source-style main and pause menu
*/

#include "Framework.h"
#include "SourceUI.h"
#include "Crt.h"
#include "keydefs.h"

#include <math.h>

#if XASH_RAYTRACING
bool rt_isdrawing_main = false;
#endif

// Group headings open on activation. An expanded heading is a muted label,
// without a repeat click action, button highlight, or skull.
class CSourceMenuGroup : public CSourceButton
{
public:
	CSourceMenuGroup() : m_expanded( false ) {}
	void SetExpanded( bool expanded ) { m_expanded = expanded; }
	bool KeyDown( int key ) override
	{
		return m_expanded ? UI::Key::IsLeftMouse( key ) || UI::Key::IsEnter( key ) : CSourceButton::KeyDown( key );
	}
	bool KeyUp( int key ) override
	{
		return m_expanded ? UI::Key::IsLeftMouse( key ) || UI::Key::IsEnter( key ) : CSourceButton::KeyUp( key );
	}
	void Draw() override
	{
		if( !m_expanded )
		{
			CSourceButton::Draw();
			return;
		}
		Point p = GetRenderPosition();
		const Point offset = SourceUIRenderOffset();
		// same text column as the other entries (after the ">" marker)
		p.x += offset.x + 40 * uiStatic.scaleX;
		p.y += offset.y;
		Size s = GetRenderSize();
		s.w -= 40 * uiStatic.scaleX;
		// open group: its heading stays as a quiet label above the entries
		CrtString( font, p, s, szName, CRT_COL_FAINT, m_scChSize, QM_LEFT );
	}
private:
	bool m_expanded;
};

class CMenuMain : public CMenuFramework
{
public:
	CMenuMain() : CMenuFramework( "CMenuMain" ),
		m_wallpaper( SOURCE_UI_WALLPAPER ), m_logo( "gfx/shell/tv/logo.png" ),
		m_menuPanel( SOURCE_UI_MENU_PANEL ), m_skull( SOURCE_UI_SKULL ), m_notice( SOURCE_UI_NOTIFICATION ),
		m_connected( false ), m_skullReady( false ), m_skullX( 0 ), m_skullY( 0.0f ),
		m_lastDrawTime( 0 ), m_panelX( 0 ), m_panelY( 0 ), m_panelWidth( 340 ),
		m_group( 0 ), m_rows( 0 ), m_groupY( 0 ) {}

	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;

private:
	void _Init() override;
	void _VidInit() override;
	void Layout( bool connected );
	void ConfigureButton( CSourceButton &button, const char *name, CEventCallback released );
	void UpdateSkull();
	void DrawSkull( int offsetX = 0, int offsetY = 0 );
	void DrawRootLayer( int offsetX, int offsetY, float alpha );
	void OpenGroup( int group );
	void Settings() { OpenGroup( 2 ); }
	void Exit() { OpenGroup( 3 ); }
	int GroupForItem( CMenuBaseItem *item ) const;

	CImage m_wallpaper;
	CImage m_logo;
	CImage m_menuPanel;
	CImage m_skull;
	CImage m_notice;

	CSourceButton m_resume;
	CSourceButton m_campaign;
	CSourceButton m_load, m_save;
	CSourceMenuGroup m_settings, m_exit;
	CSourceButton m_graphics;
	CSourceButton m_controls;
	CSourceButton m_audio;
	CSourceButton m_modSettings;
	CSourceButton m_quitToTitle;
	CSourceButton m_quit;

	bool m_connected;
	bool m_skullReady;
	int m_skullX;
	float m_skullY;
	int m_lastDrawTime;
	int m_panelX;
	int m_panelY;
	int m_panelWidth;
	int m_group, m_rows, m_groupY;
};

void CMenuMain::ConfigureButton( CSourceButton &button, const char *name, CEventCallback released )
{
	button.SetNameAndStatus( name, "" );
	button.SetCharSize( QM_MENUFONT );
	button.SetCompact( false );
	button.SetTextAlignment( QM_LEFT );
	button.iFlags |= QMF_NOTIFY | QMF_DROPSHADOW;
	button.onReleased = released;
	AddItem( button );
}

void CMenuMain::_Init()
{
	ConfigureButton( m_resume, "RESUME", UI_CloseMenu );
	ConfigureButton( m_campaign, "NEW GAME", UI_SourceCampaign_Menu );
	ConfigureButton( m_load, "LOAD GAME", UI_LoadGame_Menu );
	ConfigureButton( m_save, "SAVE GAME", UI_SaveGame_Menu );
	ConfigureButton( m_settings, "SETTINGS", VoidCb( &CMenuMain::Settings ) );
	ConfigureButton( m_graphics, "PICTURE", UI_SourceGraphics_Menu );
	ConfigureButton( m_controls, "CONTROLS", UI_SourceControls_Menu );
	ConfigureButton( m_audio, "SOUND", UI_SourceAudio_Menu );
	ConfigureButton( m_modSettings, "OPTIONS", UI_SourceModSettings_Menu );
	ConfigureButton( m_exit, "EXIT", VoidCb( &CMenuMain::Exit ) );
	ConfigureButton( m_quitToTitle, "QUIT TO TITLE", UI_SourceQuitToTitle_Menu );
	ConfigureButton( m_quit, "QUIT GAME", UI_SourceQuit_Menu );
}

int CMenuMain::GroupForItem( CMenuBaseItem *item ) const
{
	return item == &m_settings ? 2 : item == &m_exit && m_connected ? 3 : 0;
}

void CMenuMain::OpenGroup( int group )
{
	if( m_group == group ) return;
	m_group = group;
	Layout( CL_IsActive() );
	CalcItemsPositions();
	CalcItemsSizes();
}

void CMenuMain::Layout( bool connected )
{
	m_connected = connected;
	m_settings.SetExpanded( m_group == 2 );
	m_exit.SetExpanded( m_group == 3 );
	m_quit.SetNameAndStatus( connected ? "QUIT GAME" : "EXIT", "" );
	m_panelWidth = 560;
	m_panelX = Q_max( 72, (int)( uiStatic.width * 0.15f ) );
	// Keep the logo and its menu block together, but let the composition sit
	// lower in the frame than the first pass of the redesign.
	m_panelY = connected ? 286 : 346;

	const int rowHeight = 39;
	const int rowGap = 1;
	int row = 0;
	auto place = [&]( CSourceButton &button, bool visible, bool child = false )
	{
		button.SetVisibility( visible );
		if( visible )
		{
			button.SetRect( m_panelX + ( child ? 104 : 54 ), m_panelY + 14 + row * ( rowHeight + rowGap ),
				m_panelWidth - ( child ? 116 : 66 ), rowHeight );
			++row;
		}
	};

	place( m_resume, connected );
	place( m_campaign, true );
	place( m_load, true );
	place( m_save, connected );
	m_save.SetGrayed( !connected || gpGlobals->maxClients > 1 );
	place( m_settings, true );
	if( m_group == 2 ) m_groupY = m_panelY + 14 + row * 40;
	place( m_graphics, m_group == 2, true );
	place( m_controls, m_group == 2, true );
	place( m_audio, m_group == 2, true );
	place( m_modSettings, m_group == 2, true );
	place( m_exit, connected );
	if( m_group == 3 ) m_groupY = m_panelY + 14 + row * 40;
	place( m_quitToTitle, m_group == 3 && connected, true );
	place( m_quit, !connected || m_group == 3, connected );
	m_rows = row;

	m_skullReady = false;
}

void CMenuMain::_VidInit()
{
	Layout( CL_IsActive() );
	m_lastDrawTime = uiStatic.realTime;
}

void CMenuMain::UpdateSkull()
{
	CMenuBaseItem *focused = ItemAtCursor();
	if( !focused || focused == this || !focused->IsVisible() ||
		( m_group != 0 && GroupForItem( focused ) == m_group ) )
	{
		m_skullReady = false;
		return;
	}

	const Point focusedPos = focused->GetRenderPosition();
	const Size focusedSize = focused->GetRenderSize();
	const int skullSize = Q_max( 20, (int)( 25.0f * uiStatic.scaleY ) );
	const float targetY = focusedPos.y + ( focusedSize.h - skullSize ) * 0.5f;
	const int elapsed = bound( 0, uiStatic.realTime - m_lastDrawTime, 80 );
	const float blend = 1.0f - expf( -(float)elapsed / 48.0f );
	if( !m_skullReady )
	{
		m_skullY = targetY;
		m_skullReady = true;
	}
	else
	{
		m_skullY += ( targetY - m_skullY ) * blend;
	}

	m_skullX = focusedPos.x - skullSize - Q_max( 8, (int)( 10.0f * uiStatic.scaleX ) );
}

void CMenuMain::DrawSkull( int offsetX, int offsetY )
{
	if( !m_skullReady )
		return;
	const int skullSize = Q_max( 20, (int)( 25.0f * uiStatic.scaleY ) );
	UI_DrawPic( m_skullX + offsetX, (int)m_skullY + offsetY,
		skullSize, skullSize, uiColorWhite, m_skull, QM_DRAWTRANS );
}

void CMenuMain::DrawRootLayer( int offsetX, int offsetY, float alpha )
{
	if( alpha < 0.999f )
		UI_EnableAlphaFactor( alpha );
	const int logoWidth = 560;
	const int logoHeight = 196; // gfx/shell/tv/logo.png is 2.86:1
	const int logoY = Q_max( 24, m_panelY - logoHeight - 28 );
	const Point rootPos = m_scPos;
	UI_DrawPic( rootPos.x + (int)( ( m_panelX + 20 ) * uiStatic.scaleX ) + offsetX,
		rootPos.y + (int)( logoY * uiStatic.scaleY ) + offsetY,
		(int)( logoWidth * uiStatic.scaleX ), (int)( logoHeight * uiStatic.scaleY ),
		uiColorWhite, m_logo, QM_DRAWTRANS );
	if( m_group )
	{
		// a thin rule beside the entries of the open group
		const int count = m_group == 2 ? 4 : 2;
		Point line( rootPos.x + (int)( ( m_panelX + 84 ) * uiStatic.scaleX ) + offsetX,
			rootPos.y + (int)( ( m_groupY + 6 ) * uiStatic.scaleY ) + offsetY );
		CrtFillRect( line.x, line.y, Q_max( 1, (int)( 2 * uiStatic.scaleX ) ), ( count * 40 - 12 ) * uiStatic.scaleY,
			SourceUIColor( 236, 234, 222, 90 ) );
	}
	SourceUISetRenderOffset( offsetX, offsetY );
	CMenuFramework::Draw();
	SourceUISetRenderOffset( 0, 0 );
	if( alpha < 0.999f )
		UI_DisableAlphaFactor();
}

void CMenuMain::Draw()
{
	const bool connected = CL_IsActive();
	if( connected != m_connected )
	{
		m_group = 0;
		Layout( connected );
		CalcItemsPositions();
		CalcItemsSizes();
		SetCursorToItem( connected ? m_resume : m_campaign );
	}

#if XASH_RAYTRACING
	rt_isdrawing_main = true;
#endif

	// Keep blur active through child-window closing animations, while ignoring
	// hidden/stale stack entries left by unrelated menus.
	const bool modalOpen = WindowStack()->HasVisibleNonRootWindow();
	EngFuncs::CvarSetValue( "_rt_menu_blur",
		connected || modalOpen ? 1.0f : 0.0f ); // the console never blurs
#if XASH_RAYTRACING
	// the renderer's menu channel: snow, tracking and scanlines over the picture
	// behind the menu (tuning: Game tuning > Screen effects > VHS main/pause menu)
	EngFuncs::CvarSetValue( "_rt_menu_fx", connected ? 2.0f : 1.0f );
#endif
	if( !connected )
	{
		// no tape in: a dark channel; it sits under the renderer's snow
#if XASH_RAYTRACING
		EngFuncs::CvarSetValue( "_rt_menu_overlay", 0.0f );
#endif
		UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, SourceUIColor( 6, 7, 8, 255 ) );
#if XASH_RAYTRACING
		EngFuncs::CvarSetValue( "_rt_menu_overlay", 1.0f );
#else
		CrtStatic( 0.8f );
#endif
	}
	else
		UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, SourceUIColor( 0, 0, 0, 150 ) );
	DrawRootLayer( 0, 0, 1.0f );
	if( !modalOpen )
		CrtVcrOsd( connected );
	m_lastDrawTime = uiStatic.realTime;

#if XASH_RAYTRACING
	rt_isdrawing_main = false;
#endif
}

// WASD walks the list and Space selects, like the arrows and Enter (main and pause menu)
static int MainMenuKey( int key )
{
	switch( key )
	{
	case 'w': return K_UPARROW;
	case 's': return K_DOWNARROW;
	case 'a': return K_LEFTARROW;
	case 'd': return K_RIGHTARROW;
	case K_SPACE: return K_ENTER;
	}
	return key;
}

bool CMenuMain::KeyUp( int key )
{
	return CMenuFramework::KeyUp( MainMenuKey( key ));
}

bool CMenuMain::KeyDown( int key )
{
	key = MainMenuKey( key );
	if( m_group && ( UI::Key::IsEscape( key ) || UI::Key::IsLeftArrow( key ) ) )
	{
		const int previous = m_group;
		OpenGroup( 0 );
		SetCursorToItem( previous == 2 ? m_settings : m_exit, false );
		return true;
	}
	if( UI::Key::IsRightArrow( key ) || UI::Key::IsEnter( key ) )
	{
		const int group = GroupForItem( ItemAtCursor() );
		if( group )
		{
			OpenGroup( group );
			SetCursorToItem( group == 2 ? m_graphics : m_quitToTitle );
			return true;
		}
	}
	if( UI::Key::IsEscape( key ) )
	{
		if( CL_IsActive() )
			UI_CloseMenu();
		else
			UI_SourceQuit_Menu();
		return true;
	}
	return CMenuFramework::KeyDown( key );
}

ADD_MENU( menu_main, CMenuMain, UI_Main_Menu );
