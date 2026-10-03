/*
SourceMenus.cpp -- modal campaign and settings windows for They Hunger Redux
*/

#include "SourceUI.h"
#include "Table.h"
#include "Utils.h"
#include "keydefs.h"

#include <math.h>

#define SOURCE_UI_EPISODE1 "gfx/shell/sourceui/episode1_card.png"
#define SOURCE_UI_EPISODE2 "gfx/shell/sourceui/episode2_card.png"
#define SOURCE_UI_EPISODE3 "gfx/shell/sourceui/episode3_card.png"
#define MAX_SOURCE_KEYS 256

static void SourceUIApplyVideoMode( int mode )
{
	char command[64];
	snprintf( command, sizeof( command ), "vid_setmode %i\n", mode );
	EngFuncs::CvarSetValue( "vid_mode", (float)mode );
	EngFuncs::ClientCmd( TRUE, command );
}

class CSourceCampaignWindow : public CSourceWindow
{
public:
	CSourceCampaignWindow() : CSourceWindow( "CSourceCampaignWindow" ), m_episode( 0 ) {}
	void Draw() override;

private:
	void _Init() override;
	void StartEpisode( const char *command );
	void EpisodeOne() { m_episode = 0; }
	void EpisodeTwo() { m_episode = 1; }
	void EpisodeThree() { m_episode = 2; }
	void StartSelected();

	CSourceImageButton m_episodeOne;
	CSourceImageButton m_episodeTwo;
	CSourceImageButton m_episodeThree;
	CSourceDropdown m_difficulty;
	CSourceButton m_start;
	int m_episode;
};

void CSourceCampaignWindow::_Init()
{
	Configure( "CAMPAIGN", 850, 550 );
	AddChrome();

	m_episodeOne.SetNameAndStatus( "EPISODE 1", "" );
	m_episodeOne.SetPicture( SOURCE_UI_EPISODE1 );
	m_episodeOne.SetRect( 34, 86, 250, 250 );
	m_episodeOne.onReleased = VoidCb( &CSourceCampaignWindow::EpisodeOne );
	AddItem( m_episodeOne );

	m_episodeTwo.SetNameAndStatus( "EPISODE 2", "" );
	m_episodeTwo.SetPicture( SOURCE_UI_EPISODE2 );
	m_episodeTwo.SetRect( 300, 86, 250, 250 );
	m_episodeTwo.onReleased = VoidCb( &CSourceCampaignWindow::EpisodeTwo );
	AddItem( m_episodeTwo );

	m_episodeThree.SetNameAndStatus( "EPISODE 3", "" );
	m_episodeThree.SetPicture( SOURCE_UI_EPISODE3 );
	m_episodeThree.SetRect( 566, 86, 250, 250 );
	m_episodeThree.onReleased = VoidCb( &CSourceCampaignWindow::EpisodeThree );
	AddItem( m_episodeThree );

	static const char *difficultyLabels[] = { "EASY", "NORMAL", "HARD" };
	static const float difficultyValues[] = { 1.0f, 2.0f, 3.0f };
	m_difficulty.SetNameAndStatus( "DIFFICULTY", "" );
	m_difficulty.Setup( difficultyLabels, difficultyValues, 3 );
	m_difficulty.LinkCvar( "skill" );
	m_difficulty.SetRect( 34, 388, 250, 0 );
	AddItem( m_difficulty );

	m_start.SetNameAndStatus( "START EPISODE", "" );
	m_start.SetRect( 566, 413, 250, 46 );
	m_start.onReleased = VoidCb( &CSourceCampaignWindow::StartSelected );
	AddItem( m_start );
}

void CSourceCampaignWindow::Draw()
{
	CSourceWindow::Draw();
	CSourceImageButton *cards[] = { &m_episodeOne, &m_episodeTwo, &m_episodeThree };
	const Point pos = cards[m_episode]->GetRenderPosition();
	const Size size = cards[m_episode]->GetRenderSize();
	UI_DrawRectangleExt( pos, size, SourceUIColor( 165, 48, 40 ), Q_max( 2, (int)( 3 * uiStatic.scaleY ) ) );
	if( !m_difficulty.IsOpen() )
	{
		Point caption( m_scPos.x + 34 * uiStatic.scaleX, m_scPos.y + 482 * uiStatic.scaleY );
		UI_DrawString( uiStatic.hDefaultFont, caption, Size( 782 * uiStatic.scaleX, 32 * uiStatic.scaleY ),
			CL_IsActive() ? "Starting an episode replaces your current session. Save your progress first." : "Choose an episode and difficulty, then start your journey.",
			SourceUIColor( 180, 180, 176 ), uiSmallFontSize * uiStatic.scaleY, QM_LEFT, ETF_FORCECOL );
	}
}

