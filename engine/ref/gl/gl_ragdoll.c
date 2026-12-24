/* Client-side enemy corpse simulation in the native RT studio path. */
#include "gl_local.h"
#include "pm_local.h"
#include "gl_wounds.h"
#include "studio.h"
#include "gl_ragdoll.h"
#include "gl_skel.h"
#include "ragdoll_physics.h"

#define RD_MARKER 19780
#define RD_PROP_MARKER 19781
#define RD_GRENADE_MARKER 19782
static int heldPartEntity;
static float heldPartToken;
static double heldPartDeadline;
static int R_PhysicsEntity(cl_entity_t *e) {
    return e && (e->curstate.iuser4==RD_MARKER || e->curstate.iuser4==RD_PROP_MARKER || e->curstate.iuser4==RD_GRENADE_MARKER);
}
#define RD_POSE_CACHE 512
#define RD_BRUSH_LIMIT 8192 // all objects of a mega map
static unsigned char actorColliders[RD_BRUSH_LIMIT];
typedef struct {
    int entity, count;
    model_t *model;
    double time;
    int appliedBody;
    model_t *appliedModel;
    matrix3x4 pose[MAXSTUDIOBONES];
    vec3_t origin;
} rd_cache;
static rd_cache poses[RD_POSE_CACHE];
static model_t *brushes[RD_BRUSH_LIMIT];
static cvar_t *enabled, *debug;
static cvar_t *hitScale, *hitMax, *hitSpread, *boneMaxSpeed;
static cvar_t *bpEnable, *bpSize, *bpTime, *bpDelay, *bpWet;
static const unsigned char bpColor[3] = { 62, 4, 4 };
static int registered, mapReady;
#define RD_SAVE_MAGIC 0x32474452 /* RDG2 */
typedef struct {
    int entity;
    unsigned int rig;
    char model[MAX_QPATH];
    rd_snapshot state;
} rd_record;
static rd_record restored[RD_MAX_CORPSES];
static int restoredCount;
static char restoredMap[MAX_QPATH];
static int R_RagdollWater(const float *bottom, float *surface);
static void R_BloodPoolsReset(void);
static int R_RagdollMissingArm(cl_entity_t *e) {
    return e && e->model && e->curstate.body==1 &&
        !Q_strcmp(e->model->name,"models/characters/enemies/dismemberment_cop_pilot.mdl");
}
static unsigned int R_RagdollMissingParts(cl_entity_t *e) {
    static const char *names[]={"dm_head","dm_left_arm","dm_right_arm","dm_left_leg","dm_right_leg"};
    static const int groups[]={1,4,5,6,7};
    studiohdr_t *h;mstudiobodyparts_t *parts;unsigned int mask=0;int b,i;
    if(R_RagdollMissingArm(e)) return 1u<<4;
    if(!e || !e->model || e->curstate.body<0) return 0;
    h=(studiohdr_t *)gEngfuncs.Mod_Extradata(mod_studio,e->model);
    if(!h || h->numbodyparts<1 || h->numbodyparts>32) return 0;
    parts=(mstudiobodyparts_t *)((byte *)h+h->bodypartindex);
    for(b=0;b<h->numbodyparts;++b) if(parts[b].base>0 && parts[b].nummodels>0)
        for(i=0;i<5;++i) if(!Q_strcmp(parts[b].name,names[i]) && ((e->curstate.body/parts[b].base)%parts[b].nummodels)%2)
            mask|=1u<<groups[i];
    return mask;
}
static void R_RagdollApplyMissingParts(cl_entity_t *e,rd_cache *cache) {
    unsigned int mask;int group;
    if(!e) return;
    if(!RD_Has(e->index,e->curstate.fuser4)) return;
    // Body selectors only change on cuts. Settled piles need no repeated MDL
    // scan or unsuccessful collider removal every frame and studio draw.
    if(cache->appliedModel==e->model && cache->appliedBody==e->curstate.body) return;
    cache->appliedModel=e->model;cache->appliedBody=e->curstate.body;
    mask=R_RagdollMissingParts(e);
    for(group=1;group<=7;++group) if(mask & (1u<<group)) RD_RemoveGroup(e->index,group);
}
#define MAX_PENDING_BISECTS 16
typedef struct {
    int entity;
    double time;
    vec3_t upperImp;
    vec3_t lowerImp;
} pending_bisect_t;
static pending_bisect_t pendingBisects[MAX_PENDING_BISECTS];

static int R_BuildWaistUpperMask(studiohdr_t *h, byte *mask) {
    mstudiobone_t *pbones;
    int i, spine = -1;
    if (!h || h->numbones <= 0 || h->numbones > RD_MAX_BONES) return 0;
    memset(mask, 0, (size_t)h->numbones);
    pbones = (mstudiobone_t *)((byte *)h + h->boneindex);
    for (i = 0; i < h->numbones; ++i) {
        if (!Q_stricmp(pbones[i].name, "Bip01 Spine")) { spine = i; break; }
    }
    if (spine < 0) {
        for (i = 0; i < h->numbones; ++i) {
            if (Q_stristr(pbones[i].name, "Spine") || Q_stristr(pbones[i].name, "Chest")) { spine = i; break; }
        }
    }
    if (spine < 0) return 0;
    mask[spine] = 1;
    for (i = 0; i < h->numbones; ++i) {
        int cur = pbones[i].parent, hops = 0;
        while (cur >= 0 && cur < h->numbones && hops++ < h->numbones) {
            if (cur == spine) { mask[i] = 1; break; }
            cur = pbones[cur].parent;
        }
    }
    return 1;
}

static void R_RagdollApplyPendingBisect(cl_entity_t *e, studiohdr_t *h) {
    int i;
    byte mask[RD_MAX_BONES];
    if (!e || !h) return;
    for (i = 0; i < MAX_PENDING_BISECTS; ++i) {
        if (pendingBisects[i].entity != e->index) continue;
        if (gpGlobals->time - pendingBisects[i].time <= 3.0 && R_BuildWaistUpperMask(h, mask)) {
            RD_BisectWaist(e->index, mask, h->numbones, pendingBisects[i].upperImp, pendingBisects[i].lowerImp);
        }
        pendingBisects[i].entity = 0;
    }
}

