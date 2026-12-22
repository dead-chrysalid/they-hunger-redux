#ifndef DISMEMBERMENT_H
#define DISMEMBERMENT_H
// Shared authored-model handling for melee zombies and pistol zombie cops.
BOOL DismembermentHasParts(const entvars_t *pev);
BOOL DismembermentEnabled();
int DismembermentDamageWeapon(entvars_t *attacker);
BOOL DismembermentDamageAllowed(entvars_t *attacker,int damageType);
void DismembermentKill(CBaseMonster *actor,entvars_t *attacker,int hitgroup,const Vector &direction,bool blast=false);
// Deferred bullets retain the weapon at firing time through damage callbacks.
class DismembermentDamageScope {
    int m_previous;
public:
    explicit DismembermentDamageScope(int weapon);
    ~DismembermentDamageScope();
};
void DismembermentPrecache(const char *model);
void DismembermentInitialize(CBaseAnimating *actor);
BOOL DismembermentMissing(CBaseAnimating *actor,int hitgroup);
BOOL DismembermentDetach(CBaseMonster *actor,int hitgroup,const Vector &direction);
// Lets go of something held: a loose physics prop where that joint is. NULL when props are off.
CBaseEntity *DismembermentDropProp(CBaseMonster *actor,const char *model,const char *joint);
// Where physics has taken a loose prop. FALSE when it has no pose.
BOOL DismembermentPropPose(CBaseEntity *prop,Vector &position,Vector &angles);
class CBasePlayer;
BOOL DismembermentUsePart(CBasePlayer *player);
void DismembermentThrowPart(CBasePlayer *player);
void DismembermentUpdateHeldPart(CBasePlayer *player);
#endif