void CSourceCampaignWindow::StartSelected()
{
	const char *commands[] = { "newgame\n", "map they16\n", "hazardcourse\n" };
	StartEpisode( commands[m_episode] );
}

void CSourceCampaignWindow::StartEpisode( const char *command )
{
	if( !EngFuncs::CheckGameDll() )
		return;
	EngFuncs::CvarSetValue( "skill", m_difficulty.GetSelectedValue() );
	EngFuncs::ClientCmd( FALSE, command );
}

class CSourceGraphicsWindow : public CSourceWindow
{
public:
	CSourceGraphicsWindow() : CSourceWindow( "CSourceGraphicsWindow" ), m_modeCount( 0 )
	{
		memset( m_modeLabels, 0, sizeof( m_modeLabels ) );
		memset( m_modeLabelPtrs, 0, sizeof( m_modeLabelPtrs ) );
		memset( m_modeValues, 0, sizeof( m_modeValues ) );
	}

private:
	void _Init() override;
	void _VidInit() override;
	void ResolutionChanged();
	void DisplayChanged();
	void UpscalerChanged();
	void UIScaleChanged();

	char m_modeLabels[64][64];
	const char *m_modeLabelPtrs[64];
	float m_modeValues[64];
	int m_modeCount;
	CSourceDropdown m_resolution;
	CSourceDropdown m_displayMode;
	CSourceDropdown m_upscaler;
	CSourceDropdown m_volumetrics;
	CSourceDropdown m_uiScale;
	CSourceCheckBox m_vsync;
	CSourceCheckBox m_bloom;
	CSourceCheckBox m_lensDirt;
	CSourceCheckBox m_pixelTextures;
	CSourceSlider m_gamma;
	CSourceSlider m_brightness;
	CSourceSlider m_muzzleFlashIntensity;
};

