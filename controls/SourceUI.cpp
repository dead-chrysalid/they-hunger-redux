#include "extdll_menu.h"
#include "BaseMenu.h"
#include "SourceUI.h"
#include "Utils.h"
#include "Crt.h"

#include <math.h>

static Point g_sourceUIRenderOffset;

void SourceUISetRenderOffset( int x, int y )
{
	g_sourceUIRenderOffset = Point( x, y );
}

Point SourceUIRenderOffset()
{
	return g_sourceUIRenderOffset;
}

unsigned int SourceUIColor( int r, int g, int b, int a )
{
	return PackRGBA( r, g, b, a );
}

void SourceUIDrawPanel( Point pos, Size size, int alpha )
{
	UI_FillRect( pos, size, SourceUIColor( 0, 0, 0, alpha ) );
	UI_DrawRectangleExt( pos, size, SourceUIColor( 236, 234, 222, 150 ),
		Q_max( 1, (int)( 2.0f * uiStatic.scaleY ) ) );
}

// One settings row: ">" marks the focused row, the label sits left, the value
// area (returned) takes the right part. Every control draws through this so
// the menus read like a TV's setup screen.
static void SourceUIDrawRow( HFont font, Point pos, Size size, const char *label, bool focused, bool disabled,
	int charH, int &valueX, int &valueW )
{
	const int marker = (int)( 30 * uiStatic.scaleX );
	if( focused && !disabled )
		CrtString( font, pos, Size( marker, size.h ), ">", CRT_COL_WHITE, charH, QM_LEFT );
	CrtString( font, Point( pos.x + marker, pos.y ), Size( size.w - marker, size.h ), label,
		disabled ? CRT_COL_DISABLED : focused ? CRT_COL_WHITE : CRT_COL_DIM, charH, QM_LEFT );
	valueX = pos.x + (int)( size.w * 0.56f );
	valueW = size.w - ( valueX - pos.x );
}

void SourceUIDrawImageCover( CImage &image, int alpha, int offsetX, int offsetY )
{
	if( !image.IsValid() )
		return;

	// The supplied wallpaper is authored at 21:9. Some render paths report the
	// uploaded texture's power-of-two backing size here, which made a 16:9-like
	// crop get stretched across ultrawide displays. Enforce the authored aspect
	// on the destination instead and let narrower displays crop its sides.
	const float imageAspect = 3440.0f / 1440.0f;
	const float screenAspect = (float)ScreenWidth / (float)ScreenHeight;
	const int bleed = Q_max( 2, Q_max( abs( offsetX ), abs( offsetY ) ) + 2 );
	float drawWidth;
	float drawHeight;
	if( screenAspect > imageAspect )
	{
		drawWidth = ScreenWidth + bleed * 2.0f;
		drawHeight = drawWidth / imageAspect;
	}
	else
	{
		drawHeight = ScreenHeight + bleed * 2.0f;
		drawWidth = drawHeight * imageAspect;
	}
	const int drawX = (int)( ( ScreenWidth - drawWidth ) * 0.5f ) + offsetX;
	const int drawY = (int)( ( ScreenHeight - drawHeight ) * 0.5f ) + offsetY;

	EngFuncs::PIC_Set( image, 255, 255, 255, bound( 0, alpha, 255 ) );
	if( alpha < 255 )
		EngFuncs::PIC_DrawTrans( drawX, drawY, (int)drawWidth, (int)drawHeight );
	else
		EngFuncs::PIC_Draw( drawX, drawY, (int)drawWidth, (int)drawHeight );
}

CSourceButton::CSourceButton() : CMenuBaseItem(), m_compact( false ),
	m_notificationCvar( NULL ), m_notification()
{
	SetCharSize( QM_MENUFONT );
	eTextAlignment = QM_CENTER;
	eFocusAnimation = QM_NOFOCUSANIMATION;
	colorBase = SourceUIColor( 232, 232, 228, 255 );
	colorFocus = SourceUIColor( 255, 255, 255, 255 );
}

