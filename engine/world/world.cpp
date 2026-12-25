#include "world.h"

#include <algorithm>
#include <chrono>

namespace mo {
namespace {
f64 nowMs() { return std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
f32 kindRough(u8 k) { return k == K_TILE ? 0.42f : k == K_CONCRETE ? 0.8f : k == K_STONE ? 0.85f : k == K_SAND ? 0.95f : k == K_SNOW ? 0.7f : 0.9f; }
}  // namespace

bool World::setRecipe(const Json& j, std::string* err) {
    clear();
    streaming = false;
    if (!recipe.load(j, err)) return false;
    solids.chunk = recipe.chunk;
    return true;
}
bool World::setHeader(const Json& j, std::string* err) {
    clear();
    streaming = true;
    if (!recipe.loadHeader(j, err)) return false;
    solids.chunk = recipe.chunk;
    return true;
}
void World::clear() {
    for (auto& kv : nodes) freeNode(kv.second);
    nodes.clear(); selected.clear(); solids.clear();
    for (auto& p : propMeshes) if (p.built && p.ok && gfx) { gfx->freeMesh(p.mesh); if (p.lod != p.mesh) gfx->freeMesh(p.lod); if (p.far != p.lod) gfx->freeMesh(p.far); }
    propMeshes.clear();
    inFlight = 0; zoneInit_ = false;
}
void World::freeNode(Node& n) {
    if (gfx) { if (n.terrain) gfx->freeMesh(n.terrain); if (n.boxMesh) gfx->freeMesh(n.boxMesh); }
    n.terrain = n.boxMesh = 0;
    if (n.level == 0 && n.state == 3) solids.remove(n.nx, n.nz);
}

World::Node* World::find(int level, i32 nx, i32 nz) { auto it = nodes.find(key(level, nx, nz)); return it == nodes.end() ? nullptr : &it->second; }
const World::Node* World::find(int level, i32 nx, i32 nz) const { auto it = nodes.find(key(level, nx, nz)); return it == nodes.end() ? nullptr : &it->second; }
World::Node* World::ensure(int level, i32 nx, i32 nz, f32 prio) {
    Node& n = nodes[key(level, nx, nz)];
    if (n.state == 0) { n.level = (u8)level; n.nx = nx; n.nz = nz; n.state = 1; n.sent = false; }
    n.lastUsed = frame; n.prio = prio;
    return &n;
}

World::PropMesh& World::prop(int i) {
    if ((int)propMeshes.size() <= i) propMeshes.resize((size_t)i + 1);
    PropMesh& p = propMeshes[i];
    if (!p.built) {
        p.built = true;
        Mesh m;
        if (i < (int)recipe.props.size() && buildProp(recipe.props[i], m, &p.info)) {
            p.ok = true;
            Aabb b = m.bounds(); p.radius = len(vmax(vabs(b.lo), vabs(b.hi)));
            if (gfx) {
                p.mesh = p.lod = p.far = gfx->addMesh(m);
                Mesh ml, mf;
                propLod(recipe.props[i], m, ml, &mf);
                if (ml.tris() < m.tris()) p.lod = p.far = gfx->addMesh(ml);
                if (mf.tris() < ml.tris()) p.far = gfx->addMesh(mf);
            }
        }
    }
    return p;
}

void World::deliver(int level, i32 nx, i32 nz, const u8* data, size_t len) {
    Node* n = find(level, nx, nz);
    inFlight = mmax(inFlight - 1, 0);
    if (!n || n->state != 1) return;
    if (len && decodeNode(data, len, n->data) && n->data.level == level && n->data.nx == nx && n->data.nz == nz) n->state = 2;
    else { n->sent = false; n->prio += 1e6f; }       // 失敗：晚一點再要
}

void World::build(Node& n) {
    const NodeData& d = n.data;
    const int R = NODE_N + 1;
    const f32 cell = (f32)(recipe.nodeSize(n.level) / NODE_N);
    Mesh m;
    m.v.resize((size_t)R * R + (size_t)R * 4);
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        Vtx& v = m.v[(size_t)iz * R + ix];
        const u8* c = &d.col[((size_t)iz * R + ix) * 4];
        v.p = Vec3(ix * cell, d.heightAt(ix, iz), iz * cell);
        v.n = norm(Vec3(-d.slope[((size_t)iz * R + ix) * 2] / 32.0f, 1, -d.slope[((size_t)iz * R + ix) * 2 + 1] / 32.0f));
        u8 kd = c[3] & 31;
        f32 wet = (c[3] >> 5) / 7.0f;           // 濕地板：粗糙度往下拉，顏色也深一點（吸了水）
        v.c = {(u8)(c[0] * (1 - 0.25f * wet)), (u8)(c[1] * (1 - 0.25f * wet)), (u8)(c[2] * (1 - 0.25f * wet))};
        v.kind = kd; v.rough = (u8)(mlerp(kindRough(kd), 0.06f, wet) * 255); v.metal = 0; v.param = 0; v.ao = 255;
    }
    m.idx.reserve((size_t)NODE_N * NODE_N * 6 + (size_t)NODE_N * 24);
    for (int iz = 0; iz < NODE_N; iz++) for (int ix = 0; ix < NODE_N; ix++) {
        u32 a = (u32)(iz * R + ix), b = a + 1, c = a + R, e = c + 1;
        m.idx.insert(m.idx.end(), {a, c, b, b, c, e});
    }
    // 裙邊：四邊各往下拉一條，蓋住不同層節點之間的縫
    const f32 drop = cell * 0.7f + 0.6f;
    for (int e = 0; e < 4; e++) {
        u32 base = (u32)((size_t)R * R + (size_t)e * R);
        for (int i = 0; i < R; i++) {
            int ix = e == 0 ? i : e == 1 ? i : e == 2 ? 0 : NODE_N, iz = e == 0 ? 0 : e == 1 ? NODE_N : i;
            Vtx v = m.v[(size_t)iz * R + ix];
            v.p.y -= drop;
            m.v[base + i] = v;
        }
        for (int i = 0; i < NODE_N; i++) {
            int ix0 = e == 0 ? i : e == 1 ? i : e == 2 ? 0 : NODE_N, iz0 = e == 0 ? 0 : e == 1 ? NODE_N : i;
            int ix1 = e < 2 ? ix0 + 1 : ix0, iz1 = e < 2 ? iz0 : iz0 + 1;
            u32 t0 = (u32)(iz0 * R + ix0), t1 = (u32)(iz1 * R + ix1), b0 = base + i, b1 = base + i + 1;
            if (e == 0 || e == 3) m.idx.insert(m.idx.end(), {t0, t1, b0, t1, b1, b0});
            else m.idx.insert(m.idx.end(), {t0, b0, t1, t1, b0, b1});
        }
    }
    if (gfx) n.terrain = gfx->addMesh(m);
    if (!d.boxes.empty()) {
        Mesher bm;
        for (auto& b : d.boxes) {
            if (b.emissive > 0 && b.kind == K_GLOW) { bm.c = b.color; bm.kind = K_GLOW; bm.rough = 255; bm.metal = 0; bm.param = (u8)(msat(b.emissive / 16) * 255); }
            else bm.col(b.color).mat(b.kind, kindRough(b.kind));
            bm.slab(b.lo, b.hi);
        }
        if (gfx) n.boxMesh = gfx->addMesh(bm.out);
    }
    n.insts.clear();
    for (auto& i : d.inst) {
        PropMesh& p = prop(i.prop);
        Inst in;
        if (p.ok) in.xf = m34(mtranslate({i.x, i.y, i.z}) * mry(i.yaw) * mscale(Vec3(i.scale)));
        in.seed = (i.seed & 0xffff) / 65535.0f;
        n.insts.push_back(in);
    }
    if (n.level == 0) solids.add(d, [this](int pi) -> const PropInfo* { PropMesh& p = prop(pi); return p.ok ? &p.info : nullptr; });
    n.state = 3;
    if (n.level > 0) { n.data.h.shrink_to_fit(); }
}

void World::visit(int level, i32 nx, i32 nz) {
    const f64 size = recipe.nodeSize(level);
    f64 x0 = nx * size, z0 = nz * size;
    f64 dx = mmax(mmax(x0 - camX_, camX_ - (x0 + size)), 0.0), dz = mmax(mmax(z0 - camZ_, camZ_ - (z0 + size)), 0.0);
    f32 d = msqrt((f32)(dx * dx + dz * dz));
    Node* n = ensure(level, nx, nz, d + level * 8.0f);
    if (level > 0 && d < size * split) {
        bool all = true;
        Node* ch[4];
        for (int k = 0; k < 4; k++) { ch[k] = ensure(level - 1, nx * 2 + (k & 1), nz * 2 + (k >> 1), d + (level - 1) * 8.0f); if (ch[k]->state != 3) all = false; }
        if (all) { for (int k = 0; k < 4; k++) visit(level - 1, nx * 2 + (k & 1), nz * 2 + (k >> 1)); return; }
    }
    if (n->state == 3) selected.push_back(n);
}

bool World::update(f64 camX, f32 camY, f64 camZ, f32 budgetMs) {
    frame++;
    camX_ = camX; camZ_ = camZ; camY_ = camY;
    // 繪圖原點跟著鏡頭走（以節點為單位跳），遠離世界中心也不會抖
    if (mabs((f32)(camX - origin[0])) > 512 || mabs((f32)(camZ - origin[2])) > 512) {
        origin[0] = mfloor((f32)(camX / recipe.chunk)) * (f64)recipe.chunk; origin[2] = mfloor((f32)(camZ / recipe.chunk)) * (f64)recipe.chunk;
        if (gfx) gfx->giInvalidate();
    }
    selected.clear();
    const int top = recipe.levels - 1;
    const f64 rs = recipe.nodeSize(top);
    i32 rcx = (i32)mfloor((f32)(camX / rs)), rcz = (i32)mfloor((f32)(camZ / rs));
    i32 lim = (i32)mceil((f32)(recipe.extent / rs));
    // 鏡頭腳下那幾塊最優先（玩法需要碰撞）
    i32 c0x = (i32)mfloor((f32)(camX / recipe.chunk)), c0z = (i32)mfloor((f32)(camZ / recipe.chunk));
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) ensure(0, c0x + dx, c0z + dz, (f32)(mabs((f32)dx) + mabs((f32)dz)) - 100.0f);
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) {
        i32 nx = rcx + dx, nz = rcz + dz;
        if (nx < -lim || nx >= lim || nz < -lim || nz >= lim) continue;
        visit(top, nx, nz);
    }
    // 待辦：先要資料、再建網格，近的先做
    std::vector<Node*> todo;
    for (auto& kv : nodes) if ((kv.second.state == 1 || kv.second.state == 2) && kv.second.lastUsed == frame) todo.push_back(&kv.second);
    std::sort(todo.begin(), todo.end(), [](const Node* a, const Node* b) { return a->prio < b->prio; });
    stats.pending = (int)todo.size(); stats.built = 0;
    f64 t0 = nowMs();
    for (Node* n : todo) {
        if (n->state == 1) {
            if (streaming) { if (!n->sent && inFlight < maxInFlight && request) { n->sent = true; inFlight++; request(n->level, n->nx, n->nz); } continue; }
            recipe.generate(n->level, n->nx, n->nz, n->data);
            n->state = 2;
        }
        if (n->state == 2) { build(*n); stats.built++; }
        if (nowMs() - t0 > budgetMs) break;
    }
    stats.buildMs = (f32)(nowMs() - t0);
    // 很久沒用到的節點丟掉
    if ((int)nodes.size() > maxNodes) {
        for (auto it = nodes.begin(); it != nodes.end();) {
            Node& n = it->second;
            if (frame - n.lastUsed > 90 && !(n.state == 1 && n.sent)) { freeNode(n); it = nodes.erase(it); } else ++it;
        }
    }
    stats.nodes = (int)nodes.size();
    return solids.has(camX, camZ);
}