void CSourceGraphicsWindow::_Init()
{
	Configure( "GRAPHICS", 1050, 700 );
	AddChrome();

	for( int i = 0; i < 64; ++i )
	{
		const char *mode = EngFuncs::GetModeString( i );
		if( !mode )
			break;
		Q_strncpy( m_modeLabels[m_modeCount], mode, sizeof( m_modeLabels[m_modeCount] ) );
		m_modeLabelPtrs[m_modeCount] = m_modeLabels[m_modeCount];
		m_modeValues[m_modeCount] = (float)i;
		++m_modeCount;
	}
	m_resolution.SetNameAndStatus( "RESOLUTION", "" );
	m_resolution.Setup( m_modeLabelPtrs, m_modeValues, m_modeCount );
	m_resolution.SetRect( 38, 88, 440, 0 );
	m_resolution.onChanged = VoidCb( &CSourceGraphicsWindow::ResolutionChanged );
	AddItem( m_resolution );

	static const char *displayLabels[] = { "WINDOWED", "FULLSCREEN" };
	static const float displayValues[] = { 0.0f, 1.0f };
	m_displayMode.SetNameAndStatus( "DISPLAY MODE", "" );
	m_displayMode.Setup( displayLabels, displayValues, 2 );
	m_displayMode.LinkCvar( "fullscreen" );
	m_displayMode.SetRect( 548, 88, 440, 0 );
	m_displayMode.onChanged = VoidCb( &CSourceGraphicsWindow::DisplayChanged );
	AddItem( m_displayMode );

	static const char *upscaleLabels[] = {
		"NATIVE", "DLSS QUALITY", "DLSS BALANCED", "DLSS PERFORMANCE",
		"FSR QUALITY", "FSR BALANCED", "FSR PERFORMANCE", "FSR ULTRA PERFORMANCE"
	};
	static const float upscaleValues[] = { 0, 1, 2, 3, 5, 6, 7, 8 };
	m_upscaler.SetNameAndStatus( "UPSCALER", "" );
	m_upscaler.Setup( upscaleLabels, upscaleValues, 8 );
	m_upscaler.SetRect( 38, 180, 440, 0 );
	m_upscaler.onChanged = VoidCb( &CSourceGraphicsWindow::UpscalerChanged );
	AddItem( m_upscaler );

	static const char *volumeLabels[] = { "OFF", "VOLUMETRIC", "DISTANCE FOG" };
	static const float volumeValues[] = { 0, 1, 2 };
	m_volumetrics.SetNameAndStatus( "VOLUMETRICS", "" );
	m_volumetrics.Setup( volumeLabels, volumeValues, 3 );
	m_volumetrics.LinkCvar( "rt_volume_type" );
	m_volumetrics.SetRect( 548, 180, 440, 0 );
	AddItem( m_volumetrics );

	m_gamma.SetNameAndStatus( "GAMMA", "" );
	// Preserve the renderer values and existing profiles; show the tuned
	// baseline as 100% and convert only at the control/cvar boundary.
	m_gamma.SetupPercentage( 100.0f / 2.74f, 300.0f / 2.74f, 1.0f, 2.74f );
	m_gamma.LinkCvar( "gamma" );
	m_gamma.SetRect( 38, 286, 440, 56 );
	AddItem( m_gamma );

	m_brightness.SetNameAndStatus( "BRIGHTNESS", "" );
	m_brightness.SetupPercentage( 0.0f, 200.0f / 0.60f, 5.0f, 0.60f );
	m_brightness.LinkCvar( "brightness" );
	m_brightness.SetRect( 548, 286, 440, 56 );
	AddItem( m_brightness );

	static const char *uiScaleLabels[] = { "70%", "80%", "90%", "100%", "110%", "125%", "140%" };
	static const float uiScaleValues[] = { 0.56f, 0.64f, 0.72f, 0.80f, 0.88f, 1.00f, 1.12f };
	m_uiScale.SetNameAndStatus( "MENU UI SCALE", "" );
	m_uiScale.Setup( uiScaleLabels, uiScaleValues, 7 );
	m_uiScale.LinkCvar( "ui_scale" );
	m_uiScale.SetRect( 38, 390, 440, 0 );
	m_uiScale.onChanged = VoidCb( &CSourceGraphicsWindow::UIScaleChanged );
	AddItem( m_uiScale );

	CSourceCheckBox *checks[] = { &m_vsync, &m_bloom, &m_lensDirt, &m_pixelTextures };
	const char *names[] = { "VERTICAL SYNC", "BLOOM", "LENS DIRT", "PIXEL TEXTURES" };
	const char *cvars[] = { "rt_vsync", "rt_bloom", "rt_bloom_dirt_enable", "rt_texture_nearest" };
	for( int i = 0; i < 4; ++i )
	{
		checks[i]->SetNameAndStatus( names[i], "" );
		checks[i]->LinkCvar( cvars[i] );
		checks[i]->SetCoord( i < 3 ? 38 : 548, 500 + ( i < 3 ? i : i - 3 ) * 55 );
		AddItem( *checks[i] );
	}
	m_muzzleFlashIntensity.SetNameAndStatus( "MUZZLE FLASH INTENSITY", "0 disables the RT muzzle flash light" );
	m_muzzleFlashIntensity.Setup( 0.0f, 4.0f, 0.05f, 2 );
	m_muzzleFlashIntensity.LinkCvar( "rt_mzlflash" );
	m_muzzleFlashIntensity.SetRect( 548, 555, 440, 56 );
	AddItem( m_muzzleFlashIntensity );
}

void CSourceGraphicsWindow::_VidInit()
{
	CenterWindow();
	const int mode = (int)EngFuncs::GetCvarFloat( "vid_mode" );
	for( int i = 0; i < m_modeCount; ++i )
	{
		if( (int)m_modeValues[i] == mode )
		{
			m_resolution.SetSelection( i );
			break;
		}
	}
	const int dlss = (int)EngFuncs::GetCvarFloat( "rt_upscale_dlss" );
	const int fsr = (int)EngFuncs::GetCvarFloat( "rt_upscale_fsr2" );
	if( dlss > 0 )
		m_upscaler.SetSelection( bound( 1, dlss, 3 ) );
	else if( fsr > 0 )
		m_upscaler.SetSelection( bound( 4, fsr + 3, 7 ) );
	else
		m_upscaler.SetSelection( 0 );
}

void CSourceGraphicsWindow::ResolutionChanged()
{
	SourceUIApplyVideoMode( (int)m_resolution.GetSelectedValue() );
}

void CSourceGraphicsWindow::DisplayChanged()
{
	SourceUIApplyVideoMode( (int)EngFuncs::GetCvarFloat( "vid_mode" ) );
}

void CSourceGraphicsWindow::UpscalerChanged()
{
	const int option = (int)m_upscaler.GetSelectedValue();
	EngFuncs::CvarSetValue( "rt_upscale_dlss", option >= 1 && option <= 3 ? (float)option : 0.0f );
	EngFuncs::CvarSetValue( "rt_upscale_fsr2", option >= 5 ? (float)( option - 4 ) : 0.0f );
}

