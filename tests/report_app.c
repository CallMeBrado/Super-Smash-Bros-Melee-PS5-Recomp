/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Run Pulse through the actual application, port overlay, GX renderer,
 * scheduler and worker. Only the HTTPS boundary is replaced. */
#include "app.h"
#include "game_config.h"
#include "guest.h"
#include "gl_display.h"
#include "https_post.h"
#include "reports.h"

#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static _Atomic int reports, shots;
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
        assert(!reports && !shots);
        snprintf(reply,cap,"{\"ok\":true,\"shot_interval\":300,\"interval\":60,\"live\":1}");
        ++reports;
    } else {
        assert(strstr(path,"/api/v1/screenshot?project=pulse-ps5&install=")==path);
        assert(strstr(path,"&width=480&height=270&format=rgb24"));
        assert(reports==1 && !shots && len==REPORT_WIDTH*REPORT_HEIGHT*3);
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
    uint64_t now=1000000;
    while (!shots) {
        app_frame(pixels,1920,now,pads);
        assert(gl_display_swap(pixels)>=0);
        if (guest_presented()>=3) now+=16667;
        usleep(3000);
    }
    app_shutdown();
    gl_display_shutdown();
    assert(reports==1 && shots==1);
    puts("Pulse app -> game-only frame -> mock collector passed");
    fflush(NULL);
    _Exit(0);
}
