/* Base-weapon identity and distance presentation, independent of GPU/game IO. */
#ifndef RR_WEAPON_H
#define RR_WEAPON_H
#include "rr_weapon_atlas.h"
#include <ctype.h>
#include <math.h>
#include <string.h>

static inline int rr_weapon_suffix_valid(const char* name,unsigned at){
    for(unsigned i=at;i<20;){
        if(name[i]!='_'||i+2>=20)return 0;
        int skin=tolower((unsigned char)name[i+1])=='s';
        unsigned digits=i+2;
        if(skin){if(name[digits]!='_'||++digits>=20)return 0;}
        else if(tolower((unsigned char)name[i+1])!='m')return 0;
        unsigned end=digits;
        while(end<20&&isdigit((unsigned char)name[end]))++end;
        if(end==digits||end>=20)return 0;
        if(!name[end])return 1;
        if(skin)return 0;i=end;
    }
    return 0;
}
static inline int rr_weapon_find(const char* name){
    if(!name)return -1;
    char key[21];unsigned used=0;int complete=0;
    /* Replicated RR_PLAYER.weapon is a bounded, terminated 20-byte ID.
     * Module variants do not change the base weapon silhouette. */
    for(unsigned i=0;i<20;++i){
        unsigned char c=(unsigned char)name[i];
        if(!c){complete=1;break;}
        if(c=='_'&&i+2<20&&tolower((unsigned char)name[i+1])=='m'&&isdigit((unsigned char)name[i+2])){complete=rr_weapon_suffix_valid(name,i);break;}
        if(c=='_'&&i+3<20&&tolower((unsigned char)name[i+1])=='s'&&name[i+2]=='_'&&isdigit((unsigned char)name[i+3])){complete=rr_weapon_suffix_valid(name,i);break;}
        if(c=='_'||c=='-'||c==' ')continue;
        if(c>127||!isalnum(c))return -1;
        key[used++]=(char)tolower(c);
    }
    if(!complete||!used)return -1;key[used]=0;
    for(int i=0;i<RR_WEAPON_ICON_COUNT;++i)if(!strcmp(key,rr_weapon_icons[i].id))return i;
    return -1;
}

typedef struct {int icon;float width,height,opacity,gap;} RR_WEAPON_LAYOUT;
static inline RR_WEAPON_LAYOUT rr_weapon_scale_layout(RR_WEAPON_LAYOUT layout,int percentage){
    if(layout.icon<0)return layout;
    float scale=fmaxf(.5f,fminf(1.5f,percentage*.01f));
    layout.width*=scale;layout.height*=scale;layout.gap*=scale;return layout;
}
static inline RR_WEAPON_LAYOUT rr_weapon_layout(const char* name,float distance,int viewport_height){
    RR_WEAPON_LAYOUT out={-1,0,0,0,0};
    int icon=rr_weapon_find(name);
    if(icon<0||!isfinite(distance)||distance<0||distance>150.f||viewport_height<16)return out;
    float ui=fmaxf(.75f,fminf(1.5f,(float)viewport_height/1080.f));
    float scale=.45f+.55f/(1.f+distance/55.f);
    /* Reach the compact size smoothly by 100 m, then shrink further through
     * 150 m. Above the limit the empty layout reserves no label row. */
    float compact=fmaxf(0.f,fminf(1.f,(distance-70.f)/30.f));
    compact=compact*compact*(3.f-2.f*compact);
    scale*=1.f-.55f*compact;
    if(distance>100.f)scale*=1.f-(distance-100.f)/150.f;
    float opacity=.22f+.78f/(1.f+powf(distance/110.f,1.45f));
    const RR_WEAPON_ICON* image=&rr_weapon_icons[icon];
    float ratio=(float)image->w/image->h;
    out.icon=icon;out.width=fminf(64.f*ui*scale,28.f*ui*scale*ratio);
    out.height=out.width/ratio;out.opacity=opacity;out.gap=3.f*ui;return out;
}
#endif