void CSourceGraphicsWindow::UIScaleChanged()
{
	UI_VidInit();
}

class CSourceKeysModel;
class CSourceControlsWindow : public CSourceWindow
{
public:
	CSourceControlsWindow();
	void BeginBinding();
	void UnbindCurrent();
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;
	static void GetKeyBindings( const char *command, int *keys );

private:
	void _Init() override;
	void _VidInit() override;
	void ResetBindings();
	void ToggleInvert();
	void UnbindCommand( const char *command );

	CMenuTable m_keys;
	CSourceKeysModel *m_model;
	CSourceButton m_defaults;
	CSourceButton m_unbind;
	CSourceSlider m_sensitivity;
	CSourceCheckBox m_invert;
	CSourceCheckBox m_rawInput;
	CSourceCheckBox m_mouseFilter;
	CSourceCheckBox m_autoAim;
	bool m_binding;
};

class CSourceKeysModel : public CMenuBaseModel
{
public:
	CSourceKeysModel( CSourceControlsWindow *parent ) : m_parent( parent ), m_rows( 0 ) {}
	void Update() override;
	void OnActivateEntry( int line ) override { m_parent->BeginBinding(); }
	void OnDeleteEntry( int line ) override { m_parent->UnbindCurrent(); }
	int GetRows() const override { return m_rows; }
	int GetColumns() const override { return 3; }
	const char *GetCellText( int line, int column ) override
	{
		if( line < 0 || line >= m_rows ) return "";
		return column == 0 ? names[line] : column == 1 ? first[line] : second[line];
	}
	bool IsCellTextWrapped( int line, int column ) override { return IsUsable( line ); }
	bool IsUsable( int line ) const { return line >= 0 && line < m_rows && commands[line][0] != 0; }
	bool IsSectionRow( int line ) const override { return line >= 0 && line < m_rows && !commands[line][0]; }
	bool IsRowSelectable( int line ) const override { return IsUsable( line ); }
	unsigned int GetAlignmentForColumn( int column ) const override
	{
		return column == 0 ? QM_LEFT : QM_CENTER;
	}

	char names[MAX_SOURCE_KEYS][64];
	char commands[MAX_SOURCE_KEYS][64];
	char first[MAX_SOURCE_KEYS][20];
	char second[MAX_SOURCE_KEYS][20];

private:
	CSourceControlsWindow *m_parent;
	int m_rows;
};

CSourceControlsWindow::CSourceControlsWindow() : CSourceWindow( "CSourceControlsWindow" ),
	m_model( new CSourceKeysModel( this ) ), m_binding( false )
{
}

void CSourceControlsWindow::GetKeyBindings( const char *command, int *keys )
{
	keys[0] = keys[1] = -1;
	for( int i = 0, found = 0; i < MAX_SOURCE_KEYS; ++i )
	{
		const char *binding = EngFuncs::KEY_GetBinding( i );
		if( binding && !stricmp( command, binding ) )
		{
			keys[found++] = i;
			if( found == 2 ) break;
		}
	}
}

void CSourceKeysModel::Update()
{
	char *file = (char *)EngFuncs::COM_LoadFile( "gfx/shell/kb_act.lst", NULL );
	char *cursor = file;
	char token[1024];
	m_rows = 0;
	memset( names, 0, sizeof( names ) );
	memset( commands, 0, sizeof( commands ) );
	memset( first, 0, sizeof( first ) );
	memset( second, 0, sizeof( second ) );
	if( !file ) return;

	while( m_rows < MAX_SOURCE_KEYS &&
		( cursor = EngFuncs::COM_ParseFile( cursor, token, sizeof( token ) ) ) != NULL )
	{
		const bool separator = !stricmp( token, "blank" );
		if( !separator ) Q_strncpy( commands[m_rows], token, sizeof( commands[m_rows] ) );
		cursor = EngFuncs::COM_ParseFile( cursor, token, sizeof( token ) );
		if( !cursor ) break;
		if( separator )
		{
			bool legacyRule = token[0] != 0;
			for( const char *c = token; *c; ++c )
			{
				if( *c != '=' && *c != '-' )
				{
					legacyRule = false;
					break;
				}
			}
			if( legacyRule )
				continue;
		}
		Q_strncpy( names[m_rows], token[0] == '#' ? L( token ) : token, sizeof( names[m_rows] ) );
		if( !separator )
		{
			int keys[2];
			CSourceControlsWindow::GetKeyBindings( commands[m_rows], keys );
			if( keys[0] >= 0 ) Q_strncpy( first[m_rows], EngFuncs::KeynumToString( keys[0] ), sizeof( first[m_rows] ) );
			if( keys[1] >= 0 ) Q_strncpy( second[m_rows], EngFuncs::KeynumToString( keys[1] ), sizeof( second[m_rows] ) );
		}
		++m_rows;
	}
	EngFuncs::COM_FreeFile( file );
}

