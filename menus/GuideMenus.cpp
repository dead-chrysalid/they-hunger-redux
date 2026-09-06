/*
GuideMenus.cpp -- themed weapon guide and bestiary
*/

#include "SourceUI.h"
#include "Action.h"
#include "PlayerModelView.h"
#include "Image.h"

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
};

static const GuideEntry g_weaponGuide[] =
{
	{ "UMBRELLA", "models/weapons/world/w_umbrella.mdl",
		"A rain-day relic with a sharpened answer for anything that gets too close. Reliable, unremarkable and always ready. It cannot score headshots.",
		"DAMAGE  10\nHEAVY  15\nCADENCE  0.50 SEC\nHEADSHOTS  NO", NULL, NULL, NULL, 1.05f, 0, 0 },
	{ "VALVE BAT", "models/weapons/world/w_valvebat.mdl",
		"Heavy iron for stubborn doors, brittle walls and sturdier skulls. Slower than the umbrella, but few breakable things survive the argument.",
		"DAMAGE  14 / 42 HEAD\nHEAVY  21 / 63 HEAD\nCADENCE  0.65 SEC\nBREAKABLE DAMAGE  MASSIVE", NULL, NULL, NULL, 1.05f, 0, 0 },
	{ "KNIFE", "models/weapons/world/w_knife.mdl",
		"Fast, quiet and made for flesh rather than masonry. Zombies suffer badly under the blade. Patience and a turned back make it something worse.",
		"DAMAGE  8\nVS ZOMBIES  24\nCADENCE  0.28 SEC\nHEADSHOTS  NO",
		"STEALTH", "Become invisible to enemies while stamina drains at 100 per second. Attacking performs a guaranteed critical stab, spends all remaining stamina and ends stealth. A hit from behind deals five times damage.",
		"sprites/HUD/abilities/stealth_on.png", 1.0f, 0, 0 },
	{ "CHAINSAW", "models/weapons/world/w_chainsaw.mdl",
		"A fuel-fed panic button. Its teeth carve a wide path through anything in reach and leave no useful corpse behind. Noise is the least of its costs.",
		"DAMAGE  8 PER TICK\nOUTPUT  80 DPS\nCAPACITY  100\nAMMO  FUEL", NULL, NULL, NULL, 1.1f, 0, 0 },
	{ "BERETTA", "models/weapons/world/w_beretta.mdl",
		"The dependable all-rounder. Common ammunition, a forgiving magazine and enough precision to reward a steady hand.",
		"DAMAGE  7 / 21 HEAD\nCAPACITY  15\nCADENCE  0.22 SEC\nAMMO  9MM",
		"SILENCER", "Toggle the detachable silencer. Silenced shots deal 1.5 times head damage but only 0.7 times damage everywhere else.",
		"sprites/HUD/abilities/silencer_on.png", 1.0f, 0, 0 },
	{ "DEAGLE", "models/weapons/world/w_deagle.mdl",
		"Seven expensive conclusions in a very large frame. Ammunition is scarce; certainty is not.",
		"DAMAGE  20 / 60 HEAD\nCAPACITY  7\nCADENCE  0.42 SEC\nAMMO  .50 ACTION EXPRESS", NULL, NULL, NULL, 1.0f, 0, 0 },
	{ "UZI", "models/weapons/world/w_uzi.mdl",
		"A compact storm of nine-millimetre fire. It solves nearby crowds quickly and empties pockets even faster.",
		"DAMAGE  5 / 15 HEAD\nCAPACITY  30\nCADENCE  0.075 SEC\nAMMO  9MM", NULL, NULL, NULL, 1.0f, 0, 0 },
	{ "FIVE-SEVEN", "models/weapons/world/w_fiveseven.mdl",
		"A sharper handgun for the long night. It hits harder than the Beretta, but rewards deliberate shots when the silencer is absent.",
		"DAMAGE  9 / 27 HEAD\nCAPACITY  20\nCADENCE  0.24 SEC\nAMMO  5.7 x 28MM",
		"LASER SIGHT", "Toggle a projected laser dot for hip-fire aiming. The dot is a visual aid and does not alter weapon accuracy.",
		"sprites/HUD/abilities/laser_on.png", 1.0f, 0, 0 },
	{ "M4A1", "models/weapons/world/w_m4a1.mdl",
		"The standard rifle: controllable, adaptable and hungry enough to make every long burst a decision.",
		"DAMAGE  10 / 30 HEAD\nCAPACITY  30\nCADENCE  0.10 SEC\nAMMO  5.56 x 45MM",
		"SILENCER", "Toggle the detachable silencer. Silenced shots deal 1.5 times head damage but only 0.7 times damage everywhere else.",
		"sprites/HUD/abilities/silencer_on.png", 1.15f, 0, 0 },
	{ "MOSSBERG", "models/weapons/world/w_mossberg.mdl",
		"Eight shells, eight pellets apiece and no patience for distance. At close range it turns a scarce trigger pull into a very final answer.",
		"DAMAGE  5 x 8 / 15 x 8 HEAD\nCAPACITY  8\nCADENCE  0.82 SEC\nAMMO  12GA BUCKSHOT", NULL, NULL, NULL, 1.1f, 0, 0 },
	{ "AWP", "models/weapons/world/w_awp.mdl",
		"A slow bolt, a narrow view and one ruinously powerful shot. Its rare ammunition belongs to hard targets and harder choices.",
		"DAMAGE  60 / 180 HEAD\nCAPACITY  5\nCADENCE  1.55 SEC\nAMMO  .308 WINCHESTER", NULL, NULL, NULL, 1.15f, 0, 0 },
	{ "G3SG1", "models/weapons/world/w_g3sg1.mdl",
		"A scoped semi-automatic rifle with more authority than the M4A1. It trades automatic fire for calm, repeatable damage.",
		"DAMAGE  16 / 48 HEAD\nCAPACITY  20\nCADENCE  0.31 SEC\nAMMO  5.56 x 45MM", NULL, NULL, NULL, 1.15f, 0, 0 },
	{ "SCOUT", "models/weapons/world/w_crossbow.mdl",
		"A five-bolt crossbow for quiet, deliberate work. The mechanism cycles quickly, but an empty magazine leaves no room for bluffing.",
		"DAMAGE  28 / 84 HEAD\nCAPACITY  5\nCADENCE  0.85 SEC\nAMMO  BOLT", NULL, NULL, NULL, 1.0f, 0, 0 },
	{ "TESLA", "models/weapons/world/w_tesla.mdl",
		"A captured thunderclap shaped like a rifle. It fires one electrical discharge at a time and asks for batteries the world rarely gives up.",
		"DAMAGE  24 / 72 HEAD\nCAPACITY  6\nCADENCE  0.56 SEC\nAMMO  BATTERY", NULL, NULL, NULL, 1.1f, 0, 0 },
	{ "M60", "models/weapons/world/w_m60.mdl",
		"A belt-fed ending for battles too large for restraint. Tremendous sustained fire comes with weight, appetite and very little subtlety.",
		"DAMAGE  12 / 36 HEAD\nCAPACITY  100\nCADENCE  0.09 SEC\nAMMO  5.56 x 45MM", NULL, NULL, NULL, 1.15f, 0, 0 },
};

