#include "sim.h"

#include <algorithm>

#include <string.h>

namespace mo {

const char* const CLIP_SLOT_NAME[CL_COUNT] = {"idle", "walk", "run", "sprint", "walk_back", "strafe_l", "strafe_r", "jump", "fall", "land", "guard", "guard_hit", "guard_break",
                                              "hit", "stagger", "air_hit", "knockdown", "down", "getup", "death", "dodge", "dodge_back", "shout",
                                              "aim", "aim_walk", "aim_back", "aim_left", "aim_right", "fire", "reload"};
namespace {
enum { AI_IDLE, AI_CHASE, AI_CIRCLE, AI_FLEE, AI_RANGED };
const f32 TURN = 14.0f;
f32 turnTo(f32 a, f32 b, f32 maxStep) { f32 d = mwrapPi(b - a); return a + mclamp(d, -maxStep, maxStep); }
f32 yawOf(f32 dx, f32 dz) { return matan2(dx, -dz); }
}  // namespace

void Sim::init(const SimDef* d, const Solids* s, u32 seed) {
    def = d; solids = s;
    ents.clear(); shots.clear(); events.clear(); players.clear();
    spawnT.assign(d->spawns.size(), 0); spawned.assign(d->spawns.size(), 0);
    rng = Rng(seed, 17);
    tick = 0; time = 0; dt = 1.0f / d->tickRate;
    kills = combo = wave = alive = 0; comboT = 0; won = lost = false; nextId = 1; nextShot = 1;
    cellHead.assign(4096, -1);
    nav.clear();
}
f32 Sim::groundAt(f64 x, f64 z) const {
    f32 h;
    if (solids && solids->height(x, z, h)) return h;
    return ground ? ground(x, z) : 0.0f;
}
Ent* Sim::byId(u16 id) { for (auto& e : ents) if (e.used && e.id == id) return &e; return nullptr; }
void Sim::ev(u8 type, u16 a, u16 b, f64 x, f32 y, f64 z, f32 v) {
    SimEvent e; e.type = type; e.a = a; e.b = b; e.x = (f32)(x - originX); e.y = y; e.z = (f32)(z - originZ); e.v = v;
    events.push_back(e);
}
int Sim::spawn(int arch, f64 x, f64 z, f32 yaw) {
    int slot = -1;
    for (size_t i = 0; i < ents.size(); i++) if (!ents[i].used) { slot = (int)i; break; }
    if (slot < 0) { slot = (int)ents.size(); ents.push_back(Ent()); cellNext.push_back(-1); }
    Ent e;
    const SimArch& a = def->arch[arch];
    e.used = true; e.id = nextId++; if (nextId >= 0xfff0) nextId = 1;
    e.arch = (u8)arch; e.team = a.team; e.x = x; e.z = z; e.y = groundAt(x, z); e.yaw = yaw; e.hp = a.hp; e.slot = slot;
    e.ammo = a.weapons.empty() ? 0 : (i16)a.weapons[0].mag;
    e.cool = rng.range(0.5f, a.attackEvery);
    e.clip = (u16)mmax(a.clip[CL_IDLE], 0);
    ents[slot] = e;
    return slot;
}
int Sim::addPlayer(int arch, f64 x, f64 z, f32 yaw) {
    int s = spawn(arch, x, z, yaw);
    ents[s].player = true;
    for (size_t k = 0; k < players.size(); k++) if (players[k] < 0) { players[k] = s; return (int)k; }      // 有人離開留下的空位
    players.push_back(s);
    return (int)players.size() - 1;
}
void Sim::setPlayerArch(int k, int arch) {
    if (k < 0 || k >= (int)players.size() || players[k] < 0 || arch < 0 || arch >= (int)def->arch.size()) return;
    Ent& e = ents[players[k]];
    const SimArch& a = def->arch[arch];
    if (e.held != 0xffff) { if (Ent* h = byId(e.held)) { h->heldBy = 0xffff; } e.held = 0xffff; }
    e.arch = (u8)arch; e.team = a.team; e.hp = a.hp; e.qn = 0; e.buffer = 0; e.chain = 0; e.kx = e.kz = 0;
    e.ammo = a.weapons.empty() ? 0 : (i16)a.weapons[0].mag;
    setState(e, e.grounded ? S_IDLE : S_JUMP); setClip(e, e.grounded ? CL_IDLE : CL_FALL);
}
void Sim::removePlayer(int k) {
    if (k < 0 || k >= (int)players.size() || players[k] < 0) return;
    ents[players[k]].used = false;
    players[k] = -1;
}

// ---------- 尋路 ----------
void Sim::updateNav(int pi) {
    if ((int)nav.size() <= pi) nav.resize((size_t)pi + 1);
    NavField& f = nav[pi];
    if (players[pi] < 0) { f.valid = false; return; }
    const Ent& p = ents[players[pi]];
    if (!solids) { f.valid = false; return; }
    f.n = mclamp(def->navSize, 16, 200);
    const int n = f.n;
    f64 cx = f.ox + n * 0.5, cz = f.oz + n * 0.5;
    if (f.buildRow < 0 && (!f.valid || mabs((f32)(p.x - cx)) > n * 0.2f || mabs((f32)(p.z - cz)) > n * 0.2f)) {
        // 玩家走到邊上了：把格子移到以玩家為中心，重新看哪些格子是牆（可以分幾步做，做完才換上）
        f.nox = mfloor((f32)p.x) - n / 2; f.noz = mfloor((f32)p.z) - n / 2;
        f.next.assign((size_t)n * n, 0); f.nopen = true; f.buildRow = 0;
    }
    if (f.buildRow >= 0) {
        int end = mmin(f.buildRow + mmax(def->navRows, 1), n);
        // 看中心與四個角（取樣點故意不落在整數格線上：牆是一塊一塊接起來的，剛好落在接縫上會被當成沒有牆）
        static const f32 OFF[5][2] = {{0.013f, 0.017f}, {-0.31f, -0.29f}, {0.29f, -0.31f}, {-0.29f, 0.31f}, {0.31f, 0.29f}};
        for (int z = f.buildRow; z < end; z++) for (int x = 0; x < n; x++) {
            f64 wx = f.nox + x + 0.5, wz = f.noz + z + 0.5;
            f32 gy = groundAt(wx, wz);
            for (auto& o : OFF) if (solids->inside(wx + o[0], gy + 0.9f, wz + o[1])) { f.next[(size_t)z * n + x] = 1; f.nopen = false; break; }
        }
        f.buildRow = end;
        if (end >= n) { f.blocked.swap(f.next); f.ox = f.nox; f.oz = f.noz; f.open = f.nopen; f.dist.assign((size_t)n * n, 0xffff); f.valid = true; f.pcx = -1; f.buildRow = -1; }
    }
    if (!f.valid) return;
    f.age += dt;
    int pcx = (int)mfloor((f32)(p.x - f.ox)), pcz = (int)mfloor((f32)(p.z - f.oz));
    if (f.open || (pcx == f.pcx && pcz == f.pcz && f.age < 0.5f)) return;
    f.pcx = pcx; f.pcz = pcz; f.age = 0;
    // 從玩家那一格往外一圈一圈數步數
    std::fill(f.dist.begin(), f.dist.end(), (u16)0xffff);
    static thread_local std::vector<u16> q;
    q.clear();
    if (pcx < 0 || pcz < 0 || pcx >= n || pcz >= n) return;
    f.dist[(size_t)pcz * n + pcx] = 0; q.push_back((u16)(pcz * n + pcx));
    for (size_t h = 0; h < q.size(); h++) {
        int c = q[h], x = c % n, z = c / n; u16 d = f.dist[c];
        const int nx[4] = {x - 1, x + 1, x, x}, nz[4] = {z, z, z - 1, z + 1};
        for (int k = 0; k < 4; k++) {
            if (nx[k] < 0 || nz[k] < 0 || nx[k] >= n || nz[k] >= n) continue;
            int cc = nz[k] * n + nx[k];
            if (f.blocked[cc] || f.dist[cc] != 0xffff) continue;
            f.dist[cc] = (u16)(d + 1); q.push_back((u16)cc);
        }
    }
}
bool Sim::navClear(const NavField& f, f64 x0, f64 z0, f64 x1, f64 z1) const {
    if (!f.valid || f.open) return true;
    f32 dx = (f32)(x1 - x0), dz = (f32)(z1 - z0), l = msqrt(dx * dx + dz * dz);
    if (l < 1e-3f) return true;
    int steps = (int)(l * 2.5f) + 1;
    f32 px = -dz / l * 0.36f, pz = dx / l * 0.36f;          // 人有寬度：中線與左右兩條線都要通
    for (int side = -1; side <= 1; side++) for (int i = 0; i <= steps; i++) {
        f32 t = (f32)i / steps;
        if (side && (t * l < 0.45f || (1 - t) * l < 0.45f)) continue;      // 起點與終點附近只看中線（本來就站在那裡）
        int cx = (int)mfloor((f32)(x0 + dx * t + px * side - f.ox)), cz = (int)mfloor((f32)(z0 + dz * t + pz * side - f.oz));
        if (cx < 0 || cz < 0 || cx >= f.n || cz >= f.n) continue;
        if (f.blocked[(size_t)cz * f.n + cx]) return false;
    }
    return true;
}
namespace {
// 從某一格往「步數變少」的方向走一步。回傳下一格的編號，沒路回 -1
int navDown(const NavField& f, int x, int z) {
    const int n = f.n;
    int best = -1; u32 bd = f.dist[(size_t)z * n + x];
    if (bd == 0xffff) bd = 0xfffe;
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        if (!dx && !dz) continue;
        int xx = x + dx, zz = z + dz;
        if (xx < 0 || zz < 0 || xx >= n || zz >= n) continue;
        int cc = zz * n + xx;
        if (f.blocked[cc] || f.dist[cc] == 0xffff) continue;
        if (dx && dz && (f.blocked[(size_t)z * n + xx] || f.blocked[(size_t)zz * n + x])) continue;      // 不能斜著切過牆角
        u32 d = f.dist[cc] * 2u + ((dx && dz) ? 1u : 0u);                                              // 步數一樣時先走直的
        if (d < bd * 2u) { bd = (d + 1) / 2; best = cc; if (!(dx && dz)) bd = f.dist[cc]; }
    }
    return best;
}
}  // namespace
bool Sim::navStep(int pi, f64 x, f64 z, f32& yaw) const {
    if (pi < 0 || pi >= (int)nav.size()) return false;
    const NavField& f = nav[pi];
    if (!f.valid || f.open) return false;
    const Ent& p = ents[players[pi]];
    if (navClear(f, x, z, p.x, p.z)) return false;
    int cx = (int)mfloor((f32)(x - f.ox)), cz = (int)mfloor((f32)(z - f.oz));
    if (cx < 0 || cz < 0 || cx >= f.n || cz >= f.n) return false;
    // 自己那一格如果被算成牆（貼著牆站），先找旁邊能走的格子
    int c = navDown(f, cx, cz);
    if (c < 0) return false;
    // 往前多看兩格，轉彎比較圓
    int c2 = navDown(f, c % f.n, c / f.n);
    f64 tx = f.ox + (c % f.n) + 0.5, tz = f.oz + (c / f.n) + 0.5;
    if (c2 >= 0) { f64 ax = f.ox + (c2 % f.n) + 0.5, az = f.oz + (c2 / f.n) + 0.5; if (navClear(f, x, z, ax, az)) { tx = ax; tz = az; } }
    yaw = yawOf((f32)(tx - x), (f32)(tz - z));
    return true;
}
bool Sim::navToward(int pi, f64 tx, f64 tz, f32& yaw) const {
    if (pi < 0 || pi >= (int)nav.size()) return false;
    const NavField& f = nav[pi];
    if (!f.valid || f.open) return false;
    const Ent& p = ents[players[pi]];
    if (navClear(f, p.x, p.z, tx, tz)) return false;
    // 從目標一路往玩家走，記下路上最後一個「玩家看得到」的格子，玩家就往那裡走
    // 目標在格子外面或走不到：沿著直線往玩家這邊退，找到第一個走得到的格子當目標
    int c = -1;
    f32 lx = (f32)(p.x - tx), lz = (f32)(p.z - tz), ll = msqrt(lx * lx + lz * lz);
    for (f32 t = 0; t < ll; t += 1.0f) {
        int cx = (int)mfloor((f32)(tx + lx / ll * t - f.ox)), cz = (int)mfloor((f32)(tz + lz / ll * t - f.oz));
        if (cx < 0 || cz < 0 || cx >= f.n || cz >= f.n) continue;
        if (f.dist[(size_t)cz * f.n + cx] != 0xffff) { c = cz * f.n + cx; break; }
    }
    int nearC = -1;          // 路徑上離玩家 2–3 步的那一格
    for (int i = 0; i < 600 && c >= 0; i++) {
        f64 wx = f.ox + (c % f.n) + 0.5, wz = f.oz + (c / f.n) + 0.5;
        if (nearC < 0 && f.dist[c] >= 2 && f.dist[c] <= 3) nearC = c;
        if (f.dist[c] != 0xffff && navClear(f, p.x, p.z, wx, wz)) { if (f.dist[c] <= 1) break; yaw = yawOf((f32)(wx - p.x), (f32)(wz - p.z)); return true; }
        c = navDown(f, c % f.n, c / f.n);
    }
    // 貼著牆站的時候，「左右各留 0.36 m」的檢查會連沿著牆走的下一格都過不了（人離牆只有一個半徑）。
    // 這時不要放棄：路徑本身一定走得通，直接往路徑上隔兩三步的那一格走
    if (nearC >= 0) { yaw = yawOf((f32)(f.ox + (nearC % f.n) + 0.5 - p.x), (f32)(f.oz + (nearC / f.n) + 0.5 - p.z)); return true; }
    return false;
}