void CSourceControlsWindow::_Init()
{
	Configure( "CONTROLS", 1120, 680 );
	AddChrome();
	m_keys.SetRect( 28, 82, 690, 548 );
	m_keys.SetModel( m_model );
	m_keys.SetupColumn( 0, "ACTION", 0.54f );
	m_keys.SetupColumn( 1, "KEY", 0.23f );
	m_keys.SetupColumn( 2, "ALTERNATE", 0.23f );
	m_keys.SetModernStyle( true, 29 );
	m_keys.bShowScrollBar = false;
	m_keys.iBackgroundColor = SourceUIColor( 5, 5, 6, 180 );
	m_keys.iHeaderColor = SourceUIColor( 255, 255, 255, 22 );
	AddItem( m_keys );

	m_sensitivity.SetNameAndStatus( "MOUSE SENSITIVITY", "" );
	m_sensitivity.Setup( 0.2f, 20.0f, 0.1f, 1 );
	m_sensitivity.LinkCvar( "sensitivity" );
	m_sensitivity.SetRect( 752, 92, 330, 56 );
	AddItem( m_sensitivity );

	CSourceCheckBox *checks[] = { &m_invert, &m_rawInput, &m_mouseFilter, &m_autoAim };
	const char *names[] = { "INVERT MOUSE", "RAW MOUSE INPUT", "MOUSE FILTER", "AUTO AIM" };
	const char *cvars[] = { NULL, "m_rawinput", "m_filter", "sv_aim" };
	for( int i = 0; i < 4; ++i )
	{
		checks[i]->SetNameAndStatus( names[i], "" );
		if( cvars[i] ) checks[i]->LinkCvar( cvars[i] );
		checks[i]->SetCoord( 752, 185 + i * 55 );
		AddItem( *checks[i] );
	}
	m_invert.onChanged = VoidCb( &CSourceControlsWindow::ToggleInvert );

	m_unbind.SetNameAndStatus( "CLEAR SELECTED BINDING", "" );
	m_unbind.SetRect( 752, 488, 330, 44 );
	m_unbind.onReleased = VoidCb( &CSourceControlsWindow::UnbindCurrent );
	AddItem( m_unbind );

	m_defaults.SetNameAndStatus( "RESTORE DEFAULT BINDINGS", "" );
	m_defaults.SetRect( 752, 542, 330, 44 );
	m_defaults.onReleased = VoidCb( &CSourceControlsWindow::ResetBindings );
	AddItem( m_defaults );
}

void CSourceControlsWindow::_VidInit()
{
	CenterWindow();
	m_model->Update();
	m_keys.SetCurrentIndex( m_keys.GetCurrentIndex() );
	m_invert.SetChecked( EngFuncs::GetCvarFloat( "m_pitch" ) < 0.0f );
}

void CSourceControlsWindow::ToggleInvert()
{
	const float pitch = fabsf( EngFuncs::GetCvarFloat( "m_pitch" ) );
	EngFuncs::CvarSetValue( "m_pitch", m_invert.IsChecked() ? -pitch : pitch );
}

void CSourceControlsWindow::UnbindCommand( const char *command )
{
	for( int i = 0; i < MAX_SOURCE_KEYS; ++i )
	{
		const char *binding = EngFuncs::KEY_GetBinding( i );
		if( binding && !stricmp( binding, command ) ) EngFuncs::KEY_SetBinding( i, "" );
	}
}

void CSourceControlsWindow::UnbindCurrent()
{
	const int row = m_keys.GetCurrentIndex();
	if( !m_model->IsUsable( row ) ) return;
	UnbindCommand( m_model->commands[row] );
	m_model->Update();
	PlayLocalSound( uiStatic.sounds[SND_REMOVEKEY] );
}

void CSourceControlsWindow::BeginBinding()
{
	if( !m_model->IsUsable( m_keys.GetCurrentIndex() ) ) return;
	m_binding = true;
	PlayLocalSound( uiStatic.sounds[SND_KEY] );
}

bool CSourceControlsWindow::KeyDown( int key )
{
	if( m_binding ) return true;
	return CSourceWindow::KeyDown( key );
}

