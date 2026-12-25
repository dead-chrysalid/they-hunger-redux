/*
SourceMenus.cpp -- modal campaign and settings windows for They Hunger Redux
*/

#include "SourceUI.h"
#include "Crt.h"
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
	Configure( "NEW GAME", 760, 520 );
	AddChrome();
	BeginRows( 0, 84, 760, 46 );

	m_episodeOne.SetNameAndStatus( "EPISODE 1", "" );
	Row( m_episodeOne );
	m_episodeOne.onReleased = VoidCb( &CSourceCampaignWindow::EpisodeOne );
	AddItem( m_episodeOne );

	m_episodeTwo.SetNameAndStatus( "EPISODE 2", "" );
	Row( m_episodeTwo );
	m_episodeTwo.onReleased = VoidCb( &CSourceCampaignWindow::EpisodeTwo );
	AddItem( m_episodeTwo );

	m_episodeThree.SetNameAndStatus( "EPISODE 3", "" );
	Row( m_episodeThree );
	m_episodeThree.onReleased = VoidCb( &CSourceCampaignWindow::EpisodeThree );
	AddItem( m_episodeThree );

	// two difficulties: Normal is the survival-horror balance, Easy is for the story
	// and more of everything (ammo, medkits, weaker enemies). Old Hard plays as Normal.
	static const char *difficultyLabels[] = { "EASY", "NORMAL" };
	static const float difficultyValues[] = { 1.0f, 2.0f };
	if( EngFuncs::GetCvarFloat( "skill" ) > 2.0f || EngFuncs::GetCvarFloat( "skill" ) < 1.0f )
		EngFuncs::CvarSetValue( "skill", 2.0f );
	m_difficulty.SetNameAndStatus( "DIFFICULTY", "" );
	m_difficulty.Setup( difficultyLabels, difficultyValues, 2 );
	m_difficulty.LinkCvar( "skill" );
	Gap( 24 );
	Row( m_difficulty );
	AddItem( m_difficulty );

	m_start.SetNameAndStatus( "START EPISODE", "" );
	Gap( 24 );
	Row( m_start );
	m_start.onReleased = VoidCb( &CSourceCampaignWindow::StartSelected );
	AddItem( m_start );
}

void CSourceCampaignWindow::Draw()
{
	CSourceWindow::Draw();
	// the chosen episode carries a mark at the right end of its row
	CSourceImageButton *cards[] = { &m_episodeOne, &m_episodeTwo, &m_episodeThree };
	const Point pos = cards[m_episode]->GetRenderPosition();
	const Size size = cards[m_episode]->GetRenderSize();
	CrtString( uiStatic.hDefaultFont, pos, size, "SELECTED", CRT_COL_WHITE, (int)( uiMediumFontSize * uiStatic.scaleY ), QM_RIGHT );
	Point caption( m_scPos.x, m_scPos.y + 410 * uiStatic.scaleY );
	CrtString( uiStatic.hSmallFont, caption, Size( m_scSize.w, 32 * uiStatic.scaleY ),
		CL_IsActive() ? "Starting an episode ends the current session. Save first." : "Pick an episode and a difficulty, then start.",
		CRT_COL_FAINT, uiSmallFontSize * uiStatic.scaleY, QM_LEFT );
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
	CSourceGraphicsWindow() : CSourceWindow( "CSourceGraphicsWindow" ), m_modeCount( 0 ), m_dlssAvailable( false )
	{
		memset( m_modeLabels, 0, sizeof( m_modeLabels ) );
		memset( m_modeLabelPtrs, 0, sizeof( m_modeLabelPtrs ) );
		memset( m_modeValues, 0, sizeof( m_modeValues ) );
	}

private:
	void _Init() override;
	void _VidInit() override;
	void LayoutColumns();
	void SyncUpscalerControls();
	void ResolutionChanged();
	void DisplayChanged();
	void UpscalerTypeChanged();
	void UpscalerQualityChanged();
	void UIScaleChanged();

	char m_modeLabels[64][64];
	const char *m_modeLabelPtrs[64];
	float m_modeValues[64];
	int m_modeCount;
	bool m_dlssAvailable;
	CSourceDropdown m_resolution;
	CSourceDropdown m_displayMode;
	CSourceDropdown m_upscalerType;
	CSourceDropdown m_upscalerQuality;
	CSourceSlider m_upscalerSharpness;
	CSourceDropdown m_volumetrics;
	CSourceDropdown m_shadowLights;
	CSourceDropdown m_contactAo;
	CSourceDropdown m_reflectionDepth;
	CSourceDropdown m_uiScale;
	CSourceCheckBox m_vsync;
	CSourceCheckBox m_bloom;
	CSourceCheckBox m_lensDirt;
	CSourceCheckBox m_pixelTextures;
	CSourceCheckBox m_bakedShadows;
	CSourceSlider m_gamma;
	CSourceSlider m_brightness;
	CSourceSlider m_muzzleFlashIntensity;
};

