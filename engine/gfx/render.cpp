#include "render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "shaders.h"

namespace mo {
f64 profNow();


namespace {
const int GRID_N = 48;
const f32 GRID_CELL = 4.0f;
const int MAX_LIGHTS = 96;
const int SPOT_RES = 1024;
const int INST_F = 20;   // 每個實例 20 個 float

struct FrameU {
    f32 viewProj[16], invViewProj[16], view[16], shadowMat[4][16];
    f32 cascade[4], cascadeTexel[4], shadowInfo[4], camPos[4], screen[4], sunDir[4], sunColor[4], skyZenith[4], skyHorizon[4], ground[4], fogColor[4], fogParams[4],
        wind[4], proj[4], grid[4], gi0[4], gi1[4], giDim[4], giBase0[4], giBase1[4], quality[4], misc[4], grade[4];
    f32 prevViewProj[16], prevCam[4];
    f32 mount[4], mountColor[4];
};
FrameU FU;
f32 g_spotMat[4][16];
Mat4 g_cascadeVP[4];
Mat4 g_spotVP[4];
f32 g_cascadeReach[4];

void set4(f32* d, f32 a, f32 b, f32 c, f32 e) { d[0] = a; d[1] = b; d[2] = c; d[3] = e; }
void set4(f32* d, Vec3 v, f32 w) { d[0] = v.x; d[1] = v.y; d[2] = v.z; d[3] = w; }

GLuint mkShader(GLenum type, const char* body, const char* name) {
    GLuint s = glCreateShader(type);
    const char* src[2] = {glsl::COMMON, body};
    glShaderSource(s, 2, src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        GLsizei n = 0;
        glGetShaderInfoLog(s, sizeof(log) - 1, &n, log);
        log[n] = 0;
        fprintf(stderr, "mooso: shader %s (%s) failed:\n%s\n", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
    }
    return s;
}
void mkProg(Gfx::Prog& p, const char* vs, const char* fs, const char* name) {
    GLuint v = mkShader(GL_VERTEX_SHADER, vs, name), f = mkShader(GL_FRAGMENT_SHADER, fs, name);
    p.id = glCreateProgram();
    glAttachShader(p.id, v);
    glAttachShader(p.id, f);
    glLinkProgram(p.id);
    GLint ok = 0;
    glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetProgramInfoLog(p.id, sizeof(log) - 1, &n, log);
        log[n] = 0;
        fprintf(stderr, "mooso: program %s link failed: %s\n", name, log);
    }
    glDeleteShader(v);
    glDeleteShader(f);
    GLuint bi = glGetUniformBlockIndex(p.id, "Frame");
    if (bi != GL_INVALID_INDEX) glUniformBlockBinding(p.id, bi, 0);
    bi = glGetUniformBlockIndex(p.id, "Lights");
    if (bi != GL_INVALID_INDEX) glUniformBlockBinding(p.id, bi, 1);
    glUseProgram(p.id);
    static const struct { const char* n; int unit; } S[] = {{"uBones", 0}, {"uShadowMap", 1}, {"uSpotMap", 2}, {"uLightGrid", 3}, {"uGiA0", 4}, {"uGiB0", 5}, {"uGiA1", 6}, {"uGiB1", 7},
        {"uAoTex", 8}, {"uScene", 9}, {"uBloom", 10}, {"uShaftTex", 11}, {"uDepth", 12}, {"uLumaTex", 13}, {"uHist", 14}, {"uTex", 9}, {"uHitA", 9}, {"uHitB", 10}, {"uRadiance", 9}, {"uGiSelf", 4}};
    for (auto& s : S) { GLint l = glGetUniformLocation(p.id, s.n); if (l >= 0) glUniform1i(l, s.unit); }
}
void bindTex(int unit, GLenum target, GLuint tex) { glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(target, tex); }
GLuint mkTex2D(GLenum fmt, int w, int h, GLenum filter, GLenum wrap = GL_CLAMP_TO_EDGE) {
    GLuint t;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, fmt, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return t;
}
void mkTarget(Gfx::Target& t, GLenum fmt, int w, int h, GLenum filter = GL_LINEAR) {
    if (t.tex) { glDeleteTextures(1, &t.tex); glDeleteFramebuffers(1, &t.fbo); }
    t.w = w; t.h = h;
    t.tex = mkTex2D(fmt, w, h, filter);
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "mooso: target %dx%d fmt %x incomplete\n", w, h, fmt);
}
void bindTarget(const Gfx::Target& t) { glBindFramebuffer(GL_FRAMEBUFFER, t.fbo); glViewport(0, 0, t.w, t.h); }
Vec3 fib(int i, int n) {
    f32 fi = i + 0.5f, cy = 1 - 2 * fi / n, sy = msqrt(mmax(1 - cy * cy, 0.0f));
    return {mcos(2.39996323f * fi) * sy, cy, msin(2.39996323f * fi) * sy};
}
i32 floorDiv(f64 x, f64 s) { return (i32)floor(x / s); }
i32 imod(i32 a, i32 n) { i32 r = a % n; return r < 0 ? r + n : r; }
}  // namespace

GLint Gfx::Prog::loc(const char* name) {
    for (auto& x : u) if (x.n == name) return x.l;
    GLint l = glGetUniformLocation(id, name);
    u.push_back({name, l});
    return l;
}

Env envLerp(const Env& a, const Env& b, f32 t) {
    if (t <= 0) return a;
    if (t >= 1) return b;
    Env r = a;
    const f32* fa = (const f32*)&a; const f32* fb = (const f32*)&b; f32* fr = (f32*)&r;
    for (size_t i = 0; i < sizeof(Env) / sizeof(f32); i++) fr[i] = fa[i] + (fb[i] - fa[i]) * t;
    r.sunDir = norm(r.sunDir);
    return r;
}

Quality qualityTier(int tier) {
    Quality q;
    q.tier = mclamp(tier, 0, 3);
    switch (q.tier) {
        case 0: q.scale = 0.75f; q.msaa = 0; q.shadowRes = 1024; q.cascades = 2; q.shadowFilter = 0; q.hdr = false; q.prepass = q.ao = q.bloom = q.shafts = q.gi = q.ssr = false; q.detailDist = 12; q.shadowDist = 45; q.giBudget = 0; break;
        case 1: q.scale = 1; q.msaa = 0; q.shadowRes = 1536; q.cascades = 3; q.shadowFilter = 1; q.hdr = true; q.prepass = false; q.ao = false; q.bloom = true; q.shafts = false; q.gi = true; q.ssr = false; q.detailDist = 24; q.shadowDist = 80; q.giBudget = 2500; break;
        case 2: q.scale = 1; q.msaa = 4; q.shadowRes = 2048; q.cascades = 3; q.shadowFilter = 2; q.detailDist = 40; q.shadowDist = 120; q.giBudget = 6000; break;
        default: q.scale = 1; q.msaa = 4; q.shadowRes = 2048; q.cascades = 4; q.shadowFilter = 2; q.detailDist = 70; q.shadowDist = 200; q.giBudget = 12000; break;
    }
    return q;
}

