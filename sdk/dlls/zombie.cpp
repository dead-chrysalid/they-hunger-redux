/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   This source code contains proprietary and confidential information of
*   Valve LLC and its suppliers.  Access to this code is restricted to
*   persons who have executed a written SDK license with Valve.  Any access,
*   use or distribution of this code by or to any unlicensed person is illegal.
*
****/
//=========================================================
// Zombie
//=========================================================

// UNDONE: Don't flinch every time you get hit

#include	"extdll.h"
#include	"util.h"
#include	"cbase.h"
#include "fire.h"
#include	"monsters.h"
#include	"schedule.h"
#include "studio.h"
#include "skel.h"
#include "animation.h"
#include "gamerules.h"
#include "zombie_cut_points.h"
#include "zombie_fresh_cut_points.h"
#include "barney_cut_points.h"
#include "zombie2_cut_points.h"
#include "zombie3_cut_points.h"
#include "nurse_cut_points.h"
#include "nursezombie_cut_points.h"
#include "islave_cut_points.h"
#include "hgrunt_cut_points.h"
#include "zgrunt_cut_points.h"
#include "dismemberment.h"
#include "player.h"
#include "weapons.h"
#include "game.h"
#include "../game_shared/dismemberment_policy.h"

static_assert(WEAPON_DEAGLE==3 && WEAPON_KNIFE==5 && WEAPON_SCOUT==6 && WEAPON_MOSSBERG==7 && WEAPON_VALVEBAT==18 && WEAPON_AWP==19 && WEAPON_M60==22 && WEAPON_CHAINSAW==24,"Dismemberment weapon IDs must match the roster");
static int g_damageWeapon=-1;
DismembermentDamageScope::DismembermentDamageScope(int weapon):m_previous(g_damageWeapon) {g_damageWeapon=weapon;}
DismembermentDamageScope::~DismembermentDamageScope() {g_damageWeapon=m_previous;}
BOOL DismembermentEnabled() {
    return SH_DismembermentEnabled(sv_dismemberment->value!=0,sv_ragdolls->value!=0,
        CVAR_GET_FLOAT("cl_ragdolls")!=0,g_pGameRules->IsMultiplayer()!=FALSE);
}
int DismembermentDamageWeapon(entvars_t *attacker) {
    if(g_damageWeapon>=0)return g_damageWeapon;
    CBaseEntity *entity=attacker?CBaseEntity::Instance(attacker):NULL;
    if(!entity || !entity->IsPlayer())return WEAPON_NONE;
    CBasePlayer *player=(CBasePlayer *)entity;
    return player->m_pActiveItem?player->m_pActiveItem->m_iId:WEAPON_NONE;
}
BOOL DismembermentDamageAllowed(entvars_t *attacker,int type) {
    return DismembermentEnabled() && (type & (DMG_BULLET|DMG_SLASH|DMG_CLUB)) && SH_DismembermentWeapon(DismembermentDamageWeapon(attacker));
}

static const char *COP_PILOT_MODEL="models/characters/enemies/dismemberment_cop_pilot.mdl";
static const char *ZOMBIE_PARTS_MODEL="models/characters/enemies/zombie_parts.mdl";
struct DismembermentFamily {
    const char *model,*bank;
    int count,firstPart,headlessMask;
    const Vector (*cuts)[5];
    int auxBlank, auxPart;
    int appearanceGroup;
};
static const DismembermentFamily g_partFamilies[]={
    {"models/characters/enemies/zombie.mdl","models/characters/enemies/zombie_parts.mdl",11,1,(1<<1)|(1<<3),g_zombieCut,-1,-1,0},
    {"models/characters/enemies/zombie_fresh.mdl","models/characters/enemies/zombie_fresh_parts.mdl",11,1,1<<1,g_freshCut,-1,-1,0},
    {"models/characters/allies/barney.mdl","models/characters/allies/barney_parts.mdl",1,2,0,g_copCut,3,2,0},
    {"models/characters/enemies/zombie2.mdl","models/characters/enemies/zombie2_parts.mdl",6,1,0,g_zombie2Cut,-1,-1,0},
    {"models/characters/enemies/zombie3.mdl","models/characters/enemies/zombie3_parts.mdl",5,1,0,g_zombie3Cut,-1,-1,0},
    {"models/characters/enemies/nurse.mdl","models/characters/enemies/nurse_parts.mdl",2,2,0,g_nurseCut,0,1,0},
    {"models/characters/enemies/nursezombie.mdl","models/characters/enemies/nursezombie_parts.mdl",2,1,0,g_nursezombieCut,-1,-1,0},
    {"models/characters/enemies/islave.mdl","models/characters/enemies/islave_parts.mdl",1,1,0,g_skeletonCut,-1,-1,0},
    {"models/characters/enemies/hgrunt.mdl","models/characters/enemies/hgrunt_parts.mdl",4,4,0,g_hgruntCut,-1,-1,1},
    {"models/characters/enemies/zgrunt.mdl","models/characters/enemies/zgrunt_parts.mdl",4,4,1,g_zgruntCut,-1,-1,1}
};
static const DismembermentFamily *PartsFamily(const entvars_t *pev) {
    if(!pev->model) return NULL;
    for(int i=0;i<ARRAYSIZE(g_partFamilies);++i) if(FStrEq(STRING(pev->model),g_partFamilies[i].model)) {
        studiohdr_t *h=(studiohdr_t *)GET_MODEL_PTR(ENT(pev));
        if(!h || h->numbodyparts!=g_partFamilies[i].firstPart+5) return NULL;
        mstudiobodyparts_t *parts=(mstudiobodyparts_t *)((byte *)h+h->bodypartindex);
        return FStrEq(parts[g_partFamilies[i].firstPart].name,"dm_head")?&g_partFamilies[i]:NULL;
    }
    return NULL;
}
// Modern models describe their own cuts (skel_part_t), nothing about them is listed here.
static const studiohdr_t *SkelWithParts(const entvars_t *pev) {
    const studiohdr_t *header=pev->model?(const studiohdr_t *)GET_MODEL_PTR(ENT(pev)):NULL;
    const skel_header_t *skel=Skel_FromStudio(header);
    return skel && skel->numparts>0?header:NULL;
}
static const skel_part_t *SkelPart(const studiohdr_t *header,int group) {
    const skel_header_t *skel=Skel_FromStudio(header);
    const skel_part_t *parts=SKEL_DATA(header,skel_part_t,skel->partindex);
    for(int i=0;i<skel->numparts;++i) if(parts[i].hitgroup==group) return &parts[i];
    return NULL;
}
BOOL DismembermentHasParts(const entvars_t *pev) {return SkelWithParts(pev)!=NULL || PartsFamily(pev)!=NULL;}
static BOOL HasZombieParts(const entvars_t *pev) {return DismembermentHasParts(pev);}
static const char *g_cutSounds[]={
    "debris/dismemberment/flesh1.wav","debris/dismemberment/flesh2.wav",
    "debris/dismemberment/flesh3.wav","debris/dismemberment/flesh5.wav",
    "debris/dismemberment/flesh6.wav","debris/dismemberment/flesh7.wav"
};
static void PrecacheCutSounds() {
    for(int i=0;i<ARRAYSIZE(g_cutSounds);++i) PRECACHE_SOUND(g_cutSounds[i]);
}
static void PlayCutSound(CBaseEntity *piece) {
    EMIT_SOUND(piece->edict(),CHAN_BODY,g_cutSounds[RANDOM_LONG(0,ARRAYSIZE(g_cutSounds)-1)],1.0f,0.35f);
}
void DismembermentPrecache(const char *model) {
    const size_t length=strlen(model);
    if(length>4 && !stricmp(model+length-4,".glb")) {
        // The model names its pieces itself, but cannot be read before it is loaded.
        char bank[128];snprintf(bank,sizeof(bank),"%.*s_parts.glb",(int)length-4,model);
        PRECACHE_MODEL((char *)STRING(ALLOC_STRING(bank)));
        PrecacheCutSounds();
        return;
    }
    for(int i=0;i<ARRAYSIZE(g_partFamilies);++i) if(FStrEq(model,g_partFamilies[i].model)) {
        PRECACHE_MODEL(g_partFamilies[i].bank);
        if(!FStrEq(model,"models/characters/enemies/islave.mdl")) PrecacheCutSounds();
        return;
    }
}
static const int g_partGroups[]={HITGROUP_HEAD,HITGROUP_LEFTARM,HITGROUP_RIGHTARM,HITGROUP_LEFTLEG,HITGROUP_RIGHTLEG};
static const char *g_partBones[]={"Bip01 Head","Bip01 L Arm1","Bip01 R Arm1","Bip01 L Leg","Bip01 R Leg"};
static const char *g_stumpBones[]={"Bip01 Neck","Bip01 L Arm","Bip01 R Arm","Bip01 L Leg","Bip01 R Leg"};
static int ZombiePartIndex(int group) { for(int i=0;i<5;++i) if(g_partGroups[i]==group) return i;return -1; }
static const char *COP_ARM_MODEL="models/characters/enemies/dismemberment_cop_left_arm.mdl";

