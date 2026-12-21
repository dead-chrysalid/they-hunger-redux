#ifndef SOURCE_UI_H
#define SOURCE_UI_H

#include "Action.h"
#include "BaseWindow.h"
#include "Editable.h"

#define SOURCE_UI_WALLPAPER "gfx/shell/sourceui/main_wallpaper.png"
#define SOURCE_UI_LOGO "gfx/shell/sourceui/they_logo.png"
#define SOURCE_UI_MENU_PANEL "gfx/shell/sourceui/background_menu.png"
#define SOURCE_UI_SKULL "gfx/shell/sourceui/skull.png"
#define SOURCE_UI_CHECKBOX "gfx/shell/sourceui/checkbox_empty.png"
#define SOURCE_UI_DROPDOWN "gfx/shell/sourceui/dropdown.png"
#define SOURCE_UI_DROPDOWN_ARROW "gfx/shell/sourceui/dropdown_triangle_down.png"
#define SOURCE_UI_CLOSE "gfx/shell/sourceui/close_symbol.png"
#define SOURCE_UI_NOTIFICATION "gfx/shell/sourceui/notification.png"

unsigned int SourceUIColor( int r, int g, int b, int a = 255 );
void SourceUIDrawPanel( Point pos, Size size, int alpha = 218 );
void SourceUIDrawImageCover( CImage &image, int alpha = 255, int offsetX = 0, int offsetY = 0 );
void SourceUISetRenderOffset( int x, int y );
Point SourceUIRenderOffset();

class CSourceButton : public CMenuBaseItem
{
public:
	CSourceButton();
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;
	void SetCompact( bool compact ) { m_compact = compact; }
	void SetTextAlignment( int alignment ) { eTextAlignment = alignment; }
	void SetNotificationCvar( const char *name );

private:
	bool m_compact;
	const char *m_notificationCvar;
	CImage m_notification;
};

class CSourceImageButton : public CMenuBaseItem
{
public:
	CSourceImageButton();
	void SetPicture( const char *path ) { m_image = path; }
	void SetClickSoundEnabled( bool enabled ) { m_clickSoundEnabled = enabled; }
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;

private:
	CImage m_image;
	bool m_clickSoundEnabled;
};

class CSourceCheckBox : public CMenuEditable
{
public:
	CSourceCheckBox();
	void LinkCvar( const char *name, bool invert = false );
	void SetChecked( bool checked ) { m_checked = checked; }
	bool IsChecked() const { return m_checked; }
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;
	void VidInit() override;
	void UpdateEditable() override;

private:
	void Toggle();
	bool m_checked;
	bool m_invert;
	CImage m_box;
	CImage m_skull;
	Point m_textPos;
	Size m_textSize;
};

class CSourceSlider : public CMenuEditable
{
public:
	CSourceSlider();
	void LinkCvar( const char *name ) override;
	void Setup( float minimum, float maximum, float step, int precision = 2 );
	void SetupPercentage( float minimum, float maximum, float step, float baseline );
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	bool MouseMove( int x, int y ) override;
	void Draw() override;
	void UpdateEditable() override;
	float GetValue() const { return m_value; }

private:
	void ChangeBy( float amount );
	void SetFromCursor();
	float m_minimum;
	float m_maximum;
	float m_step;
	float m_value;
	int m_precision;
	float m_cvarScale;
	bool m_percentage;
	bool m_dragging;
};

class CSourceDropdown : public CMenuEditable
{
public:
	enum { MAX_OPTIONS = 64 };

	CSourceDropdown();
	void LinkCvar( const char *name ) override;
	void Setup( const char *const *labels, const float *values, int count );
	void SetPopupMode( bool enabled ) { m_popupMode = enabled; }
	void SetSelection( int selection, bool apply = false );
	int GetSelection() const { return m_selection; }
	float GetSelectedValue() const;
	const char *GetSelectedLabel() const;
	bool IsOpen() const { return m_open; }
	bool CapturesCursor() const { return CursorInClosedBox() || CursorInPopup(); }
	void Open();
	void Close();
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	bool MouseMove( int x, int y ) override;
	void Think() override;
	void VidInit() override;
	void Draw() override;
	void DrawPopup();
	void UpdateEditable() override;

	static CSourceDropdown *OpenDropdown() { return s_openDropdown; }

private:
	void ApplySelection();
	void ComputePopupRect( Point &pos, Size &size, int &rowH, int &visible, int &arrowH ) const;
	int SelectionAtCursor() const;
	bool CursorInClosedBox() const;
	bool CursorInPopup() const;

	char m_labels[MAX_OPTIONS][64];
	float m_values[MAX_OPTIONS];
	int m_count;
	int m_selection;
	int m_rowHeight;
	int m_scRowHeight;
	int m_scLabelHeight;
	bool m_open;
	bool m_popupMode;
	int m_scrollOffset;
	int m_hoverIndex;
	CImage m_background;
	CImage m_arrow;
	static CSourceDropdown *s_openDropdown;
};

class CSourceWindow : public CMenuBaseWindow
{
public:
	CSourceWindow( const char *name );
	void Configure( const char *title, int width, int height );
	void CenterWindow();
	void AddChrome();
	void VidInit() override;
	void Draw() override;
	bool MouseMove( int x, int y ) override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Hide() override;
	void CloseWindow();

protected:
	// single-column TV layout: BeginRows, then Row() per control in order
	void BeginRows( int x, int y, int w, int rowHeight );
	void Row( CMenuBaseItem &item );
	void Gap( int pixels );
	int m_rowX = 0, m_rowY = 0, m_rowW = 0, m_rowH = 40;
	const char *m_title;
	int m_windowWidth;
	int m_windowHeight;
	CSourceImageButton m_close;
};

#endif