static void R_RagdollBisectCmd(void) {
    int entity, i, slot = -1;
    vec3_t upImp = { 0, 0, 120.0f }, loImp = { 0, 0, -20.0f };
    cl_entity_t *e;
    if (!enabled || !enabled->value || !ENGINE_GET_PARM(PARM_LOCAL_GAME) || gEngfuncs.Cmd_Argc() < 2) return;
    entity = Q_atoi(gEngfuncs.Cmd_Argv(1));
    if (entity <= 0) return;
    if (gEngfuncs.Cmd_Argc() >= 8) {
        upImp[0] = Q_atof(gEngfuncs.Cmd_Argv(2));
        upImp[1] = Q_atof(gEngfuncs.Cmd_Argv(3));
        upImp[2] = Q_atof(gEngfuncs.Cmd_Argv(4));
        loImp[0] = Q_atof(gEngfuncs.Cmd_Argv(5));
        loImp[1] = Q_atof(gEngfuncs.Cmd_Argv(6));
        loImp[2] = Q_atof(gEngfuncs.Cmd_Argv(7));
    }
    e = gEngfuncs.GetEntityByIndex(entity);
    if (e && e->model && e->curstate.iuser4 == RD_MARKER && e->curstate.iuser3 && RD_Has(entity, e->curstate.fuser4)) {
        studiohdr_t *h = (studiohdr_t *)gEngfuncs.Mod_Extradata(mod_studio, e->model);
        byte mask[RD_MAX_BONES];
        if (h && R_BuildWaistUpperMask(h, mask)) {
            RD_BisectWaist(entity, mask, h->numbones, upImp, loImp);
            return;
        }
    }
    for (i = 0; i < MAX_PENDING_BISECTS; ++i) {
        if (pendingBisects[i].entity == entity || pendingBisects[i].entity == 0 || gpGlobals->time - pendingBisects[i].time > 3.0) {
            slot = i;
            if (pendingBisects[i].entity == entity) break;
        }
    }
    if (slot < 0) slot = 0;
    pendingBisects[slot].entity = entity;
    pendingBisects[slot].time = gpGlobals->time;
    VectorCopy(upImp, pendingBisects[slot].upperImp);
    VectorCopy(loImp, pendingBisects[slot].lowerImp);
}

int R_RagdollBisectMask(cl_entity_t *e, studiohdr_t *header, byte *upperMask) {
    if (!enabled || !enabled->value || !mapReady || !e || !header) return 0;
    if (!R_PhysicsEntity(e) || !e->curstate.iuser3) return 0;
    if (!RD_IsBisected(e->index)) return 0;
    return R_BuildWaistUpperMask(header, upperMask);
}