//
// Spawn Flags
//
#define SF_ZOMBIE_FASTMODE	1024

#define ZOMBIE_WORD_LENGTH	(sizeof("zombie")-1)

//=========================================================
// Monster's Anim Events Go Here
//=========================================================
#define	ZOMBIE_AE_ATTACK_RIGHT		0x01
#define	ZOMBIE_AE_ATTACK_LEFT		0x02
#define	ZOMBIE_AE_ATTACK_BOTH		0x03

#define ZOMBIE_FLINCH_DELAY		2		// at most one flinch every n secs

class CZombie : public CBaseMonster
{
public:
	void Spawn();
	void Precache();
	void SetYawSpeed();
	int Classify();
	void HandleAnimEvent( MonsterEvent_t *pEvent );
	int IgnoreConditions();

	float m_flNextFlinch;

	void PainSound();
	void AlertSound();
	void IdleSound();
	void AttackSound();

	static const char *pAttackSounds[];
	static const char *pIdleSounds[];
	static const char *pAlertSounds[];
	static const char *pPainSounds[];
	static const char *pAttackHitSounds[];
	static const char *pAttackMissSounds[];

	string_t szCustomAttackSounds[2];
	string_t szCustomIdleSounds[4];
	string_t szCustomAlertSounds[3];
	string_t szCustomPainSounds[2];

	// No range attacks
	BOOL CheckRangeAttack1( float flDot, float flDist ) { return FALSE; }
	BOOL CheckRangeAttack2( float flDot, float flDist ) { return FALSE; }
	void TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType );
	int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
	void Killed( entvars_t *pevAttacker, int iGib );
	void DetachPilotArm( const Vector &direction );
    void DetachPart(int group,const Vector &direction);
    void InitializeParts();
    int Restore(CRestore &restore);
	BOOL m_fPilotTrace = FALSE;
	Vector m_vecPilotDirection;

	void RunAI();
};

LINK_ENTITY_TO_CLASS( monster_zombie, CZombie )

// Simple named actor for manual proof-of-concept testing on an ordinary map.
class CDismembermentCop : public CZombie
{
public:
    void Spawn() {
        pev->model=MAKE_STRING("models/characters/enemies/zombie.mdl"); pev->body=4;
        if(!pev->health) pev->health=20;
        CZombie::Spawn();
    }
    void Precache() {
        pev->model=MAKE_STRING("models/characters/enemies/zombie.mdl");
        CZombie::Precache();
    }
};
LINK_ENTITY_TO_CLASS( monster_dismemberment_cop, CDismembermentCop )

class CDismembermentZombie : public CZombie {
public:
    void Spawn() {pev->model=MAKE_STRING("models/characters/enemies/zombie.mdl");if(!pev->health) pev->health=20;CZombie::Spawn();}
};
LINK_ENTITY_TO_CLASS(monster_dismemberment_zombie,CDismembermentZombie)
class CDismembermentOther : public CZombie {
    const char *ModelName() {
        if(FClassnameIs(pev,"monster_dismemberment_zombie2")) return "models/characters/enemies/zombie2.mdl";
        if(FClassnameIs(pev,"monster_dismemberment_zombie3")) return "models/characters/enemies/zombie3.mdl";
        if(FClassnameIs(pev,"monster_dismemberment_nurse")) return "models/characters/enemies/nurse.mdl";
        return "models/characters/enemies/nursezombie.mdl";
    }
public:
    void Spawn() {pev->model=MAKE_STRING(ModelName());pev->health=20;CZombie::Spawn();}
    void Precache() {pev->model=MAKE_STRING(ModelName());CZombie::Precache();}
};
LINK_ENTITY_TO_CLASS(monster_dismemberment_zombie2,CDismembermentOther)
LINK_ENTITY_TO_CLASS(monster_dismemberment_zombie3,CDismembermentOther)
LINK_ENTITY_TO_CLASS(monster_dismemberment_nurse,CDismembermentOther)
LINK_ENTITY_TO_CLASS(monster_dismemberment_nursezombie,CDismembermentOther)

static BOOL IsPilotCop(const entvars_t *pev) {
    return pev->model && FStrEq(STRING(pev->model),COP_PILOT_MODEL);
}

// Keep pieces for this map's lifetime, bounded by oldest-first eviction.
static void LimitDetachedParts(CBaseEntity *newPiece) {
    const int limit=128;
    for(;;) {
        int count=0;CBaseEntity *oldest=NULL;
        const char *classes[]={"dismemberment_arm_prop","dismemberment_part_prop"};
        for(int kind=0;kind<2;++kind) {
            CBaseEntity *piece=NULL;
            while((piece=UTIL_FindEntityByClassname(piece,classes[kind]))!=NULL) {
                if(piece==newPiece || (piece->pev->flags & FL_KILLME)) continue;
                ++count;
                if(piece->pev->owner) continue; // Never evict a carried part.
                if(!oldest || piece->pev->fuser4<oldest->pev->fuser4 ||
                    (piece->pev->fuser4==oldest->pev->fuser4 && piece->entindex()<oldest->entindex())) oldest=piece;
            }
        }
        if(count<limit || !oldest) return;
        UTIL_Remove(oldest);
    }
}
class CDetachedCopArm : public CBaseEntity {
public:
    int ObjectCaps() { return CBaseEntity::ObjectCaps() | FCAP_DONT_SAVE; }
    void Spawn() {
        SET_MODEL(ENT(pev),COP_ARM_MODEL);
        pev->classname=MAKE_STRING("dismemberment_arm_prop");
        pev->solid=SOLID_NOT;pev->movetype=MOVETYPE_NONE;
        pev->deadflag=DEAD_DEAD;
        pev->iuser4=19781;pev->iuser3=1;pev->fuser4=gpGlobals->time;
        LimitDetachedParts(this);pev->nextthink=0;
    }
    void TraceAttack(entvars_t *,float damage,Vector direction,TraceResult *hit,int) {
        if(damage<=0) return;
        const Vector kick=direction.Normalize()*Q_min(180.0f,damage*8);
        char command[192];
        snprintf(command,sizeof(command),"ragdoll_impulse %d %g %g %g %g %g %g\n",
            entindex(),hit->vecEndPos.x,hit->vecEndPos.y,hit->vecEndPos.z,kick.x,kick.y,kick.z);
        SERVER_COMMAND(command);
    }
};

