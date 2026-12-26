/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "setup.h"
#include "game_config.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SYSTEM_END = 0x2440, DOL_HEADER = 0x100, MAX_DOL = 24*1024*1024 };
_Static_assert(sizeof GCF_DISC_ID == 7, "Expected a six-character GameCube disc ID");
_Static_assert(sizeof GCF_DOL_SHA256 == 65, "Expected a SHA-256 executable digest");

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}

static uint32_t rotate(uint32_t word, unsigned count)
{
    return (word >> count) | (word << (32-count));
}

/* Standard SHA-256 compression (FIPS 180-4). Both the host check and PS5
 * build use the same code, without requiring a networking/TLS library. */
static void sha_block(uint32_t state[8], const unsigned char *src)
{
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t w[64];
    for (unsigned i=0;i<16;++i) w[i]=be32(src+4*i);
    for (unsigned i=16;i<64;++i) {
        uint32_t x=w[i-15],y=w[i-2];
        w[i]=w[i-16]+(rotate(x,7)^rotate(x,18)^(x>>3))+w[i-7]+(rotate(y,17)^rotate(y,19)^(y>>10));
    }
    uint32_t a=state[0],b=state[1],c=state[2],d=state[3];
    uint32_t e=state[4],f=state[5],g=state[6],h=state[7];
    for (unsigned i=0;i<64;++i) {
        uint32_t t1=h+(rotate(e,6)^rotate(e,11)^rotate(e,25))+((e&f)^(~e&g))+k[i]+w[i];
        uint32_t t2=(rotate(a,2)^rotate(a,13)^rotate(a,22))+((a&b)^(a&c)^(b&c));
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    state[0]+=a; state[1]+=b; state[2]+=c; state[3]+=d;
    state[4]+=e; state[5]+=f; state[6]+=g; state[7]+=h;
}

/* Hash the exact DOL span, including section padding but excluding any
 * following ISO padding. This is a revision check against the build. */
static bool matches_dol(FILE *disc, uint32_t offset, uint32_t length)
{
    uint32_t state[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    if (fseek(disc,offset,SEEK_SET)) return false;
    unsigned char buf[8192];
    uint32_t remaining=length;
    while (remaining>=64) {
        size_t n=remaining<sizeof buf ? remaining&~63u : sizeof buf;
        if (fread(buf,1,n,disc)!=n) return false;
        for (size_t i=0;i<n;i+=64) sha_block(state,buf+i);
        remaining-=(uint32_t)n;
    }
    size_t end=remaining<56 ? 64 : 128;
    memset(buf,0,end);
    if (fread(buf,1,remaining,disc)!=remaining) return false;
    buf[remaining]=0x80;
    uint64_t bits=(uint64_t)length*8;
    for (unsigned i=0;i<8;++i) buf[end-1-i]=(unsigned char)(bits>>(8*i));
    sha_block(state,buf);
    if (end==128) sha_block(state,buf+64);
    static const char hex[]="0123456789abcdef";
    for (unsigned i=0;i<64;++i) {
        unsigned digit=(state[i/8]>>(28-4*(i%8)))&15;
        if (hex[digit]!=GCF_DOL_SHA256[i]) return false;
    }
    return true;
}

static bool valid_memory(uint32_t address,uint32_t length,uint32_t ceiling)
{
    return address>=0x80000000u && address<ceiling && length<=ceiling-address;
}

static bool valid_dol(FILE *disc, uint32_t size, uint32_t dol,
                      uint32_t fst, uint32_t fst_len, uint32_t ceiling)
{
    unsigned char h[DOL_HEADER];
    if (dol<SYSTEM_END || dol>size-DOL_HEADER || fseek(disc,dol,SEEK_SET) ||
        fread(h,1,sizeof h,disc)!=sizeof h) return false;
    uint32_t entry=be32(h+0xe0), bss=be32(h+0xd8), bytes=be32(h+0xdc);
    if (entry!=GCF_ENTRY || (entry&3) || (bytes && !valid_memory(bss,bytes,ceiling))) return false;
    /* BSS may span initialized data sections. The runtime clears it
     * before it populates the text and data sections. */
    bool have_entry=false;
    uint32_t length=DOL_HEADER;
    for (unsigned i=0;i<18;++i) {
        uint32_t off=be32(h+4*i), addr=be32(h+0x48+4*i), n=be32(h+0x90+4*i);
        if (!n) continue;
        if (off<DOL_HEADER || off>MAX_DOL || n>MAX_DOL-off ||
            !valid_memory(addr,n,ceiling)) return false;
        if (i<7 && n>=4 && entry>=addr && entry-addr<=n-4) have_entry=true;
        if (off+n>length) length=off+n;
    }
    if (!have_entry || length>size-dol || (dol<fst+fst_len && fst<dol+length)) return false;
    return matches_dol(disc,dol,length);
}

/* Directory end indices are exclusive. Follow validated parent links as
 * directories close rather than trusting a fixed file count or nesting limit. */
static bool valid_table(const unsigned char *fst,uint32_t length,uint32_t size)
{
    uint32_t count=be32(fst+8),parent=0;
    if (be32(fst)!=0x01000000 || be32(fst+4) || !count || count>length/12) return false;
    uint32_t names_end=length;
    while (names_end>12*count && fst[names_end-1]) --names_end;
    for (uint32_t i=1;i<count;++i) {
        while (parent && i==be32(fst+12*parent+8)) parent=be32(fst+12*parent+4);
        const unsigned char *entry=fst+12*i;
        uint32_t name=12*count+(be32(entry)&0xffffff);
        uint32_t off=be32(entry+4), n=be32(entry+8);
        if (name>=names_end || !fst[name]) return false;
        if (entry[0]==1) {
            if (off!=parent || n<=i || n>be32(fst+12*parent+8)) return false;
            parent=i;
        } else if (entry[0] || off>size || n>size-off) return false;
    }
    return true;
}

int setup_valid_disc(const char *file)
{
    if (!file) return 0;
    FILE *disc=fopen(file,"rb");
    if (!disc) return 0;
    bool ok=false;
    unsigned char hdr[0x440];
    if (fread(hdr,1,sizeof hdr,disc)!=sizeof hdr ||
        memcmp(hdr,GCF_DISC_ID,6) || hdr[6]!=GCF_DISC_NUMBER || hdr[7]!=GCF_REVISION ||
        be32(hdr+28)!=0xc2339f3d || !memchr(hdr+32,0,0x400) || fseek(disc,0,SEEK_END)) goto done;
    long total=ftell(disc);
    if (total<SYSTEM_END || total>SETUP_MAX_ISO) goto done;
    uint32_t size=(uint32_t)total,dol=be32(hdr+0x420),fst=be32(hdr+0x424);
    uint32_t len=be32(hdr+0x428),cap=be32(hdr+0x42c);
    if (fst<SYSTEM_END || fst>size || len<12 || len>size-fst || len>cap || cap>=0x017fe000u) goto done;
    uint32_t ceiling=(0x817fe000u-cap)&~31u;
    unsigned char *table=malloc(len);
    if (!table) goto done;
    ok=fseek(disc,fst,SEEK_SET)==0 && fread(table,1,len,disc)==len && valid_table(table,len,size);
    free(table);
    if (ok) ok=valid_dol(disc,size,dol,fst,len,ceiling);
done:
    fclose(disc);
    return ok;
}
