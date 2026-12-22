/*
hud_inventory.cpp - inventory screen, health monitor, ammo counter, pickup toasts

The screen is fullscreen and pauses a single-player game. Items sit on a ring
(a carousel seen from the front): the selected one spins in the box at the
centre, the rest fade the further back they are. Up and down change the
filter, left and right walk the ring, the use key equips or uses, number keys
bind. The health state is a heart monitor instead of a number; in play it is
only shown at Danger, bottom left, where the ammo counter also lives.
*/
#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "ammohistory.h"
#include "keydefs.h"
#include "crt.h"
#include "hud_inventory.h"
#include "screen_fx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

DECLARE_MESSAGE( m_Inventory, Inventory )
DECLARE_MESSAGE( m_Inventory, InvPickup )

// Placeholder interface sounds (stock Half-Life); replace with the mod's own.
// UI sounds (sound/ui): the same set as the menus
#define INV_SND_OPEN "ui/select_confirm.wav"
#define INV_SND_CLOSE "ui/cancel_back.wav"
#define INV_SND_MOVE "ui/cursor_tick.wav"
#define INV_SND_SELECT "ui/select_confirm.wav"
#define INV_SND_DENY "ui/error_buzz.wav"
#define INV_SND_HEAL "ui/medkit_use_soft.wav"
#define INV_SND_EQUIP "ui/equip.wav"     // weapon switched with a number key

// turntable sheets: power-of-two pages (the engine resizes anything else and
// the cell rectangles would drift), 8 x 4 cells of 256
#define SPIN_FRAMES 32
#define SPIN_COLUMNS 8
#define SPIN_CELL 256
#define SPIN_SECONDS 5.0f

// heart monitor strips (tools/inventory/make_ecg.py): one sweep each, a whole
// number of beats so the sweep loops
#define ECG_WIDTH 512
#define ECG_HEIGHT 128
static const float g_EcgSweep[3] = { 3.0f * 60.0f / 68.0f, 4.0f * 60.0f / 96.0f, 5.0f * 60.0f / 128.0f };

// filter change slide
#define SLIDE_SECONDS 0.30f

static cvar_t *hud_ammo_always;
static cvar_t *hud_inv_dim;          // inventory background opacity
static cvar_t *hud_inv_cursor_speed;
static cvar_t *hud_hurt_monitor_time; // seconds the monitor shows after a hit
extern cvar_t *sensitivity;

static void InventoryToggleCmd( void ) { gHUD.m_Inventory.Toggle(); }
static void InventoryHealCmd( void ) { gHUD.m_Inventory.QuickHeal(); }
// inv_nav left|right|up|down|use|bind N: drive the open screen from the console
// (scripts, tests, controller binds)
static void InventoryNavCmd( void )
{
	const char *dir = gEngfuncs.Cmd_Argv( 1 );
	int key = 0;
	if( !strcmp( dir, "left" )) key = K_LEFTARROW;
	else if( !strcmp( dir, "right" )) key = K_RIGHTARROW;
	else if( !strcmp( dir, "up" )) key = K_UPARROW;
	else if( !strcmp( dir, "down" )) key = K_DOWNARROW;
	else if( !strcmp( dir, "use" )) key = K_ENTER;
	else if( !strcmp( dir, "bind" )) key = '0' + ( atoi( gEngfuncs.Cmd_Argv( 2 )) % 10 );
	else if( !strcmp( dir, "click" )) key = K_MOUSE1;
	else if( !strcmp( dir, "cursor" ))
	{
		// cursor DX Y: design pixels, DX from the screen centre
		gHUD.m_Inventory.SetCursor( ScreenWidth / 2 + CrtPx( (float)atof( gEngfuncs.Cmd_Argv( 2 ))), CrtPx( (float)atof( gEngfuncs.Cmd_Argv( 3 ))));
		return;
	}
	if( key )
		gHUD.m_Inventory.KeyEvent( 1, key, "" );
}

static float Clamp01( float v ) { return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v ); }
static float Smooth( float v ) { v = Clamp01( v ); return v * v * ( 3.0f - 2.0f * v ); }

static CrtColor StateColor( int state )
{
	return state == INV_HEALTH_DANGER ? CRT_DANGER : ( state == INV_HEALTH_CAUTION ? CRT_CAUTION : CRT_FINE );
}

static const char *StateName( int state )
{
	return state == INV_HEALTH_DANGER ? "Danger" : ( state == INV_HEALTH_CAUTION ? "Caution" : "Fine" );
}

static void KeyName( const char *command, char *out, int size )
{
	// the engine drops the '+' of bindings before comparing, so drop ours too
	const char *key = gEngfuncs.Key_LookupBinding( command[0] == '+' ? command + 1 : command );
	if( !key || !key[0] || key[0] == '<' )
		key = "?";
	snprintf( out, size, "%s", key );
	for( char *p = out; *p; ++p )
		if( *p >= 'a' && *p <= 'z' ) *p -= 'a' - 'A';
}

static cvar_t *g_pShowcaseCvar;

int CHudInventory::Init( void )
{
	g_pShowcaseCvar = CVAR_CREATE( "cl_inv_showcase", "1", FCVAR_ARCHIVE ); // 0: no new-weapon screen (scripted tests)
	HOOK_MESSAGE( Inventory );
	HOOK_MESSAGE( InvPickup );
	gEngfuncs.pfnAddCommand( "inventory", InventoryToggleCmd );
	gEngfuncs.pfnAddCommand( "inv_heal_key", InventoryHealCmd );
	gEngfuncs.pfnAddCommand( "inv_heal", InventoryHealCmd ); // the H key: handled here so it has a sound
	gEngfuncs.pfnAddCommand( "inv_nav", InventoryNavCmd );
	hud_ammo_always = gEngfuncs.pfnRegisterVariable( "hud_ammo_always", "0", FCVAR_ARCHIVE );
	hud_inv_dim = gEngfuncs.pfnRegisterVariable( "hud_inv_dim", "0.55", FCVAR_ARCHIVE );
	hud_inv_cursor_speed = gEngfuncs.pfnRegisterVariable( "hud_inv_cursor_speed", "1", FCVAR_ARCHIVE );
	hud_hurt_monitor_time = gEngfuncs.pfnRegisterVariable( "hud_hurt_monitor_time", "1.1", FCVAR_ARCHIVE );
	memset( m_hIcon, 0, sizeof( m_hIcon ));
	memset( m_hSpin, 0, sizeof( m_hSpin ));
	memset( m_hEcg, 0, sizeof( m_hEcg ));
	m_iHits = m_iLastHits = 0;
	m_flCursorX = m_flCursorY = 0.0f;
	m_flCursorMoved = -1.0f;
	m_iFlags = HUD_ACTIVE;
	m_bOpen = false;
	m_bPausedByUs = false;
	m_bWantPause = false;
	m_flPauseRequest = -10.0f;
	m_flLastClientTime = 0.0f;
	m_iFrozenFrames = 0;
	Reset();
	gHUD.AddHudElem( this );
	return 1;
}

int CHudInventory::VidInit( void )
{
	char path[128];
	for( int i = 1; i < INV_COUNT; ++i )
	{
		const InventoryItemDef *def = InventoryItem( i );
		snprintf( path, sizeof( path ), "gfx/inventory/%s.png", def->art );
		m_hIcon[i] = SPR_Load( path );
		snprintf( path, sizeof( path ), "gfx/inventory/%s_spin.png", def->art );
		m_hSpin[i] = SPR_Load( path );
	}
	m_hEcg[INV_HEALTH_FINE] = SPR_Load( "gfx/hud/ecg_fine.png" );
	m_hEcg[INV_HEALTH_CAUTION] = SPR_Load( "gfx/hud/ecg_caution.png" );
	m_hEcg[INV_HEALTH_DANGER] = SPR_Load( "gfx/hud/ecg_danger.png" );
	return 1;
}

