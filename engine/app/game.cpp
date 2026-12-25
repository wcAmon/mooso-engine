#include "game.h"

#include <stdlib.h>

#include <chrono>

namespace mo {
namespace {
f64 nowMs() { return std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}  // namespace

bool Game::loadBegin(Gfx* g, const std::string& packJson, std::string* err) {
    gfx = g; ready = started = false;
    std::string e;
    loadPack_ = Json::parse(packJson, &e);
    if (!e.empty()) { if (err) *err = "遊戲包不是合法的 JSON：" + e; return false; }
    const Json& p = loadPack_;
    world.clear();
    world.init(g);
    if (p["world"].has("stream")) { if (!world.setHeader(p["world"]["stream"], err)) return false; }
    else if (!world.setRecipe(p["world"], err)) return false;
    def = GameDef();
    loading_ = true; propsWarm_ = 0;
    return true;
}
f32 Game::loadStep(std::string* err) {
    if (!loading_) return ready ? 1.0f : -1.0f;
    const Json& p = loadPack_;
    Gfx* g = gfx;
    size_t n = p["characters"].k.size(), np = g ? world.recipe.props.size() : 0;
    if (def.characters.size() < n) {            // 一次長一個人物
        if (!def.addCharacter(p, def.characters.size(), err, g != nullptr)) { loading_ = false; return -1; }
        return (f32)def.characters.size() / (f32)(n + np + 1);
    }
    if (propsWarm_ < np) {                       // 道具也先建好（一次一種）：進遊戲之後第一次看到某種東西才不會卡一下
        world.prop((int)propsWarm_++);
        return (f32)(n + propsWarm_) / (f32)(n + np + 1);
    }
    loading_ = false;
    if (!def.build(p, &world.recipe, err, g != nullptr, true)) return -1;
    charMesh.clear(); charLod.clear(); charFar.clear();
    if (g) for (auto& c : def.characters) {
        charMesh.push_back(g->addMesh(c.mesh)); charLod.push_back(g->addMesh(c.lod)); charFar.push_back(g->addMesh(c.far));
        g->setShadowMesh(charMesh.back(), charLod.back()); g->setShadowMesh(charLod.back(), charFar.back());      // 影子用低一級的形狀就夠
        c.mesh = Mesh(); c.lod = Mesh(); c.far = Mesh();          // 已經上傳，不用留在記憶體
    }
    // 第一人稱：手上的武器另外畫一把
    viewWeapon = 0xffffffffu;
    if (g && def.camMode == "first") {
        const Json& ws = p["characters"][def.sim.arch[def.playerArch].character.c_str()]["weapons"];
        for (size_t k = 0; k < ws.size(); k++) if (ws[k].str("hand", "R") != "L") {
            Mesh wm; PropInfo info;
            if (buildProp(ws[k], wm, &info)) { viewWeapon = g->addMesh(wm); g->setCastShadow(viewWeapon, false); viewMuzzle = info.muzzle; }
            break;
        }
    }
    if (g) g->tracer = &world;
    restart();
    camYaw = def.spawnYaw; camPitch = def.camPitch0;
    loadPack_ = Json();
    ready = true;
    return 1;
}
bool Game::load(Gfx* g, const std::string& packJson, std::string* err) {
    if (!loadBegin(g, packJson, err)) return false;
    for (;;) { f32 v = loadStep(err); if (v < 0) return false; if (v >= 1) return true; }
}
void Game::restart() {
    sim.init(&def.sim, &world.solids, (u32)def.pack.i("seed", 12345));
    if (!world.streaming) sim.ground = [this](f64 x, f64 z) { return world.recipe.height(x, z); };
    views.clear(); sparks.clear(); tracers.clear(); flashes.clear();
    prev = Snapshot(); cur = Snapshot(); acc = 0; started = false; hud = Hud(); hud.state = 3;
    camX = def.spawnX; camZ = def.spawnZ + 8; camY = world.height(def.spawnX, def.spawnZ) + 3;
    camSnap = true; rushBlend = 0; hudMove.clear();
}
void Game::setHero(int k) {
    if (k < 0 || k >= (int)def.heroes.size() || def.heroes[k] == def.playerArch) return;
    def.playerArch = def.heroes[k];
    if (started && !remote) { sim.setPlayerArch(0, def.playerArch); takeSnapshot(sim, 0, cur); prev = cur; }
}
int Game::hero() const { for (size_t i = 0; i < def.heroes.size(); i++) if (def.heroes[i] == def.playerArch) return (int)i; return 0; }
const EntSnap* Game::findEnt(const Snapshot& s, u16 id) const { for (auto& e : s.ents) if (e.id == id) return &e; return nullptr; }
void Game::applySnapshot(const Snapshot& s) {
    prev = cur; cur = s;
    // 伺服器的事件座標以它自己的基準點為準，換成這邊的繪圖原點
    f32 dx = (f32)(s.evX - world.origin[0]), dz = (f32)(s.evZ - world.origin[2]);
    for (auto& e : cur.events) { e.x += dx; e.z += dz; e.x2 += dx; e.z2 += dz; }
    cur.evX = world.origin[0]; cur.evZ = world.origin[2];
    if (prev.ents.empty()) prev = cur;
    handleEvents(cur); acc = 0;
}

void Game::handleEvents(const Snapshot& s) {
    Rng r(s.tick * 7919u + 3);
    Vec3 lis((f32)(camX - world.origin[0]), camY, (f32)(camZ - world.origin[2]));
    auto burst = [&](Vec3 p, int n, Vec3 col, f32 speed, f32 size, int shape = 0) {
        if (sparks.size() > 600) return;
        for (int i = 0; i < n; i++) { Spark sp; sp.p = p; sp.v = Vec3(r.range(-1, 1), r.range(0.1f, 1.3f), r.range(-1, 1)) * speed; sp.life = sp.max = r.range(0.18f, 0.42f); sp.size = size * r.range(0.6f, 1.3f); sp.color = col; sp.shape = shape; sparks.push_back(sp); }
    };
    for (auto& e : s.events) {
        Vec3 p(e.x, e.y, e.z);
        sfx.push_back({e.type, p.x - lis.x, p.y - lis.y, p.z - lis.z, e.v});
        switch (e.type) {
        case EV_HIT:
            burst(p, 6, Vec3(7, 4.2f, 1.6f), 5.5f, 0.055f);
            { Spark sp; sp.p = p; sp.v = Vec3(0); sp.life = sp.max = 0.09f; sp.size = 0.3f; sp.color = Vec3(5, 4, 2.6f); sp.shape = 0; sp.gravity = 0; sparks.push_back(sp); }
            { Spark sp; sp.p = p; sp.v = Vec3(0); sp.life = sp.max = 0.16f; sp.size = 0.14f; sp.color = Vec3(3, 2.6f, 2); sp.shape = 2; sp.grow = 2.2f; sp.gravity = 0; sparks.push_back(sp); }
            if (e.b == s.playerId) { hud.damageFlash = 1; shake = mmax(shake, 0.25f); }
            if (e.a == s.playerId) { hud.hitMarker = 1; shake = mmax(shake, mmin(0.05f + e.v * 0.004f, 0.2f)); }
            break;
        case EV_GUARD: burst(p, 8, Vec3(4, 5.5f, 8), 6.0f, 0.05f); break;
        case EV_BREAK: burst(p, 14, Vec3(8, 2.4f, 1.6f), 7.0f, 0.07f); shake = mmax(shake, 0.2f); break;
        case EV_KO: burst(p, 8, Vec3(8, 5.5f, 2.4f), 6.0f, 0.06f); break;
        case EV_IMPACT: burst(p, 5, Vec3(1.6f, 1.4f, 1.1f), 2.6f, 0.04f); break;
        case EV_BURST: {            // 範圍爆發：地上一圈往外擴的環、塵土、震動
            Vec3 col = e.a == s.playerId && def.playerArch < (int)def.arch.size() ? def.arch[def.playerArch].trail * 2.2f : Vec3(6, 5, 4);
            for (int k = 0; k < 3; k++) { Spark sp; sp.p = p + Vec3(0, 0.12f + 0.05f * k, 0); sp.v = Vec3(0); sp.life = sp.max = 0.22f + 0.07f * k; sp.size = e.v * (0.42f + 0.12f * k); sp.color = col * (1.0f - 0.25f * k); sp.shape = 2; sp.flat = true; sp.grow = 1.9f; sp.gravity = 0; sparks.push_back(sp); }
            { Spark sp; sp.p = p + Vec3(0, 0.6f, 0); sp.v = Vec3(0); sp.life = sp.max = 0.12f; sp.size = e.v * 0.22f; sp.color = col * 0.6f; sp.shape = 0; sp.gravity = 0; sparks.push_back(sp); }
            if (sparks.size() < 600) for (int i = 0; i < mmin((int)(e.v * 5), 40); i++) { f32 an = r.range(0, TAU), rr = e.v * r.range(0.25f, 0.95f); Spark sp; sp.p = p + Vec3(msin(an) * rr, 0.1f, mcos(an) * rr); sp.v = Vec3(msin(an) * 2, r.range(3, 7.5f), mcos(an) * 2); sp.life = sp.max = r.range(0.3f, 0.6f); sp.size = r.range(0.05f, 0.11f); sp.color = Vec3(2.2f, 1.9f, 1.5f); sp.shape = 0; sp.gravity = 16; sparks.push_back(sp); }
            shake = mmax(shake, mmin(0.12f + e.v * 0.05f, 0.6f));
            break; }
        case EV_WARP: {             // 閃身：原地與落點各一團光，中間一道殘光
            Tracer t; t.a = p; t.b = Vec3(e.x2, e.y2, e.z2); t.life = 0.12f; t.color = Vec3(5, 8, 14); if (tracers.size() < 64) tracers.push_back(t);
            burst(p, 10, Vec3(3, 5, 9), 3.5f, 0.06f); burst(t.b, 10, Vec3(3, 5, 9), 3.5f, 0.06f);
            break; }
        case EV_GRAB: burst(p, 6, Vec3(8, 3, 2), 3.0f, 0.05f); break;
        case EV_REVIVE: burst(p, 24, Vec3(8, 7, 3), 6.0f, 0.07f); break;
        case EV_FIRE: {
            if (e.a == s.playerId && def.camMode == "first" && viewMuzzleOk) p = viewMuzzleNow;
            else { auto it = views.find(e.a); if (it != views.end() && it->second.hasMuzzle) p = it->second.muzzle; }
            if (e.a == s.playerId) viewKick = mmin(viewKick + 1.0f, 1.6f);
            if (e.v == 3) break;       // 會飛的東西自己有外觀，不用槍口火光
            if (e.v != 3) { Tracer t; t.a = p; t.b = Vec3(e.x2, e.y2, e.z2); t.life = 0.07f; t.color = Vec3(14, 10, 5); if (tracers.size() < 64) tracers.push_back(t); }
            Flash f; f.p = p; f.life = 0.05f; f.color = Vec3(30, 22, 10); f.range = 9; if (flashes.size() < 8) flashes.push_back(f);
            if (e.a == s.playerId) shake = mmax(shake, 0.06f);
            break; }
        case EV_WIN: hud.state = 1; break;
        case EV_LOSE: hud.state = 2; break;
        default: break;
        }
    }
}

// 自動操作：轉向最近的敵人，走過去，打。射擊遊戲看得到才開槍，沒子彈就換彈；看不到就照尋路繞過去。
void Game::autopilot(PadState& pad, f32 dt) {
    pad = PadState();
    const EntSnap* me = findEnt(cur, cur.playerId);
    if (!me || me->state == S_DEAD || !started) return;
    const SimArch& ma = def.sim.arch[me->arch];
    const EntSnap* tg = nullptr; f32 best = 1e9f;
    for (auto& e : cur.ents) {
        if (e.id == me->id || e.state == S_DEAD || def.sim.arch[e.arch].team == ma.team) continue;
        f32 d = (f32)((e.x - me->x) * (e.x - me->x) + (e.z - me->z) * (e.z - me->z));
        if (e.id == botTarget) d *= 0.6f;            // 不要一直換目標
        if (d < best) { best = d; tg = &e; }
    }
    botT += dt;
    if (!tg) { botTarget = 0xffff; return; }
    botTarget = tg->id;
    f32 dx = (f32)(tg->x - me->x), dz = (f32)(tg->z - me->z), d = msqrt(dx * dx + dz * dz);
    const SimArch& ta = def.sim.arch[tg->arch];
    f32 wantYaw = matan2(dx, -dz), eye = me->y + ma.height * 0.9f, wantPitch = matan2(tg->y + ta.height * 0.62f - eye, mmax(d, 0.3f));
    bool see = true;
    { RayHit rh; Vec3 dir = norm(Vec3(dx, tg->y + ta.height * 0.62f - eye, dz)); see = !world.solids.raycast(me->x, eye, me->z, dir, mmax(d - 0.3f, 0.0f), rh); }
    f32 goYaw = wantYaw; bool detour = false;
    if (!remote && !see) detour = sim.navToward(0, tg->x, tg->z, goYaw);
    f32 aimYaw = (see || !detour) ? wantYaw : goYaw;
    f32 turn = (ma.shooter ? 7.0f : 5.0f) * dt;
    f32 yawErr = mwrapPi(aimYaw - camYaw);
    pad.lookX = mclamp(yawErr, -turn, turn);
    f32 pitchWant = ma.shooter ? wantPitch : -0.2f;
    pad.lookY = mclamp(pitchWant - camPitch, -turn, turn);
    if (ma.shooter) {
        if (!see) { if (mabs(yawErr) < 0.5f) pad.moveY = 1; }
        else {
            if (d > 13) pad.moveY = 1; else if (d < 4.5f) pad.moveY = -1;
            if (cur.ammo <= 0 && !cur.reloading) { if (botT > 0.2f) { pad.pressed |= BTN_RELOAD; botT = 0; } }
            else if (mabs(yawErr) < 0.035f + 0.5f / mmax(d, 1.0f) * 0.2f && mabs(pitchWant - camPitch) < 0.06f) { pad.held |= BTN_FIRE; if (botT > 0.12f) { pad.pressed |= BTN_FIRE; botT = 0; } if (d > 9) pad.held |= BTN_AIM; }
        }
    } else {
        f32 reach = mmax(def.arch[me->arch].weaponReach, 0.8f) + 0.6f;
        if (d > reach) { if (mabs(yawErr) < 0.9f) pad.moveY = 1; if (d > 12) pad.held |= BTN_SPRINT; }
        else if (botT > 0.24f && mabs(yawErr) < 0.6f) { botT = 0; botN++; pad.pressed |= (botN % 5 == 4) ? BTN_HEAVY : BTN_LIGHT; pad.moveY = 0.3f; }
        else if (d > reach * 0.5f) pad.moveY = 0.3f;
    }
    pad.held |= pad.pressed;
    // 脫困：想往前走卻一直沒有前進（卡在牆角，或尋路在那個位置給不出方向）→ 退後並橫移一小段，換個位置再試
    f32 gone = (f32)msqrt((f32)((me->x - botAX) * (me->x - botAX) + (me->z - botAZ) * (me->z - botAZ)));
    if (pad.moveY > 0.5f && botEscape <= 0) botStuckT += dt; else botStuckT = 0;
    if (gone > 0.4f || botStuckT == 0) { botAX = me->x; botAZ = me->z; if (gone > 0.4f) botStuckT = 0; }
    if (botStuckT > 1.2f) { botStuckT = 0; botEscape = 0.9f; botEscapeDir = -botEscapeDir; }
    if (botEscape > 0) { botEscape -= dt; pad.moveY = -0.5f; pad.moveX = botEscapeDir; pad.held &= (u16)~(BTN_FIRE | BTN_AIM | BTN_SPRINT); pad.pressed = 0; }
}

void Game::updateCamera(f32 dt, const PadState& pad, const EntSnap* me, f32 alpha) {
    camYaw = mwrapPi(camYaw + pad.lookX);
    camPitch = mclamp(camPitch + pad.lookY, -1.25f, 1.25f);
    const SimArch* a = me ? &def.sim.arch[me->arch] : nullptr;
    f64 px = def.spawnX, pz = def.spawnZ; f32 py = world.height(px, pz), h = 1.75f;
    bool aiming = false;
    if (me) {
        const EntSnap* pv = findEnt(prev, me->id);
        px = me->x; pz = me->z; py = me->y; h = a->height;
        if (pv) { px = pv->x + (me->x - pv->x) * alpha; pz = pv->z + (me->z - pv->z) * alpha; py = pv->y + (me->y - pv->y) * alpha; }
        aiming = (me->flags & 4) != 0;
    }
    aimBlend += ((aiming ? 1.0f : 0.0f) - aimBlend) * mmin(1.0f, 12 * dt);
    Vec3 f(msin(camYaw) * mcos(camPitch), msin(camPitch), -mcos(camYaw) * mcos(camPitch)), right(mcos(camYaw), 0, msin(camYaw));
    f64 tx = px, tz = pz; f32 ty = py + h * def.camHeight;
    const bool third = def.camMode == "third", tall = third && viewAspect < 0.8f;      // 直式螢幕：左右看得到的太窄，視角放寬、鏡頭退後一點
    f32 fov = def.camFov;
    if (tall) fov = mmax(fov, 60.0f);
    rushBlend += (((me && (me->flags & 8)) ? 1.0f : 0.0f) - rushBlend) * mmin(1.0f, 4 * dt);
    if (third) fov += def.camRushFov * rushBlend;                                       // 衝刺時視野稍微拉開
    cam.fovY = fov * DEG * (1 - 0.28f * aimBlend);
    cam.rot = qy(-camYaw) * qx(camPitch);
    if (third && def.camFollow > 0) {
        // 動作遊戲的鏡頭：看的那一點慢慢追上玩家（衝出去、被打飛時有速度感），跳起來只跟一半（跳得高才看得出來）
        if (me && (me->flags & 16)) camGroundY += (py - camGroundY) * mmin(1.0f, 10 * dt);
        if (me && def.camLead > 0) { tx += msin(me->yaw) * def.camLead; tz -= mcos(me->yaw) * def.camLead; }
        f64 dx = tx - camTX, dz = tz - camTZ;
        if (camSnap || !me || dx * dx + dz * dz > 12.0 * 12.0) { camTX = tx; camTZ = tz; camGroundY = py; camTY = ty; camSnap = !me; }   // 開場、重生、被傳送：直接跳過去
        else {
            ty = camGroundY + (py - camGroundY) * 0.45f + h * def.camHeight;
            const f32 k = 1 - mexp(-dt * def.camFollow);
            camTX += dx * k; camTZ += dz * k; camTY += (ty - camTY) * k;
            f64 ex = px - camTX, ez = pz - camTZ, e = msqrt((f32)(ex * ex + ez * ez));
            const f64 lim = 1.8 + def.camLead;                                          // 玩家不能離開畫面太遠
            if (e > lim) { camTX = px - ex / e * lim; camTZ = pz - ez / e * lim; }
        }
        tx = camTX; tz = camTZ; ty = camTY;
    }
    if (def.camMode == "first") {
        camX = tx + f.x * 0.1; camZ = tz + f.z * 0.1; camY = py + h * 0.93f;
    } else {
        f32 dist = def.camDist * (1 - 0.35f * aimBlend) * (tall ? 1.12f : 1.0f), side = def.camSide * (1 - 0.2f * aimBlend);
        tx += right.x * side; tz += right.z * side;
        Vec3 back = f * -1.0f;
        RayHit rh;
        if (world.solids.raycast(tx, ty, tz, back, dist + 0.4f, rh)) dist = mmax(rh.t - 0.35f, 0.5f);
        camX = tx + back.x * dist; camZ = tz + back.z * dist; camY = ty + back.y * dist;
        f32 gh = world.height(camX, camZ) + 0.3f;
        if (camY < gh) camY = gh;
    }
    if (shake > 0.001f) {
        f32 t = (f32)time * 60;
        camY += msin(t * 1.7f) * shake * 0.25f; camX += msin(t * 2.3f) * shake * 0.25f; camZ += mcos(t * 1.9f) * shake * 0.25f;
        shake *= mexp(-9 * dt);
    }
    cam.znear = def.camMode == "first" ? 0.06f : 0.15f; cam.zfar = 6000;
}

void Game::drawEntities(f32 dt, f32 alpha, f32 aspect) {
    Frustum fr;
    fr.set(mperspective(cam.fovY, aspect, cam.znear, cam.zfar) * minverse(mtrs(cam.pos, cam.rot, Vec3(1))));
    const f32 simDt = 1.0f / def.sim.tickRate;
    const f32 lodNear = quality >= 2 ? 10.0f : quality == 1 ? 7.0f : 4.5f, lodFar = quality >= 2 ? 38.0f : quality == 1 ? 28.0f : 20.0f;
    for (auto& kv : views) kv.second.seen = false;
    stats.ents = (int)cur.ents.size(); stats.drawn = 0;
    f64 t0 = nowMs();
    // 第三人稱：擋在鏡頭和玩家之間的角色淡掉（離鏡頭太近的，或剛好站在鏡頭看向玩家那條線上的）
    const EntSnap* hero = def.camMode == "third" ? findEnt(cur, cur.playerId) : nullptr;
    Vec3 heroDir(0); f32 heroDist = 0;
    if (hero) {
        Vec3 hp((f32)(hero->x - world.origin[0]) - cam.pos.x, 0, (f32)(hero->z - world.origin[2]) - cam.pos.z);
        heroDist = len(hp);
        if (heroDist > 0.5f) heroDir = hp * (1 / heroDist); else hero = nullptr;
    }
    for (auto& e : cur.ents) {
        View& v = views[e.id];
        const GameDef::Arch& va = def.arch[e.arch];
        const Character& ch = def.characters[va.character];
        const MotionSet& ms = def.motions[va.motion];
        const SimArch& sa = def.sim.arch[e.arch];
        if (v.id != e.id || v.arch != e.arch) { v = View(); v.id = e.id; v.arch = e.arch; v.fresh = true; }
        v.seen = true;
        const EntSnap* pv = findEnt(prev, e.id);
        f64 x = e.x, z = e.z; f32 y = e.y, yaw = e.yaw;
        if (pv) { x = pv->x + (e.x - pv->x) * alpha; z = pv->z + (e.z - pv->z) * alpha; y = pv->y + (e.y - pv->y) * alpha; yaw = pv->yaw + mwrapPi(e.yaw - pv->yaw) * alpha; }
        v.x = x; v.z = z; v.y = y; v.yaw = yaw;
        v.fade = mmin(v.fade + dt * 3, 1.0f);
        if (e.state == S_DEAD) v.dead += dt; else v.dead = 0;
        Vec3 pos((f32)(x - world.origin[0]), y, (f32)(z - world.origin[2]));
        f32 d = len(pos - cam.pos);
        bool me = e.id == cur.playerId;
        bool vis = me || fr.sphere(pos + Vec3(0, ch.sk.height * 0.5f, 0), ch.sk.height * 0.9f + va.weaponReach);
        {
            bool block = false;
            if (hero && !me && e.state != S_DEAD) {
                const f32 rx = pos.x - cam.pos.x, rz = pos.z - cam.pos.z, along = rx * heroDir.x + rz * heroDir.z, side = mabs(rx * heroDir.z - rz * heroDir.x);
                block = along > -1.0f && ((along < 2.6f && side < 3.0f) || (along < heroDist - 0.5f && side < 0.75f)) && y - hero->y < 1.2f;
            }
            v.see += ((block ? 0.22f : 1.0f) - v.see) * mmin(1.0f, dt * (block ? 14.0f : 7.0f));
        }
        // 動作
        const Clip* clip = e.clip < ms.clips.size() ? &ms.clips[e.clip] : nullptr;
        if (clip && (v.clipSeq != e.clipSeq || v.anim.clip != clip)) { v.anim.play(clip, v.fresh ? 0.0f : 0.12f, e.clipT); v.clipSeq = e.clipSeq; }
        if (!vis || d > 260) { v.fresh = false; continue; }
        int every = me || d < 28 ? 1 : d < 60 ? 2 : 4;
        bool doAnim = v.fresh || ((int)(gfx->frame + e.id) % every) == 0;
        if (doAnim && clip) {
            f32 adt = dt * every;
            if (clip->loop) {
                f32 nat = clip->cycleFwd() * ch.sk.height / mmax(clip->duration, 1e-3f);
                f32 side = clip->frames.back()[RP_ROOT_SIDE] - clip->frames[0][RP_ROOT_SIDE];
                nat = mmax(mabs(nat), mabs(side) * ch.sk.height / mmax(clip->duration, 1e-3f));
                v.anim.speed = nat > 0.2f ? mclamp(e.speed / nat, 0.5f, 2.2f) : 1.0f;
            } else { v.anim.speed = 0; v.anim.t = mmin(e.clipT + alpha * simDt, clip->duration); }
            bool aimClip = sa.shooter && (e.clip == sa.clip[CL_AIM] || e.clip == sa.clip[CL_AIM_WALK] || e.clip == sa.clip[CL_AIM_BACK] || e.clip == sa.clip[CL_AIM_LEFT] || e.clip == sa.clip[CL_AIM_RIGHT]);
            v.anim.aimPitch += ((aimClip ? e.pitch / DEG : 0.0f) - v.anim.aimPitch) * mmin(1.0f, 14 * adt);
            v.anim.update(adt);
            Pose pose;
            v.anim.solve(ch.sk, pose);
            poseSkin(ch.sk, pose, v.skin);
            if (len2(ch.weaponInfo.muzzle) > 1e-6f) {         // 槍口在哪（子彈軌跡與槍口火光從這裡出來）
                Xf pb = poseBone(ch.sk, pose, B_PROP_R);
                v.muzzle = (mtranslate(pos) * mry(-yaw)).pt(pb.p + rot(pb.q, ch.weaponInfo.muzzle)); v.hasMuzzle = true;
            }
            // 武器的光帶
            if (va.trailOn && va.weaponReach > 0.2f && d < 60) {
                Xf pb = poseBone(ch.sk, pose, B_PROP_R);
                Mat4 xf = mtranslate(pos) * mry(-yaw);
                Vec3 a = xf.pt(pb.p + rot(pb.q, Vec3(0, va.weaponReach, 0))), b = xf.pt(pb.p + rot(pb.q, Vec3(0, va.weaponReach * 0.55f, 0)));      // a：刀尖（最亮），b：往握把那一側（淡掉）
                for (int i = mmin(v.trailN, 9); i > 0; i--) { v.trailA[i] = v.trailA[i - 1]; v.trailB[i] = v.trailB[i - 1]; }
                v.trailA[0] = a; v.trailB[0] = b; v.trailN = e.state == S_ATTACK ? mmin(v.trailN + 1, 10) : 0;
            }
        }
        v.fresh = false;
        Inst in;
        in.xf = m34(mtranslate(pos) * mry(-yaw));
        in.pose = gfx->addPose(v.skin, B_COUNT);
        // 挨打閃一下白光。射擊遊戲要一眼看出打中了；近戰一刀掃到好幾個人，太亮會整片發白。玩家自己的再淡一點
        in.flash = e.flash * (me ? 0.2f : def.sim.arch[def.playerArch].shooter ? 0.45f : 0.3f); in.seed = (e.id & 255) / 255.0f;
        in.tint[3] = v.fade * v.see * (1 - msmooth(2.2f, 3.1f, v.dead));
        if (def.camMode == "first" && me) continue;         // 第一人稱不畫自己的身體
        gfx->draw(me || d < lodNear ? charMesh[va.character] : d < lodFar ? charLod[va.character] : charFar[va.character], in);
        stats.drawn++;
        if (v.trailN >= 3 && e.state == S_ATTACK) {
            // 每格只記一個位置，直接連起來是一折一折的：用 Catmull-Rom 補成弧線。揮得快才亮，蓄力、收招時幾乎看不到
            const f32 tipSpeed = len(v.trailA[0] - v.trailA[1]) / mmax(dt, 1e-3f), power = msmooth(3.0f, 12.0f, tipSpeed);
            if (power > 0.02f) {
                Vec3 ta[28], tb[28]; int n = 0;
                auto cr = [](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, f32 t) {
                    const f32 t2 = t * t, t3 = t2 * t;
                    return (p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
                };
                for (int i = 0; i + 1 < v.trailN; i++) {
                    const int i0 = mmax(i - 1, 0), i3 = mmin(i + 2, v.trailN - 1);
                    for (int s = 0; s < 3; s++) { const f32 t = s / 3.0f; ta[n] = cr(v.trailA[i0], v.trailA[i], v.trailA[i + 1], v.trailA[i3], t); tb[n] = cr(v.trailB[i0], v.trailB[i], v.trailB[i + 1], v.trailB[i3], t); n++; }
                }
                ta[n] = v.trailA[v.trailN - 1]; tb[n] = v.trailB[v.trailN - 1]; n++;
                gfx->fxRibbon(ta, tb, n, va.trail * 1.5f, 0.7f * power, 3);
            }
        }
    }
    for (auto it = views.begin(); it != views.end();) { if (!it->second.seen) it = views.erase(it); else ++it; }
    stats.animMs = (f32)(nowMs() - t0);
    for (auto& s : cur.shots) {
        Vec3 p((f32)(s.x - world.origin[0]), s.y, (f32)(s.z - world.origin[2])), vel(s.vx, s.vy, s.vz);
        p += vel * (alpha * simDt);
        GameDef::ProjLook L; if (s.type < def.proj.size()) L = def.proj[s.type];
        const SimProj& sp = def.sim.proj[s.type < def.sim.proj.size() ? s.type : 0];
        Vec3 dir = len2(vel) > 1e-6f ? norm(vel) : Vec3(0, 0, -1), side = norm(Vec3(-dir.z, 0, dir.x) + Vec3(1e-5f, 0, 0)), up(0, 1, 0);
        Vec3 col = L.color; f32 z = L.size, tm = (f32)time + s.id * 0.37f;
        auto crescent = [&](Vec3 c, f32 half, f32 tilt, f32 thick, Vec3 color) {      // 一道彎月形的劍氣：兩端往後收
            Vec3 ax = side * mcos(tilt) + up * msin(tilt);
            Vec3 ra[9], rb[9];
            for (int i = 0; i < 9; i++) { f32 u = i / 8.0f * 2 - 1, back = u * u * half * 0.55f, w = thick * (1 - 0.8f * u * u); Vec3 q = c + ax * (u * half) - dir * back; ra[i] = q + dir * w; rb[i] = q - dir * w; }
            gfx->fxRibbon(ra, rb, 9, color, 0.9f);
        };
        switch (L.look) {
        case 1:           // 突刺波：一道粗的光槍，前端一團光
            gfx->fxBeam(p - dir * (2.4f * z), p + dir * (0.8f * z), 0.34f * z, col, 0.9f);
            gfx->fxBeam(p - dir * (1.4f * z), p + dir * (1.1f * z), 0.12f * z, col * 2.0f, 1);
            gfx->fxSprite(p + dir * (0.8f * z), 0.55f * z, col, 0.8f, 0);
            break;
        case 2: crescent(p, sp.radius * z, L.tilt, 0.16f * z, col); crescent(p - dir * 0.25f, sp.radius * z * 0.8f, L.tilt, 0.07f * z, col * 2.0f); break;
        case 3: gfx->fxBeam(p - dir * (1.1f * z), p + dir * (0.25f * z), 0.05f * z, col, 1); gfx->fxBeam(p - dir * (2.6f * z), p - dir * (0.6f * z), 0.02f * z, col * 0.5f, 0.6f); break;
        case 4: gfx->fxBeam(p - dir * 0.5f, p + dir * 0.2f, 0.05f * z, col, 1); break;
        case 5: case 6: {     // 地上竄出來的石筍／光柱：沿路留下幾根，越後面越矮
            bool lightP = L.look == 6;
            for (int k = 0; k < 5; k++) {
                Vec3 q = p - dir * (k * 0.95f); f32 h = (lightP ? 3.4f : 1.9f) * z * (1 - k * 0.17f), w = (lightP ? 0.34f : 0.5f) * z * (1 - k * 0.12f);
                q.y = world.height(q.x + world.origin[0], q.z + world.origin[2]);
                Vec3 lean = side * (((s.id + k) & 1) ? 0.22f : -0.22f) * (lightP ? 0.0f : 1.0f);
                gfx->fxBeam(q, q + (up + lean) * h, w, lightP ? col : Vec3(0.55f, 0.47f, 0.38f) * 1.4f, 0.95f - k * 0.15f);
                if (lightP) gfx->fxBeam(q, q + up * h * 1.15f, w * 0.35f, col * 2.2f, 1);
                else gfx->fxSprite(q + Vec3(0, 0.2f, 0), 0.9f * z, Vec3(1.3f, 1.1f, 0.9f), 0.5f, 0);
            }
            break; }
        case 7: {         // 飛盾：一個自轉的圓盤
            Vec3 ra[13], rb[13]; f32 rad = 0.42f * z;
            for (int i = 0; i < 13; i++) { f32 an = i / 12.0f * TAU + tm * 22; Vec3 o(mcos(an), 0.12f * msin(an * 2), msin(an)); ra[i] = p + o * rad; rb[i] = p + o * (rad * 0.45f); }
            gfx->fxRibbon(ra, rb, 13, col, 0.95f);
            gfx->fxSprite(p, rad * 1.5f, col * 0.6f, 0.6f, 2);
            break; }
        case 8: {         // 箭雨：範圍內不斷落下的箭，地上一圈標出範圍
            Rng rr((u32)(s.id * 131 + (int)(time * 14)));
            gfx->fxSprite(p + Vec3(0, 0.15f, 0), sp.radius * 2, col * 0.35f, 0.5f, 2);
            for (int k = 0; k < 16; k++) {
                f32 an = rr.range(0, TAU), rd = sp.radius * msqrt(rr.f()), ph = rr.f();
                Vec3 q = p + Vec3(msin(an) * rd, 0, mcos(an) * rd); f32 y = 9 * (1 - ph);
                gfx->fxBeam(q + Vec3(0.12f * y, y + 1.1f, 0), q + Vec3(0.12f * y, y, 0), 0.04f, col, 0.9f);
            }
            break; }
        case 9: {         // 鳳凰：一大團火加兩片往後掃的翅膀
            f32 flap = msin(tm * 16) * 0.35f;
            gfx->fxSprite(p, 1.5f * z, col, 0.9f, 0); gfx->fxSprite(p - dir * (0.9f * z), 1.1f * z, col * 0.7f, 0.7f, 0);
            gfx->fxBeam(p - dir * (3.2f * z), p + dir * (0.9f * z), 0.5f * z, col * 1.4f, 0.9f);
            for (int w = -1; w <= 1; w += 2) {
                Vec3 ra[7], rb[7];
                for (int i = 0; i < 7; i++) { f32 u = i / 6.0f; Vec3 q = p + side * (w * u * 1.9f * z) + up * (u * (0.6f + flap) * z) - dir * (u * u * 1.6f * z); ra[i] = q + dir * (0.5f * z * (1 - u)); rb[i] = q - dir * (0.7f * z * (1 - 0.6f * u)); }
                gfx->fxRibbon(ra, rb, 7, col, 0.85f);
            }
            break; }
        case 10: {        // 疾風／旋風：幾圈繞著前進方向轉的弧
            for (int k = 0; k < 3; k++) {
                Vec3 ra[9], rb[9]; f32 rad = sp.radius * z * (0.55f + 0.2f * k), ph = tm * (13 + 3 * k) + k * 2.1f;
                for (int i = 0; i < 9; i++) { f32 an = ph + i / 8.0f * 3.6f; Vec3 o = side * mcos(an) + up * msin(an); Vec3 q = p - dir * (k * 0.5f * z) + o * rad; ra[i] = q + dir * 0.16f * z; rb[i] = q - dir * 0.16f * z; }
                gfx->fxRibbon(ra, rb, 9, col, 0.7f);
            }
            gfx->fxBeam(p - dir * (1.6f * z), p + dir * (0.5f * z), 0.08f * z, col * 1.6f, 1);
            break; }
        default: gfx->fxBeam(p - dir * 0.9f, p + dir * 0.3f, 0.07f * z, col, 1); break;
        }
    }
}

void Game::frame(f32 dt, const PadState& padIn, int w, int h, GLuint target) {
    if (!ready || !gfx) return;
    PadState pad = padIn;
    if (bot) autopilot(pad, mclamp(dt, 0.0f, 0.1f));
    if (def.jumpSprint && !bot) {          // 移動中按住跳躍鍵＝衝刺；很快放開才是跳
        bool jh = (pad.held & BTN_JUMP) != 0, moving = pad.moveX * pad.moveX + pad.moveY * pad.moveY > 0.04f;
        pad.pressed &= (u16)~BTN_JUMP; pad.held &= (u16)~BTN_JUMP;
        if (jh) {
            if (jumpHeld < 0) { jumpHeld = 0; jumpDash = false; if (!moving) { pad.pressed |= BTN_JUMP; jumpDash = true; jumpHeld = 1; } }
            else jumpHeld += dt;
            if (moving && jumpHeld >= 0.17f) jumpDash = true;
            if (jumpDash && moving && jumpHeld >= 0.17f) pad.held |= BTN_SPRINT;
        } else { if (jumpHeld >= 0 && !jumpDash) pad.pressed |= BTN_JUMP; jumpHeld = -1; }
        if (pad.held & BTN_GUARD) pad.held &= (u16)~BTN_SPRINT;
    }
    dt = mclamp(dt, 0.0f, 0.1f);
    time += dt;
    const f32 aspect = (f32)w / (f32)mmax(h, 1), simDt = 1.0f / def.sim.tickRate;
    sfx.clear();
    hud.hitMarker = mmax(hud.hitMarker - dt * 4, 0.0f); hud.damageFlash = mmax(hud.damageFlash - dt * 2.5f, 0.0f);
    f32 alpha = 1;
    if (!started) {
        // 等出生點附近的世界到齊
        f32 sy = world.height(def.spawnX, def.spawnZ);
        bool ok = world.update(def.spawnX, sy + 2, def.spawnZ, 10);
        hud.state = 3; hud.loading = ok ? 1.0f : 0.5f;
        if (ok) {
            if (!remote) { sim.originX = world.origin[0]; sim.originZ = world.origin[2]; sim.addPlayer(def.playerArch, def.spawnX, def.spawnZ, def.spawnYaw); takeSnapshot(sim, 0, cur); prev = cur; }
            started = true; hud.state = 0;
        }
    }
    if (started) {          // 連線時平台層把 lastInput 送給伺服器（送出後自己清掉 pressed）
        lastInput.mx = pad.moveX * mcos(camYaw) + pad.moveY * msin(camYaw);
        lastInput.mz = pad.moveX * msin(camYaw) - pad.moveY * mcos(camYaw);
        lastInput.yaw = camYaw; lastInput.pitch = camPitch;
        lastInput.held = pad.held; lastInput.pressed |= pad.pressed;
    }
    if (!started) {
    } else if (!remote) {
        acc += dt;
        f64 t0 = nowMs();
        int steps = 0;
        while (acc >= simDt && steps < 4) {
            sim.originX = world.origin[0]; sim.originZ = world.origin[2];
            sim.step(&lastInput, 1);
            lastInput.pressed = 0;
            prev = cur; takeSnapshot(sim, 0, cur);
            handleEvents(cur);
            acc -= simDt; steps++;
        }
        if (acc > simDt * 4) acc = 0;
        stats.simMs = (f32)(nowMs() - t0);
        alpha = (f32)(acc / simDt);
    } else { acc += dt; alpha = mmin((f32)(acc / simDt), 1.0f); }
    const EntSnap* me = findEnt(cur, cur.playerId);
    viewAspect = aspect;
    updateCamera(dt, pad, me, alpha);
    hudMove.clear();
    if (me && me->state == S_ATTACK) {           // 招式的名字是「原型:招式」，同一個原型裡動作編號對得上的那一招
        const std::string pre = def.sim.arch[me->arch].name + ":";
        for (auto& mv : def.sim.moves) if (mv.clip == (int)me->clip && mv.name.compare(0, pre.size(), pre) == 0) { hudMove = mv.name.substr(pre.size()); break; }
    }
    if (flySpeed > 0) {
        // 鏡頭自己有一個位置（updateCamera 每格都會把鏡頭拉回玩家身邊，所以不能直接累加在 camX 上）
        if (!flyOn) { flyOn = true; flyX = def.spawnX; flyZ = def.spawnZ; flyY = world.height(flyX, flyZ) + flyAbove; flyDist = 0; flyHoles = 0; flyMaxPending = 0; }
        f64 step = flyArmed ? (f64)flySpeed * mmin(dt, 0.05f) : 0.0;
        flyDist += step; flyX += msin(flyYaw) * step; flyZ -= mcos(flyYaw) * step;
        f64 lim = world.recipe.extent * 0.96;
        if (flyX > lim || flyX < -lim || flyZ > lim || flyZ < -lim) { flyYaw += PI; flyX = mclamp(flyX, -lim, lim); flyZ = mclamp(flyZ, -lim, lim); }   // 飛到世界邊緣就掉頭
        f32 want = world.height(flyX, flyZ) + flyAbove;
        flyY += (want - flyY) * mmin(1.0f, dt * 2.5f);
        camX = flyX; camZ = flyZ; camY = flyY;
        camYaw = flyYaw; camPitch = -9 * DEG;
        cam.rot = qy(-camYaw) * qx(camPitch);
    }
    f64 t1 = nowMs();
    bool groundOk = world.update(camX, camY, camZ, 3.5f);
    if (flySpeed > 0) {
        if (!flyArmed) { if (groundOk && world.stats.pending == 0) flyArmed = true; }
        else { if (!groundOk) flyHoles++; flyMaxPending = mmax(flyMaxPending, world.stats.pending); }
    }
    stats.worldMs = (f32)(nowMs() - t1);
    cam.pos = Vec3((f32)(camX - world.origin[0]), camY, (f32)(camZ - world.origin[2]));
    Env env = world.env(camX, camY, camZ, dt);
    gfx->begin(cam, env, w, h, time, world.origin);
    world.draw(cam, aspect);
    if (started) drawEntities(dt, alpha, aspect);
    // 特效
    for (size_t i = 0; i < sparks.size();) {
        Spark& s = sparks[i];
        s.life -= dt;
        if (s.life <= 0) { sparks[i] = sparks.back(); sparks.pop_back(); continue; }
        s.p += s.v * dt; s.v.y -= s.gravity * dt;
        f32 k = s.life / s.max;
        if (s.flat) { gfx->fxGround(s.p, s.size * (1 + s.grow * (1 - k)), s.color, k, s.shape); continue; }
        gfx->fxSprite(s.p, s.grow > 0 ? s.size * (1 + s.grow * (1 - k)) : s.size * (0.4f + 0.6f * k), s.color, k, s.shape);
        i++;
    }
    for (size_t i = 0; i < tracers.size();) { Tracer& t = tracers[i]; t.life -= dt; if (t.life <= 0) { tracers[i] = tracers.back(); tracers.pop_back(); continue; } gfx->fxBeam(t.a, t.b, 0.035f, t.color, t.life / 0.07f); i++; }
    for (size_t i = 0; i < flashes.size();) { Flash& f = flashes[i]; f.life -= dt; if (f.life <= 0) { flashes[i] = flashes.back(); flashes.pop_back(); continue; } Light l; l.pos = f.p; l.range = f.range; l.color = f.color; gfx->light(l); gfx->fxSprite(f.p, 0.5f, f.color * 0.5f, 1, 0); i++; }
    viewMuzzleOk = false;
    if (def.camMode == "first" && started && viewWeapon != 0xffffffffu && me && me->state != S_DEAD) {
        // 第一人稱手上的武器：跟著鏡頭，走路會晃、開槍會後座、換彈會沉下去
        f32 spd = me->speed;
        viewBob += dt * (4.0f + spd * 1.6f);
        viewKick *= mexp(-14 * dt);
        viewDip += (((me->flags & 32) ? 1.0f : (me->flags & 8) ? 0.55f : 0.0f) - viewDip) * mmin(1.0f, 9 * dt);
        f32 bobA = mmin(spd * 0.0035f, 0.02f);
        f32 ads = aimBlend;
        Vec3 off = lerp(Vec3(0.17f, -0.17f, -0.36f), Vec3(0.0f, -0.118f, -0.30f), ads);
        off += Vec3(mcos(viewBob) * bobA, mabs(msin(viewBob)) * bobA * 1.3f, 0) * (1 - 0.7f * ads);
        off += Vec3(0, -0.2f * viewDip, viewKick * 0.035f);
        Mat4 local = mtranslate(off) * mrx(viewKick * 0.045f - viewDip * 0.6f) * mrot(qz(viewDip * 0.35f));
        Mat4 xf = mtranslate(cam.pos) * mrot(cam.rot) * local;
        Inst in; in.xf = m34(xf); in.glow = 0.04f;
        gfx->draw(viewWeapon, in);
        // 只照得到手上這把槍的一盞小燈：在暗處槍才看得出形狀，不會只剩一塊黑影
        { Vec3 f = cam.fwd(), r = rot(cam.rot, Vec3(1, 0, 0)), u = rot(cam.rot, Vec3(0, 1, 0));
          Light vl; vl.pos = cam.pos + u * 0.16f + r * 0.02f - f * 0.12f; vl.range = 0.95f; vl.color = Vec3(2.6f, 2.7f, 3.0f); vl.radius = 0.25f; gfx->light(vl); }
        viewMuzzleNow = xf.pt(viewMuzzle); viewMuzzleOk = true;
    }
    if (def.flashlight && started) {
        Vec3 f = cam.fwd(), r = rot(cam.rot, Vec3(1, 0, 0)), u = rot(cam.rot, Vec3(0, 1, 0));
        Light l; l.dir = f; l.range = def.flashRange; l.color = def.flashColor * def.flashPower; l.inner = def.flashSpread * 0.17f; l.outer = def.flashSpread; l.shadow = true; l.radius = 2.4f;
        if (def.camMode == "first") {
            // 燈在槍口上方一點（不在槍管裡面，也不會把整把槍照得發白）；貼著牆的時候往回收，燈才不會跑到牆的另一邊
            l.pos = viewMuzzleOk ? viewMuzzleNow + u * 0.07f + f * 0.05f : cam.pos + r * 0.15f - u * 0.1f + f * 0.5f;
            f32 ahead = dot(l.pos - cam.pos, f);
            RayHit rh;
            if (world.solids.raycast(camX, camY, camZ, f, ahead + 0.25f, rh)) l.pos -= f * (ahead + 0.25f - rh.t);
        } else l.pos = cam.pos + f * (def.camDist + 0.6f) + u * 0.2f;
        gfx->light(l);
        Light sp; sp.pos = cam.pos + f * 1.2f + u * 0.3f; sp.range = 8; sp.color = Vec3(0.55f, 0.55f, 0.6f); sp.radius = 1.0f; gfx->light(sp);      // 手電筒散出來的餘光
    }
    if (viewMuzzleOk) { Light l; l.pos = cam.pos + rot(cam.rot, Vec3(-0.1f, 0.12f, -0.05f)); l.range = 1.1f; l.color = Vec3(0.5f, 0.52f, 0.58f); l.radius = 0.3f; gfx->light(l); }     // 手上的槍要看得見
    gfx->end(target);
    // 介面要的數字
    if (me) hud.hp = me->hp;
    hud.kills = cur.kills; hud.combo = cur.combo; hud.wave = cur.wave; hud.alive = cur.alive; hud.ammo = cur.ammo; hud.mag = cur.mag; hud.goal = def.sim.goal; hud.time = cur.time; hud.timeLimit = def.sim.timeLimit;
    hud.reloading = cur.reloading ? 1.0f : 0.0f; hud.shooter = def.sim.arch[def.playerArch].shooter ? 1 : 0;
    hud.objective = def.sim.objective == "survive" ? 1 : def.sim.objective == "clear" ? 2 : def.sim.objective == "endless" ? 3 : 0;
    if (started && hud.state == 3) hud.state = 0;
    if (cur.won) hud.state = 1; else if (cur.lost) hud.state = 2;
}

}  // namespace mo
