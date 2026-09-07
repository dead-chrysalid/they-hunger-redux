/*
GuideMenus.cpp -- themed weapon guide and bestiary
*/

#include "SourceUI.h"
#include "Action.h"
#include "PlayerModelView.h"
#include "Image.h"
#include "GuideProgress.h"

struct GuideEntry
{
	const char *name;
	const char *model;
	const char *flavour;
	const char *stats;
	const char *abilityName;
	const char *abilityDescription;
	const char *abilityIcon;
	float framingScale;
	int body;
	int skin;
	float previewScale;
	float previewHorizontal;
	float previewVertical;
};

static const GuideEntry g_weaponGuide[] =
{
	{ "UMBRELLA", "models/weapons/world/w_umbrella.mdl",
		"A rain-day relic with a sharpened answer for anything that gets too close. Reliable, unremarkable and always ready. It cannot score headshots.",
		"DAMAGE  10\nHEAVY  15\nCADENCE  0.50 SEC\nHEADSHOTS  NO", NULL, NULL, NULL, 1.05f, 0, 0, 0.50f, 0.0f, -6.0f },
	{ "VALVE BAT", "models/weapons/world/w_valvebat.mdl",
		"Heavy iron for stubborn doors, brittle walls and sturdier skulls. Slower than the umbrella, but few breakable things survive the argument.",
		"DAMAGE  14 / 42 HEAD\nHEAVY  21 / 63 HEAD\nCADENCE  0.65 SEC\nBREAKABLE DAMAGE  MASSIVE", NULL, NULL, NULL, 1.05f, 0, 0, 0.80f, 0.0f, -6.0f },
	{ "KNIFE", "models/weapons/world/w_knife.mdl",
		"Fast, quiet and made for flesh rather than masonry. Zombies suffer badly under the blade. Patience and a turned back make it something worse.",
		"DAMAGE  8\nVS ZOMBIES  24\nCADENCE  0.28 SEC\nHEADSHOTS  NO",
		"STEALTH", "Become invisible to enemies while stamina drains at 100 per second. Attacking performs a guaranteed critical stab, spends all remaining stamina and ends stealth. A hit from behind deals five times damage.",
		"sprites/HUD/abilities/stealth_on.png", 1.0f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "CHAINSAW", "models/weapons/world/w_chainsaw.mdl",
		"A fuel-fed panic button. Its teeth carve a wide path through anything in reach and leave no useful corpse behind. Noise is the least of its costs.",
		"DAMAGE  8 PER TICK\nOUTPUT  80 DPS\nCAPACITY  100\nAMMO  FUEL", NULL, NULL, NULL, 1.1f, 0, 0, 1.45f, 0.0f, 10.0f },
	{ "BERETTA", "models/weapons/world/w_beretta.mdl",
		"The dependable all-rounder. Common ammunition, a forgiving magazine and enough precision to reward a steady hand.",
		"DAMAGE  7 / 21 HEAD\nCAPACITY  15\nCADENCE  0.22 SEC\nAMMO  9MM",
		"SILENCER", "Toggle the detachable silencer. Silenced shots deal 1.5 times head damage but only 0.7 times damage everywhere else.",
		"sprites/HUD/abilities/silencer_on.png", 1.0f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "DEAGLE", "models/weapons/world/w_deagle.mdl",
		"Seven expensive conclusions in a very large frame. Ammunition is scarce; certainty is not.",
		"DAMAGE  20 / 60 HEAD\nCAPACITY  7\nCADENCE  0.42 SEC\nAMMO  .50 ACTION EXPRESS", NULL, NULL, NULL, 1.0f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "UZI", "models/weapons/world/w_uzi.mdl",
		"A compact storm of nine-millimetre fire. It solves nearby crowds quickly and empties pockets even faster.",
		"DAMAGE  5 / 15 HEAD\nCAPACITY  30\nCADENCE  0.075 SEC\nAMMO  9MM", NULL, NULL, NULL, 1.0f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "FIVE-SEVEN", "models/weapons/world/w_fiveseven.mdl",
		"A sharper handgun for the long night. It hits harder than the Beretta, but rewards deliberate shots when the silencer is absent.",
		"DAMAGE  9 / 27 HEAD\nCAPACITY  20\nCADENCE  0.24 SEC\nAMMO  5.7 x 28MM",
		"LASER SIGHT", "Toggle a projected laser dot for hip-fire aiming. The dot is a visual aid and does not alter weapon accuracy.",
		"sprites/HUD/abilities/laser_on.png", 1.0f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "M4A1", "models/weapons/world/w_m4a1.mdl",
		"The standard rifle: controllable, adaptable and hungry enough to make every long burst a decision.",
		"DAMAGE  10 / 30 HEAD\nCAPACITY  30\nCADENCE  0.10 SEC\nAMMO  5.56 x 45MM",
		"SILENCER", "Toggle the detachable silencer. Silenced shots deal 1.5 times head damage but only 0.7 times damage everywhere else.",
		"sprites/HUD/abilities/silencer_on.png", 1.15f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "MOSSBERG", "models/weapons/world/w_mossberg.mdl",
		"Eight shells, eight pellets apiece and no patience for distance. At close range it turns a scarce trigger pull into a very final answer.",
		"DAMAGE  5 x 8 / 15 x 8 HEAD\nCAPACITY  8\nCADENCE  0.82 SEC\nAMMO  12GA BUCKSHOT", NULL, NULL, NULL, 1.1f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "AWP", "models/weapons/world/w_awp.mdl",
		"A slow bolt, a narrow view and one ruinously powerful shot. Its rare ammunition belongs to hard targets and harder choices.",
		"DAMAGE  60 / 180 HEAD\nCAPACITY  5\nCADENCE  1.55 SEC\nAMMO  .308 WINCHESTER", NULL, NULL, NULL, 1.15f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "G3SG1", "models/weapons/world/w_g3sg1.mdl",
		"A scoped semi-automatic rifle with more authority than the M4A1. It trades automatic fire for calm, repeatable damage.",
		"DAMAGE  16 / 48 HEAD\nCAPACITY  20\nCADENCE  0.31 SEC\nAMMO  5.56 x 45MM", NULL, NULL, NULL, 1.15f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "SCOUT", "models/weapons/world/w_crossbow.mdl",
		"A five-bolt crossbow for quiet, deliberate work. The mechanism cycles quickly, but an empty magazine leaves no room for bluffing.",
		"DAMAGE  28 / 84 HEAD\nCAPACITY  5\nCADENCE  0.85 SEC\nAMMO  BOLT", NULL, NULL, NULL, 1.0f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "TESLA", "models/weapons/world/w_tesla.mdl",
		"A captured thunderclap shaped like a rifle. It fires one electrical discharge at a time and asks for batteries the world rarely gives up.",
		"DAMAGE  24 / 72 HEAD\nCAPACITY  6\nCADENCE  0.56 SEC\nAMMO  BATTERY", NULL, NULL, NULL, 1.1f, 0, 0, 1.00f, 0.0f, 0.0f },
	{ "M60", "models/weapons/world/w_m60.mdl",
		"A belt-fed ending for battles too large for restraint. Tremendous sustained fire comes with weight, appetite and very little subtlety.",
		"DAMAGE  12 / 36 HEAD\nCAPACITY  100\nCADENCE  0.09 SEC\nAMMO  5.56 x 45MM", NULL, NULL, NULL, 1.15f, 0, 0, 2.10f, -4.0f, -8.0f },
};