void Gfx::buildPrograms() {
    mkProg(pLit, glsl::VS_MESH, glsl::FS_LIT, "lit");
    mkProg(pDepth, glsl::VS_MESH, glsl::FS_DEPTH, "depth");
    mkProg(pSky, glsl::VS_SCREEN, glsl::FS_SKY, "sky");
    mkProg(pPost, glsl::VS_SCREEN, glsl::FS_POST, "post");
    mkProg(pAo, glsl::VS_SCREEN, glsl::FS_AO, "ao");
    mkProg(pBlur, glsl::VS_SCREEN, glsl::FS_BLUR, "blur");
    mkProg(pDown, glsl::VS_SCREEN, glsl::FS_DOWN, "down");
    mkProg(pUp, glsl::VS_SCREEN, glsl::FS_UP, "up");
    mkProg(pShaft, glsl::VS_SCREEN, glsl::FS_SHAFT, "shaft");
    mkProg(pLuma, glsl::VS_SCREEN, glsl::FS_LUMA, "luma");
    mkProg(pHist, glsl::VS_SCREEN, glsl::FS_HIST, "hist");
    mkProg(pGiLight, glsl::VS_SCREEN, glsl::FS_GI_LIGHT, "giLight");
    mkProg(pGiSum, glsl::VS_SCREEN, glsl::FS_GI_SUM, "giSum");
    mkProg(pFx, glsl::VS_FX, glsl::FS_FX, "fx");
}

bool Gfx::init(int tier) {
    q = qualityTier(tier);
    if (!glCaps().floatTargets && q.hdr) q = qualityTier(0);
    buildPrograms();
    glGenBuffers(1, &uboFrame);
    glBindBuffer(GL_UNIFORM_BUFFER, uboFrame);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(FrameU), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, uboFrame);
    glGenBuffers(1, &uboLights);
    glBindBuffer(GL_UNIFORM_BUFFER, uboLights);
    glBufferData(GL_UNIFORM_BUFFER, MAX_LIGHTS * 64, nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, uboLights);
    glGenBuffers(1, &instVbo);
    glGenVertexArrays(1, &emptyVao);
    glGenVertexArrays(1, &fxVao);
    glGenBuffers(1, &fxVbo);
    glBindVertexArray(fxVao);
    glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(FxV), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(FxV), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(FxV), (void*)28);
    glBindVertexArray(0);
    // 骨頭貼圖：一列 1024 個 texel，每根骨頭用 3 個
    boneRows = 64;
    boneTex = mkTex2D(GL_RGBA32F, 1024, boneRows, GL_NEAREST);
    // 聚光燈陰影：2×2 格
    glGenTextures(1, &spotTex);
    glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, spotTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH_COMPONENT24, SPOT_RES * 2, SPOT_RES * 2);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &spotFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, spotFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, spotTex, 0);
    GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    glGenFramebuffers(1, &shadowFbo);
    gridTex = mkTex2D(GL_RGBA8UI, GRID_N * 2, GRID_N, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return pLit.id != 0;
}

void Gfx::setQuality(const Quality& nq) {
    q = nq;
    if (!glCaps().floatTargets) { q.hdr = false; q.msaa = 0; q.prepass = q.ao = q.bloom = q.shafts = q.gi = q.ssr = false; }
    if (!q.hdr) { q.prepass = q.ao = q.bloom = q.shafts = false; q.msaa = 0; }
    if (q.ao) q.prepass = true;
    if (!q.hdr) q.ssr = false;
    histValid = false;          // 換畫質之後，存著的上一格畫面可能是很久以前的：倒影等新的一格存好再用
}

MeshId Gfx::addMesh(const Mesh& m) {
    MeshId id = 0;
    for (; id < meshes.size(); id++) if (!meshes[id].used) break;
    if (id == meshes.size()) meshes.emplace_back();
    GMesh& g = meshes[id];
    g = GMesh();
    g.used = true;
    std::vector<GpuVtx> gv;
    packVerts(m, gv);
    Aabb bb = m.bounds();
    g.c = bb.valid() ? bb.center() : Vec3(0);
    g.r = 0;
    g.twoSided = m.twoSided;
    for (auto& x : m.v) {
        g.r = mmax(g.r, len2(x.p - g.c));
        if (x.j[0] | x.j[1] | x.j[2] | x.j[3]) g.skinned = true;
        if (x.kind == K_LEAF || x.kind == K_GRASS) g.twoSided = true;
    }
    g.r = msqrt(g.r);
    g.nIdx = (int)m.idx.size();
    glGenVertexArrays(1, &g.vao);
    glBindVertexArray(g.vao);
    glGenBuffers(1, &g.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(gv.size() * sizeof(GpuVtx)), gv.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &g.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(m.idx.size() * 4), m.idx.data(), GL_STATIC_DRAW);
    for (int i = 0; i < 6; i++) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, (void*)0);
    glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, 32, (void*)12);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32, (void*)16);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32, (void*)20);
    glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_FALSE, 32, (void*)24);
    glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32, (void*)28);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    for (int i = 0; i < 5; i++) {
        glEnableVertexAttribArray(6 + i);
        glVertexAttribPointer(6 + i, 4, GL_FLOAT, GL_FALSE, INST_F * 4, (void*)(size_t)(i * 16));
        glVertexAttribDivisor(6 + i, 1);
    }
    glBindVertexArray(0);
    return id;
}

void Gfx::freeMesh(MeshId id) {
    if (id >= meshes.size() || !meshes[id].used) return;
    GMesh& g = meshes[id];
    glDeleteVertexArrays(1, &g.vao);
    glDeleteBuffers(1, &g.vbo);
    glDeleteBuffers(1, &g.ibo);
    g = GMesh();
}
int Gfx::meshTris(MeshId id) const { return id < meshes.size() ? meshes[id].nIdx / 3 : 0; }

void Gfx::begin(const Camera& c, const Env& e, int w, int h, f64 t, const f64* o) {
    cam = c; env = e; W = mmax(w, 1); H = mmax(h, 1); time = t;
    if (o) { origin[0] = o[0]; origin[1] = o[1]; origin[2] = o[2]; }
    for (MeshId id : active) { meshes[id].inst.clear(); meshes[id].active = false; }
    active.clear();
    lights.clear();
    bones.clear();
    fx.clear();
    stats = Stats();
}

f32 Gfx::addPose(const M34* b, int n) {
    size_t base = bones.size() / 4;
    bones.resize(bones.size() + (size_t)n * 12);
    memcpy(&bones[base * 4], b, (size_t)n * 48);
    return (f32)base;
}

void Gfx::draw(MeshId id, const Inst& inst) {
    if (id >= meshes.size() || !meshes[id].used) return;
    GMesh& g = meshes[id];
    if (!g.active) { g.active = true; active.push_back(id); }
    g.inst.push_back(inst);
}
void Gfx::light(const Light& l) { lights.push_back(l); }
void Gfx::setCastShadow(MeshId id, bool on) { if (id < meshes.size()) meshes[id].noShadow = !on; }
void Gfx::setShadowMesh(MeshId id, MeshId proxy) { if (id < meshes.size() && proxy < meshes.size()) meshes[id].shadow = proxy; }

