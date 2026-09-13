/*
Main.cpp -- They Still Hunger Source-style main and pause menu
*/

#include "Framework.h"
#include "SourceUI.h"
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
		p.x += offset.x + 12 * uiStatic.scaleX;
		p.y += offset.y;
		Size s = GetRenderSize();
		s.w -= 24 * uiStatic.scaleX;
		UI_DrawString( font, p, s, szName,
			SourceUIColor( 180, 180, 176 ),
			m_scChSize, QM_LEFT, ETF_FORCECOL | ETF_SHADOW );
	}
private:
	bool m_expanded;
};

class CMenuMain : public CMenuFramework
{
public:
	CMenuMain() : CMenuFramework( "CMenuMain" ),
		m_wallpaper( SOURCE_UI_WALLPAPER ), m_logo( SOURCE_UI_LOGO ),
		m_menuPanel( SOURCE_UI_MENU_PANEL ), m_skull( SOURCE_UI_SKULL ), m_notice( SOURCE_UI_NOTIFICATION ),
		m_connected( false ), m_skullReady( false ), m_skullX( 0 ), m_skullY( 0.0f ),
		m_lastDrawTime( 0 ), m_panelX( 0 ), m_panelY( 0 ), m_panelWidth( 340 ),
		m_pendingGuide( GUIDE_NONE ), m_blackFrameDrawn( false ), m_group( 0 ), m_rows( 0 ), m_groupY( 0 ) {}

	bool KeyDown( int key ) override;
	void Draw() override;

private:
	void _Init() override;
	void _VidInit() override;
	void Layout( bool connected );
	void ConfigureButton( CSourceButton &button, const char *name, CEventCallback released );
	void UpdateSkull();
	void DrawSkull( int offsetX = 0, int offsetY = 0 );
	void DrawRootLayer( int offsetX, int offsetY, float alpha );
	void OpenWeaponGuide();
	void OpenBestiary();
	void BeginGuideTransition( int guide );
	bool DrawGuideTransition();
	void OpenGroup( int group );
	void Guides() { OpenGroup( 1 ); }
	void Settings() { OpenGroup( 2 ); }
	void Exit() { OpenGroup( 3 ); }
	int GroupForItem( CMenuBaseItem *item ) const;

	enum PendingGuide
	{
		GUIDE_NONE = 0,
		GUIDE_WEAPONS,
		GUIDE_BESTIARY
	};

	CImage m_wallpaper;
	CImage m_logo;
	CImage m_menuPanel;
	CImage m_skull;
	CImage m_notice;

	CSourceButton m_resume;
	CSourceButton m_campaign;
	CSourceButton m_load, m_save;
	CSourceMenuGroup m_guides, m_settings, m_exit;
	CSourceButton m_weaponGuide;
	CSourceButton m_bestiary;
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
	int m_pendingGuide;
	bool m_blackFrameDrawn;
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
	ConfigureButton( m_campaign, "CAMPAIGN", UI_SourceCampaign_Menu );
	ConfigureButton( m_load, "LOAD GAME", UI_LoadGame_Menu );
	ConfigureButton( m_save, "SAVE GAME", UI_SaveGame_Menu );
	ConfigureButton( m_guides, "GUIDES", VoidCb( &CMenuMain::Guides ) );
	ConfigureButton( m_weaponGuide, "WEAPON GUIDE", VoidCb( &CMenuMain::OpenWeaponGuide ) );
	m_weaponGuide.SetNotificationCvar( "sh_guide_weapons_notice" );
	ConfigureButton( m_bestiary, "BESTIARY", VoidCb( &CMenuMain::OpenBestiary ) );
	m_bestiary.SetNotificationCvar( "sh_bestiary_notice" );
	ConfigureButton( m_settings, "SETTINGS", VoidCb( &CMenuMain::Settings ) );
	ConfigureButton( m_graphics, "GRAPHICS", UI_SourceGraphics_Menu );
	ConfigureButton( m_controls, "CONTROLS", UI_SourceControls_Menu );
	ConfigureButton( m_audio, "AUDIO", UI_SourceAudio_Menu );
	ConfigureButton( m_modSettings, "MOD SETTINGS", UI_SourceModSettings_Menu );
	ConfigureButton( m_exit, "EXIT", VoidCb( &CMenuMain::Exit ) );
	ConfigureButton( m_quitToTitle, "QUIT TO TITLE", UI_SourceQuitToTitle_Menu );
	ConfigureButton( m_quit, "QUIT GAME", UI_SourceQuit_Menu );
}

int CMenuMain::GroupForItem( CMenuBaseItem *item ) const
{
	return item == &m_guides ? 1 : item == &m_settings ? 2 : item == &m_exit && m_connected ? 3 : 0;
}

void CMenuMain::OpenGroup( int group )
{
	if( m_group == group ) return;
	m_group = group;
	Layout( CL_IsActive() );
	CalcItemsPositions();
	CalcItemsSizes();
}

void CMenuMain::BeginGuideTransition( int guide )
{
	if( !CL_IsActive() )
	{
		if( guide == GUIDE_WEAPONS )
			UI_WeaponGuide_Menu();
		else
			UI_Bestiary_Menu();
		return;
	}

	m_pendingGuide = guide;
	m_blackFrameDrawn = false;
#if XASH_RAYTRACING
	EngFuncs::CvarSetValue( "_rt_menu_blur", 0.0f );
#endif
}

void CMenuMain::OpenWeaponGuide()
{
	BeginGuideTransition( GUIDE_WEAPONS );
}

void CMenuMain::OpenBestiary()
{
	BeginGuideTransition( GUIDE_BESTIARY );
}

