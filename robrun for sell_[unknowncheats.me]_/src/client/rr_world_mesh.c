#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "rr_module.h"
#include "rr_world_mesh.h"
typedef struct {char name[96];uint32_t vertices,triangles;uint64_t offset;float bounds[6];} RR_WM_INDEX;
typedef char rr_wm_index_size[sizeof(RR_WM_INDEX)==136?1:-1];
static SRWLOCK wm_lock=SRWLOCK_INIT;
typedef struct {unsigned char* data;volatile LONG ready;} RR_WM_LOADED;
static RR_WM_INDEX* wm_rows;static RR_WM_LOADED* wm_loaded;static wchar_t wm_path[32768];static unsigned wm_count;static DWORD wm_retry;static volatile LONG wm_ready;
int rr_wm_initialize(void){
    if(InterlockedCompareExchange(&wm_ready,0,0))return 1;AcquireSRWLockExclusive(&wm_lock);int ok=0;FILE* file=NULL;unsigned char* data=NULL;
    DWORD now=GetTickCount();if(wm_ready){ok=1;goto done;}if(wm_retry&&(LONG)(now-wm_retry)<0)goto done;wm_retry=now+5000;
    wchar_t path[32768];DWORD n=GetEnvironmentVariableW(L"RR_WORLD_MESHES",path,32768);
    if(!n||n>=32768){n=GetModuleFileNameW(rr_own_module(),path,32768);if(!n||n>=32768)goto done;wchar_t* slash=wcsrchr(path,L'\\');if(!slash)goto done;slash[1]=0;if(wcscat_s(path,32768,L"assets\\world-meshes.rrm"))goto done;}
    file=_wfopen(path,L"rb");if(!file||fseek(file,0,SEEK_END))goto done;long length=ftell(file);if(length<16||length>256*1024*1024||fseek(file,0,SEEK_SET))goto done;
    unsigned char header[16];if(fread(header,1,16,file)!=16||memcmp(header,"RRWMESH1",8))goto done;
    unsigned count,stride;memcpy(&count,header+8,4);memcpy(&stride,header+12,4);if(!count||count>32768||stride!=136||16+(uint64_t)count*stride>(size_t)length)goto done;
    data=malloc((size_t)count*stride);if(!data||fread(data,stride,count,file)!=count)goto done;RR_WM_INDEX* rows=(RR_WM_INDEX*)data;
    for(unsigned i=0;i<count;++i){RR_WM_INDEX* r=rows+i;uint64_t bytes=(uint64_t)r->vertices*12+(uint64_t)r->triangles*6;
        if(!memchr(r->name,0,96)||!r->name[0]||(i&&strcmp(rows[i-1].name,r->name)>=0)||!r->vertices||r->vertices>20000||!r->triangles||r->triangles>30000||r->offset<16+(uint64_t)count*stride||r->offset+bytes<r->offset||r->offset+bytes>(size_t)length)goto done;
        for(int d=0;d<3;++d)if(!isfinite(r->bounds[d])||!isfinite(r->bounds[d+3])||r->bounds[d]>r->bounds[d+3])goto done;
    }
    RR_WM_LOADED* loaded=calloc(count,sizeof(*loaded));if(!loaded)goto done;wm_rows=rows;wm_loaded=loaded;data=NULL;wcscpy_s(wm_path,32768,path);wm_count=count;InterlockedExchange(&wm_ready,1);ok=1;
done:if(file)fclose(file);free(data);ReleaseSRWLockExclusive(&wm_lock);return ok;
}
/* Only rr_wm_find (background reader) loads payloads. The frame path calls get. */
static int rr_wm_prepare(int index){
    RR_WM_LOADED* loaded=wm_loaded+index;if(InterlockedCompareExchange(&loaded->ready,0,0))return 1;
    AcquireSRWLockExclusive(&wm_lock);int ok=0;FILE* file=NULL;unsigned char* data=NULL;if(loaded->ready){ok=1;goto done;}
    const RR_WM_INDEX* r=wm_rows+index;size_t bytes=(size_t)r->vertices*12+(size_t)r->triangles*6;
    file=_wfopen(wm_path,L"rb");if(!file||_fseeki64(file,(__int64)r->offset,SEEK_SET))goto done;
    data=malloc(bytes);if(!data||fread(data,1,bytes,file)!=bytes)goto done;
    const unsigned short* indices=(const unsigned short*)(data+r->vertices*12);for(unsigned k=0;k<r->triangles*3;++k)if(indices[k]>=r->vertices)goto done;
    const float* positions=(const float*)data;for(unsigned k=0;k<r->vertices*3;++k)if(!isfinite(positions[k])||fabsf(positions[k])>50000)goto done;
    loaded->data=data;data=NULL;InterlockedExchange(&loaded->ready,1);ok=1;
done:if(file)fclose(file);free(data);ReleaseSRWLockExclusive(&wm_lock);return ok;
}
int rr_wm_find(const char* name){
    if(!wm_ready||!name)return -1;int lo=0,hi=(int)wm_count-1;
    while(lo<=hi){int mid=lo+(hi-lo)/2,order=strcmp(name,wm_rows[mid].name);if(!order)return rr_wm_prepare(mid)?mid:-1;if(order<0)hi=mid-1;else lo=mid+1;}return -1;
}
int rr_wm_get(int index,RR_WORLD_MESH* out){
    if(!out||!wm_ready||index<0||(unsigned)index>=wm_count||!InterlockedCompareExchange(&wm_loaded[index].ready,0,0))return 0;const RR_WM_INDEX* r=wm_rows+index;const unsigned char* data=wm_loaded[index].data;
    *out=(RR_WORLD_MESH){r->name,r->vertices,r->triangles,(const float*)data,(const unsigned short*)(data+r->vertices*12),{r->bounds[0],r->bounds[1],r->bounds[2]},{r->bounds[3],r->bounds[4],r->bounds[5]}};return 1;
}
