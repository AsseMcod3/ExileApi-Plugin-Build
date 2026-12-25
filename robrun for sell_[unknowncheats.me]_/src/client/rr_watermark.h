/* Compact, screen-space Veil network HUD. No input, camera or game writes. */
#ifndef RR_WATERMARK_H
#define RR_WATERMARK_H
#include "gpu.h"
#include "rr_game.h"
#include "menu_bridge.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char* connection;
    char ping[24],packet[16],input[16];
    RGBA state_color,ping_color,packet_color,input_color;
} RR_WATERMARK_TEXT;

static inline RGBA rr_watermark_loss_color(float loss){
    return loss>=.08f?RRGB(255,116,116):loss>0?RRGB(244,194,113):RRGB(241,243,244);
}
static inline RR_WATERMARK_TEXT rr_watermark_text(const RR_NETWORK_STATUS* network){
    RR_WATERMARK_TEXT text={0};
    text.connection="WAITING";text.state_color=RRGB(161,170,168);
    text.ping_color=text.packet_color=text.input_color=RRGB(161,170,168);
    strcpy(text.ping,"--");strcpy(text.packet,"--");strcpy(text.input,"--");
    if(!network)return text;
    if(network->state==RR_NETWORK_IDLE){text.connection="NO SESSION";return text;}
    if(network->state!=RR_NETWORK_SESSION)return text;
    if(!network->has_connection){text.connection="OFFLINE";text.state_color=RRGB(255,116,116);return text;}
    if(network->ping_ms<0||!isfinite(network->lost_packet)||network->lost_packet<0||network->lost_packet>1||
       !isfinite(network->lost_input)||network->lost_input<0||network->lost_input>1)return text;
    text.connection="LIVE";text.state_color=RRGB(185,255,54);
    if(network->ping_ms<1000)snprintf(text.ping,sizeof(text.ping),"%lld ms",(long long)network->ping_ms);
    else if(network->ping_ms<1000000)snprintf(text.ping,sizeof(text.ping),"%.1f s",(double)network->ping_ms/1000.);
    else strcpy(text.ping,">999 s");
    snprintf(text.packet,sizeof(text.packet),"%.1f%%",network->lost_packet*100.);
    snprintf(text.input,sizeof(text.input),"%.1f%%",network->lost_input*100.);
    text.ping_color=network->ping_ms>185?RRGB(255,116,116):network->ping_ms>=100?RRGB(244,194,113):RRGB(241,243,244);
    text.packet_color=rr_watermark_loss_color(network->lost_packet);
    text.input_color=rr_watermark_loss_color(network->lost_input);
    return text;
}
static inline void rr_watermark_metric(float x,float y,float scale,const char* label,const char* value,RGBA color){
    gpu_font(9.f*scale);r_text(x,y,label,RRGB(161,170,168),RT_LEFT);
    gpu_font(13.f*scale);r_text(x,y+13.f*scale,value,color,RT_LEFT);
}
typedef struct {float x,y,width,height,scale;int compact;} RR_WATERMARK_LAYOUT;
static inline RR_WATERMARK_LAYOUT rr_watermark_layout(int width,int height){
    RR_WATERMARK_LAYOUT layout={0};if(width<260||height<100)return layout;
    float scale=fmaxf(.8f,fminf(1.5f,(float)height/1080.f));
    int compact=width<540*scale;
    float panel_width=compact?300.f:504.f,panel_height=compact?88.f:48.f;
    scale=fminf(scale,(float)width/(panel_width+32.f));
    float x=16.f*scale,y=16.f*scale;
    /* The game's minimap/radar occupies x=43..253,y=40..220 at 1080p.
     * Keep that native HUD anchor intact: prefer beside it, otherwise below. */
    float map_right=height*(253.f/1080.f),map_bottom=height*(220.f/1080.f);
    if(map_right+(panel_width+32.f)*scale<=width)x=map_right+16.f*scale;
    else y=fmaxf(y,map_bottom+12.f*scale);
    layout.x=x;layout.y=y;layout.width=panel_width*scale;layout.height=panel_height*scale;
    layout.scale=scale;layout.compact=compact;return layout;
}
static inline void rr_watermark_render(const RR_NETWORK_STATUS* network,int width,int height){
    RR_WATERMARK_LAYOUT layout=rr_watermark_layout(width,height);if(!layout.scale)return;
    float scale=layout.scale,x=layout.x,y=layout.y;
    RR_WATERMARK_TEXT text=rr_watermark_text(network);
    r_panel(x,y,layout.width,layout.height,7.f*scale,RARGB(246,20,24,29),RARGB(210,54,61,67));
    r_brand(x+12.f*scale,y+11.f*scale,78.f*scale,26.f*scale);
    r_line_c(x+106.f*scale,y+13.f*scale,x+106.f*scale,y+35.f*scale,RARGB(180,54,61,67),1.f);
    gpu_font(9.f*scale);r_text(x+121.f*scale,y+9.f*scale,"CONNECTION",RRGB(161,170,168),RT_LEFT);
    r_fill_ellipse(x+124.f*scale,y+31.f*scale,2.5f*scale,2.5f*scale,text.state_color);
    gpu_font(11.f*scale);r_text(x+133.f*scale,y+23.f*scale,text.connection,text.state_color,RT_LEFT);
    if(layout.compact){
        r_line_c(x+14.f*scale,y+46.f*scale,x+286.f*scale,y+46.f*scale,RARGB(180,54,61,67),1.f);
        rr_watermark_metric(x+14.f*scale,y+54.f*scale,scale,"PING",text.ping,text.ping_color);
        rr_watermark_metric(x+105.f*scale,y+54.f*scale,scale,"PACKET LOSS",text.packet,text.packet_color);
        rr_watermark_metric(x+204.f*scale,y+54.f*scale,scale,"INPUT LOSS",text.input,text.input_color);
    }else{
        r_line_c(x+218.f*scale,y+13.f*scale,x+218.f*scale,y+35.f*scale,RARGB(180,54,61,67),1.f);
        rr_watermark_metric(x+233.f*scale,y+9.f*scale,scale,"PING",text.ping,text.ping_color);
        rr_watermark_metric(x+318.f*scale,y+9.f*scale,scale,"PACKET LOSS",text.packet,text.packet_color);
        rr_watermark_metric(x+416.f*scale,y+9.f*scale,scale,"INPUT LOSS",text.input,text.input_color);
    }
}
static inline void rr_watermark_draw(int width,int height){
    static RR_NETWORK_STATUS network;
    static DWORD sampled;static int initialized;
    if(!br_get()->watermark){initialized=0;return;}
    DWORD now=GetTickCount();
    if(!initialized||now-sampled>=250){
        game_network_status(&network);sampled=now;initialized=1;
    }
    rr_watermark_render(&network,width,height);
}
#endif
