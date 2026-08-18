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

class CMenuMain : public CMenuFramework
{
public:
	CMenuMain() : CMenuFramework( "CMenuMain" ),
		m_wallpaper( SOURCE_UI_WALLPAPER ), m_logo( SOURCE_UI_LOGO ),
		m_menuPanel( SOURCE_UI_MENU_PANEL ), m_skull( SOURCE_UI_SKULL ),
		m_connected( false ), m_skullReady( false ), m_skullX( 0 ), m_skullY( 0.0f ),
		m_lastDrawTime( 0 ), m_panelX( 0 ), m_panelY( 0 ), m_panelWidth( 340 ) {}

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

	CImage m_wallpaper;
	CImage m_logo;
	CImage m_menuPanel;
	CImage m_skull;

	CSourceButton m_resume;
	CSourceButton m_campaign;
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
	ConfigureButton( m_graphics, "GRAPHICS", UI_SourceGraphics_Menu );
	ConfigureButton( m_controls, "CONTROLS", UI_SourceControls_Menu );
	ConfigureButton( m_audio, "AUDIO", UI_SourceAudio_Menu );
	ConfigureButton( m_modSettings, "MOD SETTINGS", UI_SourceModSettings_Menu );
	ConfigureButton( m_quitToTitle, "QUIT TO TITLE", UI_SourceQuitToTitle_Menu );
	ConfigureButton( m_quit, "QUIT", UI_SourceQuit_Menu );
}

void CMenuMain::Layout( bool connected )
{
	m_connected = connected;
	m_panelWidth = 320;
	m_panelX = Q_max( 72, (int)( uiStatic.width * 0.15f ) );
	m_panelY = connected ? 270 : 300;

	const int rowHeight = 39;
	const int rowGap = 1;
	int row = 0;
	auto place = [&]( CSourceButton &button, bool visible )
	{
		button.SetVisibility( visible );
		if( visible )
		{
			button.SetRect( m_panelX + 54, m_panelY + 14 + row * ( rowHeight + rowGap ),
				m_panelWidth - 66, rowHeight );
			++row;
		}
	};

	place( m_resume, connected );
	place( m_campaign, true );
	place( m_graphics, true );
	place( m_controls, true );
	place( m_audio, true );
	place( m_modSettings, true );
	place( m_quitToTitle, connected );
	place( m_quit, true );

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
	if( !focused || focused == this || !focused->IsVisible() )
		return;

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

	const int logoWidth = 500;
	const int logoHeight = 180;
	const int logoY = Q_max( 36, m_panelY - logoHeight - 16 );
	const Point rootPos = m_scPos;
	UI_DrawPic( rootPos.x + (int)( m_panelX * uiStatic.scaleX ) + offsetX,
		rootPos.y + (int)( logoY * uiStatic.scaleY ) + offsetY,
		(int)( logoWidth * uiStatic.scaleX ), (int)( logoHeight * uiStatic.scaleY ),
		uiColorWhite, m_logo, QM_DRAWTRANS );

	const int visibleRows = m_connected ? 8 : 6;
	Point panelPos( rootPos.x + (int)( m_panelX * uiStatic.scaleX ) + offsetX,
		rootPos.y + (int)( m_panelY * uiStatic.scaleY ) + offsetY );
	Size panelSize( (int)( m_panelWidth * uiStatic.scaleX ),
		(int)( ( 28 + visibleRows * 40 ) * uiStatic.scaleY ) );
	if( m_menuPanel.IsValid() )
		UI_DrawPic( panelPos, panelSize, SourceUIColor( 255, 255, 255, 225 ), m_menuPanel, QM_DRAWTRANS );
	else
		SourceUIDrawPanel( panelPos, panelSize, 205 );

	SourceUISetRenderOffset( offsetX, offsetY );
	CMenuFramework::Draw();
	SourceUISetRenderOffset( 0, 0 );
	DrawSkull( offsetX, offsetY );

	if( alpha < 0.999f )
		UI_DisableAlphaFactor();
}

void CMenuMain::Draw()
{
	const bool connected = CL_IsActive();
	if( connected != m_connected )
	{
		Layout( connected );
		CalcItemsPositions();
		CalcItemsSizes();
	}

#if XASH_RAYTRACING
	rt_isdrawing_main = true;
#endif

	const bool modalOpen = WindowStack()->Current() != this;
	if( connected )
		EngFuncs::CvarSetValue( "_rt_menu_blur", 1.0f );
	else
	{
		EngFuncs::CvarSetValue( "_rt_menu_blur", 0.0f );
		if( modalOpen )
		{
			const int blurOffset = Q_max( 6, (int)( 8.0f * uiStatic.scaleY ) );
			const int offsets[][2] = {
				{ -blurOffset, -blurOffset }, { 0, -blurOffset }, { blurOffset, -blurOffset },
				{ -blurOffset, 0 },           { 0, 0 },           { blurOffset, 0 },
				{ -blurOffset, blurOffset },  { 0, blurOffset },  { blurOffset, blurOffset }
			};
			for( int i = 0; i < 9; ++i )
				SourceUIDrawImageCover( m_wallpaper, 48, offsets[i][0], offsets[i][1] );
		}
		else
			SourceUIDrawImageCover( m_wallpaper );
	}

	UpdateSkull();
	if( modalOpen )
	{
		const int blurOffset = Q_max( 4, (int)( 6.0f * uiStatic.scaleY ) );
		const int offsets[][2] = {
			{ -blurOffset, -blurOffset }, { 0, -blurOffset }, { blurOffset, -blurOffset },
			{ -blurOffset, 0 },           { 0, 0 },           { blurOffset, 0 },
			{ -blurOffset, blurOffset },  { 0, blurOffset },  { blurOffset, blurOffset }
		};
		for( int i = 0; i < 9; ++i )
			DrawRootLayer( offsets[i][0], offsets[i][1], 0.16f );
	}
	else
		DrawRootLayer( 0, 0, 1.0f );
	m_lastDrawTime = uiStatic.realTime;

#if XASH_RAYTRACING
	rt_isdrawing_main = false;
#endif
}

bool CMenuMain::KeyDown( int key )
{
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