void CHudInventory::Reset( void )
{
	if( m_bOpen )
		Close();
	m_iCount = 0;
	for( int i = 0; i < INV_BIND_SLOTS; ++i )
		m_rgBinds[i] = INV_NONE;
	m_iEquipped = m_iArmed = INV_NONE;
	m_iHealth = m_iMaxHealth = 100;
	m_iCategory = INV_CAT_ALL;
	m_iFiltered = 0;
	m_iSelection = 0;
	m_iSelectedId = INV_NONE;
	m_flWheel = 0.0f;
	m_flLastFrame = 0.0f;
	m_flFlashTime = -10.0f;
	m_flFeedbackTime = -10.0f;
	m_szFeedback[0] = 0;
	memset( m_Toasts, 0, sizeof( m_Toasts ));
	m_iShowcase = 0;
	m_flAmmoShownUntil = 0.0f;
	m_iLastClip = m_iLastReserve = m_iLastWeapon = -2;
	m_flDangerFade = 0.0f;
	m_iPrevFiltered = 0;
	m_flSlideTime = -10.0f;
	m_iSlideDir = 1;
	m_iLastMedkits = -1;
	m_iLastHealth = -1;
	m_bHealFxPending = false;
	m_flHealFxStart = -10.0f;
	m_flHurtTime = -10.0f;
	m_flMonitorFlash = 0.0f;
	m_iMedkitAnimFrom = 0;
	m_iMedkitAnimTo = 0;
	m_flMedkitAnimStart = -10.0f;
	m_iFlags |= HUD_ACTIVE;
}

void CHudInventory::Think( void )
{
	// the screen never outlives the player or a menu-less state
	if( m_bOpen && ( gHUD.m_fPlayerDead || gHUD.m_iIntermission ))
		Close();
}

void CHudInventory::Sound( const char *name )
{
	// a local UI sound: it plays while the game is paused (the open screen pauses
	// it) and on a free channel, so quick presses don't cut each other off
	char cmd[128];
	snprintf( cmd, sizeof( cmd ), "playvol %s 1\n", name );
	gEngfuncs.pfnClientCmd( cmd );
}

// --- messages ------------------------------------------------------------------

int CHudInventory::MsgFunc_Inventory( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	const int count = READ_BYTE(); // Q_min is a macro: never pass it a READ_*
	m_iCount = Q_min( count, (int)INV_MAX_ORDER );
	for( int i = 0; i < m_iCount; ++i )
	{
		m_Items[i].id = READ_BYTE();
		m_Items[i].count = READ_SHORT();
	}
	for( int i = 0; i < INV_BIND_SLOTS; ++i )
		m_rgBinds[i] = READ_BYTE();
	const int equipped = READ_BYTE();
	// the equip sound plays when a key or the wheel actually changed the weapon in hand
	if( equipped != m_iEquipped && equipped != INV_NONE && InventoryItem( equipped ) &&
		InventoryItem( equipped )->kind == INV_KIND_WEAPON &&
		gHUD.m_flTime < m_flEquipSoundUntil && !m_bOpen )
	{
		m_flEquipSoundUntil = 0.0f;
		Sound( INV_SND_EQUIP );
	}
	m_iEquipped = equipped;
	m_iArmed = READ_BYTE();
	m_iHealth = READ_BYTE();
	const int maxHealth = READ_BYTE();
	m_iMaxHealth = Q_max( 1, maxHealth );
	BuildFilter();
	// a medkit went into the player: show the effect once the world runs again
	const int medkits = CountOf( INV_MEDKIT );
	if( m_iLastMedkits >= 0 && medkits != m_iLastMedkits )
	{
		if( medkits < m_iLastMedkits && m_iHealth > m_iLastHealth )
			m_bHealFxPending = true;
		if( !m_bOpen )
		{
			m_iMedkitAnimFrom = m_iLastMedkits;
			m_iMedkitAnimTo = medkits;
			m_flMedkitAnimStart = CrtTime();
		}
	}
	if( m_iLastHealth > 0 && m_iHealth < m_iLastHealth && m_iHealth > 0 )
		m_flHurtTime = CrtTime(); // the monitor shows up for a moment
	m_iLastMedkits = medkits;
	m_iLastHealth = m_iHealth;
	return 1;
}

int CHudInventory::MsgFunc_InvPickup( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	const int id = READ_BYTE();
	const int amount = READ_SHORT();
	const InventoryItemDef *pdef = InventoryItem( id );
	if( !pdef )
		return 1;
	// a weapon the player did not have: its own screen instead of a toast
	if( pdef->kind == INV_KIND_WEAPON )
	{
		if( gHUD.m_fPlayerDead || m_bOpen || ( g_pShowcaseCvar && !g_pShowcaseCvar->value ))
			return 1;
		for( int i = 0; i < m_iShowcase; ++i )
			if( m_rgShowcase[i] == id )
				return 1;
		if( m_iShowcase >= MAX_SHOWCASE )
			return 1;
		m_rgShowcase[m_iShowcase++] = id;
		if( m_iShowcase == 1 )
		{
			m_flShowcaseStart = m_flShowcaseBegin = CrtTime();
			m_bWantPause = gEngfuncs.GetMaxClients() <= 1;
			SyncPause();
			Sound( INV_SND_OPEN );
		}
		return 1;
	}
	// queue behind the toasts still on screen
	float start = CrtTime();
	int slot = -1;
	for( int i = 0; i < MAX_TOASTS; ++i )
	{
		if( m_Toasts[i].id && start - m_Toasts[i].start < 1.4f )
		{
			if( m_Toasts[i].id == id && start - m_Toasts[i].start < 0.3f )
			{
				m_Toasts[i].amount += amount; // same item twice in a row: merge
				return 1;
			}
			start = Q_max( start, m_Toasts[i].start + 0.12f );
		}
		else if( slot < 0 )
			slot = i;
	}
	if( slot < 0 )
		slot = 0;
	m_Toasts[slot].id = id;
	m_Toasts[slot].amount = amount;
	m_Toasts[slot].start = start;
	m_Toasts[slot].x = -1.0f;
	return 1;
}

// --- model -----------------------------------------------------------------------

int CHudInventory::CountOf( int id ) const
{
	for( int i = 0; i < m_iCount; ++i )
		if( m_Items[i].id == id )
			return m_Items[i].count;
	return 0;
}

int CHudInventory::BindSlotOf( int id ) const
{
	for( int i = 0; i < INV_BIND_SLOTS; ++i )
		if( m_rgBinds[i] == id )
			return i;
	return -1;
}

void CHudInventory::BuildFilter( void )
{
	const int keep = m_iSelectedId;
	m_iFiltered = 0;
	for( int i = 0; i < m_iCount; ++i )
	{
		const InventoryItemDef *def = InventoryItem( m_Items[i].id );
		if( def && ( m_iCategory == INV_CAT_ALL || def->category == m_iCategory ))
			m_rgFiltered[m_iFiltered++] = m_Items[i].id;
	}
	m_iSelection = 0;
	for( int i = 0; i < m_iFiltered; ++i )
		if( m_rgFiltered[i] == keep )
			m_iSelection = i;
	if( m_iFiltered > 0 )
	{
		// keep the ring where it was when the list only changed around it
		if( m_rgFiltered[m_iSelection] != keep )
			m_flWheel = (float)m_iSelection;
		m_iSelectedId = m_rgFiltered[m_iSelection];
	}
	else
		m_iSelectedId = INV_NONE;
}

int CHudInventory::SelectedId( void ) const
{
	return m_iFiltered > 0 ? m_rgFiltered[m_iSelection] : INV_NONE;
}

// --- input ------------------------------------------------------------------------

void CHudInventory::Toggle( void )
{
	if( m_bOpen )
		Close();
	else
		Open();
}

void CHudInventory::Open( void )
{
	if( m_bOpen || gHUD.m_fPlayerDead || gHUD.m_iIntermission || gEngfuncs.IsSpectateOnly() )
		return;
	if( !( gHUD.m_iWeaponBits & ( 1 << WEAPON_SUIT )))
		return;
	m_bOpen = true;
	m_flOpenTime = CrtTime();
	m_flLastFrame = m_flOpenTime;
	// open on the equipped weapon
	if( m_iEquipped != INV_NONE && ( m_iSelectedId == INV_NONE || m_iCategory != INV_CAT_ALL ))
	{
		m_iCategory = INV_CAT_ALL;
		m_iSelectedId = m_iEquipped;
	}
	BuildFilter();
	m_flWheel = (float)m_iSelection;
	m_flSlideTime = -10.0f;
	m_iHits = m_iLastHits = 0;
	m_flCursorX = ScreenWidth * 0.5f;
	m_flCursorY = (float)CrtPx( 500.0f );
	m_flCursorMoved = -1.0f; // hidden until the mouse moves
	m_bWantPause = gEngfuncs.GetMaxClients() <= 1;
	SyncPause();
	ServerCmd( "inv_refresh\n" );
	Sound( INV_SND_OPEN );
}

void CHudInventory::Close( void )
{
	if( !m_bOpen )
		return;
	m_bOpen = false;
	m_bWantPause = false;
	SyncPause();
	Sound( INV_SND_CLOSE );
}