void Gfx::fxSprite(Vec3 p, f32 size, Vec3 color, f32 alpha, int shape) {
    Vec3 r = rot(cam.rot, Vec3(1, 0, 0)) * size, u = rot(cam.rot, Vec3(0, 1, 0)) * size;
    Vec3 c = p - cam.pos;
    const f32 uv[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (auto& t : uv) {
        Vec3 q = c + r * (t[0] * 2 - 1) + u * (t[1] * 2 - 1);
        fx.push_back({{q.x, q.y, q.z}, {color.x, color.y, color.z, alpha}, {t[0], t[1], (f32)shape}});
    }
}
void Gfx::fxGround(Vec3 p, f32 size, Vec3 color, f32 alpha, int shape) {
    Vec3 c = p - cam.pos;
    const f32 uv[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (auto& t : uv) {
        Vec3 q = c + Vec3((t[0] * 2 - 1) * size, 0, (t[1] * 2 - 1) * size);
        fx.push_back({{q.x, q.y, q.z}, {color.x, color.y, color.z, alpha}, {t[0], t[1], (f32)shape}});
    }
}
void Gfx::fxBeam(Vec3 a, Vec3 b, f32 width, Vec3 color, f32 alpha) {
    Vec3 ra = a - cam.pos, rb = b - cam.pos;
    Vec3 side = norm(cross(rb - ra, (ra + rb) * 0.5f)) * (width * 0.5f);
    Vec3 P[4] = {ra - side, ra + side, rb + side, rb - side};
    const f32 uv[4][2] = {{0, 0}, {0, 1}, {0, 1}, {0, 0}};
    const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i : order) fx.push_back({{P[i].x, P[i].y, P[i].z}, {color.x, color.y, color.z, alpha}, {uv[i][0], uv[i][1], 1}});
}
void Gfx::fxRibbon(const Vec3* a, const Vec3* b, int n, Vec3 color, f32 alpha, int kind) {
    for (int i = 0; i + 1 < n; i++) {
        f32 u0 = (f32)i / (n - 1), u1 = (f32)(i + 1) / (n - 1);
        Vec3 P[4] = {a[i] - cam.pos, b[i] - cam.pos, b[i + 1] - cam.pos, a[i + 1] - cam.pos};
        const f32 uv[4][2] = {{u0, 0.5f}, {u0, 1}, {u1, 1}, {u1, 0.5f}};
        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int k : order) fx.push_back({{P[k].x, P[k].y, P[k].z}, {color.x, color.y, color.z, alpha}, {uv[k][0], uv[k][1], (f32)kind}});
    }
}

void Gfx::quad() { glBindVertexArray(emptyVao); glDrawArrays(GL_TRIANGLES, 0, 3); stats.draws++; }

void Gfx::drawSet(GMesh& m, int first, int count) {
    if (count <= 0) return;
    glBindVertexArray(m.vao);
    if (m.bound != first) {
        glBindBuffer(GL_ARRAY_BUFFER, instVbo);
        size_t off = (size_t)first * INST_F * 4;
        for (int i = 0; i < 5; i++) glVertexAttribPointer(6 + i, 4, GL_FLOAT, GL_FALSE, INST_F * 4, (void*)(off + (size_t)i * 16));
        m.bound = first;
    }
    int cs = m.twoSided ? 0 : 1;
    if (cs != cullState) { if (cs) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE); cullState = cs; }
    glDrawElementsInstanced(GL_TRIANGLES, m.nIdx, GL_UNSIGNED_INT, nullptr, count);
    stats.draws++;
    stats.tris += m.nIdx / 3 * count;
}

// pass：0 主畫面、1 太陽陰影的第 cascade 層、2 第 cascade 盞聚光燈
void Gfx::drawMeshes(int pass, int cascade) {
    if (pass == 2) {
        for (auto& s : spotSets[cascade]) { GMesh& m = meshes[s.mesh]; drawSet(m.shadow < meshes.size() && meshes[m.shadow].used ? meshes[m.shadow] : m, s.first, s.count); }
        return;
    }
    for (MeshId id : active) {
        GMesh& m = meshes[id];
        if (pass == 0) drawSet(m, m.vFirst, m.vCount);
        else drawSet(m, m.sFirst, m.sCount[cascade]);
    }
}

void Gfx::ensureTargets() {
    int nsw = mmax(8, (int)(W * q.scale + 0.5f)), nsh = mmax(8, (int)(H * q.scale + 0.5f));
    int ms = q.hdr ? mmin(q.msaa, glCaps().maxSamples) : 0;
    if (nsw == sw && nsh == sh && ms == builtMsaa && builtHdr == q.hdr) return;
    sw = nsw; sh = nsh; builtMsaa = ms; builtHdr = q.hdr;
    auto delTex = [](GLuint& t) { if (t) { glDeleteTextures(1, &t); t = 0; } };
    auto delFbo = [](GLuint& f) { if (f) { glDeleteFramebuffers(1, &f); f = 0; } };
    auto delRb = [](GLuint& r) { if (r) { glDeleteRenderbuffers(1, &r); r = 0; } };
    delTex(sceneTex); delTex(depthTex); delTex(ldrTex); delFbo(sceneFbo); delFbo(msFbo); delFbo(ldrFbo); delRb(msColor); delRb(msDepth); delRb(ldrDepth);
    if (q.hdr) {
        sceneTex = mkTex2D(GL_RGBA16F, sw, sh, GL_LINEAR);
        depthTex = mkTex2D(GL_DEPTH_COMPONENT24, sw, sh, GL_NEAREST);
        glGenFramebuffers(1, &sceneFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "mooso: scene fbo incomplete\n");
        if (ms > 0) {
            glGenRenderbuffers(1, &msColor);
            glBindRenderbuffer(GL_RENDERBUFFER, msColor);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, ms, GL_RGBA16F, sw, sh);
            glGenRenderbuffers(1, &msDepth);
            glBindRenderbuffer(GL_RENDERBUFFER, msDepth);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, ms, GL_DEPTH_COMPONENT24, sw, sh);
            glGenFramebuffers(1, &msFbo);
            glBindFramebuffer(GL_FRAMEBUFFER, msFbo);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColor);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msDepth);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "mooso: msaa fbo incomplete\n");
        }
        int hw = mmax(sw / 2, 4), hh = mmax(sh / 2, 4);
        mkTarget(ao[0], GL_RG16F, hw, hh);
        mkTarget(ao[1], GL_RG16F, hw, hh);
        mkTarget(shaftT, GL_RGBA16F, hw, hh);
        mkTarget(histT, GL_RGBA16F, hw, hh);
        histValid = false;
        nBloom = 0;
        int bw = hw, bh = hh;
        while (nBloom < 6 && bw >= 8 && bh >= 8) { mkTarget(bloomT[nBloom++], GL_R11F_G11F_B10F, bw, bh); bw /= 2; bh /= 2; }
        if (!lumaT.tex) mkTarget(lumaT, GL_R16F, 1, 1, GL_NEAREST);
        lumaInit = false;
    } else {
        ldrTex = mkTex2D(GL_RGBA8, sw, sh, GL_LINEAR);
        glGenRenderbuffers(1, &ldrDepth);
        glBindRenderbuffer(GL_RENDERBUFFER, ldrDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, sw, sh);
        glGenFramebuffers(1, &ldrFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, ldrFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ldrTex, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, ldrDepth);
    }
}