// Map an authored cut point/normal through its bone's actual pose. Corpse and
// prop bones come from local renderer physics rather than their old origins.
static BOOL PilotPointTransform(CBaseEntity *cop,const char *boneName,const Vector &point,const Vector &normal,
    Vector &position,Vector &angles,Vector &worldNormal) {
    studiohdr_t *h=(studiohdr_t *)GET_MODEL_PTR(cop->edict());
    if(!h || h->numbones<1 || h->numbones>MAXSTUDIOBONES) return FALSE;
    mstudiobone_t *bones=(mstudiobone_t *)((byte *)h+h->boneindex);
    float rest[MAXSTUDIOBONES][3][4]; int arm=-1;
    for(int i=0;i<h->numbones;++i) {
        const float *a=bones[i].value;
        const float sx=sin(a[3]),cx=cos(a[3]),sy=sin(a[4]),cy=cos(a[4]),sz=sin(a[5]),cz=cos(a[5]);
        float local[3][4]={{cz*cy,cz*sy*sx-sz*cx,cz*sy*cx+sz*sx,a[0]},
            {sz*cy,sz*sy*sx+cz*cx,sz*sy*cx-cz*sx,a[1]},{-sy,cy*sx,cy*cx,a[2]}};
        if(bones[i].parent>=i || bones[i].parent < -1) return FALSE;
        for(int r=0;r<3;++r) for(int c=0;c<4;++c) {
            rest[i][r][c]=local[r][c];
            if(bones[i].parent>=0) {
                rest[i][r][c]=c==3?rest[bones[i].parent][r][3]:0;
                for(int k=0;k<3;++k) rest[i][r][c]+=rest[bones[i].parent][r][k]*local[k][c];
            }
        }
        if(FStrEq(bones[i].name,boneName) ||
            (!strncmp(bones[i].name,"Bip",3) && !strncmp(boneName,"Bip",3) &&
             strlen(bones[i].name)>5 && strlen(boneName)>5 && FStrEq(bones[i].name+5,boneName+5))) arm=i;
    }
    if(arm<0) return FALSE;
    Vector liveOrigin,liveAngles,f,r,u;
    GET_BONE_POSITION(cop->edict(),arm,liveOrigin,liveAngles);
    UTIL_MakeVectorsPrivate(liveAngles,f,r,u);
    float world[3][3],rotation[3][3];
    for(int row=0;row<3;++row) { world[row][0]=f[row];world[row][1]=-r[row];world[row][2]=u[row]; }
    for(int row=0;row<3;++row) for(int c=0;c<3;++c) {
        rotation[row][c]=0;
        for(int k=0;k<3;++k) rotation[row][c]+=world[row][k]*rest[arm][c][k];
    }
    const Vector offset=point-Vector(rest[arm][0][3],rest[arm][1][3],rest[arm][2][3]);
    position=liveOrigin;
    worldNormal=g_vecZero;
    for(int row=0;row<3;++row) for(int k=0;k<3;++k) position[row]+=rotation[row][k]*offset[k];
    for(int row=0;row<3;++row) for(int k=0;k<3;++k) worldNormal[row]+=rotation[row][k]*normal[k];
    worldNormal=worldNormal.Normalize();
    const float degrees=180.0f/3.14159265358979323846f;
    const float horizontal=sqrt(rotation[0][0]*rotation[0][0]+rotation[1][0]*rotation[1][0]);
    angles.x=-atan2(-rotation[2][0],horizontal)*degrees;
    angles.y=atan2(rotation[1][0],rotation[0][0])*degrees;
    angles.z=atan2(rotation[2][1],rotation[2][2])*degrees;
    return TRUE;
}

// Short paired arterial pulses, attached to the actual corpse/prop pose.
// These temporary effects have no collision, damage or save-game lifetime.
class CStumpBleed : public CBaseEntity {
public:
    EHANDLE m_target;
    BOOL m_detached;
    string_t m_expectedModel;
    char m_bone[32];
    Vector m_point,m_normal;
    int m_pulse;
    int ObjectCaps() { return CBaseEntity::ObjectCaps() | FCAP_DONT_SAVE; }
    static void Start(CBaseEntity *target,BOOL detached,const char *bone=NULL,const Vector &point=g_vecZero,const Vector &normal=g_vecZero) {
        CStumpBleed *bleed=GetClassPtr((CStumpBleed *)NULL);
        bleed->pev->classname=MAKE_STRING("dismemberment_stump_bleed");
        bleed->m_target=target;bleed->m_detached=detached;bleed->m_pulse=0;
        bleed->m_expectedModel=target->pev->model;
        strncpy(bleed->m_bone,bone?bone:(detached?"Bip01 L Arm1":"Bip01 L Arm"),sizeof(bleed->m_bone)-1);bleed->m_bone[31]=0;
        bleed->m_point=bone?point:(detached?g_vecZero:Vector(7.520768f,-5.137817f,48.245164f));
        bleed->m_normal=bone?normal:(detached?Vector(-0.246f,-0.415f,0.876f).Normalize():Vector(1,0,0));
        bleed->pev->solid=SOLID_NOT;bleed->pev->movetype=MOVETYPE_NONE;
        bleed->SetThink(&CStumpBleed::Pulse);bleed->pev->nextthink=gpGlobals->time+0.08f;
    }
    void EXPORT Pulse() {
        CBaseEntity *target=m_target;
        if(!target || (target->pev->effects & EF_NODRAW) || m_pulse>=5 ||
            !target->pev->model || !FStrEq(STRING(target->pev->model),STRING(m_expectedModel))) {
            UTIL_Remove(this);return;
        }
        Vector position,angles,outward;
        if(PilotPointTransform(target,m_bone,m_point,m_normal,position,angles,outward)) {
            position=position+outward*0.4f+Vector(0,0,1);
            if(UTIL_PointContents(position)==CONTENTS_SOLID) {
                TraceResult floor;
                UTIL_TraceLine(position+Vector(0,0,8),position,ignore_monsters,NULL,&floor);
                if(!floor.fStartSolid && floor.flFraction<1 && floor.vecPlaneNormal.z>0.5f)
                    position=floor.vecEndPos+Vector(0,0,1);
            }
            if(UTIL_PointContents(position)!=CONTENTS_SOLID) {
                // Keep a little cut-direction bias, but fountain above a prone
                // corpse instead of sending the stream straight into its floor.
                const Vector jet=Vector(outward.x*0.65f,outward.y*0.65f,1.1f+Q_max(0.0f,outward.z)*0.25f).Normalize();
                // Same textured spray and gravity-driven drops as heavy hits.
                // The built-in sprite effect launches upward even on a prone body.
                static const int amount[]={65,50,40,25,15};
                UTIL_BloodDrips(position,jet,BLOOD_COLOR_RED,amount[m_pulse]);
            }
        }
        static const float interval[]={0.4f,0.55f,0.7f,0.9f,0.1f};
        pev->nextthink=gpGlobals->time+interval[m_pulse++];
    }
};

void CZombie::DetachPilotArm(const Vector &direction) {
    if(!IsPilotCop(pev) || pev->body!=0 || !DismembermentEnabled()) return;
    Vector position,angles,outward;
    if(!PilotPointTransform(this,"Bip01 L Arm1",Vector(8.322648f,-4.758066f,49.893234f),Vector(1,0,0),position,angles,outward)) return;
    CDetachedCopArm *arm=GetClassPtr((CDetachedCopArm *)NULL);
    arm->Spawn();
    UTIL_SetOrigin(arm->pev,position); arm->pev->angles=angles;
    // Launch metadata only; Bullet owns translation, rotation and world contact.
    arm->pev->vuser4=pev->velocity+direction.Normalize()*100+Vector(0,0,70);
    arm->pev->vuser3=Vector(RANDOM_FLOAT(-120,120),RANDOM_FLOAT(-120,120),RANDOM_FLOAT(-120,120));
    SetBodygroup(1,1);
    UTIL_BloodDrips(position,direction.Normalize(),m_bloodColor,80);
    PlayCutSound(arm);
    CStumpBleed::Start(this,FALSE);
    CStumpBleed::Start(arm,TRUE);
    if(m_fRagdoll) {
        char command[64];snprintf(command,sizeof(command),"ragdoll_remove_arm %d\n",entindex());SERVER_COMMAND(command);
    }
    ALERT(at_console,"Dismemberment cop %d: left arm detached (%s)\n",entindex(),m_fRagdoll?"corpse hit":"lethal hit");
}

class CDetachedZombiePart : public CBaseEntity {
public:
    int ObjectCaps() { return CBaseEntity::ObjectCaps() | FCAP_DONT_SAVE; }
    void Spawn() {
        SET_MODEL(ENT(pev),pev->model?STRING(pev->model):ZOMBIE_PARTS_MODEL);
        pev->classname=MAKE_STRING("dismemberment_part_prop");
        pev->solid=SOLID_NOT;pev->movetype=MOVETYPE_NONE;pev->deadflag=DEAD_DEAD;
        pev->iuser4=19781;pev->iuser3=1;pev->fuser4=gpGlobals->time;
        LimitDetachedParts(this);pev->nextthink=0;
    }
    void TraceAttack(entvars_t *,float damage,Vector direction,TraceResult *hit,int) {
        if(damage<=0) return;
        const Vector kick=direction.Normalize()*Q_min(180.0f,damage*8);
        char command[192];snprintf(command,sizeof(command),"ragdoll_impulse %d %g %g %g %g %g %g\n",entindex(),hit->vecEndPos.x,hit->vecEndPos.y,hit->vecEndPos.z,kick.x,kick.y,kick.z);SERVER_COMMAND(command);
    }
};