static const GuideEntry g_enemyGuide[] =
{
	{ "ZOMBIE", "models/characters/enemies/zombie.mdl",
		"A decrepit, reanimated corpse. It bumbles around aimlessly until it senses a living being.",
		"HEALTH  72\nATTACK  20 / 40\nPACE  SLOW\nTHREAT  COMMON", NULL, NULL, NULL, 1.0f, 1, 0, 0.60f, 2.0f, -24.0f },
	{ "FRESH ZOMBIE", "models/characters/enemies/zombie_fresh.mdl",
		"The infection affects the living just as readily as the dead. The resulting creature retains greater physical strength and some basic mental functions.",
		"HEALTH  85\nATTACK  20 / 40\nPACE  FAST\nTHREAT  COMMON", NULL, NULL, NULL, 1.0f, 0, 0, 0.60f, 0.0f, -26.0f },
	{ "ZOMBIE COP", "models/characters/allies/barney.mdl",
		"Some people's bodies are spared almost completely by the infection. Do not be fooled: they are no longer the people they once were.",
		"HEALTH  45\nWEAPON  BERETTA\nDROP  4 x 9MM\nTHREAT  RANGED", NULL, NULL, NULL, 1.0f, 0, 2, 0.55f, -6.0f, -26.0f },
	{ "HEAD CRAB", "models/characters/enemies/hungercrab.mdl",
		"A disembodied head crawling around on thin, spider-like legs. Rather disturbingly, it also talks.",
		"HEALTH  12\nBITE  10\nPACE  QUICK\nTHREAT  SWARM", NULL, NULL, NULL, 0.9f, 0, 0, 0.40f, 0.0f, -2.0f },
	{ "ZOMBIE FISH", "models/characters/enemies/fish.mdl",
		"A fish warped by the infection. It seems to feed on blood. Rockwell never had carnivorous fish, but now every lake is full of them.",
		"HEALTH  2\nHABITAT  WATER\nPACE  QUICK\nTHREAT  SWARM", NULL, NULL, NULL, 0.8f, 0, 0, 0.75f, 0.0f, 0.0f },
	{ "ZOMBIE RAT", "models/weapons/world/w_squeak.mdl",
		"A bloodied rat driven into a frenzy by the infection. It is volatile and dies on its own after a short time.",
		"HEALTH  2\nATTACK  BITE / BLAST\nPACE  FRANTIC\nTHREAT  VOLATILE", NULL, NULL, NULL, 0.85f, 0, 0, 0.70f, 0.0f, -6.0f },
	{ "BARNACLE", "models/barnacle.mdl",
		"It is hard to tell whether this creature is a plant or an animal. Regardless, its jaws can bite a human head off in mere moments.",
		"HEALTH  30\nATTACK  GRAB / BITE\nPACE  STATIONARY\nTHREAT  AMBUSH", NULL, NULL, NULL, 1.2f, 0, 0, 1.80f, 0.0f, -126.0f },
	{ "ZOMBIE SHARK", "models/characters/enemies/icky.mdl",
		"A massive marine creature warped by the infection into something unrecognizable. It is extremely fast and aggressive. Fighting it underwater is a death sentence.",
		"HEALTH  180\nBITE  25\nHABITAT  WATER\nTHREAT  HEAVY", NULL, NULL, NULL, 1.3f, 0, 0, 0.75f, 0.0f, -8.0f },
	{ "HOUND", "models/characters/enemies/houndeye_killfx.mdl",
		"Dogs affected by the infection remain loyal to their masters. For better or worse.",
		"HEALTH  28\nSONIC BLAST  15\nPACE  QUICK\nTHREAT  PACK", NULL, NULL, NULL, 0.95f, 0, 0, 0.60f, 0.0f, -20.0f },
	{ "BULLSQUID", "models/characters/enemies/bullsquid.mdl",
		"Some people think alligators live in the sewers. That is obviously not true. This is what lives in the sewers.",
		"HEALTH  70\nBITE  25\nTAIL  35\nSPIT  10", NULL, NULL, NULL, 1.1f, 0, 0, 0.70f, 0.0f, -28.0f },
	{ "SOLDIER", "models/characters/enemies/hgrunt.mdl",
		"A U.S. Army soldier unfortunate enough to be drafted in a time of zombie need. Some die and get reanimated.",
		"HEALTH  65\nATTACK  RIFLE / SHOTGUN\nDROP  12 RIFLE / 4 SHELLS\nTHREAT  TACTICAL", NULL, NULL, NULL, 1.0f, 0, 0, 3.00f, 0.0f, 88.0f },
	{ "ZORK", "models/characters/enemies/agrunt.mdl",
		"Dr. Franklin's magnum opus. An armored creature made of infected flesh and metal parts, brought to life with electricity. Its only weakness is its heart, which becomes exposed after the Zork endures enough damage.",
		"HEALTH  1760\nHEART DAMAGE  x10\nATTACK  PUNCH / HORNETS\nTHREAT  ARMOURED", NULL, NULL, NULL, 1.15f, 0, 0, 0.55f, 0.0f, -40.0f },
	{ "KELLY", "models/characters/enemies/islave.mdl",
		"Dr. Franklin's test subject, modified post-mortem to wield electricity. Their wails echo through the tunnels beneath Rockwood Asylum.",
		"HEALTH  45\nCLAW  10 / 25\nLIGHTNING  10\nTHREAT  RANGED", NULL, NULL, NULL, 1.0f, 0, 0, 0.55f, 0.0f, -24.0f },
	{ "THE HAND", "models/characters/enemies/thehand.mdl",
		"The infection does not seem to require an intact brain to reanimate a body.",
		"HEALTH  24\nATTACK  BITE\nPACE  QUICK\nTHREAT  AMBUSH", NULL, NULL, NULL, 0.85f, 0, 0, 0.55f, 0.0f, 0.0f },
	{ "ZOMBIE CHICKEN", "models/characters/enemies/chicken.mdl",
		"It is a zombified chicken. It would be hilarious under any other circumstances.",
		"HEALTH  12\nATTACK  LEAP / BITE\nPACE  QUICK\nTHREAT  SWARM", NULL, NULL, NULL, 0.9f, 0, 0, 0.65f, 0.0f, -12.0f },
	{ "ZOMBIE BULL", "models/characters/enemies/zombiebull.mdl",
		"A charging wall of flesh that was once a peaceful farm animal. Parts of it have rotted away, exposing bone and skull.",
		"HEALTH  240\nATTACK  BITE / CHARGE\nPACE  FAST\nTHREAT  HEAVY", NULL, NULL, NULL, 1.15f, 0, 0, 1.20f, 0.0f, -30.0f },
	{ "BABY KELLY", "models/characters/enemies/babykelly.mdl",
		"A small, reanimated skeleton. Who says you have to be alive to raise a family?",
		"HEALTH  45\nATTACK  CLAW / LIGHTNING\nPACE  QUICK\nTHREAT  RANGED", NULL, NULL, NULL, 0.95f, 0, 0, 0.40f, 0.0f, -18.0f },
	{ "MEGA SQUID", "models/characters/enemies/megasquid.mdl",
		"This thing could easily pass for an alien. Is it a fusion of multiple animals, or a completely new life-form created by the infection? In any case, it spits acid.",
		"HEALTH  650\nATTACK  SPIT / BITE\nRANGE  EXTREME\nTHREAT  BOSS", NULL, NULL, NULL, 1.35f, 0, 0, 0.90f, 0.0f, -102.0f },
	{ "CYBER FRANKLIN", "models/characters/bosses/franklin2.mdl",
		"Even death cannot undo a brilliant man like the late Dr. Franklin so easily, can it? He repairs himself with metal and sheer infection-induced madness.",
		"HEALTH  600\nATTACK  HEAVY GUN\nPACE  DELIBERATE\nTHREAT  BOSS", NULL, NULL, NULL, 1.15f, 0, 0, 0.60f, 0.0f, -38.0f },
	{ "CHESTER ROCKWOOD", "models/characters/bosses/boss.mdl",
		"The treacherous sheriff wages war on all living things if he is not stopped. He believes himself part of a new race. What kind of nonsense is that?",
		"HEALTH  700\nATTACK  AUTOCANNON\nPACE  AIRBORNE\nTHREAT  BOSS", NULL, NULL, NULL, 1.35f, 0, 0, 2.20f, 0.0f, 0.0f },
	{ "APACHE", "models/characters/vehicles/apache2.mdl",
		"The army has sent its full force to subdue the Rockwell zombie outbreak. They do not have time to pick and choose their targets.",
		"HEALTH  300 DEFAULT\nATTACK  CANNON / ROCKETS\nPACE  AIRBORNE\nTHREAT  VEHICLE", NULL, NULL, NULL, 1.4f, 0, 0, 2.45f, 0.0f, 24.0f },
};