void Gfx::ensureGi() {
    if (giReady) return;
    giReady = true;
    int n = giCfg.nx * giCfg.ny * giCfg.nz, perRow = 1024 / giCfg.rays;
    for (int c = 0; c < 2; c++) {
        GiCascade& g = gi[c];
        g.wHit = perRow * giCfg.rays;
        g.hHit = (n + perRow - 1) / perRow;
        for (GLuint* t : {&g.texA, &g.texB}) {
            glGenTextures(1, t);
            glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_3D, *t);
            glTexStorage3D(GL_TEXTURE_3D, 1, GL_RGBA16F, giCfg.nx, giCfg.ny, giCfg.nz);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
        }
        g.hitA = mkTex2D(GL_RGBA8, g.wHit, g.hHit, GL_NEAREST);
        g.hitB = mkTex2D(GL_RGBA32F, g.wHit, g.hHit, GL_NEAREST);
        mkTarget(g.rad, GL_RGBA16F, g.wHit, g.hHit, GL_NEAREST);
        glGenFramebuffers(1, &g.fbo);
        g.a.assign((size_t)g.wHit * g.hHit * 4, 0);
        g.b.assign((size_t)g.wHit * g.hHit * 4, 0);
        g.held.assign((size_t)n * 3, 0x7fffffff);
        g.state.assign(n, 0);
        g.rowDirty.assign((size_t)g.hHit, 0);
        g.started = false;
        // 先把探針貼圖清成「無效」
        glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
        for (int z = 0; z < giCfg.nz; z++) {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, g.texA, 0, z);
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, g.texB, 0, z);
            GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1};
            glDrawBuffers(2, bufs);
            glViewport(0, 0, giCfg.nx, giCfg.ny);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
}

void Gfx::giInvalidate() {
    for (auto& g : gi) {
        if (!g.started) continue;
        g.queue.clear(); g.qHead = 0;
        for (u32 s = 0; s < g.state.size(); s++) { g.state[s] = 2; g.queue.push_back(s); }   // 2：舊資料先留著，排隊重打
    }
}

void Gfx::updateGi() {
    ensureGi();
    const int nx = giCfg.nx, ny = giCfg.ny, nz = giCfg.nz, rays = giCfg.rays, perRow = 1024 / rays, dims[3] = {nx, ny, nz};
    Vec3 sun = norm(env.sunDir);
    if (dot(sun, giSun) < 0.9986f) { giSun = sun; giInvalidate(); }
    int pending = 0;
    for (int c = 0; c < 2; c++) {
        GiCascade& g = gi[c];
        f32 sp = giCfg.spacing[c];
        i32 gm[3];
        for (int a = 0; a < 3; a++) gm[a] = floorDiv(origin[a] + cam.pos[a], sp) - dims[a] / 2 + 1;
        if (!g.started || gm[0] != g.gmin[0] || gm[1] != g.gmin[1] || gm[2] != g.gmin[2]) {
            size_t q0 = g.queue.size();
            for (int z = 0; z < nz; z++) for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++) {
                u32 s = x + y * nx + z * nx * ny;
                i32 w[3] = {gm[0] + imod(x - gm[0], nx), gm[1] + imod(y - gm[1], ny), gm[2] + imod(z - gm[2], nz)};
                i32* h = &g.held[s * 3];
                if (h[0] == w[0] && h[1] == w[1] && h[2] == w[2]) continue;
                h[0] = w[0]; h[1] = w[1]; h[2] = w[2];
                if (g.state[s] == 1 || g.state[s] == 2 || !g.started) {
                    int row = s / perRow, col = (s % perRow) * rays;
                    for (int r = 0; r < rays; r++) g.a[((size_t)row * g.wHit + col + r) * 4 + 3] = 0;
                    g.dirty0 = mmin(g.dirty0, row); g.dirty1 = mmax(g.dirty1, row); g.rowDirty[row] = 1;
                }
                if (g.state[s] != 0 || !g.started) g.queue.push_back(s);
                g.state[s] = 0;
            }
            // 新進來的探針：離鏡頭近的先打
            f64 cx = (origin[0] + cam.pos.x) / sp, cy = (origin[1] + cam.pos.y) / sp, cz = (origin[2] + cam.pos.z) / sp;
            std::sort(g.queue.begin() + q0, g.queue.end(), [&](u32 a, u32 b) {
                const i32* ha = &g.held[a * 3]; const i32* hb = &g.held[b * 3];
                f64 da = (ha[0] - cx) * (ha[0] - cx) + (ha[1] - cy) * (ha[1] - cy) * 4 + (ha[2] - cz) * (ha[2] - cz);
                f64 db = (hb[0] - cx) * (hb[0] - cx) + (hb[1] - cy) * (hb[1] - cy) * 4 + (hb[2] - cz) * (hb[2] - cz);
                return da < db;
            });
            g.gmin[0] = gm[0]; g.gmin[1] = gm[1]; g.gmin[2] = gm[2];
            g.started = true;
        }
        // 這一格可以打幾個探針
        int budget = tracer ? (q.giBudget / rays) * (c == 0 ? 2 : 1) / 3 : 0;
        if (c == 1 && gi[0].qHead >= gi[0].queue.size()) budget = q.giBudget / rays;
        auto traceProbe = [&](u32 s) {
            const i32* h = &g.held[s * 3];
            Vec3 o((f32)(h[0] * (f64)sp - origin[0]), (f32)(h[1] * (f64)sp - origin[1]), (f32)(h[2] * (f64)sp - origin[2]));
            int row = s / perRow, col = (s % perRow) * rays;
            u8* pa = &g.a[((size_t)row * g.wHit + col) * 4];
            f32* pb = &g.b[((size_t)row * g.wHit + col) * 4];
            for (int r = 0; r < rays; r++, pa += 4, pb += 4) {
                GiTracer::Hit hit;
                Vec3 d = fib(r, rays);
                if (!tracer->trace(o, d, giCfg.maxT[c], sun, hit)) { pa[0] = pa[1] = pa[2] = 0; pa[3] = 255; pb[0] = pb[1] = pb[2] = 0; pb[3] = -1; continue; }
                if (hit.inside) { pa[3] = 0; pb[3] = 0; continue; }
                pa[0] = hit.albedo.r; pa[1] = hit.albedo.g; pa[2] = hit.albedo.b; pa[3] = hit.sunlit ? 255 : 128;
                Vec3 n = hit.n;
                f32 l1 = mabs(n.x) + mabs(n.y) + mabs(n.z);
                f32 ex = n.x / l1, ez = n.z / l1;
                if (n.y < 0) { f32 tx = (1 - mabs(ez)) * msign(ex), tz = (1 - mabs(ex)) * msign(ez); ex = tx; ez = tz; }
                pb[0] = ex; pb[1] = ez; pb[2] = hit.emissive; pb[3] = hit.t;
            }
            g.state[s] = 1;
            g.dirty0 = mmin(g.dirty0, row); g.dirty1 = mmax(g.dirty1, row); g.rowDirty[row] = 1;
            stats.giRays += rays;
        };
        while (budget > 0 && g.qHead < g.queue.size()) {
            u32 s = g.queue[g.qHead++];
            if (g.state[s] == 1) continue;
            traceProbe(s);
            budget--;
        }
        if (g.qHead >= g.queue.size()) { g.queue.clear(); g.qHead = 0; }
        for (int k = 0; k < 6 && budget > 0 && tracer; k++, budget--) { g.sweep = (g.sweep + 7919) % (u32)g.state.size(); if (g.state[g.sweep] == 1) traceProbe(g.sweep); }
        pending += (int)(g.queue.size() - g.qHead);
        if (g.dirty1 >= g.dirty0) {
            // 只上傳真的改過的那幾列（背景輪巡每格只動幾個探針，整張重傳會很慢）
            for (int r0 = g.dirty0; r0 <= g.dirty1;) {
                if (!g.rowDirty[r0]) { r0++; continue; }
                int r1 = r0;
                while (r1 + 1 <= g.dirty1 && g.rowDirty[r1 + 1]) r1++;
                int rows = r1 - r0 + 1;
                glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, g.hitA);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, r0, g.wHit, rows, GL_RGBA, GL_UNSIGNED_BYTE, &g.a[(size_t)r0 * g.wHit * 4]);
                glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, g.hitB);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, r0, g.wHit, rows, GL_RGBA, GL_FLOAT, &g.b[(size_t)r0 * g.wHit * 4]);
                for (int r = r0; r <= r1; r++) g.rowDirty[r] = 0;
                r0 = r1 + 1;
            }
            g.dirty0 = 1 << 30; g.dirty1 = -1;
        }
    }
    stats.giPending = pending;
    if (profile) { glFinish(); f64 n_ = profNow(); profAdd("gi:trace", n_ - profT); profT = n_; }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    cullState = 0;
    glDepthMask(GL_FALSE);
    for (int c = 0; c < 2; c++) {
        GiCascade& g = gi[c];
        const f32* info = c == 0 ? FU.gi0 : FU.gi1;
        const f32* base = c == 0 ? FU.giBase0 : FU.giBase1;
        bindTarget(g.rad);
        glUseProgram(pGiLight.id);
        bindTex(9, GL_TEXTURE_2D, g.hitA);
        bindTex(10, GL_TEXTURE_2D, g.hitB);
        bindTex(4, GL_TEXTURE_3D, g.texA);
        glUniform4f(pGiLight.loc("uGiSrc"), info[0], info[1], info[2], info[3]);
        glUniform4f(pGiLight.loc("uGiBaseSel"), base[0], base[1], base[2], 0);
        glUniform4f(pGiLight.loc("uGiLay"), (f32)rays, (f32)perRow, giCfg.bounce, (f32)c);
        quad();
        if (profile) { glFinish(); f64 n_ = profNow(); profAdd("gi:relight", n_ - profT); profT = n_; }
        glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
        glViewport(0, 0, nx, ny);
        glUseProgram(pGiSum.id);
        bindTex(9, GL_TEXTURE_2D, g.rad.tex);
        bindTex(4, GL_TEXTURE_3D, 0);
        glUniform4f(pGiSum.loc("uGiLay"), (f32)rays, (f32)perRow, 0, (f32)c);
        GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1};
        for (int z = 0; z < nz; z++) {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, g.texA, 0, z);
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, g.texB, 0, z);
            glDrawBuffers(2, bufs);
            glUniform4f(pGiSum.loc("uGiSum"), (f32)z, 0, 0, 0);
            quad();
        }
    }
}