void Sim::rebuildGrid() {
    for (auto& h : cellHead) h = -1;
    cellNext.resize(ents.size());
    for (size_t i = 0; i < ents.size(); i++) {
        Ent& e = ents[i];
        if (!e.used) continue;
        u32 k = hash2((u32)(i32)mfloor((f32)(e.x * 0.25)), (u32)(i32)mfloor((f32)(e.z * 0.25))) & 4095;
        cellNext[i] = cellHead[k]; cellHead[k] = (i32)i;
    }
}
template <class F> void Sim::nearby(f64 x, f64 z, f32 r, F fn) {
    i32 x0 = (i32)mfloor((f32)((x - r) * 0.25)), x1 = (i32)mfloor((f32)((x + r) * 0.25)), z0 = (i32)mfloor((f32)((z - r) * 0.25)), z1 = (i32)mfloor((f32)((z + r) * 0.25));
    if ((x1 - x0 + 1) * (z1 - z0 + 1) > 400) { for (auto& e : ents) if (e.used) fn(e); return; }
    for (i32 cz = z0; cz <= z1; cz++) for (i32 cx = x0; cx <= x1; cx++) {
        u32 k = hash2((u32)cx, (u32)cz) & 4095;
        for (i32 i = cellHead[k]; i >= 0; i = cellNext[i]) {
            Ent& e = ents[i];
            if ((i32)mfloor((f32)(e.x * 0.25)) == cx && (i32)mfloor((f32)(e.z * 0.25)) == cz) fn(e);
        }
    }
}

void Sim::setClip(Ent& e, int slot, bool restart) {
    const SimArch& a = def->arch[e.arch];
    int c = a.clip[slot];
    if (c < 0) c = a.clip[CL_IDLE];
    if (c < 0) c = 0;
    if (e.clip != c || restart) { e.clip = (u16)c; e.clipT = 0; e.clipSeq++; }
}
void Sim::setState(Ent& e, u8 s) { e.state = s; e.stateT = 0; if (s != S_ATTACK) { e.move = -1; } if (s != S_GUARD) e.guardUp = false; }
void Sim::startMove(Ent& e, int mv) {
    if (mv < 0 || mv >= (int)def->moves.size()) return;
    setState(e, S_ATTACK);
    e.move = (i16)mv; e.moveT = 0; e.hitDone = 0; e.fireDone = 0; e.emitDone = 0; e.serial++;
    e.ax = e.x; e.az = e.z; e.ayaw = e.yaw; e.ox = 0; e.oz = 0;
    e.clip = (u16)mmax(def->moves[mv].clip, 0); e.clipT = 0; e.clipSeq++;
    e.speed = 0;
    ev(EV_SWING, e.id, (u16)mv, e.x, e.y + 1, e.z);
}

void Sim::physics(Ent& e, f32 wantX, f32 wantZ) {
    const SimArch& a = def->arch[e.arch];
    e.x += (wantX + e.kx) * dt; e.z += (wantZ + e.kz) * dt;
    f32 fr = e.grounded ? mexp(-7 * dt) : mexp(-0.6f * dt);
    e.kx *= fr; e.kz *= fr;
    if (solids) solids->collide(e.x, e.z, e.y, a.height, a.radius);
    if (def->bounds > 0) { e.x = mclamp(e.x, -def->bounds, def->bounds); e.z = mclamp(e.z, -def->bounds, def->bounds); }
    f32 h = groundAt(e.x, e.z);
    if (!e.grounded || e.vy > 0) {
        e.vy -= def->gravity * dt; e.y += e.vy * dt;
        if (e.y <= h && e.vy <= 0) { e.y = h; e.vy = 0; if (!e.grounded) { e.grounded = true; ev(EV_LAND, e.id, 0, e.x, e.y, e.z); } }
        else e.grounded = false;
    } else {
        if (e.y - h > 0.6f) { e.grounded = false; }       // 走出懸崖
        else e.y = h;
    }
}

void Sim::applyHit(Ent& a, Ent& t, const SimHit& h, f32 dx, f32 dz) {
    if (!t.used || t.state == S_DEAD || t.state == S_HELD || t.invuln > 0) return;
    if (t.player && def->revive && t.hp <= 0) return;      // 已經倒下，等起身
    const SimArch& ta = def->arch[t.arch];
    t.hurtT = 0;
    f32 l = msqrt(dx * dx + dz * dz);
    if (l < 1e-4f) { dx = msin(a.yaw); dz = -mcos(a.yaw); } else { dx /= l; dz /= l; }
    if (h.flags & HF_PULL) { dx = -dx; dz = -dz; }
    // 防禦：面向攻擊者才擋得住
    if (t.guardUp) {
        f32 toA = yawOf(-dx, -dz);
        if (mabs(mwrapPi(toA - t.yaw)) < 1.3f) {
            if (h.flags & HF_GUARD_BREAK) {
                setState(t, S_GUARD_BREAK); setClip(t, CL_GUARD_BREAK);
                t.hp -= h.damage * 0.5f; t.flash = 1;
                ev(EV_BREAK, a.id, t.id, t.x, t.y + ta.height * 0.6f, t.z, h.damage * 0.5f);
                if (t.hp > 0) return;
            } else {
                t.kx += dx * h.knock * 0.5f; t.kz += dz * h.knock * 0.5f;
                if (t.state == S_GUARD) setClip(t, CL_GUARD_HIT);
                t.stateT = mmin(t.stateT, 0.3f);
                ev(EV_GUARD, a.id, t.id, t.x - dx * 0.4f, t.y + ta.height * 0.6f, t.z - dz * 0.4f);
                return;
            }
        }
    }
    f32 arm = t.state == S_ATTACK && t.move >= 0 ? def->moves[t.move].armor : 0;
    bool firm = arm >= 2;                                  // 蓄力技：完全打不斷，傷害減半
    bool armored = firm || (arm > 0 && !(h.flags & (HF_LAUNCH | HF_KNOCKDOWN | HF_HEAVY)));
    if (t.state != S_GUARD_BREAK || t.hp > 0) { t.hp -= h.damage * (firm ? 0.5f : 1.0f); }
    t.flash = 1;
    ev(EV_HIT, a.id, t.id, t.x - dx * 0.3f, t.y + ta.height * 0.6f, t.z - dz * 0.3f, h.damage);
    if (a.player) { combo++; comboT = 3; }
    bool dead = t.hp <= 0;
    if (dead) {
        t.hp = 0;
        if (a.player || a.team != t.team) { if (!t.player) kills += 1; }
        ev(EV_KO, a.id, t.id, t.x, t.y + 1, t.z, (f32)ta.score);
        if (t.held != 0xffff) { if (Ent* hd = byId(t.held)) hd->heldBy = 0xffff; t.held = 0xffff; }
    }
    if (dead && t.player && def->revive) {                 // 不會輸的模式：倒地，過一下自己起身
        setState(t, S_AIR); setClip(t, CL_KNOCKDOWN); t.grounded = false; t.vy = 2.5f; t.kx = dx * mmin(h.knock, 4.0f); t.kz = dz * mmin(h.knock, 4.0f);
        return;
    }
    if (firm && !dead) return;
    if ((h.flags & (HF_LAUNCH | HF_KNOCKDOWN)) || h.launch > 0 || (dead && h.knock > 3.5f) || t.state == S_AIR || !t.grounded) {
        setState(t, S_AIR); setClip(t, CL_AIR_HIT);
        t.grounded = false;
        t.vy = mmax(h.launch, (h.flags & HF_KNOCKDOWN) ? 3.0f : (dead ? 4.0f : 2.2f)) / mmax(ta.mass, 0.3f);
        if ((h.flags & HF_KNOCKDOWN) && h.launch <= 0 && t.y > groundAt(t.x, t.z) + 0.6f) t.vy = -16;      // 在半空中被往下砸
        t.kx = dx * h.knock / ta.mass; t.kz = dz * h.knock / ta.mass;
        t.ai = dead ? 255 : t.ai;
    } else if (dead) {
        setState(t, S_DEAD); setClip(t, CL_DEATH);
        t.kx = dx * h.knock; t.kz = dz * h.knock;
    } else if (!armored) {
        setState(t, S_HIT); setClip(t, h.knock >= 4 ? CL_STAGGER : CL_HIT);
        t.kx = dx * h.knock / ta.mass; t.kz = dz * h.knock / ta.mass;
        t.yaw = yawOf(-dx, -dz);
    }
}