void CHudInventory::Move( int direction )
{
	if( m_iFiltered <= 1 )
	{
		Sound( INV_SND_DENY );
		return;
	}
	m_iSelection = ( m_iSelection + direction + m_iFiltered ) % m_iFiltered;
	m_iSelectedId = m_rgFiltered[m_iSelection];
	// the ring turns the short way round
	// the wheel eases toward the target in DrawScreen
	Sound( INV_SND_MOVE );
}

void CHudInventory::SelectIndex( int index )
{
	if( index < 0 || index >= m_iFiltered || index == m_iSelection )
		return;
	m_iSelection = index;
	m_iSelectedId = m_rgFiltered[index];
	Sound( INV_SND_MOVE );
}

void CHudInventory::ChangeCategory( int direction )
{
	// keep the old ring to slide it out
	memcpy( m_rgPrevFiltered, m_rgFiltered, sizeof( m_rgFiltered[0] ) * m_iFiltered );
	m_iPrevFiltered = m_iFiltered;
	m_iPrevCategory = m_iCategory;
	m_iPrevSelectedId = SelectedId();
	m_flPrevWheel = m_flWheel;
	m_flSlideTime = CrtTime();
	m_iSlideDir = direction;

	m_iCategory = ( m_iCategory + direction + INV_CAT_COUNT ) % INV_CAT_COUNT;
	BuildFilter();
	m_flWheel = (float)m_iSelection;
	Sound( INV_SND_MOVE );
}

// Medkits work at once: no animation, the sound now and the screen effect
// when the game runs again.
static bool UseMedkit( CHudInventory *inv, int count, int health, int maxHealth, char *feedback, int size )
{
	if( count <= 0 )
	{
		snprintf( feedback, size, "None left." );
		return false;
	}
	if( health >= maxHealth )
	{
		snprintf( feedback, size, "You feel fine." );
		return false;
	}
	char cmd[32];
	snprintf( cmd, sizeof( cmd ), "inv_use %d\n", INV_MEDKIT );
	ServerCmd( cmd );
	snprintf( feedback, size, "Used" );
	return true;
}

// H outside the screen: use a medkit if one helps, with its sound either way
void CHudInventory::QuickHeal( void )
{
	if( gHUD.m_fPlayerDead || m_iHealth <= 0 )
		return;
	const bool used = UseMedkit( this, CountOf( INV_MEDKIT ), m_iHealth, m_iMaxHealth, m_szFeedback, sizeof( m_szFeedback ));
	m_flFeedbackTime = CrtTime();
	Sound( used ? INV_SND_HEAL : INV_SND_DENY );
}

void CHudInventory::Activate( void )
{
	const int id = SelectedId();
	const InventoryItemDef *def = InventoryItem( id );
	if( !def )
		return;
	char cmd[64];
	if( def->kind == INV_KIND_WEAPON && id == m_iEquipped )
	{
		// the weapon in hand: put it away
		snprintf( cmd, sizeof( cmd ), "inv_holster\n" );
		snprintf( m_szFeedback, sizeof( m_szFeedback ), "Put away" );
	}
	else if( def->kind == INV_KIND_WEAPON )
	{
		snprintf( cmd, sizeof( cmd ), "inv_equip %d\n", id );
		snprintf( m_szFeedback, sizeof( m_szFeedback ), "Equipped" );
	}
	else if( id == INV_MEDKIT )
	{
		const bool used = UseMedkit( this, CountOf( id ), m_iHealth, m_iMaxHealth, m_szFeedback, sizeof( m_szFeedback ));
		m_flFeedbackTime = CrtTime();
		if( used )
			m_flFlashTime = CrtTime();
		Sound( used ? INV_SND_HEAL : INV_SND_DENY );
		return;
	}
	else if( def->kind == INV_KIND_CONSUMABLE )
	{
		snprintf( cmd, sizeof( cmd ), "inv_equip %d\n", id );
		snprintf( m_szFeedback, sizeof( m_szFeedback ), "Ready to throw" );
	}
	else
	{
		snprintf( m_szFeedback, sizeof( m_szFeedback ), def->kind == INV_KIND_AMMO ? "Loaded automatically" : "Can't use that here." );
		m_flFeedbackTime = CrtTime();
		Sound( INV_SND_DENY );
		return;
	}
	ServerCmd( cmd );
	m_flFeedbackTime = CrtTime();
	m_flFlashTime = CrtTime();
	Sound( INV_SND_SELECT );
}

void CHudInventory::Bind( int slot )
{
	const int id = SelectedId();
	const InventoryItemDef *def = InventoryItem( id );
	if( !def || !def->bindable )
	{
		snprintf( m_szFeedback, sizeof( m_szFeedback ), "Can't be bound" );
		m_flFeedbackTime = CrtTime();
		Sound( INV_SND_DENY );
		return;
	}
	char cmd[64];
	snprintf( cmd, sizeof( cmd ), "inv_bind %d %d\n", id, slot );
	ServerCmd( cmd );
	if( m_rgBinds[slot] == id )
		snprintf( m_szFeedback, sizeof( m_szFeedback ), "Unbound" );
	else
		snprintf( m_szFeedback, sizeof( m_szFeedback ), "Bound to %d", ( slot + 1 ) % 10 );
	m_flFeedbackTime = CrtTime();
	m_flFlashTime = CrtTime();
	Sound( INV_SND_SELECT );
}

void CHudInventory::SlotKey( int slot )
{
	if( slot < 0 || slot >= INV_BIND_SLOTS )
		return;
	if( m_bOpen )
	{
		Bind( slot );
		return;
	}
	// a number key: switch to the weapon bound there
	const int id = m_rgBinds[slot];
	const InventoryItemDef *def = InventoryItem( id );
	if( !def || CountOf( id ) <= 0 )
		Sound( INV_SND_DENY );
	else
		m_flEquipSoundUntil = gHUD.m_flTime + 1.0f; // played when the server confirms the switch
	char cmd[32];
	snprintf( cmd, sizeof( cmd ), "inv_slot %d\n", slot );
	ServerCmd( cmd );
}

void CHudInventory::CycleWeapon( int direction )
{
	if( m_bOpen )
	{
		Move( direction );
		return;
	}
	// the wheel: the equip sound plays once the server confirms a different weapon
	m_flEquipSoundUntil = gHUD.m_flTime + 1.0f;
	ServerCmd( direction > 0 ? "inv_next\n" : "inv_prev\n" );
}

bool CHudInventory::KeyEvent( int down, int keynum, const char *binding )
{
	if( m_iShowcase > 0 )
	{
		const char *sb = binding ? binding : "";
		if( !strcmp( sb, "toggleconsole" ) || keynum == '`' || keynum == '~' )
		{
			m_iShowcase = 1;
			NextShowcase();
			return false;
		}
		// a click (or the usual confirm keys) moves on; everything else is held back
		const bool confirm = keynum == K_MOUSE1 || keynum == K_MOUSE2 || keynum == K_SPACE || keynum == K_ENTER ||
			keynum == K_KP_ENTER || keynum == K_ESCAPE || keynum == K_TAB || !strcmp( sb, "+use" ) ||
			!strcmp( sb, "+attack" ) || !strcmp( sb, "+jump" ) || !strcmp( sb, "inventory" );
		if( down && confirm && CrtTime() - m_flShowcaseStart > 0.45f )
			NextShowcase();
		return true;
	}
	if( !m_bOpen )
		return false;
	if( !down )
		return true; // releases while open go nowhere
	const char *b = binding ? binding : "";
	if( keynum == K_ESCAPE || !strcmp( b, "inventory" ) || keynum == K_TAB )
	{
		Close();
		return true;
	}
	if( !strcmp( b, "toggleconsole" ) || keynum == '`' || keynum == '~' )
	{
		Close();
		return false;
	}
	if( keynum == K_MOUSE1 )
		Click();
	else if( keynum == K_MOUSE2 )
		Close();
	else if( keynum == K_UPARROW || !strcmp( b, "+forward" ) )
		ChangeCategory( -1 );
	else if( keynum == K_DOWNARROW || !strcmp( b, "+back" ))
		ChangeCategory( 1 );
	else if( keynum == K_LEFTARROW || !strcmp( b, "+moveleft" ) || !strcmp( b, "+left" ) || keynum == K_MWHEELUP )
		Move( -1 );
	else if( keynum == K_RIGHTARROW || !strcmp( b, "+moveright" ) || !strcmp( b, "+right" ) || keynum == K_MWHEELDOWN )
		Move( 1 );
	else if( !strcmp( b, "+use" ) || !strcmp( b, "+jump" ) || keynum == K_SPACE || keynum == K_ENTER || keynum == K_KP_ENTER )
		Activate();
	else if( !strncmp( b, "slot", 4 ) && b[4] >= '1' && b[4] <= '9' )
		Bind( atoi( b + 4 ) - 1 );
	else if( keynum >= '1' && keynum <= '9' )
		Bind( keynum - '1' );
	else if( keynum == '0' )
		Bind( 9 );
	else if( !strcmp( b, "inv_heal" ) || !strcmp( b, "inv_heal_key" ))
	{
		const bool used = UseMedkit( this, CountOf( INV_MEDKIT ), m_iHealth, m_iMaxHealth, m_szFeedback, sizeof( m_szFeedback ));
		m_flFeedbackTime = CrtTime();
		Sound( used ? INV_SND_HEAL : INV_SND_DENY );
	}
	return true;
}

