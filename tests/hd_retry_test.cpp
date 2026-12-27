// SPDX-License-Identifier: GPL-3.0-or-later
// Fill the HD texture cache, then check that a replacement turned away for
// lack of room is loaded again later. The pack and OpenGL are replaced.
#include "../guest/gl_hd.cpp"
#include <cassert>
#include <cstdio>

static std::shared_ptr<gx::TexData> queued;
static unsigned requests=0,bound=0;
static GLenum upload_error=GL_NO_ERROR,pending=GL_NO_ERROR;

namespace hd {
const TexPack *archive() { return nullptr; }
unsigned take_key(uint32_t id) { return id<100 ? id : 0; }
bool request(unsigned key) {
    ++requests;
    queued=std::make_shared<gx::TexData>();
    queued->id=key;
    queued->width=queued->height=4;
    queued->levels.emplace_back(16,~0u);
    return true;
}
std::shared_ptr<gx::TexData> receive() { return std::move(queued); }
}
gx::Batch::~Batch()=default;
namespace gx { void bind_hd(uint32_t,uint64_t,unsigned name,unsigned,unsigned,unsigned) { bound=name; } }
namespace gl_render { void error(const char *,...) {} }
extern "C" int gl_display_sample_storage(int,int,int,int) { return 0; }
extern "C" unsigned texpack_entries(const TexPack *) { return 0; }
extern "C" const char *texpack_key(const TexPack *,unsigned,unsigned *,unsigned *) { return nullptr; }

// Each game load is a new GX ID for the same entry in the pack.
static void load(unsigned key) {
    gx::Batch b;
    auto t=std::make_shared<gx::TexData>();
    t->id=key;
    b.new_textures={t};
    gl_hd::pump(&b,false);
    for (int i=0;i<4;++i) gl_hd::pump(nullptr,false);
    // A finished image is attached with the next game frame.
    gx::Batch next;
    gl_hd::pump(&next,false);
}
static void unload(unsigned key) {
    gx::Batch b;
    b.dead_textures={key};
    gl_hd::pump(&b,false);
}

int main() {
    using namespace gl_hd;
    glGetError=[]() -> GLenum { auto e=pending; pending=GL_NO_ERROR; return e; };
    glActiveTexture=[](GLenum) {};
    glPixelStorei=[](GLenum,GLint) {};
    glGenTextures=[](GLsizei,GLuint *id) { *id=7; };
    glDeleteTextures=[](GLsizei,const GLuint *) {};
    glBindTexture=[](GLenum,GLuint) {};
    glTexParameteri=[](GLenum,GLenum,GLint) {};
    glTexImage2D=[](GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void *) { pending=upload_error; };
    glTexSubImage2D=[](GLenum,GLint,GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,const void *) {};
    cache.slots.resize(3);

    cache.stats.resident=limit;
    load(1);
    assert(requests==1 && !bound && cache.slots[1].state==State::Empty && stats().failed==1);
    unload(1);
    cache.stats.resident=0;
    load(1);
    assert(requests==2 && bound==7 && cache.slots[1].state==State::Ready);

    // A texture the driver refuses is not requested again.
    bound=0;
    upload_error=GL_INVALID_VALUE;
    load(2);
    assert(requests==3 && !bound && cache.slots[2].state==State::Failed);
    unload(2);
    upload_error=GL_NO_ERROR;
    load(2);
    assert(requests==3 && !bound);
    puts("HD texture retry checks passed");
}