void Sim::fireShot(Ent& e, int proj, Vec3 from, Vec3 dir) {
    if (proj < 0 || proj >= (int)def->proj.size()) return;
    const SimProj& p = def->proj[proj];
    for (int k = 0; k < p.count; k++) {
        Vec3 d = dir;
        if (p.spread > 0) { d = norm(d + Vec3(rng.range(-1, 1), rng.range(-1, 1), rng.range(-1, 1)) * p.spread); }
        f64 fx = e.x + from.x, fz = e.z + from.z; f32 fy = from.y;
        if (p.hitscan) {
            RayHit rh; f32 tmax = p.life * p.speed;
            bool world = solids && solids->raycast(fx, fy, fz, d, tmax, rh);
            f32 best = world ? rh.t : tmax;
            Ent* hitE = nullptr;
            for (auto& t : ents) {
                if (!t.used || t.team == e.team || t.state == S_DEAD) continue;
                const SimArch& ta = def->arch[t.arch];
                f32 ox = (f32)(fx - t.x), oz = (f32)(fz - t.z), rr = ta.radius + 0.12f;
                f32 A = d.x * d.x + d.z * d.z, B = 2 * (ox * d.x + oz * d.z), C = ox * ox + oz * oz - rr * rr;
                f32 tt;
                if (A < 1e-6f) { if (C > 0) continue; tt = d.y > 0 ? (t.y - fy) / d.y : (t.y + ta.height - fy) / d.y; }
                else { f32 disc = B * B - 4 * A * C; if (disc < 0) continue; tt = (-B - msqrt(disc)) / (2 * A); if (tt < 0) tt = 0; }
                if (tt >= best) continue;
                f32 hy = fy + d.y * tt, top = t.y + (t.state == S_DOWN ? 0.5f : ta.height);
                if (hy < t.y - 0.05f || hy > top + 0.05f) continue;
                best = tt; hitE = &t;
            }
            Vec3 end = Vec3(from.x, from.y, from.z) + d * best;
            SimEvent se; se.type = EV_FIRE; se.a = e.id; se.b = (u16)proj;
            se.x = (f32)(e.x - originX) + from.x; se.y = from.y; se.z = (f32)(e.z - originZ) + from.z;
            se.x2 = (f32)(e.x - originX) + end.x; se.y2 = end.y; se.z2 = (f32)(e.z - originZ) + end.z; se.v = hitE ? 1.0f : world ? 2.0f : 0.0f;
            events.push_back(se);
            if (hitE) {
                SimHit h; h.damage = p.damage; h.knock = p.knock; h.launch = p.launch; h.flags = p.flags;
                f32 rel = (end.y - hitE->y) / def->arch[hitE->arch].height;
                if (rel > 0.84f) h.damage *= 2;         // 爆頭
                applyHit(e, *hitE, h, d.x, d.z);
            } else if (world) ev(EV_IMPACT, e.id, 0, e.x + end.x, end.y, e.z + end.z, rh.n.y);
        } else {
            Shot s; s.used = true; s.type = (u8)proj; s.team = e.team; s.owner = e.id; s.x = fx; s.y = fy; s.z = fz; s.vx = d.x * p.speed; s.vy = d.y * p.speed; s.vz = d.z * p.speed; s.life = p.life; s.pierce = (i8)mmin(p.pierce, 120); s.id = nextShot++;
            s.sx = fx; s.sz = fz; { f32 hl = msqrt(d.x * d.x + d.z * d.z); s.dx = hl > 1e-4f ? d.x / hl : msin(e.yaw); s.dz = hl > 1e-4f ? d.z / hl : -mcos(e.yaw); }
            if (p.ground || p.height >= 0) s.y = groundAt(fx, fz) + mmax(p.height, 0.05f);
            if (p.ground) { s.vx = s.dx * p.speed; s.vz = s.dz * p.speed; s.vy = 0; }
            bool put = false;
            for (auto& q : shots) if (!q.used) { q = s; put = true; break; }
            if (!put) shots.push_back(s);
            SimEvent se; se.type = EV_FIRE; se.a = e.id; se.b = (u16)proj; se.x = (f32)(fx - originX); se.y = fy; se.z = (f32)(fz - originZ); se.x2 = se.x + d.x; se.y2 = se.y + d.y; se.z2 = se.z + d.z; se.v = 3;
            events.push_back(se);
        }
    }
}

void Sim::blast(u16 owner, u8 team, f64 x, f32 y, f64 z, f32 r, const SimHit& h, f32 scareP) {
    Ent* o = byId(owner);
    Ent dummy; dummy.team = team; dummy.id = owner;
    Ent& from = o ? *o : dummy;
    ev(EV_BURST, owner, 0, x, y, z, r);
    nearby(x, z, r + 1.0f, [&](Ent& t) {
        if (t.team == team || t.state == S_DEAD) return;
        f32 dx = (f32)(t.x - x), dz = (f32)(t.z - z), d = msqrt(dx * dx + dz * dz);
        if (d - def->arch[t.arch].radius > r || mabs(t.y - y) > 3.2f) return;
        if (h.damage > 0) applyHit(from, t, h, d > 0.05f ? dx : msin(from.yaw), d > 0.05f ? dz : -mcos(from.yaw));
    });
    if (scareP > 0) nearby(x, z, 13, [&](Ent& t) {            // 大爆炸：附近膽小的敵兵會逃
        if (t.team == team || t.player || t.state == S_DEAD || t.state == S_AIR || t.state == S_DOWN || t.state == S_HELD) return;
        const SimArch& ta = def->arch[t.arch];
        if (ta.scare > 0 && t.ai != AI_FLEE && rng.chance(ta.scare * scareP)) { t.ai = AI_FLEE; t.aiT = rng.range(2.4f, 4.2f); }
    });
}
void Sim::endShot(Shot& s, bool hitSomething) {
    const SimProj& p = def->proj[s.type];
    if (p.blastR > 0) {
        SimHit h; h.damage = p.blastDamage; h.knock = p.blastKnock; h.launch = p.blastLaunch; h.flags = p.blastFlags;
        if (h.launch > 0) h.flags |= HF_LAUNCH;
        blast(s.owner, s.team, s.x, groundAt(s.x, s.z), s.z, p.blastR, h, p.blastR > 5 ? 1.0f : 0.0f);
    } else if (hitSomething) ev(EV_IMPACT, s.owner, 1, s.x, s.y, s.z, 1);
    s.used = false;
}
void Sim::stepShots() {
    struct Cand { Ent* e; f32 t; };
    for (auto& s : shots) {
        if (!s.used) continue;
        const SimProj& p = def->proj[s.type];
        Ent* owner = byId(s.owner);
        Ent dummy; dummy.team = s.team; dummy.id = s.owner; dummy.yaw = yawOf(s.dx, s.dz);
        Ent& from = owner ? *owner : dummy;
        SimHit h; h.damage = p.damage; h.knock = p.knock; h.launch = p.launch; h.flags = p.flags;
        if (h.launch > 0) h.flags |= HF_LAUNCH;
        s.age += dt; s.life -= dt;
        if (p.rehit > 0) { s.rehitT += dt; if (s.rehitT >= p.rehit) { s.rehitT = 0; s.nHit = 0; } }
        // 留在原地的區域（箭雨）
        if (p.interval > 0 && p.speed <= 0) {
            s.tickT -= dt;
            if (s.tickT <= 0) {
                s.tickT += p.interval;
                nearby(s.x, s.z, p.radius + 1.0f, [&](Ent& t) {
                    if (t.team == s.team || t.state == S_DEAD) return;
                    f32 dx = (f32)(t.x - s.x), dz = (f32)(t.z - s.z);
                    if (dx * dx + dz * dz > p.radius * p.radius) return;
                    applyHit(from, t, h, dx, dz);
                });
            }
            if (s.life <= 0) endShot(s, false);
            continue;
        }
        // 這一步要走到哪
        f64 nx = s.x, nz = s.z; f32 ny = s.y;
        bool free = p.path == 0;
        if (p.path == 1 || p.path == 2) {
            if (!owner) { s.used = false; continue; }
            f32 u = mclamp(s.age / mmax(p.life, 1e-3f), 0.0f, 1.0f);
            if (p.path == 1) {              // 繞著主人轉
                f32 ang = yawOf(s.dx, s.dz) + u * p.turns * TAU, r = p.far * msmooth(0.0f, 0.18f, u) * (1 - msmooth(0.84f, 1.0f, u));
                nx = owner->x + msin(ang) * r; nz = owner->z - mcos(ang) * r;
            } else {                        // 飛出去再回來
                f32 r = p.far * msin(u * PI);
                nx = owner->x + s.dx * r; nz = owner->z + s.dz * r;
            }
            ny = groundAt(nx, nz) + (p.height >= 0 ? p.height : 1.1f);
        } else {
            s.vy -= p.gravity * dt;
            nx = s.x + s.vx * dt; nz = s.z + s.vz * dt; ny = s.y + s.vy * dt;
            if (p.ground) ny = groundAt(nx, nz) + mmax(p.height, 0.05f);
        }
        Vec3 step((f32)(nx - s.x), ny - s.y, (f32)(nz - s.z));
        f32 l = len(step);
        Vec3 d = l > 1e-6f ? step * (1 / l) : Vec3(s.dx, 0, s.dz);
        RayHit rh;
        f32 best = l; bool world = false;
        if (free && solids && l > 1e-5f) {
            if (p.ground) { Vec3 hd = norm(Vec3(d.x, 0, d.z)); world = solids->raycast(s.x, s.y + 0.7f, s.z, hd, l, rh); }
            else world = solids->raycast(s.x, s.y, s.z, d, l, rh);
            if (world) best = rh.t;
        }
        Cand cand[24]; int nc = 0;
        nearby(s.x + step.x * 0.5f, s.z + step.z * 0.5f, l * 0.5f + p.radius + 1.5f, [&](Ent& t) {
            if (t.team == s.team || t.state == S_DEAD || t.state == S_HELD || t.invuln > 0 || nc >= 24) return;
            for (int k = 0; k < s.nHit; k++) if (s.hit[k] == t.id) return;
            const SimArch& ta = def->arch[t.arch];
            f32 ox = (f32)(t.x - s.x), oz = (f32)(t.z - s.z);
            f32 tt = mclamp(ox * d.x + oz * d.z, 0.0f, best);
            f32 px = d.x * tt - ox, pz = d.z * tt - oz, rr = ta.radius + p.radius;
            if (px * px + pz * pz > rr * rr) return;
            f32 hy = s.y + d.y * tt, top = t.y + (t.state == S_DOWN ? 0.5f : ta.height);
            if (hy < t.y - p.radius - p.tall || hy > top + p.radius + p.tall) return;
            cand[nc++] = {&t, tt};
        });
        std::sort(cand, cand + nc, [](const Cand& a, const Cand& b) { return a.t < b.t || (a.t == b.t && a.e->id < b.e->id); });
        bool spent = false;
        for (int i = 0; i < nc && !spent; i++) {
            if (s.nHit < 24) s.hit[s.nHit++] = cand[i].e->id;
            f32 hx = free ? d.x : (f32)(cand[i].e->x - (owner ? owner->x : s.x)), hz = free ? d.z : (f32)(cand[i].e->z - (owner ? owner->z : s.z));
            applyHit(from, *cand[i].e, h, hx, hz);
            if (s.pierce-- <= 0) { s.x += d.x * cand[i].t; s.y += d.y * cand[i].t; s.z += d.z * cand[i].t; spent = true; }
        }
        if (spent) { endShot(s, false); continue; }
        if (world) { s.x += d.x * best; s.y += d.y * best; s.z += d.z * best; ev(EV_IMPACT, s.owner, 1, s.x, s.y, s.z, rh.n.y); endShot(s, false); continue; }
        s.x = nx; s.y = ny; s.z = nz;
        if (!free) { s.vx = step.x / dt; s.vy = step.y / dt; s.vz = step.z / dt; }      // 畫面要知道它往哪飛
        if (s.life <= 0) { endShot(s, false); continue; }
        if (free && !p.ground && s.y < groundAt(s.x, s.z) - 0.05f) { s.y = groundAt(s.x, s.z); endShot(s, true); }
    }
}

