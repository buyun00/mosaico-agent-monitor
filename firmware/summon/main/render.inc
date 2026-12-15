// The firmware and the Windows simulator compile these same pixel routines.
static int brightness(lua_State *L);
static int power(lua_State *L);
static int rotate(lua_State *L);
static int decode_jpeg(lua_State *L);
typedef struct {uint16_t code;uint8_t advance,reserved;uint32_t offset;} glyph_t;
static size_t font_len;
static int count;
static const uint8_t *data;
static const glyph_t *glyphs;
static void render_font(const uint8_t *font,size_t n){
    memcpy(&count,font,4);glyphs=(const glyph_t*)(font+4);
    data=font+4+count*8;font_len=n-(4+count*8);
}
static const glyph_t *glyph(int ch){
    // The bundled font has the corresponding letter forms, but lacks these currency signs.
    if(ch==0xa5||ch==0xffe5)ch='Y';
    if(ch==0x20ac)ch='C';
    int lo=0,hi=count-1;
    while(lo<=hi){
        int m=(lo+hi)/2;
        if(glyphs[m].code==ch)return glyphs+m;
        if(glyphs[m].code<ch)lo=m+1;else hi=m-1;
    }
    return count>=32?glyphs+31:NULL;
}
static int next_char(const char **at){
    const unsigned char *s=(const unsigned char*)*at;
    int c=*s++;if(c>=128){
        int len=c<192?0:c<224?1:c<240?2:3;c&=(1<<(6-len))-1;
        while(len--){if((*s&192)!=128){c='?';break;}c=(c<<6)|(*s++&63);}
    }
    *at=(const char*)s;return c;
}
static inline uint16_t rgb(int c){
    return __builtin_bswap16(((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31));
}
static int blend(int a,int b,int q){
    unsigned v=(a&0xff00ff)*(256-q)+(b&0xff00ff)*q;
    unsigned g=(a&0xff00)*(256-q)+(b&0xff00)*q;
    return ((v>>8)&0xff00ff)|((g>>8)&0xff00);
}
static inline void span(int x0,int x1,int y,uint16_t c){
    if((unsigned)y>=H||x1<0||x0>=W||x0>x1||!pixels)return;
    int end=x1<W?x1:W-1;uint16_t *p=pixels+y*W;
    for(int i=x0<0?0:x0;i<=end;i++)p[i]=c;
}
static void box(int x,int y,int w,int h,int r,int top,int bottom){
    r=limit(r,0,(w<h?w:h)/2);
    for(int i=0;i<h;i++){
        int d=i<r?r-i-1:i>=h-r?i-h+r:0;
        int inset=d?r-(int)sqrtf(r*r-d*d):0;
        span(x+inset,x+w-1-inset,y+i,rgb(top==bottom?top:blend(top,bottom,i*256/h)));
    }
}
static void dot(int x,int y,int r,int c){
    for(int i=-r;i<=r;i++){int dx=(int)sqrtf(r*r-i*i);span(x-dx,x+dx,y+i,rgb(c));}
}
static int coord(lua_State *L,int pos){
    double v=luaL_checknumber(L,pos);luaL_argcheck(L,v>=-4096&&v<=4096,pos,"coordinate");
    return (int)lround(v);
}
static int color(lua_State *L,int pos){return arg(L,pos,0,0xffffff);}
static int clear(lua_State *L){
    int c=val(L,1,0,0,0xffffff);box(0,0,W,H,0,c,c);return 0;
}
static int rectangle(lua_State *L){
    int x=coord(L,1),y=coord(L,2),w=coord(L,3),h=coord(L,4),c=color(L,5);
    if(w>0&&h>0)box(x,y,w,h,val(L,6,0,0,512),c,val(L,7,c,0,0xffffff));
    return 0;
}
static int circle(lua_State *L){
    dot(coord(L,1),coord(L,2),limit(coord(L,3),0,512),color(L,4));return 0;
}
static int line(lua_State *L){
    int x=coord(L,1),y=coord(L,2),u=coord(L,3)-x,v=coord(L,4)-y,c=color(L,5);
    int n=abs(u)>abs(v)?abs(u):abs(v);if(!n)n=1;
    int r=val(L,6,1,1,24)/2;
    for(int i=0;i<=n;i++)dot(x+i*u/n,y+i*v/n,r,c);
    return 0;
}
// Punctuation absent from the monitor font is drawn at the same advance in both backends.
static int punctuation_width(int cp,int size){
    if(cp==0xb7||cp==0x2022)return (size+1)/2;
    if(cp==0x2013)return (size*2+1)/3;
    if(cp==0x2014)return size;
    return 0;
}
static int measure(const char *s,int size){
    int width=0;
    while(*s){
        int cp=next_char(&s),space=punctuation_width(cp,size);
        if(space){width+=space;continue;}
        const glyph_t *g=glyph(cp);if(g)width+=(g->advance*size+15)/30;
    }
    return width;
}
static int text_width(lua_State *L){
    lua_pushinteger(L,measure(luaL_checkstring(L,1),val(L,2,24,8,98)));return 1;
}
// In dashboard_font.h letters share a baseline, digits and symbols were cropped to the ink top.
static int baseline_offset(int cp){
    if(cp>='0'&&cp<='9')return 5;
    switch(cp){
        case '.':case ',':case 0x2026:return 25;
        case '-':case '~':return 16;
        case '=':return 13;
        case ':':case ';':case '+':case '<':case '>':return 11;
        case '_':return 23;
        case '$':case '/':case '(' :case ')':case '[':case ']':return 3;
        case '%':case '!':case '?':case '&':case '#':case '*':return 5;
        default:return 0;
    }
}
static int text(lua_State *L){
    int x=coord(L,1),y=coord(L,2),size=val(L,5,24,8,98),c=color(L,4);
    const char *s=luaL_checkstring(L,3),*align=luaL_optstring(L,6,"left");
    int width=measure(s,size);
    if(!strcmp(align,"center"))x-=width/2;else if(!strcmp(align,"right"))x-=width;
    while(*s&&x<W&&pixels){
        int cp=next_char(&s),space=punctuation_width(cp,size);
        if(space){
            if(cp==0xb7||cp==0x2022)dot(x+space/2,y+size*3/5,limit(size/(cp==0xb7?9:6),1,18),c);
            else box(x+1,y+size*3/5,space-2,limit(size/11,1,10),0,c,c);
            x+=space;continue;
        }
        const glyph_t *g=glyph(cp);if(!g)break;
        uint8_t mask[32*38];int total=0;
        for(size_t j=g->offset;j<font_len&&total<sizeof mask;j++){
            int n=(data[j]&15)+1;if(total+n>sizeof mask)break;
            memset(mask+total,data[j]>>4,n);total+=n;
        }
        if(total==sizeof mask){
            if(cp==0xa5||cp==0xffe5||cp==0x20ac){
                int left=cp==0x20ac?0:2;
                int right=cp==0x20ac?16:g->advance-2;
                int top=cp==0x20ac?15:19;
                for(int a=top;a<=top+4;a+=4)for(int b=left;b<right;b++){
                    mask[a*32+b]=15;mask[(a+1)*32+b]=13;
                }
            }
            int base_y=y+(baseline_offset(cp)*size+15)/30;
            for(int yy=0;yy<38*size/30;yy++){
                if((unsigned)(base_y+yy)>=H)continue;
                const uint8_t *row=mask+(yy*30/size)*32;
                for(int xx=0;xx<32*size/30;xx++){
                    if((unsigned)(x+xx)>=W)continue;
                    int a=row[xx*30/size];if(!a)continue;
                    uint16_t *p=&pixels[(base_y+yy)*W+x+xx];unsigned b=__builtin_bswap16(*p);
                    int bg=((b&0xf800)<<8)|((b&0x7e0)<<5)|((b&31)<<3);
                    *p=rgb(a==15?c:blend(bg,c,a*17));
                }
            }
        }
        x+=(g->advance*size+15)/30;
    }
    lua_pushinteger(L,width);return 1;
}
static int avatar(lua_State *L){
    int x=coord(L,1),y=coord(L,2),r=arg(L,3,14,184),base=color(L,4);
    const char *pose=luaL_checkstring(L,5);
    float t=luaL_checknumber(L,6)*.001f;
    int gx=limit(coord(L,7),-r/3,r/3),gy=limit(coord(L,8),-r/3,r/3);
    int n=val(L,9,0,0,16);
    bool nap=!strcmp(pose,"sleep"),work=!strcmp(pose,"work"),wink=!strcmp(pose,"wink");
    bool dizzy=!strcmp(pose,"swirl"),burst=!strcmp(pose,"burst"),wide=!strcmp(pose,"wide");
    float breath=sinf(t*(nap?1.6f:work?3.9f:2.35f));
    y+=breath*r*.043f;
    int ry=r*(nap?.79f:1.f)+breath*r*.023f;
    int rim=blend(base,0xf0ffff,146),shade=blend(base,0x081126,104);
    // Tinted glass with a moving upper highlight, a dark lower lip and a thin reflected rim.
    for(int i=-ry;i<=ry;i++){
        float k=(float)i/ry;int w=r*sqrtf(fmaxf(0,1-k*k));
        int c=blend(blend(base,0xffffff,64),shade,(i+ry)*128/ry);
        span(x-w,x+w,y+i,rgb(i<0?rim:base));
        span(x-w+2,x+w-2,y+i,rgb(c));
        if(i<-.45f*ry&&i>-.91f*ry&&w>12){
            int a=(int)(i+.91f*ry);int b=limit(84-a*190/ry,0,84);
            span(x-w+9,x+w/3,y+i,rgb(blend(c,0xe3ffff,b)));
        }
        if(i>ry*.78f)span(x-w+6,x+w-6,y+i,rgb(blend(c,base,115)));
    }
    bool blink=fmodf(t,3.88f)<.115f;
    for(int side=-1;side<=1;side+=2){
        int ex=x+side*r*29/100+gx,ey=y-ry/22+gy;
        int ew=limit(r*(wide?24:18)/100,4,42),eh=ry*(wide?54:work?33:42)/100;
        if(blink||nap||(wink&&side==1)){eh=limit(r/20,3,10);ew=ew*3/2;}
        if(dizzy){
            for(int i=0;i<34;i++){float a=t*7+i*.31f;dot(ex+cosf(a)*i*r/200,ey+sinf(a)*i*r/200,2,0xfffcec);}
        }else box(ex-ew/2,ey-eh/2,ew,eh,ew/2,0xfffdf3,0xe4efe9);
    }
    for(int i=0;i<n;i++){
        float a=t*1.25f+6.2831853f*i/n;
        int ox=x+cosf(a)*(r+37),oy=y+sinf(a)*(ry+21);
        dot(ox,oy,8,0x214440);dot(ox,oy,5,0x8ffad0);
    }
    if(!strcmp(pose,"notify")){dot(x+r*7/10,y-ry*7/10,r/6+4,0x050810);dot(x+r*7/10,y-ry*7/10,r/6,0xff795d);}
    if(burst)for(int i=0;i<14;i++){float a=i*2.4f+t;int d=r+12+(int)(t*80+i*11)%45;dot(x+cosf(a)*d,y+sinf(a)*d,4,i%2?0xf9d98c:0x89f6e4);}
    return 0;
}
static int tank(lua_State *L){
    int x=coord(L,1),y=coord(L,2),w=limit(coord(L,3),20,480),h=limit(coord(L,4),20,480);
    float pct=luaL_checknumber(L,5),tilt=luaL_checknumber(L,6),t=luaL_checknumber(L,7)*.001f;
    int c=color(L,8),bottom=y+h-3;
    box(x,y,w,h,18,blend(c,0x050b16,156),0x152332);
    box(x+2,y+2,w-4,h-4,16,0x111b29,0x0b1220);
    if(!isfinite(pct)||pct<=0||!pixels)return 0;
    tilt=fminf(.78f,fmaxf(-.78f,tilt));pct=fminf(100,pct);
    for(int i=3;i<w-3;i++){
        float dy=(i-w*.5f)*tilt+3*sinf(t*2.8f+i*.062f)+2*sinf(t*2.1f-i*.04f);
        int rounding=i<18?18-i:i>=w-18?i-w+19:0;
        int clip=15-(int)sqrtf(225-rounding*rounding);
        int top=limit(bottom-(h-6)*pct/100+(int)(dy*fminf(1.f,fminf(pct,100-pct)*.1f)),y+3+clip,bottom);
        for(int j=top;j<=bottom-clip;j++)if((unsigned)(x+i)<W&&(unsigned)j<H)
            pixels[j*W+x+i]=rgb(j<top+2?blend(c,0xffffff,106):blend(c,0x101728,(j-top)*156/h));
    }
    for(int i=0;i<7;i++){
        float k=fmodf(t*.18f+i*.17f,1.f);int by=bottom-13-k*(h-10)*pct*.01f;
        if(by>y+h-(h-6)*pct*.01f+w*fabsf(tilt)*.5f+10)dot(x+10+(i*47)%(w-19),by,i%3+1,blend(c,0xffffff,75));
    }
    return 0;
}
static int blit(lua_State *L){
    int x=coord(L,1),y=coord(L,2),w=arg(L,3,1,W),h=arg(L,4,1,H);size_t len;
    const uint8_t *p=(const uint8_t*)luaL_checklstring(L,5,&len);
    if(len!=w*h*2||!pixels)return fail(L,"RGB565 LE size");
    for(int i=0;i<h;i++)for(int j=0;j<w;j++,p+=2)
        if((unsigned)(x+j)<W&&(unsigned)(y+i)<H)pixels[(y+i)*W+x+j]=(p[0]<<8)|p[1];
    return result(L,ESP_OK);
}
void screen_lua(lua_State *L){
    MODULE("screen",{"clear",clear},{"rect",rectangle},{"circle",circle},{"line",line},{"text",text},
        {"width",text_width},{"avatar",avatar},{"tank",tank},{"brightness",brightness},{"power",power},
        {"rotate",rotate},{"rgb565",blit},{"jpeg",decode_jpeg});
}