// Explicit use-ray handling keeps body parts out of interaction outlines.
extern int gmsgBodyCarry;
static void SendCarryState(CBasePlayer *player,BOOL held) {
    player->m_fBodyCarryMessageSent=held;
    MESSAGE_BEGIN(MSG_ONE,gmsgBodyCarry,NULL,player->pev);WRITE_BYTE(held?1:0);MESSAGE_END();
}
static BOOL PartPhysicsEnabled() {
    return sv_ragdolls->value!=0 && CVAR_GET_FLOAT("cl_ragdolls")!=0 && !g_pGameRules->IsMultiplayer();
}
static BOOL BodyPickupEligible(CBaseEntity *body) {
    if(body && body->pev->iuser4==19782 && !(body->pev->effects & EF_NODRAW) && body->pev->dmgtime>gpGlobals->time)return TRUE;
    if(!body || body->pev->deadflag==DEAD_NO)return FALSE;
    if(body->pev->iuser4==19781)return !body->pev->impulse; // set on props that turn into something else
    CBaseMonster *monster=body->MyMonsterPointer();
    if(!monster || !monster->m_fRagdoll)return FALSE;
    static const char *const smallBodies[]={"monster_headcrab","monster_babycrab","monster_th_chicken","einar_hand","monster_th_mosquito"};
    BOOL small=FALSE;
    for(int i=0;i<(int)ARRAYSIZE(smallBodies) && !small;++i)small=FClassnameIs(body->pev,smallBodies[i]);
    const BOOL skeleton=FStrEq(STRING(body->pev->model),"models/characters/enemies/islave.mdl");
    BOOL allMissing=DismembermentHasParts(body->pev);
    for(int i=0;i<5 && allMissing;++i)allMissing=DismembermentMissing(monster,g_partGroups[i]);
    return SH_BodyPickupEligible(TRUE,FALSE,small!=FALSE,skeleton!=FALSE,allMissing!=FALSE);
}
static float BodyPhysicsToken(CBaseEntity *body) {
    CBaseMonster *monster=body->MyMonsterPointer();
    return monster && monster->m_fRagdoll?monster->m_flRagdollTime:body->pev->fuser4;
}
// Track the renderer's actual moving pose, rather than the obsolete server origin.
// This entity has no solid hull and only lives briefly after an authorized throw.
class CThrownBodyHit : public CBaseEntity {
    EHANDLE m_body,m_thrower;
    Vector m_previous;
    float m_token,m_until;
public:
    int ObjectCaps() {return CBaseEntity::ObjectCaps() | FCAP_DONT_SAVE;}
    static void Start(CBaseEntity *body,CBasePlayer *thrower) {
        CBaseEntity *previous=NULL;
        while((previous=UTIL_FindEntityByClassname(previous,"thrown_body_hit"))!=NULL) {
            CThrownBodyHit *old=(CThrownBodyHit *)previous;
            if((CBaseEntity *)old->m_body==body)UTIL_Remove(old);
        }
        CThrownBodyHit *hit=GetClassPtr((CThrownBodyHit *)NULL);
        hit->pev->classname=MAKE_STRING("thrown_body_hit");
        hit->m_body=body;hit->m_thrower=thrower;hit->m_token=BodyPhysicsToken(body);
        Vector angles;GET_BONE_POSITION(body->edict(),0,hit->m_previous,angles);
        hit->m_until=gpGlobals->time+2.0f;
        hit->SetThink(&CThrownBodyHit::CheckHit);hit->pev->nextthink=gpGlobals->time+0.02f;
    }
    void CheckHit() {
        CBaseEntity *body=m_body,*thrower=m_thrower;
        if(!body || !thrower || body->pev->owner || BodyPhysicsToken(body)!=m_token ||
            gpGlobals->time>m_until || !PartPhysicsEnabled()) {UTIL_Remove(this);return;}
        Vector point,angles;GET_BONE_POSITION(body->edict(),0,point,angles);
        const Vector motion=point-m_previous;
        if(motion.Length()>1.5f && motion.Length()<128) {
            TraceResult trace;UTIL_TraceHull(m_previous,point,dont_ignore_monsters,head_hull,thrower->edict(),&trace);
            CBaseEntity *entity=CBaseEntity::Instance(trace.pHit);
            CBaseMonster *enemy=entity?entity->MyMonsterPointer():NULL;
            if(enemy && enemy->IsAlive() && enemy->IRelationship(thrower)>=R_DL) {
                DismembermentDamageScope noWeapon(WEAPON_NONE);
                enemy->TakeDamage(body->pev,thrower->pev,10,DMG_CLUB);
                UTIL_Remove(this);return;
            }
        }
        m_previous=point;pev->nextthink=gpGlobals->time+0.02f;
    }
};
static void ReleaseHeldPart(CBasePlayer *player,BOOL throwing) {
    CBaseEntity *part=player->m_hHeldBodyPart;
    if(part) {
        Vector forward,right,up;UTIL_MakeVectorsPrivate(player->pev->v_angle,forward,right,up);
        const Vector velocity=throwing?forward*500+Vector(0,0,70)+player->pev->velocity:g_vecZero;
        char command[192];snprintf(command,sizeof(command),"ragdoll_throw %d %.9g %g %g %g\n",part->entindex(),BodyPhysicsToken(part),velocity.x,velocity.y,velocity.z);
        SERVER_COMMAND(command);
        if(part->pev->iuser4==19782) {
            part->pev->euser1=NULL;
            if(throwing)part->pev->owner=player->edict(); // Credit the rethrower; keep the original fuse.
        } else part->pev->owner=NULL;
        if(throwing) {
            if(part->pev->iuser4!=19782)CThrownBodyHit::Start(part,player);
            player->m_fBodyPartAttackBlocked=TRUE;
        }
    }
    player->m_hHeldBodyPart=NULL;
    SendCarryState(player,FALSE);
}
BOOL DismembermentUsePart(CBasePlayer *player) {
    if(player->m_hHeldBodyPart) {ReleaseHeldPart(player,FALSE);return TRUE;}
    if(!PartPhysicsEnabled() || !player->IsAlive()) return FALSE;
    Vector forward,right,up;UTIL_MakeVectorsPrivate(player->pev->v_angle,forward,right,up);
    const Vector eye=player->EyePosition();CBaseEntity *part=NULL;
    // Floor props need standing-eye reach and some aim tolerance. All samples
    // start at the eye, so world geometry still blocks every pickup ray.
    for(int ring=0;ring<=2 && !part;++ring) for(int x=-ring;x<=ring && !part;++x) for(int y=-ring;y<=ring && !part;++y) {
        if(ring && abs(x)!=ring && abs(y)!=ring)continue;
        TraceResult trace;
        UTIL_TraceLine(eye,eye+forward*128+right*(x*8)+up*(y*8),dont_ignore_monsters,player->edict(),&trace);
        CBaseEntity *hit=CBaseEntity::Instance(trace.pHit);
        if(BodyPickupEligible(hit) && !(hit->pev->iuser4==19782?hit->pev->euser1:hit->pev->owner) && !(hit->pev->flags & FL_KILLME))part=hit;
    }
    if(!part)return FALSE;
    player->m_hHeldBodyPart=part;
    if(part->pev->iuser4==19782)part->pev->euser1=player->edict();else part->pev->owner=player->edict();
    SendCarryState(player,TRUE);
    DismembermentUpdateHeldPart(player);
    return TRUE;
}
void DismembermentThrowPart(CBasePlayer *player) {
    if(player->m_hHeldBodyPart) ReleaseHeldPart(player,PartPhysicsEnabled());
}
void DismembermentUpdateHeldPart(CBasePlayer *player) {
    CBaseEntity *part=player->m_hHeldBodyPart;
    if(!part) {if(player->m_fBodyCarryMessageSent)SendCarryState(player,FALSE);return;}
    if(!PartPhysicsEnabled() || !player->IsAlive() || player->IsObserver() ||
        (part->pev->flags & FL_KILLME) || !BodyPickupEligible(part)) {ReleaseHeldPart(player,FALSE);return;}
    Vector forward,right,up;UTIL_MakeVectorsPrivate(player->pev->v_angle,forward,right,up);
    const Vector eye=player->EyePosition(),wanted=eye+forward*64;
    TraceResult wall;UTIL_TraceLine(eye,wanted,ignore_monsters,player->edict(),&wall);
    const Vector target=wall.flFraction<1?wall.vecEndPos-forward*6:wanted;
    char command[192];snprintf(command,sizeof(command),"ragdoll_hold %d %.9g %g %g %g\n",part->entindex(),BodyPhysicsToken(part),target.x,target.y,target.z);
    SERVER_COMMAND(command);
}
void DismembermentInitialize(CBaseAnimating *actor) {
    const DismembermentFamily *family=PartsFamily(actor->pev);
    if(!family) return;
    // Legacy raw appearance/gun values have no new anatomical selectors yet.
    studiohdr_t *header=(studiohdr_t *)GET_MODEL_PTR(actor->edict());
    const mstudiobodyparts_t *parts=(const mstudiobodyparts_t *)((byte *)header+header->bodypartindex);
    const int prefix=parts[family->firstPart].base;
    if(actor->pev->body>=prefix) return;
    const int variant=Q_max(0,actor->GetBodygroup(family->appearanceGroup));
    for(int part=0;part<5;++part) actor->SetBodygroup(family->firstPart+part,variant*2+(part==0 && (family->headlessMask & (1<<variant))!=0));
}
BOOL DismembermentMissing(CBaseAnimating *actor,int group) {
    if(const studiohdr_t *modern=SkelWithParts(actor->pev)) {
        const skel_part_t *cut=SkelPart(modern,group);
        return cut && actor->GetBodygroup(cut->bodypart)%2;
    }
    const DismembermentFamily *family=PartsFamily(actor->pev);const int part=ZombiePartIndex(group);
    return family && part>=0 && actor->GetBodygroup(family->firstPart+part)%2;
}
void CZombie::InitializeParts() {DismembermentInitialize(this);}

