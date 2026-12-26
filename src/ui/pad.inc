/* SPDX-License-Identifier: GPL-3.0-or-later */
/* DualSense prompt graphics. Face indices match the physical pad bit numbers. */
enum { PS_OPTIONS=3, PS_TRI=12, PS_CIRCLE=13, PS_X=14, PS_SQUARE=15, PS_DPAD=16 };

static int ps_abs(int i) { return i<0 ? -i:i; }
static int ps_max(int i,int j) { return i>j ? i:j; }
static int ps_min(int i,int j) { return i<j ? i:j; }

static void ps_shoulder(Canvas c,int x,int y,const char *name)
{
    rounded(c,x-26,y-15,52,30,9,0xff161b26);
    rounded(c,x-24,y-13,48,26,7,0xff96a3b4);
    rounded(c,x-23,y-11,46,24,7,key);
    center(c,x,y+7,19,white,name);
}

static void ps_icon(Canvas c,int x,int y,int r,int kind)
{
    if (kind==PS_OPTIONS) {
        for (int i=-1;i<=1;i++) {
            int h=i ? r/3 : r/2;
            fill(c,x+i*9-2,y-r-2,4,h,white);
        }
        rounded(c,x-10,y-r/2,21,r*3/2+4,10,0xffafb7c7);
        rounded(c,x-7,y-r/2+2,15,r*3/2,7,0xff252739);
        return;
    }
    if (kind==PS_DPAD || (kind>=4 && kind<=7)) {
        for (int i=0;i<4;i++) for (int d=2;d<=r;d++) {
            int half=ps_min(d-1,r*3/10);
            int active=kind==PS_DPAD || kind==i+4;
            for (int a=-half;a<=half;a++) {
                int border=ps_abs(a)>=half-1 || d>=r-1;
                uint32_t color=border ? 0xff151824 : active ? 0xffe8edf9 : 0xff646b80;
                blend(c,x+(i%2 ? (i==1?d:-d) : a),y+(i%2 ? a : (i==0?-d:d)),color,255);
            }
        }
        return;
    }
    if (kind<12 || kind>15) return;
    static const uint32_t colors[]={0xff54ffbf,0xffff6969,0xff7ebcff,0xffff94dc};
    /* 4x coverage on the outlines keeps the icons legible at 720p too. */
    for (int j=-r;j<=r;j++) for (int i=-r;i<=r;i++) {
        int d=i*i+j*j;
        if (d>r*r) continue;
        uint32_t shell=d>(r-1)*(r-1) ? 0xff050714 :
                       d>(r-3)*(r-3) ? (j<0?0xfff8fbff:0xff969fb5) :
                       0xff101326u+0x10101u*(unsigned)((r-j)*28/(2*r));
        blend(c,x+i,y+j,shell,255);
        unsigned on=0;
        for (int v=-1;v<=1;v+=2) for (int u=-1;u<=1;u+=2) {
            int a=ps_abs((4*i+u)*16/r), b=(4*j+v)*16/r, h=ps_abs(b);
            if (kind==PS_X) on+=ps_abs(a-h)<=8 && a+h<62;
            if (kind==PS_SQUARE) on+=ps_max(a,h)>=24 && ps_max(a,h)<=34;
            if (kind==PS_CIRCLE) on+=a*a+b*b>=29*29 && a*a+b*b<=40*40;
            if (kind==PS_TRI) on+=b<=31 && a*7-4*b<=166 && (b>=19 || a*7-4*b>=94);
        }
        if (on) blend(c,x+i,y+j,colors[kind-12],on*255/4);
    }
}
