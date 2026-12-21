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

static int SourceUIFitCharH( HFont font, const char *text, int maxWidth, int charH )
{
	if( !text || !text[0] || maxWidth <= 0 || charH <= 0 )
		return charH;
	const int w = g_FontMgr->GetTextWideScaled( font, text, charH );
	if( w <= maxWidth || w <= 0 )
		return charH;
	const int minH = Q_max( 10, (int)( charH * 0.72f ) );
	return bound( minH, (int)( (float)charH * (float)maxWidth / (float)w ), charH );
}

// One settings row: ">" marks the focused row, the label sits left, the value
// area (returned) takes the right part. Every control draws through this so
// the menus read like a TV's setup screen.
static void SourceUIDrawRow( HFont font, Point pos, Size size, const char *label, bool focused, bool disabled,
	int charH, int &valueX, int &valueW )
{
	const int marker = (int)( 28 * uiStatic.scaleX );
	valueX = pos.x + (int)( size.w * 0.54f );
	valueW = size.w - ( valueX - pos.x );
	const int gutter = (int)( 10 * uiStatic.scaleX );
	const int labelW = Q_max( 1, valueX - ( pos.x + marker ) - gutter );
	const int labelH = SourceUIFitCharH( font, label, labelW, charH );
	if( focused && !disabled )
		CrtString( font, pos, Size( marker, size.h ), ">", CRT_COL_WHITE, charH, QM_LEFT );
	CrtString( font, Point( pos.x + marker, pos.y ), Size( labelW, size.h ), label,
		disabled ? CRT_COL_DISABLED : focused ? CRT_COL_WHITE : CRT_COL_DIM, labelH, QM_LEFT );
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
	const int railStart = m_scPos.x + (int)( m_scSize.w * 0.54f );
	const int vw = m_scSize.w - ( railStart - m_scPos.x );
	const int numberW = (int)( 76 * uiStatic.scaleX );
	const int gapW = (int)( 10 * uiStatic.scaleX );
	const int railWidth = Q_max( 1, vw - numberW - gapW );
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
	if( iFlags & QMF_GRAYED )
		return false;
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
	const bool disabled = ( iFlags & QMF_GRAYED ) != 0;
	const bool focused = !disabled && this == m_pParent->ItemAtCursor();
	int vx, vw;
	SourceUIDrawRow( font, m_scPos, m_scSize, szName, focused, disabled, m_scChSize, vx, vw );
	char valueText[64];
	snprintf( valueText, sizeof( valueText ), "%.*f%s", m_precision, m_value, m_percentage ? "%" : "" );
	const int numberW = (int)( 76 * uiStatic.scaleX );
	const int gapW = (int)( 10 * uiStatic.scaleX );
	const unsigned int valCol = disabled ? CRT_COL_DISABLED : focused ? CRT_COL_WHITE : CRT_COL_DIM;
	const int valH = SourceUIFitCharH( font, valueText, numberW, m_scChSize );
	CrtString( font, Point( vx + vw - numberW, m_scPos.y ), Size( numberW, m_scSize.h ), valueText,
		valCol, valH, QM_RIGHT );
	const float fraction = m_maximum > m_minimum ?
		bound( 0.0f, ( m_value - m_minimum ) / ( m_maximum - m_minimum ), 1.0f ) : 0.0f;
	const int barH = Q_max( 6, (int)( m_scSize.h * 0.38f ) );
	const int barW = Q_max( 16, vw - numberW - gapW );
	CrtSegmentBar( vx, m_scPos.y + ( m_scSize.h - barH ) / 2, barW, barH, 16, fraction, valCol );
}

void CSourceSlider::UpdateEditable()
{
	m_value = bound( m_minimum, CvarValue() / m_cvarScale, m_maximum );
}

CSourceDropdown *CSourceDropdown::s_openDropdown = NULL;

CSourceDropdown::CSourceDropdown() : CMenuEditable(), m_count( 0 ), m_selection( 0 ),
	m_rowHeight( 34 ), m_scRowHeight( 34 ), m_scLabelHeight( 18 ), m_open( false ),
	m_popupMode( false ), m_scrollOffset( 0 ), m_hoverIndex( 0 ),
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

