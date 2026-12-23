/* SDK 26726105: dynamic cargo is held by scene updater/content wrappers. */
#ifndef RR_WORLD_VIEW_BINDINGS_H
#define RR_WORLD_VIEW_BINDINGS_H
static uint64_t rr_wm_content_view(uint64_t object,int depth,int* budget){
    if(!PL(object)||depth>3||--*budget<0)return 0;if(u_is(object,"CargoView"))return object;
    uint64_t klass=u_klass(object);char name[128]={0};if(!u_class_name(klass,name,sizeof(name))||!strstr(name,"Content"))return 0;
    int bytes=rr_i32(klass+U_CLASS_INST_SIZE);if(bytes<0x18||bytes>0x80)bytes=0x80;
    for(int off=0x10;off+8<=bytes&&*budget>0;off+=8){uint64_t found=rr_wm_content_view(rr_u64(object+off),depth+1,budget);if(found)return found;}return 0;
}
static uint64_t rr_wm_cargo_updater(uint64_t object,int id,int source,int depth,int* budget){
    if(!PL(object)||depth>8||--*budget<0)return 0;
    if(source==0&&u_is(object,"CargoViewUpdater")){uint64_t entity=rr_u64(object+0x70),model=rr_u64(entity+0x18);if(!u_is(entity,"CargoEntityModel")||!u_is(model,"CargoModel")||rr_i32(model+0x18)!=id)return 0;int left=32;return rr_wm_content_view(rr_u64(object+0x88),0,&left);}
    if(source==2&&u_is(object,"RandomBuildingCargoViewUpdater")){uint64_t model=rr_u64(object+0x28),desc=rr_u64(model+0x18);if(!u_is(model,"BuildingRandomCargoModel")||!u_is(desc,"LocationRandomCargoDescription")||rr_i32(desc+0x20)!=id)return 0;int left=32;return rr_wm_content_view(rr_u64(object+0x98),0,&left);}
    if(source==1&&u_is(object,"StaticBuildingCargoViewUpdater")){uint64_t view=rr_u64(object+0x40);return u_is(view,"LocationCargoView")&&rr_i32(view+0x10)==id?rr_u64(view+0x20):0;}
    int list_offset=u_is(object,"CompositeUpdater")?0x10:
        (u_is(object,"BuildingEntityViewUpdater")||u_is(object,"BuildingCargosViewUpdater"))?0x20:0;
    if(list_offset){uint64_t list=rr_u64(object+list_offset),array=0;int count=0;if(!rr_al_list(list,&array,&count,256))return 0;for(int i=0;i<count&&*budget>0;++i){uint64_t found=rr_wm_cargo_updater(rr_u64(array+0x20+(uint64_t)i*8),id,source,depth+1,budget);if(found)return found;}}
    return 0;
}
static uint64_t rr_wm_dynamic_cargo(int id,int source){
    typedef struct {int id;uint64_t view;} ROW;
    static struct {uint64_t dict,world;uint32_t pid;LONG generation;int version,count;ROW rows[4096];} cache[3];
    uint64_t updater=g_views_updater,location=rr_u64(updater+0x130);if(!views_updater_valid(updater,g_battle))return 0;
    uint64_t dictionaries[]={rr_u64(updater+0x38),rr_u64(updater+0x40),u_is(location,"LocationDescriptionEntitiesUpdaters")?rr_u64(location+0x80):0};
    for(int bank=0;bank<3;++bank){RR_CB_DICT dict;if(!rr_cb_dict(dictionaries[bank],&dict)||dict.count>4096)continue;int stride=bank==2?32:24;
        if(cache[bank].dict!=dict.dict||cache[bank].version!=dict.version||cache[bank].world!=g_world||cache[bank].pid!=g_rr_pid||cache[bank].generation!=g_scene_generation){
            int count=0;for(int start=0;start<dict.count;start+=128){unsigned char data[128*32];int n=dict.count-start;if(n>128)n=128;if(!rr_read(dict.entries+0x20+(uint64_t)start*stride,data,(size_t)n*stride))return 0;
                for(int i=0;i<n;++i){int next,key;uint64_t value;memcpy(&next,data+i*stride+4,4);memcpy(&key,data+i*stride+8,4);memcpy(&value,data+i*stride+(bank==2?24:16),8);if(next>=-1&&key>=0&&PL(value))cache[bank].rows[count++]=(ROW){key,value};}
            }if(!rr_cb_same(&dict))continue;cache[bank].dict=dict.dict;cache[bank].version=dict.version;cache[bank].world=g_world;cache[bank].pid=g_rr_pid;cache[bank].generation=g_scene_generation;cache[bank].count=count;
        }
        /* Building dictionaries are keyed by building ID, not child cargo ID.
           A shared budget bounds the whole bank, including malformed graphs. */
        int budget=4096;
        for(int pass=0;pass<(source?2:1)&&budget>0;++pass)
        for(int i=0;i<cache[bank].count&&budget>0;++i){
            if((cache[bank].rows[i].id==id)!=(pass==0))continue;
            uint64_t view=rr_wm_cargo_updater(cache[bank].rows[i].view,id,source,0,&budget);
            if(u_is(view,"CargoView")){uint64_t native=rr_u64(view+0x10);if(PL(native))return rr_u64(native+0x20);}
        }
    }return 0;
}
#endif