// --- mouse ------------------------------------------------------------------------

void CHudInventory::SetCursor( int x, int y )
{
	m_flCursorX = (float)x;
	m_flCursorY = (float)y;
	m_flCursorMoved = CrtTime();
}

// The engine hands mouse motion to the client as view-angle deltas; while the
// screen is open they drive a cursor instead (and never reach the view, so the
// camera does not jump when the screen closes).
bool CHudInventory::MouseLook( float relyaw, float relpitch )
{
	if( m_iShowcase > 0 )
		return true; // the weapon screen holds the view
	if( !m_bOpen )
		return false;
	static cvar_t *m_yaw, *m_pitch;
	if( !m_yaw ) m_yaw = gEngfuncs.pfnGetCvarPointer( "m_yaw" );
	if( !m_pitch ) m_pitch = gEngfuncs.pfnGetCvarPointer( "m_pitch" );
	const float ky = m_yaw && fabsf( m_yaw->value ) > 0.0001f ? m_yaw->value : 0.022f;
	const float kp = m_pitch && fabsf( m_pitch->value ) > 0.0001f ? fabsf( m_pitch->value ) : 0.022f;
	float speed = 1.2f * CrtScale() * ( hud_inv_cursor_speed ? Q_min( 4.0f, Q_max( 0.2f, hud_inv_cursor_speed->value )) : 1.0f );
	if( sensitivity && sensitivity->value > 0.0f )
		speed *= Q_min( 3.0f, Q_max( 0.3f, sensitivity->value / 3.0f ));
	const float dx = -relyaw / ky * speed;
	const float dy = relpitch / kp * speed;
	if( dx != 0.0f || dy != 0.0f )
	{
		m_flCursorX = Q_min( (float)ScreenWidth - 1.0f, Q_max( 0.0f, m_flCursorX + dx ));
		m_flCursorY = Q_min( (float)ScreenHeight - 1.0f, Q_max( 0.0f, m_flCursorY + dy ));
		m_flCursorMoved = CrtTime();
	}
	return true;
}

void CHudInventory::AddHit( int x, int y, int w, int h, int action, int arg )
{
	if( m_iHits >= MAX_HITS )
		return;
	Hit &hit = m_Hits[m_iHits++];
	hit.x = x; hit.y = y; hit.w = w; hit.h = h;
	hit.action = action;
	hit.arg = arg;
}

int CHudInventory::HitAt( int x, int y, int *arg ) const
{
	// regions of the last complete frame; last added is drawn on top
	for( int i = m_iLastHits - 1; i >= 0; --i )
	{
		const Hit &hit = m_LastHits[i];
		if( x >= hit.x && x < hit.x + hit.w && y >= hit.y && y < hit.y + hit.h )
		{
			if( arg ) *arg = hit.arg;
			return hit.action;
		}
	}
	return HIT_NONE;
}

bool CHudInventory::Hovered( int action, int arg ) const
{
	if( m_flCursorMoved < 0.0f )
		return false;
	int hitArg = 0;
	return HitAt( (int)m_flCursorX, (int)m_flCursorY, &hitArg ) == action && ( action != HIT_ITEM || hitArg == arg );
}

void CHudInventory::Click( void )
{
	int arg = 0;
	switch( HitAt( (int)m_flCursorX, (int)m_flCursorY, &arg ))
	{
	case HIT_UP: ChangeCategory( -1 ); break;
	case HIT_DOWN: ChangeCategory( 1 ); break;
	case HIT_LEFT: Move( -1 ); break;
	case HIT_RIGHT: Move( 1 ); break;
	case HIT_ITEM: SelectIndex( arg ); break;
	case HIT_BOX: Activate(); break;
	case HIT_HEAL:
	{
		const bool used = UseMedkit( this, CountOf( INV_MEDKIT ), m_iHealth, m_iMaxHealth, m_szFeedback, sizeof( m_szFeedback ));
		m_flFeedbackTime = CrtTime();
		Sound( used ? INV_SND_HEAL : INV_SND_DENY );
		break;
	}
	default: break;
	}
}

void CHudInventory::DrawCursor( float alpha )
{
	if( m_flCursorMoved < 0.0f )
		return;
	// fades out when the mouse rests a while
	const float idle = CrtTime() - m_flCursorMoved;
	const float a = alpha * ( 1.0f - Smooth(( idle - 4.0f ) / 0.6f ));
	if( a <= 0.0f )
		return;
	// plain arrow pointer in whole TV pixels: a wedge with a short tail,
	// a dark edge behind it for contrast
	const int k = CrtPixel();
	const int x = (int)m_flCursorX / k * k, y = (int)m_flCursorY / k * k;
	const int rows = Q_max( 8, CrtPx( 30.0f ) / k );
	for( int pass = 0; pass < 2; ++pass )
	{
		const int grow = pass == 0 ? k : 0;
		const CrtColor c = pass == 0 ? CrtColor{ 0, 0, 0 } : CRT_WHITE;
		const float pa = pass == 0 ? a * 0.45f : a;
		for( int i = 0; i < rows; ++i )
		{
			const int cells = i * 3 / 5 - ( i > rows * 3 / 4 ? ( i - rows * 3 / 4 ) * 2 : 0 );
			if( cells < 0 )
				break;
			CrtFill( x - grow, y + i * k - grow, ( cells + 1 ) * k + grow * 2, k + grow * 2, c, pa );
		}
		for( int i = 0; i < rows * 2 / 3; ++i )
			CrtFill( x + ( rows / 5 + i / 3 ) * k - grow, y + ( rows / 2 + i ) * k - grow, Q_max( 1, rows / 10 ) * k + grow * 2, k + grow * 2, c, pa );
	}
}

// --- drawing: health monitor ---------------------------------------------------

// Sweep monitor: the head writes the pre-rendered trace left to right and what
// it wrote fades behind it. Behind the trace sit phosphor lines in the state
// colour; the whole strip fades out toward both ends.
void CHudInventory::DrawMonitor( int x, int y, int w, int h, float alpha, bool label )
{
	const int state = HealthState();
	const CrtColor c = StateColor( state );
	const float t = CrtTime();

	// everything fades out toward both ends, like a glowing strip of phosphor
	const int columns = 48;
	auto edge = []( float u ) { return Smooth( u / 0.24f ) * Smooth(( 1.0f - u ) / 0.24f ); };
	const int pitch = Q_max( 3, CrtPx( 6.0f ));
	const int line = Q_max( 1, CrtPx( 1.5f ));
	const int border = Q_max( 1, CrtPx( 2.0f ));
	for( int k = 0; k < columns; ++k )
	{
		const int sx = x + w * k / columns, ex = x + w * ( k + 1 ) / columns;
		const float e = alpha * edge(( k + 0.5f ) / columns );
		if( e <= 0.0f )
			continue;
		CrtFill( sx, y, ex - sx, h, c, ( 0.03f + 0.10f * m_flMonitorFlash ) * e );
		for( int ly = y + pitch; ly < y + h - line; ly += pitch )
			CrtFill( sx, ly, ex - sx, line, c, 0.10f * e );
		CrtFill( sx, y, ex - sx, border, c, 0.6f * e );
		CrtFill( sx, y + h - border, ex - sx, border, c, 0.6f * e );
	}

	const HSPRITE strip = m_hEcg[state];
	if( strip )
	{
		const float sweep = g_EcgSweep[state];
		const float cursor = fmodf( t, sweep ) / sweep;
		const int slices = 64;
		const int pad = CrtPx( 4.0f );
		for( int i = 0; i < slices; ++i )
		{
			const float u0 = (float)i / slices, u1 = (float)( i + 1 ) / slices;
			float age = cursor - ( u0 + u1 ) * 0.5f;
			if( age < 0.0f ) age += 1.0f;
			const float fade = 1.0f - age;
			const float a = alpha * edge(( u0 + u1 ) * 0.5f ) * ( 0.12f + 0.88f * fade * fade * fade );
			if( a <= 0.0f )
				continue;
			wrect_t rc;
			rc.left = (int)( u0 * ECG_WIDTH );
			rc.right = (int)( u1 * ECG_WIDTH );
			rc.top = 0;
			rc.bottom = ECG_HEIGHT;
			const int sx = x + (int)( u0 * w ), ex = x + (int)( u1 * w );
			CrtImage( strip, &rc, sx, y + pad, ex - sx, h - pad * 2, a, c );
			if( age < 1.5f / slices )
				CrtImage( strip, &rc, sx, y + pad, ex - sx, h - pad * 2, a * 0.35f, CRT_WHITE ); // hot head
		}
	}

	if( label )
		CrtText( CRT_FONT_LABEL, x + w / 2, y + h + CrtPx( 18.0f ), StateName( state ), c, alpha, CRT_CENTER );
}