void CSourceDropdown::Open()
{
	if( m_count <= 0 )
		return;
	if( s_openDropdown && s_openDropdown != this )
		s_openDropdown->Close();
	m_open = true;
	s_openDropdown = this;
	m_hoverIndex = m_selection;
	const int visible = Q_min( m_count, 9 );
	m_scrollOffset = bound( 0, m_selection - visible / 2, Q_max( 0, m_count - visible ) );
	PlayLocalSound( uiStatic.sounds[SND_MOVE] );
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

void CSourceDropdown::ComputePopupRect( Point &pos, Size &size, int &rowH, int &visible, int &arrowH ) const
{
	const int vx = m_scPos.x + (int)( m_scSize.w * 0.54f );
	const int vw = m_scSize.w - ( vx - m_scPos.x );
	const int popupW = Q_max( vw, (int)( 250 * uiStatic.scaleX ) );
	const int popupX = ( m_scPos.x + m_scSize.w ) - popupW;
	rowH = Q_max( 22, (int)( m_scSize.h * 0.86f ) );
	visible = Q_min( m_count, 9 );
	arrowH = m_count > visible ? Q_max( 16, rowH / 2 ) : 0;
	const int padY = Q_max( 4, (int)( 4 * uiStatic.scaleY ) );
	const int popupH = visible * rowH + arrowH * 2 + padY * 2;
	int popupY = m_scPos.y + m_scSize.h + Q_max( 2, (int)( 2 * uiStatic.scaleY ) );
	if( popupY + popupH > ScreenHeight - (int)( 20 * uiStatic.scaleY ) )
		popupY = Q_max( (int)( 12 * uiStatic.scaleY ), m_scPos.y - popupH - Q_max( 2, (int)( 2 * uiStatic.scaleY ) ) );
	pos = Point( popupX, popupY );
	size = Size( popupW, popupH );
}

bool CSourceDropdown::CursorInClosedBox() const
{
	return UI_CursorInRect( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h );
}

bool CSourceDropdown::CursorInPopup() const
{
	if( !m_open )
		return false;
	Point pos;
	Size sz;
	int rowH, visible, arrowH;
	ComputePopupRect( pos, sz, rowH, visible, arrowH );
	return UI_CursorInRect( pos.x, pos.y, sz.w, sz.h );
}

int CSourceDropdown::SelectionAtCursor() const
{
	if( !m_open )
		return -1;
	Point pos;
	Size sz;
	int rowH, visible, arrowH;
	ComputePopupRect( pos, sz, rowH, visible, arrowH );
	if( !UI_CursorInRect( pos.x, pos.y, sz.w, sz.h ) )
		return -1;
	const int padY = Q_max( 4, (int)( 4 * uiStatic.scaleY ) );
	const int listTop = pos.y + padY + arrowH;
	const int listBot = listTop + visible * rowH;
	if( uiStatic.cursorY < listTop || uiStatic.cursorY >= listBot )
		return -1;
	const int rel = ( uiStatic.cursorY - listTop ) / Q_max( 1, rowH );
	return bound( 0, m_scrollOffset + rel, m_count - 1 );
}

bool CSourceDropdown::MouseMove( int x, int y )
{
	if( m_open )
	{
		const int idx = SelectionAtCursor();
		if( idx >= 0 )
			m_hoverIndex = idx;
	}
	return true;
}

bool CSourceDropdown::KeyDown( int key )
{
	if( m_count <= 0 || ( iFlags & QMF_GRAYED ) )
		return false;

	if( m_popupMode )
	{
		if( m_open )
		{
			const int visible = Q_min( m_count, 9 );
			const int maxScroll = Q_max( 0, m_count - visible );
			if( key == K_MWHEELUP )
			{
				m_scrollOffset = bound( 0, m_scrollOffset - 2, maxScroll );
				m_hoverIndex = bound( m_scrollOffset, m_hoverIndex, m_scrollOffset + visible - 1 );
				return true;
			}
			if( key == K_MWHEELDOWN )
			{
				m_scrollOffset = bound( 0, m_scrollOffset + 2, maxScroll );
				m_hoverIndex = bound( m_scrollOffset, m_hoverIndex, m_scrollOffset + visible - 1 );
				return true;
			}
			if( UI::Key::IsUpArrow( key ) )
			{
				m_hoverIndex = ( m_hoverIndex - 1 + m_count ) % m_count;
				if( m_hoverIndex < m_scrollOffset )
					m_scrollOffset = m_hoverIndex;
				else if( m_hoverIndex >= m_scrollOffset + visible )
					m_scrollOffset = bound( 0, m_hoverIndex - visible + 1, maxScroll );
				PlayLocalSound( uiStatic.sounds[SND_MOVE] );
				return true;
			}
			if( UI::Key::IsDownArrow( key ) )
			{
				m_hoverIndex = ( m_hoverIndex + 1 ) % m_count;
				if( m_hoverIndex < m_scrollOffset )
					m_scrollOffset = m_hoverIndex;
				else if( m_hoverIndex >= m_scrollOffset + visible )
					m_scrollOffset = bound( 0, m_hoverIndex - visible + 1, maxScroll );
				PlayLocalSound( uiStatic.sounds[SND_MOVE] );
				return true;
			}
			if( UI::Key::IsEnter( key ) )
			{
				const int pick = m_hoverIndex;
				Close();
				SetSelection( pick, true );
				PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
				return true;
			}
			if( UI::Key::IsLeftMouse( key ) )
			{
				if( CursorInPopup() )
				{
					Point pos;
					Size sz;
					int rowH, vis, arrowH;
					ComputePopupRect( pos, sz, rowH, vis, arrowH );
					const int padY = Q_max( 4, (int)( 4 * uiStatic.scaleY ) );
					if( arrowH > 0 && uiStatic.cursorY < pos.y + padY + arrowH )
					{
						m_scrollOffset = bound( 0, m_scrollOffset - 3, maxScroll );
						PlayLocalSound( uiStatic.sounds[SND_MOVE] );
						return true;
					}
					if( arrowH > 0 && uiStatic.cursorY >= pos.y + padY + arrowH + vis * rowH )
					{
						m_scrollOffset = bound( 0, m_scrollOffset + 3, maxScroll );
						PlayLocalSound( uiStatic.sounds[SND_MOVE] );
						return true;
					}
					const int pick = SelectionAtCursor();
					if( pick >= 0 )
					{
						Close();
						SetSelection( pick, true );
						PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
						return true;
					}
				}
				if( CursorInClosedBox() )
				{
					Close();
					return true;
				}
				return false;
			}
			return false;
		}

		// Closed popup-mode dropdown: Enter or LeftClick opens list; Left/Right quick-steps
		if( UI::Key::IsEnter( key ) ||
			( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ) )
		{
			Open();
			return true;
		}
		if( UI::Key::IsLeftArrow( key ) )
		{
			SetSelection( ( m_selection - 1 + m_count ) % m_count, true );
			PlayLocalSound( uiStatic.sounds[SND_MOVE] );
			return true;
		}
		if( UI::Key::IsRightArrow( key ) )
		{
			SetSelection( ( m_selection + 1 ) % m_count, true );
			PlayLocalSound( uiStatic.sounds[SND_MOVE] );
			return true;
		}
		return false;
	}

	int step = 0;
	if( UI::Key::IsLeftArrow( key ) )
		step = -1;
	else if( UI::Key::IsRightArrow( key ) || UI::Key::IsEnter( key ) )
		step = 1;
	else if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) )
	{
		const int vx = m_scPos.x + (int)( m_scSize.w * 0.54f );
		const int mid = vx + ( m_scSize.w - ( vx - m_scPos.x ) ) / 2;
		step = ( uiStatic.cursorX >= vx && uiStatic.cursorX < mid ) ? -1 : 1;
	}
	if( !step )
		return false;
	SetSelection( ( m_selection + step + m_count ) % m_count, true );
	PlayLocalSound( uiStatic.sounds[SND_MOVE] );
	return true;
}