void CSourceButton::SetNotificationCvar( const char *name )
{
	m_notificationCvar = name;
	if( name )
		m_notification = SOURCE_UI_NOTIFICATION;
	else
		m_notification.Reset();
}

bool CSourceButton::KeyDown( int key )
{
	if( UI::Key::IsEnter( key ) ||
		( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
	{
		_Event( QM_PRESSED );
		return true;
	}
	return false;
}

bool CSourceButton::KeyUp( int key )
{
	if( UI::Key::IsEnter( key ) ||
		( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
	{
		_Event( QM_RELEASED );
		PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
		return true;
	}
	return false;
}

void CSourceButton::Draw()
{
	const bool focused = this == m_pParent->ItemAtCursor();
	const bool disabled = ( iFlags & QMF_GRAYED ) != 0;
	const Point renderOffset = SourceUIRenderOffset();
	Point drawPos( m_scPos.x + renderOffset.x, m_scPos.y + renderOffset.y );

	// "> LABEL": the cursor of an old TV menu, no boxes
	const int marker = (int)( ( m_compact ? 30.0f : 40.0f ) * uiStatic.scaleX );
	const bool centered = eTextAlignment & QM_CENTER;
	Point textPos( drawPos.x + ( centered ? 0 : marker ), drawPos.y );
	Size textSize( m_scSize.w - ( centered ? 0 : marker ), m_scSize.h );
	if( focused && !disabled )
	{
		if( centered )
		{
			const int textW = g_FontMgr->GetTextWideScaled( font, szName, m_scChSize );
			CrtString( font, Point( drawPos.x + ( m_scSize.w - textW ) / 2 - marker, drawPos.y ), Size( marker, m_scSize.h ),
				">", CRT_COL_WHITE, m_scChSize, QM_LEFT );
		}
		else
			CrtString( font, drawPos, Size( marker, m_scSize.h ), ">", CRT_COL_WHITE, m_scChSize, QM_LEFT );
	}
	CrtString( font, textPos, textSize, szName,
		disabled ? CRT_COL_DISABLED : focused ? CRT_COL_WHITE : CRT_COL_DIM, m_scChSize, eTextAlignment );

	if( m_notificationCvar && EngFuncs::GetCvarFloat( m_notificationCvar ) > 0.0f )
	{
		if( focused )
			EngFuncs::CvarSetValue( m_notificationCvar, 0.0f );
		else
		{
			// "NEW" tag instead of an icon
			const int tagW = (int)( 60 * uiStatic.scaleX );
			CrtString( uiStatic.hSmallFont, Point( drawPos.x + m_scSize.w - tagW, drawPos.y ), Size( tagW, m_scSize.h ),
				"NEW", CRT_COL_RED, uiSmallFontSize * uiStatic.scaleY, QM_RIGHT );
		}
	}
}

CSourceImageButton::CSourceImageButton() : CMenuBaseItem(), m_image(), m_clickSoundEnabled( true )
{
	SetCharSize( QM_MENUFONT );
	eTextAlignment = QM_LEFT;
}

bool CSourceImageButton::KeyDown( int key )
{
	if( UI::Key::IsEnter( key ) ||
		( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
	{
		_Event( QM_PRESSED );
		return true;
	}
	return false;
}

bool CSourceImageButton::KeyUp( int key )
{
	if( UI::Key::IsEnter( key ) ||
		( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
	{
		_Event( QM_RELEASED );
		if( m_clickSoundEnabled )
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
		return true;
	}
	return false;
}

void CSourceImageButton::Draw()
{
	const bool focused = this == m_pParent->ItemAtCursor();
	if( !m_image.IsValid() )
	{
		// pictureless: a plain row (window close "X", episode rows)
		const bool closeBox = !szName || !szName[0];
		if( closeBox )
		{
			CrtString( uiStatic.hBigFont, m_scPos, m_scSize, "X", focused ? CRT_COL_WHITE : CRT_COL_DIM,
				uiLargeFontSize * uiStatic.scaleY, QM_CENTER );
			return;
		}
		int vx, vw;
		SourceUIDrawRow( font, m_scPos, m_scSize, szName, focused, ( iFlags & QMF_GRAYED ) != 0, m_scChSize, vx, vw );
		return;
	}
	UI_DrawPic( m_scPos, m_scSize, focused ? uiColorWhite : SourceUIColor( 200, 200, 196, 255 ), m_image );
	if( focused )
		UI_DrawRectangleExt( m_scPos, m_scSize, CRT_COL_WHITE, Q_max( 1, (int)( 2 * uiStatic.scaleY ) ) );
}

CSourceCheckBox::CSourceCheckBox() : CMenuEditable(), m_checked( false ), m_invert( false ),
	m_box( SOURCE_UI_CHECKBOX ), m_skull( SOURCE_UI_SKULL )
{
	SetSize( 28, 28 );
	SetCharSize( QM_DEFAULTFONT );
	eFocusAnimation = QM_NOFOCUSANIMATION;
	colorBase = uiColorWhite;
	colorFocus = uiColorWhite;
	bUpdateImmediately = true;
}

void CSourceCheckBox::LinkCvar( const char *name, bool invert )
{
	m_invert = invert;
	CMenuEditable::LinkCvar( name, CVAR_VALUE );
}

void CSourceCheckBox::VidInit()
{
	CMenuEditable::VidInit();
	m_textPos = Point( m_scPos.x + m_scSize.w + 12 * uiStatic.scaleX, m_scPos.y );
	m_textSize = Size( Q_max( 1, (int)( 360 * uiStatic.scaleX ) ), m_scSize.h );
}

bool CSourceCheckBox::KeyDown( int key )
{
	if( UI::Key::IsEnter( key ) ||
		( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
	{
		_Event( QM_PRESSED );
		return true;
	}
	return false;
}

bool CSourceCheckBox::KeyUp( int key )
{
	if( UI::Key::IsEnter( key ) ||
		( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
	{
		Toggle();
		_Event( QM_RELEASED );
		PlayLocalSound( uiStatic.sounds[SND_GLOW] );
		return true;
	}
	return false;
}

void CSourceCheckBox::Toggle()
{
	m_checked = !m_checked;
	if( m_szCvarName )
	{
		SetCvarValue( m_invert ? !m_checked : m_checked );
		WriteCvar();
	}
	_Event( QM_CHANGED );
}

void CSourceCheckBox::Draw()
{
	const bool focused = this == m_pParent->ItemAtCursor();
	int vx, vw;
	SourceUIDrawRow( font, m_scPos, m_scSize, szName, focused, ( iFlags & QMF_GRAYED ) != 0, m_scChSize, vx, vw );
	CrtString( font, Point( vx, m_scPos.y ), Size( vw, m_scSize.h ), m_checked ? "ON" : "OFF",
		m_checked ? CRT_COL_WHITE : CRT_COL_FAINT, m_scChSize, QM_RIGHT );
}

void CSourceCheckBox::UpdateEditable()
{
	const bool raw = CvarValue() != 0.0f;
	m_checked = m_invert ? !raw : raw;
}

CSourceSlider::CSourceSlider() : CMenuEditable(), m_minimum( 0.0f ), m_maximum( 1.0f ),
	m_step( 0.05f ), m_value( 0.0f ), m_precision( 2 ), m_cvarScale( 1.0f ), m_percentage( false ), m_dragging( false )
{
	SetSize( 360, 52 );
	SetCharSize( QM_SMALLFONT );
	bUpdateImmediately = true;
}

void CSourceSlider::LinkCvar( const char *name )
{
	CMenuEditable::LinkCvar( name, CVAR_VALUE );
}

void CSourceSlider::Setup( float minimum, float maximum, float step, int precision )
{
	m_minimum = minimum;
	m_maximum = maximum;
	m_step = step;
	m_precision = precision;
}

void CSourceSlider::SetupPercentage( float minimum, float maximum, float step, float baseline )
{
	Setup( minimum, maximum, step, 0 );
	m_cvarScale = baseline / 100.0f;
	m_percentage = true;
}

void CSourceSlider::ChangeBy( float amount )
{
	m_value = bound( m_minimum, m_value + amount, m_maximum );
	if( m_step > 0.0f )
	{
		const float origin = m_percentage ? 0.0f : m_minimum;
		m_value = floorf( ( m_value - origin ) / m_step + 0.5f ) * m_step + origin;
	}
	m_value = bound( m_minimum, m_value, m_maximum );
	SetCvarValue( m_value * m_cvarScale );
	WriteCvar();
	_Event( QM_CHANGED );
}

void CSourceSlider::SetFromCursor()
{
	const int railStart = m_scPos.x + (int)( m_scSize.w * 0.56f );
	const int railWidth = Q_max( 1, (int)( m_scSize.w * 0.44f ) - (int)( 92 * uiStatic.scaleX ) );
	const float fraction = bound( 0.0f, (float)( uiStatic.cursorX - railStart ) / railWidth, 1.0f );
	m_value = m_minimum + ( m_maximum - m_minimum ) * fraction;
	if( m_step > 0.0f )
	{
		const float origin = m_percentage ? 0.0f : m_minimum;
		m_value = floorf( ( m_value - origin ) / m_step + 0.5f ) * m_step + origin;
	}
	m_value = bound( m_minimum, m_value, m_maximum );
	SetCvarValue( m_value * m_cvarScale );
	WriteCvar();
	_Event( QM_CHANGED );
}

bool CSourceSlider::KeyDown( int key )
{
	if( UI::Key::IsLeftArrow( key ) )
	{
		ChangeBy( -m_step );
		PlayLocalSound( uiStatic.sounds[SND_KEY] );
		return true;
	}
	if( UI::Key::IsRightArrow( key ) )
	{
		ChangeBy( m_step );
		PlayLocalSound( uiStatic.sounds[SND_KEY] );
		return true;
	}
	if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) )
	{
		m_dragging = true;
		SetFromCursor();
		return true;
	}
	return false;
}

bool CSourceSlider::KeyUp( int key )
{
	if( UI::Key::IsLeftMouse( key ) && m_dragging )
	{
		m_dragging = false;
		PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
		return true;
	}
	return false;
}

bool CSourceSlider::MouseMove( int x, int y )
{
	if( m_dragging )
		SetFromCursor();
	return true;
}

void CSourceSlider::Draw()
{
	const bool focused = this == m_pParent->ItemAtCursor();
	int vx, vw;
	SourceUIDrawRow( font, m_scPos, m_scSize, szName, focused, ( iFlags & QMF_GRAYED ) != 0, m_scChSize, vx, vw );
	char valueText[64];
	snprintf( valueText, sizeof( valueText ), "%.*f%s", m_precision, m_value, m_percentage ? "%" : "" );
	const int numberW = (int)( 92 * uiStatic.scaleX );
	CrtString( font, Point( vx, m_scPos.y ), Size( vw, m_scSize.h ), valueText,
		focused ? CRT_COL_WHITE : CRT_COL_DIM, m_scChSize, QM_RIGHT );
	const float fraction = m_maximum > m_minimum ?
		bound( 0.0f, ( m_value - m_minimum ) / ( m_maximum - m_minimum ), 1.0f ) : 0.0f;
	const int barH = Q_max( 6, (int)( m_scSize.h * 0.40f ));
	CrtSegmentBar( vx, m_scPos.y + ( m_scSize.h - barH ) / 2, vw - numberW, barH, 20, fraction,
		focused ? CRT_COL_WHITE : CRT_COL_DIM );
}

void CSourceSlider::UpdateEditable()
{
	m_value = bound( m_minimum, CvarValue() / m_cvarScale, m_maximum );
}

CSourceDropdown *CSourceDropdown::s_openDropdown = NULL;

CSourceDropdown::CSourceDropdown() : CMenuEditable(), m_count( 0 ), m_selection( 0 ),
	m_rowHeight( 34 ), m_scRowHeight( 34 ), m_scLabelHeight( 18 ), m_open( false ),
	m_background( SOURCE_UI_DROPDOWN ), m_arrow( SOURCE_UI_DROPDOWN_ARROW )
{
	memset( m_labels, 0, sizeof( m_labels ) );
	memset( m_values, 0, sizeof( m_values ) );
	SetCharSize( QM_SMALLFONT );
	bUpdateImmediately = true;
}

void CSourceDropdown::LinkCvar( const char *name )
{
	CMenuEditable::LinkCvar( name, CVAR_VALUE );
}

void CSourceDropdown::Setup( const char *const *labels, const float *values, int count )
{
	m_count = bound( 0, count, (int)MAX_OPTIONS );
	for( int i = 0; i < m_count; ++i )
	{
		Q_strncpy( m_labels[i], labels[i] ? labels[i] : "", sizeof( m_labels[i] ) );
		m_values[i] = values ? values[i] : (float)i;
	}
	size.h = 22 + m_rowHeight;
}

void CSourceDropdown::SetSelection( int selection, bool apply )
{
	m_selection = m_count > 0 ? bound( 0, selection, m_count - 1 ) : 0;
	if( apply )
		ApplySelection();
}

float CSourceDropdown::GetSelectedValue() const
{
	return m_count > 0 ? m_values[m_selection] : 0.0f;
}

const char *CSourceDropdown::GetSelectedLabel() const
{
	return m_count > 0 ? m_labels[m_selection] : "";
}

void CSourceDropdown::Close()
{
	m_open = false;
	if( s_openDropdown == this )
		s_openDropdown = NULL;
}

void CSourceDropdown::ApplySelection()
{
	if( m_szCvarName )
	{
		SetCvarValue( GetSelectedValue() );
		WriteCvar();
	}
	_Event( QM_CHANGED );
}

bool CSourceDropdown::CursorInClosedBox() const
{
	return UI_CursorInRect( m_scPos.x, m_scPos.y + m_scLabelHeight,
		m_scSize.w, m_scRowHeight );
}

bool CSourceDropdown::CursorInPopup() const
{
	return m_open && UI_CursorInRect( m_scPos.x,
		m_scPos.y + m_scLabelHeight + m_scRowHeight,
		m_scSize.w, m_scRowHeight * m_count );
}

int CSourceDropdown::SelectionAtCursor() const
{
	if( !CursorInPopup() )
		return -1;
	return bound( 0, ( uiStatic.cursorY - ( m_scPos.y + m_scLabelHeight + m_scRowHeight ) ) /
		Q_max( 1, m_scRowHeight ), m_count - 1 );
}

bool CSourceDropdown::MouseMove( int x, int y )
{
	return true; // the whole row takes the pointer, like the other rows
}

bool CSourceDropdown::KeyDown( int key )
{
	if( m_count <= 0 )
		return false;
	int step = 0;
	if( UI::Key::IsLeftArrow( key ) )
		step = -1;
	else if( UI::Key::IsRightArrow( key ) || UI::Key::IsEnter( key ) )
		step = 1;
	else if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) )
		step = uiStatic.cursorX < m_scPos.x + (int)( m_scSize.w * 0.78f ) ? -1 : 1;
	if( !step )
		return false;
	SetSelection( ( m_selection + step + m_count ) % m_count, true );
	PlayLocalSound( uiStatic.sounds[SND_MOVE] );
	return true;
}

bool CSourceDropdown::KeyUp( int key )
{
	return UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS );
}

void CSourceDropdown::Think()
{
	m_open = false;
}

void CSourceDropdown::VidInit()
{
	if( size.h <= 0 )
		size.h = 40;
	CMenuEditable::VidInit();
	m_scRowHeight = m_scSize.h;
	m_scLabelHeight = 0;
}

void CSourceDropdown::Draw()
{
	const bool focused = this == m_pParent->ItemAtCursor();
	int vx, vw;
	SourceUIDrawRow( font, m_scPos, m_scSize, szName, focused, ( iFlags & QMF_GRAYED ) != 0, m_scChSize, vx, vw );
	// < VALUE >
	const int tri = Q_max( 8, (int)( m_scSize.h * 0.34f ));
	const unsigned int c = focused ? CRT_COL_WHITE : CRT_COL_DIM;
	if( focused && m_count > 1 )
	{
		CrtTriangle( vx + tri / 2, m_scPos.y + m_scSize.h / 2, tri, CRT_TRI_LEFT, c, true );
		CrtTriangle( vx + vw - tri / 2, m_scPos.y + m_scSize.h / 2, tri, CRT_TRI_RIGHT, c, true );
	}
	CrtString( font, Point( vx + tri * 2, m_scPos.y ), Size( vw - tri * 4, m_scSize.h ), GetSelectedLabel(),
		c, m_scChSize, QM_CENTER );
}

void CSourceDropdown::DrawPopup()
{
}

void CSourceDropdown::UpdateEditable()
{
	if( m_count <= 0 )
		return;
	int best = 0;
	float bestDistance = fabsf( m_values[0] - CvarValue() );
	for( int i = 1; i < m_count; ++i )
	{
		const float distance = fabsf( m_values[i] - CvarValue() );
		if( distance < bestDistance )
		{
			best = i;
			bestDistance = distance;
		}
	}
	m_selection = best;
}

CSourceWindow::CSourceWindow( const char *name ) : CMenuBaseWindow( name ),
	m_title( "" ), m_windowWidth( 900 ), m_windowHeight( 620 ), m_close()
{
	bAllowDrag = false;
}

void CSourceWindow::Configure( const char *title, int width, int height )
{
	m_title = title;
	m_windowWidth = width;
	m_windowHeight = height;
	CenterWindow();
}

void CSourceWindow::CenterWindow()
{
	const int width = Q_min( m_windowWidth, Q_max( 640, uiStatic.width - 64 ) );
	const int height = Q_min( m_windowHeight, 720 );
	// UI scaling creates a centered virtual 1024x768 canvas inside the real
	// framebuffer. Absolute windows need the canvas' vertical offset as well as
	// the ordinary half-difference or they sit above the physical screen center.
	SetRect( ( uiStatic.width - width ) / 2,
		uiStatic.yOffset + ( 768 - height ) / 2, width, height );
	m_close.SetRect( width - 44, 6, 40, 40 );
}

void CSourceWindow::BeginRows( int x, int y, int w, int rowHeight )
{
	m_rowX = x;
	m_rowY = y;
	m_rowW = w;
	m_rowH = rowHeight;
}

void CSourceWindow::Row( CMenuBaseItem &item )
{
	// one type size for every row, whatever the control's default
	item.SetCharSize( QM_DEFAULTFONT );
	item.SetRect( m_rowX, m_rowY, m_rowW, m_rowH );
	m_rowY += m_rowH;
}

void CSourceWindow::Gap( int pixels )
{
	m_rowY += pixels;
}

void CSourceWindow::AddChrome()
{
	m_close.SetNameAndStatus( "", "" );
	// no picture: draws as a plain "X"
	m_close.SetClickSoundEnabled( false );
	m_close.onReleased = VoidCb( &CSourceWindow::CloseWindow );
	AddItem( m_close );
}

void CSourceWindow::VidInit()
{
	// Every Source window is positioned in virtual screen coordinates. Rebuild
	// that origin whenever the video mode changes; otherwise windows that were
	// first opened at the old resolution retain its center until a restart.
	CenterWindow();
	CMenuBaseWindow::VidInit();
}

void CSourceWindow::Draw()
{
#if XASH_RAYTRACING
	// Child windows keep the background blur active. WindowSystem owns the
	// per-window sharp/blur layer selection so transitions cannot invert it.
	EngFuncs::CvarSetValue( "_rt_menu_blur", 1.0f );
#endif
	// a full TV setup page: black, title, thin rule, hints at the bottom
	UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, SourceUIColor( 0, 0, 0, 244 ) );
	HFont titleFont = uiStatic.hMenuFont ? uiStatic.hMenuFont : uiStatic.hBigFont;
	Point titlePos( m_scPos.x, m_scPos.y );
	Size titleSize( m_scSize.w - 60 * uiStatic.scaleX, 46 * uiStatic.scaleY );
	CrtString( titleFont, titlePos, titleSize, m_title, CRT_COL_WHITE, (int)( 44 * uiStatic.scaleY ), QM_LEFT );
	CrtFillRect( m_scPos.x, m_scPos.y + 54 * uiStatic.scaleY, m_scSize.w, Q_max( 1, (int)( 2 * uiStatic.scaleY ) ),
		SourceUIColor( 236, 234, 222, 140 ) );
	CrtFillRect( m_scPos.x, m_scPos.y + m_scSize.h - 40 * uiStatic.scaleY, m_scSize.w, Q_max( 1, (int)( 2 * uiStatic.scaleY ) ),
		SourceUIColor( 236, 234, 222, 70 ) );
	CMenuBaseItem *focusedItem = ItemAtCursor();
	const char *hint = focusedItem && focusedItem->szStatusText && focusedItem->szStatusText[0] ? focusedItem->szStatusText :
		"UP/DOWN  SELECT     LEFT/RIGHT  ADJUST     ENTER  CONFIRM     ESC  BACK";
	CrtString( uiStatic.hSmallFont, Point( m_scPos.x, m_scPos.y + m_scSize.h - 34 * uiStatic.scaleY ),
		Size( m_scSize.w, 30 * uiStatic.scaleY ), hint,
		CRT_COL_FAINT, (int)( uiSmallFontSize * uiStatic.scaleY ), QM_LEFT );
	CMenuBaseWindow::Draw();
}

bool CSourceWindow::MouseMove( int x, int y )
{
	CSourceDropdown *dropdown = CSourceDropdown::OpenDropdown();
	if( dropdown && dropdown->Parent() == this && dropdown->CapturesCursor() )
	{
		// The popup is intentionally drawn outside the dropdown item's normal
		// rectangle. Keep it modal for pointer focus so controls geometrically
		// underneath its rows cannot hover, sound, or arm themselves.
		FOR_EACH_VEC( m_pItems, i )
		{
			if( m_pItems[i] != dropdown )
				ClearBits( m_pItems[i]->iFlags, QMF_HASMOUSEFOCUS );
		}
		SetCursorToItem( *dropdown );
		SetBits( dropdown->iFlags, QMF_HASMOUSEFOCUS );
		dropdown->MouseMove( x, y );
		return true;
	}

	return CMenuBaseWindow::MouseMove( x, y );
}

bool CSourceWindow::KeyDown( int key )
{
	CSourceDropdown *dropdown = CSourceDropdown::OpenDropdown();
	if( dropdown && dropdown->Parent() == this )
	{
		if( UI::Key::IsEscape( key ) )
		{
			dropdown->Close();
			return true;
		}
		if( UI::Key::IsLeftMouse( key ) )
		{
			if( dropdown->KeyDown( key ) )
				return true;
			dropdown->Close();
			return true;
		}
	}
	return CMenuBaseWindow::KeyDown( key );
}

bool CSourceWindow::KeyUp( int key )
{
	CSourceDropdown *dropdown = CSourceDropdown::OpenDropdown();
	if( dropdown && dropdown->Parent() == this && UI::Key::IsLeftMouse( key ) )
		return dropdown->KeyUp( key );
	return CMenuBaseWindow::KeyUp( key );
}

void CSourceWindow::Hide()
{
	if( CSourceDropdown::OpenDropdown() &&
		CSourceDropdown::OpenDropdown()->Parent() == this )
		CSourceDropdown::OpenDropdown()->Close();
	EngFuncs::ClientCmd( FALSE, "trysaveconfig\n" );
	CMenuBaseWindow::Hide();
}

void CSourceWindow::CloseWindow()
{
	Hide();
}