int CZombie::Restore(CRestore &restore) {
    const int result=CBaseMonster::Restore(restore);
    if(result) InitializeParts();
    m_fPilotTrace=FALSE;return result;
}
// heads only come off in explosions (and skeleton breakup); bullets and melee leave them on
BOOL g_dismemberHeadAllowed=FALSE;
// One cut through one actor, whichever format describes it.
struct PartCut {
    int bodypart,value;         // group to switch, and to what
    const char *bone,*stumpBone;
    Vector point,normal;        // bind pose, normal out of the stump
    const char *bank;
    int bankBody;
    BOOL bodyOnly;              // bank has one group for each piece
};
static BOOL FindCut(CBaseMonster *actor,int group,PartCut &cut) {
    if(const studiohdr_t *header=SkelWithParts(actor->pev)) {
        const skel_part_t *part=SkelPart(header,group);
        if(!part) return FALSE;
        const mstudiobone_t *bones=SKEL_DATA(header,mstudiobone_t,header->boneindex);
        cut.bodypart=part->bodypart;cut.value=1;
        cut.bone=bones[part->bone].name;cut.stumpBone=bones[part->stumpbone].name;
        cut.point=Vector(part->point[0],part->point[1],part->point[2]);
        cut.normal=Vector(part->normal[0],part->normal[1],part->normal[2]);
        cut.bank=Skel_FromStudio(header)->partsmodel;
        // dm_left_arm on the body is part_left_arm in the bank, [blank, piece]
        cut.bankBody=(int)(part-SKEL_DATA(header,skel_part_t,Skel_FromStudio(header)->partindex));
        cut.bodyOnly=TRUE;
        return TRUE;
    }
    const DismembermentFamily *family=PartsFamily(actor->pev);const int part=ZombiePartIndex(group);
    if(part<0 || !family) return FALSE;
    const int variant=actor->GetBodygroup(family->appearanceGroup);
    if(variant<0 || variant>=family->count) return FALSE;
    cut.bodypart=family->firstPart+part;cut.value=variant*2+1;
    cut.bone=g_partBones[part];cut.stumpBone=g_stumpBones[part];
    cut.point=family->cuts[variant][part];
    cut.normal=part==0?Vector(0,0,1):(part<3?Vector(part==1?1:-1,0,0):Vector(0,0,-1));
    cut.bank=family->bank;
    cut.bankBody=variant+1;for(int i=0;i<part;++i) cut.bankBody*=family->count+1;
    cut.bodyOnly=FALSE;
    return TRUE;
}
static CDetachedZombiePart *SpawnPiece(const char *model,const Vector &position,const Vector &angles,const Vector &velocity) {
    CDetachedZombiePart *piece=GetClassPtr((CDetachedZombiePart *)NULL);
    piece->pev->model=ALLOC_STRING(model);PRECACHE_MODEL((char *)STRING(piece->pev->model));piece->Spawn();
    UTIL_SetOrigin(piece->pev,position);piece->pev->angles=angles;
    piece->pev->vuser4=velocity;
    piece->pev->vuser3=Vector(RANDOM_FLOAT(-120,120),RANDOM_FLOAT(-120,120),RANDOM_FLOAT(-120,120));
    return piece;
}
BOOL DismembermentDetach(CBaseMonster *actor,int group,const Vector &direction) {
    PartCut cut;
    if(!DismembermentEnabled() || DismembermentMissing(actor,group) || !FindCut(actor,group,cut)) return FALSE;
    if(group==HITGROUP_HEAD && !g_dismemberHeadAllowed) return FALSE;
    Vector position,angles,outward;
    if(!PilotPointTransform(actor,cut.bone,cut.point,cut.normal,position,angles,outward)) return FALSE;
    CDetachedZombiePart *piece=SpawnPiece(cut.bank,position,angles,actor->pev->velocity+direction.Normalize()*100+Vector(0,0,70));
    if(cut.bodyOnly) ::SetBodygroup(GET_MODEL_PTR(piece->edict()),piece->pev,cut.bankBody,1);
    else piece->pev->body=cut.bankBody;
    piece->pev->skin=actor->pev->skin;
    Fire_CopyScorch(actor,piece);
    actor->SetBodygroup(cut.bodypart,cut.value);
    // Hide Barney's right-hand gun group or the nurse's left-hand needle.
    const DismembermentFamily *family=PartsFamily(actor->pev);
    if(family && family->auxBlank>=0 && ZombiePartIndex(group)==family->auxPart) actor->SetBodygroup(1,family->auxBlank);
    UTIL_BloodDrips(position,direction.Normalize(),actor->m_bloodColor,80);
    if(actor->m_bloodColor!=DONT_BLEED) {
        PlayCutSound(piece);
        CStumpBleed::Start(actor,FALSE,cut.stumpBone,cut.point,cut.normal);
        CStumpBleed::Start(piece,TRUE,"dismemberment_root",g_vecZero,-cut.normal);
    }
    if(actor->m_fRagdoll) { char command[80];snprintf(command,sizeof(command),"ragdoll_remove_part %d %d\n",actor->entindex(),group);SERVER_COMMAND(command); }
    ALERT(at_console,"Dismemberment %d: group %d detached (%s)\n",actor->entindex(),group,actor->m_fRagdoll?"corpse hit":"lethal hit");
    return TRUE;
}
CBaseEntity *DismembermentDropProp(CBaseMonster *actor,const char *model,const char *joint) {
    const studiohdr_t *header=(const studiohdr_t *)GET_MODEL_PTR(actor->edict());
    if(!header || !PartPhysicsEnabled()) return NULL;
    // The prop is modelled around the joint, so its bind position is the point to follow.
    Vector position,angles,outward,rest=g_vecZero;
    const skel_header_t *skel=Skel_FromStudio(header);
    const mstudioboneinfo_t *info=(const mstudioboneinfo_t *)((const byte *)header+header->boneindex+header->numbones*sizeof(mstudiobone_t));
    const mstudiobone_t *bones=SKEL_DATA(header,mstudiobone_t,header->boneindex);
    if(!skel) return NULL;
    for(int i=0;i<header->numbones;++i) if(FStrEq(bones[i].name,joint)) {
        // inverse of the rigid poseToBone
        for(int k=0;k<3;++k) for(int row=0;row<3;++row) rest[k]-=info[i].poseToBone[row][k]*info[i].poseToBone[row][3];
    }
    if(!PilotPointTransform(actor,joint,rest,Vector(0,0,1),position,angles,outward)) return NULL;
    return SpawnPiece(model,position,angles,actor->pev->velocity*0.5f+Vector(RANDOM_FLOAT(-30,30),RANDOM_FLOAT(-30,30),40));
}
BOOL DismembermentPropPose(CBaseEntity *prop,Vector &position,Vector &angles) {
    Vector outward;
    return PilotPointTransform(prop,"dismemberment_root",g_vecZero,Vector(0,0,1),position,angles,outward);
}
void CZombie::DetachPart(int group,const Vector &direction) {DismembermentDetach(this,group,direction);}
BOOL g_fSuppressDismembermentKill = FALSE;
void DismembermentKill(CBaseMonster *actor,entvars_t *attacker,int group,const Vector &direction,bool blast) {
    if(g_fSuppressDismembermentKill) return;
    const int weapon=DismembermentDamageWeapon(attacker);
    PartCut cut;
    int available=0;for(int i=0;i<5;++i)if(!DismembermentMissing(actor,g_partGroups[i]) && FindCut(actor,g_partGroups[i],cut))++available;
    const int count=SH_DismembermentKillParts(DismembermentEnabled()!=FALSE,weapon,available,blast);
    if(!count)return;
    const BOOL headWas=g_dismemberHeadAllowed;
    g_dismemberHeadAllowed=blast?TRUE:FALSE;
    int detached=DismembermentDetach(actor,group,direction)?1:0;
    if(!detached && SH_DismembermentTorsoArm(weapon,group,blast)) {
        const int first=RANDOM_LONG(0,1);
        for(int i=0;i<2 && !detached;++i)
            if(DismembermentDetach(actor,(first^i)?HITGROUP_RIGHTARM:HITGROUP_LEFTARM,direction))detached=1;
    }
    if(blast || weapon==WEAPON_CHAINSAW) {
        // Prefer the struck part, then guarantee at least three available pieces.
        int choices[5]={0,1,2,3,4};
        for(int i=4;i>0;--i) {int j=RANDOM_LONG(0,i);int swap=choices[i];choices[i]=choices[j];choices[j]=swap;}
        for(int i=0;i<5 && detached<count;++i)if(DismembermentDetach(actor,g_partGroups[choices[i]],direction))++detached;
    }
    g_dismemberHeadAllowed=headWas;
}

