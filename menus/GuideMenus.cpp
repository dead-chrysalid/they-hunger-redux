/*
GuideMenus.cpp -- themed weapon guide and bestiary
*/

#include "Framework.h"
#include "Action.h"
#include "SpinControl.h"
#include "PlayerModelView.h"
#include "StringArrayModel.h"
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

static const char *g_weaponNames[V_ARRAYSIZE( g_weaponGuide )];
static const char *g_enemyNames[V_ARRAYSIZE( g_enemyGuide )];
static const char *g_animationNames[] = { "STANDING", "WALKING" };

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
		colorStroke.SetDefault( uiPromptBorderColor );
	}

	void Draw() override
	{
		if( !m_entry )
			return;

		UI_FillRect( m_scPos, m_scSize, PackAlpha( uiInputBgColor, 220 ) );
		UI_DrawRectangleExt( m_scPos, m_scSize, colorStroke, uiStatic.outlineWidth );

		const int padX = (int)(18 * uiStatic.scaleX);
		const int padY = (int)(16 * uiStatic.scaleY);
		const int small = (int)(uiSmallFontSize * uiStatic.scaleY);
		const int medium = (int)(uiMediumFontSize * uiStatic.scaleY);
		const int x = m_scPos.x + padX;
		const int width = m_scSize.w - padX * 2;
		int y = m_scPos.y + padY;

		UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "FIELD NOTES", uiColorHelp, medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += medium + (int)(8 * uiStatic.scaleY);
		const int flavourHeight = (int)((m_weapon ? 112 : 180) * uiStatic.scaleY);
		UI_DrawString( uiStatic.hDefaultFont, x, y, width, flavourHeight, m_entry->flavour,
			uiPromptTextColor, small, QM_TOPLEFT, ETF_SHADOW );
		y += flavourHeight + (int)(10 * uiStatic.scaleY);

		UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "STATISTICS", uiColorHelp, medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
		y += medium + (int)(6 * uiStatic.scaleY);
		UI_DrawString( uiStatic.hDefaultFont, x, y, width, (int)(90 * uiStatic.scaleY), m_entry->stats,
			uiInputTextColor, small, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );

		if( m_weapon && m_entry->abilityName )
		{
			y += (int)(100 * uiStatic.scaleY);
			UI_DrawString( uiStatic.hBoldFont, x, y, width, medium, "ABILITY", uiColorHelp, medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
			y += medium + (int)(6 * uiStatic.scaleY);

			const int iconSize = (int)(72 * uiStatic.scaleY);
			if( m_abilityIcon.IsValid() )
				UI_DrawPic( x, y, iconSize, iconSize, uiColorWhite, m_abilityIcon, QM_DRAWTRANS );

			const int textX = x + iconSize + (int)(14 * uiStatic.scaleX);
			const int textWidth = width - iconSize - (int)(14 * uiStatic.scaleX);
			UI_DrawString( uiStatic.hBoldFont, textX, y, textWidth, medium, m_entry->abilityName,
				uiInputTextColor, medium, QM_TOPLEFT, ETF_SHADOW | ETF_FORCECOL );
			UI_DrawString( uiStatic.hSmallFont, textX, y + medium + (int)(4 * uiStatic.scaleY), textWidth,
				(int)(82 * uiStatic.scaleY), m_entry->abilityDescription, uiPromptTextColor, small, QM_TOPLEFT, ETF_SHADOW );
		}
	}

private:
	const GuideEntry *m_entry;
	bool m_weapon;
	CImage m_abilityIcon;
};

class CMenuGuide : public CMenuFramework
{
public:
	CMenuGuide( const char *name, bool weapon ) : CMenuFramework( name ),
		m_weapon( weapon ),
		m_entryModel( weapon ? g_weaponNames : g_enemyNames,
			weapon ? V_ARRAYSIZE( g_weaponGuide ) : V_ARRAYSIZE( g_enemyGuide ) ),
		m_animationModel( g_animationNames, V_ARRAYSIZE( g_animationNames ) ) { }

