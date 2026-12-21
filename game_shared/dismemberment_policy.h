#ifndef DISMEMBERMENT_POLICY_H
#define DISMEMBERMENT_POLICY_H
inline bool SH_BodyPickupEligible(bool dead,bool detached,bool headcrab,bool skeleton,bool allMissing) {
    return dead && (detached || headcrab || skeleton || allMissing);
}
inline bool SH_DismembermentEnabled(bool requested,bool serverRagdolls,bool clientRagdolls,bool multiplayer) {
    return requested && serverRagdolls && clientRagdolls && !multiplayer;
}
// Stable SDK weapon IDs. The server asserts these against weapons.h.
inline bool SH_DismembermentWeapon(int weapon) {
    switch(weapon) {
    case 3: case 5: case 6: case 7: case 18: case 19: case 22: case 24:return true;
    default:return false;
    }
}
inline int SH_DismembermentKillParts(bool enabled,int weapon,int available,bool blast=false) {
    if(!enabled || (!blast && !SH_DismembermentWeapon(weapon)) || available<=0)return 0;
    return blast || weapon==24 || weapon==5 ? (available<3 ? available : 3) : 1; // chainsaw, great cleaver
}
// Axe kills (fire axe 18, great cleaver 5) landed on the torso (generic 0, chest 2,
// stomach 3) take an arm off at the forearm, since the torso itself has no part.
inline bool SH_DismembermentTorsoArm(int weapon,int hitgroup,bool blast) {
    return !blast && (weapon==18 || weapon==5) && (hitgroup==0 || hitgroup==2 || hitgroup==3);
}
#endif