bool CMenuMain::DrawGuideTransition()
{
	if( m_pendingGuide == GUIDE_NONE )
		return false;

#if XASH_RAYTRACING
	EngFuncs::CvarSetValue( "_rt_menu_blur", 0.0f );
#endif
	UI_FillRect( 0, 0, ScreenWidth, ScreenHeight,
		SourceUIColor( 0, 0, 0, 255 ) );

	if( !m_blackFrameDrawn )
	{
		m_blackFrameDrawn = true;
		return true;
	}

	const int guide = m_pendingGuide;
	m_pendingGuide = GUIDE_NONE;
	m_blackFrameDrawn = false;
	if( guide == GUIDE_WEAPONS )
		UI_WeaponGuide_Menu();
	else
		UI_Bestiary_Menu();
	return true;
}

void CMenuMain::Layout( bool connected )
{
	m_connected = connected;
	m_guides.SetExpanded( m_group == 1 );
	m_settings.SetExpanded( m_group == 2 );
	m_exit.SetExpanded( m_group == 3 );
	m_quit.SetNameAndStatus( connected ? "QUIT GAME" : "EXIT", "" );
	m_panelWidth = 380;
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
	place( m_guides, true );
	if( m_group == 1 ) m_groupY = m_panelY + 14 + row * 40;
	place( m_weaponGuide, m_group == 1, true );
	place( m_bestiary, m_group == 1, true );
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

	const int logoWidth = 650;
	const int logoHeight = 234;
	const int logoY = Q_max( 24, m_panelY - logoHeight - 16 );
	const Point rootPos = m_scPos;
	UI_DrawPic( rootPos.x + (int)( m_panelX * uiStatic.scaleX ) + offsetX,
		rootPos.y + (int)( logoY * uiStatic.scaleY ) + offsetY,
		(int)( logoWidth * uiStatic.scaleX ), (int)( logoHeight * uiStatic.scaleY ),
		uiColorWhite, m_logo, QM_DRAWTRANS );

	const int visibleRows = m_rows;
	Point panelPos( rootPos.x + (int)( m_panelX * uiStatic.scaleX ) + offsetX,
		rootPos.y + (int)( m_panelY * uiStatic.scaleY ) + offsetY );
	Size panelSize( (int)( m_panelWidth * uiStatic.scaleX ),
		(int)( ( 28 + visibleRows * 40 ) * uiStatic.scaleY ) );
	if( m_menuPanel.IsValid() )
		UI_DrawPic( panelPos, panelSize, SourceUIColor( 255, 255, 255, 225 ), m_menuPanel, QM_DRAWTRANS );
	else
		SourceUIDrawPanel( panelPos, panelSize, 205 );

	if( m_group )
	{
		const int count = m_group == 2 ? 4 : 2;
		Point line( rootPos.x + (int)( ( m_panelX + 54 ) * uiStatic.scaleX ) + offsetX,
			rootPos.y + (int)( m_groupY * uiStatic.scaleY ) + offsetY );
		UI_FillRect( line, Size( Q_max( 2, (int)( 3 * uiStatic.scaleX ) ), count * 40 * uiStatic.scaleY ),
			SourceUIColor( 130, 37, 32, 230 ) );
	}

	SourceUISetRenderOffset( offsetX, offsetY );
	CMenuFramework::Draw();
	SourceUISetRenderOffset( 0, 0 );
	DrawSkull( offsetX, offsetY );
	// Keep the same yellow guide notice on the collapsed heading.
	if( m_group != 1 && ( EngFuncs::GetCvarFloat( "sh_guide_weapons_notice" ) > 0 ||
		EngFuncs::GetCvarFloat( "sh_bestiary_notice" ) > 0 ) )
	{
		Point notice = m_guides.GetRenderPosition();
		const int size = Q_max( 14, (int)( 18 * uiStatic.scaleY ) );
		notice.x += m_guides.GetRenderSize().w - size - 6 * uiStatic.scaleX + offsetX;
		notice.y += ( m_guides.GetRenderSize().h - size ) / 2 + offsetY;
		UI_DrawPic( notice, Size( size, size ), uiColorWhite, m_notice, QM_DRAWTRANS );
	}

	if( alpha < 0.999f )
		UI_DisableAlphaFactor();
}

void CMenuMain::Draw()
{
	if( DrawGuideTransition() )
		return;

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
	const bool consoleOpen = EngFuncs::GetCvarFloat( "_rt_console_active" ) > 0.5f;
	EngFuncs::CvarSetValue( "_rt_menu_blur",
		connected || modalOpen || consoleOpen ? 1.0f : 0.0f );
	if( !connected )
		SourceUIDrawImageCover( m_wallpaper );

	UpdateSkull();
	DrawRootLayer( 0, 0, 1.0f );
	m_lastDrawTime = uiStatic.realTime;

#if XASH_RAYTRACING
	rt_isdrawing_main = false;
#endif
}

bool CMenuMain::KeyDown( int key )
{
	if( m_group && ( UI::Key::IsEscape( key ) || UI::Key::IsLeftArrow( key ) ) )
	{
		const int previous = m_group;
		OpenGroup( 0 );
		SetCursorToItem( previous == 1 ? m_guides : previous == 2 ? m_settings : m_exit, false );
		return true;
	}
	if( UI::Key::IsRightArrow( key ) || UI::Key::IsEnter( key ) )
	{
		const int group = GroupForItem( ItemAtCursor() );
		if( group )
		{
			OpenGroup( group );
			SetCursorToItem( group == 1 ? m_weaponGuide : group == 2 ? m_graphics : m_quitToTitle );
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