void CSourceGraphicsWindow::LayoutColumns()
{
	const int gap = 44;
	const int colW = Q_max( 260, ( size.w - gap ) / 2 );
	const int rowH = 44;

	BeginRows( 0, 74, colW, rowH );
	Row( m_resolution );
	Row( m_displayMode );
	Row( m_upscalerType );
	Row( m_upscalerQuality );
	Row( m_upscalerSharpness );
	Row( m_gamma );
	Row( m_brightness );
	Row( m_uiScale );
	Row( m_vsync );

	BeginRows( colW + gap, 74, colW, rowH );
	Row( m_bloom );
	Row( m_lensDirt );
	Row( m_volumetrics );
	Row( m_bakedShadows );
	Row( m_shadowLights );
	Row( m_contactAo );
	Row( m_reflectionDepth );
	Row( m_pixelTextures );
	Row( m_muzzleFlashIntensity );
}

void CSourceGraphicsWindow::_Init()
{
	Configure( "PICTURE", 1120, 560 );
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
	m_resolution.SetNameAndStatus( "RESOLUTION", "Click or press Enter to open the resolution list" );
	m_resolution.SetPopupMode( true );
	m_resolution.Setup( m_modeLabelPtrs, m_modeValues, m_modeCount );
	m_resolution.onChanged = VoidCb( &CSourceGraphicsWindow::ResolutionChanged );
	AddItem( m_resolution );

	static const char *displayLabels[] = { "WINDOWED", "FULLSCREEN" };
	static const float displayValues[] = { 0.0f, 1.0f };
	m_displayMode.SetNameAndStatus( "DISPLAY MODE", "" );
	m_displayMode.Setup( displayLabels, displayValues, 2 );
	m_displayMode.LinkCvar( "fullscreen" );
	m_displayMode.onChanged = VoidCb( &CSourceGraphicsWindow::DisplayChanged );
	AddItem( m_displayMode );

	static const char *upscaleTypeLabelsAll[] = { "OFF (NATIVE)", "AMD FSR", "NVIDIA DLSS" };
	static const float upscaleTypeValuesAll[] = { 0.0f, 1.0f, 2.0f };
	m_upscalerType.SetNameAndStatus( "UPSCALER", "Choose native rendering or temporal upscaling" );
	m_upscalerType.Setup( upscaleTypeLabelsAll, upscaleTypeValuesAll, 3 );
	m_upscalerType.onChanged = VoidCb( &CSourceGraphicsWindow::UpscalerTypeChanged );
	AddItem( m_upscalerType );

	static const char *upscaleQualityLabels[] = {
		"NATIVE AA", "QUALITY", "BALANCED", "PERFORMANCE", "ULTRA PERF"
	};
	static const float upscaleQualityValues[] = { 5.0f, 1.0f, 2.0f, 3.0f, 4.0f };
	m_upscalerQuality.SetNameAndStatus( "UPSCALE QUALITY", "Internal render resolution preset for the active upscaler" );
	m_upscalerQuality.Setup( upscaleQualityLabels, upscaleQualityValues, 5 );
	m_upscalerQuality.onChanged = VoidCb( &CSourceGraphicsWindow::UpscalerQualityChanged );
	AddItem( m_upscalerQuality );

	m_upscalerSharpness.SetNameAndStatus( "UPSCALER SHARPNESS", "Post-upscale sharpening strength (0% disables sharpening)" );
	m_upscalerSharpness.SetupPercentage( 0.0f, 100.0f, 5.0f, 1.0f );
	m_upscalerSharpness.LinkCvar( "rt_sharpen_intensity" );
	AddItem( m_upscalerSharpness );

	m_gamma.SetNameAndStatus( "GAMMA", "" );
	// Preserve the renderer values and existing profiles; show the tuned
	// baseline as 100% and convert only at the control/cvar boundary.
	m_gamma.SetupPercentage( 100.0f / 2.74f, 300.0f / 2.74f, 1.0f, 2.74f );
	m_gamma.LinkCvar( "gamma" );
	AddItem( m_gamma );

	m_brightness.SetNameAndStatus( "BRIGHTNESS", "" );
	m_brightness.SetupPercentage( 0.0f, 200.0f / 0.60f, 5.0f, 0.60f );
	m_brightness.LinkCvar( "brightness" );
	AddItem( m_brightness );

	static const char *uiScaleLabels[] = { "70%", "80%", "90%", "100%", "110%", "125%", "140%" };
	static const float uiScaleValues[] = { 0.56f, 0.64f, 0.72f, 0.80f, 0.88f, 1.00f, 1.12f };
	m_uiScale.SetNameAndStatus( "MENU UI SCALE", "" );
	m_uiScale.Setup( uiScaleLabels, uiScaleValues, 7 );
	m_uiScale.LinkCvar( "ui_scale" );
	m_uiScale.onChanged = VoidCb( &CSourceGraphicsWindow::UIScaleChanged );
	AddItem( m_uiScale );

	m_vsync.SetNameAndStatus( "VERTICAL SYNC", "" );
	m_vsync.LinkCvar( "rt_vsync" );
	AddItem( m_vsync );

	m_bloom.SetNameAndStatus( "BLOOM", "" );
	m_bloom.LinkCvar( "rt_bloom" );
	AddItem( m_bloom );

	m_lensDirt.SetNameAndStatus( "LENS DIRT", "" );
	m_lensDirt.LinkCvar( "rt_bloom_dirt_enable" );
	AddItem( m_lensDirt );

	static const char *volumeLabels[] = { "OFF", "VOLUMETRIC", "DISTANCE FOG" };
	static const float volumeValues[] = { 0, 1, 2 };
	m_volumetrics.SetNameAndStatus( "VOLUMETRICS", "" );
	m_volumetrics.Setup( volumeLabels, volumeValues, 3 );
	m_volumetrics.LinkCvar( "rt_volume_type" );
	AddItem( m_volumetrics );

	m_bakedShadows.SetNameAndStatus( "BAKED STATIC SHADOWS", "Use GPU-baked shadow maps for static lights (faster, slightly softer)" );
	m_bakedShadows.LinkCvar( "rt_hybrid_baked_shadows" );
	AddItem( m_bakedShadows );

	static const char *shadowLightsLabels[] = { "LOW (2)", "MEDIUM (4)", "HIGH (6)" };
	static const float shadowLightsValues[] = { 2, 4, 6 };
	m_shadowLights.SetNameAndStatus( "SHADOW LIGHTS", "Max shadowed lights per pixel (lower is faster)" );
	m_shadowLights.Setup( shadowLightsLabels, shadowLightsValues, 3 );
	m_shadowLights.LinkCvar( "rt_hybrid_lights" );
	AddItem( m_shadowLights );

	static const char *contactAoLabels[] = { "OFF", "LOW", "HIGH" };
	static const float contactAoValues[] = { 0, 2, 4 };
	m_contactAo.SetNameAndStatus( "CONTACT AO", "Ray-traced contact ambient occlusion quality" );
	m_contactAo.Setup( contactAoLabels, contactAoValues, 3 );
	m_contactAo.LinkCvar( "rt_hybrid_ao_rays" );
	AddItem( m_contactAo );

	static const char *reflDepthLabels[] = { "LOW", "MEDIUM", "HIGH" };
	static const float reflDepthValues[] = { 2, 4, 6 };
	m_reflectionDepth.SetNameAndStatus( "REFLECTION DEPTH", "Max water and glass reflection / refraction bounces" );
	m_reflectionDepth.Setup( reflDepthLabels, reflDepthValues, 3 );
	m_reflectionDepth.LinkCvar( "rt_reflrefr_depth" );
	AddItem( m_reflectionDepth );

	m_pixelTextures.SetNameAndStatus( "PIXEL TEXTURES", "" );
	m_pixelTextures.LinkCvar( "rt_texture_nearest" );
	AddItem( m_pixelTextures );

	m_muzzleFlashIntensity.SetNameAndStatus( "MUZZLE FLASH", "0 disables the RT muzzle flash light" );
	m_muzzleFlashIntensity.Setup( 0.0f, 4.0f, 0.05f, 2 );
	m_muzzleFlashIntensity.LinkCvar( "rt_mzlflash" );
	AddItem( m_muzzleFlashIntensity );

	LayoutColumns();
}