static void R_RagdollRemovePart(void) {
    int entity,group,part;cl_entity_t *e;studiohdr_t *h;mstudiobodyparts_t *parts;
    if(!enabled || !enabled->value || !ENGINE_GET_PARM(PARM_LOCAL_GAME) || gEngfuncs.Cmd_Argc()!=3) return;
    entity=Q_atoi(gEngfuncs.Cmd_Argv(1));group=Q_atoi(gEngfuncs.Cmd_Argv(2));
    if(group!=1 && group!=4 && group!=5 && group!=6 && group!=7) return;
    e=gEngfuncs.GetEntityByIndex(entity);
    if(!e || !e->model || e->curstate.iuser4!=RD_MARKER || !e->curstate.iuser3) return;
    h=(studiohdr_t *)gEngfuncs.Mod_Extradata(mod_studio,e->model);
    if(!h || h->numbodyparts<6 || h->numbodyparts>32) return;
    parts=(mstudiobodyparts_t *)((byte *)h+h->bodypartindex);
    for(part=0;part<h->numbodyparts;++part) if(!Q_strcmp(parts[part].name,"dm_head")) {RD_RemoveGroup(entity,group);break;}
}
static void R_RagdollRemoveGroup(void) {
    if(enabled && enabled->value && ENGINE_GET_PARM(PARM_LOCAL_GAME) && gEngfuncs.Cmd_Argc()==2) {
        int entity=Q_atoi(gEngfuncs.Cmd_Argv(1));
        cl_entity_t *e=gEngfuncs.GetEntityByIndex(entity);
        if(e && e->curstate.iuser4==RD_MARKER && e->curstate.iuser3 && e->model &&
            !Q_strcmp(e->model->name,"models/characters/enemies/dismemberment_cop_pilot.mdl")) RD_RemoveGroup(entity,4);
    }
}
int EXPORT Ragdoll_Bone(int entity,int bone,float *origin,float *angles) {
    matrix3x4 pose[RD_MAX_BONES];
    cl_entity_t *e=gEngfuncs.GetEntityByIndex(entity);
    studiohdr_t *h;
    if(!enabled || !enabled->value || !mapReady || !ENGINE_GET_PARM(PARM_LOCAL_GAME) ||
        !R_PhysicsEntity(e) || !e->model || !e->curstate.iuser3 || !RD_Has(entity,e->curstate.fuser4)) return 0;
    h=(studiohdr_t *)gEngfuncs.Mod_Extradata(mod_studio,e->model);
    if(!h || bone<0 || bone>=h->numbones || h->numbones>RD_MAX_BONES || !RD_Pose(entity,pose,h->numbones)) return 0;
    if(origin) Matrix3x4_OriginFromMatrix(pose[bone],origin);
    if(angles) Matrix3x4_AnglesFromMatrix(pose[bone],angles);
    return 1;
}
// Mesh vertices in the space of the bone that moves them. Weighted models keep
// them in model space, so they are converted into a buffer valid until the next call.
static const vec3_t *R_RagdollVertices(const studiohdr_t *header,const mstudiomodel_t *model) {
    static vec3_t local[MAXSTUDIOVERTS];
    const vec3_t *vertices=(const vec3_t *)((const byte *)header+model->vertindex);
    const byte *bones=(const byte *)header+model->vertinfoindex;
    const mstudioboneinfo_t *info=(const mstudioboneinfo_t *)((const byte *)header+header->boneindex+header->numbones*sizeof(mstudiobone_t));
    int i;
    if(!FBitSet(header->flags,STUDIO_HAS_BONEWEIGHTS) || !FBitSet(header->flags,STUDIO_HAS_BONEINFO) || !model->blendvertinfoindex) return vertices;
    if(model->numverts>MAXSTUDIOVERTS) return vertices;
    for(i=0;i<model->numverts;++i) Matrix3x4_VectorTransform(info[bones[i]].poseToBone,vertices[i],local[i]);
    return local;
}
static unsigned int R_RagdollRig(studiohdr_t *header) {
    unsigned int hash = 2166136261u;
    int i;
    byte *bones = (byte *)header + header->boneindex;
    byte *boxes = (byte *)header + header->hitboxindex;
    for (i=0; i<header->numbones*(int)sizeof(mstudiobone_t); ++i) hash = (hash ^ bones[i])*16777619u;
    for (i=0; i<header->numhitboxes*(int)sizeof(mstudiobbox_t); ++i) hash = (hash ^ boxes[i])*16777619u;
    return hash;
}
// a kill shot arrives before the client has built the ragdoll: hold it briefly
#define RD_HELD_IMPULSES 16
static struct { int entity; vec3_t point, kick; float radius; double deadline; } heldImpulses[RD_HELD_IMPULSES];
static void R_RagdollApplyHeld(int entity) {
    int i;
    for (i=0; i<RD_HELD_IMPULSES; ++i) {
        if (heldImpulses[i].entity!=entity) continue;
        heldImpulses[i].entity=0;
        if (gpGlobals->time<=heldImpulses[i].deadline) {
            if (heldImpulses[i].radius>0) RD_Push(entity,heldImpulses[i].point,heldImpulses[i].kick,heldImpulses[i].radius,0.35f);
            else RD_Impulse(entity,heldImpulses[i].point,heldImpulses[i].kick);
            if (debug && debug->value) gEngfuncs.Con_Printf("Ragdoll kill impulse: entity %d kick %.0f\n",entity,VectorLength(heldImpulses[i].kick));
        }
    }
}
static void R_RagdollImpulse(void) {
    vec3_t point,kick;
    int i,entity;
    float radius=0;
    // optional 8th argument: a whole-body push with this radius (kill shots)
    if (!enabled || !enabled->value || !ENGINE_GET_PARM(PARM_LOCAL_GAME) || (gEngfuncs.Cmd_Argc()!=8 && gEngfuncs.Cmd_Argc()!=9)) return;
    entity = Q_atoi(gEngfuncs.Cmd_Argv(1));
    for (i=0; i<3; ++i) { point[i]=Q_atof(gEngfuncs.Cmd_Argv(i+2)); kick[i]=Q_atof(gEngfuncs.Cmd_Argv(i+5)); }
    if (gEngfuncs.Cmd_Argc()==9) radius=Q_atof(gEngfuncs.Cmd_Argv(8));
    if (!RD_BodyCount(entity)) {
        int slot=0;
        for (i=0; i<RD_HELD_IMPULSES; ++i) {
            if (!heldImpulses[i].entity || gpGlobals->time>heldImpulses[i].deadline) { slot=i; break; }
            if (heldImpulses[i].deadline<heldImpulses[slot].deadline) slot=i;
        }
        heldImpulses[slot].entity=entity;
        VectorCopy(point,heldImpulses[slot].point);
        VectorCopy(kick,heldImpulses[slot].kick);
        heldImpulses[slot].radius=radius;
        heldImpulses[slot].deadline=gpGlobals->time+1.0;
        if (debug && debug->value) gEngfuncs.Con_Printf("Ragdoll impulse held: entity %d\n",entity);
        return;
    }
    if (radius>0) RD_Push(entity,point,kick,radius,0.35f);
    else {
        RD_SetHitTuning(hitMax->value,hitSpread->value,boneMaxSpeed->value);
        VectorScale(kick,Q_max(0.0f,hitScale->value),kick);
        RD_Impulse(entity,point,kick);
    }
    if (debug && debug->value) gEngfuncs.Con_Printf("Ragdoll impulse: entity %d kick %.0f\n",entity,VectorLength(kick));
}
static void R_RagdollBlast(void) {
    vec3_t origin;int i;
    if(!enabled || !enabled->value || !ENGINE_GET_PARM(PARM_LOCAL_GAME) || gEngfuncs.Cmd_Argc()!=6)return;
    for(i=0;i<3;++i)origin[i]=Q_atof(gEngfuncs.Cmd_Argv(i+1));
    RD_Blast(origin,Q_atof(gEngfuncs.Cmd_Argv(4)),Q_atof(gEngfuncs.Cmd_Argv(5)));
}
static void R_RagdollPartUse(void) {
    int entity;float token;vec3_t vector;cl_entity_t *e;int i;
    if(!enabled || !enabled->value || !ENGINE_GET_PARM(PARM_LOCAL_GAME) || gEngfuncs.Cmd_Argc()!=6) return;
    entity=Q_atoi(gEngfuncs.Cmd_Argv(1));token=Q_atof(gEngfuncs.Cmd_Argv(2));
    e=gEngfuncs.GetEntityByIndex(entity);
    // fuser4 is sent at 1/1000-second precision; the server command carries
    // the original float. Validate within that network quantum, then use the
    // client token that actually created this physics body.
    if(!R_PhysicsEntity(e) || !e->curstate.iuser3 || !RD_CommandTokenMatches(e->curstate.fuser4,token)) return;
    token=e->curstate.fuser4;
    for(i=0;i<3;++i)vector[i]=Q_atof(gEngfuncs.Cmd_Argv(3+i));
    if(!Q_strcmp(gEngfuncs.Cmd_Argv(0),"ragdoll_hold")) {
        if(RD_HoldProp(entity,token,vector)) {
            heldPartEntity=entity;heldPartToken=token;heldPartDeadline=gpGlobals->time+0.25;
        }
    } else {
        if(heldPartEntity==entity)heldPartEntity=0;
        RD_ThrowProp(entity,token,vector);
    }
}
static void R_RagdollRotateHeld(void) {
    vec3_t axis,right,up;float pitch,yaw;
    if(!enabled || !enabled->value || !heldPartEntity || !ENGINE_GET_PARM(PARM_LOCAL_GAME) || gEngfuncs.Cmd_Argc()!=3)return;
    pitch=Q_atof(gEngfuncs.Cmd_Argv(1));yaw=Q_atof(gEngfuncs.Cmd_Argv(2));
    AngleVectors(RI.viewangles,NULL,right,up);
    VectorScale(right,pitch,axis);VectorMA(axis,yaw,up,axis);
    RD_RotateHeld(heldPartEntity,heldPartToken,axis);
}
int EXPORT Ragdoll_Trace(const float *start,const float *end,float limit,rd_hit *hit) {
    return enabled && enabled->value && mapReady && ENGINE_GET_PARM(PARM_LOCAL_GAME) && RD_Trace(start,end,limit,hit);
}
void EXPORT Ragdoll_Save(const char *level) {
    char path[MAX_QPATH],map[MAX_QPATH];
    file_t *file;
    int header[3]={RD_SAVE_MAGIC,1,0},i,j;
    static rd_record record;
    COM_FileBase(level,map); Q_snprintf(path,sizeof(path),"SAVE/%s.HL4",map);
    file = gEngfuncs.fsapi->Open(path,"wb",true);
    if (!file) { gEngfuncs.Con_Printf("Ragdoll save: cannot write %s\n",path); return; }
    for (i=0; i<RD_POSE_CACHE; ++i) if (poses[i].entity && RD_BodyCount(poses[i].entity) &&
        gEngfuncs.GetEntityByIndex(poses[i].entity)->curstate.iuser4==RD_MARKER) ++header[2];
    // Preserve restored corpses outside the view that have not yet been drawn.
    if (!Q_strcmp(map,restoredMap)) for (i=0; i<restoredCount; ++i) if (restored[i].entity && !RD_BodyCount(restored[i].entity)) ++header[2];
    gEngfuncs.fsapi->Write(file,header,sizeof(header));
    for (i=0; i<RD_POSE_CACHE; ++i) if (poses[i].entity &&
        gEngfuncs.GetEntityByIndex(poses[i].entity)->curstate.iuser4==RD_MARKER && RD_Capture(poses[i].entity,&record.state)) {
        studiohdr_t *h=(studiohdr_t *)gEngfuncs.Mod_Extradata(mod_studio,poses[i].model);
        record.entity=poses[i].entity; record.rig=R_RagdollRig(h); Q_strncpy(record.model,poses[i].model->name,sizeof(record.model));
        gEngfuncs.fsapi->Write(file,&record,sizeof(record));
    }
    if (!Q_strcmp(map,restoredMap)) for (j=0; j<restoredCount; ++j) if(restored[j].entity && !RD_BodyCount(restored[j].entity))
        gEngfuncs.fsapi->Write(file,&restored[j],sizeof(restored[j]));
    gEngfuncs.fsapi->Close(file);
    gEngfuncs.Con_Printf("Ragdoll save: %d corpses in %s\n",header[2],path);
}
void EXPORT Ragdoll_Load(const char *level,const int *remap,int count) {
    char path[MAX_QPATH]; file_t *file; int header[3],i;
    restoredCount=0; COM_FileBase(level,restoredMap); Q_snprintf(path,sizeof(path),"SAVE/%s.HL4",restoredMap);
    file=gEngfuncs.fsapi->Open(path,"rb",true); if(!file) return; // older saves use safe pose fallback
    if(gEngfuncs.fsapi->Read(file,header,sizeof(header))!=sizeof(header) || header[0]!=RD_SAVE_MAGIC ||
        header[1]!=1 || header[2]<0 || header[2]>RD_MAX_CORPSES) { gEngfuncs.fsapi->Close(file); return; }
    for(i=0;i<header[2];++i) {
        if(gEngfuncs.fsapi->Read(file,&restored[i],sizeof(rd_record))!=sizeof(rd_record)) break;
        restored[i].model[MAX_QPATH-1]=0;
        restored[i].entity=restored[i].entity>0 && restored[i].entity<count ? remap[restored[i].entity] : 0;
        if(restored[i].entity<0) restored[i].entity=0;
    }
    if(i==header[2]) restoredCount=header[2];
    gEngfuncs.fsapi->Close(file);
    gEngfuncs.Con_Printf("Ragdoll load: %d saved corpses for %s\n",restoredCount,restoredMap);
}