bool CSourceControlsWindow::KeyUp( int key )
{
	if( !m_binding ) return CSourceWindow::KeyUp( key );
	m_binding = false;
	if( UI::Key::IsEscape( key ) || UI::Key::IsConsole( key ) ) return true;
	const int row = m_keys.GetCurrentIndex();
	if( !m_model->IsUsable( row ) ) return true;
	int keys[2];
	GetKeyBindings( m_model->commands[row], keys );
	if( keys[1] >= 0 ) UnbindCommand( m_model->commands[row] );
	EngFuncs::KEY_SetBinding( key, m_model->commands[row] );
	m_model->Update();
	PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
	return true;
}

void CSourceControlsWindow::Draw()
{
	CSourceWindow::Draw();
	if( m_binding )
	{
		Point pos( m_scPos.x + 245 * uiStatic.scaleX, m_scPos.y + 270 * uiStatic.scaleY );
		Size size( 630 * uiStatic.scaleX, 100 * uiStatic.scaleY );
		SourceUIDrawPanel( pos, size, 248 );
		UI_DrawString( uiStatic.hBigFont, pos, size, "PRESS A KEY OR MOUSE BUTTON",
			uiColorWhite, uiLargeFontSize * uiStatic.scaleY, QM_CENTER, ETF_FORCECOL | ETF_SHADOW );
	}
}

void CSourceControlsWindow::ResetBindings()
{
	EngFuncs::ClientCmd( TRUE, "exec keyboard\n" );
	m_model->Update();
}

class CSourceAudioWindow : public CSourceWindow
{
public:
	CSourceAudioWindow() : CSourceWindow( "CSourceAudioWindow" ) {}
private:
	void _Init() override;
	CSourceSlider m_master;
	CSourceSlider m_music;
	CSourceSlider m_suit;
	CSourceDropdown m_interpolation;
	CSourceCheckBox m_disableDsp;
	CSourceCheckBox m_muteInactive;
	CSourceCheckBox m_reverse;
};

void CSourceAudioWindow::_Init()
{
	Configure( "AUDIO", 930, 560 );
	AddChrome();
	CSourceSlider *sliders[] = { &m_master, &m_music, &m_suit };
	const char *names[] = { "MASTER VOLUME", "MUSIC VOLUME", "SUIT VOICE VOLUME" };
	const char *cvars[] = { "volume", "MP3Volume", "suitvolume" };
	for( int i = 0; i < 3; ++i )
	{
		sliders[i]->SetNameAndStatus( names[i], "" );
		sliders[i]->Setup( 0.0f, 1.0f, 0.05f, 2 );
		sliders[i]->LinkCvar( cvars[i] );
		sliders[i]->SetRect( 42, 94 + i * 105, 390, 56 );
		AddItem( *sliders[i] );
	}
	static const char *labels[] = { "OFF", "BALANCED", "QUALITY" };
	static const float values[] = { 0, 1, 2 };
	m_interpolation.SetNameAndStatus( "SOUND INTERPOLATION", "" );
	m_interpolation.Setup( labels, values, 3 );
	m_interpolation.LinkCvar( "s_lerping" );
	m_interpolation.SetRect( 496, 94, 390, 0 );
	AddItem( m_interpolation );
	CSourceCheckBox *checks[] = { &m_disableDsp, &m_muteInactive, &m_reverse };
	const char *checkNames[] = { "DISABLE DSP EFFECTS", "MUTE WHEN INACTIVE", "REVERSE AUDIO CHANNELS" };
	const char *checkCvars[] = { "dsp_off", "snd_mute_losefocus", "s_reverse_channels" };
	for( int i = 0; i < 3; ++i )
	{
		checks[i]->SetNameAndStatus( checkNames[i], "" );
		checks[i]->LinkCvar( checkCvars[i] );
		checks[i]->SetCoord( 496, 210 + i * 68 );
		AddItem( *checks[i] );
	}
}

class CSourceModSettingsWindow : public CSourceWindow
{
public:
	CSourceModSettingsWindow() : CSourceWindow( "CSourceModSettingsWindow" ) {}
	void Draw() override;
private:
	void _Init() override;
	void RagdollsChanged();
	void DismembermentChanged();
	CSourceCheckBox m_crosshair, m_hitMarkers, m_physicalBullets, m_ignoreCorpseFade, m_ragdolls, m_dismemberment, m_outlines;
	CSourceSlider m_outlineSliders[6];
};

