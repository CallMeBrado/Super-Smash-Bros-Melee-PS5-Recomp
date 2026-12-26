/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bounded binary WebSocket messages for the Melee relay. Adapted from
 * the Double Dash port, sharing the authenticated HTTPS client here. */
#include "net.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha1.h"
#include <netinet/tcp.h>

static bool contains_token(const char *p,const char *token) {
    size_t len=strlen(token);
    while (*p) {
        p+=strspn(p," \t,");
        size_t n=strcspn(p," \t,");
        if (n==len && !strncasecmp(p,token,len)) return true;
        p+=n;
    }
    return false;
}

static bool upgrade(TlsClient *w,const char *host,unsigned port,uint64_t end) {
    // RFC 6455 challenge and response. No extensions or subprotocols.
    unsigned char nonce[16],key[64],digest[20],accept[40];
    size_t len;
    if (mbedtls_ctr_drbg_random(&w->random,nonce,sizeof nonce) ||
        mbedtls_base64_encode(key,sizeof key,&len,nonce,sizeof nonce) || len!=24) return false;
    char request[512],reply[4096];
    int n=snprintf(request,sizeof request,
        "GET /match HTTP/1.1\r\nHost: %s:%u\r\nConnection: Upgrade\r\n"
        "Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n\r\n",
        host,port,key);
    if (n<0 || (size_t)n>=sizeof request || !transfer(w,true,request,(size_t)n,end)) return false;
    memcpy(key+24,"258EAFA5-E914-47DA-95CA-C5AB0DC85B11",36);
    if (mbedtls_sha1(key,60,digest) ||
        mbedtls_base64_encode(accept,sizeof accept,&len,digest,sizeof digest)) return false;
    size_t pos=0;
    do {
        if (pos+1>=sizeof reply || !transfer(w,false,reply+pos,1,end) || !reply[pos]) return false;
        pos++;
    } while (pos<4 || memcmp(reply+pos-4,"\r\n\r\n",4));
    reply[pos]=0;
    if (strncmp(reply,"HTTP/1.1 101 ",13)) return false;
    bool switched=false,connection=false,verified=false;
    char *header=strstr(reply,"\r\n")+2;
    while (*header!='\r') {
        char *next=strstr(header,"\r\n");
        if (!next) return false;
        *next=0;
        char *value=strchr(header,':');
        if (!value) return false;
        *value++=0;
        value+=strspn(value," \t");
        if (!strcasecmp(header,"Upgrade")) switched=contains_token(value,"websocket");
        if (!strcasecmp(header,"Connection")) connection=contains_token(value,"upgrade");
        if (!strcasecmp(header,"Sec-WebSocket-Accept")) {
            if (verified || strcmp(value,(const char*)accept)) return false;
            verified=true;
        }
        if (!strcasecmp(header,"Sec-WebSocket-Extensions") ||
            !strcasecmp(header,"Sec-WebSocket-Protocol")) return false;
        header=next+2;
    }
    return switched && connection && verified;
}

static bool send_frame(TlsClient *w,unsigned opcode,const unsigned char *data,size_t n) {
    unsigned char frame[1032];
    if (n>1024) return false;
    frame[0]=0x80|opcode;
    frame[1]=0x80|(n<126 ? n : 126);
    size_t i=2;
    if (n>=126) { frame[i++]=n>>8; frame[i++]=(unsigned char)n; }
    if (mbedtls_ctr_drbg_random(&w->random,frame+i,4)) return false;
    for (size_t j=0;j<n;j++) frame[i+4+j]=data[j]^frame[i+(j&3)];
    return transfer(w,true,frame,i+4+n,now_ms()+2000);
}

static bool ws_send(TlsClient *w,const char *data,size_t n) {
    return send_frame(w,2,(const unsigned char*)data,n);
}

static int ws_read(TlsClient *w,char *data,size_t size) {
    unsigned char header[2],ext[2];
    uint64_t end=now_ms()+2500;
    if (!transfer(w,false,header,2,end) || (header[0]&0x70) || (header[1]&0x80)) return -1;
    bool final=header[0]&0x80;
    unsigned op=header[0]&15,n=header[1];
    if (op>=8 && (!final || n>125)) return -1;
    if (n==127) return -1;
    if (n==126) {
        if (!transfer(w,false,ext,2,end)) return -1;
        n=ext[0]*256u+ext[1];
        if (n<126) return -1;
    }
    if (n>size || !transfer(w,false,data,n,end)) return -1;
    if (op==9) return send_frame(w,10,(const unsigned char*)data,n) ? 0 : -1;
    if (op==10) return 0;
    if (!final || op!=2 || !n) return -1;
    return (int)n;
}


static _Atomic bool stopped;
void arena_cancel(bool stop) { stopped=stop; }

void *arena_open(void)
{
    const char *host="melee.callmebrado.xyz";
    int fd=http_connect(host,443,&stopped);
    if (fd<0) return NULL;
    int one=1;
    setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one);
    TlsClient *w=tls_open(fd,host,&stopped);
    if (!w || !upgrade(w,host,443,now_ms()+6000)) {
        tls_free(w);
        close(fd);
        return NULL;
    }
    return w;
}
void arena_close(void *client)
{
    TlsClient *w=client;
    if (!w) return;
    close(w->fd);
    tls_free(w);
}
bool arena_write(void *client,const char *msg)
{
    return ws_send(client,msg,strlen(msg));
}
int arena_read(void *client,char *text,size_t cap,int timeout)
{
    TlsClient *w=client;
    if (cap<2 || stopped) return -1;
    if (!mbedtls_ssl_check_pending(&w->ssl)) {
        struct pollfd p={w->fd,POLLIN,0};
        int r=poll(&p,1,timeout);
        if (!r || (r<0 && errno==EINTR)) return 0;
        if (r<0 || !(p.revents&POLLIN)) return -1;
    }
    int n=ws_read(w,text,cap-1);
    if (n>0) text[n]=0;
    return n;
}