bool CSourceDropdown::KeyUp( int key )
{
	return UI::Key::IsLeftMouse( key ) && ( m_open || FBitSet( iFlags, QMF_HASMOUSEFOCUS ) );
}

void CSourceDropdown::Think()
{
	if( !m_popupMode )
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
	const bool disabled = ( iFlags & QMF_GRAYED ) != 0;
	const bool focused = !disabled && ( this == m_pParent->ItemAtCursor() || m_open );
	int vx, vw;
	SourceUIDrawRow( font, m_scPos, m_scSize, szName, focused, disabled, m_scChSize, vx, vw );
	const int tri = Q_max( 8, (int)( m_scSize.h * 0.30f ) );
	const unsigned int c = disabled ? CRT_COL_DISABLED : focused ? CRT_COL_WHITE : CRT_COL_DIM;

	if( m_popupMode )
	{
		// CRT selector box: crisp thin underline/brackets with a down/up triangle
		const int pad = Q_max( 6, (int)( 8 * uiStatic.scaleX ) );
		if( focused )
		{
			UI_FillRect( vx, m_scPos.y + (int)( 3 * uiStatic.scaleY ), vw, m_scSize.h - (int)( 6 * uiStatic.scaleY ),
				PackRGBA( 236, 234, 222, m_open ? 28 : 14 ) );
			UI_DrawRectangleExt( Point( vx, m_scPos.y + (int)( 3 * uiStatic.scaleY ) ),
				Size( vw, m_scSize.h - (int)( 6 * uiStatic.scaleY ) ),
				PackRGBA( 236, 234, 222, m_open ? 200 : 100 ),
				Q_max( 1, (int)( 1.5f * uiStatic.scaleY ) ) );
		}
		else
		{
			CrtFillRect( vx, m_scPos.y + m_scSize.h - Q_max( 2, (int)( 3 * uiStatic.scaleY ) ), vw,
				Q_max( 1, (int)( 1.5f * uiStatic.scaleY ) ), PackRGBA( 236, 234, 222, 48 ) );
		}
		const int textW = Q_max( 1, vw - tri * 2 - pad * 2 );
		const int valH = SourceUIFitCharH( font, GetSelectedLabel(), textW, m_scChSize );
		CrtString( font, Point( vx + pad, m_scPos.y ), Size( textW, m_scSize.h ), GetSelectedLabel(),
			c, valH, QM_LEFT );
		if( !disabled && m_count > 1 )
		{
			CrtTriangle( vx + vw - pad - tri / 2, m_scPos.y + m_scSize.h / 2, tri,
				m_open ? CRT_TRI_UP : CRT_TRI_DOWN, c, true );
		}
		return;
	}

	// < VALUE >
	if( focused && !disabled && m_count > 1 )
	{
		CrtTriangle( vx + tri / 2, m_scPos.y + m_scSize.h / 2, tri, CRT_TRI_LEFT, c, true );
		CrtTriangle( vx + vw - tri / 2, m_scPos.y + m_scSize.h / 2, tri, CRT_TRI_RIGHT, c, true );
	}
	const int textW = Q_max( 1, vw - tri * 3 );
	const int valH = SourceUIFitCharH( font, GetSelectedLabel(), textW, m_scChSize );
	CrtString( font, Point( vx + ( vw - textW ) / 2, m_scPos.y ), Size( textW, m_scSize.h ), GetSelectedLabel(),
		c, valH, QM_CENTER );
}

