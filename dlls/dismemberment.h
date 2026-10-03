#ifndef DISMEMBERMENT_H
#define DISMEMBERMENT_H
// Shared authored-model handling for melee zombies and pistol zombie cops.
BOOL DismembermentHasParts(const entvars_t *pev);
void DismembermentPrecache(const char *model);
void DismembermentInitialize(CBaseAnimating *actor);
BOOL DismembermentMissing(CBaseAnimating *actor,int hitgroup);
BOOL DismembermentDetach(CBaseMonster *actor,int hitgroup,const Vector &direction);
#endif