void CSourceModSettingsWindow::Draw()
{
	// These settings span engine, client-DLL and server-DLL cvar owners. Keep
	// the controls synchronized while visible so loading or unloading a game
	// cannot leave the title window showing a stale construction-time value.
	Reload();
	m_ragdolls.SetChecked( EngFuncs::GetCvarFloat("sv_ragdolls") != 0 && EngFuncs::GetCvarFloat("cl_ragdolls") != 0 );
	m_dismemberment.SetChecked( m_ragdolls.IsChecked() && EngFuncs::GetCvarFloat("sv_dismemberment") != 0 );
	CSourceWindow::Draw();
	struct Section { const char *name; int x, y; };
	const Section sections[] = {
		{ "HUD", 38, 84 }, { "GAMEPLAY", 38, 268 },
		{ "INTERACTION OUTLINES", 565, 84 }
	};
	for( int i = 0; i < 3; ++i )
	{
		UI_DrawString( uiStatic.hDefaultFont,
			m_scPos.x + sections[i].x * uiStatic.scaleX, m_scPos.y + sections[i].y * uiStatic.scaleY,
			440 * uiStatic.scaleX, 22 * uiStatic.scaleY, sections[i].name,
			SourceUIColor( 160, 160, 156, 255 ), uiSmallFontSize * uiStatic.scaleY,
			QM_LEFT, ETF_FORCECOL );
	}
	UI_FillRect( m_scPos.x + 525 * uiStatic.scaleX, m_scPos.y + 84 * uiStatic.scaleY,
		Q_max( 1, (int)uiStatic.scaleX ), 550 * uiStatic.scaleY, SourceUIColor( 80, 80, 76, 150 ) );
}

void CSourceModSettingsWindow::RagdollsChanged()
{
	EngFuncs::CvarSetValue("cl_ragdolls", m_ragdolls.IsChecked() ? 1 : 0);
	if(!m_ragdolls.IsChecked()) EngFuncs::CvarSetValue("sv_dismemberment",0);
}

void CSourceModSettingsWindow::DismembermentChanged()
{
	if(m_dismemberment.IsChecked()) {
		EngFuncs::CvarSetValue("sv_ragdolls",1);
		EngFuncs::CvarSetValue("cl_ragdolls",1);
	}
}

void CSourceModSettingsWindow::_Init()
{
	Configure( "MOD SETTINGS", 1080, 690 );
	AddChrome();
	CSourceCheckBox *checks[] = { &m_crosshair, &m_hitMarkers, &m_physicalBullets, &m_ignoreCorpseFade, &m_ragdolls, &m_dismemberment, &m_outlines };
	const char *names[] = { "CROSSHAIR", "HIT MARKERS", "PHYSICAL BULLETS (EXPERIMENTAL)", "IGNORE CORPSE FADE", "ENEMY RAGDOLLS", "DISMEMBERMENT", "ENABLE OUTLINES" };
	const char *cvars[] = { "crosshair", "hit_markers", "sv_physical_bullets", "sv_ignore_monster_fade_corpse", "sv_ragdolls", "sv_dismemberment", "rt_interact_outline_enabled" };
	const int x[] = { 38, 38, 38, 38, 38, 38, 565 };
	const int y[] = { 125, 180, 309, 364, 419, 474, 125 };
	for( int i = 0; i < 7; ++i )
	{
		checks[i]->SetNameAndStatus( names[i], i == 2 ? "Experimental projectile simulation; hitscan is the default" :
			i == 3 ? "Keep monster corpses that maps normally fade out" :
			i == 4 ? "Enable physics for new enemy deaths; existing corpses keep their behavior" :
			i == 5 ? "Enable limb cuts and skeleton breakup; also enables required ragdolls" : "" );
		checks[i]->LinkCvar( cvars[i] );
		checks[i]->SetCoord( x[i], y[i] );
		AddItem( *checks[i] );
	}
	m_ragdolls.onChanged = VoidCb( &CSourceModSettingsWindow::RagdollsChanged );
	m_dismemberment.onChanged = VoidCb( &CSourceModSettingsWindow::DismembermentChanged );
	// Everyday outline adjustments; advanced colors and core/halo tuning
	// remain in the developer editor.
	struct OutlineSetting {
		const char *name, *cvar, *help;
		float minimum, maximum, step;
		int precision;
	};
	const OutlineSetting settings[] = {
		{ "OUTLINE RANGE", "sv_interact_outline_radius", "Maximum distance for nearby item outlines, in world units", 96, 640, 8, 0 },
		{ "NEARBY THICKNESS", "rt_interact_outline_width", "Nearby outline thickness in pixels", 0, 32, 0.5f, 1 },
		{ "TARGETED THICKNESS", "rt_interact_outline_selected_width", "Outline thickness for the object you are aiming at, in pixels", 0, 32, 0.5f, 1 },
		{ "NEARBY OPACITY", "rt_interact_outline_opacity", "Nearby outline opacity: 0 is invisible, 1 is fully opaque", 0, 1, 0.05f, 2 },
		{ "TARGETED OPACITY", "rt_interact_outline_selected_opacity", "Targeted outline opacity: 0 is invisible, 1 is fully opaque", 0, 1, 0.05f, 2 },
		{ "PULSE STRENGTH", "rt_interact_outline_pulse_amount", "Set to 0 for steady outlines", 0, 1, 0.05f, 2 }
	};
	for( int i = 0; i < 6; ++i )
	{
		const OutlineSetting &setting = settings[i];
		m_outlineSliders[i].SetNameAndStatus( setting.name, setting.help );
		m_outlineSliders[i].Setup( setting.minimum, setting.maximum, setting.step, setting.precision );
		m_outlineSliders[i].LinkCvar( setting.cvar );
		m_outlineSliders[i].SetRect( 565, 190 + i * 78, 440, 52 );
		AddItem( m_outlineSliders[i] );
	}
}

