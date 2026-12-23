/* Reader-side, bounded visibility classification. Queries use the published
   LOS geometry only; the render thread never traces or reads game memory. */
#ifndef RR_VISIBILITY_H
#define RR_VISIBILITY_H
#include <math.h>
#include <string.h>
#include "rr_los.h"
typedef int (*RR_VIS_TRACE)(RR_V3 start,RR_V3 end);
typedef struct {
    uint64_t object;int id,state;uint32_t updated,seen;
    RR_V3 camera,feet,head;
} RR_VIS_ENTRY;
typedef struct {uint64_t world,revision;RR_VIS_ENTRY entries[RR_MAX_PLAYERS];} RR_VIS_CACHE;
/* Geometry can change while the camera and both players stand still. */
static void rr_visibility_bind(RR_VIS_CACHE* cache,uint64_t world,uint64_t revision){
    if(cache&&(cache->world!=world||cache->revision!=revision)){
        memset(cache,0,sizeof(*cache));cache->world=world;cache->revision=revision;
    }
}
static float rr_vis_distance2(RR_V3 a,RR_V3 b){float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
static int rr_vis_point(RR_V3 p){return isfinite(p.x)&&isfinite(p.y)&&isfinite(p.z);}
static int rr_visibility_update(RR_VIS_CACHE* cache,RR_PLAYER* players,int count,
    const RR_CAMERA* camera,uint64_t world,uint32_t now,int enabled,RR_VIS_TRACE trace){
    int rays=0;
    if(!cache||!players||count<0)return 0;
    if(count>RR_MAX_PLAYERS)count=RR_MAX_PLAYERS;
    for(int i=0;i<count;++i)players[i].visibility=RR_VIS_UNKNOWN;
    if(!enabled||!world||!camera||!camera->valid||!rr_vis_point(camera->pos)||!trace){
        if(cache->world)memset(cache,0,sizeof(*cache));return 0;
    }
    if(cache->world!=world){memset(cache,0,sizeof(*cache));cache->world=world;}
    for(int i=0;i<count;++i){
        RR_PLAYER* p=players+i;
        if(!p->valid||p->is_vehicle||p->is_loot||!p->addr)continue;
        if(p->local){p->visibility=RR_VIS_VISIBLE;continue;}
        if(!rr_vis_point(p->pos)||!rr_vis_point(p->head))continue;
        float height2=rr_vis_distance2(p->head,p->pos);
        if(height2<.01f||height2>9.0f)continue;
        RR_VIS_ENTRY* slot=&cache->entries[0];int matched=0;
        for(int j=0;j<RR_MAX_PLAYERS;++j){
            RR_VIS_ENTRY* candidate=cache->entries+j;
            if(candidate->object==p->addr&&candidate->id==p->id){slot=candidate;matched=1;break;}
            if(!candidate->object || (slot->object&&now-candidate->seen>now-slot->seen))slot=candidate;
        }
        if(matched&&now-slot->updated<60&&
           rr_vis_distance2(slot->camera,camera->pos)<.0004f&&
           rr_vis_distance2(slot->feet,p->pos)<.0004f&&rr_vis_distance2(slot->head,p->head)<.0004f){
            slot->seen=now;p->visibility=slot->state;continue;
        }
        int blocked=0,clear=0;
        const float sample[]={1.0f,.60f,.32f};
        for(int j=0;j<3;++j){
            RR_V3 end={p->pos.x+(p->head.x-p->pos.x)*sample[j],
                       p->pos.y+(p->head.y-p->pos.y)*sample[j],
                       p->pos.z+(p->head.z-p->pos.z)*sample[j]};
            int result=trace(camera->pos,end);++rays;
            if(result==RR_LOS_CLEAR){clear=1;break;}
            if(result==RR_LOS_BLOCKED)++blocked;
        }
        slot->object=p->addr;slot->id=p->id;slot->updated=slot->seen=now;
        slot->camera=camera->pos;slot->feet=p->pos;slot->head=p->head;
        slot->state=clear?RR_VIS_VISIBLE:(blocked==3?RR_VIS_OCCLUDED:RR_VIS_UNKNOWN);
        p->visibility=slot->state;
    }
    return rays;
}
#endif
