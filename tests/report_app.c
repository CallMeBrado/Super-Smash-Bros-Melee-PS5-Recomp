/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Run Pulse through the actual application, port overlay, GX renderer,
 * scheduler and worker. Only the HTTPS boundary is replaced. */
#include "app.h"
#include "game_config.h"
#include "guest.h"
#include "gl_display.h"
#include "https_post.h"
#include "reports.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "third_party/stb_image.h"
#pragma clang diagnostic pop

#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static _Atomic int reports, shots, checks, live, closes;
static uint32_t pixels[1920*1080];
static const char *output;

int https_post(const char *host,unsigned port,const char *path,const char *type,
               const void *data,size_t len,char *reply,size_t cap,const _Atomic bool *cancel)
{
    assert(!strcmp(host,"logs.callmebrado.xyz") && port==443 && !*cancel);
    if (!strcmp(path,"/api/v1/ingest")) {
        assert(!strcmp(type,"application/json") && len==strlen(data));
        assert(strstr(data,"\"project\":\"pulse-ps5\"") && strstr(data,"boot=2 pc=0x80004000"));
        assert(strstr(data,"render=480p pads=1") && strstr(data,"\"state\":\"in game\""));
        assert(live || (!reports && !shots));
        snprintf(reply,cap,"{\"ok\":true,\"shot_interval\":300,\"interval\":60,%s"
                 "\"notice_id\":5,\"notice\":\"Hello from the collector\"}",
                 live<3 ? "\"live\":1,\"live_fps\":5,\"live_h\":720," : "");
        ++reports;
    } else if (!strcmp(path,"/api/v1/release")) {
        assert(!strcmp(data,"{\"project\":\"pulse-ps5\",\"version\":\"1.0.0\"}"));
        snprintf(reply,cap,"{\"ok\":true,\"update\":1,\"latest\":\"1.1.0\",\"notes\":\"- Test\"}");
        ++checks;
    } else {
        assert(strstr(path,"/api/v1/screenshot?project=pulse-ps5&install=")==path);
        assert(strstr(path,"&width=480&height=270&format=rgb24"));
        assert(reports && !shots && len==REPORT_WIDTH*REPORT_HEIGHT*3);
        const unsigned char *rgb=data;
        unsigned bright=0;
        for (int y=0;y<REPORT_HEIGHT;y++) {
            for (int x=0;x<REPORT_WIDTH;x++,rgb+=3) {
                if (x<60 || x>=420) assert(!(rgb[0]|rgb[1]|rgb[2]));
                else if (rgb[2]>140) ++bright;
            }
        }
        assert(bright>400);
        FILE *f=fopen(output,"wb");
        assert(f && fwrite(data,1,len,f)==len && !fclose(f));
        snprintf(reply,cap,"{\"ok\":true}");
        ++shots;
    }
    return 200;
}

void https_close(void) { ++closes; }

/* The collector answers as if someone is watching for three pictures. */
int https_post_keep(const char *host,unsigned port,const char *path,const char *type,
                    const void *data,size_t len,char *reply,size_t cap,const _Atomic bool *cancel)
{
    if (!strcmp(path,"/api/v1/ingest")) return https_post(host,port,path,type,data,len,reply,cap,cancel);
    if (!strcmp(path,"/api/v1/poll")) {
        assert(strstr(data,"{\"project\":\"pulse-ps5\",\"install\":\"")==data);
    } else {
        assert(strstr(path,"/api/v1/live?project=pulse-ps5&install=")==path);
        assert(strstr(path,"&width=1280&height=720&format=jpeg") && !strcmp(type,"image/jpeg"));
        int w,h,n;
        unsigned char *rgb=stbi_load_from_memory(data,(int)len,&w,&h,&n,3);
        assert(rgb && w==1280 && h==720);
        /* The same game picture as the screenshot, without the port's menu. */
        unsigned bright=0;
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            const unsigned char *p=rgb+3*(y*w+x);
            if (x<144 || x>=1136) assert(p[0]<12 && p[1]<12 && p[2]<12);
            else if (p[2]>140) ++bright;
        }
        assert(bright>2800);
        stbi_image_free(rgb);
        ++live;
    }
    snprintf(reply,cap,live<3 ? "{\"ok\":true,\"live\":1,\"live_fps\":5,\"live_h\":720}" : "{\"ok\":true}");
    return 200;
}

static void note(const char *s,int i) { (void)s; (void)i; }

int main(int argc,char **argv)
{
    assert(argc==3);
    alarm(35);
    output=argv[2];
    setenv("EGL_PLATFORM","surfaceless",1);
    setenv("MESA_SHADER_CACHE_DISABLE","true",1);
    assert(gl_display_init(480,60,note));
    app_init(argv[1],argv[1],60);
    app_save_user(1);
    AppPad pads[4]={{0,128,128,128,128,0,0,1}};
    uint64_t now=1000000,shown=0;
    unsigned band=0,ends=0;
    while (!shots || !ends || live<3 || reports_update()->state!=UPDATE_AVAILABLE) {
        app_frame(pixels,1920,now,pads);
        /* The notice covers the top for eight seconds. The screenshot taken
         * meanwhile must not contain it. */
        const uint32_t p=pixels[1920*60+500];
        if (p==0xff263480u && !band) { band=1; shown=now; pixels[1920*60+500]=0; }
        else if (band && !ends) {
            if (p==0xff263480u) pixels[1920*60+500]=0;
            else { ends=1; assert(now-shown>=7900000 && now-shown<=8100000); }
        }
        assert(gl_display_swap(pixels)>=0);
        if (guest_presented()>=3) now+=16667;
        usleep(3000);
    }
    app_shutdown();
    gl_display_shutdown();
    assert(reports>=1 && shots==1 && checks==1 && live==3 && closes && reports_update()->state==UPDATE_OFF);
    assert(!strcmp(reports_update()->latest,"1.1.0"));
    puts("Pulse app -> notice, update check, game-only frame, Live View -> mock collector passed");
    fflush(NULL);
    _Exit(0);
}
