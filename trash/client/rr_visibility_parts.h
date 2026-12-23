/* Geometry is queried on the reader, never in a draw call. A visible hand
   cannot promote a covered head, torso or opposite arm to visible. */
#ifndef RR_VISIBILITY_PARTS_H
#define RR_VISIBILITY_PARTS_H
#include "rr_visibility.h"
#include "rr_skeleton_topology.h"
#define RR_PART_RAY_BUDGET 512
#define RR_PART_REFRESH_MS 60u
#define RR_PART_EXPIRY_MS 160u
typedef struct {
    uint64_t object,rig;int id,mode,crouch,dead,inveh;
    uint32_t updated,seen;RR_V3 camera;
    RR_V3 points[RR_MAX_BONES];
    unsigned char bone[RR_MAX_BONES],mid[RR_MAX_BONES],used[RR_MAX_BONES];
} RR_PART_VIS_ENTRY;
typedef struct {
    uint64_t world,revision;int cursor;
    RR_PART_VIS_ENTRY entries[RR_MAX_PLAYERS];
} RR_PART_VIS_CACHE;
static void rr_visibility_parts_bind(RR_PART_VIS_CACHE* cache,uint64_t world,uint64_t revision){
    if(cache&&(cache->world!=world||cache->revision!=revision)){
        int cursor=cache->world==world?cache->cursor:0;
        memset(cache,0,sizeof(*cache));cache->world=world;cache->revision=revision;cache->cursor=cursor;
    }
}
static int rr_part_state(int result){
    return result==RR_LOS_CLEAR?RR_VIS_VISIBLE:
           result==RR_LOS_BLOCKED?RR_VIS_OCCLUDED:RR_VIS_UNKNOWN;
}
static int rr_part_links(const RR_PLAYER* p,int link,int* a,int* b){
    if(p->full_rig&&p->nbones==RR_CHAM_BONES){
        if(link>=RR_BODY_LINK_COUNT)return 0;
        *a=rr_body_links[link][0];*b=rr_body_links[link][1];return 1;
    }
    if(link+1>=p->nbones||link+1>=RR_MAX_BONES)return 0;
    *a=link;*b=link+1;return 1;
}
static int rr_part_points(const RR_PLAYER* p,RR_V3* points,unsigned char* used){
    int count=0;memset(used,0,RR_MAX_BONES);
    memcpy(points,p->bone,sizeof(p->bone));
    if(p->full_rig&&p->nbones==RR_CHAM_BONES){
        RR_V3 a=points[RR_RIG_M_HEAD_1_JNT],*b=&points[RR_RIG_M_HEAD_2_JNT];
        b->x=a.x+(b->x-a.x)*.35f;b->y=a.y+(b->y-a.y)*.35f;b->z=a.z+(b->z-a.z)*.35f;
    }
    for(int link=0,a,b;rr_part_links(p,link,&a,&b);++link){
        float length2=rr_vis_distance2(points[a],points[b]);
        if(!rr_vis_point(points[a])||!rr_vis_point(points[b])||length2<.000004f||length2>1.5625f||
           rr_vis_distance2(points[a],p->pos)>36||rr_vis_distance2(points[b],p->pos)>36)continue;
        if(!used[a]){used[a]=1;++count;}if(!used[b]){used[b]=1;++count;}
        ++count; /* midpoint is independent of both endpoints */
    }
    return count;
}
static int rr_visibility_parts_update(RR_PART_VIS_CACHE* cache,RR_PLAYER* players,int count,
    const RR_CAMERA* camera,uint64_t world,uint32_t now,int enabled,float range,RR_VIS_TRACE trace){
    int rays=0,next=-1;
    if(!cache||!players||count<0)return 0;
    if(count>RR_MAX_PLAYERS)count=RR_MAX_PLAYERS;
    for(int i=0;i<count;++i){
        players[i].visibility_parts=0;
        memset(players[i].bone_visibility,0,sizeof(players[i].bone_visibility));
        memset(players[i].limb_visibility,0,sizeof(players[i].limb_visibility));
    }
    if(!enabled||!world||!camera||!camera->valid||!rr_vis_point(camera->pos)||!trace){
        if(cache->world)memset(cache,0,sizeof(*cache));return 0;
    }
    if(cache->world!=world){memset(cache,0,sizeof(*cache));cache->world=world;}
    int start=count?cache->cursor%count:0;
    for(int offset=0;offset<count;++offset){
        int i=(start+offset)%count;RR_PLAYER* p=players+i;
        if(!p->valid||p->is_vehicle||p->is_loot||p->hidden_in_object||!p->addr||
           !rr_vis_point(p->pos)||!rr_vis_point(p->head)||p->nbones<2||p->nbones>RR_MAX_BONES)continue;
        uint32_t sampled=p->pose_sample_at?p->pose_sample_at:p->cham_sample_at;
        if(sampled&&now-sampled>200u)continue;
        float distance2=rr_vis_distance2(camera->pos,p->pos);
        if(range>0&&distance2>range*range)continue;
        /* Skip points behind the camera; rotation itself never reuses an old
           screen-space result because cached queries are in world space. */
        float facing=(p->pos.x-camera->pos.x)*camera->fwd.x+(p->pos.y-camera->pos.y)*camera->fwd.y+
                     (p->pos.z-camera->pos.z)*camera->fwd.z;
        if(facing<-.5f)continue;
        RR_V3 points[RR_MAX_BONES];unsigned char used[RR_MAX_BONES];
        int needed=rr_part_points(p,points,used);if(!needed)continue;
        int mode=p->full_rig&&p->nbones==RR_CHAM_BONES?1:2;
        if(p->local){
            for(int j=0;j<RR_MAX_BONES;++j)if(used[j])p->bone_visibility[j]=RR_VIS_VISIBLE;
            for(int j=0,a,b;rr_part_links(p,j,&a,&b);++j)if(used[a]&&used[b])p->limb_visibility[b]=RR_VIS_VISIBLE;
            p->visibility_parts=mode;continue;
        }
        RR_PART_VIS_ENTRY* slot=&cache->entries[0];int matched=0;
        for(int j=0;j<RR_MAX_PLAYERS;++j){
            RR_PART_VIS_ENTRY* candidate=&cache->entries[j];
            if(candidate->object==p->addr&&candidate->id==p->id){slot=candidate;matched=1;break;}
            if(!candidate->object||(slot->object&&now-candidate->seen>now-slot->seen))slot=candidate;
        }
        int compatible=matched&&slot->rig==p->cham_rig&&slot->mode==mode&&slot->crouch==p->crouch&&
                       slot->dead==p->dead&&slot->inveh==p->inveh&&
                       rr_vis_distance2(slot->camera,camera->pos)<.0036f&&!memcmp(slot->used,used,sizeof(used));
        int stationary=compatible&&rr_vis_distance2(slot->camera,camera->pos)<.0004f;
        for(int j=0;compatible&&j<RR_MAX_BONES;++j)
            if(used[j]){
                float motion2=rr_vis_distance2(slot->points[j],points[j]);
                if(!rr_vis_point(slot->points[j])||motion2>=.0144f)compatible=0;
                if(motion2>=.0004f)stationary=0;
            }
        /* Small animation motion requests a fresh trace, but can retain a
           recent result if another player used this frame's budget. Larger
           displacement and expiry still discard it immediately. */
        int fresh=compatible&&stationary&&now-slot->updated<RR_PART_REFRESH_MS;
        if(!fresh){
            if(next<0)next=i;
            if(needed<=RR_PART_RAY_BUDGET-rays){
                memset(slot,0,sizeof(*slot));slot->object=p->addr;slot->id=p->id;slot->rig=p->cham_rig;
                slot->mode=mode;slot->crouch=p->crouch;slot->dead=p->dead;slot->inveh=p->inveh;
                slot->camera=camera->pos;slot->updated=now;memcpy(slot->points,points,sizeof(points));memcpy(slot->used,used,sizeof(used));
                for(int j=0;j<RR_MAX_BONES;++j)if(used[j]){
                    slot->bone[j]=(unsigned char)rr_part_state(trace(camera->pos,points[j]));++rays;
                }
                for(int j=0,a,b;rr_part_links(p,j,&a,&b);++j){
                    float length2=rr_vis_distance2(points[a],points[b]);
                    if(!used[a]||!used[b]||!isfinite(length2)||length2<.000004f||length2>1.5625f)continue;
                    RR_V3 mid={(points[a].x+points[b].x)*.5f,(points[a].y+points[b].y)*.5f,(points[a].z+points[b].z)*.5f};
                    slot->mid[b]=(unsigned char)rr_part_state(trace(camera->pos,mid));++rays;
                }
                compatible=1;next=(i+1)%count;
            }
        }
        if(compatible&&now-slot->updated<RR_PART_EXPIRY_MS){
            memcpy(p->bone_visibility,slot->bone,sizeof(p->bone_visibility));
            memcpy(p->limb_visibility,slot->mid,sizeof(p->limb_visibility));p->visibility_parts=mode;
        }
        if(matched||slot->object==p->addr)slot->seen=now;
    }
    if(next>=0)cache->cursor=next;
    return rays;
}
#endif