	void Show() override
	{
		CMenuFramework::Show();
		ApplySelection();
	}

private:
	void _Init() override
	{
		for( size_t i = 0; i < V_ARRAYSIZE( g_weaponGuide ); ++i )
			g_weaponNames[i] = g_weaponGuide[i].name;
		for( size_t i = 0; i < V_ARRAYSIZE( g_enemyGuide ); ++i )
			g_enemyNames[i] = g_enemyGuide[i].name;

		m_title.SetNameAndStatus( m_weapon ? "WEAPON GUIDE" : "BESTIARY", NULL );
		m_title.SetRect( 70, 52, 880, 48 );
		m_title.SetCharSize( QM_BIGFONT );
		m_title.colorBase = uiInputTextColor;
		m_title.iFlags |= QMF_INACTIVE | QMF_DROPSHADOW;

		m_selector.SetNameAndStatus( m_weapon ? "WEAPON" : "ENEMY", "Use the arrows to browse entries" );
		m_selector.SetRect( 530, 125, 420, 34 );
		m_selector.Setup( &m_entryModel );
		m_selector.SetCurrentValue( 0.0f );
		m_selector.onChanged = VoidCb( &CMenuGuide::SelectionChanged );

		m_animation.SetNameAndStatus( "ANIMATION", "Choose the standing or walking model animation" );
		m_animation.SetRect( 530, 635, 300, 32 );
		m_animation.Setup( &m_animationModel );
		m_animation.SetCurrentValue( 0.0f );
		m_animation.onChanged = VoidCb( &CMenuGuide::SelectionChanged );
		m_animation.SetVisibility( !m_weapon );

		m_view.SetRect( 70, 150, 430, 440 );
		m_view.SetNameAndStatus( "", "Drag left or right to rotate the model" );
		m_view.eOverrideMode = CMenuPlayerModelView::PMV_SHOWMODEL;
		m_view.bDrawAsPlayer = false;
		m_view.SetAutoRotate( true, 18.0f );

		m_hint.SetNameAndStatus( "DRAG MODEL TO ROTATE", NULL );
		m_hint.SetRect( 70, 600, 430, 24 );
		m_hint.SetCharSize( QM_SMALLFONT );
		m_hint.eTextAlignment = QM_CENTER;
		m_hint.colorBase = uiColorHelp;
		m_hint.iFlags |= QMF_INACTIVE | QMF_DROPSHADOW;

		m_info.SetRect( 530, 180, 420, 430 );

		AddItem( background );
		AddItem( m_title );
		AddItem( m_selector );
		AddItem( m_view );
		AddItem( m_hint );
		AddItem( m_info );
		AddItem( m_animation );
		AddButton( "DONE", "Return to the previous menu", PC_DONE, VoidCb( &CMenuGuide::Hide ), QMF_NOTIFY )->SetCoord( 70, 660 );
	}

	void _VidInit() override { }

	void SelectionChanged()
	{
		ApplySelection();
	}

	void ApplySelection()
	{
		int index = (int)m_selector.GetCurrentValue();
		const int count = m_weapon ? V_ARRAYSIZE( g_weaponGuide ) : V_ARRAYSIZE( g_enemyGuide );
		index = bound( 0, index, count - 1 );
		const GuideEntry &entry = m_weapon ? g_weaponGuide[index] : g_enemyGuide[index];

		const bool walking = !m_weapon && (int)m_animation.GetCurrentValue() == 1;
		m_view.SetPreviewModel( entry.model, walking ? "walk" : "idle",
			walking ? "run" : "stand", entry.framingScale, entry.body, entry.skin );
		m_info.SetEntry( &entry, m_weapon );
	}

	bool m_weapon;
	CStringArrayModel m_entryModel;
	CStringArrayModel m_animationModel;
	CMenuAction m_title;
	CMenuSpinControl m_selector;
	CMenuSpinControl m_animation;
	CMenuPlayerModelView m_view;
	CMenuAction m_hint;
	CMenuGuideInfo m_info;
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
