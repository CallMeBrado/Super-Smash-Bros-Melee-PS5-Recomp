#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt the pinned GX renderer in the build directory without editing upstream."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / ".local/gcn-recomp/runtime"


def write_changed(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    data = text.encode()
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def generate(source, header, keys=None):
    upstream = RUNTIME / "gx/render_gl.cpp"
    code = upstream.read_text(encoding="utf-8")

    def patch(old, new, count=1):
        nonlocal code
        if code.count(old) != count:
            raise SystemExit(f"Unexpected GX source at {old!r}, check the pinned revision")
        code = code.replace(old, new)

    patch('#include "../runtime.h"', '#include "runtime.h"\n#include "gl_gx.h"')
    patch('bool write_png(const char* path, const uint8_t* rgba, int w, int h);',
          'static bool write_png(const char*, const uint8_t*, int, int) { return false; }')
    # Upstream handles Screen and returns just before the switch. Make the
    # remaining switch exhaustive without altering that early-return path.
    patch('switch (kind) {\n    case MorphKind::World:',
          'switch (kind) {\n    case MorphKind::Screen: return;\n    case MorphKind::World:')
    # Propagate setup errors to the shell instead of invoking the host fatal handler.
    patch('fatal("', 'gl_render::error("', 6)
    # GLAD targets desktop GL 3.3. Warm GLSL from the embedded keys even when
    # program binaries are unavailable. Remember new variants for the next boot.
    patch('if (g_shipped_keys && g_binaries_supported)', 'if (g_shipped_keys)')
    patch('if (g_shader_cache_path.empty()) return;\n    L.t0',
          'if (g_shader_cache_path.empty() && !g_shipped_keys) return;\n    L.t0')

    # PS5 batches triangle lists. A single oversized triangle maps exactly
    # the same source rectangle without the strip's extra submission.
    patch('vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);',
          'vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);')
    patch('glBindVertexArray(g_copy_vao);\n        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);',
          'glBindVertexArray(g_copy_vao);\n        glDrawArrays(GL_TRIANGLES, 0, 3);')
    patch('glUniform4fv(g_blit_u_rect, 1, rect);\n    glBindVertexArray(g_copy_vao);\n    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);',
          'glUniform4fv(g_blit_u_rect, 1, rect);\n    glBindVertexArray(g_copy_vao);\n    glDrawArrays(GL_TRIANGLES, 0, 3);')
    # Resolve the flat viewport mode before the driver compiles the shader.
    # This renderer never enters VR. The cache hashes the specialized source.
    patch('    const std::string vs_src = gen_vertex_shader();',
          '''    std::string vs_src = gen_vertex_shader();
    const auto vr = vs_src.find("uniform int u_vr;");
    if (vr != std::string::npos)
        vs_src.replace(vr, sizeof("uniform int u_vr;")-1, "const int u_vr=0;");''')
    # gl_PointCoord is undefined for triangles. Even a uniform guard retained
    # point setup in the console driver. Keep point sprites on their original
    # shader and remove that path at compile time for the other primitives.
    # The pinned generator clears the legacy fog key (fog is now a uniform).
    # Use that word only in our cache, without changing the shipped key ABI.
    patch('gen_pixel_shader(', 'primitive_shader(', 6)
    patch('static void shader_cache_open() {', '''static constexpr uint32_t point_variant = 0x504f494e;
static std::string primitive_shader(const ShaderKey &k) {
    auto source = gen_pixel_shader(k);
    if (k.fog != point_variant && k.num_texgens) {
        constexpr char decl[] = "uniform int u_points;";
        const auto pos = source.find(decl);
        if (pos != std::string::npos)
            source.replace(pos, sizeof(decl)-1, "const int u_points=0;");
    }
    return source;
}
#include "gl_prime.h"
static void shader_cache_open() {''')
    patch('canonicalize_shader_key(r.k);', '''const bool sprite = r.k.fog == point_variant;
            canonicalize_shader_key(r.k);
            if (sprite) r.k.fog = point_variant;''', 2)
    patch('    ShaderKey key = make_shader_key(st);', '''    ShaderKey key = make_shader_key(st);
    if (prim == 2 && key.num_texgens) key.fog = point_variant;''')
    # HD textures arrive asynchronously under an existing GX ID. Release the
    # old GL object and avoid expanding native BC7 blocks on the CPU.
    patch('#include "gl_gx.h"', '#include "gl_gx.h"\n#include "hd.h"\n#include "gl_hd.h"\n#include "gl_display.h"')
    patch('uint32_t last_used; uint64_t hash; };', 'uint32_t last_used; uint64_t hash; bool borrowed; };')
    patch('static std::unordered_map<uint32_t, GlTex> g_textures;',
          '''static std::unordered_map<uint32_t, GlTex> g_textures;
void bind_hd(uint32_t id,uint64_t hash,unsigned name,unsigned w,unsigned h,unsigned levels) {
    auto &t=g_textures[id];
    if (!t.borrowed && t.tex) glDeleteTextures(1,&t.tex);
    t={};
    t.tex=name; t.w=w; t.h=h; t.levels=levels; t.hash=hash; t.borrowed=true;
}''')
    patch('            glDeleteTextures(1, &it->second.tex);',
          '            if (!it->second.borrowed) glDeleteTextures(1, &it->second.tex);')
    patch('if (!reuse && old != g_textures.end()) glDeleteTextures(1, &old->second.tex);',
          'if (!reuse && old != g_textures.end() && !old->second.borrowed) glDeleteTextures(1, &old->second.tex);')
    patch('    GlTex g{};', '''    auto current=g_textures.find(t.id);
    if (current!=g_textures.end() && current->second.borrowed) return;
    GlTex g{};''')
    patch('    g.hash = t.hash;', '''    g.hash = t.hash;
    const bool blocks=hd::compressed(t);
    const bool allocated=gl_display_sample_storage((int)t.levels.size(),t.width,t.height,blocks);''')
    patch('    g_textures[t.id] = g;', '''    auto old=g_textures.find(t.id);
    if (old!=g_textures.end()) glDeleteTextures(1,&old->second.tex);
    g_textures[t.id] = g;''')
    # Keep the original sampler for copy and HUD passes, even when they
    # share the world's GX texture ID. A borrowed HD image supplies its
    # real level count here. Cache each factor instead of mutating bound
    # samplers or invalidating all texture bindings on a menu adjustment.
    patch('std::unordered_map<uint32_t, GLuint> g_samplers;',
          'std::unordered_map<uint64_t, GLuint> g_samplers;')
    patch('''static GLuint get_sampler(uint32_t mode0, uint32_t mode1, uint32_t levels) {
    uint32_t key = (mode0 & 0x3FFFFF) ^ (mode1 << 22) ^ (levels << 30);''',
          '''static GLuint get_sampler(uint32_t mode0, uint32_t mode1, uint32_t levels, bool world) {
    const bool linear_mips=levels>1 && (mode0&0x90)==0x90 && (mode0&0x60);
    const unsigned af=world && linear_mips ? gl_render::anisotropy : 1;
    const uint64_t key = (uint64_t(af)<<46) | (uint64_t(levels)<<38) |
                         (uint64_t(mode1 & 0xffff)<<22) | (mode0 & 0x3fffff);''')
    patch('    g_samplers[key] = s;',
          '''    if (af>1) glSamplerParameterf(s,gl_render::texture_anisotropy,GLfloat(af));
    g_samplers[key] = s;''')
    patch('get_sampler(mode0, bp[base + 4], gt->efb ? 1 : gt->levels);',
          '''get_sampler(mode0, bp[base + 4], gt->efb ? 1 : gt->levels,
                                      perspective && !prim && !view_space && !st.tex_is_efb[m]);''')
    patch('        glTexImage2D(GL_TEXTURE_2D, (GLint)l, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.levels[l].data());',
          '''        if (allocated && !blocks)
            glTexSubImage2D(GL_TEXTURE_2D,(GLint)l,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,t.levels[l].data());
        else if (allocated)
            glCompressedTexSubImage2D(GL_TEXTURE_2D,(GLint)l,0,0,w,h,0x8e8c,
                                      (GLsizei)(t.levels[l].size()*4),t.levels[l].data());
        else if (blocks)
            glCompressedTexImage2D(GL_TEXTURE_2D,(GLint)l,0x8e8c /* RGBA BPTC UNORM */,w,h,0,
                                   (GLsizei)(t.levels[l].size()*4),t.levels[l].data());
        else
            glTexImage2D(GL_TEXTURE_2D,(GLint)l,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,t.levels[l].data());''')
    patch('    if (dump) {\n        std::vector<uint8_t> px((size_t)t.width',
          '    if (dump && !hd::compressed(t)) {\n        std::vector<uint8_t> px((size_t)t.width')
    # A game may rotate through different XFB layouts. Dropping the index
    # alone leaves the supersampled GL storage resident until process exit.
    patch('    if (g_xfbs.size() > 8) g_xfbs.erase(g_xfbs.begin());',
          '''    if (g_xfbs.size() > 8) {
        glDeleteFramebuffers(1, &g_xfbs.front().fbo);
        glDeleteTextures(1, &g_xfbs.front().tex);
        g_xfbs.erase(g_xfbs.begin());
    }''')
    # The platform composites the output texture with its own UI and
    # letterboxes exactly once. Retain GX's source rect and XFB assembly.
    patch('    int vw = w, vh = w * 3 / 4;\n    if (vh > h) { vh = h; vw = h * 4 / 3; }',
          '    int vw = w, vh = h;')
    # One draw can cover contiguous whole triangle lists with identical
    # state and vertex base. Do not collapse z-freeze setup, strips, copy
    # barriers or instrumented draws. Keep the original command stream intact.
    patch('    if (!again) {', """    bool combine=!again && !leave_out && g_hide.empty() &&
                 !getenv("GCN_DRAWLOG") && !getenv("GCN_DRAWLOG_COPY") &&
                 !getenv("GCN_DRAW_SKIP") && !getenv("GCN_PIXEL");
    for (const auto &state:b.states)
        if (state.bp[0] & (1u<<19)) { combine=false; break; }
    if (!again) {""")
    patch('            if (!zfreeze) zfreeze_plane(b, c, g_zplane);',
          '            if (!combine && !zfreeze) zfreeze_plane(b, c, g_zplane);')
    patch('            draw_cmd(b, c);', """            Cmd run=c;
            if (combine && !c.prim && c.count%3==0) {
                while (ci+1<b.cmds.size()) {
                    const auto &next=b.cmds[ci+1];
                    if (next.type!=CmdType::Draw || next.prim || next.count%3 ||
                        next.state!=c.state || next.base_vertex!=c.base_vertex ||
                        next.first!=run.first+run.count) break;
                    run.count+=next.count;
                    ++ci;
                }
            }
            draw_cmd(b,run);
            ++gl_render::work.draws;""")
    # The endpoint uses the same textures and draw order as the extra
    # pass. Retire and upload resources only once per incoming batch.
    patch('#include "gl_gx.h"', '#include "gl_gx.h"\n#ifdef MELEE_TEST_120\nnamespace interp { extern bool replay; }\n#endif')
    patch('        g_render_frame++;', """#ifdef MELEE_TEST_120
        if (!interp::replay) {
#endif
        g_render_frame++;""")
    patch('        g_vertex_set = (g_vertex_set + 1) % kVertexRing;', """#ifdef MELEE_TEST_120
        }
#endif
        g_vertex_set = (g_vertex_set + 1) % kVertexRing;""")
    write_changed(Path(source), code)

    # New profiles start with an empty cache. A title can supply a local
    # shader key list from the same pinned compiler as an optional input.
    data = Path(keys).read_bytes() if keys is not None else b""
    encoded = [", ".join(map(str, data[i:i+24])) for i in range(0, len(data), 24)]
    body = ",\n".join(encoded) or "0"
    write_changed(Path(header),
                  "static constexpr unsigned char shader_keys[] = {\n" + body + "\n};\n"
                  f"static constexpr unsigned shader_keys_size = {len(data)}u;\n")


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        raise SystemExit("Usage: gl_patch.py <generated.cpp> <shader_keys.h> [keys.bin]")
    generate(*sys.argv[1:])