void Sim::stepMove(Ent& e) {
    const SimMove& m = def->moves[e.move];
    const SimArch& a = def->arch[e.arch];
    f32 t0 = e.moveT, t1 = e.moveT + dt;
    e.moveT = t1; e.clipT = t1;
    if (t1 >= m.safe0 && t0 < m.safe1) e.invuln = mmax(e.invuln, dt * 1.5f);
    if (e.held != 0xffff) e.invuln = mmax(e.invuln, dt * 1.5f);
    int n = (int)m.root.size() / 4;
    auto rootAt = [&](f32 t, f32* o) {            // o：世界座標的位移 x、z、高度、轉向
        f32 f = mclamp(t * def->tickRate, 0.0f, (f32)(n - 1));
        int i = mmin((int)f, n - 2); f32 u = f - i;
        const f32* r0 = &m.root[(size_t)i * 4]; const f32* r1 = r0 + 4;
        f32 fwd = r0[0] + (r1[0] - r0[0]) * u, side = r0[1] + (r1[1] - r0[1]) * u;
        f32 c = mcos(e.ayaw), s = msin(e.ayaw);
        o[0] = side * c + fwd * s; o[1] = side * s - fwd * c;       // 前 = (sin, -cos)，右 = (cos, sin)
        o[2] = r0[2] + (r1[2] - r0[2]) * u; o[3] = r0[3] + (r1[3] - r0[3]) * u;
    };
    // 閃到目標背後
    if (m.warpT >= 0 && t0 < m.warpT && t1 >= m.warpT) {
        Ent* best = nullptr; f32 bs = 1e9f;
        nearby(e.x, e.z, m.warpReach, [&](Ent& t) {
            if (t.team == e.team || t.state == S_DEAD || t.state == S_DOWN || t.state == S_AIR || t.state == S_HELD) return;
            f32 dx = (f32)(t.x - e.x), dz = (f32)(t.z - e.z), d = msqrt(dx * dx + dz * dz), ang = mabs(mwrapPi(yawOf(dx, dz) - e.yaw));
            if (d > m.warpReach || ang > m.warpCone) return;
            f32 sc = d + ang * 1.6f + t.id * 1e-4f;
            if (sc < bs) { bs = sc; best = &t; }
        });
        f32 yw = 0;
        if (n > 1) { f32 o[4]; rootAt(t0, o); yw = o[3]; }
        f64 fx = e.x, fz = e.z;
        if (best) { e.x = best->x - msin(best->yaw) * m.warpGap; e.z = best->z + mcos(best->yaw) * m.warpGap; e.yaw = best->yaw; }
        else { e.x += msin(e.yaw) * m.warpFar; e.z -= mcos(e.yaw) * m.warpFar; }
        if (solids) solids->collide(e.x, e.z, e.y, a.height, a.radius);
        e.ayaw = e.yaw - yw;
        if (n > 1) { f32 o[4]; rootAt(t0, o); e.ox = o[0]; e.oz = o[1]; }
        SimEvent se; se.type = EV_WARP; se.a = e.id; se.b = best ? best->id : 0; se.x = (f32)(fx - originX); se.y = e.y + a.height * 0.5f; se.z = (f32)(fz - originZ);
        se.x2 = (f32)(e.x - originX); se.y2 = se.y; se.z2 = (f32)(e.z - originZ); events.push_back(se);
    }
    // 根運動
    f32 want[2] = {0, 0};
    if (n > 1) {
        f32 o[4]; rootAt(t1, o);
        want[0] = (o[0] - e.ox) / dt; want[1] = (o[1] - e.oz) / dt;
        e.ox = o[0]; e.oz = o[1];
        e.yaw = e.ayaw + o[3];
        if (o[2] > 0.01f) { f32 h = groundAt(e.x, e.z); e.y = mmax(e.y, h + o[2]); e.vy = 0; if (o[2] > 0.3f) e.grounded = false; }      // 小跳步還算在地上
    }
    physics(e, want[0], want[1]);
    f32 fx = msin(e.yaw), fz = -mcos(e.yaw);
    // 抓摔
    if (m.grab0 >= 0) {
        if (e.held == 0xffff && t1 >= m.grab0 && t0 <= m.grab1) {
            Ent* best = nullptr; f32 bs = 1e9f;
            nearby(e.x, e.z, m.grabReach + 1.0f, [&](Ent& t) {
                if (t.team == e.team || t.state == S_DEAD || t.state == S_DOWN || t.state == S_AIR || t.state == S_HELD || t.state == S_GETUP || !t.grounded) return;
                f32 dx = (f32)(t.x - e.x), dz = (f32)(t.z - e.z), d = msqrt(dx * dx + dz * dz);
                if (d - def->arch[t.arch].radius > m.grabReach || (d > 0.8f && mabs(mwrapPi(yawOf(dx, dz) - e.yaw)) > 1.0f)) return;
                f32 sc = d + t.id * 1e-4f;
                if (sc < bs) { bs = sc; best = &t; }
            });
            if (best) {
                e.held = best->id; best->heldBy = e.id;
                if (best->state == S_ATTACK || best->ai == AI_CHASE) best->ai = AI_CIRCLE;
                setState(*best, S_HELD); setClip(*best, CL_AIR_HIT); best->kx = best->kz = 0;
                ev(EV_GRAB, e.id, best->id, best->x, best->y + 1.2f, best->z);
            }
        }
        Ent* hd = e.held != 0xffff ? byId(e.held) : nullptr;
        if (hd && hd->state == S_HELD) {
            f32 u = mclamp((t1 - m.grab0) / mmax(m.grabSlam - m.grab0, 0.05f), 0.0f, 1.0f);
            f32 lift = u < 0.7f ? msmooth(0.0f, 0.45f, u) : 1 - msmooth(0.7f, 1.0f, u);
            hd->x = e.x + fx * 0.85f; hd->z = e.z + fz * 0.85f; hd->y = groundAt(hd->x, hd->z) + lift * a.height * 0.62f; hd->yaw = e.yaw + PI; hd->vy = 0; hd->grounded = false;
            if (t1 >= m.grabSlam) {
                const SimArch& ta = def->arch[hd->arch];
                { SimHit nh; nh.damage = m.grabNear; nh.knock = 4.5f; nh.flags = HF_HEAVY; blast(e.id, e.team, hd->x, groundAt(hd->x, hd->z), hd->z, m.grabRadius, nh, 0.5f); }      // 波及周圍（手上這個人還抓著，不算）
                e.held = 0xffff; hd->heldBy = 0xffff; e.invuln = mmax(e.invuln, 0.45f);
                hd->hp -= m.grabDamage; hd->flash = 1; hd->y = groundAt(hd->x, hd->z); hd->grounded = true;
                ev(EV_HIT, e.id, hd->id, hd->x, hd->y + 0.4f, hd->z, m.grabDamage);
                if (e.player) { combo++; comboT = 3; }
                if (hd->hp <= 0) { hd->hp = 0; if (!hd->player) kills++; ev(EV_KO, e.id, hd->id, hd->x, hd->y + 1, hd->z, (f32)ta.score); setState(*hd, S_DEAD); setClip(*hd, CL_DOWN); hd->stateT = 0.6f; }
                else { setState(*hd, S_DOWN); setClip(*hd, CL_DOWN); }
            }
        } else if (e.held != 0xffff) e.held = 0xffff;
    }
    // 命中
    for (size_t hi = 0; hi < m.hits.size() && hi < 32; hi++) {
        const SimHit& h = m.hits[hi];
        if (t1 < h.t0 || t0 > h.t1) continue;
        if (h.proj >= 0) {
            if (e.hitDone & (1u << hi)) continue;
            e.hitDone |= 1u << hi;
            f32 ay = e.yaw + h.az * DEG;
            fireShot(e, h.proj, Vec3(msin(ay) * 0.6f, e.y + a.height * 0.62f, -mcos(ay) * 0.6f), Vec3(msin(ay), 0, -mcos(ay)));
            continue;
        }
        if (h.burst > 0) {                         // 圓形炸開：一次
            if (e.hitDone & (1u << hi)) continue;
            e.hitDone |= 1u << hi;
            blast(e.id, e.team, e.x + fx * h.fwd, groundAt(e.x, e.z), e.z + fz * h.fwd, h.burst, h, h.burst > 6 ? 1.0f : 0.0f);
            continue;
        }
        f32 facing = e.yaw + h.az * DEG, half = h.arc * 0.5f * DEG;
        f32 px = (f32)(e.x - e.ax), pz = (f32)(e.z - e.az), pl2 = px * px + pz * pz;
        nearby(h.path > 0 ? (e.x + e.ax) * 0.5 : e.x, h.path > 0 ? (e.z + e.az) * 0.5 : e.z, h.path > 0 ? msqrt(pl2) * 0.5f + h.path + 1.5f : h.reach + 1.5f, [&](Ent& t) {
            if (&t == &e || t.team == e.team || t.state == S_DEAD) return;
            for (int k = 0; k < 4; k++) if (t.lastSerialFrom[k] == e.id && t.lastSerial[k] == e.serial && t.lastHit[k] == hi) return;
            f32 dx = (f32)(t.x - e.x), dz = (f32)(t.z - e.z), d = msqrt(dx * dx + dz * dz);
            const SimArch& ta = def->arch[t.arch];
            if (mabs(t.y - e.y) > 2.6f) return;
            f32 hdx = dx, hdz = dz;
            if (h.path > 0) {                      // 衝過去的路上
                f32 ex = (f32)(t.x - e.ax), ez = (f32)(t.z - e.az), u = pl2 > 1e-5f ? mclamp((ex * px + ez * pz) / pl2, 0.0f, 1.0f) : 0.0f, rx = ex - px * u, rz = ez - pz * u;
                if (rx * rx + rz * rz > (h.path + ta.radius) * (h.path + ta.radius)) return;
                f32 sd = rx * fz - rz * fx >= 0 ? 1.0f : -1.0f;       // 往路線的兩旁推開
                hdx = fx * 0.6f - fz * sd; hdz = fz * 0.6f + fx * sd;
            } else {
                if (d - ta.radius > h.reach) return;
                if (d > 0.9f && h.arc < 359 && mabs(mwrapPi(yawOf(dx, dz) - facing)) > half) return;
            }
            t.lastSerialFrom[t.lastAt] = e.id; t.lastSerial[t.lastAt] = e.serial; t.lastHit[t.lastAt] = (u8)hi; t.lastAt = (t.lastAt + 1) & 3;
            applyHit(e, t, h, hdx, hdz);
        });
    }
    for (size_t fi = 0; fi < m.fire.size() && fi < 32; fi++) {
        if (t1 < m.fire[fi] || (e.fireDone & (1u << fi))) continue;
        e.fireDone |= 1u << fi;
        Vec3 dir(msin(e.yaw), 0, -mcos(e.yaw));
        Ent* tg = e.player ? nullptr : byId(e.target);
        f32 y0 = e.y + a.height * 0.8f;
        if (tg) { f32 dx = (f32)(tg->x - e.x), dz = (f32)(tg->z - e.z); dir = norm(Vec3(dx, tg->y + def->arch[tg->arch].height * 0.6f - y0, dz)); }
        else if (e.player) dir = Vec3(msin(e.yaw) * mcos(e.pitch), msin(e.pitch), -mcos(e.yaw) * mcos(e.pitch));
        fireShot(e, m.proj, Vec3(msin(e.yaw) * 0.5f, y0, -mcos(e.yaw) * 0.5f), dir);
    }
    // 出招中放出的飛行物
    for (size_t ei = 0; ei < m.emits.size() && ei < 32; ei++) {
        const SimEmit& q = m.emits[ei];
        if (t1 < q.t || (e.emitDone & (1u << ei))) continue;
        e.emitDone |= 1u << ei;
        int cnt = mmax(q.count, 1);
        for (int k = 0; k < cnt; k++) {
            f32 off = cnt == 1 ? 0.0f : q.fan >= 359.5f ? q.fan * k / cnt : q.fan * ((f32)k / (cnt - 1) - 0.5f);
            f32 ay = e.yaw + (q.az + off) * DEG, cp = mcos(q.pitch * DEG), sp = msin(q.pitch * DEG);
            Vec3 dir(msin(ay) * cp, sp, -mcos(ay) * cp);
            Vec3 from(msin(ay) * q.fwd + mcos(e.yaw) * q.side, e.y + a.height * 0.62f, -mcos(ay) * q.fwd + msin(e.yaw) * q.side);
            fireShot(e, q.proj, from, dir);
        }
    }
}