void CSourceGraphicsWindow::SyncUpscalerControls()
{
	const int type = (int)m_upscalerType.GetSelectedValue();
	const bool active = type != 0;
	if( active )
	{
		ClearBits( m_upscalerQuality.iFlags, QMF_GRAYED );
		ClearBits( m_upscalerSharpness.iFlags, QMF_GRAYED );
	}
	else
	{
		SetBits( m_upscalerQuality.iFlags, QMF_GRAYED );
		SetBits( m_upscalerSharpness.iFlags, QMF_GRAYED );
	}
}

void CSourceGraphicsWindow::_VidInit()
{
	CenterWindow();
	LayoutColumns();

	// Match actual active width x height first so a stale vid_mode index never displays the wrong mode
	const int curW = (int)EngFuncs::GetCvarFloat( "width" );
	const int curH = (int)EngFuncs::GetCvarFloat( "height" );
	char curRes[64];
	snprintf( curRes, sizeof( curRes ), "%ix%i", curW, curH );
	bool matched = false;
	if( curW > 0 && curH > 0 )
	{
		for( int i = 0; i < m_modeCount; ++i )
		{
			if( !stricmp( m_modeLabels[i], curRes ) )
			{
				m_resolution.SetSelection( i );
				matched = true;
				break;
			}
		}
	}
	if( !matched )
	{
		const int mode = (int)EngFuncs::GetCvarFloat( "vid_mode" );
		for( int i = 0; i < m_modeCount; ++i )
		{
			if( (int)m_modeValues[i] == mode )
			{
				m_resolution.SetSelection( i );
				break;
			}
		}
	}

	m_dlssAvailable = EngFuncs::GetCvarFloat( "_rt_dlss_available" ) != 0.0f;
	const int dlss = (int)EngFuncs::GetCvarFloat( "rt_upscale_dlss" );
	const int fsr = (int)EngFuncs::GetCvarFloat( "rt_upscale_fsr2" );
	static const char *upscaleTypeLabelsAll[] = { "OFF (NATIVE)", "AMD FSR", "NVIDIA DLSS" };
	static const float upscaleTypeValuesAll[] = { 0.0f, 1.0f, 2.0f };
	m_upscalerType.Setup( upscaleTypeLabelsAll, upscaleTypeValuesAll, ( m_dlssAvailable || dlss > 0 ) ? 3 : 2 );

	int qualityVal = 2; // default Balanced
	if( fsr > 0 )
	{
		m_upscalerType.SetSelection( 1 );
		qualityVal = bound( 1, fsr, 5 );
	}
	else if( dlss > 0 )
	{
		m_upscalerType.SetSelection( 2 );
		qualityVal = bound( 1, dlss, 5 );
	}
	else
	{
		m_upscalerType.SetSelection( 0 );
	}
	// Map qualityVal (5=NativeAA, 1=Quality, 2=Balanced, 3=Perf, 4=UltraPerf) to index 0..4
	const int qualityIndex = ( qualityVal == 5 ) ? 0 : bound( 1, qualityVal, 4 );
	m_upscalerQuality.SetSelection( qualityIndex );
	SyncUpscalerControls();
}