// --- drawing: screen -------------------------------------------------------------

void CHudInventory::DrawCarousel( const int *list, int n, float wheel, int cx, int cy, float alpha, bool interactive )
{
	if( n <= 1 || alpha <= 0.0f )
		return;
	const float step = Q_min( 0.95f, Q_max( 0.55f, 6.2831853f / n ));
	const float radiusX = (float)CrtPx( 560.0f );
	// draw back to front
	int order[INV_MAX_ORDER];
	float depth[INV_MAX_ORDER];
	float rel[INV_MAX_ORDER];
	for( int i = 0; i < n; ++i )
	{
		float r = i - wheel;
		while( r > n * 0.5f ) r -= n;
		while( r < -n * 0.5f ) r += n;
		rel[i] = r;
		depth[i] = cosf( r * step );
		order[i] = i;
	}
	for( int i = 1; i < n; ++i )
		for( int j = i; j > 0 && depth[order[j]] < depth[order[j - 1]]; --j )
		{
			const int tmp = order[j]; order[j] = order[j - 1]; order[j - 1] = tmp;
		}
	for( int k = 0; k < n; ++k )
	{
		const int i = order[k];
		if( fabsf( rel[i] ) < 0.5f )
			continue; // the selected item lives in the box
		const float angle = rel[i] * step;
		if( fabsf( angle ) > 2.7f )
			continue;
		const float front = ( depth[i] + 1.0f ) * 0.5f; // 1 front .. 0 back
		const int size = (int)( CrtPx( 150.0f ) + front * CrtPx( 110.0f ));
		const int x = cx + (int)( sinf( angle ) * radiusX ) - size / 2;
		const int y = cy - (int)(( 1.0f - front ) * CrtPx( 150.0f )) - size / 2;
		const bool hover = interactive && Hovered( HIT_ITEM, i );
		const float a = alpha * Q_min( 1.0f, 0.10f + 0.75f * front * front + ( hover ? 0.35f : 0.0f ));
		const int id = list[i];
		const unsigned char grey = hover ? 255 : (unsigned char)( 190 + 65 * front );
		CrtImage( m_hIcon[id], NULL, x, y, size, size, a, CrtColor{ grey, grey, grey } );
		if( hover )
			CrtBox( x, y, size, size, Q_max( 1, CrtPx( 2.0f )), CRT_WHITE, alpha * 0.35f );
		if( interactive )
			AddHit( x, y, size, size, HIT_ITEM, i );
	}
}

void CHudInventory::DrawBoxItem( int id, int cx, int cy, int w, int h, float alpha, int offsetY )
{
	const InventoryItemDef *def = InventoryItem( id );
	if( alpha <= 0.0f )
		return;
	if( !def )
	{
		CrtText( CRT_FONT_BODY, cx, cy + offsetY - CrtTextHeight( CRT_FONT_BODY ) / 2, m_iCount ? "Nothing here" : "Empty",
			CRT_FAINT, alpha, CRT_CENTER );
		return;
	}
	const int pad = CrtPx( 14.0f );
	const int size = Q_min( w, h ) - pad * 2;
	DrawSpin( id, cx, cy + offsetY, size, alpha, m_flOpenTime );
}

// the turntable of an item (or its icon when it has none), centred
void CHudInventory::DrawSpin( int id, int cx, int cy, int size, float alpha, float t0 )
{
	if( m_hSpin[id] )
	{
		const int frame = (int)( fmodf( Q_max( 0.0f, CrtTime() - t0 ), SPIN_SECONDS ) / SPIN_SECONDS * SPIN_FRAMES ) % SPIN_FRAMES;
		wrect_t rc;
		rc.left = ( frame % SPIN_COLUMNS ) * SPIN_CELL;
		rc.top = ( frame / SPIN_COLUMNS ) * SPIN_CELL;
		rc.right = rc.left + SPIN_CELL;
		rc.bottom = rc.top + SPIN_CELL;
		CrtImage( m_hSpin[id], &rc, cx - size / 2, cy - size / 2, size, size, alpha );
	}
	else if( m_hIcon[id] )
		CrtImage( m_hIcon[id], NULL, cx - size / 2, cy - size / 2, size, size, alpha );
}

// --- new weapon screen ----------------------------------------------------------

void CHudInventory::NextShowcase( void )
{
	if( m_iShowcase <= 0 )
		return;
	for( int i = 1; i < m_iShowcase; ++i )
		m_rgShowcase[i - 1] = m_rgShowcase[i];
	--m_iShowcase;
	if( m_iShowcase > 0 )
	{
		m_flShowcaseStart = CrtTime();
		Sound( INV_SND_MOVE );
		return;
	}
	m_bWantPause = m_bOpen && gEngfuncs.GetMaxClients() <= 1;
	SyncPause();
	Sound( INV_SND_CLOSE );
	// toasts that arrived with the weapon (its ammo) play now instead of behind the screen
	const float shift = CrtTime() - m_flShowcaseBegin;
	for( int i = 0; i < MAX_TOASTS; ++i )
		if( m_Toasts[i].id )
			m_Toasts[i].start += shift;
}

void CHudInventory::DrawShowcase( void )
{
	const int id = m_rgShowcase[0];
	const InventoryItemDef *def = InventoryItem( id );
	if( !def )
	{
		NextShowcase();
		return;
	}
	const float age = CrtTime() - m_flShowcaseStart;
	CrtBeginFrame();

	// the picture switches on from a bright line, like the inventory (only the first
	// screen of a queue: the next weapons just swap in)
	const float on = Smooth(( CrtTime() - m_flShowcaseBegin ) / 0.22f );
	if( on < 1.0f )
	{
		const int lineH = Q_max( 2, (int)( ScreenHeight * on * 0.5f ));
		CrtFill( 0, ScreenHeight / 2 - lineH / 2, ScreenWidth, lineH, CRT_WHITE, 0.10f * ( 1.0f - on ));
	}
	const float alpha = Smooth(( age - 0.08f ) / 0.3f );
	const int cx = ScreenWidth / 2, cy = (int)( ScreenHeight * 0.43f );

	DrawSpin( id, cx, cy, CrtPx( 560.0f ), alpha, m_flShowcaseStart );

	const float textA = Smooth(( age - 0.25f ) / 0.35f );
	CrtText( CRT_FONT_TITLE, cx, cy + CrtPx( 280.0f ), def->name, CRT_WHITE, textA, CRT_CENTER );

	// a faint "continue" prompt once it can be dismissed
	if( age > 0.45f )
	{
		const float blink = 0.55f + 0.45f * ( 0.5f + 0.5f * cosf( age * 3.0f ));
		CrtText( CRT_FONT_SMALL, cx, ScreenHeight - CrtPx( 110.0f ), "Click to continue", CRT_FAINT,
			Smooth(( age - 0.45f ) / 0.3f ) * blink, CRT_CENTER );
	}
}

