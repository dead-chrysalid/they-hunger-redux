#include "dismemberment_policy.h"
#include <cassert>

int main()
{
    for(int flags=0;flags<32;++flags)
        assert(SH_BodyPickupEligible(flags&1,flags&2,flags&4,flags&8,flags&16)==bool((flags&1) && (flags&30)));
    for(int flags=0;flags<16;++flags) {
        bool requested=(flags&1)!=0,server=(flags&2)!=0,client=(flags&4)!=0,multi=(flags&8)!=0;
        assert(SH_DismembermentEnabled(requested,server,client,multi)==(flags==7));
    }
    const int allowed[]={3,5,6,7,18,19,22,24};
    for(int weapon=0;weapon<32;++weapon) {
        bool expected=false;
        for(int id:allowed) if(id==weapon) expected=true;
        assert(SH_DismembermentWeapon(weapon)==expected);
        for(int available=0;available<=5;++available) {
            assert(SH_DismembermentKillParts(false,weapon,available)==0);
            int count=!expected || !available ? 0 : weapon==24 || weapon==5 ? (available<3?available:3) : 1;
            assert(SH_DismembermentKillParts(true,weapon,available)==count);
            assert(SH_DismembermentKillParts(false,weapon,available,true)==0);
            assert(SH_DismembermentKillParts(true,weapon,available,true)==(available<3?available:3));
        }
    }
    for(int weapon=0;weapon<32;++weapon) for(int group=0;group<8;++group) {
        const bool torso=group==0 || group==2 || group==3,axe=weapon==18 || weapon==5;
        assert(SH_DismembermentTorsoArm(weapon,group,false)==(axe && torso));
        assert(!SH_DismembermentTorsoArm(weapon,group,true));
    }
    assert(!SH_DismembermentWeapon(-1));
    assert(!SH_DismembermentWeapon(99));
    return 0;
}