void CSourceGraphicsWindow::ResolutionChanged()
{
	SourceUIApplyVideoMode( (int)m_resolution.GetSelectedValue() );
}

void CSourceGraphicsWindow::DisplayChanged()
{
	SourceUIApplyVideoMode( (int)m_resolution.GetSelectedValue() );
}

void CSourceGraphicsWindow::UpscalerTypeChanged()
{
	UpscalerQualityChanged();
	SyncUpscalerControls();
}

void CSourceGraphicsWindow::UpscalerQualityChanged()
{
	const int type = (int)m_upscalerType.GetSelectedValue();
	const int quality = (int)m_upscalerQuality.GetSelectedValue();
	if( type == 1 ) // AMD FSR
	{
		EngFuncs::CvarSetValue( "rt_upscale_dlss", 0.0f );
		EngFuncs::CvarSetValue( "rt_upscale_fsr2", (float)quality );
		if( quality == 5 )
			EngFuncs::CvarSetValue( "rt_renderscale", 0.0f );
	}
	else if( type == 2 ) // NVIDIA DLSS
	{
		EngFuncs::CvarSetValue( "rt_upscale_fsr2", 0.0f );
		EngFuncs::CvarSetValue( "rt_upscale_dlss", (float)quality );
		if( quality == 5 )
			EngFuncs::CvarSetValue( "rt_renderscale", 0.0f );
	}
	else // Native
	{
		EngFuncs::CvarSetValue( "rt_upscale_dlss", 0.0f );
		EngFuncs::CvarSetValue( "rt_upscale_fsr2", 0.0f );
	}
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
	Configure( "CONTROLS", 1120, 660 );
	AddChrome();
	m_keys.SetRect( 450, 74, 670, 530 );
	m_keys.SetModel( m_model );
	m_keys.SetupColumn( 0, "ACTION", 0.46f );
	m_keys.SetupColumn( 1, "KEY", 0.27f );
	m_keys.SetupColumn( 2, "ALTERNATE", 0.27f );
	m_keys.SetModernStyle( true, 29 );
	m_keys.bShowScrollBar = false;
	m_keys.iBackgroundColor = SourceUIColor( 0, 0, 0, 0 );
	m_keys.iHeaderColor = SourceUIColor( 236, 234, 222, 18 );
	BeginRows( 0, 74, 410, 42 );
	AddItem( m_keys );

	m_sensitivity.SetNameAndStatus( "MOUSE SENSITIVITY", "" );
	m_sensitivity.Setup( 0.2f, 20.0f, 0.1f, 1 );
	m_sensitivity.LinkCvar( "sensitivity" );
	Row( m_sensitivity );
	AddItem( m_sensitivity );

	CSourceCheckBox *checks[] = { &m_invert, &m_rawInput, &m_mouseFilter, &m_autoAim };
	const char *names[] = { "INVERT MOUSE", "RAW MOUSE INPUT", "MOUSE FILTER", "AUTO AIM" };
	const char *cvars[] = { NULL, "m_rawinput", "m_filter", "sv_aim" };
	for( int i = 0; i < 4; ++i )
	{
		checks[i]->SetNameAndStatus( names[i], "" );
		if( cvars[i] ) checks[i]->LinkCvar( cvars[i] );
		Row( *checks[i] );
		AddItem( *checks[i] );
	}
	m_invert.onChanged = VoidCb( &CSourceControlsWindow::ToggleInvert );

	m_unbind.SetNameAndStatus( "CLEAR KEY", "" );
	Gap( 30 );
	Row( m_unbind );
	m_unbind.onReleased = VoidCb( &CSourceControlsWindow::UnbindCurrent );
	AddItem( m_unbind );

	m_defaults.SetNameAndStatus( "DEFAULT KEYS", "" );
	Row( m_defaults );
	m_defaults.onReleased = VoidCb( &CSourceControlsWindow::ResetBindings );
	AddItem( m_defaults );
}