void CHudInventory::DrawSelectedBox( int cx, int cy, int w, int h, float alpha )
{
	const int x = cx - w / 2, y = cy - h / 2;
	const int border = Q_max( 2, CrtPx( 4.0f ));
	const bool hover = Hovered( HIT_BOX );
	CrtFill( x, y, w, h, CrtColor{ 0, 0, 0 }, 0.45f * alpha );
	const float flash = 1.0f - Clamp01(( CrtTime() - m_flFlashTime ) / 0.35f );
	CrtBox( x, y, w, h, border, CRT_WHITE, alpha * ( 0.92f + 0.08f * flash ));
	if( hover )
		CrtBox( x + border * 2, y + border * 2, w - border * 4, h - border * 4, Q_max( 1, border / 2 ), CRT_WHITE, alpha * 0.45f );
	if( flash > 0.0f )
		CrtFill( x, y, w, h, CRT_WHITE, 0.12f * flash * alpha );
	AddHit( x, y, w, h, HIT_BOX );

	// contents; during a filter change the old item slides out under the new
	const float k = Smooth(( CrtTime() - m_flSlideTime ) / SLIDE_SECONDS );
	const int dist = CrtPx( 160.0f );
	SPR_EnableScissor( x + border, y + border, w - border * 2, h - border * 2 );
	if( k < 1.0f )
		DrawBoxItem( m_iPrevSelectedId, cx, cy, w, h, alpha * ( 1.0f - k ), (int)( -m_iSlideDir * dist * k ));
	DrawBoxItem( SelectedId(), cx, cy, w, h, alpha * k, (int)( m_iSlideDir * dist * ( 1.0f - k )));
	SPR_DisableScissor();

	const int id = SelectedId();
	const InventoryItemDef *def = InventoryItem( id );
	if( !def )
		return;
	const float la = alpha * k;
	const int inset = CrtPx( 16.0f );
	char text[32];
	// binding, top left
	const int slot = BindSlotOf( id );
	if( slot >= 0 )
	{
		snprintf( text, sizeof( text ), "%d", ( slot + 1 ) % 10 );
		CrtText( CRT_FONT_LABEL, x + inset, y + inset / 2, text, CRT_WHITE, la );
	}
	// equipped / armed, bottom right
	if( id == m_iEquipped || ( id == m_iArmed && id != INV_MEDKIT ))
		CrtText( CRT_FONT_LABEL, x + w - inset, y + h - inset / 2 - CrtTextHeight( CRT_FONT_LABEL ), "E", CRT_WHITE, la, CRT_RIGHT );
	// quantity, bottom left
	if( def->kind != INV_KIND_WEAPON )
	{
		snprintf( text, sizeof( text ), "x%d", CountOf( id ));
		CrtText( CRT_FONT_LABEL, x + inset, y + h - inset / 2 - CrtTextHeight( CRT_FONT_LABEL ), text, CRT_WHITE, la );
	}
}

void CHudInventory::DrawHealWidget( int right, int top, float alpha )
{
	const int count = CountOf( INV_MEDKIT );
	const int size = CrtPx( 150.0f );
	const bool hover = Hovered( HIT_HEAL );
	const float a = alpha * ( count > 0 ? 1.0f : 0.35f );
	if( m_hIcon[INV_MEDKIT] )
		CrtImage( m_hIcon[INV_MEDKIT], NULL, right - size, top, size, size, hover ? alpha : a * 0.9f );
	if( hover )
		CrtBox( right - size, top, size, size, Q_max( 1, CrtPx( 2.0f )), CRT_WHITE, alpha * 0.35f );
	AddHit( right - size, top, size, size, HIT_HEAL );
	char text[32], key[16];
	snprintf( text, sizeof( text ), "x %d", count );
	const int y = top + size + CrtPx( 4.0f );
	const int w = CrtText( CRT_FONT_LABEL, right - size / 2 - CrtPx( 24.0f ), y, text, CRT_WHITE, a, CRT_CENTER );
	KeyName( "inv_heal", key, sizeof( key ));
	if( key[0] == '?' )
		KeyName( "inv_heal_key", key, sizeof( key ));
	snprintf( text, sizeof( text ), "(%s)", key );
	CrtText( CRT_FONT_BODY, right - size / 2 - CrtPx( 24.0f ) + w / 2 + CrtPx( 14.0f ),
		y + CrtTextHeight( CRT_FONT_LABEL ) - CrtTextHeight( CRT_FONT_BODY ), text, CRT_DIM, a );
}

void CHudInventory::DrawHints( int y, float alpha )
{
	char use[16], close[16], text[160];
	KeyName( "+use", use, sizeof( use ));
	KeyName( "inventory", close, sizeof( close ));
	const InventoryItemDef *def = InventoryItem( SelectedId());
	const char *verb = !def ? "" : ( def->kind == INV_KIND_WEAPON ? ( def->id == m_iEquipped ? "Put away" : "Equip" ) :
		( def->id == INV_MEDKIT ? "Use" : ( def->kind == INV_KIND_CONSUMABLE ? "Ready" : "" )));
	if( verb[0] && def->bindable )
		snprintf( text, sizeof( text ), "%s  %s      1-0  Bind      %s  Close", use, verb, close );
	else if( verb[0] )
		snprintf( text, sizeof( text ), "%s  %s      %s  Close", use, verb, close );
	else
		snprintf( text, sizeof( text ), "%s  Close", close );
	CrtText( CRT_FONT_SMALL, ScreenWidth / 2, y, text, CRT_FAINT, alpha, CRT_CENTER, 0.6f );
}

// The engine's "pause" is a blind toggle and takes a round trip to land, so
// never count toggles: watch whether client time actually stands still and
// toggle only when that differs from what we want. A pause someone else made
// (menu, pause key) is left alone.
void CHudInventory::SyncPause( void )
{
	const float clientTime = gEngfuncs.GetClientTime();
	m_iFrozenFrames = clientTime == m_flLastClientTime ? m_iFrozenFrames + 1 : 0;
	m_flLastClientTime = clientTime;
	const bool frozen = m_iFrozenFrames >= 2;
	const float now = CrtTime();
	if( now - m_flPauseRequest < 0.35f )
		return; // a toggle is in flight
	if( m_bWantPause && !frozen && !m_bPausedByUs )
	{
		gEngfuncs.Con_DPrintf( "inventory: pausing\n" );
		ClientCmd( "pause\n" );
		m_bPausedByUs = true;
		m_flPauseRequest = now;
	}
	else if( !m_bWantPause && m_bPausedByUs )
	{
		if( frozen )
		{
			gEngfuncs.Con_DPrintf( "inventory: unpausing\n" );
			ClientCmd( "pause\n" );
			m_flPauseRequest = now;
		}
		m_bPausedByUs = false;
	}
}