void World::draw(const Camera& cam, f32 aspect) {
    if (!gfx) return;
    Frustum fr;
    Mat4 view = minverse(mtrs(cam.pos, cam.rot, Vec3(1)));
    fr.set(mperspective(cam.fovY, aspect, cam.znear, cam.zfar) * view);
    stats.drawn = 0; stats.inst = 0; stats.lights = 0;
    struct LightRef { f32 d; Light l; };
    std::vector<LightRef> lights;
    for (Node* n : selected) {
        const f64 size = recipe.nodeSize(n->level);
        Vec3 off((f32)(n->nx * size - origin[0]), (f32)-origin[1], (f32)(n->nz * size - origin[2]));
        Vec3 c = off + Vec3((f32)size * 0.5f, (n->data.hmin + n->data.hmax) * 0.5f, (f32)size * 0.5f);
        f32 rad = (f32)size * 0.75f + (n->data.hmax - n->data.hmin) * 0.5f + 30;
        bool vis = fr.sphere(c, rad);
        f32 dist = len(c - cam.pos) - (f32)size * 0.75f;
        if (vis || dist < 120) {
            Inst in; in.xf = m34(mtranslate(off));
            gfx->draw(n->terrain, in);
            if (n->boxMesh) gfx->draw(n->boxMesh, in);
            stats.drawn++;
        }
        if (!vis && dist > 90) continue;
        for (size_t i = 0; i < n->insts.size(); i++) {
            const NodeInst& ni = n->data.inst[i];
            PropMesh& p = propMeshes[ni.prop];
            if (!p.ok) continue;
            Vec3 pos = off + Vec3(ni.x, ni.y, ni.z);
            f32 d2 = len2(pos - cam.pos), lim = propDist[mmin((int)ni.cls, 3)];
            if (d2 > lim * lim) continue;
            f32 r = p.radius * ni.scale;
            if (d2 > 60 * 60 && !fr.sphere(pos + Vec3(0, r * 0.5f, 0), r)) continue;
            Inst in = n->insts[i];
            in.xf.m[3] += off.x; in.xf.m[7] += off.y; in.xf.m[11] += off.z;
            f32 d = msqrt(d2);
            in.tint[3] = msat((lim - d) / (lim * 0.12f));
            f32 big = mmax(ni.scale, 1.0f);
            gfx->draw(d > farDist * big ? p.far : d > lodDist * big ? p.lod : p.mesh, in);
            stats.inst++;
        }
        if (n->level == 0) for (auto& l : n->data.lights) {
            Vec3 pos = off + l.pos;
            f32 d = len(pos - cam.pos);
            if (d > l.range + 70) continue;
            Light g; g.pos = pos; g.range = l.range; g.color = l.color; g.dir = l.dir; g.inner = l.inner; g.outer = l.outer; g.radius = 0.12f;
            lights.push_back({d, g});
        }
    }
    std::sort(lights.begin(), lights.end(), [](const LightRef& a, const LightRef& b) { return a.d < b.d; });
    int shadows = 0;
    for (size_t i = 0; i < lights.size() && i < 80; i++) {
        Light l = lights[i].l;
        if (l.outer > 0 && shadows < 3 && lights[i].d < 16) { l.shadow = true; shadows++; }
        gfx->light(l);
        stats.lights++;
    }
}