void Sim::stepHero(Ent& e, const Input& in) {
    const SimArch& a = def->arch[e.arch];
    if (in.pressed & (BTN_JUMP | BTN_DODGE | BTN_RELOAD | BTN_SPECIAL)) { e.buffer = in.pressed & (u16)~(BTN_LIGHT | BTN_HEAVY); e.bufferT = 0.28f; }
    e.bufferT -= dt; if (e.bufferT <= 0) e.buffer = 0;
    for (int k = 0; k < 2; k++) if (in.pressed & (k ? BTN_HEAVY : BTN_LIGHT)) {
        int lights = 0; for (int i = 0; i < e.qn; i++) if (e.q[i] == 0) lights++;
        e.qTap = time;
        if (e.qn < 7 && (k == 1 || lights < 4)) { e.q[e.qn] = (u8)k; e.qT[e.qn] = time; e.qn++; }
    }
    auto popKey = [&]() { for (int i = 1; i < e.qn; i++) { e.q[i - 1] = e.q[i]; e.qT[i - 1] = e.qT[i]; } if (e.qn) e.qn--; };
    // 下一個該打出來的鍵（-1 沒有）。連段中先按好的都算數：輕攻擊途中有按重攻擊，或停手不到 0.8 秒；可以追加的招式途中按的重攻擊；其他只留 0.42 秒內按的
    auto wantKey = [&]() -> int {
        bool inMove = e.state == S_ATTACK && e.move >= 0, light = inMove && e.chain > 0 && e.chain < 100;
        while (e.qn) {
            bool ok;
            if (light) { bool hasR = false; for (int i = 0; i < e.qn; i++) if (e.q[i] == 1) hasR = true; ok = hasR || time - e.qTap < 0.8f; }
            else ok = (inMove && def->moves[e.move].next >= 0 && e.q[0] == 1) || time - e.qT[0] < 0.42f;
            if (ok) return e.q[0];
            popKey();
        }
        return -1;
    };
    f32 il = msqrt(in.mx * in.mx + in.mz * in.mz);
    f32 ix = il > 1 ? in.mx / il : in.mx, iz = il > 1 ? in.mz / il : in.mz;
    il = mmin(il, 1.0f);
    bool want = il > 0.08f;
    f32 inYaw = want ? yawOf(ix, iz) : e.yaw;
    e.pitch = in.pitch;
    auto take = [&](u16 b) { if (e.buffer & b) { e.buffer &= ~b; return true; } return false; };
    auto faceAttack = [&]() {
        if (a.shooter) { e.yaw = in.yaw; return; }
        if (want) { e.yaw = inYaw; return; }
        // 沒推方向：先找面前（左右各約 66°）最順手的敵人，沒有的話轉向 4 m 內最近的
        Ent* best = nullptr; f32 bs = 1e9f; Ent* nearE = nullptr; f32 bd = 4.0f;
        nearby(e.x, e.z, mmax(a.aimReach, 4.0f), [&](Ent& t) {
            if (t.team == e.team || t.state == S_DEAD || t.state == S_DOWN || t.state == S_HELD) return;
            f32 dx = (f32)(t.x - e.x), dz = (f32)(t.z - e.z), d = msqrt(dx * dx + dz * dz), ang = mabs(mwrapPi(yawOf(dx, dz) - e.yaw));
            if (d < bd) { bd = d; nearE = &t; }
            f32 sc = d * (a.aimReach > 8 ? 0.16f : 1.0f) + ang * (a.aimReach > 8 ? 6.0f : 2.2f) + t.id * 1e-4f;
            if (d < a.aimReach && ang < 1.15f && sc < bs) { bs = sc; best = &t; }
        });
        if (!best) best = nearE;
        if (best) e.yaw = yawOf((f32)(best->x - e.x), (f32)(best->z - e.z));
    };
    auto tryAttack = [&]() -> bool {
        int k = wantKey();
        if (k == 0) {
            popKey();
            int mv = !e.grounded ? a.jumpAtk : (e.sprinting && e.speed > a.run * 1.1f && a.dash >= 0) ? a.dash : (a.light.empty() ? -1 : a.light[0]);
            if (mv >= 0) { faceAttack(); startMove(e, mv); e.chain = 1; return true; }
        }
        if (k == 1) {
            popKey();
            if (e.grounded && !a.heavy.empty()) { faceAttack(); startMove(e, a.heavy[0]); e.chain = 100; if (def->moves[a.heavy[0]].next < 0) e.qn = 0; return true; }
        }
        if (take(BTN_SPECIAL) && e.grounded && a.special >= 0) { faceAttack(); startMove(e, a.special); e.chain = 100; e.invuln = def->moves[a.special].duration; return true; }
        return false;
    };
    auto locomotion = [&](f32 maxSpeed) {
        f32 target = il * maxSpeed;
        e.speed += (target - e.speed) * mmin(1.0f, 12 * dt);
        f32 vx, vz;
        if (a.shooter) {
            e.yaw = in.yaw;
            vx = ix * maxSpeed; vz = iz * maxSpeed;
            e.moveDir = want ? mwrapPi(inYaw - e.yaw) : 0;
        } else {
            if (want) e.yaw = turnTo(e.yaw, inYaw, TURN * dt);
            vx = msin(e.yaw) * e.speed; vz = -mcos(e.yaw) * e.speed; e.moveDir = 0;
        }
        physics(e, vx, vz);
    };
    // 射擊：開火與換彈可以邊走邊做
    if (a.shooter && !a.weapons.empty() && e.state != S_DEAD && e.state != S_HIT && e.state != S_AIR && e.state != S_DOWN && e.state != S_GETUP) {
        const SimWeapon& w = a.weapons[e.weapon % a.weapons.size()];
        e.fireT -= dt; e.recoil *= mexp(-9 * dt);
        e.aiming = (in.held & BTN_AIM) != 0;
        if (e.reloadT > 0) { e.reloadT -= dt; if (e.reloadT <= 0) { e.ammo = (i16)w.mag; ev(EV_RELOAD, e.id, 1, e.x, e.y, e.z); } }
        else if (take(BTN_RELOAD) && e.ammo < w.mag) { e.reloadT = w.reload; ev(EV_RELOAD, e.id, 0, e.x, e.y, e.z); }
        bool trig = w.automatic ? (in.held & BTN_FIRE) != 0 : (in.pressed & BTN_FIRE) != 0;
        if (trig && e.fireT <= 0 && e.reloadT <= 0 && e.state != S_ATTACK && e.state != S_DODGE) {
            if (e.ammo > 0) {
                e.ammo--; e.fireT = 1 / w.rate; e.sprinting = false;
                Vec3 dir(msin(in.yaw) * mcos(in.pitch), msin(in.pitch), -mcos(in.yaw) * mcos(in.pitch));
                fireShot(e, w.proj, Vec3(0, e.y + a.height * 0.9f, 0), dir);
                e.recoil += w.recoil;
            } else if (in.pressed & BTN_FIRE) { ev(EV_DRYFIRE, e.id, 0, e.x, e.y, e.z); e.reloadT = w.reload; ev(EV_RELOAD, e.id, 0, e.x, e.y, e.z); }
        }
    }
    switch (e.state) {
    case S_IDLE: case S_MOVE: {
        if (!e.grounded) { setState(e, S_JUMP); setClip(e, CL_FALL); break; }
        if (tryAttack()) break;
        if ((in.held & BTN_GUARD) && !a.shooter) { setState(e, S_GUARD); setClip(e, CL_GUARD); e.guardUp = true; break; }
        if (take(BTN_DODGE)) { setState(e, S_DODGE); setClip(e, CL_DODGE); if (want) e.yaw = inYaw; e.invuln = 0.3f; ev(EV_JUMP, e.id, 1, e.x, e.y, e.z); break; }
        if (take(BTN_JUMP)) { e.vy = a.jump; e.grounded = false; setState(e, S_JUMP); setClip(e, CL_JUMP); ev(EV_JUMP, e.id, 0, e.x, e.y, e.z); break; }
        e.sprinting = (in.held & BTN_SPRINT) && want && !(a.shooter && (e.aiming || e.fireT > -0.25f));
        f32 mx = e.sprinting ? a.sprint : (a.shooter && e.aiming) ? a.walk * 1.5f : a.run;
        locomotion(mx);
        e.state = e.speed > 0.35f ? S_MOVE : S_IDLE;
        if (a.shooter) {
            bool gunUp = e.aiming || e.fireT > -0.6f;
            if (e.reloadT > 0) setClip(e, CL_RELOAD, false);
            else if (e.sprinting) setClip(e, CL_SPRINT, false);
            else if (!want) setClip(e, gunUp ? CL_AIM : CL_IDLE, false);
            else { f32 md = e.moveDir; setClip(e, !gunUp && mabs(md) < 0.9f ? CL_RUN : mabs(md) < 0.8f ? CL_AIM_WALK : mabs(md) > 2.35f ? CL_AIM_BACK : md > 0 ? CL_AIM_RIGHT : CL_AIM_LEFT, false); }
        } else setClip(e, e.speed < 0.35f ? CL_IDLE : e.speed < a.run * 0.45f ? CL_WALK : e.sprinting ? CL_SPRINT : CL_RUN, false);
        break; }
    case S_JUMP: {
        if (tryAttack()) break;
        f32 vx = ix * a.run * 0.9f, vz = iz * a.run * 0.9f;
        if (a.shooter) e.yaw = in.yaw; else if (want) e.yaw = turnTo(e.yaw, inYaw, TURN * 0.6f * dt);
        physics(e, vx, vz);
        if (e.vy < -1 && e.clip != a.clip[CL_FALL]) setClip(e, CL_FALL);
        if (e.grounded) { setState(e, S_LAND); setClip(e, CL_LAND); }
        break; }
    case S_LAND:
        physics(e, 0, 0);
        if (e.stateT > 0.12f) { setState(e, S_IDLE); if (tryAttack()) break; }
        break;
    case S_DODGE: {
        f32 sp = e.stateT < 0.26f ? 9.5f : 2.5f;
        physics(e, msin(e.yaw) * sp, -mcos(e.yaw) * sp);
        if (e.stateT > 0.42f) { setState(e, S_IDLE); e.speed = a.run * 0.6f; }
        break; }
    case S_GUARD: {
        e.guardUp = true;
        if (want) e.yaw = turnTo(e.yaw, inYaw, TURN * 0.5f * dt);
        physics(e, 0, 0);
        if (e.stateT > 0.35f && e.clip != a.clip[CL_GUARD]) setClip(e, CL_GUARD);
        if (tryAttack()) break;
        if (take(BTN_DODGE)) { setState(e, S_DODGE); setClip(e, CL_DODGE); if (want) e.yaw = inYaw; e.invuln = 0.3f; break; }
        if (!(in.held & BTN_GUARD)) setState(e, S_IDLE);
        break; }
    case S_ATTACK: {
        const SimMove& m = def->moves[e.move];
        stepMove(e);
        if (e.state != S_ATTACK) break;
        if (e.moveT >= m.cancel) {
            int nx = -1; u8 chain = e.chain;
            int k = wantKey();
            if (k == 0 && !a.light.empty()) {
                popKey();
                if (chain < 100 && chain < (int)a.light.size()) { nx = a.light[chain]; chain++; } else { nx = a.light[0]; chain = 1; }      // 打完一輪從頭再來
            } else if (k == 1) {
                popKey();
                if (m.next >= 0) { nx = m.next; chain = 100; }
                else if (!a.heavy.empty()) { nx = a.heavy[chain < 100 && chain < (int)a.heavy.size() ? chain : 0]; chain = 100; }
                if (nx >= 0 && def->moves[nx].next < 0) e.qn = 0;
            } else if ((e.buffer & BTN_DODGE)) { e.buffer &= ~BTN_DODGE; setState(e, S_DODGE); setClip(e, CL_DODGE); if (want) e.yaw = inYaw; e.invuln = 0.3f; break; }
            if (nx >= 0) {
                if (def->moves[nx].back && !want) e.yaw = mwrapPi(e.yaw + PI); else faceAttack();
                startMove(e, nx); e.chain = chain; break;
            }
            if ((in.held & BTN_GUARD) && !a.shooter && e.grounded && e.held == 0xffff) { setState(e, S_GUARD); setClip(e, CL_GUARD); e.guardUp = true; e.qn = 0; break; }      // 收招時可以改成防禦
            if (take(BTN_JUMP) && e.grounded) { e.vy = a.jump; e.grounded = false; setState(e, S_JUMP); setClip(e, CL_JUMP); e.qn = 0; ev(EV_JUMP, e.id, 0, e.x, e.y, e.z); break; }
        }
        if (m.grab0 >= 0 && e.held == 0xffff && e.moveT > m.grab1 + 0.04f && e.moveT < m.grabSlam) { setState(e, S_IDLE); break; }      // 沒抓到人：手收回來
        if (e.moveT >= m.duration) { setState(e, e.grounded ? S_IDLE : S_JUMP); if (!e.grounded) setClip(e, CL_FALL); }
        break; }
    default: break;
    }
}