void CHudInventory::DrawScreen( void )
{
	SyncPause();
	if( m_iShowcase > 0 )
	{
		if( gHUD.m_fPlayerDead )
		{
			m_iShowcase = 1;
			NextShowcase();
			return;
		}
		DrawShowcase();
		return;
	}
	if( !m_bOpen )
		return;
	const float now = CrtTime();
	const float dt = Q_min( 0.1f, Q_max( 0.0f, now - m_flLastFrame ));
	m_flLastFrame = now;
	const float opened = now - m_flOpenTime;
	CrtBeginFrame();

	// ease the ring toward the selection (short way round)
	if( m_iFiltered > 0 )
	{
		float target = (float)m_iSelection;
		while( target - m_flWheel > m_iFiltered * 0.5f ) target -= m_iFiltered;
		while( m_flWheel - target > m_iFiltered * 0.5f ) target += m_iFiltered;
		m_flWheel += ( target - m_flWheel ) * Clamp01( dt * 12.0f );
		if( fabsf( target - m_flWheel ) < 0.002f )
			m_flWheel = (float)m_iSelection;
	}

	// switch-on: the picture opens from a bright line
	const float on = Smooth( opened / 0.22f );
	// the darkening is done by the renderer, under its VHS signal (screen_fx: hud_inv_dim)
	const float alpha = Smooth(( opened - 0.08f ) / 0.25f );
	if( on < 1.0f )
	{
		const int lineH = Q_max( 2, (int)( ScreenHeight * on * 0.5f ));
		CrtFill( 0, ScreenHeight / 2 - lineH / 2, ScreenWidth, lineH, CRT_WHITE, 0.10f * ( 1.0f - on ));
		CrtFill( 0, ScreenHeight / 2 - 1, ScreenWidth, 2, CRT_WHITE, 0.7f * ( 1.0f - on ));
	}
	memcpy( m_LastHits, m_Hits, sizeof( m_Hits[0] ) * m_iHits );
	m_iLastHits = m_iHits;
	m_iHits = 0;

	const int cx = ScreenWidth / 2;
	const int boxW = CrtPx( 430.0f ), boxH = CrtPx( 370.0f );
	const int boxCY = CrtPx( 500.0f );

	// filter change: old ring slides away, new one slides in from the other side
	const float k = Smooth(( now - m_flSlideTime ) / SLIDE_SECONDS );
	const int dist = CrtPx( 160.0f );
	const int oldOffset = (int)( -m_iSlideDir * dist * k );
	const int newOffset = (int)( m_iSlideDir * dist * ( 1.0f - k ));

	// filter title
	const int titleY = CrtPx( 96.0f );
	if( k < 1.0f )
		CrtText( CRT_FONT_TITLE, cx, titleY + oldOffset / 4, g_InventoryCategoryNames[m_iPrevCategory], CRT_WHITE, alpha * ( 1.0f - k ), CRT_CENTER );
	CrtText( CRT_FONT_TITLE, cx, titleY + newOffset / 4, g_InventoryCategoryNames[m_iCategory], CRT_WHITE, alpha * k, CRT_CENTER );

	if( k < 1.0f )
		DrawCarousel( m_rgPrevFiltered, m_iPrevFiltered, m_flPrevWheel, cx, boxCY + oldOffset, alpha * ( 1.0f - k ), false );
	DrawCarousel( m_rgFiltered, m_iFiltered, m_flWheel, cx, boxCY + newOffset, alpha * k, k >= 1.0f );

	// arrows: up/down change the filter, left/right walk the ring
	const int arrow = CrtPx( 46.0f );
	const int hitSize = CrtPx( 90.0f );
	const float pulse = 0.75f + 0.25f * sinf( now * 4.0f );
	struct { int x, y, dir, action; bool live; } arrows[4] =
	{
		{ cx, boxCY - boxH / 2 - CrtPx( 50.0f ), CRT_UP, HIT_UP, true },
		{ cx, boxCY + boxH / 2 + CrtPx( 50.0f ), CRT_DOWN, HIT_DOWN, true },
		{ cx - boxW / 2 - CrtPx( 52.0f ), boxCY, CRT_LEFTWARD, HIT_LEFT, m_iFiltered > 1 },
		{ cx + boxW / 2 + CrtPx( 52.0f ), boxCY, CRT_RIGHTWARD, HIT_RIGHT, m_iFiltered > 1 },
	};
	for( int i = 0; i < 4; ++i )
	{
		const bool hover = arrows[i].live && Hovered( arrows[i].action );
		const float a = alpha * ( !arrows[i].live ? 0.25f : ( hover ? 1.0f : pulse ));
		CrtArrow( arrows[i].x, arrows[i].y, arrow, arrows[i].dir, CRT_WHITE, a, hover );
		AddHit( arrows[i].x - hitSize / 2, arrows[i].y - hitSize / 2, hitSize, hitSize, arrows[i].action );
	}
	DrawSelectedBox( cx, boxCY, boxW, boxH, alpha );

	// name and description
	const int nameY = boxCY + boxH / 2 + CrtPx( 100.0f );
	const InventoryItemDef *prev = k < 1.0f ? InventoryItem( m_iPrevSelectedId ) : NULL;
	if( prev )
	{
		CrtText( CRT_FONT_TITLE, cx, nameY, prev->name, CRT_WHITE, alpha * ( 1.0f - k ), CRT_CENTER );
		CrtText( CRT_FONT_BODY, cx, nameY + CrtPx( 92.0f ), prev->description, CRT_DIM, alpha * ( 1.0f - k ), CRT_CENTER, 0.7f );
	}
	const InventoryItemDef *def = InventoryItem( SelectedId());
	if( def )
	{
		CrtText( CRT_FONT_TITLE, cx, nameY, def->name, CRT_WHITE, alpha * k, CRT_CENTER );
		CrtText( CRT_FONT_BODY, cx, nameY + CrtPx( 92.0f ), def->description, CRT_DIM, alpha * k, CRT_CENTER, 0.7f );
	}
	const float feedback = 1.0f - Clamp01(( now - m_flFeedbackTime - 1.2f ) / 0.4f );
	if( feedback > 0.0f && m_szFeedback[0] )
		CrtText( CRT_FONT_BODY, cx, nameY + CrtPx( 150.0f ), m_szFeedback, CRT_WHITE, alpha * feedback, CRT_CENTER );

	// corners: health monitor, medkits
	DrawMonitor( CrtPx( 110.0f ), CrtPx( 80.0f ), CrtPx( 440.0f ), CrtPx( 130.0f ), alpha, true );
	DrawHealWidget( ScreenWidth - CrtPx( 150.0f ), CrtPx( 70.0f ), alpha );

	DrawHints( ScreenHeight - CrtPx( 70.0f ), alpha );

	// the tube
	CrtScanlines( 0, 0, ScreenWidth, ScreenHeight, 0.22f * on );
	// (no 2D tracking band: the renderer's VHS pass draws a proper one)
	CrtVignette( 0.9f * on );
	DrawCursor( alpha );
}

// --- drawing: in-game layer ---------------------------------------------------------

void CHudInventory::DrawAmmo( float alpha )
{
	WEAPON *w = gHUD.m_Ammo.CurrentWeapon();
	if( !w || w->iAmmoType <= 0 || gHUD.m_fPlayerDead || m_iEquipped == INV_NONE ) // nothing in hand
	{
		m_iLastWeapon = -2;
		return;
	}
	const int reserve = gWR.CountAmmo( w->iAmmoType );
	const int clip = w->iClip;
	const float now = CrtTime();
	if( w->iId != m_iLastWeapon || clip != m_iLastClip || reserve != m_iLastReserve || m_flAmmoShownUntil < 0.0f )
	{
		m_flAmmoShownUntil = now + 3.5f;
		m_iLastWeapon = w->iId;
		m_iLastClip = clip;
		m_iLastReserve = reserve;
	}
	float a = Clamp01(( m_flAmmoShownUntil - now ) / 0.6f );
	if( hud_ammo_always && hud_ammo_always->value )
		a = 1.0f;
	if( clip == 0 && reserve == 0 )
		a = Q_max( a, 0.5f + 0.5f * sinf( now * 6.0f )); // empty: keep reminding
	a *= alpha;
	if( a <= 0.0f )
		return;

	char big[16], small[24];
	const int right = ScreenWidth - CrtPx( 60.0f );
	const int baseline = ScreenHeight - CrtPx( 70.0f );
	const CrtColor clipColor = clip == 0 ? CRT_DANGER : CRT_WHITE;
	if( clip >= 0 )
	{
		snprintf( big, sizeof( big ), "%d", clip );
		snprintf( small, sizeof( small ), "/ %d", reserve );
		const int smallW = CrtTextWidth( CRT_FONT_LABEL, small );
		CrtText( CRT_FONT_LABEL, right - smallW, baseline - CrtTextHeight( CRT_FONT_LABEL ) - CrtPx( 2.0f ), small, CRT_DIM, a );
		CrtText( CRT_FONT_OSD, right - smallW - CrtPx( 12.0f ), baseline - CrtTextHeight( CRT_FONT_OSD ), big, clipColor, a, CRT_RIGHT );
	}
	else
	{
		snprintf( big, sizeof( big ), "%d", reserve );
		CrtText( CRT_FONT_OSD, right, baseline - CrtTextHeight( CRT_FONT_OSD ), big, reserve ? CRT_WHITE : CRT_DANGER, a, CRT_RIGHT );
	}
}