static void R_RagdollStatus(void) {
    int i, active = 0;
    gEngfuncs.Con_Printf("Ragdolls: %d corpses, %d props (limits %d/%d), enabled %d\n", RD_CorpseCount(), RD_Count()-RD_CorpseCount(), RD_MAX_CORPSES, RD_MAX_PROPS, enabled && enabled->value != 0);
    gEngfuncs.Con_Printf("  dynamics solver: %d limb bodies; settled corpses use one frozen collider each\n",RD_ActiveBodies());
    for (i = 0; i < RD_POSE_CACHE; ++i) {
        if (poses[i].entity && RD_BodyCount(poses[i].entity)) {
            ++active;
            static matrix3x4 pose[RD_MAX_BONES];
            RD_Pose(poses[i].entity,(rd_matrix *)pose,poses[i].count);
            gEngfuncs.Con_Printf("  entity %d: %d bodies, %s, joint error %.3f units, root %.0f %.0f %.0f\n", poses[i].entity, RD_BodyCount(poses[i].entity), RD_Frozen(poses[i].entity)?"frozen":"active", RD_JointError(poses[i].entity), pose[0][0][3], pose[0][1][3], pose[0][2][3]);
        }
    }
    (void)active;
}
static void R_RagdollMesh(int key, model_t *model, const matrix3x4 transform, int kinematic) {
    int i, j;
    RD_BeginMesh(key);
    for (i = 0; i < model->nummodelsurfaces; ++i) {
        msurface_t *s = &model->surfaces[model->firstmodelsurface + i];
        vec3_t a, b, c;
        int edge, index;
        if (s->numedges < 3 || (s->flags & (SURF_DRAWSKY | SURF_DRAWTURB))) continue;
        if (s->texinfo && (s->texinfo->flags & (TEX_CLIP | TEX_NOTSOLID))) continue;
        edge = model->surfedges[s->firstedge];
        index = model->edges[abs(edge)].v[edge < 0 ? 1 : 0];
        VectorCopy(model->vertexes[index].position, a);
        for (j = 1; j + 1 < s->numedges; ++j) {
            edge = model->surfedges[s->firstedge + j];
            index = model->edges[abs(edge)].v[edge < 0 ? 1 : 0];
            VectorCopy(model->vertexes[index].position, b);
            edge = model->surfedges[s->firstedge + j + 1];
            index = model->edges[abs(edge)].v[edge < 0 ? 1 : 0];
            VectorCopy(model->vertexes[index].position, c);
            RD_AddTriangle(a, b, c);
        }
    }
    RD_EndMesh(transform, kinematic);
}
void R_RagdollInit(void) {
    if (!registered) {
        enabled = gEngfuncs.Cvar_Get("cl_ragdolls", "1", FCVAR_ARCHIVE, "Simulate killed walking monsters with Bullet physics");
        debug = gEngfuncs.Cvar_Get("cl_ragdoll_debug", "0", 0, "Log ragdoll creation and collider counts");
        hitScale = gEngfuncs.Cvar_Get("cl_ragdoll_hit_scale", "0.5", FCVAR_ARCHIVE, "Corpse hit strength multiplier");
        hitMax = gEngfuncs.Cvar_Get("cl_ragdoll_hit_max", "150", FCVAR_ARCHIVE, "Most speed (u/s) one hit gives a corpse bone");
        hitSpread = gEngfuncs.Cvar_Get("cl_ragdoll_hit_spread", "0.5", FCVAR_ARCHIVE, "Share of a hit that moves the whole corpse instead of the hit limb");
        boneMaxSpeed = gEngfuncs.Cvar_Get("cl_ragdoll_bone_maxspeed", "350", FCVAR_ARCHIVE, "Hits never push a corpse bone faster than this (u/s)");
        gEngfuncs.Cmd_AddCommand("ragdoll_status", R_RagdollStatus, "Report corpse physics bodies and joint error");
        gEngfuncs.Cmd_AddCommand("ragdoll_impulse",R_RagdollImpulse,"Apply a local corpse hit impulse");
        gEngfuncs.Cmd_AddCommand("ragdoll_blast",R_RagdollBlast,"Push physical remains away from a visible explosion");
        gEngfuncs.Cmd_AddCommand("ragdoll_remove_arm",R_RagdollRemoveGroup,"Remove cop pilot arm colliders");
        gEngfuncs.Cmd_AddCommand("ragdoll_remove_part",R_RagdollRemovePart,"Remove a detached head or limb collider group");
        gEngfuncs.Cmd_AddCommand("ragdoll_bisect",R_RagdollBisectCmd,"Bisect a corpse ragdoll at the waist");
        gEngfuncs.Cmd_AddCommand("ragdoll_hold",R_RagdollPartUse,"Carry a local detached part with collision");
        gEngfuncs.Cmd_AddCommand("ragdoll_throw",R_RagdollPartUse,"Release and throw a local detached part");
        gEngfuncs.Cmd_AddCommand("ragdoll_rotate",R_RagdollRotateHeld,"Rotate a held body with mouse drag");
        bpEnable = gEngfuncs.Cvar_Get("r_blood_pool", "1", FCVAR_ARCHIVE, "Pools of blood spread under corpses");
        bpSize = gEngfuncs.Cvar_Get("r_blood_pool_size", "1", FCVAR_ARCHIVE, "Blood pool size multiplier");
        bpTime = gEngfuncs.Cvar_Get("r_blood_pool_time", "45", FCVAR_ARCHIVE, "Seconds for a blood pool to mostly spread");
        bpDelay = gEngfuncs.Cvar_Get("r_blood_pool_delay", "2", FCVAR_ARCHIVE, "Seconds a corpse must lie still before blood pools");
        bpWet = gEngfuncs.Cvar_Get("r_blood_pool_wet", "0.85", FCVAR_ARCHIVE, "How glossy and liquid blood pools look");
        registered = 1;
    }
}
void R_RagdollNewMap(void) {
    heldPartEntity=0;
    memset(pendingBisects,0,sizeof(pendingBisects));
    memset(actorColliders,0,sizeof(actorColliders));
    matrix3x4 identity;
    RD_Reset();
    memset(poses, 0, sizeof(poses)); memset(brushes, 0, sizeof(brushes));
    R_SkelNewMap();
    mapReady = 0;
    R_BloodPoolsReset();
    R_RagdollInit();
    if (!enabled->value || !WORLDMODEL) return;
    Matrix3x4_LoadIdentity(identity);
    {
        char map[MAX_QPATH]; COM_FileBase(WORLDMODEL->name,map);
        if (Q_strcmp(map,restoredMap)) { restoredCount=0; restoredMap[0]=0; }
    }
    RD_SetWaterQuery(R_RagdollWater);
    R_RagdollMesh(0, WORLDMODEL, identity, 0);
    mapReady = 1;
}
void R_RagdollShutdown(void) {
    RD_Reset(); mapReady = 0;
    memset(poses, 0, sizeof(poses)); memset(brushes, 0, sizeof(brushes));
    if (registered) { gEngfuncs.Cmd_RemoveCommand("ragdoll_status"); gEngfuncs.Cmd_RemoveCommand("ragdoll_impulse"); gEngfuncs.Cmd_RemoveCommand("ragdoll_remove_arm"); gEngfuncs.Cmd_RemoveCommand("ragdoll_remove_part"); gEngfuncs.Cmd_RemoveCommand("ragdoll_bisect"); }
    if (registered) {gEngfuncs.Cmd_RemoveCommand("ragdoll_hold");gEngfuncs.Cmd_RemoveCommand("ragdoll_throw");}
    if (registered)gEngfuncs.Cmd_RemoveCommand("ragdoll_rotate");
    if (registered)gEngfuncs.Cmd_RemoveCommand("ragdoll_blast");
    restoredCount=0; restoredMap[0]=0;
    registered = 0; enabled = debug = NULL; hitScale = hitMax = hitSpread = boneMaxSpeed = NULL;
}
void R_RagdollFrame(void) {
    int i, count;
    if (!enabled || !enabled->value) {
        heldPartEntity=0;
        if (mapReady) RD_FreezeAll(gpGlobals->time);
        for(i=1;i<RD_BRUSH_LIMIT;++i)if(actorColliders[i]) {RD_RemoveActor(i);actorColliders[i]=0;}
        return;
    }
    if (!RI.drawWorld || !ENGINE_GET_PARM(PARM_LOCAL_GAME)) return;
    if (!mapReady) R_RagdollNewMap();
    count = (int)ENGINE_GET_PARM(PARM_NUMENTITIES);
    // Keep doors, elevators and trains as kinematic collision meshes.
    for (i = 1; i < count && i < RD_BRUSH_LIMIT; ++i) {
        cl_entity_t *e = gEngfuncs.GetEntityByIndex(i);
        matrix3x4 transform;
        cl_entity_t *player=gEngfuncs.GetLocalPlayer();
        if(e && !e->player && e->model && e->model->type==mod_studio &&
            e->curstate.iuser4==RD_MARKER && !e->curstate.iuser3 &&
            e->curstate.solid!=SOLID_NOT && e->curstate.solid!=SOLID_TRIGGER &&
            !(e->curstate.effects & EF_NODRAW) &&
            (!player || player->curstate.messagenum<=0 || e->curstate.messagenum==player->curstate.messagenum)) {
            vec3_t lo,hi;VectorAdd(e->origin,e->curstate.mins,lo);VectorAdd(e->origin,e->curstate.maxs,hi);
            RD_ActorBounds(i,lo,hi);actorColliders[i]=1;
        } else if(actorColliders[i]) {RD_RemoveActor(i);actorColliders[i]=0;}
        if (!e || !e->model || e->model->type != mod_brush || e->curstate.solid == SOLID_NOT || e->curstate.solid == SOLID_TRIGGER) {
            if (brushes[i]) { RD_RemoveMesh(i); brushes[i] = NULL; }
            continue;
        }
        Matrix3x4_CreateFromEntity(transform, e->angles, e->origin, 1);
        if (brushes[i] != e->model) {
            R_RagdollMesh(i, e->model, transform, 1); brushes[i] = e->model;
        } else RD_MoveMesh(i, transform);
    }
    for(i=count;i<RD_BRUSH_LIMIT;++i)if(i>0 && actorColliders[i]) {RD_RemoveActor(i);actorColliders[i]=0;}
    // Fullpacked dead actors carry fresh snapshots even outside the PVS.
    // Retire undrawn restored records too, so deleted corpses cannot consume the budget.
    {
        cl_entity_t *player=gEngfuncs.GetLocalPlayer();
        if(player && player->curstate.messagenum>0) for(i=0;i<restoredCount;++i) if(restored[i].entity) {
            cl_entity_t *e=gEngfuncs.GetEntityByIndex(restored[i].entity);
            if(!e || e->curstate.messagenum!=player->curstate.messagenum || e->curstate.iuser4!=RD_MARKER ||
                e->curstate.iuser3!=2 || (e->curstate.effects & EF_NODRAW)) restored[i].entity=0;
        }
    }
    // Remove simulation on gibbing, entity-slot reuse, resurrection or a new death token.
    for (i = 0; i < RD_POSE_CACHE; ++i) if (poses[i].entity) {
        cl_entity_t *e = gEngfuncs.GetEntityByIndex(poses[i].entity);
        cl_entity_t *player = gEngfuncs.GetLocalPlayer();
        if (!R_PhysicsEntity(e) || !e->model || (e->curstate.effects & EF_NODRAW) ||
            (RD_BodyCount(poses[i].entity) && poses[i].model != e->model) ||
            (RD_BodyCount(poses[i].entity) && player && e->curstate.messagenum != player->curstate.messagenum) ||
            (RD_BodyCount(poses[i].entity) && (!e->curstate.iuser3 || !RD_Has(e->index, e->curstate.fuser4)))) {
            RD_Remove(poses[i].entity); memset(&poses[i], 0, sizeof(poses[i]));
        }
    }
    for(i=0;i<RD_POSE_CACHE;++i) if(poses[i].entity) R_RagdollApplyMissingParts(gEngfuncs.GetEntityByIndex(poses[i].entity),&poses[i]);
    // Use the rendered camera each frame, independent of server tick latency.
    // The server still authorizes the holder, drop/throw and loss-of-holder timeout.
    if(heldPartEntity) {
        if(gpGlobals->time>heldPartDeadline || !RD_Has(heldPartEntity,heldPartToken))heldPartEntity=0;
        else {
            vec3_t target,forward;AngleVectors(RI.viewangles,forward,NULL,NULL);
            VectorMA(RI.vieworg,64,forward,target);
            RD_HoldProp(heldPartEntity,heldPartToken,target);
        }
    }
    {
        PROF_BEGIN(stepStart);
        RD_Step(gpGlobals->time, gEngfuncs.pfnGetMoveVars()->gravity);
        PROF_END(PROF_RAGDOLL, stepStart);
    }
}
static rd_cache *R_RagdollCache(cl_entity_t *e) {
    int i, oldest = -1;
    for (i = 0; i < RD_POSE_CACHE; ++i) {
        if (poses[i].entity == e->index) return &poses[i];
        // Never evict the cache entry that owns a simulated corpse.
        if (!RD_BodyCount(poses[i].entity) && (oldest < 0 || poses[i].time < poses[oldest].time)) oldest = i;
    }
    return oldest < 0 ? NULL : &poses[oldest];
}
void R_RagdollBones(cl_entity_t *e, studiohdr_t *header, matrix3x4 *pose) {
    rd_cache *cache;
    int i;
    if (!enabled || !enabled->value || !mapReady || !R_PhysicsEntity(e) || e->player ||
        !RI.drawWorld || header->numbones < 1 || header->numbones > RD_MAX_BONES) return;
    cache = R_RagdollCache(e);
    if (!cache) return;
    if (!e->curstate.iuser3) {
        cache->entity = e->index; cache->model = e->model; cache->time = gpGlobals->time;
        cache->count = header->numbones; VectorCopy(e->origin, cache->origin);
        memcpy(cache->pose, pose, header->numbones * sizeof(matrix3x4));
        return;
    }
    if (!RD_Has(e->index, e->curstate.fuser4)) {
        cache->appliedModel=NULL;
        rd_bone bones[RD_MAX_BONES]; rd_hitbox boxes[256];
        mstudiobone_t *mdlBones = (mstudiobone_t *)((byte *)header + header->boneindex);
        mstudiobbox_t *mdlBoxes = (mstudiobbox_t *)((byte *)header + header->hitboxindex);
        matrix3x4 initial[RD_MAX_BONES];
        int recent = cache->entity == e->index && cache->count == header->numbones && gpGlobals->time - cache->time < 0.5;
        if (header->numhitboxes < 0 || header->numhitboxes > 256 || (!header->numhitboxes && e->curstate.iuser4==RD_MARKER)) return;
        // Headless models may replace the live model at the lethal hit. Reuse
        // the live pose only when the bone hierarchy matches as well as its size.
        if (recent && cache->model != e->model) {
            studiohdr_t *old = (studiohdr_t *)gEngfuncs.Mod_Extradata(mod_studio, cache->model);
            mstudiobone_t *oldBones = old ? (mstudiobone_t *)((byte *)old + old->boneindex) : NULL;
            if (!old || old->numbones != header->numbones) recent = 0;
            for (i = 0; recent && i < header->numbones; ++i)
                if (oldBones[i].parent != mdlBones[i].parent || Q_strcmp(oldBones[i].name, mdlBones[i].name)) recent = 0;
        }
        memcpy(initial, recent ? cache->pose : pose, header->numbones * sizeof(matrix3x4));
        if (recent) for (i = 0; i < header->numbones; ++i) {
            initial[i][0][3] += e->origin[0] - cache->origin[0];
            initial[i][1][3] += e->origin[1] - cache->origin[1];
            initial[i][2][3] += e->origin[2] - cache->origin[2];
        }
        for (i = 0; i < header->numbones; ++i) { bones[i].parent = mdlBones[i].parent; Q_strncpy(bones[i].name, mdlBones[i].name, 32); }
        for (i = 0; i < header->numhitboxes; ++i) {
            boxes[i].bone = mdlBoxes[i].bone; boxes[i].group = mdlBoxes[i].group;
            VectorCopy(mdlBoxes[i].bbmin, boxes[i].mins); VectorCopy(mdlBoxes[i].bbmax, boxes[i].maxs);
        }
        {
            int b;
            mstudiobodyparts_t *parts=(mstudiobodyparts_t *)((byte *)header+header->bodypartindex);
            for(b=0;b<header->numbodyparts;++b) {
                mstudiomodel_t *models=(mstudiomodel_t *)((byte *)header+parts[b].modelindex);
                int selected;
                if(parts[b].base<=0 || parts[b].nummodels<=0 || e->curstate.body<0) return;
                selected=(e->curstate.body/parts[b].base)%parts[b].nummodels;
                RD_FitFootHitboxes(header->numbones,bones,models[selected].numverts,
                    R_RagdollVertices(header,&models[selected]),
                    (byte *)header+models[selected].vertinfoindex,header->numhitboxes,boxes);
            }
        }
        if(e->curstate.iuser4==RD_PROP_MARKER || e->curstate.iuser4==RD_GRENADE_MARKER) {
            // Build a single convex rigid collider from the visible mesh in root-bone space.
            // Other bones retain their local pose; the complete limb moves as one prop.
            vec3_t points[8192],world;
            int pointCount=0,b,m,v;
            mstudiobodyparts_t *parts=(mstudiobodyparts_t *)((byte *)header+header->bodypartindex);
            for(b=0;b<header->numbodyparts;++b) {
                mstudiomodel_t *models=(mstudiomodel_t *)((byte *)header+parts[b].modelindex);
                if(parts[b].base<=0 || parts[b].nummodels<=0 || e->curstate.body<0) return;
                m=(e->curstate.body/parts[b].base)%parts[b].nummodels;
                const vec3_t *vertices=R_RagdollVertices(header,&models[m]);
                byte *vertexBones=(byte *)header+models[m].vertinfoindex;
                if(models[m].numverts>8192-pointCount) return;
                for(v=0;v<models[m].numverts;++v) {
                    if(vertexBones[v]>=header->numbones) return;
                    Matrix3x4_VectorTransform(initial[vertexBones[v]],vertices[v],world);
                    Matrix3x4_VectorITransform(initial[0],world,points[pointCount++]);
                }
            }
            if(e->curstate.iuser4==RD_GRENADE_MARKER) {
                if(!RD_CreateGrenade(e->index,e->curstate.fuser4,header->numbones,bones,initial,
                    pointCount,points,e->curstate.vuser4,e->curstate.vuser3))return;
            } else if(!RD_CreateProp(e->index,e->curstate.fuser4,header->numbones,bones,initial,
                pointCount,points,e->curstate.vuser4,e->curstate.vuser3)) return;
            cache->entity=e->index;cache->model=e->model;cache->count=header->numbones;
            RD_Pose(e->index,pose,header->numbones);
            return;
        }
        int loaded=0;
        if (e->curstate.iuser3==2) for (i=0;i<restoredCount;++i) {
            if (restored[i].entity==e->index && restored[i].rig==R_RagdollRig(header) &&
                !Q_strcmp(restored[i].model,e->model->name) && restored[i].state.count==header->numbones) {
                loaded=RD_Restore(e->index,e->curstate.fuser4,bones,header->numhitboxes,boxes,&restored[i].state);
                restored[i].entity=0;
                break;
            }
        }
        if (!loaded) {
            int pending=0;
            for(i=0;i<restoredCount;++i) if(restored[i].entity && !RD_BodyCount(restored[i].entity)) ++pending;
            if(e->curstate.iuser3!=2 && RD_CorpseCount()+pending>=RD_MAX_CORPSES) return;
            vec3_t zero={0,0,0};
            if (!RD_Create(e->index, e->curstate.fuser4, header->numbones, bones, header->numhitboxes, boxes,
                initial, e->curstate.iuser3==2?zero:e->curstate.vuser4, e->curstate.iuser2)) return;
            if (e->curstate.iuser3==2) RD_RestoreLegacy(e->index);
        }
        cache->entity = e->index; cache->model = e->model; cache->count = header->numbones;
        R_RagdollApplyHeld(e->index);
        R_RagdollApplyPendingBisect(e, header);
        if (debug->value) gEngfuncs.Con_Printf("Ragdoll created: entity %d model %s, %d bodies\n", e->index, e->model->name, RD_BodyCount(e->index));
    }
    R_RagdollApplyMissingParts(e,cache);
    RD_Pose(e->index, pose, header->numbones);
}
int R_RagdollBounds(cl_entity_t *e, vec3_t mins, vec3_t maxs) {
    return mapReady && R_PhysicsEntity(e) && e->curstate.iuser3 &&
        RD_Has(e->index, e->curstate.fuser4) && RD_Bounds(e->index, mins, maxs);
}