class CFreshZombie : public CZombie
{
public:
	void Spawn();
	void SetActivity( Activity NewActivity );
};

LINK_ENTITY_TO_CLASS( monster_zombie_fresh, CFreshZombie )
class CDismembermentFresh : public CFreshZombie {
public:
    void Spawn() {pev->health=20;pev->model=MAKE_STRING("models/characters/enemies/zombie_fresh.mdl");CFreshZombie::Spawn();}
    void Precache() {pev->model=MAKE_STRING("models/characters/enemies/zombie_fresh.mdl");CZombie::Precache();}
};
LINK_ENTITY_TO_CLASS(monster_dismemberment_fresh,CDismembermentFresh)


const char *CZombie::pAttackHitSounds[] =
{
	"zombie/claw_strike1.wav",
	"zombie/claw_strike2.wav",
	"zombie/claw_strike3.wav",
};

const char *CZombie::pAttackMissSounds[] =
{
	"zombie/claw_miss1.wav",
	"zombie/claw_miss2.wav",
};

const char *CZombie::pAttackSounds[] =
{
	"zombie/zo_attack1.wav",
	"zombie/zo_attack2.wav",
};

const char *CZombie::pIdleSounds[] =
{
	"zombie/zo_idle1.wav",
	"zombie/zo_idle2.wav",
	"zombie/zo_idle3.wav",
	"zombie/zo_idle4.wav",
};

const char *CZombie::pAlertSounds[] =
{
	"zombie/zo_alert10.wav",
	"zombie/zo_alert20.wav",
	"zombie/zo_alert30.wav",
};

const char *CZombie::pPainSounds[] =
{
	"zombie/zo_pain1.wav",
	"zombie/zo_pain2.wav",
};

//=========================================================
// Classify - indicates this monster's place in the 
// relationship table.
//=========================================================
int CZombie::Classify( void )
{
	return	CLASS_ALIEN_MONSTER;
}

//=========================================================
// SetYawSpeed - allows each sequence to have a different
// turn rate associated with it.
//=========================================================
void CZombie::SetYawSpeed( void )
{
	int ys;

	ys = 120;
#if 0
	switch ( m_Activity )
	{
	}
#endif
	pev->yaw_speed = ys;
}

int CZombie::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	// Take 30% damage from bullets
	if( bitsDamageType == DMG_BULLET )
	{
		Vector vecDir = pev->origin - ( pevInflictor->absmin + pevInflictor->absmax ) * 0.5f;
		vecDir = vecDir.Normalize();
		float flForce = DamageForce( flDamage );
		pev->velocity = pev->velocity + vecDir * flForce;
		flDamage *= 0.3f;
	}

	// HACK HACK -- until we fix this.
	if( IsAlive() )
		PainSound();
    m_fPilotTrace=m_fPilotTrace && DismembermentDamageAllowed(pevAttacker,bitsDamageType);
    const int result=CBaseMonster::TakeDamage( pevInflictor, pevAttacker, flDamage, bitsDamageType );
    m_fPilotTrace=FALSE;
    return result;
}

static BOOL ZombieIsHeadless( const entvars_t *pev )
{
	if( !pev->model )
		return FALSE;

    if(HasZombieParts(pev)) {
        studiohdr_t *h=(studiohdr_t *)GET_MODEL_PTR(ENT(pev));
        mstudiobodyparts_t *parts=(mstudiobodyparts_t *)((byte *)h+h->bodypartindex);
        const int head=PartsFamily(pev)->firstPart;
        return ((pev->body/parts[head].base)%parts[head].nummodels)%2;
    }
    const char *modelName = STRING( pev->model );
    if( FStrEq( modelName, "models/characters/enemies/nursezombie_headless.mdl" ) )
        return TRUE;
    if( FStrEq( modelName, "models/characters/enemies/zombie3_headless.mdl" ) )
        return TRUE;
    if( FStrEq( modelName, "models/characters/enemies/zombie2_headless.mdl" ) )
        return TRUE;
    if( FStrEq( modelName, "models/characters/enemies/nurse_headless.mdl" ) )
        return TRUE;
    if( FStrEq( modelName, "models/characters/enemies/lpzombie_headless.mdl" ) )
        return TRUE;
	if( FStrEq( modelName, "models/characters/enemies/zombie_fresh_headless.mdl" ) )
		return TRUE;

	if( !FStrEq( modelName, "models/characters/enemies/zombie.mdl" ) &&
		!FStrEq( modelName, "models/characters/enemies/zombie_headless.mdl" ) &&
		!FStrEq( modelName, "models/characters/enemies/zombie_fresh.mdl" ) )
		return FALSE;

	// The original zombie family contains two authored stump-headed bodies.
	if( pev->body == 1 || (pev->body == 3 &&
        (FStrEq(modelName,"models/characters/enemies/zombie.mdl") ||
         FStrEq(modelName,"models/characters/enemies/zombie_headless.mdl"))))
		return TRUE;

	return FStrEq( modelName, "models/characters/enemies/zombie_headless.mdl" ) && pev->body >= 11 && pev->body <= 17;
}

void CZombie::TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType )
{
    if(HasZombieParts(pev) && !g_pGameRules->IsMultiplayer()) {
        const int part=ZombiePartIndex(ptr->iHitgroup);
        if(part>=0 && m_fRagdoll && flDamage>0 && DismembermentDamageAllowed(pevAttacker,bitsDamageType)) DetachPart(ptr->iHitgroup,vecDir);
        if(part>=0 && DismembermentMissing(this,ptr->iHitgroup)) ptr->iHitgroup=HITGROUP_GENERIC;
        if(IsAlive()) {m_fPilotTrace=DismembermentDamageAllowed(pevAttacker,bitsDamageType);m_vecPilotDirection=vecDir;}
    }
    if(IsPilotCop(pev)) {
        if(m_fRagdoll && ptr->iHitgroup==HITGROUP_LEFTARM && flDamage>0 &&
            DismembermentDamageAllowed(pevAttacker,bitsDamageType)) DetachPilotArm(vecDir);
        if(pev->body==1 && ptr->iHitgroup==HITGROUP_LEFTARM) ptr->iHitgroup=HITGROUP_GENERIC;
        if(IsAlive()) { m_fPilotTrace=DismembermentDamageAllowed(pevAttacker,bitsDamageType);m_vecPilotDirection=vecDir; }
    }
	if( ptr->iHitgroup == HITGROUP_HEAD && ZombieIsHeadless( pev ) )
		ptr->iHitgroup = HITGROUP_GENERIC;

	CBaseMonster::TraceAttack( pevAttacker, flDamage, vecDir, ptr, bitsDamageType );
}

static int ZombieHeadlessBody( int body )
{
	switch( body )
	{
	case 0: return 1;
	case 2: return 3;
	case 4: return 11;
	case 5: return 12;
	case 6: return 13;
	case 7: return 14;
	case 8: return 15;
	case 9: return 16;
	case 10: return 17;
	default: return body;
	}
}