void CSourceDropdown::DrawPopup()
{
	if( !m_open || m_count <= 0 )
		return;
	Point pos;
	Size sz;
	int rowH, visible, arrowH;
	ComputePopupRect( pos, sz, rowH, visible, arrowH );
	const int padY = Q_max( 4, (int)( 4 * uiStatic.scaleY ) );
	const int border = Q_max( 1, (int)( 2.0f * uiStatic.scaleY ) );

	// Solid CRT OSD overlay panel
	UI_FillRect( pos, sz, PackRGBA( 4, 5, 4, 250 ) );
	UI_DrawRectangleExt( pos, sz, PackRGBA( 236, 234, 222, 210 ), border );

	const int tri = Q_max( 7, (int)( rowH * 0.28f ) );
	if( arrowH > 0 )
	{
		const bool canUp = m_scrollOffset > 0;
		const bool canDown = m_scrollOffset + visible < m_count;
		CrtTriangle( pos.x + sz.w / 2, pos.y + padY + arrowH / 2, tri, CRT_TRI_UP,
			canUp ? CRT_COL_WHITE : CRT_COL_DISABLED, true );
		CrtTriangle( pos.x + sz.w / 2, pos.y + padY + arrowH + visible * rowH + arrowH / 2, tri, CRT_TRI_DOWN,
			canDown ? CRT_COL_WHITE : CRT_COL_DISABLED, true );
	}

	const int listTop = pos.y + padY + arrowH;
	const int markerW = (int)( 24 * uiStatic.scaleX );
	const int padX = (int)( 10 * uiStatic.scaleX );
	for( int i = 0; i < visible; ++i )
	{
		const int idx = m_scrollOffset + i;
		if( idx >= m_count )
			break;
		const int ry = listTop + i * rowH;
		const bool hovered = ( idx == m_hoverIndex );
		const bool active = ( idx == m_selection );
		if( hovered )
		{
			UI_FillRect( pos.x + border, ry, sz.w - border * 2, rowH, PackRGBA( 236, 234, 222, 34 ) );
			CrtString( font, Point( pos.x + padX, ry ), Size( markerW, rowH ), ">", CRT_COL_WHITE, m_scChSize, QM_LEFT );
		}
		const int labelW = Q_max( 1, sz.w - padX * 2 - markerW - ( active ? markerW : 0 ) );
		const int valH = SourceUIFitCharH( font, m_labels[idx], labelW, m_scChSize );
		CrtString( font, Point( pos.x + padX + markerW, ry ), Size( labelW, rowH ), m_labels[idx],
			( hovered || active ) ? CRT_COL_WHITE : CRT_COL_DIM, valH, QM_LEFT );
		if( active )
		{
			CrtString( font, Point( pos.x + sz.w - padX - markerW, ry ), Size( markerW, rowH ), "*",
				CRT_COL_WHITE, m_scChSize, QM_RIGHT );
		}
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
	CSourceDropdown *dropdown = CSourceDropdown::OpenDropdown();
	if( dropdown && dropdown->Parent() == this )
		dropdown->DrawPopup();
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
		if( dropdown->KeyDown( key ) )
			return true;
		return true;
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