void Sim::stepFoe(Ent& e) {
    const SimArch& a = def->arch[e.arch];
    // 找最近的玩家
    Ent* tg = nullptr; f32 best = 1e9f;
    for (int pi : players) { if (pi < 0) continue; Ent& p = ents[pi]; if (!p.used || p.state == S_DEAD) continue; f32 d = (f32)((p.x - e.x) * (p.x - e.x) + (p.z - e.z) * (p.z - e.z)); if (d < best) { best = d; tg = &p; } }
    f32 d = tg ? msqrt(best) : 1e9f;
    e.target = tg ? tg->id : 0xffff;
    e.cool -= dt; e.aiT -= dt;
    if (e.state == S_ATTACK) { stepMove(e); if (e.state == S_ATTACK && e.moveT >= def->moves[e.move].duration) setState(e, S_IDLE); return; }
    if (e.state == S_SHOUT) { physics(e, 0, 0); if (e.stateT >= a.clipLen[CL_SHOUT]) setState(e, S_IDLE); return; }
    if (e.state == S_GUARD) {
        e.guardUp = true; physics(e, 0, 0);
        if (tg) e.yaw = turnTo(e.yaw, yawOf((f32)(tg->x - e.x), (f32)(tg->z - e.z)), 6 * dt);
        if (e.stateT > e.aiT + 1.2f || e.stateT > 2.2f) setState(e, S_IDLE);
        return;
    }
    if (!tg || d > a.sight) { e.ai = AI_IDLE; e.speed *= 0.8f; physics(e, 0, 0); e.state = S_IDLE; setClip(e, CL_IDLE, false); return; }
    f32 dx = (f32)(tg->x - e.x), dz = (f32)(tg->z - e.z), toYaw = yawOf(dx, dz);
    if (e.ai == AI_IDLE) { e.ai = a.keepAway > 0 ? AI_RANGED : AI_CIRCLE; if (rng.chance(a.shoutChance * 4)) { setState(e, S_SHOUT); setClip(e, CL_SHOUT); ev(EV_SHOUT, e.id, 0, e.x, e.y + 1.6f, e.z); return; } }
    if (e.ai != AI_FLEE && a.fleeBelow > 0 && e.hp < a.fleeBelow * a.hp && e.aiT <= 0 && rng.chance(0.02f)) { e.ai = AI_FLEE; e.aiT = rng.range(2.5f, 4.5f); }
    if (e.ai == AI_FLEE && e.aiT <= 0) e.ai = a.keepAway > 0 ? AI_RANGED : AI_CIRCLE;
    f32 wantYaw = toYaw, speed = 0; f32 moveYaw = toYaw;
    bool attackerBusy = tg->state == S_ATTACK && mabs(mwrapPi(yawOf(-dx, -dz) - tg->yaw)) < 1.0f;
    if (e.ai == AI_FLEE) { moveYaw = toYaw + PI; wantYaw = moveYaw; speed = a.run; }
    else if (e.ai == AI_RANGED) {
        if (d > a.keepAway + 4) speed = a.run;
        else if (d < a.keepAway - 4) { moveYaw = toYaw + PI; speed = a.walk * 1.4f; }
        else { moveYaw = toYaw + ((e.id & 1) ? 1.5f : -1.5f); speed = a.walk * 0.7f; }
        bool see = true;
        if (solids) { RayHit rh; Vec3 dd = norm(Vec3(dx, tg->y - e.y, dz)); see = !solids->raycast(e.x, e.y + a.height * 0.8f, e.z, dd, d, rh); }
        if (!see) { moveYaw = toYaw; speed = a.run; }
        if (see && e.cool <= 0 && d < a.sight * 0.9f && !a.aiMoves.empty()) { e.yaw = toYaw; startMove(e, a.aiMoves[rng.next() % a.aiMoves.size()]); e.cool = a.attackEvery * rng.range(0.7f, 1.4f); return; }
    } else {
        f32 reach = a.attackRange + def->arch[tg->arch].radius;
        f32 ring = reach + a.ring + 1.4f + (f32)((e.id * 7) % 5) * 1.25f;      // 每個人在外圈有自己的距離
        int ti = 0;
        for (size_t k = 0; k < players.size(); k++) if (players[k] >= 0 && ents[players[k]].id == tg->id) ti = (int)k;
        if (e.ai != AI_CHASE && e.cool <= 0 && d < ring + 4 && engaged[ti] < def->engage) { e.ai = AI_CHASE; engaged[ti]++; }      // 輪到我上
        if (e.ai == AI_CHASE) {
            if (d > reach + 0.3f) {
                speed = d > 9 ? a.run : a.walk * 1.9f;
                if (a.leapMove >= 0 && d > 4.5f && d < 8.5f && rng.chance(a.leapChance * dt * 4)) { e.yaw = toYaw; e.ai = AI_CIRCLE; startMove(e, a.leapMove); e.cool = a.attackEvery * rng.range(0.7f, 1.4f); return; }
            } else if (!a.aiMoves.empty()) {
                e.yaw = toYaw; e.ai = AI_CIRCLE;
                startMove(e, a.aiMoves[rng.next() % a.aiMoves.size()]);
                e.cool = a.attackEvery * rng.range(0.6f, 1.5f);
                return;
            } else e.ai = AI_CIRCLE;
        } else {
            if (d > ring + 7) speed = a.run;
            else if (d > ring + 0.8f) speed = a.walk * 1.5f;
            else if (d < ring - 0.8f) { moveYaw = toYaw + PI; speed = a.walk * (d < ring - 2.5f ? 1.6f : 0.9f); }     // 太近：面向玩家退開
            else { moveYaw = toYaw + ((e.id & 1) ? 1.62f : -1.62f); speed = ((e.id >> 1) % 3) ? a.walk * 0.45f : 0.0f; }   // 在圈上慢慢繞，或站著
            if (d < 22 && rng.chance(a.shoutChance * dt)) { e.yaw = toYaw; setState(e, S_SHOUT); setClip(e, CL_SHOUT); ev(EV_SHOUT, e.id, 0, e.x, e.y + 1.6f, e.z); return; }
        }
        if (a.guardNear > 0 && d < a.guardNear && e.cool > 0 && e.ai != AI_CHASE && (tg->state == S_ATTACK || d < a.guardNear * 0.65f)) { e.yaw = toYaw; setState(e, S_GUARD); setClip(e, CL_GUARD); e.guardUp = true; e.aiT = 0.3f; return; }
        if (attackerBusy && d < 4.5f && a.guardChance > 0 && rng.chance(a.guardChance * dt * 6)) { setState(e, S_GUARD); setClip(e, CL_GUARD); e.guardUp = true; e.aiT = rng.range(0.3f, 0.9f); return; }
    }
    if (speed > 0 && mabs(mwrapPi(moveYaw - toYaw)) < 0.3f) {      // 正要走向玩家：有牆擋著就繞路
        int ti = 0; f32 ny;
        for (size_t k = 0; k < players.size(); k++) if (players[k] >= 0 && ents[players[k]].id == tg->id) ti = (int)k;
        if (navStep(ti, e.x, e.z, ny)) { moveYaw = ny; wantYaw = ny; if (e.ai == AI_CIRCLE) e.ai = AI_CIRCLE; }
    }
    e.yaw = turnTo(e.yaw, wantYaw, 7 * dt);
    e.speed += (speed - e.speed) * mmin(1.0f, 6 * dt);
    physics(e, msin(moveYaw) * e.speed, -mcos(moveYaw) * e.speed);
    e.moveDir = mwrapPi(moveYaw - e.yaw);
    e.state = e.speed > 0.3f ? S_MOVE : S_IDLE;
    f32 md = mabs(e.moveDir);
    setClip(e, e.speed < 0.3f ? CL_IDLE : md > 2.3f ? CL_BACK : md > 0.9f ? (e.moveDir > 0 ? CL_STRAFE_R : CL_STRAFE_L) : e.speed > a.walk * 1.8f ? CL_RUN : CL_WALK, false);
}

void Sim::stepSpawns() {
    bool waveBusy = false, later = false;
    for (size_t i = 0; i < def->spawns.size(); i++) {
        const SimSpawn& s = def->spawns[i];
        if (s.wave > wave) { later = true; continue; }
        if (s.wave < wave) continue;
        if (spawned[i] < s.count) {
            waveBusy = true;
            if (time < s.start) continue;
            spawnT[i] -= dt;
            while (spawnT[i] <= 0 && spawned[i] < s.count && alive < s.maxAlive) {
                f32 ang = rng.range(0, TAU), r = s.radius * msqrt(rng.f());
                f64 x = s.x + msin(ang) * r, z = s.z + mcos(ang) * r;
                if (solids && solids->inside(x, groundAt(x, z) + 1.0f, z)) { spawnT[i] = 0; if (rng.chance(0.02f)) break; continue; }
                int sl = spawn(s.arch, x, z, rng.range(-PI, PI));
                spawned[i]++; alive++;
                ev(EV_SPAWN, ents[sl].id, (u16)s.arch, x, ents[sl].y, z);
                spawnT[i] += s.interval;
                if (s.interval <= 0 && spawned[i] >= s.count) break;
            }
            if (spawnT[i] < 0 && alive >= s.maxAlive) spawnT[i] = 0;
        }
    }
    if (!waveBusy && alive == 0 && !won && !lost) {
        if (later) { wave++; ev(EV_WAVE, (u16)wave, 0, 0, 0, 0); }
        else if (def->objective == "clear" && !def->spawns.empty()) { won = true; ev(EV_WIN, 0, 0, 0, 0, 0); }
    }
}