void CSourceControlsWindow::_VidInit()
{
	CenterWindow();
	const int gap = 36;
	const int leftW = Q_max( 260, (int)( size.w * 0.40f ) );
	const int rightW = Q_max( 260, size.w - leftW - gap );
	m_keys.SetRect( leftW + gap, 74, rightW, size.h - 130 );
	BeginRows( 0, 74, leftW, 42 );
	Row( m_sensitivity );
	Row( m_invert );
	Row( m_rawInput );
	Row( m_mouseFilter );
	Row( m_autoAim );
	Gap( 30 );
	Row( m_unbind );
	Row( m_defaults );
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
		const int bw = Q_min( m_scSize.w - (int)( 40 * uiStatic.scaleX ), (int)( 630 * uiStatic.scaleX ) );
		const int bh = (int)( 100 * uiStatic.scaleY );
		Point pos( m_scPos.x + ( m_scSize.w - bw ) / 2, m_scPos.y + ( m_scSize.h - bh ) / 2 );
		Size sz( bw, bh );
		SourceUIDrawPanel( pos, sz, 248 );
		CrtString( uiStatic.hBigFont, pos, sz, "PRESS A KEY",
			CRT_COL_WHITE, uiLargeFontSize * uiStatic.scaleY, QM_CENTER );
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
	void _VidInit() override;
	void SystemChanged();
	CSourceSlider m_master;
	CSourceSlider m_music;
	CSourceSlider m_suit;
	CSourceDropdown m_output;
	CSourceCheckBox m_room;
	CSourceDropdown m_system;
	CSourceDropdown m_interpolation;
	CSourceCheckBox m_disableDsp;
	CSourceCheckBox m_muteInactive;
	CSourceCheckBox m_reverse;
};

