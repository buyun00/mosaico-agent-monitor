#include "summon.h"

// One-shot visual inspection. Only the Lua task reads pixels, immediately after LCD DMA.
// The USB task owns the immutable result until CLOSE, the next request, or a timeout.
typedef struct {
    uint32_t id,requested,seq;
    uint16_t x,y,u,v,duration;
} request_t;
typedef struct __attribute__((packed)){
    uint32_t id,boot,seq,frame,ms,size;
    uint16_t width,height,rotation;
    uint8_t brightness,packed;
} frame_header_t;
typedef struct {frame_header_t header; uint8_t *data; const char *error; char report[160];} reply_t;

static QueueHandle_t requests,replies;
static request_t job;
static uint32_t started;
static enum { WAITING, DOWN, ENDPOINT, RELEASED, CANCELLED } phase;
static uint32_t last_physical;
static reply_t cached;
static uint32_t last_access,serial;

void preview_init(void){
    requests=xQueueCreate(1,sizeof(request_t));
    replies=xQueueCreate(2,sizeof(reply_t));
}
static void finish(reply_t *result){
    result->header.id=job.id;
    if(!xQueueSend(replies,result,0))free(result->data);
    job=(request_t){0};phase=WAITING;
}
static void refuse(const char *reason){
    reply_t reply={.error=reason};
    finish(&reply);
}
void preview_reset(void){
    if(job.id)refuse("application changed");
    last_physical=0;
}
void preview_touch(lua_State *L,bool physical){
    // board.touch() always reads hardware. A script explicitly opts in with board.touch(true).
    uint32_t now=now_ms();
    if(physical){
        last_physical=now;
        if(job.duration)phase=CANCELLED;
        return;
    }
    if(!job.duration||!lua_toboolean(L,1)||lua_type(L,1)!=LUA_TBOOLEAN||phase>=RELEASED)return;
    if(phase==ENDPOINT){phase=RELEASED;return;}
    if(phase==WAITING){started=now;phase=DOWN;}
    int d=limit((int)(now-started),0,job.duration);
    if(d==job.duration)phase=ENDPOINT;
    lua_newtable(L);
    integer(L,"x",job.x+((int)job.u-job.x)*d/job.duration);
    integer(L,"y",job.y+((int)job.v-job.y)*d/job.duration);
    integer(L,"strength",1);boolean(L,"virtual",true);
    lua_rawseti(L,-2,1);
}
static void compress_frame(reply_t *r){
    // Pack constant-color runs (little-endian length, followed by two LCD-order bytes).
    // On high-detail scenes switch back to the original lossless wire format.
    uint16_t *dst=(uint16_t*)r->data;
    size_t used=0;
    for(unsigned i=0;i<W*H;){
        unsigned begin=i;uint16_t color=pixels[i++];
        while(i<W*H&&pixels[i]==color&&i-begin<65535)i++;
        if(used+2>=W*H){
            memcpy(dst,pixels,W*H*2);
            r->header.size=W*H*2;return;
        }
        dst[used++]=i-begin;dst[used++]=color;
    }
    r->header.size=used*2;r->header.packed=1;
}
void preview_present(bool lit){
    if(!requests||!replies)return;
    if(!job.id&&!xQueueReceive(requests,&job,0))return;
    uint32_t now=now_ms();
    if(job.seq!=sys.seq||sys.pending||!sys.ready){refuse("application changed");return;}
    if(!lit||!sys.brightness){refuse("display off");return;}
    if(camera_active()){refuse("camera or album open");return;}
    if(now-job.requested>=4500){refuse("no frame or app did not accept virtual touch");return;}
    if(job.duration){
        if(phase==CANCELLED||(last_physical&&now-last_physical<350)){refuse("physical touch in progress");return;}
        if(phase!=RELEASED)return;
    }
    reply_t r={.header={.boot=sys.boot,.seq=sys.seq,.frame=sys.frames,.ms=sys.last_present,
        .width=W,.height=H,.rotation=bsp_display_get_rotation(),.brightness=sys.brightness}};
    r.data=ram(W*H*2);
    if(!r.data){refuse("frame memory");return;}
    strlcpy(r.report,sys.report,sizeof r.report);
    compress_frame(&r);
    finish(&r);
}
static void drop(void){
    free(cached.data);cached=(reply_t){0};
}
void preview_expire(void){
    if(cached.data&&now_ms()-last_access>12000)drop();
}
static int problem(char *out,const char *why){strlcpy(out,why,FRAME_MAX);return -1;}
int preview_usb(int op,const uint8_t *data,int len,char *out){
    if(op==SHOT){
        if(!requests||!replies||!sys.ready||!sys.display||sys.pending)return problem(out,"display unavailable");
        if(len!=0&&len!=10)return problem(out,"expected no input or one gesture");
        request_t q={.id=++serial,.requested=now_ms(),.seq=sys.seq};
        if(!q.id)q.id=++serial;
        if(len){
            memcpy(&q.x,data,10);
            if(q.x>=W||q.u>=W||q.y>=H||q.v>=H||q.duration<40||q.duration>1600)
                return problem(out,"gesture outside screen or time range");
        }
        drop();
        reply_t res;
        while(xQueueReceive(replies,&res,0))free(res.data);
        if(!xQueueSend(requests,&q,0))return problem(out,"frame busy");
        for(;;){
            uint32_t elapsed=now_ms()-q.requested;
            if(elapsed>=5250||!xQueueReceive(replies,&res,pdMS_TO_TICKS(5250-elapsed)))
                return problem(out,"frame timed out");
            if(res.header.id!=q.id){free(res.data);continue;}
            if(res.error)return problem(out,res.error);
            cached=res;last_access=now_ms();
            memcpy(out,&cached.header,sizeof cached.header);
            size_t used=strlen(cached.report);
            memcpy(out+sizeof cached.header,cached.report,used);
            return sizeof cached.header+used;
        }
    }
    if(len!=(op==SHOT_PART?8:4))return problem(out,"invalid frame request");
    uint32_t id;memcpy(&id,data,4);
    if(!cached.data||cached.header.id!=id)return problem(out,"frame expired");
    if(op==SHOT_END){drop();return 0;}
    uint32_t off;memcpy(&off,data+4,4);
    if(off>=cached.header.size)return problem(out,"frame offset");
    int n=limit(cached.header.size-off,1,FRAME_MAX);
    last_access=now_ms();memcpy(out,cached.data+off,n);
    return n;
}