#define PROF(name) do { if (profile) { glFinish(); f64 n_ = profNow(); profAdd(name, n_ - profT); profT = n_; } } while (0)
void Gfx::end(GLuint target) {
    if (profile) { glFinish(); profT = profNow(); }
    frame++;
    ensureTargets();
    const f32 aspect = (f32)W / H;
    const f32 th = mtan(cam.fovY * 0.5f), tw = th * aspect;
    Mat4 view = mrot(conj(cam.rot));
    Mat4 proj = mperspective(cam.fovY, aspect, cam.znear, cam.zfar);
    Mat4 vp = proj * view;
    Frustum fr;
    fr.set(vp);
    Vec3 F = rot(cam.rot, Vec3(0, 0, -1)), R = rot(cam.rot, Vec3(1, 0, 0)), U = rot(cam.rot, Vec3(0, 1, 0));
    (void)R; (void)U;
    Vec3 L = norm(env.sunDir);
    bool sunOn = env.sunColor.x + env.sunColor.y + env.sunColor.z > 0 && q.cascades > 0;

    PROF("setup");
    // ---- 太陽的層疊陰影 ----
    int nc = sunOn ? mmin(q.cascades, 4) : 0;
    if (nc && (shadowRes != q.shadowRes || shadowLayers != nc)) {
        if (shadowTex) glDeleteTextures(1, &shadowTex);
        shadowRes = q.shadowRes; shadowLayers = nc;
        glGenTextures(1, &shadowTex);
        glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTex);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_DEPTH_COMPONENT24, shadowRes, shadowRes, nc);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    }
    f32 splits[5] = {mmax(cam.znear, 0.2f), 0, 0, 0, 0};
    for (int i = 1; i <= nc; i++) {
        f32 n0 = 2.0f, f0 = q.shadowDist, t = (f32)i / nc;
        splits[i] = 0.8f * n0 * mpow(f0 / n0, t) + 0.2f * (splits[0] + (f0 - splits[0]) * t);
    }
    set4(FU.cascade, 1e9f, 1e9f, 1e9f, 1e9f);
    set4(FU.cascadeTexel, 0.1f, 0.1f, 0.1f, 0.1f);
    {
        Vec3 up = mabs(L.y) > 0.99f ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
        Vec3 X = norm(cross(up, L)), Y = cross(L, X);
        f32 k2 = tw * tw + th * th;
        for (int c = 0; c < nc; c++) {
            f32 zn = splits[c], zf = splits[c + 1], d, rad;
            if (k2 >= (zf - zn) / (zf + zn)) { d = zf; rad = zf * msqrt(k2); }
            else { d = 0.5f * (zf + zn) * (1 + k2); rad = 0.5f * msqrt((zf - zn) * (zf - zn) + 2 * (zf * zf + zn * zn) * k2 + (zf + zn) * (zf + zn) * k2 * k2); }
            rad = mceil(rad * 16) / 16;
            Vec3 cr = F * d;
            f64 texel = 2.0 * rad / shadowRes;
            f64 wx = origin[0] + cam.pos.x + cr.x, wy = origin[1] + cam.pos.y + cr.y, wz = origin[2] + cam.pos.z + cr.z;
            f64 lx = wx * X.x + wy * X.y + wz * X.z, ly = wx * Y.x + wy * Y.y + wz * Y.z;
            f32 dx = (f32)(floor(lx / texel) * texel - lx), dy = (f32)(floor(ly / texel) * texel - ly);
            Vec3 cs = cr + X * dx + Y * dy;
            f32 zTop = rad + 80, zBot = -rad - 10, dz = zTop - zBot;
            Mat4 m;
            m.at(0, 0) = X.x / rad; m.at(0, 1) = X.y / rad; m.at(0, 2) = X.z / rad; m.at(0, 3) = -dot(cs, X) / rad;
            m.at(1, 0) = Y.x / rad; m.at(1, 1) = Y.y / rad; m.at(1, 2) = Y.z / rad; m.at(1, 3) = -dot(cs, Y) / rad;
            m.at(2, 0) = -2 * L.x / dz; m.at(2, 1) = -2 * L.y / dz; m.at(2, 2) = -2 * L.z / dz; m.at(2, 3) = 2 * dot(cs, L) / dz + 2 * zBot / dz + 1;
            g_cascadeVP[c] = m;
            Mat4 b = mtranslate(Vec3(0.5f)) * mscale(Vec3(0.5f)) * m;
            memcpy(FU.shadowMat[c], b.m, 64);
            FU.cascade[c] = zf;
            FU.cascadeTexel[c] = (f32)texel;
            g_cascadeReach[c] = d + rad + 40;
        }
    }
    set4(FU.shadowInfo, shadowRes ? 1.0f / shadowRes : 1, (f32)nc, 1.6f, nc ? splits[nc] : 1);

    // ---- 燈：挑最重要的，有影子的聚光燈排最前面 ----
    struct LS { int i; f32 score; bool sh; };
    std::vector<LS> ls;
    for (int i = 0; i < (int)lights.size(); i++) {
        const Light& l = lights[i];
        f32 d = len(l.pos - cam.pos);
        if (d - l.range > 220) continue;
        if (!fr.sphere(l.pos - cam.pos, l.range) && d > l.range + 30) continue;
        ls.push_back({i, (l.color.x + l.color.y + l.color.z) * l.range / (4 + d), l.shadow && l.outer > 0});
    }
    std::sort(ls.begin(), ls.end(), [](const LS& a, const LS& b) { return a.score > b.score; });
    nSpot = 0;
    {
        std::vector<LS> ord;
        for (auto& x : ls) if (x.sh && nSpot < 4) { ord.push_back(x); nSpot++; }
        int ns = 0;
        for (auto& x : ls) { if (x.sh && ns < 4) { ns++; continue; } ord.push_back(x); }
        ls.swap(ord);
        if (ls.size() > MAX_LIGHTS) ls.resize(MAX_LIGHTS);
    }
    static f32 LU[MAX_LIGHTS * 16];
    static u8 gridBuf[GRID_N * GRID_N * 8];
    memset(gridBuf, 255, sizeof(gridBuf));
    f32 gox = mfloor(cam.pos.x / GRID_CELL) * GRID_CELL - GRID_N * GRID_CELL * 0.5f, goz = mfloor(cam.pos.z / GRID_CELL) * GRID_CELL - GRID_N * GRID_CELL * 0.5f;
    for (int k = 0; k < (int)ls.size(); k++) {
        const Light& l = lights[ls[k].i];
        f32* u = &LU[k * 16];
        Vec3 dir = norm(l.dir);
        set4(u, l.pos - cam.pos, l.range);
        set4(u + 4, l.color, l.outer > 0 ? 1.0f : 0.0f);
        set4(u + 8, dir, l.outer > 0 ? mcos(l.outer) : -2.0f);
        set4(u + 12, k < nSpot ? (f32)k : -1.0f, l.outer > 0 ? mcos(mmin(l.inner, l.outer * 0.98f)) : 2.0f, l.radius, 0);
        if (k < nSpot) {
            Mat4 lv = mlookat(l.pos - cam.pos, l.pos - cam.pos + dir, mabs(dir.y) > 0.95f ? Vec3(1, 0, 0) : Vec3(0, 1, 0));
            Mat4 lp = mperspective(mmin(l.outer * 2.1f, 2.3f), 1, 0.05f, l.range);     // 最寬 132°：再寬的話影子圖的解析度全擠在邊緣，中間反而糊掉；超出的部分著色器當成沒有影子
            g_spotVP[k] = lp * lv;
            Mat4 tb;
            f32 ox = (k & 1) * 0.5f, oy = (k >> 1) * 0.5f;
            tb.at(0, 0) = 0.25f; tb.at(0, 3) = 0.25f + ox;
            tb.at(1, 1) = 0.25f; tb.at(1, 3) = 0.25f + oy;
            tb.at(2, 2) = 0.5f; tb.at(2, 3) = 0.5f;
            Mat4 sm = tb * g_spotVP[k];
            memcpy(g_spotMat[k], sm.m, 64);
        }
        int x0 = (int)mfloor((l.pos.x - l.range - gox) / GRID_CELL), x1 = (int)mfloor((l.pos.x + l.range - gox) / GRID_CELL);
        int z0 = (int)mfloor((l.pos.z - l.range - goz) / GRID_CELL), z1 = (int)mfloor((l.pos.z + l.range - goz) / GRID_CELL);
        for (int z = mmax(z0, 0); z <= mmin(z1, GRID_N - 1); z++) for (int x = mmax(x0, 0); x <= mmin(x1, GRID_N - 1); x++) {
            f32 cx = mclamp(l.pos.x, gox + x * GRID_CELL, gox + (x + 1) * GRID_CELL) - l.pos.x, cz = mclamp(l.pos.z, goz + z * GRID_CELL, goz + (z + 1) * GRID_CELL) - l.pos.z;
            if (cx * cx + cz * cz > l.range * l.range) continue;
            u8* cell = &gridBuf[(z * GRID_N + x) * 8];
            for (int s = 0; s < 8; s++) if (cell[s] == 255) { cell[s] = (u8)k; break; }
        }
    }
    stats.lights = (int)ls.size();
    glBindBuffer(GL_UNIFORM_BUFFER, uboLights);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, (GLsizeiptr)mmax<size_t>(ls.size() * 64, 64), LU);
    glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, gridTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GRID_N * 2, GRID_N, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, gridBuf);

    // ---- 實例：算相對鏡頭的矩陣，分成「看得到的」「會投影的（依層排序）」「聚光燈照得到的」 ----
    stage.clear();
    for (auto& s : spotSets) s.clear();
    f32 reach = nc ? g_cascadeReach[nc - 1] : -1;
    std::vector<f32> bucket[4];
    auto put = [&](std::vector<f32>& dst, const Inst& in) {
        size_t o = dst.size();
        dst.resize(o + INST_F);
        memcpy(&dst[o], &in, INST_F * 4);
        dst[o + 3] -= cam.pos.x; dst[o + 7] -= cam.pos.y; dst[o + 11] -= cam.pos.z;
    };
    for (MeshId id : active) {
        GMesh& m = meshes[id];
        m.bound = -1;
        m.vFirst = (int)(stage.size() / INST_F);
        for (auto& b : bucket) b.clear();
        std::vector<Vec4> sph(m.inst.size());
        for (size_t i = 0; i < m.inst.size(); i++) {
            const Inst& in = m.inst[i];
            const f32* x = in.xf.m;
            f32 sc = msqrt(x[0] * x[0] + x[4] * x[4] + x[8] * x[8]);
            Vec3 c = in.xf.pt(m.c) - cam.pos;
            f32 rad = m.r * sc * (m.skinned ? 1.7f : 1.0f);
            sph[i] = Vec4(c, rad);
            f32 d = len(c);
            if (fr.sphere(c, rad) && rad > d * 0.0012f) put(stage, in);
            if (!m.noShadow && d - rad < reach && rad > d * 0.004f) {
                int k = 0;
                while (k < nc - 1 && d - rad >= g_cascadeReach[k]) k++;
                put(bucket[k], in);
            }
        }
        m.vCount = (int)(stage.size() / INST_F) - m.vFirst;
        m.sFirst = (int)(stage.size() / INST_F);
        int acc = 0;
        for (int k = 0; k < 4; k++) { stage.insert(stage.end(), bucket[k].begin(), bucket[k].end()); acc += (int)(bucket[k].size() / INST_F); m.sCount[k] = acc; }
        for (int s = 0; s < nSpot && !m.noShadow; s++) {
            const Light& l = lights[ls[s].i];
            Vec3 lp = l.pos - cam.pos;
            int first = (int)(stage.size() / INST_F), cnt = 0;
            for (size_t i = 0; i < m.inst.size(); i++) {
                Vec3 c = sph[i].xyz();
                if (len2(c - lp) > (l.range + sph[i].w) * (l.range + sph[i].w)) continue;
                put(stage, m.inst[i]);
                cnt++;
            }
            if (cnt) spotSets[s].push_back({id, first, cnt});
        }
        stats.insts += (int)m.inst.size();
    }
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mmax<size_t>(stage.size(), INST_F) * 4), stage.empty() ? nullptr : stage.data(), GL_STREAM_DRAW);

    // ---- 骨頭 ----
    {
        int texels = (int)(bones.size() / 4), rows = (texels + 1023) / 1024;
        if (rows > boneRows) {
            glDeleteTextures(1, &boneTex);
            while (boneRows < rows) boneRows *= 2;
            boneTex = mkTex2D(GL_RGBA32F, 1024, boneRows, GL_NEAREST);
        }
        if (rows) {
            bones.resize((size_t)rows * 1024 * 4);
            glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, boneTex);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1024, rows, GL_RGBA, GL_FLOAT, bones.data());
        }
    }

    // ---- 每格共用的數值 ----
    memcpy(FU.viewProj, vp.m, 64);
    Mat4 ivp = minverse(vp);
    memcpy(FU.invViewProj, ivp.m, 64);
    memcpy(FU.view, view.m, 64);
    const f64 P = 4096.0;
    set4(FU.camPos, (f32)(fmod(fmod(origin[0] + cam.pos.x, P) + P, P)), (f32)(fmod(fmod(origin[1] + cam.pos.y, P) + P, P)), (f32)(fmod(fmod(origin[2] + cam.pos.z, P) + P, P)), (f32)fmod(time, 3600.0));
    set4(FU.screen, (f32)sw, (f32)sh, 1.0f / sw, 1.0f / sh);
    set4(FU.sunDir, L, 0);
    set4(FU.sunColor, env.sunColor, env.sunDisc);
    set4(FU.skyZenith, env.zenith, env.skyIntensity);
    set4(FU.skyHorizon, env.horizon, env.cloud);
    set4(FU.ground, env.ground, env.ambient);
    set4(FU.fogColor, env.fogColor, env.fogDensity);
    set4(FU.fogParams, env.fogFalloff, (f32)(origin[1] + cam.pos.y) - env.fogBase, env.fogSun, env.fogMax);
    f32 wl = msqrt(env.wind.x * env.wind.x + env.wind.y * env.wind.y) + 1e-6f;
    set4(FU.wind, env.wind.x / wl, env.wind.y / wl, env.windStrength, env.windSpeed);
    set4(FU.proj, cam.znear, cam.zfar, tw, th);
    set4(FU.grid, gox - cam.pos.x, goz - cam.pos.z, 1.0f / GRID_CELL, ls.empty() ? 0.0f : (f32)GRID_N);
    bool giOn = q.gi && q.hdr && env.gi > 0 && tracer;
    const int dims[3] = {giCfg.nx, giCfg.ny, giCfg.nz};
    for (int c = 0; c < 2; c++) {
        f32 sp = giCfg.spacing[c];
        f32* info = c == 0 ? FU.gi0 : FU.gi1;
        f32* base = c == 0 ? FU.giBase0 : FU.giBase1;
        for (int a = 0; a < 3; a++) {
            i32 gm = floorDiv(origin[a] + cam.pos[a], sp) - dims[a] / 2 + 1;
            info[a] = (f32)(gm * (f64)sp - origin[a] - cam.pos[a]);
            base[a] = (f32)imod(gm, dims[a]);
        }
        info[3] = 1.0f / sp; base[3] = 0;
    }
    set4(FU.giDim, (f32)giCfg.nx, (f32)giCfg.ny, (f32)giCfg.nz, giOn ? env.gi : 0.0f);
    const bool ssrOn = q.ssr && q.hdr && histValid && histT.tex;
    set4(FU.quality, q.detailDist, (f32)q.shadowFilter, ssrOn ? 1.0f : 0.0f, env.exposure);
    memcpy(FU.prevViewProj, prevVP.m, 64);
    set4(FU.prevCam, (f32)(origin[0] + cam.pos.x - prevCam[0]), (f32)(origin[1] + cam.pos.y - prevCam[1]), (f32)(origin[2] + cam.pos.z - prevCam[2]), ssrOn ? 1.0f : 0.0f);
    set4(FU.misc, (f32)(frame & 63), q.hdr ? 0.0f : 1.0f, q.ao ? 1.0f : 0.0f, 0);
    set4(FU.grade, env.saturation, env.contrast, env.vignette, 0);
    set4(FU.mount, env.mountains, 0, 0, 0);
    set4(FU.mountColor, env.mountainColor.x, env.mountainColor.y, env.mountainColor.z, 0);
    glBindBuffer(GL_UNIFORM_BUFFER, uboFrame);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(FrameU), &FU);

    PROF("cpu");
    // ---- 陰影 ----
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    cullState = -1;
    glUseProgram(pDepth.id);
    bindTex(0, GL_TEXTURE_2D, boneTex);
    glEnable(GL_POLYGON_OFFSET_FILL);
    if (nc) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
        GLenum none = GL_NONE;
        glPolygonOffset(1.5f, 2.0f);
        glUniform4f(pDepth.loc("uPass"), 1, 0, 0, 0);
        for (int c = 0; c < nc; c++) {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTex, 0, c);
            glDrawBuffers(1, &none);
            glReadBuffer(GL_NONE);
            glViewport(0, 0, shadowRes, shadowRes);
            glClear(GL_DEPTH_BUFFER_BIT);
            glUniformMatrix4fv(pDepth.loc("uVP"), 1, GL_FALSE, g_cascadeVP[c].m);
            // 兩面都畫：不是封閉的模型（披風、地形）也不會漏光
            glDisable(GL_CULL_FACE);
            cullState = 0;
            for (MeshId id : active) { GMesh& src = meshes[id]; GMesh& m = src.shadow < meshes.size() && meshes[src.shadow].used ? meshes[src.shadow] : src; bool ts = m.twoSided; m.twoSided = true; drawSet(m, src.sFirst, src.sCount[c]); m.twoSided = ts; }
        }
    }
    if (nSpot) {
        glBindFramebuffer(GL_FRAMEBUFFER, spotFbo);
        glViewport(0, 0, SPOT_RES * 2, SPOT_RES * 2);
        glClear(GL_DEPTH_BUFFER_BIT);
        glPolygonOffset(2.0f, 4.0f);
        glUniform4f(pDepth.loc("uPass"), 0, 0, 0, 0);
        glEnable(GL_SCISSOR_TEST);
        for (int s = 0; s < nSpot; s++) {
            glViewport((s & 1) * SPOT_RES, (s >> 1) * SPOT_RES, SPOT_RES, SPOT_RES);
            glScissor((s & 1) * SPOT_RES, (s >> 1) * SPOT_RES, SPOT_RES, SPOT_RES);
            glUniformMatrix4fv(pDepth.loc("uVP"), 1, GL_FALSE, g_spotVP[s].m);
            for (auto& ss : spotSets[s]) { GMesh& src = meshes[ss.mesh]; GMesh& m = src.shadow < meshes.size() && meshes[src.shadow].used ? meshes[src.shadow] : src; bool ts = m.twoSided; m.twoSided = true; drawSet(m, ss.first, ss.count); m.twoSided = ts; }
        }
        glDisable(GL_SCISSOR_TEST);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    bindTex(1, GL_TEXTURE_2D_ARRAY, shadowTex);
    bindTex(2, GL_TEXTURE_2D, spotTex);
    bindTex(3, GL_TEXTURE_2D, gridTex);

    PROF("shadow");
    // ---- 探針反射光 ----
    if (giOn) updateGi();
    bindTex(4, GL_TEXTURE_3D, gi[0].texA);
    bindTex(5, GL_TEXTURE_3D, gi[0].texB);
    bindTex(6, GL_TEXTURE_3D, gi[1].texA);
    bindTex(7, GL_TEXTURE_3D, gi[1].texB);

    PROF("gi");
    // ---- 主畫面 ----
    GLuint mainFbo = q.hdr ? (msFbo ? msFbo : sceneFbo) : ldrFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, mainFbo);
    glViewport(0, 0, sw, sh);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    cullState = -1;
    bool depthResolved = false;
    auto resolveDepth = [&]() {
        if (!msFbo || depthResolved) return;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFbo);
        glBlitFramebuffer(0, 0, sw, sh, 0, 0, sw, sh, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        depthResolved = true;
    };
    if (q.prepass) {
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glUseProgram(pDepth.id);
        glUniform4f(pDepth.loc("uPass"), 0, 0, 0, 0);
        glUniformMatrix4fv(pDepth.loc("uVP"), 1, GL_FALSE, vp.m);
        drawMeshes(0, 0);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        resolveDepth();
        if (q.ao) {
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            cullState = 0;
            bindTex(12, GL_TEXTURE_2D, depthTex);
            bindTarget(ao[0]);
            glUseProgram(pAo.id);
            glUniform4f(pAo.loc("uAoParam"), 0.9f, 1.25f, 1.0f / ao[0].w, 1.0f / ao[0].h);
            quad();
            glUseProgram(pBlur.id);
            bindTarget(ao[1]);
            bindTex(9, GL_TEXTURE_2D, ao[0].tex);
            glUniform4f(pBlur.loc("uDir"), 1.0f / ao[0].w, 0, 0, 0);
            quad();
            bindTarget(ao[0]);
            bindTex(9, GL_TEXTURE_2D, ao[1].tex);
            glUniform4f(pBlur.loc("uDir"), 0, 1.0f / ao[0].h, 0, 0);
            quad();
            bindTex(9, GL_TEXTURE_2D, 0);
            glEnable(GL_DEPTH_TEST);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, mainFbo);
        glViewport(0, 0, sw, sh);
        glDepthFunc(GL_EQUAL);
        glDepthMask(GL_FALSE);
    }
    bindTex(8, GL_TEXTURE_2D, q.ao ? ao[0].tex : 0);
    bindTex(14, GL_TEXTURE_2D, ssrOn ? histT.tex : 0);
    glUseProgram(pLit.id);
    glUniform4f(pLit.loc("uPass"), 0, 0, 0, 0);
    glUniformMatrix4fv(pLit.loc("uVP"), 1, GL_FALSE, vp.m);
    if (nSpot) glUniformMatrix4fv(pLit.loc("uSpotMat"), nSpot, GL_FALSE, g_spotMat[0]);
    bindTex(0, GL_TEXTURE_2D, boneTex);
    drawMeshes(0, 0);
    PROF("main");
    // 天空
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    cullState = 0;
    glUseProgram(pSky.id);
    quad();
    // 特效
    if (!fx.empty()) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glUseProgram(pFx.id);
        glBindVertexArray(fxVao);
        glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(fx.size() * sizeof(FxV)), fx.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)fx.size());
        stats.draws++;
        glDisable(GL_BLEND);
    }
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_DEPTH_TEST);

    if (!q.hdr) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, ldrFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
        glBlitFramebuffer(0, 0, sw, sh, 0, 0, W, H, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        return;
    }
    if (msFbo) {
        resolveDepth();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFbo);
        glBlitFramebuffer(0, 0, sw, sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    bindTex(12, GL_TEXTURE_2D, depthTex);
    PROF("sky+fx+resolve");
    // 存下這一格的畫面與深度（縮成一半），下一格的倒影用
    if (q.ssr && histT.tex) {
        bindTex(14, GL_TEXTURE_2D, 0);
        bindTarget(histT);
        glUseProgram(pHist.id);
        bindTex(9, GL_TEXTURE_2D, sceneTex);
        quad();
        prevVP = vp;
        prevCam[0] = origin[0] + cam.pos.x; prevCam[1] = origin[1] + cam.pos.y; prevCam[2] = origin[2] + cam.pos.z;
        histValid = true;
        PROF("hist");
    }
    // 光束
    bool shaftsOn = q.shafts && env.shafts > 0 && (nc > 0 || nSpot > 0);
    if (shaftsOn) {
        bindTarget(shaftT);
        glUseProgram(pShaft.id);
        glUniform4f(pShaft.loc("uShaft"), mmin(q.shadowDist, 90.0f), 1.0f, (f32)nSpot, 0);
        if (nSpot) glUniformMatrix4fv(pShaft.loc("uSpotMat"), nSpot, GL_FALSE, g_spotMat[0]);
        quad();
    }
    PROF("shafts");
    // 泛光
    bool bloomOn = q.bloom && env.bloom > 0 && nBloom > 1;
    if (bloomOn) {
        glUseProgram(pDown.id);
        GLuint src = sceneTex;
        int pw = sw, ph = sh;
        for (int i = 0; i < nBloom; i++) {
            bindTarget(bloomT[i]);
            bindTex(9, GL_TEXTURE_2D, src);
            glUniform4f(pDown.loc("uDir"), 1.0f / pw, 1.0f / ph, i == 0 ? 1.0f : 0.0f, 0);
            quad();
            src = bloomT[i].tex; pw = bloomT[i].w; ph = bloomT[i].h;
        }
        if (env.autoKey > 0) {
            bindTarget(lumaT);
            glUseProgram(pLuma.id);
            bindTex(9, GL_TEXTURE_2D, bloomT[nBloom - 1].tex);
            glUniform4f(pLuma.loc("uDir"), lumaInit ? 0.06f : 1.0f, 0, 0, 0);
            if (lumaInit) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
            quad();
            glDisable(GL_BLEND);
            lumaInit = true;
        }
        glUseProgram(pUp.id);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        for (int i = nBloom - 2; i >= 0; i--) {
            bindTarget(bloomT[i]);
            bindTex(9, GL_TEXTURE_2D, bloomT[i + 1].tex);
            glUniform4f(pUp.loc("uDir"), 1.0f / bloomT[i + 1].w, 1.0f / bloomT[i + 1].h, 0, 1.0f);
            quad();
        }
        glDisable(GL_BLEND);
    }
    PROF("bloom");
    // 合成
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, W, H);
    glUseProgram(pPost.id);
    bindTex(9, GL_TEXTURE_2D, sceneTex);
    bindTex(10, GL_TEXTURE_2D, bloomOn ? bloomT[0].tex : 0);
    bindTex(11, GL_TEXTURE_2D, shaftsOn ? shaftT.tex : 0);
    bindTex(13, GL_TEXTURE_2D, lumaT.tex);
    glUniform4f(pPost.loc("uPost"), bloomOn ? env.bloom / nBloom * 2.0f : 0.0f, shaftsOn ? env.shafts : 0.0f, env.sharpen, 0);
    glUniform4f(pPost.loc("uPost2"), env.exposure, bloomOn && lumaInit ? env.autoKey : 0.0f, 0.35f, 3.5f);
    quad();
    PROF("post");
    bindTex(9, GL_TEXTURE_2D, 0);
}

}  // namespace mo

#include <chrono>
namespace mo {
f64 profNow() { return std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void Gfx::profAdd(const char* name, f64 ms) {
    for (auto& p : prof) if (p.name == name) { p.ms += ms; p.n++; return; }
    prof.push_back({name, ms, 1});
}
}  // namespace mo