// A medkit was used (H) or picked up: briefly show the inventory medkit widget
// without the hotkey prompt and roll the count from the old amount to the new one.
void CHudInventory::DrawMedkitAnim( void )
{
	if( !m_hIcon[INV_MEDKIT] )
		return;

	const float now = CrtTime();
	const float age = now - m_flMedkitAnimStart;
	const float fadeIn = 0.18f;
	const float preHold = 0.16f;
	const float rollDur = 0.42f;
	const float postHold = 0.70f;
	const float fadeOut = 0.45f;
	const float total = fadeIn + preHold + rollDur + postHold + fadeOut;

	if( age < 0.0f || age >= total )
		return;

	const float appear = Smooth( age / fadeIn );
	const float vanish = 1.0f - Smooth(( age - ( total - fadeOut )) / fadeOut );
	const float alpha = appear * vanish;
	if( alpha <= 0.001f )
		return;

	const float rollStart = fadeIn + preHold;
	const float rollT = Smooth(( age - rollStart ) / rollDur );

	// Subtle scale pulse as the count transitions
	const float pulse = sinf( rollT * 3.14159265f );
	const int baseSize = CrtPx( 150.0f );
	const int size = baseSize + (int)( baseSize * 0.04f * pulse );

	// Same top-right position as DrawHealWidget in the inventory screen, pure fade without sliding
	const int right = ScreenWidth - CrtPx( 150.0f );
	const int baseTop = CrtPx( 70.0f );
	const int centerX = right - baseSize / 2;
	const int iconX = centerX - size / 2;
	const int iconY = baseTop + ( baseSize - size ) / 2;

	const float fromBright = m_iMedkitAnimFrom > 0 ? 1.0f : 0.35f;
	const float toBright = m_iMedkitAnimTo > 0 ? 1.0f : 0.35f;
	const float iconAlpha = alpha * ( fromBright + ( toBright - fromBright ) * rollT ) * 0.9f;
	CrtImage( m_hIcon[INV_MEDKIT], NULL, iconX, iconY, size, size, iconAlpha );

	// Count row: static "x " prefix + vertically rolling number
	// Using a medkit (decreasing): old slides down, new slides in from above.
	// Picking up a medkit (increasing): old slides up, new slides in from below.
	char oldNum[16], newNum[16];
	snprintf( oldNum, sizeof( oldNum ), "%d", m_iMedkitAnimFrom );
	snprintf( newNum, sizeof( newNum ), "%d", m_iMedkitAnimTo );

	const char *prefix = "x ";
	const int prefixW = CrtTextWidth( CRT_FONT_LABEL, prefix );
	const int oldW = CrtTextWidth( CRT_FONT_LABEL, oldNum );
	const int newW = CrtTextWidth( CRT_FONT_LABEL, newNum );
	const int numW = Q_max( oldW, newW );
	const int totalW = prefixW + numW;
	const int textX = centerX - totalW / 2;
	const int textY = baseTop + baseSize + CrtPx( 4.0f );
	const int numCenterX = textX + prefixW + numW / 2;
	const float shift = (float)CrtTextHeight( CRT_FONT_LABEL ) * 0.85f;
	const float dir = ( m_iMedkitAnimTo < m_iMedkitAnimFrom ) ? 1.0f : -1.0f;

	CrtText( CRT_FONT_LABEL, textX, textY, prefix, CRT_WHITE, alpha );

	if( rollT < 1.0f )
	{
		const int oldY = textY + (int)( dir * shift * rollT );
		const float oldA = alpha * ( 1.0f - rollT );
		if( oldA > 0.01f )
			CrtText( CRT_FONT_LABEL, numCenterX, oldY, oldNum, CRT_WHITE, oldA, CRT_CENTER );
	}
	if( rollT > 0.0f )
	{
		const int newY = textY - (int)( dir * shift * ( 1.0f - rollT ));
		const float newA = alpha * rollT;
		if( newA > 0.01f )
			CrtText( CRT_FONT_LABEL, numCenterX, newY, newNum, CRT_WHITE, newA, CRT_CENTER );
	}
}

// A medkit went in: a short bright wash, once the world is running again.
void CHudInventory::DrawHealFx( void )
{
	// the renderer draws the wave (screen_fx); it starts once the world runs again
	if( m_bHealFxPending && !m_bOpen && !m_bPausedByUs && m_iFrozenFrames == 0 )
	{
		m_bHealFxPending = false;
		ScreenFx_Heal();
		m_flHurtTime = CrtTime(); // the monitor shows the new state for a moment, as on a hit
	}
}

static void ToastText( const InventoryItemDef *def, int amount, char *text, int size )
{
	if( def->kind == INV_KIND_WEAPON || amount <= 1 )
		snprintf( text, size, "%s", def->name );
	else
		snprintf( text, size, "%s  x%d", def->name, amount );
}

void CHudInventory::DrawToasts( void )
{
	const float now = CrtTime();
	const float hold = 0.9f, fly = 0.55f;
	static float last = now;
	const float dt = Q_min( 0.1f, Q_max( 0.0f, now - last ));
	last = now;

	// the toasts still waiting in the middle stand in one row, oldest on the left,
	// and slide aside when a new one joins (nothing overlaps)
	{
		int order[MAX_TOASTS], n = 0;
		for( int i = 0; i < MAX_TOASTS; ++i )
		{
			const float age = now - m_Toasts[i].start;
			if( m_Toasts[i].id && age >= 0.0f && age < hold )
				order[n++] = i;
		}
		for( int a = 1; a < n; ++a )
			for( int b = a; b > 0 && m_Toasts[order[b]].start < m_Toasts[order[b - 1]].start; --b )
			{
				const int tmp = order[b]; order[b] = order[b - 1]; order[b - 1] = tmp;
			}
		// each column is as wide as its icon or its name, whichever is wider
		float widths[MAX_TOASTS], total = 0.0f;
		const float gap = (float)CrtPx( 44.0f );
		for( int k = 0; k < n; ++k )
		{
			char text[96];
			ToastText( InventoryItem( m_Toasts[order[k]].id ), m_Toasts[order[k]].amount, text, sizeof( text ));
			widths[k] = (float)Q_max( CrtPx( 150.0f ), CrtTextWidth( CRT_FONT_BODY, text ));
			total += widths[k] + ( k ? gap : 0.0f );
		}
		float left = ScreenWidth * 0.5f - total * 0.5f;
		for( int k = 0; k < n; ++k )
		{
			Toast &t = m_Toasts[order[k]];
			const float target = left + widths[k] * 0.5f;
			left += widths[k] + gap;
			if( t.x < 0.0f )
				t.x = target;
			else
				t.x += ( target - t.x ) * Clamp01( dt * 12.0f );
		}
	}

	for( int i = 0; i < MAX_TOASTS; ++i )
	{
		Toast &t = m_Toasts[i];
		if( !t.id )
			continue;
		const float age = now - t.start;
		if( age < 0.0f )
			continue;
		if( age > hold + fly )
		{
			t.id = 0;
			continue;
		}
		const InventoryItemDef *def = InventoryItem( t.id );
		const float appear = Smooth( age / 0.15f );
		const float travel = Smooth(( age - hold ) / fly );
		const int startSize = CrtPx( 150.0f ), endSize = CrtPx( 56.0f );
		const int size = startSize + (int)(( endSize - startSize ) * travel );
		const int sx = t.x >= 0.0f ? (int)t.x : ScreenWidth / 2, sy = (int)( ScreenHeight * 0.58f );
		const int ex = CrtPx( 80.0f ), ey = ScreenHeight - CrtPx( 150.0f );
		const int x = sx + (int)(( ex - sx ) * travel ) - size / 2;
		const int y = sy + (int)(( ey - sy ) * travel ) - size / 2;
		const float a = appear * ( 1.0f - Smooth(( age - hold - fly * 0.6f ) / ( fly * 0.4f )));
		CrtImage( m_hIcon[t.id], NULL, x, y, size, size, a );
		if( travel < 0.3f )
		{
			char text[96];
			ToastText( def, t.amount, text, sizeof( text ));
			CrtText( CRT_FONT_BODY, sx, sy + startSize / 2 + CrtPx( 6.0f ), text, CRT_WHITE, a * ( 1.0f - travel / 0.3f ), CRT_CENTER );
		}
	}
}

int CHudInventory::Draw( float flTime )
{
	if( gEngfuncs.IsSpectateOnly() || ( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ))
		return 1;
	CrtBeginFrame();
	if( !m_bOpen )
		DrawHealFx();
	if( !( gHUD.m_iWeaponBits & ( 1 << WEAPON_SUIT )) || IsOpen() )
		return 1;

	// heart monitor only at Danger (no label), bottom left
	const float hurt = CrtTime() - m_flHurtTime;
	const bool danger = !gHUD.m_fPlayerDead && m_iHealth > 0 &&
		( HealthState() == INV_HEALTH_DANGER || hurt < ( hud_hurt_monitor_time ? hud_hurt_monitor_time->value : 1.1f ));
	const float now = CrtTime();
	static float last = now;
	const float dt = Q_min( 0.1f, Q_max( 0.0f, now - last ));
	last = now;
	m_flDangerFade = Clamp01( m_flDangerFade + ( danger ? dt / 0.15f : -dt / 0.8f ));
	if( m_flDangerFade > 0.0f )
	{
		const int mx = CrtPx( 50.0f ), my = ScreenHeight - CrtPx( 180.0f ), mw = CrtPx( 320.0f ), mh = CrtPx( 100.0f );
		// a hit: the tube flares for a moment
		m_flMonitorFlash = 1.0f - Clamp01( hurt / 0.3f );
		DrawMonitor( mx, my, mw, mh, m_flDangerFade, false );
		m_flMonitorFlash = 0.0f;
	}

	if( !( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL )))
		DrawAmmo( 1.0f );
	DrawMedkitAnim();
	DrawToasts();
	return 1;
}