int R_RagdollApplyPose(cl_entity_t *e,studiohdr_t *header,matrix3x4 *pose) {
    return mapReady && R_PhysicsEntity(e) && e->curstate.iuser3 &&
        RD_Has(e->index,e->curstate.fuser4) && RD_Pose(e->index,pose,header->numbones);
}
static int R_RagdollWater(const float *bottom,float *surface) {
    vec3_t p; float lo,hi; int i;
    mleaf_t *leaf;
    if(!WORLDMODEL) return 0;
    VectorCopy(bottom,p); leaf=gEngfuncs.Mod_PointInLeaf(p,WORLDMODEL->nodes);
    if(leaf->contents!=CONTENTS_WATER && leaf->contents!=CONTENTS_SLIME) return 0;
    lo=p[2]; hi=lo;
    // Find the top of this vertical liquid column, then refine its surface.
    for(i=0;i<64;++i) {
        hi+=32; p[2]=hi; leaf=gEngfuncs.Mod_PointInLeaf(p,WORLDMODEL->nodes);
        if(leaf->contents!=CONTENTS_WATER && leaf->contents!=CONTENTS_SLIME) break;
        lo=hi;
    }
    if(i==64) { *surface=hi; return 1; }
    for(i=0;i<12;++i) {
        p[2]=(lo+hi)*0.5f; leaf=gEngfuncs.Mod_PointInLeaf(p,WORLDMODEL->nodes);
        if(leaf->contents==CONTENTS_WATER || leaf->contents==CONTENTS_SLIME) lo=p[2]; else hi=p[2];
    }
    *surface=(lo+hi)*0.5f; return 1;
}