void CSourceAudioWindow::_Init()
{
	Configure( "SOUND", 820, 620 );
	AddChrome();
	BeginRows( 0, 74, 820, 42 );
	CSourceSlider *sliders[] = { &m_master, &m_music, &m_suit };
	const char *names[] = { "MASTER VOLUME", "MUSIC VOLUME", "SUIT VOICE VOLUME" };
	const char *cvars[] = { "volume", "MP3Volume", "suitvolume" };
	for( int i = 0; i < 3; ++i )
	{
		sliders[i]->SetNameAndStatus( names[i], "" );
		sliders[i]->Setup( 0.0f, 1.0f, 0.05f, 2 );
		sliders[i]->LinkCvar( cvars[i] );
		Row( *sliders[i] );
		AddItem( *sliders[i] );
	}
	static const char *outputs[] = { "HEADPHONES", "SPEAKERS" };
	static const float outputValues[] = { 1, 0 };
	m_output.SetNameAndStatus( "LISTENING WITH", "Headphones: sounds come from every direction, also from behind and above" );
	m_output.Setup( outputs, outputValues, 2 );
	m_output.LinkCvar( "s_headphones" );
	Row( m_output );
	AddItem( m_output );
	m_room.SetNameAndStatus( "ROOM SOUND", "Walls and doors muffle sounds, and every room has its own echo" );
	m_room.LinkCvar( "s_room" );
	Row( m_room );
	AddItem( m_room );
	static const char *systems[] = { "NEW", "HALF-LIFE" };
	static const float systemValues[] = { 1, 0 };
	m_system.SetNameAndStatus( "SOUND SYSTEM", "Half-Life: the old one, without the two settings above" );
	m_system.Setup( systems, systemValues, 2 );
	m_system.LinkCvar( "s_mixer" );
	m_system.onChanged = VoidCb( &CSourceAudioWindow::SystemChanged );
	Row( m_system );
	AddItem( m_system );
	static const char *labels[] = { "OFF", "BALANCED", "QUALITY" };
	static const float values[] = { 0, 1, 2 };
	m_interpolation.SetNameAndStatus( "SOUND INTERPOLATION", "" );
	m_interpolation.Setup( labels, values, 3 );
	m_interpolation.LinkCvar( "s_lerping" );
	Row( m_interpolation );
	AddItem( m_interpolation );
	CSourceCheckBox *checks[] = { &m_disableDsp, &m_muteInactive, &m_reverse };
	const char *checkNames[] = { "DISABLE DSP EFFECTS", "MUTE WHEN INACTIVE", "REVERSE AUDIO CHANNELS" };
	const char *checkCvars[] = { "dsp_off", "snd_mute_losefocus", "s_reverse_channels" };
	for( int i = 0; i < 3; ++i )
	{
		checks[i]->SetNameAndStatus( checkNames[i], "" );
		checks[i]->LinkCvar( checkCvars[i] );
		Row( *checks[i] );
		AddItem( *checks[i] );
	}
}