void CZombie::Killed( entvars_t *pevAttacker, int iGib )
{
    if(HasZombieParts(pev)) {
        if(g_pGameRules->IsMultiplayer()) {CBaseMonster::Killed(pevAttacker,iGib);return;}
        const BOOL firstDeath=!HasMemory(bits_MEMORY_KILLED);
        const BOOL headshot=firstDeath && m_fPilotTrace && m_LastHitGroup==HITGROUP_HEAD && !ZombieIsHeadless(pev);
        if(firstDeath && m_fPilotTrace) DismembermentKill(this,pevAttacker,m_LastHitGroup,m_vecPilotDirection);
        if(headshot && pevAttacker && (pevAttacker->flags & FL_CLIENT)) UTIL_KillEffect(CBaseEntity::Instance(pevAttacker));
        CBaseMonster::Killed(pevAttacker,GIB_NEVER);return;
    }
    if(IsPilotCop(pev) && !g_pGameRules->IsMultiplayer()) {
        if(!HasMemory(bits_MEMORY_KILLED) && m_fPilotTrace && m_LastHitGroup==HITGROUP_LEFTARM)
            DetachPilotArm(m_vecPilotDirection);
        // Keep the proof-of-concept corpse available for subsequent limb hits.
        iGib=GIB_NEVER;
    }
	const BOOL headshotByPlayer = DismembermentEnabled() && SH_DismembermentWeapon(DismembermentDamageWeapon(pevAttacker)) &&
        !HasMemory( bits_MEMORY_KILLED ) && !ZombieIsHeadless( pev ) &&
		m_LastHitGroup == HITGROUP_HEAD && ( m_bitsDamageType & DMG_BLAST ) &&
		pevAttacker && ( pevAttacker->flags & FL_CLIENT );
    const BOOL usesDefaultModel = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/zombie.mdl" );
    const BOOL usesNurseModel = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/nursezombie.mdl" );
    const BOOL usesVillagerModel = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/zombie3.mdl" );
    const BOOL usesZombie2Model = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/zombie2.mdl" );
    const BOOL usesNurseCivilianModel = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/nurse.mdl" );
    const BOOL usesLowPolyModel = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/lpzombie.mdl" );
	const BOOL usesFreshModel = pev->model && FStrEq( STRING( pev->model ), "models/characters/enemies/zombie_fresh.mdl" );

	if( headshotByPlayer )
	{
		if( usesDefaultModel )
		{
			const int zombieBody = ZombieHeadlessBody( pev->body );
			const int zombieSkin = pev->skin;
			SET_MODEL( ENT( pev ), "models/characters/enemies/zombie_headless.mdl" );
			pev->body = zombieBody;
			pev->skin = zombieSkin;
		}
        else if( usesNurseModel )
		{
			const int nurseBody = pev->body;
			const int nurseSkin = pev->skin;
			SET_MODEL( ENT( pev ), "models/characters/enemies/nursezombie_headless.mdl" );
			pev->body = nurseBody;
            pev->skin = nurseSkin;
        }
        else if( usesVillagerModel )
        {
            const int villagerBody = pev->body;
            const int villagerSkin = pev->skin;
            SET_MODEL( ENT( pev ), "models/characters/enemies/zombie3_headless.mdl" );
            pev->body = villagerBody;
            pev->skin = villagerSkin;
        }
        else if( usesZombie2Model )
        {
            const int zombie2Body = pev->body;
            const int zombie2Skin = pev->skin;
            SET_MODEL( ENT( pev ), "models/characters/enemies/zombie2_headless.mdl" );
            pev->body = zombie2Body;
            pev->skin = zombie2Skin;
        }
        else if( usesNurseCivilianModel )
        {
            const int nurseBody = pev->body;
            const int nurseSkin = pev->skin;
            SET_MODEL( ENT( pev ), "models/characters/enemies/nurse_headless.mdl" );
            pev->body = nurseBody;
            pev->skin = nurseSkin;
        }
        else if( usesLowPolyModel )
        {
            const int lowPolyBody = pev->body;
            const int lowPolySkin = pev->skin;
            SET_MODEL( ENT( pev ), "models/characters/enemies/lpzombie_headless.mdl" );
            pev->body = lowPolyBody;
            pev->skin = lowPolySkin;
        }
		else if( usesFreshModel )
		{
			const int freshBody = pev->body;
			const int freshSkin = pev->skin;
			SET_MODEL( ENT( pev ), "models/characters/enemies/zombie_fresh_headless.mdl" );
			pev->body = freshBody;
			pev->skin = freshSkin;
		}

		if( CVAR_GET_FLOAT( "killfx_human_head_gibs" ) != 0.0f )
			CGib::SpawnHeadGib( pev );
		UTIL_BloodDrips( pev->origin + pev->view_ofs, g_vecAttackDir * -1.0f, m_bloodColor, 80 );
		UTIL_KillEffect( CBaseEntity::Instance( pevAttacker ) );
	}

	CBaseMonster::Killed( pevAttacker, iGib );
}

void CZombie::PainSound( void )
{
	if( RANDOM_LONG( 0, 5 ) < 2 )
	{
		const char *pszSound;
		int pitch = 95 + RANDOM_LONG( 0, 9 );
		int iRand = RANDOM_LONG( 0, ARRAYSIZE( pPainSounds ) - 1 );

		if( pev->message )
			pszSound = STRING( szCustomPainSounds[iRand] );
		else
			pszSound = pPainSounds[iRand];

		EMIT_SOUND_DYN( ENT( pev ), CHAN_VOICE, pszSound, 1.0, ATTN_NORM, 0, pitch );
	}
}

void CZombie::AlertSound( void )
{
	const char *pszSound;
	int pitch = 95 + RANDOM_LONG( 0, 9 );
	int iRand = RANDOM_LONG( 0, ARRAYSIZE( pAlertSounds ) - 1 );

	if( pev->message )
		pszSound = STRING( szCustomAlertSounds[iRand] );
	else
		pszSound = pAlertSounds[iRand];

	EMIT_SOUND_DYN( ENT( pev ), CHAN_VOICE, pszSound, 1.0, ATTN_NORM, 0, pitch );
}

void CZombie::IdleSound( void )
{
	const char *pszSound;
	int pitch = 95 + RANDOM_LONG( 0, 9 );
	int iRand = RANDOM_LONG( 0, ARRAYSIZE( pIdleSounds ) - 1 );

	// Play a random idle sound
	if( pev->message )
		pszSound = STRING( szCustomIdleSounds[iRand] );
	else
		pszSound = pIdleSounds[iRand];

	EMIT_SOUND_DYN( ENT( pev ), CHAN_VOICE, pszSound, 1.0, ATTN_NORM, 0, pitch );
}

void CZombie::AttackSound( void )
{
	const char *pszSound;
	int pitch = 100 + RANDOM_LONG( -5, 5 );
	int iRand = RANDOM_LONG( 0, ARRAYSIZE( pAttackSounds ) - 1 );

	// Play a random attack sound
	if( pev->message )
		pszSound = STRING( szCustomAttackSounds[iRand] );
	else
		pszSound = pAttackSounds[iRand];

	EMIT_SOUND_DYN( ENT( pev ), CHAN_VOICE, pszSound, 1.0, ATTN_NORM, 0, pitch );
}

//=========================================================
// HandleAnimEvent - catches the monster-specific messages
// that occur when tagged animation frames are played.
//=========================================================
void CZombie::HandleAnimEvent( MonsterEvent_t *pEvent )
{
	switch( pEvent->event )
	{
		case ZOMBIE_AE_ATTACK_RIGHT:
		{
			// do stuff for this event.
			//ALERT( at_console, "Slash right!\n" );
			CBaseEntity *pHurt = CheckTraceHullAttack( 70, gSkillData.zombieDmgOneSlash, DMG_SLASH );
			if( pHurt )
			{
				if( pHurt->pev->flags & ( FL_MONSTER | FL_CLIENT ) )
				{
					pHurt->pev->punchangle.z = -18;
					pHurt->pev->punchangle.x = 5;
					pHurt->pev->velocity = pHurt->pev->velocity - gpGlobals->v_right * 100;
				}
				// Play a random attack hit sound
				EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, RANDOM_SOUND_ARRAY( pAttackHitSounds ), 1.0, ATTN_NORM, 0, 100 + RANDOM_LONG( -5 , 5 ) );
			}
			else // Play a random attack miss sound
				EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, RANDOM_SOUND_ARRAY( pAttackMissSounds ), 1.0, ATTN_NORM, 0, 100 + RANDOM_LONG( -5, 5 ) );

			if( RANDOM_LONG( 0, 1 ) )
				AttackSound();
		}
		break;
		case ZOMBIE_AE_ATTACK_LEFT:
		{
			// do stuff for this event.
			//ALERT( at_console, "Slash left!\n" );
			CBaseEntity *pHurt = CheckTraceHullAttack( 70, gSkillData.zombieDmgOneSlash, DMG_SLASH );
			if( pHurt )
			{
				if( pHurt->pev->flags & ( FL_MONSTER | FL_CLIENT ) )
				{
					pHurt->pev->punchangle.z = 18;
					pHurt->pev->punchangle.x = 5;
					pHurt->pev->velocity = pHurt->pev->velocity + gpGlobals->v_right * 100;
				}
				EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, RANDOM_SOUND_ARRAY( pAttackHitSounds ), 1.0, ATTN_NORM, 0, 100 + RANDOM_LONG( -5, 5 ) );
			}
			else
				EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, RANDOM_SOUND_ARRAY( pAttackMissSounds ), 1.0, ATTN_NORM, 0, 100 + RANDOM_LONG( -5, 5 ) );

			if( RANDOM_LONG( 0, 1 ) )
				AttackSound();
		}
		break;
		case ZOMBIE_AE_ATTACK_BOTH:
		{
			// do stuff for this event.
			CBaseEntity *pHurt = CheckTraceHullAttack( 70, gSkillData.zombieDmgBothSlash, DMG_SLASH );
			if( pHurt )
			{
				if( pHurt->pev->flags & ( FL_MONSTER | FL_CLIENT ) )
				{
					pHurt->pev->punchangle.x = 5;
					pHurt->pev->velocity = pHurt->pev->velocity + gpGlobals->v_forward * -100;
				}
				EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, RANDOM_SOUND_ARRAY( pAttackHitSounds ), 1.0, ATTN_NORM, 0, 100 + RANDOM_LONG( -5, 5 ) );
			}
			else
				EMIT_SOUND_DYN( ENT( pev ), CHAN_WEAPON, RANDOM_SOUND_ARRAY( pAttackMissSounds ), 1.0, ATTN_NORM, 0, 100 + RANDOM_LONG( -5, 5 ) );

			if( RANDOM_LONG( 0, 1 ) )
				AttackSound();
		}
		break;
		default:
			CBaseMonster::HandleAnimEvent( pEvent );
			break;
	}
}

