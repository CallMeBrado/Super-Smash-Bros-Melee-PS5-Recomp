/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pixels are drawn on the port's 1080-line UI surface. No guest pointers
 * or graphics contexts are shared with the input or relay workers. */
#include "art.h"
#include <time.h>

static const uint32_t black_ink=0xff050611, gold=0xffffda37, mist=0xffc4cee7;

static uint32_t mix_color(uint32_t a,uint32_t b,int t)
{
    unsigned f=(unsigned)ps_max(0,ps_min(256,t));
    unsigned rb=((a&0xff00ff)*(256-f)+(b&0xff00ff)*f)>>8;
    unsigned g=((a&0xff00)*(256-f)+(b&0xff00)*f)>>8;
    return 0xff000000|(rb&0xff00ff)|(g&0xff00);
}

static void slat(Canvas c,int x,int y,int w,int h,int cut,uint32_t top,uint32_t bottom)
{
    for (int i=0;i<h;i++) {
        int d=ps_max(0,cut-i/2),e=ps_max(0,cut-(h-i-1)/2);
        fill(c,x+d,y+i,w-e-d,1,mix_color(top,bottom,256*i/h));
    }
}

static void metal(Canvas c,int x,int y,int w,int h,int cut,uint32_t tint)
{
    slat(c,x-3,y-3,w+6,h+8,cut,black_ink,black_ink);
    slat(c,x,y,w,h,cut,mix_color(tint,white,180),tint);
    slat(c,x+3,y+3,w-6,h-6,cut,0xff111428,mix_color(black_ink,tint,68));
    slat(c,x+8,y+8,w-16,h-16,cut,0xff080b19,0xff171d34);
}

static void disc(Canvas c,int cx,int cy,int r,uint32_t top,uint32_t bottom)
{
    int w=0;
    for (int j=r;j>=0;j--) {
        while ((w+1)*(w+1)+j*j<=r*r) ++w;
        fill(c,cx-w,cy-j,w*2+1,1,mix_color(top,bottom,(r-j)*128/r));
        if (j) fill(c,cx-w,cy+j,w*2+1,1,mix_color(top,bottom,(r+j)*128/r));
    }
}

/* Weight, oblique axis and a bright top edge for the game's display type.
 * The small print still uses the normal, unmodified font metrics. */
static void display_line(Canvas c,int x,int base,int size,int lean,uint32_t top,uint32_t bottom,
                         const char *text)
{
    int pen=0,stroke=ps_max(1,size/17);
    for (;*text;text++) {
        if (*text<32 || *text>=127) continue;
        int g=*text-32;
        int left=x+(pen-osk_glyphs[g].origin)*size/FONT_SIZE;
        pen+=osk_glyphs[g].advance;
        int w=osk_glyphs[g].width*size/FONT_SIZE;
        const uint8_t *start=osk_font_atlas+osk_glyphs[g].x;
        for (int j=0;j<OSK_FONT_CELL*size/FONT_SIZE;j++) {
            int v=j-OSK_FONT_BASELINE*size/FONT_SIZE;
            int row=(j*FONT_SIZE+FONT_SIZE/2)/size;
            const uint8_t *src=start+row*OSK_FONT_ATLAS_WIDTH;
            int begin=left-v*lean/100;
            uint32_t col=mix_color(top,bottom,256+v*335/size);
            int sy=ps_min(OSK_FONT_CELL-1,row+1);
            const uint8_t *below=start+sy*OSK_FONT_ATLAS_WIDTH;
            for (int i=0;i<w;i++) {
                int colx=(i*FONT_SIZE+FONT_SIZE/2)/size;
                unsigned a=(src[colx]*3u+below[colx])/4;
                if (!a) continue;
                for (int k=0;k<=stroke;k++) blend(c,begin+i+k,base+v,col,a);
            }
        }
    }
}

static void headline(Canvas c,int cx,int y,int size,int limit,int lean,uint32_t top,uint32_t bottom,
                     const char *text)
{
    while (size>12 && ui_label_width(size,text)+size*lean/100>limit) --size;
    int x=cx-(ui_label_width(size,text)+size*lean/125)/2;
    int drop=ps_max(2,size/15);
    display_line(c,x+drop,y+drop,size,lean,black_ink,black_ink,text);
    display_line(c,x,y,size,lean,top,bottom,text);
}

static void lettering(Canvas c,int cx,int y,int size,int limit,uint32_t color,const char *text)
{
    while (size>12 && ui_label_width(size,text)>limit) --size;
    int x=cx-ui_label_width(size,text)/2;
    label(c,x+2,y+2,size,black_ink,text);
    label(c,x,y,size,color,text);
    label(c,x+1,y,size,color,text);
}