static const GuideEntry g_enemyGuide[] =
{
	{ "ZOMBIE", "models/characters/enemies/zombie.mdl",
		"The common dead are slow, durable and never alone for long. Their head is the shortest route through them; their claws punish anyone who mistakes slow for harmless.",
		"HEALTH  72\nATTACK  20 / 40\nPACE  SLOW\nTHREAT  COMMON", NULL, NULL, NULL, 1.0f, 1, 0 },
	{ "FRESH ZOMBIE", "models/characters/enemies/zombie_fresh.mdl",
		"Death has not had time to stiffen this one. Fresh zombies move faster and endure more punishment than the older dead, turning familiar corridors into short, ugly races.",
		"HEALTH  85\nATTACK  20 / 40\nPACE  FAST\nTHREAT  COMMON", NULL, NULL, NULL, 1.0f, 0, 0 },
	{ "ZOMBIE COP", "models/characters/allies/barney.mdl",
		"A uniform, a pistol and just enough memory to use both. These undead officers fight at range and may leave a few usable rounds behind.",
		"HEALTH  45\nWEAPON  BERETTA\nDROP  4 x 9MM\nTHREAT  RANGED", NULL, NULL, NULL, 1.0f, 0, 2 },
	{ "HEADCRAB", "models/characters/enemies/hungercrab.mdl",
		"Small enough to overlook and quick enough to make that fatal. It waits low, closes the distance in a leap and aims for the face.",
		"HEALTH  12\nBITE  10\nPACE  QUICK\nTHREAT  SWARM", NULL, NULL, NULL, 0.9f, 0, 0 },
	{ "LEECH", "models/characters/enemies/fish.mdl",
		"A hungry nuisance in dark water. One is almost nothing; a school turns every breath and every slow turn into borrowed time.",
		"HEALTH  2\nHABITAT  WATER\nPACE  QUICK\nTHREAT  SWARM", NULL, NULL, NULL, 0.8f, 0, 0 },
	{ "SNARK", "models/weapons/world/w_squeak.mdl",
		"A frantic living grenade that bites whatever it can reach before bursting. Distance is safety, provided it chooses someone else first.",
		"HEALTH  2\nATTACK  BITE / BLAST\nPACE  FRANTIC\nTHREAT  VOLATILE", NULL, NULL, NULL, 0.85f, 0, 0 },
	{ "BARNACLE", "models/barnacle.mdl",
		"The ceiling grows teeth. Its tongue is the real danger: once caught, the safest shot is usually the one taken before reaching the mouth.",
		"HEALTH  30\nATTACK  GRAB / BITE\nPACE  STATIONARY\nTHREAT  AMBUSH", NULL, NULL, NULL, 1.2f, 0, 0 },
	{ "ICHTHYOSAUR", "models/characters/enemies/icky.mdl",
		"Deep water belongs to it. The creature circles outside a clean firing line, then closes fast enough to turn an underwater detour into a hunt.",
		"HEALTH  180\nBITE  25\nHABITAT  WATER\nTHREAT  HEAVY", NULL, NULL, NULL, 1.3f, 0, 0 },
	{ "HOUNDEYE", "models/characters/enemies/houndeye_killfx.mdl",
		"Individually nervous, collectively lethal. A pack synchronises its sonic attacks, making clustered houndeyes more dangerous than their size suggests.",
		"HEALTH  28\nSONIC BLAST  15\nPACE  QUICK\nTHREAT  PACK", NULL, NULL, NULL, 0.95f, 0, 0 },
	{ "BULLSQUID", "models/characters/enemies/bullsquid.mdl",
		"Territorial muscle with an answer at every distance: corrosive spit across a room, teeth and tail when cornered.",
		"HEALTH  70\nBITE  25\nTAIL  35\nSPIT  10", NULL, NULL, NULL, 1.1f, 0, 0 },
	{ "SOLDIER", "models/characters/enemies/hgrunt.mdl",
		"Trained, armed and willing to use cover. Soldiers coordinate, throw grenades and turn open ground into a firing lane. Their weapons are often worth the risk.",
		"HEALTH  65\nATTACK  RIFLE / SHOTGUN\nDROP  12 RIFLE / 4 SHELLS\nTHREAT  TACTICAL", NULL, NULL, NULL, 1.0f, 0, 0 },
	{ "ZORK", "models/characters/enemies/agrunt.mdl",
		"A walking vault of meat and armour. Body shots merely force the creature into its exposed-heart phase. Once the chest opens, strikes to the heart deal ten times damage; trying to kill it through the shell is ruinously wasteful.",
		"HEALTH  1760\nHEART DAMAGE  x10\nATTACK  PUNCH / HORNETS\nTHREAT  ARMOURED", NULL, NULL, NULL, 1.15f, 0, 0 },
	{ "VORTIGAUNT", "models/characters/enemies/islave.mdl",
		"A prisoner that still commands lightning. Its charge is loud enough to respect, but close quarters exchange electricity for claws.",
		"HEALTH  45\nCLAW  10 / 25\nLIGHTNING  10\nTHREAT  RANGED", NULL, NULL, NULL, 1.0f, 0, 0 },
	{ "THE HAND", "models/characters/enemies/thehand.mdl",
		"A severed thing that never learned it was dead. It keeps low, moves quickly and makes cluttered floors dangerous.",
		"HEALTH  24\nATTACK  BITE\nPACE  QUICK\nTHREAT  AMBUSH", NULL, NULL, NULL, 0.85f, 0, 0 },
	{ "CHICKEN", "models/characters/enemies/chicken.mdl",
		"It looks ridiculous until it starts running. Chickens attack with the commitment of headcrabs and leave a cloud of feathers where confidence used to be.",
		"HEALTH  12\nATTACK  LEAP / BITE\nPACE  QUICK\nTHREAT  SWARM", NULL, NULL, NULL, 0.9f, 0, 0 },
	{ "ZOMBIE BULL", "models/characters/enemies/zombiebull.mdl",
		"Rot has made the bull meaner, not weaker. Its charge controls the room, and a clean impact can throw a victim clear across it.",
		"HEALTH  240\nATTACK  BITE / CHARGE\nPACE  FAST\nTHREAT  HEAVY", NULL, NULL, NULL, 1.15f, 0, 0 },
	{ "BABY KELLY", "models/characters/enemies/babykelly.mdl",
		"Small, quick and electrically gifted. Baby Kelly closes through gunfire and carries enough unnatural charge to punish hesitation.",
		"HEALTH  45\nATTACK  CLAW / LIGHTNING\nPACE  QUICK\nTHREAT  RANGED", NULL, NULL, NULL, 0.95f, 0, 0 },
	{ "MEGA SQUID", "models/characters/enemies/megasquid.mdl",
		"A grotesque answer to the ordinary bullsquid. It controls enormous spaces with long-range spit and backs that reach with boss-class endurance.",
		"HEALTH  650\nATTACK  SPIT / BITE\nRANGE  EXTREME\nTHREAT  BOSS", NULL, NULL, NULL, 1.35f, 0, 0 },
	{ "CYBER FRANKLIN", "models/characters/bosses/franklin2.mdl",
		"More weapon than man by the time you meet him. Franklin tracks relentlessly and pours sustained fire into any opening; hard cover is part of the fight, not scenery.",
		"HEALTH  600\nATTACK  HEAVY GUN\nPACE  DELIBERATE\nTHREAT  BOSS", NULL, NULL, NULL, 1.15f, 0, 0 },
	{ "THE BOSS", "models/characters/bosses/boss.mdl",
		"The last machine in the sky and the loudest. Its armour absorbs a campaign's worth of bad decisions while its gun turns exposed ground into a death sentence.",
		"HEALTH  700\nATTACK  AUTOCANNON\nPACE  AIRBORNE\nTHREAT  BOSS", NULL, NULL, NULL, 1.35f, 0, 0 },
	{ "APACHE", "models/characters/vehicles/apache2.mdl",
		"Armour, altitude and a weapon for every angle. The gunship must be fought on its terms: from cover, during openings, with ammunition worth spending.",
		"HEALTH  300 DEFAULT\nATTACK  CANNON / ROCKETS\nPACE  AIRBORNE\nTHREAT  VEHICLE", NULL, NULL, NULL, 1.4f, 0, 0 },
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
		UI_DrawString( uiStatic.hDefaultFont, x, y, width, flavourHeight, m_entry->flavour,
			SourceUIColor( 235, 235, 235 ), small, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += flavourHeight + (int)(10 * uiStatic.scaleY);

		UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "STATISTICS", SourceUIColor( 210, 210, 210 ), medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += medium + (int)(6 * uiStatic.scaleY);
		UI_DrawString( uiStatic.hDefaultFont, x, y, width, (int)(90 * uiStatic.scaleY), m_entry->stats,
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

struct GuideFraming
{
	float scale;
	float horizontal;
	float vertical;
};

static GuideFraming g_weaponFraming[V_ARRAYSIZE( g_weaponGuide )];
static GuideFraming g_enemyFraming[V_ARRAYSIZE( g_enemyGuide )];

static void InitializeGuideFraming()
{
	static bool initialized = false;
	if( initialized )
		return;

	for( size_t i = 0; i < V_ARRAYSIZE( g_weaponFraming ); ++i )
		g_weaponFraming[i].scale = 1.0f;
	for( size_t i = 0; i < V_ARRAYSIZE( g_enemyFraming ); ++i )
		g_enemyFraming[i].scale = 1.0f;
	initialized = true;
}

class CMenuGuideSlider : public CMenuBaseItem
{
public:
	CMenuGuideSlider() : m_minimum( 0.0f ), m_maximum( 1.0f ), m_step( 0.05f ),
		m_value( 0.0f ), m_precision( 2 ), m_dragging( false )
	{
		SetCharSize( QM_SMALLFONT );
		eFocusAnimation = QM_NOFOCUSANIMATION;
	}

	void Setup( float minimum, float maximum, float step, int precision )
	{
		m_minimum = minimum;
		m_maximum = maximum;
		m_step = step;
		m_precision = precision;
	}

	void SetValue( float value ) { m_value = bound( m_minimum, value, m_maximum ); }
	float GetValue() const { return m_value; }

	bool KeyDown( int key ) override
	{
		if( UI::Key::IsLeftArrow( key ) )
		{
			ChangeBy( -m_step );
			return true;
		}
		if( UI::Key::IsRightArrow( key ) )
		{
			ChangeBy( m_step );
			return true;
		}
		if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) &&
			UI_CursorInRect( m_scPos, m_scSize ) )
		{
			m_dragging = true;
			SetFromCursor();
			return true;
		}
		return false;
	}

	bool KeyUp( int key ) override
	{
		if( UI::Key::IsLeftMouse( key ) && m_dragging )
		{
			m_dragging = false;
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			return true;
		}
		return false;
	}

	bool MouseMove( int x, int y ) override
	{
		if( m_dragging )
			SetFromCursor();
		return true;
	}

	void Draw() override
	{
		char value[32];
		if( m_precision == 0 )
			snprintf( value, sizeof( value ), "%+.0f", m_value );
		else
			snprintf( value, sizeof( value ), "%.2f", m_value );

		UI_DrawString( font, m_scPos.x, m_scPos.y, m_scSize.w, m_scChSize, szName,
			SourceUIColor( 218, 218, 214 ), m_scChSize, QM_LEFT, ETF_FORCECOL );
		UI_DrawString( font, m_scPos.x, m_scPos.y, m_scSize.w, m_scChSize, value,
			uiColorWhite, m_scChSize, QM_RIGHT, ETF_FORCECOL );

		const int railY = m_scPos.y + m_scSize.h - Q_max( 7, (int)(8 * uiStatic.scaleY) );
		const int railH = Q_max( 2, (int)(2 * uiStatic.scaleY) );
		const float fraction = ( m_value - m_minimum ) / Q_max( 0.001f, m_maximum - m_minimum );
		UI_FillRect( m_scPos.x, railY, m_scSize.w, railH, SourceUIColor( 105, 105, 103 ) );
		UI_FillRect( m_scPos.x, railY, (int)(m_scSize.w * fraction), railH, uiColorWhite );
		UI_FillRect( m_scPos.x + (int)(m_scSize.w * fraction) - Q_max( 2, (int)(2 * uiStatic.scaleX) ),
			railY - Q_max( 5, (int)(5 * uiStatic.scaleY) ), Q_max( 4, (int)(4 * uiStatic.scaleX) ),
			railH + Q_max( 10, (int)(10 * uiStatic.scaleY) ), uiColorWhite );
	}

private:
	void ChangeBy( float amount )
	{
		SetValue( m_value + amount );
		_Event( QM_CHANGED );
		PlayLocalSound( uiStatic.sounds[SND_KEY] );
	}

	void SetFromCursor()
	{
		const float fraction = bound( 0.0f,
			(float)(uiStatic.cursorX - m_scPos.x) / Q_max( 1, m_scSize.w ), 1.0f );
		float value = m_minimum + ( m_maximum - m_minimum ) * fraction;
		if( m_step > 0.0f )
			value = floorf( ( value - m_minimum ) / m_step + 0.5f ) * m_step + m_minimum;
		SetValue( value );
		_Event( QM_CHANGED );
	}

	float m_minimum;
	float m_maximum;
	float m_step;
	float m_value;
	int m_precision;
	bool m_dragging;
};

class CMenuGuideCard : public CMenuBaseItem
{
public:
	CMenuGuideCard() : m_entry( NULL )
	{
		SetCharSize( QM_BOLDFONT );
		eFocusAnimation = QM_NOFOCUSANIMATION;
	}

	void SetEntry( const GuideEntry *entry )
	{
		m_entry = entry;
		SetNameAndStatus( entry ? entry->name : "", "Open entry" );
	}

	bool KeyDown( int key ) override
	{
		if( UI::Key::IsEnter( key ) ||
			( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) &&
				UI_CursorInRect( m_scPos, m_scSize ) ) )
		{
			_Event( QM_PRESSED );
			return true;
		}
		return false;
	}

	bool KeyUp( int key ) override
	{
		if( UI::Key::IsEnter( key ) ||
			( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) &&
				UI_CursorInRect( m_scPos, m_scSize ) ) )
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
		const int bandHeight = Q_max( m_scChSize + 14,
			(int)(48 * uiStatic.scaleY) );
		Point bandPos( m_scPos.x, m_scPos.y + m_scSize.h - bandHeight );
		Size bandSize( m_scSize.w, bandHeight );
		UI_FillRect( bandPos, bandSize,
			SourceUIColor( focused ? 24 : 5, focused ? 24 : 5, focused ? 25 : 6, 245 ) );
		UI_DrawString( font, bandPos.x + (int)(12 * uiStatic.scaleX), bandPos.y,
			bandSize.w - (int)(24 * uiStatic.scaleX), bandSize.h, m_entry->name,
			uiColorWhite, m_scChSize, QM_LEFT, ETF_FORCECOL | ETF_SHADOW );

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

	CMenuGuideGallery() : m_entries( NULL ), m_framing( NULL ), m_count( 0 ),
		m_page( 0 ), m_selected( 0 )
	{
		bDrawStroke = false;
	}

	void Setup( const GuideEntry *entries, GuideFraming *framing, int count )
	{
		m_entries = entries;
		m_framing = framing;
		m_count = count;
		m_page = 0;
		m_selected = 0;
	}

	void Refresh()
	{
		for( int slot = 0; slot < CARDS_PER_PAGE; ++slot )
		{
			const int index = m_page * CARDS_PER_PAGE + slot;
			const bool visible = m_entries && index < m_count;
			m_views[slot].SetVisibility( visible );
			m_cards[slot].SetVisibility( visible );
			if( !visible )
				continue;

			const GuideEntry &entry = m_entries[index];
			m_cards[slot].SetEntry( &entry );
			m_views[slot].SetPreviewModel( entry.model, "idle", "stand",
				entry.framingScale * 1.15f, entry.body, entry.skin );
			if( m_framing )
				m_views[slot].SetPreviewFraming( m_framing[index].scale,
					m_framing[index].horizontal, m_framing[index].vertical );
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
			if( index < m_count )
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
	GuideFraming *m_framing;
	int m_count;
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
		m_framingText[0] = '\0';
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
	void _Init() override
	{
		InitializeGuideFraming();
		Configure( m_weapon ? "WEAPON GUIDE" : "BESTIARY", 1180, 700 );
		AddChrome();

		m_gallery.Setup( m_weapon ? g_weaponGuide : g_enemyGuide,
			m_weapon ? g_weaponFraming : g_enemyFraming,
			m_weapon ? V_ARRAYSIZE( g_weaponGuide ) : V_ARRAYSIZE( g_enemyGuide ) );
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

		m_view.SetRect( 28, 82, 505, 420 );
		m_view.SetNameAndStatus( "", "Drag left or right to rotate the model" );
		m_view.eOverrideMode = CMenuPlayerModelView::PMV_SHOWMODEL;
		m_view.bDrawAsPlayer = false;
		m_view.backgroundColor = SourceUIColor( 4, 4, 5, 220 );
		m_view.colorStroke = SourceUIColor( 255, 255, 255, 70 );
		m_view.colorFocus = SourceUIColor( 255, 255, 255, 175 );
		m_view.SetAutoRotate( true, 18.0f );

		m_hint.SetNameAndStatus( "DRAG MODEL TO ROTATE", NULL );
		m_hint.SetRect( 28, 506, 505, 20 );
		m_hint.SetCharSize( QM_SMALLFONT );
		m_hint.eTextAlignment = QM_CENTER;
		m_hint.colorBase = SourceUIColor( 190, 190, 190 );
		m_hint.iFlags |= QMF_INACTIVE | QMF_DROPSHADOW;

		m_info.SetRect( 560, 82, 570, 510 );

		m_scale.SetNameAndStatus( "SCALE", "Temporary model-preview scale" );
		m_scale.SetRect( 28, 536, 155, 48 );
		m_scale.Setup( 0.25f, 3.0f, 0.05f, 2 );
		m_scale.onChanged = VoidCb( &CMenuGuide::ApplyFraming );

		m_horizontal.SetNameAndStatus( "HORIZONTAL", "Temporary horizontal model offset" );
		m_horizontal.SetRect( 203, 536, 155, 48 );
		m_horizontal.Setup( -128.0f, 128.0f, 2.0f, 0 );
		m_horizontal.onChanged = VoidCb( &CMenuGuide::ApplyFraming );

		m_vertical.SetNameAndStatus( "VERTICAL", "Temporary vertical model offset" );
		m_vertical.SetRect( 378, 536, 155, 48 );
		m_vertical.Setup( -128.0f, 128.0f, 2.0f, 0 );
		m_vertical.onChanged = VoidCb( &CMenuGuide::ApplyFraming );

		m_framingReadout.SetNameAndStatus( m_framingText, NULL );
		m_framingReadout.SetRect( 28, 590, 292, 28 );
		m_framingReadout.SetCharSize( QM_SMALLFONT );
		m_framingReadout.iFlags |= QMF_INACTIVE | QMF_DROPSHADOW;

		m_resetFraming.SetNameAndStatus( "RESET", "Reset this entry's temporary framing" );
		m_resetFraming.SetRect( 330, 590, 90, 28 );
		m_resetFraming.SetCompact( true );
		m_resetFraming.onReleased = VoidCb( &CMenuGuide::ResetFraming );

		m_printFraming.SetNameAndStatus( "DUMP ALL", "Print all temporary framing values to the console" );
		m_printFraming.SetRect( 440, 590, 93, 28 );
		m_printFraming.SetCompact( true );
		m_printFraming.onReleased = VoidCb( &CMenuGuide::PrintFraming );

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
		AddItem( m_scale );
		AddItem( m_horizontal );
		AddItem( m_vertical );
		AddItem( m_framingReadout );
		AddItem( m_resetFraming );
		AddItem( m_printFraming );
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
		m_scale.SetVisibility( false );
		m_horizontal.SetVisibility( false );
		m_vertical.SetVisibility( false );
		m_framingReadout.SetVisibility( false );
		m_resetFraming.SetVisibility( false );
		m_printFraming.SetVisibility( false );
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
		m_scale.SetVisibility( true );
		m_horizontal.SetVisibility( true );
		m_vertical.SetVisibility( true );
		m_framingReadout.SetVisibility( true );
		m_resetFraming.SetVisibility( true );
		m_printFraming.SetVisibility( true );
		m_back.SetVisibility( true );
		m_standing.SetVisibility( !m_weapon );
		m_walkingButton.SetVisibility( !m_weapon );
		const GuideFraming &framing = CurrentFraming();
		m_scale.SetValue( framing.scale );
		m_horizontal.SetValue( framing.horizontal );
		m_vertical.SetValue( framing.vertical );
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
		const GuideFraming &framing = CurrentFraming();
		m_view.SetPreviewFraming( framing.scale, framing.horizontal, framing.vertical );
		m_info.SetEntry( &entry, m_weapon );
		UpdateFramingReadout();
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

	GuideFraming &CurrentFraming()
	{
		return m_weapon ? g_weaponFraming[m_selected] : g_enemyFraming[m_selected];
	}

	void ApplyFraming()
	{
		GuideFraming &framing = CurrentFraming();
		framing.scale = m_scale.GetValue();
		framing.horizontal = m_horizontal.GetValue();
		framing.vertical = m_vertical.GetValue();
		m_view.SetPreviewFraming( framing.scale, framing.horizontal, framing.vertical );
		UpdateFramingReadout();
	}

	void ResetFraming()
	{
		m_scale.SetValue( 1.0f );
		m_horizontal.SetValue( 0.0f );
		m_vertical.SetValue( 0.0f );
		ApplyFraming();
	}

	void PrintFraming()
	{
		Con_Printf( "--- WEAPON GUIDE FRAMING ---\n" );
		for( size_t i = 0; i < V_ARRAYSIZE( g_weaponGuide ); ++i )
			Con_Printf( "%s: scale %.2f, horizontal %+.0f, vertical %+.0f\n",
				g_weaponGuide[i].name, g_weaponFraming[i].scale,
				g_weaponFraming[i].horizontal, g_weaponFraming[i].vertical );
		Con_Printf( "--- BESTIARY FRAMING ---\n" );
		for( size_t i = 0; i < V_ARRAYSIZE( g_enemyGuide ); ++i )
			Con_Printf( "%s: scale %.2f, horizontal %+.0f, vertical %+.0f\n",
				g_enemyGuide[i].name, g_enemyFraming[i].scale,
				g_enemyFraming[i].horizontal, g_enemyFraming[i].vertical );
	}

	void UpdateFramingReadout()
	{
		const GuideFraming &framing = CurrentFraming();
		snprintf( m_framingText, sizeof( m_framingText ), "TEMP  S %.2f   X %+.0f   Y %+.0f",
			framing.scale, framing.horizontal, framing.vertical );
	}

	bool m_weapon;
	bool m_detailMode;
	bool m_walking;
	int m_selected;
	char m_pageText[96];
	char m_framingText[96];
	CMenuGuideGallery m_gallery;
	CSourceButton m_previous;
	CMenuAction m_page;
	CSourceButton m_next;
	CMenuPlayerModelView m_view;
	CMenuAction m_hint;
	CMenuGuideInfo m_info;
	CMenuGuideSlider m_scale;
	CMenuGuideSlider m_horizontal;
	CMenuGuideSlider m_vertical;
	CMenuAction m_framingReadout;
	CSourceButton m_resetFraming;
	CSourceButton m_printFraming;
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
