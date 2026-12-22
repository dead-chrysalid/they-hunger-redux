/*
hud_inventory.h - inventory screen, health monitor, ammo counter, pickup toasts
*/
#ifndef CL_HUD_INVENTORY_H
#define CL_HUD_INVENTORY_H

#include "inventory_shared.h"

class CHudInventory : public CHudBase
{
public:
	int Init( void );
	int VidInit( void );
	void Reset( void );
	void Think( void );
	int Draw( float flTime );          // in-game layer: monitor at Danger, ammo, toasts
	void DrawScreen( void );           // the inventory screen, topmost

	int MsgFunc_Inventory( const char *pszName, int iSize, void *pbuf );
	int MsgFunc_InvPickup( const char *pszName, int iSize, void *pbuf );

	bool IsOpen( void ) const { return m_bOpen || m_iShowcase > 0; } // any screen that stops the game
	bool ShowcaseActive( void ) const { return m_iShowcase > 0; }
	void QuickHeal( void );
	void Toggle( void );
	void Open( void );
	void Close( void );
	bool KeyEvent( int down, int keynum, const char *binding ); // true: consumed
	void SlotKey( int slot );          // number key outside the screen
	void CycleWeapon( int direction );
	void NotifyAmmoChanged( void ) { m_flAmmoShownUntil = -1.0f; }
	bool MouseLook( float relyaw, float relpitch ); // true: the open screen took the mouse
	void SetCursor( int x, int y );  // scripted tests

	int Health( void ) const { return m_iHealth; }
	int HealthState( void ) const { return InventoryHealthStateFor( m_iHealth, m_iMaxHealth ); }

private:
	struct Entry { int id; int count; };
	struct Toast { int id; int amount; float start; float x; }; // x: current column centre (-1: not placed)
	struct Hit { int x, y, w, h, action, arg; };
	enum { MAX_TOASTS = 6, MAX_HITS = 48 };
	enum { HIT_NONE = 0, HIT_UP, HIT_DOWN, HIT_LEFT, HIT_RIGHT, HIT_ITEM, HIT_BOX, HIT_HEAL };

	void BuildFilter( void );
	int SelectedId( void ) const;
	void Move( int direction );
	void ChangeCategory( int direction );
	void Activate( void );
	void Bind( int slot );
	int BindSlotOf( int id ) const;
	int CountOf( int id ) const;
	void SelectIndex( int index );
	void AddHit( int x, int y, int w, int h, int action, int arg = 0 );
	int HitAt( int x, int y, int *arg ) const;
	bool Hovered( int action, int arg = 0 ) const;
	void Click( void );
	void DrawCursor( float alpha );
	void DrawMonitor( int x, int y, int w, int h, float alpha, bool label );
	void DrawCarousel( const int *list, int n, float wheel, int cx, int cy, float alpha, bool interactive );
	void DrawSelectedBox( int cx, int cy, int w, int h, float alpha );
	void DrawBoxItem( int id, int cx, int cy, int w, int h, float alpha, int offsetY );
	void DrawHealFx( void );
	void DrawHealWidget( int right, int top, float alpha );
	void DrawMedkitAnim( void );
	void DrawHints( int y, float alpha );
	void DrawAmmo( float alpha );
	void DrawToasts( void );
	void DrawShowcase( void );
	void NextShowcase( void );
	void DrawSpin( int id, int cx, int cy, int size, float alpha, float t0 );
	void Sound( const char *name );

	// state from the server
	Entry m_Items[INV_MAX_ORDER];
	int m_iCount;
	int m_rgBinds[INV_BIND_SLOTS];
	int m_iEquipped;
	int m_iArmed;
	int m_iHealth;
	int m_iMaxHealth;

	// screen
	bool m_bOpen;
	bool m_bPausedByUs;     // we toggled the engine pause and owe it a toggle back
	bool m_bWantPause;      // the open screen wants the world stopped
	float m_flPauseRequest; // real time of the last "pause" toggle we sent
	float m_flLastClientTime;
	int m_iFrozenFrames;    // frames in a row with client time standing still
	void SyncPause( void );
	float m_flOpenTime;
	int m_iCategory;
	int m_rgFiltered[INV_MAX_ORDER];
	int m_iFiltered;
	int m_iSelection;            // index into m_rgFiltered
	int m_iSelectedId;           // kept across updates
	float m_flWheel;             // displayed (animated) selection index
	float m_flLastFrame;
	float m_flFlashTime;         // feedback flash on the box
	char m_szFeedback[64];
	float m_flFeedbackTime;
	float m_flEquipSoundUntil = 0.0f; // a key or the wheel asked for a weapon switch

	// art
	HSPRITE m_hIcon[INV_COUNT];
	HSPRITE m_hSpin[INV_COUNT];
	HSPRITE m_hEcg[3];

	// mouse
	Hit m_Hits[MAX_HITS];        // being built this frame
	int m_iHits;
	Hit m_LastHits[MAX_HITS];    // last complete frame: hover and clicks
	int m_iLastHits;
	float m_flCursorX, m_flCursorY;
	float m_flCursorMoved;       // real time of the last movement (-1: never)

	// filter change: the old ring slides out while the new one slides in
	int m_rgPrevFiltered[INV_MAX_ORDER];
	int m_iPrevFiltered;
	int m_iPrevCategory;
	int m_iPrevSelectedId;
	float m_flPrevWheel;
	float m_flSlideTime;
	int m_iSlideDir;

	// heal: the effect waits until the world runs again
	int m_iLastMedkits;
	int m_iLastHealth;
	bool m_bHealFxPending;
	float m_flHealFxStart;
	float m_flHurtTime;
	float m_flMonitorFlash;      // 0..1 extra glow of the monitor strip (a hit)          // last time health went down
	int m_iMedkitAnimFrom;
	int m_iMedkitAnimTo;
	float m_flMedkitAnimStart;

	// in-game layer
	Toast m_Toasts[MAX_TOASTS];
	float m_flAmmoShownUntil;
	int m_iLastClip, m_iLastReserve, m_iLastWeapon;
	float m_flDangerFade;

	// a new weapon: a pause screen with the big spinning model and its name
	enum { MAX_SHOWCASE = 4 };
	int m_rgShowcase[MAX_SHOWCASE];
	int m_iShowcase = 0;
	float m_flShowcaseStart = 0.0f;
	float m_flShowcaseBegin = 0.0f; // when the first screen of the queue opened
};

#endif // CL_HUD_INVENTORY_H