typedef const uint32_t *(*ImageSource)(int,int *,int *);
static bool picture_blit(Canvas c,ImageSource fetch,int id,int x,int y,int width,int height)
{
    int w,h;
    const uint32_t *src=fetch(id,&w,&h);
    if (!src || w<=0 || h<=0) return false;
    /* Bilinear enlargement of the disc's low resolution textures. */
    int scaled=fetch==arena_stage_image ? ps_max(height,width*h/w) : height;
    for (int j=0;j<height;j++) {
        int v=ps_max(0,((2*j+1+scaled-height)*h*128)/scaled-128);
        const uint32_t *row=src+(v>>8)*w,*next=row+((v>>8)+1<h ? w:0);
        for (int i=0;i<width;i++) {
            int u=ps_max(0,((2*i+1)*w*128)/width-128);
            int l=u>>8,r=l+1<w ? l+1:l,fx=u&255,fy=v&255;
            uint32_t a=row[l],b=row[r],d=next[l],e=next[r];
            if (!((a|b|d|e)>>24)) continue;
            unsigned alpha=(((a>>24)*(256-fx)+(b>>24)*fx)*(256-fy)+
                            ((d>>24)*(256-fx)+(e>>24)*fx)*fy)>>16;
            blend(c,x+i,y+j,mix_color(mix_color(a,b,fx),mix_color(d,e,fx),fy),alpha);
        }
    }
    return true;
}

static void stock(Canvas c,int fighter,int x,int y,int size)
{
    picture_blit(c,arena_stock_icon,fighter,x,y,size,size);
}

/* A converging wire grid for mode selection, brushed steel for character
 * select, and the layered violet checker pattern for stage selection. */
enum { WORLD,STEEL,VIOLET };
static void backdrop(Canvas c,int kind)
{
    for (int y=0;y<HEIGHT;y++) {
        uint32_t *row=c.p+y*c.stride;
        int j=y-502;
        for (int x=0;x<WIDTH;x++) {
            int i=x-960, u=x+2*y;
            if (kind==STEEL) {
                int band=(3*x-4*y+6144)&1023;
                int n=(band<100 ? 14:0)+(u%310<101 ? 10:0)+(band%240<4 ? 21:0);
                row[x]=mix_color(0xff020915,0xff496187,12+n+ps_abs(j)/17);
            } else if (kind==VIOLET) {
                int n=(x/85+y/85)%2*17+((x+y*2)%379<76?9:0);
                int k=ps_abs(i)/7+ps_abs(j)/10;
                row[x]=mix_color(0xff030417,i>0?0xff441861:0xff262783,n+k*k/248);
            } else {
                int k=(i*i+j*j*2)/12288;
                int streak=(x+2*y+((y-150)*(y-150)>>11))%570;
                int strength=ps_max(0,55-ps_abs(streak-240)/2)+((streak%43)<2?12:0);
                uint32_t col=mix_color(0xff090922,0xff121956,k);
                col=mix_color(col,x>1230 ? 0xffa14687:0xff2360c0,strength);
                /* Curve the axes at the edges, leaving quiet space behind words. */
                int a=(x*8+(i*j)/900)&383;
                int b=(y*8-(i*i)/1650+(i*j)/2500+2048)%352;
                int line=ps_min(ps_min(a,383-a),ps_min(b,351-b));
                if (line<13) col=mix_color(col,0xff9fa7fd,(13-line)*6);
                if (((unsigned)(x*12097+y*3571)*2654435761u>>18)==1) col=0xffd4e4ff;
                row[x]=col;
            }
        }
    }
}

static void player_panel(Canvas c,int x,int y,int w,int h,int seat,int fighter)
{
    uint32_t accent=seat%2 ? 0xff498fff : 0xffec4041;
    metal(c,x,y,w,h,10,accent);
    for (int j=0;j<h-20;j++) {
        int line=j%59;
        uint32_t shade=mix_color(0xff0b0a18,accent,175-j*115/h-(line<5 ? 25:0));
        fill(c,x+11,y+j+10,w-22,1,shade);
    }
    int size=ps_min(w-24,(h-10)*136/188);
    picture_blit(c,arena_portrait,fighter,x+(w-size)/2,y+h-10-size*188/136,size,size*188/136);
    if (fighter==19) stock(c,fighter,x+w-98,y+30,84);
}

typedef struct {int kind; const char *title;} KeyPrompt;

static void legend(Canvas c,const KeyPrompt prompts[],int n)
{
    int width=0;
    for (int i=0;i<n;i++) width+=100+ui_label_width(30,prompts[i].title);
    width-=23;
    int x=(WIDTH-width)/2;
    int padding=60;
    rounded(c,x-padding-4,941,width+padding*2+8,94,14,black_ink);
    rounded(c,x-padding,945,width+padding*2,86,12,0xffb6bed2);
    rounded(c,x-padding+4,949,width+padding*2-8,78,9,0xff08091a);
    for (int i=0;i<n;i++) {
        int len=ui_label_width(30,prompts[i].title);
        ps_icon(c,x+27,988,26,prompts[i].kind);
        lettering(c,x+64+len/2,999,30,len+2,white,prompts[i].title);
        x+=len+100;
    }
}

#define HINTS(...) do {const KeyPrompt prompts_[]={__VA_ARGS__}; legend(c,prompts_,COUNT(prompts_));} while (0)