void Sim::step(const Input* in, int n) {
    events.clear();
    tick++; time += dt;
    rebuildGrid();
    alive = 0;
    for (auto& e : ents) if (e.used && !e.player && e.state != S_DEAD) alive++;
    stepSpawns();
    for (size_t k = 0; k < players.size(); k++) if (players[k] >= 0) updateNav((int)k);
    engaged.assign(players.size() + 1, 0);
    for (auto& e : ents) {
        if (!e.used || e.player || e.state == S_DEAD || !(e.ai == AI_CHASE || e.state == S_ATTACK)) continue;
        for (size_t k = 0; k < players.size(); k++) if (players[k] >= 0 && ents[players[k]].id == e.target) engaged[k]++;
    }
    for (size_t i = 0; i < ents.size(); i++) {
        Ent& e = ents[i];
        if (!e.used) continue;
        const SimArch& a = def->arch[e.arch];
        e.stateT += dt; e.flash = mmax(e.flash - dt * 5, 0.0f); e.invuln = mmax(e.invuln - dt, 0.0f);
        if (e.state != S_ATTACK) e.clipT += dt;
        // 所有角色共用的受擊狀態
        switch (e.state) {
        case S_HIT: physics(e, 0, 0); if (e.stateT >= mmax(a.clipLen[e.clip == a.clip[CL_STAGGER] ? CL_STAGGER : CL_HIT] * 0.85f, 0.25f)) setState(e, S_IDLE); continue;
        case S_GUARD_BREAK: physics(e, 0, 0); if (e.stateT >= a.clipLen[CL_GUARD_BREAK]) setState(e, S_IDLE); continue;
        case S_AIR:
            physics(e, 0, 0);
            if (e.grounded) {
                if (e.hp <= 0 && !(e.player && def->revive)) { setState(e, S_DEAD); setClip(e, CL_DOWN); e.stateT = 0.6f; }
                else { setState(e, S_DOWN); setClip(e, CL_DOWN); }
            }
            continue;
        case S_HELD: { Ent* by = byId(e.heldBy); if (!by || by->state != S_ATTACK || by->held != e.id) { e.heldBy = 0xffff; setState(e, S_AIR); setClip(e, CL_AIR_HIT); e.grounded = false; e.vy = 0; } continue; }
        case S_DOWN: physics(e, 0, 0);
            if (e.hp <= 0 && e.player && def->revive) {      // 倒下的玩家：過一下起身，血回滿
                if (e.stateT > 1.6f) { e.hp = a.hp; e.qn = 0; setState(e, S_GETUP); setClip(e, CL_GETUP); e.invuln = a.clipLen[CL_GETUP] + 1.2f; ev(EV_REVIVE, e.id, 0, e.x, e.y + 1, e.z); }
                continue;
            }
            if (e.stateT > 0.75f) { setState(e, S_GETUP); setClip(e, CL_GETUP); e.invuln = a.clipLen[CL_GETUP] + 0.3f; } continue;
        case S_GETUP: physics(e, 0, 0); if (e.stateT >= a.clipLen[CL_GETUP]) setState(e, S_IDLE); continue;
        case S_DEAD: physics(e, 0, 0); if (!e.player && e.stateT > 3.2f) e.used = false; continue;
        default: break;
        }
        if (e.player) {
            e.hurtT += dt;
            if (a.regen > 0 && e.hurtT > a.regenDelay && e.hp < a.hp) e.hp = mmin(a.hp, e.hp + a.regen * dt);
            int pi = -1;
            for (size_t k = 0; k < players.size(); k++) if (players[k] == (int)i) pi = (int)k;
            Input none;
            stepHero(e, pi >= 0 && pi < n ? in[pi] : none);
        } else stepFoe(e);
    }
    // 互相推開：玩家推得動敵兵，敵兵推不動玩家
    for (auto& e : ents) {
        if (!e.used || e.player || e.state == S_DEAD || e.state == S_DOWN) continue;
        const SimArch& a = def->arch[e.arch];
        f32 px = 0, pz = 0;
        nearby(e.x, e.z, a.radius + 0.8f, [&](Ent& o) {
            if (&o == &e || o.state == S_DEAD || o.state == S_DOWN || mabs(o.y - e.y) > 1.5f) return;
            f32 dx = (f32)(e.x - o.x), dz = (f32)(e.z - o.z), rr = a.radius + def->arch[o.arch].radius, d2 = dx * dx + dz * dz;
            if (d2 >= rr * rr) return;
            f32 d = msqrt(d2);
            if (d < 1e-3f) { dx = (f32)((e.id * 37) % 7) - 3; dz = (f32)((e.id * 53) % 5) - 2; d = msqrt(dx * dx + dz * dz) + 1e-3f; }
            f32 push = (rr - d) * (o.player ? 1.0f : 0.5f);
            px += dx / d * push; pz += dz / d * push;
        });
        e.x += px; e.z += pz;
    }
    stepShots();
    if (comboT > 0) { comboT -= dt; if (comboT <= 0) combo = 0; }
    if (!won && !lost) {
        if (def->objective == "defeat" && def->goal > 0 && kills >= def->goal) { won = true; ev(EV_WIN, 0, 0, 0, 0, 0); }
        if (def->objective == "survive" && def->timeLimit > 0 && time >= def->timeLimit) { won = true; ev(EV_WIN, 0, 0, 0, 0, 0); }
        int present = 0, down = 0;          // 多人：全部的人都倒下才算輸
        for (int pi : players) if (pi >= 0) { present++; if (ents[pi].state == S_DEAD) down++; }
        if (present > 0 && down == present && !def->revive) lost = true;
        if (lost) ev(EV_LOSE, 0, 0, 0, 0, 0);
    }
}

// ---------- 快照 ----------
void takeSnapshot(const Sim& s, int player, Snapshot& o, f64 cx, f64 cz, f32 radius) {
    o.tick = s.tick; o.time = s.time; o.ents.clear(); o.shots.clear();
    o.events = s.events;
    o.evX = s.originX; o.evZ = s.originZ;
    o.kills = s.kills; o.combo = s.combo; o.wave = s.wave; o.alive = s.alive; o.won = s.won; o.lost = s.lost;
    for (auto& e : s.ents) {
        if (!e.used) continue;
        if (radius > 0 && !e.player && ((e.x - cx) * (e.x - cx) + (e.z - cz) * (e.z - cz) > (f64)radius * radius)) continue;
        EntSnap q; q.id = e.id; q.arch = e.arch; q.state = e.state; q.clip = e.clip; q.clipT = e.clipT; q.clipSeq = e.clipSeq; q.x = e.x; q.y = e.y; q.z = e.z; q.yaw = e.yaw;
        q.hp = e.hp / mmax(s.def->arch[e.arch].hp, 1e-3f); q.pitch = e.pitch; q.flash = e.flash; q.moveDir = e.moveDir; q.speed = e.speed;
        q.flags = (e.guardUp ? 1 : 0) | (e.player ? 2 : 0) | (e.aiming ? 4 : 0) | (e.sprinting ? 8 : 0) | (e.grounded ? 16 : 0) | (e.reloadT > 0 ? 32 : 0);
        o.ents.push_back(q);
    }
    for (auto& h : s.shots) if (h.used) { ShotSnap q; q.id = h.id; q.type = h.type; q.x = h.x; q.y = h.y; q.z = h.z; q.vx = h.vx; q.vy = h.vy; q.vz = h.vz; o.shots.push_back(q); }
    if (player >= 0 && player < (int)s.players.size() && s.players[player] >= 0) {
        const Ent& p = s.ents[s.players[player]];
        o.playerId = p.id; o.ammo = p.ammo; o.reloading = p.reloadT > 0;
        const SimArch& a = s.def->arch[p.arch];
        o.mag = a.weapons.empty() ? 0 : a.weapons[p.weapon % a.weapons.size()].mag;
    }
}
namespace {
struct W {
    std::vector<u8>& o;
    void u8_(u32 v) { o.push_back((u8)v); }
    void u16_(u32 v) { o.push_back((u8)v); o.push_back((u8)(v >> 8)); }
    void u32_(u32 v) { u16_(v & 0xffff); u16_(v >> 16); }
    void f(f32 v) { u32 u; memcpy(&u, &v, 4); u32_(u); }
    void d(f64 v) { u64 u; memcpy(&u, &v, 8); u32_((u32)u); u32_((u32)(u >> 32)); }
};
struct R {
    const u8* p; size_t n, at = 0; bool ok = true;
    u32 u8_() { if (at >= n) { ok = false; return 0; } return p[at++]; }
    u32 u16_() { u32 a = u8_(); return a | u8_() << 8; }
    u32 u32_() { u32 a = u16_(); return a | u16_() << 16; }
    f32 f() { u32 u = u32_(); f32 v; memcpy(&v, &u, 4); return v; }
    f64 d() { u64 a = u32_(); a |= (u64)u32_() << 32; f64 v; memcpy(&v, &a, 8); return v; }
};
}  // namespace
void encodeSnapshot(const Snapshot& s, std::vector<u8>& out) {
    out.clear();
    W w{out};
    // 位置用公分存成相對第一個角色（通常是玩家）的整數，世界再大也只要 4 位元組
    f64 bx = s.ents.empty() ? 0 : mfloor((f32)s.ents[0].x), bz = s.ents.empty() ? 0 : mfloor((f32)s.ents[0].z);
    w.u8_(1); w.u32_(s.tick); w.f(s.time); w.d(bx); w.d(bz); w.d(s.evX); w.d(s.evZ);
    w.u16_((u32)s.kills); w.u16_((u32)s.combo); w.u8_((u32)s.wave); w.u16_((u32)s.alive); w.u16_((u32)s.ammo); w.u16_((u32)s.mag); w.u8_((s.won ? 1 : 0) | (s.lost ? 2 : 0) | (s.reloading ? 4 : 0)); w.u16_(s.playerId);
    w.u16_((u32)s.ents.size());
    for (auto& e : s.ents) {
        w.u16_(e.id); w.u8_(e.arch); w.u8_(e.state); w.u8_(e.flags); w.u8_(e.clipSeq); w.u16_(e.clip); w.u16_((u32)mclamp(e.clipT * 1000, 0.0f, 65535.0f));
        w.u32_((u32)(i32)((e.x - bx) * 100)); w.u32_((u32)(i32)((e.z - bz) * 100)); w.u16_((u32)(i32)mclamp(e.y * 50, -32767.0f, 32767.0f));
        w.u16_((u32)(i32)(mwrapPi(e.yaw) * 10000)); w.u8_((u32)(msat(e.hp) * 255)); w.u8_((u32)(i32)mclamp(e.pitch * 80, -127.0f, 127.0f)); w.u8_((u32)(msat(e.flash) * 255));
        w.u8_((u32)(i32)mclamp(e.moveDir * 40, -127.0f, 127.0f)); w.u8_((u32)mclamp(e.speed * 16, 0.0f, 255.0f));
    }
    w.u16_((u32)s.shots.size());
    for (auto& h : s.shots) { w.u16_(h.id); w.u8_(h.type); w.u32_((u32)(i32)((h.x - bx) * 100)); w.u32_((u32)(i32)((h.z - bz) * 100)); w.u16_((u32)(i32)mclamp(h.y * 50, -32767.0f, 32767.0f)); w.f(h.vx); w.f(h.vy); w.f(h.vz); }
    w.u16_((u32)s.events.size());
    for (auto& e : s.events) { w.u8_(e.type); w.u16_(e.a); w.u16_(e.b); w.f(e.x); w.f(e.y); w.f(e.z); w.f(e.v); w.f(e.x2); w.f(e.y2); w.f(e.z2); }
}
bool decodeSnapshot(const u8* data, size_t len, Snapshot& s) {
    R r{data, len};
    if (r.u8_() != 1) return false;
    s.tick = r.u32_(); s.time = r.f();
    f64 bx = r.d(), bz = r.d();
    s.evX = r.d(); s.evZ = r.d();
    s.kills = (int)r.u16_(); s.combo = (int)r.u16_(); s.wave = (int)r.u8_(); s.alive = (int)r.u16_(); s.ammo = (int)r.u16_(); s.mag = (int)r.u16_();
    u32 fl = r.u8_(); s.won = fl & 1; s.lost = fl & 2; s.reloading = fl & 4; s.playerId = (u16)r.u16_();
    u32 n = r.u16_(); if (n > 4096) return false;
    s.ents.resize(n);
    for (auto& e : s.ents) {
        e.id = (u16)r.u16_(); e.arch = (u8)r.u8_(); e.state = (u8)r.u8_(); e.flags = (u8)r.u8_(); e.clipSeq = (u8)r.u8_(); e.clip = (u16)r.u16_(); e.clipT = r.u16_() / 1000.0f;
        e.x = bx + (i32)r.u32_() / 100.0; e.z = bz + (i32)r.u32_() / 100.0; e.y = (i16)r.u16_() / 50.0f;
        e.yaw = (i16)r.u16_() / 10000.0f; e.hp = r.u8_() / 255.0f; e.pitch = (i8)r.u8_() / 80.0f; e.flash = r.u8_() / 255.0f; e.moveDir = (i8)r.u8_() / 40.0f; e.speed = r.u8_() / 16.0f;
    }
    n = r.u16_(); if (n > 4096) return false;
    s.shots.resize(n);
    for (auto& h : s.shots) { h.id = (u16)r.u16_(); h.type = (u8)r.u8_(); h.x = bx + (i32)r.u32_() / 100.0; h.z = bz + (i32)r.u32_() / 100.0; h.y = (i16)r.u16_() / 50.0f; h.vx = r.f(); h.vy = r.f(); h.vz = r.f(); }
    n = r.u16_(); if (n > 4096) return false;
    s.events.resize(n);
    for (auto& e : s.events) { e.type = (u8)r.u8_(); e.a = (u16)r.u16_(); e.b = (u16)r.u16_(); e.x = r.f(); e.y = r.f(); e.z = r.f(); e.v = r.f(); e.x2 = r.f(); e.y2 = r.f(); e.z2 = r.f(); }
    return r.ok;
}

