#include "extdll_menu.h"
#include "BaseMenu.h"
#include "SourceUI.h"
#include "Utils.h"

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
	UI_FillRect( pos, size, SourceUIColor( 5, 5, 6, alpha ) );
	UI_DrawRectangleExt( pos, size, SourceUIColor( 190, 190, 184, 105 ),
		Q_max( 1, (int)( 1.0f * uiStatic.scaleY ) ) );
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
	if( focused && !disabled )
		UI_FillRect( drawPos, m_scSize, SourceUIColor( 255, 255, 255, 18 ) );

	const int inset = (int)( ( m_compact ? 8.0f : 12.0f ) * uiStatic.scaleX );
	Point textPos( drawPos.x + inset, drawPos.y );
	Size textSize( m_scSize.w - inset * 2, m_scSize.h );
	UI_DrawString( font, textPos, textSize, szName,
		disabled ? SourceUIColor( 115, 115, 112 ) : focused ? colorFocus : colorBase, m_scChSize, eTextAlignment,
		ETF_FORCECOL | ( iFlags & QMF_DROPSHADOW ? ETF_SHADOW : 0 ) );

	if( m_notificationCvar && EngFuncs::GetCvarFloat( m_notificationCvar ) > 0.0f )
	{
		if( focused )
		{
			EngFuncs::CvarSetValue( m_notificationCvar, 0.0f );
		}
		else if( m_notification.IsValid() )
		{
			const int size = Q_max( 14, (int)( 18.0f * uiStatic.scaleY ) );
			UI_DrawPic( drawPos.x + m_scSize.w - size - Q_max( 4, inset / 2 ),
				drawPos.y + Q_max( 2, ( m_scSize.h - size ) / 2 ), size, size,
				uiColorWhite, m_notification, QM_DRAWTRANS );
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
	if( m_image.IsValid() )
		UI_DrawPic( m_scPos, m_scSize, uiColorWhite, m_image, QM_DRAWTRANS );

	const bool focused = this == m_pParent->ItemAtCursor();
	if( focused )
	{
		UI_FillRect( m_scPos, m_scSize, SourceUIColor( 255, 255, 255, 20 ) );
		UI_DrawRectangleExt( m_scPos, m_scSize, SourceUIColor( 255, 255, 255, 255 ),
			Q_max( 2, (int)( 2.0f * uiStatic.scaleY ) ) );
	}

	if( szName && szName[0] )
	{
		// The supplied episode placeholders contain baked-in labels. A deeper
		// caption band lets every card present its actual episode name cleanly.
		const int bandHeight = Q_max( m_scChSize + 18, (int)( 70.0f * uiStatic.scaleY ) );
		Point bandPos( m_scPos.x, m_scPos.y + m_scSize.h - bandHeight );
		Size bandSize( m_scSize.w, bandHeight );
		UI_FillRect( bandPos, bandSize, SourceUIColor( 0, 0, 0, 245 ) );
		bandPos.x += 10 * uiStatic.scaleX;
		bandSize.w -= 20 * uiStatic.scaleX;
		UI_DrawString( font, bandPos, bandSize, szName, uiColorWhite, m_scChSize,
			QM_LEFT, ETF_FORCECOL | ETF_SHADOW );
	}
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
	if( m_box.IsValid() )
		UI_DrawPic( m_scPos, m_scSize, focused ? uiColorWhite : SourceUIColor( 215, 215, 210, 255 ), m_box );
	else
		UI_DrawRectangleExt( m_scPos, m_scSize, uiColorWhite, Q_max( 1, (int)uiStatic.scaleY ) );

	if( m_checked )
	{
		const int inset = Q_max( 3, (int)( 4.0f * uiStatic.scaleY ) );
		UI_DrawPic( m_scPos.x + inset, m_scPos.y + inset,
			m_scSize.w - inset * 2, m_scSize.h - inset * 2, uiColorWhite, m_skull, QM_DRAWTRANS );
	}

	UI_DrawString( font, m_textPos, m_textSize, szName,
		focused ? uiColorWhite : SourceUIColor( 218, 218, 214, 255 ),
		m_scChSize, QM_LEFT, ETF_FORCECOL );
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
	const int railStart = m_scPos.x;
	const int railWidth = Q_max( 1, m_scSize.w );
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
	char valueText[64];
	snprintf( valueText, sizeof( valueText ), "%.*f%s", m_precision, m_value, m_percentage ? "%" : "" );
	UI_DrawString( font, m_scPos.x, m_scPos.y, m_scSize.w, m_scChSize, szName,
		SourceUIColor( 218, 218, 214, 255 ), m_scChSize, QM_LEFT, ETF_FORCECOL );
	UI_DrawString( font, m_scPos.x, m_scPos.y, m_scSize.w, m_scChSize, valueText,
		uiColorWhite, m_scChSize, QM_RIGHT, ETF_FORCECOL );

	const int railY = m_scPos.y + m_scSize.h - Q_max( 7, (int)( 8 * uiStatic.scaleY ) );
	const int railH = Q_max( 2, (int)( 2 * uiStatic.scaleY ) );
	UI_FillRect( m_scPos.x, railY, m_scSize.w, railH, SourceUIColor( 120, 120, 118, 220 ) );
	const float fraction = m_maximum > m_minimum ?
		bound( 0.0f, ( m_value - m_minimum ) / ( m_maximum - m_minimum ), 1.0f ) : 0.0f;
	const int knobX = m_scPos.x + (int)( fraction * m_scSize.w );
	const int knob = Q_max( 8, (int)( 10 * uiStatic.scaleY ) );
	UI_FillRect( knobX - knob / 2, railY - knob / 2, knob, knob, uiColorWhite );
	if( this == m_pParent->ItemAtCursor() )
		UI_DrawRectangleExt( m_scPos.x, railY - knob, m_scSize.w, knob * 2,
			SourceUIColor( 255, 255, 255, 100 ), Q_max( 1, (int)uiStatic.scaleY ) );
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
	return CursorInClosedBox() || CursorInPopup();
}

bool CSourceDropdown::KeyDown( int key )
{
	if( UI::Key::IsEnter( key ) )
	{
		if( s_openDropdown && s_openDropdown != this )
			s_openDropdown->Close();
		m_open = !m_open;
		s_openDropdown = m_open ? this : NULL;
		return true;
	}
	if( m_open && UI::Key::IsUpArrow( key ) )
	{
		SetSelection( m_selection - 1, true );
		PlayLocalSound( uiStatic.sounds[SND_MOVE] );
		return true;
	}
	if( m_open && UI::Key::IsDownArrow( key ) )
	{
		SetSelection( m_selection + 1, true );
		PlayLocalSound( uiStatic.sounds[SND_MOVE] );
		return true;
	}
	if( UI::Key::IsEscape( key ) && m_open )
	{
		Close();
		return true;
	}
	if( UI::Key::IsLeftMouse( key ) && ( CursorInClosedBox() || CursorInPopup() ) )
		return true;
	return false;
}

bool CSourceDropdown::KeyUp( int key )
{
	if( UI::Key::IsLeftMouse( key ) )
	{
		if( CursorInClosedBox() )
		{
			if( s_openDropdown && s_openDropdown != this )
				s_openDropdown->Close();
			m_open = !m_open;
			s_openDropdown = m_open ? this : NULL;
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			return true;
		}
		const int choice = SelectionAtCursor();
		if( choice >= 0 )
		{
			SetSelection( choice, true );
			Close();
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			return true;
		}
	}
	return false;
}

void CSourceDropdown::Think()
{
	if( m_open && m_pParent && m_pParent->ItemAtCursor() != this && !CursorInPopup() )
		Close();
}

void CSourceDropdown::VidInit()
{
	// Callers use a zero logical height so the popup does not affect layout.
	// Restore a real closed-control hitbox before calculating screen bounds.
	if( size.h <= 0 )
		size.h = 22 + m_rowHeight;
	CMenuEditable::VidInit();
	m_scRowHeight = Q_max( 24, (int)( m_rowHeight * uiStatic.scaleY ) );
	m_scLabelHeight = Q_max( m_scChSize + 3, (int)( 20 * uiStatic.scaleY ) );
}

void CSourceDropdown::Draw()
{
	UI_DrawString( font, m_scPos.x, m_scPos.y, m_scSize.w, m_scLabelHeight,
		szName, SourceUIColor( 218, 218, 214, 255 ), m_scChSize, QM_LEFT, ETF_FORCECOL );
	Point boxPos( m_scPos.x, m_scPos.y + m_scLabelHeight );
	Size boxSize( m_scSize.w, m_scRowHeight );
	if( m_background.IsValid() )
		UI_DrawPic( boxPos, boxSize, uiColorWhite, m_background, QM_DRAWTRANS );
	else
		SourceUIDrawPanel( boxPos, boxSize, 225 );

	Point textPos( boxPos.x + 10 * uiStatic.scaleX, boxPos.y );
	Size textSize( boxSize.w - boxSize.h - 12 * uiStatic.scaleX, boxSize.h );
	UI_DrawString( font, textPos, textSize, GetSelectedLabel(), uiColorWhite,
		m_scChSize, QM_LEFT, ETF_FORCECOL );
	const int arrowInset = Q_max( 7, (int)( 8 * uiStatic.scaleY ) );
	UI_DrawPic( boxPos.x + boxSize.w - boxSize.h + arrowInset,
		boxPos.y + arrowInset, boxSize.h - arrowInset * 2, boxSize.h - arrowInset * 2,
		uiColorWhite, m_arrow, QM_DRAWTRANS );
	if( this == m_pParent->ItemAtCursor() )
		UI_DrawRectangleExt( boxPos, boxSize, uiColorWhite, Q_max( 1, (int)uiStatic.scaleY ) );
}

void CSourceDropdown::DrawPopup()
{
	if( !m_open || m_count <= 0 )
		return;

	Point popupPos( m_scPos.x, m_scPos.y + m_scLabelHeight + m_scRowHeight );
	Size popupSize( m_scSize.w, m_scRowHeight * m_count );
	SourceUIDrawPanel( popupPos, popupSize, 245 );
	const int hover = SelectionAtCursor();
	for( int i = 0; i < m_count; ++i )
	{
		Point rowPos( popupPos.x, popupPos.y + i * m_scRowHeight );
		Size rowSize( popupSize.w, m_scRowHeight );
		if( i == hover || i == m_selection )
			UI_FillRect( rowPos, rowSize, SourceUIColor( 255, 255, 255, i == hover ? 30 : 16 ) );
		rowPos.x += 10 * uiStatic.scaleX;
		rowSize.w -= 20 * uiStatic.scaleX;
		UI_DrawString( font, rowPos, rowSize, m_labels[i], uiColorWhite,
			m_scChSize, QM_LEFT, ETF_FORCECOL );
	}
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
	m_close.SetRect( width - 42, 12, 28, 28 );
}

void CSourceWindow::AddChrome()
{
	m_close.SetNameAndStatus( "", "" );
	m_close.SetPicture( SOURCE_UI_CLOSE );
	// Closing the window already emits SND_OUT from CMenuBaseWindow::Hide.
	// Suppress the image button's generic release click to avoid doubling it.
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
	UI_FillRect( 0, 0, ScreenWidth, ScreenHeight,
		SourceUIColor( 0, 0, 0, 116 ) );
	SourceUIDrawPanel( m_scPos, m_scSize, 225 );
	UI_FillRect( m_scPos.x, m_scPos.y, m_scSize.w, Q_max( 2, (int)( 3 * uiStatic.scaleY ) ),
		SourceUIColor( 130, 37, 32, 230 ) );
	Point titlePos( m_scPos.x + 22 * uiStatic.scaleX, m_scPos.y + 12 * uiStatic.scaleY );
	Size titleSize( m_scSize.w - 76 * uiStatic.scaleX, 34 * uiStatic.scaleY );
	UI_DrawString( uiStatic.hBigFont, titlePos, titleSize, m_title, uiColorWhite,
		uiLargeFontSize * uiStatic.scaleY, QM_LEFT, ETF_FORCECOL | ETF_SHADOW );
	UI_FillRect( m_scPos.x + 20 * uiStatic.scaleX, m_scPos.y + 54 * uiStatic.scaleY,
		m_scSize.w - 40 * uiStatic.scaleX, Q_max( 1, (int)uiStatic.scaleY ),
		SourceUIColor( 255, 255, 255, 38 ) );
	CMenuBaseWindow::Draw();
	if( CSourceDropdown::OpenDropdown() &&
		CSourceDropdown::OpenDropdown()->Parent() == this )
	{
		CSourceDropdown::OpenDropdown()->DrawPopup();
	}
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