class CMenuGuideInfo : public CMenuBaseItem
{
public:
	CMenuGuideInfo() : m_entry( NULL ), m_weapon( false ) { iFlags |= QMF_INACTIVE; }

	void SetEntry( const GuideEntry *entry, bool weapon )
	{
		m_entry = entry;
		m_weapon = weapon;
		if( entry && entry->abilityIcon )
			m_abilityIcon = entry->abilityIcon;
		else
			m_abilityIcon.Reset();
	}

	void VidInit() override
	{
		CMenuBaseItem::VidInit();
	}

	void Draw() override
	{
		if( !m_entry )
			return;

		SourceUIDrawPanel( m_scPos, m_scSize, 190 );

		const int padX = (int)(18 * uiStatic.scaleX);
		const int padY = (int)(16 * uiStatic.scaleY);
		const int small = (int)(uiSmallFontSize * uiStatic.scaleY);
		const int medium = (int)(uiMediumFontSize * uiStatic.scaleY);
		const int large = (int)(uiLargeFontSize * uiStatic.scaleY);
		const int x = m_scPos.x + padX;
		const int width = m_scSize.w - padX * 2;
		int y = m_scPos.y + padY;

		UI_DrawString( uiStatic.hBigFont, x, y, width, large, m_entry->name,
			uiColorWhite, large, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += large + (int)(10 * uiStatic.scaleY);
		UI_FillRect( x, y, width, Q_max( 1, (int)uiStatic.scaleY ),
			SourceUIColor( 255, 255, 255, 65 ) );
		y += (int)(14 * uiStatic.scaleY);

		UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "FIELD NOTES", SourceUIColor( 210, 210, 210 ), medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += medium + (int)(8 * uiStatic.scaleY);
		const int flavourHeight = (int)((m_weapon ? 100 : 155) * uiStatic.scaleY);
		UI_DrawString( uiStatic.hSmallFont, x, y, width, flavourHeight, m_entry->flavour,
			SourceUIColor( 235, 235, 235 ), small, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += flavourHeight + (int)(10 * uiStatic.scaleY);

		UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "STATISTICS", SourceUIColor( 210, 210, 210 ), medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += medium + (int)(6 * uiStatic.scaleY);
		UI_DrawString( uiStatic.hSmallFont, x, y, width, (int)(90 * uiStatic.scaleY), m_entry->stats,
			uiColorWhite, small, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );

		if( m_weapon && m_entry->abilityName )
		{
			y += (int)(100 * uiStatic.scaleY);
			UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "ABILITY", SourceUIColor( 210, 210, 210 ), medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
			y += medium + (int)(6 * uiStatic.scaleY);

			const int iconSize = (int)(72 * uiStatic.scaleY);
			if( m_abilityIcon.IsValid() )
				UI_DrawPic( x, y, iconSize, iconSize, uiColorWhite, m_abilityIcon, QM_DRAWTRANS );

			const int textX = x + iconSize + (int)(14 * uiStatic.scaleX);
			const int textWidth = width - iconSize - (int)(14 * uiStatic.scaleX);
			UI_DrawString( uiStatic.hBoldFont, textX, y, textWidth, medium, m_entry->abilityName,
				uiColorWhite, medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
			UI_DrawString( uiStatic.hSmallFont, textX, y + medium + (int)(4 * uiStatic.scaleY), textWidth,
				(int)(82 * uiStatic.scaleY), m_entry->abilityDescription, SourceUIColor( 235, 235, 235 ), small, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		}
	}

private:
	const GuideEntry *m_entry;
	bool m_weapon;
	CImage m_abilityIcon;
};

class CMenuGuideCard : public CMenuBaseItem
{
public:
	CMenuGuideCard() : m_entry( NULL ), m_index( -1 ), m_weapon( false ),
		m_unlocked( false ), m_new( false ), m_notification( SOURCE_UI_NOTIFICATION )
	{
		SetCharSize( QM_BOLDFONT );
		eFocusAnimation = QM_NOFOCUSANIMATION;
	}

	void SetEntry( const GuideEntry *entry, int index, bool weapon, bool unlocked )
	{
		m_entry = entry;
		m_index = index;
		m_weapon = weapon;
		m_unlocked = unlocked;
		m_new = unlocked && GuideProgress_IsNew( weapon, index );
		SetNameAndStatus( entry ? ( unlocked ? entry->name : "UNKNOWN" ) : "",
			unlocked ? "Open entry" : "Record locked" );
	}

	bool IsUnlocked() const { return m_unlocked; }

	bool KeyDown( int key ) override
	{
		if( m_unlocked && ( UI::Key::IsEnter( key ) ||
			( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) &&
				UI_CursorInRect( m_scPos, m_scSize ) ) ) )
		{
			_Event( QM_PRESSED );
			return true;
		}
		return false;
	}

	bool KeyUp( int key ) override
	{
		if( m_unlocked && ( UI::Key::IsEnter( key ) ||
			( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) &&
				UI_CursorInRect( m_scPos, m_scSize ) ) ) )
		{
			_Event( QM_RELEASED );
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			return true;
		}
		return false;
	}

	void Draw() override
	{
		if( !m_entry )
			return;

		const bool focused = FBitSet( iFlags, QMF_HASMOUSEFOCUS ) ||
			( FBitSet( iFlags, QMF_HASKEYBOARDFOCUS ) && Parent() &&
				FBitSet( Parent()->iFlags, QMF_HASKEYBOARDFOCUS ) );
		if( focused && m_new )
		{
			GuideProgress_MarkCardSeen( m_weapon, m_index );
			m_new = false;
		}
		const int bandHeight = Q_max( m_scChSize + 14,
			(int)(48 * uiStatic.scaleY) );
		Point bandPos( m_scPos.x, m_scPos.y + m_scSize.h - bandHeight );
		Size bandSize( m_scSize.w, bandHeight );
		UI_FillRect( bandPos, bandSize,
			SourceUIColor( focused ? 24 : 5, focused ? 24 : 5, focused ? 25 : 6, 245 ) );
		UI_DrawString( font, bandPos.x + (int)(12 * uiStatic.scaleX), bandPos.y,
			bandSize.w - (int)(24 * uiStatic.scaleX), bandSize.h,
			m_unlocked ? m_entry->name : "UNKNOWN",
			uiColorWhite, m_scChSize, QM_LEFT, ETF_FORCECOL | ETF_SHADOW );

		if( m_new && m_notification.IsValid() )
		{
			const int size = Q_max( 22, (int)( 28.0f * uiStatic.scaleY ) );
			UI_DrawPic( m_scPos.x + m_scSize.w - size - Q_max( 6, (int)( 8 * uiStatic.scaleX ) ),
				m_scPos.y + Q_max( 6, (int)( 8 * uiStatic.scaleY ) ), size, size,
				uiColorWhite, m_notification, QM_DRAWTRANS );
		}

		if( focused )
		{
			UI_FillRect( m_scPos, m_scSize, SourceUIColor( 255, 255, 255, 12 ) );
			UI_DrawRectangleExt( m_scPos, m_scSize, uiColorWhite,
				Q_max( 2, (int)(2 * uiStatic.scaleY) ) );
		}
		else
		{
			UI_DrawRectangleExt( m_scPos, m_scSize,
				SourceUIColor( 255, 255, 255, 80 ), Q_max( 1, (int)uiStatic.scaleY ) );
		}
	}

private:
	const GuideEntry *m_entry;
	int m_index;
	bool m_weapon;
	bool m_unlocked;
	bool m_new;
	CImage m_notification;
};

class CMenuGuideGallery : public CMenuItemsHolder
{
public:
	enum
	{
		CARD_COLUMNS = 4,
		CARD_ROWS = 2,
		CARDS_PER_PAGE = CARD_COLUMNS * CARD_ROWS
	};

	CMenuGuideGallery() : m_entries( NULL ), m_count( 0 ), m_weapon( false ),
		m_page( 0 ), m_selected( 0 )
	{
		bDrawStroke = false;
	}

	void Setup( const GuideEntry *entries, int count, bool weapon )
	{
		m_entries = entries;
		m_count = count;
		m_weapon = weapon;
		m_page = 0;
		m_selected = 0;
	}

	void Refresh()
	{
		for( int slot = 0; slot < CARDS_PER_PAGE; ++slot )
		{
			const int index = m_page * CARDS_PER_PAGE + slot;
			const bool visible = m_entries && index < m_count;
			m_views[slot].SetVisibility( false );
			m_cards[slot].SetVisibility( visible );
			if( !visible )
				continue;

			const GuideEntry &entry = m_entries[index];
			const bool unlocked = GuideProgress_IsUnlocked( m_weapon, index );
			m_views[slot].SetVisibility( unlocked );
			m_cards[slot].SetEntry( &entry, index, m_weapon, unlocked );
			if( unlocked )
			{
				m_views[slot].SetPreviewModel( entry.model, "idle", "stand",
					entry.framingScale * 1.15f, entry.body, entry.skin );
				m_views[slot].SetPreviewFraming( entry.previewScale,
					entry.previewHorizontal, entry.previewVertical );
			}
		}
	}

	void SetPage( int page )
	{
		const int newPage = bound( 0, page, Q_max( 0, PageCount() - 1 ) );
		if( newPage == m_page )
			return;
		m_page = newPage;
		Refresh();
		_Event( QM_PRESSED );
	}

	void PreviousPage() { SetPage( m_page - 1 ); }
	void NextPage() { SetPage( m_page + 1 ); }
	int Page() const { return m_page; }
	int PageCount() const { return Q_max( 1, ( m_count + CARDS_PER_PAGE - 1 ) / CARDS_PER_PAGE ); }
	int SelectedIndex() const { return m_selected; }
	bool CursorInside() const { return UI_CursorInRect( m_scPos, m_scSize ); }

	void ClearCardFocus()
	{
		for( int slot = 0; slot < CARDS_PER_PAGE; ++slot )
			ClearBits( m_cards[slot].iFlags, QMF_HASMOUSEFOCUS );
	}

	void ActivateFocused()
	{
		CMenuBaseItem *focused = ItemAtCursor();
		for( int slot = 0; slot < CARDS_PER_PAGE; ++slot )
		{
			if( focused != &m_cards[slot] )
				continue;
			const int index = m_page * CARDS_PER_PAGE + slot;
			if( index < m_count && m_cards[slot].IsUnlocked() )
			{
				m_selected = index;
				_Event( QM_CHANGED );
			}
			return;
		}
	}

	bool KeyDown( int key ) override
	{
		if( UI::Key::IsMouse( key ) && !CursorInside() )
		{
			ClearCardFocus();
			return false;
		}
		if( key == K_MWHEELUP || UI::Key::IsPageUp( key ) )
		{
			PreviousPage();
			PlayLocalSound( uiStatic.sounds[SND_MOVE] );
			return true;
		}
		if( key == K_MWHEELDOWN || UI::Key::IsPageDown( key ) )
		{
			NextPage();
			PlayLocalSound( uiStatic.sounds[SND_MOVE] );
			return true;
		}
		return CMenuItemsHolder::KeyDown( key );
	}

	bool KeyUp( int key ) override
	{
		if( UI::Key::IsMouse( key ) && !CursorInside() )
		{
			ClearCardFocus();
			// Let the holder discard any card armed by an earlier mouse-down.
			CMenuItemsHolder::KeyUp( key );
			return false;
		}
		return CMenuItemsHolder::KeyUp( key );
	}

private:
	void _Init() override
	{
		const int gap = 14;
		const int cardWidth = (1124 - gap * ( CARD_COLUMNS - 1 )) / CARD_COLUMNS;
		const int cardHeight = (530 - gap * ( CARD_ROWS - 1 )) / CARD_ROWS;
		for( int slot = 0; slot < CARDS_PER_PAGE; ++slot )
		{
			const int column = slot % CARD_COLUMNS;
			const int row = slot / CARD_COLUMNS;
			const int x = column * ( cardWidth + gap );
			const int y = row * ( cardHeight + gap );

			m_views[slot].SetRect( x + 6, y + 6, cardWidth - 12, cardHeight - 58 );
			m_views[slot].SetNameAndStatus( "", NULL );
			m_views[slot].eOverrideMode = CMenuPlayerModelView::PMV_SHOWMODEL;
			m_views[slot].eFocusAnimation = QM_NOFOCUSANIMATION;
			m_views[slot].bDrawAsPlayer = false;
			m_views[slot].backgroundColor = SourceUIColor( 3, 3, 4, 238 );
			m_views[slot].colorStroke = SourceUIColor( 255, 255, 255, 35 );
			m_views[slot].iFlags |= QMF_INACTIVE;
			m_views[slot].SetAutoRotate( true, 11.0f + slot * 0.7f );

			m_cards[slot].SetRect( x, y, cardWidth, cardHeight );
			m_cards[slot].onReleased = VoidCb( &CMenuGuideGallery::ActivateFocused );

			AddItem( m_views[slot] );
			AddItem( m_cards[slot] );
		}
	}

	const GuideEntry *m_entries;
	int m_count;
	bool m_weapon;
	int m_page;
	int m_selected;
	CMenuPlayerModelView m_views[CARDS_PER_PAGE];
	CMenuGuideCard m_cards[CARDS_PER_PAGE];
};

class CMenuGuide : public CSourceWindow
{
public:
	CMenuGuide( const char *name, bool weapon ) : CSourceWindow( name ),
		m_weapon( weapon ), m_detailMode( false ), m_walking( false ), m_selected( 0 )
	{
		m_pageText[0] = '\0';
	}

	void Show() override
	{
		CSourceWindow::Show();
		ShowGallery();
	}

	bool KeyDown( int key ) override
	{
		if( m_detailMode && UI::Key::IsEscape( key ) )
		{
			ShowGallery();
			PlayLocalSound( uiStatic.sounds[SND_OUT] );
			return true;
		}
		return CSourceWindow::KeyDown( key );
	}

	bool MouseMove( int x, int y ) override
	{
		if( !m_detailMode && !m_gallery.CursorInside() )
			m_gallery.ClearCardFocus();
		return CSourceWindow::MouseMove( x, y );
	}

private:
	bool UseSolidBlackInGameBackground() const override { return true; }

	void _Init() override
	{
		Configure( m_weapon ? "WEAPON GUIDE" : "BESTIARY", 1180, 700 );
		AddChrome();

		m_gallery.Setup( m_weapon ? g_weaponGuide : g_enemyGuide,
			m_weapon ? V_ARRAYSIZE( g_weaponGuide ) : V_ARRAYSIZE( g_enemyGuide ), m_weapon );
		m_gallery.SetRect( 28, 76, 1124, 530 );
		m_gallery.onChanged = VoidCb( &CMenuGuide::OpenSelectedEntry );
		m_gallery.onPressed = VoidCb( &CMenuGuide::UpdatePageControls );

		m_previous.SetNameAndStatus( "< PREVIOUS", "Previous page" );
		m_previous.SetRect( 28, 620, 165, 42 );
		m_previous.SetCompact( true );
		m_previous.onReleased = VoidCb( &CMenuGuide::PreviousPage );

		m_page.SetNameAndStatus( m_pageText, NULL );
		m_page.SetRect( 430, 620, 320, 42 );
		m_page.SetCharSize( QM_SMALLFONT );
		m_page.eTextAlignment = QM_CENTER;
		m_page.iFlags |= QMF_INACTIVE | QMF_DROPSHADOW;

		m_next.SetNameAndStatus( "NEXT >", "Next page" );
		m_next.SetRect( 987, 620, 165, 42 );
		m_next.SetCompact( true );
		m_next.onReleased = VoidCb( &CMenuGuide::NextPage );

		m_view.SetRect( 28, 82, 505, 510 );
		m_view.SetNameAndStatus( "", "Drag left or right to rotate the model" );
		m_view.eOverrideMode = CMenuPlayerModelView::PMV_SHOWMODEL;
		m_view.bDrawAsPlayer = false;
		m_view.backgroundColor = SourceUIColor( 4, 4, 5, 220 );
		m_view.colorStroke = SourceUIColor( 255, 255, 255, 70 );
		m_view.colorFocus = SourceUIColor( 255, 255, 255, 175 );
		m_view.SetAutoRotate( true, 18.0f );

		m_hint.SetNameAndStatus( "DRAG MODEL TO ROTATE", NULL );
		m_hint.SetRect( 28, 600, 505, 20 );
		m_hint.SetCharSize( QM_SMALLFONT );
		m_hint.eTextAlignment = QM_CENTER;
		m_hint.colorBase = SourceUIColor( 190, 190, 190 );
		m_hint.iFlags |= QMF_INACTIVE | QMF_DROPSHADOW;

		m_info.SetRect( 560, 82, 570, 510 );

		m_back.SetNameAndStatus( "< BACK TO GALLERY", "Return to all entries" );
		m_back.SetRect( 28, 630, 230, 38 );
		m_back.SetCompact( true );
		m_back.onReleased = VoidCb( &CMenuGuide::ShowGallery );

		m_standing.SetNameAndStatus( "STANDING", "Play the standing animation" );
		m_standing.SetRect( 755, 630, 170, 38 );
		m_standing.SetCompact( true );
		m_standing.onReleased = VoidCb( &CMenuGuide::ShowStanding );

		m_walkingButton.SetNameAndStatus( "WALKING", "Play the walking animation" );
		m_walkingButton.SetRect( 940, 630, 170, 38 );
		m_walkingButton.SetCompact( true );
		m_walkingButton.onReleased = VoidCb( &CMenuGuide::ShowWalking );

		AddItem( m_gallery );
		AddItem( m_previous );
		AddItem( m_page );
		AddItem( m_next );
		AddItem( m_view );
		AddItem( m_hint );
		AddItem( m_info );
		AddItem( m_back );
		AddItem( m_standing );
		AddItem( m_walkingButton );
	}

	void ShowGallery()
	{
		m_detailMode = false;
		m_gallery.SetVisibility( true );
		m_previous.SetVisibility( true );
		m_page.SetVisibility( true );
		m_next.SetVisibility( true );
		m_view.SetVisibility( false );
		m_hint.SetVisibility( false );
		m_info.SetVisibility( false );
		m_back.SetVisibility( false );
		m_standing.SetVisibility( false );
		m_walkingButton.SetVisibility( false );
		m_gallery.Refresh();
		UpdatePageControls();
	}

	void OpenSelectedEntry()
	{
		m_selected = m_gallery.SelectedIndex();
		m_detailMode = true;
		m_walking = false;
		m_gallery.SetVisibility( false );
		m_previous.SetVisibility( false );
		m_page.SetVisibility( false );
		m_next.SetVisibility( false );
		m_view.SetVisibility( true );
		m_hint.SetVisibility( true );
		m_info.SetVisibility( true );
		m_back.SetVisibility( true );
		m_standing.SetVisibility( !m_weapon );
		m_walkingButton.SetVisibility( !m_weapon );
		ApplyDetailSelection();
	}

	void ApplyDetailSelection()
	{
		int index = m_selected;
		const int count = m_weapon ? V_ARRAYSIZE( g_weaponGuide ) : V_ARRAYSIZE( g_enemyGuide );
		index = bound( 0, index, count - 1 );
		const GuideEntry &entry = m_weapon ? g_weaponGuide[index] : g_enemyGuide[index];

		m_view.SetPreviewModel( entry.model, m_walking ? "walk" : "idle",
			m_walking ? "run" : "stand", entry.framingScale, entry.body, entry.skin );
		m_view.SetPreviewFraming( entry.previewScale, entry.previewHorizontal, entry.previewVertical );
		m_info.SetEntry( &entry, m_weapon );
		m_standing.colorBase = m_walking ? SourceUIColor( 170, 170, 168 ) : uiColorWhite;
		m_walkingButton.colorBase = m_walking ? uiColorWhite : SourceUIColor( 170, 170, 168 );
	}

	void PreviousPage()
	{
		m_gallery.PreviousPage();
	}

	void NextPage()
	{
		m_gallery.NextPage();
	}

	void UpdatePageControls()
	{
		snprintf( m_pageText, sizeof( m_pageText ), "PAGE %d / %d  -  MOUSE WHEEL TO BROWSE",
			m_gallery.Page() + 1, m_gallery.PageCount() );
		m_previous.SetGrayed( m_gallery.Page() <= 0 );
		m_next.SetGrayed( m_gallery.Page() >= m_gallery.PageCount() - 1 );
	}

	void ShowStanding()
	{
		m_walking = false;
		ApplyDetailSelection();
	}

	void ShowWalking()
	{
		m_walking = true;
		ApplyDetailSelection();
	}

	bool m_weapon;
	bool m_detailMode;
	bool m_walking;
	int m_selected;
	char m_pageText[96];
	CMenuGuideGallery m_gallery;
	CSourceButton m_previous;
	CMenuAction m_page;
	CSourceButton m_next;
	CMenuPlayerModelView m_view;
	CMenuAction m_hint;
	CMenuGuideInfo m_info;
	CSourceButton m_back;
	CSourceButton m_standing;
	CSourceButton m_walkingButton;
};

class CMenuWeaponGuide : public CMenuGuide
{
public:
	CMenuWeaponGuide() : CMenuGuide( "CMenuWeaponGuide", true ) { }
};

class CMenuBestiary : public CMenuGuide
{
public:
	CMenuBestiary() : CMenuGuide( "CMenuBestiary", false ) { }
};

ADD_MENU( menu_weapon_guide, CMenuWeaponGuide, UI_WeaponGuide_Menu )
ADD_MENU( menu_bestiary, CMenuBestiary, UI_Bestiary_Menu )