void CSourceAudioWindow::_VidInit()
{
	CenterWindow();
	BeginRows( 0, 74, size.w, 42 );
	Row( m_master );
	Row( m_music );
	Row( m_suit );
	Row( m_output );
	Row( m_room );
	Row( m_system );
	Row( m_interpolation );
	Row( m_disableDsp );
	Row( m_muteInactive );
	Row( m_reverse );
	SystemChanged();
}

// each system has settings of its own
void CSourceAudioWindow::SystemChanged()
{
	const bool old = EngFuncs::GetCvarFloat( "s_mixer" ) == 0.0f;
	m_output.SetGrayed( old );
	m_room.SetGrayed( old );
	m_interpolation.SetGrayed( !old );
	m_disableDsp.SetGrayed( !old );
}

class CSourceModSettingsWindow : public CSourceWindow
{
public:
	CSourceModSettingsWindow() : CSourceWindow( "CSourceModSettingsWindow" ) {}
	void Draw() override;
private:
	void _Init() override;
	void _VidInit() override;
	void LayoutColumns();
	void RagdollsChanged();
	void DismembermentChanged();
	CSourceCheckBox m_crosshair, m_hitMarkers, m_physicalBullets, m_ignoreCorpseFade, m_ragdolls, m_dismemberment, m_outlines;
	CSourceCheckBox m_crt, m_ammoAlways;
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
	// two columns of rows; the outline group on the right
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
	Configure( "OPTIONS", 1000, 640 );
	AddChrome();
	BeginRows( 0, 74, 470, 42 );
	CSourceCheckBox *checks[] = { &m_crosshair, &m_hitMarkers, &m_physicalBullets, &m_ignoreCorpseFade, &m_ragdolls, &m_dismemberment, &m_outlines };
	const char *names[] = { "CROSSHAIR", "HIT MARKERS", "PHYSICAL BULLETS", "IGNORE CORPSE FADE", "ENEMY RAGDOLLS", "DISMEMBERMENT", "ITEM OUTLINES" };
	const char *cvars[] = { "crosshair", "hit_markers", "sv_physical_bullets", "sv_ignore_monster_fade_corpse", "sv_ragdolls", "sv_dismemberment", "rt_interact_outline_enabled" };
	for( int i = 0; i < 7; ++i )
	{
		checks[i]->SetNameAndStatus( names[i], i == 2 ? "Experimental projectile simulation; hitscan is the default" :
			i == 3 ? "Keep monster corpses that maps normally fade out" :
			i == 4 ? "Enable physics for new enemy deaths; existing corpses keep their behavior" :
			i == 5 ? "Enable limb cuts and skeleton breakup; also enables required ragdolls" : "" );
		checks[i]->LinkCvar( cvars[i] );
		if( i == 6 )
			BeginRows( 530, 74, 470, 42 );
		Row( *checks[i] );
		AddItem( *checks[i] );
		if( i == 1 )
		{
			// the TV look and the ammo counter (client cvars)
			m_crt.SetNameAndStatus( "TV SCREEN EFFECT", "Scanlines and colour fringing on the interface" );
			m_crt.LinkCvar( "hud_crt" );
			Row( m_crt );
			AddItem( m_crt );
			m_ammoAlways.SetNameAndStatus( "ALWAYS SHOW AMMO", "Off: the counter fades out a few seconds after it changes" );
			m_ammoAlways.LinkCvar( "hud_ammo_always" );
			Row( m_ammoAlways );
			AddItem( m_ammoAlways );
			Gap( 20 );
		}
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
		{ "RANGE", "sv_interact_outline_radius", "Maximum distance for nearby item outlines, in world units", 96, 640, 8, 0 },
		{ "NEAR WIDTH", "rt_interact_outline_width", "Nearby outline thickness in pixels", 0, 32, 0.5f, 1 },
		{ "AIMED WIDTH", "rt_interact_outline_selected_width", "Outline thickness for the object you are aiming at, in pixels", 0, 32, 0.5f, 1 },
		{ "NEAR OPACITY", "rt_interact_outline_opacity", "Nearby outline opacity: 0 is invisible, 1 is fully opaque", 0, 1, 0.05f, 2 },
		{ "AIMED OPACITY", "rt_interact_outline_selected_opacity", "Targeted outline opacity: 0 is invisible, 1 is fully opaque", 0, 1, 0.05f, 2 },
		{ "PULSE", "rt_interact_outline_pulse_amount", "Set to 0 for steady outlines", 0, 1, 0.05f, 2 }
	};
	for( int i = 0; i < 6; ++i )
	{
		const OutlineSetting &setting = settings[i];
		m_outlineSliders[i].SetNameAndStatus( setting.name, setting.help );
		m_outlineSliders[i].Setup( setting.minimum, setting.maximum, setting.step, setting.precision );
		m_outlineSliders[i].LinkCvar( setting.cvar );
		Row( m_outlineSliders[i] );
		AddItem( m_outlineSliders[i] );
	}
	LayoutColumns();
}