f32 World::height(f64 x, f64 z) const {
    f32 h;
    if (solids.height(x, z, h)) return h;
    return streaming ? 0.0f : recipe.height(x, z);
}

Env World::env(f64 x, f32 y, f64 z, f32 dt) {
    f32 w[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    if (!streaming) recipe.zoneWeights(x, z, w);
    else {
        i32 nx = (i32)mfloor((f32)(x / recipe.chunk)), nz = (i32)mfloor((f32)(z / recipe.chunk));
        const Node* n = find(0, nx, nz);
        if (n && n->state == 3) for (int i = 0; i < 8; i++) w[i] = n->data.zoneW[i] / 255.0f; else for (int i = 0; i < 8; i++) w[i] = zoneW_[i];
    }
    // 走進室內：換成那棟建築指定的環境
    const Rooms* rm = recipe.roomsAt(x, z);
    bool in = rm && rm->zone >= 0 && rm->zone < (int)recipe.zones.size() && y < rm->floorY + rm->height + 0.5f && y > rm->floorY - 1;
    if (in) interiorZone_ = rm->zone;
    f32 k = zoneInit_ ? 1 - mexp(-dt / 0.8f) : 1.0f;
    interior_ += ((in ? 1.0f : 0.0f) - interior_) * (zoneInit_ ? 1 - mexp(-dt / 0.35f) : 1.0f);
    f32 sum = 0;
    for (int i = 0; i < 8; i++) { zoneW_[i] += (w[i] - zoneW_[i]) * k; sum += zoneW_[i]; }
    zoneInit_ = true;
    Env e = recipe.zones[0].env; f32 acc = zoneW_[0];
    for (size_t i = 1; i < recipe.zones.size(); i++) {
        if (zoneW_[i] <= 1e-4f) continue;
        acc += zoneW_[i];
        e = envLerp(e, recipe.zones[i].env, zoneW_[i] / mmax(acc, 1e-4f));
    }
    (void)sum;
    if (interior_ > 0.001f && interiorZone_ >= 0) e = envLerp(e, recipe.zones[interiorZone_].env, interior_);
    return e;
}

bool World::trace(Vec3 o, Vec3 d, f32 maxT, Vec3 sunDir, Hit& out) {
    f64 ox = origin[0] + o.x, oz = origin[2] + o.z;
    f32 oy = (f32)origin[1] + o.y;
    out.inside = solids.inside(ox, oy, oz);
    RayHit h;
    if (!solids.raycast(ox, oy, oz, d, maxT, h)) return false;
    out.t = h.t; out.n = h.n; out.albedo = h.albedo; out.emissive = h.emissive;
    Vec3 p = o + d * h.t + h.n * 0.06f;
    RayHit sh;
    out.sunlit = sunDir.y > 0.02f && !solids.raycast(origin[0] + p.x, (f32)origin[1] + p.y, origin[2] + p.z, sunDir, 90, sh);
    return true;
}

}  // namespace mo