/* Blood pools: once a corpse comes to rest, a pool of liquid blood spreads out under it.
   Each pool is three projected decals (rotated, offset, spreading at different rates) so the
   outline grows unevenly; they use the blood decals' color and liquid finish. */
#define BP_MAX 48
#define BP_LAYERS 1
typedef struct {
    int    entity;          /* corpse feeding it; 0 once it stopped */
    float  token;
    vec3_t centre;          /* on the floor */
    float  radius;          /* full size */
    double start;           /* when it began to spread */
    double stopped;         /* when the corpse left it (0: still feeding) */
    float  stopScale;       /* growth reached when it stopped */
    float  rot[BP_LAYERS], ofs[BP_LAYERS][2], rate[BP_LAYERS];
    int    tex[BP_LAYERS];
} bloodpool_t;
typedef struct { int entity; float token; vec3_t last; double still; } bp_watch_t;
static bloodpool_t pools[BP_MAX];
static bp_watch_t  watch[RD_POSE_CACHE];
static int poolTextures[3];
static int poolFrame = -1;
static void R_BloodPoolsReset(void) {
    int i; char name[64];
    memset(pools, 0, sizeof(pools)); memset(watch, 0, sizeof(watch));
    for (i = 0; i < 3; ++i) {
        Q_snprintf(name, sizeof(name), "sprites/fx/blood_pool%d.png", i);
        poolTextures[i] = GL_LoadTexture(name, NULL, 0, 0);
    }
    if (debug && debug->value) gEngfuncs.Con_Printf("blood pools: textures %d %d %d\n", poolTextures[0], poolTextures[1], poolTextures[2]);
}
static float BP_Rand(unsigned int *seed) { *seed = *seed * 1664525u + 1013904223u; return (float)((*seed >> 8) & 0xFFFF) / 65535.0f; }
static bloodpool_t *BP_New(int entity, float token, const vec3_t centre, float radius) {
    int i, oldest = 0; unsigned int seed = (unsigned int)(entity * 7919 + (int)(centre[0] * 13.0f) + (int)(centre[1] * 31.0f));
    bloodpool_t *bp;
    for (i = 0; i < BP_MAX; ++i) {
        if (!pools[i].start) { oldest = i; break; }
        if (pools[i].start < pools[oldest].start) oldest = i;
    }
    bp = &pools[oldest]; memset(bp, 0, sizeof(*bp));
    bp->entity = entity; bp->token = token; VectorCopy(centre, bp->centre); bp->radius = radius;
    bp->start = gpGlobals->time;
    for (i = 0; i < BP_LAYERS; ++i) {
        bp->rot[i] = BP_Rand(&seed) * 6.2831853f;
        bp->ofs[i][0] = (BP_Rand(&seed) - 0.5f) * radius * 0.5f;
        bp->ofs[i][1] = (BP_Rand(&seed) - 0.5f) * radius * 0.5f;
        bp->rate[i] = 0.6f + 0.8f * BP_Rand(&seed);
        bp->tex[i] = (int)(BP_Rand(&seed) * 2.999f);
    }
    return bp;
}
/* corpses that have settled start a pool; one that is dragged away leaves it and starts a new one */
static void R_BloodPoolsTrack(void) {
    int i, j;
    for (i = 0; i < RD_POSE_CACHE; ++i) {
        cl_entity_t *e; vec3_t lo, hi, c; bp_watch_t *w = &watch[i]; float size;
        if (!poses[i].entity || !RD_BodyCount(poses[i].entity)) { w->entity = 0; continue; }
        e = gEngfuncs.GetEntityByIndex(poses[i].entity);
        if (!e || !RD_Bounds(e->index, lo, hi)) { w->entity = 0; continue; }
        c[0] = (lo[0] + hi[0]) * 0.5f; c[1] = (lo[1] + hi[1]) * 0.5f; c[2] = lo[2];
        if (w->entity != e->index || w->token != e->curstate.fuser4) {
            w->entity = e->index; w->token = e->curstate.fuser4; VectorCopy(c, w->last); w->still = gpGlobals->time;
        }
        if (VectorDistance(c, w->last) > 2.0f) { VectorCopy(c, w->last); w->still = gpGlobals->time; }
        /* the pool this corpse feeds */
        for (j = 0; j < BP_MAX; ++j) if (pools[j].entity == e->index && pools[j].token == w->token) break;
        if (j < BP_MAX) {
            vec3_t d; VectorSubtract(c, pools[j].centre, d); d[2] = 0;
            if (DotProduct(d, d) > 24.0f * 24.0f) { pools[j].entity = 0; pools[j].stopped = gpGlobals->time; }
            else continue;
        }
        if (gpGlobals->time - w->still < Q_max(0.0f, bpDelay->value)) continue;
        size = Q_max(hi[0] - lo[0], hi[1] - lo[1]);
        {
            /* the floor under the body: a world trace from its middle */
            vec3_t from, to; pmtrace_t trace;
            VectorSet(from, c[0], c[1], hi[2] + 2.0f); VectorSet(to, c[0], c[1], lo[2] - 48.0f);
            trace = gEngfuncs.CL_TraceLine(from, to, PM_WORLD_ONLY);
            if (trace.fraction >= 1.0f || trace.allsolid) continue;
            VectorCopy(trace.endpos, c);
        }
        BP_New(e->index, w->token, c, bound(18.0f, size * 0.32f + 8.0f, 40.0f));
        if (debug->value) gEngfuncs.Con_Printf("blood pool: entity %d at %.0f %.0f %.0f size %.0f\n", e->index, c[0], c[1], c[2], size);
    }
    /* corpses that are gone stop feeding their pool */
    for (j = 0; j < BP_MAX; ++j) if (pools[j].entity) {
        int found = 0;
        for (i = 0; i < RD_POSE_CACHE; ++i) if (watch[i].entity == pools[j].entity && watch[i].token == pools[j].token) { found = 1; break; }
        if (!found) { pools[j].entity = 0; pools[j].stopped = gpGlobals->time; }
    }
}
void R_BloodPoolsDraw(void) {
#if XASH_RAYTRACING
    int i, k; float tau;
    if (!bpEnable || !bpEnable->value || !mapReady || !RI.drawWorld) return;
    if (poolFrame == tr.realframecount) return; /* once a frame, not per view pass */
    poolFrame = tr.realframecount;
    R_BloodPoolsTrack();
    tau = Q_max(1.0f, bpTime->value) / 3.0f;
    for (i = 0; i < BP_MAX; ++i) {
        bloodpool_t *bp = &pools[i];
        double until; float age;
        if (!bp->start) continue;
        /* a pool the corpse left keeps the size it had */
        until = bp->stopped ? bp->stopped : gpGlobals->time;
        age = (float)(until - bp->start);
        for (k = 0; k < BP_LAYERS; ++k) {
            const gl_texture_t *tex = poolTextures[bp->tex[k]] > 0 ? R_GetTexture(poolTextures[bp->tex[k]]) : NULL;
            float g = 1.0f - expf(-age * bp->rate[k] / tau);
            float r = bp->radius * Q_max(0.0f, bpSize->value) * (0.05f + 0.95f * g);
            float cs = cosf(bp->rot[k]), sn = sinf(bp->rot[k]);
            float ox = 0.0f, oy = 0.0f;
            RgDecalUploadInfo info;
            if (!tex || !tex->name[0] || r < 1.0f) continue;
            memset(&info, 0, sizeof(info));
            /* a flat box on the floor: 2r wide, 10 units tall (5 below and above the resting point) */
            info.transform.matrix[0][0] = cs * 2.0f * r; info.transform.matrix[0][1] = -sn * 2.0f * r; info.transform.matrix[0][2] = 0;
            info.transform.matrix[1][0] = sn * 2.0f * r; info.transform.matrix[1][1] =  cs * 2.0f * r; info.transform.matrix[1][2] = 0;
            info.transform.matrix[2][0] = 0;             info.transform.matrix[2][1] = 0;              info.transform.matrix[2][2] = 6.0f;
            info.transform.matrix[0][3] = bp->centre[0] + ox;
            info.transform.matrix[1][3] = bp->centre[1] + oy;
            info.transform.matrix[2][3] = bp->centre[2];
            info.pTextureName = tex->name;
            info.colorOverride = rgUtilPackColorByte4D(bpColor[0], bpColor[1], bpColor[2], 255);
            info.wetness = Q_max(0.0f, Q_min(1.0f, bpWet->value));
            {
                RgResult res = rgUploadDecal(rg_instance, &info);
                static double nextLog;
                if (debug->value && gpGlobals->time > nextLog) {
                    nextLog = gpGlobals->time + 1.0;
                    gEngfuncs.Con_Printf("blood pool draw: %s r %.1f at %.0f %.0f %.0f -> %d\n", info.pTextureName, r,
                        info.transform.matrix[0][3], info.transform.matrix[1][3], info.transform.matrix[2][3], (int)res);
                }
            }
        }
    }
#endif
}