void CSourceModSettingsWindow::LayoutColumns()
{
	const int gap = 44;
	const int colW = Q_max( 260, ( size.w - gap ) / 2 );

	BeginRows( 0, 74, colW, 42 );
	Row( m_crosshair );
	Row( m_hitMarkers );
	Row( m_crt );
	Row( m_ammoAlways );
	Gap( 20 );
	Row( m_physicalBullets );
	Row( m_ignoreCorpseFade );
	Row( m_ragdolls );
	Row( m_dismemberment );

	BeginRows( colW + gap, 74, colW, 42 );
	Row( m_outlines );
	for( int i = 0; i < 6; ++i )
		Row( m_outlineSliders[i] );
}

void CSourceModSettingsWindow::_VidInit()
{
	CenterWindow();
	LayoutColumns();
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
	Configure( m_quitToTitle ? "QUIT TO TITLE" : "QUIT GAME", 600, 300 );
	AddChrome();
	BeginRows( 0, 150, 300, 44 );
	// NO first: the safe answer is under the cursor
	m_no.SetNameAndStatus( "NO", "" ); Row( m_no );
	m_no.onReleased = VoidCb( &CSourceWindow::CloseWindow ); AddItem( m_no );
	m_yes.SetNameAndStatus( "YES", "" ); Row( m_yes );
	m_yes.onReleased = VoidCb( &CSourceConfirmWindow::Confirm ); AddItem( m_yes );
}

void CSourceConfirmWindow::Draw()
{
	CSourceWindow::Draw();
	Point pos( m_scPos.x + 34 * uiStatic.scaleX, m_scPos.y + 78 * uiStatic.scaleY );
	Size sz( m_scSize.w - 68 * uiStatic.scaleX, 78 * uiStatic.scaleY );
	CrtString( uiStatic.hDefaultFont, pos, sz,
		m_quitToTitle ? "Leave this game and go back to the title?" : "Turn off They Hunger?",
		CRT_COL_WHITE, uiMediumFontSize * uiStatic.scaleY, QM_LEFT );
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
