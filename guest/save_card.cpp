// SPDX-License-Identifier: GPL-3.0-or-later
// Storage for the pinned runtime's slot A. The original EXI commands,
// formatting and serial number generation stay in hw/memcard.cpp.
#include "save_card.h"
#include "hw/memcard.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace save_card {
namespace {
constexpr size_t block=8192, capacity=64*block;
std::string profile, sound_path;
bool mounted;

bool directory(const std::string &path) {
    if (!mkdir(path.c_str(),0700)) return true;
    struct stat st{};
    return !stat(path.c_str(),&st) && S_ISDIR(st.st_mode);
}

enum class Read { Missing, Complete, Failed };

// An unreadable, short or oversized card must never turn into a fresh save.
Read read_file(const std::string &path, void *bytes, size_t size) {
    int fd=open(path.c_str(),O_RDONLY);
    if (fd<0) return errno==ENOENT ? Read::Missing : Read::Failed;
    size_t done=0;
    while (done<size) {
        ssize_t n=read(fd,static_cast<uint8_t*>(bytes)+done,size-done);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) break;
        done+=size_t(n);
    }
    uint8_t extra;
    bool ok=done==size && read(fd,&extra,1)==0;
    return close(fd)==0 && ok ? Read::Complete : Read::Failed;
}

bool write_file(const std::string &path, const void *bytes, size_t size) {
    int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);
    if (fd<0) return false;
    size_t done=0;
    while (done<size) {
        ssize_t n=write(fd,static_cast<const uint8_t*>(bytes)+done,size-done);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) break;
        done+=size_t(n);
    }
    bool ok=done==size && fsync(fd)==0;
    if (close(fd)) ok=false;
    if (!ok) unlink(path.c_str());
    return ok;
}

bool replace(const std::string &path, const std::vector<uint8_t> &data) {
    const std::string tmp=path+".tmp";
    if (!write_file(tmp,data.data(),data.size())) return false;
    if (!rename(tmp.c_str(),path.c_str())) return true;
    unlink(tmp.c_str());
    return false;
}

uint16_t word(const uint8_t *p) { return (p[0]<<8)|p[1]; }

bool checksum(const uint8_t *p,size_t size,const uint8_t *stored) {
    uint16_t sum=0, inverse=0;
    for (size_t i=0;i<size;i+=2) {
        unsigned x=word(p+i);
        sum+=x;
        inverse+=0xffff-x;
    }
    return (sum==0xffff ? 0 : sum)==word(stored) &&
           (inverse==0xffff ? 0 : inverse)==word(stored+2);
}

// Both metadata tables are double buffered by the game. A single valid
// copy of each is sufficient following an interrupted card operation.
bool valid(const uint8_t *card) {
    auto dir=[&](const uint8_t *p) {return checksum(p,block-4,p+block-4);};
    auto bat=[&](const uint8_t *p) {return checksum(p+4,block-4,p);};
    return word(card+0x22)==4 && checksum(card,508,card+508) &&
           (dir(card+block) || dir(card+2*block)) &&
           (bat(card+3*block) || bat(card+4*block));
}

Read load(const std::string &path, std::vector<uint8_t> &data) {
    auto read_card=[&](const std::string &name) {
        Read r=read_file(name,data.data(),data.size());
        return r==Read::Complete && !valid(data.data()) ? Read::Failed : r;
    };
    const std::string backup=path+".bak";
    Read r=read_card(path);
    if (r==Read::Failed) return r;
    if (r==Read::Complete)
        return replace(backup,data) ? Read::Complete : Read::Failed;

    // A missing primary with a backup is never a new player.
    r=read_card(backup);
    if (r==Read::Failed) return r;
    if (r==Read::Complete)
        return replace(path,data) ? Read::Complete : Read::Failed;

    return Read::Missing;

}
}

const char *select_profile(const char *data, int32_t user) {
    mounted=false;
    sound_path.clear();
    if (!data || !*data || user<0 || user==0xff) return nullptr;
    const std::string root=data;
    char owner[9];
    std::snprintf(owner,sizeof owner,"%08x",unsigned(user));
    std::string profiles=root+"/profiles";
    profile=profiles+"/"+owner;
    if (!directory(profiles) || !directory(profile)) return nullptr;
    sound_path=profile+"/sound-mode.bin";
    profile+="/memcard_a.raw";
    return profile.c_str();
}

bool ready() { return mounted; }

bool load_stereo() {
    uint8_t value=1;
    return sound_path.empty() || read_file(sound_path,&value,1)!=Read::Complete || value!=0;
}

bool store_stereo(bool stereo) {
    return !sound_path.empty() && replace(sound_path,{static_cast<uint8_t>(stereo)});
}
}

MemCard::MemCard(const std::string &path, uint32_t size_mbit)
    : path_(path), size_mbit_(size_mbit), status_(0x41) { // unlocked and ready
    using namespace save_card;
    if (path!=profile || size_mbit!=4) return;
    data_.resize(capacity);
    Read r=load(path,data_);
    if (r==Read::Failed) return;
    if (r==Read::Missing) {
        format();
        dirty_=true;
        flush();
        if (dirty_) return;
    }
    mounted=true;
}

void MemCard::flush() {
    if (!dirty_) return;
    if (save_card::replace(path_,data_)) dirty_=false;
    // Let the game's normal CARD error and retry handling run. A failed
    // operation must retain the previous file and never report success.
    else if (cmd_==0xf2) status_|=0x08;
    else if (cmd_==0xf1 || cmd_==0xf4) status_|=0x10;
}
