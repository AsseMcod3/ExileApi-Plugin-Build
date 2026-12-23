#include "rr_vehicle_refresh_blob.h"
#include "rr_vehicle_refresh_native.h"
#include "rr_vehicle_content_native.h"
typedef struct {uint64_t original,owner,remove,create,slot,entity,world_slot,world;uint32_t pending,done,id,pad;uint64_t entity_slot,view_slot,view_expected,view_selected;
    uint64_t scope_clone,scope_load,scope_model,scope_source,scope_result,scope_contains,scope_contains_info,occupied_slot;} RR_VEHICLE_REFRESH;
typedef char rr_vehicle_refresh_layout[sizeof(RR_VEHICLE_REFRESH)==176?1:-1];
static struct {uint64_t remote,slot,original,owner;uint32_t pid;DWORD at;} vehicle_refresh;
/* Independent game-owned scopes retain the base description's effect assets.
   A fixed cap bounds retention. These holds intentionally survive tool detach:
   an already-created vehicle can still start its exhaust later in the session. */
static struct {uint64_t model,source,scope;} vehicle_content_holds[64];
static unsigned vehicle_content_count;static uint32_t vehicle_content_pid;
static int vehicle_content_requested(uint64_t model,uint64_t source){
    if(vehicle_content_pid!=g_rr_pid)return 0;
    for(unsigned i=0;i<vehicle_content_count;++i)if(vehicle_content_holds[i].model==model&&vehicle_content_holds[i].source==source)return 1;
    return 0;
}
static int vehicle_refresh_restore(void){
    if(!vehicle_refresh.remote||vehicle_refresh.pid!=g_rr_pid){memset(&vehicle_refresh,0,sizeof(vehicle_refresh));return 1;}
    if(rr_u32(vehicle_refresh.remote+64)==2)return 0;
    uint32_t zero=0;if(!rr_write(vehicle_refresh.remote+64,&zero,4))return 0;
    uint64_t ours=vehicle_refresh.remote+0x1000;
    if(rr_u64(vehicle_refresh.slot)==ours&&!rr_write(vehicle_refresh.slot,&vehicle_refresh.original,8))return 0;
    memset(&vehicle_refresh,0,sizeof(vehicle_refresh));return 1;
}
static int vehicle_refresh_scoped(uint64_t owner,uint64_t entity_slot,uint64_t entity,int id,uint64_t view_slot,uint64_t expected,uint64_t selected,uint64_t scope_model,int prepare_only,uint64_t occupied_slot){
    if(!u_is(owner,"BattleEntitiesUpdater")||rr_u64(owner+0x70)!=g_battle_model||rr_u64(owner+0x18)!=g_battle||
       (!u_is(entity,"CarEntityModel")&&!u_is(entity,"HelicopterEntityModel"))||rr_u64(entity_slot)!=entity||rr_i32(entity+0x10)!=id||id<=0)return 0;
    if(vehicle_refresh.pid&&vehicle_refresh.pid!=g_rr_pid)memset(&vehicle_refresh,0,sizeof(vehicle_refresh));
    if(vehicle_refresh.remote&&vehicle_refresh.owner!=owner&&!vehicle_refresh_restore())return 0;
    if(vehicle_content_pid!=g_rr_pid){memset(vehicle_content_holds,0,sizeof(vehicle_content_holds));vehicle_content_count=0;vehicle_content_pid=g_rr_pid;}
    DWORD now=GetTickCount();if(vehicle_refresh.remote){uint32_t pending=rr_u32(vehicle_refresh.remote+64);if(pending){if(pending!=2&&now-vehicle_refresh.at>2000){uint32_t zero=0;rr_write(vehicle_refresh.remote+64,&zero,4);}return 1;}
        RR_VEHICLE_REFRESH previous;
        if(rr_read(vehicle_refresh.remote,&previous,sizeof(previous))&&previous.done==3&&previous.scope_result){
            unsigned i;for(i=0;i<vehicle_content_count;++i)if(vehicle_content_holds[i].model==previous.scope_model&&vehicle_content_holds[i].source==previous.scope_source)break;
            if(i==vehicle_content_count&&i<64){vehicle_content_holds[i].model=previous.scope_model;vehicle_content_holds[i].source=previous.scope_source;vehicle_content_holds[i].scope=previous.scope_result;++vehicle_content_count;}
        }
        if(now-vehicle_refresh.at<500)return 1;}
    if(!vehicle_refresh.remote){
        unsigned char verify[32];
        if(!rr_read(g_module+RR_VEHICLE_UPDATE_RVA,verify,32)||memcmp(verify,rr_vehicle_update_prefix,32)||!rr_read(g_module+RR_VEHICLE_REMOVE_RVA,verify,32)||memcmp(verify,rr_vehicle_remove_prefix,32)||!rr_read(g_module+RR_VEHICLE_CREATE_RVA,verify,32)||memcmp(verify,rr_vehicle_create_prefix,32))return 0;
        uint64_t klass=u_klass(owner),slot=0,original=g_module+RR_VEHICLE_UPDATE_RVA;
        for(unsigned off=0x138;off<0x600;off+=16){uint64_t info=rr_u64(klass+off+8);if(!PL(info)||rr_u64(info)!=original||rr_u64(info+0x20)!=klass)continue;char name[32]={0};if(!rr_read(rr_u64(info+0x18),name,sizeof(name)-1)||strcmp(name,"Update"))continue;if(slot)return 0;slot=klass+off;}
        if(!slot||rr_u64(slot)!=original)return 0;
        uint64_t remote=0;if(!rr_drv_alloc_remote(g_rr_pid,0x2000,PAGE_EXECUTE_READWRITE,&remote))return 0;
        unsigned char code[sizeof(rr_vehicle_refresh_gate_code)];memcpy(code,rr_vehicle_refresh_gate_code,sizeof(code));memcpy(code+RR_VEHICLE_REFRESH_GATE_CONTEXT_OFFSET,&remote,8);
        RR_VEHICLE_REFRESH state={0};state.original=original;state.owner=owner;state.remove=g_module+RR_VEHICLE_REMOVE_RVA;state.create=g_module+RR_VEHICLE_CREATE_RVA;state.slot=slot;state.world_slot=g_battle+0x60;state.world=g_world;
        if(!rr_write(remote,&state,sizeof(state))||!rr_write(remote+0x1000,code,sizeof(code)))return 0;
        HANDLE process=OpenProcess(PROCESS_QUERY_INFORMATION,FALSE,g_rr_pid);int flushed=process&&FlushInstructionCache(process,(void*)(uintptr_t)(remote+0x1000),sizeof(code));if(process)CloseHandle(process);if(!flushed)return 0;
        vehicle_refresh.remote=remote;vehicle_refresh.slot=slot;vehicle_refresh.original=original;vehicle_refresh.owner=owner;vehicle_refresh.pid=g_rr_pid;
        uint64_t entry=remote+0x1000;if(!rr_write(slot,&entry,8)){vehicle_refresh_restore();return 0;}
    }
    RR_VEHICLE_REFRESH state={0};if(!rr_read(vehicle_refresh.remote,&state,sizeof(state)))return 0;
    state.entity=entity;state.entity_slot=entity_slot;state.id=(uint32_t)id;state.done=0;
    state.view_slot=view_slot;state.view_expected=expected;state.view_selected=selected;
    state.occupied_slot=occupied_slot;
    uint32_t pending=1;
    if(view_slot){
        unsigned char verify[32];uint64_t info=rr_u64(g_module+RR_VC_CONTAINS_INFO_RVA);
        if(!u_is(scope_model,"ScopesLoadingModel")||!PL(info)||rr_u64(info)!=g_module+RR_VC_CONTAINS_RVA||
           !rr_read(g_module+RR_VC_CLONE_RVA,verify,32)||memcmp(verify,rr_vc_clone_prefix,32)||
           !rr_read(g_module+RR_VC_LOAD_RVA,verify,32)||memcmp(verify,rr_vc_load_prefix,32)||
           !rr_read(g_module+RR_VC_CONTAINS_RVA,verify,32)||memcmp(verify,rr_vc_contains_prefix,32))return 0;
        state.scope_clone=g_module+RR_VC_CLONE_RVA;state.scope_load=g_module+RR_VC_LOAD_RVA;state.scope_contains=g_module+RR_VC_CONTAINS_RVA;
        state.scope_model=scope_model;state.scope_source=expected;state.scope_contains_info=info;state.scope_result=0;
        for(unsigned i=0;i<vehicle_content_count;++i)if(vehicle_content_holds[i].model==scope_model&&vehicle_content_holds[i].source==expected){state.scope_result=vehicle_content_holds[i].scope;break;}
        if(!state.scope_result){if(vehicle_content_count>=64)return 0;pending=3;}
        else if(prepare_only)return 1;
    }
    if(!rr_write(vehicle_refresh.remote+40,&state.entity,8)||!rr_write(vehicle_refresh.remote+68,&state.done,12)||!rr_write(vehicle_refresh.remote+80,&state.entity_slot,8))return 0;
    if(!rr_write(vehicle_refresh.remote+88,&state.view_slot,24))return 0;
    if(!rr_write(vehicle_refresh.remote+112,&state.scope_clone,56))return 0;
    if(!rr_write(vehicle_refresh.remote+168,&state.occupied_slot,8))return 0;
    vehicle_refresh.at=now;return rr_write(vehicle_refresh.remote+64,&pending,4);
}
static int vehicle_refresh_request(uint64_t owner,uint64_t slot,uint64_t entity,int id){return vehicle_refresh_scoped(owner,slot,entity,id,0,0,0,0,0,0);}
