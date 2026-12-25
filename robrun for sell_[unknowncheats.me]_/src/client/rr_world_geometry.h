/* Native layouts checked against UnityPlayer's complete getter/lookup signatures.
 * No engine calls or writes: match an actual MeshFilter ID to original assets. */
#ifndef RR_WORLD_GEOMETRY_H
#define RR_WORLD_GEOMETRY_H
#include "rr_world_mesh.h"
#include "rr_unity.h"
#include "rr_world_unity_layout.h"
typedef struct {float p[4],q[4],s[4];} RR_WM_TRS;
typedef struct {uint64_t h,matrices,parents,pointers;int count;DWORD at;RR_WM_TRS* trs;int* parent;uint64_t* native;} RR_WM_TREE;
static RR_WM_TREE wm_trees[4];static uint32_t wm_pid;static uint64_t wm_lookup;
static int rr_wm_native_ready(void){
    if(wm_pid==g_rr_pid&&PL(wm_lookup))return rr_wm_initialize();uint64_t module;uint32_t size;unsigned char bytes[sizeof(rr_wm_getter_signature)];
    if(!rr_module("UnityPlayer.dll",&module,&size)||size<RR_WM_LOOKUP_RVA+sizeof(rr_wm_lookup_signature)||
       !rr_read(module+RR_WM_GETTER_RVA,bytes,sizeof(bytes))||memcmp(bytes,rr_wm_getter_signature,sizeof(bytes)))return 0;
    unsigned char lookup[sizeof(rr_wm_lookup_signature)];if(!rr_read(module+RR_WM_LOOKUP_RVA,lookup,sizeof(lookup))||memcmp(lookup,rr_wm_lookup_signature,sizeof(lookup)))return 0;
    int delta;memcpy(&delta,bytes+0x1d,4);uint64_t map=rr_u64(module+RR_WM_GETTER_RVA+0x21+delta);if(!PL(map))return 0;
    wm_lookup=map;wm_pid=g_rr_pid;for(int i=0;i<4;++i)wm_trees[i].at=0;return rr_wm_initialize();
}
static uint64_t rr_wm_native_mesh(uint32_t id){
    uint32_t mask=(uint32_t)rr_i32(wm_lookup+8),hash=id*0x9e3779b1u,offset=hash&mask;uint64_t data=rr_u64(wm_lookup);
    if(!id||!PL(data)||(mask&7)||mask<8||mask>0x7ffffff8u||((mask+8)&(mask+7)))return 0;
    for(unsigned step=8;step<=512;step+=8){uint64_t row=data+(uint64_t)offset*3;unsigned char bytes[24];if(!rr_read(row,bytes,24))return 0;uint32_t actual,key;uint64_t mesh;memcpy(&actual,bytes,4);memcpy(&key,bytes+8,4);memcpy(&mesh,bytes+16,8);
        if(actual==(hash&0xfffffffcu)&&key==id)return PL(mesh)?mesh:0;if(actual==0xffffffffu)return 0;offset=(offset+step)&mask;
    }return 0;
}
static int rr_wm_read_array(uint64_t address,void* output,size_t bytes){for(size_t at=0;at<bytes;){size_t count=bytes-at;if(count>0x10000)count=0x10000;if(!rr_read(address+at,(unsigned char*)output+at,count))return 0;at+=count;}return 1;}
static RR_WM_TREE* rr_wm_tree(uint64_t native){
    uint64_t h=rr_u64(native+0x28);int count=rr_i32(h+0x10),index=rr_i32(native+0x30);if(!PL(h)||count<1||count>65536||index<0||index>=count)return NULL;
    DWORD now=GetTickCount();int slot=0;for(int i=0;i<4;++i){if(wm_trees[i].h==h){slot=i;break;}if(!wm_trees[i].at||now-wm_trees[i].at>now-wm_trees[slot].at)slot=i;}
    RR_WM_TREE* t=wm_trees+slot;uint64_t arrays[4];if(!rr_read(h+0x18,arrays,sizeof(arrays))||!PL(arrays[0])||!PL(arrays[1])||!PL(arrays[3])||rr_u64(arrays[3]+(uint64_t)index*8)!=native)return NULL;
    if(t->h==h&&t->count==count&&t->matrices==arrays[0]&&t->parents==arrays[1]&&t->pointers==arrays[3]&&t->at&&now-t->at<200)return t;
    if(t->count!=count||!t->trs||!t->parent||!t->native){free(t->trs);free(t->parent);free(t->native);t->trs=malloc((size_t)count*sizeof(*t->trs));t->parent=malloc((size_t)count*4);t->native=malloc((size_t)count*8);t->count=count;}
    t->at=0;if(!t->trs||!t->parent||!t->native||!rr_wm_read_array(arrays[0],t->trs,(size_t)count*sizeof(*t->trs))||!rr_wm_read_array(arrays[1],t->parent,(size_t)count*4)||!rr_wm_read_array(arrays[3],t->native,(size_t)count*8))return NULL;
    t->h=h;t->matrices=arrays[0];t->parents=arrays[1];t->pointers=arrays[3];t->at=now;return t;
}
static int rr_wm_pose(const RR_WM_TREE* t,int index,float* out){
    float result[12]={1,0,0,0,0,1,0,0,0,0,1,0};int steps=0;
    while(index>=0&&index<t->count&&steps++<64){const RR_WM_TRS* v=t->trs+index;float norm=0;
        for(int k=0;k<4;++k){if(!isfinite(v->q[k]))return 0;norm+=v->q[k]*v->q[k];}if(norm<.9f||norm>1.1f)return 0;
        for(int k=0;k<3;++k)if(!isfinite(v->p[k])||fabsf(v->p[k])>500000||!isfinite(v->s[k])||fabsf(v->s[k])<.00001f||fabsf(v->s[k])>100)return 0;
        float x=v->q[0],y=v->q[1],z=v->q[2],w=v->q[3];
        float m[12]={(1-2*y*y-2*z*z)*v->s[0],(2*x*y-2*z*w)*v->s[1],(2*x*z+2*y*w)*v->s[2],v->p[0],(2*x*y+2*z*w)*v->s[0],(1-2*x*x-2*z*z)*v->s[1],(2*y*z-2*x*w)*v->s[2],v->p[1],(2*x*z-2*y*w)*v->s[0],(2*y*z+2*x*w)*v->s[1],(1-2*x*x-2*y*y)*v->s[2],v->p[2]},next[12];
        for(int r=0;r<3;++r)for(int c=0;c<4;++c){float value=c==3?m[r*4+3]:0;for(int k=0;k<3;++k)value+=m[r*4+k]*result[k*4+c];next[r*4+c]=value;}memcpy(result,next,sizeof(result));index=t->parent[index];
    }if(index!=-1)return 0;memcpy(out,result,sizeof(result));return 1;
}
static RR_V3 rr_wm_point(const float* m,RR_V3 v){return (RR_V3){m[0]*v.x+m[1]*v.y+m[2]*v.z+m[3],m[4]*v.x+m[5]*v.y+m[6]*v.z+m[7],m[8]*v.x+m[9]*v.y+m[10]*v.z+m[11]};}
static int rr_world_geometry_capture(uint64_t go,RR_V3 origin,RR_WORLD_SHAPE* out){
    memset(out,0,sizeof(*out));if(!PL(go)||!rr_wm_native_ready())return 0;uint64_t array=rr_u64(go+0x20),transform=rr_u64(array+8);if(!PL(array)||rr_u64(transform+0x20)!=go)return 0;
    RR_WM_TREE* t=rr_wm_tree(transform);if(!t)return 0;int root=rr_i32(transform+0x30);out->low=(RR_V3){INFINITY,INFINITY,INFINITY};out->high=(RR_V3){-INFINITY,-INFINITY,-INFINITY};
    for(int i=0;i<t->count&&out->parts<RR_WORLD_SHAPE_PARTS;++i){int p=i,depth=0;while(p!=root&&p>=0&&p<t->count&&depth++<64)p=t->parent[p];if(p!=root)continue;
        uint64_t child=rr_u64(t->native[i]+0x20);char object_name[96]={0};if(!PL(child)||!ascii_at(rr_u64(child+0x50),object_name,sizeof(object_name)))continue;
        if(strstr(object_name,"Vfx")||strstr(object_name,"VFX")||strstr(object_name,"Decal")||strstr(object_name,"LOD1")||strstr(object_name,"LOD2")||strstr(object_name,"LOD3")||strstr(object_name,"LOD_1")||strstr(object_name,"LOD_2")||strstr(object_name,"LOD_3"))continue;
        uint64_t components=rr_u64(child+0x20);int count=rr_i32(child+0x30);if(!PL(components)||count<1||count>64)continue;
        for(int c=0;c<count&&out->parts<RR_WORLD_SHAPE_PARTS;++c){uint64_t row=components+(uint64_t)c*16,native=rr_u64(row+8);if(((uint32_t)rr_i32(row)&0xffff)!=0x63||!PL(native)||rr_u64(native+0x20)!=child||rr_i32(native+0x30)!=33)continue;
            uint64_t mesh=rr_wm_native_mesh((uint32_t)rr_i32(native+0x28));char name[96]={0};if(!PL(mesh)||!ascii_at(rr_u64(mesh+0x20),name,sizeof(name)))continue;int index=rr_wm_find(name);RR_WORLD_MESH data;RR_WORLD_PART part={0};part.mesh=index;if(!rr_wm_get(index,&data)||!rr_wm_pose(t,i,part.pose))continue;
            for(int k=0;k<8;++k){RR_V3 v={k&1?data.high[0]:data.low[0],k&2?data.high[1]:data.low[1],k&4?data.high[2]:data.low[2]};v=rr_wm_point(part.pose,v);if(!isfinite(v.x)||!isfinite(v.y)||!isfinite(v.z)||fabsf(v.x-origin.x)>20||fabsf(v.y-origin.y)>20||fabsf(v.z-origin.z)>20){memset(out,0,sizeof(*out));return 0;}out->low.x=fminf(out->low.x,v.x);out->low.y=fminf(out->low.y,v.y);out->low.z=fminf(out->low.z,v.z);out->high.x=fmaxf(out->high.x,v.x);out->high.y=fmaxf(out->high.y,v.y);out->high.z=fmaxf(out->high.z,v.z);}
            out->part[out->parts++]=part;
        }
    }
    if(rr_u64(transform+0x28)!=t->h||rr_i32(transform+0x30)!=root){memset(out,0,sizeof(*out));return 0;}return out->parts>0;
}
#endif