//=========================================================
// Spawn
//=========================================================
void CZombie::Spawn()
{
	Precache();

	if( !pev->model )
	{
		pev->model = MAKE_STRING( "models/characters/enemies/zombie.mdl" );
	}

	SET_MODEL( ENT( pev ), STRING( pev->model ) );
    InitializeParts();
	UTIL_SetSize( pev, VEC_HUMAN_HULL_MIN, VEC_HUMAN_HULL_MAX );

	pev->solid		= SOLID_SLIDEBOX;
	pev->movetype		= MOVETYPE_STEP;
	m_bloodColor		= BLOOD_COLOR_RED;
	if( !pev->health )
		pev->health	= gSkillData.zombieHealth;
	pev->view_ofs		= VEC_VIEW;// position of the eyes relative to monster's origin.
	m_flFieldOfView		= 0.5;// indicates the width of this monster's forward view cone ( as a dotproduct result )
	m_MonsterState		= MONSTERSTATE_NONE;
	m_afCapability		= bits_CAP_DOORS_GROUP;

	MonsterInit();
}

void CFreshZombie::Spawn()
{
	if( !pev->model )
		pev->model = MAKE_STRING( "models/characters/enemies/zombie_fresh.mdl" );
	if( !pev->health )
		pev->health = GetSkillCvar( "sk_th_zombie_fresh_health" );

	CZombie::Spawn();
}

void CFreshZombie::SetActivity( Activity NewActivity )
{
	CZombie::SetActivity( NewActivity );

	if( NewActivity == ACT_WALK || NewActivity == ACT_RUN )
		m_flGroundSpeed *= 1.15f;
}

//=========================================================
// Precache - precaches all resources this monster needs
//=========================================================
void CZombie::Precache()
{
	const char *modelName = pev->model ? STRING( pev->model ) : "models/characters/enemies/zombie.mdl";

	// Mapper can customize zombie's models and sounds
	PRECACHE_MODEL( modelName );
    DismembermentPrecache(modelName);
    if(FStrEq(modelName,"models/characters/enemies/zombie.mdl") || FStrEq(modelName,COP_PILOT_MODEL)) {
        PRECACHE_MODEL(COP_PILOT_MODEL);PRECACHE_MODEL(COP_ARM_MODEL);
        PrecacheCutSounds();
        PRECACHE_MODEL(ZOMBIE_PARTS_MODEL);
    }
    if( FStrEq( modelName, "models/characters/enemies/nursezombie.mdl" ) )
        PRECACHE_MODEL( "models/characters/enemies/nursezombie_headless.mdl" );
    else if( FStrEq( modelName, "models/characters/enemies/zombie3.mdl" ) )
        PRECACHE_MODEL( "models/characters/enemies/zombie3_headless.mdl" );
    else if( FStrEq( modelName, "models/characters/enemies/zombie2.mdl" ) )
        PRECACHE_MODEL( "models/characters/enemies/zombie2_headless.mdl" );
    else if( FStrEq( modelName, "models/characters/enemies/nurse.mdl" ) )
        PRECACHE_MODEL( "models/characters/enemies/nurse_headless.mdl" );
	else if( FStrEq( modelName, "models/characters/enemies/lpzombie.mdl" ) )
        PRECACHE_MODEL( "models/characters/enemies/lpzombie_headless.mdl" );
	else if( FStrEq( modelName, "models/characters/enemies/zombie_fresh.mdl" ) )
        DismembermentPrecache(modelName);

	PRECACHE_SOUND_ARRAY( pAttackHitSounds );
        PRECACHE_SOUND_ARRAY( pAttackMissSounds );

	if( pev->message )
	{
		char szSound[256];
		size_t i, len;

		strcpy( szSound, STRING( pev->message ) );
		len = strlen(szSound);

		for( i = 0; i < ARRAYSIZE( pAttackSounds ); i++ )
		{
			strcpy( &szSound[len], pAttackSounds[i] + ZOMBIE_WORD_LENGTH );
			szCustomAttackSounds[i] = ALLOC_STRING( szSound );
			PRECACHE_SOUND( STRING( szCustomAttackSounds[i] ) );
		}

		for( i = 0; i < ARRAYSIZE( pIdleSounds ); i++ )
		{
			strcpy( &szSound[len], pIdleSounds[i] + ZOMBIE_WORD_LENGTH );
			szCustomIdleSounds[i] = ALLOC_STRING( szSound );
			PRECACHE_SOUND( STRING( szCustomIdleSounds[i] ) );
		}

		for( i = 0; i < ARRAYSIZE( pAlertSounds ); i++ )
		{
			strcpy( &szSound[len], pAlertSounds[i] + ZOMBIE_WORD_LENGTH );
			szCustomAlertSounds[i] = ALLOC_STRING( szSound );
			PRECACHE_SOUND( STRING( szCustomAlertSounds[i] ) );
		}

		for( i = 0; i < ARRAYSIZE( pPainSounds ); i++ )
		{
			strcpy( &szSound[len], pPainSounds[i] + ZOMBIE_WORD_LENGTH );
			szCustomPainSounds[i] = ALLOC_STRING( szSound );
			PRECACHE_SOUND( STRING( szCustomPainSounds[i] ) );
		}
	}
	else
	{
		PRECACHE_SOUND_ARRAY( pAttackSounds );
		PRECACHE_SOUND_ARRAY( pIdleSounds );
		PRECACHE_SOUND_ARRAY( pAlertSounds );
		PRECACHE_SOUND_ARRAY( pPainSounds );
	}
}

//=========================================================
// AI Schedules Specific to this monster
//=========================================================
int CZombie::IgnoreConditions( void )
{
	int iIgnore = CBaseMonster::IgnoreConditions();

	if( ( m_Activity == ACT_MELEE_ATTACK1 ) || ( m_Activity == ACT_MELEE_ATTACK1 ) )
	{
#if 0
		if( pev->health < 20 )
			iIgnore |= ( bits_COND_LIGHT_DAMAGE| bits_COND_HEAVY_DAMAGE );
		else
#endif
		if( m_flNextFlinch >= gpGlobals->time )
			iIgnore |= ( bits_COND_LIGHT_DAMAGE | bits_COND_HEAVY_DAMAGE );
	}

	if( ( m_Activity == ACT_SMALL_FLINCH ) || ( m_Activity == ACT_BIG_FLINCH ) )
	{
		if( m_flNextFlinch < gpGlobals->time )
			m_flNextFlinch = gpGlobals->time + ZOMBIE_FLINCH_DELAY;
	}

	return iIgnore;
}

//========================================================
// RunAI - overridden for zombie because there are things
// that need to be checked every think.
//========================================================
void CZombie::RunAI( void )
{
	// first, do base class stuff
	CBaseMonster::RunAI();

	if( pev->spawnflags & SF_ZOMBIE_FASTMODE )
	{
		if( m_Activity == ACT_WALK )
		{
			pev->framerate = 1.5;
		}
	}
}