void encodeInput(const Input& in, u8* o) {
    i32 mx = (i32)(mclamp(in.mx, -1.0f, 1.0f) * 127), mz = (i32)(mclamp(in.mz, -1.0f, 1.0f) * 127);
    i32 yaw = (i32)(mwrapPi(in.yaw) * 10000), pitch = (i32)(mclamp(in.pitch, -1.55f, 1.55f) * 10000);
    o[0] = (u8)(i8)mx; o[1] = (u8)(i8)mz; o[2] = (u8)yaw; o[3] = (u8)(yaw >> 8); o[4] = (u8)pitch; o[5] = (u8)(pitch >> 8);
    o[6] = (u8)in.held; o[7] = (u8)(in.held >> 8); o[8] = (u8)in.pressed; o[9] = (u8)(in.pressed >> 8);
}
bool decodeInput(const u8* d, size_t len, Input& in) {
    if (len < (size_t)INPUT_BYTES) return false;
    in.mx = (i8)d[0] / 127.0f; in.mz = (i8)d[1] / 127.0f;
    in.yaw = (i16)(d[2] | d[3] << 8) / 10000.0f; in.pitch = (i16)(d[4] | d[5] << 8) / 10000.0f;
    in.held = (u16)(d[6] | d[7] << 8); in.pressed = (u16)(d[8] | d[9] << 8);
    return true;
}

// ---------- 規則 ↔ JSON（給 match.wasm 與伺服器用） ----------
Json SimDef::toJson() const {
    Json j = Json::obj();
    j.set("tickRate", tickRate); j.set("gravity", gravity); j.set("objective", objective); j.set("goal", goal); j.set("timeLimit", timeLimit); j.set("bounds", bounds); j.set("engage", engage); j.set("navSize", navSize); j.set("navRows", navRows); j.set("revive", revive);
    Json ja = Json::arr();
    for (auto& a : arch) {
        Json q = Json::obj();
        q.set("name", a.name); q.set("character", a.character); q.set("style", a.style); q.set("hero", a.hero); q.set("shooter", a.shooter); q.set("team", (int)a.team);
        Json nums = Json::arr();
        for (f32 v : {a.hp, a.walk, a.run, a.sprint, a.radius, a.height, a.jump, a.mass, a.sight, a.attackRange, a.attackEvery, a.guardChance, a.fleeBelow, a.shoutChance, a.leapChance, a.keepAway, a.aimTime, a.ring, a.guardNear, a.scare, a.regen, a.regenDelay, a.aimReach}) nums.push((f64)v);
        q.set("n", nums);
        Json cl = Json::arr(), ln = Json::arr(); for (int i = 0; i < CL_COUNT; i++) { cl.push(a.clip[i]); ln.push((f64)a.clipLen[i]); }
        q.set("clip", cl); q.set("clipLen", ln);
        auto ints = [](const std::vector<int>& v) { Json r = Json::arr(); for (int x : v) r.push(x); return r; };
        q.set("light", ints(a.light)); q.set("heavy", ints(a.heavy)); q.set("ai", ints(a.aiMoves));
        q.set("dash", a.dash); q.set("jumpAtk", a.jumpAtk); q.set("special", a.special); q.set("leap", a.leapMove); q.set("score", a.score);
        Json ws = Json::arr();
        for (auto& w : a.weapons) { Json x = Json::obj(); x.set("name", w.name); x.set("proj", w.proj); x.set("rate", w.rate); x.set("reload", w.reload); x.set("recoil", w.recoil); x.set("mag", w.mag); x.set("auto", w.automatic); ws.push(x); }
        q.set("weapons", ws);
        ja.push(q);
    }
    j.set("arch", ja);
    Json jm = Json::arr();
    for (auto& m : moves) {
        Json q = Json::obj();
        q.set("name", m.name); q.set("clip", m.clip); q.set("duration", m.duration); q.set("cancel", m.cancel); q.set("proj", m.proj); q.set("next", m.next); q.set("armor", m.armor);
        Json hs = Json::arr();
        for (auto& h : m.hits) { Json x = Json::arr(); for (f32 v : {h.t0, h.t1, h.az, h.arc, h.reach, h.damage, h.knock, h.launch, (f32)h.flags, (f32)h.proj, h.burst, h.fwd, h.path}) x.push((f64)v); hs.push(x); }
        q.set("hits", hs);
        Json fr = Json::arr(); for (f32 v : m.fire) fr.push((f64)v); q.set("fire", fr);
        Json rt = Json::arr(); for (f32 v : m.root) rt.push((f64)v); q.set("root", rt);
        Json es = Json::arr();
        for (auto& e : m.emits) { Json x = Json::arr(); for (f32 v : {e.t, (f32)e.proj, e.az, e.fan, e.pitch, e.side, e.fwd, (f32)e.count}) x.push((f64)v); es.push(x); }
        q.set("emits", es);
        Json ex = Json::arr();
        for (f32 v : {m.safe0, m.safe1, m.back ? 1.0f : 0.0f, m.grab0, m.grab1, m.grabSlam, m.grabDamage, m.grabReach, m.grabNear, m.grabRadius, m.warpT, m.warpReach, m.warpCone, m.warpGap, m.warpFar}) ex.push((f64)v);
        q.set("x", ex);
        jm.push(q);
    }
    j.set("moves", jm);
    Json jp = Json::arr();
    for (auto& p : proj) { Json q = Json::obj(); q.set("name", p.name); Json x = Json::arr(); for (f32 v : {p.speed, p.gravity, p.life, p.radius, p.damage, p.knock, p.launch, p.spread, (f32)p.flags, (f32)p.pierce, (f32)p.count, p.hitscan ? 1.0f : 0.0f, p.ground ? 1.0f : 0.0f, (f32)p.path, p.turns, p.far, p.interval, p.rehit, p.tall, p.height, p.blastR, p.blastDamage, p.blastKnock, p.blastLaunch, (f32)p.blastFlags}) x.push((f64)v); q.set("n", x); jp.push(q); }
    j.set("proj", jp);
    Json js = Json::arr();
    for (auto& s : spawns) { Json x = Json::arr(); for (f64 v : {(f64)s.arch, s.x, s.z, (f64)s.radius, (f64)s.interval, (f64)s.start, (f64)s.count, (f64)s.maxAlive, (f64)s.wave}) x.push(v); js.push(x); }
    j.set("spawns", js);
    return j;
}
bool SimDef::fromJson(const Json& j) {
    *this = SimDef();
    tickRate = j.i("tickRate", 30); gravity = j.f("gravity", 24); objective = j.str("objective", "defeat"); goal = j.i("goal", 100); timeLimit = j.f("timeLimit", 0); bounds = j["bounds"].num(0); engage = j.i("engage", 4); navSize = j.i("navSize", 96); navRows = j.i("navRows", 96); revive = j.boolean("revive", false);
    for (size_t i = 0; i < j["arch"].size(); i++) {
        const Json& q = j["arch"][i]; SimArch a;
        a.name = q.str("name", ""); a.character = q.str("character", ""); a.style = q.str("style", ""); a.hero = q.boolean("hero", false); a.shooter = q.boolean("shooter", false); a.team = (u8)q.i("team", 1);
        f32* dst[] = {&a.hp, &a.walk, &a.run, &a.sprint, &a.radius, &a.height, &a.jump, &a.mass, &a.sight, &a.attackRange, &a.attackEvery, &a.guardChance, &a.fleeBelow, &a.shoutChance, &a.leapChance, &a.keepAway, &a.aimTime, &a.ring, &a.guardNear, &a.scare, &a.regen, &a.regenDelay, &a.aimReach};
        for (size_t k = 0; k < sizeof dst / sizeof *dst; k++) *dst[k] = q["n"][k].f(*dst[k]);
        for (int k = 0; k < CL_COUNT; k++) { a.clip[k] = q["clip"][(size_t)k].i(-1); a.clipLen[k] = q["clipLen"][(size_t)k].f(0.5f); }
        auto ints = [&](const char* key, std::vector<int>& v) { for (size_t k = 0; k < q[key].size(); k++) v.push_back(q[key][k].i()); };
        ints("light", a.light); ints("heavy", a.heavy); ints("ai", a.aiMoves);
        a.dash = q.i("dash", -1); a.jumpAtk = q.i("jumpAtk", -1); a.special = q.i("special", -1); a.leapMove = q.i("leap", -1); a.score = q.i("score", 1);
        for (size_t k = 0; k < q["weapons"].size(); k++) { const Json& x = q["weapons"][k]; SimWeapon w; w.name = x.str("name", ""); w.proj = x.i("proj", 0); w.rate = x.f("rate", 8); w.reload = x.f("reload", 1.5f); w.recoil = x.f("recoil", 1.2f); w.mag = x.i("mag", 30); w.automatic = x.boolean("auto", true); a.weapons.push_back(w); }
        arch.push_back(a);
    }
    for (size_t i = 0; i < j["moves"].size(); i++) {
        const Json& q = j["moves"][i]; SimMove m;
        m.name = q.str("name", ""); m.clip = q.i("clip", -1); m.duration = q.f("duration", 0.6f); m.cancel = q.f("cancel", 0.4f); m.proj = q.i("proj", -1); m.next = q.i("next", -1); m.armor = q.f("armor", 0);
        for (size_t k = 0; k < q["hits"].size(); k++) { const Json& x = q["hits"][k]; SimHit h; h.t0 = x[0].f(); h.t1 = x[1].f(); h.az = x[2].f(); h.arc = x[3].f(); h.reach = x[4].f(); h.damage = x[5].f(); h.knock = x[6].f(); h.launch = x[7].f(); h.flags = (u8)x[8].i(); h.proj = x[9].i(-1); h.burst = x[10].f(); h.fwd = x[11].f(); h.path = x[12].f(); m.hits.push_back(h); }
        for (size_t k = 0; k < q["fire"].size(); k++) m.fire.push_back(q["fire"][k].f());
        for (size_t k = 0; k < q["root"].size(); k++) m.root.push_back(q["root"][k].f());
        for (size_t k = 0; k < q["emits"].size(); k++) { const Json& x = q["emits"][k]; SimEmit e; e.t = x[0].f(); e.proj = x[1].i(-1); e.az = x[2].f(); e.fan = x[3].f(); e.pitch = x[4].f(); e.side = x[5].f(); e.fwd = x[6].f(); e.count = x[7].i(1); m.emits.push_back(e); }
        { const Json& x = q["x"]; if (x.size() >= 15) { m.safe0 = x[0].f(); m.safe1 = x[1].f(); m.back = x[2].f() > 0.5f; m.grab0 = x[3].f(); m.grab1 = x[4].f(); m.grabSlam = x[5].f(); m.grabDamage = x[6].f(); m.grabReach = x[7].f(); m.grabNear = x[8].f(); m.grabRadius = x[9].f(); m.warpT = x[10].f(); m.warpReach = x[11].f(); m.warpCone = x[12].f(); m.warpGap = x[13].f(); m.warpFar = x[14].f(); } }
        moves.push_back(m);
    }
    for (size_t i = 0; i < j["proj"].size(); i++) {
        const Json& q = j["proj"][i]; const Json& x = q["n"]; SimProj p; p.name = q.str("name", "");
        p.speed = x[0].f(); p.gravity = x[1].f(); p.life = x[2].f(); p.radius = x[3].f(); p.damage = x[4].f(); p.knock = x[5].f(); p.launch = x[6].f(); p.spread = x[7].f(); p.flags = (u8)x[8].i(); p.pierce = x[9].i(); p.count = x[10].i(1); p.hitscan = x[11].f() > 0.5f;
        if (x.size() >= 25) { p.ground = x[12].f() > 0.5f; p.path = (u8)x[13].i(); p.turns = x[14].f(); p.far = x[15].f(); p.interval = x[16].f(); p.rehit = x[17].f(); p.tall = x[18].f(); p.height = x[19].f(); p.blastR = x[20].f(); p.blastDamage = x[21].f(); p.blastKnock = x[22].f(); p.blastLaunch = x[23].f(); p.blastFlags = (u8)x[24].i(); }
        proj.push_back(p);
    }
    for (size_t i = 0; i < j["spawns"].size(); i++) { const Json& x = j["spawns"][i]; SimSpawn s; s.arch = x[0].i(); s.x = x[1].num(); s.z = x[2].num(); s.radius = x[3].f(); s.interval = x[4].f(); s.start = x[5].f(); s.count = x[6].i(); s.maxAlive = x[7].i(); s.wave = x[8].i(); spawns.push_back(s); }
    return !arch.empty();
}

}  // namespace mo