class CSourceConfirmWindow : public CSourceWindow
{
public:
	CSourceConfirmWindow( const char *name, bool quitToTitle ) : CSourceWindow( name ), m_quitToTitle( quitToTitle ) {}
	void Draw() override;
private:
	void _Init() override;
	void Confirm();
	CSourceButton m_yes;
	CSourceButton m_no;
	bool m_quitToTitle;
};

void CSourceConfirmWindow::_Init()
{
	Configure( m_quitToTitle ? "QUIT TO TITLE" : "QUIT GAME", 580, 270 );
	AddChrome();
	m_yes.SetNameAndStatus( "YES", "" ); m_yes.SetRect( 68, 178, 190, 44 );
	m_yes.onReleased = VoidCb( &CSourceConfirmWindow::Confirm ); AddItem( m_yes );
	m_no.SetNameAndStatus( "NO", "" ); m_no.SetRect( 322, 178, 190, 44 );
	m_no.onReleased = VoidCb( &CSourceWindow::CloseWindow ); AddItem( m_no );
}

void CSourceConfirmWindow::Draw()
{
	CSourceWindow::Draw();
	Point pos( m_scPos.x + 34 * uiStatic.scaleX, m_scPos.y + 78 * uiStatic.scaleY );
	Size size( m_scSize.w - 68 * uiStatic.scaleX, 78 * uiStatic.scaleY );
	UI_DrawString( uiStatic.hDefaultFont, pos, size,
		m_quitToTitle ? "Leave the current game and return to the title screen?" : "Exit They Hunger Redux?",
		uiColorWhite, uiMediumFontSize * uiStatic.scaleY, QM_CENTER, ETF_FORCECOL );
}

void CSourceConfirmWindow::Confirm()
{
	if( m_quitToTitle )
	{
		EngFuncs::CvarSetValue( "_rt_menu_blur", 0.0f );
		EngFuncs::ClientCmd( FALSE, "disconnect\n" );
		UI_ResetTitleScreenStartup();
		Hide();
	}
	else
		EngFuncs::ClientCmd( FALSE, "quit\n" );
}

ADD_MENU( source_campaign, CSourceCampaignWindow, UI_SourceCampaign_Menu );
ADD_MENU( source_graphics, CSourceGraphicsWindow, UI_SourceGraphics_Menu );
ADD_MENU( source_controls, CSourceControlsWindow, UI_SourceControls_Menu );
ADD_MENU( source_audio, CSourceAudioWindow, UI_SourceAudio_Menu );
ADD_MENU( source_modsettings, CSourceModSettingsWindow, UI_SourceModSettings_Menu );

static CSourceConfirmWindow *source_quit = NULL;
static CSourceConfirmWindow *source_quit_title = NULL;

void UI_SourceQuit_Menu()
{
	if( !source_quit )
	{
		source_quit = new CSourceConfirmWindow( "CSourceQuitWindow", false );
		source_quit->Init();
	}
	source_quit->Show();
}

void UI_SourceQuitToTitle_Menu()
{
	if( !source_quit_title )
	{
		source_quit_title = new CSourceConfirmWindow( "CSourceQuitToTitleWindow", true );
		source_quit_title->Init();
	}
	source_quit_title->Show();
}
